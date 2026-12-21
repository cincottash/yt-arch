// A list whose items are dragged into a new order the way Red Dawn's cards are: the dragged item follows the
// pointer as a faded picture, the others slide out of its way while the drag goes on (pictures of them, 150 ms,
// OutCubic), and an empty dashed outline shows where it lands. The new order counts only at the drop; Esc puts the
// old one back (playbook patterns-cpp.md, "A drag-reorder whose items slide").
#pragma once

#include <QHash>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QTimer>

class QLabel;
class QPropertyAnimation;

class SlidingList : public QListWidget {
    Q_OBJECT
public:
    explicit SlidingList(QWidget* parent = nullptr);

    // For the delegate: an item whose picture is sliding isn't painted; the dragged one is its landing outline.
    QListWidgetItem* itemOf(const QModelIndex& i) const { return itemFromIndex(i); }
    bool isSliding(const QListWidgetItem* it) const { return m_hidden.contains(it); }
    bool isDragged(const QListWidgetItem* it) const { return m_dragged == it; }
    bool dragging() const { return m_dragged != nullptr; }
    void setReorderEnabled(bool on) { m_enabled = on; }

    // Tests
    void setSlideMsForTests(int ms) { m_ms = ms; }
    int slidesRunning() const { return int(m_slides.size()); }

signals:
    void moved(int from, int to);              // at the drop, when the place changed

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void leaveEvent(QEvent* e) override;

private:
    struct Slide {
        QPointer<QLabel> standIn;
        QPropertyAnimation* anim = nullptr;
        QPoint offset;                         // an item cut off by the view's edge: where its visible part starts
    };
    void beginDrag(const QPoint& at);
    void dragTo(const QPoint& at);
    void finishDrag(bool keep);
    void moveItem(int from, int to);           // with the others sliding
    QHash<const QListWidgetItem*, QRect> rects(bool whereShown) const;   // whereShown: a sliding item at its picture
    void slide(const QListWidgetItem* it, const QRect& from, const QRect& to);
    void endSlide(const QListWidgetItem* it);
    void finishAll();
    int rowAt(int y) const;

    bool m_enabled = true;
    int m_ms = 150;
    QPoint m_pressPos;
    int m_pressRow = -1;
    QListWidgetItem* m_dragged = nullptr;
    int m_origin = -1;
    QPoint m_grabOffset;
    QLabel* m_ghost = nullptr;
    QPixmap m_picture;                         // the viewport, taken before a move (without stand-ins and ghost)
    QSet<const QListWidgetItem*> m_hidden;
    QHash<const QListWidgetItem*, Slide> m_slides;
    QTimer m_autoScroll;
    QPoint m_lastPos;
};
