#include "Net.h"

#include "AppData.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#endif

namespace {

QNetworkRequest request(const QUrl& url)
{
    QNetworkRequest r(url);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral(APP_NAME "/" APP_VERSION));
    r.setTransferTimeout(20000);
    return r;
}

QNetworkRequest jellyfinRequest(const QString& server, const QString& path, const QString& key)
{
    QString base = server.trimmed();
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    QNetworkRequest r = request(QUrl(base + path));
    // Both header styles: newer Jellyfin servers read the first, older ones the second.
    r.setRawHeader("Authorization", QStringLiteral("MediaBrowser Token=\"%1\"").arg(key).toUtf8());
    r.setRawHeader("X-Emby-Token", key.toUtf8());
    return r;
}

QString httpError(QNetworkReply* reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 401 || status == 403) return QStringLiteral("The server refused the API key (HTTP %1).").arg(status);
    if (status >= 400) return QStringLiteral("The server answered HTTP %1.").arg(status);
    return reply->errorString();
}

}  // namespace

Net::Net(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this)) {}

QImage Net::thumbnail(const QString& videoId)
{
    if (const QImage* img = m_thumbs.object(videoId)) return *img;
    if (m_asked.contains(videoId)) return {};
    m_asked.insert(videoId);
    QNetworkReply* reply = m_net->get(request(QUrl(QStringLiteral("https://i.ytimg.com/vi/%1/mqdefault.jpg").arg(videoId))));
    connect(reply, &QNetworkReply::finished, this, [this, reply, videoId] {
        reply->deleteLater();
        m_asked.remove(videoId);
        if (reply->error() != QNetworkReply::NoError) return;
        QImage img;
        if (!img.loadFromData(reply->readAll())) return;
        m_thumbs.insert(videoId, new QImage(img));
        emit thumbnailReady(videoId, img);
    });
    return {};
}

void Net::saveImage(const QString& url, const QString& path)
{
    if (url.isEmpty() || QFileInfo::exists(path)) return;
    QNetworkReply* reply = m_net->get(request(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [reply, path] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(reply->readAll());
            f.commit();
        }
    });
}

void Net::jellyfinTest(const QString& server, const QString& key, std::function<void(bool, QString)> done)
{
    QNetworkReply* reply = m_net->get(jellyfinRequest(server, QStringLiteral("/System/Info"), key));
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            done(false, httpError(reply));
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        done(true, QStringLiteral("Connected to %1 (Jellyfin %2).")
                       .arg(o.value(QLatin1String("ServerName")).toString(QStringLiteral("the server")),
                            o.value(QLatin1String("Version")).toString(QStringLiteral("?"))));
    });
}

void Net::jellyfinRefresh(const QString& server, const QString& key, std::function<void(bool, QString)> done)
{
    QNetworkReply* reply = m_net->post(jellyfinRequest(server, QStringLiteral("/Library/Refresh"), key), QByteArray());
    connect(reply, &QNetworkReply::finished, this, [reply, done] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) done(false, httpError(reply));
        else done(true, QStringLiteral("Jellyfin is refreshing its libraries."));
    });
}

namespace secrets {

#ifdef Q_OS_WIN
static std::wstring target(const QString& name) { return (QStringLiteral(APP_NAME "/") + name).toStdWString(); }

bool save(const QString& name, const QString& value)
{
    const QByteArray blob = value.toUtf8();
    const std::wstring t = target(name);
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = const_cast<wchar_t*>(t.c_str());
    c.CredentialBlobSize = DWORD(blob.size());
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(blob.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.UserName = const_cast<wchar_t*>(L"" APP_NAME);
    return CredWriteW(&c, 0);
}

QString load(const QString& name)
{
    PCREDENTIALW c = nullptr;
    if (!CredReadW(target(name).c_str(), CRED_TYPE_GENERIC, 0, &c)) return {};
    const QString v = QString::fromUtf8(reinterpret_cast<const char*>(c->CredentialBlob), int(c->CredentialBlobSize));
    CredFree(c);
    return v;
}

void remove(const QString& name) { CredDeleteW(target(name).c_str(), CRED_TYPE_GENERIC, 0); }
QString where() { return QStringLiteral("Windows Credential Manager"); }
#else
static QString file(const QString& name)
{
    return QDir(appdata::folder()).filePath(QStringLiteral("secret-") + QString::fromLatin1(name.toUtf8().toHex()));
}

bool save(const QString& name, const QString& value)
{
    QSaveFile f(file(name));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(value.toUtf8());
    if (!f.commit()) return false;
    QFile::setPermissions(file(name), QFile::ReadOwner | QFile::WriteOwner);
    return true;
}

QString load(const QString& name)
{
    QFile f(file(name));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

void remove(const QString& name) { QFile::remove(file(name)); }
QString where() { return QStringLiteral("a file in the app data folder that only this user can read"); }
#endif

}  // namespace secrets
