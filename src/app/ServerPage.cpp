#include "ServerPage.h"

#include "AppData.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "ListTable.h"
#include "MenuHelp.h"
#include "Net.h"
#include "ServerDialog.h"
#include "SshConnection.h"
#include "core/Format.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QTableView>
#include <QTime>
#include <QVBoxLayout>

using core::RemoteEntry;

namespace {
const QString kServers = QStringLiteral("SERVERS");
const QString kStatus = QStringLiteral("SERVER STATUS");
const QString kFiles = QStringLiteral("FILES");
const QString kActivity = QStringLiteral("ACTIVITY");

// The table reacts to keys as a file manager does: Enter opens, Backspace goes up, F2 renames, Delete deletes.
class RemoteTable : public ListTable {
public:
    std::function<void()> onOpen, onUp, onRename, onDelete;
    using ListTable::ListTable;

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && onOpen) return onOpen();
        if (e->key() == Qt::Key_Backspace && onUp) return onUp();
        if (e->key() == Qt::Key_F2 && onRename) return onRename();
        if (e->key() == Qt::Key_Delete && onDelete) return onDelete();
        ListTable::keyPressEvent(e);
    }
};
}  // namespace

// The style's folder and file icons, asked for once: asking on every paint of every row (Windows' shell icons)
// made one paint of a 30-row folder take 73 ms, and the list lagged under the pointer (2026-12-21).
static QIcon cachedIcon(QStyle::StandardPixmap which)
{
    static QHash<int, QIcon> icons;
    auto it = icons.find(int(which));
    if (it == icons.end()) it = icons.insert(int(which), QApplication::style()->standardIcon(which));
    return *it;
}

// ---------------------------------------------------------------------------------------------------------------

void RemoteModel::setEntries(const QList<RemoteEntry>& e, bool parentRow)
{
    beginResetModel();
    m_entries = e;
    m_parentRow = parentRow;
    endResetModel();
}

int RemoteModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_entries.size()) + (m_parentRow ? 1 : 0); }
int RemoteModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant RemoteModel::data(const QModelIndex& index, int role) const
{
    if (isParent(index.row())) {   // ".."
        switch (role) {
        case Qt::DisplayRole:
            if (index.column() == Name) return QStringLiteral("..");
            if (index.column() == Kind) return QStringLiteral("Folder Above");
            return QString();
        case Qt::DecorationRole:
            if (index.column() == Name) return cachedIcon(QStyle::SP_FileDialogToParent);
            break;
        case Qt::ToolTipRole: return QStringLiteral("The folder above (double-click, Enter or Backspace).");
        case Qt::TextAlignmentRole: return int(Qt::AlignLeft | Qt::AlignVCenter);
        case SortRole: return QString();
        case IsDirRole: return true;
        case IsParentRole: return true;
        }
        return {};
    }
    const RemoteEntry* e = at(index.row());
    if (!e) return {};
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Name: return e->name;
        case Size: return e->isDir ? QString() : core::fmt::size(e->size);
        case Modified: return e->modified.isValid() ? QLocale::system().toString(e->modified, QLocale::ShortFormat) : QString();
        case Kind: {
            if (e->isDir) return e->isLink ? QStringLiteral("Folder (Link)") : QStringLiteral("Folder");
            const QString ext = QFileInfo(e->name).suffix().toUpper();
            return ext.isEmpty() ? QStringLiteral("File") : QStringLiteral("%1 File").arg(ext);
        }
        }
        break;
    case Qt::DecorationRole:
        if (index.column() == Name)
            return cachedIcon(e->isDir ? QStyle::SP_DirIcon : QStyle::SP_FileIcon);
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
        case Kind: return QStringLiteral("Kind");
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
    auto* bar = new QHBoxLayout;
    // No Up button: the list's first row, "..", is the folder above (and Backspace); the mouse's back and forward
    // buttons (and Alt+Left, Alt+Right) go along the folders opened.
    auto* home = new QPushButton(QStringLiteral("Media Folder"));
    m_homeBtn = home;   // greyed out, saying why, when there's no media folder to open (updateButtons)
    m_pathEdit = new QLineEdit;
    m_pathEdit->setPlaceholderText(QStringLiteral("Folder on the Server"));
    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"));
    bar->addWidget(home);
    bar->addWidget(m_pathEdit, 1);
    bar->addWidget(m_refreshBtn);
    b->addLayout(bar);
    connect(home, &QPushButton::clicked, this, [this] {
        const core::SshProfile* p = currentProfile();
        if (p && !p->mediaFolder.isEmpty()) openFolder(p->mediaFolder);
    });
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] { openFolder(m_pathEdit->text().trimmed()); });
    connect(m_refreshBtn, &QPushButton::clicked, this, [this] { openFolder(m_path); });

    m_model = new RemoteModel(this);
    m_sort = new RemoteSort(this);
    m_sort->setSourceModel(m_model);
    m_sort->setSortRole(RemoteModel::SortRole);
    auto* table = new RemoteTable;
    m_table = table;
    m_table->setModel(m_sort);
    m_table->verticalHeader()->setDefaultSectionSize(28);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->setMinimumHeight(170);
    // Name takes the list's spare width (until its own edge is dragged); Size, Modified and Kind keep theirs.
    // Every column can be dragged and moved.
    m_table->setColumns({QStringLiteral("server"), {420, 100, 160, 130}, RemoteModel::Name, 220, 50, RemoteModel::Name,
                         Qt::AscendingOrder},
                        &m_s.serverTableState, &m_s.tablesKeepWidths);
    connect(m_table, &ListTable::columnsChanged, this, &ServerPage::saveSettingsSoon);
    b->addWidget(m_table, 1);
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
        if (sel.size() == 1 && sel.first().isDir) openFolder(core::joinRemote(m_path, sel.first().name));
    };
    table->onOpen = open;
    table->onUp = [this] { up(); };
    table->onRename = [this] { renameSelected(); };
    table->onDelete = [this] { deleteSelected(); };
    connect(m_table, &QAbstractItemView::doubleClicked, this, [this, open](const QModelIndex& i) {
        if (m_model->isParent(m_sort->mapToSource(i).row())) up();
        else open();
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, &ServerPage::rowMenu);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &ServerPage::updateButtons);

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
    h->addStretch();
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setFixedWidth(180);
    m_progress->hide();
    h->addWidget(m_progress);
    m_downloadBtn = new QPushButton(QStringLiteral("Download…"));
    m_downloadBtn->setToolTip(QStringLiteral("Copies the chosen files to a folder on this computer."));
    m_uploadBtn = new QPushButton(QStringLiteral("Upload Files…"));
    m_uploadBtn->setObjectName(QStringLiteral("primary"));
    m_uploadBtn->setToolTip(QStringLiteral("Copies files from this computer into the folder shown."));
    m_stopBtn = new QPushButton(QStringLiteral("Stop"));
    h->addWidget(m_downloadBtn);
    h->addWidget(m_uploadBtn);
    h->addWidget(m_stopBtn);
    connect(m_newFolderBtn, &QPushButton::clicked, this, &ServerPage::newFolder);
    connect(m_downloadBtn, &QPushButton::clicked, this, &ServerPage::downloadSelected);
    connect(m_uploadBtn, &QPushButton::clicked, this, &ServerPage::uploadFiles);
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { m_conn->stop(); });
    return bar;
}

void ServerPage::buildMenu()
{
    m_menu = new QMenu(QStringLiteral("&Server"), this);
    m_menu->addAction(QStringLiteral("&Connect"), this, &ServerPage::connectCurrent);
    m_menu->addAction(QStringLiteral("&Disconnect"), this, &ServerPage::disconnect);
    m_menu->addAction(QStringLiteral("&Add Server…"), this, &ServerPage::addServer);
    m_menu->addSeparator();
    QAction* refresh = m_menu->addAction(QStringLiteral("&Refresh"), this, [this] { openFolder(m_path); });
    refresh->setShortcut(QKeySequence(Qt::Key_F5));
    m_menu->addAction(QStringLiteral("&New Folder…"), this, &ServerPage::newFolder)->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    m_menu->addAction(QStringLiteral("&Upload Files…"), this, &ServerPage::uploadFiles);
    m_menu->addAction(QStringLiteral("D&ownload…"), this, &ServerPage::downloadSelected);
    m_menu->addSeparator();
    // Along the folders opened, as File Explorer: the mouse's back and forward buttons do the same.
    QAction* backAct = m_menu->addAction(QStringLiteral("&Back"), this, &ServerPage::back);
    backAct->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    QAction* forwardAct = m_menu->addAction(QStringLiteral("&Forward"), this, &ServerPage::forward);
    forwardAct->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
    QAction* upAct = m_menu->addAction(QStringLiteral("Folder &Above"), this, &ServerPage::up);
    upAct->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("Open &Console Here"), this, [this] {
        if (const core::SshProfile* p = currentProfile()) emit openConsole(*p, m_path);
    });
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this, backAct, forwardAct, upAct] {
        const QList<QAction*> a = m_menu->actions();
        const bool open = m_conn->isOpen();
        const QString notOpen = currentProfile() ? QStringLiteral("Connect to the server first.") : QStringLiteral("Add a server first.");
        menus::setAvailable(a.at(0), !open && currentProfile() && !m_connecting,
                            open ? QStringLiteral("Already connected.") : m_connecting ? QStringLiteral("Connecting now.") : notOpen);
        menus::setAvailable(a.at(1), open, QStringLiteral("Not connected."));
        for (int i = 4; i < a.size(); ++i) {
            if (a.at(i)->isSeparator()) continue;
            QString why = !open ? notOpen : QStringLiteral("Wait for the files being copied, or stop them.");
            bool on = open && !m_transferring;
            if (on && a.at(i)->text() == QStringLiteral("D&ownload…") && selectedEntries().isEmpty()) {
                on = false;
                why = QStringLiteral("Choose files in the list first.");
            }
            menus::setAvailable(a.at(i), on, why);
        }
        if (open && !m_transferring) {
            menus::setAvailable(backAct, canGoBack(), QStringLiteral("No folder before this one yet."));
            menus::setAvailable(forwardAct, canGoForward(), QStringLiteral("Nothing to go forward to: go Back first."));
            menus::setAvailable(upAct, !m_path.isEmpty() && m_path != QLatin1String("/"), QStringLiteral("This is the top folder (/)."));
        }
    });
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
    const core::SshProfile p = d.profile();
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
    m_model->setEntries({});
    m_status->setText(QStringLiteral("Not connected."));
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
                jf = l == QLatin1String("active") ? QStringLiteral("running") : l.startsWith(QLatin1String("Up")) ? QStringLiteral("running in Docker (%1)").arg(l) : l;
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
// Files

void ServerPage::openFolder(const QString& path, Nav nav)
{
    if (!m_conn->isOpen() || path.isEmpty()) return;
    m_emptyText->setText(QStringLiteral("Reading the Folder…"));
    m_emptyText->setVisible(true);
    struct Listing {
        bool ok = false;
        QString path, error;
        QList<RemoteEntry> entries;
    };
    m_conn->run<Listing>([path](core::SshSession& s) {
        Listing l;
        l.path = s.realPath(path, &l.error);
        if (l.path.isEmpty()) return l;
        l.ok = s.list(l.path, &l.entries, &l.error);
        return l;
    }, [this, path, nav](const Listing& l) {
        if (!l.ok) {
            log(QStringLiteral("Can't open %1: %2").arg(path, l.error));
            m_emptyText->setVisible(m_model->rowCount() == 0);
            return;
        }
        // The history moves only when the folder changes (Refresh, or a path typed that's this one, leaves it).
        m_history.arrived(m_path, l.path, nav == Nav::Back ? core::FolderHistory::Step::Back
                                          : nav == Nav::Forward ? core::FolderHistory::Step::Forward
                                                                : core::FolderHistory::Step::Go);
        m_path = l.path;
        m_s.serverPath = m_path;
        saveSettingsSoon();
        m_pathEdit->setText(m_path);
        m_model->setEntries(l.entries, m_path != QLatin1String("/"));
        qint64 bytes = 0;
        int folders = 0;
        for (const RemoteEntry& e : l.entries) {
            bytes += e.isDir ? 0 : e.size;
            folders += e.isDir;
        }
        m_summary->setText(QStringLiteral("%1 · %2 · %3")
                               .arg(core::fmt::countOf(folders, QStringLiteral("folder"), QStringLiteral("folders")),
                                    core::fmt::countOf(l.entries.size() - folders, QStringLiteral("file"), QStringLiteral("files")),
                                    core::fmt::size(bytes)));
        m_emptyText->setText(QStringLiteral("This Folder Is Empty"));
        m_emptyText->setVisible(l.entries.isEmpty());
        m_emptyText->setGeometry(m_table->viewport()->rect());
        updateButtons();
        emit listed();
    });
}

void ServerPage::up()
{
    if (!m_path.isEmpty() && m_path != QLatin1String("/")) openFolder(core::parentRemote(m_path));
}

void ServerPage::back()
{
    if (m_history.canGoBack() && m_conn->isOpen() && !m_transferring) openFolder(m_history.backTarget(), Nav::Back);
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
    return Page::eventFilter(watched, e);
}

QList<RemoteEntry> ServerPage::selectedEntries() const
{
    QList<RemoteEntry> out;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows())
        if (const RemoteEntry* e = m_model->at(m_sort->mapToSource(i).row())) out << *e;
    return out;
}

void ServerPage::renameSelected()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.size() != 1 || !m_conn->isOpen()) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Rename"), QStringLiteral("New name for %1:").arg(sel.first().name),
                                               QLineEdit::Normal, sel.first().name, &ok).trimmed();
    if (!ok || name.isEmpty() || name == sel.first().name) return;
    if (name.contains(QLatin1Char('/'))) {
        log(QStringLiteral("A name can't contain /."));
        return;
    }
    const QString from = core::joinRemote(m_path, sel.first().name), to = core::joinRemote(m_path, name);
    m_conn->run<QString>([from, to](core::SshSession& s) {
        QString e;
        s.rename(from, to, &e);
        return e;
    }, [this, from, name](const QString& e) {
        if (e.isEmpty()) log(QStringLiteral("Renamed %1 to %2.").arg(from, name));
        else log(QStringLiteral("Couldn't rename %1: %2").arg(from, e));
        openFolder(m_path);
    });
}

void ServerPage::newFolder()
{
    if (!m_conn->isOpen()) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("New Folder"), QStringLiteral("Name of the new folder in %1:").arg(m_path),
                                               QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    const QString path = core::joinRemote(m_path, name);
    m_conn->run<QString>([path](core::SshSession& s) {
        QString e;
        s.makeFolder(path, &e);
        return e;
    }, [this, path](const QString& e) {
        log(e.isEmpty() ? QStringLiteral("Made %1.").arg(path) : QStringLiteral("Couldn't make %1: %2").arg(path, e));
        openFolder(m_path);
    });
}

void ServerPage::deleteSelected()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen()) return;
    int folders = 0;
    for (const RemoteEntry& e : sel) folders += e.isDir && !e.isLink;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Delete"),
                    sel.size() == 1 ? QStringLiteral("Delete %1 from the server?").arg(sel.first().name)
                                    : QStringLiteral("Delete these %1 from the server?").arg(core::fmt::countOf(sel.size(), QStringLiteral("item"), QStringLiteral("items"))),
                    QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("This can't be undone: the server has no recycle bin.") +
                           (folders > 0 ? QStringLiteral(" Folders are deleted with everything in them.") : QString()));
    QPushButton* yes = box.addButton(QStringLiteral("Delete"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().last()));
    box.exec();
    if (box.clickedButton() != yes) return;
    const QString folder = m_path;
    m_conn->run<QStringList>([sel, folder](core::SshSession& s) {
        QStringList errors;
        for (const RemoteEntry& e : sel) {
            QString err;
            const QString p = core::joinRemote(folder, e.name);
            const bool ok = (e.isDir && !e.isLink) ? s.removeTree(p, &err) : s.removeFile(p, &err);
            if (!ok) errors << QStringLiteral("%1: %2").arg(e.name, err);
        }
        return errors;
    }, [this, sel](const QStringList& errors) {
        log(QStringLiteral("Deleted %1.").arg(core::fmt::countOf(sel.size() - errors.size(), QStringLiteral("item"), QStringLiteral("items"))));
        for (const QString& e : errors) log(QStringLiteral("Couldn't delete %1").arg(e));
        openFolder(m_path);
    });
}

void ServerPage::downloadSelected()
{
    QList<RemoteEntry> sel = selectedEntries();
    QList<RemoteEntry> files;
    for (const RemoteEntry& e : sel)
        if (!e.isDir) files << e;
    if (files.isEmpty() || !m_conn->isOpen()) {
        log(QStringLiteral("Choose one or more files to download (folders aren't downloaded)."));
        return;
    }
    const QString to = QFileDialog::getExistingDirectory(this, QStringLiteral("Download To"), QDir::homePath(),
                                                         filedialogs::options(QFileDialog::ShowDirsOnly));
    if (to.isEmpty()) return;
    const QString folder = m_path;
    auto stop = m_conn->stopFlag();
    m_conn->clearStop();
    m_transferring = true;
    m_progress->setValue(0);
    m_progress->show();
    updateButtons();
    QPointer<ServerPage> self(this);
    m_conn->run<QStringList>([files, folder, to, stop, self](core::SshSession& s) {
        QStringList errors;
        qint64 total = 0, before = 0;
        for (const RemoteEntry& e : files) total += e.size;
        for (const RemoteEntry& e : files) {
            QString err;
            const bool ok = s.download(core::joinRemote(folder, e.name), QDir(to).filePath(e.name), [&](qint64 d, qint64) {
                const int v = total > 0 ? int((before + d) * 1000 / total) : 0;
                QMetaObject::invokeMethod(qApp, [self, v] { if (self) self->m_progress->setValue(v); }, Qt::QueuedConnection);
                return !*stop;
            }, &err);
            if (!ok) errors << QStringLiteral("%1: %2").arg(e.name, err);
            before += e.size;
            if (*stop) break;
        }
        return errors;
    }, [this, files, to](const QStringList& errors) {
        m_transferring = false;
        m_progress->hide();
        log(QStringLiteral("Downloaded %1 to %2.").arg(core::fmt::countOf(files.size() - errors.size(), QStringLiteral("file"), QStringLiteral("files")),
                                                       QDir::toNativeSeparators(to)));
        for (const QString& e : errors) log(QStringLiteral("Couldn't download %1").arg(e));
        updateButtons();
    });
}

void ServerPage::uploadFiles()
{
    if (!m_conn->isOpen()) return;
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Upload Files to %1").arg(m_path), QDir::homePath(),
                                                            QString(), nullptr, filedialogs::options());
    if (files.isEmpty()) return;
    const QString folder = m_path;
    auto stop = m_conn->stopFlag();
    m_conn->clearStop();
    m_transferring = true;
    m_progress->setValue(0);
    m_progress->show();
    updateButtons();
    QPointer<ServerPage> self(this);
    m_conn->run<QStringList>([files, folder, stop, self](core::SshSession& s) {
        QStringList errors;
        qint64 total = 0, before = 0;
        for (const QString& f : files) total += QFileInfo(f).size();
        for (const QString& f : files) {
            QString err;
            const qint64 size = QFileInfo(f).size();
            const bool ok = s.upload(f, core::joinRemote(folder, QFileInfo(f).fileName()), [&](qint64 d, qint64) {
                const int v = total > 0 ? int((before + d) * 1000 / total) : 0;
                QMetaObject::invokeMethod(qApp, [self, v] { if (self) self->m_progress->setValue(v); }, Qt::QueuedConnection);
                return !*stop;
            }, &err);
            if (!ok) errors << QStringLiteral("%1: %2").arg(QFileInfo(f).fileName(), err);
            before += size;
            if (*stop) break;
        }
        return errors;
    }, [this, files](const QStringList& errors) {
        m_transferring = false;
        m_progress->hide();
        log(QStringLiteral("Uploaded %1.").arg(core::fmt::countOf(files.size() - errors.size(), QStringLiteral("file"), QStringLiteral("files"))));
        for (const QString& e : errors) log(QStringLiteral("Couldn't upload %1").arg(e));
        updateButtons();
        openFolder(m_path);
    });
}

void ServerPage::rowMenu(const QPoint& pos)
{
    const QModelIndex at = m_table->indexAt(pos);
    if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
        m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QList<RemoteEntry> sel = selectedEntries();
    if (!m_conn->isOpen()) return;
    QMenu m(this);
    m.setToolTipsVisible(true);
    const bool one = sel.size() == 1;
    const QString busy = QStringLiteral("Wait for the files being copied, or stop them.");
    const QString none = QStringLiteral("Choose files in the list first.");
    if (one && sel.first().isDir)
        m.addAction(QStringLiteral("Open"), this, [this, sel] { openFolder(core::joinRemote(m_path, sel.first().name)); });
    menus::setAvailable(m.addAction(QStringLiteral("Rename…"), this, &ServerPage::renameSelected), one && !m_transferring,
                        m_transferring ? busy : sel.isEmpty() ? none : QStringLiteral("Choose one file or folder to rename."));
    menus::setAvailable(m.addAction(QStringLiteral("Delete…"), this, &ServerPage::deleteSelected), !sel.isEmpty() && !m_transferring,
                        m_transferring ? busy : none);
    m.addSeparator();
    menus::setAvailable(m.addAction(QStringLiteral("New Folder…"), this, &ServerPage::newFolder), !m_transferring, busy);
    menus::setAvailable(m.addAction(QStringLiteral("Download…"), this, &ServerPage::downloadSelected), !sel.isEmpty() && !m_transferring,
                        m_transferring ? busy : none);
    menus::setAvailable(m.addAction(QStringLiteral("Upload Files Here…"), this, &ServerPage::uploadFiles), !m_transferring, busy);
    m.addSeparator();
    const QString path = one ? core::joinRemote(m_path, sel.first().name) : m_path;
    m.addAction(QStringLiteral("Copy Path"), this, [path] { QApplication::clipboard()->setText(path); });
    const QString consoleAt = one && sel.first().isDir ? path : m_path;
    m.addAction(QStringLiteral("Open Console Here"), this, [this, consoleAt] {
        if (const core::SshProfile* p = currentProfile()) emit openConsole(*p, consoleAt);
    });
    m.exec(m_table->viewport()->mapToGlobal(pos));
}

void ServerPage::updateButtons()
{
    const bool open = m_conn->isOpen();
    const bool have = currentProfile() != nullptr;
    m_connectBtn->setText(open ? QStringLiteral("Disconnect") : m_connecting ? QStringLiteral("Connecting…") : QStringLiteral("Connect"));
    m_connectBtn->setEnabled(have && !m_connecting && !m_transferring);
    m_connectBtn->setObjectName(open ? QString() : QStringLiteral("primary"));
    m_connectBtn->style()->unpolish(m_connectBtn);
    m_connectBtn->style()->polish(m_connectBtn);
    m_editBtn->setEnabled(have && !m_connecting);
    m_removeBtn->setEnabled(have && !m_connecting);
    for (QWidget* w : {static_cast<QWidget*>(m_refreshBtn), static_cast<QWidget*>(m_pathEdit),
                       static_cast<QWidget*>(m_newFolderBtn), static_cast<QWidget*>(m_uploadBtn)})
        w->setEnabled(open && !m_transferring);
    m_downloadBtn->setEnabled(open && !m_transferring && !selectedEntries().isEmpty());
    // Media Folder: greyed out with the reason, never a click that only answers in the Activity log.
    const QString noMedia = whyNoMediaFolder();
    m_homeBtn->setEnabled(noMedia.isEmpty());
    m_homeBtn->setToolTip(noMedia.isEmpty() ? QStringLiteral("The server's media folder, as set in its settings.") : noMedia);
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
    if (m_connecting) return QStringLiteral("● Connecting");
    if (m_transferring) return QStringLiteral("● Copying Files");
    return m_conn->isOpen() ? QStringLiteral("● Connected to %1").arg(m_conn->profile().name) : QStringLiteral("● Not Connected");
}

QString ServerPage::statusTone() const
{
    if (m_connecting || m_transferring) return QStringLiteral("idle");
    return m_conn->isOpen() ? QStringLiteral("ok") : QStringLiteral("idle");
}

void ServerPage::setCardsLocked(bool locked) { m_cards->setLocked(locked); }
void ServerPage::setActivityShown(bool shown) { m_cards->setOpen(kActivity, shown); }
bool ServerPage::activityShown() const { return m_cards->isOpen(kActivity); }
void ServerPage::resetView()
{
    m_cards->resetView();
    m_table->resetColumns();   // widths, order and sort as at the start; Name fills the list again
}
void ServerPage::focusSearch() { m_pathEdit->setFocus(); m_pathEdit->selectAll(); }
void ServerPage::selectAll() { m_table->selectAll(); }

bool ServerPage::canClose()
{
    if (!m_transferring) return true;
    if (QMessageBox::question(this, QStringLiteral("Quit"), QStringLiteral("Files are being copied to or from the server. Stop and quit?"))
        != QMessageBox::Yes)
        return false;
    m_conn->stop();
    return true;
}

void ServerPage::saveState() { m_s.serverTableState = m_table->horizontalHeader()->saveState(); }

void ServerPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void ServerPage::saveSettingsSoon() { m_saveTimer.start(); }
