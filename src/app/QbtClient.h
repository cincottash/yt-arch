// qBittorrent's Web API (version 2): sign in, list the torrents, pause, resume, remove and add. Works with
// qBittorrent 4 and 5 (5 renamed pause and resume to stop and start).
#pragma once

#include "TorrentEngine.h"
#include "core/TorrentSearch.h"

#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

class QbtClient : public TorrentEngine {
    Q_OBJECT
public:
    explicit QbtClient(QObject* parent = nullptr);
    void setServer(const QString& url, const QString& user, const QString& password);
    QString version() const { return m_version; }
    bool signedIn() const { return m_signedIn; }

    QString name() const override { return QStringLiteral("qBittorrent %1").arg(m_version); }
    void start(Done done) override { signIn(std::move(done)); }
    void signIn(std::function<void(bool ok, QString error)> done);
    void torrents(std::function<void(bool ok, QList<core::QbtTorrent> list, QString error)> done) override;
    void pause(const QStringList& hashes, std::function<void(bool, QString)> done) override;
    void resume(const QStringList& hashes, std::function<void(bool, QString)> done) override;
    void remove(const QStringList& hashes, bool deleteFiles, std::function<void(bool, QString)> done) override;
    void addUrls(const QStringList& urls, const QString& savePath, std::function<void(bool, QString)> done) override;
    void addFile(const QString& torrentFile, const QString& savePath, std::function<void(bool, QString)> done) override;
    void defaultSavePath(std::function<void(QString)> done) override;

    // qBittorrent's own search (its search plugins, Tools > Search in qBittorrent).
    void searchPlugins(std::function<void(bool ok, QList<core::search::Plugin> plugins, QString error)> done);
    void searchStart(const QString& pattern, const QString& category, const QString& plugins,
                     std::function<void(bool ok, int id, QString error)> done);
    void searchResults(int id, int offset, std::function<void(bool ok, QList<core::search::Result> results, bool running, int total, QString error)> done);
    void searchStop(int id);

private:
    QNetworkReply* get(const QString& path);
    QNetworkReply* post(const QString& path, const QList<QPair<QString, QString>>& form);
    void finish(QNetworkReply* r, std::function<void(bool, QString, QByteArray)> done, bool retried,
                std::function<QNetworkReply*()> again);
    static QString httpError(QNetworkReply* r);

    QNetworkAccessManager* m_net;
    QUrl m_base;
    QString m_user, m_password, m_version;
    bool m_signedIn = false;
};
