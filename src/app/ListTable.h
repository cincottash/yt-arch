// The app's lists (videos, staging files, torrents, server files, files to send, devices, proxy hosts), all alike:
// - Select like File Explorer: click, Ctrl, Shift, and a selection box dragged from anywhere in the list, the empty
//   space below and beside the rows included. A row reaches across the whole list, also past its last column.
// - The row under the pointer gets a faint tint of the accent colour, in any column.
// - Every column's width can be dragged and its heading moved; a click on a heading sorts by it (the first click
//   the way that column is most useful: newest, largest and longest first, names A to Z), again for the other way
//   round. Widths, order and sort are kept in the settings as soon as they change.
// - One wide column (the name or title) takes the list's spare width until its own edge is dragged; Reset Column
//   Widths (a right-click on the headings) and View > Reset View Options bring that back.
// - Rows never move under the pointer: after the values change, the list is sorted again only once the pointer
//   is off it.
#pragma once

#include <QItemSelectionModel>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTimer>
#include <functional>

class QMenu;
class QRubberBand;
class QSortFilterProxyModel;

struct ListColumns {
    QString key;                         // the list's name in Settings::tablesKeepWidths ("youtube", "torrents"...)
    QList<int> widths;                   // each column's width at the start and after a reset (logical order)
    int fill = -1;                       // the column that takes the spare width; -1: none
    int fillMin = 200;                   // it never gets narrower than this by itself (the list scrolls sideways)
    int minWidth = 50;                   // the narrowest any column can be dragged
    int sortColumn = 0;                  // the sort at the start and after View > Reset View Options
    Qt::SortOrder sortOrder = Qt::AscendingOrder;
};

class ListTable : public QTableView {
    Q_OBJECT
    Q_PROPERTY(int rightReserve READ rightReserve)
public:
    explicit ListTable(QWidget* parent = nullptr);

    // Set after setModel(). state: the header's saved state (widths, order, sort), kept up to date from now on;
    // keepWidths: the lists whose wide column keeps a dragged width (this one is in it after its edge is dragged).
    void setColumns(const ListColumns& columns, QByteArray* state, QStringList* keepWidths);
    void resetColumns(bool sortToo = true);   // widths and order as at the start, fitting on; with the sort too
    QMenu* headerMenu();                      // the headings' right-click menu (built anew; the caller shows it)
    bool fitsWidth() const { return m_fit; }  // the wide column takes the spare width
    void fitColumns();
    // Room kept free on the right of the columns (for a preview drawn there), worked out from the list's width.
    void setRightReserve(std::function<int(int viewportWidth)> reserve);
    int rightReserve() const;

    bool selecting() const { return m_band != nullptr && m_active; }
    int hoverRow() const { return m_hover; }  // the row under the pointer (-1: none)
    bool pointerOver() const;                 // the pointer is over the list (a re-sort waits)
    bool resortPending() const { return m_resortPending; }
    void setResortDelay(int ms) { m_resortDelay = ms; }
    void resortNow();                         // sort and filter again with the latest values

signals:
    void hoveredRow(int row);                 // the pointer is over this row (any column); -1: over none
    void columnsChanged();                    // a width, the order or the sort changed (save the settings)

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    bool viewportEvent(QEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;
    void paintEvent(QPaintEvent* e) override;

private:
    QPoint contentPos(QPoint viewportPos) const;
    int columnsRight() const;                 // the viewport x where the last column ends
    QPoint intoColumns(QPoint viewportPos) const;
    void updateBand();
    void setHover(int row);
    void storeState();
    void setFit(bool on);
    void applyHeaderModes();
    void scheduleResort();

    // Selection box and hover
    QRubberBand* m_band = nullptr;
    bool m_pressed = false, m_active = false;
    QPoint m_origin;                     // content coordinates
    QPoint m_last;                       // viewport coordinates of the pointer
    QItemSelection m_before;             // kept when Ctrl or Shift is held: the box adds to it
    QTimer m_scroll;                     // scrolls while the box is dragged past the top or bottom edge
    int m_hover = -1;
    bool m_pointerInside = false;

    // Columns
    ListColumns m_cols;
    QByteArray* m_state = nullptr;
    QStringList* m_keep = nullptr;
    bool m_fit = false;
    bool m_fitting = false;              // the list sizes its wide column itself
    bool m_loading = false;              // widths, order or sort being put back
    std::function<int(int)> m_reserve;

    // Sorting again once the pointer is off the list
    QSortFilterProxyModel* m_proxy = nullptr;
    QTimer m_resort;
    int m_resortDelay = 500;
    bool m_resortPending = false;
};

// Paints the hover tint under a cell of the hovered row: the theme's accent, faint, so it reads as "here" and never
// as "selected". A delegate of its own for a column derives from it and draws the cell in paintCell().
class HoverDelegate : public QStyledItemDelegate {
public:
    explicit HoverDelegate(ListTable* table) : QStyledItemDelegate(table), m_table(table) {}
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const final;

protected:
    virtual void paintCell(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const
    {
        QStyledItemDelegate::paint(p, o, i);
    }
    ListTable* m_table;
};
