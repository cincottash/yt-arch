// rsync, run through WSL (Windows has no rsync of its own): the command line, Windows paths as WSL sees them, and
// rsync's progress lines read back.
#pragma once

#include <QString>
#include <QStringList>

namespace core::rsync {

// D:\Media\Ready -> /mnt/d/Media/Ready (WSL's view of a Windows drive). A path that's already a Unix one is kept.
QString wslPath(const QString& windowsPath);

struct Options {
    QString source;            // a local folder (Windows path); its contents are sent
    QString destination;       // "user@host:/path" or a local folder (Windows path)
    int port = 22;             // for a server
    QString identity;          // the key ssh signs in with, as WSL sees it ("~/.ssh/yt-arch_ed25519"); empty: ssh's own
    bool dryRun = false;       // list what would be sent, send nothing
    bool removeSent = false;   // take sent files out of the source folder
    QStringList leaveOut;      // files not sent, relative to the source ("Show/S01/E01.mkv")
};
// The arguments for wsl.exe: "--exec rsync ..." (no shell in between, so names with spaces and quotes are safe).
QStringList wslArgs(const Options& o);

struct Progress {
    qint64 bytes = 0;          // sent so far
    int percent = 0;
    QString speed;             // as rsync writes it: "11.23MB/s"
    QString timeLeft;          // "0:01:23"
};
// One line of --info=progress2: "  1,234,567  45%   11.23MB/s    0:00:12 (xfr#2, to-chk=5/9)".
bool parseProgress(const QString& line, Progress* p);
// A plain-words reason for rsync's exit code (and its last error line).
QString explain(int exitCode, const QString& lastErrorLine);

}  // namespace core::rsync
