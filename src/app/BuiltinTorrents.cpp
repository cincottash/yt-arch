// libtorrent's headers come first: Boost.Asio has to include the Windows socket headers before anything else does.
#include <libtorrent/add_torrent_params.hpp>
#include <libtorrent/address.hpp>
#include <libtorrent/alert_types.hpp>
#include <libtorrent/create_torrent.hpp>
#include <libtorrent/load_torrent.hpp>
#include <libtorrent/magnet_uri.hpp>
#include <libtorrent/read_resume_data.hpp>
#include <libtorrent/session.hpp>
#include <libtorrent/session_params.hpp>
#include <libtorrent/socket.hpp>
#include <libtorrent/torrent_handle.hpp>
#include <libtorrent/torrent_info.hpp>
#include <libtorrent/torrent_status.hpp>
#include <libtorrent/version.hpp>
#include <libtorrent/write_resume_data.hpp>

#include "BuiltinTorrents.h"

#include "NetAdapters.h"
#include "core/Format.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QTcpServer>
#include <QUdpSocket>
#include <QStandardPaths>

namespace lt = libtorrent;

struct BuiltinTorrents::Impl {
    std::unique_ptr<lt::session> ses;
    QString resumeDir, sessionFile;
    // A complete torrent counts as done only once its data is on disk: libtorrent keeps written pieces in memory
    // for a while, and Staging must never copy a file that is still partly in memory.
    QSet<QString> flushing, onDisk;
};

namespace {

QString hexOf(const lt::sha1_hash& h)
{
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(h.data()), int(h.size())).toHex());
}

QString text(const std::string& s) { return QString::fromStdString(s); }

// bound: only through the VPN, its addresses (listened on and connected from); waiting: the VPN is off, so the
// engine listens nowhere (and the session is paused besides).
lt::settings_pack pack(const BuiltinOptions& o, const QStringList& bound, bool waiting)
{
    lt::settings_pack p;
    p.set_int(lt::settings_pack::alert_mask, lt::alert_category::error | lt::alert_category::status | lt::alert_category::storage);
    const std::string port = std::to_string(qBound(0, o.port, 65535));
    std::string listen, out;
    if (o.loopbackOnly) {
        listen = "127.0.0.1:" + port;
    } else if (o.vpnOnly) {
        if (!waiting)
            for (const QString& ip : bound) {
                const std::string a = ip.toStdString();
                listen += (listen.empty() ? "" : ",") + (ip.contains(QLatin1Char(':')) ? "[" + a + "]" : a) + ":" + port;
                out += (out.empty() ? "" : ",") + a;
            }
    } else {
        listen = "0.0.0.0:" + port + ",[::]:" + port;
    }
    p.set_str(lt::settings_pack::listen_interfaces, listen);
    p.set_str(lt::settings_pack::outgoing_interfaces, out);
    // Through the VPN, nothing goes to the home network: no router port mapping, no local peer discovery.
    const bool homeNetwork = !o.loopbackOnly && !o.vpnOnly;
    p.set_bool(lt::settings_pack::enable_dht, !o.loopbackOnly);
    p.set_bool(lt::settings_pack::enable_lsd, homeNetwork);
    p.set_bool(lt::settings_pack::enable_upnp, homeNetwork);
    p.set_bool(lt::settings_pack::enable_natpmp, homeNetwork);
    p.set_int(lt::settings_pack::download_rate_limit, qMax(0, o.downKiB) * 1024);
    p.set_int(lt::settings_pack::upload_rate_limit, qMax(0, o.upKiB) * 1024);
    p.set_str(lt::settings_pack::user_agent, std::string(APP_NAME "/" APP_VERSION " libtorrent/") + lt::version());
    p.set_int(lt::settings_pack::stop_tracker_timeout, 2);   // closing the app waits at most this long for trackers
    return p;
}

// What qBittorrent's Web UI would call the state, so the page shows both engines the same way.
QString stateOf(const lt::torrent_status& st)
{
    const bool paused = bool(st.flags & lt::torrent_flags::paused);
    const bool managed = bool(st.flags & lt::torrent_flags::auto_managed);
    const bool done = st.is_seeding || st.is_finished;
    if (st.errc) return QStringLiteral("error");
    if (paused && !managed) return done ? QStringLiteral("stoppedUP") : QStringLiteral("stoppedDL");
    if (paused) return done ? QStringLiteral("queuedUP") : QStringLiteral("queuedDL");
    switch (st.state) {
    case lt::torrent_status::checking_files:
    case lt::torrent_status::checking_resume_data: return QStringLiteral("checkingDL");
    case lt::torrent_status::downloading_metadata: return QStringLiteral("metaDL");
    case lt::torrent_status::downloading: return st.download_payload_rate > 0 ? QStringLiteral("downloading") : QStringLiteral("stalledDL");
    case lt::torrent_status::finished:
    case lt::torrent_status::seeding: return st.upload_payload_rate > 0 ? QStringLiteral("uploading") : QStringLiteral("stalledUP");
    default: return QStringLiteral("downloading");
    }
}

core::QbtTorrent toTorrent(const lt::torrent_status& st)
{
    core::QbtTorrent t;
    t.hash = hexOf(st.info_hashes.get_best());
    t.name = st.name.empty() ? t.hash : text(st.name);
    t.state = stateOf(st);
    t.savePath = QDir::cleanPath(QDir::fromNativeSeparators(text(st.save_path)));
    t.contentPath = t.savePath + QLatin1Char('/') + t.name;
    t.size = st.total_wanted;
    t.downloaded = st.total_wanted_done;
    // Not st.progress: while files are checked, that's the check's progress, and a torrent would look done too soon.
    t.progress = st.is_seeding ? 1.0 : st.total_wanted > 0 ? double(st.total_wanted_done) / double(st.total_wanted) : 0.0;
    t.dlSpeed = st.download_payload_rate;
    t.upSpeed = st.upload_payload_rate;
    t.eta = st.download_payload_rate > 0 ? (st.total_wanted - st.total_wanted_done) / st.download_payload_rate : -1;
    t.ratio = st.all_time_download > 0 ? double(st.all_time_upload) / double(st.all_time_download) : 0.0;
    t.seeds = st.num_seeds;
    t.peers = qMax(0, st.num_peers - st.num_seeds);
    t.added = QDateTime::fromSecsSinceEpoch(qint64(st.added_time));
    return t;
}

std::vector<lt::torrent_handle> find(lt::session& s, const QStringList& hashes)
{
    std::vector<lt::torrent_handle> out;
    for (const lt::torrent_handle& h : s.get_torrents())
        if (h.is_valid() && hashes.contains(hexOf(h.info_hashes().get_best()))) out.push_back(h);
    return out;
}

void writeResume(const QString& dir, const lt::add_torrent_params& p)
{
    const std::vector<char> buf = lt::write_resume_data_buf(p);
    QSaveFile f(dir + QLatin1Char('/') + hexOf(p.info_hashes.get_best()) + QStringLiteral(".resume"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(buf.data(), qsizetype(buf.size()));
        f.commit();
    }
}

QString addParams(lt::session& s, lt::add_torrent_params atp, const QString& folder)
{
    const lt::sha1_hash best = atp.ti ? atp.ti->info_hashes().get_best() : atp.info_hashes.get_best();
    if (s.find_torrent(best).is_valid()) return QStringLiteral("That torrent is already in the list.");
    QDir().mkpath(folder);
    atp.save_path = QDir::toNativeSeparators(folder).toStdString();
    lt::error_code ec;
    s.add_torrent(std::move(atp), ec);
    return ec ? QStringLiteral("The built-in engine didn't take it: %1").arg(text(ec.message())) : QString();
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------

BuiltinTorrents::BuiltinTorrents(QObject* parent) : TorrentEngine(parent), d(std::make_unique<Impl>())
{
    m_saveTimer.setInterval(5 * 60 * 1000);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { saveAll(false); });
    m_netTimer.setInterval(3000);
    connect(&m_netTimer, &QTimer::timeout, this, &BuiltinTorrents::checkNetwork);
}

void BuiltinTorrents::applyAll()
{
    if (d->ses) d->ses->apply_settings(pack(m_opt, m_bound, m_waiting));
}

void BuiltinTorrents::checkNetwork()
{
    if (!d->ses) return;
    if (!m_opt.vpnOnly || m_opt.loopbackOnly) {
        const bool changed = m_waiting || !m_bound.isEmpty();
        if (m_waiting) d->ses->resume();
        m_waiting = false;
        m_bound.clear();
        m_vpnName.clear();
        if (changed) {
            applyAll();
            emit message(QStringLiteral("The built-in engine uses any connection again."));
            emit networkChanged();
        }
        return;
    }
    const QList<netadapters::Adapter> all = netadapters::list();
    const netadapters::Adapter* vpn = netadapters::connectedVpn(all);
    if (!vpn) {
        if (m_waiting) return;
        m_waiting = true;
        m_bound.clear();
        m_vpnName.clear();
        d->ses->pause();   // first: nothing more is sent
        applyAll();
        emit message(QStringLiteral("The VPN isn't connected: the built-in engine waits, and sends nothing until it is."));
        emit networkChanged();
        return;
    }
    if (!m_waiting && vpn->addresses == m_bound) return;
    const bool wasWaiting = m_waiting;
    m_bound = vpn->addresses;
    m_vpnName = vpn->name == vpn->description ? vpn->name : QStringLiteral("%1, %2").arg(vpn->name, vpn->description);
    m_waiting = false;
    applyAll();
    if (wasWaiting) d->ses->resume();
    emit message(QStringLiteral("Only through the VPN: %1 (%2).").arg(m_vpnName, m_bound.join(QStringLiteral(", "))));
    emit networkChanged();
}

QString BuiltinTorrents::statusLine() const
{
    if (!d->ses) return QStringLiteral("Stopped.");
    if (m_opt.vpnOnly && !m_opt.loopbackOnly) {
        if (m_waiting) return QStringLiteral("Waiting for the VPN: nothing is sent until it connects.");
        return QStringLiteral("Running, on port %1, only through the VPN (%2).").arg(listenPort()).arg(m_vpnName);
    }
    const int port = listenPort();
    return port > 0 ? QStringLiteral("Running, on port %1.").arg(port) : QStringLiteral("Running.");
}

BuiltinTorrents::~BuiltinTorrents() { stop(); }

int BuiltinTorrents::freePort(bool loopback)
{
    const QHostAddress where = loopback ? QHostAddress(QHostAddress::LocalHost) : QHostAddress(QHostAddress::AnyIPv4);
    for (int attempt = 0; attempt < 80; ++attempt) {
        const int port = int(QRandomGenerator::global()->bounded(20000, 49152));
        QTcpServer tcp;
        if (!tcp.listen(where, quint16(port))) continue;
        QUdpSocket udp;
        if (!udp.bind(where, quint16(port))) continue;
        return port;
    }
    return 0;
}

QString BuiltinTorrents::libraryVersion()
{
    return QStringLiteral("%1.%2.%3").arg(LIBTORRENT_VERSION_MAJOR).arg(LIBTORRENT_VERSION_MINOR).arg(LIBTORRENT_VERSION_TINY);
}
bool BuiltinTorrents::running() const { return d->ses != nullptr; }
int BuiltinTorrents::listenPort() const { return d->ses ? int(d->ses->listen_port()) : 0; }

void BuiltinTorrents::setOptions(const BuiltinOptions& o)
{
    const bool vpnBefore = m_opt.vpnOnly;
    m_opt = o;
    if (!d->ses) return;
    if (o.vpnOnly && !vpnBefore && !o.loopbackOnly) {
        // Turned on while running: everything stops first, then the check binds to the VPN and resumes, if it's on.
        m_waiting = true;
        m_bound.clear();
        m_vpnName.clear();
        d->ses->pause();
        applyAll();
        checkNetwork();
        if (m_waiting) {
            emit message(QStringLiteral("The VPN isn't connected: the built-in engine waits, and sends nothing until it is."));
            emit networkChanged();
        }
        return;
    }
    applyAll();
    checkNetwork();
}

QString BuiltinTorrents::saveFolder(const QString& chosen) const
{
    if (!chosen.isEmpty()) return chosen;
    if (!m_opt.defaultSave.isEmpty()) return m_opt.defaultSave;
    return QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

void BuiltinTorrents::start(Done done)
{
    if (d->ses) {
        done(true, QString());
        return;
    }
    if (m_opt.stateFolder.isEmpty()) {
        done(false, QStringLiteral("The built-in engine has no folder for its state."));
        return;
    }
    d->resumeDir = m_opt.stateFolder + QStringLiteral("/resume");
    d->sessionFile = m_opt.stateFolder + QStringLiteral("/session.dat");
    QDir().mkpath(d->resumeDir);
    // Only through the VPN: the binding is known before the session exists, so not a single packet goes out another way.
    m_waiting = false;
    m_bound.clear();
    m_vpnName.clear();
    m_external.clear();
    if (m_opt.vpnOnly && !m_opt.loopbackOnly) {
        const QList<netadapters::Adapter> all = netadapters::list();
        if (const netadapters::Adapter* vpn = netadapters::connectedVpn(all)) {
            m_bound = vpn->addresses;
            m_vpnName = vpn->name == vpn->description ? vpn->name : QStringLiteral("%1, %2").arg(vpn->name, vpn->description);
        } else {
            m_waiting = true;
        }
    }
    try {
        lt::session_params params;
        QFile sf(d->sessionFile);
        if (sf.open(QIODevice::ReadOnly)) {
            const QByteArray b = sf.readAll();
            params = lt::read_session_params(lt::span<char const>(b.constData(), b.size()), lt::session::save_dht_state);
        }
        params.settings = pack(m_opt, m_bound, m_waiting);
        d->ses = std::make_unique<lt::session>(std::move(params));
        if (m_waiting) d->ses->pause();
    } catch (const std::exception& e) {
        d->ses.reset();
        done(false, QStringLiteral("The built-in engine didn't start: %1").arg(text(e.what())));
        return;
    }
    // libtorrent calls this from its own thread when alerts wait: they're read on the GUI thread.
    d->ses->set_alert_notify([this] { QMetaObject::invokeMethod(this, &BuiltinTorrents::drain, Qt::QueuedConnection); });

    int picked = 0;
    const QFileInfoList files = QDir(d->resumeDir).entryInfoList({QStringLiteral("*.resume")}, QDir::Files, QDir::Name);
    for (const QFileInfo& fi : files) {
        QFile f(fi.filePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray b = f.readAll();
        lt::error_code ec;
        lt::add_torrent_params atp = lt::read_resume_data(lt::span<char const>(b.constData(), b.size()), ec);
        if (ec) {
            emit message(QStringLiteral("A saved torrent couldn't be read (%1): %2").arg(fi.fileName(), text(ec.message())));
            continue;
        }
        d->ses->async_add_torrent(std::move(atp));
        ++picked;
    }
    m_saveTimer.start();
    m_netTimer.start();
    // The chosen port refused (Windows keeps some ports for WSL and Hyper-V, and those blocks can change after a
    // restart): the engine moves to a free one instead of staying unreachable.
    QTimer::singleShot(2500, this, [this] {
        if (!d->ses || m_waiting || listenPort() > 0) return;
        const int was = m_opt.port;
        const int port = freePort(m_opt.loopbackOnly);
        if (port <= 0) return;
        m_opt.port = port;
        applyAll();
        emit message(was > 0 ? QStringLiteral("Port %1 can't be used on this PC (Windows keeps some ports for WSL and Hyper-V): now on port %2.").arg(was).arg(port)
                             : QStringLiteral("Now on port %1.").arg(port));
        emit portChanged(port);
    });
    done(true, QString());
    if (picked > 0)
        emit message(QStringLiteral("Picked up %1 from the last run.").arg(core::fmt::countOf(picked, QStringLiteral("torrent"), QStringLiteral("torrents"))));
    if (m_opt.vpnOnly && !m_opt.loopbackOnly)
        emit message(m_waiting ? QStringLiteral("The VPN isn't connected: the built-in engine waits, and sends nothing until it is.")
                               : QStringLiteral("Only through the VPN: %1 (%2).").arg(m_vpnName, m_bound.join(QStringLiteral(", "))));
}

void BuiltinTorrents::stop()
{
    if (!d->ses) return;
    m_saveTimer.stop();
    m_netTimer.stop();
    d->ses->set_alert_notify([] {});
    saveAll(true);
    try {
        const std::vector<char> buf = lt::write_session_params_buf(d->ses->session_state(lt::session::save_dht_state), lt::session::save_dht_state);
        QSaveFile f(d->sessionFile);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(buf.data(), qsizetype(buf.size()));
            f.commit();
        }
    } catch (const std::exception&) {
    }
    // The proxy waits (at the end of this function) until the trackers have been told, within stop_tracker_timeout.
    lt::session_proxy proxy = d->ses->abort();
    d->ses.reset();
    d->flushing.clear();
    d->onDisk.clear();
    m_waiting = false;
    m_bound.clear();
    m_vpnName.clear();
    m_external.clear();
}

void BuiltinTorrents::saveAll(bool wait)
{
    if (!d->ses) return;
    if (wait) d->ses->pause();   // nothing changes while the state is written
    int asked = 0;
    for (const lt::torrent_handle& h : d->ses->get_torrents()) {
        if (!h.is_valid() || (!wait && !h.need_save_resume_data())) continue;
        h.save_resume_data(lt::torrent_handle::save_info_dict);
        ++asked;
    }
    if (!wait) return;   // the answers arrive as alerts (drain)
    QElapsedTimer t;
    t.start();
    while (asked > 0 && t.elapsed() < 8000) {
        if (!d->ses->wait_for_alert(std::chrono::milliseconds(200))) continue;
        std::vector<lt::alert*> alerts;
        d->ses->pop_alerts(&alerts);
        for (lt::alert* a : alerts) {
            if (const auto* rd = lt::alert_cast<lt::save_resume_data_alert>(a)) {
                writeResume(d->resumeDir, rd->params);
                --asked;
            } else if (lt::alert_cast<lt::save_resume_data_failed_alert>(a)) {
                --asked;
            }
        }
    }
}

void BuiltinTorrents::drain()
{
    if (!d->ses) return;
    std::vector<lt::alert*> alerts;
    d->ses->pop_alerts(&alerts);
    for (lt::alert* a : alerts) {
        if (const auto* rd = lt::alert_cast<lt::save_resume_data_alert>(a)) {
            if (rd->handle.is_valid()) writeResume(d->resumeDir, rd->params);
        } else if (const auto* at = lt::alert_cast<lt::add_torrent_alert>(a)) {
            if (at->error) emit message(QStringLiteral("A torrent couldn't be added: %1").arg(text(at->error.message())));
            else at->handle.save_resume_data(lt::torrent_handle::save_info_dict);
        } else if (const auto* m = lt::alert_cast<lt::metadata_received_alert>(a)) {
            m->handle.save_resume_data(lt::torrent_handle::save_info_dict);   // a magnet link's details arrived
        } else if (const auto* f = lt::alert_cast<lt::torrent_finished_alert>(a)) {
            f->handle.save_resume_data(lt::torrent_handle::save_info_dict);
        } else if (const auto* ea = lt::alert_cast<lt::external_ip_alert>(a)) {
            const QString ip = text(ea->external_address.to_string());
            if (ip != m_external) {
                m_external = ip;
                emit message(QStringLiteral("Peers see this PC as %1.").arg(ip));
                emit networkChanged();
            }
        } else if (const auto* cf = lt::alert_cast<lt::cache_flushed_alert>(a)) {
            if (cf->handle.is_valid()) {
                const QString hash = hexOf(cf->handle.info_hashes().get_best());
                if (d->flushing.remove(hash)) d->onDisk.insert(hash);
            }
        } else if (const auto* rm = lt::alert_cast<lt::torrent_removed_alert>(a)) {
            const QString hash = hexOf(rm->info_hashes.get_best());
            d->flushing.remove(hash);
            d->onDisk.remove(hash);
            QFile::remove(d->resumeDir + QLatin1Char('/') + hash + QStringLiteral(".resume"));
        } else if (lt::alert_cast<lt::torrent_error_alert>(a) || lt::alert_cast<lt::file_error_alert>(a)
                   || lt::alert_cast<lt::listen_failed_alert>(a)) {
            emit message(text(a->message()));
        }
    }
}

void BuiltinTorrents::torrents(std::function<void(bool, QList<core::QbtTorrent>, QString)> done)
{
    if (!d->ses) {
        done(false, {}, QStringLiteral("The built-in engine isn't running."));
        return;
    }
    QList<core::QbtTorrent> out;
    // The name and the folder are only filled in when asked for.
    const auto flags = lt::torrent_handle::query_name | lt::torrent_handle::query_save_path;
    for (const lt::torrent_status& st : d->ses->get_torrent_status([](const lt::torrent_status&) { return true; }, flags)) {
        core::QbtTorrent t = toTorrent(st);
        if (t.isDone() && !d->onDisk.contains(t.hash)) {
            // Complete in memory: written to disk first (cache_flushed_alert in drain), done after that.
            if (!d->flushing.contains(t.hash)) {
                d->flushing.insert(t.hash);
                st.handle.flush_cache();
            }
            t.progress = qMin(t.progress, 0.999);
            t.state = QStringLiteral("finishing");
            t.eta = -1;
        }
        out << t;
    }
    done(true, out, QString());
}

void BuiltinTorrents::pause(const QStringList& hashes, Done done)
{
    if (!d->ses) return done(false, QStringLiteral("The built-in engine isn't running."));
    for (const lt::torrent_handle& h : find(*d->ses, hashes)) {
        h.unset_flags(lt::torrent_flags::auto_managed);   // or the queue would start it again
        h.pause();
    }
    done(true, QString());
}

void BuiltinTorrents::resume(const QStringList& hashes, Done done)
{
    if (!d->ses) return done(false, QStringLiteral("The built-in engine isn't running."));
    for (const lt::torrent_handle& h : find(*d->ses, hashes)) {
        h.set_flags(lt::torrent_flags::auto_managed);
        h.resume();
    }
    done(true, QString());
}

void BuiltinTorrents::remove(const QStringList& hashes, bool deleteFiles, Done done)
{
    if (!d->ses) return done(false, QStringLiteral("The built-in engine isn't running."));
    for (const lt::torrent_handle& h : find(*d->ses, hashes)) {
        const QString hash = hexOf(h.info_hashes().get_best());
        d->ses->remove_torrent(h, deleteFiles ? lt::session::delete_files : lt::remove_flags_t{});
        QFile::remove(d->resumeDir + QLatin1Char('/') + hash + QStringLiteral(".resume"));
    }
    done(true, QString());
}

void BuiltinTorrents::addUrls(const QStringList& urls, const QString& savePath, Done done)
{
    if (!d->ses) return done(false, QStringLiteral("The built-in engine isn't running."));
    if (urls.isEmpty()) return done(true, QString());
    const QString url = urls.first().trimmed();
    const QStringList rest = urls.mid(1);
    auto next = [this, rest, savePath, done](const QString& error) {
        if (!error.isEmpty()) done(false, error);
        else addUrls(rest, savePath, done);
    };
    if (url.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive)) {
        lt::error_code ec;
        lt::add_torrent_params atp = lt::parse_magnet_uri(url.toStdString(), ec);
        if (ec) return next(QStringLiteral("That magnet link couldn't be read: %1").arg(text(ec.message())));
        return next(addParams(*d->ses, std::move(atp), saveFolder(savePath)));
    }
    // A link to a .torrent file: fetch it, then add it like a file.
    if (!m_net) m_net = new QNetworkAccessManager(this);
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(30000);
    QNetworkReply* r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, savePath, next] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) return next(QStringLiteral("The .torrent file didn't download: %1").arg(r->errorString()));
        if (!d->ses) return next(QStringLiteral("The built-in engine isn't running."));
        next(addBytes(r->readAll(), savePath));
    });
}

void BuiltinTorrents::addFile(const QString& torrentFile, const QString& savePath, Done done)
{
    if (!d->ses) return done(false, QStringLiteral("The built-in engine isn't running."));
    QFile f(torrentFile);
    if (!f.open(QIODevice::ReadOnly)) return done(false, QStringLiteral("%1 couldn't be read.").arg(QDir::toNativeSeparators(torrentFile)));
    const QString error = addBytes(f.readAll(), savePath);
    done(error.isEmpty(), error);
}

QString BuiltinTorrents::addBytes(const QByteArray& data, const QString& savePath)
{
    lt::error_code ec;
    lt::add_torrent_params atp = lt::load_torrent_buffer(lt::span<char const>(data.constData(), data.size()), ec, lt::load_torrent_limits{});
    if (ec) return QStringLiteral("That isn't a .torrent file (%1).").arg(text(ec.message()));
    return addParams(*d->ses, std::move(atp), saveFolder(savePath));
}

void BuiltinTorrents::defaultSavePath(std::function<void(QString)> done) { done(saveFolder(QString())); }

bool BuiltinTorrents::makeTorrent(const QString& file, const QString& torrentOut, QString* error)
{
    try {
        const QFileInfo fi(file);
        lt::create_torrent t(lt::list_files(QDir::toNativeSeparators(fi.absoluteFilePath()).toStdString()), 16 * 1024);
        lt::set_piece_hashes(t, QDir::toNativeSeparators(fi.absolutePath()).toStdString());
        const std::vector<char> buf = t.generate_buf();
        QFile out(torrentOut);
        if (!out.open(QIODevice::WriteOnly) || out.write(buf.data(), qsizetype(buf.size())) != qsizetype(buf.size())) {
            if (error) *error = QStringLiteral("%1 couldn't be written.").arg(torrentOut);
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = text(e.what());
        return false;
    }
}

void BuiltinTorrents::connectPeer(const QString& hash, const QString& host, int port)
{
    if (!d->ses) return;
    for (const lt::torrent_handle& h : find(*d->ses, {hash}))
        h.connect_peer(lt::tcp::endpoint(lt::make_address(host.toStdString()), static_cast<unsigned short>(port)));
}
