// The real engine: runs yt-dlp (with ffmpeg, and Deno for YouTube's scripts) as separate programs. Listing a channel
// reads its Videos, Shorts and Live tabs without downloading anything; downloading writes the video, its subtitles,
// its thumbnail and Jellyfin's info file next to it.
#pragma once

#include "Engine.h"

#include <QHash>
#include <QProcess>
#include <functional>
#include <memory>

namespace core {

struct ToolPaths {
    QString ytdlp;          // the yt-dlp program
    QString ffmpegDir;      // the folder with ffmpeg and ffprobe (empty: on PATH)
    QString denoDir;        // the folder with deno (empty: on PATH)
};

class YtDlpEngine : public Engine {
    Q_OBJECT
public:
    explicit YtDlpEngine(QObject* parent = nullptr);
    ~YtDlpEngine() override;
    bool isSample() const override { return false; }
    void setTools(const ToolPaths& t) { m_tools = t; }
    const ToolPaths& tools() const { return m_tools; }
    void setWorkFolder(const QString& dir) { m_work = dir; }   // yt-dlp's info files, read and deleted at once

    void lookUp(const QString& url) override;
    void check(const Channel& c) override;
    void start(const Job& job) override;
    void cancel(const QString& videoId) override;
    void cancelAll() override;
    int running() const { return int(m_runs.size()); }

    // The pieces, public for tests.
    static QString formatFor(const QString& quality, const QString& format);
    static QString outputTemplate(const Job& job);   // by job.options.naming (core::naming)
    static QStringList downloadArgs(const Job& job, const EngineOptions& o, const QString& ffmpegDir, const QString& infoDir,
                                    qint64 limitBytesPerSecond);
    static QStringList listingArgs(const QString& tabUrl, const EngineOptions& o);
    // Reads one tab's listing (yt-dlp -J --flat-playlist) into c: the channel's details, and its uploads appended.
    static bool parseListing(const QByteArray& json, Kind kind, Channel* c, QString* error);
    // What a yt-dlp error means for the video: Failed (tried again) or Unavailable (not without changes), and a
    // note in plain words.
    static Outcome::Code classify(const QString& error, QString* note);
    // One progress line from the template in downloadArgs: "[yta] <done> <total> <estimate>".
    static bool parseProgress(const QString& line, qint64* done, qint64* total);
    // The path printed by --print "%(filepath)j": a JSON string ("D:\\Lib\\\uff02Title\uff02 [id].mkv"); a plain one is
    // taken as it is.
    static QString filePathOf(const QString& printed);
    // The video file whose name ends in "[id]" somewhere in folder (not a thumbnail, subtitle or part file).
    static QString findVideoFile(const QString& folder, const QString& videoId);
    // "<video>.en-orig.srt" (YouTube's captions in the spoken language) becomes "<video>.en.srt", which Jellyfin reads
    // as English; when that one is there already (often the same text), the -orig copy goes. Returns files changed.
    static int tidySubtitles(const QString& videoFile);
    // TV naming: "Show - S2013E090300 - Title [id].mkv" (and its own files) becomes "Show - S2013E090301 - Title.mkv",
    // the first place of that day not taken in the season's folder. Returns the place.
    static int settleEpisode(QString* videoFile, const QString& videoId);

private:
    struct Run {
        QProcess* proc = nullptr;
        Job job;
        qint64 base = 0, lastDone = 0, lastTotal = 0;   // several files (video, then sound) add up
        QString file;
        QStringList errors;
        QByteArray outBuf;
        bool cancelled = false;
    };
    struct Listing;
    QProcess* newProcess();
    void list(const QString& baseUrl, std::function<void(bool, const Channel&, const QString&)> done);
    void listNext(std::shared_ptr<Listing> l);
    void onOutput(Run* r);
    void onDone(Run* r, int exitCode);
    void killTree(QProcess* p, bool wait);

    ToolPaths m_tools;
    QString m_work;
    QHash<QString, Run*> m_runs;
    QList<QProcess*> m_listings;
};

}  // namespace core
