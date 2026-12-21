#include "SettingsDialog.h"

#include "AppData.h"
#include "Choices.h"
#include "FileDialogs.h"
#include "Net.h"
#include "Shortcuts.h"
#include "Tools.h"
#include "core/Library.h"
#include "core/Naming.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHash>
#include <QStyle>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QLabel* heading(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("cardTitle"));
    return l;
}

QLabel* note(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("muted"));
    l->setWordWrap(true);
    return l;
}

QWidget* row(std::initializer_list<QWidget*> widgets, bool stretch = true)
{
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    for (QWidget* x : widgets) h->addWidget(x);
    if (stretch) h->addStretch();
    return w;
}

// A combo box whose items show a label and keep a saved value (the value never changes with the wording).
QComboBox* choice(const QList<QPair<QString, QString>>& items, const QString& current)
{
    auto* c = new QComboBox;
    for (const auto& [value, label] : items) c->addItem(label, value);
    const int i = c->findData(current);
    c->setCurrentIndex(i < 0 ? 0 : i);
    return c;
}

}  // namespace

const QList<QPair<QString, QString>>& qualityChoices()
{
    static const QList<QPair<QString, QString>> q = {
        {QStringLiteral("best"), QStringLiteral("Best Available")},  {QStringLiteral("2160"), QStringLiteral("Up to 2160p (4K)")},
        {QStringLiteral("1440"), QStringLiteral("Up to 1440p")},     {QStringLiteral("1080"), QStringLiteral("Up to 1080p")},
        {QStringLiteral("720"), QStringLiteral("Up to 720p")},       {QStringLiteral("480"), QStringLiteral("Up to 480p")},
        {QStringLiteral("audio"), QStringLiteral("Audio Only")}};
    return q;
}

const QList<QPair<QString, QString>>& formatChoices()
{
    static const QList<QPair<QString, QString>> f = {{QStringLiteral("mkv"), QStringLiteral("MKV")},
                                                     {QStringLiteral("mp4"), QStringLiteral("MP4")}};
    return f;
}

const QList<QPair<QString, QString>>& subtitleChoices()
{
    static const QList<QPair<QString, QString>> s = {
        {QStringLiteral("none"), QStringLiteral("None")},       {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("es"), QStringLiteral("Spanish")},      {QStringLiteral("fr"), QStringLiteral("French")},
        {QStringLiteral("de"), QStringLiteral("German")},       {QStringLiteral("ja"), QStringLiteral("Japanese")},
        {QStringLiteral("all"), QStringLiteral("All Available")}};
    return s;
}

const QList<QPair<QString, QString>>& sponsorChoices()
{
    static const QList<QPair<QString, QString>> s = {{QStringLiteral("keep"), QStringLiteral("Keep")},
                                                     {QStringLiteral("chapters"), QStringLiteral("Mark as Chapters")},
                                                     {QStringLiteral("cut"), QStringLiteral("Cut Out")}};
    return s;
}

SettingsDialog::SettingsDialog(Settings& s, bool sample, std::function<void()> onChange, Tools* tools, Net* net, QWidget* parent,
                               Shortcuts* shortcuts)
    : QDialog(parent), m_s(s), m_snapshot(s), m_sample(sample), m_changed(std::move(onChange)), m_tools(tools), m_net(net),
      m_shortcuts(shortcuts)
{
    if (!m_sample) m_key = m_keyAtStart = secrets::load();
    setWindowTitle(QStringLiteral("Settings"));
    auto* lay = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    m_tabs->addTab(libraryPage(), QStringLiteral("Library"));
    m_tabs->addTab(newChannelsPage(), QStringLiteral("New Channels"));
    m_tabs->addTab(downloadsPage(), QStringLiteral("Downloads"));
    m_tabs->addTab(jellyfinPage(), QStringLiteral("Jellyfin Server"));
    m_tabs->addTab(signInPage(), QStringLiteral("YouTube Sign-In"));
    m_tabs->addTab(toolsPage(), QStringLiteral("Download Tools"));
    m_tabs->addTab(shortcutsPage(), QStringLiteral("Keyboard Shortcuts"));
    lay->addWidget(m_tabs, 1);
    m_message = new QLabel;
    m_message->setWordWrap(true);
    m_message->hide();
    lay->addWidget(m_message);
    connect(m_tabs, &QTabWidget::currentChanged, m_message, &QWidget::hide);
    // Reset to Defaults… at the left, OK and Cancel at the right. What Reset does, Cancel undoes too.
    auto* bottom = new QHBoxLayout;
    auto* reset = new QPushButton(QStringLiteral("Reset to Defaults…"));
    reset->setObjectName(QStringLiteral("resetDefaults"));
    reset->setToolTip(QStringLiteral("Every option in this window goes back to its default, keyboard shortcuts included. The "
                                     "library folder, a saved Jellyfin key and the download tools stay."));
    connect(reset, &QPushButton::clicked, this, [this] { resetToDefaults(true); });
    bottom->addWidget(reset);
    bottom->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setToolTip(
        QStringLiteral("Puts back the settings as they were when this window opened. A saved Jellyfin key and downloaded "
                       "tools stay."));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    bottom->addWidget(buttons);
    lay->addLayout(bottom);
    resize(860, 560);   // the seven pages' names in one row
}

void SettingsDialog::showPage(Page p) { m_tabs->setCurrentIndex(int(p)); }

void SettingsDialog::reject()
{
    // Only what this window edits goes back: what another page saved meanwhile (the built-in torrent engine's port,
    // the server list, card orders) stays.
    const bool keysChanged = m_s.shortcuts != m_snapshot.shortcuts;
    m_s.restoreOptions(m_snapshot);
    if (m_shortcuts && keysChanged) m_shortcuts->reload();
    if (m_changed) m_changed();
    QDialog::reject();
}

void SettingsDialog::resetToDefaults(bool ask)
{
    if (ask) {
        QMessageBox box(QMessageBox::Question, QStringLiteral("Reset to Defaults"),
                        QStringLiteral("Put every option in this window back to its default?"), QMessageBox::NoButton, this);
        box.setInformativeText(QStringLiteral("Keyboard shortcuts too. The library folder, the channels and their own options, "
                                              "a saved Jellyfin key and the download tools stay as they are. Cancel in this "
                                              "window still puts everything back."));
        QPushButton* go = box.addButton(QStringLiteral("Reset to Defaults"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go) return;
    }
    const bool keysChanged = !m_s.shortcuts.isEmpty();
    m_s.resetOptions();
    if (m_shortcuts && keysChanged) m_shortcuts->reload();
    rebuildPages();
    changed();
    showMessage(QStringLiteral("Every option in this window is back to its default. Cancel puts them back."));
}

void SettingsDialog::rebuildPages()
{
    const int at = m_tabs->currentIndex();
    const QSignalBlocker block(m_tabs);
    using Builder = QWidget* (SettingsDialog::*)();
    const QList<Builder> builders = {&SettingsDialog::libraryPage, &SettingsDialog::newChannelsPage, &SettingsDialog::downloadsPage,
                                     &SettingsDialog::jellyfinPage, &SettingsDialog::signInPage};
    for (int i = 0; i < builders.size(); ++i) {
        QWidget* old = m_tabs->widget(i);
        const QString title = m_tabs->tabText(i);
        m_tabs->removeTab(i);
        delete old;
        m_tabs->insertTab(i, (this->*builders.at(i))(), title);
    }
    if (m_autoUpdate) {
        const QSignalBlocker b(m_autoUpdate);
        m_autoUpdate->setChecked(m_s.autoUpdateTools);
    }
    fillShortcuts();
    m_tabs->setCurrentIndex(at);
}

void SettingsDialog::showMessage(const QString& text, bool problem)
{
    m_message->setText(text);
    m_message->setProperty("tone", problem ? QStringLiteral("err") : QString());
    m_message->style()->unpolish(m_message);
    m_message->style()->polish(m_message);
    m_message->show();
}

QString SettingsDialog::message() const { return m_message->isHidden() ? QString() : m_message->text(); }

void SettingsDialog::changed()
{
    if (m_changed) m_changed();
}

QWidget* SettingsDialog::libraryPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("LIBRARY FOLDER")));
    v->addWidget(note(QStringLiteral("The folder Jellyfin reads, for example a YouTube folder on the media drive. Each "
                                     "channel gets a folder of its own inside it. New channels start with this folder; "
                                     "each channel's own folder can be changed in its Channel Settings.")));
    auto* folder = new QLineEdit(QDir::toNativeSeparators(m_s.defaults.folder));
    folder->setPlaceholderText(QStringLiteral("Choose the Library Folder"));
    auto* browse = new QPushButton(QStringLiteral("Browse…"));
    auto* fr = new QHBoxLayout;
    fr->addWidget(folder, 1);
    fr->addWidget(browse);
    v->addLayout(fr);
    connect(folder, &QLineEdit::textChanged, this, [this](const QString& t) {
        m_s.defaults.folder = QDir::fromNativeSeparators(t.trimmed());
        changed();
    });
    connect(browse, &QPushButton::clicked, this, [this, folder] {
        const QString f = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the Library Folder"), folder->text(),
                                                            filedialogs::options(QFileDialog::ShowDirsOnly));
        if (!f.isEmpty()) folder->setText(QDir::toNativeSeparators(f));
    });

    v->addSpacing(6);
    v->addWidget(heading(QStringLiteral("FOLDERS AND FILE NAMES")));
    auto* form = new QFormLayout;
    auto* layout = choice({{QStringLiteral("title"), core::naming::namingLabel(QStringLiteral("title"))},
                           {QStringLiteral("tv"), core::naming::namingLabel(QStringLiteral("tv"))}},
                          m_s.defaults.naming);
    layout->setToolTip(QStringLiteral("How new channels name their videos; each channel's own choice is in its Channel Settings.\n"
                                      "Video Title: each file is the video's title.\n"
                                      "TV Episodes: each channel is a series and each year a season (a Jellyfin Shows library)."));
    form->addRow(QStringLiteral("Naming for New Channels"), layout);
    v->addLayout(form);
    auto* example = note(QString());
    example->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(example);
    auto updateExample = [this, example] {
        core::Channel c;
        c.name = QStringLiteral("Orbital Workshop");
        core::Video vid;
        vid.id = QStringLiteral("abc123DEF45");
        vid.title = QStringLiteral("Building a Rocket Stove");
        vid.uploaded = QDate(QDate::currentDate().year(), 12, 14);
        c.videos << vid;
        c.options.naming = m_s.defaults.naming;
        const QString ext = m_s.defaults.format == QLatin1String("mp4") ? QStringLiteral(".mp4") : QStringLiteral(".mkv");
        example->setText(QStringLiteral("For example: ") +
                         QDir::toNativeSeparators(core::naming::relativeBase(c, vid) + ext));
    };
    updateExample();
    connect(layout, &QComboBox::currentIndexChanged, this, [this, layout, updateExample] {
        m_s.defaults.naming = layout->currentData().toString();
        updateExample();
        changed();
    });

    v->addSpacing(6);
    v->addWidget(heading(QStringLiteral("FOR JELLYFIN")));
    auto check = [&](const QString& text, bool& value, const QString& tip) {
        auto* c = new QCheckBox(text);
        c->setChecked(value);
        c->setToolTip(tip);
        connect(c, &QCheckBox::toggled, this, [this, &value](bool on) { value = on; changed(); });
        v->addWidget(c);
    };
    check(QStringLiteral("Info Files (.nfo)"), m_s.writeNfo,
          QStringLiteral("Each video's title, description and upload date in a file beside it (and, with TV naming, the "
                         "channel's in tvshow.nfo), so Jellyfin shows them without looking anything up. It also tells this "
                         "app which video a file is."));
    check(QStringLiteral("Thumbnails and Channel Pictures"), m_s.saveArt,
          QStringLiteral("Each video's thumbnail, and the channel's picture and banner as the series' poster and background."));
    check(QStringLiteral("Chapters Inside the Video"), m_s.embedChapters,
          QStringLiteral("The video's chapters, so Jellyfin can jump between them."));
    check(QStringLiteral("Subtitles Inside the Video"), m_s.embedSubtitles,
          QStringLiteral("Off: subtitles are saved as .srt files beside the video, which Jellyfin also finds."));
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::newChannelsPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("STARTING OPTIONS")));
    v->addWidget(note(QStringLiteral("A channel added from now on starts with these. Each channel's own options are in "
                                     "its Channel Settings card.")));
    auto* form = new QFormLayout;
    auto bind = [&](const QString& label, const QList<QPair<QString, QString>>& items, QString& value, const QString& tip) {
        auto* c = choice(items, value);
        c->setToolTip(tip);
        connect(c, &QComboBox::currentIndexChanged, this, [this, c, &value] { value = c->currentData().toString(); changed(); });
        form->addRow(label, c);
    };
    bind(QStringLiteral("Quality"), qualityChoices(), m_s.defaults.quality,
         QStringLiteral("The highest quality downloaded. A video that has less comes in the best it has."));
    bind(QStringLiteral("Format"), formatChoices(), m_s.defaults.format,
         QStringLiteral("MKV keeps every quality as it is. MP4 plays on more devices without Jellyfin converting it."));
    bind(QStringLiteral("Subtitles"), subtitleChoices(), m_s.defaults.subtitles,
         QStringLiteral("Subtitles in this language, when the video has them (the channel's own, or YouTube's automatic ones)."));
    bind(QStringLiteral("Sponsor Segments"), sponsorChoices(), m_s.defaults.sponsors,
         QStringLiteral("Sponsor segments as marked by SponsorBlock's community: kept, marked as chapters, or cut out."));
    bind(QStringLiteral("When Added, Choose"),
         {{QStringLiteral("all"), QStringLiteral("All Videos")}, {QStringLiteral("newest10"), QStringLiteral("Newest 10 Videos")},
          {QStringLiteral("newest50"), QStringLiteral("Newest 50 Videos")}, {QStringLiteral("none"), QStringLiteral("None (Choose by Hand)")}},
         m_s.startWith, QStringLiteral("Which of a newly added channel's videos are ticked to start with."));
    v->addLayout(form);

    v->addSpacing(6);
    v->addWidget(heading(QStringLiteral("INCLUDE")));
    v->addWidget(note(QStringLiteral("Kinds of uploads a new channel includes: shown in its list and downloaded. Kinds "
                                     "left out are hidden and never downloaded. Each channel's own Include is above "
                                     "its video list.")));
    for (const auto& [key, label] : {QPair<QString, QString>{QStringLiteral("video"), QStringLiteral("Videos")},
                                     {QStringLiteral("short"), QStringLiteral("Shorts")},
                                     {QStringLiteral("stream"), QStringLiteral("Live Streams")}}) {
        auto* c = new QCheckBox(label);
        c->setChecked(m_s.defaults.newKinds.contains(key));
        const QString k = key;
        connect(c, &QCheckBox::toggled, this, [this, k](bool on) {
            m_s.defaults.newKinds.removeAll(k);
            if (on) m_s.defaults.newKinds << k;
            changed();
        });
        v->addWidget(c);
    }
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::downloadsPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("SPEED")));
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    auto spin = [&](int lo, int hi, int& value, const QString& suffix, const QString& special, const QString& tip) {
        auto* s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(value);
        if (!suffix.isEmpty()) s->setSuffix(suffix);
        if (!special.isEmpty()) s->setSpecialValueText(special);
        s->setMinimumWidth(110);
        s->setToolTip(tip);
        connect(s, &QSpinBox::valueChanged, this, [this, &value](int x) { value = x; changed(); });
        return s;
    };
    form->addRow(QStringLiteral("Parallel Downloads"),
                 spin(1, 4, m_s.parallel, {}, {}, QStringLiteral("Videos downloaded at once. Changes apply during a download too.")));
    form->addRow(QStringLiteral("Download Limit"),
                 spin(0, 1000, m_s.limitMBps, QStringLiteral(" MB/s"), QStringLiteral("No Limit"),
                      QStringLiteral("The most the downloads may use together, to leave room for others on the network.")));
    form->addRow(QStringLiteral("Pause Between Videos"),
                 spin(0, 600, m_s.pauseSeconds, QStringLiteral(" s"), {},
                      QStringLiteral("A short wait between two videos makes YouTube less likely to slow the downloads down.")));
    auto* retries = spin(0, 10, m_s.retries, {}, {}, QStringLiteral("How often a failed download is tried again before it's marked Failed."));
    auto* timesUnit = new QLabel(m_s.retries == 1 ? QStringLiteral("Time") : QStringLiteral("Times"));
    connect(retries, &QSpinBox::valueChanged, timesUnit, [timesUnit](int x) {
        timesUnit->setText(x == 1 ? QStringLiteral("Time") : QStringLiteral("Times"));
    });
    form->addRow(QStringLiteral("Try Failed Videos Again"), row({retries, timesUnit}));
    v->addLayout(form);

    v->addSpacing(6);
    v->addWidget(heading(QStringLiteral("CHECKING FOR NEW VIDEOS")));
    auto* auto_ = new QCheckBox(QStringLiteral("Check Every"));
    auto_->setChecked(m_s.autoCheck);
    auto_->setToolTip(QStringLiteral("While the app is open, every channel is checked this often, and new videos it "
                                     "chooses are downloaded."));
    auto* hours = new QSpinBox;
    hours->setRange(1, 168);
    hours->setValue(m_s.autoCheckHours);
    auto* hoursUnit = new QLabel(m_s.autoCheckHours == 1 ? QStringLiteral("Hour") : QStringLiteral("Hours"));
    connect(auto_, &QCheckBox::toggled, this, [this](bool on) { m_s.autoCheck = on; changed(); });
    connect(hours, &QSpinBox::valueChanged, this, [this, auto_, hoursUnit](int x) {
        m_s.autoCheckHours = x;
        hoursUnit->setText(x == 1 ? QStringLiteral("Hour") : QStringLiteral("Hours"));
        auto_->setChecked(true);   // typing a number turns the check on
        changed();
    });
    v->addWidget(row({auto_, hours, hoursUnit}));
    v->addWidget(note(QStringLiteral("To check while the app is closed, Windows' Task Scheduler can run "
                                     "yt-arch.exe --update-all: it checks every channel, downloads what's chosen and "
                                     "quits, with no window. Its log is update-all.log in the app data folder.")));
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::jellyfinPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("JELLYFIN SERVER")));
    v->addWidget(note(QStringLiteral("Optional. With a server and an API key, Jellyfin is asked to look at the library "
                                     "right after downloads, so new videos show up at once instead of at its next scan.")));
    auto* refresh = new QCheckBox(QStringLiteral("Refresh the Library After Downloads"));
    refresh->setChecked(m_s.jellyfinRefresh);
    connect(refresh, &QCheckBox::toggled, this, [this](bool on) { m_s.jellyfinRefresh = on; changed(); });
    v->addWidget(refresh);
    auto* form = new QFormLayout;
    auto* url = new QLineEdit(m_s.jellyfinUrl);
    url->setPlaceholderText(QStringLiteral("http://localhost:8096"));
    connect(url, &QLineEdit::textChanged, this, [this](const QString& t) { m_s.jellyfinUrl = t.trimmed(); changed(); });
    form->addRow(QStringLiteral("Server Address"), url);
    auto* key = new QLineEdit(m_key);
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText(QStringLiteral("Paste an API Key"));
    key->setToolTip(QStringLiteral("Kept in %1 when OK is clicked.").arg(secrets::where()));
    connect(key, &QLineEdit::textChanged, this, [this](const QString& t) { m_key = t.trimmed(); });
    auto* show = new QToolButton;
    show->setObjectName(QStringLiteral("link"));
    show->setText(QStringLiteral("Show"));
    show->setCheckable(true);
    connect(show, &QToolButton::toggled, key, [key, show](bool on) {
        key->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        show->setText(on ? QStringLiteral("Hide") : QStringLiteral("Show"));
    });
    auto* keyRow = new QWidget;
    auto* kr = new QHBoxLayout(keyRow);
    kr->setContentsMargins(0, 0, 0, 0);
    kr->addWidget(key, 1);
    kr->addWidget(show);
    form->addRow(QStringLiteral("API Key"), keyRow);
    v->addLayout(form);
    v->addWidget(note(QStringLiteral("To make a key: in Jellyfin, open Dashboard, then API Keys, and click the + button.")));
    auto* test = new QPushButton(QStringLiteral("Test Connection"));
    test->setEnabled(!m_sample && m_net);
    if (m_sample || !m_net) test->setToolTip(QStringLiteral("The sample channels don't connect to anything."));
    auto* result = new QLabel;
    result->setWordWrap(true);
    connect(test, &QPushButton::clicked, this, [this, test, result, url] {
        if (m_key.isEmpty()) {
            result->setProperty("tone", QStringLiteral("err"));
            result->setText(QStringLiteral("Paste an API key first."));
            result->style()->polish(result);
            return;
        }
        test->setEnabled(false);
        result->setProperty("tone", QString());
        result->setText(QStringLiteral("Connecting…"));
        result->style()->polish(result);
        // The page may have been made again meanwhile (Reset to Defaults…): its old controls are gone then.
        m_net->jellyfinTest(url->text(), m_key, [test = QPointer<QPushButton>(test), result = QPointer<QLabel>(result)](bool ok, const QString& msg) {
            if (!test || !result) return;
            test->setEnabled(true);
            result->setProperty("tone", ok ? QString() : QStringLiteral("err"));
            result->setText(msg);
            result->style()->polish(result);
        });
    });
    v->addWidget(row({test, result}));
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::signInPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("YOUTUBE SIGN-IN")));
    v->addWidget(note(QStringLiteral("Only needed for age-restricted videos and videos for channel members. The sign-in "
                                     "of a browser on this computer is used while downloading; nothing is copied or saved. "
                                     "Most videos need none.")));
    auto* form = new QFormLayout;
    auto* browser = choice({{QStringLiteral("none"), QStringLiteral("None (Signed Out)")},
                            {QStringLiteral("firefox"), QStringLiteral("Firefox")},
                            {QStringLiteral("chrome"), QStringLiteral("Chrome")},
                            {QStringLiteral("edge"), QStringLiteral("Edge")},
                            {QStringLiteral("brave"), QStringLiteral("Brave")},
                            {QStringLiteral("vivaldi"), QStringLiteral("Vivaldi")},
                            {QStringLiteral("opera"), QStringLiteral("Opera")}},
                           m_s.cookiesBrowser);
    connect(browser, &QComboBox::currentIndexChanged, this, [this, browser] {
        m_s.cookiesBrowser = browser->currentData().toString();
        changed();
    });
    form->addRow(QStringLiteral("Use the Sign-In From"), browser);
    v->addLayout(form);
    v->addWidget(note(QStringLiteral("Chrome, Edge, Brave and Vivaldi must be closed while downloading for this to work. "
                                     "Firefox can stay open.")));
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::toolsPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("DOWNLOAD TOOLS")));
    v->addWidget(note(QStringLiteral("yt-arch downloads with yt-dlp, joins sound and picture with ffmpeg, and needs Deno "
                                     "to read YouTube's pages. All three are free and are fetched into the app data folder "
                                     "the first time they're needed.")));
    auto* table = new QTableWidget(3, 3);
    table->setHorizontalHeaderLabels({QStringLiteral("Tool"), QStringLiteral("Version"), QStringLiteral("Status")});
    const QStringList tools = {QStringLiteral("yt-dlp"), QStringLiteral("ffmpeg"), QStringLiteral("Deno")};
    for (int r = 0; r < 3; ++r) {
        table->setItem(r, 0, new QTableWidgetItem(tools.at(r)));
        table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("–")));
        table->setItem(r, 2, new QTableWidgetItem(m_tools ? QStringLiteral("Looking…") : QStringLiteral("Not Downloaded Yet")));
    }
    auto showVersions = [this, table, tools](const QMap<QString, QString>& v) {
        const QStringList missing = m_tools->missing();
        for (int r = 0; r < 3; ++r) {
            const QString t = tools.at(r);
            table->item(r, 1)->setText(v.value(t).isEmpty() ? QStringLiteral("–") : v.value(t));
            QString status = QStringLiteral("Ready");
            if (missing.contains(t)) status = QStringLiteral("Not Downloaded Yet");
            else if (!QFileInfo(m_tools->paths().ytdlp).absolutePath().startsWith(m_tools->folder()) && t == tools.at(0))
                status = QStringLiteral("The System's Own");
            table->item(r, 2)->setText(status);
        }
    };
    if (m_tools) {
        connect(m_tools, &Tools::versions, table, showVersions);
        m_tools->readVersions();
    }
    table->verticalHeader()->hide();
    table->setShowGrid(false);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setColumnWidth(0, 120);
    table->setColumnWidth(1, 160);
    table->setFixedHeight(table->horizontalHeader()->sizeHint().height() + 3 * table->verticalHeader()->defaultSectionSize() + 4);
    v->addWidget(table);
    const bool anyMissing = m_tools && !m_tools->missing().isEmpty();
    auto* update = new QPushButton(anyMissing || !m_tools ? QStringLiteral("Download Tools Now") : QStringLiteral("Update yt-dlp Now"));
    update->setEnabled(m_tools != nullptr);
    if (!m_tools) update->setToolTip(QStringLiteral("The sample channels need no download tools."));
    auto* status = new QLabel;
    status->setObjectName(QStringLiteral("muted"));
    status->setWordWrap(true);
    if (m_tools) {
        connect(update, &QPushButton::clicked, this, [this, update] {
            update->setEnabled(false);
            if (!m_tools->missing().isEmpty()) m_tools->ensure();
            else m_tools->updateYtDlp(false);
        });
        connect(m_tools, &Tools::progress, status, &QLabel::setText);
        connect(m_tools, &Tools::finished, this, [this, update, status](bool ok, const QString& error) {
            update->setEnabled(true);
            update->setText(m_tools->missing().isEmpty() ? QStringLiteral("Update yt-dlp Now") : QStringLiteral("Download Tools Now"));
            status->setText(ok ? QStringLiteral("Done.") : error);
            m_tools->readVersions();
        });
    }
    v->addWidget(row({update, status}));
    auto* autoUpdate = new QCheckBox(QStringLiteral("Keep yt-dlp Up to Date"));
    m_autoUpdate = autoUpdate;
    autoUpdate->setChecked(m_s.autoUpdateTools);
    autoUpdate->setToolTip(QStringLiteral("YouTube changes often and yt-dlp follows within days: a check for a newer "
                                          "yt-dlp before each download run."));
    connect(autoUpdate, &QCheckBox::toggled, this, [this](bool on) { m_s.autoUpdateTools = on; changed(); });
    v->addWidget(autoUpdate);
    v->addWidget(note(QStringLiteral("Kept in: ") + QDir::toNativeSeparators(QDir(appdata::folder()).filePath(QStringLiteral("tools")))));
    v->addStretch();
    return page;
}

QWidget* SettingsDialog::shortcutsPage()
{
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setSpacing(10);
    v->addWidget(heading(QStringLiteral("KEYBOARD SHORTCUTS")));
    if (!m_shortcuts) {
        v->addWidget(note(QStringLiteral("Keyboard shortcuts are changed in the main window's Settings window.")));
        v->addStretch();
        return page;
    }
    v->addWidget(note(QStringLiteral("Click a shortcut and press the new keys; the clear button removes it. In the menus, "
                                     "right-click a command to change its shortcut there. A page's commands work only while "
                                     "that page is shown, so two pages may use the same keys.")));
    m_keySearch = new QLineEdit;
    m_keySearch->setPlaceholderText(QStringLiteral("Search Commands"));
    m_keySearch->setClearButtonEnabled(true);
    v->addWidget(m_keySearch);
    connect(m_keySearch, &QLineEdit::textChanged, this, &SettingsDialog::filterShortcuts);
    m_keyList = new QTreeWidget;
    m_keyList->setColumnCount(2);
    m_keyList->setHeaderLabels({QStringLiteral("Command"), QStringLiteral("Shortcut")});
    m_keyList->setRootIsDecorated(false);
    m_keyList->setSelectionMode(QAbstractItemView::NoSelection);
    m_keyList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_keyList->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_keyList->header()->resizeSection(1, 220);
    m_keyList->header()->setStretchLastSection(false);
    v->addWidget(m_keyList, 1);
    auto* resetKeys = new QPushButton(QStringLiteral("Reset Shortcuts"));
    resetKeys->setToolTip(QStringLiteral("Every command gets its original keys back."));
    connect(resetKeys, &QPushButton::clicked, this, [this] {
        m_shortcuts->resetAll();
        fillShortcuts();
        showMessage(QStringLiteral("Every command has its original keys again. Cancel puts them back."));
    });
    v->addWidget(row({resetKeys}));
    fillShortcuts();
    return page;
}

void SettingsDialog::fillShortcuts()
{
    if (!m_shortcuts || !m_keyList) return;
    m_keyList->clear();
    // Grouped as the menus are, in their order: a heading for each menu, then its commands.
    std::vector<Command*> sorted;
    QHash<QString, int> begins;
    for (const auto& c : m_shortcuts->commands()) {
        if (!c->action) continue;
        sorted.push_back(c.get());
        if (!begins.contains(c->group) || c->order < begins.value(c->group)) begins.insert(c->group, c->order);
    }
    std::stable_sort(sorted.begin(), sorted.end(), [&begins](const Command* a, const Command* b) {
        const int ga = begins.value(a->group), gb = begins.value(b->group);
        return ga != gb ? ga < gb : a->order < b->order;
    });
    QString group;
    for (Command* c : sorted) {
        if (c->group != group) {
            group = c->group;
            auto* head = new QTreeWidgetItem(m_keyList, {group.toUpper()});
            head->setFirstColumnSpanned(true);
            head->setFlags(Qt::ItemIsEnabled);
            head->setData(0, Qt::UserRole + 1, QStringLiteral("group"));
            QFont f = m_keyList->font();
            f.setPointSizeF(f.pointSizeF() * 0.86);
            f.setWeight(QFont::DemiBold);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 1);
            head->setFont(0, f);
            head->setForeground(0, palette().color(QPalette::PlaceholderText));
        }
        auto* it = new QTreeWidgetItem(m_keyList, {c->label});
        it->setData(0, Qt::UserRole, c->id);
        if (!c->scope.isEmpty()) it->setToolTip(0, QStringLiteral("Works while its page is shown."));
        auto* edit = new QKeySequenceEdit(c->keys);
        edit->setMaximumSequenceLength(1);
        edit->setClearButtonEnabled(true);
        // Qt's own hint is "Press shortcut": in Title Case, like every label.
        if (auto* box = edit->findChild<QLineEdit*>()) box->setPlaceholderText(QStringLiteral("Press a Shortcut"));
        edit->setProperty("commandId", c->id);
        it->setSizeHint(1, QSize(220, edit->sizeHint().height() + 6));
        m_keyList->setItemWidget(it, 1, edit);
        const QString id = c->id;
        connect(edit, &QKeySequenceEdit::editingFinished, this, [this, edit, id] {
            const QString err = m_shortcuts->set(id, edit->keySequence());
            if (err.isEmpty()) {
                m_message->hide();
                return;
            }
            showMessage(err, true);
            if (Command* back = m_shortcuts->find(id)) {
                const QSignalBlocker b(edit);
                edit->setKeySequence(back->keys);   // the keys it still has
            }
        });
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this, [this, id](const QKeySequence& k) {
            if (k.isEmpty()) m_shortcuts->set(id, k);   // the clear button
        });
    }
    filterShortcuts();
}

void SettingsDialog::filterShortcuts()
{
    if (!m_keyList) return;
    // The commands whose name has every word typed; a heading shows while one of its commands does.
    const QStringList words = m_keySearch ? m_keySearch->text().split(QLatin1Char(' '), Qt::SkipEmptyParts) : QStringList();
    QTreeWidgetItem* head = nullptr;
    bool any = false;
    auto close = [&] {
        if (head) head->setHidden(!any);
    };
    for (int i = 0; i < m_keyList->topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = m_keyList->topLevelItem(i);
        if (it->data(0, Qt::UserRole + 1).toString() == QLatin1String("group")) {
            close();
            head = it;
            any = false;
            continue;
        }
        bool show = true;
        for (const QString& w : words) show = show && it->text(0).contains(w, Qt::CaseInsensitive);
        it->setHidden(!show);
        any = any || show;
    }
    close();
}
