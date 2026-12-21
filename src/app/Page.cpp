#include "Page.h"

#include <QNetworkReply>
#include <QProcess>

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
