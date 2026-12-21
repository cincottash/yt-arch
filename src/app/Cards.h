// A page's cards: made with a title, a padlock and a Hide/Show link, folded by a click on the title row, dragged to
// another place in their column or into the other one (CardMover), with the folds, the order, each card's column and
// its lock kept in the settings under the page's key. The left column's width follows a drag on its edge (PanelEdge).
#pragma once

#include "Settings.h"

#include <QHash>
#include <QObject>
#include <QStringList>

class QAbstractButton;
class QFrame;
class QLabel;
class QToolButton;
class QVBoxLayout;
class QWidget;
class CardMover;
class PanelEdge;

class Cards : public QObject {
    Q_OBJECT
public:
    static constexpr int kLeftWidth = 360;   // the left column's usual width (double-click on its edge: back to it)

    Cards(Settings& s, const QString& pageKey, QObject* parent);
    // titleLabel: the title's label, for a page that changes the text (the title stays the card's name).
    QFrame* make(const QString& title, QVBoxLayout** body, QLabel** titleLabel = nullptr);
    void setOpen(const QString& title, bool open, bool save = true);
    bool isOpen(const QString& title) const;

    // After the cards are in their columns (each column: cards, then one stretch). tall: the cards that take the
    // spare height while open (the first four parts of it, each other one part), in whichever column they are.
    // orders: where each column's order is kept. leftArea: the left column's scroll area, whose width is dragged.
    void setup(QVBoxLayout* left, QWidget* leftWidget, QWidget* leftArea, const QStringList& leftTitles, QStringList* leftOrder,
               QVBoxLayout* right, QWidget* rightWidget, const QStringList& rightTitles, QStringList* rightOrder,
               const QStringList& tall);
    void setLocked(bool locked);                                   // Lock Cards: every card
    void setCardLocked(const QString& title, bool locked, bool save = true);   // its padlock: this card alone
    bool isCardLocked(const QString& title) const;                 // its own lock (not Lock Cards)
    void resetView();                                              // folds, locks, columns, the left column's width

    CardMover* mover() const { return m_mover; }
    PanelEdge* leftEdge() const { return m_edge; }
    QAbstractButton* lockButton(const QString& title) const { return m_cards.value(title).lock; }
    int leftWidth() const;
    void setLeftWidth(int px, bool save);                          // kept (save) or only shown while dragging

signals:
    void changed();                 // something to save
    void toggled(const QString& title, bool open);

private:
    struct Card {
        QFrame* frame = nullptr;
        QWidget* body = nullptr;
        QToolButton* toggle = nullptr;
        QWidget* head = nullptr;
        QAbstractButton* lock = nullptr;
    };
    QString key(const QString& title) const { return m_page + QLatin1Char('/') + title; }
    void updateStretch();
    void updateLock(const QString& title);
    int clampLeft(int px) const;

    Settings& m_s;
    QString m_page;
    QHash<QString, Card> m_cards;
    CardMover* m_mover = nullptr;
    PanelEdge* m_edge = nullptr;
    QVBoxLayout* m_left = nullptr;
    QVBoxLayout* m_right = nullptr;
    QWidget* m_leftWidget = nullptr;
    QWidget* m_leftArea = nullptr;
    QWidget* m_rightWidget = nullptr;
    QStringList* m_leftOrder = nullptr;
    QStringList* m_rightOrder = nullptr;
    QStringList m_tall;
};
