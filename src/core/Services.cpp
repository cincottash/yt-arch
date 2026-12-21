#include "Services.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace core {

bool QbtTorrent::isPaused() const
{
    return state.startsWith(QLatin1String("paused")) || state.startsWith(QLatin1String("stopped"));
}

QString QbtTorrent::stateText() const
{
    const QString s = state;
    if (s == QLatin1String("downloading") || s == QLatin1String("forcedDL")) return QStringLiteral("Downloading");
    if (s == QLatin1String("uploading") || s == QLatin1String("forcedUP")) return QStringLiteral("Seeding");
    if (s == QLatin1String("stalledUP")) return QStringLiteral("Seeding (Idle)");
    if (s == QLatin1String("stalledDL")) return QStringLiteral("Stalled");
    if (s == QLatin1String("metaDL") || s == QLatin1String("forcedMetaDL")) return QStringLiteral("Getting Details");
    if (s == QLatin1String("pausedUP") || s == QLatin1String("stoppedUP")) return QStringLiteral("Done (Paused)");
    if (s == QLatin1String("pausedDL") || s == QLatin1String("stoppedDL")) return QStringLiteral("Paused");
    if (s == QLatin1String("queuedDL") || s == QLatin1String("queuedUP")) return QStringLiteral("Queued");
    if (s.startsWith(QLatin1String("checking"))) return QStringLiteral("Checking");
    if (s == QLatin1String("moving")) return QStringLiteral("Moving");
    if (s == QLatin1String("finishing")) return QStringLiteral("Writing to Disk");   // the built-in engine
    if (s == QLatin1String("missingFiles")) return QStringLiteral("Files Missing");
    if (s == QLatin1String("error")) return QStringLiteral("Error");
    return s;
}

QList<QbtTorrent> parseQbtTorrents(const QByteArray& json)
{
    QList<QbtTorrent> out;
    for (const QJsonValue& v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        QbtTorrent t;
        t.hash = o.value(QLatin1String("hash")).toString();
        t.name = o.value(QLatin1String("name")).toString();
        t.state = o.value(QLatin1String("state")).toString();
        t.savePath = o.value(QLatin1String("save_path")).toString();
        t.contentPath = o.value(QLatin1String("content_path")).toString();
        t.category = o.value(QLatin1String("category")).toString();
        t.size = qint64(o.value(QLatin1String("size")).toDouble());
        t.downloaded = qint64(o.value(QLatin1String("completed")).toDouble());
        t.dlSpeed = qint64(o.value(QLatin1String("dlspeed")).toDouble());
        t.upSpeed = qint64(o.value(QLatin1String("upspeed")).toDouble());
        t.eta = qint64(o.value(QLatin1String("eta")).toDouble(-1));
        t.progress = o.value(QLatin1String("progress")).toDouble();
        t.ratio = o.value(QLatin1String("ratio")).toDouble();
        t.seeds = o.value(QLatin1String("num_seeds")).toInt();
        t.peers = o.value(QLatin1String("num_leechs")).toInt();
        if (o.value(QLatin1String("added_on")).isDouble())
            t.added = QDateTime::fromSecsSinceEpoch(qint64(o.value(QLatin1String("added_on")).toDouble()));
        if (!t.hash.isEmpty()) out << t;
    }
    return out;
}

int qbtMajorVersion(const QString& version)
{
    static const QRegularExpression re(QStringLiteral("(\\d+)"));
    const auto m = re.match(version);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

VpnStatus parseExpressVpnStatus(const QString& text)
{
    VpnStatus s;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString& raw : lines) {
        const QString l = raw.trimmed();
        if (l.isEmpty()) continue;
        if (l.startsWith(QLatin1String("Location:"), Qt::CaseInsensitive)) s.location = l.mid(9).trimmed();
        else if (l.startsWith(QLatin1String("Network Lock:"), Qt::CaseInsensitive)) s.networkLock = l.mid(13).trimmed();
        else if (s.state.isEmpty() && !l.contains(QLatin1Char(':'))) s.state = l;
    }
    s.known = !s.state.isEmpty();
    s.connected = s.state.compare(QLatin1String("Connected"), Qt::CaseInsensitive) == 0;
    return s;
}

static TailscaleDevice device(const QJsonObject& o)
{
    TailscaleDevice d;
    d.name = o.value(QLatin1String("HostName")).toString();
    d.dnsName = o.value(QLatin1String("DNSName")).toString();
    if (d.dnsName.endsWith(QLatin1Char('.'))) d.dnsName.chop(1);
    const QJsonArray ips = o.value(QLatin1String("TailscaleIPs")).toArray();
    for (const QJsonValue& ip : ips)
        if (!ip.toString().contains(QLatin1Char(':'))) { d.ip = ip.toString(); break; }   // the IPv4 one first
    if (d.ip.isEmpty() && !ips.isEmpty()) d.ip = ips.first().toString();
    d.os = o.value(QLatin1String("OS")).toString();
    d.online = o.value(QLatin1String("Online")).toBool();
    d.lastSeen = QDateTime::fromString(o.value(QLatin1String("LastSeen")).toString(), Qt::ISODate);
    if (d.lastSeen.isValid() && d.lastSeen.date().year() < 2000) d.lastSeen = QDateTime();   // "never"
    return d;
}

TailscaleStatus parseTailscaleStatus(const QByteArray& json)
{
    TailscaleStatus s;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) {
        const QString text = QString::fromUtf8(json).trimmed();
        s.error = text.contains(QLatin1String("failed to connect to local tailscaled")) ? QStringLiteral("Tailscale's service isn't running.")
                                                                                        : text.left(200);
        return s;
    }
    const QJsonObject o = doc.object();
    s.ok = true;
    s.state = o.value(QLatin1String("BackendState")).toString();
    s.self = device(o.value(QLatin1String("Self")).toObject());
    const QJsonObject peers = o.value(QLatin1String("Peer")).toObject();
    for (auto it = peers.begin(); it != peers.end(); ++it) s.peers << device(it.value().toObject());
    std::sort(s.peers.begin(), s.peers.end(), [](const TailscaleDevice& a, const TailscaleDevice& b) {
        if (a.online != b.online) return a.online;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return s;
}

QList<ProxyHost> parseNpmProxyHosts(const QByteArray& json)
{
    QList<ProxyHost> out;
    for (const QJsonValue& v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        ProxyHost h;
        for (const QJsonValue& d : o.value(QLatin1String("domain_names")).toArray()) h.domains << d.toString();
        h.forwardTo = QStringLiteral("%1://%2:%3").arg(o.value(QLatin1String("forward_scheme")).toString(QStringLiteral("http")),
                                                       o.value(QLatin1String("forward_host")).toString())
                          .arg(o.value(QLatin1String("forward_port")).toInt());
        const QJsonValue en = o.value(QLatin1String("enabled"));
        h.enabled = en.isBool() ? en.toBool() : en.toInt(1) != 0;
        h.ssl = o.value(QLatin1String("certificate_id")).toInt() != 0;
        const QJsonObject cert = o.value(QLatin1String("certificate")).toObject();
        if (!cert.isEmpty())
            h.certificateExpires = QDateTime::fromString(cert.value(QLatin1String("expires_on")).toString().replace(QLatin1Char(' '), QLatin1Char('T')), Qt::ISODate);
        out << h;
    }
    return out;
}

}  // namespace core
