// Key sign-in, set up once with the password: a key pair on this PC (OpenSSH's usual ~/.ssh/id_ed25519, made by
// ssh-keygen, or the one already there), its public half added to the server's ~/.ssh/authorized_keys, and a copy of
// the key in WSL for rsync. No GUI here.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace core::sshkeys {

QString defaultKeyPath();                         // ~/.ssh/id_ed25519
QString keygenProgram();                          // ssh-keygen (Windows' own OpenSSH, or on PATH); empty: none

// Makes an ed25519 key without a passphrase at path (and path.pub). An existing key is never replaced: true at once.
bool makeKey(const QString& path, const QString& comment, QString* error, bool* made = nullptr);
// The key's public line ("ssh-ed25519 AAAA... comment") from path.pub, or made from the private key by ssh-keygen.
QString publicKeyLine(const QString& path, QString* error);

// The shell command (run on the server) that adds the public line to ~/.ssh/authorized_keys once, with the
// permissions sshd insists on. Running it again changes nothing.
QString installCommand(const QString& publicLine);

// The copy in WSL, which rsync signs in with: ~/.ssh/yt-arch_ed25519 (WSL's own keys are left alone).
QString wslIdentity();                            // "~/.ssh/yt-arch_ed25519", as ssh -i takes it
QStringList wslCopyArgs();                        // wsl.exe's arguments; the key's bytes go to its input
QByteArray wslKeyBytes(const QByteArray& keyFile);  // the private key with Unix line ends (OpenSSH in WSL wants them)

}  // namespace core::sshkeys
