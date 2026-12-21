#include "CardMover.h"

#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QVBoxLayout>

CardMover::CardMover(QObject* parent) : QObject(parent)
{
    m_spot = new QFrame;
    m_spot->setObjectName(QStringLiteral("dropSpot"));
    m_spot->hide();
    m_spot->installEventFilter(this);
    m_spot->setMouseTracking(true);   // moves without the button too: they show that a release was missed
    // A mouse can report its position a thousand times a second: only the newest counts, handled about 60 times
    // a second (at once when 16 ms have passed, otherwise by this timer).
    m_moveTimer.setSingleShot(true);
    m_moveTimer.setInterval(16);
    connect(&m_moveTimer, &QTimer::timeout, this, &CardMover::handlePending);
    m_lastHandled.start();
}

void CardMover::addColumn(const QString& name, QVBoxLayout* layout, QWidget* widget, QWidget* area)
{
    m_columns.insert(name, {layout, widget, area});
}

void CardMover::addCard(const QString& column, QFrame* card, const QString& title, QWidget* titleRow)
{
    m_cards.insert(card, {column, title, titleRow});
    m_built << card;
    card->installEventFilter(this);
    showDraggable(card);
}

void CardMover::showDraggable(QFrame* card)
{
    const Card& c = m_cards[card];
    for (QLabel* l : c.titleRow->findChildren<QLabel*>()) {
        if (m_locked) {
            l->setCursor(Qt::PointingHandCursor);
            l->setToolTip(QStringLiteral("Click to fold or unfold this card."));
        } else {
            l->setCursor(Qt::OpenHandCursor);
            l->setToolTip(QStringLiteral("Click to fold or unfold this card. Drag it (by its title or any empty part) "
                                         "to move it up or down."));
        }
    }
}

void CardMover::setLocked(bool locked)
{
    m_locked = locked;
    for (QFrame* f : std::as_const(m_built)) showDraggable(f);
}

QList<QFrame*> CardMover::columnCards(const QString& column) const
{
    QList<QFrame*> out;
    const QVBoxLayout* layout = m_columns.value(column).layout;
    if (!layout) return out;
    for (int i = 0; i < layout->count(); ++i)
        if (auto* f = qobject_cast<QFrame*>(layout->itemAt(i)->widget()))
            if (m_cards.contains(f)) out << f;
    return out;
}

QStringList CardMover::order(const QString& column) const
{
    QStringList t;
    for (QFrame* f : columnCards(column)) t << m_cards.value(f).title;
    return t;
}

void CardMover::applyOrder(const QString& column, const QStringList& titles)
{
    QList<QFrame*> built;
    for (QFrame* f : std::as_const(m_built))
        if (m_cards.value(f).column == column) built << f;
    QList<QFrame*> order;
    for (const QString& t : titles)
        for (QFrame* f : std::as_const(built))
            if (m_cards.value(f).title == t && !order.contains(f)) order << f;
    for (int i = 0; i < built.size(); ++i)
        if (!order.contains(built.at(i))) order.insert(qMin(i, int(order.size())), built.at(i));
    QVBoxLayout* layout = m_columns.value(column).layout;
    for (int i = 0; i < order.size(); ++i) {
        const int at = layout->indexOf(order.at(i));
        const int stretch = layout->stretch(at);
        layout->removeWidget(order.at(i));
        layout->insertWidget(i, order.at(i), stretch);
    }
}

bool CardMover::eventFilter(QObject* watched, QEvent* e)
{
    const QEvent::Type t = e->type();
    if (watched == m_spot) {   // during a drag the outline has the mouse
        if (!m_pressCard || !m_dragging) return false;
        auto* me = static_cast<QMouseEvent*>(e);
        if (t == QEvent::MouseMove) {
            if (!(me->buttons() & Qt::LeftButton)) release(me->globalPosition());   // a release was missed
            else pointerMoved(me->globalPosition());
            return true;
        }
        if (t == QEvent::MouseButtonRelease && me->button() == Qt::LeftButton) {
            release(me->globalPosition());
            return true;
        }
        return t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick;
    }
    auto* card = qobject_cast<QFrame*>(watched);
    if (!card || !m_cards.contains(card)) return false;
    if (t == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(e);
        // Any press that reaches the card: its title, its empty space or plain text. Buttons, fields, lists and
        // the log keep their own presses, so they never get here.
        if (me->button() == Qt::LeftButton && !m_dragging) {
            m_pressCard = card;
            m_pressAt = me->globalPosition();
            return true;
        }
    } else if (t == QEvent::MouseMove && m_pressCard == card) {
        pointerMoved(static_cast<QMouseEvent*>(e)->globalPosition());
        return true;
    } else if (t == QEvent::MouseButtonRelease && m_pressCard == card) {
        release(static_cast<QMouseEvent*>(e)->globalPosition());
        return true;
    }
    return false;
}

void CardMover::pointerMoved(const QPointF& global)
{
    m_pending = global;
    m_hasPending = true;
    if (m_lastHandled.elapsed() >= 16) {
        m_moveTimer.stop();
        handlePending();
    } else if (!m_moveTimer.isActive()) {
        m_moveTimer.start();
    }
}

void CardMover::release(const QPointF& global)
{
    m_moveTimer.stop();
    m_pending = global;
    m_hasPending = true;
    QFrame* pressed = m_pressCard;
    if (!m_dragging && pressed) {
        // A click: no drag began. On the title row it folds or unfolds the card.
        const bool moved = (global - m_pressAt).manhattanLength() >= QApplication::startDragDistance();
        const Card& c = m_cards[pressed];
        const QPoint inRow = c.titleRow->mapFromGlobal(m_pressAt.toPoint());
        m_pressCard = nullptr;
        m_hasPending = false;
        if (!moved && c.titleRow->rect().contains(inRow)) emit clicked(c.title);
        if (!moved) return;
        if (m_locked) return;
        m_pressCard = pressed;   // a quick drag that hasn't started yet: start it now
        m_hasPending = true;
    }
    handlePending();
    m_pressCard = nullptr;
    if (m_dragging) finish(global);
}

void CardMover::handlePending()
{
    if (!m_hasPending || !m_pressCard) return;
    const QPointF pos = m_pending;
    m_hasPending = false;
    m_lastHandled.restart();
    if (!m_dragging) {
        if (m_locked) return;
        if ((pos - m_pressAt).manhattanLength() < QApplication::startDragDistance()) return;
        start(m_pressCard, m_pressAt);
    }
    track(pos);
}

void CardMover::start(QFrame* card, const QPointF& pressGlobal)
{
    const QString column = m_cards[card].column;
    const Column col = m_columns.value(column);
    m_dragging = card;
    m_origin = int(columnCards(column).indexOf(card));
    m_target = m_origin;
    m_grabOffset = card->mapFromGlobal(pressGlobal.toPoint());
    // The copy is drawn see-through once, into a picture (an opacity effect would redraw it at every move).
    const QPixmap shot = card->grab();
    QPixmap pix(shot.size());
    pix.setDevicePixelRatio(shot.devicePixelRatio());
    pix.fill(Qt::transparent);
    {
        QPainter p(&pix);
        p.setOpacity(0.8);
        p.drawPixmap(0, 0, shot);
    }
    m_ghost = new QLabel(card->window());
    m_ghost->setPixmap(pix);
    m_ghost->setFixedSize(card->size());
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    const int at = col.layout->indexOf(card);
    const int stretch = col.layout->stretch(at);
    m_spot->setParent(col.widget);
    m_spot->setFixedHeight(card->height());
    col.layout->removeWidget(card);
    col.layout->insertWidget(at, m_spot, stretch);
    m_spot->show();
    m_spot->grabMouse();   // before the card hides: from now on every move and the release come to the outline
    card->hide();
    col.layout->activate();
    m_ghost->move(m_ghost->parentWidget()->mapFromGlobal(pressGlobal.toPoint()) - m_grabOffset);
    m_ghost->show();
    m_ghost->raise();
    QApplication::setOverrideCursor(Qt::ClosedHandCursor);
}

int CardMover::slot(const QString& column, int y) const
{
    const QVBoxLayout* layout = m_columns.value(column).layout;
    const QList<QFrame*> others = columnCards(column);
    for (int i = 0; i < others.size(); ++i) {
        QFrame* c = others.at(i);
        const bool shown = c->isVisible() || m_slides.contains(c);   // a sliding card is hidden behind its picture
        if (shown && y < layout->itemAt(layout->indexOf(c))->geometry().center().y()) return i;
    }
    return int(others.size());
}

void CardMover::track(const QPointF& global)
{
    const QPoint g = global.toPoint();
    if (m_ghost) m_ghost->move(m_ghost->parentWidget()->mapFromGlobal(g) - m_grabOffset);
    const QString column = m_cards[m_dragging].column;
    const Column col = m_columns.value(column);
    const bool inside = col.area->rect().contains(col.area->mapFromGlobal(g));
    m_target = inside ? slot(column, col.widget->mapFromGlobal(g).y()) : -1;
    putSpot(column, m_target < 0 ? m_origin : m_target);
}

void CardMover::putSpot(const QString& column, int index)
{
    QVBoxLayout* layout = m_columns.value(column).layout;
    const int at = layout->indexOf(m_spot);
    if (at == index) return;   // the cards come first in the column's layout
    QHash<QWidget*, QPoint> before;
    for (QFrame* c : columnCards(column)) before.insert(c, shownAt(c));
    const int stretch = layout->stretch(at);
    layout->removeWidget(m_spot);
    layout->insertWidget(index, m_spot, stretch);
    layout->activate();   // every card gets its new place at once...
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        const QPoint now = layout->itemAt(layout->indexOf(it.key()))->geometry().topLeft();
        if (now != it.value()) slide(it.key(), it.value(), now);   // ...and is slid there from where it was
    }
}

QPoint CardMover::shownAt(QWidget* card) const
{
    const auto it = m_slides.constFind(card);
    return it != m_slides.cend() ? it->standIn->pos() : card->pos();
}

// A picture of the card slides from `from` to `to`; the card itself waits at `to`, hidden (its room kept), and shows
// again when the picture arrives. Moving the live card would draw everything in it again at every step.
void CardMover::slide(QWidget* card, const QPoint& from, const QPoint& to)
{
    if (m_slideMs <= 0) return;
    auto it = m_slides.find(card);
    if (it != m_slides.end()) {   // already sliding: its picture turns to the new place
        it->anim->stop();
        it->anim->setStartValue(it->standIn->pos());
        it->anim->setEndValue(to);
        it->anim->start();
        return;
    }
    Slide s;
    s.standIn = new QLabel(card->parentWidget());
    s.standIn->setPixmap(card->grab());
    s.standIn->setFixedSize(card->size());
    s.standIn->setAttribute(Qt::WA_TransparentForMouseEvents);
    s.standIn->move(from);
    s.standIn->show();
    s.standIn->raise();
    s.policy = card->sizePolicy();
    QSizePolicy keep = s.policy;
    keep.setRetainSizeWhenHidden(true);   // hidden, it keeps its room in the column
    card->setSizePolicy(keep);
    card->hide();
    s.anim = new QPropertyAnimation(s.standIn, "pos", this);
    s.anim->setDuration(m_slideMs);
    s.anim->setEasingCurve(QEasingCurve::OutCubic);
    s.anim->setStartValue(from);
    s.anim->setEndValue(to);
    connect(s.anim, &QPropertyAnimation::finished, this, [this, card] { endSlide(card); });
    m_slides.insert(card, s);
    s.anim->start();
}

void CardMover::endSlide(QWidget* card)
{
    const auto it = m_slides.find(card);
    if (it == m_slides.end()) return;
    const Slide s = *it;
    m_slides.erase(it);
    s.anim->stop();
    s.anim->deleteLater();
    card->setSizePolicy(s.policy);
    card->show();
    s.standIn->hide();
    s.standIn->deleteLater();
}

void CardMover::finish(const QPointF& global)
{
    track(global);
    QFrame* card = m_dragging;
    m_dragging = nullptr;
    m_target = -1;
    const QString column = m_cards[card].column;
    const Column col = m_columns.value(column);
    const int at = col.layout->indexOf(m_spot);
    const int stretch = col.layout->stretch(at);
    const QPoint fromHere = m_ghost ? col.widget->mapFromGlobal(m_ghost->mapToGlobal(QPoint(0, 0))) : card->pos();
    m_spot->releaseMouse();
    col.layout->removeWidget(m_spot);
    m_spot->hide();
    col.layout->insertWidget(at, card, stretch);
    card->show();
    col.layout->activate();
    slide(card, fromHere, col.layout->itemAt(at)->geometry().topLeft());
    if (m_ghost) {
        m_ghost->hide();
        m_ghost->deleteLater();
    }
    QApplication::restoreOverrideCursor();
    if (at != m_origin) emit moved(column);
}
