#include "QbtClient.h"

#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QNetworkAccessManager>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QUrlQuery>

QbtClient::QbtClient(QObject* parent) : TorrentEngine(parent), m_net(new QNetworkAccessManager(this))
{
    m_net->setCookieJar(new QNetworkCookieJar(m_net));   // the SID cookie of the sign-in
}

void QbtClient::setServer(const QString& url, const QString& user, const QString& password)
{
    QString u = url.trimmed();
    if (!u.contains(QLatin1String("://"))) u.prepend(QStringLiteral("http://"));
    while (u.endsWith(QLatin1Char('/'))) u.chop(1);
    m_base = QUrl(u);
    m_user = user;
    m_password = password;
    m_signedIn = false;
}

static QNetworkRequest request(const QUrl& base, const QString& path)
{
    QUrl url = base;
    url.setPath(base.path() + path);
    QNetworkRequest r(url);
    r.setTransferTimeout(15000);
    // qBittorrent checks these against its own address (CSRF protection).
    r.setRawHeader("Referer", base.toString().toUtf8());
    r.setRawHeader("Origin", base.toString().toUtf8());
    return r;
}

QNetworkReply* QbtClient::get(const QString& path) { return m_net->get(request(m_base, path)); }

QNetworkReply* QbtClient::post(const QString& path, const QList<QPair<QString, QString>>& form)
{
    QUrlQuery q;
    for (const auto& [k, v] : form) q.addQueryItem(k, QString::fromUtf8(QUrl::toPercentEncoding(v)));
    QNetworkRequest r = request(m_base, path);
    r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    return m_net->post(r, q.toString(QUrl::FullyEncoded).toUtf8());
}

QString QbtClient::httpError(QNetworkReply* r)
{
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (r->error() == QNetworkReply::ConnectionRefusedError || r->error() == QNetworkReply::HostNotFoundError)
        return QStringLiteral("qBittorrent's Web UI doesn't answer at this address. In qBittorrent: Tools, Options, Web UI, "
                              "tick Web User Interface.");
    if (status == 403) return QStringLiteral("qBittorrent refused the request (signed out, or too many failed sign-ins).");
    if (status >= 400) return QStringLiteral("qBittorrent answered HTTP %1.").arg(status);
    return r->errorString();
}

void QbtClient::finish(QNetworkReply* r, std::function<void(bool, QString, QByteArray)> done, bool retried,
                       std::function<QNetworkReply*()> again)
{
    connect(r, &QNetworkReply::finished, this, [this, r, done, retried, again] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 403 && !retried && again) {   // the session ran out: sign in again, once
            signIn([this, done, again](bool ok, const QString& error) {
                if (!ok) {
                    done(false, error, {});
                    return;
                }
                finish(again(), done, true, again);
            });
            return;
        }
        if (r->error() != QNetworkReply::NoError) {
            done(false, httpError(r), {});
            return;
        }
        done(true, QString(), r->readAll());
    });
}

void QbtClient::signIn(std::function<void(bool, QString)> done)
{
    QNetworkReply* r = post(QStringLiteral("/api/v2/auth/login"), {{QStringLiteral("username"), m_user}, {QStringLiteral("password"), m_password}});
    finish(r, [this, done](bool ok, const QString& error, const QByteArray& body) {
        if (!ok) {
            done(false, error);
            return;
        }
        if (!body.trimmed().startsWith("Ok")) {
            done(false, QStringLiteral("qBittorrent refused the user name or password."));
            return;
        }
        m_signedIn = true;
        finish(get(QStringLiteral("/api/v2/app/version")), [this, done](bool, const QString&, const QByteArray& v) {
            m_version = QString::fromUtf8(v).trimmed();
            done(true, QString());
        }, true, {});
    }, true, {});
}

void QbtClient::torrents(std::function<void(bool, QList<core::QbtTorrent>, QString)> done)
{
    auto again = [this] { return get(QStringLiteral("/api/v2/torrents/info")); };
    finish(again(), [done](bool ok, const QString& error, const QByteArray& body) {
        done(ok, ok ? core::parseQbtTorrents(body) : QList<core::QbtTorrent>(), error);
    }, false, again);
}

void QbtClient::pause(const QStringList& hashes, std::function<void(bool, QString)> done)
{
    const QString path = core::qbtMajorVersion(m_version) >= 5 ? QStringLiteral("/api/v2/torrents/stop") : QStringLiteral("/api/v2/torrents/pause");
    const QString h = hashes.join(QLatin1Char('|'));
    auto again = [this, path, h] { return post(path, {{QStringLiteral("hashes"), h}}); };
    finish(again(), [done](bool ok, const QString& e, const QByteArray&) { done(ok, e); }, false, again);
}

void QbtClient::resume(const QStringList& hashes, std::function<void(bool, QString)> done)
{
    const QString path = core::qbtMajorVersion(m_version) >= 5 ? QStringLiteral("/api/v2/torrents/start") : QStringLiteral("/api/v2/torrents/resume");
    const QString h = hashes.join(QLatin1Char('|'));
    auto again = [this, path, h] { return post(path, {{QStringLiteral("hashes"), h}}); };
    finish(again(), [done](bool ok, const QString& e, const QByteArray&) { done(ok, e); }, false, again);
}

void QbtClient::remove(const QStringList& hashes, bool deleteFiles, std::function<void(bool, QString)> done)
{
    const QString h = hashes.join(QLatin1Char('|'));
    auto again = [this, h, deleteFiles] {
        return post(QStringLiteral("/api/v2/torrents/delete"),
                    {{QStringLiteral("hashes"), h}, {QStringLiteral("deleteFiles"), deleteFiles ? QStringLiteral("true") : QStringLiteral("false")}});
    };
    finish(again(), [done](bool ok, const QString& e, const QByteArray&) { done(ok, e); }, false, again);
}

void QbtClient::addUrls(const QStringList& urls, const QString& savePath, std::function<void(bool, QString)> done)
{
    auto again = [this, urls, savePath] {
        QList<QPair<QString, QString>> form{{QStringLiteral("urls"), urls.join(QLatin1Char('\n'))}};
        if (!savePath.isEmpty()) form << QPair<QString, QString>{QStringLiteral("savepath"), savePath};
        return post(QStringLiteral("/api/v2/torrents/add"), form);
    };
    finish(again(), [done](bool ok, const QString& e, const QByteArray& body) {
        if (ok && body.trimmed().startsWith("Fails")) done(false, QStringLiteral("qBittorrent didn't take the link (not a torrent, or already added)."));
        else done(ok, e);
    }, false, again);
}

void QbtClient::addFile(const QString& torrentFile, const QString& savePath, std::function<void(bool, QString)> done)
{
    auto again = [this, torrentFile, savePath]() -> QNetworkReply* {
        auto* multi = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart file;
        file.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QStringLiteral("form-data; name=\"torrents\"; filename=\"%1\"").arg(QFileInfo(torrentFile).fileName()));
        file.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-bittorrent"));
        QFile f(torrentFile);
        if (f.open(QIODevice::ReadOnly)) file.setBody(f.readAll());
        multi->append(file);
        if (!savePath.isEmpty()) {
            QHttpPart sp;
            sp.setHeader(QNetworkRequest::ContentDispositionHeader, QStringLiteral("form-data; name=\"savepath\""));
            sp.setBody(savePath.toUtf8());
            multi->append(sp);
        }
        QNetworkReply* r = m_net->post(request(m_base, QStringLiteral("/api/v2/torrents/add")), multi);
        multi->setParent(r);
        return r;
    };
    finish(again(), [done](bool ok, const QString& e, const QByteArray& body) {
        if (ok && body.trimmed().startsWith("Fails")) done(false, QStringLiteral("qBittorrent didn't take the file."));
        else done(ok, e);
    }, false, again);
}

void QbtClient::defaultSavePath(std::function<void(QString)> done)
{
    auto again = [this] { return get(QStringLiteral("/api/v2/app/defaultSavePath")); };
    finish(again(), [done](bool ok, const QString&, const QByteArray& body) { done(ok ? QString::fromUtf8(body).trimmed() : QString()); }, false, again);
}
