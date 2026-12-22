// Torrent search with qBittorrent's search plugins, either through qBittorrent itself (its Web UI, when the Torrents
// page uses qBittorrent) or by running the same plugins here with Python (the built-in engine, or qBittorrent not
// running): its "nova3" folder, read only (Python runs with -B, so nothing is written there).
#pragma once

#include "core/TorrentSearch.h"

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <functional>

class QbtClient;

class TorrentSearcher : public QObject {
    Q_OBJECT
public:
    explicit TorrentSearcher(QObject* parent = nullptr);
    ~TorrentSearcher() override;
    void setQbt(QbtClient* c);                       // nullptr: the plugins run here
    bool viaQbt() const { return m_qbt != nullptr; }
    void plugins(std::function<void(QList<core::search::Plugin> plugins, QString error)> done);
    // plugin: "all", "enabled" or a plugin's name; category: one of core::search::categories().
    void start(const QString& query, const QString& category, const QString& plugin);
    void stop();
    bool running() const { return m_running; }

    static QString novaFolder();                     // qBittorrent's search plugins ("" when none)
    static QString python();                         // "py" or "python3" ... ("" when none)
    // Tests: another plugins folder and Python (a stand-in nova2.py).
    void setNovaFolderForTests(const QString& folder) { m_novaForTests = folder; }

signals:
    void found(const QList<core::search::Result>& results);   // more results (as they come)
    void finished(int total, const QString& problem);         // problem: why nothing could be searched, else ""

private:
    QString nova() const { return m_novaForTests.isEmpty() ? novaFolder() : m_novaForTests; }
    void pollQbt();
    void finish(const QString& problem);
    QPointer<QbtClient> m_qbt;
    QProcess* m_proc = nullptr;
    QByteArray m_buffer;
    QTimer m_poll, m_limit;
    int m_qbtId = -1, m_offset = 0, m_total = 0;
    bool m_running = false;
    QString m_novaForTests;
};
