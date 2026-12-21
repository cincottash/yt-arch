#include "SlidingList.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QSignalBlocker>

SlidingList::SlidingList(QWidget* parent) : QListWidget(parent)
{
    m_autoScroll.setInterval(30);
    connect(&m_autoScroll, &QTimer::timeout, this, [this] {
        const int edge = 14;
        const int y = m_lastPos.y();
        QScrollBar* sb = verticalScrollBar();
        if (y < edge) sb->setValue(sb->value() - 8);
        else if (y > viewport()->height() - edge) sb->setValue(sb->value() + 8);
        else {
            m_autoScroll.stop();
            return;
        }
        dragTo(m_lastPos);
    });
    // The stand-ins sit at viewport positions: a scroll would leave them behind, so the slides end at once.
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { finishAll(); });
}

void SlidingList::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && !m_dragged) {
        m_pressPos = e->position().toPoint();
        QListWidgetItem* it = itemAt(m_pressPos);
        m_pressRow = it ? row(it) : -1;
    }
    QListWidget::mousePressEvent(e);
}

void SlidingList::mouseMoveEvent(QMouseEvent* e)
{
    const QPoint at = e->position().toPoint();
    if (m_dragged) {
        m_lastPos = at;
        dragTo(at);
        if ((at.y() < 14 || at.y() > viewport()->height() - 14) && !m_autoScroll.isActive()) m_autoScroll.start();
        return;
    }
    if ((e->buttons() & Qt::LeftButton) && m_enabled && m_pressRow >= 0 && count() > 1
        && (at - m_pressPos).manhattanLength() >= QApplication::startDragDistance()) {
        beginDrag(at);
        return;
    }
    QListWidget::mouseMoveEvent(e);
}

void SlidingList::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_dragged && e->button() == Qt::LeftButton) {
        finishDrag(true);
        return;
    }
    m_pressRow = -1;
    QListWidget::mouseReleaseEvent(e);
}

void SlidingList::keyPressEvent(QKeyEvent* e)
{
    if (m_dragged && e->key() == Qt::Key_Escape) {   // given up: the old order slides back
        finishDrag(false);
        return;
    }
    QListWidget::keyPressEvent(e);
}

void SlidingList::leaveEvent(QEvent* e) { QListWidget::leaveEvent(e); }

void SlidingList::beginDrag(const QPoint& at)
{
    QListWidgetItem* it = item(m_pressRow);
    if (!it) return;
    const QRect r = visualItemRect(it);
    // The ghost: the item as it looks now (taken before it turns into its landing outline), a little faded,
    // following the pointer.
    const QPixmap shot = viewport()->grab(r);
    m_dragged = it;
    m_origin = m_pressRow;
    m_pressRow = -1;
    QPixmap faded(shot.size());
    faded.setDevicePixelRatio(shot.devicePixelRatio());
    faded.fill(Qt::transparent);
    {
        QPainter p(&faded);
        p.setOpacity(0.8);
        p.drawPixmap(0, 0, shot);
    }
    m_ghost = new QLabel(viewport());
    m_ghost->setPixmap(faded);
    m_ghost->setFixedSize(r.size());
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_ghost->move(r.topLeft());
    m_ghost->show();
    m_ghost->raise();
    m_grabOffset = at - r.topLeft();
    viewport()->setCursor(Qt::ClosedHandCursor);
    viewport()->update();   // its place becomes the landing outline
}

void SlidingList::dragTo(const QPoint& at)
{
    if (!m_dragged || !m_ghost) return;
    const int h = m_ghost->height();
    const int y = qBound(-h / 2, at.y() - m_grabOffset.y(), viewport()->height() - h / 2);
    m_ghost->move(m_ghost->x(), y);
    const int target = rowAt(at.y());
    const int now = row(m_dragged);
    if (target >= 0 && target != now) moveItem(now, target);
}

int SlidingList::rowAt(int y) const
{
    if (QListWidgetItem* it = itemAt(QPoint(viewport()->width() / 2, y))) return row(it);
    if (count() == 0) return -1;
    if (y < visualItemRect(item(0)).top()) return 0;
    return count() - 1;
}

QHash<const QListWidgetItem*, QRect> SlidingList::rects(bool whereShown) const
{
    QHash<const QListWidgetItem*, QRect> out;
    for (int i = 0; i < count(); ++i) {
        const QListWidgetItem* it = item(i);
        QRect r = visualItemRect(it);
        if (whereShown) {
            const auto s = m_slides.constFind(it);
            if (s != m_slides.cend() && s->standIn) r.moveTopLeft(s->standIn->pos() - s->offset);
        }
        out.insert(it, r);
    }
    return out;
}

void SlidingList::moveItem(int from, int to)
{
    const QHash<const QListWidgetItem*, QRect> before = rects(true);
    // One picture of the items where they are, without the pictures already sliding and without the ghost.
    for (const Slide& s : std::as_const(m_slides))
        if (s.standIn) s.standIn->hide();
    if (m_ghost) m_ghost->hide();
    m_picture = viewport()->grab();
    for (const Slide& s : std::as_const(m_slides))
        if (s.standIn) s.standIn->show();
    if (m_ghost) m_ghost->show();
    {
        const QSignalBlocker block(this);   // only a preview: the page hears of the new order at the drop
        QListWidgetItem* it = takeItem(from);
        insertItem(to, it);
        setCurrentItem(m_dragged);
    }
    executeDelayedItemsLayout();
    const QHash<const QListWidgetItem*, QRect> after = rects(false);
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        if (it.key() == m_dragged) continue;
        const QRect old = before.value(it.key());
        if (old.topLeft() != it.value().topLeft()) slide(it.key(), old, it.value());
    }
    if (m_ghost) m_ghost->raise();
    viewport()->update();
}

void SlidingList::slide(const QListWidgetItem* it, const QRect& from, const QRect& to)
{
    if (m_ms <= 0) return;
    auto running = m_slides.find(it);
    if (running != m_slides.end() && running->standIn) {   // already on its way: it turns to the new place
        running->anim->stop();
        running->anim->setStartValue(running->standIn->pos());
        running->anim->setEndValue(to.topLeft() + running->offset);
        running->anim->start();
        return;
    }
    const QRect part = from.intersected(viewport()->rect());
    if (part.isEmpty()) return;
    const qreal dpr = m_picture.devicePixelRatio();
    QPixmap pm = m_picture.copy(QRectF(part.x() * dpr, part.y() * dpr, part.width() * dpr, part.height() * dpr).toRect());
    pm.setDevicePixelRatio(dpr);
    Slide s;
    s.offset = part.topLeft() - from.topLeft();
    s.standIn = new QLabel(viewport());
    s.standIn->setPixmap(pm);
    s.standIn->setFixedSize(part.size());
    s.standIn->setAttribute(Qt::WA_TransparentForMouseEvents);
    s.standIn->move(from.topLeft() + s.offset);
    s.standIn->show();
    s.anim = new QPropertyAnimation(s.standIn, "pos", s.standIn);
    s.anim->setDuration(m_ms);
    s.anim->setEasingCurve(QEasingCurve::OutCubic);
    s.anim->setStartValue(from.topLeft() + s.offset);
    s.anim->setEndValue(to.topLeft() + s.offset);
    connect(s.anim, &QPropertyAnimation::finished, this, [this, it] { endSlide(it); });
    m_hidden.insert(it);
    m_slides.insert(it, s);
    s.anim->start();
}

void SlidingList::endSlide(const QListWidgetItem* it)
{
    const Slide s = m_slides.take(it);
    if (s.standIn) s.standIn->deleteLater();
    m_hidden.remove(it);
    viewport()->update();
}

void SlidingList::finishAll()
{
    const QList<const QListWidgetItem*> all = m_slides.keys();
    for (const QListWidgetItem* it : all) {
        auto s = m_slides.find(it);
        if (s != m_slides.end() && s->anim) s->anim->stop();
        endSlide(it);
    }
}

void SlidingList::finishDrag(bool keep)
{
    m_autoScroll.stop();
    if (!m_dragged) return;
    if (!keep && row(m_dragged) != m_origin) moveItem(row(m_dragged), m_origin);
    delete m_ghost;
    m_ghost = nullptr;
    viewport()->unsetCursor();
    QListWidgetItem* it = m_dragged;
    const int from = m_origin, to = row(it);
    m_dragged = nullptr;
    m_origin = -1;
    {
        const QSignalBlocker block(this);
        setCurrentItem(it);
    }
    viewport()->update();
    if (keep && to != from) emit moved(from, to);
}
