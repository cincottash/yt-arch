// The info files Jellyfin reads beside the videos (Kodi's .nfo format), so it shows each video's title,
// description and date, and each channel as a series, without looking anything up online.
#pragma once

#include "Library.h"

#include <QJsonObject>

namespace core::nfo {

// <video file without extension>.nfo from yt-dlp's info JSON of the video. Season and episode come from the upload
// date (core::naming); `place` is the video's place among that day's uploads.
bool writeEpisode(const QString& videoFile, const QJsonObject& info, const QString& showName, const QString& layout, int place);

// tvshow.nfo in the channel's folder (written once; an existing one is left alone).
bool writeShow(const Channel& c);

// The XML of both, for tests.
QByteArray episodeXml(const QJsonObject& info, const QString& showName, const QString& layout, int place);
QByteArray showXml(const Channel& c);

}  // namespace core::nfo
