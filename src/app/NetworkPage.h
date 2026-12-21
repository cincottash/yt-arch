// The Network page (System > Network): ExpressVPN (through its expressvpnctl), Tailscale (its tailscale command:
// this computer and the other devices), DuckDNS (update the address, and check where the name points) and Nginx Proxy
// Manager (its proxy hosts and their certificates).
#pragma once

#include "Page.h"
#include "Settings.h"
#include "core/Services.h"

#include <QTimer>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QNetworkAccessManager;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStandardItemModel;
class Cards;
class ListTable;

class NetworkPage : public Page {
    Q_OBJECT
public:
    explicit NetworkPage(Settings& s, QWidget* parent = nullptr);
    ~NetworkPage() override;

    QString key() const override { return QStringLiteral("network"); }
    QString title() const override { return QStringLiteral("Network"); }
    QMenu* toolsMenu() override { return m_menu; }
    QString statusText() const override;
    QString statusTone() const override;
    void setCardsLocked(bool locked) override;
    void setActivityShown(bool shown) override;
    bool activityShown() const override;
    void resetView() override;
    void saveState() override;
    void log(const QString& text, bool detailed = false) override;

    void refreshAll();
    static QString expressVpnTool();
    static QString tailscaleTool();

protected:
    void showEvent(QShowEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    QWidget* buildLeft();
    QWidget* buildRight();
    QWidget* buildBottom();
    void run(const QString& program, const QStringList& args, int timeoutMs,
             std::function<void(int code, QString out, QString err)> done);
    void vpnStatus();
    void vpnConnect(bool connect);
    void vpnLocations();
    void tailscaleStatus();
    void tailscaleUpDown(bool up);
    void duckUpdate();
    void duckCheck();
    void npmLoad();
    void saveSettingsSoon();

    Settings& m_s;
    Cards* m_cards = nullptr;
    QMenu* m_menu = nullptr;
    QNetworkAccessManager* m_net = nullptr;
    core::VpnStatus m_vpn;
    core::TailscaleStatus m_ts;
    bool m_shownOnce = false;

    QScrollArea* m_leftScroll = nullptr;
    QLabel* m_vpnState = nullptr;
    QComboBox* m_vpnLocation = nullptr;
    QPushButton* m_vpnConnect = nullptr;
    QPushButton* m_vpnDisconnect = nullptr;
    QLabel* m_tsState = nullptr;
    QPushButton* m_tsUp = nullptr;
    QPushButton* m_tsDown = nullptr;
    ListTable* m_devices = nullptr;
    QStandardItemModel* m_deviceModel = nullptr;
    QLabel* m_devicesEmpty = nullptr;
    QLineEdit* m_duckDomains = nullptr;
    QLineEdit* m_duckToken = nullptr;
    QLabel* m_duckState = nullptr;
    QLineEdit* m_npmUrl = nullptr;
    QLineEdit* m_npmEmail = nullptr;
    QLineEdit* m_npmPassword = nullptr;
    ListTable* m_hosts = nullptr;
    QStandardItemModel* m_hostModel = nullptr;
    QLabel* m_hostsEmpty = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QTimer m_saveTimer;
};
