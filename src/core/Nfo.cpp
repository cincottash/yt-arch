#include "Nfo.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamWriter>

namespace core::nfo {

namespace {

QDate uploadDate(const QJsonObject& info)
{
    const QString d = info.value(QLatin1String("upload_date")).toString();   // YYYYMMDD
    QDate date = QDate::fromString(d, QStringLiteral("yyyyMMdd"));
    if (!date.isValid() && info.value(QLatin1String("timestamp")).isDouble())
        date = QDateTime::fromSecsSinceEpoch(qint64(info.value(QLatin1String("timestamp")).toDouble())).date();
    return date;
}

bool save(const QString& path, const QByteArray& data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(data);
    return f.commit();
}

}  // namespace

QByteArray episodeXml(const QJsonObject& info, const QString& showName, const QString& naming, int place)
{
    const bool tv = naming == QLatin1String("tv");
    QByteArray out;
    QXmlStreamWriter x(&out);
    x.setAutoFormatting(true);
    x.writeStartDocument(QStringLiteral("1.0"), true);
    x.writeStartElement(tv ? QStringLiteral("episodedetails") : QStringLiteral("movie"));
    x.writeTextElement(QStringLiteral("title"), info.value(QLatin1String("title")).toString());
    if (tv) x.writeTextElement(QStringLiteral("showtitle"), showName);
    x.writeTextElement(QStringLiteral("plot"), info.value(QLatin1String("description")).toString());
    const QDate date = uploadDate(info);
    if (date.isValid()) {
        x.writeTextElement(QStringLiteral("aired"), date.toString(Qt::ISODate));
        x.writeTextElement(QStringLiteral("premiered"), date.toString(Qt::ISODate));
        x.writeTextElement(QStringLiteral("year"), QString::number(date.year()));
        if (tv) {
            x.writeTextElement(QStringLiteral("season"), QString::number(date.year()));
            x.writeTextElement(QStringLiteral("episode"),
                               QString::number(date.month() * 10000 + date.day() * 100 + qBound(1, place, 99)));
        }
    }
    const int seconds = info.value(QLatin1String("duration")).toInt();
    if (seconds > 0) x.writeTextElement(QStringLiteral("runtime"), QString::number(qMax(1, (seconds + 30) / 60)));
    x.writeStartElement(QStringLiteral("uniqueid"));
    x.writeAttribute(QStringLiteral("type"), QStringLiteral("youtube"));
    x.writeAttribute(QStringLiteral("default"), QStringLiteral("true"));
    x.writeCharacters(info.value(QLatin1String("id")).toString());
    x.writeEndElement();
    x.writeTextElement(QStringLiteral("studio"), showName);
    const QString uploader = info.value(QLatin1String("uploader")).toString();
    if (!uploader.isEmpty()) x.writeTextElement(QStringLiteral("director"), uploader);
    x.writeTextElement(QStringLiteral("dateadded"), QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    x.writeEndElement();
    x.writeEndDocument();
    return out;
}

QByteArray showXml(const Channel& c)
{
    QByteArray out;
    QXmlStreamWriter x(&out);
    x.setAutoFormatting(true);
    x.writeStartDocument(QStringLiteral("1.0"), true);
    x.writeStartElement(QStringLiteral("tvshow"));
    x.writeTextElement(QStringLiteral("title"), c.name);
    x.writeTextElement(QStringLiteral("plot"), c.description);
    x.writeStartElement(QStringLiteral("uniqueid"));
    x.writeAttribute(QStringLiteral("type"), QStringLiteral("youtube"));
    x.writeAttribute(QStringLiteral("default"), QStringLiteral("true"));
    x.writeCharacters(c.id);
    x.writeEndElement();
    x.writeTextElement(QStringLiteral("studio"), QStringLiteral("YouTube"));
    x.writeTextElement(QStringLiteral("genre"), QStringLiteral("YouTube"));
    x.writeEndElement();
    x.writeEndDocument();
    return out;
}

bool writeEpisode(const QString& videoFile, const QJsonObject& info, const QString& showName, const QString& naming, int place)
{
    const QFileInfo fi(videoFile);
    return save(fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".nfo")), episodeXml(info, showName, naming, place));
}

QString youtubeIdOf(const QString& nfoFile)
{
    QFile f(nfoFile);
    if (!f.open(QIODevice::ReadOnly)) return {};
    static const QRegularExpression re(QStringLiteral("<uniqueid[^>]*type=\"youtube\"[^>]*>\\s*([A-Za-z0-9_-]{11})\\s*</uniqueid>"));
    const QRegularExpressionMatch m = re.match(QString::fromUtf8(f.read(256 * 1024)));
    return m.hasMatch() ? m.captured(1) : QString();
}

bool writeShow(const Channel& c)
{
    const QString dir = c.folder();
    if (dir.isEmpty() || !QDir().mkpath(dir)) return false;
    const QString path = QDir(dir).filePath(QStringLiteral("tvshow.nfo"));
    if (QFileInfo::exists(path)) return true;
    return save(path, showXml(c));
}

}  // namespace core::nfo
