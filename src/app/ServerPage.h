// The Server page (Library > Server): the servers set up here, the chosen one's status (disk space, Jellyfin,
// uptime), and its folders as a file manager over SFTP: open, rename, new folder, delete, download, upload.
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/Ssh.h"

#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QTimer>

class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QTableView;
class QVBoxLayout;
class Cards;
class ListTable;
class SshConnection;

class RemoteModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Size, Modified, Kind, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, IsDirRole };
    using QAbstractTableModel::QAbstractTableModel;
    void setEntries(const QList<core::RemoteEntry>& e);
    const core::RemoteEntry* at(int row) const { return row >= 0 && row < m_entries.size() ? &m_entries.at(row) : nullptr; }
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

private:
    QList<core::RemoteEntry> m_entries;
};

class RemoteSort : public QSortFilterProxyModel {   // folders first, like File Explorer
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override;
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
    void openFolder(const QString& path);
    QString folder() const { return m_path; }
    bool isConnected() const;

signals:
    void serversChanged();                                    // added, changed or removed (Transfer and Console list them)
    void openConsole(const core::SshProfile& p, const QString& folder);
    void listed();                                            // a folder's listing arrived (tests)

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
    void renameSelected();
    void newFolder();
    void deleteSelected();
    void downloadSelected();
    void uploadFiles();
    void rowMenu(const QPoint& pos);
    void serverMenu(const QPoint& pos);                       // the servers list's right-click menu
    QString whyNoMediaFolder() const;                         // empty when Media Folder can open it
    QList<core::RemoteEntry> selectedEntries() const;
    void updateButtons();
    void saveSettingsSoon();

    Settings& m_s;
    Cards* m_cards = nullptr;
    SshConnection* m_conn = nullptr;
    QMenu* m_menu = nullptr;
    QString m_path;
    bool m_connecting = false;
    bool m_transferring = false;

    QScrollArea* m_leftScroll = nullptr;
    QListWidget* m_servers = nullptr;
    QPushButton* m_connectBtn = nullptr;
    QPushButton* m_editBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QLabel* m_status = nullptr;
    QLineEdit* m_pathEdit = nullptr;
    ListTable* m_table = nullptr;
    RemoteModel* m_model = nullptr;
    RemoteSort* m_sort = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_emptyText = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_upBtn = nullptr;
    QPushButton* m_homeBtn = nullptr;                         // Media Folder
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_newFolderBtn = nullptr;
    QPushButton* m_uploadBtn = nullptr;
    QPushButton* m_downloadBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QProgressBar* m_progress = nullptr;
    QTimer m_saveTimer;
};
