// The choices shared by the Channel Settings card and the Settings window: (saved value, label) pairs. Saved values
// never change when a label's wording does.
#pragma once

#include <QList>
#include <QPair>
#include <QString>

const QList<QPair<QString, QString>>& qualityChoices();
const QList<QPair<QString, QString>>& formatChoices();
const QList<QPair<QString, QString>>& subtitleChoices();
const QList<QPair<QString, QString>>& sponsorChoices();
