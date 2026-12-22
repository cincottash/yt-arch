// Torrent search with qBittorrent's search plugins (the "nova3" Python scripts): their results, read either from
// qBittorrent's Web API (/api/v2/search/...) or from the scripts run directly (nova2.py prints one result a line).
// No GUI and no network here.
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace core::search {

struct Result {
    QString name;
    QString link;               // a magnet link or a .torrent URL
    QString site;               // the plugin's site ("https://thepiratebay.org")
    QString page;               // the result's description page on that site
    qint64 bytes = -1;          // -1: unknown
    int seeds = -1, leech = -1;
    QDateTime published;
};

struct Plugin {
    QString name;               // "piratebay"
    QString fullName;           // "The Pirate Bay"
    QString url;
    QStringList categories;     // the categories it searches ("movies", "tv", ...)
    bool enabled = true;
};

// The categories qBittorrent's search knows, in its order ("all" first), and their names.
QStringList categories();
QString categoryName(const QString& key);

// One line of nova2.py: link|name (%-encoded)|size|seeds|leech|site|description page|publish date (-1 or a Unix time).
bool parseNovaLine(const QString& line, Result* r);
// nova2.py --capabilities: the plugins installed, with their names and categories.
QList<Plugin> parseCapabilities(const QByteArray& xml);
// qBittorrent's /api/v2/search/results and /api/v2/search/plugins.
QList<Result> parseQbtResults(const QByteArray& json, bool* running, int* total);
QList<Plugin> parseQbtPlugins(const QByteArray& json);

// The site's short name for the list ("thepiratebay.org").
QString siteName(const QString& url);

}  // namespace core::search
