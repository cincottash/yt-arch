// The menu commands' keyboard shortcuts: each command's default, the ones changed (kept in Settings::shortcuts) and
// the check for keys another command already uses. The Settings window's Keyboard Shortcuts page and a right-click
// on a command in a menu (MainWindow) both change them here, so both check and save the same way.
#pragma once

#include <QKeySequence>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>
#include <vector>

class QAction;
class QMenu;
struct Settings;

struct Command {
    QString id;                  // saved: "app/Quit", "youtube/Remove Channel…" (its scope and its first label)
    QString label;               // "Remove Channel…" (Title Case, no Alt letter)
    QString group;               // where it is in the menus: "File", "Tools ▸ YouTube"
    QString scope;               // empty: works on every page; a page's key: only while that page is shown
    int order = 0;               // its place in the menus
    QPointer<QAction> action;
    QKeySequence defaultKeys;
    QKeySequence keys;           // in effect (also while its page is hidden and the action holds none)
};

class Shortcuts : public QObject {
    Q_OBJECT
public:
    explicit Shortcuts(Settings& s, QObject* parent = nullptr);

    // Every command in the menu and its submenus (a submenu's name is added to the group). Radio items (themes,
    // units) and widgets in menus aren't commands; an action with the property "command" set to false is skipped
    // and one with it set to true is taken even in a radio group (the Go menu's pages).
    void addMenu(QMenu* menu, const QString& group, const QString& scope);
    Command* add(QAction* a, const QString& group, const QString& scope);
    void applySaved();           // Settings::shortcuts onto the commands (at start)
    void reload();               // the same after Settings::shortcuts was put back or reset, and changed()

    const std::vector<std::unique_ptr<Command>>& commands() const { return m_commands; }
    Command* find(const QString& id) const;
    Command* forAction(const QAction* a) const;
    // Changes a command's keys (empty: none) and keeps them. Returns the problem to show ("Ctrl+Q is already used
    // by Quit (File). Change that one first."), or an empty string when done.
    QString set(const QString& id, const QKeySequence& keys);
    void resetAll();             // every command its default keys

    // A page's commands are shown with their keys only while it's shown (the keys are kept meanwhile).
    static void setActive(QAction* a, bool active);

signals:
    void changed();              // keys changed (MainWindow saves the settings)

private:
    void apply(Command* c);

    Settings& m_s;
    std::vector<std::unique_ptr<Command>> m_commands;
    int m_order = 0;
};
