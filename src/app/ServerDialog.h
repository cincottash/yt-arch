// Adding or changing a server (name, address, user, how to sign in, where the media is), and connecting to one with
// the questions a first connection asks: trust the server's key? the password?
#pragma once

#include "SshConnection.h"
#include "core/Ssh.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

class ServerDialog : public QDialog {
    Q_OBJECT
public:
    // existingNames: the other servers' names (a name is used once).
    ServerDialog(const core::SshProfile& p, const QStringList& existingNames, QWidget* parent = nullptr);
    core::SshProfile profile() const;
    QString secret() const;             // typed in now (empty: keep the saved one)
    bool secretTyped() const;
    void accept() override;

private:
    void updateAuth();
    void updateKeyNote();
    void setUpKey();   // Set Up Key Sign-In (setUpKeySignIn below)
    QLineEdit* m_name;
    QLineEdit* m_host;
    QSpinBox* m_port;
    QLineEdit* m_user;
    QComboBox* m_auth;
    QLineEdit* m_key;
    QPushButton* m_browse;
    QLineEdit* m_secret;
    QLabel* m_secretLabel;
    QLineEdit* m_media;
    QLabel* m_error;
    QPushButton* m_setUpKey;
    QLabel* m_keyNote;
    bool m_setupRunning = false;   // Set Up Key Sign-In is running
    QStringList m_names;
    bool m_typed = false;
    bool m_wslKey = false;
};

// The first-connection question: trust this server's key from now on?
bool askTrust(QWidget* parent, const core::SshProfile& p, const QString& fingerprint);

// Set Up Key Sign-In: signs in once with the password, makes the key if there's none (an existing key is used, never
// replaced), adds it to the server's ~/.ssh/authorized_keys, signs in with the key alone to check, and copies it into
// WSL for rsync. Asks to trust a server seen for the first time. done() on the window's thread.
struct KeySetup {
    bool ok = false;
    QString error;
    QString keyPath;
    bool made = false;                  // the key was made now
    bool wsl = false;                   // WSL has a copy
    QString wslNote;                    // why the copy for WSL failed
};
QString keySetupPath(const QString& typedKeyFile);   // the key file typed, else the usual one there, else ~/.ssh/id_ed25519
QString askKeySetupPassword(QWidget* parent, const core::SshProfile& p, const QString& keyPath, const QString& why);   // empty: cancelled
QString keySetupNote(const KeySetup& r);
void setUpKeySignIn(QWidget* parent, const core::SshProfile& p, const QString& password, const QString& keyPath,
                    const QString& passphrase, std::function<void(KeySetup)> done, bool accept = false);

// Connects conn to p: asks to trust a server seen for the first time, asks for a password or passphrase when none is
// saved (and offers to keep it), offers Set Up Key Sign-In when key sign-in can't work yet (no key on this PC, or the
// server doesn't know it), and tries again. updated(p) when the setup changed the server's settings (save them).
// done(ok, error) on the window's thread.
// The server of that name in the list replaced by p (added if there's none).
void storeServer(QList<core::SshProfile>& servers, const core::SshProfile& p);
void connectServer(SshConnection* conn, const core::SshProfile& p, QWidget* parent, std::function<void(bool, QString)> done,
                   std::function<void(const core::SshProfile&)> updated = {});
