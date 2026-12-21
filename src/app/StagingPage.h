// The Staging page (Library > Staging): the videos in qBittorrent's download folder, what each one is (read from its
// name, matched on IMDb), and the name Jellyfin's standard naming gives it. "Add to Ready Folder" makes those names
// in a separate Ready folder (hard links where possible, else copies); the downloaded files are never changed, so
// qBittorrent keeps seeding them. Every run can be undone.
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/Staging.h"

#include <QAbstractTableModel>
#include <QColor>
#include <QHash>
#include <QSet>
#include <QJsonObject>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QTableView;
class QToolButton;
class QVBoxLayout;
class CardMover;

struct StagingRow {
    enum Source { NoMatch, FromImdb, FromName, ByHand };
    enum State { NeedsMatch, Ready, AlreadyThere, Clash, LeftOut };
    core::StagedFile file;
    core::MediaMatch match;
    Source source = NoMatch;
    bool included = true;
    QString target;           // inside the Ready folder (empty: can't be named yet)
    State state = NeedsMatch;
};

class StagingModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { File, Match, NewName, State, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, StateRole };
    using QAbstractTableModel::QAbstractTableModel;
    void setRows(const QList<StagingRow>& rows);
    QList<StagingRow>& rows() { return m_rows; }
    const StagingRow* at(int row) const { return row >= 0 && row < m_rows.size() ? &m_rows.at(row) : nullptr; }
    void changed();                        // the rows' targets or states changed
    void setColors(const QColor& ok, const QColor& err, const QColor& muted, const QColor& warn);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

signals:
    void includedChanged();

private:
    QList<StagingRow> m_rows;
    QColor m_ok, m_err, m_muted, m_warn;
};

class StagingFilter : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setShow(const QString& show);     // all, needs, ready, done
    void setText(const QString& text);

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    void refilter();
    QString m_show = QStringLiteral("all");
    QString m_text;
};

class StagingPage : public Page {
    Q_OBJECT
public:
    explicit StagingPage(Settings& s, QWidget* parent = nullptr);
    ~StagingPage() override;

    QString key() const override { return QStringLiteral("staging"); }
    QString title() const override { return QStringLiteral("Staging"); }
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
    bool canClose() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    QString stagingFolder() const;
    QString readyFolder() const;
    void showFolder(const QString& folder);               // read this folder (Torrents' Open in Staging)
    void refresh();                                       // read the folder again (on a worker thread)
    bool busy() const { return m_scanning || m_working; }
    void addToReady(bool ask = true);
    void undoLast(bool ask = true);
    void setMatchForTests(int row, const core::MediaMatch& m, bool wholeShow);
    void setImdbFolderForTests(const QString& dir) { m_imdbDir = dir; }
    StagingModel* model() const { return m_model; }

    // qBittorrent's download folders on this computer, read from its settings file (never written): the default
    // one first, then the others it remembers. Empty if qBittorrent isn't set up here.
    static QStringList qbittorrentFolders();

signals:
    void refreshed();                                     // a scan (and its matching) finished
    void readyDone();                                     // an Add to Ready Folder run finished

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void fitNewName();
    bool m_fitting = false;
    struct Card {
        QFrame* frame = nullptr;
        QWidget* body = nullptr;
        QToolButton* toggle = nullptr;
        QWidget* head = nullptr;
    };
    static QString fk(const QString& title) { return QStringLiteral("staging/") + title; }
    QFrame* makeCard(const QString& title, QVBoxLayout** body);
    void setCardOpen(const QString& name, bool open, bool save = true);
    void updateStretch();
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    void buildMenu();

    void onScanned(int generation, const QList<StagingRow>& rows);
    void computeTargets();
    void updateButtons();
    void updateSummary();
    void updateImdbCard();
    void chooseMatch(int sourceRow);
    void rowMenu(const QPoint& pos);
    QList<int> selectedSourceRows() const;
    void downloadImdb();
    void buildImdb();
    QString imdbDb() const;
    void loadMemory();                                    // staging.json: matches chosen by hand, left-out files, runs
    void saveMemory();
    void saveSettingsSoon();

    Settings& m_s;
    QString m_imdbDir;
    StagingModel* m_model = nullptr;
    StagingFilter* m_filter = nullptr;
    QTableView* m_table = nullptr;
    QMenu* m_menu = nullptr;

    QScrollArea* m_leftScroll = nullptr;
    QVBoxLayout* m_leftCol = nullptr;
    QVBoxLayout* m_rightCol = nullptr;
    QWidget* m_rightWidget = nullptr;
    QComboBox* m_folderCombo = nullptr;
    QLineEdit* m_readyEdit = nullptr;
    QCheckBox* m_idCheck = nullptr;
    QCheckBox* m_subsCheck = nullptr;
    QLabel* m_imdbStatus = nullptr;
    QPushButton* m_imdbBtn = nullptr;
    QComboBox* m_showCombo = nullptr;
    QLineEdit* m_search = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_emptyText = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QLabel* m_note = nullptr;
    QProgressBar* m_progress = nullptr;

    QHash<QString, Card> m_cards;
    CardMover* m_mover = nullptr;
    QTimer m_saveTimer;

    // What's remembered between runs (staging.json in the app data folder)
    QHash<QString, core::MediaMatch> m_fileMatches;       // file path -> match chosen by hand
    QHash<QString, core::MediaMatch> m_showMatches;       // show key -> series chosen by hand
    QSet<QString> m_leftOut;                              // file paths left out
    QList<QJsonObject> m_runs;                            // the last runs: files and folders made

    int m_generation = 0;
    bool m_scanning = false;
    bool m_working = false;                               // Add to Ready Folder running
    std::shared_ptr<std::atomic_bool> m_stop;
    QNetworkAccessManager* m_net = nullptr;
    bool m_imdbBusy = false;
};
