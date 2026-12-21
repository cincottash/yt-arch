// The Server page (Library > Server): the servers set up here, the chosen one's status (disk space, Jellyfin,
// uptime), and its folders as a file manager over SSH, with what Dolphin, Thunar and File Explorer do well (researched
// 2026-12-21): a breadcrumb path, Places (home, media, root, Trash, pinned and recent folders), Back / Forward / "..",
// a filter as you type and a search of the folders below, hidden files on request, a preview pane, Properties (sizes
// and counts worked out on the server, permissions), cut / copy / paste / duplicate done on the server, drag and drop
// inside the list and with Windows, the Trash (with Restore), bulk rename, archives, and Undo. The commands run on
// the server itself (core/RemoteOps), so copying a folder never goes through this PC.
#pragma once

#include "ListTable.h"
#include "Page.h"
#include "Settings.h"
#include "core/FolderHistory.h"
#include "core/RemoteOps.h"
#include "core/Ssh.h"

#include <QAbstractTableModel>
#include <QListWidget>
#include <QMimeData>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <functional>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTableView;
class QToolButton;
class QVBoxLayout;
class Cards;
class PathBar;
class RemotePreview;
class SshConnection;

class RemoteModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Size, Modified, Kind, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, IsDirRole, IsParentRole, IsHiddenRole };
    using QAbstractTableModel::QAbstractTableModel;
    // parentRow: a ".." row first, the folder above (not in the root folder). kinds: what the Kind column says for
    // each entry instead of its kind (the Trash: where it was), empty for none.
    void setEntries(const QList<core::RemoteEntry>& e, bool parentRow = false, const QStringList& kinds = {});
    bool isParent(int row) const { return m_parentRow && row == 0; }
    int entryIndex(int row) const { return row - (m_parentRow ? 1 : 0); }   // -1 for ".."
    // The entry of a row; nullptr for the ".." row, so it's never renamed, deleted or downloaded.
    const core::RemoteEntry* at(int row) const
    {
        const int i = entryIndex(row);
        return i >= 0 && i < m_entries.size() ? &m_entries.at(i) : nullptr;
    }
    const QList<core::RemoteEntry>& entries() const { return m_entries; }
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    void setKindHeader(const QString& h);                     // "Kind", or "Was In" for the Trash

private:
    QList<core::RemoteEntry> m_entries;
    QStringList m_kinds;
    QString m_kindHeader = QStringLiteral("Kind");
    bool m_parentRow = false;
};

class RemoteSort : public QSortFilterProxyModel {   // ".." first, then folders, like File Explorer; the filter box
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setFilterText(const QString& text);
    void setShowHidden(bool on);

protected:
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    void refilter();
    QString m_text;
    bool m_hidden = false;
};

// The file list: keys as a file manager (Enter opens, Backspace goes up, F2 renames, Delete to the Trash, Shift+Delete
// for good, Alt+Enter Properties), items dragged by pressing on them (a selection box from the free space), and drops
// of the app's own items or Windows files onto a folder row or the list.
class RemoteTable : public ListTable {
    Q_OBJECT
public:
    explicit RemoteTable(QWidget* parent = nullptr);
    std::function<void()> onOpen, onUp, onRename, onDelete, onDeleteForever, onProperties;
    std::function<QMimeData*()> makeDrag;                      // the selection as a drag (nullptr: nothing to drag)
    // A drop: folderRow is the source-model row of the folder dropped on (-1: the list itself, the folder shown).
    std::function<void(const QMimeData*, Qt::DropAction, int folderRow)> onDrop;
    std::function<bool(int sourceRow)> isFolderRow;
    int dropRow() const { return m_dropRow; }                  // tests: the row highlighted under a drag

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void paintEvent(QPaintEvent* e) override;

private:
    int folderRowAt(const QPoint& viewportPos) const;          // source row of a folder under the point, else -1
    bool m_armed = false;                                      // pressed on an item: moving starts a drag
    QPoint m_pressPos;
    int m_dropRow = -1;                                        // proxy row highlighted under a drag
};

// Places (as Dolphin's): Home, Media Folder, Root, Trash, then the folders pinned and the ones opened lately. Items
// dragged onto a place are moved there (onto the Trash: to the Trash).
class PlacesList : public QListWidget {
    Q_OBJECT
public:
    using QListWidget::QListWidget;
    std::function<void(const QMimeData*, Qt::DropAction, const QString& place)> onDrop;
    // Folders dropped on the free space or a heading: pinned (as in Dolphin's Places).
    std::function<void(const QStringList& folders)> onPin;

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
};

// What's dragged out of the list: the app's own list of server paths, and, when Windows asks for files (a drop on
// Explorer or the desktop), the files themselves, downloaded right then into a temporary folder.
class RemoteMime : public QMimeData {
    Q_OBJECT
public:
    static QString internalFormat() { return QStringLiteral("application/x-yt-arch-remote"); }
    std::function<QStringList()> download;                     // local copies of the items (empty: none)
    QStringList formats() const override;
    bool hasFormat(const QString& mime) const override;

protected:
    QVariant retrieveData(const QString& mime, QMetaType type) const override;

private:
    mutable bool m_fetched = false;
    mutable QList<QUrl> m_urls;
};

class ServerPage : public Page {
    Q_OBJECT
public:
    explicit ServerPage(Settings& s, QWidget* parent = nullptr);
    ~ServerPage() override;

    QString key() const override { return QStringLiteral("server"); }
    QString title() const override { return QStringLiteral("Server"); }
    QMenu* toolsMenu() override { return m_menu; }
    QString statusText() const override;
    QString statusTone() const override;
    void setCardsLocked(bool locked) override;
    void setActivityShown(bool shown) override;
    bool activityShown() const override;
    void resetView() override;
    void focusSearch() override;
    void selectAll() override;
    bool canClose() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    const core::SshProfile* currentProfile() const;
    // How a folder is opened: Go (a new place: Back can return), Back or Forward (along the history).
    enum class Nav { Go, Back, Forward };
    void openFolder(const QString& path, Nav nav = Nav::Go);
    QString folder() const { return m_path; }
    bool isConnected() const;
    void back();                                              // the folder before (M4, Alt+Left)
    void forward();                                           // the one after, after Back (M5, Alt+Right)
    bool canGoBack() const { return m_history.canGoBack(); }
    bool canGoForward() const { return m_history.canGoForward(); }

    // The file manager's commands (menus, keys and tests).
    enum class View { Folder, Search, Trash };
    View view() const { return m_view; }
    void copySelection(bool cut);                             // Ctrl+C, Ctrl+X
    void paste(const QString& intoFolder = {});               // Ctrl+V (into the folder shown, or the one given)
    void duplicateSelection();                                // Ctrl+D
    void trashSelection();                                    // Delete
    void deleteSelectedForever();                             // Shift+Delete (asks first)
    void openTrash();
    void restoreSelection();                                  // in the Trash
    void emptyTrash();                                        // asks first
    void undo();                                              // Ctrl+Z
    QString undoText() const;                                 // what Undo would undo ("" when nothing)
    void showProperties();                                    // Alt+Enter
    void renameSelection();                                   // F2: one, or several at once
    void newFolder();
    void newTextFile();
    void compressSelection(core::remote::ArchiveKind kind);
    void extractSelection(bool intoOwnFolder);
    void searchBelow(const QString& text);                    // Enter in the filter box
    void setShowHidden(bool on);                              // Ctrl+H
    void setPreviewShown(bool on);                            // Alt+P
    void pinFolder(const QString& path, bool pin);
    QList<core::RemoteEntry> selectedEntries() const;
    bool busy() const { return m_transferring; }
    // --screenshot --server-sample: the file manager as if connected, with made-up folders (README pictures; nothing
    // is connected and no command works).
    void showSampleForScreenshot();
    // Tests: a conflict answer given ahead (Replace, KeepBoth, Skip), so no question box opens.
    enum class Conflict { Ask, Replace, KeepBoth, Skip, Cancel };
    void setConflictAnswerForTests(Conflict c) { m_testConflict = c; }

signals:
    void serversChanged();                                    // added, changed or removed (Transfer and Console list them)
    void openConsole(const core::SshProfile& p, const QString& folder);
    void listed();                                            // a folder's listing arrived (tests)
    void jobDone(bool ok);                                    // a copy, move, trash, archive... finished (tests)
    void previewShown();                                      // the preview pane filled in (tests)

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;   // the mouse's back and forward buttons, anywhere on the page

private:
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    void buildMenu();
    void refreshServerList();
    void addServer();
    void editServer();
    void removeServer();
    void connectCurrent();
    void disconnect();
    void refreshStatus();
    void up();
    void downloadSelected();
    void uploadFiles();
    void rowMenu(const QPoint& pos);
    void serverMenu(const QPoint& pos);                       // the servers list's right-click menu
    QString whyNoMediaFolder() const;                         // empty when Media Folder can open it
    void updateButtons();
    void saveSettingsSoon();

    // ServerFiles.cpp: the file manager's work
    struct Job {
        QString what;                                         // "Copying 3 items", for the log and the status line
        QString command;                                      // run on the server (stoppable)
    };
    void runJob(const Job& job, std::function<void(int code, const QString& out, const QString& err)> done);
    QString pathOf(const core::RemoteEntry& e) const;         // the entry's full path (search results hold a relative one)
    void transferItems(const QStringList& sources, const QString& destFolder, bool move);
    void uploadLocal(const QStringList& localPaths, const QString& destFolder);
    void downloadTo(const QList<core::RemoteEntry>& items, const QString& localFolder,
                    std::function<void(const QStringList& localPaths, const QStringList& errors)> done, bool quiet = false);
    QStringList downloadForDrag(const QList<core::RemoteEntry>& items);   // blocking: the drop on Windows waits for it
    void dropOnFolder(const QMimeData* data, Qt::DropAction action, const QString& folder);
    Conflict askConflict(int count, const QString& folder, bool canMerge);
    void listNames(const QString& folder, std::function<void(bool ok, const QStringList& names)> done);
    void fillPlaces();
    void openPlace(QListWidgetItem* it);
    void placesMenu(const QPoint& pos);
    void rememberRecent(const QString& path);
    void updateStatusLine();
    void schedulePreview();
    void loadPreview();
    void showTrash(const QList<core::remote::TrashItem>& items);
    QList<core::remote::TrashItem> selectedTrash() const;
    core::SshProfile* editableProfile();

    Settings& m_s;
    Cards* m_cards = nullptr;
    SshConnection* m_conn = nullptr;
    QMenu* m_menu = nullptr;
    QString m_path;                                           // the folder shown (the one searched, in a search)
    QString m_home;                                           // the server's home folder (after connecting)
    core::FolderHistory m_history;                            // the folders before and after this one
    View m_view = View::Folder;
    QString m_searchText;
    QList<core::remote::TrashItem> m_trashItems;              // the Trash view's rows, in the model's order
    qint64 m_freeBytes = -1, m_diskTotal = -1;                // the drive the folder is on
    bool m_connecting = false;
    bool m_transferring = false;                              // a job or a copy to or from the server runs

    struct Clip {
        QStringList paths;
        bool cut = false;
        QString server;
    } m_clip;
    QSet<QString> m_clipDirs;                                 // paths known to be folders (cut, copied or dragged)
    struct UndoStep {
        enum Kind { Rename, Move, Copy, Trash, Created } kind;
        QList<QPair<QString, QString>> pairs;                 // Rename, Move, Copy: (from, to)
        QStringList paths;                                    // Trash, Created
        QString text;                                         // "Move of 3 items"
    };
    QList<UndoStep> m_undo;
    Conflict m_testConflict = Conflict::Ask;
    bool m_sample = false;                                    // showSampleForScreenshot: shown as connected
    QTimer m_previewTimer;
    int m_previewSeq = 0;

    QScrollArea* m_leftScroll = nullptr;
    QListWidget* m_servers = nullptr;
    QPushButton* m_connectBtn = nullptr;
    QPushButton* m_editBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QLabel* m_status = nullptr;
    PathBar* m_pathBar = nullptr;
    QToolButton* m_backBtn = nullptr;
    QToolButton* m_forwardBtn = nullptr;
    QLineEdit* m_filter = nullptr;
    QSplitter* m_split = nullptr;
    PlacesList* m_places = nullptr;
    RemotePreview* m_preview = nullptr;
    RemoteTable* m_table = nullptr;
    RemoteModel* m_model = nullptr;
    RemoteSort* m_sort = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_emptyText = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_newFolderBtn = nullptr;
    QPushButton* m_uploadBtn = nullptr;
    QPushButton* m_downloadBtn = nullptr;
    QPushButton* m_restoreBtn = nullptr;                      // in the Trash
    QPushButton* m_emptyTrashBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QProgressBar* m_progress = nullptr;
    QAction* m_hiddenAct = nullptr;
    QAction* m_previewAct = nullptr;
    QAction* m_undoAct = nullptr;
    QAction* m_pasteAct = nullptr;
    QList<QAction*> m_fileActions;                            // need a connection (and no job running)
    QTimer m_saveTimer;
};
