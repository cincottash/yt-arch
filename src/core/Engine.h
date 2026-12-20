// What talks to YouTube: looks a channel up, lists its uploads and downloads one video. The window and the queue
// only see this interface. The preview build has SampleEngine (made-up channels, simulated downloads); the next
// step adds the real one, which runs yt-dlp and ffmpeg.
#pragma once

#include "Library.h"

#include <QObject>

namespace core {

struct Job {
    QString channelId;
    QString channelName;
    QString videoId;
    QString title;
    qint64 bytes = 0;            // estimate; the engine reports the real size once it knows it
    ChannelOptions options;
    QString target;              // the file's path without extension (core::naming)
};

class Engine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool isSample() const = 0;

    // Look a pasted channel link up: lookedUp() with the channel and its uploads (newest first), or lookUpFailed().
    virtual void lookUp(const QString& url) = 0;
    // List a known channel's uploads again: checked() with every upload it has now (newest first), or checkFailed().
    virtual void check(const Channel& c) = 0;

    // Download one video. Several may run at once. A cancelled download keeps its partial file, so starting the
    // same video again carries on where it stopped.
    virtual void start(const Job& job) = 0;
    virtual void cancel(const QString& videoId) = 0;

signals:
    void lookedUp(const QString& url, const core::Channel& channel);
    void lookUpFailed(const QString& url, const QString& reason);
    void checked(const QString& channelId, const QList<core::Video>& uploads);
    void checkFailed(const QString& channelId, const QString& reason);
    void progress(const QString& videoId, qint64 done, qint64 total);
    void finished(const QString& videoId, bool ok, const QString& error);
};

}  // namespace core
