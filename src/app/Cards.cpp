#include "Cards.h"

#include "CardMover.h"
#include "PanelEdge.h"

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QBoxLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// A card's padlock, left of its Hide/Show link (the user, 2026-12-20: lock individual cards, as Mandelscape and Red
// Dawn lock them all). Open and muted while the card can be dragged, shut and in the accent color while it is locked
// on its own, shut and greyed while Lock Cards keeps every card still. Drawn as Biblioglot draws its padlocks
// (Icons.cpp, "lock" and "unlock"), in the theme's colors from the palette, so a theme change repaints it.
class CardLock : public QAbstractButton {
public:
    explicit CardLock(QWidget* parent = nullptr) : QAbstractButton(parent)
    {
        setObjectName(QStringLiteral("cardLock"));
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);   // repainted when the pointer comes and goes
        setFixedSize(20, 20);
    }
    bool all = false;                 // Lock Cards is on

protected:
    void paintEvent(QPaintEvent*) override
    {
        const bool shut = isChecked() || all;
        QColor c = palette().color(QPalette::PlaceholderText);   // the theme's muted text
        if ((isChecked() && !all) || (isEnabled() && underMouse())) c = palette().color(QPalette::Highlight);   // its accent
        const QString shape = shut ? QStringLiteral("<rect x='5' y='11' width='14' height='9.5' rx='2'/><path d='M8 11V8a4 4 0 018 0v3'/>")
                                   : QStringLiteral("<rect x='5' y='11' width='14' height='9.5' rx='2'/><path d='M8 11V8a4 4 0 017.6-1.7'/>");
        const QString svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%1' "
                                           "stroke-width='2' stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
                                .arg(c.name(), shape);
        QSvgRenderer r(svg.toUtf8());
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(0.7);
        const qreal s = 16;
        r.render(&p, QRectF((width() - s) / 2.0, (height() - s) / 2.0, s, s));
    }
};

constexpr int kLeftLeast = 260;   // the left column: at least (or what its cards need, up to the usual width)
constexpr int kLeftMost = 900;    // at most (and the right column keeps kRightLeast)
constexpr int kRightLeast = 400;

int gapOf(QWidget* panel)
{
    QWidget* parent = panel ? panel->parentWidget() : nullptr;
    auto* box = parent ? qobject_cast<QBoxLayout*>(parent->layout()) : nullptr;
    return qMax(6, box ? box->spacing() : 12);
}

}  // namespace

Cards::Cards(Settings& s, const QString& pageKey, QObject* parent) : QObject(parent), m_s(s), m_page(pageKey) {}

QFrame* Cards::make(const QString& title, QVBoxLayout** body, QLabel** titleLabel)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* lay = new QVBoxLayout(frame);
    lay->setContentsMargins(14, 10, 14, 12);
    lay->setSpacing(8);
    // The title row: a click on it folds the card, a drag from it moves the card (CardMover).
    auto* headRow = new QWidget;
    auto* head = new QHBoxLayout(headRow);
    head->setContentsMargins(0, 0, 0, 0);
    auto* t = new QLabel(title);
    t->setObjectName(QStringLiteral("cardTitle"));
    head->addWidget(t, 1);
    auto* lock = new CardLock;
    head->addWidget(lock);
    auto* toggle = new QToolButton;
    toggle->setObjectName(QStringLiteral("link"));
    toggle->setText(QStringLiteral("Hide ▾"));
    toggle->setCursor(Qt::PointingHandCursor);
    head->addWidget(toggle);
    lay->addWidget(headRow);
    auto* b = new QWidget;
    auto* bl = new QVBoxLayout(b);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(8);
    lay->addWidget(b, 1);
    *body = bl;
    if (titleLabel) *titleLabel = t;
    m_cards.insert(title, {frame, b, toggle, headRow, lock});
    connect(toggle, &QToolButton::clicked, this, [this, title] { setOpen(title, !isOpen(title)); });
    connect(lock, &QAbstractButton::clicked, this, [this, title] { setCardLocked(title, !isCardLocked(title)); });
    updateLock(title);
    return frame;
}

bool Cards::isOpen(const QString& title) const { return !m_s.foldedCards.contains(key(title)); }

void Cards::setOpen(const QString& title, bool open, bool save)
{
    if (!m_cards.contains(title)) return;
    const Card& c = m_cards[title];
    c.body->setVisible(open);
    c.toggle->setText(open ? QStringLiteral("Hide ▾") : QStringLiteral("Show ▴"));
    c.frame->setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Maximum);
    m_s.foldedCards.removeAll(key(title));
    if (!open) m_s.foldedCards << key(title);
    updateStretch();
    emit toggled(title, open);
    if (save) emit changed();
}

void Cards::setup(QVBoxLayout* left, QWidget* leftWidget, QWidget* leftArea, const QStringList& leftTitles, QStringList* leftOrder,
                  QVBoxLayout* right, QWidget* rightWidget, const QStringList& rightTitles, QStringList* rightOrder,
                  const QStringList& tall)
{
    m_left = left;
    m_right = right;
    m_leftWidget = leftWidget;
    m_leftArea = leftArea;
    m_rightWidget = rightWidget;
    m_leftOrder = leftOrder;
    m_rightOrder = rightOrder;
    m_tall = tall;
    // The right column scrolls too, as the left one does (and both of Mandelscape's): with cards moved into it, it
    // can need more height than the window has, and would otherwise squeeze them or make the window taller than
    // the screen. While everything fits it looks and stretches as before.
    QWidget* rightArea = rightWidget;
    if (QWidget* holder = rightWidget->parentWidget(); holder && holder->layout() && holder->layout()->indexOf(rightWidget) >= 0) {
        auto* area = new QScrollArea;
        area->setObjectName(QStringLiteral("rightColumn"));
        area->setFrameShape(QFrame::NoFrame);
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setWidgetResizable(true);
        delete holder->layout()->replaceWidget(rightWidget, area);   // its place and its share of the width
        area->setWidget(rightWidget);
        rightArea = area;
    }
    m_mover = new CardMover(this);
    m_mover->addColumn(QStringLiteral("left"), left, leftWidget, leftArea);
    m_mover->addColumn(QStringLiteral("right"), right, rightWidget, rightArea);
    for (const QString& t : leftTitles) m_mover->addCard(QStringLiteral("left"), m_cards[t].frame, t, m_cards[t].head);
    for (const QString& t : rightTitles) m_mover->addCard(QStringLiteral("right"), m_cards[t].frame, t, m_cards[t].head);
    // Each list holds the cards of its column, so a card dragged into the other column is found there next time; a
    // card in neither list (new, or never moved) has its usual column and place.
    m_mover->applyOrders({{QStringLiteral("left"), *leftOrder}, {QStringLiteral("right"), *rightOrder}});
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) m_mover->setCardLocked(it.key(), isCardLocked(it.key()));
    m_mover->setLocked(m_s.lockCards);
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) updateLock(it.key());
    connect(m_mover, &CardMover::moved, this, [this] {
        *m_leftOrder = m_mover->order(QStringLiteral("left"));
        *m_rightOrder = m_mover->order(QStringLiteral("right"));
        updateStretch();
        emit changed();
    });
    connect(m_mover, &CardMover::clicked, this, [this](const QString& title) { setOpen(title, !isOpen(title)); });
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it)
        if (!isOpen(it.key())) setOpen(it.key(), false, false);
    updateStretch();

    // The edge between the two columns: dragged, the left column gets wider or narrower and the page follows at once;
    // the width is kept per page. Double-click (or right-click, Reset Panel Width): the usual width.
    if (leftArea->parentWidget()) {
        m_edge = new PanelEdge(leftArea, gapOf(leftArea), 0, "leftColumnEdge");
        m_edge->moving = [this](int px) { setLeftWidth(px, false); };
        m_edge->done = [this](int px) { setLeftWidth(px, true); };
        m_edge->reset = [this] { setLeftWidth(kLeftWidth, true); };
    }
    leftArea->setFixedWidth(clampLeft(m_s.panelWidth(m_page, kLeftWidth)));
}

void Cards::updateStretch()
{
    for (QVBoxLayout* col : {m_left, m_right}) {
        if (!col) continue;
        bool anyTall = false;
        for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) {
            if (col->indexOf(it->frame) < 0) continue;
            const bool tall = m_tall.contains(it.key()) && isOpen(it.key());
            const int weight = m_tall.indexOf(it.key()) == 0 ? 4 : 1;   // the first tall card gets the most
            col->setStretchFactor(it->frame, tall ? weight : 0);
            anyTall = anyTall || tall;
        }
        col->setStretch(col->count() - 1, anyTall ? 0 : 1);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Locks

bool Cards::isCardLocked(const QString& title) const { return m_s.lockedCards.contains(key(title)); }

void Cards::setLocked(bool locked)
{
    if (m_mover) m_mover->setLocked(locked);
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) updateLock(it.key());
}

void Cards::setCardLocked(const QString& title, bool locked, bool save)
{
    if (!m_cards.contains(title)) return;
    const bool was = isCardLocked(title);
    m_s.lockedCards.removeAll(key(title));
    if (locked) m_s.lockedCards << key(title);
    if (m_mover) m_mover->setCardLocked(title, locked);
    updateLock(title);
    if (save && was != locked) emit changed();
}

void Cards::updateLock(const QString& title)
{
    auto* lock = static_cast<CardLock*>(m_cards.value(title).lock);
    if (!lock) return;
    const bool all = m_mover ? m_mover->locked() : m_s.lockCards;
    const bool own = isCardLocked(title);
    lock->all = all;
    lock->setChecked(own);
    lock->setEnabled(!all);   // Lock Cards wins while it is on; each card's own lock comes back after
    if (all) {
        lock->setToolTip(QStringLiteral("Lock Cards is on: every card stays where it is (View > Lock Cards, or the box at "
                                        "the top of the window)."));
        lock->setAccessibleName(QStringLiteral("Card Locked"));
    } else if (own) {
        lock->setToolTip(QStringLiteral("Locked in place: this card can't be dragged, and the other cards move around it. "
                                        "Click to unlock it."));
        lock->setAccessibleName(QStringLiteral("Unlock Card"));
    } else {
        lock->setToolTip(QStringLiteral("Lock this card in place: it can't be dragged, and the other cards move around it."));
        lock->setAccessibleName(QStringLiteral("Lock Card"));
    }
    lock->update();
}

// ---------------------------------------------------------------------------------------------------------------
// The left column's width

int Cards::leftWidth() const { return m_leftArea ? m_leftArea->width() : kLeftWidth; }

int Cards::clampLeft(int px) const
{
    int least = kLeftLeast;
    if (m_leftWidget) {
        // What the cards in it need (their fields and buttons side by side), with the scroll bar; never more than
        // the usual width, which always fitted.
        auto* area = qobject_cast<QAbstractScrollArea*>(m_leftArea);
        const int bar = area ? area->verticalScrollBar()->sizeHint().width() : 0;
        least = qBound(kLeftLeast, m_leftWidget->minimumSizeHint().width() + bar, kLeftWidth);
    }
    int most = kLeftMost;
    QWidget* parent = m_leftArea ? m_leftArea->parentWidget() : nullptr;
    if (parent && parent->isVisible() && parent->layout()) {
        // The right column keeps room for its cards.
        const QMargins m = parent->layout()->contentsMargins();
        const int right = m_rightWidget ? qMax(kRightLeast, m_rightWidget->minimumSizeHint().width()) : kRightLeast;
        most = qMin(kLeftMost, parent->width() - m.left() - m.right() - gapOf(m_leftArea) - right);
    }
    return qBound(least, px, qMax(least, most));
}

void Cards::setLeftWidth(int px, bool save)
{
    if (!m_leftArea) return;
    const int w = clampLeft(px);
    if (m_leftArea->minimumWidth() != w || m_leftArea->maximumWidth() != w) {
        m_leftArea->setFixedWidth(w);
        if (QWidget* parent = m_leftArea->parentWidget(); parent && parent->layout()) parent->layout()->activate();
    }
    if (!save) return;
    const int keep = w == kLeftWidth ? 0 : w;   // the usual width isn't written down
    const int was = m_s.panelWidth(m_page, 0);
    m_s.setPanelWidth(m_page, keep);
    if (was != keep) emit changed();
}

void Cards::resetView()
{
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) setOpen(it.key(), true, false);
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) setCardLocked(it.key(), false, false);
    if (m_mover) m_mover->applyOrders({});   // every card back to its usual column and place
    if (m_leftOrder) m_leftOrder->clear();
    if (m_rightOrder) m_rightOrder->clear();
    setLeftWidth(kLeftWidth, true);
    updateStretch();
}
