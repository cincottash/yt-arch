#include "Library.h"

#include "Naming.h"
#include "Nfo.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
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
    case Status::Deleted: return QStringLiteral("deleted");
    default: return QStringLiteral("none");   // waiting and downloading aren't kept between runs
    }
}

Status statusFromKey(const QString& key)
{
    if (key == QLatin1String("done")) return Status::Done;
    if (key == QLatin1String("failed")) return Status::Failed;
    if (key == QLatin1String("unavailable")) return Status::Unavailable;
    if (key == QLatin1String("deleted")) return Status::Deleted;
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
    o[QLatin1String("naming")] = naming;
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
    str("naming", c.naming);
    if (c.naming != QLatin1String("title") && c.naming != QLatin1String("tv")) c.naming = d.naming;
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
    for (const Video& v : videos) n += v.chosen && options.includes(v.kind);
    return n;
}

int Channel::toDownload() const
{
    int n = 0;
    for (const Video& v : videos)
        n += v.chosen && options.includes(v.kind) && v.status != Status::Done && v.status != Status::Unavailable;
    return n;
}

qint64 Channel::bytesToDownload() const
{
    qint64 n = 0;
    for (const Video& v : videos)
        if (v.chosen && options.includes(v.kind) && v.status != Status::Done && v.status != Status::Unavailable) n += v.bytes;
    return n;
}

int Channel::leftOut(Kind k) const
{
    if (options.includes(k)) return 0;
    int n = 0;
    for (const Video& v : videos) n += v.kind == k;
    return n;
}

int setIncluded(Channel& c, const QStringList& kinds)
{
    const ChannelOptions before = c.options;
    c.options.newKinds = kinds;
    int n = 0;
    for (Video& v : c.videos) {
        const bool was = before.includes(v.kind), now = c.options.includes(v.kind);
        if (was == now || v.status == Status::Done || v.status == Status::Waiting || v.status == Status::Downloading) continue;
        bool chosen = v.chosen;
        if (now && (v.status == Status::None || v.status == Status::Failed)) chosen = true;
        else if (!now) chosen = false;
        if (chosen != v.chosen) {
            v.chosen = chosen;
            ++n;
        }
    }
    return n;
}

bool clearStatus(Video& v)
{
    if (v.status != Status::Failed && v.status != Status::Unavailable && v.status != Status::Deleted) return false;
    v.status = Status::None;
    v.note.clear();
    return true;
}

Video* Channel::find(const QString& videoId)
{
    for (Video& v : videos)
        if (v.id == videoId) return &v;
    return nullptr;
}

QString Channel::folder() const
{
    if (options.folder.isEmpty()) return {};
    return QDir(options.folder).filePath(naming::safeName(name.isEmpty() ? channelLabel(url) : name, 80));
}

MergeResult mergeUploads(Channel& c, const QList<Video>& uploads, bool markNew)
{
    MergeResult r;
    QHash<QString, Video> known;
    for (const Video& v : c.videos) known.insert(v.id, v);
    QList<Video> merged;
    for (Video v : uploads) {
        if (known.contains(v.id)) {
            Video k = known.take(v.id);
            if (!v.title.isEmpty()) k.title = v.title;   // titles change; what the app knows about the video stays
            if (!k.uploaded.isValid() || (k.status != Status::Done && v.uploaded.isValid())) k.uploaded = v.uploaded;
            if (k.seconds == 0) k.seconds = v.seconds;
            k.isNew = false;
            merged << k;
        } else {
            v.isNew = markNew;
            if (v.bytes <= 0) v.bytes = estimateBytes(v.seconds, c.options.quality);
            v.chosen = c.options.newKinds.contains(kindKey(v.kind));
            ++r.added;
            r.chosen += v.chosen;
            merged << v;
        }
    }
    for (const Video& gone : std::as_const(known)) merged << gone;   // gone from YouTube: kept in the list
    std::stable_sort(merged.begin(), merged.end(), [](const Video& a, const Video& b) { return a.uploaded > b.uploaded; });
    c.videos = merged;
    return r;
}

int findExisting(Channel& c)
{
    const QString dir = c.folder();
    if (dir.isEmpty() || !QFileInfo(dir).isDir()) return 0;
    static const QStringList kVideoExts = {QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("webm"),
                                           QStringLiteral("m4a"), QStringLiteral("mp3"), QStringLiteral("opus"),
                                           QStringLiteral("mov"), QStringLiteral("avi")};
    static const QRegularExpression idInName(QStringLiteral("\\[([A-Za-z0-9_-]{11})\\]"));
    QHash<QString, QString> found;   // id -> file
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        if (!kVideoExts.contains(fi.suffix().toLower())) continue;
        QRegularExpressionMatchIterator all = idInName.globalMatch(fi.completeBaseName());
        QString id;
        while (all.hasNext()) id = all.next().captured(1);   // the last [id] in the name
        // A file named by its title only: its .nfo tells the id.
        if (id.isEmpty()) id = nfo::youtubeIdOf(fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".nfo")));
        if (!id.isEmpty()) found.insert(id, fi.absoluteFilePath());
    }
    int changed = 0;
    for (Video& v : c.videos) {
        const auto f = found.constFind(v.id);
        if (f == found.cend()) continue;
        if (v.status != Status::Done || v.file != *f) {
            v.status = Status::Done;
            v.file = *f;
            v.note.clear();
            v.chosen = true;
            v.bytes = QFileInfo(*f).size();
            ++changed;
        }
    }
    return changed;
}

int findMissing(Channel& c)
{
    // The library folder itself out of reach (a drive unplugged, a share offline) isn't a deletion: nothing changes.
    const QString root = c.options.folder;
    if (root.isEmpty() || !QFileInfo(root).isDir()) return 0;
    int n = 0;
    for (Video& v : c.videos) {
        if (v.status != Status::Done) continue;
        if (!v.file.isEmpty() && QFileInfo::exists(v.file)) continue;
        v.note = v.file.isEmpty() ? QStringLiteral("Deleted from the library folder. Tick it to download it again.")
                                  : QStringLiteral("Deleted from the library folder (it was %1). Tick it to download it again.")
                                        .arg(QDir::toNativeSeparators(v.file));
        v.status = Status::Deleted;
        v.chosen = false;
        v.file.clear();
        ++n;
    }
    return n;
}

void applyOutcome(Channel& c, const QString& videoId, const Outcome& o)
{
    Video* v = c.find(videoId);
    if (!v) return;
    switch (o.code) {
    case Outcome::Ok:
        v->status = Status::Done;
        v->note.clear();
        if (!o.file.isEmpty()) v->file = o.file;
        if (!o.title.isEmpty()) v->title = o.title;
        if (o.uploaded.isValid()) v->uploaded = o.uploaded;
        if (o.seconds > 0) v->seconds = o.seconds;
        if (o.bytes > 0) v->bytes = o.bytes;
        break;
    case Outcome::Unavailable:
        v->status = Status::Unavailable;
        v->note = o.error;
        break;
    default:
        v->status = Status::Failed;
        v->note = o.error;
    }
}

QStringList keepNewest(Channel& c)
{
    QStringList deleted;
    const int keep = c.options.keepNewest;
    if (keep <= 0) return deleted;
    QList<Video*> done;
    for (Video& v : c.videos)
        if (v.status == Status::Done && !v.file.isEmpty()) done << &v;
    std::stable_sort(done.begin(), done.end(), [](const Video* a, const Video* b) { return a->uploaded > b->uploaded; });
    const QString root = QDir::cleanPath(c.folder());
    for (int i = keep; i < done.size(); ++i) {
        Video* v = done.at(i);
        const QFileInfo fi(v->file);
        // Only files inside the channel's own folder, and only this video's: named with its id, or (named by the
        // title only) with its id in the .nfo beside it.
        if (root.isEmpty() || !QDir::cleanPath(fi.absoluteFilePath()).startsWith(root + QLatin1Char('/'))) continue;
        const QString base = fi.completeBaseName();
        const QDir dir = fi.absoluteDir();
        if (!base.contains(QLatin1Char('[') + v->id + QLatin1Char(']')) && nfo::youtubeIdOf(dir.filePath(base + QStringLiteral(".nfo"))) != v->id)
            continue;
        // Its files: "<base>.mkv", "<base>.nfo", "<base>.en.srt", "<base>-thumb.jpg"; never "<base> (2024-06-12).mkv",
        // which is another video of the same title.
        for (const QFileInfo& sib : dir.entryInfoList(QDir::Files)) {
            if (!sib.fileName().startsWith(base)) continue;
            const QString rest = sib.fileName().mid(base.size());
            if (rest.startsWith(QLatin1Char('.')) || rest.startsWith(QLatin1String("-thumb."))) QFile::remove(sib.absoluteFilePath());
        }
        // A video in a folder of its own (title naming): its poster goes too, and the folder once it's empty.
        if (dir.dirName() == base && QDir::cleanPath(dir.absolutePath()) != root) {
            QFile::remove(dir.filePath(QStringLiteral("poster.jpg")));
            QDir(dir.absolutePath()).rmdir(dir.absolutePath());
        }
        deleted << v->title;
        v->status = Status::None;
        v->chosen = false;
        v->file.clear();
        v->note = QStringLiteral("Deleted to keep only the newest %1 videos.").arg(keep);
    }
    return deleted;
}

QJsonObject Channel::toJson() const
{
    QJsonObject o;
    o[QLatin1String("id")] = id;
    o[QLatin1String("name")] = name;
    o[QLatin1String("handle")] = handle;
    o[QLatin1String("url")] = url;
    o[QLatin1String("description")] = description;
    o[QLatin1String("avatar_url")] = avatarUrl;
    o[QLatin1String("banner_url")] = bannerUrl;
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
    c.description = o.value(QLatin1String("description")).toString();
    c.avatarUrl = o.value(QLatin1String("avatar_url")).toString();
    c.bannerUrl = o.value(QLatin1String("banner_url")).toString();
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

QList<Channel> loadChannels(const QString& path, const ChannelOptions& defaults)
{
    QList<Channel> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue& v : root.value(QLatin1String("channels")).toArray()) {
        Channel c = Channel::fromJson(v.toObject(), defaults);
        if (!c.id.isEmpty()) out << c;
    }
    return out;
}

bool saveChannels(const QString& path, const QList<Channel>& channels)
{
    QJsonArray list;
    for (const Channel& c : channels) list.append(c.toJson());
    QJsonObject root;
    root[QLatin1String("version")] = 1;
    root[QLatin1String("channels")] = list;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return f.commit();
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
