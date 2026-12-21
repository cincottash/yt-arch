// A server connection that works on its own thread, so the window never waits on the network: run() hands a piece of
// work to the connection's thread and calls done() back on the window's thread with its result. Work runs one after
// the other, in the order given.
#pragma once

#include "core/Ssh.h"

#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QThread>
#include <atomic>
#include <functional>
#include <memory>

class SshConnection : public QObject {
    Q_OBJECT
public:
    explicit SshConnection(QObject* parent = nullptr);
    ~SshConnection() override;

    template <typename R>
    void run(std::function<R(core::SshSession&)> work, std::function<void(R)> done)
    {
        ++m_pending;
        QPointer<SshConnection> self(this);
        auto session = m_session;
        QMetaObject::invokeMethod(m_worker, [self, session, work, done] {
            R result = work(*session);
            QMetaObject::invokeMethod(qApp, [self, done, result] {
                if (!self) return;
                --self->m_pending;
                if (done) done(result);
                emit self->idle();
            }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    }

    struct Opened {
        bool ok = false;
        QString error;
        core::SshSession::HostKey hostKey = core::SshSession::HostKey::Known;
        QString fingerprint;
        QString home;
    };
    void open(const core::SshProfile& p, const QString& secret, const QString& knownHosts, bool acceptNewKey,
              std::function<void(Opened)> done);
    void close();
    bool isOpen() const { return m_open; }
    bool busy() const { return m_pending > 0; }
    const core::SshProfile& profile() const { return m_profile; }
    // A flag long work (uploads, downloads) checks to stop early.
    std::shared_ptr<std::atomic_bool> stopFlag() const { return m_stop; }
    void stop() { *m_stop = true; }
    void clearStop() { *m_stop = false; }

signals:
    void idle();

private:
    QThread m_thread;
    QObject* m_worker = nullptr;
    std::shared_ptr<core::SshSession> m_session;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
    core::SshProfile m_profile;
    bool m_open = false;
    int m_pending = 0;
};

// The known server keys (OpenSSH's known_hosts format) in the app data folder.
QString knownHostsFile();
// The credential store's name for a server's password or key passphrase.
QString serverSecretName(const core::SshProfile& p);
