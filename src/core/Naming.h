// Where each downloaded video goes. Each channel chooses (ChannelOptions::naming):
//
//   title (the default): the video's own title, in the channel's folder
//     <library>/Orbital Workshop/Building a Rocket Stove.mkv
//     Only when another video of the channel has the same title, the later one gets its upload date:
//     <library>/Orbital Workshop/Livestream (2026-05-01).mkv
//
//   tv: named the way Jellyfin's Shows libraries read them: the channel is a series, each year a season, each video
//   an episode numbered by its upload date
//     <library>/Orbital Workshop/Season 2026/Orbital Workshop - S2026E121401 - Building a Rocket Stove.mkv
//     The episode number is the upload date's month and day and the video's place on that day (01, 02...), so the
//     episodes sort by date and two uploads on one day never share a number.
//
// The video's YouTube id is in its .nfo file (<uniqueid type="youtube">), which is how a video already in the
// folder is recognized; older files with "[id]" in the name are recognized by that.
#pragma once

#include "Library.h"

namespace core::naming {

QString namingLabel(const QString& naming);    // "Video Title", "TV Episodes (a Season per Year)"

// Characters Windows and Linux don't allow in a file name are replaced, trailing dots and spaces dropped, the
// length capped. Never empty.
QString safeName(const QString& name, int maxLength = 120);

// The video's place among the channel's uploads on the same day (1 for the first), by the channel's list order.
int placeOnDay(const Channel& c, const Video& v);

// Title naming: what is added to the title so that it doesn't clash with an earlier video of the same title.
struct Clash {
    bool date = false;   // " (2026-05-01)"
    bool id = false;     // " [abc123def45]" too: an earlier one has the same title and the same date
};
Clash titleClash(const Channel& c, const Video& v);

// The path inside the library folder, without the extension, by the channel's naming:
// "Channel/Title", "Channel/Title (2026-05-01)" or "Channel/Season 2026/Channel - S2026E121401 - Title".
QString relativeBase(const Channel& c, const Video& v);

}  // namespace core::naming
