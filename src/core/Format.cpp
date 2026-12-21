#include "Format.h"

#include <QLocale>

namespace core::fmt {

namespace {
QString& chosenData()
{
    static QString unit = QStringLiteral("auto");
    return unit;
}
QString& chosenSpeed()
{
    static QString unit = QStringLiteral("auto");
    return unit;
}
}  // namespace

void setUnits(const QString& data, const QString& speed)
{
    chosenData() = data.isEmpty() ? QStringLiteral("auto") : data;
    chosenSpeed() = speed.isEmpty() ? QStringLiteral("auto") : speed;
}

QString dataUnit() { return chosenData(); }
QString speedUnit() { return chosenSpeed(); }

static QString number(double v, int decimals)
{
    return QLocale::system().toString(v, 'f', decimals);
}

QString size(qint64 bytes, const QString& unitIn)
{
    const QString unit = unitIn.isEmpty() ? chosenData() : unitIn;
    const double kb = 1024.0, mb = kb * 1024, gb = mb * 1024, tb = gb * 1024;
    const double b = double(qMax<qint64>(0, bytes));
    if (unit == QLatin1String("KB")) return number(b / kb, b < 10 * kb ? 1 : 0) + QStringLiteral(" KB");
    if (unit == QLatin1String("MB")) return number(b / mb, b < 10 * mb ? 1 : 0) + QStringLiteral(" MB");
    if (unit == QLatin1String("GB")) return number(b / gb, 2) + QStringLiteral(" GB");
    if (unit == QLatin1String("TB")) return number(b / tb, b < 10 * gb ? 3 : 2) + QStringLiteral(" TB");
    if (b >= tb) return number(b / tb, 2) + QStringLiteral(" TB");
    if (b >= gb) return number(b / gb, b >= 100 * gb ? 0 : 1) + QStringLiteral(" GB");
    if (b >= mb) return number(b / mb, b >= 100 * mb ? 0 : 1) + QStringLiteral(" MB");
    if (b >= kb) return number(b / kb, 0) + QStringLiteral(" KB");
    return number(b, 0) + QStringLiteral(" B");
}

QString speed(double bps, const QString& unitIn)
{
    const QString unit = unitIn.isEmpty() ? chosenSpeed() : unitIn;
    bps = qMax(0.0, bps);
    if (unit == QLatin1String("Mbit/s")) return number(bps * 8 / 1e6, 1) + QStringLiteral(" Mbit/s");
    if (unit == QLatin1String("MB/s")) return number(bps / (1024.0 * 1024), 1) + QStringLiteral(" MB/s");
    if (unit == QLatin1String("KB/s")) return number(bps / 1024.0, 0) + QStringLiteral(" KB/s");
    if (bps >= 1024.0 * 1024) return number(bps / (1024.0 * 1024), 1) + QStringLiteral(" MB/s");
    return number(bps / 1024.0, 0) + QStringLiteral(" KB/s");
}

QString length(int seconds)
{
    seconds = qMax(0, seconds);
    const int h = seconds / 3600, m = (seconds / 60) % 60, s = seconds % 60;
    if (h > 0) return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

QString timeLeft(qint64 seconds)
{
    if (seconds < 60) return QStringLiteral("~%1 s").arg(qMax<qint64>(1, seconds));
    const qint64 min = (seconds + 30) / 60;
    if (min < 60) return QStringLiteral("~%1 min").arg(min);
    const qint64 h = min / 60;
    if (h < 48) return QStringLiteral("~%1 h %2 min").arg(h).arg(min % 60);
    return QStringLiteral("~%1 d %2 h").arg(h / 24).arg(h % 24);
}

QString count(qint64 n) { return QLocale::system().toString(n); }

QString countOf(qint64 n, const QString& one, const QString& many)
{
    return count(n) + QLatin1Char(' ') + (n == 1 ? one : many);
}

}  // namespace core::fmt
