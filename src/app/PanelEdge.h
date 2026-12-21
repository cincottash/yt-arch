// A panel's edge, dragged to make the panel wider or narrower, as Biblioglot's PanelEdge (its ResizeGrips.h; the owner
// there, 2026-12-10: "I want to be able to resize ... UI elements like that"; here "do what we did in other projects",
// 2026-12-20): the left column of cards on every page, and the sidebar. A strip with the resize pointer, drawn as
// nothing, on the panel's right edge (in the gap beside it, or across its border line), above the neighbours.
//
// While it is dragged, `moving` gets the width asked for (at most about 60 times a second, the newest one); on
// release, `done`. A double-click asks for the usual width (`reset`); a right-click shows Reset Panel Width.
#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <functional>

class QMenu;

class PanelEdge : public QWidget {
public:
    // width: how wide the strip is; inset: how far it reaches into the panel (0: all of it beside the panel).
    PanelEdge(QWidget* panel, int width, int inset, const char* testId);
    void place();
    QWidget* panel() const { return m_panel; }
    QMenu* menu();   // the right-click menu (the tests read it without opening it)

    std::function<void(int)> moving, done;
    std::function<void()> reset;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;

private:
    int widthAt(qreal x) const { return m_startWidth + int(x - m_startX); }
    void sendPending();

    QWidget* m_panel;
    int m_width;
    int m_inset;
    qreal m_startX = 0;
    int m_startWidth = 0;
    bool m_dragging = false;
    int m_pending = -1;
    QElapsedTimer m_sinceSent;
    QTimer m_moveTimer;
};
