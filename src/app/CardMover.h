// Cards that can be dragged to another place, in their own column or into the other one, as in Red Dawn and
// Mandelscape: a see-through copy follows the pointer, an outlined empty spot shows where the card will land, and the
// other cards slide aside to make room. Letting go outside the columns puts everything back. A click on a card's title
// row (without moving) folds it.
//
// Locks: Lock Cards (setLocked) keeps every card still, as in Red Dawn and Mandelscape. A card locked on its own
// (setCardLocked; the user, 2026-12-20: "I want to be able to lock individual cards on the page. You can fix them in
// place while keeping some unlocked") can't be picked up, and keeps its place in its column (the same number of cards
// above it) while the others are moved around it.
//
// Traps it handles (Red Dawn, lessons-learned 14.1): once the dragged card is hidden it no longer gets the mouse on a
// real desktop, so a small widget on the window takes the mouse (grabMouse) before the card hides, and lets it go at
// the drop. (Not the outline: it changes column, and a widget given a new parent loses the grab.)
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QSizePolicy>
#include <QStringList>
#include <QTimer>

class QFrame;
class QLabel;
class QPropertyAnimation;
class QVBoxLayout;
class QWidget;

class CardMover : public QObject {
    Q_OBJECT
public:
    explicit CardMover(QObject* parent = nullptr);

    // A column: its layout (cards first, then a stretch), the widget that holds it, and the area that counts as
    // "inside the column" (its scroll area, if it has one: it scrolls while a card is held near its top or bottom).
    void addColumn(const QString& name, QVBoxLayout* layout, QWidget* widget, QWidget* area);
    // A card of that column (its usual one); a click on its title row (without moving) folds or unfolds it.
    void addCard(const QString& column, QFrame* card, const QString& title, QWidget* titleRow);

    void setLocked(bool locked);                                // Lock Cards: no card can be picked up
    bool locked() const { return m_locked; }
    void setCardLocked(const QString& title, bool locked);     // this card alone
    bool cardLocked(const QString& title) const;
    bool canMove(const QString& title) const;                  // neither lock is on

    QStringList order(const QString& column) const;            // card titles, top to bottom
    QString columnOf(const QString& title) const;              // the column a card is in now
    // Every column's order at once (missing columns: empty lists). A card goes to the column whose list names it;
    // a card no list names goes to its usual column, at its usual place. Titles it doesn't know are skipped.
    void applyOrders(const QHash<QString, QStringList>& orders);
    // One column's order; the other columns keep theirs (applyOrders with their present orders).
    void applyOrder(const QString& column, const QStringList& titles);
    void setSlideMs(int ms) { m_slideMs = ms; }                // tests: 0, no sliding
    bool dragging() const { return m_dragging != nullptr; }
    QString spotColumn() const;                                // tests: the column the outline is in ("" without a drag)

signals:
    void moved();                                              // a card was let go in another place (any column)

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    struct Card {
        QString home;              // its usual column
        QString title;
        QWidget* titleRow = nullptr;
        bool fixed = false;        // locked on its own
    };
    struct Column {
        QString name;
        QVBoxLayout* layout = nullptr;
        QWidget* widget = nullptr;
        QWidget* area = nullptr;
    };
    struct Plan {                  // a column during a drag: its locked cards stay at their places
        QList<QPair<int, QWidget*>> fixed;   // place in the column, card
        QList<QWidget*> free;                // the others, in order (not the dragged card)
    };
    struct Slide {
        QPointer<QPropertyAnimation> anim;
        QPointer<QLabel> standIn;
        QSizePolicy policy;
    };

    int columnIndex(const QString& name) const;
    int columnOf(const QWidget* w) const;
    QList<QFrame*> columnCards(int column) const;
    QFrame* cardByTitle(const QString& title) const;
    bool movable(QFrame* card) const;
    void showDraggable(QFrame* card);
    void place(int column, const QList<QWidget*>& seq);       // the column's layout gets these, from the top
    static QList<QWidget*> compose(const QList<QPair<int, QWidget*>>& fixed, const QList<QWidget*>& free);
    void pointerMoved(const QPointF& global);
    void release(const QPointF& global);
    void handlePending();
    void start(QFrame* card, const QPointF& pressGlobal);
    int slot(int column, int y) const;
    void track(const QPointF& global);
    void putSpot(int column, int slot);
    QPoint shownAt(QWidget* card) const;
    void slide(QWidget* card, const QPoint& from, const QPoint& to);
    void endSlide(QWidget* card);
    void settle();
    void finish(const QPointF& global);
    void autoScroll();

    QList<Column> m_columns;
    QHash<QFrame*, Card> m_cards;
    QList<QFrame*> m_built;                    // the order the cards were added in
    QFrame* m_pressCard = nullptr;
    QPointF m_pressAt;
    QFrame* m_dragging = nullptr;
    bool m_locked = false;
    QList<Plan> m_plans;                       // one per column, made when the drag starts
    int m_originColumn = -1;
    int m_originSlot = 0;
    int m_originStretch = 0;
    int m_spotColumn = -1;
    int m_spotSlot = -1;
    QPoint m_grabOffset;
    QPointF m_lastGlobal;
    QPointer<QLabel> m_ghost;
    QFrame* m_spot = nullptr;
    QLabel* m_spotPicture = nullptr;           // the dragged card, faint, at the place it lands
    QPointer<QWidget> m_grabber;               // holds the mouse for the whole drag
    QHash<QWidget*, Slide> m_slides;
    QPointF m_pending;
    bool m_hasPending = false;
    QElapsedTimer m_lastHandled;
    QTimer m_moveTimer;
    QTimer m_scrollTimer;
    int m_slideMs = 180;                       // as Biblioglot's cards
};
