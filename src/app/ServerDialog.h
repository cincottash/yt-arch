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
    // Set Up Key Sign-In: the password once, then a key (made or the one there) added to the server, checked, and
    // copied into WSL for rsync. accept: trust the server's key (asked after a first try).
    void setUpKey();
    void runKeySetup(const core::SshProfile& p, const QString& password, const QString& keyPath, bool accept);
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
    SshConnection* m_setupConn = nullptr;   // while Set Up Key Sign-In runs
    QStringList m_names;
    bool m_typed = false;
    bool m_wslKey = false;
};

// The first-connection question: trust this server's key from now on?
bool askTrust(QWidget* parent, const core::SshProfile& p, const QString& fingerprint);

// Connects conn to p: asks to trust a server seen for the first time, asks for a password or passphrase when none is
// saved (and offers to keep it), and tries again. done(ok, error) on the window's thread.
void connectServer(SshConnection* conn, const core::SshProfile& p, QWidget* parent, std::function<void(bool, QString)> done);
