// The list of a channel's videos. Selects like File Explorer (click, Ctrl, Shift, and a selection box dragged from
// anywhere in the list, the empty space below the rows included), highlights the row under the pointer and reports
// it for the thumbnail preview.
#pragma once

#include <QItemSelectionModel>
#include <QTableView>
#include <QTimer>

class QRubberBand;

class VideoTable : public QTableView {
    Q_OBJECT
public:
    explicit VideoTable(QWidget* parent = nullptr);
    bool selecting() const { return m_band != nullptr && m_active; }
    int hoverRow() const { return m_hover; }   // the row under the pointer (-1: none)

signals:
    void hoveredRow(int row);    // the pointer is over this row (any column); -1: over none
    void toggleRequested();      // Space: choose or leave out the selected videos

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void leaveEvent(QEvent* e) override;
    bool viewportEvent(QEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    QPoint contentPos(QPoint viewportPos) const;
    void updateBand();
    void setHover(const QModelIndex& index);

    QRubberBand* m_band = nullptr;
    bool m_pressed = false, m_active = false;
    QPoint m_origin;                     // content coordinates
    QPoint m_last;                       // viewport coordinates of the pointer
    QItemSelection m_before;             // kept when Ctrl or Shift is held: the box adds to it
    QTimer m_scroll;                     // scrolls while the box is dragged past the top or bottom edge
    int m_hover = -1;
};
