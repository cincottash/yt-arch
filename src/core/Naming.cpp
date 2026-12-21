#include "Naming.h"

#include <QRegularExpression>

namespace core::naming {

QString namingLabel(const QString& naming)
{
    return naming == QLatin1String("tv") ? QStringLiteral("TV Episodes (a Season per Year)") : QStringLiteral("Video Title");
}

QString safeName(const QString& name, int maxLength)
{
    QString s;
    s.reserve(name.size());
    for (const QChar ch : name) {
        switch (ch.unicode()) {
        case '<': s += QChar(0xFF1C); break;   // the full-width look-alikes keep titles readable
        case '>': s += QChar(0xFF1E); break;
        case ':': s += QChar(0xA789); break;
        case '"': s += QChar(0x201D); break;
        case '/': s += QChar(0x2215); break;
        case '\\': s += QChar(0x29F5); break;
        case '|': s += QChar(0x2223); break;
        case '?': s += QChar(0xFF1F); break;
        case '*': s += QChar(0x2217); break;
        default:
            if (ch.unicode() >= 32) s += ch;
        }
    }
    s = s.simplified();
    if (s.size() > maxLength) s = s.left(maxLength).trimmed();
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' '))) s.chop(1);
    static const QRegularExpression reserved(QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$"),
                                             QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(s).hasMatch()) s += QLatin1Char('_');
    return s.isEmpty() ? QStringLiteral("_") : s;
}

int placeOnDay(const Channel& c, const Video& v)
{
    // The list is newest first, so the first upload of a day is the last one of that day in the list.
    int later = 0, total = 0;
    bool seen = false;
    for (const Video& o : c.videos) {
        if (o.uploaded != v.uploaded) continue;
        ++total;
        if (o.id == v.id) seen = true;
        else if (!seen) ++later;
    }
    return seen ? total - later : 1;
}

Clash titleClash(const Channel& c, const Video& v)
{
    // The list is newest first: a video further down with the same date was uploaded before.
    const QString key = v.title.simplified().toLower();
    int self = -1;
    for (int i = 0; i < c.videos.size(); ++i)
        if (c.videos.at(i).id == v.id) self = i;
    Clash r;
    for (int i = 0; i < c.videos.size(); ++i) {
        const Video& o = c.videos.at(i);
        if (o.id == v.id || o.title.simplified().toLower() != key) continue;
        const bool before = o.uploaded < v.uploaded || (o.uploaded == v.uploaded && (self < 0 || i > self));
        if (!before) continue;
        r.date = true;
        if (o.uploaded == v.uploaded) r.id = true;
    }
    return r;
}

QString relativeBase(const Channel& c, const Video& v)
{
    const QString show = safeName(c.name.isEmpty() ? channelLabel(c.url) : c.name, 80);
    const QString title = safeName(v.title, 120);
    if (c.options.naming != QLatin1String("tv") || !v.uploaded.isValid()) {
        const Clash clash = titleClash(c, v);
        QString tail = safeName(v.title, 90);
        if (clash.date && v.uploaded.isValid()) tail += QStringLiteral(" (%1)").arg(v.uploaded.toString(Qt::ISODate));
        if (clash.id || (clash.date && !v.uploaded.isValid())) tail += QStringLiteral(" [%1]").arg(v.id);
        return show + QLatin1Char('/') + tail + QLatin1Char('/') + tail;   // a folder of its own
    }
    const QString tail = title;
    const int year = v.uploaded.year();
    const int episode = v.uploaded.month() * 10000 + v.uploaded.day() * 100 + qMin(99, placeOnDay(c, v));
    return QStringLiteral("%1/Season %2/%1 - S%2E%3 - %4")
        .arg(show)
        .arg(year)
        .arg(episode, 6, 10, QLatin1Char('0'))
        .arg(tail);
}

}  // namespace core::naming
