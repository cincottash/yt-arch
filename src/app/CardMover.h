// Cards that can be dragged to another place in their own column, as in Red Dawn: a see-through copy follows the
// pointer, an outlined empty spot shows where the card will land, and the other cards slide aside to make room.
// Letting go outside the column puts everything back. A click on a card's title row (without moving) folds it.
//
// Traps it handles (Red Dawn, lessons-learned 14.1): once the dragged card is hidden it no longer gets the mouse on
// a real desktop, so the drop outline takes the mouse (grabMouse) before the card hides, and lets it go at the drop.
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
    // "inside the column" (its scroll area, if it has one).
    void addColumn(const QString& name, QVBoxLayout* layout, QWidget* widget, QWidget* area);
    // A card of that column; a click on its title row (without moving) folds or unfolds it.
    void addCard(const QString& column, QFrame* card, const QString& title, QWidget* titleRow);

    void setLocked(bool locked);
    bool locked() const { return m_locked; }
    QStringList order(const QString& column) const;            // card titles, top to bottom
    void applyOrder(const QString& column, const QStringList& titles);   // titles it doesn't know keep their place
    void setSlideMs(int ms) { m_slideMs = ms; }                // tests: 0, no sliding
    bool dragging() const { return m_dragging != nullptr; }

signals:
    void moved(const QString& column);
    void clicked(const QString& title);                        // a click on the title row: fold or unfold

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    struct Card {
        QString column;
        QString title;
        QWidget* titleRow = nullptr;
    };
    struct Column {
        QVBoxLayout* layout = nullptr;
        QWidget* widget = nullptr;
        QWidget* area = nullptr;
    };
    struct Slide {
        QPropertyAnimation* anim = nullptr;
        QLabel* standIn = nullptr;
        QSizePolicy policy;
    };

    QList<QFrame*> columnCards(const QString& column) const;
    void showDraggable(QFrame* card);
    void pointerMoved(const QPointF& global);
    void release(const QPointF& global);
    void handlePending();
    void start(QFrame* card, const QPointF& pressGlobal);
    int slot(const QString& column, int y) const;
    void track(const QPointF& global);
    void putSpot(const QString& column, int index);
    QPoint shownAt(QWidget* card) const;
    void slide(QWidget* card, const QPoint& from, const QPoint& to);
    void endSlide(QWidget* card);
    void finish(const QPointF& global);

    QHash<QString, Column> m_columns;
    QHash<QFrame*, Card> m_cards;
    QList<QFrame*> m_built;                    // the order the cards were added in
    QFrame* m_pressCard = nullptr;
    QPointF m_pressAt;
    QFrame* m_dragging = nullptr;
    bool m_locked = false;
    int m_origin = 0;
    int m_target = -1;                         // -1: outside the column (lands back at its origin)
    QPoint m_grabOffset;
    QPointer<QLabel> m_ghost;
    QFrame* m_spot = nullptr;
    QHash<QWidget*, Slide> m_slides;
    QPointF m_pending;
    bool m_hasPending = false;
    QElapsedTimer m_lastHandled;
    QTimer m_moveTimer;
    int m_slideMs = 150;
};
