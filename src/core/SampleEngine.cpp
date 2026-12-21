#include "SampleEngine.h"

#include <QRandomGenerator>
#include <QRegularExpression>

namespace core {

namespace {

// A made-up but plausible id: 11 characters from YouTube's alphabet, the same for the same seed.
QString fakeId(quint32 seed)
{
    static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    QRandomGenerator g(seed);
    QString id;
    for (int i = 0; i < 11; ++i) id += QLatin1Char(kAlphabet[g.bounded(64)]);
    return id;
}

qint64 sizeFor(int seconds, const QString& quality) { return estimateBytes(seconds, quality); }

QList<Video> makeVideos(const QString& seedText, const QStringList& titles, QDate newest, int everyDays, const QString& quality)
{
    QList<Video> list;
    QRandomGenerator g(qHash(seedText));
    QDate d = newest;
    for (int i = 0; i < titles.size(); ++i) {
        Video v;
        v.id = fakeId(qHash(seedText + titles.at(i)));
        v.title = titles.at(i);
        v.uploaded = d;
        if (v.title.startsWith(QLatin1String("#"))) {
            v.kind = Kind::Short;
            v.seconds = 20 + g.bounded(40);
        } else if (v.title.startsWith(QLatin1String("LIVE"))) {
            v.kind = Kind::Stream;
            v.seconds = 3600 + g.bounded(5400);
        } else {
            v.seconds = 240 + g.bounded(1500);
        }
        v.bytes = sizeFor(v.seconds, quality);
        list << v;
        d = d.addDays(-(everyDays / 2 + g.bounded(everyDays)));
    }
    return list;
}

QString wordsFromHandle(QString h)
{
    h.remove(QLatin1Char('@'));
    h.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])")), QStringLiteral("\\1 \\2"));
    h.replace(QRegularExpression(QStringLiteral("[._-]+")), QStringLiteral(" "));
    QStringList words = h.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (QString& w : words) w[0] = w[0].toUpper();
    return words.isEmpty() ? QStringLiteral("New Channel") : words.join(QLatin1Char(' '));
}

}  // namespace

QList<Channel> sampleChannels(const ChannelOptions& defaults)
{
    const QDate today = QDate::currentDate();
    QList<Channel> out;

    Channel a;
    a.id = QStringLiteral("UCsampleOrbitalWorkshop0");
    a.name = QStringLiteral("Orbital Workshop");
    a.handle = QStringLiteral("@OrbitalWorkshop");
    a.url = QStringLiteral("https://www.youtube.com/@OrbitalWorkshop");
    a.options = defaults;
    a.lastChecked = QDateTime::currentDateTime().addSecs(-2 * 3600);
    a.videos = makeVideos(a.id,
        {QStringLiteral("Building a Rocket Stove From Scrap Steel"), QStringLiteral("#shorts The Fastest Way to Strip Wire"),
         QStringLiteral("Why Bridges Hum in the Wind"), QStringLiteral("I Machined a Clock With No Electronics"),
         QStringLiteral("LIVE: Workshop Q&A and Parts Swap"), QStringLiteral("The Surprising Physics of Spinning Tops"),
         QStringLiteral("Restoring a 1952 Lathe (Part 3)"), QStringLiteral("Restoring a 1952 Lathe (Part 2)"),
         QStringLiteral("Restoring a 1952 Lathe (Part 1)"), QStringLiteral("#shorts Magnets vs. Copper Pipe"),
         QStringLiteral("How Satellites Keep Their Cool"), QStringLiteral("Casting Aluminum in the Backyard"),
         QStringLiteral("A Gearbox Made Entirely of Wood"), QStringLiteral("What Really Happens Inside a Microwave"),
         QStringLiteral("Building a Wind Tunnel on a Budget"), QStringLiteral("The Tiny Engine That Could"),
         QStringLiteral("Measuring the Speed of Sound With a Pipe"), QStringLiteral("Welding for Absolute Beginners"),
         QStringLiteral("Why Ships Don't Tip Over"), QStringLiteral("Workshop Tour 2025")},
        today.addDays(-2), 9, defaults.quality);
    for (int i = 0; i < a.videos.size(); ++i) {
        Video& v = a.videos[i];
        v.chosen = v.kind == Kind::Video;
        if (i >= 7 && v.chosen) v.status = Status::Done;
    }
    a.videos[5].status = Status::Failed;
    a.videos[5].note = QStringLiteral("YouTube refused the download (HTTP error 403). It's tried again on the next run.");
    a.videos[12].status = Status::Unavailable;
    a.videos[12].note = QStringLiteral("For channel members only.");
    a.videos[0].isNew = a.videos[1].isNew = true;
    out << a;

    Channel b;
    b.id = QStringLiteral("UCsamplePocketKitchen000");
    b.name = QStringLiteral("Pocket Kitchen");
    b.handle = QStringLiteral("@PocketKitchen");
    b.url = QStringLiteral("https://www.youtube.com/@PocketKitchen");
    b.options = defaults;
    b.options.quality = QStringLiteral("720");
    b.lastChecked = QDateTime::currentDateTime().addSecs(-26 * 3600);
    b.videos = makeVideos(b.id,
        {QStringLiteral("One-Pan Lemon Chicken in 20 Minutes"), QStringLiteral("#shorts Never Cry Over Onions Again"),
         QStringLiteral("Sourdough Without the Stress"), QStringLiteral("Five Soups for a Cold Week"),
         QStringLiteral("The Only Pancake Recipe Needed"), QStringLiteral("Knife Skills: Dicing Like a Pro"),
         QStringLiteral("Dumplings From Scratch"), QStringLiteral("Cheap Meals That Don't Taste Cheap"),
         QStringLiteral("Perfect Rice Every Time"), QStringLiteral("Homemade Pasta With No Machine"),
         QStringLiteral("A Week of Lunches for $20"), QStringLiteral("Roast Vegetables, Three Ways")},
        today.addDays(-1), 6, b.options.quality);
    for (Video& v : b.videos) v.chosen = v.kind == Kind::Video;
    out << b;

    Channel c;
    c.id = QStringLiteral("UCsampleTrailheadDiaries");
    c.name = QStringLiteral("Trailhead Diaries");
    c.handle = QStringLiteral("@TrailheadDiaries");
    c.url = QStringLiteral("https://www.youtube.com/@TrailheadDiaries");
    c.options = defaults;
    c.options.quality = QStringLiteral("best");
    c.lastChecked = QDateTime::currentDateTime().addSecs(-40 * 60);
    c.videos = makeVideos(c.id,
        {QStringLiteral("Three Days on the Ridge Line"), QStringLiteral("Packing List for Winter Camping"),
         QStringLiteral("Lost the Trail at Sunset"), QStringLiteral("A Quiet Morning by the Lake"),
         QStringLiteral("Hut to Hut Across the Valley"), QStringLiteral("Gear That Survived 1,000 Miles")},
        today.addDays(-5), 14, c.options.quality);
    for (Video& v : c.videos) {
        v.chosen = true;
        v.status = Status::Done;
    }
    out << c;
    return out;
}

SampleEngine::SampleEngine(QObject* parent) : Engine(parent)
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &SampleEngine::tick);
}

void SampleEngine::lookUp(const QString& url)
{
    QTimer::singleShot(900, this, [this, url] {
        const QString label = channelLabel(url);
        if (label.compare(QLatin1String("@nothing"), Qt::CaseInsensitive) == 0) {
            emit lookUpFailed(url, QStringLiteral("YouTube has no channel at this address."));
            return;
        }
        Channel c;
        c.url = url;
        c.handle = label.startsWith(QLatin1Char('@')) ? label : QString();
        c.name = wordsFromHandle(label);
        c.id = QStringLiteral("UCsample") + fakeId(qHash(label)) + fakeId(qHash(label) + 1);
        c.id.truncate(24);
        QStringList titles;
        static const char* kTopics[] = {"Getting Started", "Behind the Scenes", "Big Announcement", "Questions Answered",
                                        "A Day in the Life", "Trying Something New", "Ten Years Later", "The Full Story",
                                        "What Went Wrong", "Year in Review", "Live Session", "Tips and Tricks"};
        QRandomGenerator g(qHash(label));
        for (int i = 0; i < 24; ++i) {
            QString t = QString::fromLatin1(kTopics[g.bounded(12)]);
            if (i % 7 == 3) t = QStringLiteral("#shorts ") + t;
            titles << QStringLiteral("%1 (Episode %2)").arg(t).arg(24 - i);
        }
        c.videos = makeVideos(c.id, titles, QDate::currentDate().addDays(-g.bounded(4)), 8, QStringLiteral("1080"));
        emit lookedUp(url, c);
    });
}

void SampleEngine::check(const Channel& c)
{
    const QString id = c.id;
    Channel fresh = c;
    const QString quality = c.options.quality;
    QTimer::singleShot(700 + QRandomGenerator::global()->bounded(900), this, [this, id, fresh, quality]() mutable {
        QList<Video>& uploads = fresh.videos;
        // About half of the checks find a new upload from today.
        if (QRandomGenerator::global()->bounded(2) == 0) {
            Video v;
            v.id = fakeId(QRandomGenerator::global()->generate());
            static const char* kNew[] = {"Something New This Week", "Answering Your Questions", "The Next Big Project"};
            v.title = QString::fromLatin1(kNew[QRandomGenerator::global()->bounded(3)]);
            v.uploaded = QDate::currentDate();
            v.seconds = 300 + QRandomGenerator::global()->bounded(900);
            v.bytes = sizeFor(v.seconds, quality);
            uploads.prepend(v);
        }
        emit checked(id, fresh);
    });
}

void SampleEngine::start(const Job& job)
{
    Running r;
    r.total = qMax<qint64>(job.bytes, 1024 * 1024);
    r.done = qMin(m_partial.take(job.videoId), r.total);
    r.file = job.target + QLatin1Char('.') + job.options.format;
    m_running.insert(job.videoId, r);
    if (!m_timer.isActive()) m_timer.start();
}

void SampleEngine::cancel(const QString& videoId)
{
    if (!m_running.contains(videoId)) return;
    m_partial.insert(videoId, m_running.take(videoId).done);
    if (m_running.isEmpty()) m_timer.stop();
}

void SampleEngine::tick()
{
    if (m_running.isEmpty()) {
        m_timer.stop();
        return;
    }
    const double share = bytesPerSecond / double(m_running.size()) * m_timer.interval() / 1000.0;
    QStringList done;
    for (auto it = m_running.begin(); it != m_running.end(); ++it) {
        const double jitter = 0.75 + QRandomGenerator::global()->bounded(0.5);
        it->done = qMin(it->total, it->done + qint64(share * jitter));
        emit progress(it.key(), it->done, it->total);
        if (it->done >= it->total) done << it.key();
    }
    for (const QString& id : done) {
        const Running r = m_running.take(id);
        Outcome o;
        o.code = Outcome::Ok;
        o.file = r.file;
        o.bytes = r.total;
        emit finished(id, o);
    }
    if (m_running.isEmpty()) m_timer.stop();
}

}  // namespace core
