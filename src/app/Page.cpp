#include "Page.h"

#include <QAbstractItemView>
#include <QNetworkReply>
#include <QProcess>

void Page::unitsChanged()
{
    // Lists and tables ask their models again, which format with the units now chosen.
    for (QAbstractItemView* v : findChildren<QAbstractItemView*>()) v->viewport()->update();
}

Page::~Page()
{
    for (QProcess* p : findChildren<QProcess*>()) {
        p->disconnect();
        if (p->state() != QProcess::NotRunning) {
            p->kill();
            p->waitForFinished(2000);
        }
    }
    for (QNetworkReply* r : findChildren<QNetworkReply*>()) {
        r->disconnect();
        r->abort();
    }
}
