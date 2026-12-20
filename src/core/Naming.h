// Where each downloaded video goes, named the way Jellyfin's Shows libraries read them: the channel is a series,
// each year a season, each video an episode numbered by its upload date.
//
//   <library>/Orbital Workshop/Season 2026/Orbital Workshop - S2026E121401 - Building a Rocket Stove [abc123def45].mkv
//
// The episode number is the upload date's month and day and the video's place on that day (01, 02...), so the
// episodes sort by date and two uploads on one day never share a number.
#pragma once

#include "Library.h"

namespace core::naming {

// "shows": channel / Season YYYY / file (Jellyfin Shows). "flat": channel / file.
QString layoutLabel(const QString& layout);

// Characters Windows and Linux don't allow in a file name are replaced, trailing dots and spaces dropped, the
// length capped. Never empty.
QString safeName(const QString& name, int maxLength = 120);

// The video's place among the channel's uploads on the same day (1 for the first), by the channel's list order.
int placeOnDay(const Channel& c, const Video& v);

// The path inside the library folder, without the extension: "Channel/Season 2026/Channel - S2026E121401 - Title [id]".
QString relativeBase(const Channel& c, const Video& v, const QString& layout);

}  // namespace core::naming
