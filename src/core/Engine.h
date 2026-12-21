// What talks to YouTube: looks a channel up, lists its uploads and downloads one video. The window and the queue
// only see this interface. YtDlpEngine is the real one (yt-dlp and ffmpeg); SampleEngine makes channels up and
// simulates downloads, for pictures and for trying the window out.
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
    QString showFolder;          // the channel's own folder (Channel::folder())
    int placeOnDay = 1;          // the video's place among the channel's uploads that day (episode numbers)
    bool addDate = false;        // title naming: an earlier video has the same title, so " (upload date)" is added
    bool addId = false;          // ... and the same date too, so " [id]" as well
    QString target;              // a guess of the file's path without extension, from the listed upload date
};

// How downloads are done, from the Settings window.
struct EngineOptions {
    bool writeNfo = true;
    bool saveArt = true;
    bool embedChapters = true;
    bool embedSubtitles = false;
    QString cookiesBrowser = QStringLiteral("none");
    qint64 limitBytesPerSecond = 0;            // all downloads together; 0: no limit
};

class Engine : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    virtual bool isSample() const = 0;
    virtual void setOptions(const EngineOptions& o) { m_options = o; }
    const EngineOptions& options() const { return m_options; }

    // Look a pasted channel link up: lookedUp() with the channel and its uploads (newest first), or lookUpFailed().
    virtual void lookUp(const QString& url) = 0;
    // List a known channel's uploads again: checked() with the channel as YouTube has it now (its name, picture
    // and every upload, newest first), or checkFailed().
    virtual void check(const Channel& c) = 0;

    // Download one video. Several may run at once. A cancelled download keeps its partial file, so starting the
    // same video again carries on where it stopped.
    virtual void start(const Job& job) = 0;
    virtual void cancel(const QString& videoId) = 0;
    virtual void cancelAll() {}

    // Look up the length and upload date of these videos, one by one: YouTube's Shorts tab lists neither
    // (3Blue1Brown's 89 Shorts showed 0:00 and no date, 2026-12-20). detailsFound() for each one found, then
    // detailsDone(). The sample engine has nothing to look up.
    virtual void fetchDetails(const QString& channelId, const QStringList& videoIds) { emit detailsDone(channelId, 0); Q_UNUSED(videoIds); }

signals:
    void lookedUp(const QString& url, const core::Channel& channel);
    void lookUpFailed(const QString& url, const QString& reason);
    void checked(const QString& channelId, const core::Channel& fresh);
    void checkFailed(const QString& channelId, const QString& reason);
    void progress(const QString& videoId, qint64 done, qint64 total);
    void finished(const QString& videoId, const core::Outcome& outcome);
    void detailsFound(const QString& channelId, const QString& videoId, int seconds, const QDate& uploaded);
    void detailsDone(const QString& channelId, int found);
    void notice(const QString& text);          // something the user should know now (YouTube slowing down...)
    void detail(const QString& text);          // a line for the detailed Activity log

protected:
    EngineOptions m_options;
};

}  // namespace core
