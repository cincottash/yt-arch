#include "ServerPage.h"

#include "AppData.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "MenuHelp.h"
#include "Net.h"
#include "PathBar.h"
#include "RemotePreview.h"
#include "ServerDialog.h"
#include "SshConnection.h"
#include "core/Format.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QGuiApplication>
#include <QPointer>
#include <QFileInfo>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStyle>
#include <QTableView>
#include <QTime>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

using core::RemoteEntry;

namespace {
const QString kServers = QStringLiteral("SERVERS");
const QString kStatus = QStringLiteral("SERVER STATUS");
const QString kFiles = QStringLiteral("FILES");
const QString kActivity = QStringLiteral("ACTIVITY");
}  // namespace

// The style's folder and file icons, asked for once: asking on every paint of every row (Windows' shell icons)
// made one paint of a 30-row folder take 73 ms, and the list lagged under the pointer (2026-12-21).
QIcon serverIcon(QStyle::StandardPixmap which)
{
    static QHash<int, QIcon> icons;
    auto it = icons.find(int(which));
    if (it == icons.end()) it = icons.insert(int(which), QApplication::style()->standardIcon(which));
    return *it;
}

// ---------------------------------------------------------------------------------------------------------------
// The list's model and sort

void RemoteModel::setEntries(const QList<RemoteEntry>& e, bool parentRow, const QStringList& kinds)
{
    beginResetModel();
    m_entries = e;
    m_kinds = kinds;
    m_parentRow = parentRow;
    endResetModel();
}

void RemoteModel::setKindHeader(const QString& h)
{
    m_kindHeader = h;
    emit headerDataChanged(Qt::Horizontal, Kind, Kind);
}

int RemoteModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_entries.size()) + (m_parentRow ? 1 : 0); }
int RemoteModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant RemoteModel::data(const QModelIndex& index, int role) const
{
    if (isParent(index.row())) {   // ".."
        switch (role) {
        case Qt::DisplayRole:
            if (index.column() == Name) return QStringLiteral("..");
            return QString();   // its Kind blank, as File Explorer's (the tooltip says what it is)
        case Qt::DecorationRole:
            if (index.column() == Name) return serverIcon(QStyle::SP_FileDialogToParent);
            break;
        case Qt::ToolTipRole: return QStringLiteral("The folder above (double-click, Enter or Backspace).");
        case Qt::TextAlignmentRole: return int(Qt::AlignLeft | Qt::AlignVCenter);
        case SortRole: return QString();
        case IsDirRole: return true;
        case IsParentRole: return true;
        case IsHiddenRole: return false;
        }
        return {};
    }
    const RemoteEntry* e = at(index.row());
    if (!e) return {};
    const int i = entryIndex(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Name: return e->name;
        case Size: return e->isDir ? QString() : core::fmt::size(e->size);
        case Modified: return e->modified.isValid() ? QLocale::system().toString(e->modified, QLocale::ShortFormat) : QString();
        case Kind: {
            if (i < m_kinds.size() && !m_kinds.at(i).isEmpty()) return m_kinds.at(i);
            if (e->isDir) return e->isLink ? QStringLiteral("Folder (Link)") : QStringLiteral("Folder");
            const QString ext = QFileInfo(e->name).suffix().toUpper();
            return ext.isEmpty() ? QStringLiteral("File") : QStringLiteral("%1 File").arg(ext);
        }
        }
        break;
    case Qt::DecorationRole:
        if (index.column() == Name) return serverIcon(e->isDir ? QStyle::SP_DirIcon : QStyle::SP_FileIcon);
        break;
    case Qt::ToolTipRole:
        if (index.column() == Name && e->name.contains(QLatin1Char('/'))) return e->name;   // a search result's path
        break;
    case Qt::TextAlignmentRole:
        return int((index.column() == Size ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    case SortRole:
        switch (index.column()) {
        case Name: return e->name.toLower();
        case Size: return e->size;
        case Modified: return e->modified;
        case Kind: return data(index, Qt::DisplayRole).toString().toLower();
        }
        break;
    case IsDirRole: return e->isDir;
    case IsParentRole: return false;
    case IsHiddenRole: return e->name.section(QLatin1Char('/'), -1).startsWith(QLatin1Char('.'));
    }
    return {};
}

QVariant RemoteModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal) return {};
    if (role == Qt::DisplayRole) {
        switch (section) {
        case Name: return QStringLiteral("Name");
        case Size: return QStringLiteral("Size");
        case Modified: return QStringLiteral("Modified");
        case Kind: return m_kindHeader;
        }
    }
    if (role == Qt::TextAlignmentRole) return int((section == Size ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    // The first click on a heading: the largest and newest first, names and kinds A to Z.
    if (role == Qt::InitialSortOrderRole) return int(section == Size || section == Modified ? Qt::DescendingOrder : Qt::AscendingOrder);
    return {};
}

bool RemoteSort::lessThan(const QModelIndex& a, const QModelIndex& b) const
{
    // ".." stays first whichever way the list is sorted (a descending sort turns the answer round).
    const bool pa = a.data(RemoteModel::IsParentRole).toBool(), pb = b.data(RemoteModel::IsParentRole).toBool();
    if (pa != pb) return sortOrder() == Qt::AscendingOrder ? pa : pb;
    const bool da = a.data(RemoteModel::IsDirRole).toBool(), db = b.data(RemoteModel::IsDirRole).toBool();
    if (da != db) return sortOrder() == Qt::AscendingOrder ? da : db;   // folders stay on top either way
    return QSortFilterProxyModel::lessThan(a, b);
}

void RemoteSort::refilter()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    invalidateFilter();
#endif
}

void RemoteSort::setFilterText(const QString& text)
{
    if (text == m_text) return;
    m_text = text;
    refilter();
}

void RemoteSort::setShowHidden(bool on)
{
    if (on == m_hidden) return;
    m_hidden = on;
    refilter();
}

bool RemoteSort::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    const QModelIndex i = sourceModel()->index(row, RemoteModel::Name, parent);
    if (i.data(RemoteModel::IsParentRole).toBool()) return true;
    if (!m_hidden && i.data(RemoteModel::IsHiddenRole).toBool()) return false;
    if (!m_text.isEmpty() && !i.data(Qt::DisplayRole).toString().contains(m_text, Qt::CaseInsensitive)) return false;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// The list itself: keys, drags and drops

RemoteTable::RemoteTable(QWidget* parent) : ListTable(parent)
{
    // Pressing on an item that's already selected keeps the selection until the button is let go, so several items
    // can be dragged at once (the drag itself is this list's own, never Qt's).
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    setDropIndicatorShown(false);
}

void RemoteTable::keyPressEvent(QKeyEvent* e)
{
    const bool alt = e->modifiers() & Qt::AltModifier, shift = e->modifiers() & Qt::ShiftModifier;
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && alt && onProperties) return onProperties();
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && onOpen) return onOpen();
    if (e->key() == Qt::Key_Backspace && onUp) return onUp();
    if (e->key() == Qt::Key_F2 && onRename) return onRename();
    if (e->key() == Qt::Key_Delete && shift && onDeleteForever) return onDeleteForever();
    if (e->key() == Qt::Key_Delete && onDelete) return onDelete();
    ListTable::keyPressEvent(e);
}

int RemoteTable::folderRowAt(const QPoint& pos) const
{
    const QModelIndex i = indexAt(pos);
    if (!i.isValid()) return -1;
    auto* proxy = qobject_cast<QSortFilterProxyModel*>(model());
    const int src = proxy ? proxy->mapToSource(i).row() : i.row();
    return isFolderRow && isFolderRow(src) ? src : -1;
}

void RemoteTable::mousePressEvent(QMouseEvent* e)
{
    ListTable::mousePressEvent(e);
    const QModelIndex i = indexAt(e->position().toPoint());
    m_armed = false;
    if (e->button() == Qt::LeftButton && i.isValid() && makeDrag) {
        auto* proxy = qobject_cast<QSortFilterProxyModel*>(model());
        const QModelIndex src = proxy ? proxy->mapToSource(i) : i;
        const bool parentRow = src.data(RemoteModel::IsParentRole).toBool();
        m_armed = !parentRow;
        m_pressPos = e->position().toPoint();
    }
}

void RemoteTable::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_armed || !(e->buttons() & Qt::LeftButton)) {
        ListTable::mouseMoveEvent(e);
        return;
    }
    if ((e->position().toPoint() - m_pressPos).manhattanLength() < QApplication::startDragDistance()) return;
    m_armed = false;
    // The selection as it is now (a press on a selected item leaves it whole until the button is let go).
    const QItemSelection keep = selectionModel()->selection();
    if (!selectionModel()->isSelected(indexAt(m_pressPos)))
        selectionModel()->select(indexAt(m_pressPos), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QItemSelection dragged = selectionModel()->selection();
    if (QMimeData* data = makeDrag()) {
        auto* drag = new QDrag(this);
        drag->setMimeData(data);
        drag->setPixmap(serverIcon(QStyle::SP_FileIcon).pixmap(32, 32));
        drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);   // what happens is the drop's to do
    }
    // The press is over: the list forgets it (and keeps the selection dragged).
    QMouseEvent release(QEvent::MouseButtonRelease, m_pressPos, mapToGlobal(m_pressPos), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    ListTable::mouseReleaseEvent(&release);
    selectionModel()->select(dragged.isEmpty() ? keep : dragged, QItemSelectionModel::ClearAndSelect);
}

void RemoteTable::mouseReleaseEvent(QMouseEvent* e)
{
    m_armed = false;
    ListTable::mouseReleaseEvent(e);
}

static bool droppable(const QMimeData* d)
{
    return d->hasFormat(RemoteMime::internalFormat()) || (d->hasUrls() && !d->urls().isEmpty() && d->urls().first().isLocalFile());
}

void RemoteTable::dragEnterEvent(QDragEnterEvent* e)
{
    if (!onDrop || !droppable(e->mimeData())) {
        e->ignore();
        return;
    }
    e->acceptProposedAction();
}

void RemoteTable::dragMoveEvent(QDragMoveEvent* e)
{
    if (!onDrop || !droppable(e->mimeData())) {
        e->ignore();
        return;
    }
    const QPoint pos = e->position().toPoint();
    const int folder = folderRowAt(pos);
    const int row = folder >= 0 ? indexAt(pos).row() : -1;
    if (row != m_dropRow) {
        m_dropRow = row;
        viewport()->update();
    }
    // Inside the app: moved (Ctrl: copied); from Windows: copied up.
    const bool internal = e->mimeData()->hasFormat(RemoteMime::internalFormat());
    e->setDropAction(internal && !(e->modifiers() & Qt::ControlModifier) ? Qt::MoveAction : Qt::CopyAction);
    e->accept();
}

void RemoteTable::dragLeaveEvent(QDragLeaveEvent* e)
{
    m_dropRow = -1;
    viewport()->update();
    ListTable::dragLeaveEvent(e);
}

void RemoteTable::dropEvent(QDropEvent* e)
{
    const int folder = folderRowAt(e->position().toPoint());
    m_dropRow = -1;
    viewport()->update();
    if (!onDrop || !droppable(e->mimeData())) {
        e->ignore();
        return;
    }
    const bool internal = e->mimeData()->hasFormat(RemoteMime::internalFormat());
    const Qt::DropAction action = internal && !(e->modifiers() & Qt::ControlModifier) ? Qt::MoveAction : Qt::CopyAction;
    e->setDropAction(action);
    e->accept();
    onDrop(e->mimeData(), action, folder);
}

void RemoteTable::paintEvent(QPaintEvent* e)
{
    ListTable::paintEvent(e);
    if (m_dropRow < 0) return;
    // The folder a drop would go into.
    QPainter p(viewport());
    QColor c = palette().color(QPalette::Highlight);
    p.setPen(QPen(c, 2));
    c.setAlphaF(0.18);
    p.setBrush(c);
    const QRect r(1, rowViewportPosition(m_dropRow) + 1, viewport()->width() - 3, rowHeight(m_dropRow) - 3);
    p.drawRoundedRect(r, 4, 4);
}

void PlacesList::dragEnterEvent(QDragEnterEvent* e)
{
    if (onDrop && droppable(e->mimeData())) e->acceptProposedAction();
    else e->ignore();
}

static QStringList draggedFolders(const QMimeData* d)
{
    QStringList out;
    if (!d->hasFormat(RemoteMime::internalFormat())) return out;
    for (const QString& line : QString::fromUtf8(d->data(RemoteMime::internalFormat())).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        if (line.startsWith(QLatin1String("D\t"))) out << line.mid(2);
    return out;
}

void PlacesList::dragMoveEvent(QDragMoveEvent* e)
{
    QListWidgetItem* it = itemAt(e->position().toPoint());
    const QString place = it ? it->data(Qt::UserRole).toString() : QString();
    if (place.isEmpty() && onPin && !draggedFolders(e->mimeData()).isEmpty()) {   // the free space or a heading: pin them
        clearSelection();
        e->setDropAction(Qt::CopyAction);   // the drag offers Move and Copy only; pinning changes nothing either way
        e->accept();
        return;
    }
    if (!onDrop || !droppable(e->mimeData()) || place.isEmpty() || place == QLatin1String("media:none")) {
        e->ignore();
        return;
    }
    setCurrentItem(it);
    const bool internal = e->mimeData()->hasFormat(RemoteMime::internalFormat());
    e->setDropAction(internal && !(e->modifiers() & Qt::ControlModifier) ? Qt::MoveAction : Qt::CopyAction);
    e->accept();
}

void PlacesList::dropEvent(QDropEvent* e)
{
    QListWidgetItem* it = itemAt(e->position().toPoint());
    const QString place = it ? it->data(Qt::UserRole).toString() : QString();
    if (place.isEmpty() && onPin) {
        const QStringList folders = draggedFolders(e->mimeData());
        if (!folders.isEmpty()) {
            e->setDropAction(Qt::CopyAction);
            e->accept();
            onPin(folders);
            return;
        }
    }
    if (!onDrop || place.isEmpty()) {
        e->ignore();
        return;
    }
    const bool internal = e->mimeData()->hasFormat(RemoteMime::internalFormat());
    const Qt::DropAction action = internal && !(e->modifiers() & Qt::ControlModifier) ? Qt::MoveAction : Qt::CopyAction;
    e->setDropAction(action);
    e->accept();
    onDrop(e->mimeData(), action, place);
}

QStringList RemoteMime::formats() const
{
    QStringList f = QMimeData::formats();
    if (!f.contains(internalFormat())) f << internalFormat();
    if (download && !f.contains(QStringLiteral("text/uri-list"))) f << QStringLiteral("text/uri-list");
    return f;
}

bool RemoteMime::hasFormat(const QString& mime) const
{
    if (mime == QLatin1String("text/uri-list")) return bool(download);
    return QMimeData::hasFormat(mime);
}

QVariant RemoteMime::retrieveData(const QString& mime, QMetaType type) const
{
    // Windows asks for the files only when they're dropped on it (Explorer, the desktop): downloaded then, once.
    if (mime == QLatin1String("text/uri-list") && download) {
        if (!m_fetched) {
            m_fetched = true;
            for (const QString& f : download()) m_urls << QUrl::fromLocalFile(f);
        }
        QVariantList list;
        for (const QUrl& u : std::as_const(m_urls)) list << u;
        return list;
    }
    return QMimeData::retrieveData(mime, type);
}

// ---------------------------------------------------------------------------------------------------------------

ServerPage::ServerPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    qApp->installEventFilter(this);   // the mouse's back and forward buttons (eventFilter)
    m_conn = new SshConnection(this);
    m_cards = new Cards(s, key(), this);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    connect(m_cards, &Cards::changed, this, &ServerPage::saveSettingsSoon);
    connect(m_cards, &Cards::toggled, this, [this](const QString& t, bool open) { if (t == kActivity) emit activityToggled(open); });
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(220);
    connect(&m_previewTimer, &QTimer::timeout, this, &ServerPage::loadPreview);

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* columns = new QWidget;
    auto* h = new QHBoxLayout(columns);
    h->setContentsMargins(12, 12, 12, 12);
    h->setSpacing(12);
    QWidget* left = buildLeft();
    QWidget* right = buildRight();
    h->addWidget(left, 0);
    h->addWidget(right, 1);
    v->addWidget(columns, 1);
    v->addWidget(buildBottom());
    buildMenu();
    m_cards->setup(qobject_cast<QVBoxLayout*>(m_leftScroll->widget()->layout()), m_leftScroll->widget(), m_leftScroll,
                   {kServers, kStatus}, &m_s.serverLeftCards, qobject_cast<QVBoxLayout*>(right->layout()), right,
                   {kFiles, kActivity}, &m_s.serverRightCards, {kFiles, kActivity});
    refreshServerList();
    fillPlaces();
    updateButtons();
}

ServerPage::~ServerPage() = default;

QWidget* ServerPage::buildLeft()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kServers, &b));
    auto* row = new QHBoxLayout;
    m_servers = new QListWidget;
    m_servers->setMinimumHeight(110);
    row->addWidget(m_servers, 1);
    auto* btns = new QVBoxLayout;
    auto* add = new QPushButton(QStringLiteral("Add…"));
    m_editBtn = new QPushButton(QStringLiteral("Edit…"));
    m_removeBtn = new QPushButton(QStringLiteral("Remove"));
    for (QPushButton* p : {add, m_editBtn, m_removeBtn}) btns->addWidget(p);
    btns->addStretch();
    row->addLayout(btns);
    b->addLayout(row);
    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setObjectName(QStringLiteral("primary"));
    b->addWidget(m_connectBtn);
    connect(add, &QPushButton::clicked, this, &ServerPage::addServer);
    connect(m_editBtn, &QPushButton::clicked, this, &ServerPage::editServer);
    connect(m_removeBtn, &QPushButton::clicked, this, &ServerPage::removeServer);
    connect(m_connectBtn, &QPushButton::clicked, this, [this] {
        if (m_conn->isOpen()) disconnect();
        else connectCurrent();
    });
    connect(m_servers, &QListWidget::currentRowChanged, this, [this](int r) {
        if (r >= 0 && r < m_s.servers.size()) {
            const bool changed = m_s.currentServer != m_s.servers.at(r).name;
            m_s.currentServer = m_s.servers.at(r).name;
            saveSettingsSoon();
            if (changed && m_conn->isOpen()) disconnect();
            if (changed) fillPlaces();
        }
        updateButtons();
    });
    connect(m_servers, &QListWidget::itemDoubleClicked, this, [this] { if (!m_conn->isOpen()) connectCurrent(); });
    m_servers->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_servers, &QWidget::customContextMenuRequested, this, &ServerPage::serverMenu);

    lay->addWidget(m_cards->make(kStatus, &b));
    m_status = new QLabel(QStringLiteral("Not connected."));
    m_status->setWordWrap(true);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    b->addWidget(m_status);
    lay->addStretch(1);

    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* ServerPage::buildRight()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kFiles, &b), 4);

    // ← → / › mnt › Media    [Filter          ]
    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    m_backBtn = new QToolButton;
    m_backBtn->setObjectName(QStringLiteral("tool"));
    m_backBtn->setText(QStringLiteral("←"));
    m_backBtn->setToolTip(QStringLiteral("Back (Alt+Left, or the mouse's back button)"));
    m_forwardBtn = new QToolButton;
    m_forwardBtn->setObjectName(QStringLiteral("tool"));
    m_forwardBtn->setText(QStringLiteral("→"));
    m_forwardBtn->setToolTip(QStringLiteral("Forward (Alt+Right, or the mouse's forward button)"));
    m_pathBar = new PathBar;
    m_filter = new QLineEdit;
    m_filter->setPlaceholderText(QStringLiteral("Filter (Enter: Search Below)"));
    m_filter->setToolTip(QStringLiteral("Shows the names in this folder that hold this text (Ctrl+I). Enter searches every folder below "
                                        "this one too (Ctrl+F); Esc clears it."));
    m_filter->setClearButtonEnabled(true);
    m_filter->setFixedWidth(240);
    m_filter->installEventFilter(this);
    bar->addWidget(m_backBtn);
    bar->addWidget(m_forwardBtn);
    bar->addWidget(m_pathBar, 1);
    bar->addWidget(m_filter);
    b->addLayout(bar);
    connect(m_backBtn, &QToolButton::clicked, this, &ServerPage::back);
    connect(m_forwardBtn, &QToolButton::clicked, this, &ServerPage::forward);
    connect(m_pathBar, &PathBar::openPath, this, [this](const QString& p) { openFolder(p); });
    connect(m_pathBar, &PathBar::childrenWanted, this, [this](const QString& folder) {
        if (!m_conn->isOpen() || m_transferring) return;
        const bool hidden = m_s.serverShowHidden;
        m_conn->run<QStringList>([folder, hidden](core::SshSession& s) {
            QList<RemoteEntry> e;
            QString err;
            QStringList dirs;
            if (s.list(folder, &e, &err))
                for (const RemoteEntry& x : e)
                    if (x.isDir && (hidden || !x.name.startsWith(QLatin1Char('.')))) dirs << x.name;
            return dirs;
        }, [this, folder](const QStringList& dirs) { m_pathBar->showChildren(folder, dirs); });
    });
    connect(m_pathBar, &PathBar::dropped, this, [this](const QString& folder, const QMimeData* d, Qt::DropAction a) {
        Q_UNUSED(a);
        dropOnFolder(d, QGuiApplication::keyboardModifiers() & Qt::ControlModifier ? Qt::CopyAction : Qt::MoveAction, folder);
    });
    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString& t) {
        if (m_view == View::Search && t.isEmpty()) openFolder(m_path);   // the search cleared: the folder again
        else m_sort->setFilterText(m_view == View::Search ? QString() : t);
        updateStatusLine();
    });
    connect(m_filter, &QLineEdit::returnPressed, this, [this] { searchBelow(m_filter->text().trimmed()); });

    // Places | the list | the preview
    m_split = new QSplitter(Qt::Horizontal);
    m_split->setChildrenCollapsible(false);
    m_places = new PlacesList;
    m_places->setObjectName(QStringLiteral("places"));
    m_places->setMinimumWidth(130);
    m_places->setContextMenuPolicy(Qt::CustomContextMenu);
    m_places->setAcceptDrops(true);
    m_places->onDrop = [this](const QMimeData* d, Qt::DropAction a, const QString& place) {
        if (place == QLatin1String("trash:")) {   // dropped on the Trash: to the Trash
            if (!d->hasFormat(RemoteMime::internalFormat())) return;
            QStringList paths;
            for (const QString& line : QString::fromUtf8(d->data(RemoteMime::internalFormat())).split(QLatin1Char('\n'), Qt::SkipEmptyParts))
                if (line.size() > 2) paths << line.mid(2);   // "D\t<path>" or "F\t<path>"
            runJob({QStringLiteral("Moving %1 to the Trash").arg(core::fmt::countOf(paths.size(), QStringLiteral("item"), QStringLiteral("items"))),
                    core::remote::trashCommand(paths)},
                   [this, paths](int code, const QString&, const QString&) {
                       if (code == 0) m_undo << UndoStep{UndoStep::Trash, {}, paths, QStringLiteral("Move to the Trash")};
                       openFolder(m_path);
                   });
            return;
        }
        QString folder = place;
        if (place == QLatin1String("home:")) folder = m_home;
        else if (place == QLatin1String("media:")) folder = currentProfile() ? currentProfile()->mediaFolder : QString();
        if (!folder.isEmpty()) dropOnFolder(d, a, folder);
    };
    m_places->onPin = [this](const QStringList& folders) {
        for (const QString& f : folders) pinFolder(f, true);
        log(QStringLiteral("Pinned to Places: %1.").arg(folders.join(QStringLiteral(", "))));
    };
    connect(m_places, &QListWidget::itemClicked, this, &ServerPage::openPlace);
    connect(m_places, &QWidget::customContextMenuRequested, this, &ServerPage::placesMenu);
    m_split->addWidget(m_places);

    auto* listBox = new QWidget;
    auto* lv = new QVBoxLayout(listBox);
    lv->setContentsMargins(0, 0, 0, 0);
    m_model = new RemoteModel(this);
    m_sort = new RemoteSort(this);
    m_sort->setSourceModel(m_model);
    m_sort->setSortRole(RemoteModel::SortRole);
    m_sort->setShowHidden(m_s.serverShowHidden);
    m_table = new RemoteTable;
    m_table->setModel(m_sort);
    m_table->verticalHeader()->setDefaultSectionSize(28);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->setMinimumHeight(170);
    // Name takes the list's spare width (until its own edge is dragged); Size, Modified and Kind keep theirs.
    m_table->setColumns({QStringLiteral("server"), {420, 100, 160, 130}, RemoteModel::Name, 220, 50, RemoteModel::Name,
                         Qt::AscendingOrder},
                        &m_s.serverTableState, &m_s.tablesKeepWidths);
    connect(m_table, &ListTable::columnsChanged, this, &ServerPage::saveSettingsSoon);
    lv->addWidget(m_table, 1);
    m_split->addWidget(listBox);
    m_preview = new RemotePreview;
    m_split->addWidget(m_preview);
    m_split->setStretchFactor(0, 0);
    m_split->setStretchFactor(1, 1);
    m_split->setStretchFactor(2, 0);
    m_split->setSizes({160, 700, 240});
    if (!m_s.serverSplit.isEmpty()) m_split->restoreState(m_s.serverSplit);
    m_preview->setVisible(m_s.serverPreview);
    connect(m_split, &QSplitter::splitterMoved, this, [this] {
        m_s.serverSplit = m_split->saveState();
        saveSettingsSoon();
    });
    b->addWidget(m_split, 1);

    m_emptyText = new QLabel(m_table->viewport());
    m_emptyText->setObjectName(QStringLiteral("emptyText"));
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_emptyText->setGeometry(0, 0, 700, 200);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    b->addWidget(m_summary);

    auto open = [this] {
        // The ".." row is never part of the selection's entries: opening it is going up.
        const QModelIndex cur = m_table->currentIndex();
        if (cur.isValid() && m_model->isParent(m_sort->mapToSource(cur).row()) &&
            m_table->selectionModel()->isRowSelected(cur.row(), {}) && selectedEntries().isEmpty()) {
            up();
            return;
        }
        const QList<RemoteEntry> sel = selectedEntries();
        if (sel.size() == 1 && sel.first().isDir) {
            if (m_view == View::Trash) return;   // a folder in the Trash: restore it to open it
            openFolder(pathOf(sel.first()));
        }
    };
    m_table->onOpen = open;
    m_table->onUp = [this] { up(); };
    m_table->onRename = [this] { renameSelection(); };
    m_table->onDelete = [this] { if (m_view == View::Trash) deleteSelectedForever(); else trashSelection(); };
    m_table->onDeleteForever = [this] { deleteSelectedForever(); };
    m_table->onProperties = [this] { showProperties(); };
    m_table->isFolderRow = [this](int src) {
        if (m_view == View::Trash) return false;
        if (m_model->isParent(src)) return true;
        const RemoteEntry* e = m_model->at(src);
        return e && e->isDir;
    };
    m_table->makeDrag = [this]() -> QMimeData* {
        if (m_view == View::Trash) return nullptr;
        const QList<RemoteEntry> sel = selectedEntries();
        if (sel.isEmpty()) return nullptr;
        auto* d = new RemoteMime;
        QStringList lines;   // "D\t<path>" for a folder, "F\t<path>" for a file (ServerFiles.cpp reads them)
        for (const RemoteEntry& e : sel) lines << (e.isDir ? QStringLiteral("D\t") : QStringLiteral("F\t")) + pathOf(e);
        d->setData(RemoteMime::internalFormat(), lines.join(QLatin1Char('\n')).toUtf8());
        QPointer<ServerPage> self(this);
        d->download = [self, sel]() -> QStringList { return self ? self->downloadForDrag(sel) : QStringList(); };
        return d;
    };
    m_table->onDrop = [this](const QMimeData* d, Qt::DropAction a, int folderRow) {
        QString folder = m_path;
        if (folderRow >= 0) {
            if (m_model->isParent(folderRow)) folder = core::parentRemote(m_path);
            else if (const RemoteEntry* e = m_model->at(folderRow)) folder = pathOf(*e);
        }
        dropOnFolder(d, a, folder);
    };
    connect(m_table, &QAbstractItemView::doubleClicked, this, [this, open](const QModelIndex& i) {
        if (m_model->isParent(m_sort->mapToSource(i).row())) up();
        else open();
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, &ServerPage::rowMenu);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateButtons();
        updateStatusLine();
        schedulePreview();
    });

    lay->addWidget(m_cards->make(kActivity, &b), 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);
    lay->addStretch(0);
    return col;
}

QWidget* ServerPage::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(10);
    m_newFolderBtn = new QPushButton(QStringLiteral("New Folder…"));
    h->addWidget(m_newFolderBtn);
    m_restoreBtn = new QPushButton(QStringLiteral("Restore"));
    m_restoreBtn->setToolTip(QStringLiteral("Puts the chosen items back where they were."));
    m_emptyTrashBtn = new QPushButton(QStringLiteral("Empty Trash…"));
    h->addWidget(m_restoreBtn);
    h->addWidget(m_emptyTrashBtn);
    h->addStretch();
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setFixedWidth(180);
    m_progress->hide();
    h->addWidget(m_progress);
    m_downloadBtn = new QPushButton(QStringLiteral("Download…"));
    m_downloadBtn->setToolTip(QStringLiteral("Copies the chosen files and folders to a folder on this computer (or drag them onto Explorer)."));
    m_uploadBtn = new QPushButton(QStringLiteral("Upload Files…"));
    m_uploadBtn->setObjectName(QStringLiteral("primary"));
    m_uploadBtn->setToolTip(QStringLiteral("Copies files from this computer into the folder shown (or drop them from Explorer onto the list)."));
    m_stopBtn = new QPushButton(QStringLiteral("Stop"));
    h->addWidget(m_downloadBtn);
    h->addWidget(m_uploadBtn);
    h->addWidget(m_stopBtn);
    connect(m_newFolderBtn, &QPushButton::clicked, this, &ServerPage::newFolder);
    connect(m_restoreBtn, &QPushButton::clicked, this, &ServerPage::restoreSelection);
    connect(m_emptyTrashBtn, &QPushButton::clicked, this, &ServerPage::emptyTrash);
    connect(m_downloadBtn, &QPushButton::clicked, this, &ServerPage::downloadSelected);
    connect(m_uploadBtn, &QPushButton::clicked, this, &ServerPage::uploadFiles);
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { m_conn->stop(); });
    return bar;
}

void ServerPage::buildMenu()
{
    m_menu = new QMenu(QStringLiteral("&Server"), this);
    m_menu->setToolTipsVisible(true);
    QAction* connectAct = m_menu->addAction(QStringLiteral("&Connect"), this, &ServerPage::connectCurrent);
    QAction* disconnectAct = m_menu->addAction(QStringLiteral("&Disconnect"), this, &ServerPage::disconnect);
    m_menu->addAction(QStringLiteral("&Add Server…"), this, &ServerPage::addServer);
    m_menu->addSeparator();

    // Commands of the list. Those whose keys a text box also has (Ctrl+C, Ctrl+V, Ctrl+A, Delete...) work while the
    // list has the focus only; in the path or filter box those keys are the text's.
    auto listAct = [this](QMenu* menu, const QString& text, auto slot, const QKeySequence& keys = {}) {
        QAction* a = menu->addAction(text, this, slot);
        if (!keys.isEmpty()) {
            a->setShortcut(keys);
            a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
            m_table->addAction(a);
        }
        m_fileActions << a;
        return a;
    };
    auto pageAct = [this](QMenu* menu, const QString& text, auto slot, const QKeySequence& keys = {}) {
        QAction* a = menu->addAction(text, this, slot);
        if (!keys.isEmpty()) a->setShortcut(keys);
        m_fileActions << a;
        return a;
    };
    listAct(m_menu, QStringLiteral("Cu&t"), [this] { copySelection(true); }, QKeySequence::Cut);
    listAct(m_menu, QStringLiteral("&Copy"), [this] { copySelection(false); }, QKeySequence::Copy);
    m_pasteAct = listAct(m_menu, QStringLiteral("&Paste"), [this] { paste(); }, QKeySequence::Paste);
    listAct(m_menu, QStringLiteral("D&uplicate"), [this] { duplicateSelection(); }, QKeySequence(Qt::CTRL | Qt::Key_D));
    listAct(m_menu, QStringLiteral("&Rename…"), [this] { renameSelection(); }, QKeySequence(Qt::Key_F2));
    listAct(m_menu, QStringLiteral("Move to &Trash"), [this] { trashSelection(); }, QKeySequence(Qt::Key_Delete));
    listAct(m_menu, QStringLiteral("Delete &Permanently…"), [this] { deleteSelectedForever(); }, QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    listAct(m_menu, QStringLiteral("Propert&ies"), [this] { showProperties(); }, QKeySequence(Qt::ALT | Qt::Key_Return));
    m_undoAct = listAct(m_menu, QStringLiteral("&Undo"), [this] { undo(); }, QKeySequence::Undo);
    m_menu->addSeparator();
    pageAct(m_menu, QStringLiteral("&New Folder…"), [this] { newFolder(); }, QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    pageAct(m_menu, QStringLiteral("New Te&xt File…"), [this] { newTextFile(); });
    pageAct(m_menu, QStringLiteral("&Upload Files…"), [this] { uploadFiles(); });
    pageAct(m_menu, QStringLiteral("Upload &Folder…"), [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Upload a Folder to %1").arg(m_path), QDir::homePath(),
                                                              filedialogs::options(QFileDialog::ShowDirsOnly));
        if (!dir.isEmpty()) uploadLocal({dir}, m_path);
    });
    pageAct(m_menu, QStringLiteral("D&ownload…"), [this] { downloadSelected(); });
    QMenu* archive = m_menu->addMenu(QStringLiteral("Co&mpress"));
    pageAct(archive, QStringLiteral("To a .&zip File"), [this] { compressSelection(core::remote::ArchiveKind::Zip); });
    pageAct(archive, QStringLiteral("To a .&tar.gz File"), [this] { compressSelection(core::remote::ArchiveKind::TarGz); });
    pageAct(m_menu, QStringLiteral("&Extract Here"), [this] { extractSelection(false); });
    pageAct(m_menu, QStringLiteral("Extract to a &Folder"), [this] { extractSelection(true); });
    m_menu->addSeparator();
    QMenu* go = m_menu->addMenu(QStringLiteral("&Go"));
    // Along the folders opened, as File Explorer: the mouse's back and forward buttons do the same.
    QAction* backAct = pageAct(go, QStringLiteral("&Back"), [this] { back(); }, QKeySequence(Qt::ALT | Qt::Key_Left));
    QAction* forwardAct = pageAct(go, QStringLiteral("&Forward"), [this] { forward(); }, QKeySequence(Qt::ALT | Qt::Key_Right));
    QAction* upAct = pageAct(go, QStringLiteral("Folder &Above"), [this] { up(); }, QKeySequence(Qt::ALT | Qt::Key_Up));
    go->addSeparator();
    pageAct(go, QStringLiteral("&Home Folder"), [this] { if (!m_home.isEmpty()) openFolder(m_home); }, QKeySequence(Qt::ALT | Qt::Key_Home));
    pageAct(go, QStringLiteral("&Media Folder"), [this] {
        if (const core::SshProfile* p = currentProfile(); p && !p->mediaFolder.isEmpty()) openFolder(p->mediaFolder);
    });
    pageAct(go, QStringLiteral("&Trash"), [this] { openTrash(); });
    pageAct(go, QStringLiteral("Type a &Path…"), [this] { m_pathBar->edit(); }, QKeySequence(Qt::CTRL | Qt::Key_L));
    QMenu* view = m_menu->addMenu(QStringLiteral("&View"));
    pageAct(view, QStringLiteral("&Filter This Folder"), [this] { m_filter->setFocus(); m_filter->selectAll(); }, QKeySequence(Qt::CTRL | Qt::Key_I));
    pageAct(view, QStringLiteral("&Search Below…"), [this] {
        m_filter->setFocus();
        m_filter->selectAll();
        log(QStringLiteral("Type a name and press Enter to search every folder below %1.").arg(m_path));
    }, QKeySequence::Find);
    m_hiddenAct = view->addAction(QStringLiteral("Show &Hidden Files"));
    m_hiddenAct->setCheckable(true);
    m_hiddenAct->setChecked(m_s.serverShowHidden);
    m_hiddenAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));
    connect(m_hiddenAct, &QAction::toggled, this, &ServerPage::setShowHidden);
    m_previewAct = view->addAction(QStringLiteral("&Preview Pane"));
    m_previewAct->setCheckable(true);
    m_previewAct->setChecked(m_s.serverPreview);
    m_previewAct->setShortcut(QKeySequence(Qt::ALT | Qt::Key_P));
    connect(m_previewAct, &QAction::toggled, this, &ServerPage::setPreviewShown);
    QAction* refresh = pageAct(view, QStringLiteral("&Refresh"), [this] { if (m_view == View::Trash) openTrash(); else openFolder(m_path); },
                               QKeySequence(Qt::Key_F5));
    Q_UNUSED(refresh);
    m_menu->addSeparator();
    pageAct(m_menu, QStringLiteral("Open &Console Here"), [this] {
        if (const core::SshProfile* p = currentProfile()) emit openConsole(*p, m_path);
    });

    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this, connectAct, disconnectAct, backAct, forwardAct, upAct] {
        const bool open = m_conn->isOpen();
        const QString notOpen = currentProfile() ? QStringLiteral("Connect to the server first.") : QStringLiteral("Add a server first.");
        menus::setAvailable(connectAct, !open && currentProfile() && !m_connecting,
                            open ? QStringLiteral("Already connected.") : m_connecting ? QStringLiteral("Connecting now.") : notOpen);
        menus::setAvailable(disconnectAct, open, QStringLiteral("Not connected."));
        const QList<RemoteEntry> sel = selectedEntries();
        const QString busy = QStringLiteral("Wait for the files being copied, or stop them.");
        const QString none = QStringLiteral("Choose files or folders in the list first.");
        const bool trash = m_view == View::Trash;
        for (QAction* a : std::as_const(m_fileActions)) {
            const QString t = QString(a->text()).remove(QLatin1Char('&'));
            bool on = open && !m_transferring;
            QString why = !open ? notOpen : busy;
            auto need = [&](bool ok, const QString& reason) {
                if (on && !ok) {
                    on = false;
                    why = reason;
                }
            };
            if (t == QLatin1String("Cut") || t == QLatin1String("Copy") || t == QLatin1String("Duplicate") || t == QLatin1String("Rename…") ||
                t == QLatin1String("Move to Trash") || t == QLatin1String("Properties") || t == QLatin1String("Download…") ||
                t.startsWith(QLatin1String("To a .")))
                need(!sel.isEmpty(), none);
            if (t == QLatin1String("Delete Permanently…")) need(!sel.isEmpty(), none);
            if (t == QLatin1String("Paste")) need(!m_clip.paths.isEmpty(), QStringLiteral("Nothing cut or copied yet."));
            if (t == QLatin1String("Undo")) need(!m_undo.isEmpty(), QStringLiteral("Nothing to undo."));
            if (t.startsWith(QLatin1String("Extract"))) {
                bool any = false;
                for (const RemoteEntry& e : sel) any = any || (!e.isDir && core::remote::isArchive(e.name));
                need(any, QStringLiteral("Choose an archive (.zip, .tar.gz, .7z, .rar...) first."));
            }
            if (trash && (t == QLatin1String("Cut") || t == QLatin1String("Copy") || t == QLatin1String("Paste") || t == QLatin1String("Duplicate") ||
                          t == QLatin1String("Rename…") || t == QLatin1String("Move to Trash") || t.startsWith(QLatin1String("New")) ||
                          t.startsWith(QLatin1String("Upload")) || t.startsWith(QLatin1String("To a .")) || t.startsWith(QLatin1String("Extract"))))
                need(false, QStringLiteral("Not in the Trash: Restore puts items back first."));
            if (t == QLatin1String("Media Folder")) need(whyNoMediaFolder().isEmpty(), whyNoMediaFolder());
            menus::setAvailable(a, on, why);
        }
        if (m_undoAct) m_undoAct->setText(m_undo.isEmpty() ? QStringLiteral("&Undo") : QStringLiteral("&Undo %1").arg(undoText()));
        if (open && !m_transferring) {
            menus::setAvailable(backAct, canGoBack() || m_view != View::Folder, QStringLiteral("No folder before this one yet."));
            menus::setAvailable(forwardAct, canGoForward(), QStringLiteral("Nothing to go forward to: go Back first."));
            menus::setAvailable(upAct, !m_path.isEmpty() && m_path != QLatin1String("/"), QStringLiteral("This is the top folder (/)."));
        }
    });
    connect(m_menu, &QMenu::aboutToHide, this, [this] { if (m_undoAct) m_undoAct->setText(QStringLiteral("&Undo")); });
}

void ServerPage::serverMenu(const QPoint& pos)
{
    QListWidgetItem* it = m_servers->itemAt(pos);
    const bool server = it && (it->flags() & Qt::ItemIsEnabled) && m_servers->row(it) < m_s.servers.size();
    if (server && m_servers->currentItem() != it) m_servers->setCurrentItem(it);   // the right-clicked server becomes the chosen one
    QMenu m(this);
    m.setToolTipsVisible(true);
    if (server) {
        const bool open = m_conn->isOpen();
        if (open) {
            m.addAction(QStringLiteral("Disconnect"), this, &ServerPage::disconnect);
        } else {
            menus::setAvailable(m.addAction(QStringLiteral("Connect"), this, &ServerPage::connectCurrent), !m_connecting && !m_transferring,
                                m_connecting ? QStringLiteral("Connecting now.") : QStringLiteral("Wait for the files being copied, or stop them."));
        }
        m.addSeparator();
        menus::setAvailable(m.addAction(QStringLiteral("Edit…"), this, &ServerPage::editServer), !m_connecting, QStringLiteral("Connecting now."));
        menus::setAvailable(m.addAction(QStringLiteral("Remove"), this, &ServerPage::removeServer), !m_connecting, QStringLiteral("Connecting now."));
        m.addSeparator();
    }
    m.addAction(QStringLiteral("Add Server…"), this, &ServerPage::addServer);
    m.exec(m_servers->viewport()->mapToGlobal(pos));
}

QString ServerPage::whyNoMediaFolder() const
{
    const core::SshProfile* p = currentProfile();
    if (!p) return QStringLiteral("Add a server first.");
    if (!m_conn->isOpen()) return QStringLiteral("Connect to the server first.");
    if (m_transferring) return QStringLiteral("Wait for the files being copied, or stop them.");
    if (p->mediaFolder.isEmpty()) return QStringLiteral("No media folder set for this server: Edit… sets one.");
    return {};
}

// ---------------------------------------------------------------------------------------------------------------
// Servers

const core::SshProfile* ServerPage::currentProfile() const
{
    for (const core::SshProfile& p : m_s.servers)
        if (p.name == m_s.currentServer) return &p;
    return m_s.servers.isEmpty() ? nullptr : &m_s.servers.first();
}

core::SshProfile* ServerPage::editableProfile() { return const_cast<core::SshProfile*>(currentProfile()); }

bool ServerPage::isConnected() const { return m_conn->isOpen(); }

void ServerPage::refreshServerList()
{
    const QSignalBlocker b(m_servers);
    m_servers->clear();
    int current = -1;
    for (int i = 0; i < m_s.servers.size(); ++i) {
        const core::SshProfile& p = m_s.servers.at(i);
        auto* it = new QListWidgetItem(QStringLiteral("%1\n%2@%3%4").arg(p.name, p.user, p.host,
                                                                       p.port == 22 ? QString() : QStringLiteral(":%1").arg(p.port)));
        m_servers->addItem(it);
        if (p.name == m_s.currentServer) current = i;
    }
    if (m_s.servers.isEmpty()) {
        auto* it = new QListWidgetItem(QStringLiteral("No Servers Added Yet"));
        it->setFlags(Qt::NoItemFlags);
        m_servers->addItem(it);
    } else {
        m_servers->setCurrentRow(current < 0 ? 0 : current);
        if (current < 0) m_s.currentServer = m_s.servers.first().name;
    }
}

static QStringList namesExcept(const QList<core::SshProfile>& list, const QString& except)
{
    QStringList n;
    for (const core::SshProfile& p : list)
        if (p.name != except) n << p.name;
    return n;
}

void ServerPage::addServer()
{
    core::SshProfile p;
    ServerDialog d(p, namesExcept(m_s.servers, QString()), this);
    if (d.exec() != QDialog::Accepted) return;
    p = d.profile();
    if (d.secretTyped() && !d.secret().isEmpty()) secrets::save(serverSecretName(p), d.secret());
    m_s.servers << p;
    m_s.currentServer = p.name;
    refreshServerList();
    fillPlaces();
    saveSettingsSoon();
    emit serversChanged();
    log(QStringLiteral("%1 added.").arg(p.name));
    updateButtons();
}

void ServerPage::editServer()
{
    const core::SshProfile* cur = currentProfile();
    if (!cur) return;
    const core::SshProfile old = *cur;
    ServerDialog d(old, namesExcept(m_s.servers, old.name), this);
    if (d.exec() != QDialog::Accepted) return;
    core::SshProfile p = d.profile();
    p.pinned = old.pinned;   // Places' folders aren't in the dialog
    p.recent = old.recent;
    for (core::SshProfile& x : m_s.servers)
        if (x.name == old.name) x = p;
    if (p.name != old.name) {   // the saved secret follows the new name
        const QString secret = secrets::load(serverSecretName(old));
        if (!secret.isEmpty()) secrets::save(serverSecretName(p), secret);
        secrets::remove(serverSecretName(old));
    }
    if (d.secretTyped()) {
        if (d.secret().isEmpty()) secrets::remove(serverSecretName(p));
        else secrets::save(serverSecretName(p), d.secret());
    }
    m_s.currentServer = p.name;
    refreshServerList();
    fillPlaces();
    saveSettingsSoon();
    emit serversChanged();
    if (m_conn->isOpen()) disconnect();
}

void ServerPage::removeServer()
{
    const core::SshProfile* cur = currentProfile();
    if (!cur) return;
    const QString name = cur->name;
    if (QMessageBox::question(this, QStringLiteral("Remove Server"),
                              QStringLiteral("Remove %1 from the list? Nothing on the server changes.").arg(name)) != QMessageBox::Yes)
        return;
    if (m_conn->isOpen()) disconnect();
    secrets::remove(serverSecretName(*cur));
    for (int i = 0; i < m_s.servers.size(); ++i)
        if (m_s.servers.at(i).name == name) m_s.servers.removeAt(i--);
    m_s.currentServer = m_s.servers.isEmpty() ? QString() : m_s.servers.first().name;
    refreshServerList();
    fillPlaces();
    saveSettingsSoon();
    emit serversChanged();
    updateButtons();
}

void ServerPage::connectCurrent()
{
    const core::SshProfile* cur = currentProfile();
    if (!cur || m_connecting || m_conn->isOpen()) return;
    const core::SshProfile p = *cur;
    m_connecting = true;
    updateButtons();
    log(QStringLiteral("Connecting to %1 (%2@%3)…").arg(p.name, p.user, p.host));
    connectServer(m_conn, p, this, [this, p](bool ok, const QString& error) {
        m_connecting = false;
        if (!ok) {
            log(QStringLiteral("Couldn't connect to %1: %2").arg(p.name, error));
            m_status->setText(QStringLiteral("Not connected."));
            updateButtons();
            return;
        }
        log(QStringLiteral("Connected to %1.").arg(p.name));
        updateButtons();
        refreshStatus();
        m_conn->run<QString>([](core::SshSession& s) {
            QString e;
            return s.realPath(QStringLiteral("."), &e);
        }, [this](const QString& home) {
            m_home = home;
            fillPlaces();
        });
        QString start = !m_s.serverPath.isEmpty() ? m_s.serverPath : p.mediaFolder;
        if (start.isEmpty()) start = QStringLiteral(".");
        openFolder(start);
    }, [this](const core::SshProfile& np) {   // Set Up Key Sign-In ran: the server's settings changed
        storeServer(m_s.servers, np);
        saveSettingsSoon();
        refreshServerList();
        log(QStringLiteral("Key sign-in set up for %1: no password is needed from now on.").arg(np.name));
    });
}

void ServerPage::disconnect()
{
    m_conn->close();
    m_history.clear();   // the history belongs to this connection
    m_view = View::Folder;
    m_model->setEntries({});
    m_model->setKindHeader(QStringLiteral("Kind"));
    m_pathBar->setPath(QString());
    m_preview->showMessage(QStringLiteral("Not connected."));
    m_status->setText(QStringLiteral("Not connected."));
    m_home.clear();
    fillPlaces();
    log(QStringLiteral("Disconnected."));
    updateButtons();
}

void ServerPage::refreshStatus()
{
    const core::SshProfile* p = currentProfile();
    if (!p) return;
    const QString media = p->mediaFolder.isEmpty() ? QStringLiteral("/") : p->mediaFolder;
    // One command for all of it; each part says nothing if its tool isn't there.
    const QString cmd = QStringLiteral(
        "echo DISK; df -hP %1 2>/dev/null | tail -n 1; echo UP; uptime -p 2>/dev/null; echo JF; "
        "(systemctl is-active jellyfin 2>/dev/null || docker ps --filter name=jellyfin --format '{{.Status}}' 2>/dev/null) | head -n 1")
                            .arg(core::shellQuote(media));
    m_conn->run<QString>([cmd](core::SshSession& s) {
        QByteArray out;
        int code = 0;
        QString err;
        s.exec(cmd, &out, nullptr, &code, &err);
        return QString::fromUtf8(out);
    }, [this, media](const QString& out) {
        QString disk, up, jf, section;
        for (const QString& line : out.split(QLatin1Char('\n'))) {
            const QString l = line.trimmed();
            if (l == QLatin1String("DISK") || l == QLatin1String("UP") || l == QLatin1String("JF")) { section = l; continue; }
            if (l.isEmpty()) continue;
            if (section == QLatin1String("DISK")) {
                const QStringList f = l.split(QLatin1Char(' '), Qt::SkipEmptyParts);   // Filesystem Size Used Avail Use% Mounted
                if (f.size() >= 6) disk = QStringLiteral("%1 free of %2 (%3 used) on %4").arg(f.at(3), f.at(1), f.at(4), f.at(5));
            } else if (section == QLatin1String("UP")) {
                up = l;
            } else if (section == QLatin1String("JF")) {
                // "inactive" from systemctl, then Docker's status: the last line that says something.
                if (l == QLatin1String("active")) jf = QStringLiteral("running");
                else if (l.startsWith(QLatin1String("Up"))) jf = QStringLiteral("running in Docker (%1)").arg(l);
                else if (jf.isEmpty()) jf = l;
            }
        }
        QStringList lines;
        lines << QStringLiteral("Connected to %1.").arg(m_conn->profile().name);
        lines << (disk.isEmpty() ? QStringLiteral("Disk space of %1: unknown.").arg(media) : QStringLiteral("Media drive: %1.").arg(disk));
        lines << (jf.isEmpty() ? QStringLiteral("Jellyfin: not found as a service or Docker container.") : QStringLiteral("Jellyfin: %1.").arg(jf));
        if (!up.isEmpty()) lines << QStringLiteral("Server: %1.").arg(up);
        m_status->setText(lines.join(QLatin1Char('\n')));
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Folders

void ServerPage::openFolder(const QString& path, Nav nav)
{
    if (!m_conn->isOpen() || path.isEmpty()) return;
    m_emptyText->setText(QStringLiteral("Reading the Folder…"));
    m_emptyText->setVisible(true);
    struct Listing {
        bool ok = false;
        QString path, error, df;
        QList<RemoteEntry> entries;
    };
    m_conn->run<Listing>([path](core::SshSession& s) {
        Listing l;
        l.path = s.realPath(path, &l.error);
        if (l.path.isEmpty()) return l;
        l.ok = s.list(l.path, &l.entries, &l.error);
        if (l.ok) {   // the drive's free space, for the status line
            QByteArray out;
            int code = 0;
            QString e;
            s.exec(core::remote::freeSpaceCommand(l.path), &out, nullptr, &code, &e);
            l.df = QString::fromUtf8(out);
        }
        return l;
    }, [this, path, nav](const Listing& l) {
        if (!l.ok) {
            log(QStringLiteral("Can't open %1: %2").arg(path, l.error));
            m_emptyText->setVisible(m_model->rowCount() == 0);
            return;
        }
        // The history moves only when the folder changes (Refresh, or a path typed that's this one, leaves it).
        if (m_view == View::Folder)
            m_history.arrived(m_path, l.path, nav == Nav::Back ? core::FolderHistory::Step::Back
                                              : nav == Nav::Forward ? core::FolderHistory::Step::Forward
                                                                    : core::FolderHistory::Step::Go);
        else if (!m_path.isEmpty() && l.path != m_path)
            m_history.arrived(m_path, l.path, core::FolderHistory::Step::Go);
        const bool changed = l.path != m_path || m_view != View::Folder;
        m_view = View::Folder;
        m_searchText.clear();
        m_path = l.path;
        m_s.serverPath = m_path;
        saveSettingsSoon();
        m_pathBar->setPath(m_path);
        if (changed) {   // a new folder: the filter starts empty (as in Dolphin)
            const QSignalBlocker b(m_filter);
            m_filter->clear();
            m_sort->setFilterText(QString());
        }
        m_model->setKindHeader(QStringLiteral("Kind"));
        m_model->setEntries(l.entries, m_path != QLatin1String("/"));
        if (!core::remote::parseFreeSpace(l.df, &m_freeBytes, &m_diskTotal)) m_freeBytes = m_diskTotal = -1;
        rememberRecent(m_path);
        m_emptyText->setText(QStringLiteral("This Folder Is Empty"));
        m_emptyText->setVisible(l.entries.isEmpty());
        m_emptyText->setGeometry(m_table->viewport()->rect());
        // Typing a name jumps to it (in the Name column).
        if (m_sort->rowCount() > 0) m_table->selectionModel()->setCurrentIndex(m_sort->index(0, RemoteModel::Name), QItemSelectionModel::NoUpdate);
        updateButtons();
        updateStatusLine();
        m_preview->showMessage(QStringLiteral("Choose a file to see it here."));
        emit listed();
    });
}

void ServerPage::up()
{
    if (m_view != View::Folder) {   // out of a search or the Trash: the folder again
        openFolder(m_path);
        return;
    }
    if (!m_path.isEmpty() && m_path != QLatin1String("/")) openFolder(core::parentRemote(m_path));
}

void ServerPage::back()
{
    if (!m_conn->isOpen() || m_transferring) return;
    if (m_view != View::Folder) {   // a search or the Trash: Back is the folder it was opened from
        openFolder(m_path);
        return;
    }
    if (m_history.canGoBack()) openFolder(m_history.backTarget(), Nav::Back);
}

void ServerPage::forward()
{
    if (m_history.canGoForward() && m_conn->isOpen() && !m_transferring) openFolder(m_history.forwardTarget(), Nav::Forward);
}

bool ServerPage::eventFilter(QObject* watched, QEvent* e)
{
    // The mouse's back and forward buttons (M4, M5) anywhere on this page, as in File Explorer: over the list, the
    // path, the buttons or the cards alike. Seen for the whole app, so only clicks inside this page count.
    if (e->type() == QEvent::MouseButtonPress && isVisible()) {
        const auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() == Qt::BackButton || me->button() == Qt::ForwardButton) {
            auto* w = qobject_cast<QWidget*>(watched);
            if (w && (w == this || isAncestorOf(w))) {
                if (me->button() == Qt::BackButton) back();
                else forward();
                return true;
            }
        }
    }
    // Esc in the filter box: cleared (and out of a search).
    if (watched == m_filter && e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
        m_filter->clear();
        m_table->setFocus();
        return true;
    }
    return Page::eventFilter(watched, e);
}

QList<RemoteEntry> ServerPage::selectedEntries() const
{
    QList<RemoteEntry> out;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows())
        if (const RemoteEntry* e = m_model->at(m_sort->mapToSource(i).row())) out << *e;
    return out;
}

QString ServerPage::pathOf(const RemoteEntry& e) const { return core::joinRemote(m_path, e.name); }

void ServerPage::rowMenu(const QPoint& pos)
{
    const QModelIndex at = m_table->indexAt(pos);
    if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
        m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (!at.isValid()) m_table->clearSelection();   // the free space: the folder's own menu
    const QList<RemoteEntry> sel = selectedEntries();
    if (!m_conn->isOpen()) return;
    QMenu m(this);
    m.setToolTipsVisible(true);
    const bool one = sel.size() == 1;
    const QString busy = QStringLiteral("Wait for the files being copied, or stop them.");
    auto add = [&](QMenu* menu, const QString& text, std::function<void()> f, bool on = true, const QString& why = {}, const QKeySequence& keys = {}) {
        QAction* a = menu->addAction(text, this, f);
        if (!keys.isEmpty()) a->setShortcut(keys);   // shown, as in the Server menu
        menus::setAvailable(a, on && !m_transferring, m_transferring ? busy : why);
        return a;
    };
    if (m_view == View::Trash) {
        add(&m, QStringLiteral("Restore"), [this] { restoreSelection(); }, !sel.isEmpty(), QStringLiteral("Choose items in the Trash first."));
        add(&m, QStringLiteral("Delete Permanently…"), [this] { deleteSelectedForever(); }, !sel.isEmpty(), QStringLiteral("Choose items in the Trash first."),
            QKeySequence(Qt::Key_Delete));
        m.addSeparator();
        add(&m, QStringLiteral("Empty Trash…"), [this] { emptyTrash(); }, !m_trashItems.isEmpty(), QStringLiteral("The Trash is empty."));
        add(&m, QStringLiteral("Properties"), [this] { showProperties(); }, !sel.isEmpty(), QStringLiteral("Choose items first."), QKeySequence(Qt::ALT | Qt::Key_Return));
        m.exec(m_table->viewport()->mapToGlobal(pos));
        return;
    }
    if (one && sel.first().isDir) {
        const QString p = pathOf(sel.first());
        add(&m, QStringLiteral("Open"), [this, p] { openFolder(p); });
        if (m_view == View::Search) add(&m, QStringLiteral("Open Containing Folder"), [this, p] { openFolder(core::parentRemote(p)); });
    } else if (one && m_view == View::Search) {
        const QString p = pathOf(sel.first());
        add(&m, QStringLiteral("Open Containing Folder"), [this, p] { openFolder(core::parentRemote(p)); });
    }
    if (!sel.isEmpty()) {
        add(&m, QStringLiteral("Cut"), [this] { copySelection(true); }, true, {}, QKeySequence::Cut);
        add(&m, QStringLiteral("Copy"), [this] { copySelection(false); }, true, {}, QKeySequence::Copy);
    }
    const QString pasteInto = one && sel.first().isDir ? pathOf(sel.first()) : m_path;
    add(&m, one && sel.first().isDir ? QStringLiteral("Paste Into Folder") : QStringLiteral("Paste"), [this, pasteInto] { paste(pasteInto); },
        !m_clip.paths.isEmpty() && m_view == View::Folder, m_view != View::Folder ? QStringLiteral("Open a folder to paste into.") : QStringLiteral("Nothing cut or copied yet."),
        QKeySequence::Paste);
    if (!sel.isEmpty()) {
        add(&m, QStringLiteral("Duplicate"), [this] { duplicateSelection(); }, true, {}, QKeySequence(Qt::CTRL | Qt::Key_D));
        add(&m, sel.size() > 1 ? QStringLiteral("Rename %1 Items…").arg(sel.size()) : QStringLiteral("Rename…"), [this] { renameSelection(); }, true, {},
            QKeySequence(Qt::Key_F2));
        add(&m, QStringLiteral("Move to Trash"), [this] { trashSelection(); }, true, {}, QKeySequence(Qt::Key_Delete));
        add(&m, QStringLiteral("Delete Permanently…"), [this] { deleteSelectedForever(); }, true, {}, QKeySequence(Qt::SHIFT | Qt::Key_Delete));
    }
    m.addSeparator();
    if (!sel.isEmpty()) {
        QMenu* zip = m.addMenu(QStringLiteral("Compress"));
        add(zip, QStringLiteral("To a .zip File"), [this] { compressSelection(core::remote::ArchiveKind::Zip); });
        add(zip, QStringLiteral("To a .tar.gz File"), [this] { compressSelection(core::remote::ArchiveKind::TarGz); });
        bool archives = false;
        for (const RemoteEntry& e : sel) archives = archives || (!e.isDir && core::remote::isArchive(e.name));
        if (archives) {
            add(&m, QStringLiteral("Extract Here"), [this] { extractSelection(false); });
            add(&m, QStringLiteral("Extract to a Folder"), [this] { extractSelection(true); });
        }
        add(&m, QStringLiteral("Download…"), [this] { downloadSelected(); });
        m.addSeparator();
    }
    add(&m, QStringLiteral("New Folder…"), [this] { newFolder(); }, m_view == View::Folder, QStringLiteral("Open a folder first."));
    add(&m, QStringLiteral("New Text File…"), [this] { newTextFile(); }, m_view == View::Folder, QStringLiteral("Open a folder first."));
    add(&m, QStringLiteral("Upload Files Here…"), [this] { uploadFiles(); }, m_view == View::Folder, QStringLiteral("Open a folder first."));
    m.addSeparator();
    const QString path = one ? pathOf(sel.first()) : m_path;
    m.addAction(QStringLiteral("Copy Path"), this, [path] { QApplication::clipboard()->setText(path); });
    if (one && sel.first().isDir) {
        const core::SshProfile* p = currentProfile();
        const bool pinned = p && p->pinned.contains(path);
        m.addAction(pinned ? QStringLiteral("Unpin from Places") : QStringLiteral("Pin to Places"), this, [this, path, pinned] { pinFolder(path, !pinned); });
    } else if (sel.isEmpty()) {
        const core::SshProfile* p = currentProfile();
        const bool pinned = p && p->pinned.contains(m_path);
        m.addAction(pinned ? QStringLiteral("Unpin This Folder from Places") : QStringLiteral("Pin This Folder to Places"), this,
                    [this, pinned] { pinFolder(m_path, !pinned); });
    }
    const QString consoleAt = one && sel.first().isDir ? path : m_path;
    m.addAction(QStringLiteral("Open Console Here"), this, [this, consoleAt] {
        if (const core::SshProfile* p = currentProfile()) emit openConsole(*p, consoleAt);
    });
    m.addSeparator();
    add(&m, QStringLiteral("Properties"), [this] { showProperties(); }, true, {}, QKeySequence(Qt::ALT | Qt::Key_Return));
    m.exec(m_table->viewport()->mapToGlobal(pos));
}

void ServerPage::updateButtons()
{
    const bool open = m_conn->isOpen();
    const bool have = currentProfile() != nullptr;
    const bool trash = m_view == View::Trash;
    m_connectBtn->setText(open ? QStringLiteral("Disconnect") : m_connecting ? QStringLiteral("Connecting…") : QStringLiteral("Connect"));
    m_connectBtn->setEnabled(have && !m_connecting && !m_transferring);
    m_connectBtn->setObjectName(open ? QString() : QStringLiteral("primary"));
    m_connectBtn->style()->unpolish(m_connectBtn);
    m_connectBtn->style()->polish(m_connectBtn);
    m_editBtn->setEnabled(have && !m_connecting);
    m_removeBtn->setEnabled(have && !m_connecting);
    const bool ready = open && !m_transferring;
    m_pathBar->setEnabled(ready);
    m_filter->setEnabled(ready && !trash);
    m_places->setEnabled(open);
    m_newFolderBtn->setEnabled(ready && !trash);
    m_uploadBtn->setEnabled(ready && !trash);
    m_newFolderBtn->setVisible(!trash);
    m_uploadBtn->setVisible(!trash);
    m_downloadBtn->setVisible(!trash);
    m_restoreBtn->setVisible(trash);
    m_emptyTrashBtn->setVisible(trash);
    const bool sel = !selectedEntries().isEmpty();
    m_downloadBtn->setEnabled(ready && sel);
    m_restoreBtn->setEnabled(ready && sel);
    m_emptyTrashBtn->setEnabled(ready && !m_trashItems.isEmpty());
    m_backBtn->setEnabled(ready && (canGoBack() || m_view != View::Folder));
    m_forwardBtn->setEnabled(ready && canGoForward());
    m_stopBtn->setEnabled(m_transferring);
    if (!open) {
        m_emptyText->setText(have ? QStringLiteral("Not Connected") : QStringLiteral("Add a Server to Start"));
        m_emptyText->setVisible(true);
        m_emptyText->setGeometry(m_table->viewport()->rect());
        m_summary->clear();
    }
    emit statusChanged();
}

QString ServerPage::statusText() const
{
    if (m_sample) return QStringLiteral("● Connected to Media Server");   // the README picture
    if (m_connecting) return QStringLiteral("● Connecting");
    if (m_transferring) return QStringLiteral("● Working on Files");
    return m_conn->isOpen() ? QStringLiteral("● Connected to %1").arg(m_conn->profile().name) : QStringLiteral("● Not Connected");
}

QString ServerPage::statusTone() const
{
    if (m_connecting || m_transferring) return QStringLiteral("idle");
    return m_conn->isOpen() || m_sample ? QStringLiteral("ok") : QStringLiteral("idle");
}

void ServerPage::setCardsLocked(bool locked) { m_cards->setLocked(locked); }
void ServerPage::setActivityShown(bool shown) { m_cards->setOpen(kActivity, shown); }
bool ServerPage::activityShown() const { return m_cards->isOpen(kActivity); }
void ServerPage::resetView()
{
    m_cards->resetView();
    m_table->resetColumns();   // widths, order and sort as at the start; Name fills the list again
    m_split->setSizes({160, 700, 240});
    m_s.serverSplit.clear();
    if (m_previewAct) m_previewAct->setChecked(m_s.serverPreview);
}
void ServerPage::focusSearch() { m_filter->setFocus(); m_filter->selectAll(); }
void ServerPage::selectAll() { m_table->selectAll(); }

bool ServerPage::canClose()
{
    if (!m_transferring) return true;
    if (QMessageBox::question(this, QStringLiteral("Quit"), QStringLiteral("Files are being worked on on the server. Stop and quit?"))
        != QMessageBox::Yes)
        return false;
    m_conn->stop();
    return true;
}

void ServerPage::saveState()
{
    m_s.serverTableState = m_table->horizontalHeader()->saveState();
    m_s.serverSplit = m_split->saveState();
}

void ServerPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void ServerPage::saveSettingsSoon() { m_saveTimer.start(); }
