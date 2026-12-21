#include "CardMover.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QVBoxLayout>

CardMover::CardMover(QObject* parent) : QObject(parent)
{
    // Where the card lands: the card itself, faint, as Biblioglot's cards do (the user, 2026-12-20, with a picture of
    // Biblioglot's Practice cards: "it turns slightly translucent. And it slides very nicely").
    m_spot = new QFrame;
    m_spot->setObjectName(QStringLiteral("dropSpot"));
    m_spot->hide();
    m_spotPicture = new QLabel(m_spot);
    m_spotPicture->setAttribute(Qt::WA_TransparentForMouseEvents);
    // A mouse can report its position a thousand times a second: only the newest counts, handled about 60 times
    // a second (at once when 16 ms have passed, otherwise by this timer).
    m_moveTimer.setSingleShot(true);
    m_moveTimer.setInterval(16);
    connect(&m_moveTimer, &QTimer::timeout, this, &CardMover::handlePending);
    m_lastHandled.start();
    // A column with a scroll bar scrolls while the card is held near its top or bottom edge (as in Mandelscape).
    m_scrollTimer.setInterval(30);
    connect(&m_scrollTimer, &QTimer::timeout, this, &CardMover::autoScroll);
}

void CardMover::addColumn(const QString& name, QVBoxLayout* layout, QWidget* widget, QWidget* area)
{
    m_columns.append({name, layout, widget, area});
}

void CardMover::addCard(const QString& column, QFrame* card, const QString& title, QWidget* titleRow)
{
    m_cards.insert(card, {column, title, titleRow, false});
    m_built << card;
    card->installEventFilter(this);
    showDraggable(card);
}

// ---------------------------------------------------------------------------------------------------------------
// Locks

bool CardMover::movable(QFrame* card) const { return !m_locked && m_cards.contains(card) && !m_cards.value(card).fixed; }

void CardMover::showDraggable(QFrame* card)
{
    const Card& c = m_cards[card];
    // Only Hide / Show fold a card (the user, 2026-12-20: "you should only be able to collapse it by actually clicking
    // the hide and show buttons"); the title row only drags.
    QString tip;
    if (movable(card))
        tip = QStringLiteral("Drag this card (by its title or any empty part) to another place, in this column or the other one.");
    else if (!m_locked)
        tip = QStringLiteral("Locked in place: its padlock unlocks it.");
    else
        tip = QStringLiteral("Lock Cards is on: every card stays where it is.");
    for (QLabel* l : c.titleRow->findChildren<QLabel*>()) {
        l->setCursor(movable(card) ? Qt::OpenHandCursor : Qt::ArrowCursor);
        l->setToolTip(tip);
    }
}

void CardMover::setLocked(bool locked)
{
    m_locked = locked;
    for (QFrame* f : std::as_const(m_built)) showDraggable(f);
}

void CardMover::setCardLocked(const QString& title, bool locked)
{
    QFrame* f = cardByTitle(title);
    if (!f) return;
    m_cards[f].fixed = locked;
    showDraggable(f);
}

bool CardMover::cardLocked(const QString& title) const
{
    QFrame* f = cardByTitle(title);
    return f && m_cards.value(f).fixed;
}

bool CardMover::canMove(const QString& title) const
{
    QFrame* f = cardByTitle(title);
    return f && movable(f);
}

// ---------------------------------------------------------------------------------------------------------------
// Columns and orders

int CardMover::columnIndex(const QString& name) const
{
    for (int i = 0; i < m_columns.size(); ++i)
        if (m_columns.at(i).name == name) return i;
    return -1;
}

int CardMover::columnOf(const QWidget* w) const
{
    for (int i = 0; i < m_columns.size(); ++i)
        if (m_columns.at(i).layout->indexOf(const_cast<QWidget*>(w)) >= 0) return i;
    return -1;
}

QList<QFrame*> CardMover::columnCards(int column) const
{
    QList<QFrame*> out;
    if (column < 0 || column >= m_columns.size()) return out;
    const QVBoxLayout* layout = m_columns.at(column).layout;
    for (int i = 0; i < layout->count(); ++i)
        if (auto* f = qobject_cast<QFrame*>(layout->itemAt(i)->widget()))
            if (m_cards.contains(f)) out << f;
    return out;
}

QFrame* CardMover::cardByTitle(const QString& title) const
{
    for (QFrame* f : m_built)
        if (m_cards.value(f).title == title) return f;
    return nullptr;
}

QStringList CardMover::order(const QString& column) const
{
    QStringList t;
    for (QFrame* f : columnCards(columnIndex(column))) t << m_cards.value(f).title;
    return t;
}

QString CardMover::columnOf(const QString& title) const
{
    const int c = columnOf(cardByTitle(title));
    return c >= 0 ? m_columns.at(c).name : QString();
}

QString CardMover::spotColumn() const
{
    return m_dragging && m_spotColumn >= 0 ? m_columns.at(m_spotColumn).name : QString();
}

// The cards of a column in this order, from the top (the stretch and anything after the cards stay below them). A
// card from another column is taken out of that one.
void CardMover::place(int column, const QList<QWidget*>& seq)
{
    const Column& col = m_columns.at(column);
    for (int i = 0; i < seq.size(); ++i) {
        QWidget* w = seq.at(i);
        if (col.layout->indexOf(w) == i) continue;
        int stretch = 0;
        if (const int from = columnOf(w); from >= 0) {
            QVBoxLayout* l = m_columns.at(from).layout;
            stretch = l->stretch(l->indexOf(w));
            l->removeWidget(w);
        }
        if (w->parentWidget() != col.widget) {
            const bool wasHidden = w->isHidden();
            w->setParent(col.widget);   // a widget given a new parent is hidden: shown again unless it was before
            if (!wasHidden) w->show();
        }
        col.layout->insertWidget(i, w, stretch);
    }
}

// A column's cards with its locked ones at their places: free cards fill the other places, in order. A locked card
// whose place is past the end (its column has fewer cards now) comes last.
QList<QWidget*> CardMover::compose(const QList<QPair<int, QWidget*>>& fixed, const QList<QWidget*>& free)
{
    QList<QWidget*> out;
    const int n = int(fixed.size() + free.size());
    int fi = 0, li = 0;
    for (int i = 0; i < n; ++i) {
        if (li < fixed.size() && (fixed.at(li).first <= i || fi >= free.size())) out << fixed.at(li++).second;
        else out << free.at(fi++);
    }
    return out;
}

void CardMover::applyOrders(const QHash<QString, QStringList>& orders)
{
    if (m_dragging) return;
    settle();
    // Where each card goes: its usual column if that column's list names it, else the first list that does.
    QHash<QFrame*, int> where;
    for (QFrame* f : std::as_const(m_built)) {
        const Card& c = m_cards[f];
        int target = -1;
        const int home = columnIndex(c.home);
        if (home >= 0 && orders.value(c.home).contains(c.title)) target = home;
        for (int i = 0; i < m_columns.size() && target < 0; ++i)
            if (orders.value(m_columns.at(i).name).contains(c.title)) target = i;
        where.insert(f, target);
    }
    for (int col = 0; col < m_columns.size(); ++col) {
        QList<QWidget*> seq;
        for (const QString& t : orders.value(m_columns.at(col).name)) {
            QFrame* f = cardByTitle(t);
            if (f && where.value(f) == col && !seq.contains(f)) seq << f;
        }
        // Cards no list names: their usual column, at their usual place.
        int i = 0;
        for (QFrame* f : std::as_const(m_built)) {
            if (m_cards[f].home != m_columns.at(col).name) continue;
            if (where.value(f) < 0) seq.insert(qMin(i, int(seq.size())), f);
            ++i;
        }
        place(col, seq);
    }
    for (const Column& c : std::as_const(m_columns)) c.layout->activate();
}

void CardMover::applyOrder(const QString& column, const QStringList& titles)
{
    QHash<QString, QStringList> all;
    for (const Column& c : std::as_const(m_columns)) all.insert(c.name, c.name == column ? titles : order(c.name));
    applyOrders(all);
}

// ---------------------------------------------------------------------------------------------------------------
// The mouse

bool CardMover::eventFilter(QObject* watched, QEvent* e)
{
    const QEvent::Type t = e->type();
    if (watched == m_grabber) {   // during a drag it has the mouse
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
        // the log keep their own presses, so they never get here. (A locked card still folds at a click.)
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
        // A click: no drag began, nothing happens (only Hide / Show fold a card).
        const bool moved = (global - m_pressAt).manhattanLength() >= QApplication::startDragDistance();
        m_pressCard = nullptr;
        m_hasPending = false;
        if (!moved || !movable(pressed)) return;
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
        if (!movable(m_pressCard)) return;
        if ((pos - m_pressAt).manhattanLength() < QApplication::startDragDistance()) return;
        start(m_pressCard, m_pressAt);
        if (!m_dragging) return;
    }
    track(pos);
}

// ---------------------------------------------------------------------------------------------------------------
// The drag

void CardMover::start(QFrame* card, const QPointF& pressGlobal)
{
    const int column = columnOf(card);
    if (column < 0) return;
    settle();
    // Each column's plan: its locked cards keep their places (counted with the dragged card where it is now), the
    // others are free to move.
    m_plans.clear();
    for (int c = 0; c < m_columns.size(); ++c) {
        Plan p;
        const QList<QFrame*> cards = columnCards(c);
        for (int i = 0; i < cards.size(); ++i) {
            QFrame* f = cards.at(i);
            if (f == card) m_originSlot = int(p.free.size());
            else if (m_cards.value(f).fixed) p.fixed.append({i, f});
            else p.free << f;
        }
        m_plans << p;
    }
    const Column& col = m_columns.at(column);
    m_dragging = card;
    m_originColumn = column;
    m_spotColumn = column;
    m_spotSlot = m_originSlot;
    m_grabOffset = card->mapFromGlobal(pressGlobal.toPoint());
    // The copy under the pointer is a little see-through, the card left at its place faint (Biblioglot: 0.85 and
    // 0.3). Both are drawn once, into pictures (an opacity effect would redraw them at every move).
    const QPixmap shot = card->grab();
    auto faded = [&shot](qreal opacity) {
        QPixmap pix(shot.size());
        pix.setDevicePixelRatio(shot.devicePixelRatio());
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        p.setOpacity(opacity);
        p.drawPixmap(0, 0, shot);
        return pix;
    };
    const QPixmap pix = faded(0.85);
    m_spotPicture->setPixmap(faded(0.3));
    m_spotPicture->setGeometry(0, 0, card->width(), card->height());
    QWidget* window = card->window();
    m_ghost = new QLabel(window);
    m_ghost->setPixmap(pix);
    m_ghost->setFixedSize(card->size());
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    // The outline takes the card's place.
    const int at = col.layout->indexOf(card);
    m_originStretch = col.layout->stretch(at);
    m_spot->setParent(col.widget);
    m_spot->setFixedHeight(card->height());
    col.layout->removeWidget(card);
    col.layout->insertWidget(at, m_spot);
    m_spot->show();
    if (!m_grabber || m_grabber->parentWidget() != window) {
        delete m_grabber;
        m_grabber = new QWidget(window);
        m_grabber->setObjectName(QStringLiteral("cardGrabber"));
        m_grabber->setFixedSize(1, 1);
        m_grabber->setMouseTracking(true);   // moves without the button too: they show that a release was missed
        m_grabber->installEventFilter(this);
    }
    m_grabber->move(0, 0);
    m_grabber->show();
    m_grabber->raise();
    m_grabber->grabMouse();   // before the card hides: from now on every move and the release come here
    card->hide();
    col.layout->activate();
    m_ghost->move(window->mapFromGlobal(pressGlobal.toPoint()) - m_grabOffset);
    m_ghost->show();
    m_ghost->raise();
    QApplication::setOverrideCursor(Qt::ClosedHandCursor);
    m_scrollTimer.start();
}

// The place among the column's free cards for a pointer at height y of the column: in front of the first one whose
// middle is below y (where the layout has it, not where it is in the middle of sliding). This doesn't flip back and
// forth: whichever side the place moves to, the pointer stays on the same side of the next card's middle. (Biblioglot
// counts the cards as they stack without the place; that fits its cards of fixed height, not a column whose list
// stretches, which got shorter while the place was in its column and put the card one place too low, 2026-12-20.)
int CardMover::slot(int column, int y) const
{
    const Plan& p = m_plans.at(column);
    const QVBoxLayout* layout = m_columns.at(column).layout;
    for (int i = 0; i < p.free.size(); ++i) {
        QWidget* c = p.free.at(i);
        const bool shown = c->isVisible() || m_slides.contains(c);   // a sliding card is hidden behind its picture
        if (shown && y < layout->itemAt(layout->indexOf(c))->geometry().center().y()) return i;
    }
    return int(p.free.size());
}

void CardMover::track(const QPointF& global)
{
    m_lastGlobal = global;
    const QPoint g = global.toPoint();
    if (m_ghost) m_ghost->move(m_ghost->parentWidget()->mapFromGlobal(g) - m_grabOffset);
    for (int c = 0; c < m_columns.size(); ++c) {
        const Column& col = m_columns.at(c);
        if (!col.area->isVisible() || !col.area->rect().contains(col.area->mapFromGlobal(g))) continue;
        putSpot(c, slot(c, col.widget->mapFromGlobal(g).y()));
        return;
    }
    putSpot(m_originColumn, m_originSlot);   // outside the columns: back where it came from
}

void CardMover::putSpot(int column, int index)
{
    if (column == m_spotColumn && index == m_spotSlot) return;
    QList<int> touched = {m_spotColumn};
    if (column != m_spotColumn) touched << column;
    QHash<QWidget*, QPoint> before;
    for (int c : touched)
        for (QFrame* f : columnCards(c)) before.insert(f, shownAt(f));
    m_columns.at(m_spotColumn).layout->removeWidget(m_spot);
    m_spotColumn = column;
    m_spotSlot = index;
    for (int c : touched) {
        QList<QWidget*> free = m_plans.at(c).free;
        if (c == column) free.insert(index, m_spot);
        place(c, compose(m_plans.at(c).fixed, free));
    }
    m_spot->show();
    for (int c : touched) m_columns.at(c).layout->activate();   // every card gets its new place at once...
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        QWidget* card = it.key();
        if (card->isHidden() && !m_slides.contains(card)) continue;
        const int c = columnOf(card);
        if (c < 0) continue;
        const QVBoxLayout* l = m_columns.at(c).layout;
        const QPoint now = l->itemAt(l->indexOf(card))->geometry().topLeft();
        if (now != it.value()) slide(card, it.value(), now);   // ...and is slid there from where it was
    }
}

QPoint CardMover::shownAt(QWidget* card) const
{
    const auto it = m_slides.constFind(card);
    return (it != m_slides.cend() && it->standIn) ? it->standIn->pos() : card->pos();
}

// A picture of the card slides from `from` to `to`; the card itself waits at `to`, hidden (its room kept), and shows
// again when the picture arrives. Moving the live card would draw everything in it again at every step.
void CardMover::slide(QWidget* card, const QPoint& from, const QPoint& to)
{
    if (m_slideMs <= 0) return;
    auto it = m_slides.find(card);
    if (it != m_slides.end() && it->anim && it->standIn) {   // already sliding: its picture turns to the new place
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
    if (s.anim) {
        s.anim->stop();
        s.anim->deleteLater();
    }
    card->setSizePolicy(s.policy);
    card->show();
    if (s.standIn) {
        s.standIn->hide();
        s.standIn->deleteLater();
    }
}

void CardMover::settle()
{
    const QList<QWidget*> sliding = m_slides.keys();
    for (QWidget* c : sliding) endSlide(c);
}

void CardMover::finish(const QPointF& global)
{
    // The card takes the outline's place, sliding there from where its copy was.
    track(global);
    m_scrollTimer.stop();
    QFrame* card = m_dragging;
    m_dragging = nullptr;
    const int column = m_spotColumn;
    const Column& col = m_columns.at(column);
    const int at = col.layout->indexOf(m_spot);
    const QPoint fromHere = m_ghost ? col.widget->mapFromGlobal(m_ghost->mapToGlobal(QPoint(0, 0))) : card->pos();
    if (m_grabber) {
        m_grabber->releaseMouse();
        m_grabber->hide();
    }
    col.layout->removeWidget(m_spot);
    m_spot->hide();
    if (card->parentWidget() != col.widget) card->setParent(col.widget);
    // Back in its own column it keeps its share of the spare height; elsewhere the owner shares it out again.
    col.layout->insertWidget(at, card, column == m_originColumn ? m_originStretch : 0);
    card->show();
    col.layout->activate();
    slide(card, fromHere, col.layout->itemAt(at)->geometry().topLeft());
    if (m_ghost) {
        m_ghost->hide();
        m_ghost->deleteLater();
    }
    QApplication::restoreOverrideCursor();
    const bool movedIt = column != m_originColumn || m_spotSlot != m_originSlot;
    m_spotColumn = m_spotSlot = -1;
    m_plans.clear();
    if (movedIt) emit moved();
}

void CardMover::autoScroll()
{
    if (!m_dragging) return;
    for (const Column& c : std::as_const(m_columns)) {
        auto* area = qobject_cast<QAbstractScrollArea*>(c.area);
        if (!area || !area->isVisible()) continue;
        const QPoint p = area->mapFromGlobal(m_lastGlobal.toPoint());
        if (p.x() < 0 || p.x() >= area->width()) continue;
        const int edge = 36;
        int step = 0;
        if (p.y() < edge) step = -14;
        else if (p.y() > area->height() - edge) step = 14;
        if (step == 0) continue;
        QScrollBar* bar = area->verticalScrollBar();
        const int was = bar->value();
        bar->setValue(was + step);
        if (bar->value() != was) track(m_lastGlobal);
    }
}
