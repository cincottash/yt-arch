#include "SshConnection.h"

#include "AppData.h"

#include <QCoreApplication>
#include <QDir>

SshConnection::SshConnection(QObject* parent) : QObject(parent), m_session(std::make_shared<core::SshSession>())
{
    m_worker = new QObject;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
}

SshConnection::~SshConnection()
{
    *m_stop = true;
    // A call still waiting on the network (a server that stopped answering) fails at once, so the thread ends and
    // the app can quit (it was destroyed while still running and the app crashed, 2026-12-21).
    m_session->abort();
    auto session = m_session;
    QMetaObject::invokeMethod(m_worker, [session] { session->disconnect(); }, Qt::QueuedConnection);
    m_thread.quit();
    m_thread.wait(10000);
}

void SshConnection::open(const core::SshProfile& p, const QString& secret, const QString& knownHosts, bool acceptNewKey,
                         std::function<void(Opened)> done)
{
    m_profile = p;
    run<Opened>([p, secret, knownHosts, acceptNewKey](core::SshSession& s) {
        Opened o;
        o.ok = s.connect(p, secret, knownHosts, acceptNewKey, &o.error, &o.hostKey, &o.fingerprint);
        if (o.ok) {
            QString err;
            o.home = s.realPath(QStringLiteral("."), &err);
        }
        return o;
    }, [this, done](Opened o) {
        m_open = o.ok;
        if (done) done(o);
    });
}

void SshConnection::close()
{
    m_open = false;
    run<bool>([](core::SshSession& s) {
        s.disconnect();
        return true;
    }, {});
}

QString knownHostsFile() { return QDir(appdata::folder()).filePath(QStringLiteral("known_hosts")); }

QString serverSecretName(const core::SshProfile& p) { return QStringLiteral("ssh/") + p.name; }
