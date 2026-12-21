// The preview build's stand-in for YouTube: made-up channels and simulated downloads, so the whole window can be
// tried before the real engine (yt-dlp) is plugged in. Nothing goes on the network and nothing is written to disk.
#pragma once

#include "Engine.h"

#include <QHash>
#include <QTimer>

namespace core {

// Three made-up channels in different states (partly downloaded with a failure, not started, up to date).
QList<Channel> sampleChannels(const ChannelOptions& defaults);

class SampleEngine : public Engine {
    Q_OBJECT
public:
    explicit SampleEngine(QObject* parent = nullptr);
    bool isSample() const override { return true; }
    void lookUp(const QString& url) override;
    void check(const Channel& c) override;
    void start(const Job& job) override;
    void cancel(const QString& videoId) override;

    double bytesPerSecond = 14.0 * 1024 * 1024;   // shared by the running downloads

private:
    void tick();
    struct Running {
        qint64 total = 0;
        qint64 done = 0;
        QString file;
    };
    QHash<QString, Running> m_running;
    QHash<QString, qint64> m_partial;   // what a cancelled download had, so a restart carries on
    QTimer m_timer;
};

}  // namespace core
