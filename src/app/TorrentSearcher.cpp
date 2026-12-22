#include "TorrentSearcher.h"

#include "QbtClient.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

TorrentSearcher::TorrentSearcher(QObject* parent) : QObject(parent)
{
    m_poll.setInterval(800);
    connect(&m_poll, &QTimer::timeout, this, &TorrentSearcher::pollQbt);
    // A search that never ends (a site that hangs) stops after this long, with what it found.
    m_limit.setSingleShot(true);
    m_limit.setInterval(120000);
    connect(&m_limit, &QTimer::timeout, this, [this] {
        stop();
    });
}

TorrentSearcher::~TorrentSearcher()
{
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
    }
}

void TorrentSearcher::setQbt(QbtClient* c)
{
    if (m_running) stop();
    m_qbt = c;
}

QString TorrentSearcher::novaFolder()
{
#ifdef Q_OS_WIN
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QStringLiteral("qBittorrent/nova3"));
#else
    const QString dir = QDir::home().filePath(QStringLiteral(".local/share/qBittorrent/nova3"));
#endif
    return QFileInfo::exists(QDir(dir).filePath(QStringLiteral("nova2.py"))) ? dir : QString();
}

QString TorrentSearcher::python()
{
#ifdef Q_OS_WIN
    if (!QStandardPaths::findExecutable(QStringLiteral("py")).isEmpty()) return QStringLiteral("py");
#endif
    for (const char* p : {"python3", "python"})
        if (!QStandardPaths::findExecutable(QString::fromLatin1(p)).isEmpty()) return QString::fromLatin1(p);
    return {};
}

static QStringList pythonArgs(const QString& py, const QStringList& rest)
{
    // -B: no .pyc files written into qBittorrent's plugin folder.
    QStringList a;
    if (py == QLatin1String("py")) a << QStringLiteral("-3");
    a << QStringLiteral("-B") << rest;
    return a;
}

void TorrentSearcher::plugins(std::function<void(QList<core::search::Plugin>, QString)> done)
{
    if (m_qbt) {
        m_qbt->searchPlugins([done](bool ok, const QList<core::search::Plugin>& p, const QString& error) { done(p, ok ? QString() : error); });
        return;
    }
    const QString dir = nova(), py = python();
    if (dir.isEmpty()) {
        done({}, QStringLiteral("No search plugins found: install qBittorrent and add plugins in its Search tab (Search plugins…)."));
        return;
    }
    if (py.isEmpty()) {
        done({}, QStringLiteral("Search needs Python 3, as qBittorrent's own search does (python.org)."));
        return;
    }
    auto* p = new QProcess(this);
    p->setWorkingDirectory(dir);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    p->setProcessEnvironment(env);
    connect(p, &QProcess::finished, this, [p, done] {
        p->deleteLater();
        const QList<core::search::Plugin> list = core::search::parseCapabilities(p->readAllStandardOutput());
        done(list, list.isEmpty() ? QStringLiteral("The search plugins didn't load: %1").arg(QString::fromUtf8(p->readAllStandardError()).trimmed().left(300))
                                  : QString());
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        done({}, QStringLiteral("Python didn't start."));
    });
    p->start(py, pythonArgs(py, {QStringLiteral("nova2.py"), QStringLiteral("--capabilities")}));
}

void TorrentSearcher::start(const QString& query, const QString& category, const QString& plugin)
{
    if (m_running) stop();
    if (query.trimmed().isEmpty()) return;
    m_running = true;
    m_total = 0;
    m_offset = 0;
    m_limit.start();
    if (m_qbt) {
        m_qbt->searchStart(query.trimmed(), category, plugin == QLatin1String("all") ? QStringLiteral("enabled") : plugin,
                           [this](bool ok, int id, const QString& error) {
                               if (!ok) {
                                   finish(error);
                                   return;
                               }
                               m_qbtId = id;
                               m_poll.start();
                           });
        return;
    }
    const QString dir = nova(), py = python();
    if (dir.isEmpty() || py.isEmpty()) {
        finish(dir.isEmpty() ? QStringLiteral("No search plugins found: install qBittorrent and add plugins in its Search tab (Search plugins…).")
                             : QStringLiteral("Search needs Python 3, as qBittorrent's own search does (python.org)."));
        return;
    }
    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(dir);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    m_proc->setProcessEnvironment(env);
    m_buffer.clear();
    // The lines read so far (at the end, also what's left without a newline: a script that printed everything as it
    // quit gave no readyRead before finished, and nothing was found, 2026-12-21).
    auto take = [this](bool all) {
        m_buffer += m_proc->readAllStandardOutput();
        if (all && !m_buffer.isEmpty() && !m_buffer.endsWith('\n')) m_buffer += '\n';
        QList<core::search::Result> batch;
        qsizetype nl;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(m_buffer.left(nl));
            m_buffer.remove(0, nl + 1);
            core::search::Result r;
            if (core::search::parseNovaLine(line, &r)) batch << r;
        }
        m_total += int(batch.size());
        if (!batch.isEmpty()) emit found(batch);
    };
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [take] { take(false); });
    connect(m_proc, &QProcess::finished, this, [this, take] {
        take(true);
        const QString err = QString::fromUtf8(m_proc->readAllStandardError()).trimmed();
        m_proc->deleteLater();
        m_proc = nullptr;
        // A plugin that failed (a site that's down) doesn't stop the others: only "nothing at all" says why.
        finish(m_total == 0 && !err.isEmpty() ? QStringLiteral("Nothing found; the plugins said: %1").arg(err.section(QLatin1Char('\n'), -1).left(300)) : QString());
    });
    m_proc->start(py, pythonArgs(py, QStringList{QStringLiteral("nova2.py"), plugin, category} + query.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts)));
}

void TorrentSearcher::pollQbt()
{
    if (!m_qbt || m_qbtId < 0) return;
    m_poll.stop();   // one request at a time
    m_qbt->searchResults(m_qbtId, m_offset, [this](bool ok, const QList<core::search::Result>& r, bool running, int, const QString& error) {
        if (!m_running) return;
        if (!ok) {
            finish(error);
            return;
        }
        m_offset += int(r.size());
        m_total += int(r.size());
        if (!r.isEmpty()) emit found(r);
        if (running) m_poll.start();
        else finish(QString());
    });
}

void TorrentSearcher::stop()
{
    if (!m_running) return;
    if (m_qbt && m_qbtId >= 0) m_qbt->searchStop(m_qbtId);
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
        m_proc->deleteLater();
        m_proc = nullptr;
    }
    finish(QString());
}

void TorrentSearcher::finish(const QString& problem)
{
    if (!m_running) return;
    m_running = false;
    m_poll.stop();
    m_limit.stop();
    m_qbtId = -1;
    emit finished(m_total, problem);
}
