// The Settings window (the Settings menu). Changes apply at once; OK keeps them, Cancel (and Escape, and the close
// button) puts back what this window changed since it opened. Reset to Defaults… puts this window's options back
// to their defaults (Cancel still undoes that too).
#pragma once

#include "Settings.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QTabWidget;
class QTreeWidget;
class Net;
class Shortcuts;
class Tools;

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    enum Page { LibraryPage, NewChannelsPage, DownloadsPage, JellyfinPage, SignInPage, ToolsPage, ShortcutsPage };
    // tools and net may be nullptr (the sample engine, pictures): their buttons are then disabled. shortcuts: the
    // menu commands' keys (nullptr: the Keyboard Shortcuts page says they're changed in the main window).
    SettingsDialog(Settings& s, bool sample, std::function<void()> changed, Tools* tools, Net* net, QWidget* parent = nullptr,
                   Shortcuts* shortcuts = nullptr);
    void showPage(Page p);
    QString jellyfinKey() const { return m_key; }
    bool keyChanged() const { return m_key != m_keyAtStart; }
    // Every option of this window back to its default (keyboard shortcuts too); asks first when ask is true.
    void resetToDefaults(bool ask = true);
    QString message() const;                 // the line above the buttons (what Reset did, a shortcut problem)

    void reject() override;

private:
    QWidget* libraryPage();
    QWidget* newChannelsPage();
    QWidget* downloadsPage();
    QWidget* jellyfinPage();
    QWidget* signInPage();
    QWidget* toolsPage();
    QWidget* shortcutsPage();
    void fillShortcuts();
    void filterShortcuts();
    void rebuildPages();                     // after a reset: the controls show the values again
    void showMessage(const QString& text, bool problem = false);
    void changed();

    Settings& m_s;
    const Settings m_snapshot;
    bool m_sample;
    std::function<void()> m_changed;
    QTabWidget* m_tabs = nullptr;
    Tools* m_tools = nullptr;
    Net* m_net = nullptr;
    Shortcuts* m_shortcuts = nullptr;
    QString m_key, m_keyAtStart;
    QCheckBox* m_autoUpdate = nullptr;
    QTreeWidget* m_keyList = nullptr;
    QLineEdit* m_keySearch = nullptr;
    QLabel* m_message = nullptr;
};
