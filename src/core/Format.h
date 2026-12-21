// Numbers shown to the user, in the system's number format, each with its unit.
#pragma once

#include <QString>

namespace core::fmt {

// The units chosen in View > Units, used where no unit is passed (the app sets them at start and when they change).
// data: "auto", "KB", "MB", "GB" or "TB"; speed: "auto", "KB/s", "MB/s" or "Mbit/s".
void setUnits(const QString& data, const QString& speed);
QString dataUnit();
QString speedUnit();

// unit: "auto", "KB", "MB", "GB" or "TB"; empty: the unit chosen in View > Units > Data
QString size(qint64 bytes, const QString& unit = QString());
// unit: "auto", "KB/s", "MB/s" or "Mbit/s"; empty: the unit chosen in View > Units > Speed
QString speed(double bytesPerSecond, const QString& unit = QString());
QString length(int seconds);              // "0:58", "18:42", "1:02:03"
QString timeLeft(qint64 seconds);         // "~45 s", "~12 min", "~1 h 12 min", "~2 d 3 h"
QString count(qint64 n);                  // "1,234" (the system's thousands separator)
QString countOf(qint64 n, const QString& one, const QString& many);   // "1 video", "3 videos"

}  // namespace core::fmt
