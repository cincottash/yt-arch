// A page's cards: made with a title and a Hide/Show link, folded by a click on the title row, dragged to another
// place in their column (CardMover), with the folds and the order kept in the settings under the page's key.
#pragma once

#include "Settings.h"

#include <QHash>
#include <QObject>
#include <QStringList>

class QFrame;
class QToolButton;
class QVBoxLayout;
class QWidget;
class CardMover;

class Cards : public QObject {
    Q_OBJECT
public:
    Cards(Settings& s, const QString& pageKey, QObject* parent);
    QFrame* make(const QString& title, QVBoxLayout** body);
    void setOpen(const QString& title, bool open, bool save = true);
    bool isOpen(const QString& title) const;

    // After the cards are in their columns (each column: cards, then one stretch). tall: the cards that take the
    // spare height while open (the first four parts of it, each other one part). orders: where each column's order
    // is kept.
    void setup(QVBoxLayout* left, QWidget* leftWidget, QWidget* leftArea, const QStringList& leftTitles, QStringList* leftOrder,
               QVBoxLayout* right, QWidget* rightWidget, const QStringList& rightTitles, QStringList* rightOrder,
               const QStringList& tall);
    void setLocked(bool locked);
    void resetView();

signals:
    void changed();                 // something to save
    void toggled(const QString& title, bool open);

private:
    struct Card {
        QFrame* frame = nullptr;
        QWidget* body = nullptr;
        QToolButton* toggle = nullptr;
        QWidget* head = nullptr;
    };
    QString key(const QString& title) const { return m_page + QLatin1Char('/') + title; }
    void updateStretch();

    Settings& m_s;
    QString m_page;
    QHash<QString, Card> m_cards;
    CardMover* m_mover = nullptr;
    QVBoxLayout* m_left = nullptr;
    QVBoxLayout* m_right = nullptr;
    QStringList* m_leftOrder = nullptr;
    QStringList* m_rightOrder = nullptr;
    QStringList m_tall;
};
