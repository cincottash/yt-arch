#include "MainWindow.h"

#include "AppData.h"
#include "CardMover.h"
#include "Choices.h"
#include "FileDialogs.h"
#include "Net.h"
#include "Tools.h"
#include "core/Nfo.h"
#include "core/YtDlpEngine.h"
#include "SettingsDialog.h"
#include "Themes.h"
#include "ThumbPreview.h"
#include "VideoModel.h"
#include "VideoTable.h"
#include "core/Format.h"
#include "core/Naming.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QLocale>
#include <QStyle>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTime>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>

using core::Channel;
using core::Status;
using core::Video;

namespace {

const QString kAdd = QStringLiteral("ADD CHANNEL");
const QString kChannels = QStringLiteral("CHANNELS");
const QString kOptions = QStringLiteral("CHANNEL SETTINGS");
const QString kVideos = QStringLiteral("VIDEOS");
const QString kProgress = QStringLiteral("DOWNLOAD PROGRESS");
const QString kActivity = QStringLiteral("ACTIVITY");

enum ChannelRole { IdRole = Qt::UserRole + 1, LineRole, BadgeRole, ToneRole };

// A menu of check marks that stays open when one is clicked (or toggled with Space or Enter), so several can be
// changed in one go. Other items close it as usual.
class StayOpenMenu : public QMenu {
public:
    using QMenu::QMenu;

protected:
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        QAction* a = actionAt(e->position().toPoint());
        if (a && a->isCheckable() && a->isEnabled()) { a->trigger(); return; }
        QMenu::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        QAction* a = activeAction();
        const bool toggleKey = e->key() == Qt::Key_Space || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter;
        if (toggleKey && a && a->isCheckable() && a->isEnabled()) { a->trigger(); return; }
        QMenu::keyPressEvent(e);
    }
};

// A channel in the list: its name, a line about its videos, and a badge at the right (what's left to download).
class ChannelDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex&) const override
    {
        const QFontMetrics fm(o.font);
        return QSize(200, fm.lineSpacing() * 2 + 16);
    }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QPalette& pal = o.palette;
        const bool selected = o.state & QStyle::State_Selected;
        const QRect r = o.rect.adjusted(3, 2, -3, -2);
        if (selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.color(QPalette::Highlight));
            p->drawRoundedRect(r, 5, 5);
        } else if (o.state & QStyle::State_MouseOver) {
            QColor c = pal.color(QPalette::Highlight);
            c.setAlphaF(0.22);
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawRoundedRect(r, 5, 5);
        }
        const QColor text = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Text);
        QColor muted = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::PlaceholderText);
        if (selected) muted.setAlphaF(0.8);
        const QFontMetrics fm(o.font);
        const QString badge = i.data(BadgeRole).toString();
        QFont bf = o.font;
        bf.setBold(true);
        const QFontMetrics bfm(bf);
        const int badgeW = badge.isEmpty() ? 0 : bfm.horizontalAdvance(badge) + 16;
        const QRect textR = r.adjusted(10, 6, -(12 + badgeW), -6);
        p->setFont(bf);
        p->setPen(text);
        p->drawText(QRect(textR.left(), textR.top(), textR.width(), fm.lineSpacing()), Qt::AlignLeft | Qt::AlignVCenter,
                    bfm.elidedText(i.data(Qt::DisplayRole).toString(), Qt::ElideRight, textR.width()));
        p->setFont(o.font);
        p->setPen(muted);
        const QStringList lines = i.data(LineRole).toString().split(QLatin1Char('\n'));
        for (int n = 0; n < lines.size() && n < 2; ++n)
            p->drawText(QRect(textR.left(), textR.top() + fm.lineSpacing() * (n + 1), textR.width(), fm.lineSpacing()),
                        Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(lines.at(n), Qt::ElideRight, textR.width()));
        if (!badge.isEmpty()) {
            const QString tone = i.data(ToneRole).toString();
            QColor fg = i.data(Qt::ForegroundRole).value<QColor>();
            if (!fg.isValid() || selected) fg = text;
            QRect b(0, 0, badgeW, bfm.height() + 4);
            b.moveCenter(QPoint(r.right() - 8 - badgeW / 2, r.center().y()));
            QColor bg = fg;
            bg.setAlphaF(selected ? 0.25 : 0.16);
            p->setPen(Qt::NoPen);
            p->setBrush(bg);
            p->drawRoundedRect(b, b.height() / 2.0, b.height() / 2.0);
            p->setFont(bf);
            p->setPen(fg);
            p->drawText(b, Qt::AlignCenter, badge);
            Q_UNUSED(tone);
        }
        p->restore();
    }
};

QString agoText(const QDateTime& t)
{
    if (!t.isValid()) return QStringLiteral("never checked");
    const qint64 s = t.secsTo(QDateTime::currentDateTime());
    if (s < 90) return QStringLiteral("checked just now");
    if (s < 3600) return QStringLiteral("checked %1 min ago").arg(s / 60);
    if (s < 48 * 3600) return QStringLiteral("checked %1 h ago").arg(s / 3600);
    return QStringLiteral("checked %1 days ago").arg(s / 86400);
}

QComboBox* choiceBox(const QList<QPair<QString, QString>>& items)
{
    auto* c = new QComboBox;
    for (const auto& [value, label] : items) c->addItem(label, value);
    return c;
}

void selectData(QComboBox* c, const QString& value)
{
    const int i = c->findData(value);
    c->setCurrentIndex(i < 0 ? 0 : i);
}

QString kindsText(const QList<QAction*>& acts, const QString& all, const QString& none)
{
    QStringList on;
    for (const QAction* a : acts)
        if (a->isChecked()) on << a->text();
    if (on.size() == acts.size()) return all;
    if (on.isEmpty()) return none;
    return on.join(QStringLiteral(", "));
}

}  // namespace

MainWindow::MainWindow(Settings& s, core::Engine* engine, Tools* tools, QWidget* parent)
    : QMainWindow(parent), m_s(s), m_engine(engine), m_tools(tools)
{
    m_net = new Net(this);
    m_channelsSaveTimer.setSingleShot(true);
    m_channelsSaveTimer.setInterval(800);
    connect(&m_channelsSaveTimer, &QTimer::timeout, this, [this] {
        if (!core::saveChannels(QDir(appdata::folder()).filePath(QStringLiteral("channels.json")), channels()))
            log(QStringLiteral("Couldn't save the channel list in %1.").arg(QDir::toNativeSeparators(appdata::folder())));
    });
    for (Qt::UIEffect e : {Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip, Qt::UI_FadeTooltip})
        m_effectsDefault.insert(int(e), QApplication::isEffectEnabled(e));

    setWindowTitle(QStringLiteral(APP_NAME));
    setWindowIcon(QIcon(QStringLiteral(":/icon.svg")));
    m_queue = new core::DownloadQueue(engine, this);
    m_queue->setParallel(m_s.parallel);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    m_uiTimer.setInterval(400);
    connect(&m_uiTimer, &QTimer::timeout, this, &MainWindow::updateProgress);
    m_themePreviewTimer.setSingleShot(true);
    m_themePreviewTimer.setInterval(90);
    connect(&m_themePreviewTimer, &QTimer::timeout, this, [this] {
        if (!m_themePreviewing.isEmpty()) themes::apply(themes::forChoice(m_themePreviewing), centralWidget());
    });
    connect(&m_autoCheckTimer, &QTimer::timeout, this, [this] {
        QList<int> all;
        for (int i = 0; i < m_channels.size(); ++i) all << i;
        if (!all.isEmpty()) {
            log(QStringLiteral("Checking every channel for new videos (every %1).")
                    .arg(core::fmt::countOf(m_s.autoCheckHours, QStringLiteral("hour"), QStringLiteral("hours"))));
            m_startAfterCheck = m_queue->state() == core::DownloadQueue::State::Idle;
            checkChannels(all);
        }
    });

    auto* central = new QWidget;
    central->setObjectName(QStringLiteral("root"));
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(buildHeader());
    auto* columns = new QWidget;
    auto* h = new QHBoxLayout(columns);
    h->setContentsMargins(12, 12, 12, 12);
    h->setSpacing(12);
    h->addWidget(buildLeft(), 0);
    h->addWidget(buildRight(), 1);
    v->addWidget(columns, 1);
    v->addWidget(buildBottom());
    setCentralWidget(central);
    buildMenus();
    setupCardMover();

    connect(engine, &core::Engine::lookedUp, this, &MainWindow::onLookedUp);
    connect(engine, &core::Engine::lookUpFailed, this, &MainWindow::onLookUpFailed);
    connect(engine, &core::Engine::checked, this, &MainWindow::onChecked);
    connect(engine, &core::Engine::checkFailed, this, &MainWindow::onCheckFailed);
    connect(m_queue, &core::DownloadQueue::jobStarted, this, &MainWindow::onJobStarted);
    connect(m_queue, &core::DownloadQueue::jobFinished, this, &MainWindow::onJobFinished);
    connect(m_queue, &core::DownloadQueue::allDone, this, &MainWindow::onAllDone);
    connect(m_queue, &core::DownloadQueue::jobRetrying, this, [this](const core::Job& job, const QString& error, int attempt) {
        QString note;
        core::YtDlpEngine::classify(error, &note);
        log(QStringLiteral("“%1” failed (%2). Trying again later (attempt %3 of %4).")
                .arg(job.title, note.isEmpty() ? error : note)
                .arg(attempt + 1)
                .arg(m_s.retries + 1));
        if (Channel* c = channelById(job.channelId))
            if (Video* v = c->find(job.videoId)) v->status = Status::Waiting;
        m_model->setProgress(job.videoId, -1);
        m_model->refreshVideo(job.videoId);
    });
    connect(engine, &core::Engine::progress, this, [this](const QString& id, qint64 done, qint64 total) {
        if (total > 0) m_model->setProgress(id, int(done * 100 / total));
    });
    connect(engine, &core::Engine::notice, this, [this](const QString& text) {
        m_banner->setText(text);
        m_banner->show();
        log(text);
    });
    connect(engine, &core::Engine::detail, this, [this](const QString& text) { log(text, true); });
    connect(m_net, &Net::thumbnailReady, this, [this](const QString& id, const QImage& img) {
        if (m_preview->isVisible() && m_preview->videoId() == id) m_preview->setImage(img);
    });
    if (m_tools) {
        connect(m_tools, &Tools::progress, this, [this](const QString& text) {
            log(text, true);
            if (m_queue->state() == core::DownloadQueue::State::Idle) m_progTitle->setText(text);
        });
        connect(m_tools, &Tools::finished, this, [this](bool ok, const QString& error) {
            const QList<std::function<void()>> then = m_afterTools;
            m_afterTools.clear();
            if (auto* yt = qobject_cast<core::YtDlpEngine*>(m_engine)) yt->setTools(m_tools->paths());
            updateProgress();
            if (!ok) {
                log(error);
                m_preparing = false;
                // yt-dlp couldn't update itself: carry on with the copy there is. Anything missing: stop here.
                if (!m_tools->missing().isEmpty()) {
                    m_addBtn->setEnabled(true);
                    m_addBtn->setText(QStringLiteral("Add"));
                    m_lookingUp.clear();
                    m_checking.clear();
                    m_startAfterCheck = false;
                    refreshChannelList();
                    updateButtons();
                    if (m_headless) {
                        finishUnattended(2);
                        return;
                    }
                    QMessageBox::warning(this, QStringLiteral("Download Tools"),
                                         error + QStringLiteral("\n\nSettings, Download Tools can try again."));
                    return;
                }
            }
            for (const auto& f : then) f();
        });
    }
    applyEngineOptions();

    for (const QString& name : m_s.foldedCards) setCardOpen(name, false, false);
    updateStretch();
    applyTheme();
    if (m_s.alwaysOnTop) setWindowFlag(Qt::WindowStaysOnTopHint, true);

    if (!m_s.geometry.isEmpty()) {
        restoreGeometry(m_s.geometry);
    } else {
        const QRect avail = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry() : QRect(0, 0, 1600, 900);
        resize(qMin(1320, avail.width() * 92 / 100), qMin(860, avail.height() * 90 / 100));
    }
    if (!m_s.tableState.isEmpty()) m_table->horizontalHeader()->restoreState(m_s.tableState);

    qApp->installEventFilter(this);   // every window the app opens follows Window Opacity
    applyOpacity();
    if (m_s.autoCheck) m_autoCheckTimer.start(m_s.autoCheckHours * 3600 * 1000);

    m_notKept->setVisible(appdata::isTemporary());
    m_previewPill->setVisible(engine->isSample());
    if (appdata::isTemporary()) log(QStringLiteral("App data isn't kept: settings are lost when the app closes."));
    if (engine->isSample())
        log(QStringLiteral("Preview build: the channels are made up and downloads are simulated. Nothing is downloaded "
                           "and nothing is written to the library folder."));
    updateButtons();
    updateProgress();
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    for (auto it = m_effectsDefault.cbegin(); it != m_effectsDefault.cend(); ++it)
        QApplication::setEffectEnabled(Qt::UIEffect(it.key()), it.value());
}

// ---------------------------------------------------------------------------------------------------------------
// Building the window

QToolButton* MainWindow::linkButton(const QString& text)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("link"));
    b->setText(text);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QFrame* MainWindow::makeCard(const QString& title, QVBoxLayout** body, QLabel** titleLabel)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* lay = new QVBoxLayout(frame);
    lay->setContentsMargins(14, 10, 14, 12);
    lay->setSpacing(8);
    // The title row: a click on it folds the card, a drag from it moves the card (CardMover).
    auto* headRow = new QWidget;
    auto* head = new QHBoxLayout(headRow);
    head->setContentsMargins(0, 0, 0, 0);
    auto* t = new QLabel(title);
    t->setObjectName(QStringLiteral("cardTitle"));
    head->addWidget(t, 1);
    auto* toggle = linkButton(QStringLiteral("Hide ▾"));
    head->addWidget(toggle);
    lay->addWidget(headRow);
    auto* b = new QWidget;
    auto* bl = new QVBoxLayout(b);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(8);
    lay->addWidget(b, 1);
    *body = bl;
    if (titleLabel) *titleLabel = t;
    m_cards.insert(title, {frame, b, toggle, headRow});
    connect(toggle, &QToolButton::clicked, this, [this, title] {
        const Card& c = m_cards[title];
        setCardOpen(title, !c.body->isVisibleTo(c.frame));
    });
    return frame;
}

void MainWindow::setCardOpen(const QString& name, bool open, bool save)
{
    if (!m_cards.contains(name)) return;
    const Card& c = m_cards[name];
    c.body->setVisible(open);
    c.toggle->setText(open ? QStringLiteral("Hide ▾") : QStringLiteral("Show ▴"));
    c.frame->setSizePolicy(QSizePolicy::Preferred, open ? QSizePolicy::Preferred : QSizePolicy::Maximum);
    m_s.foldedCards.removeAll(name);
    if (!open) m_s.foldedCards << name;
    if (name == kActivity && m_showLogAct) {
        const QSignalBlocker block(m_showLogAct);
        m_showLogAct->setChecked(open);
    }
    updateStretch();
    if (save) saveSettingsSoon();
}

void MainWindow::updateStretch()
{
    if (!m_rightCol || !m_leftCol) return;
    const bool videos = !m_s.foldedCards.contains(kVideos);
    const bool activity = !m_s.foldedCards.contains(kActivity);
    m_rightCol->setStretchFactor(m_videosCard, videos ? 4 : 0);
    m_rightCol->setStretchFactor(m_activityCard, activity ? 1 : 0);
    m_rightCol->setStretch(m_rightCol->count() - 1, (videos || activity) ? 0 : 1);
    const bool channels = !m_s.foldedCards.contains(kChannels);
    m_leftCol->setStretchFactor(m_channelsCard, channels ? 1 : 0);
    m_leftCol->setStretch(m_leftCol->count() - 1, channels ? 0 : 1);
}

void MainWindow::setupCardMover()
{
    m_mover = new CardMover(this);
    m_mover->addColumn(QStringLiteral("left"), m_leftCol, m_leftScroll->widget(), m_leftScroll);
    m_mover->addColumn(QStringLiteral("right"), m_rightCol, m_rightWidget, m_rightWidget);
    for (const QString& t : {kAdd, kChannels, kOptions})
        m_mover->addCard(QStringLiteral("left"), m_cards[t].frame, t, m_cards[t].head);
    for (const QString& t : {kVideos, kProgress, kActivity})
        m_mover->addCard(QStringLiteral("right"), m_cards[t].frame, t, m_cards[t].head);
    m_mover->applyOrder(QStringLiteral("left"), m_s.leftCards);
    m_mover->applyOrder(QStringLiteral("right"), m_s.rightCards);
    m_mover->setLocked(m_s.lockCards);
    connect(m_mover, &CardMover::moved, this, [this](const QString& column) {
        if (column == QLatin1String("left")) m_s.leftCards = m_mover->order(column);
        else m_s.rightCards = m_mover->order(column);
        updateStretch();
        saveSettingsSoon();
    });
    connect(m_mover, &CardMover::clicked, this, [this](const QString& title) {
        const Card& c = m_cards[title];
        setCardOpen(title, !c.body->isVisibleTo(c.frame));
    });
}

QWidget* MainWindow::buildHeader()
{
    auto* header = new QFrame;
    header->setObjectName(QStringLiteral("header"));
    auto* h = new QHBoxLayout(header);
    h->setContentsMargins(14, 8, 14, 8);
    h->setSpacing(10);
    auto* icon = new QLabel;
    {
        const qreal dpr = devicePixelRatioF();
        QPixmap pm(QSize(24, 24) * dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        QSvgRenderer(QStringLiteral(":/icon.svg")).render(&p);
        p.end();
        pm.setDevicePixelRatio(dpr);
        icon->setPixmap(pm);
    }
    h->addWidget(icon);
    auto* title = new QLabel(QStringLiteral(APP_NAME));
    title->setObjectName(QStringLiteral("appTitle"));
    h->addWidget(title);
    m_notKept = linkButton(QStringLiteral("Settings Not Kept"));
    m_notKept->setToolTip(QStringLiteral("App data isn't kept: settings and channels are lost when the app closes. Click "
                                         "to choose a folder for them."));
    connect(m_notKept, &QToolButton::clicked, this, [this] {
        QString msg;
        if (appdata::change(this, &msg)) {
            m_notKept->setVisible(appdata::isTemporary());
            saveSettingsSoon();
        }
        if (!msg.isEmpty()) log(msg);
    });
    h->addWidget(m_notKept);
    h->addStretch();
    m_previewPill = new QLabel(QStringLiteral("● Preview: Sample Channels"));
    m_previewPill->setObjectName(QStringLiteral("pill"));
    m_previewPill->setProperty("tone", QStringLiteral("warn"));
    m_previewPill->setToolTip(QStringLiteral("This build shows made-up channels so the window can be tried out. Nothing "
                                             "is downloaded and nothing is written to the library folder."));
    h->addWidget(m_previewPill);
    m_pill = new QLabel;
    m_pill->setObjectName(QStringLiteral("pill"));
    h->addWidget(m_pill);
    return header;
}

QWidget* MainWindow::buildLeft()
{
    auto* col = new QWidget;
    m_leftCol = new QVBoxLayout(col);
    m_leftCol->setContentsMargins(0, 0, 0, 0);
    m_leftCol->setSpacing(12);

    // ADD CHANNEL
    QVBoxLayout* b = nullptr;
    m_leftCol->addWidget(makeCard(kAdd, &b));
    m_urlEdit = new QLineEdit;
    m_urlEdit->setPlaceholderText(QStringLiteral("Paste a Channel Link"));
    m_urlEdit->setClearButtonEnabled(true);
    m_urlEdit->setToolTip(QStringLiteral("A channel's address, such as https://www.youtube.com/@name, or just @name."));
    m_addBtn = new QPushButton(QStringLiteral("Add"));
    auto* row = new QHBoxLayout;
    row->addWidget(m_urlEdit, 1);
    row->addWidget(m_addBtn);
    b->addLayout(row);
    m_addNote = new QLabel;
    m_addNote->setWordWrap(true);
    m_addNote->hide();
    b->addWidget(m_addNote);
    connect(m_addBtn, &QPushButton::clicked, this, &MainWindow::addChannel);
    connect(m_urlEdit, &QLineEdit::returnPressed, this, &MainWindow::addChannel);
    connect(m_urlEdit, &QLineEdit::textChanged, this, [this] { if (m_lookingUp.isEmpty()) m_addNote->hide(); });

    // CHANNELS
    m_channelsCard = makeCard(kChannels, &b);
    m_leftCol->addWidget(m_channelsCard, 1);
    m_channelList = new QListWidget;
    m_channelList->setItemDelegate(new ChannelDelegate(m_channelList));
    m_channelList->setMouseTracking(true);
    m_channelList->setMinimumHeight(3 * (m_channelList->fontMetrics().lineSpacing() * 2 + 16) + 10);   // three channels
    m_channelList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_channelList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    b->addWidget(m_channelList, 1);
    connect(m_channelList, &QListWidget::currentRowChanged, this, [this](int) {
        if (const Channel* c = current()) m_s.selectedChannel = c->id;
        saveSettingsSoon();
        showChannel();
    });
    connect(m_channelList, &QListWidget::customContextMenuRequested, this, &MainWindow::channelMenu);

    // CHANNEL SETTINGS
    m_leftCol->addWidget(makeCard(kOptions, &b));
    m_optionsNote = new QLabel(QStringLiteral("Add a channel to choose its options."));
    m_optionsNote->setObjectName(QStringLiteral("muted"));
    m_optionsNote->setWordWrap(true);
    b->addWidget(m_optionsNote);
    m_optionsBody = new QWidget;
    auto* form = new QFormLayout(m_optionsBody);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_csFolder = new QLineEdit;
    m_csFolder->setPlaceholderText(QStringLiteral("Choose the Library Folder"));
    m_csFolder->setToolTip(QStringLiteral("The folder Jellyfin reads. The channel gets a folder of its own inside it."));
    auto* browse = new QPushButton(QStringLiteral("Browse…"));
    auto* folderBox = new QWidget;
    auto* fv = new QVBoxLayout(folderBox);
    fv->setContentsMargins(0, 0, 0, 0);
    fv->setSpacing(6);
    fv->addWidget(m_csFolder);
    auto* br = new QHBoxLayout;
    br->addStretch();
    br->addWidget(browse);
    fv->addLayout(br);
    form->addRow(QStringLiteral("Save To"), folderBox);
    connect(m_csFolder, &QLineEdit::textChanged, this, &MainWindow::channelOptionsChanged);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the Library Folder"), m_csFolder->text(),
                                                            filedialogs::options(QFileDialog::ShowDirsOnly));
        if (!f.isEmpty()) m_csFolder->setText(QDir::toNativeSeparators(f));
    });

    m_csQuality = choiceBox(qualityChoices());
    m_csQuality->setToolTip(QStringLiteral("The highest quality downloaded. A video that has less comes in the best it has."));
    form->addRow(QStringLiteral("Quality"), m_csQuality);
    m_csFormat = choiceBox(formatChoices());
    m_csFormat->setToolTip(QStringLiteral("MKV keeps every quality as it is. MP4 plays on more devices without Jellyfin "
                                          "converting it."));
    form->addRow(QStringLiteral("Format"), m_csFormat);
    m_csSubs = choiceBox(subtitleChoices());
    m_csSubs->setToolTip(QStringLiteral("Subtitles in this language, when the video has them."));
    form->addRow(QStringLiteral("Subtitles"), m_csSubs);
    m_csSponsors = choiceBox(sponsorChoices());
    m_csSponsors->setToolTip(QStringLiteral("Sponsor segments as marked by SponsorBlock's community: kept, marked as "
                                            "chapters, or cut out of the video."));
    form->addRow(QStringLiteral("Sponsor Segments"), m_csSponsors);
    for (QComboBox* c : {m_csQuality, m_csFormat, m_csSubs, m_csSponsors})
        connect(c, &QComboBox::currentIndexChanged, this, &MainWindow::channelOptionsChanged);

    m_csNewBtn = new QToolButton;
    m_csNewBtn->setObjectName(QStringLiteral("tool"));
    m_csNewBtn->setPopupMode(QToolButton::InstantPopup);
    m_csNewBtn->setToolTip(QStringLiteral("Kinds of uploads ticked by themselves when a check finds them, so they're "
                                          "downloaded. Others are listed unticked."));
    auto* newMenu = new StayOpenMenu(m_csNewBtn);
    for (const auto& [key, label] : {QPair<QString, QString>{QStringLiteral("video"), QStringLiteral("Videos")},
                                     {QStringLiteral("short"), QStringLiteral("Shorts")},
                                     {QStringLiteral("stream"), QStringLiteral("Live Streams")}}) {
        QAction* a = newMenu->addAction(label);
        a->setCheckable(true);
        a->setData(key);
        m_csNewKinds << a;
        connect(a, &QAction::toggled, this, &MainWindow::channelOptionsChanged);
    }
    m_csNewBtn->setMenu(newMenu);
    form->addRow(QStringLiteral("Download New"), m_csNewBtn);

    m_csKeep = new QCheckBox(QStringLiteral("Keep Only the Newest"));
    m_csKeep->setToolTip(QStringLiteral("Older videos of this channel are deleted from the library folder once newer ones "
                                        "are downloaded. Off: every video stays."));
    m_csKeepCount = new QSpinBox;
    m_csKeepCount->setRange(1, 10000);
    m_csKeepCount->setValue(50);
    m_csKeepUnit = new QLabel(QStringLiteral("Videos"));
    auto* keepRow = new QWidget;
    auto* kr = new QHBoxLayout(keepRow);
    kr->setContentsMargins(0, 0, 0, 0);
    kr->addWidget(m_csKeep);
    kr->addWidget(m_csKeepCount);
    kr->addWidget(m_csKeepUnit);
    kr->addStretch();
    form->addRow(keepRow);
    connect(m_csKeep, &QCheckBox::toggled, this, [this](bool on) {
        // The one option that deletes files: asked once, when it's turned on.
        const Channel* c = current();
        if (on && !m_loadingOptions && c && c->options.keepNewest == 0) {
            QMessageBox box(QMessageBox::Warning, QStringLiteral("Keep Only the Newest"),
                            QStringLiteral("Keep only the newest %1 videos of %2?").arg(m_csKeepCount->value()).arg(c->name),
                            QMessageBox::NoButton, this);
            box.setInformativeText(QStringLiteral("After each download, older downloaded videos of this channel are deleted "
                                                  "from the library folder, with their info files and pictures."));
            QPushButton* yes = box.addButton(QStringLiteral("Keep Only the Newest"), QMessageBox::AcceptRole);
            box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() != yes) {
                const QSignalBlocker block(m_csKeep);
                m_csKeep->setChecked(false);
                return;
            }
        }
        channelOptionsChanged();
    });
    connect(m_csKeepCount, &QSpinBox::valueChanged, this, [this](int n) {
        m_csKeepUnit->setText(n == 1 ? QStringLiteral("Video") : QStringLiteral("Videos"));
        if (!m_loadingOptions) m_csKeep->setChecked(true);   // typing a number turns the option on
        channelOptionsChanged();
    });
    auto* asDefault = linkButton(QStringLiteral("Use These for New Channels"));
    asDefault->setToolTip(QStringLiteral("Channels added from now on start with these options (also in Settings, New Channels)."));
    connect(asDefault, &QToolButton::clicked, this, [this] {
        const Channel* c = current();
        if (!c) return;
        const QString keepFolder = m_s.defaults.folder;
        m_s.defaults = c->options;
        if (c->options.folder.isEmpty()) m_s.defaults.folder = keepFolder;
        m_s.defaults.keepNewest = 0;   // deleting old videos is never a starting option
        saveSettingsSoon();
        log(QStringLiteral("New channels start with %1's options from now on.").arg(c->name));
    });
    form->addRow(asDefault);
    b->addWidget(m_optionsBody);

    m_leftCol->addStretch(0);

    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* MainWindow::buildRight()
{
    auto* col = new QWidget;
    m_rightWidget = col;
    m_rightCol = new QVBoxLayout(col);
    m_rightCol->setContentsMargins(0, 0, 0, 0);
    m_rightCol->setSpacing(12);

    // VIDEOS
    QVBoxLayout* b = nullptr;
    m_videosCard = makeCard(kVideos, &b, &m_videosTitle);
    m_rightCol->addWidget(m_videosCard, 4);
    auto* bar = new QHBoxLayout;
    bar->setSpacing(8);
    m_showBtn = new QToolButton;
    m_showBtn->setObjectName(QStringLiteral("tool"));
    m_showBtn->setPopupMode(QToolButton::InstantPopup);
    m_showBtn->setToolTip(QStringLiteral("Which kinds of uploads the list shows. Hidden videos still download if they're ticked."));
    auto* showMenu = new StayOpenMenu(m_showBtn);
    for (const auto& [key, label] : {QPair<QString, QString>{QStringLiteral("video"), QStringLiteral("Videos")},
                                     {QStringLiteral("short"), QStringLiteral("Shorts")},
                                     {QStringLiteral("stream"), QStringLiteral("Live Streams")}}) {
        QAction* a = showMenu->addAction(label);
        a->setCheckable(true);
        a->setData(key);
        a->setChecked(m_s.showKinds.contains(key));
        m_showKinds << a;
        connect(a, &QAction::toggled, this, [this] {
            m_s.showKinds.clear();
            for (const QAction* x : std::as_const(m_showKinds))
                if (x->isChecked()) m_s.showKinds << x->data().toString();
            m_filter->setKinds(m_s.showKinds);
            updateShowButton();
            updateSummary();
            saveSettingsSoon();
        });
    }
    showMenu->addSeparator();
    showMenu->addAction(QStringLiteral("Show All"), this, [this] {
        for (QAction* a : std::as_const(m_showKinds)) a->setChecked(true);
    });
    m_showBtn->setMenu(showMenu);
    bar->addWidget(m_showBtn);
    auto* upl = new QLabel(QStringLiteral("Uploaded"));
    bar->addWidget(upl);
    m_rangeCombo = choiceBox({{QStringLiteral("any"), QStringLiteral("Any Time")},
                              {QStringLiteral("week"), QStringLiteral("Past Week")},
                              {QStringLiteral("month"), QStringLiteral("Past Month")},
                              {QStringLiteral("year"), QStringLiteral("Past Year")}});
    selectData(m_rangeCombo, m_s.uploadedRange);
    bar->addWidget(m_rangeCombo);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Search Titles"));
    m_search->setClearButtonEnabled(true);
    bar->addWidget(m_search, 1);
    b->addLayout(bar);

    m_model = new VideoModel(this);
    m_filter = new VideoFilter(this);
    m_filter->setSourceModel(m_model);
    m_filter->setSortRole(VideoModel::SortRole);
    m_filter->setKinds(m_s.showKinds);
    m_filter->setRange(m_s.uploadedRange);
    m_table = new VideoTable;
    m_table->setModel(m_filter);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(VideoModel::Uploaded, Qt::DescendingOrder);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(30);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // Every column's width can be dragged. The Title column takes what's left of the list's width when the window
    // or another column changes size; dragging Title's own edge sets its width.
    QHeaderView* hh = m_table->horizontalHeader();
    hh->setSectionResizeMode(QHeaderView::Interactive);
    hh->setStretchLastSection(false);
    hh->setMinimumSectionSize(50);
    hh->setSectionsMovable(false);
    connect(hh, &QHeaderView::sectionResized, this, [this](int section, int, int) {
        if (m_fittingColumns) return;
        if (section != VideoModel::Title) fitTitleColumn();
        saveSettingsSoon();
    });
    hh->resizeSection(VideoModel::Uploaded, 110);
    hh->resizeSection(VideoModel::Length, 80);
    hh->resizeSection(VideoModel::Size, 90);
    hh->resizeSection(VideoModel::State, 140);
    hh->setHighlightSections(false);
    m_table->setMinimumHeight(170);
    b->addWidget(m_table, 1);
    m_preview = new ThumbPreview(m_table->viewport());
    m_emptyText = new QLabel(m_table->viewport());
    m_emptyText->setObjectName(QStringLiteral("emptyText"));
    m_emptyText->setAlignment(Qt::AlignCenter);
    m_emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_table->viewport()->installEventFilter(this);   // keeps the empty text centred

    connect(m_rangeCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_s.uploadedRange = m_rangeCombo->currentData().toString();
        m_filter->setRange(m_s.uploadedRange);
        updateSummary();
        saveSettingsSoon();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_filter->setText(t);
        updateSummary();
    });
    connect(m_model, &VideoModel::chosenChanged, this, [this] {
        updateSummary();
        refreshChannelList();
        updateButtons();
        saveChannelsSoon();
    });
    connect(m_table, &VideoTable::hoveredRow, this, &MainWindow::showPreview);
    connect(m_table, &VideoTable::toggleRequested, this, &MainWindow::toggleSelected);
    connect(m_table, &QWidget::customContextMenuRequested, this, &MainWindow::videoMenu);
    connect(m_table, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& i) {
        if (i.column() == VideoModel::Title) return;   // the check box takes the click
        const QModelIndex s = m_filter->mapToSource(i);
        if (const Video* v = m_model->videoAt(s.row()))
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.youtube.com/watch?v=") + v->id));
    });

    auto* foot = new QHBoxLayout;
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    m_summary->setWordWrap(true);
    foot->addWidget(m_summary, 1);
    auto* all = new QPushButton(QStringLiteral("Choose All"));
    all->setToolTip(QStringLiteral("Ticks every video the list shows now (the filters above decide which)."));
    auto* none = new QPushButton(QStringLiteral("Choose None"));
    none->setToolTip(QStringLiteral("Unticks every video the list shows now. Downloaded files stay where they are."));
    connect(all, &QPushButton::clicked, this, [this] { chooseVisible(true); });
    connect(none, &QPushButton::clicked, this, [this] { chooseVisible(false); });
    foot->addWidget(all);
    foot->addWidget(none);
    b->addLayout(foot);

    // DOWNLOAD PROGRESS
    m_progressCard = makeCard(kProgress, &b);
    m_rightCol->addWidget(m_progressCard, 0);
    m_banner = new QLabel;
    m_banner->setObjectName(QStringLiteral("banner"));
    m_banner->setWordWrap(true);
    m_banner->hide();
    b->addWidget(m_banner);
    m_progTitle = new QLabel;
    m_progTitle->setWordWrap(true);
    b->addWidget(m_progTitle);
    m_progBar = new QProgressBar;
    m_progBar->setRange(0, 1000);
    m_progBar->setTextVisible(false);
    b->addWidget(m_progBar);
    auto* stats = new QHBoxLayout;
    m_progStats = new QLabel;
    m_progStats->setObjectName(QStringLiteral("muted"));
    m_progBytes = new QLabel;
    m_progBytes->setObjectName(QStringLiteral("muted"));
    m_progBytes->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    stats->addWidget(m_progStats, 1);
    stats->addWidget(m_progBytes);
    b->addLayout(stats);

    // ACTIVITY
    m_activityCard = makeCard(kActivity, &b);
    m_rightCol->addWidget(m_activityCard, 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);

    m_rightCol->addStretch(0);
    updateShowButton();
    return col;
}

QWidget* MainWindow::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    h->setSpacing(10);
    m_checkBtn = new QPushButton(QStringLiteral("Check for New Videos"));
    m_checkBtn->setToolTip(QStringLiteral("Lists every channel's uploads again and adds the new ones."));
    connect(m_checkBtn, &QPushButton::clicked, this, [this] {
        QList<int> all;
        for (int i = 0; i < m_channels.size(); ++i) all << i;
        checkChannels(all);
    });
    h->addWidget(m_checkBtn);
    h->addStretch();
    m_startNote = new QLabel;
    m_startNote->setObjectName(QStringLiteral("muted"));
    h->addWidget(m_startNote);
    m_startBtn = new QPushButton(QStringLiteral("Start Download"));
    m_startBtn->setObjectName(QStringLiteral("primary"));
    m_pauseBtn = new QPushButton(QStringLiteral("Pause Download"));
    m_stopBtn = new QPushButton(QStringLiteral("Stop Download"));
    m_stopBtn->setToolTip(QStringLiteral("Ends the download. Videos not downloaded yet stay ticked for the next Start."));
    connect(m_startBtn, &QPushButton::clicked, this, &MainWindow::startDownload);
    connect(m_pauseBtn, &QPushButton::clicked, this, &MainWindow::pauseDownload);
    connect(m_stopBtn, &QPushButton::clicked, this, &MainWindow::stopDownload);
    h->addWidget(m_startBtn);
    h->addWidget(m_pauseBtn);
    h->addWidget(m_stopBtn);
    return bar;
}

void MainWindow::buildMenus()
{
    QMenuBar* mb = menuBar();

    // File
    QMenu* file = mb->addMenu(QStringLiteral("&File"));
    QAction* add = file->addAction(QStringLiteral("&Add Channel…"), this, [this] {
        setCardOpen(kAdd, true);
        m_leftScroll->ensureWidgetVisible(m_urlEdit);
        m_urlEdit->setFocus();
        m_urlEdit->selectAll();
    });
    add->setShortcut(QKeySequence::New);
    QAction* openLib = file->addAction(QStringLiteral("&Open Library Folder"), this, [this] {
        const Channel* c = current();
        openFolder(c && !c->options.folder.isEmpty() ? c->options.folder : m_s.defaults.folder);
    });
    openLib->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
    file->addSeparator();
    QAction* settings = file->addAction(QStringLiteral("&Settings…"), this, [this] { openSettings(0); });
    settings->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    file->addAction(QStringLiteral("Change App &Data Folder…"), this, [this] {
        QString msg;
        if (appdata::change(this, &msg)) {
            m_notKept->setVisible(appdata::isTemporary());
            saveSettingsSoon();
        }
        if (!msg.isEmpty()) log(msg);
    });
    file->addAction(QStringLiteral("&Reset Settings to Defaults…"), this, &MainWindow::resetSettings);
    file->addSeparator();
    QAction* quit = file->addAction(QStringLiteral("&Quit"), this, &QWidget::close);
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));

    // Channels
    QMenu* chan = mb->addMenu(QStringLiteral("&Channels"));
    auto mirror = [this](QMenu* menu, const QString& text, std::function<QPushButton*()> btn, const QKeySequence& keys = {}) {
        QAction* a = menu->addAction(text);
        if (!keys.isEmpty()) a->setShortcut(keys);
        connect(a, &QAction::triggered, this, [btn] { if (btn()->isEnabled()) btn()->click(); });
        m_buttonActions.append({a, btn});
        return a;
    };
    mirror(chan, QStringLiteral("Check for &New Videos"), [this] { return m_checkBtn; }, QKeySequence(Qt::Key_F5));
    QAction* checkOne = chan->addAction(QStringLiteral("Check &Selected Channel Only"), this, [this] {
        if (currentIndex() >= 0) checkChannels({currentIndex()});
    });
    checkOne->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F5));
    m_channelActions << checkOne;
    chan->addSeparator();
    m_channelActions << chan->addAction(QStringLiteral("Open Channel &Folder"), this, [this] {
        const Channel* c = current();
        if (!c) return;
        openFolder(QDir(c->options.folder).filePath(core::naming::safeName(c->name, 80)));
    });
    m_channelActions << chan->addAction(QStringLiteral("Open Channel on &YouTube"), this, [this] {
        if (const Channel* c = current()) QDesktopServices::openUrl(QUrl(c->url));
    });
    chan->addSeparator();
    QAction* up = chan->addAction(QStringLiteral("Move &Up"), this, [this] { moveChannel(currentIndex(), -1); });
    up->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Up));
    QAction* down = chan->addAction(QStringLiteral("Move &Down"), this, [this] { moveChannel(currentIndex(), 1); });
    down->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Down));
    m_channelActions << up << down;
    chan->addSeparator();
    m_removeAct = chan->addAction(QStringLiteral("&Remove Channel…"), this, [this] { removeChannel(currentIndex()); });
    connect(chan, &QMenu::aboutToShow, this, [this, up, down] {
        const int i = currentIndex();
        for (QAction* a : std::as_const(m_channelActions)) a->setEnabled(i >= 0);
        up->setEnabled(i > 0);
        down->setEnabled(i >= 0 && i < m_channels.size() - 1);
        m_removeAct->setEnabled(i >= 0 && m_queue->state() == core::DownloadQueue::State::Idle);
        for (auto& [act, btn] : m_buttonActions) act->setEnabled(btn() && btn()->isEnabled());
    });

    // Download
    QMenu* dl = mb->addMenu(QStringLiteral("&Download"));
    mirror(dl, QStringLiteral("&Start Download"), [this] { return m_startBtn; }, QKeySequence(QStringLiteral("Ctrl+Return")));
    QAction* pauseAct = mirror(dl, QStringLiteral("&Pause Download"), [this] { return m_pauseBtn; }, QKeySequence(QStringLiteral("Ctrl+P")));
    mirror(dl, QStringLiteral("S&top Download"), [this] { return m_stopBtn; });
    dl->addSeparator();
    m_retryAct = dl->addAction(QStringLiteral("Try &Failed Videos Again"), this, &MainWindow::retryFailed);
    dl->addSeparator();
    QMenu* after = dl->addMenu(QStringLiteral("&After Download"));
    m_afterGroup = new QActionGroup(this);
    for (const auto& [key, label] : {QPair<QString, QString>{QStringLiteral("nothing"), QStringLiteral("Do Nothing")},
                                     {QStringLiteral("quit"), QStringLiteral("Close " APP_NAME)},
                                     {QStringLiteral("sleep"), QStringLiteral("Sleep")},
                                     {QStringLiteral("shutdown"), QStringLiteral("Shut Down")}}) {
        QAction* a = after->addAction(label);
        a->setCheckable(true);
        a->setData(key);
        a->setChecked(m_s.afterDownload == key);
        m_afterGroup->addAction(a);
        const QString k = key;
        connect(a, &QAction::triggered, this, [this, k] { m_s.afterDownload = k; saveSettingsSoon(); });
    }
    after->setToolTipsVisible(true);
    connect(dl, &QMenu::aboutToShow, this, [this, pauseAct] {
        for (auto& [act, btn] : m_buttonActions) act->setEnabled(btn() && btn()->isEnabled());
        pauseAct->setText(m_queue->state() == core::DownloadQueue::State::Paused ? QStringLiteral("&Resume Download")
                                                                                   : QStringLiteral("&Pause Download"));
        int failed = 0;
        for (const auto& c : std::as_const(m_channels)) failed += c->count(Status::Failed);
        m_retryAct->setEnabled(failed > 0 && m_queue->state() == core::DownloadQueue::State::Idle);
    });

    // View
    m_viewMenu = mb->addMenu(QStringLiteral("&View"));
    QMenu* theme = m_viewMenu->addMenu(QStringLiteral("&Theme"));
    m_themeGroup = new QActionGroup(this);
    m_themeGroup->setExclusive(true);
    for (const QString& g : themes::groups()) {
        QMenu* sub = theme->addMenu(g);
        QList<const themes::Theme*> list;
        for (const themes::Theme& t : themes::all())
            if (t.group == g) list << &t;
        std::sort(list.begin(), list.end(), [](auto* a, auto* b) { return a->name.compare(b->name, Qt::CaseInsensitive) < 0; });
        for (auto* t : list) addThemeAction(sub, t->name, t->key);
    }
    addThemeAction(theme, QStringLiteral("Match Operating System"), QStringLiteral("system"));
    connect(m_viewMenu, &QMenu::aboutToHide, this, [this] { endThemePreview(); });
    connect(theme, &QMenu::aboutToHide, this, [this] { endThemePreview(); });
    connect(theme, &QMenu::hovered, this, [this](QAction* a) {
        const bool isTheme = !a->menu() && m_themeGroup->actions().contains(a);
        if (!isTheme && !m_themePreviewing.isEmpty() && m_themePreviewing != m_s.theme) previewTheme(m_s.theme);
    });

    QMenu* units = m_viewMenu->addMenu(QStringLiteral("&Units"));
    auto unitMenu = [&](const QString& title, const QList<QPair<QString, QString>>& items, QString& value, QActionGroup*& group) {
        QMenu* m = units->addMenu(title);
        group = new QActionGroup(this);
        for (const auto& [key, label] : items) {
            QAction* a = m->addAction(label);
            a->setCheckable(true);
            a->setData(key);
            a->setChecked(value == key);
            group->addAction(a);
            const QString k = key;
            connect(a, &QAction::triggered, this, [this, k, &value] {
                value = k;
                m_model->setDataUnit(m_s.dataUnit);
                updateSummary();
                refreshChannelList();
                updateProgress();
                saveSettingsSoon();
            });
        }
    };
    unitMenu(QStringLiteral("&Data"), {{QStringLiteral("auto"), QStringLiteral("Automatic")}, {QStringLiteral("MB"), QStringLiteral("MB")},
                                       {QStringLiteral("GB"), QStringLiteral("GB")}},
             m_s.dataUnit, m_dataUnitGroup);
    unitMenu(QStringLiteral("&Speed"), {{QStringLiteral("auto"), QStringLiteral("Automatic")}, {QStringLiteral("MB/s"), QStringLiteral("MB/s")},
                                        {QStringLiteral("Mbit/s"), QStringLiteral("Mbit/s")}},
             m_s.speedUnit, m_speedUnitGroup);

    QMenu* opacity = m_viewMenu->addMenu(QStringLiteral("Window &Opacity"));
    auto* box = new QWidget;
    auto* oh = new QHBoxLayout(box);
    oh->setContentsMargins(12, 6, 12, 6);
    oh->addWidget(new QLabel(QStringLiteral("Opacity")));
    m_opacitySlider = new QSlider(Qt::Horizontal);
    m_opacitySlider->setRange(30, 100);
    m_opacitySlider->setValue(m_s.windowOpacity);
    m_opacitySlider->setMinimumWidth(160);
    oh->addWidget(m_opacitySlider);
    m_opacityValue = new QLabel(QStringLiteral("%1 %").arg(m_s.windowOpacity));
    m_opacityValue->setMinimumWidth(42);
    oh->addWidget(m_opacityValue);
    auto* wa = new QWidgetAction(opacity);
    wa->setDefaultWidget(box);
    opacity->addAction(wa);
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int v) {
        m_s.windowOpacity = v;
        m_opacityValue->setText(QStringLiteral("%1 %").arg(v));
        applyOpacity();
        saveSettingsSoon();
    });

    m_viewMenu->addSeparator();
    m_thumbsAct = m_viewMenu->addAction(QStringLiteral("Video &Thumbnails on Hover"));
    m_thumbsAct->setCheckable(true);
    m_thumbsAct->setChecked(m_s.showThumbnails);
    connect(m_thumbsAct, &QAction::toggled, this, [this](bool on) {
        m_s.showThumbnails = on;
        if (!on) m_preview->hide();
        saveSettingsSoon();
    });
    m_showLogAct = m_viewMenu->addAction(QStringLiteral("Show &Activity Log"));
    m_showLogAct->setCheckable(true);
    m_showLogAct->setChecked(!m_s.foldedCards.contains(kActivity));
    connect(m_showLogAct, &QAction::toggled, this, [this](bool on) { setCardOpen(kActivity, on); });
    m_detailedAct = m_viewMenu->addAction(QStringLiteral("&Detailed Activity Log"));
    m_detailedAct->setCheckable(true);
    m_detailedAct->setChecked(m_s.detailedLog);
    connect(m_detailedAct, &QAction::toggled, this, [this](bool on) { m_s.detailedLog = on; saveSettingsSoon(); });
    m_topAct = m_viewMenu->addAction(QStringLiteral("Always on &Top"));
    m_topAct->setCheckable(true);
    m_topAct->setChecked(m_s.alwaysOnTop);
    connect(m_topAct, &QAction::toggled, this, [this](bool on) {
        m_s.alwaysOnTop = on;
        setWindowFlag(Qt::WindowStaysOnTopHint, on);
        show();
        applyOpacity();
        saveSettingsSoon();
    });
    m_lockAct = m_viewMenu->addAction(QStringLiteral("&Lock Cards"));
    m_lockAct->setCheckable(true);
    m_lockAct->setChecked(m_s.lockCards);
    m_lockAct->setToolTip(QStringLiteral("Cards can't be dragged to another place while this is on."));
    connect(m_lockAct, &QAction::toggled, this, [this](bool on) {
        m_s.lockCards = on;
        if (m_mover) m_mover->setLocked(on);
        saveSettingsSoon();
    });
    m_viewMenu->addSeparator();
    m_viewMenu->addAction(QStringLiteral("&Reset View Options"), this, &MainWindow::resetView);

    // Help
    QMenu* help = mb->addMenu(QStringLiteral("&Help"));
    help->addAction(QStringLiteral("Project &Website"), this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/cincottash/yt-arch")));
    });
    help->addAction(QStringLiteral("&Report a Problem"), this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/cincottash/yt-arch/issues")));
    });
    help->addAction(QStringLiteral("Open App &Data Folder"), this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(appdata::folder()));
    });
    help->addSeparator();
    help->addAction(QStringLiteral("&About " APP_NAME), this, &MainWindow::about);
}

// ---------------------------------------------------------------------------------------------------------------
// Look: themes and opacity

QAction* MainWindow::addThemeAction(QMenu* menu, const QString& text, const QString& key)
{
    QAction* a = menu->addAction(text);
    a->setCheckable(true);
    a->setChecked(m_s.theme == key);
    a->setData(key);
    m_themeGroup->addAction(a);
    connect(a, &QAction::hovered, this, [this, key] { previewTheme(key); });
    connect(a, &QAction::triggered, this, [this, key] {
        m_s.theme = key;
        saveSettingsSoon();
        applyTheme();
    });
    return a;
}

void MainWindow::applyTheme()
{
    QWidget* c = centralWidget();
    if (c && !c->styleSheet().isEmpty()) {
        c->setStyleSheet(QString());
        c->setPalette(QPalette());
    }
    const themes::Theme& t = themes::forChoice(m_s.theme);
    themes::apply(t);
    m_model->setColors(QColor(t.c(QStringLiteral("ok"))), QColor(t.c(QStringLiteral("err"))), QColor(t.c(QStringLiteral("muted"))));
    refreshChannelList();
}

void MainWindow::previewTheme(const QString& key)
{
    m_themePreviewing = key;
    m_themePreviewTimer.start();
}

void MainWindow::endThemePreview()
{
    m_themePreviewTimer.stop();
    if (m_themePreviewing.isEmpty()) return;
    m_themePreviewing.clear();
    QTimer::singleShot(0, this, [this] { applyTheme(); });
}

bool MainWindow::followsOpacity(const QWidget* w) const { return w && w != this && w->isWindow(); }

void MainWindow::applyOpacity()
{
    const double level = m_s.windowOpacity / 100.0;
    filedialogs::opacityPercent() = m_s.windowOpacity;
    if (qAbs(windowOpacity() - level) > 0.01) setWindowOpacity(level);
    const bool solid = level >= 0.995;
    for (auto it = m_effectsDefault.cbegin(); it != m_effectsDefault.cend(); ++it) {
        const bool want = solid && it.value();
        if (QApplication::isEffectEnabled(Qt::UIEffect(it.key())) != want) QApplication::setEffectEnabled(Qt::UIEffect(it.key()), want);
    }
    QList<QWidget*> targets = QApplication::topLevelWidgets();
    for (QMenu* m : findChildren<QMenu*>()) targets << m;
    for (QWidget* w : targets)
        if (followsOpacity(w) && qAbs(w->windowOpacity() - level) > 0.01) w->setWindowOpacity(level);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* e)
{
    if ((e->type() == QEvent::Show || e->type() == QEvent::Polish) && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        if (followsOpacity(w)) w->setWindowOpacity(m_s.windowOpacity / 100.0);
    }
    if (m_table && watched == m_table->viewport() && e->type() == QEvent::Resize) {
        m_emptyText->setGeometry(m_table->viewport()->rect().adjusted(20, 20, -20, -20));
        fitTitleColumn();
    }
    return QMainWindow::eventFilter(watched, e);
}

// ---------------------------------------------------------------------------------------------------------------
// Channels

core::Channel* MainWindow::current() const
{
    const int i = currentIndex();
    return i >= 0 ? m_channels.at(i).get() : nullptr;
}

int MainWindow::currentIndex() const
{
    const int i = m_channelList ? m_channelList->currentRow() : -1;
    return i >= 0 && i < m_channels.size() ? i : -1;
}

core::Channel* MainWindow::channelById(const QString& id) const
{
    for (const auto& c : m_channels)
        if (c->id == id) return c.get();
    return nullptr;
}

void MainWindow::setChannels(const QList<core::Channel>& channels)
{
    m_channels.clear();
    for (const Channel& c : channels) m_channels << std::make_shared<Channel>(c);
    refreshChannelList();
    int select = 0;
    for (int i = 0; i < m_channels.size(); ++i)
        if (m_channels.at(i)->id == m_s.selectedChannel) select = i;
    selectChannel(m_channels.isEmpty() ? -1 : select);
    updateButtons();
    updateProgress();
}

void MainWindow::selectChannel(int index)
{
    m_channelList->setCurrentRow(index);
    showChannel();
}

void MainWindow::refreshChannelList()
{
    if (!m_channelList) return;
    const themes::Theme& t = themes::forChoice(m_s.theme);
    const QSignalBlocker block(m_channelList);
    const int keep = m_channelList->currentRow();
    while (m_channelList->count() > m_channels.size()) delete m_channelList->takeItem(m_channelList->count() - 1);
    while (m_channelList->count() < m_channels.size()) m_channelList->addItem(new QListWidgetItem);
    for (int i = 0; i < m_channels.size(); ++i) {
        const Channel& c = *m_channels.at(i);
        QListWidgetItem* it = m_channelList->item(i);
        it->setText(c.name);
        it->setData(IdRole, c.id);
        const int total = int(c.videos.size());
        const int done = c.count(Status::Done);
        it->setData(LineRole, QStringLiteral("%1 of %2 downloaded")
                                  .arg(core::fmt::count(done), core::fmt::countOf(total, QStringLiteral("video"), QStringLiteral("videos"))));
        const int left = c.toDownload();
        const int failed = c.count(Status::Failed);
        QString badge, tone;
        if (m_checking.contains(c.id)) {
            badge = QStringLiteral("Checking…");
            tone = QStringLiteral("muted");
        } else if (failed > 0 && left == failed) {
            badge = QStringLiteral("%1 Failed").arg(core::fmt::count(failed));
            tone = QStringLiteral("err");
        } else if (left > 0) {
            badge = QStringLiteral("%1 to Go").arg(core::fmt::count(left));
            tone = QStringLiteral("accent");
        } else if (total > 0) {
            badge = QStringLiteral("✓");
            tone = QStringLiteral("ok");
        }
        it->setData(BadgeRole, badge);
        it->setData(ToneRole, tone);
        it->setData(Qt::ForegroundRole, QColor(t.c(tone.isEmpty() ? QStringLiteral("muted") : tone)));
        QString ago = agoText(c.lastChecked);
        ago[0] = ago[0].toUpper();
        QString tip = c.url + QLatin1Char('\n') + ago + QLatin1Char('.');
        if (left > 0) tip += QStringLiteral("\n%1 to download, about %2.")
                                 .arg(core::fmt::countOf(left, QStringLiteral("video"), QStringLiteral("videos")),
                                      core::fmt::size(c.bytesToDownload(), m_s.dataUnit));
        if (failed > 0) tip += QStringLiteral("\n%1 failed: see the Status column.").arg(core::fmt::countOf(failed, QStringLiteral("video"), QStringLiteral("videos")));
        it->setToolTip(tip);
    }
    if (keep >= 0 && keep < m_channelList->count()) m_channelList->setCurrentRow(keep);
    m_channelList->viewport()->update();
}

void MainWindow::showChannel()
{
    Channel* c = current();
    m_preview->hide();
    m_model->setChannel(c);
    m_videosTitle->setText(c ? kVideos + QStringLiteral(" · ") + c->name.toUpper() : kVideos);
    loadChannelOptions();
    updateSummary();
    updateEmptyText();
}

void MainWindow::loadChannelOptions()
{
    const Channel* c = current();
    m_optionsBody->setVisible(c != nullptr);
    m_optionsNote->setVisible(c == nullptr);
    if (!c) return;
    m_loadingOptions = true;
    m_csFolder->setText(QDir::toNativeSeparators(c->options.folder));
    selectData(m_csQuality, c->options.quality);
    selectData(m_csFormat, c->options.format);
    selectData(m_csSubs, c->options.subtitles);
    selectData(m_csSponsors, c->options.sponsors);
    for (QAction* a : std::as_const(m_csNewKinds)) a->setChecked(c->options.newKinds.contains(a->data().toString()));
    m_csNewBtn->setText(kindsText(m_csNewKinds, QStringLiteral("All Kinds"), QStringLiteral("None")));
    m_csKeep->setChecked(c->options.keepNewest > 0);
    m_csKeepCount->setValue(c->options.keepNewest > 0 ? c->options.keepNewest : 50);
    m_loadingOptions = false;
}

void MainWindow::channelOptionsChanged()
{
    if (m_loadingOptions) return;
    Channel* c = current();
    if (!c) return;
    const QString oldQuality = c->options.quality;
    c->options.folder = QDir::fromNativeSeparators(m_csFolder->text().trimmed());
    c->options.quality = m_csQuality->currentData().toString();
    c->options.format = m_csFormat->currentData().toString();
    c->options.subtitles = m_csSubs->currentData().toString();
    c->options.sponsors = m_csSponsors->currentData().toString();
    c->options.newKinds.clear();
    for (const QAction* a : std::as_const(m_csNewKinds))
        if (a->isChecked()) c->options.newKinds << a->data().toString();
    m_csNewBtn->setText(kindsText(m_csNewKinds, QStringLiteral("All Kinds"), QStringLiteral("None")));
    c->options.keepNewest = m_csKeep->isChecked() ? m_csKeepCount->value() : 0;
    if (c->options.quality != oldQuality) {
        // The size estimates follow the quality (videos already downloaded keep theirs).
        for (Video& v : c->videos)
            if (v.status != Status::Done) v.bytes = core::estimateBytes(v.seconds, c->options.quality);
        m_model->refresh();
        refreshChannelList();
    }
    updateSummary();
    updateButtons();
    saveChannelsSoon();
}

void MainWindow::addChannel()
{
    if (!m_lookingUp.isEmpty()) return;
    const QString pasted = m_urlEdit->text().trimmed();
    auto showNote = [this](const QString& text, const QString& tone) {
        m_addNote->setText(text);
        m_addNote->setProperty("tone", tone);
        m_addNote->setObjectName(tone.isEmpty() ? QStringLiteral("muted") : QString());
        m_addNote->style()->unpolish(m_addNote);
        m_addNote->style()->polish(m_addNote);
        m_addNote->show();
    };
    if (pasted.isEmpty()) {
        showNote(QStringLiteral("Paste a channel's link first, such as https://www.youtube.com/@name."), QStringLiteral("err"));
        return;
    }
    const QString url = core::channelUrl(pasted);
    if (url.isEmpty()) {
        showNote(QStringLiteral("This isn't a channel's link. Open the channel on YouTube and copy the address from "
                                "there; it looks like https://www.youtube.com/@name."),
                 QStringLiteral("err"));
        return;
    }
    for (int i = 0; i < m_channels.size(); ++i) {
        if (m_channels.at(i)->url.compare(url, Qt::CaseInsensitive) == 0) {
            selectChannel(i);
            showNote(QStringLiteral("%1 is already in the list.").arg(m_channels.at(i)->name), QString());
            return;
        }
    }
    m_lookingUp = url;
    m_addBtn->setEnabled(false);
    m_addBtn->setText(QStringLiteral("Looking Up…"));
    showNote(QStringLiteral("Looking up %1 and listing its videos…").arg(core::channelLabel(url)), QString());
    log(QStringLiteral("Looking up %1…").arg(url));
    withTools([this, url] { m_engine->lookUp(url); });
}

void MainWindow::onLookedUp(const QString& url, const core::Channel& found)
{
    if (url != m_lookingUp) return;
    m_lookingUp.clear();
    m_addBtn->setEnabled(true);
    m_addBtn->setText(QStringLiteral("Add"));
    m_addNote->hide();
    m_urlEdit->clear();
    for (int i = 0; i < m_channels.size(); ++i) {   // the same channel under another address
        if (m_channels.at(i)->id == found.id) {
            selectChannel(i);
            log(QStringLiteral("%1 is already in the list.").arg(found.name));
            return;
        }
    }
    auto c = std::make_shared<Channel>(found);
    c->options = m_s.defaults;
    c->lastChecked = QDateTime::currentDateTime();
    int limit = int(c->videos.size());
    if (m_s.startWith == QLatin1String("newest10")) limit = 10;
    else if (m_s.startWith == QLatin1String("newest50")) limit = 50;
    else if (m_s.startWith == QLatin1String("none")) limit = 0;
    int chosen = 0;
    for (Video& v : c->videos) {
        v.bytes = core::estimateBytes(v.seconds, c->options.quality);
        v.chosen = chosen < limit && c->options.newKinds.contains(core::kindKey(v.kind));
        chosen += v.chosen;
    }
    const int existing = m_engine->isSample() ? 0 : core::findExisting(*c);   // added again: its videos are found
    if (existing > 0)
        log(QStringLiteral("%1: %2 already in the library folder.")
                .arg(c->name, core::fmt::countOf(existing, QStringLiteral("video"), QStringLiteral("videos"))));
    m_channels << c;
    refreshChannelList();
    selectChannel(int(m_channels.size()) - 1);
    updateButtons();
    updateProgress();
    saveChannelsSoon();
    log(QStringLiteral("Added %1: %2, %3 chosen.")
            .arg(c->name, core::fmt::countOf(c->videos.size(), QStringLiteral("video"), QStringLiteral("videos")), core::fmt::count(chosen)));
}

void MainWindow::onLookUpFailed(const QString& url, const QString& reason)
{
    if (url != m_lookingUp) return;
    m_lookingUp.clear();
    m_addBtn->setEnabled(true);
    m_addBtn->setText(QStringLiteral("Add"));
    m_addNote->setText(reason);
    m_addNote->setProperty("tone", QStringLiteral("err"));
    m_addNote->setObjectName(QString());
    m_addNote->style()->unpolish(m_addNote);
    m_addNote->style()->polish(m_addNote);
    m_addNote->show();
    log(QStringLiteral("Couldn't add %1: %2").arg(url, reason));
}

void MainWindow::checkChannels(const QList<int>& indexes)
{
    int started = 0;
    QList<Channel> toCheck;
    for (int i : indexes) {
        if (i < 0 || i >= m_channels.size()) continue;
        const Channel& c = *m_channels.at(i);
        if (m_checking.contains(c.id)) continue;
        m_checking.insert(c.id);
        toCheck << c;
        ++started;
    }
    if (!started) return;
    withTools([this, toCheck] {
        for (const Channel& c : toCheck)
            if (m_checking.contains(c.id)) m_engine->check(c);
    });
    log(QStringLiteral("Checking %1 for new videos…")
            .arg(started == 1 ? m_channels.at(indexes.first())->name : core::fmt::countOf(started, QStringLiteral("channel"), QStringLiteral("channels"))));
    refreshChannelList();
    updateButtons();
}

void MainWindow::onChecked(const QString& channelId, const core::Channel& fresh)
{
    m_checking.remove(channelId);
    Channel* c = channelById(channelId);
    if (c) {
        const bool shown = c == current();
        if (!fresh.name.isEmpty()) c->name = fresh.name;
        if (!fresh.description.isEmpty()) c->description = fresh.description;
        if (!fresh.avatarUrl.isEmpty()) c->avatarUrl = fresh.avatarUrl;
        if (!fresh.bannerUrl.isEmpty()) c->bannerUrl = fresh.bannerUrl;
        const core::MergeResult r = core::mergeUploads(*c, fresh.videos, true);
        const int found = m_engine->isSample() ? 0 : core::findExisting(*c);
        c->lastChecked = QDateTime::currentDateTime();
        if (shown) {
            m_model->refresh();
            updateSummary();
        }
        if (r.added == 0) log(QStringLiteral("%1: no new videos.").arg(c->name));
        else log(QStringLiteral("%1: %2, %3 chosen for download.")
                     .arg(c->name, core::fmt::countOf(r.added, QStringLiteral("new video"), QStringLiteral("new videos")), core::fmt::count(r.chosen)));
        if (found > 0)
            log(QStringLiteral("%1: %2 already in the library folder.").arg(c->name, core::fmt::countOf(found, QStringLiteral("video"), QStringLiteral("videos"))));
        saveChannelsSoon();
    }
    refreshChannelList();
    updateButtons();
    updateProgress();
    if (m_checking.isEmpty() && m_startAfterCheck) {
        m_startAfterCheck = false;
        startDownload();
    }
}

void MainWindow::onCheckFailed(const QString& channelId, const QString& reason)
{
    m_checking.remove(channelId);
    const Channel* c = channelById(channelId);
    log(QStringLiteral("Couldn't check %1: %2").arg(c ? c->name : channelId, reason));
    refreshChannelList();
    updateButtons();
    if (m_checking.isEmpty() && m_startAfterCheck) {
        m_startAfterCheck = false;
        startDownload();
    }
}

void MainWindow::removeChannel(int index)
{
    if (index < 0 || index >= m_channels.size()) return;
    if (m_queue->state() != core::DownloadQueue::State::Idle) return;
    const QString name = m_channels.at(index)->name;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Remove Channel"),
                    QStringLiteral("Remove %1 from the list?").arg(name), QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("Its downloaded videos stay in the library folder. Adding the channel again "
                                          "later finds them."));
    QPushButton* yes = box.addButton(QStringLiteral("Remove"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != yes) return;
    m_channels.removeAt(index);
    refreshChannelList();
    selectChannel(m_channels.isEmpty() ? -1 : qMin(index, int(m_channels.size()) - 1));
    updateButtons();
    updateProgress();
    saveChannelsSoon();
    log(QStringLiteral("Removed %1 from the list. Its files stay in the library folder.").arg(name));
}

void MainWindow::moveChannel(int index, int by)
{
    const int to = index + by;
    if (index < 0 || to < 0 || to >= m_channels.size()) return;
    m_channels.move(index, to);
    refreshChannelList();
    selectChannel(to);
    saveChannelsSoon();
}

void MainWindow::channelMenu(const QPoint& pos)
{
    QListWidgetItem* it = m_channelList->itemAt(pos);
    if (!it) return;
    m_channelList->setCurrentItem(it);
    const int i = m_channelList->row(it);
    const Channel* c = current();
    if (!c) return;
    QMenu m(this);
    m.addAction(QStringLiteral("Check for New Videos"), this, [this, i] { checkChannels({i}); });
    m.addSeparator();
    m.addAction(QStringLiteral("Open Channel Folder"), this, [this, c] {
        openFolder(QDir(c->options.folder).filePath(core::naming::safeName(c->name, 80)));
    });
    m.addAction(QStringLiteral("Open Channel on YouTube"), this, [c] { QDesktopServices::openUrl(QUrl(c->url)); });
    m.addAction(QStringLiteral("Copy Channel Link"), this, [c] { QGuiApplication::clipboard()->setText(c->url); });
    m.addSeparator();
    m.addAction(QStringLiteral("Move Up"), this, [this, i] { moveChannel(i, -1); })->setEnabled(i > 0);
    m.addAction(QStringLiteral("Move Down"), this, [this, i] { moveChannel(i, 1); })->setEnabled(i < m_channels.size() - 1);
    m.addSeparator();
    QAction* remove = m.addAction(QStringLiteral("Remove Channel…"), this, [this, i] { removeChannel(i); });
    if (m_queue->state() != core::DownloadQueue::State::Idle) {
        remove->setEnabled(false);
        remove->setToolTip(QStringLiteral("Stop the download first."));
        m.setToolTipsVisible(true);
    }
    m.exec(m_channelList->viewport()->mapToGlobal(pos));
}

void MainWindow::openFolder(const QString& folder)
{
    if (folder.isEmpty()) {
        log(QStringLiteral("No library folder is chosen yet: choose one in Channel Settings or in Settings, Library."));
        return;
    }
    if (!QFileInfo(folder).isDir()) {
        if (m_engine->isSample()) {
            log(QStringLiteral("%1 doesn't exist yet. (Preview build: nothing is created.)").arg(QDir::toNativeSeparators(folder)));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Create Folder?"),
                                  QStringLiteral("This folder doesn't exist. Create it?\n\n%1").arg(QDir::toNativeSeparators(folder)))
            != QMessageBox::Yes)
            return;
        if (!QDir().mkpath(folder)) {
            log(QStringLiteral("Couldn't create %1.").arg(QDir::toNativeSeparators(folder)));
            return;
        }
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

// ---------------------------------------------------------------------------------------------------------------
// Videos

QList<int> MainWindow::selectedSourceRows() const
{
    QList<int> rows;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows()) rows << m_filter->mapToSource(i).row();
    std::sort(rows.begin(), rows.end());
    return rows;
}

void MainWindow::setChosen(const QList<int>& rows, bool on)
{
    for (int r : rows) m_model->setData(m_model->index(r, VideoModel::Title), on ? Qt::Checked : Qt::Unchecked, Qt::CheckStateRole);
}

void MainWindow::chooseVisible(bool on)
{
    QList<int> rows;
    for (int r = 0; r < m_filter->rowCount(); ++r) rows << m_filter->mapToSource(m_filter->index(r, 0)).row();
    setChosen(rows, on);
}

void MainWindow::toggleSelected()
{
    const QList<int> rows = selectedSourceRows();
    if (rows.isEmpty()) return;
    bool allOn = true;
    for (int r : rows)
        if (const Video* v = m_model->videoAt(r)) allOn = allOn && v->chosen;
    setChosen(rows, !allOn);
}

void MainWindow::videoMenu(const QPoint& pos)
{
    const QModelIndex at = m_table->indexAt(pos);
    if (at.isValid() && !m_table->selectionModel()->isRowSelected(at.row(), {}))
        m_table->selectionModel()->select(at, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QList<int> rows = selectedSourceRows();
    if (rows.isEmpty()) return;
    Channel* c = current();
    if (!c) return;
    m_preview->hide();
    int chosen = 0, done = 0, failed = 0;
    for (int r : rows) {
        const Video* v = m_model->videoAt(r);
        chosen += v->chosen;
        done += v->status == Status::Done;
        failed += v->status == Status::Failed;
    }
    const bool idle = m_queue->state() == core::DownloadQueue::State::Idle;
    QMenu m(this);
    m.setToolTipsVisible(true);
    QAction* choose = m.addAction(QStringLiteral("Choose"), this, [this, rows] { setChosen(rows, true); });
    choose->setShortcut(QKeySequence(Qt::Key_Space));
    choose->setEnabled(chosen < rows.size());
    m.addAction(QStringLiteral("Leave Out"), this, [this, rows] { setChosen(rows, false); })->setEnabled(chosen > 0);
    m.addSeparator();
    QAction* again = m.addAction(QStringLiteral("Download Again"), this, [this, rows, c] {
        for (int r : rows) {
            Video& v = c->videos[r];
            if (v.status == Status::Done || v.status == Status::Failed) {
                v.status = Status::None;
                v.note.clear();
                v.chosen = true;
            }
        }
        m_model->refresh();
        updateSummary();
        refreshChannelList();
        updateButtons();
        saveChannelsSoon();
    });
    again->setEnabled((done + failed) > 0 && idle);
    if (!idle) again->setToolTip(QStringLiteral("Stop the download first."));
    m.addSeparator();
    const Video* first = m_model->videoAt(rows.first());
    const QString link = QStringLiteral("https://www.youtube.com/watch?v=") + first->id;
    m.addAction(QStringLiteral("Open on YouTube"), this, [link] { QDesktopServices::openUrl(QUrl(link)); });
    m.addAction(QStringLiteral("Copy Link"), this, [this, rows, c] {
        QStringList links;
        for (int r : rows) links << QStringLiteral("https://www.youtube.com/watch?v=") + c->videos.at(r).id;
        QGuiApplication::clipboard()->setText(links.join(QLatin1Char('\n')));
    })->setText(rows.size() == 1 ? QStringLiteral("Copy Link") : QStringLiteral("Copy Links"));
    QAction* show = m.addAction(QStringLiteral("Show in Folder"), this, [this, first] {
        const QString f = first->file;
        openFolder(f.isEmpty() ? QString() : QFileInfo(f).absolutePath());
    });
    show->setEnabled(first->status == Status::Done);
    if (first->status != Status::Done) show->setToolTip(QStringLiteral("Not downloaded yet."));
    m.exec(m_table->viewport()->mapToGlobal(pos));
}

void MainWindow::showPreview(int proxyRow)
{
    if (!m_s.showThumbnails || proxyRow < 0 || proxyRow >= m_filter->rowCount() || m_table->selecting()) {
        m_preview->hide();
        return;
    }
    const QModelIndex src = m_filter->mapToSource(m_filter->index(proxyRow, 0));
    const Video* v = m_model->videoAt(src.row());
    if (!v) {
        m_preview->hide();
        return;
    }
    m_preview->showVideo(*v, v->bytes > 0 ? core::fmt::size(v->bytes, m_s.dataUnit) : QString());
    if (!m_engine->isSample()) {
        const QImage img = m_net->thumbnail(v->id);   // the real thumbnail; until it arrives, the stand-in
        if (!img.isNull()) m_preview->setImage(img);
    }
    const QWidget* vp = m_table->viewport();
    const int w = qBound(220, vp->width() * 34 / 100, 340);
    const int h = qMin(m_preview->heightForWidth(w), qMax(120, vp->height() - 16));
    m_preview->setFixedSize(w, h);
    const int rowTop = m_table->rowViewportPosition(proxyRow), rowBottom = rowTop + m_table->rowHeight(proxyRow);
    int y = rowBottom + 6;
    if (y + h > vp->height() - 8) y = rowTop - h - 6;
    y = qBound(8, y, qMax(8, vp->height() - h - 8));
    // At the list's right edge, below (or above) the hovered row, so the row itself stays readable.
    m_preview->move(qMax(8, vp->width() - w - 12), y);
}

void MainWindow::fitTitleColumn()
{
    QHeaderView* hh = m_table->horizontalHeader();
    int others = 0;
    for (int i = 0; i < VideoModel::ColumnCount; ++i)
        if (i != VideoModel::Title) others += hh->sectionSize(i);
    const int want = qMax(200, m_table->viewport()->width() - others);
    if (hh->sectionSize(VideoModel::Title) == want) return;
    m_fittingColumns = true;
    hh->resizeSection(VideoModel::Title, want);
    m_fittingColumns = false;
}

void MainWindow::updateSummary()
{
    const Channel* c = current();
    if (!c) {
        m_summary->setText(m_channels.isEmpty() ? QStringLiteral("Paste a channel's link in Add Channel to start.")
                                                : QStringLiteral("Choose a channel on the left."));
        updateEmptyText();
        return;
    }
    const int total = int(c->videos.size());
    const int shown = m_filter->rowCount();
    QStringList parts;
    parts << core::fmt::countOf(total, QStringLiteral("video"), QStringLiteral("videos"));
    if (shown != total) parts << QStringLiteral("%1 shown").arg(core::fmt::count(shown));
    parts << QStringLiteral("%1 chosen").arg(core::fmt::count(c->chosenCount()));
    parts << QStringLiteral("%1 downloaded").arg(core::fmt::count(c->count(Status::Done)));
    const int left = c->toDownload();
    if (left > 0)
        parts << QStringLiteral("%1 to download (about %2)")
                     .arg(core::fmt::count(left), core::fmt::size(c->bytesToDownload(), m_s.dataUnit));
    parts << agoText(c->lastChecked);
    m_summary->setText(parts.join(QStringLiteral(" · ")));
    updateEmptyText();
}

void MainWindow::updateEmptyText()
{
    QString text;
    if (m_channels.isEmpty()) text = QStringLiteral("No Channels Added Yet");
    else if (!current()) text = QStringLiteral("No Channel Chosen");
    else if (current()->videos.isEmpty()) text = QStringLiteral("No Videos Found");
    else if (m_filter->rowCount() == 0) text = QStringLiteral("No Videos Match the Filters");
    m_emptyText->setText(text);
    m_emptyText->setVisible(!text.isEmpty());
    m_emptyText->setGeometry(m_table->viewport()->rect().adjusted(20, 20, -20, -20));
}

void MainWindow::updateShowButton()
{
    QStringList shown;
    for (const QAction* a : std::as_const(m_showKinds))
        if (a->isChecked()) shown << a->text();
    QString text;
    if (shown.size() == m_showKinds.size()) text = QStringLiteral("Show: All");
    else if (shown.isEmpty()) text = QStringLiteral("Show: None");
    else text = QStringLiteral("Show: %1").arg(shown.join(QStringLiteral(", ")));
    m_showBtn->setText(text);
    if (QMenu* m = m_showBtn->menu()) {
        const QList<QAction*> acts = m->actions();
        if (!acts.isEmpty()) acts.last()->setEnabled(shown.size() != m_showKinds.size());
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Downloads

void MainWindow::withTools(std::function<void()> then)
{
    if (!m_tools) {
        then();
        return;
    }
    if (m_tools->missing().isEmpty() && !m_tools->busy()) {
        if (auto* yt = qobject_cast<core::YtDlpEngine*>(m_engine)) yt->setTools(m_tools->paths());
        then();
        return;
    }
    m_afterTools << then;
    if (!m_tools->busy()) {
        log(QStringLiteral("Fetching the download tools (%1) into the app data folder. This happens once.")
                .arg(m_tools->missing().join(QStringLiteral(", "))));
        m_tools->ensure();
    }
}

void MainWindow::applyEngineOptions()
{
    core::EngineOptions o;
    o.layout = m_s.layout;
    o.writeNfo = m_s.writeNfo;
    o.saveArt = m_s.saveArt;
    o.embedChapters = m_s.embedChapters;
    o.embedSubtitles = m_s.embedSubtitles;
    o.cookiesBrowser = m_s.cookiesBrowser;
    o.limitBytesPerSecond = qint64(m_s.limitMBps) * 1024 * 1024;
    m_engine->setOptions(o);
    m_queue->setParallel(m_s.parallel);
    m_queue->setRetries(m_s.retries);
    m_queue->setPauseSeconds(m_s.pauseSeconds);
}

void MainWindow::writeChannelArt(const core::Channel& c)
{
    if (m_engine->isSample() || c.folder().isEmpty()) return;
    if (m_s.writeNfo) core::nfo::writeShow(c);
    if (m_s.saveArt) {
        m_net->saveImage(c.avatarUrl, QDir(c.folder()).filePath(QStringLiteral("poster.jpg")));
        m_net->saveImage(c.bannerUrl, QDir(c.folder()).filePath(QStringLiteral("fanart.jpg")));
    }
}

QList<core::Channel> MainWindow::channels() const
{
    QList<Channel> out;
    for (const auto& c : m_channels) out << *c;
    return out;
}

void MainWindow::startDownload()
{
    if (m_queue->state() != core::DownloadQueue::State::Idle || m_preparing) return;
    m_preparing = true;
    updateButtons();
    withTools([this] {
        if (m_tools && m_s.autoUpdateTools && !m_tools->busy()) {
            m_afterTools << [this] { beginDownload(); };
            m_tools->updateYtDlp(true);
        } else {
            beginDownload();
        }
    });
}

void MainWindow::beginDownload()
{
    m_preparing = false;
    if (m_queue->state() != core::DownloadQueue::State::Idle) return;
    m_banner->hide();
    applyEngineOptions();
    QList<core::Job> jobs;
    QStringList noFolder;
    for (const auto& cp : std::as_const(m_channels)) {
        Channel& c = *cp;
        if (c.toDownload() == 0) continue;
        if (c.options.folder.isEmpty()) {
            noFolder << c.name;
            continue;
        }
        for (Video& v : c.videos) {
            if (!v.chosen || v.status == Status::Done || v.status == Status::Unavailable) continue;
            core::Job j;
            j.channelId = c.id;
            j.channelName = c.name;
            j.videoId = v.id;
            j.title = v.title;
            j.bytes = v.bytes;
            j.options = c.options;
            j.showFolder = c.folder();
            j.placeOnDay = core::naming::placeOnDay(c, v);
            j.target = QDir(c.options.folder).filePath(core::naming::relativeBase(c, v, m_s.layout));
            v.status = Status::Waiting;
            v.note.clear();
            jobs << j;
        }
    }
    if (!noFolder.isEmpty()) {
        // Validated on the click too, not only through the disabled button.
        log(QStringLiteral("No library folder chosen for %1: those channels are skipped. Choose one in Channel Settings.")
                .arg(noFolder.join(QStringLiteral(", "))));
    }
    if (jobs.isEmpty()) {
        updateButtons();
        if (m_headless) {
            log(QStringLiteral("Nothing new to download."));
            finishUnattended(0);
        }
        return;
    }
    m_model->refresh();
    m_queue->setParallel(m_s.parallel);
    log(QStringLiteral("Starting the download: %1 from %2, about %3.")
            .arg(core::fmt::countOf(jobs.size(), QStringLiteral("video"), QStringLiteral("videos")))
            .arg(core::fmt::countOf([&] {
                     QSet<QString> ids;
                     for (const core::Job& j : jobs) ids.insert(j.channelId);
                     return ids.size();
                 }(), QStringLiteral("channel"), QStringLiteral("channels")))
            .arg(core::fmt::size([&] {
                     qint64 b = 0;
                     for (const core::Job& j : jobs) b += j.bytes;
                     return b;
                 }(), m_s.dataUnit)));
    m_queue->start(jobs);
    m_uiTimer.start();
    updateButtons();
    updateProgress();
}

void MainWindow::pauseDownload()
{
    if (m_queue->state() == core::DownloadQueue::State::Running) {
        for (const auto& a : m_queue->active()) {
            if (Channel* c = channelById(a.job.channelId))
                if (Video* v = c->find(a.job.videoId)) v->status = Status::Waiting;
            m_model->setProgress(a.job.videoId, -1);
        }
        m_queue->pause();
        log(QStringLiteral("Download paused. Resume carries on where it stopped."));
    } else if (m_queue->state() == core::DownloadQueue::State::Paused) {
        m_queue->resume();
        log(QStringLiteral("Download resumed."));
    }
    m_model->refresh();
    updateButtons();
    updateProgress();
}

void MainWindow::stopDownload()
{
    if (m_queue->state() == core::DownloadQueue::State::Idle) return;
    m_queue->stop();
}

void MainWindow::retryFailed()
{
    if (m_queue->state() != core::DownloadQueue::State::Idle) return;
    int n = 0;
    for (const auto& c : std::as_const(m_channels))
        for (Video& v : c->videos)
            if (v.status == Status::Failed) {
                v.status = Status::None;
                v.note.clear();
                v.chosen = true;
                ++n;
            }
    m_model->refresh();
    refreshChannelList();
    updateSummary();
    log(QStringLiteral("%1 to try again.").arg(core::fmt::countOf(n, QStringLiteral("failed video"), QStringLiteral("failed videos"))));
    startDownload();
}

void MainWindow::onJobStarted(const core::Job& job)
{
    if (Channel* c = channelById(job.channelId))
        if (Video* v = c->find(job.videoId)) v->status = Status::Downloading;
    m_model->setProgress(job.videoId, 0);
    m_model->refreshVideo(job.videoId);
    log(QStringLiteral("Downloading “%1” (%2)…").arg(job.title, job.channelName), true);
}

void MainWindow::onJobFinished(const core::Job& job, const core::Outcome& o)
{
    m_model->setProgress(job.videoId, -1);
    if (Channel* c = channelById(job.channelId)) {
        core::applyOutcome(*c, job.videoId, o);
        if (o.code == core::Outcome::Ok) writeChannelArt(*c);   // tvshow.nfo, poster and background, once
    }
    m_model->refreshVideo(job.videoId);
    if (o.code == core::Outcome::Ok) log(QStringLiteral("Downloaded “%1” (%2).").arg(job.title, job.channelName), true);
    else if (o.code == core::Outcome::Unavailable) log(QStringLiteral("“%1” (%2) isn't available: %3").arg(job.title, job.channelName, o.error));
    else log(QStringLiteral("Couldn't download “%1” (%2): %3").arg(job.title, job.channelName, o.error));
    refreshChannelList();
    updateSummary();
    saveChannelsSoon();
}

void MainWindow::onAllDone(bool stopped)
{
    m_uiTimer.stop();
    // Whatever didn't finish goes back to "to download" for the next Start.
    for (const auto& c : std::as_const(m_channels))
        for (Video& v : c->videos)
            if (v.status == Status::Waiting || v.status == Status::Downloading) v.status = Status::None;
    m_model->refresh();
    refreshChannelList();
    updateSummary();
    const QString counts = QStringLiteral("%1 downloaded, %2 failed")
                               .arg(core::fmt::count(m_queue->finishedCount()), core::fmt::count(m_queue->failedCount()));
    if (stopped) {
        log(QStringLiteral("Download stopped: %1. The rest stays chosen for the next Start.").arg(counts));
    } else {
        log(QStringLiteral("Download finished: %1.").arg(counts));
        if (!m_engine->isSample()) {
            for (const auto& c : std::as_const(m_channels)) {
                const QStringList gone = core::keepNewest(*c);
                if (!gone.isEmpty())
                    log(QStringLiteral("%1: deleted %2 to keep only the newest %3.")
                            .arg(c->name, core::fmt::countOf(gone.size(), QStringLiteral("older video"), QStringLiteral("older videos")))
                            .arg(c->options.keepNewest));
            }
            m_model->refresh();
            refreshChannelList();
            saveChannelsSoon();
        }
        const QString key = secrets::load();
        if (m_s.jellyfinRefresh && m_queue->finishedCount() > 0 && !m_engine->isSample()) {
            if (key.isEmpty()) {
                log(QStringLiteral("Jellyfin wasn't asked to refresh: no API key yet (Settings, Jellyfin Server)."));
            } else {
                m_net->jellyfinRefresh(m_s.jellyfinUrl, key, [this](bool ok, const QString& msg) {
                    log(ok ? msg : QStringLiteral("Jellyfin wasn't refreshed: %1").arg(msg));
                });
            }
        }
    }
    updateButtons();
    updateProgress();
    if (m_headless) {
        // A moment for the Jellyfin refresh's answer, then the end.
        QTimer::singleShot(3000, this, [this] { finishUnattended(m_queue->failedCount() > 0 ? 1 : 0); });
        return;
    }
    if (!stopped && m_s.afterDownload != QLatin1String("nothing")) afterDownload();
}

void MainWindow::afterDownload()
{
    QString what;
    if (m_s.afterDownload == QLatin1String("quit")) what = QStringLiteral("close " APP_NAME);
    else if (m_s.afterDownload == QLatin1String("sleep")) what = QStringLiteral("put the computer to sleep");
    else if (m_s.afterDownload == QLatin1String("shutdown")) what = QStringLiteral("shut the computer down");
    else return;
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("After Download"));
    auto* v = new QVBoxLayout(&d);
    auto* label = new QLabel;
    label->setWordWrap(true);
    v->addWidget(label);
    auto* buttons = new QDialogButtonBox;
    QPushButton* now = buttons->addButton(QStringLiteral("Do It Now"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QStringLiteral("Cancel"), QDialogButtonBox::RejectRole);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    int left = 30;
    auto text = [&] { label->setText(QStringLiteral("The download is finished. In %1 s, " APP_NAME " will %2.").arg(left).arg(what)); };
    text();
    QTimer t;
    t.setInterval(1000);
    connect(&t, &QTimer::timeout, &d, [&] {
        if (--left <= 0) d.accept();
        else text();
    });
    t.start();
    Q_UNUSED(now);
    d.resize(420, d.sizeHint().height());
    if (d.exec() != QDialog::Accepted) {
        log(QStringLiteral("After Download cancelled."));
        return;
    }
    if (m_engine->isSample() && m_s.afterDownload != QLatin1String("quit")) {
        log(QStringLiteral("Preview build: %1 would %2 now; nothing happens in this preview.").arg(QStringLiteral(APP_NAME), what));
        return;
    }
    if (m_s.afterDownload == QLatin1String("quit")) close();
}

void MainWindow::updateButtons()
{
    const auto st = m_queue->state();
    const bool idle = st == core::DownloadQueue::State::Idle;
    int left = 0, channelsLeft = 0;
    QStringList noFolder;
    for (const auto& c : std::as_const(m_channels)) {
        const int n = c->toDownload();
        left += n;
        channelsLeft += n > 0;
        if (n > 0 && c->options.folder.isEmpty()) noFolder << c->name;
    }
    m_startBtn->setEnabled(idle && !m_preparing && left > 0 && noFolder.size() < channelsLeft);
    m_pauseBtn->setEnabled(!idle);
    m_pauseBtn->setText(st == core::DownloadQueue::State::Paused ? QStringLiteral("Resume Download") : QStringLiteral("Pause Download"));
    m_pauseBtn->setToolTip(st == core::DownloadQueue::State::Paused
                               ? QStringLiteral("Carries on where the download stopped.")
                               : QStringLiteral("Stops for now and keeps what's half-done, until Resume or until the app closes."));
    m_stopBtn->setEnabled(!idle);
    m_checkBtn->setEnabled(!m_channels.isEmpty() && m_checking.size() < m_channels.size());
    QString note;
    if (m_preparing) {
        note = QStringLiteral("Getting the download tools ready…");
    } else if (idle) {
        if (m_channels.isEmpty()) note = QStringLiteral("Add a channel first.");
        else if (left == 0) note = QStringLiteral("Nothing to download: tick videos in the list.");
        else if (!noFolder.isEmpty()) note = QStringLiteral("Choose a Save To folder for %1.").arg(noFolder.join(QStringLiteral(", ")));
    }
    m_startNote->setText(note);
    m_startNote->setVisible(!note.isEmpty());
    m_startBtn->setToolTip(m_startBtn->isEnabled() ? QStringLiteral("Downloads every ticked video not downloaded yet, from "
                                                                     "every channel, newest first.")
                                                   : note);

    QString pill, tone;
    if (st == core::DownloadQueue::State::Running) { pill = QStringLiteral("● Downloading"); tone = QStringLiteral("ok"); }
    else if (st == core::DownloadQueue::State::Paused) { pill = QStringLiteral("● Paused"); tone = QStringLiteral("warn"); }
    else if (!m_checking.isEmpty()) { pill = QStringLiteral("● Checking for New Videos"); tone = QStringLiteral("idle"); }
    else { pill = QStringLiteral("● Ready"); tone = QStringLiteral("ok"); }
    m_pill->setText(pill);
    if (m_pill->property("tone").toString() != tone) {
        m_pill->setProperty("tone", tone);
        m_pill->style()->unpolish(m_pill);
        m_pill->style()->polish(m_pill);
    }
}

void MainWindow::updateProgress()
{
    const auto st = m_queue->state();
    if (st == core::DownloadQueue::State::Idle) {
        int left = 0, chans = 0;
        qint64 bytes = 0;
        for (const auto& c : std::as_const(m_channels)) {
            const int n = c->toDownload();
            left += n;
            chans += n > 0;
            bytes += c->bytesToDownload();
        }
        m_progTitle->setText(QStringLiteral("Not downloading."));
        m_progBar->setValue(0);
        m_progStats->setText(left > 0 ? QStringLiteral("%1 waiting in %2, about %3.")
                                            .arg(core::fmt::countOf(left, QStringLiteral("video"), QStringLiteral("videos")),
                                                 core::fmt::countOf(chans, QStringLiteral("channel"), QStringLiteral("channels")),
                                                 core::fmt::size(bytes, m_s.dataUnit))
                                      : QStringLiteral("Every chosen video is downloaded."));
        m_progBytes->clear();
        return;
    }
    const auto& active = m_queue->active();
    QStringList now;
    for (const auto& a : active) {
        const int pct = a.total > 0 ? int(a.done * 100 / a.total) : 0;
        now << QStringLiteral("%1 · %2 (%3 %)").arg(a.job.channelName, a.job.title, QLocale::system().toString(pct));
    }
    if (st == core::DownloadQueue::State::Paused) m_progTitle->setText(QStringLiteral("Paused."));
    else m_progTitle->setText(now.isEmpty() ? QStringLiteral("Starting…") : now.join(QLatin1Char('\n')));
    const qint64 total = qMax<qint64>(1, m_queue->bytesTotal());
    m_progBar->setValue(int(qMin<qint64>(1000, m_queue->bytesDone() * 1000 / total)));
    const int finished = m_queue->finishedCount() + m_queue->failedCount();
    QStringList stats;
    if (st == core::DownloadQueue::State::Running) stats << core::fmt::speed(m_queue->speed(), m_s.speedUnit);
    stats << QStringLiteral("Video %1 of %2").arg(core::fmt::count(qMin(m_queue->total(), finished + 1)), core::fmt::count(m_queue->total()));
    const qint64 secs = m_queue->secondsLeft();
    stats << (secs >= 0 ? QStringLiteral("Time Left %1").arg(core::fmt::timeLeft(secs)) : QStringLiteral("Time Left: Measuring…"));
    m_progStats->setText(stats.join(QStringLiteral(" · ")));
    m_progBytes->setText(QStringLiteral("%1 of ~%2").arg(core::fmt::size(m_queue->bytesDone(), m_s.dataUnit),
                                                         core::fmt::size(m_queue->bytesTotal(), m_s.dataUnit)));
}

// ---------------------------------------------------------------------------------------------------------------
// Settings, view and the rest

void MainWindow::openSettings(int page)
{
    SettingsDialog d(m_s, m_engine->isSample(), [this] {
        applyEngineOptions();
        if (m_s.autoCheck) {
            if (!m_autoCheckTimer.isActive() || m_autoCheckTimer.interval() != m_s.autoCheckHours * 3600 * 1000)
                m_autoCheckTimer.start(m_s.autoCheckHours * 3600 * 1000);
        } else {
            m_autoCheckTimer.stop();
        }
        updateButtons();
    }, m_tools, m_net, this);
    d.showPage(SettingsDialog::Page(page));
    if (d.exec() == QDialog::Accepted) {
        if (d.keyChanged()) {
            if (d.jellyfinKey().isEmpty()) {
                secrets::remove();
                log(QStringLiteral("The Jellyfin API key was removed."));
            } else if (secrets::save(d.jellyfinKey())) {
                log(QStringLiteral("The Jellyfin API key is kept in %1.").arg(secrets::where()));
            } else {
                log(QStringLiteral("Couldn't keep the Jellyfin API key in %1.").arg(secrets::where()));
            }
        }
        saveSettingsSoon();
    }
    if (m_tools) {
        if (auto* yt = qobject_cast<core::YtDlpEngine*>(m_engine)) yt->setTools(m_tools->paths());
    }
}

void MainWindow::resetSettings()
{
    if (QMessageBox::question(this, QStringLiteral("Reset Settings to Defaults"),
                              QStringLiteral("Put every option of the Settings window back to its default? The library "
                                             "folder, the channels and their own options stay as they are."))
        != QMessageBox::Yes)
        return;
    m_s.resetOptions();
    for (QAction* a : m_afterGroup->actions()) a->setChecked(a->data().toString() == m_s.afterDownload);
    m_queue->setParallel(m_s.parallel);
    m_autoCheckTimer.stop();
    saveSettingsSoon();
    log(QStringLiteral("Settings are back to their defaults."));
}

void MainWindow::resetView()
{
    m_s.resetView();
    for (QAction* a : m_themeGroup->actions()) a->setChecked(a->data().toString() == m_s.theme);
    for (const QString& name : m_cards.keys()) setCardOpen(name, true, false);
    {
        const QSignalBlocker b1(m_detailedAct), b2(m_thumbsAct), b3(m_opacitySlider);
        m_detailedAct->setChecked(m_s.detailedLog);
        m_thumbsAct->setChecked(m_s.showThumbnails);
        m_opacitySlider->setValue(m_s.windowOpacity);
        m_opacityValue->setText(QStringLiteral("%1 %").arg(m_s.windowOpacity));
    }
    if (m_topAct->isChecked()) m_topAct->setChecked(false);
    if (m_lockAct->isChecked()) m_lockAct->setChecked(false);
    m_mover->applyOrder(QStringLiteral("left"), {});
    m_mover->applyOrder(QStringLiteral("right"), {});
    updateStretch();
    for (QAction* a : m_dataUnitGroup->actions()) a->setChecked(a->data().toString() == m_s.dataUnit);
    for (QAction* a : m_speedUnitGroup->actions()) a->setChecked(a->data().toString() == m_s.speedUnit);
    for (QAction* a : std::as_const(m_showKinds)) {
        const QSignalBlocker b(a);
        a->setChecked(true);
    }
    m_filter->setKinds(m_s.showKinds);
    updateShowButton();
    selectData(m_rangeCombo, m_s.uploadedRange);
    m_table->horizontalHeader()->resizeSection(VideoModel::Uploaded, 110);
    m_table->horizontalHeader()->resizeSection(VideoModel::Length, 80);
    m_table->horizontalHeader()->resizeSection(VideoModel::Size, 90);
    m_table->horizontalHeader()->resizeSection(VideoModel::State, 140);
    m_table->sortByColumn(VideoModel::Uploaded, Qt::DescendingOrder);
    m_model->setDataUnit(m_s.dataUnit);
    applyTheme();
    applyOpacity();
    updateSummary();
    updateProgress();
    saveSettingsSoon();
}

void MainWindow::saveSettingsSoon() { m_saveTimer.start(); }

void MainWindow::saveChannelsSoon()
{
    if (m_engine->isSample()) return;   // the made-up channels are never saved
    m_channelsSaveTimer.start();
}

void MainWindow::log(const QString& text, bool detailed)
{
    if (m_headless) {   // every line, detailed or not, with the date: the log of an unattended run
        QFile f(QDir(appdata::folder()).filePath(QStringLiteral("update-all.log")));
        if (f.open(QIODevice::Append | QIODevice::Text))
            f.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QStringLiteral("  ") + text + QLatin1Char('\n')).toUtf8());
        fprintf(stdout, "%s\n", text.toLocal8Bit().constData());
        fflush(stdout);
    }
    if (detailed && !m_s.detailedLog) return;
    const QString time = QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat);
    m_log->appendPlainText(time + QStringLiteral("  ") + text);
}

void MainWindow::runUnattended()
{
    m_headless = true;
    log(QStringLiteral("Unattended update: checking %1.").arg(core::fmt::countOf(m_channels.size(), QStringLiteral("channel"), QStringLiteral("channels"))));
    if (m_channels.isEmpty()) {
        finishUnattended(0);
        return;
    }
    QList<int> all;
    for (int i = 0; i < m_channels.size(); ++i) all << i;
    m_startAfterCheck = true;
    checkChannels(all);
}

void MainWindow::finishUnattended(int code)
{
    if (!m_headless) return;
    m_channelsSaveTimer.stop();
    if (!m_engine->isSample()) core::saveChannels(QDir(appdata::folder()).filePath(QStringLiteral("channels.json")), channels());
    log(QStringLiteral("Unattended update finished (exit code %1).").arg(code));
    emit unattendedDone(code);
}

void MainWindow::about()
{
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("About " APP_NAME));
    box.setIconPixmap(QIcon(QStringLiteral(":/icon.svg")).pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral("<b>" APP_NAME "</b> " APP_VERSION));
    box.setInformativeText(QStringLiteral(
        "Downloads YouTube channels into a Jellyfin library.<br><br>"
        "Copyright (C) 2026 cincottash<br>"
        "Free software under the <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">GNU GPL v3.0</a>.<br><br>"
        "Downloads with <a href=\"https://github.com/yt-dlp/yt-dlp\">yt-dlp</a> and "
        "<a href=\"https://ffmpeg.org\">ffmpeg</a>. Sponsor segments from "
        "<a href=\"https://sponsor.ajay.app\">SponsorBlock</a>."));
    box.exec();
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (m_queue->state() != core::DownloadQueue::State::Idle) {
        if (QMessageBox::question(this, QStringLiteral("Quit"),
                                  QStringLiteral("A download is running. Stop it and quit? Videos not downloaded yet stay "
                                                 "chosen for the next time."))
            != QMessageBox::Yes) {
            e->ignore();
            return;
        }
        m_queue->stop();
    }
    m_s.geometry = saveGeometry();
    m_s.tableState = m_table->horizontalHeader()->saveState();
    m_saveTimer.stop();
    m_s.save(appdata::settingsFile());
    QMainWindow::closeEvent(e);
}
