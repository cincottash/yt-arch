// One place decides how every file and folder dialog opens. Below 100 % Window Opacity that is Qt's own dialog
// (themed, and it follows the opacity); at 100 % the system's dialog is kept. Windows draws its own dialog, so it
// can't be see-through.
#pragma once

#include <QFileDialog>

namespace filedialogs {
inline int& opacityPercent() { static int pct = 100; return pct; }   // set by MainWindow::applyOpacity()
inline QFileDialog::Options options(QFileDialog::Options base = {})
{
    if (opacityPercent() < 100) base |= QFileDialog::DontUseNativeDialog;
    return base;
}
}  // namespace filedialogs
