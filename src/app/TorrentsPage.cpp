#include "TorrentsPage.h"

#include "AppData.h"
#include "BuiltinTorrents.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "MenuHelp.h"
#include "Net.h"
#include "QbtClient.h"
#include "StagingPage.h"
#include "ListTable.h"
#include "Themes.h"
#include "TorrentSearcher.h"
#include "core/Format.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QComboBox>
#include <QDir>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTime>
#include <QVBoxLayout>
#include <limits>

using core::QbtTorrent;

namespace {
const QString kEngine = QStringLiteral("ENGINE");
const QString kAdd = QStringLiteral("ADD TORRENT");
const QString kList = QStringLiteral("TORRENTS");
const QString kSearch = QStringLiteral("SEARCH");
const QString kActivity = QStringLiteral("ACTIVITY");
const QString kSecret = QStringLiteral("qbittorrent");

QString group(const QbtTorrent& t)
{
    if (t.isPaused()) return t.isDone() ? QStringLiteral("done") : QStringLiteral("paused");
    if (t.isDone()) return QStringLiteral("seeding");
    return QStringLiteral("downloading");
}

class TorrentFilter : public QSortFilterProxyModel {
public:
    QString show = QStringLiteral("all");
    QString text;
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void refilter()
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateFilter();
#endif
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        const QModelIndex i = sourceModel()->index(row, 0, parent);
        if (show != QLatin1String("all")) {
            const QString g = i.data(TorrentModel::FilterRole).toString();
            if (show == QLatin1String("done") ? (g != QLatin1String("done") && g != QLatin1String("seeding")) : g != show) return false;
        }
        return text.isEmpty() || i.data().toString().contains(text, Qt::CaseInsensitive);
    }
};

// The Done column as a bar with its number (over the hover tint, as the other columns).
class ProgressDelegate : public HoverDelegate {
public:
    QColor accent, track;
    using HoverDelegate::HoverDelegate;

protected:
    void paintCell(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        QStyleOptionViewItem opt = o;
        initStyleOption(&opt, i);
        const QString text = opt.text;
        opt.text.clear();
        HoverDelegate::paintCell(p, opt, i);
        const double v = i.data(TorrentModel::ProgressRole).toDouble();
        const QRect r = o.rect.adjusted(6, o.rect.height() / 2 - 4, -56, -(o.rect.height() / 2 - 4));
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(track);
        p->drawRoundedRect(r, 3, 3);
        p->setBrush(accent);
        p->drawRoundedRect(QRect(r.left(), r.top(), int(r.width() * qBound(0.0, v, 1.0)), r.height()), 3, 3);
        p->setPen(o.palette.color(QPalette::Text));
        p->drawText(o.rect.adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter, text);
        p->restore();
    }
};
}  // namespace

// ---------------------------------------------------------------------------------------------------------------

void TorrentModel::setTorrents(const QList<QbtTorrent>& t)
{
    bool same = t.size() == m_list.size();
    for (int i = 0; same && i < t.size(); ++i) same = t.at(i).hash == m_list.at(i).hash;
    if (same) {
        m_list = t;
        if (!t.isEmpty()) emit dataChanged(index(0, 0), index(int(t.size()) - 1, ColumnCount - 1));
        return;
    }
    beginResetModel();
    m_list = t;
    endResetModel();
}

int TorrentModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_list.size()); }
int TorrentModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant TorrentModel::data(const QModelIndex& index, int role) const
{
    const QbtTorrent* t = at(index.row());
    if (!t) return {};
    const int c = index.column();
    switch (role) {
    case Qt::DisplayRole:
        switch (c) {
        case Name: return t->name;
        case Size: return core::fmt::size(t->size);
        case Progress: return QStringLiteral("%1 %").arg(QLocale::system().toString(t->progress * 100, 'f', t->progress >= 1 ? 0 : 1));
        case Down: return t->dlSpeed > 0 ? core::fmt::speed(double(t->dlSpeed)) : QString();
        case Up: return t->upSpeed > 0 ? core::fmt::speed(double(t->upSpeed)) : QString();
        case Eta: return t->isDone() || t->eta < 0 || t->eta >= 8640000 ? QString() : core::fmt::timeLeft(t->eta);
        case State: return t->stateText();
        case Ratio: return QLocale::system().toString(t->ratio, 'f', 2);
        }
        break;
    case Qt::TextAlignmentRole:
        if (c == Size || c == Down || c == Up || c == Eta || c == Ratio) return int(Qt::AlignRight | Qt::AlignVCenter);
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::ToolTipRole:
        if (c == Name) return QStringLiteral("%1\nIn %2\n%3 seeds, %4 peers").arg(t->name, QDir::toNativeSeparators(t->savePath)).arg(t->seeds).arg(t->peers);
        break;
    case SortRole:
        switch (c) {
        case Name: return t->name.toLower();
        case Size: return t->size;
        case Progress: return t->progress;
        case Down: return t->dlSpeed;
        case Up: return t->upSpeed;
        case Eta: return t->isDone() || t->eta < 0 || t->eta >= 8640000 ? std::numeric_limits<qint64>::max() : t->eta;   // no time: last
        case State: return t->stateText();
        case Ratio: return t->ratio;
        }
        break;
    case ProgressRole: return t->progress;
    case FilterRole: return group(*t);
    }
    return {};
}

QVariant TorrentModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal) return {};
    if (role == Qt::DisplayRole) {
        static const char* names[] = {"Name", "Size", "Done", "Down", "Up", "Time Left", "Status", "Ratio"};
        return QString::fromLatin1(names[section]);
    }
    if (role == Qt::TextAlignmentRole)
        return int((section == Size || section == Down || section == Up || section == Eta || section == Ratio ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    // The first click on a heading: the largest, furthest along and fastest first, the shortest time left first,
    // names and states A to Z.
    if (role == Qt::InitialSortOrderRole)
        return int(section == Size || section == Progress || section == Down || section == Up || section == Ratio ? Qt::DescendingOrder
                                                                                                                    : Qt::AscendingOrder);
    return {};
}

// ---------------------------------------------------------------------------------------------------------------

TorrentsPage::TorrentsPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    m_qbt = new QbtClient(this);
    m_lt = new BuiltinTorrents(this);
    m_engine = m_s.torrentEngine == QLatin1String("builtin") ? static_cast<TorrentEngine*>(m_lt) : m_qbt;
    for (TorrentEngine* e : {static_cast<TorrentEngine*>(m_qbt), static_cast<TorrentEngine*>(m_lt)})
        connect(e, &TorrentEngine::message, this, [this](const QString& t) { log(t); });
    connect(m_lt, &BuiltinTorrents::portChanged, this, [this](int port) {   // the saved port couldn't be used
        if (m_loopbackOnly) return;
        m_s.torrentPort = port;
        const QSignalBlocker block(m_port);
        m_port->setSpecialValueText(QString());
        m_port->setValue(port);
        saveSettingsSoon();
        m_status->setText(m_lt->statusLine());
    });
    connect(m_lt, &BuiltinTorrents::networkChanged, this, [this] {
        if (m_engine != m_lt || !m_connected) return;
        QString line = m_lt->statusLine();
        if (!m_lt->externalAddress().isEmpty() && !m_lt->waitingForVpn())
            line += QStringLiteral(" Peers see %1.").arg(m_lt->externalAddress());
        m_status->setText(line);
        emit statusChanged();
    });
    m_cards = new Cards(s, key(), this);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    connect(m_cards, &Cards::changed, this, &TorrentsPage::saveSettingsSoon);
    connect(m_cards, &Cards::toggled, this, [this](const QString& t, bool open) { if (t == kActivity) emit activityToggled(open); });
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &TorrentsPage::refresh);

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
    m_cards->setup(qobject_cast<QVBoxLayout*>(m_leftScroll->widget()->layout()), m_leftScroll->widget(), m_leftScroll, {kEngine, kAdd},
                   &m_s.torrentsLeftCards, qobject_cast<QVBoxLayout*>(right->layout()), right, {kList, kSearch, kActivity},
                   &m_s.torrentsRightCards, {kList, kSearch, kActivity});
    applyLook();
    setEngine(m_s.torrentEngine);
}

// The built-in engine writes every torrent's state before the app goes (a few seconds at most).
TorrentsPage::~TorrentsPage() { m_lt->stop(); }

QWidget* TorrentsPage::buildLeft()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kEngine, &b));
    auto* engineForm = new QFormLayout;
    m_engineCombo = new QComboBox;
    m_engineCombo->addItem(QStringLiteral("qBittorrent Web UI"), QStringLiteral("qbittorrent"));
    m_engineCombo->addItem(QStringLiteral("Built-In Engine"), QStringLiteral("builtin"));
    m_engineCombo->setToolTip(QStringLiteral("qBittorrent Web UI: the torrents of the qBittorrent program on this PC or another one.\n"
                                             "Built-In Engine: the app downloads torrents itself, while it runs."));
    engineForm->addRow(QStringLiteral("Engine"), m_engineCombo);
    b->addLayout(engineForm);
    connect(m_engineCombo, &QComboBox::activated, this, [this] { setEngine(m_engineCombo->currentData().toString()); });

    // qBittorrent's Web UI
    m_qbtBox = new QWidget;
    auto* qv = new QVBoxLayout(m_qbtBox);
    qv->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    m_url = new QLineEdit(m_s.qbtUrl);
    m_url->setPlaceholderText(QStringLiteral("http://localhost:8080"));
    m_user = new QLineEdit(m_s.qbtUser);
    m_password = new QLineEdit(secrets::load(kSecret));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(QStringLiteral("Web UI Password"));
    m_password->setToolTip(QStringLiteral("Kept in %1.").arg(secrets::where()));
    form->addRow(QStringLiteral("Web UI Address"), m_url);
    form->addRow(QStringLiteral("User"), m_user);
    form->addRow(QStringLiteral("Password"), m_password);
    qv->addLayout(form);
    auto* note = new QLabel(QStringLiteral("qBittorrent shows its torrents to this app through its Web UI. In qBittorrent: "
                                           "Tools, Options, Web UI: tick Web User Interface, and set a user name and password "
                                           "(or tick Bypass Authentication for Clients on Localhost)."));
    note->setObjectName(QStringLiteral("muted"));
    note->setWordWrap(true);
    qv->addWidget(note);
    b->addWidget(m_qbtBox);

    // The built-in engine
    m_ltBox = new QWidget;
    auto* lv = new QVBoxLayout(m_ltBox);
    lv->setContentsMargins(0, 0, 0, 0);
    auto* ltForm = new QFormLayout;
    ltForm->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    m_port = new QSpinBox;
    m_port->setRange(1024, 65535);
    m_port->setValue(m_s.torrentPort > 0 ? m_s.torrentPort : 1024);
    if (m_s.torrentPort <= 0) m_port->setSpecialValueText(QStringLiteral("Picked at Start"));
    m_port->setToolTip(QStringLiteral("The port other peers reach this PC on. Your router forwards it by itself if it allows that (UPnP)."));
    auto limitBox = [](int kib) {
        auto* sb = new QSpinBox;
        sb->setRange(0, 1000000);
        sb->setSingleStep(100);
        sb->setSuffix(QStringLiteral(" KiB/s"));
        sb->setSpecialValueText(QStringLiteral("No Limit"));
        sb->setValue(kib);
        return sb;
    };
    m_downLimit = limitBox(m_s.torrentDownKiB);
    m_upLimit = limitBox(m_s.torrentUpKiB);
    m_connection = new QComboBox;
    m_connection->addItem(QStringLiteral("Any Connection"), false);
    m_connection->addItem(QStringLiteral("Only Through the VPN"), true);
    m_connection->setCurrentIndex(m_s.torrentVpnOnly ? 1 : 0);
    m_connection->setToolTip(QStringLiteral("Only Through the VPN: torrents use only the VPN's connection (ExpressVPN, WireGuard, OpenVPN...).\n"
                                            "While the VPN is off they wait, and nothing is sent. Any Connection: with or without a VPN."));
    connect(m_connection, &QComboBox::activated, this, [this] {
        m_s.torrentVpnOnly = m_connection->currentData().toBool();
        applyBuiltinOptions();
        log(m_s.torrentVpnOnly ? QStringLiteral("Torrents: only through the VPN.") : QStringLiteral("Torrents: any connection, with or without the VPN."));
    });
    ltForm->addRow(QStringLiteral("Connection"), m_connection);
    ltForm->addRow(QStringLiteral("Port"), m_port);
    ltForm->addRow(QStringLiteral("Download Limit"), m_downLimit);
    ltForm->addRow(QStringLiteral("Upload Limit"), m_upLimit);
    lv->addLayout(ltForm);
    auto* ltNote = new QLabel(QStringLiteral("Torrents download inside this app while it runs (libtorrent %1), and carry on where they "
                                             "stopped when it starts again. Windows may ask once whether to let the app through its firewall.")
                                  .arg(BuiltinTorrents::libraryVersion()));
    ltNote->setObjectName(QStringLiteral("muted"));
    ltNote->setWordWrap(true);
    lv->addWidget(ltNote);
    b->addWidget(m_ltBox);
    for (QSpinBox* sb : {m_port, m_downLimit, m_upLimit})
        connect(sb, &QSpinBox::editingFinished, this, &TorrentsPage::applyBuiltinOptions);
    connect(m_port, &QSpinBox::valueChanged, this, [this] { m_port->setSpecialValueText(QString()); });

    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setObjectName(QStringLiteral("primary"));
    b->addWidget(m_connectBtn);
    m_status = new QLabel(QStringLiteral("Not connected."));
    m_status->setWordWrap(true);
    b->addWidget(m_status);
    connect(m_connectBtn, &QPushButton::clicked, this, [this] {
        if (m_connected) disconnectEngine();
        else connectEngine();
    });

    lay->addWidget(m_cards->make(kAdd, &b));
    m_link = new QLineEdit;
    m_link->setPlaceholderText(QStringLiteral("Paste a Magnet Link"));
    m_link->setClearButtonEnabled(true);
    auto* addBtn = new QPushButton(QStringLiteral("Add"));
    auto* r = new QHBoxLayout;
    r->addWidget(m_link, 1);
    r->addWidget(addBtn);
    b->addLayout(r);
    auto* fileBtn = new QPushButton(QStringLiteral("Add .torrent File…"));
    auto* r2 = new QHBoxLayout;
    r2->addWidget(fileBtn);
    r2->addStretch();
    b->addLayout(r2);
    auto* form2 = new QFormLayout;
    m_saveTo = new QComboBox;
    m_saveTo->setToolTip(QStringLiteral("Where the torrent is saved. qBittorrent's own folders are listed."));
    m_saveTo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_saveTo->setMinimumContentsLength(12);
    m_saveTo->addItem(QStringLiteral("Default Folder"), QString());
    for (const QString& f : StagingPage::qbittorrentFolders()) m_saveTo->addItem(QDir::toNativeSeparators(f), f);
    if (!m_s.torrentSaveTo.isEmpty()) {
        if (m_saveTo->findData(m_s.torrentSaveTo) < 0) m_saveTo->addItem(QDir::toNativeSeparators(m_s.torrentSaveTo), m_s.torrentSaveTo);
        m_saveTo->setCurrentIndex(m_saveTo->findData(m_s.torrentSaveTo));
    }
    auto* chooseBtn = new QPushButton(QStringLiteral("Choose…"));
    chooseBtn->setToolTip(QStringLiteral("Save to another folder."));
    auto* saveRow = new QHBoxLayout;
    saveRow->addWidget(m_saveTo, 1);
    saveRow->addWidget(chooseBtn);
    form2->addRow(QStringLiteral("Save To"), saveRow);
    b->addLayout(form2);
    connect(chooseBtn, &QPushButton::clicked, this, &TorrentsPage::chooseSaveFolder);
    connect(m_saveTo, &QComboBox::activated, this, [this] {
        m_s.torrentSaveTo = m_saveTo->currentData().toString();
        saveSettingsSoon();
    });
    connect(addBtn, &QPushButton::clicked, this, &TorrentsPage::addLink);
    connect(m_link, &QLineEdit::returnPressed, this, &TorrentsPage::addLink);
    connect(fileBtn, &QPushButton::clicked, this, &TorrentsPage::addFile);
    lay->addStretch(1);

    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* TorrentsPage::buildRight()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kList, &b), 4);
    auto* bar = new QHBoxLayout;
    m_filterCombo = new QComboBox;
    m_filterCombo->addItem(QStringLiteral("Show: All"), QStringLiteral("all"));
    m_filterCombo->addItem(QStringLiteral("Show: Downloading"), QStringLiteral("downloading"));
    m_filterCombo->addItem(QStringLiteral("Show: Finished"), QStringLiteral("done"));
    m_filterCombo->addItem(QStringLiteral("Show: Paused"), QStringLiteral("paused"));
    m_filterCombo->setCurrentIndex(qMax(0, m_filterCombo->findData(m_s.torrentsShow)));
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search Torrents"));
    m_search->setClearButtonEnabled(true);
    bar->addWidget(m_filterCombo);
    bar->addWidget(m_search, 1);
    b->addLayout(bar);
    m_model = new TorrentModel(this);
    auto* filter = new TorrentFilter(this);
    m_filter = filter;
    m_filter->setSourceModel(m_model);
    m_filter->setSortRole(TorrentModel::SortRole);
    filter->show = m_filterCombo->currentData().toString();
    m_table = new ListTable;
    m_table->setModel(m_filter);
    m_table->setItemDelegateForColumn(TorrentModel::Progress, new ProgressDelegate(m_table));
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setMinimumHeight(170);
    // Every column can be dragged and moved; Name takes what's left of the width until its own edge is dragged.
    // The list updates every 2 s, but sorts again only while the pointer is off it (rows never move under it).
    m_table->setColumns({QStringLiteral("torrents"), {0, 80, 130, 85, 85, 90, 120, 55}, TorrentModel::Name, 200, 50, TorrentModel::Name,
                         Qt::AscendingOrder},
                        &m_s.torrentsTableState, &m_s.tablesKeepWidths);
    connect(m_table, &ListTable::columnsChanged, this, &TorrentsPage::saveSettingsSoon);
    m_table->viewport()->installEventFilter(this);
    b->addWidget(m_table, 1);
    m_emptyText = new QLabel(m_table->viewport());
    m_emptyText->setObjectName(QStringLiteral("emptyText"));
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_emptyText->setGeometry(0, 0, 800, 200);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    b->addWidget(m_summary);
    connect(m_filterCombo, &QComboBox::currentIndexChanged, this, [this, filter] {
        filter->show = m_filterCombo->currentData().toString();
        filter->refilter();
        m_s.torrentsShow = filter->show;
        saveSettingsSoon();
        updateEmptyText();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this, filter](const QString& t) {
        filter->text = t.trimmed();
        filter->refilter();
        updateEmptyText();
    });
    // Rows filtered in or out (also when the list sorts and filters again after an update): the empty text follows.
    connect(m_filter, &QAbstractItemModel::layoutChanged, this, [this] { updateEmptyText(); });
    connect(m_filter, &QAbstractItemModel::modelReset, this, [this] { updateEmptyText(); });
    connect(m_filter, &QAbstractItemModel::rowsInserted, this, [this] { updateEmptyText(); });
    connect(m_filter, &QAbstractItemModel::rowsRemoved, this, [this] { updateEmptyText(); });
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TorrentsPage::updateButtons);
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex at = m_table->indexAt(pos);
        if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
            m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (selectedHashes().isEmpty()) return;
        QMenu m(this);
        m.setToolTipsVisible(true);
        const QString off = m_engine == m_lt ? QStringLiteral("Start the engine first.") : QStringLiteral("Connect to qBittorrent first.");
        menus::setAvailable(m.addAction(QStringLiteral("Pause"), this, [this] { act(QStringLiteral("pause")); }), m_pauseBtn->isEnabled(),
                            m_connected ? QStringLiteral("Already paused.") : off);
        menus::setAvailable(m.addAction(QStringLiteral("Resume"), this, [this] { act(QStringLiteral("resume")); }), m_resumeBtn->isEnabled(),
                            m_connected ? QStringLiteral("Not paused.") : off);
        m.addSeparator();
        menus::setAvailable(m.addAction(QStringLiteral("Open in Staging"), this, [this] { m_stagingBtn->click(); }), m_stagingBtn->isEnabled(),
                            m_connected ? QStringLiteral("Choose one torrent first.") : off);
        m.addSeparator();
        // The Tools menu's own Remove… (its Delete key shown, and changeable with a right-click).
        m.addAction(m_removeAct);
        menus::setAvailable(m_removeAct, m_removeBtn->isEnabled(), off);
        m.exec(m_table->viewport()->mapToGlobal(pos));
        menus::setAvailable(m_removeAct, true, QString());
    });

    lay->addWidget(m_cards->make(kSearch, &b), 3);
    buildSearch(b);

    lay->addWidget(m_cards->make(kActivity, &b), 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);
    lay->addStretch(0);
    return col;
}

// ---------------------------------------------------------------------------------------------------------------
// Search (qBittorrent's search plugins)

void SearchModel::clear()
{
    beginResetModel();
    m_list.clear();
    endResetModel();
}

void SearchModel::add(const QList<core::search::Result>& r)
{
    if (r.isEmpty()) return;
    beginInsertRows({}, int(m_list.size()), int(m_list.size() + r.size() - 1));
    m_list += r;
    endInsertRows();
}

int SearchModel::sites() const
{
    QSet<QString> s;
    for (const core::search::Result& r : m_list) s << r.site;
    return int(s.size());
}

int SearchModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_list.size()); }
int SearchModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant SearchModel::data(const QModelIndex& index, int role) const
{
    const core::search::Result* r = at(index.row());
    if (!r) return {};
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case Name: return r->name;
        case Size: return r->bytes >= 0 ? core::fmt::size(r->bytes) : QString();
        case Seeds: return r->seeds >= 0 ? QLocale::system().toString(r->seeds) : QString();
        case Leech: return r->leech >= 0 ? QLocale::system().toString(r->leech) : QString();
        case Site: return core::search::siteName(r->site);
        case Published: return r->published.isValid() ? QLocale::system().toString(r->published.date(), QLocale::ShortFormat) : QString();
        }
    }
    if (role == Qt::ToolTipRole && index.column() == Name) return r->name;
    if (role == Qt::TextAlignmentRole)
        return int((index.column() == Size || index.column() == Seeds || index.column() == Leech ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role == SortRole) {
        switch (index.column()) {
        case Name: return r->name.toLower();
        case Size: return r->bytes;
        case Seeds: return r->seeds;
        case Leech: return r->leech;
        case Site: return core::search::siteName(r->site);
        case Published: return r->published;
        }
    }
    return {};
}

QVariant SearchModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal) return {};
    if (role == Qt::DisplayRole) {
        switch (section) {
        case Name: return QStringLiteral("Name");
        case Size: return QStringLiteral("Size");
        case Seeds: return QStringLiteral("Seeds");
        case Leech: return QStringLiteral("Leechers");
        case Site: return QStringLiteral("Site");
        case Published: return QStringLiteral("Published");
        }
    }
    if (role == Qt::TextAlignmentRole)
        return int((section == Size || section == Seeds || section == Leech ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    // The first click: the most seeded, largest and newest first; names and sites A to Z.
    if (role == Qt::InitialSortOrderRole) return int(section == Name || section == Site ? Qt::AscendingOrder : Qt::DescendingOrder);
    return {};
}

void TorrentsPage::buildSearch(QVBoxLayout* b)
{
    m_searcher = new TorrentSearcher(this);
    auto* bar = new QHBoxLayout;
    m_query = new QLineEdit;
    m_query->setPlaceholderText(QStringLiteral("Search Torrent Sites"));
    m_query->setClearButtonEnabled(true);
    m_query->setToolTip(QStringLiteral("Searches with qBittorrent's search plugins (through qBittorrent when it's connected, "
                                       "otherwise here with Python). Enter starts it."));
    m_category = new QComboBox;
    for (const QString& c : core::search::categories()) m_category->addItem(core::search::categoryName(c), c);
    m_plugin = new QComboBox;
    m_plugin->addItem(QStringLiteral("All Plugins"), QStringLiteral("all"));
    m_plugin->setToolTip(QStringLiteral("The search plugins: add or update them in qBittorrent (Search tab, Search plugins…)."));
    m_searchBtn = new QPushButton(QStringLiteral("Search"));
    bar->addWidget(m_query, 1);
    bar->addWidget(m_category);
    bar->addWidget(m_plugin);
    bar->addWidget(m_searchBtn);
    b->addLayout(bar);
    m_searchModel = new SearchModel(this);
    m_searchSort = new QSortFilterProxyModel(this);
    m_searchSort->setSourceModel(m_searchModel);
    m_searchSort->setSortRole(SearchModel::SortRole);
    m_results = new ListTable;
    m_results->setModel(m_searchSort);
    m_results->setTextElideMode(Qt::ElideMiddle);
    m_results->setContextMenuPolicy(Qt::CustomContextMenu);
    m_results->setMinimumHeight(140);
    m_results->setColumns({QStringLiteral("torrent_search"), {0, 85, 70, 80, 140, 100}, SearchModel::Name, 220, 50, SearchModel::Seeds,
                           Qt::DescendingOrder},
                          &m_s.torrentSearchTableState, &m_s.tablesKeepWidths);
    connect(m_results, &ListTable::columnsChanged, this, &TorrentsPage::saveSettingsSoon);
    b->addWidget(m_results, 1);
    m_searchNote = new QLabel(QStringLiteral("Double-click a result (or Enter) to download it with the engine in use."));
    m_searchNote->setObjectName(QStringLiteral("muted"));
    m_searchNote->setWordWrap(true);
    b->addWidget(m_searchNote);

    connect(m_query, &QLineEdit::returnPressed, this, [this] { search(m_query->text()); });
    connect(m_searchBtn, &QPushButton::clicked, this, [this] {
        if (m_searcher->running()) stopSearch();
        else search(m_query->text());
    });
    connect(m_searcher, &TorrentSearcher::found, this, [this](const QList<core::search::Result>& r) {
        m_searchModel->add(r);
        m_searchNote->setText(QStringLiteral("%1 so far, from %2…").arg(core::fmt::countOf(m_searchModel->rowCount(), QStringLiteral("result"), QStringLiteral("results")),
                                                                      core::fmt::countOf(m_searchModel->sites(), QStringLiteral("site"), QStringLiteral("sites"))));
    });
    connect(m_searcher, &TorrentSearcher::finished, this, [this](int total, const QString& problem) {
        m_searchBtn->setText(QStringLiteral("Search"));
        if (!problem.isEmpty()) {
            m_searchNote->setText(problem);
            log(QStringLiteral("Search: %1").arg(problem));
        } else {
            m_searchNote->setText(total == 0 ? QStringLiteral("Nothing found.")
                                             : QStringLiteral("%1 from %2. Double-click one (or Enter) to download it.")
                                                   .arg(core::fmt::countOf(total, QStringLiteral("result"), QStringLiteral("results")),
                                                        core::fmt::countOf(m_searchModel->sites(), QStringLiteral("site"), QStringLiteral("sites"))));
        }
        m_results->resortNow();
        emit searchFinished(total);
    });
    connect(m_results, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& i) { addSearchResult(m_searchSort->mapToSource(i).row()); });
    m_results->installEventFilter(this);
    connect(m_results, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex at = m_results->indexAt(pos);
        if (!at.isValid()) return;
        const int row = m_searchSort->mapToSource(at).row();
        const core::search::Result* r = m_searchModel->at(row);
        if (!r) return;
        QMenu m(this);
        m.setToolTipsVisible(true);
        menus::setAvailable(m.addAction(QStringLiteral("Download"), this, [this, row] { addSearchResult(row); }), m_connected,
                            m_engine == m_lt ? QStringLiteral("Start the engine first.") : QStringLiteral("Connect to qBittorrent first."));
        const QString link = r->link, page = r->page;
        m.addAction(QStringLiteral("Copy Link"), this, [link] { QApplication::clipboard()->setText(link); });
        menus::setAvailable(m.addAction(QStringLiteral("Open Its Page"), this, [page] { QDesktopServices::openUrl(QUrl(page)); }), !page.isEmpty(),
                            QStringLiteral("The site gave no page for it."));
        m.exec(m_results->viewport()->mapToGlobal(pos));
    });
}

void TorrentsPage::fillPlugins()
{
    m_pluginsAsked = true;
    m_searcher->setQbt(m_engine == m_qbt && m_connected ? m_qbt : nullptr);
    QPointer<TorrentsPage> self(this);
    m_searcher->plugins([self](const QList<core::search::Plugin>& list, const QString& error) {
        if (!self) return;
        const QString keep = self->m_plugin->currentData().toString();
        self->m_plugin->clear();
        self->m_plugin->addItem(QStringLiteral("All Plugins"), QStringLiteral("all"));
        for (const core::search::Plugin& p : list)
            if (p.enabled) self->m_plugin->addItem(p.fullName, p.name);
        self->m_plugin->setCurrentIndex(qMax(0, self->m_plugin->findData(keep)));
        if (!error.isEmpty()) self->m_searchNote->setText(error);
    });
}

void TorrentsPage::search(const QString& query)
{
    if (query.trimmed().isEmpty()) return;
    m_searcher->setQbt(m_engine == m_qbt && m_connected ? m_qbt : nullptr);
    m_searchModel->clear();
    m_searchBtn->setText(QStringLiteral("Stop"));
    m_searchNote->setText(m_searcher->viaQbt() ? QStringLiteral("Searching with qBittorrent…") : QStringLiteral("Searching…"));
    log(QStringLiteral("Searching for \"%1\" (%2, %3)…").arg(query.trimmed(), m_category->currentText(), m_plugin->currentText()));
    m_searcher->start(query, m_category->currentData().toString(), m_plugin->currentData().toString());
}

void TorrentsPage::stopSearch() { m_searcher->stop(); }

void TorrentsPage::showSearchSampleForScreenshot()
{
    // Public-domain and open films, as a search would list them (the numbers are made up).
    m_query->setText(QStringLiteral("night of the living dead 1968"));
    m_category->setCurrentIndex(m_category->findData(QStringLiteral("movies")));
    QList<core::search::Result> r;
    auto add = [&](const QString& name, qint64 mb, int seeds, int leech, const QString& site, int year, int month) {
        core::search::Result x;
        x.name = name;
        x.bytes = mb * 1024 * 1024;
        x.seeds = seeds;
        x.leech = leech;
        x.site = site;
        x.link = QStringLiteral("magnet:?xt=urn:btih:sample");
        x.published = QDateTime(QDate(year, month, 12), QTime(12, 0));
        r << x;
    };
    add(QStringLiteral("Night of the Living Dead (1968) 1080p Remastered"), 1536, 189, 12, QStringLiteral("https://torrents-csv.com"), 2023, 10);
    add(QStringLiteral("Night of the Living Dead 1968 720p BluRay"), 1638, 26, 3, QStringLiteral("https://www.limetorrents.lol"), 2021, 4);
    add(QStringLiteral("Night of the Living Dead (1968) Public Domain"), 790, 32, 1, QStringLiteral("https://solidtorrents.to"), 2019, 8);
    add(QStringLiteral("Night of the Living Dead (1968) Criterion 1080p"), 5939, 27, 4, QStringLiteral("https://torrents-csv.com"), 2024, 2);
    add(QStringLiteral("Night of the Living Dead 1968 Colorized"), 1126, 9, 0, QStringLiteral("https://www.torlock.com"), 2018, 11);
    m_searchModel->clear();
    m_searchModel->add(r);
    m_results->resortNow();
    m_searchNote->setText(QStringLiteral("5 results from 4 sites. Double-click one (or Enter) to download it."));
}

void TorrentsPage::addSearchResult(int row)
{
    const core::search::Result* r = m_searchModel->at(row);
    if (!r) return;
    if (!m_connected) {
        log(m_engine == m_lt ? QStringLiteral("Start the built-in engine first (Engine card), then double-click the result again.")
                             : QStringLiteral("Connect to qBittorrent first (Engine card), then double-click the result again."));
        return;
    }
    const QString name = r->name;
    m_engine->addUrls({r->link}, m_saveTo->currentData().toString(), [this, name](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Added \"%1\".").arg(name) : QStringLiteral("Couldn't add \"%1\": %2").arg(name, error));
        refresh();
    });
}

QWidget* TorrentsPage::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(10);
    m_stagingBtn = new QPushButton(QStringLiteral("Open in Staging"));
    m_stagingBtn->setToolTip(QStringLiteral("Shows the chosen torrent's folder on the Staging page, to name it for Jellyfin."));
    h->addWidget(m_stagingBtn);
    h->addStretch();
    m_pauseBtn = new QPushButton(QStringLiteral("Pause"));
    m_resumeBtn = new QPushButton(QStringLiteral("Resume"));
    m_removeBtn = new QPushButton(QStringLiteral("Remove…"));
    h->addWidget(m_pauseBtn);
    h->addWidget(m_resumeBtn);
    h->addWidget(m_removeBtn);
    connect(m_pauseBtn, &QPushButton::clicked, this, [this] { act(QStringLiteral("pause")); });
    connect(m_resumeBtn, &QPushButton::clicked, this, [this] { act(QStringLiteral("resume")); });
    connect(m_removeBtn, &QPushButton::clicked, this, &TorrentsPage::removeSelected);
    connect(m_stagingBtn, &QPushButton::clicked, this, [this] {
        const QList<QbtTorrent> sel = selectedTorrents();
        if (!sel.isEmpty()) emit openInStaging(sel.first().savePath);
    });
    return bar;
}

void TorrentsPage::buildMenu()
{
    m_menu = new QMenu(QStringLiteral("&Torrents"), this);
    m_menu->addAction(QStringLiteral("&Connect"), this, [this] { m_connectBtn->click(); });   // its text follows the button's
    m_menu->addAction(QStringLiteral("&Refresh"), this, &TorrentsPage::refresh)->setShortcut(QKeySequence(Qt::Key_F5));
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("&Pause"), this, [this] { act(QStringLiteral("pause")); });
    m_menu->addAction(QStringLiteral("R&esume"), this, [this] { act(QStringLiteral("resume")); });
    m_removeAct = m_menu->addAction(QStringLiteral("Re&move…"), this, &TorrentsPage::removeSelected);
    // Delete removes the chosen torrents while the list has the focus.
    m_removeAct->setShortcut(QKeySequence(Qt::Key_Delete));
    m_removeAct->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_table->addAction(m_removeAct);
    m_menu->addAction(QStringLiteral("Open in &Staging"), this, [this] { m_stagingBtn->click(); });
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("Add .torrent &File…"), this, &TorrentsPage::addFile);
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        const QList<QAction*> a = m_menu->actions();
        const QString off = m_engine == m_lt ? QStringLiteral("Start the engine first.") : QStringLiteral("Connect to qBittorrent first.");
        a.at(0)->setText(QLatin1Char('&') + m_connectBtn->text());
        menus::setAvailable(a.at(0), !m_connecting, m_engine == m_lt ? QStringLiteral("The engine is starting.") : QStringLiteral("Connecting now."));
        menus::setAvailable(a.at(1), m_connected, off);
        const QList<QbtTorrent> sel = selectedTorrents();
        const QString none = QStringLiteral("Choose torrents in the list first.");
        menus::setAvailable(a.at(3), m_pauseBtn->isEnabled(), !m_connected ? off : sel.isEmpty() ? none : QStringLiteral("Already paused."));
        menus::setAvailable(a.at(4), m_resumeBtn->isEnabled(), !m_connected ? off : sel.isEmpty() ? none : QStringLiteral("Not paused."));
        menus::setAvailable(m_removeAct, m_removeBtn->isEnabled(), !m_connected ? off : none);
        menus::setAvailable(a.at(6), m_stagingBtn->isEnabled(), !m_connected ? off : QStringLiteral("Choose one torrent first."));
        menus::setAvailable(a.at(8), m_connected, off);
    });
}

void TorrentsPage::unitsChanged()
{
    Page::unitsChanged();
    refresh();   // the totals line too (only while connected)
}

QString TorrentsPage::engineKey() const { return m_engine == m_lt ? QStringLiteral("builtin") : QStringLiteral("qbittorrent"); }

QString TorrentsPage::who() const { return m_engine == m_lt ? QStringLiteral("The built-in engine") : QStringLiteral("qBittorrent"); }

void TorrentsPage::setEngine(const QString& key)
{
    TorrentEngine* want = key == QLatin1String("builtin") ? static_cast<TorrentEngine*>(m_lt) : m_qbt;
    if (want != m_engine) {
        if (m_connected || m_connecting) disconnectEngine();
        m_engine = want;
        log(QStringLiteral("Engine: %1.").arg(want == m_lt ? QStringLiteral("the built-in one") : QStringLiteral("qBittorrent's Web UI")));
    }
    if (m_s.torrentEngine != engineKey()) {
        m_s.torrentEngine = engineKey();
        saveSettingsSoon();
    }
    m_engineCombo->setCurrentIndex(m_engineCombo->findData(engineKey()));
    m_qbtBox->setVisible(m_engine == m_qbt);
    m_ltBox->setVisible(m_engine == m_lt);
    if (m_pluginsAsked && m_searcher->viaQbt() != (m_engine == m_qbt && m_connected)) fillPlugins();
    if (!m_connected && !m_connecting) m_status->setText(m_engine == m_lt ? QStringLiteral("Stopped.") : QStringLiteral("Not connected."));
    updateButtons();
}

void TorrentsPage::startIfChosen() { connectEngine(); }

void TorrentsPage::applyBuiltinOptions()
{
    m_s.torrentPort = m_port->specialValueText().isEmpty() ? m_port->value() : m_s.torrentPort;
    m_s.torrentDownKiB = m_downLimit->value();
    m_s.torrentUpKiB = m_upLimit->value();
    saveSettingsSoon();
    BuiltinOptions o;
    o.stateFolder = m_stateFolder.isEmpty() ? appdata::folder() + QStringLiteral("/torrents") : m_stateFolder;
    // A torrent without a chosen folder goes where qBittorrent puts them, so Staging finds it the same way.
    const QStringList qf = StagingPage::qbittorrentFolders();
    o.defaultSave = qf.isEmpty() ? QString() : qf.first();
    o.port = m_s.torrentPort;
    o.downKiB = m_s.torrentDownKiB;
    o.upKiB = m_s.torrentUpKiB;
    o.vpnOnly = m_s.torrentVpnOnly;
    o.loopbackOnly = m_loopbackOnly;
    m_lt->setOptions(o);
}

void TorrentsPage::connectEngine()
{
    if (m_connecting || m_connected) return;
    if (m_engine == m_qbt) {
        m_s.qbtUrl = m_url->text().trimmed();
        m_s.qbtUser = m_user->text().trimmed();
        saveSettingsSoon();
        const QString pw = m_password->text();
        if (pw != secrets::load(kSecret)) {
            if (pw.isEmpty()) secrets::remove(kSecret);
            else secrets::save(kSecret, pw);
        }
        m_qbt->setServer(m_s.qbtUrl, m_s.qbtUser, pw);
    } else {
        if (m_s.torrentPort <= 0 && !m_loopbackOnly) {
            // One port, kept from now on, so peers and the router find this PC at the same place every time.
            m_s.torrentPort = BuiltinTorrents::freePort();   // free for TCP and UDP, outside ports Windows keeps
            if (m_s.torrentPort <= 0) m_s.torrentPort = int(QRandomGenerator::global()->bounded(20000, 49152));
            const QSignalBlocker block(m_port);
            m_port->setSpecialValueText(QString());
            m_port->setValue(m_s.torrentPort);
        }
        applyBuiltinOptions();
    }
    TorrentEngine* engine = m_engine;
    m_connecting = true;
    m_status->setText(engine == m_lt ? QStringLiteral("Starting…") : QStringLiteral("Connecting…"));
    updateButtons();
    engine->start([this, engine](bool ok, const QString& error) {
        if (engine != m_engine) return;   // the engine was switched meanwhile
        m_connecting = false;
        if (!ok) {
            m_status->setText(error);
            log(engine == m_lt ? QStringLiteral("The built-in engine didn't start: %1").arg(error)
                               : QStringLiteral("Couldn't connect to qBittorrent: %1").arg(error));
            updateButtons();
            return;
        }
        m_connected = true;
        if (engine == m_lt) {
            m_status->setText(m_lt->statusLine());
            log(QStringLiteral("The built-in engine started (libtorrent %1).").arg(BuiltinTorrents::libraryVersion()));
        } else {
            m_status->setText(QStringLiteral("Connected to %1.").arg(m_qbt->name()));
            log(m_status->text());
        }
        engine->defaultSavePath([this](const QString& p) {
            if (p.isEmpty()) return;
            m_defaultSave = QDir::cleanPath(QDir::fromNativeSeparators(p));
            m_saveTo->setItemText(0, QStringLiteral("Default Folder (%1)").arg(QDir::toNativeSeparators(m_defaultSave)));
        });
        refresh();
        if (isVisible()) m_poll.start();
        updateButtons();
        if (m_pluginsAsked) fillPlugins();   // qBittorrent's own plugins now (its search runs the searches)
    });
}

void TorrentsPage::disconnectEngine()
{
    const bool wasBuiltin = m_engine == m_lt && (m_connected || m_connecting);
    m_connected = m_connecting = false;
    m_poll.stop();
    m_engine->stop();
    m_last.clear();
    m_model->setTorrents({});
    m_summary->clear();
    m_saveTo->setItemText(0, QStringLiteral("Default Folder"));
    m_status->setText(m_engine == m_lt ? QStringLiteral("Stopped.") : QStringLiteral("Not connected."));
    if (wasBuiltin) log(QStringLiteral("The built-in engine stopped; its torrents carry on when it starts again."));
    updateButtons();
    if (m_pluginsAsked) fillPlugins();   // the plugins run here again
    emit badgeChanged();
}

void TorrentsPage::chooseSaveFolder()
{
    const QString start = m_saveTo->currentData().toString().isEmpty() ? m_defaultSave : m_saveTo->currentData().toString();
    const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Save Torrents To"), start, filedialogs::options(QFileDialog::ShowDirsOnly));
    if (f.isEmpty()) return;
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(f));
    if (m_saveTo->findData(clean) < 0) m_saveTo->addItem(QDir::toNativeSeparators(clean), clean);
    m_saveTo->setCurrentIndex(m_saveTo->findData(clean));
    m_s.torrentSaveTo = clean;
    saveSettingsSoon();
}

void TorrentsPage::refresh()
{
    if (!m_connected) return;
    m_engine->torrents([this](bool ok, const QList<QbtTorrent>& list, const QString& error) {
        if (!ok) {
            m_connected = false;
            m_poll.stop();
            m_status->setText(QStringLiteral("Lost the connection: %1").arg(error));
            log(m_status->text());
            updateButtons();
            return;
        }
        // Torrents that finished since the last look.
        for (const QbtTorrent& t : list)
            for (const QbtTorrent& o : std::as_const(m_last))
                if (o.hash == t.hash && !o.isDone() && t.isDone()) log(QStringLiteral("Finished: %1. Open in Staging names it for Jellyfin.").arg(t.name));
        m_last = list;
        m_model->setTorrents(list);
        qint64 down = 0, up = 0;
        int active = 0;
        for (const QbtTorrent& t : list) {
            down += t.dlSpeed;
            up += t.upSpeed;
            active += !t.isDone() && !t.isPaused();
        }
        m_summary->setText(QStringLiteral("%1 · %2 downloading · ↓ %3 · ↑ %4")
                               .arg(core::fmt::countOf(list.size(), QStringLiteral("torrent"), QStringLiteral("torrents")), core::fmt::count(active),
                                    core::fmt::speed(double(down)), core::fmt::speed(double(up))));
        updateButtons();
        emit badgeChanged();
        emit refreshed();
    });
}

QStringList TorrentsPage::selectedHashes() const
{
    QStringList h;
    for (const QbtTorrent& t : selectedTorrents()) h << t.hash;
    return h;
}

QList<QbtTorrent> TorrentsPage::selectedTorrents() const
{
    QList<QbtTorrent> out;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows())
        if (const QbtTorrent* t = m_model->at(m_filter->mapToSource(i).row())) out << *t;
    return out;
}

void TorrentsPage::act(const QString& what)
{
    const QStringList h = selectedHashes();
    if (h.isEmpty() || !m_connected) return;
    auto done = [this, what, n = h.size()](bool ok, const QString& error) {
        log(ok ? QStringLiteral("%1: %2.").arg(what == QLatin1String("pause") ? QStringLiteral("Paused") : QStringLiteral("Resumed"),
                                               core::fmt::countOf(n, QStringLiteral("torrent"), QStringLiteral("torrents")))
               : QStringLiteral("%1 didn't do it: %2").arg(who(), error));
        refresh();
    };
    if (what == QLatin1String("pause")) m_engine->pause(h, done);
    else m_engine->resume(h, done);
}

void TorrentsPage::removeSelected()
{
    const QList<QbtTorrent> sel = selectedTorrents();
    if (sel.isEmpty() || !m_connected) return;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Remove"),
                    sel.size() == 1 ? QStringLiteral("Remove %1 from the list?").arg(sel.first().name)
                                    : QStringLiteral("Remove these %1 from the list?").arg(core::fmt::countOf(sel.size(), QStringLiteral("torrent"), QStringLiteral("torrents"))),
                    QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("It stops seeding. The downloaded files stay where they are unless the box below is ticked."));
    auto* alsoFiles = new QCheckBox(QStringLiteral("Also Delete the Downloaded Files"));
    box.setCheckBox(alsoFiles);
    QPushButton* yes = box.addButton(QStringLiteral("Remove"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != yes) return;
    const bool files = alsoFiles->isChecked();
    QStringList h;
    for (const QbtTorrent& t : sel) h << t.hash;
    m_engine->remove(h, files, [this, n = sel.size(), files](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Removed %1%2.").arg(core::fmt::countOf(n, QStringLiteral("torrent"), QStringLiteral("torrents")),
                                                     files ? QStringLiteral(" and their files") : QStringLiteral(" (the files stay)"))
               : QStringLiteral("%1 didn't remove it: %2").arg(who(), error));
        refresh();
    });
}

void TorrentsPage::addLink()
{
    const QString link = m_link->text().trimmed();
    if (link.isEmpty() || !m_connected) return;
    if (!link.startsWith(QLatin1String("magnet:"), Qt::CaseInsensitive) && !link.startsWith(QLatin1String("http"), Qt::CaseInsensitive)) {
        log(QStringLiteral("That isn't a magnet link or a link to a .torrent file."));
        return;
    }
    m_engine->addUrls({link}, m_saveTo->currentData().toString(), [this](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Added.") : error);
        if (ok) m_link->clear();
        refresh();
    });
}

void TorrentsPage::addFile()
{
    if (!m_connected) return;
    const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Add .torrent File"), QDir::homePath(), QStringLiteral("Torrent Files (*.torrent)"),
                                                   nullptr, filedialogs::options());
    if (f.isEmpty()) return;
    m_engine->addFile(f, m_saveTo->currentData().toString(), [this, f](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Added %1.").arg(QFileInfo(f).fileName()) : error);
        refresh();
    });
}

void TorrentsPage::updateButtons()
{
    const QList<QbtTorrent> sel = selectedTorrents();
    int paused = 0;
    for (const QbtTorrent& t : sel) paused += t.isPaused();
    const bool builtin = m_engine == m_lt;
    if (builtin) m_connectBtn->setText(m_connected ? QStringLiteral("Stop Engine") : m_connecting ? QStringLiteral("Starting…") : QStringLiteral("Start Engine"));
    else m_connectBtn->setText(m_connected ? QStringLiteral("Disconnect") : m_connecting ? QStringLiteral("Connecting…") : QStringLiteral("Connect"));
    m_connectBtn->setEnabled(!m_connecting);
    m_pauseBtn->setEnabled(m_connected && paused < sel.size());
    m_resumeBtn->setEnabled(m_connected && paused > 0);
    m_removeBtn->setEnabled(m_connected && !sel.isEmpty());
    m_stagingBtn->setEnabled(m_connected && sel.size() == 1);
    updateEmptyText();
    emit statusChanged();
}

void TorrentsPage::updateEmptyText()
{
    if (!m_emptyText) return;
    const bool builtin = m_engine == m_lt;
    QString text;
    if (!m_connected) text = builtin ? QStringLiteral("The Built-In Engine Is Stopped") : QStringLiteral("Not Connected to qBittorrent");
    else if (m_model->rowCount() == 0) text = builtin ? QStringLiteral("No Torrents Yet") : QStringLiteral("No Torrents in qBittorrent");
    else if (m_filter->rowCount() == 0) text = QStringLiteral("No Torrents Match the Filters");
    m_emptyText->setText(text);
    m_emptyText->setVisible(!text.isEmpty());
    m_emptyText->setGeometry(m_table->viewport()->rect());
}

QString TorrentsPage::badge() const
{
    int active = 0;
    for (const QbtTorrent& t : m_last) active += !t.isDone() && !t.isPaused();
    return active > 0 ? QStringLiteral("↓ %1").arg(active) : QString();
}

QString TorrentsPage::statusText() const
{
    const bool builtin = m_engine == m_lt;
    if (m_connecting) return builtin ? QStringLiteral("● Starting") : QStringLiteral("● Connecting");
    if (!m_connected) return builtin ? QStringLiteral("● Engine Stopped") : QStringLiteral("● Not Connected");
    if (builtin && m_lt->waitingForVpn()) return QStringLiteral("● Waiting for the VPN");
    if (builtin) return m_s.torrentVpnOnly ? QStringLiteral("● Built-In Engine, Through the VPN") : QStringLiteral("● Built-In Engine");
    return QStringLiteral("● %1").arg(m_qbt->name());
}

QString TorrentsPage::statusTone() const
{
    if (m_connected && m_engine == m_lt && m_lt->waitingForVpn()) return QStringLiteral("warn");
    return m_connected ? QStringLiteral("ok") : QStringLiteral("idle");
}

void TorrentsPage::applyLook()
{
    const themes::Theme& t = themes::forChoice(m_s.theme);
    if (auto* d = dynamic_cast<ProgressDelegate*>(m_table->itemDelegateForColumn(TorrentModel::Progress))) {
        d->accent = QColor(t.c(QStringLiteral("accent")));
        d->track = QColor(t.c(QStringLiteral("track")));
    }
    m_table->viewport()->update();
}

void TorrentsPage::showEvent(QShowEvent* e)
{
    Page::showEvent(e);
    if (m_connected) {
        refresh();
        m_poll.start();
    }
    if (!m_pluginsAsked) fillPlugins();   // the first time the page is seen (Python isn't started at the app's start)
}

bool TorrentsPage::eventFilter(QObject* watched, QEvent* e)
{
    if (m_table && watched == m_table->viewport() && e->type() == QEvent::Resize) m_emptyText->setGeometry(m_table->viewport()->rect());
    // Enter on a search result: download it.
    if (watched == m_results && e->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(e)->key();
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && m_results->currentIndex().isValid()) {
            addSearchResult(m_searchSort->mapToSource(m_results->currentIndex()).row());
            return true;
        }
    }
    return Page::eventFilter(watched, e);
}

void TorrentsPage::hideEvent(QHideEvent* e)
{
    Page::hideEvent(e);
    m_poll.stop();   // no polling while another page is shown
}

void TorrentsPage::setCardsLocked(bool locked) { m_cards->setLocked(locked); }
void TorrentsPage::setActivityShown(bool shown) { m_cards->setOpen(kActivity, shown); }
bool TorrentsPage::activityShown() const { return m_cards->isOpen(kActivity); }
void TorrentsPage::resetView()
{
    m_cards->resetView();
    m_filterCombo->setCurrentIndex(qMax(0, m_filterCombo->findData(m_s.torrentsShow)));
    m_table->resetColumns();   // widths, order and sort as at the start; Name fills the list again
}
void TorrentsPage::focusSearch() { m_search->setFocus(); m_search->selectAll(); }
void TorrentsPage::selectAll() { m_table->selectAll(); }
void TorrentsPage::saveState() { m_s.torrentsTableState = m_table->horizontalHeader()->saveState(); }

void TorrentsPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void TorrentsPage::saveSettingsSoon() { m_saveTimer.start(); }
