#include "Cards.h"

#include "CardMover.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

Cards::Cards(Settings& s, const QString& pageKey, QObject* parent) : QObject(parent), m_s(s), m_page(pageKey) {}

QFrame* Cards::make(const QString& title, QVBoxLayout** body)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* lay = new QVBoxLayout(frame);
    lay->setContentsMargins(14, 10, 14, 12);
    lay->setSpacing(8);
    auto* headRow = new QWidget;
    auto* head = new QHBoxLayout(headRow);
    head->setContentsMargins(0, 0, 0, 0);
    auto* t = new QLabel(title);
    t->setObjectName(QStringLiteral("cardTitle"));
    head->addWidget(t, 1);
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
    m_cards.insert(title, {frame, b, toggle, headRow});
    connect(toggle, &QToolButton::clicked, this, [this, title] { setOpen(title, !isOpen(title)); });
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
    m_leftOrder = leftOrder;
    m_rightOrder = rightOrder;
    m_tall = tall;
    m_mover = new CardMover(this);
    m_mover->addColumn(QStringLiteral("left"), left, leftWidget, leftArea);
    m_mover->addColumn(QStringLiteral("right"), right, rightWidget, rightWidget);
    for (const QString& t : leftTitles) m_mover->addCard(QStringLiteral("left"), m_cards[t].frame, t, m_cards[t].head);
    for (const QString& t : rightTitles) m_mover->addCard(QStringLiteral("right"), m_cards[t].frame, t, m_cards[t].head);
    m_mover->applyOrder(QStringLiteral("left"), *leftOrder);
    m_mover->applyOrder(QStringLiteral("right"), *rightOrder);
    m_mover->setLocked(m_s.lockCards);
    connect(m_mover, &CardMover::moved, this, [this](const QString& column) {
        if (column == QLatin1String("left")) *m_leftOrder = m_mover->order(column);
        else *m_rightOrder = m_mover->order(column);
        updateStretch();
        emit changed();
    });
    connect(m_mover, &CardMover::clicked, this, [this](const QString& title) { setOpen(title, !isOpen(title)); });
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it)
        if (!isOpen(it.key())) setOpen(it.key(), false, false);
    updateStretch();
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

void Cards::setLocked(bool locked)
{
    if (m_mover) m_mover->setLocked(locked);
}

void Cards::resetView()
{
    for (auto it = m_cards.cbegin(); it != m_cards.cend(); ++it) setOpen(it.key(), true, false);
    m_mover->applyOrder(QStringLiteral("left"), {});
    m_mover->applyOrder(QStringLiteral("right"), {});
    updateStretch();
}
