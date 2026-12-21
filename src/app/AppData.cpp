#include "AppData.h"
#include "FileDialogs.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVBoxLayout>

namespace appdata {

namespace {

const QString kNone = QStringLiteral("<none>");
QString g_folder;
QTemporaryDir* g_temp = nullptr;   // deleted (with its contents) when the app exits

#ifndef Q_OS_WIN
QString choiceFile()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).filePath(QStringLiteral(APP_NAME "/data_folder"));
}
#endif

#ifdef APP_OLD_NAME   // optional, for a renamed app: see AppData.h
// The folder choice remembered under the app's old name (empty if none)
QString oldNameChoice()
{
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\" APP_ORG "\\" APP_OLD_NAME), QSettings::NativeFormat);
    return reg.value(QStringLiteral("DataFolder")).toString();
#else
    QFile f(QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
                .filePath(QStringLiteral(APP_OLD_NAME "/data_folder")));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
#endif
}

// Copies the folder `from` and everything in it to `to` (which must not exist yet). False if anything failed.
bool copyTree(const QString& from, const QString& to)
{
    if (!QDir().mkpath(to)) return false;
    const QDir src(from);
    for (const QFileInfo& fi : src.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        const QString target = QDir(to).filePath(fi.fileName());
        if (fi.isDir() && !fi.isSymLink()) {
            if (!copyTree(fi.filePath(), target)) return false;
        } else if (!QFile::copy(fi.filePath(), target)) {
            return false;
        }
    }
    return true;
}
#endif   // APP_OLD_NAME

// Ask where to keep app data. Returns the folder, kNone, or empty if cancelled.
QString ask(QWidget* parent, const QString& current, bool firstRun)
{
    QDialog d(parent);
    d.setWindowTitle(firstRun ? QStringLiteral("Welcome to " APP_NAME) : QStringLiteral("App Data Folder"));
    auto* lay = new QVBoxLayout(&d);
    auto* intro = new QLabel(QStringLiteral(
        "Where should " APP_NAME " keep its own small files (settings, the channel list, the record of downloaded videos "
        "and the download tools)?\nYour videos are saved in the library folder you choose for each channel, not here."));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    auto* row = new QHBoxLayout;
    auto* path = new QLineEdit(current.isEmpty() || current == kNone ? suggestedFolder() : current);
    auto* browse = new QPushButton(QStringLiteral("Browse…"));
    row->addWidget(path, 1);
    row->addWidget(browse);
    lay->addLayout(row);
    auto* none = new QCheckBox(QStringLiteral("Don't Keep App Data"));
    none->setToolTip(QStringLiteral("Start fresh every time; nothing is left behind."));
    none->setChecked(current == kNone);
    lay->addWidget(none);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(firstRun ? QStringLiteral("Continue") : QStringLiteral("Use This Folder"));
    lay->addWidget(buttons);
    QObject::connect(browse, &QPushButton::clicked, &d, [&] {
        const QString f = QFileDialog::getExistingDirectory(&d, QStringLiteral("Choose App Data Folder"), path->text(),
                                                            filedialogs::options(QFileDialog::ShowDirsOnly));
        if (!f.isEmpty()) path->setText(QDir::toNativeSeparators(f));
    });
    QObject::connect(none, &QCheckBox::toggled, &d, [&](bool on) { path->setEnabled(!on); browse->setEnabled(!on); });
    path->setEnabled(!none->isChecked());
    browse->setEnabled(!none->isChecked());
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, [&] {
        if (none->isChecked()) { d.accept(); return; }
        const QString p = path->text().trimmed();
        if (p.isEmpty()) return;
        if (!QDir(p).exists()) {
            if (QMessageBox::question(&d, QStringLiteral("Create Folder?"),
                                      QStringLiteral("This folder doesn't exist. Create it?\n\n%1").arg(p)) != QMessageBox::Yes)
                return;
            if (!QDir().mkpath(p)) {
                QMessageBox::warning(&d, QStringLiteral("Couldn't Create Folder"), QStringLiteral("Couldn't create %1.").arg(p));
                return;
            }
        }
        d.accept();
    });
    d.resize(560, d.sizeHint().height());
    if (d.exec() != QDialog::Accepted) return {};
    return none->isChecked() ? kNone : QDir::cleanPath(path->text().trimmed());
}

bool useFolder(const QString& choice)
{
    if (choice == kNone) {
        delete g_temp;
        g_temp = new QTemporaryDir(QDir::temp().filePath(QStringLiteral(APP_NAME "-XXXXXX")));
        if (!g_temp->isValid()) return false;
        g_folder = g_temp->path();
        return true;
    }
    if (!QDir().mkpath(choice)) return false;
    delete g_temp;
    g_temp = nullptr;
    g_folder = choice;
    return true;
}

}  // namespace

QString suggestedFolder()
{
    // The system's folder for app data, then the app's name: %LOCALAPPDATA%\<App> on Windows, ~/.local/share/<App>
    // on Linux. (Qt's own app folder, AppLocalDataLocation, would add the publisher's name in between.)
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir::toNativeSeparators(QDir(base).filePath(QStringLiteral(APP_NAME)));
}

QString rememberedChoice()
{
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\" APP_ORG "\\" APP_NAME), QSettings::NativeFormat);
    return reg.value(QStringLiteral("DataFolder")).toString();
#else
    QFile f(choiceFile());
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
#endif
}

void rememberChoice(const QString& folder)
{
#ifdef Q_OS_WIN
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\" APP_ORG "\\" APP_NAME), QSettings::NativeFormat);
    reg.setValue(QStringLiteral("DataFolder"), folder);
#else
    QDir().mkpath(QFileInfo(choiceFile()).path());
    QFile f(choiceFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(folder.toUtf8());
#endif
}

QString resolve(const QString& override, QWidget* parent)
{
    if (!override.isEmpty()) return useFolder(override) ? g_folder : QString();
    QString choice = rememberedChoice();
    if (choice.isEmpty() || (choice != kNone && !QDir(choice).exists() && !QDir().mkpath(choice))) {
        choice = ask(parent, choice, true);
        if (choice.isEmpty()) return {};
        rememberChoice(choice);
    }
    return useFolder(choice) ? g_folder : QString();
}

bool isTemporary() { return g_temp != nullptr; }
QString folder() { return g_folder; }
QString settingsFile() { return QDir(g_folder).filePath(QStringLiteral("settings.json")); }

#ifdef APP_OLD_NAME   // optional, for a renamed app: see AppData.h
QString adoptOldFolder(const QString& oldFolder)
{
    const QFileInfo old(QDir::cleanPath(oldFolder));
    if (old.fileName().compare(QStringLiteral(APP_OLD_NAME), Qt::CaseInsensitive) != 0) return oldFolder;   // the user's own name
    const QString renamed = QDir(old.path()).filePath(QStringLiteral(APP_NAME));
    if (QFileInfo::exists(renamed)) return QDir::toNativeSeparators(renamed);   // taken over before (or made by hand)
    if (!old.isDir()) return QDir::toNativeSeparators(renamed);                 // nothing to copy: start there
    if (copyTree(old.filePath(), renamed)) return QDir::toNativeSeparators(renamed);
    QDir(renamed).removeRecursively();   // only the half-made copy; the old folder stays in use
    return oldFolder;
}

TakenOver takeOverOldName()
{
    TakenOver t;
    if (!rememberedChoice().isEmpty()) return t;   // taken over before, or chosen under the new name
    const QString old = oldNameChoice();
    if (old.isEmpty()) return t;
    t.any = true;
    if (old == kNone) {
        rememberChoice(kNone);
        return t;
    }
    t.from = QDir::toNativeSeparators(old);
    t.to = adoptOldFolder(old);
    rememberChoice(t.to);
    return t;
}

QString describe(const TakenOver& t)
{
    if (!t.any) return {};
    if (t.to.isEmpty())
        return QStringLiteral("Settings of %1 (the app's old name) taken over: app data isn't kept.").arg(QStringLiteral(APP_OLD_NAME));
    if (QDir::cleanPath(t.to) == QDir::cleanPath(t.from))
        return QStringLiteral("Settings of %1 (the app's old name) taken over: they stay in %2.").arg(QStringLiteral(APP_OLD_NAME), t.from);
    return QStringLiteral("Settings of %1 (the app's old name) copied to %2. The old folder %3 is no longer used.")
        .arg(QStringLiteral(APP_OLD_NAME), QDir::toNativeSeparators(t.to), t.from);
}
#endif   // APP_OLD_NAME

bool change(QWidget* parent, QString* message)
{
    const QString old = g_folder;
    const QString oldSettings = settingsFile();
    const QString choice = ask(parent, isTemporary() ? kNone : old, false);
    if (choice.isEmpty()) return false;
    if (!useFolder(choice)) {
        if (message) *message = QStringLiteral("Couldn't use %1.").arg(choice);
        return false;
    }
    rememberChoice(choice);
    if (QFile::exists(oldSettings) && !QFile::exists(settingsFile())) QFile::copy(oldSettings, settingsFile());
    if (message)
        *message = choice == kNone ? QStringLiteral("App data will no longer be kept after you close the app.")
                                   : QStringLiteral("App data folder is now %1.").arg(QDir::toNativeSeparators(g_folder));
    return true;
}

}  // namespace appdata
