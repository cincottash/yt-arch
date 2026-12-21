// Everything the app remembers between runs, saved as JSON in the app data folder. (The channels and their videos
// are kept apart, in channels.json.)
#pragma once

#include "core/Library.h"
#include "core/Ssh.h"

#include <QList>

#include <QByteArray>
#include <QString>
#include <QStringList>

struct Settings {
    // View options (View > Reset View Options)
    QString theme = QStringLiteral("dark");
    QStringList foldedCards;
    QStringList leftCards;               // YouTube page: card order, top to bottom (empty: as built)
    QStringList rightCards;
    QStringList stagingLeftCards;        // Staging page
    QStringList stagingRightCards;
    bool lockCards = false;              // View > Lock Cards (and the box in the header): no card can be dragged
    QStringList lockedCards;             // cards locked one by one (their padlock), as page/TITLE
    QStringList panelWidths;             // dragged widths, as key=px: a page's left column (its key), "sidebar"
    QString page = QStringLiteral("youtube");   // the page shown
    bool detailedLog = false;
    bool alwaysOnTop = false;
    bool showThumbnails = true;          // the hovered video's picture beside the list
    int windowOpacity = 100;             // %
    QString dataUnit = QStringLiteral("auto");    // auto, KB, MB, GB, TB
    QString speedUnit = QStringLiteral("auto");   // auto, KB/s, MB/s, Mbit/s
    int speedAverageSeconds = 10;                 // 5, 10, 30, 60: the download speed shown is averaged over this long
    QString uploadedRange = QStringLiteral("any");   // any, week, month, year
    QByteArray geometry;
    QByteArray tableState;
    QString selectedChannel;
    // Lists: the pages' tables (widths, order and sort; tableState and the pages' own below are the rest), the
    // lists whose wide column keeps the width it was dragged to (youtube, staging, torrents, server, transfer,
    // network_devices, network_hosts; the others fill the list's spare width), and the Show drop-downs.
    QByteArray transferTableState;
    QByteArray networkDevicesTableState;
    QByteArray networkHostsTableState;
    QStringList tablesKeepWidths;
    QString stagingShow = QStringLiteral("all");     // all, needs, ready, done
    QString torrentsShow = QStringLiteral("all");    // all, downloading, done, paused

    // Library (Settings window)
    bool writeNfo = true;                // Jellyfin info files (.nfo) beside each video
    bool saveArt = true;                 // thumbnails, channel poster and background
    bool embedChapters = true;
    bool embedSubtitles = false;         // inside the video file instead of beside it

    // New channels start with these (Settings window)
    core::ChannelOptions defaults;
    QString startWith = QStringLiteral("all");   // all, newest10, newest50, none: what's chosen when a channel is added

    // Downloads (Settings window)
    int parallel = 2;
    int limitMBps = 0;                   // 0: no limit
    int pauseSeconds = 3;                // between two videos of the same channel
    int retries = 3;
    bool autoCheck = false;              // check every channel while the app is open
    int autoCheckHours = 6;
    QString afterDownload = QStringLiteral("nothing");   // nothing, quit, sleep, shutdown

    // Jellyfin server (Settings window; the API key lives in the system's credential store)
    bool jellyfinRefresh = false;
    QString jellyfinUrl = QStringLiteral("http://localhost:8096");

    // Staging (its own page)
    QString stagingFolder;               // empty: qBittorrent's download folder
    QString readyFolder;                 // empty: "Ready for Jellyfin" beside the staging folder
    bool imdbInFolders = true;           // "[imdbid-tt...]" in folder names
    bool stagingSubtitles = true;        // subtitles go along
    QByteArray stagingTableState;

    // Servers (Server page; passwords and passphrases in the credential store)
    QList<core::SshProfile> servers;
    QString currentServer;               // by name
    QString serverPath;                  // the folder last open on the Server page
    QByteArray serverTableState;
    bool serverShowHidden = false;       // files and folders whose name starts with "." (Ctrl+H)
    bool serverPreview = false;          // the preview pane (Alt+P); off at first, as in File Explorer and Dolphin
    QByteArray serverSplit;              // Places | list | preview widths

    // Transfer (its own page)
    QString transferFrom;                // empty: the Ready folder
    QString transferTarget = QStringLiteral("server");   // server, folder
    QString transferServer;              // by name
    QString transferTo;                  // the folder on the server, or a local / mounted folder
    QString transferMethod = QStringLiteral("rsync");    // rsync (through WSL), sftp
    bool transferRemoveAfter = false;    // take the sent files out of the Ready folder
    QStringList transferLeftCards, transferRightCards, serverLeftCards, serverRightCards;

    // Torrents: qBittorrent's Web UI (its password in the credential store) or the built-in engine (libtorrent)
    QString torrentEngine = QStringLiteral("qbittorrent");   // qbittorrent, builtin
    QString qbtUrl = QStringLiteral("http://localhost:8080");
    QString qbtUser = QStringLiteral("admin");
    int torrentPort = 0;                 // the built-in engine's port; 0: one is picked at its first start and kept
    int torrentDownKiB = 0;              // its speed limits in KiB/s; 0: none
    int torrentUpKiB = 0;
    bool torrentVpnOnly = false;         // the built-in engine only through the VPN (nothing sent while it's off)
    QString torrentSaveTo;               // the Save To folder last chosen; empty: the engine's default folder
    QByteArray torrentsTableState;
    QByteArray torrentSearchTableState;  // the Search card's results
    QStringList torrentsLeftCards, torrentsRightCards;

    // Network (secrets in the credential store)
    QString duckDomains;                 // "myhome" or "a,b" (the part before .duckdns.org)
    QString npmUrl;                      // Nginx Proxy Manager, e.g. http://192.168.1.20:81
    QString npmEmail;
    QStringList networkLeftCards, networkRightCards;

    // YouTube sign-in and tools (Settings window)
    QString cookiesBrowser = QStringLiteral("none");   // none, firefox, chrome, edge, brave, vivaldi, opera
    bool autoUpdateTools = true;

    // A panel's dragged width (panelWidths), or `usual` when it was never dragged; px <= 0 forgets it.
    int panelWidth(const QString& key, int usual) const;
    void setPanelWidth(const QString& key, int px);
    // The saved order of a page's left or right column of cards (nullptr: a page without one).
    QStringList* cardOrder(const QString& page, bool left);
    // Keyboard shortcuts changed from their defaults (Settings window, or a right-click on a menu command):
    // "id=Ctrl+Shift+X" (Qt's portable text), "id=" for none.
    QStringList shortcuts;

    bool load(const QString& path);
    bool save(const QString& path) const;
    void resetView();
    void resetOptions();                 // everything the Settings window holds (the library folder stays)
    void restoreOptions(const Settings& from);   // the Settings window's own fields back from a copy (its Cancel)
};
