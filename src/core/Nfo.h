// The info files Jellyfin reads beside the videos (Kodi's .nfo format), so it shows each video's title,
// description and date without looking anything up online: with TV naming each channel is a series (tvshow.nfo)
// and each video an episode; with title naming each video is a video of its own (<movie>).
#pragma once

#include "Library.h"

#include <QJsonObject>

namespace core::nfo {

// <video file without extension>.nfo from yt-dlp's info JSON of the video. naming: "tv" (season and episode from
// the upload date, core::naming; `place` is the video's place among that day's uploads) or "title".
bool writeEpisode(const QString& videoFile, const QJsonObject& info, const QString& showName, const QString& naming, int place);

// tvshow.nfo in the channel's folder (written once; an existing one is left alone).
bool writeShow(const Channel& c);

// The YouTube id in an .nfo file this app wrote (<uniqueid type="youtube">); empty if none.
QString youtubeIdOf(const QString& nfoFile);

// The XML of both, for tests.
QByteArray episodeXml(const QJsonObject& info, const QString& showName, const QString& naming, int place);
QByteArray showXml(const Channel& c);

}  // namespace core::nfo
