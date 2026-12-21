// The window: a sidebar of pages grouped as Sources (YouTube, Torrents), Library (Staging, Transfer, Server) and
// System (Console, Network); the page shown; the menus (File, Edit, View, Go, Tools, Settings, Help), the themes,
// Window Opacity, the units and the header with the page's status. A right-click on a command in a menu changes its
// keyboard shortcut there (Shortcuts).
#pragma once

#include "Settings.h"

#include <QHash>
#include <QKeySequence>
#include <QMainWindow>
#include <QMenu>
#include <QPointer>
#include <QTimer>

class QAction;
class QActionGroup;
class QCheckBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QSlider;
class QStackedWidget;
class QToolButton;
class Page;
class PanelEdge;
class Shortcuts;
class StagingPage;
class YouTubePage;
struct Command;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // more: the other pages (Server, Transfer, Console...), placed in the sidebar by their key.
    MainWindow(Settings& s, YouTubePage* youtube, StagingPage* staging, const QList<Page*>& more = {}, QWidget* parent = nullptr);
    ~MainWindow() override;

    YouTubePage* youtube() const { return m_youtube; }
    StagingPage* staging() const { return m_staging; }
    void showPage(const QString& key);
    QString currentPage() const;
    static constexpr int kSidebarWidth = 200;   // the sidebar's usual width (double-click on its edge: back to it)
    void setSidebarWidth(int px, bool save);   // kept (save) or only shown while its edge is dragged
    PanelEdge* sidebarEdge() const { return m_sidebarEdge; }
    Shortcuts* shortcuts() const { return m_shortcuts; }

    // A command's shortcut, changed as the Settings window's Keyboard Shortcuts page does it: an error to show
    // (keys another command uses), or empty when done.
    QString changeShortcut(const QString& id, const QKeySequence& keys);
    // Tests: not interactive, a right-click on a command makes its shortcut menu without opening it
    // (shortcutMenuMade()), and Change Shortcut… takes the keys from setShortcutForTests() instead of a window.
    void setInteractive(bool on) { m_interactive = on; }
    void setShortcutForTests(const QKeySequence& keys) { m_testShortcut = keys; }
    QMenu* shortcutMenuMade() const { return m_shortcutMenuMade; }
    QString lastShortcutError() const { return m_lastShortcutError; }

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void buildMenus();
    void buildUnitsMenu(QMenu* view);
    void unitsChanged();
    QWidget* buildHeader();
    QWidget* buildSidebar();
    void addPage(Page* page, QListWidgetItem* item);
    void pageChanged();
    void updateHeader();
    void updateBadges();
    void log(const QString& text);

    QAction* addThemeAction(QMenu* menu, const QString& text, const QString& key);
    void applyTheme();
    void previewTheme(const QString& key);
    void endThemePreview();
    void applyOpacity();
    bool followsOpacity(const QWidget* w) const;
    void resetView();
    void about();
    void saveSettingsSoon();

    QMenu* shortcutMenu(Command* c, QWidget* parent);   // the small menu of a right-clicked command
    void askShortcut(Command* c);

    Settings& m_s;
    YouTubePage* m_youtube;
    StagingPage* m_staging;
    QList<Page*> m_pages;
    QHash<Page*, QListWidgetItem*> m_items;
    QHash<Page*, QAction*> m_toolsMenus;     // Tools > <page>: enabled only while the page is shown
    Shortcuts* m_shortcuts = nullptr;

    QListWidget* m_sidebar = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_pageTitle = nullptr;
    QLabel* m_pill = nullptr;
    QLabel* m_samplePill = nullptr;
    QToolButton* m_notKept = nullptr;

    QMenu* m_viewMenu = nullptr;
    QActionGroup* m_themeGroup = nullptr;
    QActionGroup* m_dataUnitGroup = nullptr;
    QActionGroup* m_speedUnitGroup = nullptr;
    QActionGroup* m_averageGroup = nullptr;
    QAction* m_showLogAct = nullptr;
    QAction* m_detailedAct = nullptr;
    QAction* m_topAct = nullptr;
    QAction* m_lockAct = nullptr;
    QCheckBox* m_lockBox = nullptr;          // Lock Cards in plain sight, in the header (the same as m_lockAct)
    PanelEdge* m_sidebarEdge = nullptr;
    QSlider* m_opacitySlider = nullptr;
    QLabel* m_opacityValue = nullptr;
    QHash<QString, QAction*> m_goActions;

    QTimer m_saveTimer;
    QTimer m_themePreviewTimer;
    QString m_themePreviewing;
    QHash<int, bool> m_effectsDefault;

    QPointer<QMenu> m_shortcutMenuMade;      // by the last right-click on a command
    bool m_interactive = true;
    QKeySequence m_testShortcut;
    QString m_lastShortcutError;
};
