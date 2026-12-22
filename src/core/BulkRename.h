// Bulk rename (as Thunar's): many names changed by one rule, shown before anything changes. No GUI here.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace core::bulkrename {

enum class Mode { Replace, Insert, Number, Case, RemoveChars };
enum class CaseKind { Lower, Upper, Title, Sentence };
enum class Where { Start, End };   // Insert and Number: before or after the name

struct Rule {
    Mode mode = Mode::Replace;
    // Replace
    QString find, replaceWith;
    bool regex = false;
    bool matchCase = false;
    // Insert (also Number's text around the number: "<text>###" or "###<text>")
    QString text;
    Where where = Where::End;
    // Number: "Name 001", "Name 002", ... in the list's order
    int start = 1, step = 1, digits = 2;
    // Case
    CaseKind caseKind = CaseKind::Title;
    // Remove characters: from position (0 = first) count characters
    int from = 0, count = 1;
    // The extension ("Movie.mkv": ".mkv") is left as it is unless this is on.
    bool includeExtension = false;
};

struct Result {
    QString oldName, newName;
    QString problem;              // empty: fine. "Empty name", "Contains /", "Same as another new name", ...
    bool changes() const { return problem.isEmpty() && newName != oldName; }
};

// The new names, in the order given. others: the names in the folder that aren't being renamed (a new name equal to
// one of them is a problem: nothing is ever replaced).
QList<Result> preview(const QStringList& names, const Rule& rule, const QStringList& others);
QString splitExtension(const QString& name, QString* ext);   // "Show.S01E01.mkv" -> "Show.S01E01", ".mkv"

}  // namespace core::bulkrename
