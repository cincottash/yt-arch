// Greyed-out commands say why: a command that can't run now is greyed out while its menu is open, and hovering it
// shows the reason (every menu shows its items' tooltips: MainWindow turns that on). When the menu closes the
// command works again, so its shortcut does: each command checks again when it runs.
#pragma once

#include <QAction>
#include <QMenu>

namespace menus {

// on: enabled, with its usual tooltip (if any); off: greyed out, the tooltip saying why ("Stop the download first.").
inline void setAvailable(QAction* a, bool on, const QString& whyNot, const QString& usualTip = QString())
{
    a->setEnabled(on);
    a->setToolTip(on ? usualTip : whyNot);
    a->setProperty("greyed", !on);
    a->setProperty("usualTip", usualTip);
}

// The commands greyed out by setAvailable work again once the menu has closed.
inline void releaseOnHide(QMenu* m)
{
    QObject::connect(m, &QMenu::aboutToHide, m, [m] {
        for (QAction* a : m->actions()) {
            if (!a->property("greyed").toBool()) continue;
            a->setEnabled(true);
            a->setToolTip(a->property("usualTip").toString());
            a->setProperty("greyed", false);
        }
    });
}

}  // namespace menus
