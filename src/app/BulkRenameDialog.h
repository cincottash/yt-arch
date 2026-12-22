// Rename Several (F2 with more than one selected), as Thunar's bulk renamer: one rule for all of them, every new name
// shown before anything changes; names that would clash are marked and left as they are.
#pragma once

#include "core/BulkRename.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;

class BulkRenameDialog : public QDialog {
    Q_OBJECT
public:
    // names: those chosen, in the list's order; others: the rest of the folder's names.
    BulkRenameDialog(const QStringList& names, const QStringList& others, QWidget* parent = nullptr);
    QList<QPair<QString, QString>> renames() const;   // (old, new), only those that change and have no problem
    core::bulkrename::Rule rule() const;
    void setRule(const core::bulkrename::Rule& r);    // tests

private:
    void updatePreview();
    QStringList m_names, m_others;
    QComboBox* m_mode;
    QStackedWidget* m_pages;
    QLineEdit *m_find, *m_replace, *m_insert, *m_numberText;
    QCheckBox *m_regex, *m_matchCase, *m_includeExt;
    QComboBox *m_insertWhere, *m_numberWhere, *m_case;
    QSpinBox *m_start, *m_step, *m_digits, *m_from, *m_count;
    QTableWidget* m_table;
    QLabel* m_summary;
    QPushButton* m_ok;
    QList<core::bulkrename::Result> m_results;
};
