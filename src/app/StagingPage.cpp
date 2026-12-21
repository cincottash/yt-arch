#include "StagingPage.h"

#include "AppData.h"
#include "CardMover.h"
#include "FileDialogs.h"
#include "MenuHelp.h"
#include "Themes.h"
#include "core/Format.h"
#include "core/Imdb.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QRegularExpression>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTableView>
#include <QThread>
#include <QTime>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

using core::MediaMatch;
using core::Release;

namespace {

const QString kFolder = QStringLiteral("STAGING FOLDER");
const QString kNaming = QStringLiteral("NAMING");
const QString kImdb = QStringLiteral("IMDB TITLES");
const QString kFiles = QStringLiteral("FILES");
const QString kActivity = QStringLiteral("ACTIVITY");

QString showKey(const QString& title, int year) { return core::ImdbIndex::key(title) + QLatin1Char('|') + QString::number(year); }

QString matchText(const MediaMatch& m)
{
    if (!m.isValid()) return {};
    QString t = m.title;
    if (m.year > 0) t += QStringLiteral(" (%1)").arg(m.year);
    return t;
}

// The worker's part: read the folder, then match each file (by hand first, then IMDb, then its own name).
QList<StagingRow> scanAndMatch(const QString& folder, const QString& db, const QHash<QString, MediaMatch>& byFile,
                               const QHash<QString, MediaMatch>& byShow, const QSet<QString>& leftOut, const std::atomic_bool* stop)
{
    QList<StagingRow> rows;
    const QList<core::StagedFile> files = core::scanStaging(folder, stop);
    core::ImdbIndex idx(db);
    QHash<QString, MediaMatch> shows;   // one look-up per show
    for (const core::StagedFile& f : files) {
        if (stop && *stop) return {};
        StagingRow r;
        r.file = f;
        r.included = !leftOut.contains(f.path);
        const Release& rel = f.release;
        if (byFile.contains(f.path)) {
            r.match = byFile.value(f.path);
            r.source = StagingRow::ByHand;
        } else if (rel.kind == Release::Episode && !rel.title.isEmpty()) {
            const QString k = showKey(rel.title, rel.year);
            if (byShow.contains(k)) {
                r.match = byShow.value(k);
                r.source = StagingRow::ByHand;
            } else {
                if (!shows.contains(k)) {
                    MediaMatch m;
                    const QList<core::ImdbTitle> found = idx.find(rel.title, rel.year, Release::Episode, 1);
                    if (!found.isEmpty()) {
                        m = {Release::Episode, found.first().id, found.first().title, found.first().year};
                    } else if (!idx.isOpen()) {
                        m = {Release::Episode, QString(), rel.title, rel.year};
                    }
                    shows.insert(k, m);
                }
                r.match = shows.value(k);
                r.source = r.match.isValid() ? (r.match.imdbId.isEmpty() ? StagingRow::FromName : StagingRow::FromImdb) : StagingRow::NoMatch;
            }
        } else if (!rel.title.isEmpty()) {
            const QList<core::ImdbTitle> found = idx.find(rel.title, rel.year, Release::Movie, 1);
            if (!found.isEmpty()) {
                r.match = {Release::Movie, found.first().id, found.first().title, found.first().year};
                r.source = StagingRow::FromImdb;
            } else if (!idx.isOpen() && rel.year > 0) {
                r.match = {Release::Movie, QString(), rel.title, rel.year};
                r.source = StagingRow::FromName;
            }
        }
        rows << r;
    }
    return rows;
}

QLabel* note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// The table

void StagingModel::setRows(const QList<StagingRow>& rows)
{
    beginResetModel();
    m_rows = rows;
    endResetModel();
}

void StagingModel::changed()
{
    if (!m_rows.isEmpty()) emit dataChanged(index(0, 0), index(int(m_rows.size()) - 1, ColumnCount - 1));
}

void StagingModel::setColors(const QColor& ok, const QColor& err, const QColor& muted, const QColor& warn)
{
    m_ok = ok;
    m_err = err;
    m_muted = muted;
    m_warn = warn;
    changed();
}

int StagingModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }
int StagingModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : ColumnCount; }

QVariant StagingModel::data(const QModelIndex& index, int role) const
{
    const StagingRow* r = at(index.row());
    if (!r) return {};
    const int col = index.column();
    auto stateText = [&]() -> QString {
        switch (r->state) {
        case StagingRow::Ready: return QStringLiteral("To Add");
        case StagingRow::AlreadyThere: return QStringLiteral("✓ In Ready Folder");
        case StagingRow::Clash: return QStringLiteral("✕ Same Name as Another");
        case StagingRow::LeftOut: return QStringLiteral("Left Out");
        default: return QStringLiteral("Needs a Match");
        }
    };
    switch (role) {
    case Qt::DisplayRole:
        switch (col) {
        case File: return r->file.relative;
        case Match: {
            QString t = matchText(r->match);
            if (t.isEmpty()) return QString();
            const Release& rel = r->file.release;
            if (r->match.kind == Release::Episode && rel.season >= 0 && rel.episode >= 0) {
                t += QStringLiteral(" · S%1E%2").arg(rel.season, 2, 10, QLatin1Char('0')).arg(rel.episode, 2, 10, QLatin1Char('0'));
                if (rel.lastEpisode > rel.episode) t += QStringLiteral("-E%1").arg(rel.lastEpisode, 2, 10, QLatin1Char('0'));
            }
            return t;
        }
        case NewName: return QDir::toNativeSeparators(r->target);
        case State: return stateText();
        }
        break;
    case Qt::CheckStateRole:
        if (col == File) return r->included ? Qt::Checked : Qt::Unchecked;
        break;
    case Qt::ForegroundRole:
        if (col == State) {
            if (r->state == StagingRow::AlreadyThere && m_ok.isValid()) return m_ok;
            if (r->state == StagingRow::Clash && m_err.isValid()) return m_err;
            if (r->state == StagingRow::NeedsMatch && m_warn.isValid()) return m_warn;
            if (r->state == StagingRow::LeftOut && m_muted.isValid()) return m_muted;
        }
        if (col == Match && r->source == StagingRow::FromName && m_muted.isValid()) return m_muted;
        if (!r->included && m_muted.isValid()) return m_muted;
        break;
    case Qt::ToolTipRole:
        if (col == File) {
            QString t = QDir::toNativeSeparators(r->file.path) + QStringLiteral("\n") + core::fmt::size(r->file.bytes);
            if (!r->file.subtitles.isEmpty())
                t += QStringLiteral("\n%1").arg(core::fmt::countOf(r->file.subtitles.size(), QStringLiteral("subtitle file"), QStringLiteral("subtitle files")));
            return t;
        }
        if (col == Match) {
            const QString kind = r->match.kind == Release::Episode ? QStringLiteral("A show") : r->match.kind == Release::Movie ? QStringLiteral("A movie") : QString();
            const QString id = r->match.imdbId.isEmpty() ? QString() : QStringLiteral(" (IMDb %1)").arg(r->match.imdbId);
            const QString what = kind.isEmpty() ? QString() : kind + id + QStringLiteral(". ");
            switch (r->source) {
            case StagingRow::FromImdb: return what + QStringLiteral("Found on IMDb from the file's name. Right-click to choose another.");
            case StagingRow::FromName: return what + QStringLiteral("Read from the file's name only (the IMDb titles aren't downloaded). Right-click to choose on IMDb.");
            case StagingRow::ByHand: return what + QStringLiteral("Chosen by hand.");
            default: return QStringLiteral("Nothing found. Right-click to choose the movie or show.");
            }
        }
        if (col == State && r->state == StagingRow::Clash) return QStringLiteral("Another file would get the same new name. Leave one out or choose another match.");
        if (col == State && r->state == StagingRow::NeedsMatch && r->file.release.kind == Release::Episode && r->file.release.season < 0)
            return QStringLiteral("No season and episode number in the name.");
        if (col == NewName && !r->target.isEmpty()) return QStringLiteral("Inside the Ready folder.");
        break;
    case SortRole:
        switch (col) {
        case File: return r->file.relative.toLower();
        case Match:
            return matchText(r->match).toLower() + QStringLiteral(" %1 %2").arg(qMax(0, r->file.release.season), 3, 10, QLatin1Char('0'))
                                                       .arg(qMax(0, r->file.release.episode), 4, 10, QLatin1Char('0'));
        case NewName: return r->target.toLower();
        case State: return int(r->state);
        }
        break;
    case StateRole: return int(r->state);
    }
    return {};
}

bool StagingModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != Qt::CheckStateRole || index.column() != File || index.row() >= m_rows.size()) return false;
    const bool on = value.toInt() == Qt::Checked;
    if (m_rows[index.row()].included == on) return false;
    m_rows[index.row()].included = on;
    emit includedChanged();
    return true;
}

QVariant StagingModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal) return {};
    if (role == Qt::DisplayRole) {
        switch (section) {
        case File: return QStringLiteral("File");
        case Match: return QStringLiteral("Match");
        case NewName: return QStringLiteral("New Name");
        case State: return QStringLiteral("Status");
        }
    }
    if (role == Qt::TextAlignmentRole) return int(Qt::AlignLeft | Qt::AlignVCenter);
    return {};
}

Qt::ItemFlags StagingModel::flags(const QModelIndex& index) const
{
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.column() == File) f |= Qt::ItemIsUserCheckable;
    return f;
}

void StagingFilter::refilter()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    invalidateFilter();
#endif
}

void StagingFilter::setShow(const QString& show)
{
    m_show = show;
    refilter();
}

void StagingFilter::setText(const QString& text)
{
    m_text = text.trimmed();
    refilter();
}

bool StagingFilter::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    const QModelIndex i = sourceModel()->index(row, 0, parent);
    const int state = i.data(StagingModel::StateRole).toInt();
    if (m_show == QLatin1String("needs") && state != StagingRow::NeedsMatch && state != StagingRow::Clash) return false;
    if (m_show == QLatin1String("ready") && state != StagingRow::Ready) return false;
    if (m_show == QLatin1String("done") && state != StagingRow::AlreadyThere) return false;
    if (!m_text.isEmpty()) {
        const QString all = i.data().toString() + QLatin1Char(' ') +
                            sourceModel()->index(row, StagingModel::Match, parent).data().toString();
        if (!all.contains(m_text, Qt::CaseInsensitive)) return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// The page

StagingPage::StagingPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    m_imdbDir = QDir(appdata::folder()).filePath(QStringLiteral("imdb"));
    m_net = new QNetworkAccessManager(this);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    loadMemory();

    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* columns = new QWidget;
    auto* h = new QHBoxLayout(columns);
    h->setContentsMargins(12, 12, 12, 12);
    h->setSpacing(12);
    h->addWidget(buildLeft(), 0);
    h->addWidget(buildRight(), 1);
    v->addWidget(columns, 1);
    v->addWidget(buildBottom());
    buildMenu();

    m_mover = new CardMover(this);
    m_mover->addColumn(QStringLiteral("left"), m_leftCol, m_leftScroll->widget(), m_leftScroll);
    m_mover->addColumn(QStringLiteral("right"), m_rightCol, m_rightWidget, m_rightWidget);
    for (const QString& t : {kFolder, kNaming, kImdb}) m_mover->addCard(QStringLiteral("left"), m_cards[t].frame, t, m_cards[t].head);
    for (const QString& t : {kFiles, kActivity}) m_mover->addCard(QStringLiteral("right"), m_cards[t].frame, t, m_cards[t].head);
    m_mover->applyOrder(QStringLiteral("left"), m_s.stagingLeftCards);
    m_mover->applyOrder(QStringLiteral("right"), m_s.stagingRightCards);
    m_mover->setLocked(m_s.lockCards);
    connect(m_mover, &CardMover::moved, this, [this](const QString& column) {
        if (column == QLatin1String("left")) m_s.stagingLeftCards = m_mover->order(column);
        else m_s.stagingRightCards = m_mover->order(column);
        updateStretch();
        saveSettingsSoon();
    });
    connect(m_mover, &CardMover::clicked, this, [this](const QString& title) {
        const Card& c = m_cards[title];
        setCardOpen(title, !c.body->isVisibleTo(c.frame));
    });
    for (const QString& t : {kFolder, kNaming, kImdb, kFiles, kActivity})
        if (m_s.foldedCards.contains(fk(t))) setCardOpen(t, false, false);
    updateStretch();
    applyLook();
    updateImdbCard();
    updateButtons();
    QTimer::singleShot(0, this, &StagingPage::refresh);
}

StagingPage::~StagingPage()
{
    if (m_stop) *m_stop = true;
}

QFrame* StagingPage::makeCard(const QString& title, QVBoxLayout** body)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* lay = new QVBoxLayout(frame);
    lay->setContentsMargins(14, 10, 14, 12);
    lay->setSpacing(8);
    auto* headRow = new QWidget;
    auto* head = new QHBoxLayout(headRow);
    head->setContentsMargins(0, 0, 0, 0);
    auto* t = new QLabel(title);
    t->setObjectName(QStringLiteral("cardTitle"));
    head->addWidget(t, 1);
    auto* toggle = new QToolButton;
    toggle->setObjectName(QStringLiteral("link"));
    toggle->setText(QStringLiteral("Hide ▾"));
    toggle->setCursor(Qt::PointingHandCursor);
    head->addWidget(toggle);
    lay->addWidget(headRow);
    auto* b = new QWidget;
    auto* bl = new QVBoxLayout(b);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(8);
    lay->addWidget(b, 1);
    *body = bl;
    m_cards.insert(title, {frame, b, toggle, headRow});
    connect(toggle, &QToolButton::clicked, this, [this, title] {
        const Card& c = m_cards[title];
        setCardOpen(title, !c.body->isVisibleTo(c.frame));
    });
    return frame;
}

void StagingPage::setCardOpen(const QString& name, bool open, bool save)
{
    if (!m_cards.contains(name)) return;
    const Card& c = m_cards[name];
    c.body->setVisible(open);
    c.toggle->setText(open ? QStringLiteral("Hide ▾") : QStringLiteral("Show ▴"));
    c.frame->setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Maximum);
    m_s.foldedCards.removeAll(fk(name));
    if (!open) m_s.foldedCards << fk(name);
    if (name == kActivity) emit activityToggled(open);
    updateStretch();
    if (save) saveSettingsSoon();
}

void StagingPage::updateStretch()
{
    if (!m_rightCol) return;
    const bool files = !m_s.foldedCards.contains(fk(kFiles));
    const bool activity = !m_s.foldedCards.contains(fk(kActivity));
    m_rightCol->setStretchFactor(m_cards[kFiles].frame, files ? 4 : 0);
    m_rightCol->setStretchFactor(m_cards[kActivity].frame, activity ? 1 : 0);
    m_rightCol->setStretch(m_rightCol->count() - 1, (files || activity) ? 0 : 1);
    m_leftCol->setStretch(m_leftCol->count() - 1, 1);
}

QWidget* StagingPage::buildLeft()
{
    auto* col = new QWidget;
    m_leftCol = new QVBoxLayout(col);
    m_leftCol->setContentsMargins(0, 0, 0, 0);
    m_leftCol->setSpacing(12);

    // STAGING FOLDER
    QVBoxLayout* b = nullptr;
    m_leftCol->addWidget(makeCard(kFolder, &b));
    m_folderCombo = new QComboBox;
    m_folderCombo->setToolTip(QStringLiteral("The folder the downloads are in. qBittorrent's download folders are listed."));
    m_folderCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_folderCombo->setMinimumContentsLength(18);
    QStringList folders = qbittorrentFolders();
    if (!m_s.stagingFolder.isEmpty() && !folders.contains(m_s.stagingFolder, Qt::CaseInsensitive)) folders.prepend(m_s.stagingFolder);
    if (folders.isEmpty()) folders << QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    for (const QString& f : std::as_const(folders)) m_folderCombo->addItem(QDir::toNativeSeparators(f), f);
    const int at = m_s.stagingFolder.isEmpty() ? 0 : m_folderCombo->findData(m_s.stagingFolder);
    m_folderCombo->setCurrentIndex(qMax(0, at));
    auto* browse = new QPushButton(QStringLiteral("Browse…"));
    auto* row = new QHBoxLayout;
    row->addWidget(m_folderCombo, 1);
    row->addWidget(browse);
    b->addLayout(row);
    connect(m_folderCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_s.stagingFolder = m_folderCombo->currentData().toString();
        m_readyEdit->setPlaceholderText(QDir::toNativeSeparators(readyFolder()));
        saveSettingsSoon();
        refresh();
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the Staging Folder"), stagingFolder(),
                                                            filedialogs::options(QFileDialog::ShowDirsOnly));
        if (f.isEmpty()) return;
        const QString clean = QDir::cleanPath(f);
        int i = m_folderCombo->findData(clean);
        if (i < 0) {
            m_folderCombo->insertItem(0, QDir::toNativeSeparators(clean), clean);
            i = 0;
        }
        m_folderCombo->setCurrentIndex(i);
    });
    auto* readyLabel = new QLabel(QStringLiteral("Ready Folder"));
    b->addWidget(readyLabel);
    m_readyEdit = new QLineEdit(QDir::toNativeSeparators(m_s.readyFolder));
    m_readyEdit->setPlaceholderText(QDir::toNativeSeparators(readyFolder()));
    m_readyEdit->setToolTip(QStringLiteral("Where the Jellyfin names are made, ready to send to the server. Empty: "
                                           "\"Ready for Jellyfin\" beside the staging folder."));
    auto* browseReady = new QPushButton(QStringLiteral("Browse…"));
    auto* row2 = new QHBoxLayout;
    row2->addWidget(m_readyEdit, 1);
    row2->addWidget(browseReady);
    b->addLayout(row2);
    connect(m_readyEdit, &QLineEdit::editingFinished, this, [this] {
        m_s.readyFolder = QDir::fromNativeSeparators(m_readyEdit->text().trimmed());
        saveSettingsSoon();
        computeTargets();
    });
    connect(browseReady, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the Ready Folder"), readyFolder(),
                                                            filedialogs::options(QFileDialog::ShowDirsOnly));
        if (f.isEmpty()) return;
        m_readyEdit->setText(QDir::toNativeSeparators(f));
        m_s.readyFolder = QDir::cleanPath(f);
        saveSettingsSoon();
        computeTargets();
    });
    b->addWidget(note(QStringLiteral("The files in the staging folder are never renamed or changed, so qBittorrent keeps "
                                     "seeding them. The new names are made in the Ready folder: hard links on the same "
                                     "drive (no extra space), copies elsewhere.")));

    // NAMING
    m_leftCol->addWidget(makeCard(kNaming, &b));
    b->addWidget(note(QStringLiteral("Jellyfin's standard naming: Movies/Title (Year)/Title (Year).mkv and "
                                     "TV/Show (Year)/Season 01/Show S01E02.mkv.")));
    m_idCheck = new QCheckBox(QStringLiteral("IMDb ID in Folder Names"));
    m_idCheck->setChecked(m_s.imdbInFolders);
    m_idCheck->setToolTip(QStringLiteral("Adds [imdbid-tt…] to each movie's and show's folder name, so Jellyfin matches "
                                         "exactly that IMDb title."));
    m_subsCheck = new QCheckBox(QStringLiteral("Subtitles Too"));
    m_subsCheck->setChecked(m_s.stagingSubtitles);
    m_subsCheck->setToolTip(QStringLiteral("Subtitle files that come with a video get its new name and their language: "
                                           "Title (Year).en.srt."));
    b->addWidget(m_idCheck);
    b->addWidget(m_subsCheck);
    connect(m_idCheck, &QCheckBox::toggled, this, [this](bool on) { m_s.imdbInFolders = on; saveSettingsSoon(); computeTargets(); });
    connect(m_subsCheck, &QCheckBox::toggled, this, [this](bool on) { m_s.stagingSubtitles = on; saveSettingsSoon(); });

    // IMDB TITLES
    m_leftCol->addWidget(makeCard(kImdb, &b));
    m_imdbStatus = new QLabel;
    m_imdbStatus->setWordWrap(true);
    b->addWidget(m_imdbStatus);
    m_imdbBtn = new QPushButton;
    connect(m_imdbBtn, &QPushButton::clicked, this, &StagingPage::downloadImdb);
    auto* row3 = new QHBoxLayout;
    row3->addWidget(m_imdbBtn);
    row3->addStretch();
    b->addLayout(row3);
    b->addWidget(note(QStringLiteral("IMDb's free title list, kept on this computer so names are matched without a key or "
                                     "a limit. Information courtesy of IMDb (imdb.com). Used with permission.")));

    m_leftCol->addStretch(1);
    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* StagingPage::buildRight()
{
    auto* col = new QWidget;
    m_rightWidget = col;
    m_rightCol = new QVBoxLayout(col);
    m_rightCol->setContentsMargins(0, 0, 0, 0);
    m_rightCol->setSpacing(12);

    QVBoxLayout* b = nullptr;
    m_rightCol->addWidget(makeCard(kFiles, &b), 4);
    auto* bar = new QHBoxLayout;
    m_showCombo = new QComboBox;
    m_showCombo->addItem(QStringLiteral("Show: All"), QStringLiteral("all"));
    m_showCombo->addItem(QStringLiteral("Show: Needs a Match"), QStringLiteral("needs"));
    m_showCombo->addItem(QStringLiteral("Show: To Add"), QStringLiteral("ready"));
    m_showCombo->addItem(QStringLiteral("Show: In Ready Folder"), QStringLiteral("done"));
    bar->addWidget(m_showCombo);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search Files and Matches"));
    m_search->setClearButtonEnabled(true);
    bar->addWidget(m_search, 1);
    b->addLayout(bar);

    m_model = new StagingModel(this);
    m_filter = new StagingFilter(this);
    m_filter->setSourceModel(m_model);
    m_filter->setSortRole(StagingModel::SortRole);
    m_table = new QTableView;
    m_table->setModel(m_filter);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(StagingModel::File, Qt::AscendingOrder);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(30);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setMinimumHeight(170);
    // Every column can be made wider or narrower; New Name takes what's left when the window or another column
    // changes size. Long paths are shortened in the middle, where they say the least.
    m_table->setTextElideMode(Qt::ElideMiddle);
    QHeaderView* hh = m_table->horizontalHeader();
    hh->setSectionResizeMode(QHeaderView::Interactive);
    hh->setStretchLastSection(false);
    hh->setMinimumSectionSize(60);
    hh->resizeSection(StagingModel::File, 250);
    hh->resizeSection(StagingModel::Match, 240);
    hh->resizeSection(StagingModel::State, 150);
    if (!m_s.stagingTableState.isEmpty()) hh->restoreState(m_s.stagingTableState);
    connect(hh, &QHeaderView::sectionResized, this, [this](int section, int, int) {
        if (!m_fitting && section != StagingModel::NewName) fitNewName();
    });
    m_table->viewport()->installEventFilter(this);
    b->addWidget(m_table, 1);
    m_emptyText = new QLabel(m_table->viewport());
    m_emptyText->setObjectName(QStringLiteral("emptyText"));
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_emptyText->resize(600, 80);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    m_summary->setWordWrap(true);
    b->addWidget(m_summary);
    connect(m_showCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_filter->setShow(m_showCombo->currentData().toString());
        updateSummary();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_filter->setText(t);
        updateSummary();
    });
    connect(m_model, &StagingModel::includedChanged, this, [this] {
        m_leftOut.clear();
        for (const StagingRow& r : std::as_const(m_model->rows()))
            if (!r.included) m_leftOut.insert(r.file.path);
        saveMemory();
        computeTargets();
    });
    connect(m_table, &QWidget::customContextMenuRequested, this, &StagingPage::rowMenu);
    connect(m_table, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& i) {
        if (i.column() != StagingModel::File) chooseMatch(m_filter->mapToSource(i).row());
    });

    m_rightCol->addWidget(makeCard(kActivity, &b), 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);
    m_rightCol->addStretch(0);
    return col;
}

QWidget* StagingPage::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(10);
    m_refreshBtn = new QPushButton(QStringLiteral("Refresh"));
    m_refreshBtn->setToolTip(QStringLiteral("Reads the staging folder again."));
    connect(m_refreshBtn, &QPushButton::clicked, this, &StagingPage::refresh);
    h->addWidget(m_refreshBtn);
    m_undoBtn = new QPushButton(QStringLiteral("Undo Last Run"));
    connect(m_undoBtn, &QPushButton::clicked, this, [this] { undoLast(true); });
    h->addWidget(m_undoBtn);
    h->addStretch();
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setFixedWidth(180);
    m_progress->hide();
    h->addWidget(m_progress);
    m_note = new QLabel;
    m_note->setObjectName(QStringLiteral("muted"));
    h->addWidget(m_note);
    m_addBtn = new QPushButton(QStringLiteral("Add to Ready Folder"));
    m_addBtn->setObjectName(QStringLiteral("primary"));
    connect(m_addBtn, &QPushButton::clicked, this, [this] { addToReady(true); });
    m_stopBtn = new QPushButton(QStringLiteral("Stop"));
    m_stopBtn->setToolTip(QStringLiteral("Stops after the file being copied. What's made so far stays, and Undo Last Run takes it away."));
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { if (m_stop) *m_stop = true; });
    h->addWidget(m_addBtn);
    h->addWidget(m_stopBtn);
    return bar;
}

void StagingPage::buildMenu()
{
    m_menu = new QMenu(QStringLiteral("&Staging"), this);
    QAction* refresh = m_menu->addAction(QStringLiteral("&Refresh"), this, &StagingPage::refresh);
    refresh->setShortcut(QKeySequence(Qt::Key_F5));
    QAction* add = m_menu->addAction(QStringLiteral("&Add to Ready Folder"), this, [this] { addToReady(true); });
    add->setShortcut(QKeySequence(QStringLiteral("Ctrl+Return")));
    m_menu->addAction(QStringLiteral("&Undo Last Run"), this, [this] { undoLast(true); });
    m_menu->addSeparator();
    QAction* choose = m_menu->addAction(QStringLiteral("&Choose Match…"), this, [this] {
        const QList<int> rows = selectedSourceRows();
        if (!rows.isEmpty()) chooseMatch(rows.first());
    });
    choose->setShortcut(QKeySequence(QStringLiteral("Ctrl+M")));
    m_menu->addSeparator();
    QAction* openStaging = m_menu->addAction(QStringLiteral("Open &Staging Folder"), this, [this] {
        if (QFileInfo(stagingFolder()).isDir()) QDesktopServices::openUrl(QUrl::fromLocalFile(stagingFolder()));
    });
    QAction* openReady = m_menu->addAction(QStringLiteral("Open Ready &Folder"), this, [this] {
        if (QFileInfo(readyFolder()).isDir()) QDesktopServices::openUrl(QUrl::fromLocalFile(readyFolder()));
    });
    m_menu->addSeparator();
    QAction* imdb = m_menu->addAction(QStringLiteral("Download IMDb &Titles…"), this, &StagingPage::downloadImdb);
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this, refresh, add, choose, openStaging, openReady, imdb] {
        const QString busy = QStringLiteral("Wait for the files being made, or stop them.");
        menus::setAvailable(refresh, m_refreshBtn->isEnabled(), busy);
        menus::setAvailable(add, m_addBtn->isEnabled(), m_working ? busy : m_note->text().isEmpty() ? QStringLiteral("Nothing to add.") : m_note->text());
        menus::setAvailable(choose, !selectedSourceRows().isEmpty() && !m_working,
                            m_working ? busy : QStringLiteral("Choose a file in the list first."));
        menus::setAvailable(m_menu->actions().at(2), m_undoBtn->isEnabled(), m_working ? busy : QStringLiteral("Nothing to undo yet."));
        const QString staging = stagingFolder();
        menus::setAvailable(openStaging, QFileInfo(staging).isDir(),
                            staging.isEmpty() ? QStringLiteral("No staging folder chosen yet.")
                                              : QStringLiteral("%1 doesn't exist.").arg(QDir::toNativeSeparators(staging)));
        const QString ready = readyFolder();
        menus::setAvailable(openReady, QFileInfo(ready).isDir(),
                            ready.isEmpty() ? QStringLiteral("No staging folder chosen yet.")
                                            : QStringLiteral("%1 doesn't exist yet: Add to Ready Folder makes it.").arg(QDir::toNativeSeparators(ready)));
        menus::setAvailable(imdb, !m_imdbBusy, QStringLiteral("IMDb's title list is being downloaded."));
    });
}

void StagingPage::unitsChanged()
{
    Page::unitsChanged();
    updateSummary();
}

QString StagingPage::stagingFolder() const
{
    if (!m_s.stagingFolder.isEmpty()) return m_s.stagingFolder;
    return m_folderCombo && m_folderCombo->count() > 0 ? m_folderCombo->itemData(0).toString() : QString();
}

void StagingPage::showFolder(const QString& folder)
{
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(folder));
    if (clean.isEmpty()) return;
    int i = m_folderCombo->findData(clean);
    if (i < 0) {
        m_folderCombo->insertItem(0, QDir::toNativeSeparators(clean), clean);
        i = 0;
    }
    if (m_folderCombo->currentIndex() == i) refresh();
    else m_folderCombo->setCurrentIndex(i);   // reads the folder
}

QString StagingPage::readyFolder() const
{
    if (!m_s.readyFolder.isEmpty()) return m_s.readyFolder;
    const QString staging = stagingFolder();
    if (staging.isEmpty()) return {};
    return QDir(QFileInfo(QDir::cleanPath(staging)).absolutePath()).filePath(QStringLiteral("Ready for Jellyfin"));
}

QStringList StagingPage::qbittorrentFolders()
{
#ifdef Q_OS_WIN
    const QString ini = QDir(qEnvironmentVariable("APPDATA")).filePath(QStringLiteral("qBittorrent/qBittorrent.ini"));
#else
    const QString ini = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).filePath(QStringLiteral("qBittorrent/qBittorrent.ini"));
#endif
    if (!QFileInfo::exists(ini)) return {};
    const QSettings q(ini, QSettings::IniFormat);   // read only: nothing is set, so nothing is written
    QStringList out;
    auto add = [&](const QString& p) {
        const QString c = QDir::cleanPath(QDir::fromNativeSeparators(p.trimmed()));
        if (!c.isEmpty() && QFileInfo(c).isDir() && !out.contains(c, Qt::CaseInsensitive)) out << c;
    };
    add(q.value(QStringLiteral("BitTorrent/Session/DefaultSavePath")).toString());
    add(q.value(QStringLiteral("Preferences/Downloads/SavePath")).toString());   // older versions
    const QVariant history = q.value(QStringLiteral("AddNewTorrentDialog/SavePathHistory"));
    QStringList h = history.toStringList();
    if (h.size() == 1) h = h.first().split(QLatin1Char(','));
    for (const QString& p : std::as_const(h)) add(p);
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Reading and matching

void StagingPage::refresh()
{
    const QString folder = stagingFolder();
    if (m_working) return;
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        m_model->setRows({});
        log(QStringLiteral("The staging folder %1 doesn't exist.").arg(QDir::toNativeSeparators(folder)));
        updateSummary();
        updateButtons();
        return;
    }
    if (m_stop) *m_stop = true;   // an older scan still running is told to stop
    m_stop = std::make_shared<std::atomic_bool>(false);
    const int generation = ++m_generation;
    m_scanning = true;
    updateButtons();
    updateSummary();
    log(QStringLiteral("Reading %1…").arg(QDir::toNativeSeparators(folder)), true);
    const QString db = imdbDb();
    const auto byFile = m_fileMatches;
    const auto byShow = m_showMatches;
    const auto leftOut = m_leftOut;
    const auto stop = m_stop;
    QPointer<StagingPage> self(this);
    QThread* t = QThread::create([self, folder, db, byFile, byShow, leftOut, stop, generation] {
        const QList<StagingRow> rows = scanAndMatch(folder, db, byFile, byShow, leftOut, stop.get());
        if (*stop) return;
        QMetaObject::invokeMethod(qApp, [self, generation, rows] { if (self) self->onScanned(generation, rows); }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void StagingPage::onScanned(int generation, const QList<StagingRow>& rows)
{
    if (generation != m_generation) return;
    m_scanning = false;
    m_model->setRows(rows);
    computeTargets();
    int needs = 0;
    for (const StagingRow& r : std::as_const(m_model->rows())) needs += r.state == StagingRow::NeedsMatch;
    log(QStringLiteral("%1 in %2%3.")
            .arg(core::fmt::countOf(rows.size(), QStringLiteral("video"), QStringLiteral("videos")), QDir::toNativeSeparators(stagingFolder()))
            .arg(needs > 0 ? QStringLiteral(", %1 need a match").arg(core::fmt::count(needs)) : QString()));
    emit refreshed();
}

void StagingPage::computeTargets()
{
    QList<StagingRow>& rows = m_model->rows();
    const QString ready = readyFolder();
    QHash<QString, int> seen;   // target -> how many rows want it
    for (StagingRow& r : rows) {
        const QString ext = QFileInfo(r.file.path).suffix().toLower();
        r.target = core::jellyfinPath(r.match, r.file.release, ext, m_s.imdbInFolders);
        if (r.included && !r.target.isEmpty()) seen[r.target.toLower()]++;
    }
    for (StagingRow& r : rows) {
        if (!r.included) r.state = StagingRow::LeftOut;
        else if (r.target.isEmpty()) r.state = StagingRow::NeedsMatch;
        else if (seen.value(r.target.toLower()) > 1) r.state = StagingRow::Clash;
        else {
            const QFileInfo t(QDir(ready).filePath(r.target));
            r.state = t.exists() && t.size() == r.file.bytes ? StagingRow::AlreadyThere : StagingRow::Ready;
        }
    }
    m_model->changed();
    updateSummary();
    updateButtons();
}

QString StagingPage::imdbDb() const { return QDir(m_imdbDir).filePath(QStringLiteral("titles.sqlite")); }

void StagingPage::updateImdbCard()
{
    if (m_imdbBusy) return;
    core::ImdbIndex idx(imdbDb());
    if (idx.isOpen()) {
        m_imdbStatus->setText(QStringLiteral("%1, made %2.")
                                  .arg(core::fmt::countOf(idx.count(), QStringLiteral("title"), QStringLiteral("titles")),
                                       QLocale::system().toString(idx.builtAt().date(), QLocale::ShortFormat)));
        m_imdbBtn->setText(QStringLiteral("Update IMDb Titles"));
    } else {
        m_imdbStatus->setText(QStringLiteral("Not downloaded yet: names are read from the files alone, without IMDb IDs."));
        m_imdbBtn->setText(QStringLiteral("Download IMDb Titles"));
    }
}

void StagingPage::updateSummary()
{
    const QList<StagingRow>& rows = m_model->rows();
    int ready = 0, needs = 0, there = 0, clash = 0;
    qint64 bytes = 0;
    for (const StagingRow& r : rows) {
        ready += r.state == StagingRow::Ready;
        needs += r.state == StagingRow::NeedsMatch;
        there += r.state == StagingRow::AlreadyThere;
        clash += r.state == StagingRow::Clash;
        if (r.state == StagingRow::Ready) bytes += r.file.bytes;
    }
    QStringList parts;
    parts << core::fmt::countOf(rows.size(), QStringLiteral("video"), QStringLiteral("videos"));
    if (m_filter->rowCount() != rows.size()) parts << QStringLiteral("%1 shown").arg(core::fmt::count(m_filter->rowCount()));
    parts << QStringLiteral("%1 to add (%2)").arg(core::fmt::count(ready), core::fmt::size(bytes));
    if (needs) parts << QStringLiteral("%1 need a match").arg(core::fmt::count(needs));
    if (clash) parts << QStringLiteral("%1 with the same name as another").arg(core::fmt::count(clash));
    if (there) parts << QStringLiteral("%1 in the Ready folder").arg(core::fmt::count(there));
    m_summary->setText(parts.join(QStringLiteral(" · ")));
    QString empty;
    if (m_scanning && rows.isEmpty()) empty = QStringLiteral("Reading the Folder…");
    else if (rows.isEmpty()) empty = QStringLiteral("No Videos in the Staging Folder");
    else if (m_filter->rowCount() == 0) empty = QStringLiteral("No Files Match the Filters");
    m_emptyText->setText(empty);
    m_emptyText->setVisible(!empty.isEmpty());
    m_emptyText->setGeometry(m_table->viewport()->rect().adjusted(20, 20, -20, -20));
    emit badgeChanged();
}

void StagingPage::updateButtons()
{
    int ready = 0;
    for (const StagingRow& r : std::as_const(m_model->rows())) ready += r.state == StagingRow::Ready;
    m_refreshBtn->setEnabled(!m_working);
    m_addBtn->setEnabled(!m_working && !m_scanning && ready > 0);
    m_addBtn->setText(ready > 0 ? QStringLiteral("Add %1 to Ready Folder").arg(core::fmt::count(ready)) : QStringLiteral("Add to Ready Folder"));
    m_stopBtn->setEnabled(m_working);
    m_undoBtn->setEnabled(!m_working && !m_runs.isEmpty());
    m_undoBtn->setToolTip(m_runs.isEmpty() ? QStringLiteral("Nothing to undo yet.")
                                           : QStringLiteral("Takes away the files the last run made in the Ready folder."));
    QString n;
    if (m_scanning) n = QStringLiteral("Reading the folder…");
    else if (!m_working && ready == 0 && !m_model->rows().isEmpty()) n = QStringLiteral("Nothing to add: every file is in the Ready folder or needs a match.");
    m_note->setText(n);
    m_addBtn->setToolTip(m_addBtn->isEnabled() ? QStringLiteral("Makes the new names in %1.").arg(QDir::toNativeSeparators(readyFolder())) : n);
    emit statusChanged();
    emit badgeChanged();
}

QString StagingPage::badge() const
{
    int ready = 0;
    for (const StagingRow& r : std::as_const(m_model->rows())) ready += r.state == StagingRow::Ready;
    return ready > 0 ? core::fmt::count(ready) : QString();
}

QString StagingPage::statusText() const
{
    if (m_working) return QStringLiteral("● Adding to Ready Folder");
    if (m_scanning) return QStringLiteral("● Reading the Folder");
    if (m_imdbBusy) return QStringLiteral("● Getting IMDb Titles");
    return QStringLiteral("● Ready");
}

QString StagingPage::statusTone() const { return m_working || m_scanning || m_imdbBusy ? QStringLiteral("idle") : QStringLiteral("ok"); }

// ---------------------------------------------------------------------------------------------------------------
// Choosing a match

QList<int> StagingPage::selectedSourceRows() const
{
    QList<int> rows;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows()) rows << m_filter->mapToSource(i).row();
    std::sort(rows.begin(), rows.end());
    return rows;
}

void StagingPage::setMatchForTests(int row, const MediaMatch& m, bool wholeShow)
{
    StagingRow& r = m_model->rows()[row];
    if (wholeShow && r.file.release.kind == Release::Episode) {
        const QString k = showKey(r.file.release.title, r.file.release.year);
        m_showMatches.insert(k, m);
        for (StagingRow& o : m_model->rows())
            if (o.file.release.kind == Release::Episode && showKey(o.file.release.title, o.file.release.year) == k && !m_fileMatches.contains(o.file.path)) {
                o.match = m;
                o.source = StagingRow::ByHand;
            }
    } else {
        m_fileMatches.insert(r.file.path, m);
        r.match = m;
        r.source = StagingRow::ByHand;
    }
    saveMemory();
    computeTargets();
}

void StagingPage::chooseMatch(int sourceRow)
{
    const StagingRow* row = m_model->at(sourceRow);
    if (!row || m_working) return;
    const bool episode = row->file.release.kind == Release::Episode;
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Choose Match"));
    auto* v = new QVBoxLayout(&d);
    v->addWidget(note(QStringLiteral("For: %1").arg(row->file.relative)));
    auto* top = new QHBoxLayout;
    auto* kind = new QComboBox;
    kind->addItem(QStringLiteral("Movie"), int(Release::Movie));
    kind->addItem(QStringLiteral("Show"), int(Release::Episode));
    kind->setCurrentIndex(episode ? 1 : 0);
    auto* search = new QLineEdit(row->file.release.title);
    search->setPlaceholderText(QStringLiteral("Search IMDb Titles"));
    search->setClearButtonEnabled(true);
    top->addWidget(kind);
    top->addWidget(search, 1);
    v->addLayout(top);
    auto* list = new QListWidget;
    list->setMinimumHeight(240);
    v->addWidget(list, 1);
    v->addWidget(note(QStringLiteral("Or type it in:")));
    auto* form = new QFormLayout;
    auto* title = new QLineEdit(row->match.isValid() ? row->match.title : row->file.release.title);
    title->setPlaceholderText(QStringLiteral("Title"));
    auto* year = new QSpinBox;
    year->setRange(0, 2100);
    year->setSpecialValueText(QStringLiteral("No Year"));
    year->setValue(row->match.isValid() ? row->match.year : row->file.release.year);
    auto* id = new QLineEdit(row->match.imdbId);
    id->setPlaceholderText(QStringLiteral("tt1234567"));
    id->setToolTip(QStringLiteral("The IMDb ID from the title's address on imdb.com (optional)."));
    form->addRow(QStringLiteral("Title"), title);
    form->addRow(QStringLiteral("Year"), year);
    form->addRow(QStringLiteral("IMDb ID"), id);
    v->addLayout(form);
    auto* whole = new QCheckBox(QStringLiteral("All Episodes of This Show"));
    whole->setChecked(true);
    whole->setVisible(episode);
    v->addWidget(whole);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);

    auto idx = std::make_shared<core::ImdbIndex>(imdbDb());
    auto fill = [list, search, kind, idx] {
        list->clear();
        if (!idx->isOpen()) {
            list->addItem(QStringLiteral("The IMDb titles aren't downloaded: type the title and year below, or download them "
                                         "in the IMDb Titles card."));
            list->item(0)->setFlags(Qt::NoItemFlags);
            return;
        }
        for (const core::ImdbTitle& t : idx->search(search->text(), Release::Kind(kind->currentData().toInt()), 40)) {
            auto* it = new QListWidgetItem(QStringLiteral("%1%2 · %3 · %4 · %5")
                                               .arg(t.title, t.year > 0 ? QStringLiteral(" (%1)").arg(t.year) : QString(),
                                                    t.kind == Release::Episode ? QStringLiteral("Show") : QStringLiteral("Movie"),
                                                    core::fmt::countOf(t.votes, QStringLiteral("vote"), QStringLiteral("votes")), t.id));
            it->setData(Qt::UserRole, t.id);
            it->setData(Qt::UserRole + 1, t.title);
            it->setData(Qt::UserRole + 2, t.year);
            list->addItem(it);
        }
        if (list->count() == 0) {
            list->addItem(QStringLiteral("Nothing found."));
            list->item(0)->setFlags(Qt::NoItemFlags);
        }
    };
    connect(search, &QLineEdit::textChanged, &d, fill);
    connect(kind, &QComboBox::currentIndexChanged, &d, fill);
    connect(list, &QListWidget::currentItemChanged, &d, [title, year, id](QListWidgetItem* it) {
        if (!it || !(it->flags() & Qt::ItemIsSelectable)) return;
        title->setText(it->data(Qt::UserRole + 1).toString());
        year->setValue(it->data(Qt::UserRole + 2).toInt());
        id->setText(it->data(Qt::UserRole).toString());
    });
    connect(list, &QListWidget::itemDoubleClicked, &d, [&d](QListWidgetItem* it) {
        if (it->flags() & Qt::ItemIsSelectable) d.accept();
    });
    connect(kind, &QComboBox::currentIndexChanged, &d, [kind, whole, episode] {
        whole->setVisible(episode && kind->currentData().toInt() == int(Release::Episode));
    });
    fill();
    d.resize(620, 560);
    if (d.exec() != QDialog::Accepted) return;
    MediaMatch m;
    m.kind = Release::Kind(kind->currentData().toInt());
    m.title = title->text().trimmed();
    m.year = year->value();
    const QString typedId = id->text().trimmed();
    static const QRegularExpression ttId(QStringLiteral("^tt\\d{7,10}$"));
    m.imdbId = ttId.match(typedId).hasMatch() ? typedId : QString();
    if (!m.isValid()) return;
    if (m.kind == Release::Episode && !episode) {
        log(QStringLiteral("%1 has no season and episode number in its name, so it can't be named as an episode.").arg(row->file.relative));
        return;
    }
    setMatchForTests(sourceRow, m, whole->isVisible() && whole->isChecked());
    log(QStringLiteral("%1 is now matched with %2.").arg(row->file.relative, matchText(m)));
}

void StagingPage::rowMenu(const QPoint& pos)
{
    const QModelIndex at = m_table->indexAt(pos);
    if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
        m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QList<int> rows = selectedSourceRows();
    if (rows.isEmpty()) return;
    const StagingRow* first = m_model->at(rows.first());
    QMenu m(this);
    m.setToolTipsVisible(true);
    menus::setAvailable(m.addAction(QStringLiteral("Choose Match…"), this, [this, rows] { chooseMatch(rows.first()); }), !m_working,
                        QStringLiteral("Wait for the files being made, or stop them."));
    int in = 0;
    for (int r : rows) in += m_model->at(r)->included;
    menus::setAvailable(m.addAction(QStringLiteral("Leave Out"), this, [this, rows] {
        for (int r : rows) m_model->setData(m_model->index(r, StagingModel::File), Qt::Unchecked, Qt::CheckStateRole);
    }), in > 0, rows.size() == 1 ? QStringLiteral("Already left out.") : QStringLiteral("All already left out."));
    menus::setAvailable(m.addAction(QStringLiteral("Include"), this, [this, rows] {
        for (int r : rows) m_model->setData(m_model->index(r, StagingModel::File), Qt::Checked, Qt::CheckStateRole);
    }), in < rows.size(), rows.size() == 1 ? QStringLiteral("Already included.") : QStringLiteral("All already included."));
    m.addSeparator();
    const QString path = first->file.path;
    m.addAction(QStringLiteral("Show in Folder"), this, [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
    const QString target = first->target;
    menus::setAvailable(m.addAction(QStringLiteral("Copy New Name"), this, [target] { QApplication::clipboard()->setText(QDir::toNativeSeparators(target)); }),
                        !target.isEmpty(), QStringLiteral("No new name yet: choose a match first."));
    if (!first->match.imdbId.isEmpty()) {
        const QString id = first->match.imdbId;
        m.addAction(QStringLiteral("Open on IMDb"), this, [id] { QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.imdb.com/title/%1/").arg(id))); });
    }
    m.exec(m_table->viewport()->mapToGlobal(pos));
}

// ---------------------------------------------------------------------------------------------------------------
// Making the Ready folder, and undoing it

void StagingPage::addToReady(bool ask)
{
    if (m_working || m_scanning) return;
    const QString ready = readyFolder();
    QList<core::ReadyItem> items;
    int videos = 0;
    qint64 bytes = 0;
    for (const StagingRow& r : std::as_const(m_model->rows())) {
        if (r.state != StagingRow::Ready) continue;
        const QString target = QDir(ready).filePath(r.target);
        items << core::ReadyItem{r.file.path, target, r.file.bytes};
        ++videos;
        bytes += r.file.bytes;
        if (m_s.stagingSubtitles) {
            const QString base = QFileInfo(target).absoluteDir().filePath(QFileInfo(target).completeBaseName());
            QHash<QString, int> used;
            for (const QString& sub : r.file.subtitles) {
                QString name = core::subtitleName(base, sub, 1);
                const int n = ++used[name];
                if (n > 1) name = core::subtitleName(base, sub, n);
                items << core::ReadyItem{sub, name, QFileInfo(sub).size()};
            }
        }
    }
    if (items.isEmpty()) return;
    if (ask) {
        const bool exists = QFileInfo(ready).isDir();
        QMessageBox box(QMessageBox::Question, QStringLiteral("Add to Ready Folder"),
                        QStringLiteral("Make %1 (%2) in %3?")
                            .arg(core::fmt::countOf(videos, QStringLiteral("video"), QStringLiteral("videos")), core::fmt::size(bytes),
                                 QDir::toNativeSeparators(ready)),
                        QMessageBox::NoButton, this);
        box.setInformativeText((exists ? QString() : QStringLiteral("The folder doesn't exist yet and will be made. ")) +
                               QStringLiteral("Hard links where the drive allows (no extra space), copies elsewhere. The files in "
                                              "the staging folder aren't changed."));
        QPushButton* go = box.addButton(QStringLiteral("Add to Ready Folder"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go) return;
    }
    m_working = true;
    m_stop = std::make_shared<std::atomic_bool>(false);
    m_progress->setValue(0);
    m_progress->show();
    updateButtons();
    log(QStringLiteral("Adding %1 to %2…").arg(core::fmt::countOf(videos, QStringLiteral("video"), QStringLiteral("videos")), QDir::toNativeSeparators(ready)));
    const auto stop = m_stop;
    QPointer<StagingPage> self(this);
    QThread* t = QThread::create([self, items, stop] {
        const core::ReadyResult res = core::makeReady(items, [self, stop](qint64 done, qint64 total, const QString& file) {
            const int permille = total > 0 ? int(done * 1000 / total) : 0;
            QMetaObject::invokeMethod(qApp, [self, permille, file] {
                if (!self) return;
                self->m_progress->setValue(permille);
                self->m_note->setText(file);
            }, Qt::QueuedConnection);
            return !*stop;
        });
        QMetaObject::invokeMethod(qApp, [self, res] {
            if (!self) return;
            self->m_working = false;
            self->m_progress->hide();
            if (!res.created.isEmpty()) {
                QJsonObject run;
                run[QStringLiteral("when")] = QDateTime::currentDateTime().toString(Qt::ISODate);
                run[QStringLiteral("created")] = QJsonArray::fromStringList(res.created);
                run[QStringLiteral("folders")] = QJsonArray::fromStringList(res.folders);
                self->m_runs.append(run);
                while (self->m_runs.size() > 20) self->m_runs.removeFirst();
                self->saveMemory();
            }
            self->log(QStringLiteral("Done: %1 linked, %2 copied, %3 already there, %4 failed.")
                          .arg(res.linked).arg(res.copied).arg(res.already).arg(res.failed));
            for (const QString& e : res.errors) self->log(e);
            self->computeTargets();
            emit self->readyDone();
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

void StagingPage::undoLast(bool ask)
{
    if (m_working || m_runs.isEmpty()) return;
    const QJsonObject run = m_runs.last();
    QStringList created, folders;
    for (const QJsonValue& v : run.value(QLatin1String("created")).toArray()) created << v.toString();
    for (const QJsonValue& v : run.value(QLatin1String("folders")).toArray()) folders << v.toString();
    if (ask && QMessageBox::question(this, QStringLiteral("Undo Last Run"),
                                     QStringLiteral("Take away the %1 the last run made in the Ready folder? The files in the "
                                                    "staging folder aren't touched.")
                                         .arg(core::fmt::countOf(created.size(), QStringLiteral("file"), QStringLiteral("files"))))
                   != QMessageBox::Yes)
        return;
    QStringList errors;
    const int removed = core::undoReady(created, folders, &errors);
    m_runs.removeLast();
    saveMemory();
    log(QStringLiteral("Undone: %1 removed from the Ready folder.").arg(core::fmt::countOf(removed, QStringLiteral("file"), QStringLiteral("files"))));
    for (const QString& e : std::as_const(errors)) log(e);
    computeTargets();
}

// ---------------------------------------------------------------------------------------------------------------
// IMDb's title list

void StagingPage::downloadImdb()
{
    if (m_imdbBusy) return;
    if (QMessageBox::question(this, QStringLiteral("IMDb Titles"),
                              QStringLiteral("Download IMDb's title list? It's about 250 MB to download, kept as a file of "
                                             "about 60 MB in the app data folder, and takes a minute or two to prepare."))
        != QMessageBox::Yes)
        return;
    QDir().mkpath(m_imdbDir);
    m_imdbBusy = true;
    m_imdbBtn->setEnabled(false);
    emit statusChanged();
    const QList<QPair<QString, QString>> files = {{QString::fromLatin1(core::ImdbIndex::ratingsUrl()), QDir(m_imdbDir).filePath(QStringLiteral("title.ratings.tsv.gz"))},
                                                  {QString::fromLatin1(core::ImdbIndex::basicsUrl()), QDir(m_imdbDir).filePath(QStringLiteral("title.basics.tsv.gz"))}};
    auto next = std::make_shared<std::function<void(int)>>();
    *next = [this, files, next](int i) {
        if (i >= files.size()) {
            buildImdb();
            return;
        }
        auto* out = new QFile(files.at(i).second + QStringLiteral(".part"), this);
        if (!out->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            delete out;
            m_imdbBusy = false;
            m_imdbBtn->setEnabled(true);
            log(QStringLiteral("Can't write to %1.").arg(QDir::toNativeSeparators(m_imdbDir)));
            emit statusChanged();
            return;
        }
        QNetworkRequest req{QUrl(files.at(i).first)};
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* reply = m_net->get(req);
        connect(reply, &QNetworkReply::readyRead, this, [reply, out] { out->write(reply->readAll()); });
        connect(reply, &QNetworkReply::downloadProgress, this, [this, i, files](qint64 got, qint64 total) {
            m_imdbStatus->setText(QStringLiteral("Downloading %1 (%2 of 2): %3 of %4")
                                      .arg(QUrl(files.at(i).first).fileName()).arg(i + 1)
                                      .arg(core::fmt::size(got), total > 0 ? core::fmt::size(total) : QStringLiteral("?")));
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, out, i, files, next] {
            out->write(reply->readAll());
            out->close();
            const bool ok = reply->error() == QNetworkReply::NoError;
            const QString err = reply->errorString();
            reply->deleteLater();
            const QString part = out->fileName();
            out->deleteLater();
            if (!ok) {
                QFile::remove(part);
                m_imdbBusy = false;
                m_imdbBtn->setEnabled(true);
                log(QStringLiteral("Couldn't download IMDb's title list: %1").arg(err));
                updateImdbCard();
                emit statusChanged();
                return;
            }
            QFile::remove(files.at(i).second);
            QFile::rename(part, files.at(i).second);
            (*next)(i + 1);
        });
    };
    log(QStringLiteral("Downloading IMDb's title list…"));
    (*next)(0);
}

void StagingPage::buildImdb()
{
    const QString basics = QDir(m_imdbDir).filePath(QStringLiteral("title.basics.tsv.gz"));
    const QString ratings = QDir(m_imdbDir).filePath(QStringLiteral("title.ratings.tsv.gz"));
    const QString db = imdbDb();
    QPointer<StagingPage> self(this);
    m_imdbStatus->setText(QStringLiteral("Preparing the title list…"));
    QThread* t = QThread::create([self, basics, ratings, db] {
        QString error;
        const bool ok = core::ImdbIndex::build(basics, ratings, db, [self](const QString& text) {
            QMetaObject::invokeMethod(qApp, [self, text] { if (self) self->m_imdbStatus->setText(text); }, Qt::QueuedConnection);
            return !self.isNull();
        }, &error);
        QFile::remove(basics);   // the downloads aren't needed once the list is made
        QFile::remove(ratings);
        QMetaObject::invokeMethod(qApp, [self, ok, error] {
            if (!self) return;
            self->m_imdbBusy = false;
            self->m_imdbBtn->setEnabled(true);
            self->updateImdbCard();
            self->log(ok ? QStringLiteral("IMDb's title list is ready: matching again.") : QStringLiteral("The IMDb title list couldn't be made: %1").arg(error));
            emit self->statusChanged();
            if (ok) self->refresh();
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

// ---------------------------------------------------------------------------------------------------------------
// Remembered between runs

void StagingPage::loadMemory()
{
    QFile f(QDir(appdata::folder()).filePath(QStringLiteral("staging.json")));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QJsonObject files = o.value(QLatin1String("files")).toObject();
    for (auto it = files.begin(); it != files.end(); ++it) m_fileMatches.insert(it.key(), MediaMatch::fromJson(it.value().toObject()));
    const QJsonObject shows = o.value(QLatin1String("shows")).toObject();
    for (auto it = shows.begin(); it != shows.end(); ++it) m_showMatches.insert(it.key(), MediaMatch::fromJson(it.value().toObject()));
    for (const QJsonValue& v : o.value(QLatin1String("left_out")).toArray()) m_leftOut.insert(v.toString());
    for (const QJsonValue& v : o.value(QLatin1String("runs")).toArray()) m_runs << v.toObject();
}

void StagingPage::saveMemory()
{
    QJsonObject files, shows;
    for (auto it = m_fileMatches.cbegin(); it != m_fileMatches.cend(); ++it) files[it.key()] = it.value().toJson();
    for (auto it = m_showMatches.cbegin(); it != m_showMatches.cend(); ++it) shows[it.key()] = it.value().toJson();
    QJsonArray left, runs;
    for (const QString& p : std::as_const(m_leftOut)) left.append(p);
    for (const QJsonObject& r : std::as_const(m_runs)) runs.append(r);
    const QJsonObject o{{QStringLiteral("files"), files}, {QStringLiteral("shows"), shows},
                        {QStringLiteral("left_out"), left}, {QStringLiteral("runs"), runs}};
    QSaveFile f(QDir(appdata::folder()).filePath(QStringLiteral("staging.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
        f.commit();
    }
}

void StagingPage::saveSettingsSoon() { m_saveTimer.start(); }

// ---------------------------------------------------------------------------------------------------------------
// Page

void StagingPage::applyLook()
{
    const themes::Theme& t = themes::forChoice(m_s.theme);
    m_model->setColors(QColor(t.c(QStringLiteral("ok"))), QColor(t.c(QStringLiteral("err"))), QColor(t.c(QStringLiteral("muted"))),
                       QColor(t.c(QStringLiteral("warn"))));
}

void StagingPage::setCardsLocked(bool locked) { m_mover->setLocked(locked); }
void StagingPage::setActivityShown(bool shown) { setCardOpen(kActivity, shown); }
bool StagingPage::activityShown() const { return !m_s.foldedCards.contains(fk(kActivity)); }

void StagingPage::resetView()
{
    for (const QString& t : m_cards.keys()) setCardOpen(t, true, false);
    m_mover->applyOrder(QStringLiteral("left"), {});
    m_mover->applyOrder(QStringLiteral("right"), {});
    updateStretch();
    m_showCombo->setCurrentIndex(0);
    QHeaderView* hh = m_table->horizontalHeader();
    hh->resizeSection(StagingModel::File, 250);
    hh->resizeSection(StagingModel::Match, 240);
    hh->resizeSection(StagingModel::State, 150);
    applyLook();
}

void StagingPage::fitNewName()
{
    QHeaderView* hh = m_table->horizontalHeader();
    int others = 0;
    for (int i = 0; i < StagingModel::ColumnCount; ++i)
        if (i != StagingModel::NewName) others += hh->sectionSize(i);
    const int want = qMax(220, m_table->viewport()->width() - others);
    if (hh->sectionSize(StagingModel::NewName) == want) return;
    m_fitting = true;
    hh->resizeSection(StagingModel::NewName, want);
    m_fitting = false;
}

bool StagingPage::eventFilter(QObject* watched, QEvent* e)
{
    if (m_table && watched == m_table->viewport() && e->type() == QEvent::Resize) {
        m_emptyText->setGeometry(m_table->viewport()->rect().adjusted(20, 20, -20, -20));
        fitNewName();
    }
    return Page::eventFilter(watched, e);
}

void StagingPage::focusSearch()
{
    m_search->setFocus();
    m_search->selectAll();
}

void StagingPage::selectAll() { m_table->selectAll(); }

bool StagingPage::canClose()
{
    if (!m_working) return true;
    if (QMessageBox::question(this, QStringLiteral("Quit"),
                              QStringLiteral("Files are being added to the Ready folder. Stop and quit? What's made so far "
                                             "stays, and Undo Last Run can take it away next time."))
        != QMessageBox::Yes)
        return false;
    if (m_stop) *m_stop = true;
    return true;
}

void StagingPage::saveState()
{
    m_s.stagingTableState = m_table->horizontalHeader()->saveState();
    if (m_stop) *m_stop = true;
}

void StagingPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}
