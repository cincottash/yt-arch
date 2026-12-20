// The app data folder: chosen by the user at first run (or "don't keep app data": a temporary folder deleted on
// close). The choice itself is remembered where the app can find it before anything else is opened:
// Windows registry HKCU\Software\<org>\<app>\DataFolder, elsewhere ~/.config/<app>/data_folder.
#pragma once

#include <QString>

class QWidget;

namespace appdata {

QString suggestedFolder();
QString rememberedChoice();                 // empty if never chosen; "<none>" for "don't keep"
void rememberChoice(const QString& folder);
// Resolve the folder to use: --data-folder override, the remembered choice, or ask (first run).
// Returns an empty string if the user cancelled the first-run dialog.
QString resolve(const QString& override, QWidget* parent);
bool isTemporary();
QString settingsFile();                     // <folder>/settings.json
QString folder();
// File > Settings > Change app data folder: ask, move settings.json, remember. False if cancelled.
bool change(QWidget* parent, QString* message);

#ifdef APP_OLD_NAME
// Optional, only for an app that was renamed: compiled in when CMakeLists.txt defines APP_OLD_NAME (the name the
// app had before). A new app leaves that line commented out and none of this exists.
//
// At the first start under the new name (nothing remembered yet), the old name's folder choice is taken over: a
// folder named after the old name (in any case) is copied to one named after the new name beside it (the old one
// stays as it is; a new-name folder that already exists is used without copying; if the copy fails the old folder
// stays in use), any other folder is kept, and "don't keep" stays "don't keep".
//
// It writes the registry (or ~/.config) and may copy a folder, so only main.cpp calls it, at a normal start,
// before resolve(): after the --screenshot branch has returned, not with --data-folder, never from tests.
//     appdata::TakenOver takenOver;
//     if (!cli.isSet(dataFolder)) takenOver = appdata::takeOverOldName();
//     const QString folder = appdata::resolve(cli.value(dataFolder), nullptr);
//     ...
//     MainWindow w(settings);
//     if (const QString n = appdata::describe(takenOver); !n.isEmpty()) w.note(n);   // the window's Activity log
struct TakenOver {
    bool any = false;        // there was a choice under the old name
    QString from, to;        // the old folder and the one used now (the same if kept; empty for "don't keep")
};
TakenOver takeOverOldName();
// A line for the Activity log about it (empty if nothing was taken over)
QString describe(const TakenOver& t);
// The folder to use instead of `oldFolder` (copying it there first when it's named after the old name); the old
// folder itself if it can't be copied. Exposed for tests, which give it a temporary folder.
QString adoptOldFolder(const QString& oldFolder);
#endif

}  // namespace appdata
