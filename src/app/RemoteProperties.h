// Properties of files and folders on the server (right-click > Properties, Alt+Enter), as File Explorer's and
// Dolphin's: size (a folder's whole contents, worked out on the server), how many files and folders it holds, size on
// disk, dates, where it is, the drive's free space; and a Permissions tab (owner, group, read / write / run) that can
// change them. It opens at once and fills in when the server has answered.
#pragma once

#include "core/RemoteOps.h"
#include "core/Ssh.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QTabWidget;

class RemoteProperties : public QDialog {
    Q_OBJECT
public:
    RemoteProperties(const QList<core::RemoteEntry>& items, const QString& folder, QWidget* parent = nullptr);
    void setProps(const QList<core::remote::Props>& props);
    void setFailed(const QString& why);

    // After OK: what to change (nothing when the Permissions tab wasn't touched).
    bool modeChanged() const;
    int mode() const;
    bool ownerChanged() const;
    QString owner() const;
    QString group() const;
    bool recursive() const;                    // also to everything inside the folders
    QString shownValue(const QString& field) const;   // tests: the General tab's value of "Size", "Contains", ...

private:
    void setRow(const QString& field, const QString& value);
    void updateModeText();
    QList<core::RemoteEntry> m_items;
    QString m_folder;
    QTabWidget* m_tabs;
    QFormLayout* m_form;
    QHash<QString, QLabel*> m_values;
    QCheckBox* m_bits[9] = {};
    QLabel* m_modeText = nullptr;
    QLineEdit* m_owner = nullptr;
    QLineEdit* m_group = nullptr;
    QCheckBox* m_recursive = nullptr;
    int m_startMode = -1;
    QString m_startOwner, m_startGroup;
    bool m_loaded = false;
};
