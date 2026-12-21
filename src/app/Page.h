// One page of the window (YouTube, Staging, ...), shown when its entry in the sidebar is chosen. The window around
// it (MainWindow) has the menus, the theme and the sidebar; each page has its cards and its own bottom bar, whose
// buttons act on that page only.
#pragma once

#include <QString>
#include <QWidget>

class QMenu;

class Page : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
    // Programs and network requests the page started are detached and stopped first: QWidget deletes its children
    // before QObject disconnects them, so one that ended during that would call back into a half-deleted page.
    ~Page() override;
    virtual QString key() const = 0;               // saved and used in settings keys: "youtube", "staging"
    virtual QString title() const = 0;             // shown: "YouTube"
    virtual QMenu* toolsMenu() { return nullptr; } // Tools > <title>
    virtual void addViewItems(QMenu*) {}           // the page's own View options
    virtual QString badge() const { return {}; }   // the sidebar's count beside the title
    virtual QString statusText() const { return QStringLiteral("● Ready"); }
    virtual QString statusTone() const { return QStringLiteral("ok"); }   // ok, warn, err, idle
    virtual void applyLook() {}                    // after a theme change
    virtual void setCardsLocked(bool) {}
    virtual void setActivityShown(bool) {}
    virtual bool activityShown() const { return true; }
    virtual void resetView() {}                    // its part of View > Reset View Options
    virtual void unitsChanged();                   // View > Units changed (core::fmt has them): sizes and speeds again
    virtual void focusSearch() {}
    virtual void selectAll() {}
    virtual bool canClose() { return true; }       // false: something would be lost; the page has asked
    virtual void saveState() {}                    // before the app closes
    virtual void log(const QString& text, bool detailed = false) = 0;

signals:
    void badgeChanged();
    void statusChanged();
    void activityToggled(bool shown);              // its Activity card was folded or unfolded
};
