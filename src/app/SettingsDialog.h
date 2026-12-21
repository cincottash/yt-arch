// The Settings window (File > Settings…). Changes apply at once; OK keeps them, Cancel (and Escape, and the close
// button) puts back what this window changed since it opened.
#pragma once

#include "Settings.h"

#include <QDialog>
#include <functional>

class QTabWidget;
class Net;
class Tools;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { LibraryPage, NewChannelsPage, DownloadsPage, JellyfinPage, SignInPage, ToolsPage };
    // tools and net may be nullptr (the sample engine, pictures): their buttons are then disabled.
    SettingsDialog(Settings& s, bool sample, std::function<void()> changed, Tools* tools, Net* net, QWidget* parent = nullptr);
    void showPage(Page p);
    QString jellyfinKey() const { return m_key; }
    bool keyChanged() const { return m_key != m_keyAtStart; }

    void reject() override;

private:
    QWidget* libraryPage();
    QWidget* newChannelsPage();
    QWidget* downloadsPage();
    QWidget* jellyfinPage();
    QWidget* signInPage();
    QWidget* toolsPage();
    void changed();

    Settings& m_s;
    const Settings m_snapshot;
    bool m_sample;
    std::function<void()> m_changed;
    QTabWidget* m_tabs = nullptr;
    Tools* m_tools = nullptr;
    Net* m_net = nullptr;
    QString m_key, m_keyAtStart;
};
