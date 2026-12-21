#include "MainWindow.h"

#include "AppData.h"
#include "Cards.h"
#include "FileDialogs.h"
#include "MenuHelp.h"
#include "Page.h"
#include "PanelEdge.h"
#include "SettingsDialog.h"
#include "Shortcuts.h"
#include "StagingPage.h"
#include "Themes.h"
#include "YouTubePage.h"
#include "core/Format.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <functional>

namespace {

enum SidebarRole { KeyRole = Qt::UserRole + 1, GroupRole, BadgeRole, GlyphRole };

constexpr int kSidebarLeast = 150;   // its edge dragged: at least (the page names still fit) ...
constexpr int kSidebarMost = 360;    // ... and at most

const QString kLockCardsTip = QStringLiteral("Every card stays where it is while this is on: none can be dragged. A card's "
                                             "padlock locks that card alone.");

// The sidebar: small uppercase group titles, and the pages with a sign, their name and a count at the right. Pages
// still to come are shown muted (disabled, with a tooltip saying so).
class SidebarDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        const QFontMetrics fm(o.font);
        return QSize(180, i.data(GroupRole).toBool() ? fm.height() + 18 : fm.height() + 16);
    }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QPalette& pal = o.palette;
        const QRect r = o.rect.adjusted(6, 1, -6, -1);
        if (i.data(GroupRole).toBool()) {
            QFont f = o.font;
            f.setPointSizeF(o.font.pointSizeF() * 0.82);
            f.setBold(true);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 0.6);
            p->setFont(f);
            p->setPen(pal.color(QPalette::PlaceholderText));
            p->drawText(r.adjusted(8, 6, 0, 0), Qt::AlignLeft | Qt::AlignBottom, i.data(Qt::DisplayRole).toString());
            p->restore();
            return;
        }
        const bool enabled = i.flags() & Qt::ItemIsEnabled;
        const bool selected = o.state & QStyle::State_Selected;
        if (selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(pal.color(QPalette::Highlight));
            p->drawRoundedRect(r, 6, 6);
        } else if (enabled && (o.state & QStyle::State_MouseOver)) {
            QColor c = pal.color(QPalette::Highlight);
            c.setAlphaF(0.22);
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawRoundedRect(r, 6, 6);
        }
        QColor text = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Text);
        if (!enabled) text = pal.color(QPalette::PlaceholderText);
        p->setPen(text);
        p->setFont(o.font);
        const QFontMetrics fm(o.font);
        p->drawText(QRect(r.left() + 10, r.top(), 22, r.height()), Qt::AlignVCenter | Qt::AlignHCenter, i.data(GlyphRole).toString());
        const QString badge = i.data(BadgeRole).toString();
        QFont bf = o.font;
        bf.setBold(true);
        const QFontMetrics bfm(bf);
        const int bw = badge.isEmpty() ? 0 : bfm.horizontalAdvance(badge) + 14;
        p->drawText(QRect(r.left() + 38, r.top(), r.width() - 46 - bw, r.height()), Qt::AlignVCenter | Qt::AlignLeft,
                    fm.elidedText(i.data(Qt::DisplayRole).toString(), Qt::ElideRight, r.width() - 46 - bw));
        if (!badge.isEmpty()) {
            QRect b(0, 0, bw, bfm.height() + 2);
            b.moveCenter(QPoint(r.right() - 6 - bw / 2, r.center().y()));
            QColor bg = selected ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Highlight);
            bg.setAlphaF(0.22);
            p->setPen(Qt::NoPen);
            p->setBrush(bg);
            p->drawRoundedRect(b, b.height() / 2.0, b.height() / 2.0);
            p->setFont(bf);
            p->setPen(text);
            p->drawText(b, Qt::AlignCenter, badge);
        }
        p->restore();
    }
};

// Shortcuts of a page's menu work only while that page is shown: the keys are put away and back.
void setShortcutsActive(QMenu* menu, bool active)
{
    for (QAction* a : menu->actions()) {
        if (a->menu()) {
            setShortcutsActive(a->menu(), active);
            continue;
        }
        if (!a->isSeparator()) Shortcuts::setActive(a, active);
    }
}

QString plainTitle(const QMenu* m) { return QString(m->title()).remove(QLatin1Char('&')); }

struct Planned {
    const char* group;
    const char* key;
    const char* title;
    const char* glyph;
};

const Planned kPages[] = {
    {"SOURCES", "youtube", "YouTube", "▶"},   {"SOURCES", "torrents", "Torrents", "⇣"},
    {"LIBRARY", "staging", "Staging", "✎"},   {"LIBRARY", "transfer", "Transfer", "⇄"},
    {"LIBRARY", "server", "Server", "▤"},     {"SYSTEM", "console", "Console", ">_"},
    {"SYSTEM", "network", "Network", "⛨"},
};

}  // namespace

MainWindow::MainWindow(Settings& s, YouTubePage* youtube, StagingPage* staging, const QList<Page*>& more, QWidget* parent)
    : QMainWindow(parent), m_s(s), m_youtube(youtube), m_staging(staging)
{
    for (Qt::UIEffect e : {Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip, Qt::UI_FadeTooltip})
        m_effectsDefault.insert(int(e), QApplication::isEffectEnabled(e));
    setWindowTitle(QStringLiteral(APP_NAME));
    setWindowIcon(QIcon(QStringLiteral(":/icon.svg")));
    core::fmt::setUnits(m_s.dataUnit, m_s.speedUnit);   // View > Units, on every page
    m_shortcuts = new Shortcuts(m_s, this);
    connect(m_shortcuts, &Shortcuts::changed, this, &MainWindow::saveSettingsSoon);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    m_themePreviewTimer.setSingleShot(true);
    m_themePreviewTimer.setInterval(90);
    connect(&m_themePreviewTimer, &QTimer::timeout, this, [this] {
        if (!m_themePreviewing.isEmpty()) themes::apply(themes::forChoice(m_themePreviewing), centralWidget());
    });

    auto* central = new QWidget;
    central->setObjectName(QStringLiteral("root"));
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(buildHeader());
    auto* body = new QWidget;
    auto* h = new QHBoxLayout(body);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    h->addWidget(buildSidebar());
    m_stack = new QStackedWidget;
    h->addWidget(m_stack, 1);
    // The sidebar's edge: dragged, the sidebar gets wider or narrower and the page follows at once (kept between
    // runs); double-click, its usual width. As the left column's edge on every page (Cards), and Biblioglot's panels.
    m_sidebarEdge = new PanelEdge(m_sidebar, 6, 3, "sidebarEdge");
    m_sidebarEdge->moving = [this](int px) { setSidebarWidth(px, false); };
    m_sidebarEdge->done = [this](int px) { setSidebarWidth(px, true); };
    m_sidebarEdge->reset = [this] { setSidebarWidth(kSidebarWidth, true); };
    v->addWidget(body, 1);
    setCentralWidget(central);

    QList<Page*> all = {m_youtube, m_staging};
    all << more;
    for (int i = 0; i < m_sidebar->count(); ++i) {
        QListWidgetItem* it = m_sidebar->item(i);
        const QString key = it->data(KeyRole).toString();
        for (Page* p : std::as_const(all))
            if (p && p->key() == key) addPage(p, it);
    }
    m_youtube->setShortcuts(m_shortcuts);   // its Settings window has the Keyboard Shortcuts page
    buildMenus();
    for (Page* p : std::as_const(m_pages)) p->unitsChanged();   // they were made before the units were set
    connect(m_sidebar, &QListWidget::currentRowChanged, this, [this] { pageChanged(); });
    showPage(m_s.page);
    if (m_stack->currentIndex() < 0 && !m_pages.isEmpty()) showPage(m_pages.first()->key());

    applyTheme();
    if (m_s.alwaysOnTop) setWindowFlag(Qt::WindowStaysOnTopHint, true);
    if (!m_s.geometry.isEmpty()) {
        restoreGeometry(m_s.geometry);
    } else {
        const QRect avail = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->availableGeometry() : QRect(0, 0, 1600, 900);
        resize(qMin(1500, avail.width() * 92 / 100), qMin(880, avail.height() * 90 / 100));
    }
    qApp->installEventFilter(this);   // every window the app opens follows Window Opacity
    applyOpacity();
    m_notKept->setVisible(appdata::isTemporary());
    updateHeader();
    if (appdata::isTemporary()) log(QStringLiteral("App data isn't kept: settings are lost when the app closes."));
}

MainWindow::~MainWindow()
{
    qApp->removeEventFilter(this);
    for (auto it = m_effectsDefault.cbegin(); it != m_effectsDefault.cend(); ++it)
        QApplication::setEffectEnabled(Qt::UIEffect(it.key()), it.value());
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
    m_pageTitle = new QLabel;
    m_pageTitle->setObjectName(QStringLiteral("muted"));
    h->addWidget(m_pageTitle);
    m_notKept = new QToolButton;
    m_notKept->setObjectName(QStringLiteral("link"));
    m_notKept->setText(QStringLiteral("Settings Not Kept"));
    m_notKept->setCursor(Qt::PointingHandCursor);
    m_notKept->setToolTip(QStringLiteral("App data isn't kept: settings and lists are lost when the app closes. Click to "
                                         "choose a folder for them."));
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
    // Lock Cards in plain sight, not only in the View menu, as in Red Dawn and Mandelscape (the user, 2026-12-20:
    // "do it like we do in Mandelscape and Red Dawn"). Shown on the pages that have cards.
    m_lockBox = new QCheckBox(QStringLiteral("Lock Cards"));
    m_lockBox->setToolTip(kLockCardsTip);
    m_lockBox->setChecked(m_s.lockCards);
    connect(m_lockBox, &QCheckBox::toggled, this, [this](bool on) {
        if (m_lockAct) m_lockAct->setChecked(on);   // the menu item does the rest
    });
    h->addWidget(m_lockBox);
    m_samplePill = new QLabel(QStringLiteral("● Sample Channels"));
    m_samplePill->setObjectName(QStringLiteral("pill"));
    m_samplePill->setProperty("tone", QStringLiteral("warn"));
    m_samplePill->setToolTip(QStringLiteral("The YouTube page shows made-up channels (--sample). Nothing is downloaded "
                                            "and nothing is written to the library folder."));
    h->addWidget(m_samplePill);
    m_pill = new QLabel;
    m_pill->setObjectName(QStringLiteral("pill"));
    h->addWidget(m_pill);
    return header;
}

QWidget* MainWindow::buildSidebar()
{
    m_sidebar = new QListWidget;
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    m_sidebar->setItemDelegate(new SidebarDelegate(m_sidebar));
    m_sidebar->setMouseTracking(true);
    m_sidebar->setFixedWidth(qBound(kSidebarLeast, m_s.panelWidth(QStringLiteral("sidebar"), kSidebarWidth), kSidebarMost));
    m_sidebar->setFrameShape(QFrame::NoFrame);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QString group;
    for (const Planned& p : kPages) {
        if (group != QLatin1String(p.group)) {
            group = QString::fromLatin1(p.group);
            auto* g = new QListWidgetItem(group);
            g->setData(GroupRole, true);
            g->setFlags(Qt::NoItemFlags);
            m_sidebar->addItem(g);
        }
        auto* it = new QListWidgetItem(QString::fromLatin1(p.title));
        it->setData(KeyRole, QString::fromLatin1(p.key));
        it->setData(GlyphRole, QString::fromUtf8(p.glyph));
        it->setFlags(Qt::NoItemFlags);   // enabled once its page exists
        it->setToolTip(QStringLiteral("%1 comes in a later build.").arg(QString::fromLatin1(p.title)));
        m_sidebar->addItem(it);
    }
    return m_sidebar;
}

void MainWindow::addPage(Page* page, QListWidgetItem* item)
{
    m_pages << page;
    m_items.insert(page, item);
    m_stack->addWidget(page);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    item->setToolTip(QString());
    connect(page, &Page::badgeChanged, this, &MainWindow::updateBadges);
    connect(page, &Page::statusChanged, this, &MainWindow::updateHeader);
    connect(page, &Page::activityToggled, this, [this, page](bool shown) {
        if (page == m_stack->currentWidget() && m_showLogAct) {
            const QSignalBlocker b(m_showLogAct);
            m_showLogAct->setChecked(shown);
        }
    });
}

void MainWindow::showPage(const QString& key)
{
    for (Page* p : std::as_const(m_pages))
        if (p->key() == key) m_sidebar->setCurrentItem(m_items.value(p));
}

QString MainWindow::currentPage() const
{
    auto* p = qobject_cast<Page*>(m_stack->currentWidget());
    return p ? p->key() : QString();
}

void MainWindow::pageChanged()
{
    QListWidgetItem* it = m_sidebar->currentItem();
    Page* page = nullptr;
    for (auto i = m_items.cbegin(); i != m_items.cend(); ++i)
        if (i.value() == it) page = i.key();
    if (!page) return;
    m_stack->setCurrentWidget(page);
    m_s.page = page->key();
    for (Page* p : std::as_const(m_pages))
        if (QMenu* m = p->toolsMenu()) setShortcutsActive(m, p == page);
    if (m_showLogAct) {
        const QSignalBlocker b(m_showLogAct);
        m_showLogAct->setChecked(page->activityShown());
    }
    if (m_goActions.contains(page->key())) m_goActions.value(page->key())->setChecked(true);
    m_lockBox->setVisible(page->findChild<Cards*>(Qt::FindDirectChildrenOnly) != nullptr);   // not on Console
    updateHeader();
    saveSettingsSoon();
}

void MainWindow::updateHeader()
{
    auto* page = qobject_cast<Page*>(m_stack->currentWidget());
    if (!page) return;
    m_pageTitle->setText(QStringLiteral("›  ") + page->title());
    m_samplePill->setVisible(page == m_youtube && m_youtube->isSample());
    m_pill->setText(page->statusText());
    if (m_pill->property("tone").toString() != page->statusTone()) {
        m_pill->setProperty("tone", page->statusTone());
        m_pill->style()->unpolish(m_pill);
        m_pill->style()->polish(m_pill);
    }
    updateBadges();
}

void MainWindow::updateBadges()
{
    for (auto i = m_items.cbegin(); i != m_items.cend(); ++i) i.value()->setData(BadgeRole, i.key()->badge());
    m_sidebar->viewport()->update();
}

void MainWindow::buildMenus()
{
    QMenuBar* mb = menuBar();

    QMenu* file = mb->addMenu(QStringLiteral("&File"));
    file->addAction(QStringLiteral("Change App &Data Folder…"), this, [this] {
        QString msg;
        if (appdata::change(this, &msg)) {
            m_notKept->setVisible(appdata::isTemporary());
            saveSettingsSoon();
        }
        if (!msg.isEmpty()) log(msg);
    });
    file->addSeparator();
    QAction* quit = file->addAction(QStringLiteral("&Quit"), this, &QWidget::close);
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));

    QMenu* edit = mb->addMenu(QStringLiteral("&Edit"));
    QAction* find = edit->addAction(QStringLiteral("&Find"), this, [this] {
        if (auto* p = qobject_cast<Page*>(m_stack->currentWidget())) p->focusSearch();
    });
    find->setShortcut(QKeySequence::Find);
    edit->addAction(QStringLiteral("Select &All in the List"), this, [this] {
        if (auto* p = qobject_cast<Page*>(m_stack->currentWidget())) p->selectAll();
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
    buildUnitsMenu(m_viewMenu);
    m_youtube->addViewItems(m_viewMenu);   // Video Thumbnails on Hover
    m_viewMenu->addSeparator();
    m_showLogAct = m_viewMenu->addAction(QStringLiteral("Show &Activity Log"));
    m_showLogAct->setCheckable(true);
    m_showLogAct->setToolTip(QStringLiteral("The Activity card of the page shown."));
    connect(m_showLogAct, &QAction::toggled, this, [this](bool on) {
        if (auto* p = qobject_cast<Page*>(m_stack->currentWidget())) p->setActivityShown(on);
    });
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
    m_lockAct->setToolTip(kLockCardsTip);
    connect(m_lockAct, &QAction::toggled, this, [this](bool on) {
        m_s.lockCards = on;
        if (m_lockBox) m_lockBox->setChecked(on);   // the box in the header shows the same
        for (Page* p : std::as_const(m_pages)) p->setCardsLocked(on);
        saveSettingsSoon();
    });
    m_viewMenu->addSeparator();
    m_viewMenu->addAction(QStringLiteral("&Reset View Options"), this, &MainWindow::resetView);
    m_viewMenu->setToolTipsVisible(true);

    // Go: one item per page, in the sidebar's order (Ctrl+1 ...)
    QMenu* go = mb->addMenu(QStringLiteral("&Go"));
    auto* goGroup = new QActionGroup(this);
    int n = 1;
    QString group;
    for (const Planned& p : kPages) {
        if (!group.isEmpty() && group != QLatin1String(p.group)) go->addSeparator();
        group = QString::fromLatin1(p.group);
        const QString key = QString::fromLatin1(p.key);
        QAction* a = go->addAction(QString::fromLatin1(p.title));
        a->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(n++)));
        a->setCheckable(true);
        a->setProperty("command", true);   // its shortcut can be changed, though it's one of a group
        goGroup->addAction(a);
        bool exists = false;
        for (Page* pg : std::as_const(m_pages)) exists = exists || pg->key() == key;
        a->setEnabled(exists);
        if (!exists) a->setToolTip(QStringLiteral("Comes in a later build."));
        connect(a, &QAction::triggered, this, [this, key] { showPage(key); });
        m_goActions.insert(key, a);
    }
    go->setToolTipsVisible(true);

    // Tools: each page's own commands. Shortcuts work only while that page is shown; a command chosen from the menu
    // shows its page first.
    QMenu* tools = mb->addMenu(QStringLiteral("&Tools"));
    for (Page* p : std::as_const(m_pages)) {
        QMenu* m = p->toolsMenu();
        if (!m) continue;
        m->setTitle(p->title());
        tools->addMenu(m);
        connect(m, &QMenu::triggered, this, [this, p] { showPage(p->key()); });
        menus::releaseOnHide(m);   // what its page greyed out while it was open works again (and its keys)
    }

    // Settings: one item per page of the Settings window, in its order, and nothing else (Reset to Defaults… is
    // in the window).
    QMenu* settings = mb->addMenu(QStringLiteral("&Settings"));
    const QStringList pages = {QStringLiteral("&Library…"), QStringLiteral("&New Channels…"), QStringLiteral("&Downloads…"),
                               QStringLiteral("&Jellyfin Server…"), QStringLiteral("&YouTube Sign-In…"), QStringLiteral("Download &Tools…"),
                               QStringLiteral("&Keyboard Shortcuts…")};
    for (int i = 0; i < pages.size(); ++i) {
        QAction* a = settings->addAction(pages.at(i), this, [this, i] { m_youtube->openSettings(i); });
        if (i == 0) a->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    }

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

    // Every command's shortcut can be changed (Settings > Keyboard Shortcuts, or a right-click on it in its menu).
    // A page's commands are listed under Tools and work only while their page is shown.
    for (QMenu* m : {file, edit, m_viewMenu, go}) m_shortcuts->addMenu(m, plainTitle(m), QString());
    for (Page* p : std::as_const(m_pages))
        if (QMenu* m = p->toolsMenu()) m_shortcuts->addMenu(m, plainTitle(tools) + QStringLiteral(" ▸ ") + p->title(), p->key());
    m_shortcuts->addMenu(settings, plainTitle(settings), QString());
    m_shortcuts->addMenu(help, plainTitle(help), QString());
    m_shortcuts->applySaved();

    // Every menu shows its items' tooltips, above all why one is greyed out (menus made later: eventFilter).
    for (QMenu* m : mb->findChildren<QMenu*>()) m->setToolTipsVisible(true);
    for (Page* p : std::as_const(m_pages))
        for (QMenu* m : p->findChildren<QMenu*>()) m->setToolTipsVisible(true);
}

// View > Units: the data unit, the speed unit and how long the download speed is averaged over, on every page.
void MainWindow::buildUnitsMenu(QMenu* view)
{
    QMenu* units = view->addMenu(QStringLiteral("&Units"));
    auto unitMenu = [&](const QString& title, const QList<QPair<QString, QString>>& items, const QString& current,
                        QActionGroup*& group, std::function<void(const QString&)> set) {
        QMenu* m = units->addMenu(title);
        group = new QActionGroup(this);
        for (const auto& [key, label] : items) {
            QAction* a = m->addAction(label);
            a->setCheckable(true);
            a->setData(key);
            a->setChecked(current == key);
            group->addAction(a);
            const QString k = key;
            connect(a, &QAction::triggered, this, [this, k, set] {
                set(k);
                unitsChanged();
                saveSettingsSoon();
            });
        }
        return m;
    };
    unitMenu(QStringLiteral("&Data"),
             {{QStringLiteral("auto"), QStringLiteral("Automatic")}, {QStringLiteral("KB"), QStringLiteral("KB")},
              {QStringLiteral("MB"), QStringLiteral("MB")}, {QStringLiteral("GB"), QStringLiteral("GB")}, {QStringLiteral("TB"), QStringLiteral("TB")}},
             m_s.dataUnit, m_dataUnitGroup, [this](const QString& k) { m_s.dataUnit = k; });
    unitMenu(QStringLiteral("&Speed"),
             {{QStringLiteral("auto"), QStringLiteral("Automatic")}, {QStringLiteral("KB/s"), QStringLiteral("KB/s")},
              {QStringLiteral("MB/s"), QStringLiteral("MB/s")}, {QStringLiteral("Mbit/s"), QStringLiteral("Mbit/s")}},
             m_s.speedUnit, m_speedUnitGroup, [this](const QString& k) { m_s.speedUnit = k; });
    QMenu* avg = unitMenu(QStringLiteral("Speed &Averaging"),
                          {{QStringLiteral("5"), QStringLiteral("5 Seconds")}, {QStringLiteral("10"), QStringLiteral("10 Seconds")},
                           {QStringLiteral("30"), QStringLiteral("30 Seconds")}, {QStringLiteral("60"), QStringLiteral("60 Seconds")}},
                          QString::number(m_s.speedAverageSeconds), m_averageGroup,
                          [this](const QString& k) { m_s.speedAverageSeconds = k.toInt(); });
    avg->setToolTipsVisible(true);
    for (QAction* a : avg->actions())
        a->setToolTip(QStringLiteral("The download speed shown is the average of the last %1 seconds.").arg(a->data().toString()));
}

void MainWindow::unitsChanged()
{
    core::fmt::setUnits(m_s.dataUnit, m_s.speedUnit);
    for (Page* p : std::as_const(m_pages)) p->unitsChanged();
}

// ---------------------------------------------------------------------------------------------------------------
// Look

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
    themes::apply(themes::forChoice(m_s.theme));
    for (Page* p : std::as_const(m_pages)) p->applyLook();
    m_sidebar->viewport()->update();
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
    for (Page* p : std::as_const(m_pages))
        for (QMenu* m : p->findChildren<QMenu*>()) targets << m;
    for (QWidget* w : targets)
        if (followsOpacity(w) && qAbs(w->windowOpacity() - level) > 0.01) w->setWindowOpacity(level);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* e)
{
    if ((e->type() == QEvent::Show || e->type() == QEvent::Polish) && watched->isWidgetType()) {
        auto* w = static_cast<QWidget*>(watched);
        if (followsOpacity(w)) w->setWindowOpacity(m_s.windowOpacity / 100.0);
    }
    // Every menu shows its items' tooltips (Qt's menus hide them unless asked): above all why an item is greyed out.
    if (e->type() == QEvent::Polish)
        if (auto* m = qobject_cast<QMenu*>(watched)) m->setToolTipsVisible(true);
    // A right-click on a command in a menu: its shortcut is changed there and then; the command itself doesn't run.
    // While its small menu is open, the menu under it doesn't hear the pointer leave: the command's row stays marked.
    if (e->type() == QEvent::Leave && m_shortcutMenuMade && watched == m_shortcutMenuMade->parent()) return true;
    if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::ContextMenu) {
        auto* menu = qobject_cast<QMenu*>(watched);
        if (menu && menu != m_shortcutMenuMade) {
            const QPoint at = e->type() == QEvent::ContextMenu ? static_cast<QContextMenuEvent*>(e)->pos()
                                                               : static_cast<QMouseEvent*>(e)->position().toPoint();
            Command* found = m_shortcuts->forAction(menu->actionAt(at));
            if (!found) return QMainWindow::eventFilter(watched, e);   // a separator, a submenu, a theme: as usual
            if (e->type() == QEvent::ContextMenu) return true;          // the mouse's release does it (once)
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() == Qt::RightButton) {
                if (e->type() == QEvent::MouseButtonRelease) {
                    QMenu* keys = shortcutMenu(found, menu);   // its parent is the menu under it
                    if (m_shortcutMenuMade) m_shortcutMenuMade->deleteLater();
                    m_shortcutMenuMade = keys;
                    menu->setActiveAction(found->action);       // the command's row stays highlighted
                    if (!m_interactive) return true;            // tests: made, never opened (they trigger its items)
                    const QAction* chosen = keys->exec(me->globalPosition().toPoint());
                    m_shortcutMenuMade = nullptr;
                    keys->deleteLater();
                    // Something chosen: the menus close (Change Shortcut… opens its window next).
                    if (chosen)
                        while (QWidget* open = QApplication::activePopupWidget()) open->close();
                }
                return true;   // press and release eaten: the command doesn't run
            }
        }
    }
    return QMainWindow::eventFilter(watched, e);
}

// ---------------------------------------------------------------------------------------------------------------
// Shortcuts

QString MainWindow::changeShortcut(const QString& id, const QKeySequence& keys)
{
    // As Settings > Keyboard Shortcuts does it: the same check for keys taken, the same place they're kept.
    return m_shortcuts->set(id, keys);
}

QMenu* MainWindow::shortcutMenu(Command* c, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setProperty("testId", "shortcutMenu");
    const QString keys = c->keys.toString(QKeySequence::NativeText);
    QAction* change = menu->addAction(keys.isEmpty() ? QStringLiteral("Set Shortcut…") : QStringLiteral("Change Shortcut (%1)…").arg(keys));
    change->setProperty("testId", "shortcutChange");
    const QString id = c->id;
    connect(change, &QAction::triggered, this, [this, id] {
        // After the menus are gone (they close on the click).
        QTimer::singleShot(0, this, [this, id] {
            if (Command* cmd = m_shortcuts->find(id)) askShortcut(cmd);
        });
    });
    QAction* remove = menu->addAction(QStringLiteral("Remove Shortcut"));
    remove->setProperty("testId", "shortcutRemove");
    remove->setEnabled(!c->keys.isEmpty());
    connect(remove, &QAction::triggered, this, [this, id] { m_lastShortcutError = changeShortcut(id, QKeySequence()); });
    QAction* reset = menu->addAction(c->defaultKeys.isEmpty()
                                         ? QStringLiteral("Reset to Default (None)")
                                         : QStringLiteral("Reset to Default (%1)").arg(c->defaultKeys.toString(QKeySequence::NativeText)));
    reset->setProperty("testId", "shortcutReset");
    reset->setEnabled(c->keys != c->defaultKeys);
    const QKeySequence def = c->defaultKeys;
    connect(reset, &QAction::triggered, this, [this, id, def] {
        m_lastShortcutError = changeShortcut(id, def);
        // The default taken meanwhile by another command: said in the window, not only in the log.
        if (!m_lastShortcutError.isEmpty() && m_interactive)
            QTimer::singleShot(0, this, [this] { QMessageBox::information(this, QStringLiteral("Reset to Default"), m_lastShortcutError); });
    });
    menu->addSeparator();
    QAction* all = menu->addAction(QStringLiteral("All Keyboard Shortcuts…"));
    all->setProperty("testId", "shortcutAll");
    connect(all, &QAction::triggered, this, [this] {
        QTimer::singleShot(0, this, [this] { m_youtube->openSettings(SettingsDialog::ShortcutsPage); });
    });
    return menu;
}

void MainWindow::askShortcut(Command* c)
{
    if (!m_interactive) {
        // Tests: the keys set for them, never a window.
        m_lastShortcutError = changeShortcut(c->id, m_testShortcut);
        return;
    }
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Change Shortcut"));
    auto* lay = new QVBoxLayout(&d);
    lay->setSpacing(10);
    auto* what = new QLabel(QStringLiteral("Press the new keys for %1.").arg(QString(c->label).remove(QStringLiteral("…"))));
    what->setWordWrap(true);
    lay->addWidget(what);
    auto* edit = new QKeySequenceEdit(c->keys);
    edit->setMaximumSequenceLength(1);
    edit->setClearButtonEnabled(true);
    if (auto* box = edit->findChild<QLineEdit*>()) box->setPlaceholderText(QStringLiteral("Press a Shortcut"));
    lay->addWidget(edit);
    auto* error = new QLabel;
    error->setWordWrap(true);
    error->setProperty("tone", QStringLiteral("err"));
    error->hide();
    lay->addWidget(error);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* ok = new QPushButton(QStringLiteral("OK"));
    ok->setObjectName(QStringLiteral("primary"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(QStringLiteral("Cancel"));
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    lay->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    const QString id = c->id;
    connect(ok, &QPushButton::clicked, &d, [&, id] {
        // Taken by another command: it says which, and the window stays for other keys.
        const QString problem = changeShortcut(id, edit->keySequence());
        if (problem.isEmpty()) {
            d.accept();
            return;
        }
        error->setText(problem);
        error->show();
    });
    edit->setFocus();
    d.resize(qMax(d.sizeHint().width(), 380), d.sizeHint().height());
    d.exec();
}

// ---------------------------------------------------------------------------------------------------------------

void MainWindow::resetView()
{
    m_s.resetView();
    for (QAction* a : m_themeGroup->actions()) a->setChecked(a->data().toString() == m_s.theme);
    {
        const QSignalBlocker b1(m_detailedAct), b2(m_opacitySlider);
        m_detailedAct->setChecked(m_s.detailedLog);
        m_opacitySlider->setValue(m_s.windowOpacity);
        m_opacityValue->setText(QStringLiteral("%1 %").arg(m_s.windowOpacity));
    }
    if (m_topAct->isChecked()) m_topAct->setChecked(false);
    if (m_lockAct->isChecked()) m_lockAct->setChecked(false);
    setSidebarWidth(kSidebarWidth, true);
    for (QAction* a : m_dataUnitGroup->actions()) a->setChecked(a->data().toString() == m_s.dataUnit);
    for (QAction* a : m_speedUnitGroup->actions()) a->setChecked(a->data().toString() == m_s.speedUnit);
    for (QAction* a : m_averageGroup->actions()) a->setChecked(a->data().toString() == QString::number(m_s.speedAverageSeconds));
    for (Page* p : std::as_const(m_pages)) p->resetView();   // their cards' folds, locks, columns and widths too
    unitsChanged();
    applyTheme();
    applyOpacity();
    pageChanged();
    saveSettingsSoon();
}

void MainWindow::setSidebarWidth(int px, bool save)
{
    const int w = qBound(kSidebarLeast, px, kSidebarMost);
    if (m_sidebar->width() != w || m_sidebar->minimumWidth() != w) {
        m_sidebar->setFixedWidth(w);
        if (QWidget* body = m_sidebar->parentWidget(); body && body->layout()) body->layout()->activate();
    }
    if (!save) return;
    const int keep = w == kSidebarWidth ? 0 : w;   // the usual width isn't written down
    if (m_s.panelWidth(QStringLiteral("sidebar"), 0) == keep) return;
    m_s.setPanelWidth(QStringLiteral("sidebar"), keep);
    saveSettingsSoon();
}

void MainWindow::about()
{
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("About " APP_NAME));
    box.setIconPixmap(QIcon(QStringLiteral(":/icon.svg")).pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral("<b>" APP_NAME "</b> " APP_VERSION));
    box.setInformativeText(QStringLiteral(
        "Downloads, sorts and names media for a Jellyfin library.<br><br>"
        "Copyright (C) 2026 cincottash<br>"
        "Free software under the <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\">GNU GPL v3.0</a>.<br><br>"
        "Downloads with <a href=\"https://github.com/yt-dlp/yt-dlp\">yt-dlp</a> and "
        "<a href=\"https://ffmpeg.org\">ffmpeg</a>. Sponsor segments from "
        "<a href=\"https://sponsor.ajay.app\">SponsorBlock</a>. Title information courtesy of "
        "<a href=\"https://www.imdb.com\">IMDb</a>; used with permission."));
    box.exec();
}

void MainWindow::log(const QString& text)
{
    if (auto* p = qobject_cast<Page*>(m_stack->currentWidget())) p->log(text);
}

void MainWindow::saveSettingsSoon() { m_saveTimer.start(); }

void MainWindow::closeEvent(QCloseEvent* e)
{
    for (Page* p : std::as_const(m_pages)) {
        if (!p->canClose()) {
            e->ignore();
            return;
        }
    }
    for (Page* p : std::as_const(m_pages)) p->saveState();
    m_s.geometry = saveGeometry();
    m_saveTimer.stop();
    m_s.save(appdata::settingsFile());
    QMainWindow::closeEvent(e);
}
