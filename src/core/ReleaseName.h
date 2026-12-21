// Reads what a downloaded file is from its name (and its folder's): a movie with a title and year, or an episode
// of a show with season and episode numbers. Release names look like
//   3.10.To.Yuma.2007.2160p.4K.BluRay.x265.10bit.AAC5.1-[YTS.MX].mkv
//   www.Torrenting.com - It Follows 2015 1080p BluRay x264-nikt0
//   24 (2001) - S01E01 - 12.00 A.M. - 1.00 A.M. (1080p BluRay x265 Silence).mkv
//   Show.Name.S02E05E06.720p.HDTV.x264-GRP.mkv
#pragma once

#include <QString>

namespace core {

struct Release {
    enum Kind { Unknown, Movie, Episode };
    Kind kind = Unknown;
    QString title;          // "3 10 To Yuma", "It Follows", "24", "Show Name"
    int year = 0;           // 0: not in the name
    int season = -1;
    int episode = -1;
    int lastEpisode = -1;   // a double episode (S02E05E06, S02E05-E06): 6
};

// fileName: the file's name; folder: the name of the folder it's in (used when the file's own name says too little).
Release parseRelease(const QString& fileName, const QString& folder = QString());

// The form used to compare titles: lower case, accents and punctuation gone, "&" read as "and", single spaces.
// "3:10 to Yuma" and "3.10.To.Yuma" both become "3 10 to yuma".
QString normalizeTitle(const QString& title);

}  // namespace core
