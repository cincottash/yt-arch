#include "PathBar.h"

#include "core/Ssh.h"

#include <QDragEnterEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QStackedLayout>
#include <QToolButton>

namespace {
const char* kFolderProp = "yta_folder";
const QString kInternalMime = QStringLiteral("application/x-yt-arch-remote");
}  // namespace

PathBar::PathBar(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("pathBar"));
    setFocusPolicy(Qt::NoFocus);
    m_stack = new QStackedLayout(this);
    m_stack->setContentsMargins(0, 0, 0, 0);
    m_crumbPage = new QWidget;
    m_row = new QHBoxLayout(m_crumbPage);
    m_row->setContentsMargins(4, 1, 4, 1);
    m_row->setSpacing(0);
    m_more = new QToolButton;
    m_more->setObjectName(QStringLiteral("crumb"));
    m_more->setText(QStringLiteral("…"));
    m_more->setToolTip(QStringLiteral("The folders above these."));
    m_more->setPopupMode(QToolButton::InstantPopup);
    m_more->setMenu(new QMenu(m_more));
    m_more->hide();
    m_row->addWidget(m_more);
    m_row->addStretch(1);
    m_edit = new QLineEdit;
    m_edit->setObjectName(QStringLiteral("pathEdit"));
    m_edit->setPlaceholderText(QStringLiteral("Folder on the Server"));
    m_edit->installEventFilter(this);
    m_stack->addWidget(m_crumbPage);
    m_stack->addWidget(m_edit);
    connect(m_edit, &QLineEdit::returnPressed, this, [this] {
        const QString typed = m_edit->text().trimmed();
        m_stack->setCurrentWidget(m_crumbPage);
        if (!typed.isEmpty()) emit openPath(typed);
    });
    setMinimumHeight(30);
    setToolTip(QStringLiteral("Click a folder to open it; click beside the path (or Ctrl+L) to type one."));
}

bool PathBar::editing() const { return m_stack->currentWidget() == m_edit; }

void PathBar::edit()
{
    m_edit->setText(m_path);
    m_stack->setCurrentWidget(m_edit);
    m_edit->setFocus();
    m_edit->selectAll();
}

void PathBar::setPath(const QString& path)
{
    m_path = path;
    if (editing()) m_stack->setCurrentWidget(m_crumbPage);
    rebuild();
}

void PathBar::rebuild()
{
    // Taken out of the bar first (setParent): until deleteLater ran, tests and the layout would still find them.
    for (QWidget* w : QList<QWidget*>(m_buttons.begin(), m_buttons.end()) + m_seps) {
        m_row->removeWidget(w);
        w->hide();
        w->setParent(nullptr);
        w->deleteLater();
    }
    m_buttons.clear();
    m_seps.clear();
    if (m_path.isEmpty()) {
        fit();
        return;
    }
    QStringList folders;   // "/", "/mnt", "/mnt/Media"
    QString walk = m_path;
    while (!walk.isEmpty()) {
        folders.prepend(walk);
        if (walk == QLatin1String("/")) break;
        const QString up = core::parentRemote(walk);
        if (up == walk) break;
        walk = up;
    }
    int at = 1;   // after "…"
    for (int i = 0; i < folders.size(); ++i) {
        const QString f = folders.at(i);
        if (i > 0) {
            auto* sep = new QLabel(QStringLiteral("›"));
            sep->setObjectName(QStringLiteral("muted"));
            m_row->insertWidget(at++, sep);
            m_seps << sep;
        }
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("crumb"));
        b->setText(f == QLatin1String("/") ? QStringLiteral("/") : f.section(QLatin1Char('/'), -1));
        b->setToolTip(f);
        b->setProperty(kFolderProp, f);
        b->setAcceptDrops(true);
        b->installEventFilter(this);
        if (i == folders.size() - 1) b->setProperty("current", true);
        connect(b, &QToolButton::clicked, this, [this, f] { emit openPath(f); });
        m_row->insertWidget(at++, b);
        m_buttons << b;
    }
    fit();
}

// The parts that fit, from the end (the folder shown); the rest behind "…".
void PathBar::fit()
{
    const int room = width() - 40;
    int used = 0;
    int firstShown = int(m_buttons.size());
    for (int i = int(m_buttons.size()) - 1; i >= 0; --i) {
        const int w = m_buttons.at(i)->sizeHint().width() + (i > 0 ? m_seps.at(i - 1)->sizeHint().width() : 0);
        if (used + w > room && i < m_buttons.size() - 1) break;
        used += w;
        firstShown = i;
    }
    QMenu* menu = m_more->menu();
    menu->clear();
    for (int i = 0; i < m_buttons.size(); ++i) {
        const bool shown = i >= firstShown;
        m_buttons.at(i)->setVisible(shown);
        if (i > 0) m_seps.at(i - 1)->setVisible(shown && i > firstShown);
        if (!shown) {
            const QString f = m_buttons.at(i)->property(kFolderProp).toString();
            menu->addAction(f, this, [this, f] { emit openPath(f); });
        }
    }
    m_more->setVisible(firstShown > 0);
}

void PathBar::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    fit();
}

void PathBar::mousePressEvent(QMouseEvent* e)
{
    // The free space beside the parts: type a path.
    if (e->button() == Qt::LeftButton) edit();
    QFrame::mousePressEvent(e);
}

bool PathBar::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == m_edit) {
        if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
            m_stack->setCurrentWidget(m_crumbPage);
            return true;
        }
        if (e->type() == QEvent::FocusOut && editing()) m_stack->setCurrentWidget(m_crumbPage);
        return false;
    }
    auto* b = qobject_cast<QToolButton*>(watched);
    if (!b || !m_buttons.contains(b)) return false;
    // Files dragged from the list onto a part: into that folder.
    if (e->type() == QEvent::DragEnter) {
        auto* d = static_cast<QDragEnterEvent*>(e);
        if (d->mimeData()->hasFormat(kInternalMime) || d->mimeData()->hasUrls()) {
            d->acceptProposedAction();
            b->setDown(true);
            return true;
        }
    } else if (e->type() == QEvent::DragLeave) {
        b->setDown(false);
    } else if (e->type() == QEvent::Drop) {
        auto* d = static_cast<QDropEvent*>(e);
        b->setDown(false);
        emit dropped(b->property(kFolderProp).toString(), d->mimeData(), d->dropAction());
        d->acceptProposedAction();
        return true;
    }
    return false;
}
