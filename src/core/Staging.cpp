#include "Staging.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace core {

namespace {

const QStringList& videoExts()
{
    static const QStringList e = {QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("avi"),
                                  QStringLiteral("mov"), QStringLiteral("wmv"), QStringLiteral("ts"), QStringLiteral("m2ts"),
                                  QStringLiteral("webm"), QStringLiteral("mpg"), QStringLiteral("mpeg")};
    return e;
}

const QStringList& subtitleExts()
{
    static const QStringList e = {QStringLiteral("srt"), QStringLiteral("ass"), QStringLiteral("ssa"), QStringLiteral("sub"),
                                  QStringLiteral("idx"), QStringLiteral("vtt")};
    return e;
}

bool isExtra(const QFileInfo& fi)
{
    // Samples and trailers that come with releases (small files with these words, or in such a folder).
    static const QRegularExpression word(QStringLiteral("(?<![A-Za-z])(sample|trailer|featurette|behind the scenes)(?![A-Za-z])"),
                                         QRegularExpression::CaseInsensitiveOption);
    const bool named = word.match(fi.completeBaseName()).hasMatch() || word.match(fi.dir().dirName()).hasMatch();
    return named && fi.size() < 400LL * 1024 * 1024;
}

bool sameVolume(const QString& a, const QString& b)
{
    const QStorageInfo sa(QFileInfo(a).absolutePath()), sb(QFileInfo(b).absolutePath());
    return sa.isValid() && sb.isValid() && sa.rootPath() == sb.rootPath();
}

bool hardLink(const QString& source, const QString& target)
{
#ifdef Q_OS_WIN
    return CreateHardLinkW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(target).utf16()),
                           reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(source).utf16()), nullptr);
#else
    return ::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0;
#endif
}

// A copy in pieces, so progress shows and Stop works; written to "<target>.part" and renamed at the end.
bool copyFile(const QString& source, const QString& target, qint64 doneBefore, qint64 total,
              const std::function<bool(qint64, qint64, const QString&)>& progress, QString* error)
{
    QFile in(source), out(target + QStringLiteral(".part"));
    if (!in.open(QIODevice::ReadOnly)) { *error = in.errorString(); return false; }
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) { *error = out.errorString(); return false; }
    QByteArray buf;
    qint64 done = 0;
    for (;;) {
        buf = in.read(8 * 1024 * 1024);
        if (buf.isEmpty()) break;
        if (out.write(buf) != buf.size()) {
            *error = out.errorString();
            out.close();
            out.remove();
            return false;
        }
        done += buf.size();
        if (progress && !progress(doneBefore + done, total, QFileInfo(source).fileName())) {
            *error = QStringLiteral("Stopped.");
            out.close();
            out.remove();
            return false;
        }
    }
    out.close();
    if (!out.rename(target)) {
        *error = out.errorString();
        out.remove();
        return false;
    }
    return true;
}

}  // namespace

QList<StagedFile> scanStaging(const QString& folder, const std::atomic_bool* stop)
{
    QList<StagedFile> out;
    QHash<QString, QStringList> subsByDir;   // dir -> subtitle files in it
    QList<QFileInfo> videos;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (stop && *stop) return {};
        const QFileInfo fi(it.next());
        const QString ext = fi.suffix().toLower();
        if (videoExts().contains(ext)) {
            if (!isExtra(fi)) videos << fi;
        } else if (subtitleExts().contains(ext)) {
            subsByDir[fi.absolutePath()] << fi.absoluteFilePath();
        }
    }
    const QDir root(folder);
    for (const QFileInfo& v : std::as_const(videos)) {
        StagedFile f;
        f.path = v.absoluteFilePath();
        f.relative = QDir::toNativeSeparators(root.relativeFilePath(f.path));
        f.bytes = v.size();
        // The folder that names it: the top folder inside the staging folder (the torrent's), else its own.
        const QString rel = root.relativeFilePath(f.path);
        const QString top = rel.contains(QLatin1Char('/')) ? rel.section(QLatin1Char('/'), 0, 0) : QString();
        f.release = parseRelease(v.fileName(), top.isEmpty() ? QString() : top);
        // Subtitles: beside it with the same start of the name, or in a "Subs" folder next to it (for a single video
        // in that folder, every subtitle there is its; for several, the ones whose name holds its name).
        const QString base = v.completeBaseName();
        int videosHere = 0;
        for (const QFileInfo& o : std::as_const(videos)) videosHere += o.absolutePath() == v.absolutePath();
        for (const QString& s : subsByDir.value(v.absolutePath()))
            if (QFileInfo(s).completeBaseName().startsWith(base, Qt::CaseInsensitive) || videosHere == 1) f.subtitles << s;
        for (const QString& subsDir : {QStringLiteral("Subs"), QStringLiteral("Subtitles"), QStringLiteral("subs")}) {
            const QString d = QDir(v.absolutePath()).filePath(subsDir);
            for (const QString& s : subsByDir.value(d)) {
                if (videosHere == 1) f.subtitles << s;
                else if (s.contains(base, Qt::CaseInsensitive)) f.subtitles << s;
            }
            // Season packs often have Subs/<episode name>/*.srt
            for (auto si = subsByDir.cbegin(); si != subsByDir.cend(); ++si)
                if (si.key().startsWith(d + QLatin1Char('/')) && QFileInfo(si.key()).fileName().compare(base, Qt::CaseInsensitive) == 0)
                    f.subtitles << si.value();
        }
        f.subtitles.removeDuplicates();
        out << f;
    }
    std::sort(out.begin(), out.end(), [](const StagedFile& a, const StagedFile& b) {
        return a.relative.compare(b.relative, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QJsonObject MediaMatch::toJson() const
{
    return QJsonObject{{QStringLiteral("kind"), kind == Release::Movie ? QStringLiteral("movie") : kind == Release::Episode ? QStringLiteral("series") : QString()},
                       {QStringLiteral("imdb"), imdbId},
                       {QStringLiteral("title"), title},
                       {QStringLiteral("year"), year}};
}

MediaMatch MediaMatch::fromJson(const QJsonObject& o)
{
    MediaMatch m;
    const QString k = o.value(QLatin1String("kind")).toString();
    m.kind = k == QLatin1String("movie") ? Release::Movie : k == QLatin1String("series") ? Release::Episode : Release::Unknown;
    m.imdbId = o.value(QLatin1String("imdb")).toString();
    m.title = o.value(QLatin1String("title")).toString();
    m.year = o.value(QLatin1String("year")).toInt();
    return m;
}

QString jellyfinSafe(const QString& title)
{
    QString s = title;
    static const QRegularExpression digitColon(QStringLiteral("(?<=\\d):(?=\\d)"));
    s.replace(digitColon, QStringLiteral("-"));                 // 3:10 -> 3-10
    static const QRegularExpression colonSpace(QStringLiteral("\\s*:\\s+"));
    s.replace(colonSpace, QStringLiteral(" - "));               // Mission: Impossible -> Mission - Impossible
    s.replace(QLatin1Char(':'), QLatin1Char('-'));
    s.replace(QLatin1Char('/'), QLatin1Char('-'));
    s.replace(QLatin1Char('\\'), QLatin1Char('-'));
    s.replace(QLatin1Char('"'), QLatin1Char('\''));
    static const QRegularExpression bad(QStringLiteral("[<>|?*\\x00-\\x1F]"));
    s.remove(bad);
    s = s.simplified();
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' '))) s.chop(1);
    return s;
}

QString jellyfinPath(const MediaMatch& m, const Release& r, const QString& ext, bool withImdbId)
{
    if (!m.isValid()) return {};
    const QString name = jellyfinSafe(m.title);
    const QString yearPart = m.year > 0 ? QStringLiteral(" (%1)").arg(m.year) : QString();
    const QString idPart = withImdbId && !m.imdbId.isEmpty() ? QStringLiteral(" [imdbid-%1]").arg(m.imdbId) : QString();
    if (m.kind == Release::Movie)
        return QStringLiteral("Movies/%1%2%3/%1%2.%4").arg(name, yearPart, idPart, ext);
    if (r.season < 0 || r.episode < 0) return {};
    QString ep = QStringLiteral("S%1E%2").arg(r.season, 2, 10, QLatin1Char('0')).arg(r.episode, 2, 10, QLatin1Char('0'));
    if (r.lastEpisode > r.episode) ep += QStringLiteral("-E%1").arg(r.lastEpisode, 2, 10, QLatin1Char('0'));
    const QString season = r.season == 0 ? QStringLiteral("Specials") : QStringLiteral("Season %1").arg(r.season, 2, 10, QLatin1Char('0'));
    return QStringLiteral("TV/%1%2%3/%4/%1 %5.%6").arg(name, yearPart, idPart, season, ep, ext);
}

QString subtitleName(const QString& videoBase, const QString& subtitlePath, int n)
{
    const QFileInfo fi(subtitlePath);
    static const QList<QPair<QString, QString>> langs = {
        {QStringLiteral("en"), QStringLiteral("en|eng|english")}, {QStringLiteral("es"), QStringLiteral("es|spa|spanish|espanol|español")},
        {QStringLiteral("fr"), QStringLiteral("fr|fre|fra|french")}, {QStringLiteral("de"), QStringLiteral("de|ger|deu|german")},
        {QStringLiteral("it"), QStringLiteral("it|ita|italian")},     {QStringLiteral("pt"), QStringLiteral("pt|por|portuguese")},
        {QStringLiteral("nl"), QStringLiteral("nl|dut|nld|dutch")},   {QStringLiteral("ja"), QStringLiteral("ja|jpn|japanese")},
        {QStringLiteral("ko"), QStringLiteral("ko|kor|korean")},      {QStringLiteral("zh"), QStringLiteral("zh|chi|zho|chinese")},
        {QStringLiteral("ru"), QStringLiteral("ru|rus|russian")},     {QStringLiteral("ar"), QStringLiteral("ar|ara|arabic")},
        {QStringLiteral("da"), QStringLiteral("da|dan|danish")},      {QStringLiteral("sv"), QStringLiteral("sv|swe|swedish")},
        {QStringLiteral("no"), QStringLiteral("no|nor|norwegian")},   {QStringLiteral("fi"), QStringLiteral("fi|fin|finnish")},
        {QStringLiteral("pl"), QStringLiteral("pl|pol|polish")}};
    const QString lower = fi.completeBaseName().toLower();
    const QStringList words = lower.split(QRegularExpression(QStringLiteral("[^a-zñ]+")), Qt::SkipEmptyParts);
    QString lang;
    for (int i = int(words.size()) - 1; i >= 0 && lang.isEmpty(); --i)   // the language is usually near the end
        for (const auto& [code, names] : langs)
            if (names.split(QLatin1Char('|')).contains(words.at(i))) { lang = code; break; }
    QString name = videoBase;
    if (!lang.isEmpty()) name += QLatin1Char('.') + lang;
    if (words.contains(QStringLiteral("forced"))) name += QStringLiteral(".forced");
    else if (words.contains(QStringLiteral("sdh")) || words.contains(QStringLiteral("hi"))) name += QStringLiteral(".sdh");
    if (n > 1) name += QStringLiteral(".%1").arg(n);
    return name + QLatin1Char('.') + fi.suffix().toLower();
}

ReadyResult makeReady(const QList<ReadyItem>& items, const std::function<bool(qint64, qint64, const QString&)>& progress)
{
    ReadyResult r;
    qint64 total = 0, done = 0;
    for (const ReadyItem& i : items) total += i.bytes;
    for (const ReadyItem& i : items) {
        const QFileInfo t(i.target);
        if (t.exists()) {
            if (t.size() == QFileInfo(i.source).size()) ++r.already;
            else {
                ++r.failed;
                r.errors << QStringLiteral("%1 already exists with another size: left alone.").arg(QDir::toNativeSeparators(i.target));
            }
            done += i.bytes;
            continue;
        }
        // The folders it needs, each recorded once so Undo can take away the empty ones.
        QStringList made;
        for (QString p = t.absolutePath(); !p.isEmpty() && !QFileInfo::exists(p);) {
            made.prepend(p);
            const QString up = QFileInfo(p).absolutePath();
            if (up == p) break;
            p = up;
        }
        if (!QDir().mkpath(t.absolutePath())) {
            ++r.failed;
            r.errors << QStringLiteral("Can't make the folder %1.").arg(QDir::toNativeSeparators(t.absolutePath()));
            continue;
        }
        r.folders << made;
        if (sameVolume(i.source, i.target) && hardLink(i.source, i.target)) {
            ++r.linked;
            r.created << i.target;
            done += i.bytes;
            if (progress && !progress(done, total, QFileInfo(i.source).fileName())) {
                r.errors << QStringLiteral("Stopped.");
                break;
            }
            continue;
        }
        QString err;
        if (copyFile(i.source, i.target, done, total, progress, &err)) {
            ++r.copied;
            r.created << i.target;
        } else {
            ++r.failed;
            r.errors << QStringLiteral("%1: %2").arg(QFileInfo(i.source).fileName(), err);
            if (err == QLatin1String("Stopped.")) break;
        }
        done += i.bytes;
    }
    return r;
}

int undoReady(const QStringList& created, const QStringList& folders, QStringList* errors)
{
    int removed = 0;
    for (const QString& f : created) {
        if (!QFileInfo::exists(f)) continue;
        if (QFile::remove(f)) ++removed;
        else if (errors) *errors << QStringLiteral("Can't remove %1.").arg(QDir::toNativeSeparators(f));
    }
    // Deepest folders first; only empty ones go.
    QStringList dirs = folders;
    std::sort(dirs.begin(), dirs.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& d : dirs) QDir().rmdir(d);
    return removed;
}

}  // namespace core
