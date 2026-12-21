#include "RemoteProperties.h"

#include "core/Format.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
QString sizeText(qint64 bytes)
{
    return QStringLiteral("%1 (%2 bytes)").arg(core::fmt::size(bytes), QLocale::system().toString(bytes));
}

QString dateText(const QDateTime& d) { return d.isValid() ? QLocale::system().toString(d, QLocale::LongFormat) : QString(); }

QString kindOf(const core::RemoteEntry& e)
{
    if (e.isDir) return e.isLink ? QStringLiteral("Folder (Link)") : QStringLiteral("Folder");
    const QString ext = QFileInfo(e.name).suffix().toUpper();
    return ext.isEmpty() ? QStringLiteral("File") : QStringLiteral("%1 File").arg(ext);
}
}  // namespace

RemoteProperties::RemoteProperties(const QList<core::RemoteEntry>& items, const QString& folder, QWidget* parent)
    : QDialog(parent), m_items(items), m_folder(folder)
{
    const bool one = items.size() == 1;
    setWindowTitle(one ? QStringLiteral("%1 Properties").arg(items.first().name) : QStringLiteral("Properties of %1 Items").arg(items.size()));
    auto* v = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    v->addWidget(m_tabs, 1);

    // General
    auto* general = new QWidget;
    m_form = new QFormLayout(general);
    m_form->setLabelAlignment(Qt::AlignLeft);
    int folders = 0;
    for (const core::RemoteEntry& e : items) folders += e.isDir;
    setRow(QStringLiteral("Name"), one ? items.first().name : QStringLiteral("%1 items").arg(items.size()));
    setRow(QStringLiteral("Kind"), one ? kindOf(items.first())
                                       : folders == items.size() ? QStringLiteral("Folders")
                                                                 : folders == 0 ? QStringLiteral("Files") : QStringLiteral("Files and Folders"));
    setRow(QStringLiteral("Location"), folder);
    setRow(QStringLiteral("Size"), QStringLiteral("Counting…"));
    setRow(QStringLiteral("Size on Disk"), QStringLiteral("Counting…"));
    if (folders > 0 || !one) setRow(QStringLiteral("Contains"), QStringLiteral("Counting…"));
    if (one) {
        setRow(QStringLiteral("Modified"), dateText(items.first().modified));
        setRow(QStringLiteral("Accessed"), QString());
    }
    setRow(QStringLiteral("Drive"), QString());
    m_tabs->addTab(general, QStringLiteral("General"));

    // Permissions
    auto* perm = new QWidget;
    auto* pv = new QVBoxLayout(perm);
    auto* who = new QFormLayout;
    m_owner = new QLineEdit;
    m_group = new QLineEdit;
    m_owner->setToolTip(QStringLiteral("The user the item belongs to. Changing it usually needs root (sudo) on the server."));
    m_group->setToolTip(QStringLiteral("The group the item belongs to: its members get the Group rights below."));
    who->addRow(QStringLiteral("Owner"), m_owner);
    who->addRow(QStringLiteral("Group"), m_group);
    pv->addLayout(who);
    auto* grid = new QGridLayout;
    grid->addWidget(new QLabel(QStringLiteral("Read")), 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("Write")), 0, 2);
    grid->addWidget(new QLabel(folders > 0 && folders == items.size() ? QStringLiteral("Open") : QStringLiteral("Run")), 0, 3);
    const QStringList rows = {QStringLiteral("Owner"), QStringLiteral("Group"), QStringLiteral("Others")};
    for (int r = 0; r < 3; ++r) {
        grid->addWidget(new QLabel(rows.at(r)), r + 1, 0);
        for (int c = 0; c < 3; ++c) {
            auto* b = new QCheckBox;
            m_bits[r * 3 + c] = b;
            grid->addWidget(b, r + 1, c + 1, Qt::AlignCenter);
            connect(b, &QCheckBox::toggled, this, &RemoteProperties::updateModeText);
        }
    }
    pv->addLayout(grid);
    m_modeText = new QLabel;
    m_modeText->setObjectName(QStringLiteral("muted"));
    pv->addWidget(m_modeText);
    m_recursive = new QCheckBox(QStringLiteral("Apply to Everything Inside"));
    m_recursive->setToolTip(QStringLiteral("The owner, group and rights go to every file and folder inside too (chmod -R, chown -R)."));
    m_recursive->setVisible(folders > 0);
    pv->addWidget(m_recursive);
    if (!one) {
        auto* note = new QLabel(QStringLiteral("Changes go to all %1 items.").arg(items.size()));
        note->setObjectName(QStringLiteral("muted"));
        pv->addWidget(note);
    }
    pv->addStretch();
    m_tabs->addTab(perm, QStringLiteral("Permissions"));
    perm->setEnabled(false);   // until the server has said what they are

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(460, 420);
}

void RemoteProperties::setRow(const QString& field, const QString& value)
{
    if (QLabel* l = m_values.value(field)) {
        l->setText(value);
        return;
    }
    auto* l = new QLabel(value);
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_form->addRow(field, l);
    m_values.insert(field, l);
}

QString RemoteProperties::shownValue(const QString& field) const
{
    const QLabel* l = m_values.value(field);
    return l ? l->text() : QString();
}

void RemoteProperties::setFailed(const QString& why)
{
    for (const QString& f : {QStringLiteral("Size"), QStringLiteral("Size on Disk"), QStringLiteral("Contains")})
        if (m_values.contains(f)) setRow(f, QStringLiteral("Unknown"));
    setRow(QStringLiteral("Problem"), why);
}

void RemoteProperties::setProps(const QList<core::remote::Props>& props)
{
    qint64 bytes = 0, disk = 0, files = 0, folders = 0;
    int ok = 0;
    for (const core::remote::Props& p : props) {
        if (!p.ok) continue;
        ++ok;
        bytes += p.bytes;
        disk += p.diskBytes;
        // A folder counts what's inside it; several items count themselves too.
        files += p.files + (props.size() > 1 && p.type != QLatin1String("directory") ? 1 : 0);
        folders += p.folders + (props.size() > 1 && p.type == QLatin1String("directory") ? 1 : 0);
    }
    if (ok == 0) {
        setFailed(QStringLiteral("The server didn't say (the item may be gone)."));
        return;
    }
    setRow(QStringLiteral("Size"), sizeText(bytes));
    setRow(QStringLiteral("Size on Disk"), sizeText(disk));
    if (m_values.contains(QStringLiteral("Contains")))
        setRow(QStringLiteral("Contains"), QStringLiteral("%1, %2").arg(core::fmt::countOf(files, QStringLiteral("file"), QStringLiteral("files")),
                                                                       core::fmt::countOf(folders, QStringLiteral("folder"), QStringLiteral("folders"))));
    const core::remote::Props& first = props.first();
    if (props.size() == 1) {
        setRow(QStringLiteral("Modified"), dateText(first.modified));
        setRow(QStringLiteral("Accessed"), dateText(first.accessed));
        if (!first.linkTarget.isEmpty()) setRow(QStringLiteral("Link To"), first.linkTarget);
    }
    if (first.freeBytes >= 0)
        setRow(QStringLiteral("Drive"), QStringLiteral("%1 free of %2 (%3)").arg(core::fmt::size(first.freeBytes), core::fmt::size(first.diskTotal), first.mountPoint));
    // Permissions: the first item's, as the starting point.
    m_startMode = first.mode & 0777;
    m_startOwner = first.owner;
    m_startGroup = first.group;
    m_owner->setText(first.owner);
    m_group->setText(first.group);
    for (int i = 0; i < 9; ++i) {
        const QSignalBlocker b(m_bits[i]);
        m_bits[i]->setChecked(m_startMode & (0400 >> i));
    }
    updateModeText();
    m_tabs->widget(1)->setEnabled(true);
    m_loaded = true;
}

int RemoteProperties::mode() const
{
    int m = 0;
    for (int i = 0; i < 9; ++i)
        if (m_bits[i]->isChecked()) m |= 0400 >> i;
    return m;
}

void RemoteProperties::updateModeText()
{
    const bool dir = !m_items.isEmpty() && m_items.first().isDir;
    m_modeText->setText(QStringLiteral("%1 (%2)").arg(core::remote::modeText(mode(), dir), QString::number(mode(), 8).rightJustified(3, QLatin1Char('0'))));
}

bool RemoteProperties::modeChanged() const { return m_loaded && mode() != m_startMode; }
bool RemoteProperties::ownerChanged() const
{
    return m_loaded && !m_owner->text().trimmed().isEmpty() && (m_owner->text().trimmed() != m_startOwner || m_group->text().trimmed() != m_startGroup);
}
QString RemoteProperties::owner() const { return m_owner->text().trimmed(); }
QString RemoteProperties::group() const { return m_group->text().trimmed(); }
bool RemoteProperties::recursive() const { return m_recursive->isChecked(); }
