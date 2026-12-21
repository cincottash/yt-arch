#include "RemoteOps.h"

#include "Ssh.h"

#include <QRegularExpression>
#include <QUrl>

namespace core::remote {

namespace {
QString q(const QString& s) { return shellQuote(s); }

QString quoted(const QStringList& paths)
{
    QStringList out;
    for (const QString& p : paths) out << q(p);
    return out.join(QLatin1Char(' '));
}

// "./name": a name that starts with "-" is never taken for an option (zip has no "--").
QString dotSlash(const QString& name) { return name.startsWith(QLatin1Char('/')) ? name : QStringLiteral("./") + name; }

QString lowerSuffixKind(const QString& name)
{
    const QString n = name.toLower();
    for (const char* s : {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tgz", ".tbz2", ".txz", ".tar"})
        if (n.endsWith(QLatin1String(s))) return QStringLiteral("tar");
    if (n.endsWith(QLatin1String(".zip"))) return QStringLiteral("zip");
    if (n.endsWith(QLatin1String(".7z"))) return QStringLiteral("7z");
    if (n.endsWith(QLatin1String(".rar"))) return QStringLiteral("rar");
    return {};
}
}  // namespace

QString stoppable(const QString& command)
{
    // The job runs in its own process group (set -m), so Stop ends cp, tar or find with it, not only the shell
    // around them. fd 3 is the channel's input: it ends when the app closes the channel.
    return QStringLiteral("set -m; exec 3<&0; sh -c %1 </dev/null & p=$!; "
                          "( read -r _ <&3; kill -TERM -$p 2>/dev/null; sleep 2; kill -KILL -$p 2>/dev/null ) >/dev/null 2>&1 </dev/null & r=$!; "
                          "wait $p; s=$?; kill $r 2>/dev/null; exit $s")
        .arg(q(command));
}

// ---- Properties ----

QString propsCommand(const QStringList& paths)
{
    // One pass of find over a folder: its files' sizes added up (what Explorer calls Size), the space everything
    // takes on disk, and how many files and folders are inside.
    return QStringLiteral(
               "for p in %1; do printf 'PROP\\t%s\\n' \"$p\"; "
               "stat --printf='STAT\\t%F\\t%U\\t%G\\t%a\\t%A\\t%s\\t%Y\\t%X\\n' -- \"$p\" 2>/dev/null || { echo MISSING; continue; }; "
               "if [ -L \"$p\" ]; then printf 'LINK\\t%s\\n' \"$(readlink -- \"$p\")\"; fi; "
               "if [ -d \"$p\" ] && [ ! -L \"$p\" ]; then "
               "find \"$p\" -printf '%y %s %k\\n' 2>/dev/null | awk '{ if ($1 == \"f\") { f++; b += $2 } else if ($1 == \"d\") d++; k += $3 } "
               "END { printf \"SIZE\\t%.0f\\t%.0f\\t%.0f\\t%.0f\\n\", b, k * 1024, f, (d > 0 ? d - 1 : 0) }'; "
               "else printf 'SIZE\\t%s\\t%s\\t0\\t0\\n' \"$(stat -c %s -- \"$p\")\" \"$(( $(du -sk -- \"$p\" 2>/dev/null | cut -f1) * 1024 ))\"; fi; "
               "df -kP -- \"$p\" 2>/dev/null | tail -n 1 | awk '{ printf \"DF\\t%.0f\\t%.0f\\t%s\\n\", $2 * 1024, $4 * 1024, $6 }'; "
               "done")
        .arg(quoted(paths));
}

QList<Props> parseProps(const QString& output)
{
    QList<Props> out;
    for (const QString& line : output.split(QLatin1Char('\n'))) {
        const QStringList f = line.split(QLatin1Char('\t'));
        const QString tag = f.value(0).trimmed();
        if (tag == QLatin1String("PROP")) {
            Props p;
            p.path = f.value(1);
            out << p;
            continue;
        }
        if (out.isEmpty()) continue;
        Props& p = out.last();
        if (tag == QLatin1String("STAT") && f.size() >= 9) {
            p.ok = true;
            p.type = f.at(1);
            p.owner = f.at(2);
            p.group = f.at(3);
            p.mode = f.at(4).toInt(nullptr, 8);
            p.modeText = f.at(5);
            p.bytes = f.at(6).toLongLong();
            p.modified = QDateTime::fromSecsSinceEpoch(f.at(7).toLongLong());
            p.accessed = QDateTime::fromSecsSinceEpoch(f.at(8).toLongLong());
        } else if (tag == QLatin1String("LINK")) {
            p.linkTarget = f.value(1);
        } else if (tag == QLatin1String("SIZE") && f.size() >= 5) {
            p.bytes = f.at(1).toLongLong();
            p.diskBytes = f.at(2).toLongLong();
            p.files = f.at(3).toLongLong();
            p.folders = f.at(4).toLongLong();
        } else if (tag == QLatin1String("DF") && f.size() >= 4) {
            p.diskTotal = f.at(1).toLongLong();
            p.freeBytes = f.at(2).toLongLong();
            p.mountPoint = f.at(3).trimmed();
        }
    }
    return out;
}

// ---- Copy, move ----

QString copyPairsCommand(const QList<QPair<QString, QString>>& pairs)
{
    // -T: a folder copied onto a folder of the same name is merged into it (not put inside it).
    QStringList parts;
    for (const auto& [from, to] : pairs)
        parts << QStringLiteral("cp -a -T -- %1 %2 || { echo \"FAIL\\t\"%1; s=1; }").arg(q(from), q(to));
    return QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
}

QString movePairsCommand(const QList<QPair<QString, QString>>& pairs)
{
    // mv -T can't replace a folder that has things in it: then it's merged (copied over), and the original removed
    // only once that copy succeeded.
    QStringList parts;
    for (const auto& [from, to] : pairs)
        parts << QStringLiteral("{ mv -T -- %1 %2 2>/dev/null || { [ -d %1 ] && [ -d %2 ] && cp -a -T -- %1 %2 && rm -rf -- %1; }; } "
                                "|| { echo \"FAIL\\t\"%1; s=1; }")
                     .arg(q(from), q(to));
    return QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
}

QString moveBackCommand(const QList<QPair<QString, QString>>& pairs)
{
    QStringList parts;
    for (const auto& [from, to] : pairs)
        parts << QStringLiteral("{ [ ! -e %2 ] && [ ! -L %2 ] && mv -T -- %1 %2; } || { echo \"FAIL\\t\"%1; s=1; }").arg(q(from), q(to));
    return QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
}

QString existingCommand(const QString& folder, const QStringList& names)
{
    return QStringLiteral("cd -- %1 && for n in %2; do if [ -e \"$n\" ] || [ -L \"$n\" ]; then printf '%s\\n' \"$n\"; fi; done")
        .arg(q(folder), quoted(names));
}

QString freeName(const QString& name, const QStringList& taken, bool isDir, bool copyWording)
{
    QString base = name, ext;
    if (!isDir) {
        const QString lower = name.toLower();
        int dot = -1;
        for (const char* d : {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst"})
            if (lower.endsWith(QLatin1String(d)) && lower.size() > int(qstrlen(d))) dot = int(name.size() - qstrlen(d));
        if (dot < 0) dot = int(name.lastIndexOf(QLatin1Char('.')));
        if (dot > 0) {
            base = name.left(dot);
            ext = name.mid(dot);
        }
    }
    for (int i = 1; i < 10000; ++i) {
        QString candidate;
        if (copyWording) candidate = i == 1 ? QStringLiteral("%1 (Copy)%2").arg(base, ext) : QStringLiteral("%1 (Copy %2)%3").arg(base).arg(i).arg(ext);
        else candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(i + 1).arg(ext);
        if (!taken.contains(candidate)) return candidate;
    }
    return name + QStringLiteral(" (Copy)");
}

// ---- Trash ----

QString trashCommand(const QStringList& paths)
{
    return QStringLiteral(
               "if command -v gio >/dev/null 2>&1; then s=0; for p in %1; do gio trash -- \"$p\" 2>/dev/null || { echo \"FAIL\\t$p\"; s=1; }; done; exit $s; fi; "
               "t=\"$HOME/.local/share/Trash\"; mkdir -p \"$t/files\" \"$t/info\" || exit 1; s=0; "
               "for p in %1; do b=$(basename -- \"$p\"); n=\"$b\"; i=1; "
               "while [ -e \"$t/files/$n\" ] || [ -e \"$t/info/$n.trashinfo\" ]; do i=$((i+1)); n=\"$b.$i\"; done; "
               "a=\"$(cd -- \"$(dirname -- \"$p\")\" && pwd)/$b\"; "
               "printf '[Trash Info]\\nPath=%s\\nDeletionDate=%s\\n' \"$a\" \"$(date +%Y-%m-%dT%H:%M:%S)\" > \"$t/info/$n.trashinfo\" "
               "&& mv -- \"$p\" \"$t/files/$n\" || { echo \"FAIL\\t$p\"; s=1; }; done; exit $s")
        .arg(quoted(paths));
}

QString trashListCommand()
{
    // The home Trash and each drive's own (.Trash-<uid>, or .Trash/<uid>), as the freedesktop.org spec has them.
    return QStringLiteral(
        "u=$(id -u); { echo \"$HOME/.local/share/Trash\"; df -P 2>/dev/null | awk 'NR > 1 { print $6 }' | "
        "while read -r m; do echo \"$m/.Trash-$u\"; echo \"$m/.Trash/$u\"; done; } | sort -u | while read -r t; do "
        "[ -d \"$t/info\" ] || continue; for i in \"$t\"/info/*.trashinfo; do [ -f \"$i\" ] || continue; "
        "n=$(basename -- \"$i\" .trashinfo); f=\"$t/files/$n\"; [ -e \"$f\" ] || [ -L \"$f\" ] || continue; "
        "o=$(sed -n 's/^Path=//p' \"$i\" | head -n 1); d=$(sed -n 's/^DeletionDate=//p' \"$i\" | head -n 1); "
        "if [ -d \"$f\" ] && [ ! -L \"$f\" ]; then k=d; s=$(du -sb -- \"$f\" 2>/dev/null | cut -f1); else k=f; s=$(stat -c %s -- \"$f\" 2>/dev/null); fi; "
        "printf 'TRASH\\t%s\\t%s\\t%s\\t%s\\t%s\\t%s\\n' \"$t\" \"$n\" \"$o\" \"$d\" \"$s\" \"$k\"; done; done");
}

QList<TrashItem> parseTrashList(const QString& output)
{
    QList<TrashItem> out;
    for (const QString& line : output.split(QLatin1Char('\n'))) {
        const QStringList f = line.split(QLatin1Char('\t'));
        if (f.value(0) != QLatin1String("TRASH") || f.size() < 7) continue;
        TrashItem t;
        t.trashDir = f.at(1);
        t.name = f.at(2);
        // The spec writes the path %-encoded; a drive's own Trash writes it from the drive's top folder.
        QString orig = QUrl::fromPercentEncoding(f.at(3).toUtf8());
        if (!orig.startsWith(QLatin1Char('/'))) {
            QString top = t.trashDir;
            static const QRegularExpression own(QStringLiteral("/\\.Trash-\\d+$")), shared(QStringLiteral("/\\.Trash/\\d+$"));
            top.remove(own);
            top.remove(shared);
            orig = joinRemote(top.isEmpty() ? QStringLiteral("/") : top, orig);
        }
        t.originalPath = orig;
        t.deleted = QDateTime::fromString(f.at(4).trimmed(), Qt::ISODate);
        t.bytes = f.at(5).toLongLong();
        t.isDir = f.at(6).trimmed() == QLatin1String("d");
        out << t;
    }
    return out;
}

QString restoreCommand(const QList<TrashItem>& items)
{
    QStringList parts;
    for (const TrashItem& t : items) {
        const QString file = q(t.trashDir + QStringLiteral("/files/") + t.name), info = q(t.trashDir + QStringLiteral("/info/") + t.name + QStringLiteral(".trashinfo"));
        const QString to = q(t.originalPath);
        parts << QStringLiteral("if [ -e %1 ] || [ -L %1 ]; then echo \"EXISTS\\t\"%1; s=1; "
                                "else mkdir -p -- \"$(dirname -- %1)\" && mv -T -- %2 %1 && rm -f -- %3 || { echo \"FAIL\\t\"%1; s=1; }; fi")
                     .arg(to, file, info);
    }
    return QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
}

QString deleteFromTrashCommand(const QList<TrashItem>& items)
{
    QStringList parts;
    for (const TrashItem& t : items) {
        // Only ever inside a Trash folder's files/ and info/.
        if (t.name.isEmpty() || t.name.contains(QLatin1Char('/')) || t.name == QLatin1String("..") || t.name == QLatin1String(".")) continue;
        const QString file = q(t.trashDir + QStringLiteral("/files/") + t.name), info = q(t.trashDir + QStringLiteral("/info/") + t.name + QStringLiteral(".trashinfo"));
        parts << QStringLiteral("{ rm -rf -- %1 && rm -f -- %2; } || { echo \"FAIL\\t\"%1; s=1; }").arg(file, info);
    }
    if (parts.isEmpty()) return QStringLiteral("true");
    return QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
}

// ---- Archives ----

QString compressCommand(const QString& folder, const QStringList& names, const QString& archiveName, ArchiveKind kind)
{
    QStringList items;
    for (const QString& n : names) items << q(dotSlash(n));
    const QString list = items.join(QLatin1Char(' '));
    const QString archive = q(dotSlash(archiveName));
    if (kind == ArchiveKind::TarGz) return QStringLiteral("cd -- %1 && tar -czf %2 %3").arg(q(folder), archive, list);
    // zip when it's there, else Python's own zip module (Ubuntu always has python3).
    return QStringLiteral("cd -- %1 && if command -v zip >/dev/null 2>&1; then zip -r -q -y %2 %3; "
                          "elif command -v python3 >/dev/null 2>&1; then python3 -m zipfile -c %2 %3; "
                          "else echo 'Neither zip nor python3 is on the server.' >&2; exit 127; fi")
        .arg(q(folder), archive, list);
}

bool isArchive(const QString& name) { return !lowerSuffixKind(name).isEmpty(); }

QString archiveBaseName(const QString& name)
{
    const QString lower = name.toLower();
    for (const char* s : {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tgz", ".tbz2", ".txz", ".tar", ".zip", ".7z", ".rar"})
        if (lower.endsWith(QLatin1String(s)) && lower.size() > int(qstrlen(s))) return name.left(name.size() - int(qstrlen(s)));
    return name;
}

QString extractCommand(const QString& archive, const QString& destFolder)
{
    // Never over files that are there already (tar --skip-old-files, unzip -n, 7z -aos, unrar -o-).
    const QString a = q(archive), d = q(destFolder);
    const QString kind = lowerSuffixKind(archive);
    QString run;
    if (kind == QLatin1String("tar")) run = QStringLiteral("tar --skip-old-files -xf %1 -C %2").arg(a, d);
    else if (kind == QLatin1String("zip"))
        run = QStringLiteral("if command -v unzip >/dev/null 2>&1; then unzip -q -n %1 -d %2; "
                             "elif command -v python3 >/dev/null 2>&1; then python3 -m zipfile -e %1 %2; "
                             "else echo 'Neither unzip nor python3 is on the server.' >&2; exit 127; fi")
                  .arg(a, d);
    else if (kind == QLatin1String("7z"))
        run = QStringLiteral("if command -v 7z >/dev/null 2>&1; then 7z x -aos -bd -y -o%2 %1 >/dev/null; elif command -v 7za >/dev/null 2>&1; then 7za x -aos -bd -y -o%2 %1 >/dev/null; "
                             "else echo '7z isn'\\''t on the server (sudo apt install 7zip).' >&2; exit 127; fi")
                  .arg(a, d);
    else if (kind == QLatin1String("rar"))
        run = QStringLiteral("if command -v unrar >/dev/null 2>&1; then unrar x -o- -idq %1 %2/; elif command -v 7z >/dev/null 2>&1; then 7z x -aos -bd -y -o%2 %1 >/dev/null; "
                             "else echo 'unrar isn'\\''t on the server (sudo apt install unrar).' >&2; exit 127; fi")
                  .arg(a, d);
    else return QStringLiteral("echo 'Not an archive the app can open.' >&2; exit 1");
    return QStringLiteral("mkdir -p -- %1 && %2").arg(d, run);
}

// ---- Permissions and owner ----

QString chmodCommand(const QStringList& paths, int mode, bool recursive)
{
    return QStringLiteral("chmod %1%2 -- %3").arg(recursive ? QStringLiteral("-R ") : QString())
        .arg(QString::number(mode & 07777, 8).rightJustified(4, QLatin1Char('0')), quoted(paths));
}

QString chownCommand(const QStringList& paths, const QString& owner, const QString& group, bool recursive)
{
    const QString who = group.isEmpty() ? owner : owner + QLatin1Char(':') + group;
    return QStringLiteral("chown %1%2 -- %3").arg(recursive ? QStringLiteral("-R ") : QString(), q(who), quoted(paths));
}

QString modeText(int mode, bool isDir)
{
    QString s = isDir ? QStringLiteral("d") : QStringLiteral("-");
    const char* rwx = "rwx";
    for (int shift = 6; shift >= 0; shift -= 3)
        for (int b = 0; b < 3; ++b) s += (mode >> (shift + 2 - b)) & 1 ? QLatin1Char(rwx[b]) : QLatin1Char('-');
    return s;
}

// ---- Search ----

QString searchCommand(const QString& folder, const QString& text, bool hidden, int limit)
{
    QString pattern = text;
    static const QRegularExpression glob(QStringLiteral("([*?\\[\\]\\\\])"));
    pattern.replace(glob, QStringLiteral("\\\\1"));
    pattern = QLatin1Char('*') + pattern + QLatin1Char('*');
    const QString skipHidden = hidden ? QString() : QStringLiteral("-name '.*' -prune -o ");
    return QStringLiteral("cd -- %1 && find . -mindepth 1 %2-iname %3 -printf '%y\\t%s\\t%T@\\t%P\\n' 2>/dev/null | head -n %4")
        .arg(q(folder), skipHidden, q(pattern))
        .arg(limit);
}

QList<Found> parseSearch(const QString& output)
{
    QList<Found> out;
    for (const QString& line : output.split(QLatin1Char('\n'))) {
        const QStringList f = line.split(QLatin1Char('\t'));
        if (f.size() < 4 || f.at(3).isEmpty()) continue;
        Found x;
        x.isDir = f.at(0) == QLatin1String("d");
        x.isLink = f.at(0) == QLatin1String("l");
        x.size = f.at(1).toLongLong();
        x.modified = QDateTime::fromSecsSinceEpoch(qint64(f.at(2).toDouble()));
        x.relPath = f.mid(3).join(QLatin1Char('\t'));
        out << x;
    }
    return out;
}

// ---- Free space ----

QString freeSpaceCommand(const QString& folder) { return QStringLiteral("df -kP -- %1 2>/dev/null | tail -n 1").arg(q(folder)); }

bool parseFreeSpace(const QString& output, qint64* freeBytes, qint64* totalBytes)
{
    const QStringList f = output.trimmed().split(QRegularExpression(QStringLiteral("\\s+")));
    if (f.size() < 6) return false;
    bool ok1 = false, ok2 = false;
    const qint64 total = f.at(1).toLongLong(&ok1) * 1024, avail = f.at(3).toLongLong(&ok2) * 1024;
    if (!ok1 || !ok2) return false;
    if (freeBytes) *freeBytes = avail;
    if (totalBytes) *totalBytes = total;
    return true;
}

}  // namespace core::remote
