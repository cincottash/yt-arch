#include "ListTable.h"

#include <QApplication>
#include <QCursor>
#include <QHeaderView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRubberBand>
#include <QScrollBar>
#include <QSortFilterProxyModel>

void HoverDelegate::paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& i) const
{
    // Rows are selected whole, so no focus frame around the one cell clicked last (a faint box around a word such
    // as "Deleted" in the Status column, 2026-12-20).
    QStyleOptionViewItem o(option);
    o.state &= ~QStyle::State_HasFocus;
    if (i.row() == m_table->hoverRow() && !m_table->selecting()) {
        QColor c = o.palette.color(QPalette::Highlight);
        const bool selected = o.state & QStyle::State_Selected;
        if (!selected) {
            c.setAlphaF(0.22);
            p->fillRect(o.rect, c);
        }
        paintCell(p, o, i);
        if (selected) p->fillRect(o.rect, QColor(255, 255, 255, 28));   // a selected row: slightly lighter
        return;
    }
    paintCell(p, o, i);
}

ListTable::ListTable(QWidget* parent) : QTableView(parent)
{
    setItemDelegate(new HoverDelegate(this));
    setMouseTracking(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setAlternatingRowColors(true);
    setShowGrid(false);
    setWordWrap(false);
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(30);
    horizontalHeader()->setHighlightSections(false);
    m_scroll.setInterval(30);
    connect(&m_scroll, &QTimer::timeout, this, [this] {
        if (!m_active) return;
        const int h = viewport()->height(), edge = 12;
        int step = 0;
        if (m_last.y() < edge) step = -qMax(4, (edge - m_last.y()) / 2);
        else if (m_last.y() > h - edge) step = qMax(4, (m_last.y() - (h - edge)) / 2);
        if (!step) return;
        QScrollBar* bar = verticalScrollBar();
        const int before = bar->value();
        bar->setValue(before + step);
        if (bar->value() != before) updateBand();
    });
    m_resort.setSingleShot(true);
    connect(&m_resort, &QTimer::timeout, this, [this] {
        if (!m_resortPending) return;
        if (pointerOver()) {   // never re-order the rows under the pointer: try again a little later
            m_resort.start(m_resortDelay);
            return;
        }
        resortNow();
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Columns

void ListTable::setColumns(const ListColumns& columns, QByteArray* state, QStringList* keepWidths)
{
    m_cols = columns;
    m_state = state;
    m_keep = keepWidths;
    m_fit = m_cols.fill >= 0 && !(m_keep && m_keep->contains(m_cols.key));

    // Values that change don't re-order the rows at once (they'd move under the pointer): see scheduleResort().
    m_proxy = qobject_cast<QSortFilterProxyModel*>(model());
    if (m_proxy) {
        m_proxy->setDynamicSortFilter(false);
        if (QAbstractItemModel* src = m_proxy->sourceModel()) {
            connect(src, &QAbstractItemModel::dataChanged, this, &ListTable::scheduleResort);
            connect(src, &QAbstractItemModel::rowsInserted, this, &ListTable::scheduleResort);
            connect(src, &QAbstractItemModel::rowsRemoved, this, &ListTable::scheduleResort);
        }
    }

    QHeaderView* hh = horizontalHeader();
    m_loading = true;
    hh->setMinimumSectionSize(m_cols.minWidth);
    for (int i = 0; i < m_cols.widths.size() && i < hh->count(); ++i)
        hh->resizeSection(i, i == m_cols.fill ? qMax(m_cols.fillMin, m_cols.widths.at(i)) : m_cols.widths.at(i));
    setSortingEnabled(true);
    sortByColumn(m_cols.sortColumn, m_cols.sortOrder);
    if (m_state && !m_state->isEmpty() && hh->restoreState(*m_state)) {
        // A state saved before the lists worked this way had the last column stretching to the list's edge: that
        // width (often most of the list) isn't a choice, so it goes back to the column's own.
        if (hh->stretchLastSection()) {
            hh->setStretchLastSection(false);
            const int last = hh->logicalIndex(hh->count() - 1);
            if (last >= 0 && last < m_cols.widths.size() && last != m_cols.fill) hh->resizeSection(last, m_cols.widths.at(last));
        }
        const int sorted = hh->sortIndicatorSection();
        if (sorted >= 0 && sorted < hh->count()) sortByColumn(sorted, hh->sortIndicatorOrder());
        else sortByColumn(m_cols.sortColumn, m_cols.sortOrder);
    }
    applyHeaderModes();
    m_loading = false;

    connect(hh, &QHeaderView::sectionResized, this, [this](int section, int, int) {
        if (m_loading) return;
        if (m_fitting) {   // the list's own fitting: kept, but no reason to write the settings file
            storeState();
            return;
        }
        if (section == m_cols.fill) setFit(false);   // dragged by hand: that width stays
        else fitColumns();
        storeState();
        emit columnsChanged();
    });
    connect(hh, &QHeaderView::sectionMoved, this, [this] {
        if (m_loading) return;
        storeState();
        emit columnsChanged();
    });
    connect(hh, &QHeaderView::sortIndicatorChanged, this, [this] {
        if (m_loading) return;
        storeState();
        emit columnsChanged();
    });
    // A click on a heading: the list starts at its top in the new order.
    connect(hh, &QHeaderView::sectionClicked, this, [this] { scrollToTop(); });
    hh->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(hh, &QWidget::customContextMenuRequested, this, [this, hh](const QPoint& at) {
        QMenu* m = headerMenu();
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->popup(hh->viewport()->mapToGlobal(at));
    });
    fitColumns();
}

void ListTable::applyHeaderModes()
{
    QHeaderView* hh = horizontalHeader();
    hh->setSectionResizeMode(QHeaderView::Interactive);   // every column can be dragged, none stretches
    hh->setStretchLastSection(false);
    hh->setSectionsMovable(true);
    hh->setFirstSectionMovable(true);
    hh->setSectionsClickable(true);
    hh->setSortIndicatorShown(true);
    hh->setMinimumSectionSize(m_cols.minWidth);
    hh->setHighlightSections(false);
}

void ListTable::resetColumns(bool sortToo)
{
    QHeaderView* hh = horizontalHeader();
    m_loading = true;
    for (int i = 0; i < hh->count(); ++i)
        if (hh->visualIndex(i) != i) hh->moveSection(hh->visualIndex(i), i);
    for (int i = 0; i < m_cols.widths.size() && i < hh->count(); ++i)
        hh->resizeSection(i, i == m_cols.fill ? qMax(m_cols.fillMin, m_cols.widths.at(i)) : m_cols.widths.at(i));
    if (sortToo) sortByColumn(m_cols.sortColumn, m_cols.sortOrder);
    applyHeaderModes();
    m_loading = false;
    setFit(m_cols.fill >= 0);
    fitColumns();
    storeState();
    emit columnsChanged();
}

QMenu* ListTable::headerMenu()
{
    auto* m = new QMenu(this);
    QAction* reset = m->addAction(QStringLiteral("Reset Column Widths"), this, [this] { resetColumns(false); });
    reset->setObjectName(QStringLiteral("resetColumns"));
    return m;
}

void ListTable::setFit(bool on)
{
    on = on && m_cols.fill >= 0;
    m_fit = on;
    if (!m_keep || m_cols.key.isEmpty()) return;
    if (on) m_keep->removeAll(m_cols.key);
    else if (!m_keep->contains(m_cols.key)) m_keep->append(m_cols.key);
}

void ListTable::setRightReserve(std::function<int(int)> reserve)
{
    m_reserve = std::move(reserve);
    fitColumns();
    viewport()->update();
}

int ListTable::rightReserve() const { return m_reserve ? qMax(0, m_reserve(viewport()->width())) : 0; }

void ListTable::fitColumns()
{
    if (!m_fit || m_cols.fill < 0 || m_loading || !model()) return;
    QHeaderView* hh = horizontalHeader();
    if (m_cols.fill >= hh->count()) return;
    int others = 0;
    for (int i = 0; i < hh->count(); ++i)
        if (i != m_cols.fill && !hh->isSectionHidden(i)) others += hh->sectionSize(i);
    const int want = qMax(m_cols.fillMin, viewport()->width() - others - rightReserve());
    if (hh->sectionSize(m_cols.fill) == want) return;
    m_fitting = true;
    hh->resizeSection(m_cols.fill, want);
    m_fitting = false;
}

void ListTable::storeState()
{
    if (m_state) *m_state = horizontalHeader()->saveState();
}

// ---------------------------------------------------------------------------------------------------------------
// Sorting again after the values change

void ListTable::scheduleResort()
{
    if (!m_proxy) return;
    m_resortPending = true;
    if (!m_resort.isActive()) m_resort.start(m_resortDelay);
}

bool ListTable::pointerOver() const
{
    return isVisible() && (underMouse() || viewport()->underMouse() || m_pointerInside || m_pressed);
}

void ListTable::resortNow()
{
    m_resort.stop();
    m_resortPending = false;
    if (!m_proxy) return;
    m_proxy->invalidate();   // filters and sorts again; the selection stays with its rows
}

// ---------------------------------------------------------------------------------------------------------------
// Selection box and hover

QPoint ListTable::contentPos(QPoint p) const { return p + QPoint(horizontalOffset(), verticalOffset()); }

int ListTable::columnsRight() const { return horizontalHeader()->length() - horizontalOffset(); }

// A point right of the last column, on a row: the same row's last column, so a click there acts on the row (rows
// reach across the whole list, as in File Explorer).
QPoint ListTable::intoColumns(QPoint p) const
{
    const int right = columnsRight();
    if (p.x() < right || right <= 0 || rowAt(p.y()) < 0) return p;
    return QPoint(right - 2, p.y());
}

void ListTable::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) {
        QTableView::mousePressEvent(e);
        return;
    }
    m_pressed = true;
    m_active = false;
    m_origin = contentPos(e->position().toPoint());
    m_last = e->position().toPoint();
    m_before = (e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) ? selectionModel()->selection() : QItemSelection();
    const QPoint at = intoColumns(e->position().toPoint());
    if (at == e->position().toPoint()) {
        QTableView::mousePressEvent(e);
        return;
    }
    QMouseEvent moved(e->type(), at, e->globalPosition(), e->button(), e->buttons(), e->modifiers(), e->pointingDevice());
    QTableView::mousePressEvent(&moved);
    e->setAccepted(moved.isAccepted());
}

void ListTable::mouseMoveEvent(QMouseEvent* e)
{
    const QPoint p = e->position().toPoint();
    m_pointerInside = true;
    if (!m_pressed || !(e->buttons() & Qt::LeftButton)) {
        setHover(m_active ? -1 : rowAt(p.y()));
        QTableView::mouseMoveEvent(e);
        return;
    }
    m_last = p;
    if (!m_active) {
        if ((contentPos(p) - m_origin).manhattanLength() < QApplication::startDragDistance()) return;
        m_active = true;
        if (!m_band) m_band = new QRubberBand(QRubberBand::Rectangle, viewport());
        m_band->show();
        setHover(-1);
        m_scroll.start();
    }
    updateBand();
}

void ListTable::updateBand()
{
    const QRect box = QRect(m_origin, contentPos(m_last)).normalized();
    m_band->setGeometry(box.translated(-horizontalOffset(), -verticalOffset()).intersected(viewport()->rect().adjusted(0, 0, 1, 1)));
    QItemSelection sel = m_before;
    QHeaderView* rows = verticalHeader();
    const int cols = model() ? model()->columnCount() : 0;
    int runStart = -1, lastTouched = -1;
    auto close = [&](int end) {
        if (runStart >= 0) sel.select(model()->index(runStart, 0), model()->index(end, cols - 1));
        runStart = -1;
    };
    for (int r = 0; model() && r < model()->rowCount(); ++r) {
        if (isRowHidden(r)) {
            close(lastTouched);
            continue;
        }
        const int y = rows->sectionPosition(r), h = rows->sectionSize(r);
        const bool touched = y + h > box.top() && y <= box.bottom();
        if (touched) {
            if (runStart < 0) runStart = r;
            lastTouched = r;
        } else if (runStart >= 0) {
            close(lastTouched);
        }
    }
    close(lastTouched);
    selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void ListTable::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) m_pressed = false;
    if (m_active && e->button() == Qt::LeftButton) {
        m_active = false;
        m_scroll.stop();
        if (m_band) m_band->hide();
        setState(QAbstractItemView::NoState);
        setHover(rowAt(e->position().toPoint().y()));
        e->accept();
        return;
    }
    const QPoint at = intoColumns(e->position().toPoint());
    if (at == e->position().toPoint()) {
        QTableView::mouseReleaseEvent(e);
        return;
    }
    QMouseEvent moved(e->type(), at, e->globalPosition(), e->button(), e->buttons(), e->modifiers(), e->pointingDevice());
    QTableView::mouseReleaseEvent(&moved);
    e->setAccepted(moved.isAccepted());
}

void ListTable::mouseDoubleClickEvent(QMouseEvent* e)
{
    const QPoint at = intoColumns(e->position().toPoint());
    if (at == e->position().toPoint()) {
        QTableView::mouseDoubleClickEvent(e);
        return;
    }
    QMouseEvent moved(e->type(), at, e->globalPosition(), e->button(), e->buttons(), e->modifiers(), e->pointingDevice());
    QTableView::mouseDoubleClickEvent(&moved);
    e->setAccepted(moved.isAccepted());
}

void ListTable::leaveEvent(QEvent* e)
{
    m_pointerInside = false;
    setHover(-1);
    QTableView::leaveEvent(e);
}

bool ListTable::viewportEvent(QEvent* e)
{
    if (e->type() == QEvent::Leave) {
        m_pointerInside = false;
        setHover(-1);
        if (m_resortPending && !m_pressed) m_resort.start(qMin(m_resortDelay, 150));   // sort soon after the pointer leaves
    } else if (e->type() == QEvent::Enter) {
        m_pointerInside = true;
    } else if (e->type() == QEvent::Resize) {
        const bool result = QTableView::viewportEvent(e);
        fitColumns();
        return result;
    }
    return QTableView::viewportEvent(e);
}

void ListTable::scrollContentsBy(int dx, int dy)
{
    QTableView::scrollContentsBy(dx, dy);
    if (m_hover >= 0 && !m_active) {
        const QPoint p = viewport()->mapFromGlobal(QCursor::pos());
        setHover(viewport()->rect().contains(p) ? rowAt(p.y()) : -1);
    }
}

void ListTable::setHover(int row)
{
    if (row == m_hover) return;
    m_hover = row;
    viewport()->update();
    emit hoveredRow(row);
}

// Rows reach across the whole list: right of the last column each row goes on with its own background, selection
// and hover tint, so a list narrower than its window (or with room kept for a preview) still reads as rows.
void ListTable::paintEvent(QPaintEvent* e)
{
    QTableView::paintEvent(e);
    const int right = qMax(0, columnsRight());
    QWidget* vp = viewport();
    if (!model() || right >= vp->width() || model()->rowCount() == 0) return;
    int first = rowAt(0), last = rowAt(vp->height() - 1);
    if (first < 0) return;
    if (last < 0) last = model()->rowCount() - 1;
    QPainter p(vp);
    const QPalette& pal = palette();
    QColor hover = pal.color(QPalette::Highlight);
    hover.setAlphaF(0.22);
    for (int r = first; r <= last; ++r) {
        if (isRowHidden(r)) continue;
        const QRect band(right, rowViewportPosition(r), vp->width() - right, rowHeight(r));
        if (!band.intersects(e->rect())) continue;
        const bool selected = selectionModel() && selectionModel()->isRowSelected(r, rootIndex());
        if (selected) p.fillRect(band, pal.color(QPalette::Highlight));
        else if (alternatingRowColors() && (verticalHeader()->visualIndex(r) & 1)) p.fillRect(band, pal.color(QPalette::AlternateBase));
        if (r == m_hover && !selecting()) p.fillRect(band, selected ? QColor(255, 255, 255, 28) : hover);
    }
}
