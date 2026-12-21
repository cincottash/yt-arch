// The PC's network adapters, and which of them is a VPN's (ExpressVPN, WireGuard, OpenVPN...): the built-in torrent
// engine can be kept to the VPN's connection. On Windows the adapter's description tells ("OpenVPN Data Channel
// Offload for ExpressVPN"); on Linux its name does (tun0, wg0).
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace netadapters {

struct Adapter {
    QString id;             // Windows: the adapter's GUID; Linux: its name
    QString name;           // shown: "Ethernet 6", "tun0"
    QString description;    // "Intel(R) Ethernet Controller I225-V"
    bool up = false;
    bool vpn = false;
    QStringList addresses;  // its IP addresses, IPv4 first (no link-local ones)
};

QList<Adapter> list();
bool looksLikeVpn(const QString& name, const QString& description);
// The first VPN adapter that is up and has an address; nullptr if none.
const Adapter* connectedVpn(const QList<Adapter>& all);

}  // namespace netadapters
