#include "BulkRenameDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

using namespace core::bulkrename;

BulkRenameDialog::BulkRenameDialog(const QStringList& names, const QStringList& others, QWidget* parent)
    : QDialog(parent), m_names(names), m_others(others)
{
    setWindowTitle(QStringLiteral("Rename %1 Items").arg(names.size()));
    auto* v = new QVBoxLayout(this);
    auto* top = new QFormLayout;
    m_mode = new QComboBox;
    m_mode->addItem(QStringLiteral("Find and Replace"), int(Mode::Replace));
    m_mode->addItem(QStringLiteral("Insert Text"), int(Mode::Insert));
    m_mode->addItem(QStringLiteral("Number"), int(Mode::Number));
    m_mode->addItem(QStringLiteral("Change Case"), int(Mode::Case));
    m_mode->addItem(QStringLiteral("Remove Characters"), int(Mode::RemoveChars));
    top->addRow(QStringLiteral("Rename By"), m_mode);
    v->addLayout(top);

    m_pages = new QStackedWidget;
    auto page = [this]() {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->setContentsMargins(0, 0, 0, 0);
        m_pages->addWidget(w);
        return f;
    };
    {   // Find and Replace
        QFormLayout* f = page();
        m_find = new QLineEdit;
        m_replace = new QLineEdit;
        m_regex = new QCheckBox(QStringLiteral("Regular Expression"));
        m_regex->setToolTip(QStringLiteral("Find is a pattern (\\d+ for digits, . for any character); Replace can use \\1 for the first ( ) group."));
        m_matchCase = new QCheckBox(QStringLiteral("Match Case"));
        f->addRow(QStringLiteral("Find"), m_find);
        f->addRow(QStringLiteral("Replace With"), m_replace);
        f->addRow(QString(), m_regex);
        f->addRow(QString(), m_matchCase);
    }
    {   // Insert
        QFormLayout* f = page();
        m_insert = new QLineEdit;
        m_insertWhere = new QComboBox;
        m_insertWhere->addItem(QStringLiteral("At the End"), int(Where::End));
        m_insertWhere->addItem(QStringLiteral("At the Start"), int(Where::Start));
        f->addRow(QStringLiteral("Text"), m_insert);
        f->addRow(QStringLiteral("Where"), m_insertWhere);
    }
    {   // Number
        QFormLayout* f = page();
        m_numberText = new QLineEdit;
        m_numberText->setPlaceholderText(QStringLiteral("Empty: the old name and a number"));
        m_numberText->setToolTip(QStringLiteral("The new names: this text and a number (\"Episode 01\", \"Episode 02\"...). Left empty, the number is added to the old name."));
        m_numberWhere = new QComboBox;
        m_numberWhere->addItem(QStringLiteral("Number at the End"), int(Where::End));
        m_numberWhere->addItem(QStringLiteral("Number at the Start"), int(Where::Start));
        m_start = new QSpinBox;
        m_start->setRange(0, 999999);
        m_start->setValue(1);
        m_step = new QSpinBox;
        m_step->setRange(1, 1000);
        m_digits = new QSpinBox;
        m_digits->setRange(1, 6);
        m_digits->setValue(2);
        f->addRow(QStringLiteral("Text"), m_numberText);
        f->addRow(QStringLiteral("Where"), m_numberWhere);
        f->addRow(QStringLiteral("Start At"), m_start);
        f->addRow(QStringLiteral("Step"), m_step);
        f->addRow(QStringLiteral("Digits"), m_digits);
    }
    {   // Case
        QFormLayout* f = page();
        m_case = new QComboBox;
        m_case->addItem(QStringLiteral("Title Case"), int(CaseKind::Title));
        m_case->addItem(QStringLiteral("Sentence case"), int(CaseKind::Sentence));
        m_case->addItem(QStringLiteral("lower case"), int(CaseKind::Lower));
        m_case->addItem(QStringLiteral("UPPER CASE"), int(CaseKind::Upper));
        f->addRow(QStringLiteral("Change To"), m_case);
    }
    {   // Remove characters
        QFormLayout* f = page();
        m_from = new QSpinBox;
        m_from->setRange(1, 1000);
        m_count = new QSpinBox;
        m_count->setRange(1, 1000);
        f->addRow(QStringLiteral("From Character"), m_from);
        f->addRow(QStringLiteral("How Many"), m_count);
    }
    v->addWidget(m_pages);
    m_includeExt = new QCheckBox(QStringLiteral("Include the Extension"));
    m_includeExt->setToolTip(QStringLiteral("Off: \".mkv\" and the like stay as they are."));
    v->addWidget(m_includeExt);

    m_table = new QTableWidget(0, 2);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Name Now"), QStringLiteral("New Name")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    v->addWidget(m_table, 1);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("muted"));
    v->addWidget(m_summary);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    v->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(m_mode, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_pages->setCurrentIndex(i);
        updatePreview();
    });
    for (QLineEdit* e : {m_find, m_replace, m_insert, m_numberText}) connect(e, &QLineEdit::textChanged, this, &BulkRenameDialog::updatePreview);
    for (QCheckBox* c : {m_regex, m_matchCase, m_includeExt}) connect(c, &QCheckBox::toggled, this, &BulkRenameDialog::updatePreview);
    for (QComboBox* c : {m_insertWhere, m_numberWhere, m_case}) connect(c, &QComboBox::currentIndexChanged, this, &BulkRenameDialog::updatePreview);
    for (QSpinBox* s : {m_start, m_step, m_digits, m_from, m_count}) connect(s, &QSpinBox::valueChanged, this, &BulkRenameDialog::updatePreview);
    resize(640, 520);
    updatePreview();
}

Rule BulkRenameDialog::rule() const
{
    Rule r;
    r.mode = Mode(m_mode->currentData().toInt());
    r.find = m_find->text();
    r.replaceWith = m_replace->text();
    r.regex = m_regex->isChecked();
    r.matchCase = m_matchCase->isChecked();
    if (r.mode == Mode::Number) {
        r.text = m_numberText->text();
        r.where = Where(m_numberWhere->currentData().toInt());
    } else {
        r.text = m_insert->text();
        r.where = Where(m_insertWhere->currentData().toInt());
    }
    r.start = m_start->value();
    r.step = m_step->value();
    r.digits = m_digits->value();
    r.caseKind = CaseKind(m_case->currentData().toInt());
    r.from = m_from->value() - 1;
    r.count = m_count->value();
    r.includeExtension = m_includeExt->isChecked();
    return r;
}

void BulkRenameDialog::setRule(const Rule& r)
{
    m_mode->setCurrentIndex(m_mode->findData(int(r.mode)));
    m_find->setText(r.find);
    m_replace->setText(r.replaceWith);
    m_regex->setChecked(r.regex);
    m_matchCase->setChecked(r.matchCase);
    if (r.mode == Mode::Number) {
        m_numberText->setText(r.text);
        m_numberWhere->setCurrentIndex(m_numberWhere->findData(int(r.where)));
    } else {
        m_insert->setText(r.text);
        m_insertWhere->setCurrentIndex(m_insertWhere->findData(int(r.where)));
    }
    m_start->setValue(r.start);
    m_step->setValue(r.step);
    m_digits->setValue(r.digits);
    m_case->setCurrentIndex(m_case->findData(int(r.caseKind)));
    m_from->setValue(r.from + 1);
    m_count->setValue(r.count);
    m_includeExt->setChecked(r.includeExtension);
    updatePreview();
}

void BulkRenameDialog::updatePreview()
{
    m_results = preview(m_names, rule(), m_others);
    m_table->setRowCount(int(m_results.size()));
    int changing = 0, problems = 0;
    for (int i = 0; i < m_results.size(); ++i) {
        const Result& r = m_results.at(i);
        auto* a = new QTableWidgetItem(r.oldName);
        auto* b = new QTableWidgetItem(r.problem.isEmpty() ? r.newName : QStringLiteral("%1 — %2").arg(r.newName, r.problem));
        if (!r.problem.isEmpty()) {
            b->setForeground(QColor(0xe0, 0x6c, 0x75));
            ++problems;
        } else if (r.changes()) {
            ++changing;
        }
        b->setToolTip(r.problem.isEmpty() ? r.newName : r.problem);
        m_table->setItem(i, 0, a);
        m_table->setItem(i, 1, b);
    }
    QString s = QStringLiteral("%1 of %2 change.").arg(changing).arg(m_results.size());
    if (problems > 0) s += QStringLiteral(" %1 can't (marked): they're left as they are.").arg(problems);
    m_summary->setText(s);
    m_ok->setText(changing == 1 ? QStringLiteral("Rename 1 Item") : QStringLiteral("Rename %1 Items").arg(changing));
    m_ok->setEnabled(changing > 0);
}

QList<QPair<QString, QString>> BulkRenameDialog::renames() const
{
    QList<QPair<QString, QString>> out;
    for (const Result& r : m_results)
        if (r.changes()) out << qMakePair(r.oldName, r.newName);
    return out;
}
