// The download tools (yt-dlp, ffmpeg, Deno): found in the app data folder's tools folder or on the system's PATH,
// fetched from their official GitHub releases when missing, and yt-dlp kept up to date (yt-dlp -U).
#pragma once

#include "core/YtDlpEngine.h"

#include <QMap>
#include <QObject>
#include <QStringList>

class QNetworkAccessManager;

class Tools : public QObject {
    Q_OBJECT
public:
    explicit Tools(const QString& folder, QObject* parent = nullptr);
    QString folder() const { return m_folder; }
    core::ToolPaths paths() const;          // what's there now
    QStringList missing() const;            // "yt-dlp", "ffmpeg", "Deno"
    bool busy() const { return m_busy; }

    void ensure();                          // fetch what's missing: progress(), then finished()
    void updateYtDlp(bool onlyOncePerDay);  // yt-dlp -U: progress(), then finished()
    void readVersions();                    // versions()

    // Where each tool comes from on this system (exposed for tests).
    static QString downloadUrl(const QString& tool);

signals:
    void progress(const QString& text);
    void finished(bool ok, const QString& error);
    void versions(const QMap<QString, QString>& v);   // tool -> version ("" if missing)

private:
    QString exe(const QString& name) const;           // name + ".exe" on Windows
    QString inFolder(const QString& tool) const;      // the tool's own path inside the tools folder
    void next();
    void fetch(const QString& tool);
    void unpack(const QString& tool, const QString& archive);
    void done(bool ok, const QString& error);

    QString m_folder;
    QNetworkAccessManager* m_net = nullptr;
    QStringList m_todo;
    bool m_busy = false;
};
