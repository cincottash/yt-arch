#include "ConsolePage.h"

#include "MenuHelp.h"
#include "Net.h"
#include "SshConnection.h"
#include "TerminalWidget.h"
#include "Themes.h"
#include "core/Format.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStackedLayout>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

// ---------------------------------------------------------------------------------------------------------------
// One SSH terminal session, on its own thread

ShellSession::ShellSession(const core::SshProfile& p, const QString& secret, bool acceptNewKey, const QString& startFolder, QObject* parent)
    : QThread(parent), m_profile(p), m_secret(secret), m_folder(startFolder), m_accept(acceptNewKey)
{
}

ShellSession::~ShellSession()
{
    m_stop = true;
    wait(5000);
}

void ShellSession::write(const QByteArray& data)
{
    QMutexLocker lock(&m_mutex);
    m_pending += data;
}

void ShellSession::resizeTerminal(int cols, int rows)
{
    QMutexLocker lock(&m_mutex);
    m_cols = cols;
    m_rows = rows;
    m_resize = true;
}

void ShellSession::run()
{
    core::SshSession s;
    QString error, fp;
    core::SshSession::HostKey hk = core::SshSession::HostKey::Known;
    if (!s.connect(m_profile, m_secret, knownHostsFile(), m_accept, &error, &hk, &fp)) {
        emit failed(error, int(hk), fp);
        return;
    }
    int cols, rows;
    {
        QMutexLocker lock(&m_mutex);
        cols = m_cols;
        rows = m_rows;
        m_resize = false;
    }
    if (!s.openShell(cols, rows, &error)) {
        emit failed(error, int(core::SshSession::HostKey::Known), QString());
        return;
    }
    emit opened();
    if (!m_folder.isEmpty()) s.writeShell((QStringLiteral("cd %1 && clear\n").arg(core::shellQuote(m_folder))).toUtf8());
    char buf[32768];
    while (!m_stop) {
        const int n = s.readShell(buf, sizeof buf);
        if (n < 0) break;
        if (n > 0) emit output(QByteArray(buf, n));
        QByteArray out;
        bool resize = false;
        {
            QMutexLocker lock(&m_mutex);
            out.swap(m_pending);
            resize = m_resize;
            m_resize = false;
            cols = m_cols;
            rows = m_rows;
        }
        if (!out.isEmpty() && !s.writeShell(out)) break;
        if (resize) s.resizeShell(cols, rows);
    }
    s.disconnect();
    emit closed();
}

// ---------------------------------------------------------------------------------------------------------------
// The page

ConsolePage::ConsolePage(Settings& s, QWidget* parent) : Page(parent), m_s(s)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(12, 12, 12, 12);
    v->setSpacing(10);
    auto* bar = new QHBoxLayout;
    bar->addWidget(new QLabel(QStringLiteral("Server")));
    m_servers = new QComboBox;
    m_servers->setMinimumWidth(260);
    bar->addWidget(m_servers);
    m_openBtn = new QPushButton(QStringLiteral("Open Session"));
    m_openBtn->setObjectName(QStringLiteral("primary"));
    bar->addWidget(m_openBtn);
    m_note = new QLabel;
    m_note->setObjectName(QStringLiteral("muted"));
    bar->addWidget(m_note, 1);
    v->addLayout(bar);

    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* fl = new QStackedLayout(frame);
    fl->setStackingMode(QStackedLayout::StackAll);
    m_tabs = new QTabWidget;
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    m_empty = new QLabel(QStringLiteral("No Sessions Open"));
    m_empty->setObjectName(QStringLiteral("emptyText"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    fl->addWidget(m_tabs);
    fl->addWidget(m_empty);
    v->addWidget(frame, 1);
    auto* hint = new QLabel(QStringLiteral("Ctrl+Shift+C copies what's selected, Ctrl+Shift+V pastes, Shift+Page Up scrolls back. "
                                           "Every other key goes to the server."));
    hint->setObjectName(QStringLiteral("muted"));
    v->addWidget(hint);

    connect(m_openBtn, &QPushButton::clicked, this, [this] {
        const QString name = m_servers->currentData().toString();
        for (const core::SshProfile& p : m_s.servers)
            if (p.name == name) openSession(p);
    });
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &ConsolePage::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        if (QWidget* w = m_tabs->currentWidget()) w->setFocus();
    });

    m_menu = new QMenu(QStringLiteral("&Console"), this);
    m_menu->addAction(QStringLiteral("&Open Session"), this, [this] { m_openBtn->click(); })->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")));
    m_menu->addAction(QStringLiteral("&Close Session"), this, [this] {
        if (m_tabs->count() > 0) closeTab(m_tabs->currentIndex());
    })->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    // Greyed-out commands say why (hovered); they work again when the menu closes.
    connect(m_menu, &QMenu::aboutToShow, this, [this] {
        const QList<QAction*> a = m_menu->actions();
        menus::setAvailable(a.at(0), m_openBtn->isEnabled(), QStringLiteral("Add a server on the Server page first."));
        menus::setAvailable(a.at(1), m_tabs->count() > 0, QStringLiteral("No session is open."));
    });
    serversChanged();
    applyLook();
}

ConsolePage::~ConsolePage()
{
    for (ShellSession* s : findChildren<ShellSession*>()) s->stop();
}

void ConsolePage::serversChanged()
{
    m_servers->clear();
    for (const core::SshProfile& p : m_s.servers) m_servers->addItem(QStringLiteral("%1 (%2@%3)").arg(p.name, p.user, p.host), p.name);
    m_openBtn->setEnabled(!m_s.servers.isEmpty());
    m_note->setText(m_s.servers.isEmpty() ? QStringLiteral("Add a server on the Server page first.") : QString());
    const int i = m_servers->findData(m_s.currentServer);
    if (i >= 0) m_servers->setCurrentIndex(i);
}

int ConsolePage::sessionCount() const { return m_tabs->count(); }
QString ConsolePage::badge() const { return m_tabs->count() > 0 ? core::fmt::count(m_tabs->count()) : QString(); }
QString ConsolePage::statusText() const
{
    return m_tabs->count() > 0 ? QStringLiteral("● %1 Open").arg(core::fmt::countOf(m_tabs->count(), QStringLiteral("Session"), QStringLiteral("Sessions")))
                               : QStringLiteral("● Ready");
}

void ConsolePage::applyLook()
{
    const themes::Theme& t = themes::forChoice(m_s.theme);
    QColor sel(t.c(QStringLiteral("accent")));
    sel.setAlpha(120);
    for (TerminalWidget* term : findChildren<TerminalWidget*>())
        term->setColors(QColor(t.c(QStringLiteral("text"))), QColor(t.c(QStringLiteral("log_bg"))), sel);
}

void ConsolePage::log(const QString& text, bool) { m_note->setText(text); }

void ConsolePage::openSession(const core::SshProfile& p, const QString& folder)
{
    auto* term = new TerminalWidget;
    const int i = m_tabs->addTab(term, p.name + (folder.isEmpty() ? QString() : QStringLiteral(": ") + folder));
    m_tabs->setCurrentIndex(i);
    m_empty->hide();
    applyLook();
    term->feed(QStringLiteral("Connecting to %1 (%2@%3)…\r\n").arg(p.name, p.user, p.host).toUtf8());
    start(term, p, secrets::load(serverSecretName(p)), false, folder, 0);
    emit badgeChanged();
    emit statusChanged();
}

void ConsolePage::start(TerminalWidget* term, const core::SshProfile& p, const QString& secret, bool accept, const QString& folder, int round)
{
    auto* session = new ShellSession(p, secret, accept, folder, term);
    session->resizeTerminal(term->columns(), term->rows());
    QPointer<TerminalWidget> t(term);
    connect(term, &TerminalWidget::send, session, &ShellSession::write, Qt::DirectConnection);
    connect(term, &TerminalWidget::sizeChanged, session, &ShellSession::resizeTerminal, Qt::DirectConnection);
    connect(term, &TerminalWidget::titleChanged, this, [this, t](const QString& title) {
        const int i = m_tabs->indexOf(t);
        if (i >= 0 && !title.isEmpty()) m_tabs->setTabToolTip(i, title);
    });
    connect(session, &ShellSession::output, term, &TerminalWidget::feed);
    connect(session, &ShellSession::opened, this, [this, t] {
        if (t) t->setFocus();
        log(QString());
    });
    connect(session, &ShellSession::closed, this, [t] {
        if (t) t->feed(QByteArrayLiteral("\r\n[The session has ended. Close the tab, or open a new one.]\r\n"));
    });
    connect(session, &ShellSession::failed, this, [this, t, p, secret, folder, round](const QString& error, int hostKey, const QString& fp) {
        if (!t) return;
        if (hostKey == int(core::SshSession::HostKey::Unknown) && round < 3) {
            QMessageBox box(QMessageBox::Question, QStringLiteral("Trust This Server?"), QStringLiteral("First connection to %1 (%2).").arg(p.name, p.host),
                            QMessageBox::NoButton, this);
            box.setInformativeText(QStringLiteral("Its key is %1. Trust it from now on? If the key ever changes, the app warns and "
                                                  "won't connect.").arg(fp));
            QPushButton* yes = box.addButton(QStringLiteral("Trust and Connect"), QMessageBox::AcceptRole);
            box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() == yes) {
                start(t, p, secret, true, folder, round + 1);
                return;
            }
        } else if (round < 3 && ((p.auth == QLatin1String("password") && error.contains(QLatin1String("password"))) ||
                                 (p.auth == QLatin1String("key") && error.contains(QLatin1String("didn't accept the key")) && secret.isEmpty()))) {
            bool ok = false;
            const QString what = p.auth == QLatin1String("password") ? QStringLiteral("Password") : QStringLiteral("Key Passphrase");
            const QString typed = QInputDialog::getText(this, what, QStringLiteral("%1 for %2@%3:").arg(what, p.user, p.host), QLineEdit::Password, QString(), &ok);
            if (ok && !typed.isEmpty()) {
                if (QMessageBox::question(this, QStringLiteral("Keep It?"), QStringLiteral("Keep the %1 in %2 for next time?").arg(what.toLower(), secrets::where()))
                    == QMessageBox::Yes)
                    secrets::save(serverSecretName(p), typed);
                start(t, p, typed, true, folder, round + 1);
                return;
            }
        }
        t->feed((QStringLiteral("Couldn't connect: %1\r\n").arg(error)).toUtf8());
    });
    connect(session, &QThread::finished, session, &QObject::deleteLater);
    session->start();
}

void ConsolePage::closeTab(int index)
{
    QWidget* w = m_tabs->widget(index);
    if (!w) return;
    for (ShellSession* s : w->findChildren<ShellSession*>()) s->stop();
    m_tabs->removeTab(index);
    w->deleteLater();
    m_empty->setVisible(m_tabs->count() == 0);
    emit badgeChanged();
    emit statusChanged();
}
