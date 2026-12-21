#include "Settings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

namespace {

// One table drives load and save, so the two never disagree. Unknown keys in the file are ignored and missing
// keys keep their defaults, so old or newer settings files never stop the app from starting.
template <typename F>
void fields(Settings& s, F&& f)
{
    f("theme", s.theme);
    f("folded_cards", s.foldedCards);
    f("left_cards", s.leftCards);
    f("right_cards", s.rightCards);
    f("lock_cards", s.lockCards);
    f("locked_cards", s.lockedCards);
    f("panel_widths", s.panelWidths);
    f("staging_left_cards", s.stagingLeftCards);
    f("staging_right_cards", s.stagingRightCards);
    f("page", s.page);
    f("staging_folder", s.stagingFolder);
    f("ready_folder", s.readyFolder);
    f("imdb_in_folders", s.imdbInFolders);
    f("staging_subtitles", s.stagingSubtitles);
    f("staging_table_state", s.stagingTableState);
    f("current_server", s.currentServer);
    f("server_path", s.serverPath);
    f("server_table_state", s.serverTableState);
    f("server_show_hidden", s.serverShowHidden);
    f("server_preview", s.serverPreview);
    f("server_split", s.serverSplit);
    f("transfer_from", s.transferFrom);
    f("transfer_target", s.transferTarget);
    f("transfer_server", s.transferServer);
    f("transfer_to", s.transferTo);
    f("transfer_method", s.transferMethod);
    f("transfer_remove_after", s.transferRemoveAfter);
    f("transfer_left_cards", s.transferLeftCards);
    f("transfer_right_cards", s.transferRightCards);
    f("server_left_cards", s.serverLeftCards);
    f("server_right_cards", s.serverRightCards);
    f("torrent_engine", s.torrentEngine);
    f("torrent_port", s.torrentPort);
    f("torrent_down_kib", s.torrentDownKiB);
    f("torrent_up_kib", s.torrentUpKiB);
    f("torrent_save_to", s.torrentSaveTo);
    f("torrent_vpn_only", s.torrentVpnOnly);
    f("qbt_url", s.qbtUrl);
    f("qbt_user", s.qbtUser);
    f("torrents_table_state", s.torrentsTableState);
    f("torrent_search_table_state", s.torrentSearchTableState);
    f("torrents_left_cards", s.torrentsLeftCards);
    f("torrents_right_cards", s.torrentsRightCards);
    f("duck_domains", s.duckDomains);
    f("npm_url", s.npmUrl);
    f("npm_email", s.npmEmail);
    f("network_left_cards", s.networkLeftCards);
    f("network_right_cards", s.networkRightCards);
    f("detailed_log", s.detailedLog);
    f("always_on_top", s.alwaysOnTop);
    f("show_thumbnails", s.showThumbnails);
    f("window_opacity", s.windowOpacity);
    f("data_unit", s.dataUnit);
    f("speed_unit", s.speedUnit);
    f("speed_average_seconds", s.speedAverageSeconds);
    f("shortcuts", s.shortcuts);
    // The kinds shown are each channel's Include now (ChannelOptions); "show_kinds" is no longer read.
    f("uploaded_range", s.uploadedRange);
    f("geometry", s.geometry);
    // The video list's layout: "table_state" held it before the Type column; that layout no longer fits the columns.
    f("video_table_state", s.tableState);
    f("selected_channel", s.selectedChannel);
    f("transfer_table_state", s.transferTableState);
    f("network_devices_table_state", s.networkDevicesTableState);
    f("network_hosts_table_state", s.networkHostsTableState);
    f("tables_keep_widths", s.tablesKeepWidths);
    f("staging_show", s.stagingShow);
    f("torrents_show", s.torrentsShow);
    f("write_nfo", s.writeNfo);
    f("save_art", s.saveArt);
    f("embed_chapters", s.embedChapters);
    f("embed_subtitles", s.embedSubtitles);
    f("start_with", s.startWith);
    f("parallel", s.parallel);
    f("limit_mbps", s.limitMBps);
    f("pause_seconds", s.pauseSeconds);
    f("retries", s.retries);
    f("auto_check", s.autoCheck);
    f("auto_check_hours", s.autoCheckHours);
    f("after_download", s.afterDownload);
    f("jellyfin_refresh", s.jellyfinRefresh);
    f("jellyfin_url", s.jellyfinUrl);
    f("cookies_browser", s.cookiesBrowser);
    f("auto_update_tools", s.autoUpdateTools);
}

void get(const QJsonObject& o, const char* k, QString& v) { if (o.value(QLatin1String(k)).isString()) v = o.value(QLatin1String(k)).toString(); }
void get(const QJsonObject& o, const char* k, bool& v) { if (o.value(QLatin1String(k)).isBool()) v = o.value(QLatin1String(k)).toBool(); }
void get(const QJsonObject& o, const char* k, int& v) { if (o.value(QLatin1String(k)).isDouble()) v = o.value(QLatin1String(k)).toInt(); }
void get(const QJsonObject& o, const char* k, QByteArray& v)
{
    if (o.value(QLatin1String(k)).isString()) v = QByteArray::fromBase64(o.value(QLatin1String(k)).toString().toLatin1());
}
void get(const QJsonObject& o, const char* k, QStringList& v)
{
    if (!o.value(QLatin1String(k)).isArray()) return;
    v.clear();
    for (const QJsonValue& x : o.value(QLatin1String(k)).toArray()) v << x.toString();
}

void put(QJsonObject& o, const char* k, const QString& v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, bool v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, int v) { o[QLatin1String(k)] = v; }
void put(QJsonObject& o, const char* k, const QByteArray& v) { o[QLatin1String(k)] = QString::fromLatin1(v.toBase64()); }
void put(QJsonObject& o, const char* k, const QStringList& v) { o[QLatin1String(k)] = QJsonArray::fromStringList(v); }

template <typename T>
void pick(T& v, std::initializer_list<T> allowed, const T& fallback)
{
    for (const T& a : allowed)
        if (v == a) return;
    v = fallback;
}

}  // namespace

bool Settings::load(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    fields(*this, [&](const char* k, auto& v) { get(o, k, v); });
    defaults = core::ChannelOptions::fromJson(o.value(QLatin1String("channel_defaults")).toObject(), core::ChannelOptions());
    servers.clear();
    for (const QJsonValue& v : o.value(QLatin1String("servers")).toArray()) {
        const core::SshProfile p = core::SshProfile::fromJson(v.toObject());
        if (!p.name.isEmpty()) servers << p;
    }
    pick(transferTarget, {QStringLiteral("server"), QStringLiteral("folder")}, QStringLiteral("server"));
    pick(transferMethod, {QStringLiteral("rsync"), QStringLiteral("sftp")}, QStringLiteral("rsync"));
    // Keep values sane even if the file was edited by hand.
    const Settings d;
    windowOpacity = qBound(30, windowOpacity, 100);
    parallel = qBound(1, parallel, 4);
    limitMBps = qBound(0, limitMBps, 1000);
    pauseSeconds = qBound(0, pauseSeconds, 600);
    retries = qBound(0, retries, 10);
    autoCheckHours = qBound(1, autoCheckHours, 168);
    pick(dataUnit, {QStringLiteral("auto"), QStringLiteral("KB"), QStringLiteral("MB"), QStringLiteral("GB"), QStringLiteral("TB")}, d.dataUnit);
    pick(speedUnit, {QStringLiteral("auto"), QStringLiteral("KB/s"), QStringLiteral("MB/s"), QStringLiteral("Mbit/s")}, d.speedUnit);
    pick(speedAverageSeconds, {5, 10, 30, 60}, d.speedAverageSeconds);
    pick(uploadedRange, {QStringLiteral("any"), QStringLiteral("week"), QStringLiteral("month"), QStringLiteral("year")}, d.uploadedRange);
    pick(startWith, {QStringLiteral("all"), QStringLiteral("newest10"), QStringLiteral("newest50"), QStringLiteral("none")}, d.startWith);
    pick(afterDownload, {QStringLiteral("nothing"), QStringLiteral("quit"), QStringLiteral("sleep"), QStringLiteral("shutdown")}, d.afterDownload);
    pick(stagingShow, {QStringLiteral("all"), QStringLiteral("needs"), QStringLiteral("ready"), QStringLiteral("done")}, d.stagingShow);
    pick(torrentsShow, {QStringLiteral("all"), QStringLiteral("downloading"), QStringLiteral("done"), QStringLiteral("paused")}, d.torrentsShow);
    return true;
}

bool Settings::save(const QString& path) const
{
    QJsonObject o;
    fields(const_cast<Settings&>(*this), [&](const char* k, auto& v) { put(o, k, v); });
    o[QLatin1String("channel_defaults")] = defaults.toJson();
    QJsonArray list;
    for (const core::SshProfile& p : servers) list.append(p.toJson());
    o[QLatin1String("servers")] = list;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

void Settings::resetView()
{
    const Settings d;
    theme = d.theme;
    foldedCards = d.foldedCards;
    leftCards = d.leftCards;
    rightCards = d.rightCards;
    stagingLeftCards = d.stagingLeftCards;
    stagingRightCards = d.stagingRightCards;
    stagingTableState.clear();
    serverTableState.clear();
    serverSplit.clear();
    serverPreview = d.serverPreview;
    transferLeftCards = transferRightCards = serverLeftCards = serverRightCards = QStringList();
    torrentsLeftCards = torrentsRightCards = networkLeftCards = networkRightCards = QStringList();
    torrentsTableState.clear();
    torrentSearchTableState.clear();
    lockCards = d.lockCards;
    lockedCards = d.lockedCards;
    panelWidths = d.panelWidths;
    detailedLog = d.detailedLog;
    alwaysOnTop = d.alwaysOnTop;
    showThumbnails = d.showThumbnails;
    windowOpacity = d.windowOpacity;
    dataUnit = d.dataUnit;
    speedUnit = d.speedUnit;
    speedAverageSeconds = d.speedAverageSeconds;
    uploadedRange = d.uploadedRange;
    tableState.clear();
    transferTableState.clear();
    networkDevicesTableState.clear();
    networkHostsTableState.clear();
    tablesKeepWidths.clear();
    stagingShow = d.stagingShow;
    torrentsShow = d.torrentsShow;
}

int Settings::panelWidth(const QString& key, int usual) const
{
    const QString prefix = key + QLatin1Char('=');
    for (const QString& e : panelWidths)
        if (e.startsWith(prefix)) {
            bool ok = false;
            const int px = e.mid(prefix.size()).toInt(&ok);
            return ok && px > 0 ? px : usual;
        }
    return usual;
}

void Settings::setPanelWidth(const QString& key, int px)
{
    const QString prefix = key + QLatin1Char('=');
    panelWidths.erase(std::remove_if(panelWidths.begin(), panelWidths.end(), [&](const QString& e) { return e.startsWith(prefix); }),
                      panelWidths.end());
    if (px > 0) panelWidths << prefix + QString::number(px);
}

QStringList* Settings::cardOrder(const QString& page, bool left)
{
    if (page == QLatin1String("youtube")) return left ? &leftCards : &rightCards;
    if (page == QLatin1String("staging")) return left ? &stagingLeftCards : &stagingRightCards;
    if (page == QLatin1String("torrents")) return left ? &torrentsLeftCards : &torrentsRightCards;
    if (page == QLatin1String("transfer")) return left ? &transferLeftCards : &transferRightCards;
    if (page == QLatin1String("server")) return left ? &serverLeftCards : &serverRightCards;
    if (page == QLatin1String("network")) return left ? &networkLeftCards : &networkRightCards;
    return nullptr;
}

void Settings::resetOptions()
{
    const Settings d;
    writeNfo = d.writeNfo;
    saveArt = d.saveArt;
    embedChapters = d.embedChapters;
    embedSubtitles = d.embedSubtitles;
    const QString keepFolder = defaults.folder;   // the library folder is the user's own choice: kept
    defaults = d.defaults;
    defaults.folder = keepFolder;
    startWith = d.startWith;
    parallel = d.parallel;
    limitMBps = d.limitMBps;
    pauseSeconds = d.pauseSeconds;
    retries = d.retries;
    autoCheck = d.autoCheck;
    autoCheckHours = d.autoCheckHours;
    jellyfinRefresh = d.jellyfinRefresh;
    jellyfinUrl = d.jellyfinUrl;
    cookiesBrowser = d.cookiesBrowser;
    autoUpdateTools = d.autoUpdateTools;
    shortcuts = d.shortcuts;
}

void Settings::restoreOptions(const Settings& b)
{
    // Only what the Settings window edits: the rest (the torrent engine's port, the servers, card orders, ...) may
    // have been changed elsewhere meanwhile and stays.
    defaults.folder = b.defaults.folder;
    defaults.naming = b.defaults.naming;
    defaults.quality = b.defaults.quality;
    defaults.format = b.defaults.format;
    defaults.subtitles = b.defaults.subtitles;
    defaults.sponsors = b.defaults.sponsors;
    defaults.newKinds = b.defaults.newKinds;
    defaults.keepNewest = b.defaults.keepNewest;
    writeNfo = b.writeNfo;
    saveArt = b.saveArt;
    embedChapters = b.embedChapters;
    embedSubtitles = b.embedSubtitles;
    startWith = b.startWith;
    parallel = b.parallel;
    limitMBps = b.limitMBps;
    pauseSeconds = b.pauseSeconds;
    retries = b.retries;
    autoCheck = b.autoCheck;
    autoCheckHours = b.autoCheckHours;
    jellyfinRefresh = b.jellyfinRefresh;
    jellyfinUrl = b.jellyfinUrl;
    cookiesBrowser = b.cookiesBrowser;
    autoUpdateTools = b.autoUpdateTools;
    shortcuts = b.shortcuts;
}
