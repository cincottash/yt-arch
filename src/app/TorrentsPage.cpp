#include "TorrentsPage.h"

#include "AppData.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "Net.h"
#include "QbtClient.h"
#include "StagingPage.h"
#include "Themes.h"
#include "core/Format.h"

#include <QCheckBox>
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
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTime>
#include <QVBoxLayout>

using core::QbtTorrent;

namespace {
const QString kQbt = QStringLiteral("QBITTORRENT");
const QString kAdd = QStringLiteral("ADD TORRENT");
const QString kList = QStringLiteral("TORRENTS");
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

// The Done column as a bar with its number.
class ProgressDelegate : public QStyledItemDelegate {
public:
    QColor accent, track;
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        QStyleOptionViewItem opt = o;
        initStyleOption(&opt, i);
        const QString text = opt.text;
        opt.text.clear();
        QStyledItemDelegate::paint(p, opt, i);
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
        case Eta: return t->eta;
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
    return {};
}

// ---------------------------------------------------------------------------------------------------------------

TorrentsPage::TorrentsPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    m_qbt = new QbtClient(this);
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
    m_cards->setup(qobject_cast<QVBoxLayout*>(m_leftScroll->widget()->layout()), m_leftScroll->widget(), m_leftScroll, {kQbt, kAdd},
                   &m_s.torrentsLeftCards, qobject_cast<QVBoxLayout*>(right->layout()), right, {kList, kActivity},
                   &m_s.torrentsRightCards, {kList, kActivity});
    applyLook();
    updateButtons();
}

TorrentsPage::~TorrentsPage() = default;

QWidget* TorrentsPage::buildLeft()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kQbt, &b));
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
    b->addLayout(form);
    m_connectBtn = new QPushButton(QStringLiteral("Connect"));
    m_connectBtn->setObjectName(QStringLiteral("primary"));
    b->addWidget(m_connectBtn);
    m_status = new QLabel(QStringLiteral("Not connected."));
    m_status->setWordWrap(true);
    b->addWidget(m_status);
    auto* note = new QLabel(QStringLiteral("qBittorrent shows its torrents to this app through its Web UI. In qBittorrent: "
                                           "Tools, Options, Web UI: tick Web User Interface, and set a user name and password "
                                           "(or tick Bypass Authentication for Clients on Localhost)."));
    note->setObjectName(QStringLiteral("muted"));
    note->setWordWrap(true);
    b->addWidget(note);
    connect(m_connectBtn, &QPushButton::clicked, this, [this] {
        if (m_connected) {
            m_connected = false;
            m_poll.stop();
            m_model->setTorrents({});
            m_status->setText(QStringLiteral("Not connected."));
            updateButtons();
        } else {
            connectToQbt();
        }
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
    m_saveTo->setToolTip(QStringLiteral("Where qBittorrent saves it. qBittorrent's own folders are listed."));
    for (const QString& f : StagingPage::qbittorrentFolders()) m_saveTo->addItem(QDir::toNativeSeparators(f), f);
    if (m_saveTo->count() == 0) m_saveTo->addItem(QStringLiteral("qBittorrent's Default Folder"), QString());
    form2->addRow(QStringLiteral("Save To"), m_saveTo);
    b->addLayout(form2);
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
    m_table = new QTableView;
    m_table->setModel(m_filter);
    m_table->setItemDelegateForColumn(TorrentModel::Progress, new ProgressDelegate(m_table));
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(TorrentModel::Name, Qt::AscendingOrder);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(30);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setTextElideMode(Qt::ElideMiddle);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setMinimumHeight(170);
    QHeaderView* hh = m_table->horizontalHeader();
    hh->setSectionResizeMode(QHeaderView::Interactive);
    hh->setStretchLastSection(false);
    hh->setMinimumSectionSize(50);
    hh->resizeSection(TorrentModel::Size, 80);
    hh->resizeSection(TorrentModel::Progress, 130);
    hh->resizeSection(TorrentModel::Down, 85);
    hh->resizeSection(TorrentModel::Up, 85);
    hh->resizeSection(TorrentModel::Eta, 90);
    hh->resizeSection(TorrentModel::State, 120);
    hh->resizeSection(TorrentModel::Ratio, 55);
    if (!m_s.torrentsTableState.isEmpty()) hh->restoreState(m_s.torrentsTableState);
    // Name takes what's left of the width when the window or another column changes size.
    auto fit = [this] {
        QHeaderView* h = m_table->horizontalHeader();
        int others = 0;
        for (int i = 1; i < TorrentModel::ColumnCount; ++i) others += h->sectionSize(i);
        const int want = qMax(200, m_table->viewport()->width() - others);
        if (h->sectionSize(TorrentModel::Name) != want) {
            m_fitting = true;
            h->resizeSection(TorrentModel::Name, want);
            m_fitting = false;
        }
    };
    connect(hh, &QHeaderView::sectionResized, this, [this, fit](int section, int, int) {
        if (!m_fitting && section != TorrentModel::Name) fit();
    });
    m_table->viewport()->installEventFilter(this);
    m_fitName = fit;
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
    });
    connect(m_search, &QLineEdit::textChanged, this, [filter](const QString& t) {
        filter->text = t.trimmed();
        filter->refilter();
    });
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &TorrentsPage::updateButtons);
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex at = m_table->indexAt(pos);
        if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
            m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (selectedHashes().isEmpty()) return;
        QMenu m(this);
        m.addAction(QStringLiteral("Pause"), this, [this] { act(QStringLiteral("pause")); });
        m.addAction(QStringLiteral("Resume"), this, [this] { act(QStringLiteral("resume")); });
        m.addSeparator();
        m.addAction(QStringLiteral("Open in Staging"), this, [this] { m_stagingBtn->click(); })->setEnabled(m_stagingBtn->isEnabled());
        m.addSeparator();
        m.addAction(QStringLiteral("Remove…"), this, &TorrentsPage::removeSelected);
        m.exec(m_table->viewport()->mapToGlobal(pos));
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
    m_menu->addAction(QStringLiteral("&Connect"), this, &TorrentsPage::connectToQbt);
    m_menu->addAction(QStringLiteral("&Refresh"), this, &TorrentsPage::refresh)->setShortcut(QKeySequence(Qt::Key_F5));
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("&Pause"), this, [this] { act(QStringLiteral("pause")); });
    m_menu->addAction(QStringLiteral("R&esume"), this, [this] { act(QStringLiteral("resume")); });
    m_menu->addAction(QStringLiteral("Re&move…"), this, &TorrentsPage::removeSelected);
    m_menu->addAction(QStringLiteral("Open in &Staging"), this, [this] { m_stagingBtn->click(); });
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("Add .torrent &File…"), this, &TorrentsPage::addFile);
    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        const QList<QAction*> a = m_menu->actions();
        a.at(0)->setEnabled(!m_connected && !m_connecting);
        a.at(1)->setEnabled(m_connected);
        a.at(3)->setEnabled(m_pauseBtn->isEnabled());
        a.at(4)->setEnabled(m_resumeBtn->isEnabled());
        a.at(5)->setEnabled(m_removeBtn->isEnabled());
        a.at(6)->setEnabled(m_stagingBtn->isEnabled());
        a.at(8)->setEnabled(m_connected);
    });
}

void TorrentsPage::connectToQbt()
{
    if (m_connecting || m_connected) return;
    m_s.qbtUrl = m_url->text().trimmed();
    m_s.qbtUser = m_user->text().trimmed();
    saveSettingsSoon();
    const QString pw = m_password->text();
    if (pw != secrets::load(kSecret)) {
        if (pw.isEmpty()) secrets::remove(kSecret);
        else secrets::save(kSecret, pw);
    }
    m_qbt->setServer(m_s.qbtUrl, m_s.qbtUser, pw);
    m_connecting = true;
    m_status->setText(QStringLiteral("Connecting…"));
    updateButtons();
    m_qbt->signIn([this](bool ok, const QString& error) {
        m_connecting = false;
        if (!ok) {
            m_status->setText(error);
            log(QStringLiteral("Couldn't connect to qBittorrent: %1").arg(error));
            updateButtons();
            return;
        }
        m_connected = true;
        m_status->setText(QStringLiteral("Connected to qBittorrent %1.").arg(m_qbt->version()));
        log(m_status->text());
        m_qbt->defaultSavePath([this](const QString& p) {
            if (p.isEmpty()) return;
            m_defaultSave = QDir::cleanPath(QDir::fromNativeSeparators(p));
            if (m_saveTo->findData(m_defaultSave) < 0) m_saveTo->insertItem(0, QDir::toNativeSeparators(m_defaultSave), m_defaultSave);
        });
        refresh();
        if (isVisible()) m_poll.start();
        updateButtons();
    });
}

void TorrentsPage::refresh()
{
    if (!m_connected) return;
    m_qbt->torrents([this](bool ok, const QList<QbtTorrent>& list, const QString& error) {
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
        m_emptyText->setText(list.isEmpty() ? QStringLiteral("No Torrents in qBittorrent") : QString());
        m_emptyText->setVisible(list.isEmpty());
        m_emptyText->setGeometry(m_table->viewport()->rect());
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
               : QStringLiteral("qBittorrent didn't do it: %1").arg(error));
        refresh();
    };
    if (what == QLatin1String("pause")) m_qbt->pause(h, done);
    else m_qbt->resume(h, done);
}

void TorrentsPage::removeSelected()
{
    const QList<QbtTorrent> sel = selectedTorrents();
    if (sel.isEmpty() || !m_connected) return;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Remove"),
                    sel.size() == 1 ? QStringLiteral("Remove %1 from qBittorrent?").arg(sel.first().name)
                                    : QStringLiteral("Remove these %1 from qBittorrent?").arg(core::fmt::countOf(sel.size(), QStringLiteral("torrent"), QStringLiteral("torrents"))),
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
    m_qbt->remove(h, files, [this, n = sel.size(), files](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Removed %1%2.").arg(core::fmt::countOf(n, QStringLiteral("torrent"), QStringLiteral("torrents")),
                                                     files ? QStringLiteral(" and their files") : QStringLiteral(" (the files stay)"))
               : QStringLiteral("qBittorrent didn't remove it: %1").arg(error));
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
    m_qbt->addUrls({link}, m_saveTo->currentData().toString(), [this](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Added to qBittorrent.") : error);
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
    m_qbt->addFile(f, m_saveTo->currentData().toString(), [this, f](bool ok, const QString& error) {
        log(ok ? QStringLiteral("Added %1 to qBittorrent.").arg(QFileInfo(f).fileName()) : error);
        refresh();
    });
}

void TorrentsPage::updateButtons()
{
    const QList<QbtTorrent> sel = selectedTorrents();
    int paused = 0;
    for (const QbtTorrent& t : sel) paused += t.isPaused();
    m_connectBtn->setText(m_connected ? QStringLiteral("Disconnect") : m_connecting ? QStringLiteral("Connecting…") : QStringLiteral("Connect"));
    m_connectBtn->setEnabled(!m_connecting);
    m_pauseBtn->setEnabled(m_connected && paused < sel.size());
    m_resumeBtn->setEnabled(m_connected && paused > 0);
    m_removeBtn->setEnabled(m_connected && !sel.isEmpty());
    m_stagingBtn->setEnabled(m_connected && sel.size() == 1);
    if (!m_connected) {
        m_emptyText->setText(QStringLiteral("Not Connected to qBittorrent"));
        m_emptyText->setVisible(true);
        m_emptyText->setGeometry(m_table->viewport()->rect());
    }
    emit statusChanged();
}

QString TorrentsPage::badge() const
{
    int active = 0;
    for (const QbtTorrent& t : m_last) active += !t.isDone() && !t.isPaused();
    return active > 0 ? QStringLiteral("↓ %1").arg(active) : QString();
}

QString TorrentsPage::statusText() const
{
    if (m_connecting) return QStringLiteral("● Connecting");
    return m_connected ? QStringLiteral("● qBittorrent %1").arg(m_qbt->version()) : QStringLiteral("● Not Connected");
}

QString TorrentsPage::statusTone() const { return m_connected ? QStringLiteral("ok") : QStringLiteral("idle"); }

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
}

bool TorrentsPage::eventFilter(QObject* watched, QEvent* e)
{
    if (m_table && watched == m_table->viewport() && e->type() == QEvent::Resize) {
        if (m_fitName) m_fitName();
        m_emptyText->setGeometry(m_table->viewport()->rect());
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
void TorrentsPage::resetView() { m_cards->resetView(); }
void TorrentsPage::focusSearch() { m_search->setFocus(); m_search->selectAll(); }
void TorrentsPage::selectAll() { m_table->selectAll(); }
void TorrentsPage::saveState() { m_s.torrentsTableState = m_table->horizontalHeader()->saveState(); }

void TorrentsPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void TorrentsPage::saveSettingsSoon() { m_saveTimer.start(); }
