// The channels the app keeps, their videos and each channel's download options. No GUI and no OS code here.
#pragma once

#include <QDate>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace core {

// What kind of upload a video is: YouTube lists them on the channel's Videos, Shorts and Live tabs.
enum class Kind { Video, Short, Stream };
QString kindKey(Kind k);                  // "video", "short", "stream" (saved values: never rename)
Kind kindFromKey(const QString& key);
QString kindName(Kind k);                 // "Videos", "Shorts", "Live Streams" (shown)

// Deleted: it was downloaded, then its file went from the library folder (the user deleted it); it's left out
// (unticked) until it's ticked again.
enum class Status { None, Waiting, Downloading, Done, Failed, Unavailable, Deleted };
QString statusKey(Status s);              // saved values: never rename
Status statusFromKey(const QString& key);

struct Video {
    QString id;                           // YouTube's 11-character video id
    QString title;
    QDate uploaded;
    int seconds = 0;
    Kind kind = Kind::Video;
    qint64 bytes = 0;                     // estimated size at the channel's quality (0: unknown)
    bool chosen = false;                  // part of the library: downloaded when Start is clicked
    Status status = Status::None;
    QString note;                         // why it failed or isn't available
    QString file;                         // the downloaded file, once there is one
    bool isNew = false;                   // found by the last check (not saved)
};

// Where and how one channel is downloaded. New channels start from the defaults in the Settings window.
struct ChannelOptions {
    QString folder;                       // the library folder; the channel gets its own folder inside it
    QString quality = QStringLiteral("1080");      // best, 2160, 1440, 1080, 720, 480, audio
    QString format = QStringLiteral("mkv");        // mkv, mp4
    // The kinds the channel includes (Include above the video list): shown, ticked by themselves when a check finds
    // them, and downloaded. Kinds left out are hidden and never downloaded, ticked or not. Saved as "new_kinds".
    QStringList newKinds = {QStringLiteral("video")};
    bool includes(Kind k) const { return newKinds.contains(kindKey(k)); }
    QString subtitles = QStringLiteral("en");      // none, en, all, or a language code
    QString sponsors = QStringLiteral("keep");     // keep, chapters, cut
    int keepNewest = 0;                   // 0: keep every video; N: only the newest N stay in the library
    QString naming = QStringLiteral("title");      // title: "<Title>.mkv"; tv: Season per year, episodes by date (core::naming)

    QJsonObject toJson() const;
    static ChannelOptions fromJson(const QJsonObject& o, const ChannelOptions& defaults);
};

struct Channel {
    QString id;                           // YouTube's channel id (UC...)
    QString name;
    QString handle;                       // @name, if the channel has one
    QString url;
    QString description;
    QString avatarUrl;                    // the channel's picture: the series' poster in Jellyfin
    QString bannerUrl;                    // the channel's banner: the series' background
    ChannelOptions options;
    QList<Video> videos;                  // newest first
    QDateTime lastChecked;

    int count(Status s) const;
    int chosenCount() const;              // ticked, of the kinds the channel includes
    int toDownload() const;               // ticked, included and not downloaded yet
    int leftOut(Kind k) const;            // videos of a kind the channel doesn't include (0 if it does)
    qint64 bytesToDownload() const;
    Video* find(const QString& videoId);
    QString folder() const;               // the channel's own folder inside its library folder
    QJsonObject toJson() const;
    static Channel fromJson(const QJsonObject& o, const ChannelOptions& defaults);
};

// What a check found, merged into the channel's list: new uploads are added (ticked if their kind is one the
// channel downloads by itself), known ones keep what the app knows about them, ones gone from YouTube stay.
struct MergeResult {
    int added = 0;
    int chosen = 0;
};
MergeResult mergeUploads(Channel& c, const QList<Video>& uploads, bool markNew);

// Videos already in the channel's folder (a file whose name holds "[id]") count as downloaded. Returns how many
// changed. Reads the folder only.
int findExisting(Channel& c);

// Downloaded videos whose file has gone (the user deleted it) become Deleted and unticked, so they aren't downloaded
// again by themselves. Nothing changes while the library folder can't be reached. Returns how many. Run it after
// findExisting(), which finds a file that was moved or put back.
int findMissing(Channel& c);

// Include changed to these kinds: a kind turned on ticks its videos that aren't downloaded yet (not the ones deleted
// by hand or unavailable), a kind turned off unticks its videos not downloaded (files already there stay). Returns
// how many videos changed.
int setIncluded(Channel& c, const QStringList& kinds);

// Clear Status: a failed, unavailable or deleted video goes back to no status (and no note). Downloaded,
// waiting and downloading ones keep theirs. Returns whether it changed.
bool clearStatus(Video& v);

// The outcome of one download.
struct Outcome {
    enum Code { Ok, Failed, Unavailable };
    Code code = Failed;
    QString error;                        // why it failed or isn't available
    QString file;                         // the video file
    QString title;                        // what YouTube says now (empty: unknown)
    QDate uploaded;
    int seconds = 0;
    qint64 bytes = 0;
};
void applyOutcome(Channel& c, const QString& videoId, const Outcome& o);

// After a download: with "keep only the newest N", the downloaded videos past the newest N are deleted (the
// video file and the files beside it that share its name). Returns the titles deleted.
QStringList keepNewest(Channel& c);

// The channel list, saved as channels.json in the app data folder (written in one go: never half a file).
QList<Channel> loadChannels(const QString& path, const ChannelOptions& defaults);
bool saveChannels(const QString& path, const QList<Channel>& channels);

// A rough size for a video of this length at this quality (video and sound), until the real size is known.
qint64 estimateBytes(int seconds, const QString& quality);

// A pasted channel link (or a bare @handle) made canonical: https://www.youtube.com/@name, /channel/UC..., /c/name or
// /user/name. Empty if the text isn't a channel link (a single video's link, a playlist, another site).
QString channelUrl(const QString& pasted);
// The part a person recognizes: "@name", "UC...", "name". Empty for an empty url.
QString channelLabel(const QString& url);

}  // namespace core
