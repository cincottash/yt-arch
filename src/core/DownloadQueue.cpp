#include "DownloadQueue.h"

namespace core {

namespace {
constexpr qint64 kEstimateWindowMs = 120000;  // the time left: the last two minutes (the samples kept)
}

void DownloadQueue::setSpeedWindow(int seconds)
{
    m_speedWindowMs = qint64(qBound(1, seconds, 120)) * 1000;
}

DownloadQueue::DownloadQueue(Engine* engine, QObject* parent) : QObject(parent), m_engine(engine)
{
    connect(engine, &Engine::progress, this, &DownloadQueue::onProgress);
    connect(engine, &Engine::finished, this, &DownloadQueue::onFinished);
    m_pauseTimer.setSingleShot(true);
    connect(&m_pauseTimer, &QTimer::timeout, this, &DownloadQueue::fill);
}

void DownloadQueue::setParallel(int n)
{
    m_parallel = qBound(1, n, 8);
    if (m_state == State::Running) fill();
}

void DownloadQueue::start(const QList<Job>& jobs)
{
    if (m_state != State::Idle) return;
    m_pending = jobs;
    m_active.clear();
    m_total = int(jobs.size());
    m_ok = m_failed = 0;
    m_bytesTotal = m_bytesFinished = 0;
    for (const Job& j : jobs) m_bytesTotal += j.bytes;
    m_samples.clear();
    m_attempts.clear();
    m_sinceStart.invalidate();
    m_clockOffset = 0;
    m_lastLeft = -1;
    m_clock.start();
    m_state = State::Running;
    if (jobs.isEmpty()) {
        m_state = State::Idle;
        emit changed();
        emit allDone(false);
        return;
    }
    sample();
    fill();
    emit changed();
}

void DownloadQueue::pause()
{
    if (m_state != State::Running) return;
    m_lastLeft = secondsLeft();
    m_pauseTimer.stop();
    m_clockOffset += m_clock.elapsed();
    m_clock.invalidate();
    m_state = State::Paused;
    // Back to the front of the line, in the same order, so Resume starts them first.
    for (int i = int(m_active.size()) - 1; i >= 0; --i) m_pending.prepend(m_active.at(i).job);
    const QList<Active> was = m_active;
    m_active.clear();
    for (const Active& a : was) m_engine->cancel(a.job.videoId);
    emit changed();
}

void DownloadQueue::resume()
{
    if (m_state != State::Paused) return;
    m_state = State::Running;
    m_clock.start();
    m_samples.clear();       // speed is measured afresh; the estimate counts down from the paused one meanwhile
    sample();
    fill();
    emit changed();
}

void DownloadQueue::stop()
{
    if (m_state == State::Idle) return;
    const QList<Active> was = m_active;
    m_active.clear();
    m_pending.clear();
    m_pauseTimer.stop();
    m_state = State::Idle;
    for (const Active& a : was) m_engine->cancel(a.job.videoId);
    emit changed();
    emit allDone(true);
}

qint64 DownloadQueue::bytesTotal() const
{
    qint64 t = m_bytesFinished;
    for (const Job& j : m_pending) t += j.bytes;
    for (const Active& a : m_active) t += qMax(a.total, a.job.bytes);
    return qMax(t, m_bytesTotal);
}

qint64 DownloadQueue::bytesDone() const
{
    qint64 d = m_bytesFinished;
    for (const Active& a : m_active) d += a.done;
    return d;
}

double DownloadQueue::speed() const
{
    if (m_state != State::Running || m_samples.size() < 2) return 0;
    const auto& last = m_samples.last();
    for (const auto& s : m_samples) {
        if (last.first - s.first <= m_speedWindowMs) {
            const qint64 dt = last.first - s.first;
            return dt > 300 ? double(last.second - s.second) * 1000.0 / double(dt) : 0;
        }
    }
    return 0;
}

qint64 DownloadQueue::secondsLeft() const
{
    if (m_state == State::Paused) return m_lastLeft;
    if (m_state != State::Running || m_samples.size() < 2) return -1;
    const auto& first = m_samples.first();
    const auto& last = m_samples.last();
    const qint64 dt = last.first - first.first;
    const qint64 db = last.second - first.second;
    if (dt < 3000 || db <= 0) return m_lastLeft;
    const double rate = double(db) * 1000.0 / double(dt);
    return qint64(double(qMax<qint64>(0, bytesTotal() - bytesDone())) / rate);
}

void DownloadQueue::fill()
{
    while (m_state == State::Running && m_active.size() < m_parallel && !m_pending.isEmpty()) {
        // A short wait between two videos starting makes YouTube less likely to slow the downloads down.
        if (m_pauseMs > 0 && m_sinceStart.isValid() && m_sinceStart.elapsed() < m_pauseMs) {
            if (!m_pauseTimer.isActive()) m_pauseTimer.start(int(m_pauseMs - m_sinceStart.elapsed()) + 1);
            return;
        }
        Active a;
        a.job = m_pending.takeFirst();
        a.total = a.job.bytes;
        m_active << a;
        m_sinceStart.start();
        emit jobStarted(a.job);
        m_engine->start(a.job);
    }
}

void DownloadQueue::sample()
{
    if (!m_clock.isValid()) return;
    const qint64 now = m_clockOffset + m_clock.elapsed();
    if (!m_samples.isEmpty() && now - m_samples.last().first < 200) {
        m_samples.last().second = bytesDone();
    } else {
        m_samples.append({now, bytesDone()});
    }
    while (m_samples.size() > 2 && now - m_samples.first().first > kEstimateWindowMs) m_samples.removeFirst();
}

void DownloadQueue::onProgress(const QString& videoId, qint64 done, qint64 total)
{
    for (Active& a : m_active) {
        if (a.job.videoId != videoId) continue;
        a.done = done;
        if (total > 0) a.total = total;
        sample();
        emit changed();
        return;
    }
}

void DownloadQueue::onFinished(const QString& videoId, const Outcome& outcome)
{
    for (int i = 0; i < m_active.size(); ++i) {
        if (m_active.at(i).job.videoId != videoId) continue;
        const Active a = m_active.takeAt(i);
        const bool ok = outcome.code == Outcome::Ok;
        if (!ok && outcome.code == Outcome::Failed && m_state == State::Running) {
            const int attempt = m_attempts.value(videoId) + 1;
            if (attempt <= m_retries) {   // tried again at the end of the line
                m_attempts.insert(videoId, attempt);
                m_pending.append(a.job);
                emit jobRetrying(a.job, outcome.error, attempt);
                fill();
                emit changed();
                return;
            }
        }
        if (ok) {
            ++m_ok;
            m_bytesFinished += outcome.bytes > 0 ? outcome.bytes : qMax(a.total, a.done);
        } else {
            ++m_failed;
            m_bytesTotal -= a.job.bytes;   // a failed video no longer counts toward the run's size
        }
        sample();
        emit jobFinished(a.job, outcome);
        fill();
        emit changed();
        if (m_active.isEmpty() && m_pending.isEmpty() && m_state == State::Running) {
            m_state = State::Idle;
            emit changed();
            emit allDone(false);
        }
        return;
    }
}

}  // namespace core
