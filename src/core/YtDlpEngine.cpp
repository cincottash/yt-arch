#include "YtDlpEngine.h"

#include "Naming.h"
#include "Nfo.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>

namespace core {

namespace {

const QString kProgressTag = QStringLiteral("[yta]");
const QString kFileTag = QStringLiteral("[yta-file] ");

QString escapeTemplate(QString s) { return s.replace(QLatin1Char('%'), QStringLiteral("%%")); }

QDate dateOf(const QJsonObject& o)
{
    QDate d = QDate::fromString(o.value(QLatin1String("upload_date")).toString(), QStringLiteral("yyyyMMdd"));
    if (!d.isValid()) {
        const QJsonValue ts = o.value(QLatin1String("timestamp"));
        if (ts.isDouble()) d = QDateTime::fromSecsSinceEpoch(qint64(ts.toDouble())).date();
    }
    return d;
}

// The last "ERROR: ..." of yt-dlp, without its "[youtube] <id>: " prefix.
QString lastError(const QStringList& lines)
{
    for (int i = int(lines.size()) - 1; i >= 0; --i) {
        QString l = lines.at(i).trimmed();
        if (!l.startsWith(QLatin1String("ERROR:"))) continue;
        l = l.mid(6).trimmed();
        static const QRegularExpression prefix(QStringLiteral("^\\[[^\\]]+\\]\\s*[A-Za-z0-9_-]*:\\s*"));
        l.remove(prefix);
        return l;
    }
    for (int i = int(lines.size()) - 1; i >= 0; --i)
        if (!lines.at(i).trimmed().isEmpty()) return lines.at(i).trimmed();
    return {};
}

}  // namespace

struct YtDlpEngine::Listing {
    QString base;
    QList<QPair<QString, Kind>> tabs;
    int next = 0;
    Channel channel;
    int ok = 0;
    QString firstError;
    std::function<void(bool, const Channel&, const QString&)> done;
};

YtDlpEngine::YtDlpEngine(QObject* parent) : Engine(parent) {}

YtDlpEngine::~YtDlpEngine()
{
    cancelAll();
    const QList<QProcess*> details = m_detailProcs;   // the Shorts' details being looked up
    m_detailProcs.clear();
    for (QProcess* p : details) {
        p->disconnect(this);
        killTree(p, true);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Details of videos the listing doesn't give (Shorts: no length, no date)

QStringList YtDlpEngine::detailsArgs(const QStringList& videoIds, const EngineOptions& o)
{
    // Only the page's details are needed, not the formats: the player's scripts are skipped (a little quicker), and a
    // video without formats isn't an error.
    QStringList a = {QStringLiteral("--skip-download"), QStringLiteral("--no-warnings"), QStringLiteral("--ignore-errors"),
                     QStringLiteral("--ignore-no-formats-error"), QStringLiteral("--no-playlist"),
                     QStringLiteral("--extractor-args"), QStringLiteral("youtube:player_skip=js,configs;player_client=web"),
                     QStringLiteral("--print"), QStringLiteral("[yta-info] %(id)s %(duration)s %(upload_date)s")};
    if (o.cookiesBrowser != QLatin1String("none") && !o.cookiesBrowser.isEmpty())
        a << QStringLiteral("--cookies-from-browser") << o.cookiesBrowser;
    for (const QString& id : videoIds) a << QStringLiteral("https://www.youtube.com/watch?v=") + id;
    return a;
}

bool YtDlpEngine::parseDetails(const QString& line, QString* id, int* seconds, QDate* uploaded)
{
    static const QString tag = QStringLiteral("[yta-info] ");
    if (!line.startsWith(tag)) return false;
    const QStringList p = line.mid(tag.size()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (p.size() < 3) return false;
    *id = p.at(0);
    bool ok = false;
    const double s = p.at(1).toDouble(&ok);
    *seconds = ok ? int(s + 0.5) : 0;
    *uploaded = QDate::fromString(p.at(2), QStringLiteral("yyyyMMdd"));
    return !id->isEmpty();
}

void YtDlpEngine::fetchDetails(const QString& channelId, const QStringList& videoIds)
{
    if (m_details.contains(channelId)) return;   // already on it
    if (videoIds.isEmpty()) {
        emit detailsDone(channelId, 0);
        return;
    }
    auto run = std::make_shared<DetailsRun>();
    run->channelId = channelId;
    run->pending = videoIds;
    m_details.insert(channelId, run);
    for (int i = 0; i < kDetailsRuns && !run->pending.isEmpty(); ++i) nextDetails(run);
}

void YtDlpEngine::nextDetails(const std::shared_ptr<DetailsRun>& run)
{
    const QStringList chunk = run->pending.mid(0, kDetailsChunk);
    run->pending = run->pending.mid(kDetailsChunk);
    QProcess* p = newProcess();
    p->setArguments(detailsArgs(chunk, m_options));
    ++run->running;
    m_detailProcs << p;
    auto buf = std::make_shared<QByteArray>();
    auto readLines = [this, p, run, buf](bool all) {
        *buf += p->readAllStandardOutput();
        int nl;
        while ((nl = int(buf->indexOf('\n'))) >= 0 || (all && !buf->isEmpty())) {
            const QString line = QString::fromUtf8(nl >= 0 ? buf->left(nl) : *buf).trimmed();
            if (nl >= 0) buf->remove(0, nl + 1);
            else buf->clear();
            QString id;
            int seconds = 0;
            QDate date;
            if (parseDetails(line, &id, &seconds, &date) && (seconds > 0 || date.isValid())) {
                ++run->found;
                emit detailsFound(run->channelId, id, seconds, date);
            }
        }
    };
    connect(p, &QProcess::readyReadStandardOutput, this, [readLines] { readLines(false); });
    auto ended = std::make_shared<bool>(false);
    auto finish = [this, p, run, readLines, ended] {
        if (*ended) return;
        *ended = true;
        readLines(true);
        m_detailProcs.removeAll(p);
        p->deleteLater();
        --run->running;
        if (!run->pending.isEmpty()) {
            nextDetails(run);
        } else if (run->running == 0) {
            m_details.remove(run->channelId);
            emit detailsDone(run->channelId, run->found);
        }
    };
    connect(p, &QProcess::finished, this, finish);
    connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) finish(); });
    p->start();
}

QProcess* YtDlpEngine::newProcess()
{
    auto* p = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QStringList path;
    if (!m_tools.denoDir.isEmpty()) path << QDir::toNativeSeparators(m_tools.denoDir);   // yt-dlp finds Deno on PATH
    if (!m_tools.ffmpegDir.isEmpty()) path << QDir::toNativeSeparators(m_tools.ffmpegDir);
    path << env.value(QStringLiteral("PATH"));
    env.insert(QStringLiteral("PATH"), path.join(QDir::listSeparator()));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));          // titles in any language, both ways
    env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
    p->setProcessEnvironment(env);
    p->setProgram(m_tools.ytdlp);
    return p;
}

// ---------------------------------------------------------------------------------------------------------------
// Listing a channel

QStringList YtDlpEngine::listingArgs(const QString& tabUrl, const EngineOptions& o)
{
    QStringList a = {QStringLiteral("--flat-playlist"), QStringLiteral("-J"), QStringLiteral("--no-warnings"),
                     QStringLiteral("--extractor-args"), QStringLiteral("youtubetab:approximate_date")};
    if (o.cookiesBrowser != QLatin1String("none") && !o.cookiesBrowser.isEmpty())
        a << QStringLiteral("--cookies-from-browser") << o.cookiesBrowser;
    a << tabUrl;
    return a;
}

bool YtDlpEngine::parseListing(const QByteArray& json, Kind kind, Channel* c, QString* error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("yt-dlp's answer couldn't be read (%1).").arg(pe.errorString());
        return false;
    }
    const QJsonObject o = doc.object();
    auto str = [&](const char* k) { return o.value(QLatin1String(k)).toString(); };
    if (c->id.isEmpty()) c->id = str("channel_id");
    if (c->name.isEmpty()) c->name = !str("channel").isEmpty() ? str("channel") : str("uploader");
    if (c->handle.isEmpty() && str("uploader_id").startsWith(QLatin1Char('@'))) c->handle = str("uploader_id");
    if (c->description.isEmpty()) c->description = str("description");
    for (const QJsonValue& tv : o.value(QLatin1String("thumbnails")).toArray()) {
        const QJsonObject t = tv.toObject();
        const QString id = t.value(QLatin1String("id")).toString();
        const QString url = t.value(QLatin1String("url")).toString();
        if (id == QLatin1String("avatar_uncropped")) c->avatarUrl = url;
        else if (id == QLatin1String("banner_uncropped")) c->bannerUrl = url;
    }
    for (const QJsonValue& ev : o.value(QLatin1String("entries")).toArray()) {
        const QJsonObject e = ev.toObject();
        const QString id = e.value(QLatin1String("id")).toString();
        if (id.size() != 11) continue;   // a nested tab or playlist, not a video
        const QString live = e.value(QLatin1String("live_status")).toString();
        if (live == QLatin1String("is_upcoming") || live == QLatin1String("is_live")) continue;   // not downloadable yet
        Video v;
        v.id = id;
        v.title = e.value(QLatin1String("title")).toString();
        v.uploaded = dateOf(e);
        v.seconds = int(e.value(QLatin1String("duration")).toDouble());
        v.kind = kind;
        c->videos << v;
    }
    return true;
}

void YtDlpEngine::list(const QString& baseUrl, std::function<void(bool, const Channel&, const QString&)> done)
{
    auto l = std::make_shared<Listing>();
    l->base = baseUrl;
    l->tabs = {{QStringLiteral("/videos"), Kind::Video}, {QStringLiteral("/shorts"), Kind::Short}, {QStringLiteral("/streams"), Kind::Stream}};
    l->channel.url = baseUrl;
    l->done = std::move(done);
    listNext(l);
}

void YtDlpEngine::listNext(std::shared_ptr<Listing> l)
{
    if (l->next >= l->tabs.size()) {
        if (l->ok == 0 || l->channel.id.isEmpty()) {
            l->done(false, l->channel, l->firstError.isEmpty() ? QStringLiteral("YouTube listed nothing for this channel.") : l->firstError);
            return;
        }
        std::stable_sort(l->channel.videos.begin(), l->channel.videos.end(),
                         [](const Video& a, const Video& b) { return a.uploaded > b.uploaded; });
        l->done(true, l->channel, QString());
        return;
    }
    const QString tab = l->tabs.at(l->next).first;
    const Kind kind = l->tabs.at(l->next).second;
    ++l->next;
    QProcess* p = newProcess();
    p->setArguments(listingArgs(l->base + tab, m_options));
    m_listings << p;
    emit detail(QStringLiteral("Listing %1…").arg(l->base + tab));
    connect(p, &QProcess::finished, this, [this, p, l, kind](int code, QProcess::ExitStatus) {
        m_listings.removeAll(p);
        const QByteArray out = p->readAllStandardOutput();
        const QStringList err = QString::fromUtf8(p->readAllStandardError()).split(QLatin1Char('\n'));
        p->deleteLater();
        QString why;
        if (code == 0 && parseListing(out, kind, &l->channel, &why)) {
            ++l->ok;
        } else {
            const QString e = why.isEmpty() ? lastError(err) : why;
            // A channel without Shorts or Live tabs: nothing to list there. Anything else is worth reporting.
            if (!e.contains(QLatin1String("does not have a"), Qt::CaseInsensitive) && l->firstError.isEmpty()) {
                QString note;
                classify(e, &note);
                l->firstError = note.isEmpty() ? e : note;
            }
        }
        listNext(l);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, l](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_listings.removeAll(p);
        p->deleteLater();
        l->next = int(l->tabs.size());
        l->ok = 0;
        l->firstError = QStringLiteral("yt-dlp couldn't be started. Settings, Download Tools can fetch it again.");
        listNext(l);
    });
    p->start();
}

void YtDlpEngine::lookUp(const QString& url)
{
    list(url, [this, url](bool ok, const Channel& c, const QString& err) {
        if (ok) emit lookedUp(url, c);
        else emit lookUpFailed(url, err);
    });
}

void YtDlpEngine::check(const Channel& known)
{
    const QString id = known.id;
    const QString base = known.url.isEmpty() ? QStringLiteral("https://www.youtube.com/channel/") + id : known.url;
    list(base, [this, id](bool ok, const Channel& c, const QString& err) {
        if (ok) emit checked(id, c);
        else emit checkFailed(id, err);
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Downloading

QString YtDlpEngine::formatFor(const QString& quality, const QString& format)
{
    if (quality == QLatin1String("audio")) return QStringLiteral("ba[ext=m4a]/ba/b");
    const QString h = (quality == QLatin1String("best") || quality.isEmpty()) ? QString()
                                                                               : QStringLiteral("[height<=%1]").arg(quality);
    if (format == QLatin1String("mp4"))   // H.264 and AAC first: they play on nearly every device without converting
        return QStringLiteral("bv*%1[vcodec^=avc1]+ba[ext=m4a]/bv*%1[ext=mp4]+ba[ext=m4a]/b%1[ext=mp4]/bv*%1+ba/b%1/bv*+ba/b").arg(h);
    return QStringLiteral("bv*%1+ba/b%1/bv*+ba/b").arg(h);
}

QString YtDlpEngine::outputTemplate(const Job& job)
{
    // Dates come from the real upload date, which yt-dlp knows once it has read the video's page (the channel's
    // list only has an approximate one).
    const QString show = naming::safeName(job.channelName, 80);
    const QString folder = escapeTemplate(QDir::fromNativeSeparators(job.showFolder));
    if (job.options.naming != QLatin1String("tv")) {
        // Each video in a folder of its own, as Jellyfin keeps movies: its pictures can't be taken for the channel's
        // (poster.jpg, fanart.jpg beside them) or for each other's (2026-12-20). 90 bytes of title in both, so the
        // whole path stays under Windows' 260 characters where long paths aren't switched on.
        QString name = QStringLiteral("%(title).90B");
        if (job.addDate) name += QStringLiteral(" (%(upload_date>%Y-%m-%d)s)");
        if (job.addId) name += QStringLiteral(" [%(id)s]");
        return folder + QLatin1Char('/') + name + QLatin1Char('/') + name + QStringLiteral(".%(ext)s");
    }
    // The place on the day ("00" here) is settled after the download (settleEpisode), from the real upload date: the
    // channel's list only knows "11 years ago" for old videos, and 59 of them seemed to share one day (2026-12-20).
    // The [id] keeps two downloads of the same day and title apart until then.
    return QStringLiteral("%1/Season %(upload_date>%Y)s/%2 - S%(upload_date>%Y)sE%(upload_date>%m%d)s00 - %(title).120B [%(id)s].%(ext)s")
        .arg(folder, escapeTemplate(show));
}

int YtDlpEngine::settleEpisode(QString* videoFile, const QString& videoId)
{
    const QFileInfo fi(*videoFile);
    const QString base = fi.completeBaseName();
    static const QRegularExpression re(QStringLiteral("^(.* - S\\d{4}E\\d{4})(\\d{2})( - .*)$"));
    const QRegularExpressionMatch m = re.match(base);
    if (!m.hasMatch()) return 1;
    const QString prefix = m.captured(1);
    QString rest = m.captured(3);
    const QString idTag = QStringLiteral(" [%1]").arg(videoId);
    if (rest.endsWith(idTag)) rest.chop(idTag.size());
    // The places other episodes of that day already have.
    const QDir dir = fi.absoluteDir();
    static const QStringList kVideo = {QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("m4a")};
    QSet<int> used;
    for (const QFileInfo& o : dir.entryInfoList(QDir::Files)) {
        if (o.completeBaseName() == base || !kVideo.contains(o.suffix().toLower())) continue;
        const QRegularExpressionMatch om = re.match(o.completeBaseName());
        if (om.hasMatch() && om.captured(1) == prefix && om.captured(2) != QLatin1String("00")) used.insert(om.captured(2).toInt());
    }
    int place = 1;
    while (used.contains(place) && place < 99) ++place;
    const QString newBase = QStringLiteral("%1%2%3").arg(prefix).arg(place, 2, 10, QLatin1Char('0')).arg(rest);
    if (newBase == base) return place;
    // The video and its own files ("<base>.nfo", "<base>.en.srt", "<base>-thumb.jpg") move to the new name.
    for (const QFileInfo& sib : dir.entryInfoList(QDir::Files)) {
        if (!sib.fileName().startsWith(base)) continue;
        const QString tail = sib.fileName().mid(base.size());
        if (!tail.startsWith(QLatin1Char('.')) && !tail.startsWith(QLatin1String("-thumb."))) continue;
        const QString to = dir.filePath(newBase + tail);
        if (QFileInfo::exists(to) || !QFile::rename(sib.absoluteFilePath(), to)) continue;
        if (sib.absoluteFilePath() == fi.absoluteFilePath()) *videoFile = QDir::fromNativeSeparators(to);
    }
    return place;
}

QStringList YtDlpEngine::downloadArgs(const Job& job, const EngineOptions& o, const QString& ffmpegDir, const QString& infoDir,
                                      qint64 limitBytesPerSecond)
{
    const ChannelOptions& c = job.options;
    const QString out = outputTemplate(job);
    // The thumbnail: "<file>-thumb.jpg" beside an episode (TV naming); with title naming it is the poster of the
    // video's own folder.
    QString thumb = out;
    if (job.options.naming == QLatin1String("tv")) thumb.replace(QStringLiteral(".%(ext)s"), QStringLiteral("-thumb.%(ext)s"));
    else thumb = out.left(out.lastIndexOf(QLatin1Char('/'))) + QStringLiteral("/poster.%(ext)s");
    QStringList a = {
        QStringLiteral("--newline"), QStringLiteral("--no-colors"), QStringLiteral("--progress"), QStringLiteral("--no-simulate"),
        QStringLiteral("--progress-template"), QStringLiteral("download:[yta] %(progress.downloaded_bytes)s %(progress.total_bytes)s %(progress.total_bytes_estimate)s"),
        // As JSON ("j"): the plain form drops characters the console can't show, such as the full-width ＂ that
        // --windows-filenames puts for a title's ", and the file wasn't found (2026-12-20).
        QStringLiteral("--print"), QStringLiteral("after_move:[yta-file] %(filepath)j"),
        QStringLiteral("--no-playlist"), QStringLiteral("--continue"), QStringLiteral("--windows-filenames"),
        QStringLiteral("--retries"), QStringLiteral("10"), QStringLiteral("--fragment-retries"), QStringLiteral("10"),
        QStringLiteral("--socket-timeout"), QStringLiteral("30"), QStringLiteral("--no-mtime"),
        QStringLiteral("-f"), formatFor(c.quality, c.format),
        QStringLiteral("-o"), out,
        QStringLiteral("--write-info-json"), QStringLiteral("-o"), QStringLiteral("infojson:%1/%(id)s").arg(escapeTemplate(QDir::fromNativeSeparators(infoDir))),
        QStringLiteral("--embed-metadata")};
    if (c.quality == QLatin1String("audio")) a << QStringLiteral("-x") << QStringLiteral("--audio-format") << QStringLiteral("m4a");
    else a << QStringLiteral("--merge-output-format") << (c.format == QLatin1String("mp4") ? QStringLiteral("mp4") : QStringLiteral("mkv"));
    if (!ffmpegDir.isEmpty()) a << QStringLiteral("--ffmpeg-location") << QDir::toNativeSeparators(ffmpegDir);
    if (o.saveArt)
        a << QStringLiteral("--write-thumbnail") << QStringLiteral("--convert-thumbnails") << QStringLiteral("jpg")
          << QStringLiteral("-o") << QStringLiteral("thumbnail:") + thumb;
    if (o.embedChapters) a << QStringLiteral("--embed-chapters");
    if (c.subtitles != QLatin1String("none") && !c.subtitles.isEmpty()) {
        // Exact languages only: a pattern like "en.*" also matches YouTube's machine translations into dozens of
        // languages ("en-de"...), and fetching them all made YouTube answer 429 Too Many Requests (2026-12-20).
        if (c.subtitles == QLatin1String("all")) {   // the channel's own subtitles in every language, no translations
            a << QStringLiteral("--write-subs") << QStringLiteral("--sub-langs") << QStringLiteral("all,-live_chat");
        } else {
            a << QStringLiteral("--write-subs") << QStringLiteral("--write-auto-subs") << QStringLiteral("--sub-langs")
              << QStringLiteral("%1,%1-orig").arg(c.subtitles);
        }
        a << QStringLiteral("--convert-subs") << QStringLiteral("srt") << QStringLiteral("--sleep-subtitles") << QStringLiteral("1");
        if (o.embedSubtitles) a << QStringLiteral("--embed-subs");
        // A subtitle that can't be fetched mustn't fail the whole video: carry on, and judge by the video file.
        a << QStringLiteral("--ignore-errors");
    }
    if (c.sponsors == QLatin1String("chapters")) a << QStringLiteral("--sponsorblock-mark") << QStringLiteral("all");
    else if (c.sponsors == QLatin1String("cut")) a << QStringLiteral("--sponsorblock-remove") << QStringLiteral("sponsor");
    if (o.cookiesBrowser != QLatin1String("none") && !o.cookiesBrowser.isEmpty())
        a << QStringLiteral("--cookies-from-browser") << o.cookiesBrowser;
    if (limitBytesPerSecond > 0) a << QStringLiteral("--limit-rate") << QStringLiteral("%1K").arg(qMax<qint64>(16, limitBytesPerSecond / 1024));
    a << QStringLiteral("https://www.youtube.com/watch?v=") + job.videoId;
    return a;
}

Outcome::Code YtDlpEngine::classify(const QString& error, QString* note)
{
    const QString e = error;
    auto has = [&](const char* s) { return e.contains(QLatin1String(s), Qt::CaseInsensitive); };
    QString n;
    Outcome::Code code = Outcome::Failed;
    if (has("members-only") || has("members only") || has("join this channel")) {
        code = Outcome::Unavailable;
        n = QStringLiteral("For channel members only. A browser signed in as a member (Settings, YouTube Sign-In) can get it.");
    } else if (has("private video")) {
        code = Outcome::Unavailable;
        n = QStringLiteral("A private video.");
    } else if (has("confirm your age") || has("age-restricted") || has("inappropriate for some users")) {
        code = Outcome::Unavailable;
        n = QStringLiteral("Age-restricted: choose a signed-in browser in Settings, YouTube Sign-In, then use Download Again.");
    } else if (has("not a bot")) {
        n = QStringLiteral("YouTube asked to confirm this isn't a bot. Choosing a signed-in browser in Settings, YouTube "
                           "Sign-In usually helps.");
    } else if (has("429") || has("too many requests")) {
        n = QStringLiteral("YouTube is limiting downloads for now (too many requests). It's tried again later.");
    } else if (has("premieres") || has("will begin") || has("live event")) {
        n = QStringLiteral("Not released yet. It's tried again on the next run.");
    } else if (has("video unavailable") || has("has been removed") || has("account associated with this video has been terminated")
               || has("copyright")) {
        code = Outcome::Unavailable;
        n = QStringLiteral("Removed from YouTube or not available in this country.");
    } else if (has("no space left") || has("errno 28")) {
        n = QStringLiteral("The library's drive is full.");
    } else if (has("permission denied") || has("errno 13")) {
        n = QStringLiteral("The library folder can't be written to (permission denied).");
    } else if (has("requested format is not available")) {
        n = QStringLiteral("YouTube has no copy in the chosen quality and format. Another Quality or Format may work.");
    }
    if (note) *note = n.isEmpty() ? e : n;
    return code;
}

QString YtDlpEngine::filePathOf(const QString& printed)
{
    const QString s = printed.trimmed();
    if (s.startsWith(QLatin1Char('"'))) {
        const QJsonArray a = QJsonDocument::fromJson((QLatin1Char('[') + s + QLatin1Char(']')).toUtf8()).array();
        if (!a.isEmpty() && a.first().isString()) return a.first().toString();
    }
    return s;
}

int YtDlpEngine::tidySubtitles(const QString& videoFile)
{
    const QFileInfo fi(videoFile);
    const QString base = fi.completeBaseName();
    const QDir dir = fi.absoluteDir();
    int changed = 0;
    for (const QFileInfo& s : dir.entryInfoList({QStringLiteral("*.srt"), QStringLiteral("*.vtt")}, QDir::Files)) {
        if (!s.fileName().startsWith(base + QLatin1Char('.'))) continue;
        const QString lang = s.fileName().mid(base.size() + 1).section(QLatin1Char('.'), 0, 0);   // "en-orig"
        if (!lang.endsWith(QLatin1String("-orig"))) continue;
        const QString plain = dir.filePath(QStringLiteral("%1.%2.%3").arg(base, lang.chopped(5), s.suffix()));
        if (QFileInfo::exists(plain) ? QFile::remove(s.absoluteFilePath()) : QFile::rename(s.absoluteFilePath(), plain)) ++changed;
    }
    return changed;
}

QString YtDlpEngine::findVideoFile(const QString& folder, const QString& videoId)
{
    if (folder.isEmpty() || videoId.isEmpty()) return {};
    static const QStringList kVideo = {QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("webm"), QStringLiteral("m4a"),
                                       QStringLiteral("mp3"), QStringLiteral("opus"), QStringLiteral("mov")};
    const QString tag = QLatin1Char('[') + videoId + QLatin1Char(']');
    QString best;
    QDateTime newest;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi(it.next());
        if (!kVideo.contains(fi.suffix().toLower()) || !fi.completeBaseName().endsWith(tag)) continue;
        if (best.isEmpty() || fi.lastModified() > newest) {
            best = fi.absoluteFilePath();
            newest = fi.lastModified();
        }
    }
    return best;
}

bool YtDlpEngine::parseProgress(const QString& line, qint64* done, qint64* total)
{
    if (!line.startsWith(kProgressTag)) return false;
    const QStringList parts = line.mid(kProgressTag.size()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() < 3) return false;
    auto num = [](const QString& s) -> qint64 {
        bool ok = false;
        const double d = s.toDouble(&ok);
        return ok ? qint64(d) : -1;
    };
    *done = num(parts.at(0));
    const qint64 t = num(parts.at(1)), est = num(parts.at(2));
    *total = t > 0 ? t : est;
    return *done >= 0;
}

void YtDlpEngine::start(const Job& job)
{
    if (m_runs.contains(job.videoId)) return;
    auto* r = new Run;
    r->job = job;
    r->proc = newProcess();
    QDir().mkpath(m_work);
    QDir().mkpath(job.showFolder);
    const qint64 perProcess = m_options.limitBytesPerSecond > 0 ? m_options.limitBytesPerSecond / (m_runs.size() + 1) : 0;
    r->proc->setArguments(downloadArgs(job, m_options, m_tools.ffmpegDir, m_work, perProcess));
    m_runs.insert(job.videoId, r);
    connect(r->proc, &QProcess::readyReadStandardOutput, this, [this, r] { onOutput(r); });
    connect(r->proc, &QProcess::readyReadStandardError, this, [r] {
        const QStringList lines = QString::fromUtf8(r->proc->readAllStandardError()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        r->errors << lines;
        while (r->errors.size() > 40) r->errors.removeFirst();
    });
    connect(r->proc, &QProcess::finished, this, [this, r](int code, QProcess::ExitStatus) { onDone(r, code); });
    connect(r->proc, &QProcess::errorOccurred, this, [this, r](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        r->errors << QStringLiteral("ERROR: yt-dlp couldn't be started. Settings, Download Tools can fetch it again.");
        onDone(r, -1);
    });
    emit detail(QStringLiteral("yt-dlp %1").arg(r->proc->arguments().join(QLatin1Char(' '))));
    r->proc->start();
}

void YtDlpEngine::onOutput(Run* r)
{
    r->outBuf += r->proc->readAllStandardOutput();
    int nl;
    while ((nl = int(r->outBuf.indexOf('\n'))) >= 0) {
        const QString line = QString::fromUtf8(r->outBuf.left(nl)).trimmed();
        r->outBuf.remove(0, nl + 1);
        qint64 done = 0, total = 0;
        if (parseProgress(line, &done, &total)) {
            if (done < r->lastDone) r->base += qMax(r->lastTotal, r->lastDone);   // the next file (the sound) began
            r->lastDone = done;
            r->lastTotal = qMax<qint64>(total, done);
            emit progress(r->job.videoId, r->base + done, r->base + qMax<qint64>(total, done));
        } else if (line.startsWith(kFileTag)) {
            r->file = filePathOf(line.mid(kFileTag.size()));
        }
    }
}

void YtDlpEngine::onDone(Run* r, int exitCode)
{
    if (!m_runs.contains(r->job.videoId) || m_runs.value(r->job.videoId) != r) return;
    m_runs.remove(r->job.videoId);
    onOutput(r);
    const bool cancelled = r->cancelled;
    const QString id = r->job.videoId;
    Outcome o;
    if (!cancelled) {
        const QString info = QDir(m_work).filePath(id + QStringLiteral(".info.json"));
        // The video file is what counts: with --ignore-errors a missing subtitle ends yt-dlp with exit code 1 even
        // though the video arrived. If the reported path isn't there, the file is looked for by the video's id.
        if (r->file.isEmpty() || !QFileInfo::exists(r->file)) {
            QString found = findVideoFile(r->job.showFolder, id);   // a name with "[id]"
            for (const char* ext : {"mkv", "mp4", "webm", "m4a"})   // the name the app expects (titles without odd characters)
                if (found.isEmpty() && !r->job.target.isEmpty() && QFileInfo::exists(r->job.target + QLatin1Char('.') + QLatin1String(ext)))
                    found = r->job.target + QLatin1Char('.') + QLatin1String(ext);
            if (!found.isEmpty()) {
                if (!r->file.isEmpty()) emit detail(QStringLiteral("yt-dlp named %1, found it as %2.").arg(r->file, found));
                r->file = found;
            }
        }
        if (!r->file.isEmpty() && QFileInfo::exists(r->file)) {
            if (exitCode != 0) {
                const QString err = lastError(r->errors);
                emit detail(QStringLiteral("“%1” arrived, but not everything with it: %2").arg(r->job.title, err));
            }
            o.code = Outcome::Ok;
            o.file = QDir::fromNativeSeparators(r->file);
            int place = r->job.placeOnDay;
            if (r->job.options.naming == QLatin1String("tv")) place = settleEpisode(&o.file, id);
            tidySubtitles(o.file);
            o.bytes = QFileInfo(o.file).size();
            QFile f(info);
            if (f.open(QIODevice::ReadOnly)) {
                const QJsonObject j = QJsonDocument::fromJson(f.readAll()).object();
                f.close();
                o.title = j.value(QLatin1String("title")).toString();
                o.uploaded = dateOf(j);
                o.seconds = int(j.value(QLatin1String("duration")).toDouble());
                if (m_options.writeNfo) nfo::writeEpisode(o.file, j, r->job.channelName, r->job.options.naming, place);
            }
        } else {
            const QString err = lastError(r->errors);
            for (const QString& l : std::as_const(r->errors))
                if (l.contains(QLatin1String("ERROR")) || l.contains(QLatin1String("WARNING"))) emit detail(QStringLiteral("yt-dlp: ") + l.trimmed());
            o.code = classify(err.isEmpty() ? QStringLiteral("yt-dlp stopped (exit code %1).").arg(exitCode) : err, &o.error);
            if (err.contains(QLatin1String("not a bot"), Qt::CaseInsensitive) || err.contains(QLatin1String("429")))
                emit notice(o.error);
        }
        QFile::remove(info);
    }
    r->proc->deleteLater();
    delete r;
    if (!cancelled) emit finished(id, o);
}

void YtDlpEngine::killTree(QProcess* p, bool wait)
{
    if (p->state() == QProcess::NotRunning) return;
#ifdef Q_OS_WIN
    // yt-dlp.exe is a small starter that runs the real program as a child process: end both, or the child keeps
    // downloading.
    QProcess tk;
    tk.start(QStringLiteral("taskkill"), {QStringLiteral("/PID"), QString::number(p->processId()), QStringLiteral("/T"), QStringLiteral("/F")});
    tk.waitForFinished(wait ? 5000 : 2000);
#endif
    p->kill();
    if (wait) p->waitForFinished(3000);
}

void YtDlpEngine::cancel(const QString& videoId)
{
    Run* r = m_runs.value(videoId);
    if (!r) return;
    r->cancelled = true;
    killTree(r->proc, false);
}

void YtDlpEngine::cancelAll()
{
    const QList<Run*> runs = m_runs.values();   // a run that ends while waiting leaves m_runs
    for (Run* r : runs) {
        r->cancelled = true;
        killTree(r->proc, true);   // may finish (and delete) the run: r isn't used after this
    }
    const QList<QProcess*> listings = m_listings;
    m_listings.clear();
    for (QProcess* p : listings) {
        p->disconnect(this);
        killTree(p, true);
    }
}

}  // namespace core
