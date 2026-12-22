#include "TransferPage.h"

#include "AppData.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "ListTable.h"
#include "MenuHelp.h"
#include "ServerDialog.h"
#include "SshConnection.h"
#include "StagingPage.h"
#include "core/Format.h"
#include "core/Rsync.h"
#include "core/SshKeys.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QPointer>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTime>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {
const QString kTransfer = QStringLiteral("TRANSFER");
const QString kFiles = QStringLiteral("FILES TO SEND");
const QString kProgress = QStringLiteral("PROGRESS");
const QString kActivity = QStringLiteral("ACTIVITY");
constexpr int kSortRole = Qt::UserRole + 1;   // what the list sorts by: sizes by value, names and states by text
constexpr int kPathRole = Qt::UserRole + 2;   // the file's path inside the Send From folder

QLabel* note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}
}  // namespace

bool TransferPage::wslAvailable()
{
#ifdef Q_OS_WIN
    return !QStandardPaths::findExecutable(QStringLiteral("wsl.exe")).isEmpty();
#else
    return !QStandardPaths::findExecutable(QStringLiteral("rsync")).isEmpty();
#endif
}

TransferPage::TransferPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    m_conn = new SshConnection(this);
    m_cards = new Cards(s, key(), this);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    connect(m_cards, &Cards::changed, this, &TransferPage::saveSettingsSoon);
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
    m_cards->setup(qobject_cast<QVBoxLayout*>(m_leftScroll->widget()->layout()), m_leftScroll->widget(), m_leftScroll, {kTransfer},
                   &m_s.transferLeftCards, qobject_cast<QVBoxLayout*>(right->layout()), right, {kFiles, kProgress, kActivity},
                   &m_s.transferRightCards, {kFiles, kActivity});
    serversChanged();
    listFiles();
    updateButtons();
}

TransferPage::~TransferPage()
{
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
    }
}

QWidget* TransferPage::buildLeft()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kTransfer, &b));

    b->addWidget(new QLabel(QStringLiteral("Send From")));
    m_from = new QLineEdit(QDir::toNativeSeparators(m_s.transferFrom));
    m_from->setToolTip(QStringLiteral("Its contents are sent, keeping their folders. Empty: the Staging page's Ready folder."));
    auto* fromBrowse = new QPushButton(QStringLiteral("Browse…"));
    auto* r1 = new QHBoxLayout;
    r1->addWidget(m_from, 1);
    r1->addWidget(fromBrowse);
    b->addLayout(r1);
    connect(m_from, &QLineEdit::editingFinished, this, [this] {
        m_s.transferFrom = QDir::fromNativeSeparators(m_from->text().trimmed());
        saveSettingsSoon();
        listFiles();
    });
    connect(fromBrowse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Send From"), source(), filedialogs::options(QFileDialog::ShowDirsOnly));
        if (f.isEmpty()) return;
        m_from->setText(QDir::toNativeSeparators(f));
        m_s.transferFrom = QDir::cleanPath(f);
        saveSettingsSoon();
        listFiles();
    });

    b->addWidget(new QLabel(QStringLiteral("Send To")));
    m_toServer = new QRadioButton(QStringLiteral("A Server"));
    m_toFolder = new QRadioButton(QStringLiteral("A Folder (a Mounted Share or Drive)"));
    auto* group = new QButtonGroup(this);
    group->addButton(m_toServer);
    group->addButton(m_toFolder);
    (m_s.transferTarget == QLatin1String("folder") ? m_toFolder : m_toServer)->setChecked(true);
    b->addWidget(m_toServer);
    m_serverCombo = new QComboBox;
    m_serverCombo->setToolTip(QStringLiteral("The servers set up on the Server page."));
    b->addWidget(m_serverCombo);
    b->addWidget(m_toFolder);
    m_to = new QLineEdit(m_s.transferTo);
    m_toBrowse = new QPushButton(QStringLiteral("Browse…"));
    auto* r2 = new QHBoxLayout;
    r2->addWidget(m_to, 1);
    r2->addWidget(m_toBrowse);
    b->addLayout(r2);
    auto targetChanged = [this] {
        m_s.transferTarget = m_toFolder->isChecked() ? QStringLiteral("folder") : QStringLiteral("server");
        m_serverCombo->setEnabled(m_toServer->isChecked());
        m_toBrowse->setEnabled(m_toFolder->isChecked());
        const core::SshProfile* p = server();
        m_to->setPlaceholderText(m_toFolder->isChecked() ? QStringLiteral("Choose the Folder")
                                                         : (p && !p->mediaFolder.isEmpty() ? p->mediaFolder : QStringLiteral("Folder on the Server")));
        if (m_toFolder->isChecked() && m_method->currentData().toString() == QLatin1String("sftp")) m_method->setCurrentIndex(0);
        m_method->setEnabled(m_toServer->isChecked());
        saveSettingsSoon();
        updateButtons();
    };
    connect(m_to, &QLineEdit::editingFinished, this, [this] { m_s.transferTo = m_to->text().trimmed(); saveSettingsSoon(); updateButtons(); });
    connect(m_toBrowse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Send To"), m_to->text(), filedialogs::options(QFileDialog::ShowDirsOnly));
        if (f.isEmpty()) return;
        m_to->setText(QDir::toNativeSeparators(f));
        m_s.transferTo = m_to->text();
        saveSettingsSoon();
        updateButtons();
    });
    connect(m_serverCombo, &QComboBox::currentIndexChanged, this, [this, targetChanged] {
        m_s.transferServer = m_serverCombo->currentData().toString();
        targetChanged();
    });

    auto* form = new QFormLayout;
    m_method = new QComboBox;
    m_method->addItem(QStringLiteral("rsync (Through WSL)"), QStringLiteral("rsync"));
    m_method->addItem(QStringLiteral("Built-In Copy (SFTP)"), QStringLiteral("sftp"));
    m_method->setCurrentIndex(qMax(0, m_method->findData(m_s.transferMethod)));
    form->addRow(QStringLiteral("Method"), m_method);
    b->addLayout(form);
    m_methodNote = note(QString());
    b->addWidget(m_methodNote);
    auto methodChanged = [this] {
        m_s.transferMethod = m_method->currentData().toString();
        m_methodNote->setText(m_s.transferMethod == QLatin1String("rsync")
                                  ? QStringLiteral("rsync runs in WSL and signs in with WSL's own SSH key, as when it's run by hand. "
                                                   "It sends only what's new or changed, and carries on where a stopped run ended.")
                                  : QStringLiteral("The app copies the files itself with the server's sign-in from the Server page. "
                                                   "Files already there with the same size are skipped."));
        saveSettingsSoon();
        updateButtons();
    };
    connect(m_method, &QComboBox::currentIndexChanged, this, methodChanged);
    m_remove = new QCheckBox(QStringLiteral("Take Sent Files Out of the Folder"));
    m_remove->setChecked(m_s.transferRemoveAfter);
    m_remove->setToolTip(QStringLiteral("After each file arrives, it's removed from the Send From folder. The Ready folder holds "
                                        "hard links, so the downloads themselves stay."));
    connect(m_remove, &QCheckBox::toggled, this, [this](bool on) { m_s.transferRemoveAfter = on; saveSettingsSoon(); });
    b->addWidget(m_remove);
    connect(m_toServer, &QRadioButton::toggled, this, targetChanged);
    methodChanged();
    lay->addStretch(1);
    QTimer::singleShot(0, this, targetChanged);

    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* TransferPage::buildRight()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kFiles, &b), 4);
    // The files in the Send From folder, in the folder's order in the model (the statuses are found by row there);
    // the list shows them sorted by the heading clicked.
    m_fileModel = new QStandardItemModel(0, 3, this);
    m_fileModel->setHorizontalHeaderLabels({QStringLiteral("File"), QStringLiteral("Size"), QStringLiteral("Status")});
    // Headings line up with their values (text left, sizes right); the first click sorts the largest first.
    m_fileModel->setHeaderData(0, Qt::Horizontal, int(Qt::AlignLeft | Qt::AlignVCenter), Qt::TextAlignmentRole);
    m_fileModel->setHeaderData(1, Qt::Horizontal, int(Qt::AlignRight | Qt::AlignVCenter), Qt::TextAlignmentRole);
    m_fileModel->setHeaderData(2, Qt::Horizontal, int(Qt::AlignLeft | Qt::AlignVCenter), Qt::TextAlignmentRole);
    m_fileModel->setHeaderData(1, Qt::Horizontal, int(Qt::DescendingOrder), Qt::InitialSortOrderRole);
    m_fileSort = new QSortFilterProxyModel(this);
    m_fileSort->setSourceModel(m_fileModel);
    m_fileSort->setSortRole(kSortRole);
    m_files = new ListTable;
    m_files->setModel(m_fileSort);
    m_files->setTextElideMode(Qt::ElideMiddle);
    m_files->setMinimumHeight(150);
    // File takes the spare width (until its own edge is dragged); Size and Status keep theirs.
    m_files->setColumns({QStringLiteral("transfer"), {520, 100, 130}, 0, 220, 50, 0, Qt::AscendingOrder},
                        &m_s.transferTableState, &m_s.tablesKeepWidths);
    connect(m_files, &ListTable::columnsChanged, this, &TransferPage::saveSettingsSoon);
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_files, &QWidget::customContextMenuRequested, this, &TransferPage::fileMenu);
    b->addWidget(m_files, 1);
    m_emptyText = new QLabel(m_files->viewport());
    m_emptyText->setObjectName(QStringLiteral("emptyText"));
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_files->viewport()->installEventFilter(this);   // keeps the empty text centred
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    b->addWidget(m_summary);

    lay->addWidget(m_cards->make(kProgress, &b), 0);
    m_current = new QLabel(QStringLiteral("Not sending."));
    m_current->setWordWrap(true);
    b->addWidget(m_current);
    m_bar = new QProgressBar;
    m_bar->setRange(0, 100);
    m_bar->setTextVisible(false);
    b->addWidget(m_bar);
    m_stats = new QLabel;
    m_stats->setObjectName(QStringLiteral("muted"));
    b->addWidget(m_stats);

    lay->addWidget(m_cards->make(kActivity, &b), 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);
    lay->addStretch(0);
    return col;
}

QWidget* TransferPage::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(10);
    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"));
    m_refreshBtn->setToolTip(QStringLiteral("Lists the files in the Send From folder again."));
    m_previewBtn = new QPushButton(QStringLiteral("Preview"));
    m_previewBtn->setToolTip(QStringLiteral("Asks rsync what it would send, without sending anything."));
    h->addWidget(m_refreshBtn);
    h->addWidget(m_previewBtn);
    h->addStretch();
    m_note = new QLabel;
    m_note->setObjectName(QStringLiteral("muted"));
    h->addWidget(m_note);
    m_startBtn = new QPushButton(QStringLiteral("Start Transfer"));
    m_startBtn->setObjectName(QStringLiteral("primary"));
    m_stopBtn = new QPushButton(QStringLiteral("Stop Transfer"));
    m_stopBtn->setToolTip(QStringLiteral("Stops now. What's half-sent is kept, and the next run carries on from it."));
    h->addWidget(m_startBtn);
    h->addWidget(m_stopBtn);
    connect(m_refreshBtn, &QPushButton::clicked, this, &TransferPage::listFiles);
    connect(m_previewBtn, &QPushButton::clicked, this, [this] { start(true, false); });
    connect(m_startBtn, &QPushButton::clicked, this, [this] { start(false, true); });
    connect(m_stopBtn, &QPushButton::clicked, this, &TransferPage::stop);
    return bar;
}

void TransferPage::buildMenu()
{
    m_menu = new QMenu(QStringLiteral("&Transfer"), this);
    m_menu->addAction(QStringLiteral("&Refresh"), this, &TransferPage::listFiles)->setShortcut(QKeySequence(Qt::Key_F5));
    m_menu->addAction(QStringLiteral("&Preview"), this, [this] { start(true, false); });
    m_menu->addAction(QStringLiteral("&Start Transfer"), this, [this] { start(false, true); })->setShortcut(QKeySequence(QStringLiteral("Ctrl+Return")));
    m_menu->addAction(QStringLiteral("S&top Transfer"), this, &TransferPage::stop);
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        const QList<QAction*> a = m_menu->actions();
        const QString running = QStringLiteral("Wait for the transfer to end, or stop it.");
        const QString startWhy = m_running ? running : m_startBtn->toolTip();
        menus::setAvailable(a.at(0), m_refreshBtn->isEnabled(), running);
        menus::setAvailable(a.at(1), m_previewBtn->isEnabled(),
                            m_running ? running : m_method->currentData().toString() != QLatin1String("rsync") ? m_previewBtn->toolTip() : startWhy);
        menus::setAvailable(a.at(2), m_startBtn->isEnabled(), startWhy);
        menus::setAvailable(a.at(3), m_stopBtn->isEnabled(), QStringLiteral("Nothing is being sent."));
    });
}

void TransferPage::fileMenu(const QPoint& pos)
{
    const QModelIndex at = m_files->indexAt(pos);
    if (!at.isValid()) return;
    if (!m_files->selectionModel()->isRowSelected(at.row(), {}))   // the right-clicked file becomes the selection
        m_files->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (m_files->selectionModel()->selectedRows().isEmpty()) return;
    const QString running = QStringLiteral("Wait for the transfer to end, or stop it.");
    QMenu m(this);
    m.setToolTipsVisible(true);
    QAction* leave = m.addAction(QStringLiteral("Remove from the List"), this, &TransferPage::leaveOutSelected);
    menus::setAvailable(leave, !m_running, running, QStringLiteral("Leaves the file out of this transfer; it stays in the folder. Refresh lists it again."));
    const QString local = QDir(source()).filePath(pathOf(m_fileSort->mapToSource(at).row()));   // the list is sorted: the model's row
    QAction* show = m.addAction(QStringLiteral("Show in Folder"), this, [local] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(local).absolutePath()));
    });
    menus::setAvailable(show, QFileInfo::exists(local), QStringLiteral("The file isn't in the folder any more."));
    m.addSeparator();
    menus::setAvailable(m.addAction(QStringLiteral("Refresh"), this, &TransferPage::listFiles), !m_running, running);
    m.exec(m_files->viewport()->mapToGlobal(pos));
}

void TransferPage::leaveOutSelected()
{
    if (m_running) return;
    // The model's rows of the chosen files (the list is sorted), removed from the last one up.
    QList<int> rows;
    for (const QModelIndex& i : m_files->selectionModel()->selectedRows()) rows << m_fileSort->mapToSource(i).row();
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int r : rows) {
        const QString rel = pathOf(r);
        m_leftOut << rel;
        m_total -= QFileInfo(QDir(source()).filePath(rel)).size();
        m_fileModel->removeRow(r);
    }
    m_total = qMax<qint64>(0, m_total);
    showSummary();
    updateEmptyText();
    updateButtons();
    emit badgeChanged();
}

void TransferPage::showSummary()
{
    const QString from = source();
    if (from.isEmpty() || !QFileInfo(from).isDir()) {
        m_summary->setText(QStringLiteral("%1 doesn't exist yet: the Staging page's Add to Ready Folder makes it.").arg(QDir::toNativeSeparators(from)));
        return;
    }
    QString text = QStringLiteral("%1, %2, in %3").arg(core::fmt::countOf(m_fileModel->rowCount(), QStringLiteral("file"), QStringLiteral("files")),
                                                       core::fmt::size(m_total), QDir::toNativeSeparators(from));
    if (!m_leftOut.isEmpty())
        text += QStringLiteral(" (%1 left out: Refresh lists them again)").arg(core::fmt::countOf(m_leftOut.size(), QStringLiteral("file"), QStringLiteral("files")));
    m_summary->setText(text);
}

void TransferPage::unitsChanged()
{
    Page::unitsChanged();
    for (int i = 0; i < m_fileModel->rowCount(); ++i)
        if (QStandardItem* sz = m_fileModel->item(i, 1)) sz->setText(core::fmt::size(sz->data(kSortRole).toLongLong()));
    if (m_fileModel->rowCount() > 0 || !m_leftOut.isEmpty()) showSummary();
}

QString TransferPage::source() const
{
    if (!m_s.transferFrom.isEmpty()) return m_s.transferFrom;
    if (!m_s.readyFolder.isEmpty()) return m_s.readyFolder;
    QString staging = m_s.stagingFolder;
    if (staging.isEmpty()) {
        const QStringList qb = StagingPage::qbittorrentFolders();
        staging = qb.isEmpty() ? QString() : qb.first();
    }
    return staging.isEmpty() ? QString() : QDir(QFileInfo(QDir::cleanPath(staging)).absolutePath()).filePath(QStringLiteral("Ready for Jellyfin"));
}

const core::SshProfile* TransferPage::server() const
{
    const QString name = m_serverCombo ? m_serverCombo->currentData().toString() : m_s.transferServer;
    for (const core::SshProfile& p : m_s.servers)
        if (p.name == name) return &p;
    return nullptr;
}

void TransferPage::serversChanged()
{
    const QSignalBlocker b(m_serverCombo);
    m_serverCombo->clear();
    for (const core::SshProfile& p : m_s.servers) m_serverCombo->addItem(QStringLiteral("%1 (%2)").arg(p.name, p.host), p.name);
    if (m_s.servers.isEmpty()) m_serverCombo->addItem(QStringLiteral("No Servers: Add One on the Server Page"), QString());
    const int i = m_serverCombo->findData(m_s.transferServer);
    m_serverCombo->setCurrentIndex(qMax(0, i));
    m_s.transferServer = m_serverCombo->currentData().toString();
    updateButtons();
}

void TransferPage::listFiles()
{
    if (m_running) return;
    m_from->setPlaceholderText(QDir::toNativeSeparators(source()));
    m_fileModel->setRowCount(0);
    m_total = 0;
    m_leftOut.clear();   // everything in the folder is listed again
    const QString from = source();
    if (from.isEmpty() || !QFileInfo(from).isDir()) {
        m_summary->setText(QStringLiteral("%1 doesn't exist yet: the Staging page's Add to Ready Folder makes it.").arg(QDir::toNativeSeparators(from)));
        updateEmptyText();
        updateButtons();
        return;
    }
    QStringList files;
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) files << QDir(from).relativeFilePath(it.next());
    std::sort(files.begin(), files.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    QList<QList<QStandardItem*>> rows;
    rows.reserve(files.size());
    for (const QString& f : std::as_const(files)) {
        const qint64 size = QFileInfo(QDir(from).filePath(f)).size();
        m_total += size;
        auto* name = new QStandardItem(QDir::toNativeSeparators(f));
        name->setData(f, kPathRole);
        name->setData(f.toLower(), kSortRole);
        auto* sz = new QStandardItem(core::fmt::size(size));
        sz->setData(size, kSortRole);   // by value: "2.1 GB" above "900 MB"; shown again in other units (View > Units)
        sz->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        rows << QList<QStandardItem*>{name, sz, statusItem(QStringLiteral("Waiting"))};
    }
    for (const QList<QStandardItem*>& r : std::as_const(rows)) m_fileModel->appendRow(r);
    m_files->resortNow();
    showSummary();
    updateEmptyText();
    updateButtons();
    emit badgeChanged();
}

QStandardItem* TransferPage::statusItem(const QString& text)
{
    auto* st = new QStandardItem(text);
    st->setData(text.toLower(), kSortRole);
    return st;
}

void TransferPage::setStatus(int row, const QString& text)
{
    QStandardItem* st = m_fileModel->item(row, 2);
    if (!st || st->text() == text) return;
    st->setText(text);
    st->setData(text.toLower(), kSortRole);
}

QString TransferPage::statusOf(int row) const
{
    const QStandardItem* st = m_fileModel->item(row, 2);
    return st ? st->text() : QString();
}

QString TransferPage::pathOf(int row) const
{
    const QStandardItem* it = m_fileModel->item(row, 0);
    return it ? it->data(kPathRole).toString() : QString();
}

void TransferPage::updateEmptyText()
{
    const bool empty = m_fileModel->rowCount() == 0;
    m_emptyText->setText(empty ? QStringLiteral("No Files Chosen Yet") : QString());
    m_emptyText->setVisible(empty);
    m_emptyText->setGeometry(m_files->viewport()->rect().adjusted(20, 20, -20, -20));
}

bool TransferPage::eventFilter(QObject* watched, QEvent* e)
{
    if (m_files && watched == m_files->viewport() && e->type() == QEvent::Resize)
        m_emptyText->setGeometry(m_files->viewport()->rect().adjusted(20, 20, -20, -20));
    return Page::eventFilter(watched, e);
}

void TransferPage::updateButtons()
{
    if (!m_files || !m_startBtn || !m_method) return;   // still being built
    QString why;
    const bool toServer = m_toServer && m_toServer->isChecked();
    if (m_fileModel->rowCount() == 0) why = QStringLiteral("Nothing to send.");
    else if (toServer && !server()) why = QStringLiteral("Add a server on the Server page first.");
    else if (toServer && m_to->text().trimmed().isEmpty() && (!server() || server()->mediaFolder.isEmpty()))
        why = QStringLiteral("Type the folder on the server to send to.");
    else if (!toServer && m_to->text().trimmed().isEmpty()) why = QStringLiteral("Choose the folder to send to.");
    else if (m_method->currentData().toString() == QLatin1String("rsync") && !wslAvailable())
        why = QStringLiteral("WSL isn't installed: choose Built-In Copy, or install WSL with rsync.");
    m_startBtn->setEnabled(!m_running && why.isEmpty());
    m_previewBtn->setEnabled(!m_running && why.isEmpty() && m_method->currentData().toString() == QLatin1String("rsync"));
    m_previewBtn->setToolTip(m_method->currentData().toString() == QLatin1String("rsync") ? QStringLiteral("Asks rsync what it would send, without sending anything.")
                                                                                         : QStringLiteral("Preview works with rsync."));
    m_refreshBtn->setEnabled(!m_running);
    m_stopBtn->setEnabled(m_running);
    m_startBtn->setToolTip(why.isEmpty() ? QStringLiteral("Sends the files.") : why);
    m_note->setText(m_running ? QString() : why);
    emit statusChanged();
}

void TransferPage::start(bool dryRun, bool ask)
{
    if (m_running || !m_startBtn->isEnabled()) return;
    const bool toServer = m_toServer->isChecked();
    const core::SshProfile* p = server();
    const QString dest = toServer ? (m_to->text().trimmed().isEmpty() ? p->mediaFolder : m_to->text().trimmed()) : m_to->text().trimmed();
    if (ask && !dryRun) {
        QMessageBox box(QMessageBox::Question, QStringLiteral("Start Transfer"),
                        QStringLiteral("Send %1 (%2) to %3?")
                            .arg(core::fmt::countOf(m_fileModel->rowCount(), QStringLiteral("file"), QStringLiteral("files")), core::fmt::size(m_total),
                                 toServer ? QStringLiteral("%1:%2").arg(p->name, dest) : QDir::toNativeSeparators(dest)),
                        QMessageBox::NoButton, this);
        box.setInformativeText(m_remove->isChecked() ? QStringLiteral("Each file is taken out of %1 once it has arrived.").arg(QDir::toNativeSeparators(source()))
                                                     : QStringLiteral("Files already there and unchanged are skipped."));
        QPushButton* go = box.addButton(QStringLiteral("Start Transfer"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go) return;
    }
    m_running = true;
    m_dryRun = dryRun;
    m_lastError.clear();
    m_wouldSend.clear();
    m_bar->setValue(0);
    m_current->setText(dryRun ? QStringLiteral("Asking rsync what it would send…") : QStringLiteral("Starting…"));
    m_stats->clear();
    for (int i = 0; i < m_fileModel->rowCount(); ++i) setStatus(i, dryRun ? QStringLiteral("Checking") : QStringLiteral("Waiting"));
    updateButtons();
    if (m_method->currentData().toString() == QLatin1String("sftp") && toServer) startSftp();
    else startRsync(dryRun);
}

void TransferPage::startRsync(bool dryRun)
{
    const bool toServer = m_toServer->isChecked();
    const core::SshProfile* p = server();
    core::rsync::Options o;
    o.source = source();
    o.dryRun = dryRun;
    o.removeSent = m_remove->isChecked() && !dryRun;
    o.leaveOut = m_leftOut;   // taken out of the list
    if (toServer) {
        const QString folder = m_to->text().trimmed().isEmpty() ? p->mediaFolder : m_to->text().trimmed();
        o.destination = QStringLiteral("%1@%2:%3").arg(p->user, p->host, folder);
        o.port = p->port;
        if (p->wslKey) o.identity = core::sshkeys::wslIdentity();   // copied there by Set Up Key Sign-In
    } else {
        o.destination = m_to->text().trimmed();
    }
    const QStringList args = core::rsync::wslArgs(o);
    log(QStringLiteral("wsl.exe %1").arg(args.join(QLatin1Char(' '))), true);
    log(dryRun ? QStringLiteral("Preview: what rsync would send to %1…").arg(o.destination)
               : QStringLiteral("Sending to %1 with rsync…").arg(o.destination));
    m_proc = new QProcess(this);
    m_buf.clear();
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &TransferPage::onRsyncOutput);
    connect(m_proc, &QProcess::readyReadStandardError, this, [this] {
        const QStringList lines = QString::fromUtf8(m_proc->readAllStandardError()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString& l : lines) {
            const QString t = l.trimmed();
            log(QStringLiteral("rsync: ") + t, true);
            // WSL's own notes ("wsl: Failed to start the systemd user session...") aren't rsync's errors.
            if (!t.startsWith(QLatin1String("wsl:"))) m_lastError = t;
        }
    });
    connect(m_proc, &QProcess::finished, this, [this, dryRun](int code, QProcess::ExitStatus st) {
        onRsyncOutput();
        m_proc->deleteLater();
        m_proc = nullptr;
        Q_UNUSED(st);
        if (m_stop && *m_stop) done(false, QStringLiteral("Stopped."), dryRun);
        else if (code == 0) done(true, QString(), dryRun);
        else done(false, core::rsync::explain(code, m_lastError), dryRun);
    });
    connect(m_proc, &QProcess::errorOccurred, this, [this, dryRun](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_proc->deleteLater();
        m_proc = nullptr;
        done(false, core::rsync::explain(-1, QString()), dryRun);
    });
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_proc->start(QStringLiteral("wsl.exe"), args);
}

void TransferPage::onRsyncOutput()
{
    if (!m_proc) return;
    m_buf += m_proc->readAllStandardOutput();
    // Progress lines end in \r (they're redrawn in place); file names end in \n.
    for (;;) {
        int cut = -1;
        for (int i = 0; i < m_buf.size(); ++i)
            if (m_buf.at(i) == '\r' || m_buf.at(i) == '\n') { cut = i; break; }
        if (cut < 0) break;
        const QString line = QString::fromUtf8(m_buf.left(cut));
        m_buf.remove(0, cut + 1);
        if (line.trimmed().isEmpty()) continue;
        core::rsync::Progress pr;
        if (core::rsync::parseProgress(line, &pr)) {
            m_bar->setValue(pr.percent);
            m_stats->setText(QStringLiteral("%1 sent · %2 · Time Left %3").arg(core::fmt::size(pr.bytes), pr.speed, pr.timeLeft));
            continue;
        }
        const QString name = line.trimmed();
        if (name.endsWith(QLatin1Char('/')) || name.startsWith(QLatin1String("sending ")) || name.startsWith(QLatin1String("sent "))
            || name.startsWith(QLatin1String("total size")) || name.startsWith(QLatin1String("created directory")))
            continue;
        if (m_dryRun) m_wouldSend << name;
        else {
            m_current->setText(QStringLiteral("Sending %1").arg(name));
            markSent(name);
        }
    }
}

void TransferPage::markSent(const QString& relative)
{
    // rsync names the file as it starts it; the one named before is done by then.
    for (int i = 0; i < m_fileModel->rowCount(); ++i) {
        if (statusOf(i) == QLatin1String("Sending")) setStatus(i, QStringLiteral("✓ Sent"));
        if (pathOf(i) == relative) setStatus(i, QStringLiteral("Sending"));
    }
}

void TransferPage::startSftp()
{
    const core::SshProfile p = *server();
    const QString folder = m_to->text().trimmed().isEmpty() ? p.mediaFolder : m_to->text().trimmed();
    const QString from = source();
    const bool remove = m_remove->isChecked();
    QStringList files;
    for (int i = 0; i < m_fileModel->rowCount(); ++i) files << pathOf(i);
    log(QStringLiteral("Sending to %1:%2 with the built-in copy…").arg(p.name, folder));
    m_stop = std::make_shared<std::atomic_bool>(false);
    auto stop = m_stop;
    QPointer<TransferPage> self(this);
    connectServer(m_conn, p, this, [this, self, files, from, folder, remove, stop](bool ok, const QString& error) {
        if (!self) return;
        if (!ok) {
            done(false, error, false);
            return;
        }
        const qint64 total = m_total;
        m_conn->run<QStringList>([self, files, from, folder, remove, stop, total](core::SshSession& s) {
            QStringList errors;
            qint64 before = 0;
            QElapsedTimer clock;
            clock.start();
            for (int i = 0; i < files.size() && !*stop; ++i) {
                const QString rel = files.at(i);
                const QString local = QDir(from).filePath(rel);
                const QString remote = core::joinRemote(folder, rel);
                const qint64 size = QFileInfo(local).size();
                QMetaObject::invokeMethod(qApp, [self, i, rel] {
                    if (!self) return;
                    self->setStatus(i, QStringLiteral("Sending"));
                    self->m_current->setText(QStringLiteral("Sending %1").arg(rel));
                }, Qt::QueuedConnection);
                QString err;
                bool ok = s.makeFolder(core::parentRemote(remote), &err);
                if (ok) ok = s.upload(local, remote, [&](qint64 d, qint64) {
                    const qint64 done = before + d;
                    const double secs = qMax(0.001, clock.elapsed() / 1000.0);
                    const int pct = total > 0 ? int(done * 100 / total) : 0;
                    const QString text = QStringLiteral("%1 sent · %2 · Time Left %3")
                                             .arg(core::fmt::size(done), core::fmt::speed(done / secs),
                                                  core::fmt::timeLeft(qint64((total - done) / qMax(1.0, done / secs))));
                    QMetaObject::invokeMethod(qApp, [self, pct, text] {
                        if (!self) return;
                        self->m_bar->setValue(pct);
                        self->m_stats->setText(text);
                    }, Qt::QueuedConnection);
                    return !*stop;
                }, &err);
                if (ok && remove) QFile::remove(local);
                before += size;
                QMetaObject::invokeMethod(qApp, [self, i, ok] {
                    if (self) self->setStatus(i, ok ? QStringLiteral("✓ Sent") : QStringLiteral("✕ Failed"));
                }, Qt::QueuedConnection);
                if (!ok) errors << QStringLiteral("%1: %2").arg(rel, err);
            }
            return errors;
        }, [this, self, stop](const QStringList& errors) {
            if (!self) return;
            for (const QString& e : errors) log(QStringLiteral("Couldn't send %1").arg(e));
            done(errors.isEmpty() && !*stop, *stop ? QStringLiteral("Stopped.") : errors.isEmpty() ? QString() : QStringLiteral("Some files couldn't be sent."), false);
            m_conn->close();
        });
    }, [this, self](const core::SshProfile& np) {   // Set Up Key Sign-In ran: the server's settings changed
        if (!self) return;
        storeServer(m_s.servers, np);
        saveSettingsSoon();
        log(QStringLiteral("Key sign-in set up for %1.").arg(np.name));
    });
}

void TransferPage::stop()
{
    if (!m_running) return;
    if (m_stop) *m_stop = true;
    if (m_proc) m_proc->kill();
    m_current->setText(QStringLiteral("Stopping…"));
}

void TransferPage::done(bool ok, const QString& message, bool dryRun)
{
    m_running = false;
    if (dryRun) {
        int would = 0;
        for (int i = 0; i < m_fileModel->rowCount(); ++i) {
            const bool sends = m_wouldSend.contains(pathOf(i));
            setStatus(i, !ok ? QStringLiteral("Waiting") : sends ? QStringLiteral("Would Send") : QStringLiteral("Already There"));
            would += sends;
        }
        m_current->setText(ok ? QStringLiteral("Preview: %1 would be sent; the rest is already there.")
                                    .arg(core::fmt::countOf(would, QStringLiteral("file"), QStringLiteral("files")))
                              : QStringLiteral("Preview failed."));
        m_bar->setValue(0);
        log(ok ? m_current->text() : message);
    } else {
        for (int i = 0; i < m_fileModel->rowCount(); ++i) {
            const QString st = statusOf(i);
            if (ok && (st == QLatin1String("Sending") || st == QLatin1String("Waiting"))) setStatus(i, QStringLiteral("✓ Sent"));
            else if (!ok && st == QLatin1String("Sending")) setStatus(i, QStringLiteral("Stopped"));
        }
        if (ok) m_bar->setValue(100);
        m_current->setText(ok ? QStringLiteral("Done: everything has arrived.") : message);
        log(ok ? QStringLiteral("Transfer finished.") : QStringLiteral("Transfer didn't finish: %1").arg(message));
    }
    updateButtons();
    emit finished(ok);
}

QString TransferPage::badge() const { return m_fileModel->rowCount() > 0 ? core::fmt::count(m_fileModel->rowCount()) : QString(); }
QString TransferPage::statusText() const { return m_running ? (m_dryRun ? QStringLiteral("● Previewing") : QStringLiteral("● Sending")) : QStringLiteral("● Ready"); }
QString TransferPage::statusTone() const { return m_running ? QStringLiteral("idle") : QStringLiteral("ok"); }
void TransferPage::setCardsLocked(bool locked) { m_cards->setLocked(locked); }
void TransferPage::setActivityShown(bool shown) { m_cards->setOpen(kActivity, shown); }
bool TransferPage::activityShown() const { return m_cards->isOpen(kActivity); }
void TransferPage::resetView()
{
    m_cards->resetView();
    m_files->resetColumns();   // widths, order and sort as at the start; File fills the list again
}
void TransferPage::selectAll() { m_files->selectAll(); }
void TransferPage::saveState() { m_s.transferTableState = m_files->horizontalHeader()->saveState(); }

bool TransferPage::canClose()
{
    if (!m_running) return true;
    if (QMessageBox::question(this, QStringLiteral("Quit"), QStringLiteral("A transfer is running. Stop it and quit? The next run "
                                                                           "carries on where it stopped.")) != QMessageBox::Yes)
        return false;
    stop();
    return true;
}

void TransferPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void TransferPage::saveSettingsSoon() { m_saveTimer.start(); }
