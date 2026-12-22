// The YouTube page (Sources > YouTube): channels and their options on the left; the chosen channel's videos, the
// download's progress and the Activity log on the right; Check for New Videos and Start / Pause / Stop Download in
// its bottom bar.
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/DownloadQueue.h"
#include "core/Engine.h"

#include <QDate>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <functional>
#include <memory>

class QAction;
class QActionGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class SlidingList;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QToolButton;
class QVBoxLayout;
class Cards;
class Net;
class Shortcuts;
class ThumbPreview;
class Tools;
class VideoFilter;
class VideoModel;
class VideoTable;

class YouTubePage : public Page {
    Q_OBJECT
public:
    // tools: the download tools (nullptr with the sample engine, which needs none).
    YouTubePage(Settings& s, core::Engine* engine, Tools* tools, QWidget* parent = nullptr);
    ~YouTubePage() override;

    QString key() const override { return QStringLiteral("youtube"); }
    QString title() const override { return QStringLiteral("YouTube"); }
    QMenu* toolsMenu() override { return m_menu; }
    void addViewItems(QMenu* view) override;
    QString badge() const override;
    QString statusText() const override;
    QString statusTone() const override;
    void applyLook() override;
    void setCardsLocked(bool locked) override;
    void setActivityShown(bool shown) override;
    bool activityShown() const override;
    void resetView() override;
    void focusSearch() override;
    void selectAll() override;
    bool canClose() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    QList<core::Channel> channels() const;
    void setChannels(const QList<core::Channel>& channels);
    void selectChannel(int index);
    void startDownload();
    void hoverRowForShots(int row) { showPreview(row); }
    void openSettings(int page = 0);   // the Settings window, at this page
    void setShortcuts(Shortcuts* s) { m_shortcuts = s; }   // for the Settings window's Keyboard Shortcuts page
    void unitsChanged() override;
    bool isSample() const { return m_engine->isSample(); }
    // --update-all: check every channel and download what's chosen, with no window and no dialogs. The Activity
    // lines also go to update-all.log in the app data folder. unattendedDone() at the end.
    void runUnattended();
    // Looks in the channels' folders again (all channels when ids is empty), on a worker thread: downloaded videos
    // whose files are gone become Deleted (unticked), videos found there become Downloaded. By itself at the start,
    // when a channel is chosen and when the window is used again (not more often than every few seconds a channel);
    // manual: Refresh From Disk, which also says when nothing changed. diskRefreshed() when the results are in.
    void refreshFromDisk(const QStringList& ids, bool manual);

signals:
    void unattendedDone(int exitCode);
    void diskRefreshed();

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:

    // Building the page
    void buildMenus();
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    QFrame* makeCard(const QString& title, QVBoxLayout** body, QLabel** titleLabel = nullptr);
    QToolButton* linkButton(const QString& text);
    void setCardOpen(const QString& name, bool open, bool save = true);
    void setupCardMover();

    // Channels
    core::Channel* current() const;
    int currentIndex() const;
    core::Channel* channelById(const QString& id) const;
    void refreshChannelList();
    void showChannel();
    void loadChannelOptions();
    void channelOptionsChanged();
    void addChannel();
    void onLookedUp(const QString& url, const core::Channel& c);
    void onLookUpFailed(const QString& url, const QString& reason);
    void checkChannels(const QList<int>& indexes);
    void onChecked(const QString& channelId, const core::Channel& fresh);
    void withTools(std::function<void()> then);   // fetches missing download tools first (real engine)
    void applyEngineOptions();
    void writeChannelArt(const core::Channel& c);
    void onCheckFailed(const QString& channelId, const QString& reason);
    // Shorts' lengths and dates, looked up after a listing (YouTube's Shorts tab gives neither).
    void fetchMissingDetails(const core::Channel& c);
    void onDetailsFound(const QString& channelId, const QString& videoId, int seconds, const QDate& uploaded);
    void applyDetails();
    void applyDiskResults(const QList<core::Channel>& scanned, bool manual);
    void removeChannel(int index);
    void moveChannel(int index, int by);
    void channelMenu(const QPoint& pos);
    void openFolder(const QString& folder);

    // Videos
    QList<int> selectedSourceRows() const;
    void chooseVisible(bool on);
    void toggleSelected();
    void setChosen(const QList<int>& rows, bool on);
    void videoMenu(const QPoint& pos);
    void copyLinks();                       // the selected videos' links, one per line
    QString whyNoChannel() const;           // empty when a channel is chosen
    QString whyNoFolder(const core::Channel* c) const;   // empty when the folder can be opened
    void showPreview(int proxyRow);
    void applyPreviewRoom();               // the free strip right of the columns, while thumbnails are shown
    int previewWidth() const;
    void updateSummary();
    void updateEmptyText();
    void updateIncludeButton();
    // Include changed: kinds turned on tick their videos not downloaded yet, kinds turned off untick them and hide.
    void setIncluded(const QStringList& kinds);
    void clearStatuses(const QList<int>& rows);   // source rows

    // Downloads
    void beginDownload();
    void pauseDownload();
    void stopDownload();
    void retryFailed();
    void onJobStarted(const core::Job& job);
    void onJobFinished(const core::Job& job, const core::Outcome& outcome);
    void onAllDone(bool stopped);
    void updateButtons();
    void updateProgress();
    void afterDownload();

    void saveSettingsSoon();
    void saveChannelsSoon();
    void finishUnattended(int code);

    Settings& m_s;
    core::Engine* m_engine;
    Tools* m_tools = nullptr;
    Net* m_net = nullptr;
    QList<std::function<void()>> m_afterTools;   // waiting for the download tools
    bool m_startAfterCheck = false;              // the timed check downloads what it finds
    bool m_preparing = false;                    // Start clicked; the tools are being fetched or updated
    bool m_headless = false;                     // --update-all
    QTimer m_channelsSaveTimer;
    core::DownloadQueue* m_queue;
    QList<std::shared_ptr<core::Channel>> m_channels;
    QSet<QString> m_checking;              // channel ids being checked
    QString m_lookingUp;                   // the url being looked up

    // Bottom bar
    QPushButton* m_checkBtn = nullptr;
    QPushButton* m_diskBtn = nullptr;
    bool m_diskBusy = false;                 // a look at the folders is running on a worker thread
    QStringList m_diskAgain;                 // asked for meanwhile ("*": every channel)
    bool m_diskAgainManual = false;
    QHash<QString, qint64> m_diskLast;       // when each channel's folder was last looked at (ms since epoch)
    QTimer m_detailsTimer;                   // fills Shorts' details into the list a few times a second
    QHash<QString, QHash<QString, QPair<int, QDate>>> m_pendingDetails;   // channel -> video -> length, date
    QSet<QString> m_detailsAsked;            // channels whose missing details were asked for in this run
    int m_unattendedWaits = 0;               // --update-all: half-seconds waited for Shorts' details at the end
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_pauseBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QLabel* m_startNote = nullptr;

    // Left column
    QScrollArea* m_leftScroll = nullptr;
    QVBoxLayout* m_leftCol = nullptr;
    QLineEdit* m_urlEdit = nullptr;
    QPushButton* m_addBtn = nullptr;
    QLabel* m_addNote = nullptr;
    SlidingList* m_channelList = nullptr;
    QFrame* m_channelsCard = nullptr;
    QWidget* m_optionsBody = nullptr;
    QLabel* m_optionsNote = nullptr;
    QLineEdit* m_csFolder = nullptr;
    QComboBox* m_csQuality = nullptr;
    QComboBox* m_csFormat = nullptr;
    QComboBox* m_csNaming = nullptr;
    QComboBox* m_csSubs = nullptr;
    QComboBox* m_csSponsors = nullptr;
    QCheckBox* m_csKeep = nullptr;
    QSpinBox* m_csKeepCount = nullptr;
    QLabel* m_csKeepUnit = nullptr;
    bool m_loadingOptions = false;

    // Right column
    QVBoxLayout* m_rightCol = nullptr;
    QWidget* m_rightWidget = nullptr;
    QFrame* m_videosCard = nullptr;
    QFrame* m_progressCard = nullptr;
    QFrame* m_activityCard = nullptr;
    QLabel* m_videosTitle = nullptr;
    QToolButton* m_includeBtn = nullptr;     // Include: the chosen channel's kinds of uploads
    QList<QAction*> m_includeKinds;
    QAction* m_includeOnlyShorts = nullptr;
    QAction* m_includeAll = nullptr;
    QComboBox* m_rangeCombo = nullptr;
    QLineEdit* m_search = nullptr;
    VideoTable* m_table = nullptr;
    VideoModel* m_model = nullptr;
    VideoFilter* m_filter = nullptr;
    ThumbPreview* m_preview = nullptr;
    QLabel* m_emptyText = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_progTitle = nullptr;
    QProgressBar* m_progBar = nullptr;
    QLabel* m_progStats = nullptr;
    QLabel* m_progBytes = nullptr;
    QLabel* m_banner = nullptr;
    QPlainTextEdit* m_log = nullptr;

    // Menus
    QMenu* m_menu = nullptr;
    QAction* m_thumbsAct = nullptr;
    QList<QPair<QAction*, std::function<QPushButton*()>>> m_buttonActions;
    QList<QAction*> m_channelActions;      // need a chosen channel
    QAction* m_removeAct = nullptr;        // also the channel list's (Delete there)
    QAction* m_retryAct = nullptr;
    QAction* m_clearStatusAct = nullptr;   // the selected videos' Failed, Unavailable or Deleted made blank
    QAction* m_libraryAct = nullptr;       // Open Library Folder
    QAction* m_channelFolderAct = nullptr; // Open Channel Folder
    QAction* m_copyLinksAct = nullptr;     // the chosen videos' links (Ctrl+C in the video list)
    QActionGroup* m_afterGroup = nullptr;
    Shortcuts* m_shortcuts = nullptr;

    Cards* m_cards = nullptr;
    QTimer m_saveTimer;
    QTimer m_uiTimer;                      // the Progress card, while a download runs
    QTimer m_autoCheckTimer;
};
