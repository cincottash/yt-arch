#include "SshKeys.h"

#include "Ssh.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace core::sshkeys {

QString defaultKeyPath() { return QDir(QDir::home().filePath(QStringLiteral(".ssh"))).filePath(QStringLiteral("id_ed25519")); }

QString keygenProgram()
{
#ifdef Q_OS_WIN
    // Windows 10 and 11 ship OpenSSH here; Git's own ssh-keygen on PATH would do too.
    const QString system = QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"))).filePath(QStringLiteral("System32/OpenSSH/ssh-keygen.exe"));
    if (QFileInfo::exists(system)) return system;
#endif
    return QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
}

bool makeKey(const QString& path, const QString& comment, QString* error, bool* made)
{
    if (made) *made = false;
    if (QFileInfo::exists(path)) return true;   // never replaced: other programs may sign in with it
    const QString keygen = keygenProgram();
    if (keygen.isEmpty()) {
        if (error) *error = QStringLiteral("ssh-keygen wasn't found. On Windows it comes with the OpenSSH Client (Settings > Apps > Optional Features).");
        return false;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QProcess p;
    p.start(keygen, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("ed25519"), QStringLiteral("-N"), QString(),
                     QStringLiteral("-C"), comment, QStringLiteral("-f"), QDir::toNativeSeparators(path)});
    if (!p.waitForStarted(10000) || !p.waitForFinished(30000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0 ||
        !QFileInfo::exists(path)) {
        if (error) {
            const QString why = QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
            *error = QStringLiteral("ssh-keygen couldn't make the key%1").arg(why.isEmpty() ? QStringLiteral(".") : QStringLiteral(": ") + why);
        }
        if (p.state() != QProcess::NotRunning) p.kill();
        return false;
    }
    if (made) *made = true;
    return true;
}

QString publicKeyLine(const QString& path, QString* error)
{
    QFile pub(path + QStringLiteral(".pub"));
    if (pub.open(QIODevice::ReadOnly)) {
        const QString line = QString::fromUtf8(pub.readAll()).trimmed();
        if (line.startsWith(QLatin1String("ssh-")) || line.startsWith(QLatin1String("ecdsa-"))) return line.section(QLatin1Char('\n'), 0, 0).trimmed();
    }
    // No .pub beside it: ssh-keygen works it out from the private key (which must have no passphrase then).
    const QString keygen = keygenProgram();
    if (!keygen.isEmpty()) {
        QProcess p;
        p.start(keygen, {QStringLiteral("-y"), QStringLiteral("-P"), QString(), QStringLiteral("-f"), QDir::toNativeSeparators(path)});
        if (p.waitForFinished(15000) && p.exitCode() == 0) {
            const QString line = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
            if (!line.isEmpty()) return line;
        }
    }
    if (error) *error = QStringLiteral("The public half of %1 couldn't be read.").arg(QDir::toNativeSeparators(path));
    return {};
}

QString installCommand(const QString& publicLine)
{
    const QString key = shellQuote(publicLine.trimmed());
    // A file without a newline at its end gets one first, so the key starts a line of its own.
    return QStringLiteral("umask 077; mkdir -p ~/.ssh && touch ~/.ssh/authorized_keys && chmod 700 ~/.ssh && "
                          "chmod 600 ~/.ssh/authorized_keys && "
                          "if ! grep -qxF %1 ~/.ssh/authorized_keys; then "
                          "if [ -s ~/.ssh/authorized_keys ] && [ -n \"$(tail -c 1 ~/.ssh/authorized_keys)\" ]; then echo >> ~/.ssh/authorized_keys; fi; "
                          "printf '%s\\n' %1 >> ~/.ssh/authorized_keys; fi")
        .arg(key);
}

QString wslIdentity() { return QStringLiteral("~/.ssh/yt-arch_ed25519"); }

QStringList wslCopyArgs()
{
    // Written beside it first and moved into place, so a half-written key is never used; mode 600 (umask), which
    // ssh insists on.
    return {QStringLiteral("--exec"), QStringLiteral("sh"), QStringLiteral("-c"),
            QStringLiteral("umask 077; mkdir -p \"$HOME/.ssh\" && cat > \"$HOME/.ssh/yt-arch_ed25519.part\" && "
                           "mv -f \"$HOME/.ssh/yt-arch_ed25519.part\" \"$HOME/.ssh/yt-arch_ed25519\" && "
                           "chmod 600 \"$HOME/.ssh/yt-arch_ed25519\"")};
}

QByteArray wslKeyBytes(const QByteArray& keyFile)
{
    QByteArray b = keyFile;
    b.replace("\r\n", "\n");
    if (!b.endsWith('\n')) b += '\n';
    return b;
}

}  // namespace core::sshkeys
