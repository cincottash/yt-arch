#include "Ssh.h"

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <libssh2.h>
#include <libssh2_sftp.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QFileInfo>
#include <QStandardPaths>
#include <mutex>

namespace core {

namespace {

#ifdef Q_OS_WIN
using RawSocket = SOCKET;
#else
using RawSocket = int;
#endif

void initOnce()
{
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef Q_OS_WIN
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
        libssh2_init(0);
    });
}

void closeSocket(qintptr s)
{
    if (s < 0) return;
#ifdef Q_OS_WIN
    closesocket(SOCKET(s));
#else
    ::close(int(s));
#endif
}

thread_local QByteArray t_password;   // for keyboard-interactive sign-in

void kbdCallback(const char*, int, const char*, int, int numPrompts, const LIBSSH2_USERAUTH_KBDINT_PROMPT*,
                 LIBSSH2_USERAUTH_KBDINT_RESPONSE* responses, void**)
{
    for (int i = 0; i < numPrompts; ++i) {
        responses[i].text = static_cast<char*>(malloc(size_t(t_password.size()) + 1));
        memcpy(responses[i].text, t_password.constData(), size_t(t_password.size()));
        responses[i].length = unsigned(t_password.size());
    }
}

QString sftpError(LIBSSH2_SFTP* sftp, LIBSSH2_SESSION* s)
{
    switch (libssh2_sftp_last_error(sftp)) {
    case LIBSSH2_FX_NO_SUCH_FILE:
    case LIBSSH2_FX_NO_SUCH_PATH: return QStringLiteral("No such file or folder.");
    case LIBSSH2_FX_PERMISSION_DENIED: return QStringLiteral("Permission denied.");
    case LIBSSH2_FX_FILE_ALREADY_EXISTS: return QStringLiteral("Something with that name is already there.");
    case LIBSSH2_FX_DIR_NOT_EMPTY: return QStringLiteral("The folder isn't empty.");
    case LIBSSH2_FX_NO_SPACE_ON_FILESYSTEM:
    case LIBSSH2_FX_QUOTA_EXCEEDED: return QStringLiteral("The server's drive is full.");
    case LIBSSH2_FX_WRITE_PROTECT: return QStringLiteral("The drive is read-only.");
    default: return SshSession::lastError(s);
    }
}

}  // namespace

QJsonObject SshProfile::toJson() const
{
    return QJsonObject{{QStringLiteral("name"), name},   {QStringLiteral("host"), host},       {QStringLiteral("port"), port},
                       {QStringLiteral("user"), user},   {QStringLiteral("auth"), auth},       {QStringLiteral("key_file"), keyFile},
                       {QStringLiteral("media_folder"), mediaFolder}, {QStringLiteral("wsl_key"), wslKey},
                       {QStringLiteral("pinned"), QJsonArray::fromStringList(pinned)}, {QStringLiteral("recent"), QJsonArray::fromStringList(recent)}};
}

SshProfile SshProfile::fromJson(const QJsonObject& o)
{
    SshProfile p;
    p.name = o.value(QLatin1String("name")).toString();
    p.host = o.value(QLatin1String("host")).toString();
    p.port = qBound(1, o.value(QLatin1String("port")).toInt(22), 65535);
    p.user = o.value(QLatin1String("user")).toString();
    p.auth = o.value(QLatin1String("auth")).toString(QStringLiteral("key"));
    if (p.auth != QLatin1String("password") && p.auth != QLatin1String("agent")) p.auth = QStringLiteral("key");
    p.keyFile = o.value(QLatin1String("key_file")).toString();
    p.mediaFolder = o.value(QLatin1String("media_folder")).toString();
    p.wslKey = o.value(QLatin1String("wsl_key")).toBool();
    for (const QJsonValue& v : o.value(QLatin1String("pinned")).toArray()) p.pinned << v.toString();
    for (const QJsonValue& v : o.value(QLatin1String("recent")).toArray()) p.recent << v.toString();
    return p;
}

namespace {
QString& alsoTrustedFile()
{
    static QString f;
    return f;
}
}  // namespace

void SshSession::setAlsoTrusted(const QString& knownHostsFile) { alsoTrustedFile() = knownHostsFile; }

namespace {
QString& commandPrefix()
{
    static QString p;
    return p;
}
}  // namespace

void SshSession::setCommandPrefix(const QString& prefix) { commandPrefix() = prefix; }

namespace {
// The server offers several keys (Ed25519, ECDSA, RSA) and libssh2 picks one by its own order. A key known for this
// address in a known_hosts file is asked for first, as OpenSSH does: otherwise the server's ECDSA key was checked
// against the Ed25519 one OpenSSH had trusted, and a known server counted as new (2026-12-21).
void preferKnownHostKeys(LIBSSH2_SESSION* s, const QStringList& files, const QString& host, int port)
{
    const QByteArray plain = host.toUtf8();
    const QByteArray bracketed = QStringLiteral("[%1]:%2").arg(host).arg(port).toUtf8();
    QStringList known;
    for (const QString& file : files) {
        if (file.isEmpty() || !QFileInfo::exists(file)) continue;
        LIBSSH2_KNOWNHOSTS* kh = libssh2_knownhost_init(s);
        if (!kh) continue;
        const QByteArray f = QFile::encodeName(file);
        if (libssh2_knownhost_readfile(kh, f.constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH) >= 0) {
            libssh2_knownhost* entry = nullptr;
            libssh2_knownhost* prev = nullptr;
            while (libssh2_knownhost_get(kh, &entry, prev) == 0) {
                prev = entry;
                if (!entry->name) continue;   // a hashed name: can't be read back
                const QByteArray name(entry->name);
                if (name != (port == 22 ? plain : bracketed)) continue;
                QStringList names;
                switch (entry->typemask & LIBSSH2_KNOWNHOST_KEY_MASK) {
                case LIBSSH2_KNOWNHOST_KEY_ED25519: names << QStringLiteral("ssh-ed25519"); break;
                case LIBSSH2_KNOWNHOST_KEY_ECDSA_256: names << QStringLiteral("ecdsa-sha2-nistp256"); break;
                case LIBSSH2_KNOWNHOST_KEY_ECDSA_384: names << QStringLiteral("ecdsa-sha2-nistp384"); break;
                case LIBSSH2_KNOWNHOST_KEY_ECDSA_521: names << QStringLiteral("ecdsa-sha2-nistp521"); break;
                case LIBSSH2_KNOWNHOST_KEY_SSHRSA:
                    names << QStringLiteral("rsa-sha2-512") << QStringLiteral("rsa-sha2-256") << QStringLiteral("ssh-rsa");
                    break;
                default: break;
                }
                for (const QString& n : names)
                    if (!known.contains(n)) known << n;
            }
        }
        libssh2_knownhost_free(kh);
    }
    if (known.isEmpty()) return;
    const char** algs = nullptr;
    const int n = libssh2_session_supported_algs(s, LIBSSH2_METHOD_HOSTKEY, &algs);
    if (n <= 0 || !algs) return;
    QStringList supported;
    for (int i = 0; i < n; ++i) supported << QString::fromLatin1(algs[i]);
    libssh2_free(s, algs);
    QStringList order;
    for (const QString& k : std::as_const(known))
        if (supported.contains(k)) order << k;
    for (const QString& k : std::as_const(supported))
        if (!order.contains(k)) order << k;
    if (!order.isEmpty()) libssh2_session_method_pref(s, LIBSSH2_METHOD_HOSTKEY, order.join(QLatin1Char(',')).toLatin1().constData());
}
}  // namespace

SshSession::SshSession() { initOnce(); }

SshSession::~SshSession() { disconnect(); }

QString SshSession::lastError(LIBSSH2_SESSION* s)
{
    if (!s) return QStringLiteral("Not connected.");
    char* msg = nullptr;
    int len = 0;
    libssh2_session_last_error(s, &msg, &len, 0);
    return msg && len > 0 ? QString::fromUtf8(msg, len) : QStringLiteral("Unknown error.");
}

QString SshSession::defaultKeyFile()
{
    const QDir ssh(QDir::home().filePath(QStringLiteral(".ssh")));
    for (const char* name : {"id_ed25519", "id_ecdsa", "id_rsa"})
        if (QFileInfo::exists(ssh.filePath(QString::fromLatin1(name)))) return ssh.filePath(QString::fromLatin1(name));
    return {};
}

void SshSession::disconnect()
{
    if (m_shell) {
        libssh2_session_set_blocking(m_session, 1);
        libssh2_channel_close(m_shell);
        libssh2_channel_free(m_shell);
        m_shell = nullptr;
    }
    if (m_sftp) {
        libssh2_sftp_shutdown(m_sftp);
        m_sftp = nullptr;
    }
    if (m_session) {
        libssh2_session_disconnect(m_session, "Bye");
        libssh2_session_free(m_session);
        m_session = nullptr;
    }
    // Whoever takes the socket out of m_live closes it: here, or abort() from another thread before (never twice).
    // (A connected socket is always in m_live until then.)
    if (m_live.exchange(-1) >= 0) closeSocket(m_socket);
    m_aborted = false;
    m_socket = -1;
}

void SshSession::abort()
{
    // Closed, not only shut down: on Windows a shutdown() didn't wake a libssh2 call already waiting (it kept
    // trying until its 30-second limit). disconnect() then doesn't close it a second time.
    const qintptr s = m_live.exchange(-1);
    if (s < 0) return;
    m_aborted = true;
    closeSocket(s);
}

bool SshSession::connect(const SshProfile& p, const QString& secret, const QString& knownHostsFile, bool acceptNewKey, QString* error,
                         HostKey* hostKey, QString* fingerprint)
{
    disconnect();
    auto fail = [&](const QString& e) {
        if (error) *error = e;
        disconnect();
        return false;
    };
    // 1) The network connection.
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(p.host.toUtf8().constData(), QByteArray::number(p.port).constData(), &hints, &found) != 0 || !found)
        return fail(QStringLiteral("%1 can't be found (check the address).").arg(p.host));
    for (addrinfo* a = found; a; a = a->ai_next) {
        const RawSocket raw = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
#ifdef Q_OS_WIN
        if (raw == INVALID_SOCKET) continue;
#else
        if (raw < 0) continue;
#endif
        const qintptr s = qintptr(raw);
        if (::connect(raw, a->ai_addr, int(a->ai_addrlen)) == 0) {
            m_socket = s;
            break;
        }
        closeSocket(s);
    }
    freeaddrinfo(found);
    if (m_socket < 0) return fail(QStringLiteral("%1 doesn't answer on port %2.").arg(p.host).arg(p.port));
    m_live = m_socket;
    {
        // Keys typed into the console go out at once (as OpenSSH does for an interactive session), not held back by
        // Nagle's algorithm until the last little packet was acknowledged.
        int on = 1;
        ::setsockopt(RawSocket(m_socket), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
    }

    // 2) SSH, and the server's key.
    m_session = libssh2_session_init();
    if (!m_session) return fail(QStringLiteral("SSH couldn't start."));
    libssh2_session_set_blocking(m_session, 1);
    libssh2_session_set_timeout(m_session, 30000);
    preferKnownHostKeys(m_session, {knownHostsFile, alsoTrustedFile()}, p.host, p.port);
    if (libssh2_session_handshake(m_session, libssh2_socket_t(m_socket)) != 0)
        return fail(QStringLiteral("SSH didn't start: %1").arg(lastError(m_session)));
    size_t keyLen = 0;
    int keyType = 0;
    const char* key = libssh2_session_hostkey(m_session, &keyLen, &keyType);
    const char* hash = libssh2_hostkey_hash(m_session, LIBSSH2_HOSTKEY_HASH_SHA256);
    const QString fp = hash ? QStringLiteral("SHA256:") + QString::fromLatin1(QByteArray(hash, 32).toBase64(QByteArray::OmitTrailingEquals)) : QString();
    if (fingerprint) *fingerprint = fp;
    LIBSSH2_KNOWNHOSTS* kh = libssh2_knownhost_init(m_session);
    const QByteArray khFile = QFile::encodeName(knownHostsFile);
    if (QFileInfo::exists(knownHostsFile)) libssh2_knownhost_readfile(kh, khFile.constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);
    libssh2_knownhost* match = nullptr;
    const int check = libssh2_knownhost_checkp(kh, p.host.toUtf8().constData(), p.port, key, keyLen,
                                               LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW, &match);
    if (check == LIBSSH2_KNOWNHOST_CHECK_MISMATCH) {
        libssh2_knownhost_free(kh);
        if (hostKey) *hostKey = HostKey::Changed;
        return fail(QStringLiteral("The server's key has changed since the last connection (%1). That can mean the server was "
                                   "reinstalled, or that someone is in between. Not connected.").arg(fp));
    }
    if (check != LIBSSH2_KNOWNHOST_CHECK_MATCH) {
        // Already trusted with OpenSSH on this PC (the same key for this address): no question, it's taken over.
        if (!acceptNewKey && !alsoTrustedFile().isEmpty() && QFileInfo::exists(alsoTrustedFile())) {
            LIBSSH2_KNOWNHOSTS* other = libssh2_knownhost_init(m_session);
            const QByteArray otherFile = QFile::encodeName(alsoTrustedFile());
            if (other && libssh2_knownhost_readfile(other, otherFile.constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH) >= 0 &&
                libssh2_knownhost_checkp(other, p.host.toUtf8().constData(), p.port, key, keyLen,
                                         LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW, nullptr) == LIBSSH2_KNOWNHOST_CHECK_MATCH)
                acceptNewKey = true;
            if (other) libssh2_knownhost_free(other);
        }
        if (!acceptNewKey) {
            libssh2_knownhost_free(kh);
            if (hostKey) *hostKey = HostKey::Unknown;
            return fail(QStringLiteral("First connection to %1: its key %2 isn't known yet.").arg(p.host, fp));
        }
        int bit = LIBSSH2_KNOWNHOST_KEY_SSHRSA;
        switch (keyType) {
        case LIBSSH2_HOSTKEY_TYPE_DSS: bit = LIBSSH2_KNOWNHOST_KEY_SSHDSS; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_256: bit = LIBSSH2_KNOWNHOST_KEY_ECDSA_256; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_384: bit = LIBSSH2_KNOWNHOST_KEY_ECDSA_384; break;
        case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: bit = LIBSSH2_KNOWNHOST_KEY_ECDSA_521; break;
        case LIBSSH2_HOSTKEY_TYPE_ED25519: bit = LIBSSH2_KNOWNHOST_KEY_ED25519; break;
        default: break;
        }
        const QByteArray name = (p.port == 22 ? p.host : QStringLiteral("[%1]:%2").arg(p.host).arg(p.port)).toUtf8();
        libssh2_knownhost_addc(kh, name.constData(), nullptr, key, keyLen, nullptr, 0,
                               LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW | bit, nullptr);
        QDir().mkpath(QFileInfo(knownHostsFile).absolutePath());
        libssh2_knownhost_writefile(kh, khFile.constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH);
    }
    libssh2_knownhost_free(kh);
    if (hostKey) *hostKey = HostKey::Known;

    // 3) Signing in.
    const QByteArray user = p.user.toUtf8();
    const char* methods = libssh2_userauth_list(m_session, user.constData(), unsigned(user.size()));
    if (!methods && libssh2_userauth_authenticated(m_session)) return true;
    const QString offered = methods ? QString::fromLatin1(methods) : QString();
    bool ok = false;
    if (p.auth == QLatin1String("agent")) {
        LIBSSH2_AGENT* agent = libssh2_agent_init(m_session);
        if (agent && libssh2_agent_connect(agent) == 0 && libssh2_agent_list_identities(agent) == 0) {
            libssh2_agent_publickey* id = nullptr;
            libssh2_agent_publickey* prev = nullptr;
            while (libssh2_agent_get_identity(agent, &id, prev) == 0) {
                if (libssh2_agent_userauth(agent, user.constData(), id) == 0) {
                    ok = true;
                    break;
                }
                prev = id;
            }
            libssh2_agent_disconnect(agent);
        }
        if (agent) libssh2_agent_free(agent);
        if (!ok) return fail(QStringLiteral("The SSH agent had no key the server accepts (is Pageant or the OpenSSH agent running?)."));
    } else if (p.auth == QLatin1String("password")) {
        const QByteArray pw = secret.toUtf8();
        ok = libssh2_userauth_password_ex(m_session, user.constData(), unsigned(user.size()), pw.constData(), unsigned(pw.size()), nullptr) == 0;
        if (!ok && offered.contains(QLatin1String("keyboard-interactive"))) {
            t_password = pw;
            ok = libssh2_userauth_keyboard_interactive_ex(m_session, user.constData(), unsigned(user.size()), kbdCallback) == 0;
            t_password.clear();
        }
        if (!ok) return fail(QStringLiteral("The server refused the user name or password."));
    } else {
        const QString keyFile = p.keyFile.isEmpty() ? defaultKeyFile() : p.keyFile;
        if (keyFile.isEmpty() || !QFileInfo::exists(keyFile))
            return fail(QStringLiteral("No SSH key found. Choose the key file in the server's settings."));
        const QByteArray kf = QFile::encodeName(QDir::toNativeSeparators(keyFile));
        const QByteArray pass = secret.toUtf8();
        ok = libssh2_userauth_publickey_fromfile_ex(m_session, user.constData(), unsigned(user.size()), nullptr, kf.constData(),
                                                    pass.isEmpty() ? nullptr : pass.constData()) == 0;
        // A saved secret that isn't this key's (a password typed into Key Passphrase): the key may have none.
        if (!ok && !pass.isEmpty())
            ok = libssh2_userauth_publickey_fromfile_ex(m_session, user.constData(), unsigned(user.size()), nullptr, kf.constData(), nullptr) == 0;
        if (!ok) return fail(QStringLiteral("The server didn't accept the key %1: %2").arg(QDir::toNativeSeparators(keyFile), lastError(m_session)));
    }
    return true;
}

bool SshSession::waitSocket(int ms)
{
    timeval tv{ms / 1000, (ms % 1000) * 1000};
    fd_set rd, wr;
    FD_ZERO(&rd);
    FD_ZERO(&wr);
    const int dir = libssh2_session_block_directions(m_session);
    if (dir & LIBSSH2_SESSION_BLOCK_INBOUND) FD_SET(RawSocket(m_socket), &rd);
    if (dir & LIBSSH2_SESSION_BLOCK_OUTBOUND) FD_SET(RawSocket(m_socket), &wr);
    return select(int(m_socket + 1), &rd, &wr, nullptr, &tv) >= 0;
}

bool SshSession::exec(const QString& command, QByteArray* out, QByteArray* err, int* exitCode, QString* error,
                      const std::function<bool()>& cancel)
{
    if (!m_session) {
        if (error) *error = QStringLiteral("Not connected.");
        return false;
    }
    LIBSSH2_CHANNEL* ch = libssh2_channel_open_session(m_session);
    if (!ch) {
        if (error) *error = lastError(m_session);
        return false;
    }
    const QByteArray cmd = (commandPrefix() + command).toUtf8();
    if (libssh2_channel_exec(ch, cmd.constData()) != 0) {
        if (error) *error = lastError(m_session);
        libssh2_channel_free(ch);
        return false;
    }
    // Both streams at once (non-blocking), so a command that writes a lot to one never waits on the other.
    libssh2_session_set_blocking(m_session, 0);
    char buf[16384];
    bool stopped = false;
    for (;;) {
        bool any = false;
        ssize_t n;
        while ((n = libssh2_channel_read(ch, buf, sizeof buf)) > 0) {
            if (out) out->append(buf, qsizetype(n));
            any = true;
        }
        while ((n = libssh2_channel_read_stderr(ch, buf, sizeof buf)) > 0) {
            if (err) err->append(buf, qsizetype(n));
            any = true;
        }
        if (libssh2_channel_eof(ch)) break;
        if (cancel && cancel()) {
            stopped = true;
            break;
        }
        if (!any) waitSocket(100);
    }
    libssh2_session_set_blocking(m_session, 1);
    libssh2_channel_close(ch);
    if (exitCode) *exitCode = stopped ? -1 : libssh2_channel_get_exit_status(ch);
    libssh2_channel_free(ch);
    if (stopped && error) *error = QStringLiteral("Stopped.");
    return !stopped;
}

LIBSSH2_SFTP* SshSession::sftp(QString* error)
{
    if (!m_session) {
        if (error) *error = QStringLiteral("Not connected.");
        return nullptr;
    }
    if (!m_sftp) m_sftp = libssh2_sftp_init(m_session);
    if (!m_sftp && error) *error = QStringLiteral("The server doesn't offer SFTP: %1").arg(lastError(m_session));
    return m_sftp;
}

QString SshSession::realPath(const QString& path, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return {};
    char buf[4096];
    const QByteArray p = path.toUtf8();
    const int n = libssh2_sftp_realpath(s, p.constData(), buf, sizeof buf);
    if (n <= 0) {
        if (error) *error = sftpError(s, m_session);
        return {};
    }
    return QString::fromUtf8(buf, n);
}

static RemoteEntry entryFrom(const QString& name, const LIBSSH2_SFTP_ATTRIBUTES& a)
{
    RemoteEntry e;
    e.name = name;
    e.size = (a.flags & LIBSSH2_SFTP_ATTR_SIZE) ? qint64(a.filesize) : 0;
    if (a.flags & LIBSSH2_SFTP_ATTR_ACMODTIME) e.modified = QDateTime::fromSecsSinceEpoch(qint64(a.mtime));
    if (a.flags & LIBSSH2_SFTP_ATTR_PERMISSIONS) {
        e.permissions = quint32(a.permissions);
        e.isDir = LIBSSH2_SFTP_S_ISDIR(a.permissions);
        e.isLink = LIBSSH2_SFTP_S_ISLNK(a.permissions);
    }
    return e;
}

bool SshSession::list(const QString& path, QList<RemoteEntry>* entries, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    const QByteArray p = path.toUtf8();
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_opendir(s, p.constData());
    if (!h) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    char name[1024], longEntry[1024];
    LIBSSH2_SFTP_ATTRIBUTES a;
    int n;
    while ((n = libssh2_sftp_readdir_ex(h, name, sizeof name, longEntry, sizeof longEntry, &a)) > 0) {
        const QString nm = QString::fromUtf8(name, n);
        if (nm == QLatin1String(".") || nm == QLatin1String("..")) continue;
        RemoteEntry e = entryFrom(nm, a);
        if (e.isLink) {   // where a link points decides whether it opens like a folder
            LIBSSH2_SFTP_ATTRIBUTES t;
            const QByteArray full = joinRemote(path, nm).toUtf8();
            if (libssh2_sftp_stat(s, full.constData(), &t) == 0) {
                e.isDir = LIBSSH2_SFTP_S_ISDIR(t.permissions);
                if (!e.isDir) e.size = qint64(t.filesize);
            }
        }
        entries->append(e);
    }
    libssh2_sftp_closedir(h);
    return true;
}

bool SshSession::stat(const QString& path, RemoteEntry* entry, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    LIBSSH2_SFTP_ATTRIBUTES a;
    const QByteArray p = path.toUtf8();
    if (libssh2_sftp_stat(s, p.constData(), &a) != 0) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    if (entry) *entry = entryFrom(path.section(QLatin1Char('/'), -1), a);
    return true;
}

bool SshSession::rename(const QString& from, const QString& to, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    RemoteEntry existing;
    if (stat(to, &existing, nullptr)) {   // never over something that's there
        if (error) *error = QStringLiteral("Something named %1 is already there.").arg(to.section(QLatin1Char('/'), -1));
        return false;
    }
    const QByteArray f = from.toUtf8(), t = to.toUtf8();
    if (libssh2_sftp_rename_ex(s, f.constData(), unsigned(f.size()), t.constData(), unsigned(t.size()),
                               LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE) != 0) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    return true;
}

bool SshSession::makeFolder(const QString& path, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString cur = path.startsWith(QLatin1Char('/')) ? QString() : QStringLiteral(".");
    for (const QString& part : parts) {
        cur += QLatin1Char('/') + part;
        if (stat(cur, nullptr, nullptr)) continue;
        const QByteArray c = cur.toUtf8();
        if (libssh2_sftp_mkdir(s, c.constData(), 0755) != 0) {
            if (error) *error = QStringLiteral("%1: %2").arg(cur, sftpError(s, m_session));
            return false;
        }
    }
    return true;
}

bool SshSession::removeFile(const QString& path, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    const QByteArray p = path.toUtf8();
    if (libssh2_sftp_unlink(s, p.constData()) != 0) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    return true;
}

bool SshSession::removeTree(const QString& path, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    QList<RemoteEntry> entries;
    if (!list(path, &entries, error)) return false;
    for (const RemoteEntry& e : std::as_const(entries)) {
        const QString child = joinRemote(path, e.name);
        if (e.isDir && !e.isLink) {
            if (!removeTree(child, error)) return false;
        } else if (!removeFile(child, error)) {
            return false;
        }
    }
    const QByteArray p = path.toUtf8();
    if (libssh2_sftp_rmdir(s, p.constData()) != 0) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    return true;
}

bool SshSession::upload(const QString& local, const QString& remote, const std::function<bool(qint64, qint64)>& progress, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    QFile in(local);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) *error = in.errorString();
        return false;
    }
    const qint64 total = in.size();
    RemoteEntry there;
    qint64 offset = 0;
    if (stat(remote, &there, nullptr) && !there.isDir && there.size < total) offset = there.size;   // carry on
    else if (stat(remote, &there, nullptr) && there.size == total) {
        if (progress) progress(total, total);
        return true;                                                                  // already there
    }
    const QByteArray r = remote.toUtf8();
    const unsigned long flags = LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | (offset > 0 ? 0 : LIBSSH2_FXF_TRUNC);
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_open(s, r.constData(), flags, 0644);
    if (!h) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    if (offset > 0) {
        libssh2_sftp_seek64(h, libssh2_uint64_t(offset));
        in.seek(offset);
    }
    qint64 done = offset;
    QByteArray buf;
    bool ok = true;
    while (ok && !(buf = in.read(256 * 1024)).isEmpty()) {
        const char* p = buf.constData();
        qsizetype left = buf.size();
        while (left > 0) {
            const ssize_t n = libssh2_sftp_write(h, p, size_t(left));
            if (n < 0) {
                if (error) *error = sftpError(s, m_session);
                ok = false;
                break;
            }
            p += n;
            left -= n;
        }
        done += buf.size();
        if (ok && progress && !progress(done, total)) {
            if (error) *error = QStringLiteral("Stopped.");
            ok = false;
        }
    }
    libssh2_sftp_close(h);
    return ok;
}

bool SshSession::readStart(const QString& remote, qint64 maxBytes, QByteArray* data, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    const QByteArray r = remote.toUtf8();
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_open(s, r.constData(), LIBSSH2_FXF_READ, 0);
    if (!h) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    data->clear();
    char buf[64 * 1024];
    while (data->size() < maxBytes) {
        const ssize_t n = libssh2_sftp_read(h, buf, size_t(qMin<qint64>(sizeof buf, maxBytes - data->size())));
        if (n <= 0) break;
        data->append(buf, qsizetype(n));
    }
    libssh2_sftp_close(h);
    return true;
}

bool SshSession::download(const QString& remote, const QString& local, const std::function<bool(qint64, qint64)>& progress, QString* error)
{
    LIBSSH2_SFTP* s = sftp(error);
    if (!s) return false;
    RemoteEntry info;
    if (!stat(remote, &info, error)) return false;
    QFile out(local + QStringLiteral(".part"));
    const qint64 have = out.exists() && out.size() < info.size ? out.size() : 0;
    if (!out.open(have > 0 ? (QIODevice::WriteOnly | QIODevice::Append) : (QIODevice::WriteOnly | QIODevice::Truncate))) {
        if (error) *error = out.errorString();
        return false;
    }
    const QByteArray r = remote.toUtf8();
    LIBSSH2_SFTP_HANDLE* h = libssh2_sftp_open(s, r.constData(), LIBSSH2_FXF_READ, 0);
    if (!h) {
        if (error) *error = sftpError(s, m_session);
        return false;
    }
    if (have > 0) libssh2_sftp_seek64(h, libssh2_uint64_t(have));
    qint64 done = have;
    char buf[256 * 1024];
    bool ok = true;
    ssize_t n;
    while ((n = libssh2_sftp_read(h, buf, sizeof buf)) > 0) {
        if (out.write(buf, n) != n) {
            if (error) *error = out.errorString();
            ok = false;
            break;
        }
        done += n;
        if (progress && !progress(done, info.size)) {
            if (error) *error = QStringLiteral("Stopped.");
            ok = false;
            break;
        }
    }
    if (n < 0) {
        if (error) *error = sftpError(s, m_session);
        ok = false;
    }
    libssh2_sftp_close(h);
    out.close();
    if (!ok) return false;
    QFile::remove(local);
    if (!out.rename(local)) {
        if (error) *error = out.errorString();
        return false;
    }
    return true;
}

bool SshSession::openShell(int cols, int rows, QString* error)
{
    if (!m_session) {
        if (error) *error = QStringLiteral("Not connected.");
        return false;
    }
    m_shell = libssh2_channel_open_session(m_session);
    if (!m_shell) {
        if (error) *error = lastError(m_session);
        return false;
    }
    const char term[] = "xterm-256color";
    if (libssh2_channel_request_pty_ex(m_shell, term, sizeof term - 1, nullptr, 0, cols, rows, 0, 0) != 0 ||
        libssh2_channel_shell(m_shell) != 0) {
        if (error) *error = lastError(m_session);
        libssh2_channel_free(m_shell);
        m_shell = nullptr;
        return false;
    }
    libssh2_session_set_blocking(m_session, 0);   // this session is the terminal's alone from now on
    return true;
}

int SshSession::readShell(char* buffer, int size)
{
    if (!m_shell) return -1;
    ssize_t n = libssh2_channel_read(m_shell, buffer, size_t(size));
    if (n > 0) return int(n);
    ssize_t e = libssh2_channel_read_stderr(m_shell, buffer, size_t(size));
    if (e > 0) return int(e);
    if (libssh2_channel_eof(m_shell)) return -1;
    if (n == LIBSSH2_ERROR_EAGAIN || n == 0) {
        // Short: the console's thread also sends the keys typed meanwhile, so a key waits at most this long.
        waitSocket(8);
        return 0;
    }
    return -1;
}

bool SshSession::writeShell(const QByteArray& data)
{
    if (!m_shell) return false;
    const char* p = data.constData();
    qsizetype left = data.size();
    while (left > 0) {
        const ssize_t n = libssh2_channel_write(m_shell, p, size_t(left));
        if (n == LIBSSH2_ERROR_EAGAIN) {
            waitSocket(50);
            continue;
        }
        if (n < 0) return false;
        p += n;
        left -= n;
    }
    return true;
}

void SshSession::resizeShell(int cols, int rows)
{
    if (!m_shell) return;
    while (libssh2_channel_request_pty_size_ex(m_shell, cols, rows, 0, 0) == LIBSSH2_ERROR_EAGAIN) waitSocket(50);
}

bool SshSession::shellClosed() const { return !m_shell || libssh2_channel_eof(m_shell); }

QString shellQuote(const QString& s)
{
    QString q = s;
    q.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + q + QLatin1Char('\'');
}

QString joinRemote(const QString& folder, const QString& name)
{
    if (folder.isEmpty()) return name;
    return folder.endsWith(QLatin1Char('/')) ? folder + name : folder + QLatin1Char('/') + name;
}

QString parentRemote(const QString& path)
{
    QString p = path;
    while (p.size() > 1 && p.endsWith(QLatin1Char('/'))) p.chop(1);
    const int at = int(p.lastIndexOf(QLatin1Char('/')));
    if (at <= 0) return QStringLiteral("/");
    return p.left(at);
}

}  // namespace core
