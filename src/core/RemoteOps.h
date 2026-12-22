// The file manager's work on the server, as shell commands run over SSH (one command for many files, done on the
// server itself: copying a folder never goes through this PC), and their output read back. No GUI, no network here,
// so every command can be tried with a local POSIX shell.
#pragma once

#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace core::remote {

// A command that ends when the SSH channel closes (Stop): it runs in the background while a reader waits on the
// channel's input, which ends when the app closes the channel, and then stops it. Its exit code is the command's.
QString stoppable(const QString& command);

// ---- Properties: sizes and counts worked out on the server ----
struct Props {
    QString path;
    bool ok = false;
    QString type;               // "directory", "regular file", "symbolic link", ...
    qint64 bytes = 0;           // the whole folder for a folder (du -sb), the file's size otherwise
    qint64 diskBytes = 0;       // the space it takes on disk (du -sk * 1024)
    qint64 files = 0, folders = 0;   // inside a folder, all the way down
    QString owner, group;
    int mode = 0;               // permission bits (0755)
    QString modeText;           // "drwxr-xr-x"
    QDateTime modified, accessed;
    QString linkTarget;         // a symbolic link's target
    qint64 freeBytes = -1, diskTotal = -1;   // the drive it's on
    QString mountPoint;
};
QString propsCommand(const QStringList& paths);
QList<Props> parseProps(const QString& output);

// ---- Copy, move, duplicate ----
// Each item to its full new path (from, to). A folder onto a folder of that name is merged into it. Prints
// "FAIL\t<from>" for each that didn't work; exit code 1 then.
QString copyPairsCommand(const QList<QPair<QString, QString>>& pairs);
QString movePairsCommand(const QList<QPair<QString, QString>>& pairs);
// Undo's moves: each only where nothing is at the target now (a file made there since is never written over).
QString moveBackCommand(const QList<QPair<QString, QString>>& pairs);
// Which of these names are already in the folder: prints each one found on its own line.
QString existingCommand(const QString& folder, const QStringList& names);
// "Movie.mkv" -> "Movie (Copy).mkv", then "Movie (Copy 2).mkv" ...; or "Movie (2).mkv" ... (keepBoth): the first
// not in taken. A folder's name keeps all its dots.
QString freeName(const QString& name, const QStringList& taken, bool isDir, bool copyWording);

// ---- Trash (the freedesktop.org Trash, as Ubuntu's own file manager keeps it) ----
// To the Trash: gio when the server has it (it picks the right Trash for each drive), else the home Trash by hand.
QString trashCommand(const QStringList& paths);
struct TrashItem {
    QString trashDir;           // ~/.local/share/Trash, or <drive>/.Trash-<uid>
    QString name;               // its name in files/
    QString originalPath;
    QDateTime deleted;
    qint64 bytes = 0;
    bool isDir = false;
};
QString trashListCommand();
QList<TrashItem> parseTrashList(const QString& output);
// Back where it was (not over a file that's there now: the restore then fails and says so).
QString restoreCommand(const QList<TrashItem>& items);
QString deleteFromTrashCommand(const QList<TrashItem>& items);   // gone for good (Empty Trash: every item listed)

// ---- Archives ----
enum class ArchiveKind { Zip, TarGz };
// Into folder/<archiveName>, holding the named items of folder.
QString compressCommand(const QString& folder, const QStringList& names, const QString& archiveName, ArchiveKind kind);
bool isArchive(const QString& name);
QString archiveBaseName(const QString& name);                     // "Show.S01.tar.gz" -> "Show.S01"
// Into destFolder (made if needed).
QString extractCommand(const QString& archive, const QString& destFolder);

// ---- Permissions and owner ----
QString chmodCommand(const QStringList& paths, int mode, bool recursive);
QString chownCommand(const QStringList& paths, const QString& owner, const QString& group, bool recursive);
QString modeText(int mode, bool isDir);                            // 0755 -> "rwxr-xr-x" (with d first for a folder)

// ---- Search below a folder ----
struct Found {
    QString relPath;            // from the folder searched: "Movies/Alien (1979)/Alien.mkv"
    bool isDir = false;
    bool isLink = false;
    qint64 size = 0;
    QDateTime modified;
};
QString searchCommand(const QString& folder, const QString& text, bool hidden, int limit);
QList<Found> parseSearch(const QString& output);

// ---- Free space where the folder is ----
QString freeSpaceCommand(const QString& folder);
bool parseFreeSpace(const QString& output, qint64* freeBytes, qint64* totalBytes);

}  // namespace core::remote
