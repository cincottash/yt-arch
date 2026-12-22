#include "AppData.h"
#include "ConsolePage.h"
#include "MainWindow.h"
#include "NetworkPage.h"
#include "TorrentsPage.h"
#include "ServerPage.h"
#include "TransferPage.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "StagingPage.h"
#include "Themes.h"
#include "Tools.h"
#include "YouTubePage.h"
#include "core/SampleEngine.h"
#include "core/Ssh.h"
#include "core/YtDlpEngine.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFont>
#include <QSqlDatabase>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {

// The pages that work with servers, made and connected to each other: the Server page's list feeds Transfer and
// Console, and its Open Console Here opens a Console tab.
QList<Page*> serverPages(Settings& s, MainWindow** window, StagingPage* staging)
{
    auto* torrents = new TorrentsPage(s);
    auto* network = new NetworkPage(s);
    QObject::connect(torrents, &TorrentsPage::openInStaging, staging, [staging, window](const QString& folder) {
        staging->showFolder(folder);
        if (*window) (*window)->showPage(QStringLiteral("staging"));
    });
    auto* server = new ServerPage(s);
    auto* transfer = new TransferPage(s);
    auto* console = new ConsolePage(s);
    QObject::connect(server, &ServerPage::serversChanged, transfer, &TransferPage::serversChanged);
    QObject::connect(server, &ServerPage::serversChanged, console, &ConsolePage::serversChanged);
    QObject::connect(server, &ServerPage::openConsole, console, [console, window](const core::SshProfile& p, const QString& folder) {
        console->openSession(p, folder);
        if (*window) (*window)->showPage(QStringLiteral("console"));
    });
    return {torrents, transfer, server, console, network};
}

// The made-up channels are saved to the library folder of the settings, or to the system's Videos folder.
core::ChannelOptions sampleDefaults(const Settings& s)
{
    core::ChannelOptions d = s.defaults;
    if (d.folder.isEmpty())
        d.folder = QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).filePath(QStringLiteral("YouTube"));
    return d;
}

// A made-up download folder for pictures: release-style names, tiny files.
void makeSampleStaging(const QString& root)
{
    const QStringList files = {
        QStringLiteral("Night.of.the.Living.Dead.1968.1080p.BluRay.x264-GRP/Night.of.the.Living.Dead.1968.1080p.BluRay.x264-GRP.mkv"),
        QStringLiteral("Night.of.the.Living.Dead.1968.1080p.BluRay.x264-GRP/Subs/English.srt"),
        QStringLiteral("Night.of.the.Living.Dead.1968.1080p.BluRay.x264-GRP/Sample/sample.mkv"),
        QStringLiteral("The General (1926) [1080p] [BluRay] [YTS.MX]/The.General.1926.1080p.BluRay.x264-[YTS.MX].mp4"),
        QStringLiteral("www.Torrenting.com - Nosferatu 1922 720p WEBRip x264-GRP.mkv"),
        QStringLiteral("Bonanza (1959) Season 1 S01 (1080p WEB-DL x265 10bit)/Bonanza (1959) - S01E01 - A Rose for Lotta (1080p).mkv"),
        QStringLiteral("Bonanza (1959) Season 1 S01 (1080p WEB-DL x265 10bit)/Bonanza (1959) - S01E02 - Death on Sun Mountain (1080p).mkv"),
        QStringLiteral("Bonanza (1959) Season 1 S01 (1080p WEB-DL x265 10bit)/Bonanza (1959) - S01E03 - The Newcomers (1080p).mkv"),
        QStringLiteral("home_movie_final_v2.mp4")};
    for (const QString& f : files) {
        const QString p = QDir(root).filePath(f);
        QDir().mkpath(QFileInfo(p).absolutePath());
        QFile out(p);
        if (out.open(QIODevice::WriteOnly)) out.write(QByteArray(1024, 'x'));
    }
}

// --screenshot FILE.png: the window (or a dialog) painted off-screen with throwaway settings, saved, and the app quits.
// Never a dialog on the screen in this mode, even on bad input: problems go to stderr and the exit code.
int screenshot(QApplication& app, const QCommandLineParser& cli)
{
    const QString out = cli.value(QStringLiteral("screenshot"));
    QTemporaryDir tmp;
    if (qEnvironmentVariableIsSet("YTA_KEEP_TEMP")) tmp.setAutoRemove(false);   // the test scripts: nothing deleted
    if (!tmp.isValid() || appdata::resolve(tmp.path(), nullptr).isEmpty()) {
        fprintf(stderr, "Can't make a temporary app data folder\n");
        return 2;
    }
    Settings s;
    if (cli.isSet(QStringLiteral("theme"))) {
        s.theme = cli.value(QStringLiteral("theme"));
        if (!themes::find(s.theme)) {
            fprintf(stderr, "Unknown theme: %s\n", qPrintable(s.theme));
            return 2;
        }
    }
    if (cli.isSet(QStringLiteral("fold"))) s.foldedCards = cli.value(QStringLiteral("fold")).split(QLatin1Char(','));
    s.defaults.folder = QStringLiteral("D:/Media/YouTube");   // a tidy example path for pictures
    // The sample Downloads and Ready folders: in the temporary folder, or under --sample-root (a tidy path for pictures).
    const QString sampleRoot = cli.isSet(QStringLiteral("sample-root")) ? cli.value(QStringLiteral("sample-root")) : tmp.path();
    const QString staging = QDir(sampleRoot).filePath(QStringLiteral("Downloads"));
    makeSampleStaging(staging);
    s.stagingFolder = staging;
    s.readyFolder = QDir(sampleRoot).filePath(QStringLiteral("Ready for Jellyfin"));
    s.page = cli.isSet(QStringLiteral("page")) ? cli.value(QStringLiteral("page")) : QStringLiteral("youtube");
    if (cli.isSet(QStringLiteral("torrent-engine"))) s.torrentEngine = cli.value(QStringLiteral("torrent-engine"));   // shown only, never started
    // Cards and panels: locked ones, Lock Cards, each column's cards (of the page shown), dragged widths.
    if (cli.isSet(QStringLiteral("lock"))) s.lockedCards = cli.value(QStringLiteral("lock")).split(QLatin1Char(','));
    s.lockCards = cli.isSet(QStringLiteral("lock-all"));
    for (const bool left : {true, false}) {
        const QString opt = left ? QStringLiteral("left-cards") : QStringLiteral("right-cards");
        if (QStringList* order = s.cardOrder(s.page, left); order && cli.isSet(opt)) *order = cli.value(opt).split(QLatin1Char(','));
    }
    if (cli.isSet(QStringLiteral("left-width"))) s.setPanelWidth(s.page, cli.value(QStringLiteral("left-width")).toInt());
    if (cli.isSet(QStringLiteral("sidebar-width"))) s.setPanelWidth(QStringLiteral("sidebar"), cli.value(QStringLiteral("sidebar-width")).toInt());
    core::SampleEngine engine;
    engine.bytesPerSecond = 60.0 * 1024 * 1024;
    auto* youtube = new YouTubePage(s, &engine, nullptr);
    auto* stagingPage = new StagingPage(s);
    stagingPage->setImdbFolderForTests(QDir(tmp.path()).filePath(QStringLiteral("no-imdb")));
    core::SshProfile example;   // a server to show in pictures (never connected)
    example.name = QStringLiteral("Media Server");
    example.host = QStringLiteral("media.local");
    example.user = QStringLiteral("jellyfin");
    example.mediaFolder = QStringLiteral("/srv/media");
    s.servers << example;
    s.currentServer = example.name;
    s.transferServer = example.name;
    MainWindow* wp = nullptr;
    const QList<Page*> more = serverPages(s, &wp, stagingPage);
    MainWindow w(s, youtube, stagingPage, more);
    wp = &w;
    w.setAttribute(Qt::WA_DontShowOnScreen);
    youtube->setChannels(core::sampleChannels(sampleDefaults(s)));
    if (cli.isSet(QStringLiteral("channel"))) youtube->selectChannel(cli.value(QStringLiteral("channel")).toInt());
    int width = 1500, height = 880;
    if (cli.isSet(QStringLiteral("size"))) {
        const QStringList wh = cli.value(QStringLiteral("size")).split(QLatin1Char('x'));
        if (wh.size() == 2) {
            width = wh.at(0).toInt();
            height = wh.at(1).toInt();
        }
    }
    w.resize(width, height);
    w.show();
    if (cli.isSet(QStringLiteral("download"))) youtube->startDownload();
    int rc = 1;
    int delay = cli.isSet(QStringLiteral("download")) ? 3500 : 900;
    QTimer::singleShot(delay, &w, [&] {
        if (cli.isSet(QStringLiteral("hover"))) youtube->hoverRowForShots(cli.value(QStringLiteral("hover")).toInt());
        for (Page* p : more) {
            if (auto* sp = qobject_cast<ServerPage*>(p); sp && cli.isSet(QStringLiteral("server-sample"))) sp->showSampleForScreenshot();
            if (auto* tp = qobject_cast<TorrentsPage*>(p); tp && cli.isSet(QStringLiteral("search-sample"))) tp->showSearchSampleForScreenshot();
        }
        QWidget* target = &w;
        SettingsDialog* dlg = nullptr;
        if (cli.isSet(QStringLiteral("settings-page"))) {
            dlg = new SettingsDialog(s, true, {}, nullptr, nullptr, &w, w.shortcuts());
            dlg->setAttribute(Qt::WA_DontShowOnScreen);
            dlg->showPage(SettingsDialog::Page(cli.value(QStringLiteral("settings-page")).toInt()));
            dlg->show();
            target = dlg;
        }
        QTimer::singleShot(250, &w, [&, target, dlg] {
            rc = target->grab().save(out) ? 0 : 1;
            if (rc != 0) fprintf(stderr, "Can't save %s\n", qPrintable(out));
            delete dlg;
            app.quit();
        });
    });
    app.exec();
    return rc;
}

}  // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral(APP_NAME));
    QApplication::setOrganizationName(QStringLiteral(APP_ORG));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));
    themes::installStyle();
    QApplication::setFont(QFont(QStringLiteral("Segoe UI"), 10));

    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("Downloads, sorts and names media for a Jellyfin library."));
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOption({QStringLiteral("data-folder"), QStringLiteral("Use this app data folder for this run only."), QStringLiteral("folder")});
    cli.addOption({QStringLiteral("screenshot"), QStringLiteral("Paint the window off-screen into a PNG file and quit."), QStringLiteral("file")});
    cli.addOption({QStringLiteral("theme"), QStringLiteral("With --screenshot: the theme's key."), QStringLiteral("key")});
    cli.addOption({QStringLiteral("size"), QStringLiteral("With --screenshot: the window's size, such as 1500x880."), QStringLiteral("WxH")});
    cli.addOption({QStringLiteral("page"), QStringLiteral("With --screenshot: the page shown (youtube, staging)."), QStringLiteral("key")});
    cli.addOption({QStringLiteral("torrent-engine"), QStringLiteral("With --screenshot: the Torrents page's engine (qbittorrent, builtin)."), QStringLiteral("key")});
    cli.addOption({QStringLiteral("sample-root"), QStringLiteral("With --screenshot: where the sample Downloads and Ready folders are made."), QStringLiteral("folder")});
    cli.addOption({QStringLiteral("channel"), QStringLiteral("With --screenshot: the channel to show (0 is the first)."), QStringLiteral("n")});
    cli.addOption({QStringLiteral("hover"), QStringLiteral("With --screenshot: show the thumbnail of this row."), QStringLiteral("row")});
    cli.addOption({QStringLiteral("fold"), QStringLiteral("With --screenshot: cards to fold, as page/TITLE."), QStringLiteral("titles")});
    cli.addOption({QStringLiteral("lock"), QStringLiteral("With --screenshot: cards locked one by one, as page/TITLE."), QStringLiteral("titles")});
    cli.addOption({QStringLiteral("lock-all"), QStringLiteral("With --screenshot: Lock Cards on.")});
    cli.addOption({QStringLiteral("left-cards"), QStringLiteral("With --screenshot: the left column's cards of the page shown, top to bottom."), QStringLiteral("titles")});
    cli.addOption({QStringLiteral("right-cards"), QStringLiteral("With --screenshot: the right column's cards of the page shown, top to bottom."), QStringLiteral("titles")});
    cli.addOption({QStringLiteral("left-width"), QStringLiteral("With --screenshot: the left column's width (px) on the page shown."), QStringLiteral("px")});
    cli.addOption({QStringLiteral("sidebar-width"), QStringLiteral("With --screenshot: the sidebar's width (px)."), QStringLiteral("px")});
    cli.addOption({QStringLiteral("download"), QStringLiteral("With --screenshot: a download running.")});
    cli.addOption({QStringLiteral("server-sample"), QStringLiteral("With --screenshot: the Server page's file manager with made-up folders.")});
    cli.addOption({QStringLiteral("search-sample"), QStringLiteral("With --screenshot: the Torrents page's search with made-up results.")});
    cli.addOption({QStringLiteral("settings-page"), QStringLiteral("With --screenshot: the Settings window at this page."), QStringLiteral("n")});
    cli.addOption({QStringLiteral("sample"), QStringLiteral("Open made-up sample channels whose downloads are only simulated (nothing is saved).")});
    cli.addOption({QStringLiteral("update-all"), QStringLiteral("Check every channel and download what's chosen, with no window, then quit "
                                                                "(for Windows Task Scheduler). The log goes to update-all.log in the app data folder.")});
    cli.addOption({QStringLiteral("check-sqlite"), QStringLiteral("Check that the IMDb title list can be read (SQLite), print yes or no, and quit.")});
    cli.process(app);

    if (cli.isSet(QStringLiteral("check-sqlite"))) {
        const bool ok = QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE"));
        QFile out;
        if (out.open(stdout, QIODevice::WriteOnly)) out.write(ok ? "yes\n" : "no\n");
        return ok ? 0 : 1;
    }
    if (cli.isSet(QStringLiteral("screenshot"))) return screenshot(app, cli);

    const bool unattended = cli.isSet(QStringLiteral("update-all"));
    if (unattended) {
#ifdef Q_OS_WIN
        // A Windows program with a window prints nothing; started from a console, it prints there.
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
#endif
        // Never the first-run window here: an unattended run needs the folder chosen before.
        const QString remembered = cli.isSet(QStringLiteral("data-folder")) ? cli.value(QStringLiteral("data-folder")) : appdata::rememberedChoice();
        if (remembered.isEmpty() || remembered == QLatin1String("<none>")) {
            fprintf(stderr, "No app data folder chosen yet: start " APP_NAME " once normally first.\n");
            return 2;
        }
        if (appdata::resolve(remembered, nullptr).isEmpty()) {
            fprintf(stderr, "Can't use the app data folder %s\n", qPrintable(remembered));
            return 2;
        }
    } else if (appdata::resolve(cli.value(QStringLiteral("data-folder")), nullptr).isEmpty()) {
        return 0;   // first run cancelled
    }
    Settings settings;
    settings.load(appdata::settingsFile());
    // A server already trusted with OpenSSH on this PC (`ssh user@host`) isn't asked about again; the file is only read.
    core::SshSession::setAlsoTrusted(QDir::home().filePath(QStringLiteral(".ssh/known_hosts")));

    Tools tools(QDir(appdata::folder()).filePath(QStringLiteral("tools")));
    core::YtDlpEngine realEngine;
    core::SampleEngine sampleEngine;
    const bool sample = cli.isSet(QStringLiteral("sample"));
    core::Engine* engine = sample ? static_cast<core::Engine*>(&sampleEngine) : &realEngine;
    realEngine.setTools(tools.paths());
    realEngine.setWorkFolder(QDir(appdata::folder()).filePath(QStringLiteral("work")));

    if (unattended) {
        YouTubePage page(settings, engine, &tools);
        page.setChannels(core::loadChannels(QDir(appdata::folder()).filePath(QStringLiteral("channels.json")), settings.defaults));
        QObject::connect(&page, &YouTubePage::unattendedDone, &app, [&app](int code) { app.exit(code); });
        QTimer::singleShot(0, &page, [&page] { page.runUnattended(); });
        return app.exec();
    }

    auto* youtube = new YouTubePage(settings, engine, sample ? nullptr : &tools);
    auto* staging = new StagingPage(settings);
    MainWindow* wp = nullptr;
    const QList<Page*> more = serverPages(settings, &wp, staging);
    MainWindow w(settings, youtube, staging, more);
    wp = &w;
    if (sample) youtube->setChannels(core::sampleChannels(sampleDefaults(settings)));
    else youtube->setChannels(core::loadChannels(QDir(appdata::folder()).filePath(QStringLiteral("channels.json")), settings.defaults));
    w.show();
    // The chosen torrent engine connects by itself (the built-in one picks up its torrents where they stopped).
    if (!sample)
        for (Page* p : more)
            if (auto* t = qobject_cast<TorrentsPage*>(p)) QTimer::singleShot(0, t, &TorrentsPage::startIfChosen);
    return app.exec();
}
