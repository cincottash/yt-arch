// The app's own torrent engine, built on libtorrent: no other program needed. Its torrents are kept between runs
// (resume files in the app data folder), so a download carries on where it stopped when the app starts again.
// libtorrent's headers stay in BuiltinTorrents.cpp: only that file needs its build settings.
#pragma once

#include "TorrentEngine.h"

#include <QTimer>
#include <memory>

class QNetworkAccessManager;

struct BuiltinOptions {
    QString stateFolder;         // the resume files and the session's state (DHT nodes)
    QString defaultSave;         // where a torrent goes when no folder is chosen
    int port = 0;                // the port other peers reach this PC on; 0: any free port
    int downKiB = 0, upKiB = 0;  // speed limits in KiB/s; 0: no limit
    bool vpnOnly = false;        // only through the VPN's adapter; while the VPN is off, nothing is sent
    bool loopbackOnly = false;   // tests: only 127.0.0.1, no DHT, no peer discovery, no router port mapping
};

class BuiltinTorrents : public TorrentEngine {
    Q_OBJECT
public:
    explicit BuiltinTorrents(QObject* parent = nullptr);
    ~BuiltinTorrents() override;

    void setOptions(const BuiltinOptions& o);   // speed limits and the port apply at once while running
    BuiltinOptions options() const { return m_opt; }
    bool running() const;
    int listenPort() const;                     // the port it listens on (0 when stopped)
    static QString libraryVersion();            // "2.1.2"
    // A port free for both TCP and UDP (uTP), from 20000 to 49151: below Windows' dynamic range, where WSL and Hyper-V
    // reserve blocks of ports (2026-12-20: UDP 56822-57525 was reserved and the engine couldn't listen on 57018).
    // loopback: tried on 127.0.0.1 only (tests). 0 if none was found.
    static int freePort(bool loopback = false);
    // Only through the VPN: true while the VPN is off (the engine is paused and sends nothing).
    bool waitingForVpn() const { return m_waiting; }
    QString vpnName() const { return m_vpnName; }               // the VPN adapter in use, when one is
    QStringList boundAddresses() const { return m_bound; }      // its addresses
    QString externalAddress() const { return m_external; }      // the address peers and trackers see
    QString statusLine() const;                                  // "Running, on port 51413, through the VPN (...)."

    QString name() const override { return QStringLiteral("Built-In Engine"); }
    void start(Done done) override;
    void stop() override;                       // saves every torrent's state, then stops the session
    void torrents(std::function<void(bool ok, QList<core::QbtTorrent> list, QString error)> done) override;
    void pause(const QStringList& hashes, Done done) override;
    void resume(const QStringList& hashes, Done done) override;
    void remove(const QStringList& hashes, bool deleteFiles, Done done) override;
    void addUrls(const QStringList& urls, const QString& savePath, Done done) override;
    void addFile(const QString& torrentFile, const QString& savePath, Done done) override;
    void defaultSavePath(std::function<void(QString)> done) override;

    // Tests: make a .torrent of one file, and point a torrent at a peer.
    static bool makeTorrent(const QString& file, const QString& torrentOut, QString* error);
    void connectPeer(const QString& hash, const QString& host, int port);

signals:
    void networkChanged();                      // the VPN came or went, or the address peers see changed
    void portChanged(int port);                 // the chosen port couldn't be used: the engine moved to this one

private:
    void drain();                               // libtorrent's alerts: saved state, errors
    void checkNetwork();                        // only through the VPN: follow it as it comes and goes
    void applyAll();
    void saveAll(bool wait);
    QString addBytes(const QByteArray& data, const QString& savePath);
    QString saveFolder(const QString& chosen) const;

    struct Impl;
    std::unique_ptr<Impl> d;
    BuiltinOptions m_opt;
    QNetworkAccessManager* m_net = nullptr;
    QTimer m_saveTimer;                         // saves changed torrents now and then, in case the PC goes off
    QTimer m_netTimer;                          // looks at the VPN every few seconds
    bool m_waiting = false;
    QString m_vpnName, m_external;
    QStringList m_bound;
};
