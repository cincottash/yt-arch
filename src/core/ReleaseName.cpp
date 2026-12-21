#include "ReleaseName.h"

#include <QRegularExpression>
#include <QStringList>

namespace core {

namespace {

const QRegularExpression& reWebsite()
{   // "www.Torrenting.com - ", "[www.site.org] "
    static const QRegularExpression r(QStringLiteral("^\\s*\\[?\\s*www\\.[^\\s\\]]+\\s*\\]?\\s*-?\\s*"), QRegularExpression::CaseInsensitiveOption);
    return r;
}

const QRegularExpression& reEpisode()
{   // S01E02, S1E2, S01E02E03, S01E02-E03, S01E02-03, s01.e02
    static const QRegularExpression r(QStringLiteral("(?<![A-Za-z0-9])S(\\d{1,2})[ .]?E(\\d{1,3})(?:(?:-?E|-)(\\d{1,3}))?(?![0-9])"),
                                      QRegularExpression::CaseInsensitiveOption);
    return r;
}

const QRegularExpression& reCross()
{   // 1x02
    static const QRegularExpression r(QStringLiteral("(?<![A-Za-z0-9])(\\d{1,2})x(\\d{2,3})(?![0-9])"), QRegularExpression::CaseInsensitiveOption);
    return r;
}

const QRegularExpression& reYear()
{
    static const QRegularExpression r(QStringLiteral("(?<![0-9])(19[0-9]{2}|20[0-9]{2})(?![0-9])"));
    return r;
}

// Words that start the technical part of a release name: the title is over when one appears.
const QRegularExpression& reTech()
{
    static const QRegularExpression r(
        QStringLiteral("(?<![A-Za-z0-9])(2160p|1080p|1080i|720p|576p|480p|4k|uhd|bluray|blu-ray|bdrip|brrip|web-?dl|webrip|web|hdtv|"
                       "dvdrip|dvd|remux|hdr|x264|x265|h264|h265|hevc|xvid|proper|repack|extended|unrated|imax|amzn|nf|dsnp)(?![A-Za-z0-9])"),
        QRegularExpression::CaseInsensitiveOption);
    return r;
}

QString dropExtension(const QString& name)
{
    static const QRegularExpression ext(QStringLiteral("\\.(mkv|mp4|m4v|avi|mov|wmv|ts|m2ts|webm|mpg|mpeg|srt|ass|ssa|sub|idx|vtt)$"),
                                        QRegularExpression::CaseInsensitiveOption);
    QString s = name;
    s.remove(ext);
    return s;
}

// Tags in square brackets go; dots and underscores between words become spaces.
QString clean(QString s)
{
    s.remove(reWebsite());
    static const QRegularExpression brackets(QStringLiteral("\\[[^\\]]*\\]"));
    s.remove(brackets);
    s.replace(QLatin1Char('_'), QLatin1Char(' '));
    static const QRegularExpression dot(QStringLiteral("(?<=\\S)\\.(?=\\S)"));
    s.replace(dot, QStringLiteral(" "));
    return s.simplified();
}

// The title from the text before the season/year: a year in parentheses is taken out, as are leftovers such as
// a trailing " -" or an empty "()".
QString tidyTitle(QString t, int* year)
{
    static const QRegularExpression parenYear(QStringLiteral("\\((19[0-9]{2}|20[0-9]{2})\\)"));
    const auto m = parenYear.match(t);
    if (m.hasMatch()) {
        if (year && *year == 0) *year = m.captured(1).toInt();
        t = t.left(m.capturedStart());
    }
    const auto tech = reTech().match(t);
    if (tech.hasMatch() && tech.capturedStart() > 0) t = t.left(tech.capturedStart());
    static const QRegularExpression paren(QStringLiteral("\\([^)]*\\)"));
    t.remove(paren);
    static const QRegularExpression trailing(QStringLiteral("[\\s\\-–:,.]+$"));
    t.remove(trailing);
    static const QRegularExpression leading(QStringLiteral("^[\\s\\-–:,.]+"));
    t.remove(leading);
    return t.simplified();
}

Release parseOne(const QString& raw)
{
    Release r;
    const QString s = clean(dropExtension(raw));
    if (s.isEmpty()) return r;
    QRegularExpressionMatch ep = reEpisode().match(s);
    if (!ep.hasMatch()) ep = reCross().match(s);
    if (ep.hasMatch()) {
        r.kind = Release::Episode;
        r.season = ep.captured(1).toInt();
        r.episode = ep.captured(2).toInt();
        if (ep.lastCapturedIndex() >= 3 && !ep.captured(3).isEmpty()) r.lastEpisode = ep.captured(3).toInt();
        QString before = s.left(ep.capturedStart());
        // "Show 2019 S01E02": a bare year right before the season belongs to the show.
        static const QRegularExpression endYear(QStringLiteral("\\(?(19[0-9]{2}|20[0-9]{2})\\)?[\\s\\-]*$"));
        const auto y = endYear.match(before);
        if (y.hasMatch() && y.capturedStart() > 0) {
            r.year = y.captured(1).toInt();
            before = before.left(y.capturedStart());
        }
        r.title = tidyTitle(before, &r.year);
        return r;
    }
    // A movie: the title runs up to the year (the last year that leaves a title in front of it; "1917 2019" is the
    // film 1917 from 2019), or up to the first technical word.
    QRegularExpressionMatchIterator it = reYear().globalMatch(s);
    int at = -1;
    while (it.hasNext()) {
        const auto m = it.next();
        const int start = m.capturedStart() - (m.capturedStart() > 0 && s.at(m.capturedStart() - 1) == QLatin1Char('(') ? 1 : 0);
        if (start <= 0) continue;
        const auto tech = reTech().match(s);
        if (tech.hasMatch() && tech.capturedStart() < m.capturedStart()) break;   // past the title already
        at = m.capturedStart();
        r.year = m.captured(1).toInt();
    }
    if (at > 0) {
        QString before = s.left(at);
        if (before.endsWith(QLatin1Char('('))) before.chop(1);
        r.kind = Release::Movie;
        r.title = tidyTitle(before, nullptr);
        return r;
    }
    r.title = tidyTitle(s, &r.year);
    if (r.year > 0) r.kind = Release::Movie;
    return r;
}

}  // namespace

Release parseRelease(const QString& fileName, const QString& folder)
{
    Release r = parseOne(fileName);
    if (folder.isEmpty()) return r;
    const Release f = parseOne(folder);
    // The file says little ("S01E02.mkv", "movie.mkv"): the folder's name fills in.
    if (r.title.isEmpty() || (r.kind == Release::Unknown && f.kind != Release::Unknown)) {
        if (r.kind == Release::Episode) {
            r.title = f.title;
            if (r.year == 0) r.year = f.year;
        } else {
            const int season = r.season;
            r = f;
            if (season >= 0) r.season = season;
        }
    } else if (r.year == 0 && f.year > 0 && normalizeTitle(f.title) == normalizeTitle(r.title)) {
        r.year = f.year;
    }
    return r;
}

QString normalizeTitle(const QString& title)
{
    const QString d = title.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(d.size());
    for (const QChar ch : d) {
        if (ch.category() == QChar::Mark_NonSpacing) continue;
        if (ch == QLatin1Char('&')) out += QStringLiteral(" and ");
        else if (ch.isLetterOrNumber()) out += ch.toLower();
        else if (ch == QLatin1Char('\'') || ch == QChar(0x2019)) continue;   // "Ocean's" -> "oceans"
        else out += QLatin1Char(' ');
    }
    return out.simplified();
}

}  // namespace core
