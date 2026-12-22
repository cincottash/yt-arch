#include "TorrentSearch.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QXmlStreamReader>

namespace core::search {

QStringList categories()
{
    return {QStringLiteral("all"), QStringLiteral("movies"), QStringLiteral("tv"), QStringLiteral("music"), QStringLiteral("games"),
            QStringLiteral("anime"), QStringLiteral("software"), QStringLiteral("pictures"), QStringLiteral("books")};
}

QString categoryName(const QString& key)
{
    if (key == QLatin1String("all")) return QStringLiteral("All Categories");
    if (key == QLatin1String("tv")) return QStringLiteral("TV Shows");
    QString n = key;
    if (!n.isEmpty()) n[0] = n.at(0).toUpper();
    return n;
}

bool parseNovaLine(const QString& line, Result* r)
{
    const QStringList f = line.trimmed().split(QLatin1Char('|'));
    if (f.size() < 6 || f.at(0).isEmpty()) return false;
    r->link = f.at(0);
    r->name = QUrl::fromPercentEncoding(f.at(1).toUtf8());
    bool ok = false;
    r->bytes = f.at(2).toLongLong(&ok);
    if (!ok || r->bytes < 0) r->bytes = -1;
    r->seeds = f.at(3).toInt(&ok);
    if (!ok) r->seeds = -1;
    r->leech = f.at(4).toInt(&ok);
    if (!ok) r->leech = -1;
    r->site = f.at(5);
    r->page = f.value(6);
    const qint64 when = f.value(7).toLongLong(&ok);
    r->published = ok && when > 0 ? QDateTime::fromSecsSinceEpoch(when) : QDateTime();
    return !r->name.isEmpty();
}

QList<Plugin> parseCapabilities(const QByteArray& xml)
{
    // <capabilities><piratebay><name>The Pirate Bay</name><url>...</url><categories>movies tv</categories></piratebay>...
    QList<Plugin> out;
    QXmlStreamReader x(xml);
    int depth = 0;
    Plugin cur;
    QString field;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            ++depth;
            if (depth == 2) {
                cur = Plugin();
                cur.name = x.name().toString();
            } else if (depth == 3) {
                field = x.name().toString();
            }
        } else if (x.isCharacters() && depth == 3) {
            const QString t = x.text().toString().trimmed();
            if (field == QLatin1String("name")) cur.fullName = t;
            else if (field == QLatin1String("url")) cur.url = t;
            else if (field == QLatin1String("categories")) cur.categories = t.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        } else if (x.isEndElement()) {
            if (depth == 2 && !cur.name.isEmpty()) {
                if (cur.fullName.isEmpty()) cur.fullName = cur.name;
                out << cur;
            }
            --depth;
        }
    }
    return out;
}

QList<Result> parseQbtResults(const QByteArray& json, bool* running, int* total)
{
    QList<Result> out;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (running) *running = o.value(QLatin1String("status")).toString() == QLatin1String("Running");
    if (total) *total = o.value(QLatin1String("total")).toInt();
    for (const QJsonValue& v : o.value(QLatin1String("results")).toArray()) {
        const QJsonObject r = v.toObject();
        Result x;
        x.name = r.value(QLatin1String("fileName")).toString();
        x.link = r.value(QLatin1String("fileUrl")).toString();
        x.bytes = qint64(r.value(QLatin1String("fileSize")).toDouble(-1));
        x.seeds = r.value(QLatin1String("nbSeeders")).toInt(-1);
        x.leech = r.value(QLatin1String("nbLeechers")).toInt(-1);
        x.site = r.value(QLatin1String("siteUrl")).toString();
        x.page = r.value(QLatin1String("descrLink")).toString();
        const qint64 when = qint64(r.value(QLatin1String("pubDate")).toDouble(-1));
        x.published = when > 0 ? QDateTime::fromSecsSinceEpoch(when) : QDateTime();
        if (!x.name.isEmpty()) out << x;
    }
    return out;
}

QList<Plugin> parseQbtPlugins(const QByteArray& json)
{
    QList<Plugin> out;
    for (const QJsonValue& v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        Plugin p;
        p.name = o.value(QLatin1String("name")).toString();
        p.fullName = o.value(QLatin1String("fullName")).toString(p.name);
        p.url = o.value(QLatin1String("url")).toString();
        p.enabled = o.value(QLatin1String("enabled")).toBool(true);
        for (const QJsonValue& c : o.value(QLatin1String("supportedCategories")).toArray())
            p.categories << (c.isObject() ? c.toObject().value(QLatin1String("id")).toString() : c.toString());
        if (!p.name.isEmpty()) out << p;
    }
    return out;
}

QString siteName(const QString& url)
{
    const QString host = QUrl(url).host();
    return host.startsWith(QLatin1String("www.")) ? host.mid(4) : (host.isEmpty() ? url : host);
}

}  // namespace core::search
