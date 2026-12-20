// The main window: channels and their options on the left; the chosen channel's videos, the download's progress
// and the Activity log on the right; Check for New Videos and Start / Pause / Stop Download in the bottom bar.
#pragma once

#include "Settings.h"
#include "core/DownloadQueue.h"
#include "core/Engine.h"

#include <QHash>
#include <QMainWindow>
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
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSlider;
class QSpinBox;
class QToolButton;
class QVBoxLayout;
class ThumbPreview;
class VideoFilter;
class VideoModel;
class VideoTable;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(Settings& s, core::Engine* engine, QWidget* parent = nullptr);
    ~MainWindow() override;

    void log(const QString& text, bool detailed = false);
    void setChannels(const QList<core::Channel>& channels);
    void selectChannel(int index);
    void startDownload();
    void hoverRowForShots(int row) { showPreview(row); }

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    struct Card {
        QFrame* frame = nullptr;
        QWidget* body = nullptr;
        QToolButton* toggle = nullptr;
    };

    // Building the window
    void buildMenus();
    QWidget* buildHeader();
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    QFrame* makeCard(const QString& title, QVBoxLayout** body, QLabel** titleLabel = nullptr);
    QToolButton* linkButton(const QString& text);
    void setCardOpen(const QString& name, bool open, bool save = true);
    void updateStretch();

    // Look
    QAction* addThemeAction(QMenu* menu, const QString& text, const QString& key);
    void applyTheme();
    void previewTheme(const QString& key);
    void endThemePreview();
    void applyOpacity();
    bool followsOpacity(const QWidget* w) const;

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
    void onChecked(const QString& channelId, const QList<core::Video>& uploads);
    void onCheckFailed(const QString& channelId, const QString& reason);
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
    void showPreview(int proxyRow);
    void updateSummary();
    void updateEmptyText();
    void updateShowButton();

    // Downloads
    void pauseDownload();
    void stopDownload();
    void retryFailed();
    void onJobStarted(const core::Job& job);
    void onJobFinished(const core::Job& job, bool ok, const QString& error);
    void onAllDone(bool stopped);
    void updateButtons();
    void updateProgress();
    void afterDownload();

    void openSettings(int page = 0);
    void resetSettings();
    void resetView();
    void saveSettingsSoon();
    void saveChannelsSoon();
    void about();

    Settings& m_s;
    core::Engine* m_engine;
    core::DownloadQueue* m_queue;
    QList<std::shared_ptr<core::Channel>> m_channels;
    QSet<QString> m_checking;              // channel ids being checked
    QString m_lookingUp;                   // the url being looked up

    // Header and bottom bar
    QLabel* m_pill = nullptr;
    QLabel* m_previewPill = nullptr;
    QToolButton* m_notKept = nullptr;
    QPushButton* m_checkBtn = nullptr;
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
    QListWidget* m_channelList = nullptr;
    QFrame* m_channelsCard = nullptr;
    QWidget* m_optionsBody = nullptr;
    QLabel* m_optionsNote = nullptr;
    QLineEdit* m_csFolder = nullptr;
    QComboBox* m_csQuality = nullptr;
    QComboBox* m_csFormat = nullptr;
    QComboBox* m_csSubs = nullptr;
    QComboBox* m_csSponsors = nullptr;
    QToolButton* m_csNewBtn = nullptr;
    QList<QAction*> m_csNewKinds;
    QCheckBox* m_csKeep = nullptr;
    QSpinBox* m_csKeepCount = nullptr;
    QLabel* m_csKeepUnit = nullptr;
    bool m_loadingOptions = false;

    // Right column
    QVBoxLayout* m_rightCol = nullptr;
    QFrame* m_videosCard = nullptr;
    QFrame* m_progressCard = nullptr;
    QFrame* m_activityCard = nullptr;
    QLabel* m_videosTitle = nullptr;
    QToolButton* m_showBtn = nullptr;
    QList<QAction*> m_showKinds;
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
    QMenu* m_viewMenu = nullptr;
    QActionGroup* m_themeGroup = nullptr;
    QAction* m_showLogAct = nullptr;
    QAction* m_detailedAct = nullptr;
    QAction* m_topAct = nullptr;
    QAction* m_thumbsAct = nullptr;
    QList<QPair<QAction*, std::function<QPushButton*()>>> m_buttonActions;
    QList<QAction*> m_channelActions;      // need a chosen channel
    QAction* m_removeAct = nullptr;
    QAction* m_retryAct = nullptr;
    QActionGroup* m_dataUnitGroup = nullptr;
    QActionGroup* m_speedUnitGroup = nullptr;
    QActionGroup* m_afterGroup = nullptr;
    QSlider* m_opacitySlider = nullptr;
    QLabel* m_opacityValue = nullptr;

    QHash<QString, Card> m_cards;
    QTimer m_saveTimer;
    QTimer m_uiTimer;                      // the Progress card, while a download runs
    QTimer m_autoCheckTimer;
    QTimer m_themePreviewTimer;
    QString m_themePreviewing;
    QHash<int, bool> m_effectsDefault;
    QString m_jellyfinKey;                 // in memory only until the credential store is wired up
};
