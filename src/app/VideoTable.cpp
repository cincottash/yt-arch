#include "VideoTable.h"

#include <QKeyEvent>

void VideoTable::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Space && e->modifiers() == Qt::NoModifier) {
        emit toggleRequested();
        e->accept();
        return;
    }
    ListTable::keyPressEvent(e);
}
