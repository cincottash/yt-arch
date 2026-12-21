// The Transfer page (Library > Transfer): send a folder (the Ready folder, by default) to the server's media folder,
// with rsync through WSL (as when it's run by hand) or with the app's own SFTP, with Preview (a dry run), progress,
// and Stop. Sent files can be taken out of the Ready folder (they're hard links: the downloads stay).
#pragma once

#include "Page.h"
#include "Settings.h"

#include <QProcess>
#include <QTimer>
#include <atomic>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QScrollArea;
class QSortFilterProxyModel;
class QStandardItem;
class QStandardItemModel;
class Cards;
class ListTable;
class SshConnection;

class TransferPage : public Page {
    Q_OBJECT
public:
    explicit TransferPage(Settings& s, QWidget* parent = nullptr);
    ~TransferPage() override;

    QString key() const override { return QStringLiteral("transfer"); }
    QString title() const override { return QStringLiteral("Transfer"); }
    QMenu* toolsMenu() override { return m_menu; }
    QString badge() const override;
    QString statusText() const override;
    QString statusTone() const override;
    void setCardsLocked(bool locked) override;
    void setActivityShown(bool shown) override;
    bool activityShown() const override;
    void resetView() override;
    void unitsChanged() override;
    void selectAll() override;
    bool canClose() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    QString source() const;                 // the folder sent
    void serversChanged();                  // the Server page's list changed
    void listFiles();
    void start(bool dryRun, bool ask = true);
    void stop();
    void leaveOutSelected();                // Remove from the List: the chosen files aren't sent (until Refresh)
    bool running() const { return m_running; }
    static bool wslAvailable();

signals:
    void finished(bool ok);                 // a run (or a preview) ended (tests)

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    void buildMenu();
    void updateButtons();
    void startRsync(bool dryRun);
    void startSftp();
    void onRsyncOutput();
    void markSent(const QString& relative);
    void fileMenu(const QPoint& pos);       // the file list's right-click menu
    void showSummary();                     // "3 files, 1.2 GB, in D:\…"
    void done(bool ok, const QString& message, bool dryRun);
    const core::SshProfile* server() const;
    void saveSettingsSoon();
    // The files' rows, by their place in the model (the folder's order), whatever order the list shows
    static QStandardItem* statusItem(const QString& text);
    void setStatus(int row, const QString& text);
    QString statusOf(int row) const;
    QString pathOf(int row) const;
    void updateEmptyText();

    Settings& m_s;
    Cards* m_cards = nullptr;
    QMenu* m_menu = nullptr;
    QProcess* m_proc = nullptr;
    SshConnection* m_conn = nullptr;
    std::shared_ptr<std::atomic_bool> m_stop;
    bool m_running = false;
    bool m_dryRun = false;
    QByteArray m_buf;
    QString m_lastError;
    QStringList m_wouldSend;
    QStringList m_leftOut;                  // taken out of the list: rsync leaves them out too
    qint64 m_total = 0;

    QScrollArea* m_leftScroll = nullptr;
    QLineEdit* m_from = nullptr;
    QRadioButton* m_toServer = nullptr;
    QRadioButton* m_toFolder = nullptr;
    QComboBox* m_serverCombo = nullptr;
    QLineEdit* m_to = nullptr;
    QPushButton* m_toBrowse = nullptr;
    QComboBox* m_method = nullptr;
    QCheckBox* m_remove = nullptr;
    QLabel* m_methodNote = nullptr;
    ListTable* m_files = nullptr;
    QStandardItemModel* m_fileModel = nullptr;
    QSortFilterProxyModel* m_fileSort = nullptr;
    QLabel* m_emptyText = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_current = nullptr;
    QProgressBar* m_bar = nullptr;
    QLabel* m_stats = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QPushButton* m_refreshBtn = nullptr;
    QPushButton* m_previewBtn = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QLabel* m_note = nullptr;
    QTimer m_saveTimer;
};
