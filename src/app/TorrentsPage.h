// The Torrents page (Sources > Torrents): the torrents of the chosen engine, qBittorrent (through its Web UI) or the
// app's own (libtorrent): progress, speeds, pause, resume, remove (keeping the files unless asked), add a magnet
// link or a .torrent file, and open a finished one's folder on the Staging page.
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/Services.h"
#include "core/TorrentSearch.h"

#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <functional>

class QAction;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTableView;
class BuiltinTorrents;
class ListTable;
class Cards;
class QbtClient;
class QVBoxLayout;
class TorrentEngine;
class TorrentSearcher;

class TorrentModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Size, Progress, Down, Up, Eta, State, Ratio, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, ProgressRole, FilterRole };
    using QAbstractTableModel::QAbstractTableModel;
    void setTorrents(const QList<core::QbtTorrent>& t);   // keeps rows in place when only numbers change
    const core::QbtTorrent* at(int row) const { return row >= 0 && row < m_list.size() ? &m_list.at(row) : nullptr; }
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

private:
    QList<core::QbtTorrent> m_list;
};

// The Search card's results (qBittorrent's search plugins).
class SearchModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Size, Seeds, Leech, Site, Published, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1 };
    using QAbstractTableModel::QAbstractTableModel;
    void clear();
    void add(const QList<core::search::Result>& r);
    const core::search::Result* at(int row) const { return row >= 0 && row < m_list.size() ? &m_list.at(row) : nullptr; }
    int sites() const;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

private:
    QList<core::search::Result> m_list;
};

class TorrentsPage : public Page {
    Q_OBJECT
public:
    explicit TorrentsPage(Settings& s, QWidget* parent = nullptr);
    ~TorrentsPage() override;

    QString key() const override { return QStringLiteral("torrents"); }
    QString title() const override { return QStringLiteral("Torrents"); }
    QMenu* toolsMenu() override { return m_menu; }
    QString badge() const override;
    QString statusText() const override;
    QString statusTone() const override;
    void applyLook() override;
    void setCardsLocked(bool locked) override;
    void setActivityShown(bool shown) override;
    bool activityShown() const override;
    void resetView() override;
    void unitsChanged() override;
    void focusSearch() override;
    void selectAll() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    void connectEngine();                  // sign in to qBittorrent, or start the built-in engine
    void disconnectEngine();
    void startIfChosen();                   // at the app's start: the chosen engine connects by itself
    void setEngine(const QString& key);     // "qbittorrent" or "builtin"
    QString engineKey() const;
    bool isConnected() const { return m_connected; }
    TorrentModel* model() const { return m_model; }
    BuiltinTorrents* builtin() const { return m_lt; }
    void setBuiltinStateFolder(const QString& folder) { m_stateFolder = folder; }   // tests
    void setLoopbackOnly(bool on) { m_loopbackOnly = on; }                         // tests: no real network
    void refresh();
    // The Search card: qBittorrent's search plugins (through qBittorrent when it's the engine and connected, else run
    // here with Python), and a result added to the engine in use.
    void search(const QString& query);
    void stopSearch();
    void addSearchResult(int row);
    SearchModel* searchModel() const { return m_searchModel; }
    void showSearchSampleForScreenshot();   // --screenshot --search-sample: made-up results (README pictures)
    TorrentSearcher* searcher() const { return m_searcher; }

signals:
    void openInStaging(const QString& folder);
    void refreshed();                       // the list arrived (tests)
    void searchFinished(int total);         // tests

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    void buildMenu();
    QStringList selectedHashes() const;
    QList<core::QbtTorrent> selectedTorrents() const;
    void act(const QString& what);
    void removeSelected();
    void addLink();
    void addFile();
    void updateButtons();
    void updateEmptyText();
    void saveSettingsSoon();
    void applyBuiltinOptions();
    void chooseSaveFolder();
    QString who() const;                    // "qBittorrent" or "The built-in engine", in messages

    Settings& m_s;
    Cards* m_cards = nullptr;
    QbtClient* m_qbt = nullptr;
    BuiltinTorrents* m_lt = nullptr;
    TorrentEngine* m_engine = nullptr;      // one of the two
    QString m_stateFolder;                  // the built-in engine's state; empty: <app data>/torrents
    bool m_loopbackOnly = false;
    QMenu* m_menu = nullptr;
    QAction* m_removeAct = nullptr;         // Remove…: the Tools menu's and the list's (Delete there)
    bool m_connected = false;
    bool m_connecting = false;
    QString m_defaultSave;
    QList<core::QbtTorrent> m_last;

    QScrollArea* m_leftScroll = nullptr;
    QComboBox* m_engineCombo = nullptr;
    QWidget* m_qbtBox = nullptr;            // the Web UI's fields
    QWidget* m_ltBox = nullptr;             // the built-in engine's fields
    QComboBox* m_connection = nullptr;      // any connection, or only through the VPN
    QSpinBox* m_port = nullptr;
    QSpinBox* m_downLimit = nullptr;
    QSpinBox* m_upLimit = nullptr;
    QLineEdit* m_url = nullptr;
    QLineEdit* m_user = nullptr;
    QLineEdit* m_password = nullptr;
    QPushButton* m_connectBtn = nullptr;
    QLabel* m_status = nullptr;
    QLineEdit* m_link = nullptr;
    QComboBox* m_saveTo = nullptr;
    QComboBox* m_filterCombo = nullptr;
    QLineEdit* m_search = nullptr;
    ListTable* m_table = nullptr;
    TorrentModel* m_model = nullptr;
    QSortFilterProxyModel* m_filter = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_emptyText = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_pauseBtn = nullptr;
    QPushButton* m_resumeBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QPushButton* m_stagingBtn = nullptr;
    QTimer m_poll;
    QTimer m_saveTimer;
    QColor m_accent, m_track;

    // Search
    TorrentSearcher* m_searcher = nullptr;
    SearchModel* m_searchModel = nullptr;
    QSortFilterProxyModel* m_searchSort = nullptr;
    QLineEdit* m_query = nullptr;
    QComboBox* m_category = nullptr;
    QComboBox* m_plugin = nullptr;
    QPushButton* m_searchBtn = nullptr;
    ListTable* m_results = nullptr;
    QLabel* m_searchNote = nullptr;
    bool m_pluginsAsked = false;            // the plugin list was asked for (first shown)
    void buildSearch(QVBoxLayout* body);
    void fillPlugins();
};
