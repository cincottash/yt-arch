#include "Tools.h"

#include "core/Format.h"

#include <QDate>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>

#include <memory>

namespace {
const QString kYtDlp = QStringLiteral("yt-dlp");
const QString kFfmpeg = QStringLiteral("ffmpeg");
const QString kDeno = QStringLiteral("Deno");
}  // namespace

Tools::Tools(const QString& folder, QObject* parent) : QObject(parent), m_folder(folder)
{
    m_net = new QNetworkAccessManager(this);
}

QString Tools::exe(const QString& name) const
{
#ifdef Q_OS_WIN
    return name + QStringLiteral(".exe");
#else
    return name;
#endif
}

QString Tools::inFolder(const QString& tool) const
{
    const QDir d(m_folder);
    if (tool == kYtDlp) return d.filePath(exe(QStringLiteral("yt-dlp")));
    if (tool == kFfmpeg) return d.filePath(QStringLiteral("ffmpeg/") + exe(QStringLiteral("ffmpeg")));
    return d.filePath(QStringLiteral("deno/") + exe(QStringLiteral("deno")));
}

core::ToolPaths Tools::paths() const
{
    core::ToolPaths p;
    // yt-dlp: always the app's own copy, which it keeps up to date. A system-wide yt-dlp is often months old (this
    // PC's was from January 2025), and YouTube breaks old ones. ffmpeg and Deno: the app's own, else the system's.
    if (QFileInfo::exists(inFolder(kYtDlp))) p.ytdlp = inFolder(kYtDlp);
    if (QFileInfo::exists(inFolder(kFfmpeg))) p.ffmpegDir = QFileInfo(inFolder(kFfmpeg)).absolutePath();
    else if (const QString f = QStandardPaths::findExecutable(QStringLiteral("ffmpeg")); !f.isEmpty()) p.ffmpegDir = QFileInfo(f).absolutePath();
    if (QFileInfo::exists(inFolder(kDeno))) p.denoDir = QFileInfo(inFolder(kDeno)).absolutePath();
    else if (const QString f = QStandardPaths::findExecutable(QStringLiteral("deno")); !f.isEmpty()) p.denoDir = QFileInfo(f).absolutePath();
    return p;
}

QStringList Tools::missing() const
{
    const core::ToolPaths p = paths();
    QStringList m;
    if (p.ytdlp.isEmpty()) m << kYtDlp;
    if (p.ffmpegDir.isEmpty()) m << kFfmpeg;
    if (p.denoDir.isEmpty()) m << kDeno;
    return m;
}

QString Tools::downloadUrl(const QString& tool)
{
#ifdef Q_OS_WIN
    if (tool == kYtDlp) return QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe");
    if (tool == kFfmpeg)
        return QStringLiteral("https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip");
    return QStringLiteral("https://github.com/denoland/deno/releases/latest/download/deno-x86_64-pc-windows-msvc.zip");
#else
    if (tool == kYtDlp) return QStringLiteral("https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux");
    if (tool == kFfmpeg)
        return QStringLiteral("https://github.com/yt-dlp/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-linux64-gpl.tar.xz");
    return QStringLiteral("https://github.com/denoland/deno/releases/latest/download/deno-x86_64-unknown-linux-gnu.zip");
#endif
}

void Tools::ensure()
{
    if (m_busy) return;
    m_todo = missing();
    if (m_todo.isEmpty()) {
        emit finished(true, QString());
        return;
    }
    m_busy = true;
    QDir().mkpath(m_folder);
    next();
}

void Tools::next()
{
    if (m_todo.isEmpty()) {
        done(true, QString());
        return;
    }
    fetch(m_todo.takeFirst());
}

void Tools::done(bool ok, const QString& error)
{
    m_busy = false;
    m_todo.clear();
    emit finished(ok, error);
}

void Tools::fetch(const QString& tool)
{
    const QUrl url(downloadUrl(tool));
    const QString name = url.fileName();
    const bool archive = name.endsWith(QLatin1String(".zip")) || name.endsWith(QLatin1String(".tar.xz"));
    const QString target = archive ? QDir(m_folder).filePath(QStringLiteral("download-") + name) : inFolder(tool);
    auto* file = new QFile(target + QStringLiteral(".part"));
    if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete file;
        done(false, QStringLiteral("Couldn't write to %1.").arg(QDir::toNativeSeparators(m_folder)));
        return;
    }
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral(APP_NAME "/" APP_VERSION));
    QNetworkReply* reply = m_net->get(req);
    emit progress(QStringLiteral("Fetching %1…").arg(tool));
    connect(reply, &QNetworkReply::readyRead, this, [reply, file] { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, tool](qint64 got, qint64 total) {
        if (total > 0)
            emit progress(QStringLiteral("Fetching %1: %2 of %3").arg(tool, core::fmt::size(got), core::fmt::size(total)));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, tool, target, archive] {
        file->write(reply->readAll());
        file->close();
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString err = reply->errorString();
        reply->deleteLater();
        const QString part = file->fileName();
        delete file;
        if (!ok) {
            QFile::remove(part);
            done(false, QStringLiteral("Couldn't fetch %1: %2").arg(tool, err));
            return;
        }
        QFile::remove(target);
        QFile::rename(part, target);
        if (!archive) {
            QFile::setPermissions(target, QFile::permissions(target) | QFile::ExeOwner | QFile::ExeUser);
            next();
            return;
        }
        unpack(tool, target);
    });
}

void Tools::unpack(const QString& tool, const QString& archive)
{
    emit progress(QStringLiteral("Unpacking %1…").arg(tool));
    const QString into = QDir(m_folder).filePath(QStringLiteral("unpack-") + tool.toLower());
    QDir(into).removeRecursively();
    QDir().mkpath(into);
    auto* p = new QProcess(this);
#ifdef Q_OS_WIN
    // Windows 10 and 11 come with tar, which also reads .zip files.
    p->setProgram(QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))).filePath(QStringLiteral("System32/tar.exe")));
    p->setArguments({QStringLiteral("-xf"), QDir::toNativeSeparators(archive), QStringLiteral("-C"), QDir::toNativeSeparators(into)});
#else
    if (archive.endsWith(QLatin1String(".zip"))) {
        p->setProgram(QStringLiteral("unzip"));
        p->setArguments({QStringLiteral("-o"), QStringLiteral("-q"), archive, QStringLiteral("-d"), into});
    } else {
        p->setProgram(QStringLiteral("tar"));
        p->setArguments({QStringLiteral("-xJf"), archive, QStringLiteral("-C"), into});
    }
#endif
    connect(p, &QProcess::finished, this, [this, p, tool, archive, into](int code, QProcess::ExitStatus) {
        p->deleteLater();
        QFile::remove(archive);
        // Find the program(s) wherever the archive put them, and move them to the tool's own folder.
        const QStringList wanted = tool == kFfmpeg ? QStringList{exe(QStringLiteral("ffmpeg")), exe(QStringLiteral("ffprobe"))}
                                                   : QStringList{exe(QStringLiteral("deno"))};
        const QString dest = QFileInfo(inFolder(tool)).absolutePath();
        QDir().mkpath(dest);
        int moved = 0;
        QDirIterator it(into, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            if (!wanted.contains(fi.fileName())) continue;
            const QString to = QDir(dest).filePath(fi.fileName());
            QFile::remove(to);
            if (QFile::rename(fi.absoluteFilePath(), to)) {
                QFile::setPermissions(to, QFile::permissions(to) | QFile::ExeOwner | QFile::ExeUser);
                ++moved;
            }
        }
        QDir(into).removeRecursively();
        if (code != 0 || moved == 0) {
#ifdef Q_OS_WIN
            done(false, QStringLiteral("Couldn't unpack %1.").arg(tool));
#else
            done(false, QStringLiteral("Couldn't unpack %1 (it needs %2). Installing %1 from the system's software store "
                                       "works too.").arg(tool, archive.endsWith(QLatin1String(".zip")) ? QStringLiteral("unzip") : QStringLiteral("tar and xz")));
#endif
            return;
        }
        next();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, tool](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        done(false, QStringLiteral("Couldn't unpack %1: the unpacking program couldn't be started.").arg(tool));
    });
    p->start();
}

void Tools::updateYtDlp(bool onlyOncePerDay)
{
    if (m_busy) return;
    const QString yt = inFolder(kYtDlp);
    const QString stamp = QDir(m_folder).filePath(QStringLiteral("yt-dlp-checked.txt"));
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    if (!QFileInfo::exists(yt)) {   // a system-wide yt-dlp is the system's to update
        emit finished(true, QString());
        return;
    }
    if (onlyOncePerDay) {
        QFile f(stamp);
        if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).trimmed() == today) {
            emit finished(true, QString());
            return;
        }
    }
    m_busy = true;
    emit progress(QStringLiteral("Checking for a newer yt-dlp…"));
    auto* p = new QProcess(this);
    p->setProgram(yt);
    p->setArguments({QStringLiteral("-U")});
    connect(p, &QProcess::finished, this, [this, p, stamp, today](int code, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput() + p->readAllStandardError());
        p->deleteLater();
        QFile f(stamp);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(today.toUtf8());
        m_busy = false;
        if (code != 0) {
            emit finished(false, QStringLiteral("yt-dlp couldn't update itself: %1").arg(out.trimmed().section(QLatin1Char('\n'), -1)));
            return;
        }
        emit progress(out.contains(QLatin1String("Updated yt-dlp"), Qt::CaseInsensitive) ? QStringLiteral("yt-dlp updated.")
                                                                                          : QStringLiteral("yt-dlp is up to date."));
        emit finished(true, QString());
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        m_busy = false;
        emit finished(false, QStringLiteral("yt-dlp couldn't be started."));
    });
    p->start();
}

void Tools::readVersions()
{
    const core::ToolPaths p = paths();
    struct Ask {
        QString tool, program;
        QStringList args;
    };
    QList<Ask> asks;
    if (!p.ytdlp.isEmpty()) asks << Ask{kYtDlp, p.ytdlp, {QStringLiteral("--version")}};
    if (!p.ffmpegDir.isEmpty()) asks << Ask{kFfmpeg, QDir(p.ffmpegDir).filePath(exe(QStringLiteral("ffmpeg"))), {QStringLiteral("-version")}};
    if (!p.denoDir.isEmpty()) asks << Ask{kDeno, QDir(p.denoDir).filePath(exe(QStringLiteral("deno"))), {QStringLiteral("--version")}};
    auto result = std::make_shared<QMap<QString, QString>>();
    for (const QString& t : {kYtDlp, kFfmpeg, kDeno}) result->insert(t, QString());
    if (asks.isEmpty()) {
        emit versions(*result);
        return;
    }
    auto left = std::make_shared<int>(int(asks.size()));
    for (const Ask& a : asks) {
        auto* proc = new QProcess(this);
        const QString tool = a.tool;
        auto finish = [this, proc, tool, result, left](const QString& v) {
            result->insert(tool, v);
            proc->deleteLater();
            if (--*left == 0) emit versions(*result);
        };
        connect(proc, &QProcess::finished, this, [proc, tool, finish](int, QProcess::ExitStatus) {
            QString line = QString::fromUtf8(proc->readAllStandardOutput()).section(QLatin1Char('\n'), 0, 0).trimmed();
            if (tool == kFfmpeg) line = line.section(QLatin1Char(' '), 2, 2);              // "ffmpeg version N-... Copyright"
            else if (tool == kDeno) line = line.section(QLatin1Char(' '), 1, 1);           // "deno 2.1.4 (stable, ...)"
            finish(line.isEmpty() ? QStringLiteral("?") : line);
        });
        connect(proc, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) finish(QStringLiteral("?"));
        });
        proc->start(a.program, a.args);
    }
}
