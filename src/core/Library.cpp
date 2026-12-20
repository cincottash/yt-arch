#include "Library.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>

namespace core {

QString kindKey(Kind k)
{
    switch (k) {
    case Kind::Short: return QStringLiteral("short");
    case Kind::Stream: return QStringLiteral("stream");
    default: return QStringLiteral("video");
    }
}

Kind kindFromKey(const QString& key)
{
    if (key == QLatin1String("short")) return Kind::Short;
    if (key == QLatin1String("stream")) return Kind::Stream;
    return Kind::Video;
}

QString kindName(Kind k)
{
    switch (k) {
    case Kind::Short: return QStringLiteral("Shorts");
    case Kind::Stream: return QStringLiteral("Live Streams");
    default: return QStringLiteral("Videos");
    }
}

QString statusKey(Status s)
{
    switch (s) {
    case Status::Done: return QStringLiteral("done");
    case Status::Failed: return QStringLiteral("failed");
    case Status::Unavailable: return QStringLiteral("unavailable");
    default: return QStringLiteral("none");   // waiting and downloading aren't kept between runs
    }
}

Status statusFromKey(const QString& key)
{
    if (key == QLatin1String("done")) return Status::Done;
    if (key == QLatin1String("failed")) return Status::Failed;
    if (key == QLatin1String("unavailable")) return Status::Unavailable;
    return Status::None;
}

QJsonObject ChannelOptions::toJson() const
{
    QJsonObject o;
    o[QLatin1String("folder")] = folder;
    o[QLatin1String("quality")] = quality;
    o[QLatin1String("format")] = format;
    o[QLatin1String("new_kinds")] = QJsonArray::fromStringList(newKinds);
    o[QLatin1String("subtitles")] = subtitles;
    o[QLatin1String("sponsors")] = sponsors;
    o[QLatin1String("keep_newest")] = keepNewest;
    return o;
}

ChannelOptions ChannelOptions::fromJson(const QJsonObject& o, const ChannelOptions& d)
{
    ChannelOptions c = d;
    auto str = [&](const char* k, QString& v) { if (o.value(QLatin1String(k)).isString()) v = o.value(QLatin1String(k)).toString(); };
    str("folder", c.folder);
    str("quality", c.quality);
    str("format", c.format);
    str("subtitles", c.subtitles);
    str("sponsors", c.sponsors);
    if (o.value(QLatin1String("new_kinds")).isArray()) {
        c.newKinds.clear();
        for (const QJsonValue& v : o.value(QLatin1String("new_kinds")).toArray()) c.newKinds << v.toString();
    }
    if (o.value(QLatin1String("keep_newest")).isDouble()) c.keepNewest = qBound(0, o.value(QLatin1String("keep_newest")).toInt(), 100000);
    static const QStringList qualities = {QStringLiteral("best"), QStringLiteral("2160"), QStringLiteral("1440"), QStringLiteral("1080"),
                                          QStringLiteral("720"), QStringLiteral("480"), QStringLiteral("audio")};
    if (!qualities.contains(c.quality)) c.quality = d.quality;
    if (c.format != QLatin1String("mkv") && c.format != QLatin1String("mp4")) c.format = d.format;
    if (c.sponsors != QLatin1String("keep") && c.sponsors != QLatin1String("chapters") && c.sponsors != QLatin1String("cut"))
        c.sponsors = d.sponsors;
    return c;
}

int Channel::count(Status s) const
{
    int n = 0;
    for (const Video& v : videos) n += v.status == s;
    return n;
}

int Channel::chosenCount() const
{
    int n = 0;
    for (const Video& v : videos) n += v.chosen;
    return n;
}

int Channel::toDownload() const
{
    int n = 0;
    for (const Video& v : videos) n += v.chosen && v.status != Status::Done && v.status != Status::Unavailable;
    return n;
}

qint64 Channel::bytesToDownload() const
{
    qint64 n = 0;
    for (const Video& v : videos)
        if (v.chosen && v.status != Status::Done && v.status != Status::Unavailable) n += v.bytes;
    return n;
}

Video* Channel::find(const QString& videoId)
{
    for (Video& v : videos)
        if (v.id == videoId) return &v;
    return nullptr;
}

QJsonObject Channel::toJson() const
{
    QJsonObject o;
    o[QLatin1String("id")] = id;
    o[QLatin1String("name")] = name;
    o[QLatin1String("handle")] = handle;
    o[QLatin1String("url")] = url;
    o[QLatin1String("options")] = options.toJson();
    if (lastChecked.isValid()) o[QLatin1String("last_checked")] = lastChecked.toUTC().toString(Qt::ISODate);
    QJsonArray vs;
    for (const Video& v : videos) {
        QJsonObject x;
        x[QLatin1String("id")] = v.id;
        x[QLatin1String("title")] = v.title;
        x[QLatin1String("uploaded")] = v.uploaded.toString(Qt::ISODate);
        x[QLatin1String("seconds")] = v.seconds;
        x[QLatin1String("kind")] = kindKey(v.kind);
        x[QLatin1String("bytes")] = double(v.bytes);
        x[QLatin1String("chosen")] = v.chosen;
        x[QLatin1String("status")] = statusKey(v.status);
        if (!v.note.isEmpty()) x[QLatin1String("note")] = v.note;
        if (!v.file.isEmpty()) x[QLatin1String("file")] = v.file;
        vs.append(x);
    }
    o[QLatin1String("videos")] = vs;
    return o;
}

Channel Channel::fromJson(const QJsonObject& o, const ChannelOptions& defaults)
{
    Channel c;
    c.id = o.value(QLatin1String("id")).toString();
    c.name = o.value(QLatin1String("name")).toString();
    c.handle = o.value(QLatin1String("handle")).toString();
    c.url = o.value(QLatin1String("url")).toString();
    c.options = ChannelOptions::fromJson(o.value(QLatin1String("options")).toObject(), defaults);
    c.lastChecked = QDateTime::fromString(o.value(QLatin1String("last_checked")).toString(), Qt::ISODate);
    for (const QJsonValue& xv : o.value(QLatin1String("videos")).toArray()) {
        const QJsonObject x = xv.toObject();
        Video v;
        v.id = x.value(QLatin1String("id")).toString();
        if (v.id.isEmpty()) continue;
        v.title = x.value(QLatin1String("title")).toString();
        v.uploaded = QDate::fromString(x.value(QLatin1String("uploaded")).toString(), Qt::ISODate);
        v.seconds = x.value(QLatin1String("seconds")).toInt();
        v.kind = kindFromKey(x.value(QLatin1String("kind")).toString());
        v.bytes = qint64(x.value(QLatin1String("bytes")).toDouble());
        v.chosen = x.value(QLatin1String("chosen")).toBool();
        v.status = statusFromKey(x.value(QLatin1String("status")).toString());
        v.note = x.value(QLatin1String("note")).toString();
        v.file = x.value(QLatin1String("file")).toString();
        c.videos << v;
    }
    return c;
}

qint64 estimateBytes(int seconds, const QString& quality)
{
    double bps = 520000;   // 1080p, bytes per second
    if (quality == QLatin1String("best") || quality == QLatin1String("2160")) bps = 2100000;
    else if (quality == QLatin1String("1440")) bps = 1100000;
    else if (quality == QLatin1String("720")) bps = 260000;
    else if (quality == QLatin1String("480")) bps = 140000;
    else if (quality == QLatin1String("audio")) bps = 16000;
    return qint64(qMax(0, seconds) * bps);
}

QString channelUrl(const QString& pasted)
{
    QString t = pasted.trimmed();
    if (t.isEmpty()) return {};
    static const QRegularExpression bareHandle(QStringLiteral("^@[A-Za-z0-9._-]{3,30}$"));
    if (bareHandle.match(t).hasMatch()) return QStringLiteral("https://www.youtube.com/") + t;
    if (!t.contains(QLatin1String("://"))) t.prepend(QStringLiteral("https://"));
    const QUrl u(t);
    const QString host = u.host().toLower();
    if (host != QLatin1String("youtube.com") && !host.endsWith(QLatin1String(".youtube.com"))) return {};
    const QStringList parts = u.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) return {};
    const QString first = parts.first();
    static const QRegularExpression handle(QStringLiteral("^@[A-Za-z0-9._%-]{1,100}$"));
    static const QRegularExpression channelId(QStringLiteral("^UC[A-Za-z0-9_-]{22}$"));
    if (handle.match(first).hasMatch()) return QStringLiteral("https://www.youtube.com/") + first;
    if (parts.size() >= 2) {
        if (first == QLatin1String("channel") && channelId.match(parts.at(1)).hasMatch())
            return QStringLiteral("https://www.youtube.com/channel/") + parts.at(1);
        if (first == QLatin1String("c") || first == QLatin1String("user"))
            return QStringLiteral("https://www.youtube.com/%1/%2").arg(first, parts.at(1));
    }
    return {};
}

QString channelLabel(const QString& url)
{
    const QStringList parts = QUrl(url).path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return parts.isEmpty() ? QString() : parts.last();
}

}  // namespace core
