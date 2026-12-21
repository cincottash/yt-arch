// What the window fetches itself: video thumbnails for the hover preview, the channel's picture and banner for
// Jellyfin, and the Jellyfin server's library refresh. Plus the Jellyfin API key in the system's credential store.
#pragma once

#include <QCache>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <functional>

class QNetworkAccessManager;

class Net : public QObject {
    Q_OBJECT
public:
    explicit Net(QObject* parent = nullptr);

    // The video's thumbnail: at once if it was fetched before, otherwise thumbnailReady() when it arrives.
    QImage thumbnail(const QString& videoId);
    // Saves the picture at url to path unless path exists already.
    void saveImage(const QString& url, const QString& path);
    // Jellyfin: GET /System/Info (Test Connection) and POST /Library/Refresh. done(ok, message).
    void jellyfinTest(const QString& server, const QString& key, std::function<void(bool, QString)> done);
    void jellyfinRefresh(const QString& server, const QString& key, std::function<void(bool, QString)> done);

signals:
    void thumbnailReady(const QString& videoId, const QImage& image);

private:
    QNetworkAccessManager* m_net;
    QCache<QString, QImage> m_thumbs{300};
    QSet<QString> m_asked;
};

// The Jellyfin API key: Windows Credential Manager on Windows; elsewhere a file in the app data folder that only
// the user can read (and the Activity log says so).
namespace secrets {
bool save(const QString& value);
QString load();
void remove();
QString where();
}  // namespace secrets
