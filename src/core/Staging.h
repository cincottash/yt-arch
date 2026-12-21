// The Staging page's work: find the videos in a download folder, give each a name in Jellyfin's standard form, and
// make that name in a separate Ready folder. The downloaded files are never renamed, moved or changed (qBittorrent
// may still be seeding them): the Ready folder gets hard links where the drive allows (no extra space), copies
// elsewhere. Each run is recorded, so Undo removes exactly what it made.
//
//   Ready/Movies/3-10 to Yuma (2007) [imdbid-tt0381849]/3-10 to Yuma (2007).mkv
//   Ready/TV/24 (2001) [imdbid-tt0285331]/Season 01/24 S01E01.mkv            (+ .en.srt beside it)
#pragma once

#include "ReleaseName.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>

namespace core {

struct StagedFile {
    QString path;           // the video file (absolute)
    QString relative;       // its path inside the staging folder, as shown
    qint64 bytes = 0;
    Release release;        // what its name says
    QStringList subtitles;  // subtitle files that belong to it (absolute)
};

// Every video file under folder, without samples and trailers, with its subtitles.
QList<StagedFile> scanStaging(const QString& folder, const std::atomic_bool* stop = nullptr);

// What a file is, once matched: the movie or series on IMDb (imdbId may be empty for a match typed by hand).
struct MediaMatch {
    Release::Kind kind = Release::Unknown;   // Movie, or Episode (the series)
    QString imdbId;
    QString title;
    int year = 0;
    bool isValid() const { return kind != Release::Unknown && !title.isEmpty(); }
    QJsonObject toJson() const;
    static MediaMatch fromJson(const QJsonObject& o);
};

// A title made safe for a file name, the way media servers expect: "3:10 to Yuma" -> "3-10 to Yuma",
// "Mission: Impossible" -> "Mission - Impossible", other characters Windows refuses are dropped.
QString jellyfinSafe(const QString& title);

// The path inside the Ready folder, Jellyfin's standard naming. ext without a dot. Empty if it can't be named
// (an episode without season or episode number).
QString jellyfinPath(const MediaMatch& m, const Release& r, const QString& ext, bool withImdbId);
// A subtitle's name beside the video: "<video base>.<language>[.forced|.sdh].<ext>", the language read from the
// subtitle's own name ("English.srt", "movie.eng.srt", "2_English.srt"); n > 1 adds ".n" for a second one alike.
QString subtitleName(const QString& videoBase, const QString& subtitlePath, int n);

// One file to make in the Ready folder.
struct ReadyItem {
    QString source;
    QString target;         // absolute
    qint64 bytes = 0;
};

struct ReadyResult {
    int linked = 0, copied = 0, already = 0, failed = 0;
    QStringList created;    // files made (for Undo)
    QStringList folders;    // folders made (for Undo, removed if empty)
    QStringList errors;
};

// Makes each target as a hard link to its source (same drive) or a copy. A target that already exists with the same
// size counts as done; one with another size is left alone and reported. progress(doneBytes, totalBytes, file)
// returns false to stop. Call it on a worker thread.
ReadyResult makeReady(const QList<ReadyItem>& items, const std::function<bool(qint64, qint64, const QString&)>& progress);

// Undo: removes the files a run made, then the folders it made that are now empty. Only paths recorded by the run
// are touched; the downloaded files themselves never are. Returns how many files were removed.
int undoReady(const QStringList& created, const QStringList& folders, QStringList* errors);

}  // namespace core
