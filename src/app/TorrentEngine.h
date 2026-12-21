// What the Torrents page needs from a torrent program: start (sign in, or open the session), list, pause, resume,
// remove and add. Two engines: qBittorrent through its Web UI (QbtClient) and the app's own, built on libtorrent
// (BuiltinTorrents). Every call answers through its callback on the GUI thread.
#pragma once

#include "core/Services.h"

#include <QObject>
#include <QStringList>
#include <functional>

class TorrentEngine : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(bool ok, QString error)>;
    using QObject::QObject;

    virtual QString name() const = 0;        // shown: "qBittorrent v5.0.3", "Built-In Engine"
    virtual void start(Done done) = 0;       // sign in, or start the session
    virtual void stop() {}                   // the page disconnects: the built-in engine saves and stops
    virtual void torrents(std::function<void(bool ok, QList<core::QbtTorrent> list, QString error)> done) = 0;
    virtual void pause(const QStringList& hashes, Done done) = 0;
    virtual void resume(const QStringList& hashes, Done done) = 0;
    virtual void remove(const QStringList& hashes, bool deleteFiles, Done done) = 0;
    virtual void addUrls(const QStringList& urls, const QString& savePath, Done done) = 0;
    virtual void addFile(const QString& torrentFile, const QString& savePath, Done done) = 0;
    virtual void defaultSavePath(std::function<void(QString)> done) = 0;

signals:
    void message(const QString& text);       // something for the Activity log (an error, a finished torrent)
};
