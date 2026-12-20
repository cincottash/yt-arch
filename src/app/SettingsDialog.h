// The Settings window (File > Settings…). Changes apply at once; OK keeps them, Cancel (and Escape, and the close
// button) puts back what this window changed since it opened.
#pragma once

#include "Settings.h"

#include <QDialog>
#include <functional>

class QTabWidget;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { Library, NewChannels, Downloads, Jellyfin, SignIn, Tools };
    SettingsDialog(Settings& s, bool sample, std::function<void()> changed, QWidget* parent = nullptr);
    void showPage(Page p);
    QString jellyfinKey() const { return m_key; }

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
    QString m_key;
};
