// What the Torrents and Network pages read from other programs and services: qBittorrent's Web API, ExpressVPN's
// expressvpnctl, Tailscale's tailscale, and Nginx Proxy Manager's API. Only the reading here; the talking is in the
// pages.
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace core {

struct QbtTorrent {
    QString hash, name, state, savePath, contentPath, category;
    qint64 size = 0, downloaded = 0, dlSpeed = 0, upSpeed = 0, eta = -1;
    double progress = 0, ratio = 0;
    int seeds = 0, peers = 0;
    QDateTime added;
    bool isPaused() const;      // stopped or paused, in qBittorrent 4 or 5
    bool isDone() const { return progress >= 1.0; }
    QString stateText() const;  // plain words: "Downloading", "Seeding", "Paused", "Stalled"...
};
QList<QbtTorrent> parseQbtTorrents(const QByteArray& json);
// "v5.0.3" -> 5
int qbtMajorVersion(const QString& version);

struct VpnStatus {
    bool known = false;
    bool connected = false;
    QString state;              // "Connected", "Disconnected", "Connecting"...
    QString location;           // "Smart (usa-washington-dc)"
    QString networkLock;
};
VpnStatus parseExpressVpnStatus(const QString& text);

struct TailscaleDevice {
    QString name, dnsName, ip, os;
    bool online = false;
    QDateTime lastSeen;
};
struct TailscaleStatus {
    bool ok = false;
    QString state;              // "Running", "Stopped", "NeedsLogin"...
    TailscaleDevice self;
    QList<TailscaleDevice> peers;
    QString error;
};
TailscaleStatus parseTailscaleStatus(const QByteArray& json);

struct ProxyHost {
    QStringList domains;
    QString forwardTo;          // "http://192.168.1.20:8096"
    bool enabled = true;
    bool ssl = false;
    QDateTime certificateExpires;
};
QList<ProxyHost> parseNpmProxyHosts(const QByteArray& json);

}  // namespace core
