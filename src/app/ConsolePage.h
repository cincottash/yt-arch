// The Console page (System > Console): SSH terminals to the servers, one tab each, as in a terminal app. A session
// runs on its own thread; the window never waits on the network.
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/Ssh.h"

#include <QMutex>
#include <QThread>
#include <atomic>

class QComboBox;
class QLabel;
class QPushButton;
class QTabWidget;
class TerminalWidget;

class ShellSession : public QThread {
    Q_OBJECT
public:
    ShellSession(const core::SshProfile& p, const QString& secret, bool acceptNewKey, const QString& startFolder, QObject* parent = nullptr);
    ~ShellSession() override;
    void write(const QByteArray& data);
    void resizeTerminal(int cols, int rows);
    void stop() { m_stop = true; }

signals:
    void output(const QByteArray& data);
    void opened();
    void failed(const QString& error, int hostKey, const QString& fingerprint);
    void closed();

protected:
    void run() override;

private:
    core::SshProfile m_profile;
    QString m_secret, m_folder;
    bool m_accept;
    QMutex m_mutex;
    QByteArray m_pending;
    int m_cols = 80, m_rows = 24;
    bool m_resize = false;
    std::atomic_bool m_stop{false};
};

class ConsolePage : public Page {
    Q_OBJECT
public:
    explicit ConsolePage(Settings& s, QWidget* parent = nullptr);
    ~ConsolePage() override;

    QString key() const override { return QStringLiteral("console"); }
    QString title() const override { return QStringLiteral("Console"); }
    QMenu* toolsMenu() override { return m_menu; }
    QString badge() const override;
    QString statusText() const override;
    void applyLook() override;
    bool activityShown() const override { return false; }
    void focusSearch() override {}
    void log(const QString& text, bool detailed = false) override;

    void serversChanged();
    void openSession(const core::SshProfile& p, const QString& folder = QString());
    int sessionCount() const;

private:
    void start(TerminalWidget* term, const core::SshProfile& p, const QString& secret, bool accept, const QString& folder, int round);
    void closeTab(int index);

    Settings& m_s;
    QMenu* m_menu = nullptr;
    QComboBox* m_servers = nullptr;
    QPushButton* m_openBtn = nullptr;
    QTabWidget* m_tabs = nullptr;
    QLabel* m_empty = nullptr;
    QLabel* m_note = nullptr;
};
