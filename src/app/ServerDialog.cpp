#include "ServerDialog.h"

#include "FileDialogs.h"
#include "Net.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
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
    return p;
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

void connectServer(SshConnection* conn, const core::SshProfile& p, QWidget* parent, std::function<void(bool, QString)> done)
{
    struct Try {
        static void go(SshConnection* conn, core::SshProfile p, QWidget* parent, std::function<void(bool, QString)> done,
                       QString secret, bool accept, int round)
        {
            QPointer<QWidget> w(parent);
            conn->open(p, secret, knownHostsFile(), accept, [conn, p, w, done, secret, accept, round](SshConnection::Opened o) {
                if (o.ok) {
                    done(true, QString());
                    return;
                }
                if (!w || round > 3) {
                    done(false, o.error);
                    return;
                }
                if (o.hostKey == core::SshSession::HostKey::Unknown) {
                    QMessageBox box(QMessageBox::Question, QStringLiteral("Trust This Server?"),
                                    QStringLiteral("First connection to %1 (%2).").arg(p.name, p.host), QMessageBox::NoButton, w);
                    box.setInformativeText(QStringLiteral("Its key is %1. Trust it from now on? If the key ever changes, the "
                                                          "app warns and won't connect.").arg(o.fingerprint));
                    QPushButton* yes = box.addButton(QStringLiteral("Trust and Connect"), QMessageBox::AcceptRole);
                    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
                    box.exec();
                    if (box.clickedButton() != yes) {
                        done(false, QStringLiteral("Not connected: the server's key wasn't trusted."));
                        return;
                    }
                    go(conn, p, w, done, secret, true, round + 1);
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
                    go(conn, p, w, done, typed, accept, round + 1);
                    return;
                }
                done(false, o.error);
            });
        }
    };
    Try::go(conn, p, parent, done, secrets::load(serverSecretName(p)), false, 0);
}
