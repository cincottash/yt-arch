#include "AppData.h"
#include "MainWindow.h"
#include "Settings.h"
#include "SettingsDialog.h"
#include "Themes.h"
#include "core/SampleEngine.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFont>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace {

// The preview's made-up channels are saved to the library folder of the settings, or to the system's Videos folder.
core::ChannelOptions sampleDefaults(const Settings& s)
{
    core::ChannelOptions d = s.defaults;
    if (d.folder.isEmpty())
        d.folder = QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).filePath(QStringLiteral("YouTube"));
    return d;
}

// --screenshot FILE.png: the window (or a dialog) painted off-screen with throwaway settings, saved, and the app quits.
// Never a dialog on the screen in this mode, even on bad input: problems go to stderr and the exit code.
int screenshot(QApplication& app, const QCommandLineParser& cli)
{
    const QString out = cli.value(QStringLiteral("screenshot"));
    QTemporaryDir tmp;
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
    core::SampleEngine engine;
    engine.bytesPerSecond = 60.0 * 1024 * 1024;
    MainWindow w(s, &engine);
    w.setAttribute(Qt::WA_DontShowOnScreen);
    w.setChannels(core::sampleChannels(sampleDefaults(s)));
    if (cli.isSet(QStringLiteral("channel"))) w.selectChannel(cli.value(QStringLiteral("channel")).toInt());
    int width = 1320, height = 860;
    if (cli.isSet(QStringLiteral("size"))) {
        const QStringList wh = cli.value(QStringLiteral("size")).split(QLatin1Char('x'));
        if (wh.size() == 2) {
            width = wh.at(0).toInt();
            height = wh.at(1).toInt();
        }
    }
    w.resize(width, height);
    w.show();
    if (cli.isSet(QStringLiteral("download"))) w.startDownload();
    int rc = 1;
    int delay = cli.isSet(QStringLiteral("download")) ? 3500 : 600;
    QTimer::singleShot(delay, &w, [&] {
        if (cli.isSet(QStringLiteral("hover"))) w.hoverRowForShots(cli.value(QStringLiteral("hover")).toInt());
        QWidget* target = &w;
        SettingsDialog* dlg = nullptr;
        if (cli.isSet(QStringLiteral("settings-page"))) {
            dlg = new SettingsDialog(s, true, {}, &w);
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
    cli.setApplicationDescription(QStringLiteral("Downloads YouTube channels into a Jellyfin library."));
    cli.addHelpOption();
    cli.addVersionOption();
    cli.addOption({QStringLiteral("data-folder"), QStringLiteral("Use this app data folder for this run only."), QStringLiteral("folder")});
    cli.addOption({QStringLiteral("screenshot"), QStringLiteral("Paint the window off-screen into a PNG file and quit."), QStringLiteral("file")});
    cli.addOption({QStringLiteral("theme"), QStringLiteral("With --screenshot: the theme's key."), QStringLiteral("key")});
    cli.addOption({QStringLiteral("size"), QStringLiteral("With --screenshot: the window's size, such as 1320x860."), QStringLiteral("WxH")});
    cli.addOption({QStringLiteral("channel"), QStringLiteral("With --screenshot: the channel to show (0 is the first)."), QStringLiteral("n")});
    cli.addOption({QStringLiteral("hover"), QStringLiteral("With --screenshot: show the thumbnail of this row."), QStringLiteral("row")});
    cli.addOption({QStringLiteral("fold"), QStringLiteral("With --screenshot: cards to fold, by title."), QStringLiteral("titles")});
    cli.addOption({QStringLiteral("download"), QStringLiteral("With --screenshot: a download running.")});
    cli.addOption({QStringLiteral("settings-page"), QStringLiteral("With --screenshot: the Settings window at this page."), QStringLiteral("n")});
    cli.process(app);

    if (cli.isSet(QStringLiteral("screenshot"))) return screenshot(app, cli);

    if (appdata::resolve(cli.value(QStringLiteral("data-folder")), nullptr).isEmpty()) return 0;   // first run cancelled
    Settings settings;
    settings.load(appdata::settingsFile());

    core::SampleEngine engine;   // the preview build: made-up channels, simulated downloads
    MainWindow w(settings, &engine);
    w.setChannels(core::sampleChannels(sampleDefaults(settings)));
    w.show();
    return app.exec();
}
