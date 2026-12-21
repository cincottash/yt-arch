// SSH and SFTP through libssh2: sign in to a server, run commands, browse and change its files, copy files both
// ways, and open an interactive terminal. Every call blocks: use a session from one worker thread only.
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QStringList>
#include <QList>
#include <QString>
#include <atomic>
#include <functional>

struct _LIBSSH2_SESSION;
struct _LIBSSH2_SFTP;
struct _LIBSSH2_CHANNEL;

namespace core {

// A server as the user set it up (Server page). Passwords and key passphrases live in the credential store.
struct SshProfile {
    QString name;                       // shown: "Media Server"
    QString host;
    int port = 22;
    QString user;
    QString auth = QStringLiteral("key");   // key, password, agent
    QString keyFile;                    // private key (empty: the usual ones in ~/.ssh)
    QString mediaFolder;                // where the Jellyfin library is on the server, e.g. /srv/media
    bool wslKey = false;                // Set Up Key Sign-In put a copy of the key in WSL: rsync signs in with it
    QStringList pinned;                 // folders pinned to Places
    QStringList recent;                 // folders opened lately, newest first (8 at most)

    bool isValid() const { return !host.isEmpty() && !user.isEmpty(); }
    QJsonObject toJson() const;
    static SshProfile fromJson(const QJsonObject& o);
};

struct RemoteEntry {
    QString name;
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
    bool isLink = false;
    quint32 permissions = 0;
};

class SshSession {
public:
    SshSession();
    ~SshSession();
    SshSession(const SshSession&) = delete;
    SshSession& operator=(const SshSession&) = delete;

    enum class HostKey { Known, Unknown, Changed };
    // Connects and signs in. The server's key is checked against knownHostsFile (OpenSSH's format): an unknown key
    // fails with *hostKey = Unknown and its fingerprint, unless acceptNewKey (then it's added); a changed key always
    // fails. secret: the password or the key's passphrase (may be empty).
    bool connect(const SshProfile& p, const QString& secret, const QString& knownHostsFile, bool acceptNewKey, QString* error,
                 HostKey* hostKey = nullptr, QString* fingerprint = nullptr);
    void disconnect();
    bool isConnected() const { return m_session != nullptr; }
    // From another thread: the network connection is cut, so a call that waits on it (a server that stopped
    // answering) fails at once instead of after the 30-second time limit. disconnect() still has to follow.
    void abort();

    // Runs a command (through the server's shell) and collects what it prints. cancel() is asked now and then.
    bool exec(const QString& command, QByteArray* out, QByteArray* err, int* exitCode, QString* error,
              const std::function<bool()>& cancel = {});

    QString realPath(const QString& path, QString* error);   // "." -> the home folder
    bool list(const QString& path, QList<RemoteEntry>* entries, QString* error);
    bool stat(const QString& path, RemoteEntry* entry, QString* error);
    bool rename(const QString& from, const QString& to, QString* error);
    bool makeFolder(const QString& path, QString* error);         // and the missing folders above it
    bool removeFile(const QString& path, QString* error);
    bool removeTree(const QString& path, QString* error);         // a folder and everything in it
    // progress(done, total) returns false to stop. A partial upload is resumed when the remote file is smaller.
    bool upload(const QString& local, const QString& remote, const std::function<bool(qint64, qint64)>& progress, QString* error);
    bool download(const QString& remote, const QString& local, const std::function<bool(qint64, qint64)>& progress, QString* error);
    // The first maxBytes of a file, into memory (the preview pane's pictures and text).
    bool readStart(const QString& remote, qint64 maxBytes, QByteArray* data, QString* error);

    // The interactive terminal: a shell on a pseudo-terminal of this size. Reads and writes don't block.
    bool openShell(int cols, int rows, QString* error);
    int readShell(char* buffer, int size);                       // bytes read, 0: none now, -1: closed
    bool writeShell(const QByteArray& data);
    void resizeShell(int cols, int rows);
    bool shellClosed() const;
    int socket() const { return int(m_socket); }

    // A second known_hosts file, only read: a server whose key is in it counts as trusted (and is added to the app's
    // own file) without the first-connection question. The app sets OpenSSH's own ~/.ssh/known_hosts, so a server
    // already trusted with `ssh` on this PC isn't asked about again. Empty: none (the default).
    static void setAlsoTrusted(const QString& knownHostsFile);
    // Tests: put in front of every command exec() runs (the local test server's "export HOME=<sandbox>; ", so nothing
    // that uses ~ reaches the real home folder). Empty: none (the default).
    static void setCommandPrefix(const QString& prefix);
    static QString lastError(_LIBSSH2_SESSION* s);
    static QString defaultKeyFile();                              // ~/.ssh/id_ed25519, else id_rsa, else ""

private:
    _LIBSSH2_SFTP* sftp(QString* error);
    bool waitSocket(int ms);

    _LIBSSH2_SESSION* m_session = nullptr;
    _LIBSSH2_SFTP* m_sftp = nullptr;
    _LIBSSH2_CHANNEL* m_shell = nullptr;
    qintptr m_socket = -1;
    std::atomic<qintptr> m_live{-1};      // the socket, for abort() from another thread
    std::atomic<bool> m_aborted{false};   // abort() closed it
};

// A quoted argument for a POSIX shell: 'it'\''s'.
QString shellQuote(const QString& s);
QString joinRemote(const QString& folder, const QString& name);   // "/a" + "b" -> "/a/b"
QString parentRemote(const QString& path);                        // "/a/b" -> "/a"

}  // namespace core
