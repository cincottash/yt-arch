#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#endif

#include "NetAdapters.h"

#include <QHostAddress>
#include <QNetworkInterface>
#include <QRegularExpression>

#include <algorithm>

namespace netadapters {

bool looksLikeVpn(const QString& name, const QString& description)
{
    const QString t = (name + QLatin1Char(' ') + description).toLower();
    // Virtual adapters that aren't a way out to the internet, and Tailscale / ZeroTier (a private network, not a VPN
    // that hides the PC's address).
    static const QStringList notVpn = {QStringLiteral("tailscale"), QStringLiteral("zerotier"), QStringLiteral("hyper-v"),
                                       QStringLiteral("virtualbox"), QStringLiteral("vmware"), QStringLiteral("wan miniport"),
                                       QStringLiteral("bluetooth"), QStringLiteral("wi-fi direct"), QStringLiteral("loopback"),
                                       QStringLiteral("teredo"), QStringLiteral("isatap"), QStringLiteral("6to4"),
                                       QStringLiteral("vethernet"), QStringLiteral("docker"), QStringLiteral("ras async")};
    for (const QString& n : notVpn)
        if (t.contains(n)) return false;
    static const QStringList vpn = {QStringLiteral("vpn"), QStringLiteral("wireguard"), QStringLiteral("wintun"),
                                    QStringLiteral("tap-windows"), QStringLiteral("openvpn"), QStringLiteral("lightway"),
                                    QStringLiteral("nordlynx"), QStringLiteral("mullvad"), QStringLiteral("proton")};
    for (const QString& v : vpn)
        if (t.contains(v)) return true;
    static const QRegularExpression linuxName(QStringLiteral("^(tun|tap|wg|ppp)\\d+\\b"));
    return linuxName.match(name.toLower()).hasMatch();
}

static void sortAddresses(QStringList& a)
{
    std::stable_sort(a.begin(), a.end(), [](const QString& x, const QString& y) { return !x.contains(QLatin1Char(':')) && y.contains(QLatin1Char(':')); });
}

static bool usable(const QHostAddress& h)
{
    return !h.isNull() && !h.isLoopback() && !h.isLinkLocal() && h.scopeId().isEmpty();
}

QList<Adapter> list()
{
    QList<Adapter> out;
#ifdef _WIN32
    ULONG size = 32 * 1024;
    QByteArray buf;
    ULONG r = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 4 && r == ERROR_BUFFER_OVERFLOW; ++i) {
        buf.resize(int(size));
        r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                 reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
    }
    if (r != NO_ERROR) return out;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        Adapter x;
        x.id = QString::fromLatin1(a->AdapterName);
        x.name = QString::fromWCharArray(a->FriendlyName);
        x.description = QString::fromWCharArray(a->Description);
        x.up = a->OperStatus == IfOperStatusUp;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            const QHostAddress h(u->Address.lpSockaddr);
            if (usable(h)) x.addresses << h.toString();
        }
        sortAddresses(x.addresses);
        x.vpn = looksLikeVpn(x.name, x.description);
        out << x;
    }
#else
    for (const QNetworkInterface& i : QNetworkInterface::allInterfaces()) {
        if (i.flags() & QNetworkInterface::IsLoopBack) continue;
        Adapter x;
        x.id = i.name();
        x.name = i.humanReadableName();
        x.description = i.name();
        x.up = (i.flags() & QNetworkInterface::IsUp) && (i.flags() & QNetworkInterface::IsRunning);
        for (const QNetworkAddressEntry& e : i.addressEntries())
            if (usable(e.ip())) x.addresses << e.ip().toString();
        sortAddresses(x.addresses);
        x.vpn = looksLikeVpn(x.name, x.description);
        out << x;
    }
#endif
    return out;
}

const Adapter* connectedVpn(const QList<Adapter>& all)
{
    for (const Adapter& a : all)
        if (a.vpn && a.up && !a.addresses.isEmpty()) return &a;
    return nullptr;
}

}  // namespace netadapters
