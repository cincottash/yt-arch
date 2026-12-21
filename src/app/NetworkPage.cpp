#include "NetworkPage.h"

#include "AppData.h"
#include "Cards.h"
#include "ListTable.h"
#include "MenuHelp.h"
#include "Net.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHostInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTime>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
const QString kVpn = QStringLiteral("VPN (EXPRESSVPN)");
const QString kTailscale = QStringLiteral("TAILSCALE");
const QString kDuck = QStringLiteral("DUCKDNS");
const QString kNpm = QStringLiteral("NGINX PROXY MANAGER");
const QString kDevices = QStringLiteral("TAILSCALE DEVICES");
const QString kHosts = QStringLiteral("PROXY HOSTS");
const QString kActivity = QStringLiteral("ACTIVITY");

QLabel* note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}

constexpr int kSortRole = Qt::UserRole + 1;   // what a list sorts by (addresses by their numbers, dates by date)

// A list of the page: its model holds the rows in the order they came; the list shows them sorted by the heading
// clicked. Every heading's text sits left, as its values do.
ListTable* table(QObject* owner, const QStringList& headers, QStandardItemModel** model)
{
    auto* m = new QStandardItemModel(0, int(headers.size()), owner);
    m->setHorizontalHeaderLabels(headers);
    for (int c = 0; c < headers.size(); ++c) m->setHeaderData(c, Qt::Horizontal, int(Qt::AlignLeft | Qt::AlignVCenter), Qt::TextAlignmentRole);
    auto* sort = new QSortFilterProxyModel(owner);
    sort->setSourceModel(m);
    sort->setSortRole(kSortRole);
    auto* t = new ListTable;
    t->setModel(sort);
    t->setMinimumHeight(120);
    *model = m;
    return t;
}

QStandardItem* cell(const QString& text, const QVariant& sortKey = {})
{
    auto* it = new QStandardItem(text);
    it->setData(sortKey.isValid() ? sortKey : QVariant(text.toLower()), kSortRole);
    return it;
}

// An address sorts by its numbers (10.0.0.9 before 10.0.0.10); anything else after them, by its text.
QVariant addressKey(const QString& ip)
{
    const QHostAddress a(ip);
    bool ok = false;
    const quint32 v4 = a.toIPv4Address(&ok);
    return ok ? QStringLiteral("0%1").arg(v4, 10, 10, QLatin1Char('0')) : QStringLiteral("1") + ip.toLower();
}

void setEmpty(QLabel* label, QAbstractItemView* view, const QString& text, bool empty)
{
    label->setText(empty ? text : QString());
    label->setVisible(empty);
    label->setGeometry(view->viewport()->rect().adjusted(20, 10, -20, -10));
}

// Runs a program as administrator (Windows asks first) and doesn't wait. False if it couldn't start or was declined.
bool runElevated(const QString& program, const QStringList& args)
{
#ifdef Q_OS_WIN
    QStringList quoted;
    for (const QString& a : args) quoted << (a.contains(QLatin1Char(' ')) ? QLatin1Char('"') + a + QLatin1Char('"') : a);
    const std::wstring prog = QDir::toNativeSeparators(program).toStdWString();
    const std::wstring params = quoted.join(QLatin1Char(' ')).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = prog.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_HIDE;
    return ShellExecuteExW(&info);
#else
    Q_UNUSED(program);
    Q_UNUSED(args);
    return false;
#endif
}
}  // namespace

QString NetworkPage::expressVpnTool()
{
    for (const QString& p : {QStringLiteral("C:/Program Files/ExpressVPN/expressvpnctl.exe"),
                             QStringLiteral("C:/Program Files (x86)/ExpressVPN/services/expressvpnctl.exe"),
                             QStringLiteral("C:/Program Files/ExpressVPN/services/expressvpnctl.exe")})
        if (QFileInfo::exists(p)) return p;
    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("expressvpnctl"));
    return onPath.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("expressvpn")) : onPath;
}

QString NetworkPage::tailscaleTool()
{
    if (QFileInfo::exists(QStringLiteral("C:/Program Files/Tailscale/tailscale.exe"))) return QStringLiteral("C:/Program Files/Tailscale/tailscale.exe");
    return QStandardPaths::findExecutable(QStringLiteral("tailscale"));
}

NetworkPage::NetworkPage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    m_net = new QNetworkAccessManager(this);
    m_cards = new Cards(s, key(), this);
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { m_s.save(appdata::settingsFile()); });
    connect(m_cards, &Cards::changed, this, &NetworkPage::saveSettingsSoon);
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
    m_cards->setup(qobject_cast<QVBoxLayout*>(m_leftScroll->widget()->layout()), m_leftScroll->widget(), m_leftScroll,
                   {kVpn, kTailscale, kDuck, kNpm}, &m_s.networkLeftCards, qobject_cast<QVBoxLayout*>(right->layout()), right,
                   {kDevices, kHosts, kActivity}, &m_s.networkRightCards, {kDevices, kHosts, kActivity});

    m_menu = new QMenu(QStringLiteral("&Network"), this);
    m_menu->addAction(QStringLiteral("&Refresh All"), this, &NetworkPage::refreshAll)->setShortcut(QKeySequence(Qt::Key_F5));
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("&Connect VPN"), this, [this] { vpnConnect(true); });
    m_menu->addAction(QStringLiteral("&Disconnect VPN"), this, [this] { vpnConnect(false); });
    m_menu->addSeparator();
    m_menu->addAction(QStringLiteral("&Update DuckDNS Now"), this, &NetworkPage::duckUpdate);
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        const QList<QAction*> a = m_menu->actions();
        const bool tool = !expressVpnTool().isEmpty();
        const QString noTool = QStringLiteral("ExpressVPN's command-line tool wasn't found (it comes with the ExpressVPN app 12.69 or newer).");
        menus::setAvailable(a.at(2), m_vpnConnect->isEnabled() && tool, !tool ? noTool : QStringLiteral("Already connected."));
        menus::setAvailable(a.at(3), m_vpnDisconnect->isEnabled() && tool, !tool ? noTool : QStringLiteral("Not connected."));
        menus::setAvailable(a.at(5), !m_duckDomains->text().trimmed().isEmpty() && !m_duckToken->text().trimmed().isEmpty(),
                            QStringLiteral("Type the domain and the token in the DuckDNS card first."));
    });
}

NetworkPage::~NetworkPage() = default;

QWidget* NetworkPage::buildLeft()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;

    // ExpressVPN
    lay->addWidget(m_cards->make(kVpn, &b));
    m_vpnState = new QLabel(QStringLiteral("Not checked yet."));
    m_vpnState->setWordWrap(true);
    b->addWidget(m_vpnState);
    m_vpnLocation = new QComboBox;
    m_vpnLocation->setEditable(true);
    m_vpnLocation->addItem(QStringLiteral("Smart Location"), QStringLiteral("smart"));
    m_vpnLocation->setToolTip(QStringLiteral("Where to connect. Load Locations lists them all."));
    auto* loadLoc = new QPushButton(QStringLiteral("Load Locations"));
    auto* r = new QHBoxLayout;
    r->addWidget(m_vpnLocation, 1);
    r->addWidget(loadLoc);
    b->addLayout(r);
    m_vpnConnect = new QPushButton(QStringLiteral("Connect"));
    m_vpnConnect->setObjectName(QStringLiteral("primary"));
    m_vpnDisconnect = new QPushButton(QStringLiteral("Disconnect"));
    auto* r2 = new QHBoxLayout;
    r2->addWidget(m_vpnConnect);
    r2->addWidget(m_vpnDisconnect);
    r2->addStretch();
    b->addLayout(r2);
    b->addWidget(note(QStringLiteral("Through ExpressVPN's own expressvpnctl: the ExpressVPN app must be running (or its background "
                                     "mode on). If Windows asks for administrator rights, that's ExpressVPN's tool asking.")));
    connect(loadLoc, &QPushButton::clicked, this, &NetworkPage::vpnLocations);
    connect(m_vpnConnect, &QPushButton::clicked, this, [this] { vpnConnect(true); });
    connect(m_vpnDisconnect, &QPushButton::clicked, this, [this] { vpnConnect(false); });

    // Tailscale
    lay->addWidget(m_cards->make(kTailscale, &b));
    m_tsState = new QLabel(QStringLiteral("Not checked yet."));
    m_tsState->setWordWrap(true);
    m_tsState->setTextInteractionFlags(Qt::TextSelectableByMouse);
    b->addWidget(m_tsState);
    m_tsUp = new QPushButton(QStringLiteral("Connect"));
    m_tsDown = new QPushButton(QStringLiteral("Disconnect"));
    auto* r3 = new QHBoxLayout;
    r3->addWidget(m_tsUp);
    r3->addWidget(m_tsDown);
    r3->addStretch();
    b->addLayout(r3);
    connect(m_tsUp, &QPushButton::clicked, this, [this] { tailscaleUpDown(true); });
    connect(m_tsDown, &QPushButton::clicked, this, [this] { tailscaleUpDown(false); });

    // DuckDNS
    lay->addWidget(m_cards->make(kDuck, &b));
    auto* f = new QFormLayout;
    m_duckDomains = new QLineEdit(m_s.duckDomains);
    m_duckDomains->setPlaceholderText(QStringLiteral("myhome"));
    m_duckDomains->setToolTip(QStringLiteral("The name before .duckdns.org; several with commas."));
    m_duckToken = new QLineEdit(secrets::load(QStringLiteral("duckdns-token")));
    m_duckToken->setEchoMode(QLineEdit::Password);
    m_duckToken->setPlaceholderText(QStringLiteral("Token from duckdns.org"));
    f->addRow(QStringLiteral("Domains"), m_duckDomains);
    f->addRow(QStringLiteral("Token"), m_duckToken);
    b->addLayout(f);
    m_duckState = new QLabel(QStringLiteral("Not checked yet."));
    m_duckState->setWordWrap(true);
    b->addWidget(m_duckState);
    auto* duckUpd = new QPushButton(QStringLiteral("Update Now"));
    auto* duckChk = new QPushButton(QStringLiteral("Check"));
    duckChk->setToolTip(QStringLiteral("Compares this network's public address with where the DuckDNS name points."));
    auto* r4 = new QHBoxLayout;
    r4->addWidget(duckUpd);
    r4->addWidget(duckChk);
    r4->addStretch();
    b->addLayout(r4);
    b->addWidget(note(QStringLiteral("Update Now points the name at this network's public address. If the server keeps DuckDNS "
                                     "updated itself, Check is enough.")));
    connect(duckUpd, &QPushButton::clicked, this, &NetworkPage::duckUpdate);
    connect(duckChk, &QPushButton::clicked, this, &NetworkPage::duckCheck);
    connect(m_duckDomains, &QLineEdit::editingFinished, this, [this] { m_s.duckDomains = m_duckDomains->text().trimmed(); saveSettingsSoon(); });
    connect(m_duckToken, &QLineEdit::editingFinished, this, [this] {
        const QString t = m_duckToken->text().trimmed();
        if (t.isEmpty()) secrets::remove(QStringLiteral("duckdns-token"));
        else secrets::save(QStringLiteral("duckdns-token"), t);
    });

    // Nginx Proxy Manager
    lay->addWidget(m_cards->make(kNpm, &b));
    auto* f2 = new QFormLayout;
    m_npmUrl = new QLineEdit(m_s.npmUrl);
    m_npmUrl->setPlaceholderText(QStringLiteral("http://192.168.1.20:81"));
    m_npmEmail = new QLineEdit(m_s.npmEmail);
    m_npmEmail->setPlaceholderText(QStringLiteral("Admin Email"));
    m_npmPassword = new QLineEdit(secrets::load(QStringLiteral("npm")));
    m_npmPassword->setEchoMode(QLineEdit::Password);
    m_npmPassword->setPlaceholderText(QStringLiteral("Admin Password"));
    f2->addRow(QStringLiteral("Address"), m_npmUrl);
    f2->addRow(QStringLiteral("Email"), m_npmEmail);
    f2->addRow(QStringLiteral("Password"), m_npmPassword);
    b->addLayout(f2);
    auto* npmBtn = new QPushButton(QStringLiteral("Load Proxy Hosts"));
    auto* r5 = new QHBoxLayout;
    r5->addWidget(npmBtn);
    r5->addStretch();
    b->addLayout(r5);
    connect(npmBtn, &QPushButton::clicked, this, &NetworkPage::npmLoad);

    lay->addStretch(1);
    m_leftScroll = new QScrollArea;
    m_leftScroll->setWidget(col);
    m_leftScroll->setWidgetResizable(true);
    m_leftScroll->setFrameShape(QFrame::NoFrame);
    m_leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_leftScroll->setFixedWidth(360);
    return m_leftScroll;
}

QWidget* NetworkPage::buildRight()
{
    auto* col = new QWidget;
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(12);
    QVBoxLayout* b = nullptr;
    lay->addWidget(m_cards->make(kDevices, &b), 2);
    // Device takes the spare width (until its own edge is dragged); the address, system and status keep theirs.
    m_devices = table(this, {QStringLiteral("Device"), QStringLiteral("Tailscale Address"), QStringLiteral("System"), QStringLiteral("Status")},
                      &m_deviceModel);
    m_devices->setColumns({QStringLiteral("network_devices"), {240, 150, 100, 200}, 0, 200, 50, 0, Qt::AscendingOrder},
                          &m_s.networkDevicesTableState, &m_s.tablesKeepWidths);
    connect(m_devices, &ListTable::columnsChanged, this, &NetworkPage::saveSettingsSoon);
    m_devices->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_devices, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex at = m_devices->indexAt(pos);
        const int viewRow = at.isValid() ? at.row() : m_devices->rowAt(pos.y());
        if (viewRow < 0) return;
        if (!m_devices->selectionModel()->isRowSelected(viewRow, {})) m_devices->selectRow(viewRow);   // the right-clicked row becomes the selection
        auto* sort = static_cast<QSortFilterProxyModel*>(m_devices->model());
        const int row = sort->mapToSource(sort->index(viewRow, 0)).row();
        const QString ip = m_deviceModel->item(row, 1)->text();
        const QString dns = m_deviceModel->item(row, 0)->toolTip();
        QMenu m(this);
        m.addAction(QStringLiteral("Copy Address"), this, [ip] { QApplication::clipboard()->setText(ip); });
        if (!dns.isEmpty()) m.addAction(QStringLiteral("Copy Name"), this, [dns] { QApplication::clipboard()->setText(dns); });
        m.exec(m_devices->viewport()->mapToGlobal(pos));
    });
    b->addWidget(m_devices, 1);
    m_devicesEmpty = new QLabel(m_devices->viewport());
    lay->addWidget(m_cards->make(kHosts, &b), 2);
    // Domains takes the spare width (until its own edge is dragged); On keeps its own.
    m_hosts = table(this, {QStringLiteral("Domains"), QStringLiteral("Goes To"), QStringLiteral("Certificate"), QStringLiteral("On")}, &m_hostModel);
    m_hosts->setColumns({QStringLiteral("network_hosts"), {280, 220, 180, 70}, 0, 200, 50, 0, Qt::AscendingOrder},
                        &m_s.networkHostsTableState, &m_s.tablesKeepWidths);
    connect(m_hosts, &ListTable::columnsChanged, this, &NetworkPage::saveSettingsSoon);
    m_hosts->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_hosts, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int viewRow = m_hosts->rowAt(pos.y());
        if (viewRow < 0) return;
        if (!m_hosts->selectionModel()->isRowSelected(viewRow, {})) m_hosts->selectRow(viewRow);   // the right-clicked row becomes the selection
        // The view's rows are sorted: each is mapped to the model's row first.
        auto* sort = static_cast<QSortFilterProxyModel*>(m_hosts->model());
        auto cell = [this, sort](int view, int col) -> QStandardItem* {
            return m_hostModel->item(sort->mapToSource(sort->index(view, 0)).row(), col);
        };
        QList<int> rows;
        for (const QModelIndex& i : m_hosts->selectionModel()->selectedRows()) rows << i.row();
        std::sort(rows.begin(), rows.end());
        QStringList domains, addresses;
        for (int r : std::as_const(rows)) {
            const QString d = cell(r, 0) ? cell(r, 0)->text() : QString();
            for (const QString& one : d.split(QStringLiteral(", "), Qt::SkipEmptyParts)) domains << one.trimmed();
            if (cell(r, 1)) addresses << cell(r, 1)->text();
        }
        // The right-clicked host's first domain, with https when it has a certificate.
        const QString first = cell(viewRow, 0) ? cell(viewRow, 0)->text().section(QStringLiteral(", "), 0, 0).trimmed() : QString();
        const bool ssl = cell(viewRow, 2) && cell(viewRow, 2)->text() != QLatin1String("None");
        QMenu m(this);
        m.setToolTipsVisible(true);
        menus::setAvailable(m.addAction(domains.size() == 1 ? QStringLiteral("Copy Domain") : QStringLiteral("Copy Domains"), this,
                                        [domains] { QApplication::clipboard()->setText(domains.join(QLatin1Char('\n'))); }),
                            !domains.isEmpty(), QStringLiteral("No domain listed."));
        menus::setAvailable(m.addAction(addresses.size() == 1 ? QStringLiteral("Copy Address") : QStringLiteral("Copy Addresses"), this,
                                        [addresses] { QApplication::clipboard()->setText(addresses.join(QLatin1Char('\n'))); }),
                            !addresses.isEmpty(), QStringLiteral("No address listed."));
        m.addSeparator();
        QAction* open = m.addAction(QStringLiteral("Open in Browser"), this, [first, ssl] {
            QDesktopServices::openUrl(QUrl((ssl ? QStringLiteral("https://") : QStringLiteral("http://")) + first));
        });
        menus::setAvailable(open, !first.isEmpty(), QStringLiteral("No domain listed."),
                            first.isEmpty() ? QString() : (ssl ? QStringLiteral("https://") : QStringLiteral("http://")) + first);
        m.exec(m_hosts->viewport()->mapToGlobal(pos));
    });
    b->addWidget(m_hosts, 1);
    m_hostsEmpty = new QLabel(m_hosts->viewport());
    for (QLabel* l : {m_devicesEmpty, m_hostsEmpty}) {
        l->setObjectName(QStringLiteral("emptyText"));
        l->setAlignment(Qt::AlignCenter);
        l->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    m_devices->viewport()->installEventFilter(this);   // keeps the empty texts centred
    m_hosts->viewport()->installEventFilter(this);
    setEmpty(m_devicesEmpty, m_devices, QStringLiteral("No Devices Found"), true);
    setEmpty(m_hostsEmpty, m_hosts, QStringLiteral("No Proxy Hosts"), true);
    lay->addWidget(m_cards->make(kActivity, &b), 1);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(5000);
    m_log->setMinimumHeight(60);
    b->addWidget(m_log, 1);
    lay->addStretch(0);
    return col;
}

QWidget* NetworkPage::buildBottom()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("bottomBar"));
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(14, 10, 14, 10);
    auto* refresh = new QPushButton(QStringLiteral("Refresh All"));
    refresh->setObjectName(QStringLiteral("primary"));
    refresh->setToolTip(QStringLiteral("Checks the VPN, Tailscale and DuckDNS again (F5)."));
    h->addStretch();
    h->addWidget(refresh);
    connect(refresh, &QPushButton::clicked, this, &NetworkPage::refreshAll);
    return bar;
}

void NetworkPage::run(const QString& program, const QStringList& args, int timeoutMs, std::function<void(int, QString, QString)> done)
{
    auto* p = new QProcess(this);
    auto* timer = new QTimer(p);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, p, [p] { p->kill(); });
    connect(p, &QProcess::finished, this, [p, done](int code, QProcess::ExitStatus st) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput());
        const QString err = QString::fromUtf8(p->readAllStandardError());
        p->deleteLater();
        done(st == QProcess::CrashExit ? -2 : code, out, err.isEmpty() && st == QProcess::CrashExit ? QStringLiteral("It didn't answer in time.") : err);
    });
    connect(p, &QProcess::errorOccurred, this, [p, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        done(-1, QString(), QStringLiteral("It couldn't be started."));
    });
    timer->start(timeoutMs);
    p->start(program, args);
}

// ---------------------------------------------------------------------------------------------------------------

void NetworkPage::vpnStatus()
{
    const QString tool = expressVpnTool();
    if (tool.isEmpty()) {
        m_vpnState->setText(QStringLiteral("ExpressVPN's command-line tool wasn't found (it comes with the ExpressVPN app 12.69 or newer)."));
        m_vpnConnect->setEnabled(false);
        m_vpnDisconnect->setEnabled(false);
        return;
    }
    run(tool, {QStringLiteral("status")}, 15000, [this](int code, const QString& out, const QString& err) {
        m_vpn = core::parseExpressVpnStatus(out);
        if (!m_vpn.known) {
            m_vpnState->setText(QStringLiteral("Couldn't read the VPN's state: %1").arg((err + out).trimmed().left(200)));
        } else {
            QStringList lines;
            lines << (m_vpn.connected ? QStringLiteral("● Connected") : QStringLiteral("○ %1").arg(m_vpn.state));
            if (!m_vpn.location.isEmpty()) lines << QStringLiteral("Location: %1").arg(m_vpn.location);
            if (!m_vpn.networkLock.isEmpty()) lines << QStringLiteral("Network Lock: %1").arg(m_vpn.networkLock);
            m_vpnState->setText(lines.join(QLatin1Char('\n')));
        }
        Q_UNUSED(code);
        m_vpnConnect->setEnabled(!m_vpn.connected);
        m_vpnDisconnect->setEnabled(m_vpn.connected);
        emit statusChanged();
    });
}

void NetworkPage::vpnConnect(bool connectNow)
{
    const QString tool = expressVpnTool();
    if (tool.isEmpty()) return;
    QStringList args{connectNow ? QStringLiteral("connect") : QStringLiteral("disconnect")};
    if (connectNow) {
        const QString loc = m_vpnLocation->currentData().toString().isEmpty() ? m_vpnLocation->currentText().trimmed() : m_vpnLocation->currentData().toString();
        if (!loc.isEmpty()) args << loc;
    }
    m_vpnState->setText(connectNow ? QStringLiteral("Connecting…") : QStringLiteral("Disconnecting…"));
    log(QStringLiteral("expressvpnctl %1").arg(args.join(QLatin1Char(' '))), true);
    run(tool, args, 60000, [this, tool, args, connectNow](int code, const QString& out, const QString& err) {
        const QString text = (out + QLatin1Char('\n') + err).trimmed();
        if (code == 0) {
            log(connectNow ? QStringLiteral("VPN connected.") : QStringLiteral("VPN disconnected."));
            vpnStatus();
            return;
        }
        if (text.contains(QLatin1String("GUI client"), Qt::CaseInsensitive) || text.contains(QLatin1String("background"), Qt::CaseInsensitive)) {
            log(QStringLiteral("The ExpressVPN app isn't running: start it (or turn on its background mode), then try again."));
            vpnStatus();
            return;
        }
        if (text.contains(QLatin1String("admin"), Qt::CaseInsensitive) || text.contains(QLatin1String("denied"), Qt::CaseInsensitive) ||
            text.contains(QLatin1String("elevat"), Qt::CaseInsensitive)) {
            if (QMessageBox::question(this, QStringLiteral("ExpressVPN"), QStringLiteral("ExpressVPN's tool needs administrator rights for this. "
                                                                                          "Run it as administrator (Windows asks)?"))
                == QMessageBox::Yes) {
                if (runElevated(tool, args)) {
                    log(QStringLiteral("Asked ExpressVPN as administrator."));
                    QTimer::singleShot(4000, this, &NetworkPage::vpnStatus);
                } else {
                    log(QStringLiteral("Not run: Windows' question was declined."));
                }
            }
            vpnStatus();
            return;
        }
        log(QStringLiteral("ExpressVPN said: %1").arg(text.left(300)));
        vpnStatus();
    });
}

void NetworkPage::vpnLocations()
{
    const QString tool = expressVpnTool();
    if (tool.isEmpty()) return;
    run(tool, {QStringLiteral("get"), QStringLiteral("regions")}, 20000, [this](int code, const QString& out, const QString& err) {
        if (code != 0) {
            log(QStringLiteral("Couldn't list the locations: %1").arg((err + out).trimmed().left(200)));
            return;
        }
        const QString keep = m_vpnLocation->currentText();
        m_vpnLocation->clear();
        m_vpnLocation->addItem(QStringLiteral("Smart Location"), QStringLiteral("smart"));
        for (const QString& l : out.split(QLatin1Char('\n'))) {
            const QString t = l.trimmed();
            if (!t.isEmpty() && !t.endsWith(QLatin1Char(':'))) m_vpnLocation->addItem(t, t);
        }
        const int i = m_vpnLocation->findText(keep);
        if (i >= 0) m_vpnLocation->setCurrentIndex(i);
        log(QStringLiteral("%1 VPN locations.").arg(m_vpnLocation->count() - 1));
    });
}

void NetworkPage::tailscaleStatus()
{
    const QString tool = tailscaleTool();
    if (tool.isEmpty()) {
        m_tsState->setText(QStringLiteral("Tailscale isn't installed on this computer."));
        m_tsUp->setEnabled(false);
        m_tsDown->setEnabled(false);
        return;
    }
    run(tool, {QStringLiteral("status"), QStringLiteral("--json")}, 15000, [this](int, const QString& out, const QString& err) {
        m_ts = core::parseTailscaleStatus((out.isEmpty() ? err : out).toUtf8());
        m_deviceModel->setRowCount(0);
        setEmpty(m_devicesEmpty, m_devices, QStringLiteral("No Devices Found"), true);
        if (!m_ts.ok) {
            m_tsState->setText(m_ts.error.contains(QLatin1String("isn't running"))
                                   ? QStringLiteral("Tailscale's service isn't running on this computer: start the Tailscale app.")
                                   : m_ts.error);
            m_tsUp->setEnabled(false);
            m_tsDown->setEnabled(false);
            emit statusChanged();
            return;
        }
        const bool running = m_ts.state == QLatin1String("Running");
        QStringList lines;
        lines << (running ? QStringLiteral("● Connected") : QStringLiteral("○ %1").arg(m_ts.state == QLatin1String("Stopped") ? QStringLiteral("Disconnected") : m_ts.state));
        lines << QStringLiteral("This computer: %1 (%2)").arg(m_ts.self.name, m_ts.self.ip);
        int online = 0;
        for (const core::TailscaleDevice& d : m_ts.peers) online += d.online;
        lines << QStringLiteral("%1 other devices, %2 online").arg(m_ts.peers.size()).arg(online);
        m_tsState->setText(lines.join(QLatin1Char('\n')));
        m_tsUp->setEnabled(!running);
        m_tsDown->setEnabled(running);
        QList<core::TailscaleDevice> all{m_ts.self};
        all << m_ts.peers;
        for (int i = 0; i < all.size(); ++i) {
            const core::TailscaleDevice& d = all.at(i);
            // This computer first in A to Z order; the others by name.
            QStandardItem* name = cell(i == 0 ? d.name + QStringLiteral(" (This Computer)") : d.name, QStringLiteral("%1%2").arg(i == 0 ? 0 : 1).arg(d.name.toLower()));
            name->setToolTip(d.dnsName);
            QString st = d.online ? QStringLiteral("● Online") : QStringLiteral("Offline");
            if (!d.online && d.lastSeen.isValid()) st += QStringLiteral(", seen %1").arg(QLocale::system().toString(d.lastSeen.toLocalTime(), QLocale::ShortFormat));
            // Online first, then the most recently seen.
            const QString seen = d.lastSeen.isValid() ? QStringLiteral("%1").arg(9999999999LL - d.lastSeen.toSecsSinceEpoch(), 10, 10, QLatin1Char('0'))
                                                      : QStringLiteral("9999999999");
            m_deviceModel->appendRow({name, cell(d.ip, addressKey(d.ip)), cell(d.os), cell(st, (d.online ? QStringLiteral("0") : QStringLiteral("1")) + seen)});
        }
        m_devices->resortNow();
        setEmpty(m_devicesEmpty, m_devices, QStringLiteral("No Devices Found"), all.isEmpty());
        emit statusChanged();
    });
}

void NetworkPage::tailscaleUpDown(bool up)
{
    const QString tool = tailscaleTool();
    if (tool.isEmpty()) return;
    run(tool, {up ? QStringLiteral("up") : QStringLiteral("down")}, 30000, [this, up](int code, const QString& out, const QString& err) {
        if (code == 0) log(up ? QStringLiteral("Tailscale connected.") : QStringLiteral("Tailscale disconnected."));
        else log(QStringLiteral("Tailscale said: %1").arg((err + out).trimmed().left(300)));
        tailscaleStatus();
    });
}

void NetworkPage::duckUpdate()
{
    const QString domains = m_duckDomains->text().trimmed();
    const QString token = m_duckToken->text().trimmed();
    if (domains.isEmpty() || token.isEmpty()) {
        m_duckState->setText(QStringLiteral("Type the domain and the token first."));
        return;
    }
    m_s.duckDomains = domains;
    secrets::save(QStringLiteral("duckdns-token"), token);
    saveSettingsSoon();
    QUrl url(QStringLiteral("https://www.duckdns.org/update"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("domains"), domains);
    q.addQueryItem(QStringLiteral("token"), token);
    q.addQueryItem(QStringLiteral("ip"), QString());
    url.setQuery(q);
    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    QNetworkReply* r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r] {
        r->deleteLater();
        const QByteArray body = r->readAll().trimmed();
        if (r->error() != QNetworkReply::NoError) m_duckState->setText(QStringLiteral("DuckDNS didn't answer: %1").arg(r->errorString()));
        else if (body.startsWith("OK")) {
            m_duckState->setText(QStringLiteral("Updated: the name points at this network now."));
            log(m_duckState->text());
            QTimer::singleShot(1500, this, &NetworkPage::duckCheck);
        } else m_duckState->setText(QStringLiteral("DuckDNS said no (KO): check the domain and the token."));
    });
}

void NetworkPage::duckCheck()
{
    const QString first = m_duckDomains->text().trimmed().section(QLatin1Char(','), 0, 0).trimmed();
    if (first.isEmpty()) {
        m_duckState->setText(QStringLiteral("Type the domain (the part before .duckdns.org)."));
        return;
    }
    const QString host = first.contains(QLatin1Char('.')) ? first : first + QStringLiteral(".duckdns.org");
    QNetworkRequest req(QUrl(QStringLiteral("https://api.ipify.org")));
    req.setTransferTimeout(10000);
    QNetworkReply* r = m_net->get(req);
    QPointer<NetworkPage> self(this);
    connect(r, &QNetworkReply::finished, this, [this, r, host, self] {
        r->deleteLater();
        const QString publicIp = r->error() == QNetworkReply::NoError ? QString::fromUtf8(r->readAll()).trimmed() : QString();
        QHostInfo::lookupHost(host, this, [self, host, publicIp](const QHostInfo& info) {
            if (!self) return;
            QString points;
            for (const QHostAddress& a : info.addresses())
                if (a.protocol() == QAbstractSocket::IPv4Protocol) { points = a.toString(); break; }
            if (points.isEmpty()) self->m_duckState->setText(QStringLiteral("%1 doesn't point anywhere (yet).").arg(host));
            else if (publicIp.isEmpty()) self->m_duckState->setText(QStringLiteral("%1 points at %2. (This network's address couldn't be read.)").arg(host, points));
            else if (points == publicIp) self->m_duckState->setText(QStringLiteral("✓ %1 points at %2, this network's address.").arg(host, points));
            else self->m_duckState->setText(QStringLiteral("✕ %1 points at %2, but this network is at %3. Update Now fixes that (if the "
                                                            "server is on this network).").arg(host, points, publicIp));
        });
    });
}

void NetworkPage::npmLoad()
{
    QString base = m_npmUrl->text().trimmed();
    if (base.isEmpty() || m_npmEmail->text().trimmed().isEmpty() || m_npmPassword->text().isEmpty()) {
        log(QStringLiteral("Type Nginx Proxy Manager's address, email and password first."));
        return;
    }
    if (!base.contains(QLatin1String("://"))) base.prepend(QStringLiteral("http://"));
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    m_s.npmUrl = m_npmUrl->text().trimmed();
    m_s.npmEmail = m_npmEmail->text().trimmed();
    secrets::save(QStringLiteral("npm"), m_npmPassword->text());
    saveSettingsSoon();
    QNetworkRequest req(QUrl(base + QStringLiteral("/api/tokens")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(15000);
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("identity"), m_s.npmEmail}, {QStringLiteral("secret"), m_npmPassword->text()}}).toJson();
    QNetworkReply* r = m_net->post(req, body);
    connect(r, &QNetworkReply::finished, this, [this, r, base] {
        r->deleteLater();
        const QJsonObject o = QJsonDocument::fromJson(r->readAll()).object();
        const QString token = o.value(QLatin1String("token")).toString();
        if (token.isEmpty()) {
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            log(status == 401 || status == 400 ? QStringLiteral("Nginx Proxy Manager refused the email or password.")
                                               : QStringLiteral("Nginx Proxy Manager didn't answer: %1").arg(r->errorString()));
            return;
        }
        QNetworkRequest q(QUrl(base + QStringLiteral("/api/nginx/proxy-hosts?expand=certificate")));
        q.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        q.setTransferTimeout(15000);
        QNetworkReply* hosts = m_net->get(q);
        connect(hosts, &QNetworkReply::finished, this, [this, hosts] {
            hosts->deleteLater();
            const QList<core::ProxyHost> list = core::parseNpmProxyHosts(hosts->readAll());
            m_hostModel->setRowCount(0);
            for (const core::ProxyHost& h : list) {
                QString cert = h.ssl ? QStringLiteral("Yes") : QStringLiteral("None");
                // By the date it runs out (the soonest first), those without a date after them.
                QString certKey = h.ssl ? QStringLiteral("2") : QStringLiteral("3");
                if (h.certificateExpires.isValid()) {
                    const qint64 days = QDateTime::currentDateTime().daysTo(h.certificateExpires);
                    cert = days < 0 ? QStringLiteral("✕ Expired") : QStringLiteral("Until %1").arg(QLocale::system().toString(h.certificateExpires.date(), QLocale::ShortFormat));
                    if (days >= 0 && days < 14) cert += QStringLiteral(" (soon)");
                    certKey = QStringLiteral("1") + h.certificateExpires.toUTC().toString(Qt::ISODate);
                }
                m_hostModel->appendRow({cell(h.domains.join(QStringLiteral(", "))), cell(h.forwardTo), cell(cert, certKey),
                                        cell(h.enabled ? QStringLiteral("Yes") : QStringLiteral("No"))});
            }
            m_hosts->resortNow();
            setEmpty(m_hostsEmpty, m_hosts, QStringLiteral("No Proxy Hosts"), list.isEmpty());
            log(QStringLiteral("%1 proxy hosts.").arg(list.size()));
        });
    });
}

void NetworkPage::refreshAll()
{
    vpnStatus();
    tailscaleStatus();
    if (!m_duckDomains->text().trimmed().isEmpty()) duckCheck();
}

void NetworkPage::showEvent(QShowEvent* e)
{
    Page::showEvent(e);
    if (!m_shownOnce) {   // the first look when the page is opened, not at the app's start
        m_shownOnce = true;
        refreshAll();
    }
}

QString NetworkPage::statusText() const
{
    QStringList parts;
    if (m_vpn.known) parts << (m_vpn.connected ? QStringLiteral("VPN On") : QStringLiteral("VPN Off"));
    if (m_ts.ok) parts << (m_ts.state == QLatin1String("Running") ? QStringLiteral("Tailscale On") : QStringLiteral("Tailscale Off"));
    return parts.isEmpty() ? QStringLiteral("● Network") : QStringLiteral("● ") + parts.join(QStringLiteral(" · "));
}

QString NetworkPage::statusTone() const { return m_vpn.connected ? QStringLiteral("ok") : QStringLiteral("idle"); }
void NetworkPage::setCardsLocked(bool locked) { m_cards->setLocked(locked); }
void NetworkPage::setActivityShown(bool shown) { m_cards->setOpen(kActivity, shown); }
bool NetworkPage::activityShown() const { return m_cards->isOpen(kActivity); }
void NetworkPage::resetView()
{
    m_cards->resetView();
    m_devices->resetColumns();   // widths, order and sort as at the start; the wide columns fill the lists again
    m_hosts->resetColumns();
}

void NetworkPage::saveState()
{
    m_s.networkDevicesTableState = m_devices->horizontalHeader()->saveState();
    m_s.networkHostsTableState = m_hosts->horizontalHeader()->saveState();
}

bool NetworkPage::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() == QEvent::Resize) {
        if (m_devices && watched == m_devices->viewport()) m_devicesEmpty->setGeometry(m_devices->viewport()->rect().adjusted(20, 10, -20, -10));
        if (m_hosts && watched == m_hosts->viewport()) m_hostsEmpty->setGeometry(m_hosts->viewport()->rect().adjusted(20, 10, -20, -10));
    }
    return Page::eventFilter(watched, e);
}

void NetworkPage::log(const QString& text, bool detailed)
{
    if (detailed && !m_s.detailedLog) return;
    m_log->appendPlainText(QLocale::system().toString(QTime::currentTime(), QLocale::ShortFormat) + QStringLiteral("  ") + text);
}

void NetworkPage::saveSettingsSoon() { m_saveTimer.start(); }
