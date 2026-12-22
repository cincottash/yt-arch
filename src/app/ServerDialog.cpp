#include "ServerDialog.h"

#include "FileDialogs.h"
#include "Net.h"
#include "core/SshKeys.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

ServerDialog::ServerDialog(const core::SshProfile& p, const QStringList& existingNames, QWidget* parent)
    : QDialog(parent), m_names(existingNames)
{
    setWindowTitle(p.name.isEmpty() ? QStringLiteral("Add Server") : QStringLiteral("Server Settings"));
    auto* v = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    m_name = new QLineEdit(p.name);
    m_name->setPlaceholderText(QStringLiteral("Media Server"));
    m_host = new QLineEdit(p.host);
    m_host->setPlaceholderText(QStringLiteral("192.168.1.20 or media.example.org"));
    m_host->setToolTip(QStringLiteral("The server's address on the network: its IP, its name, or its Tailscale name."));
    m_port = new QSpinBox;
    m_port->setRange(1, 65535);
    m_port->setValue(p.port);
    m_user = new QLineEdit(p.user);
    m_user->setPlaceholderText(QStringLiteral("User Name on the Server"));
    m_auth = new QComboBox;
    m_auth->addItem(QStringLiteral("SSH Key"), QStringLiteral("key"));
    m_auth->addItem(QStringLiteral("Password"), QStringLiteral("password"));
    m_auth->addItem(QStringLiteral("SSH Agent (Pageant, OpenSSH Agent)"), QStringLiteral("agent"));
    m_auth->setCurrentIndex(qMax(0, m_auth->findData(p.auth)));
    m_key = new QLineEdit(QDir::toNativeSeparators(p.keyFile));
    m_key->setPlaceholderText(QDir::toNativeSeparators(core::SshSession::defaultKeyFile().isEmpty() ? QStringLiteral("Choose the Key File")
                                                                                                    : core::SshSession::defaultKeyFile()));
    m_browse = new QPushButton(QStringLiteral("Browse…"));
    auto* keyRow = new QWidget;
    auto* kr = new QHBoxLayout(keyRow);
    kr->setContentsMargins(0, 0, 0, 0);
    kr->addWidget(m_key, 1);
    kr->addWidget(m_browse);
    m_wslKey = p.wslKey;
    m_keyNote = new QLabel;
    m_keyNote->setObjectName(QStringLiteral("muted"));
    m_keyNote->setWordWrap(true);
    m_setUpKey = new QPushButton(QStringLiteral("Set Up Key Sign-In…"));
    m_setUpKey->setToolTip(QStringLiteral("Signs in once with the password and adds this PC's key to the server, so no password is "
                                          "needed from then on. Makes the key (%1) if there's none; an existing key is used, never "
                                          "replaced. Also copies it into WSL for Transfer's rsync.")
                               .arg(QDir::toNativeSeparators(core::sshkeys::defaultKeyPath())));
    // The button and the note on rows of their own: a wrapped note beside the button was cut off at the bottom.
    auto* setupRow = new QWidget;
    auto* sr = new QHBoxLayout(setupRow);
    sr->setContentsMargins(0, 0, 0, 0);
    sr->addWidget(m_setUpKey);
    sr->addStretch();
    m_secret = new QLineEdit;
    m_secret->setEchoMode(QLineEdit::Password);
    m_secretLabel = new QLabel;
    m_media = new QLineEdit(p.mediaFolder);
    m_media->setPlaceholderText(QStringLiteral("/srv/media"));
    m_media->setToolTip(QStringLiteral("The folder Jellyfin's libraries are in. The Server page opens there, and Transfer "
                                       "sends there."));
    form->addRow(QStringLiteral("Name"), m_name);
    form->addRow(QStringLiteral("Address"), m_host);
    form->addRow(QStringLiteral("Port"), m_port);
    form->addRow(QStringLiteral("User"), m_user);
    form->addRow(QStringLiteral("Sign In With"), m_auth);
    form->addRow(QStringLiteral("Key File"), keyRow);
    form->addRow(QString(), m_keyNote);
    form->addRow(QString(), setupRow);
    form->addRow(m_secretLabel, m_secret);
    form->addRow(QStringLiteral("Media Folder"), m_media);
    v->addLayout(form);
    m_error = new QLabel;
    m_error->setProperty("tone", QStringLiteral("err"));
    m_error->setWordWrap(true);
    m_error->hide();
    v->addWidget(m_error);
    auto* note = new QLabel(QStringLiteral("Passwords and key passphrases are kept in %1, never in a file.").arg(secrets::where()));
    note->setObjectName(QStringLiteral("muted"));
    note->setWordWrap(true);
    v->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_auth, &QComboBox::currentIndexChanged, this, &ServerDialog::updateAuth);
    connect(m_secret, &QLineEdit::textEdited, this, [this] { m_typed = true; });
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Choose the SSH Key"), QDir::home().filePath(QStringLiteral(".ssh")),
                                                       QString(), nullptr, filedialogs::options());
        if (!f.isEmpty()) m_key->setText(QDir::toNativeSeparators(f));
    });
    connect(m_key, &QLineEdit::textChanged, this, &ServerDialog::updateKeyNote);
    connect(m_setUpKey, &QPushButton::clicked, this, &ServerDialog::setUpKey);
    if (!p.name.isEmpty() && !secrets::load(serverSecretName(p)).isEmpty()) m_secret->setPlaceholderText(QStringLiteral("Saved: Type to Change"));
    updateAuth();
    resize(520, sizeHint().height());
}

void ServerDialog::updateAuth()
{
    const QString a = m_auth->currentData().toString();
    m_key->setEnabled(a == QLatin1String("key"));
    m_browse->setEnabled(a == QLatin1String("key"));
    m_secret->setEnabled(a != QLatin1String("agent"));
    m_secretLabel->setText(a == QLatin1String("password") ? QStringLiteral("Password") : QStringLiteral("Key Passphrase"));
    if (m_secret->placeholderText().isEmpty() || !m_secret->placeholderText().startsWith(QLatin1String("Saved")))
        m_secret->setPlaceholderText(a == QLatin1String("password") ? QStringLiteral("Asked When Connecting if Empty")
                                                                    : QStringLiteral("Only if the Key Has One"));
    updateKeyNote();
}

void ServerDialog::updateKeyNote()
{
    if (m_setupRunning) return;   // the setup's own progress is shown
    const QString typed = QDir::fromNativeSeparators(m_key->text().trimmed());
    const QString key = typed.isEmpty() ? core::SshSession::defaultKeyFile() : typed;
    if (m_auth->currentData().toString() != QLatin1String("key"))
        m_keyNote->setText(QStringLiteral("Set Up Key Sign-In switches to the SSH key, so no password is needed."));
    else if (key.isEmpty() || !QFileInfo::exists(key))
        m_keyNote->setText(typed.isEmpty() ? QStringLiteral("No key on this PC yet: Set Up Key Sign-In makes one.")
                                           : QStringLiteral("This key file doesn't exist."));
    else
        m_keyNote->setText(QStringLiteral("Signs in with %1.").arg(QDir::toNativeSeparators(key)));
}

void ServerDialog::setUpKey()
{
    core::SshProfile p = profile();
    QString e;
    if (p.host.isEmpty()) e = QStringLiteral("Type the server's address first.");
    else if (p.user.isEmpty()) e = QStringLiteral("Type the user name first.");
    if (!e.isEmpty()) {
        m_error->setText(e);
        m_error->show();
        return;
    }
    m_error->hide();
    const QString keyPath = keySetupPath(QDir::fromNativeSeparators(m_key->text().trimmed()));
    const QString password = askKeySetupPassword(this, p, keyPath, QString());
    if (password.isEmpty()) return;
    m_setUpKey->setEnabled(false);
    m_setupRunning = true;
    m_keyNote->setText(QStringLiteral("Signing in to %1 and adding the key…").arg(p.host));
    QPointer<ServerDialog> self(this);
    setUpKeySignIn(this, p, password, keyPath, p.auth == QLatin1String("key") ? m_secret->text() : QString(), [self](KeySetup r) {
        if (!self) return;
        ServerDialog* d = self;
        d->m_setupRunning = false;
        d->m_setUpKey->setEnabled(true);
        if (!r.ok) {
            d->updateKeyNote();
            d->m_error->setText(r.error);
            d->m_error->show();
            return;
        }
        d->m_auth->setCurrentIndex(d->m_auth->findData(QStringLiteral("key")));
        d->m_key->setText(QDir::toNativeSeparators(r.keyPath));
        if (r.wsl) d->m_wslKey = true;
        d->m_keyNote->setText(keySetupNote(r));
    });
}

QString keySetupPath(const QString& typed)
{
    if (!typed.isEmpty()) return typed;
    const QString existing = core::SshSession::defaultKeyFile();
    return existing.isEmpty() ? core::sshkeys::defaultKeyPath() : existing;
}

QString askKeySetupPassword(QWidget* parent, const core::SshProfile& p, const QString& keyPath, const QString& why)
{
    bool ok = false;
    const QString password = QInputDialog::getText(
        parent, QStringLiteral("Set Up Key Sign-In"),
        QStringLiteral("%5%1 is added to %2@%3, so no password is needed from then on.%4\nThe password is used this once and "
                       "isn't kept.\n\nPassword for %2@%3:")
            .arg(QFileInfo::exists(keyPath) ? QStringLiteral("This PC's key (%1)").arg(QDir::toNativeSeparators(keyPath))
                                            : QStringLiteral("A new key for this PC (%1)").arg(QDir::toNativeSeparators(keyPath)),
                 p.user, p.host,
                 QStandardPaths::findExecutable(QStringLiteral("wsl.exe")).isEmpty() ? QString()
                                                                                      : QStringLiteral("\nA copy goes into WSL too, for Transfer's rsync."),
                 why.isEmpty() ? QString() : why + QStringLiteral("\n\n")),
        QLineEdit::Password, QString(), &ok);
    return ok ? password : QString();
}

QString keySetupNote(const KeySetup& r)
{
    QString note = QStringLiteral("Key sign-in works: %1%2. No password is needed or kept.")
                       .arg(QDir::toNativeSeparators(r.keyPath), r.made ? QStringLiteral(" (made now)") : QString());
    if (r.wsl) note += QStringLiteral(" WSL has a copy for rsync.");
    else if (!r.wslNote.isEmpty()) note += QStringLiteral(" The copy for WSL failed: %1").arg(r.wslNote);
    return note;
}

void setUpKeySignIn(QWidget* parent, const core::SshProfile& p, const QString& password, const QString& keyPath,
                    const QString& passphrase, std::function<void(KeySetup)> done, bool accept)
{
    struct Result {
        bool ok = false;
        QString error;
        core::SshSession::HostKey hostKey = core::SshSession::HostKey::Known;
        QString fingerprint;
        bool made = false;
        bool wsl = false;
        QString wslNote;
    };
    auto* conn = new SshConnection(parent);
    core::SshProfile withPassword = p;
    withPassword.auth = QStringLiteral("password");
    const bool wslThere = !QStandardPaths::findExecutable(QStringLiteral("wsl.exe")).isEmpty();
    const QString comment = QStringLiteral("yt-arch on %1").arg(QSysInfo::machineHostName());
    const QString kh = knownHostsFile();
    QPointer<QWidget> w(parent);
    conn->run<Result>([withPassword, password, keyPath, accept, passphrase, wslThere, comment, kh](core::SshSession& s) {
        Result r;
        if (!s.connect(withPassword, password, kh, accept, &r.error, &r.hostKey, &r.fingerprint)) return r;
        if (!core::sshkeys::makeKey(keyPath, comment, &r.error, &r.made)) {
            s.disconnect();
            return r;
        }
        const QString pub = core::sshkeys::publicKeyLine(keyPath, &r.error);
        if (pub.isEmpty()) {
            s.disconnect();
            return r;
        }
        QByteArray out, err;
        int code = -1;
        QString execError;
        if (!s.exec(core::sshkeys::installCommand(pub), &out, &err, &code, &execError) || code != 0) {
            const QString why = QString::fromUtf8(err).trimmed();
            r.error = QStringLiteral("The key couldn't be added on the server: %1").arg(!why.isEmpty() ? why : !execError.isEmpty() ? execError
                                                                                                                                 : QStringLiteral("exit code %1").arg(code));
            s.disconnect();
            return r;
        }
        s.disconnect();
        // Checked: signing in with the key alone.
        core::SshProfile withKey = withPassword;
        withKey.auth = QStringLiteral("key");
        withKey.keyFile = keyPath;
        QString keyError;
        if (!s.connect(withKey, r.made ? QString() : passphrase, kh, false, &keyError)) {   // a key made now has no passphrase
            r.error = QStringLiteral("The key was added, but signing in with it didn't work: %1").arg(keyError);
            return r;
        }
        s.disconnect();
        r.ok = true;
        if (wslThere) {
            QFile f(keyPath);
            QProcess wsl;
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = core::sshkeys::wslKeyBytes(f.readAll());
                wsl.start(QStringLiteral("wsl.exe"), core::sshkeys::wslCopyArgs());
                if (wsl.waitForStarted(15000)) {
                    wsl.write(bytes);
                    wsl.closeWriteChannel();
                    wsl.waitForFinished(90000);   // WSL may have to start first
                }
                r.wsl = wsl.state() == QProcess::NotRunning && wsl.exitStatus() == QProcess::NormalExit && wsl.exitCode() == 0;
                if (!r.wsl) {
                    if (wsl.state() != QProcess::NotRunning) wsl.kill();
                    r.wslNote = QString::fromLocal8Bit(wsl.readAllStandardError()).remove(QChar(0)).trimmed();
                }
            }
        }
        return r;
    }, [conn, w, p, password, keyPath, passphrase, done](Result r) {
        conn->deleteLater();
        if (!r.ok && r.hostKey == core::SshSession::HostKey::Unknown && w) {
            if (askTrust(w, p, r.fingerprint)) {
                setUpKeySignIn(w, p, password, keyPath, passphrase, done, true);
                return;
            }
            r.error = QStringLiteral("Not set up: the server's key wasn't trusted.");
        }
        KeySetup k;
        k.ok = r.ok;
        k.error = r.error;
        k.keyPath = keyPath;
        k.made = r.made;
        k.wsl = r.wsl;
        k.wslNote = r.wslNote;
        if (done) done(k);
    });
}

core::SshProfile ServerDialog::profile() const
{
    core::SshProfile p;
    p.name = m_name->text().trimmed();
    p.host = m_host->text().trimmed();
    p.port = m_port->value();
    p.user = m_user->text().trimmed();
    p.auth = m_auth->currentData().toString();
    p.keyFile = QDir::fromNativeSeparators(m_key->text().trimmed());
    p.mediaFolder = m_media->text().trimmed();
    p.wslKey = m_wslKey;
    return p;
}

bool askTrust(QWidget* parent, const core::SshProfile& p, const QString& fingerprint)
{
    QMessageBox box(QMessageBox::Question, QStringLiteral("Trust This Server?"),
                    QStringLiteral("First connection to %1 (%2).").arg(p.name.isEmpty() ? p.host : p.name, p.host), QMessageBox::NoButton, parent);
    box.setInformativeText(QStringLiteral("Its key is %1. Trust it from now on? If the key ever changes, the "
                                          "app warns and won't connect.").arg(fingerprint));
    QPushButton* yes = box.addButton(QStringLiteral("Trust and Connect"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.exec();
    return box.clickedButton() == yes;
}

QString ServerDialog::secret() const { return m_secret->text(); }
bool ServerDialog::secretTyped() const { return m_typed; }

void ServerDialog::accept()
{
    const core::SshProfile p = profile();
    QString e;
    if (p.name.isEmpty()) e = QStringLiteral("Give the server a name.");
    else if (m_names.contains(p.name, Qt::CaseInsensitive)) e = QStringLiteral("Another server already has that name.");
    else if (p.host.isEmpty()) e = QStringLiteral("Type the server's address.");
    else if (p.user.isEmpty()) e = QStringLiteral("Type the user name to sign in with.");
    else if (!p.mediaFolder.isEmpty() && !p.mediaFolder.startsWith(QLatin1Char('/')) && !p.mediaFolder.startsWith(QLatin1Char('~')))
        e = QStringLiteral("The media folder is a path on the server, starting with /.");
    if (!e.isEmpty()) {
        m_error->setText(e);
        m_error->show();
        return;
    }
    QDialog::accept();
}

void storeServer(QList<core::SshProfile>& servers, const core::SshProfile& p)
{
    for (core::SshProfile& s : servers)
        if (s.name == p.name) {
            s = p;
            return;
        }
    servers << p;
}

void connectServer(SshConnection* conn, const core::SshProfile& p, QWidget* parent, std::function<void(bool, QString)> done,
                   std::function<void(const core::SshProfile&)> updated)
{
    struct Try {
        static void go(SshConnection* conn, core::SshProfile p, QWidget* parent, std::function<void(bool, QString)> done,
                       std::function<void(const core::SshProfile&)> updated, QString secret, bool accept, int round)
        {
            QPointer<QWidget> w(parent);
            conn->open(p, secret, knownHostsFile(), accept, [conn, p, w, done, updated, secret, accept, round](SshConnection::Opened o) {
                if (o.ok) {
                    done(true, QString());
                    return;
                }
                if (!w || round > 3) {
                    done(false, o.error);
                    return;
                }
                if (o.hostKey == core::SshSession::HostKey::Unknown) {
                    if (!askTrust(w, p, o.fingerprint)) {
                        done(false, QStringLiteral("Not connected: the server's key wasn't trusted."));
                        return;
                    }
                    go(conn, p, w, done, updated, secret, true, round + 1);
                    return;
                }
                // Key sign-in that can't work yet: no key on this PC, or the server doesn't know the key (libssh2's
                // "Username/PublicKey combination invalid"; a wrong passphrase says something else). Set it up now,
                // with the password once, then connect with the key (2026-12-21: a new server failed with "No SSH key
                // found" and nothing to do about it).
                const bool noKey = o.error.startsWith(QLatin1String("No SSH key found"));
                const bool unknownKey = o.error.contains(QLatin1String("combination invalid"), Qt::CaseInsensitive);
                if (p.auth == QLatin1String("key") && (noKey || unknownKey)) {
                    const QString keyPath = keySetupPath(p.keyFile);
                    const QString password = askKeySetupPassword(
                        w, p, keyPath,
                        noKey ? QStringLiteral("There's no SSH key on this PC yet, so key sign-in can't work. Set it up now?")
                              : QStringLiteral("%1 doesn't know this PC's key yet. Add it now?").arg(p.host));
                    if (password.isEmpty()) {
                        done(false, o.error);
                        return;
                    }
                    setUpKeySignIn(w, p, password, keyPath, secret, [conn, p, w, done, updated, round](KeySetup r) {
                        if (!r.ok) {
                            done(false, r.error);
                            return;
                        }
                        core::SshProfile withKey = p;
                        withKey.keyFile = r.keyPath;
                        if (r.wsl) withKey.wslKey = true;
                        if (updated) updated(withKey);
                        go(conn, withKey, w, done, updated, r.made ? QString() : secrets::load(serverSecretName(p)), false, round + 1);
                    });
                    return;
                }
                const bool askable = (p.auth == QLatin1String("password") && o.error.contains(QLatin1String("password"))) ||
                                     (p.auth == QLatin1String("key") && o.error.contains(QLatin1String("didn't accept the key")) && secret.isEmpty());
                if (askable) {
                    bool ok = false;
                    const QString what = p.auth == QLatin1String("password") ? QStringLiteral("Password") : QStringLiteral("Key Passphrase");
                    const QString typed = QInputDialog::getText(w, what, QStringLiteral("%1 for %2@%3:").arg(what, p.user, p.host),
                                                                QLineEdit::Password, QString(), &ok);
                    if (!ok || typed.isEmpty()) {
                        done(false, o.error);
                        return;
                    }
                    if (QMessageBox::question(w, QStringLiteral("Keep It?"), QStringLiteral("Keep the %1 in %2 for next time?").arg(what.toLower(), secrets::where()))
                        == QMessageBox::Yes)
                        secrets::save(serverSecretName(p), typed);
                    go(conn, p, w, done, updated, typed, accept, round + 1);
                    return;
                }
                done(false, o.error);
            });
        }
    };
    Try::go(conn, p, parent, done, updated, secrets::load(serverSecretName(p)), false, 0);
}
