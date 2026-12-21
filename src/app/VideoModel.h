// The table behind the video list (one channel at a time) and the filter in front of it (Show, Uploaded, search).
#pragma once

#include "core/Library.h"

#include <QAbstractTableModel>
#include <QColor>
#include <QHash>
#include <QSet>
#include <QSortFilterProxyModel>

class VideoModel : public QAbstractTableModel {
    Q_OBJECT
public:
    // Type: Video, Short or Live. (Added after the first release: the list's saved layout has its own settings key,
    // "video_table_state", since the columns changed places.)
    enum Column { Title, Type, Uploaded, Length, Size, State, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, KindRole, DateRole, IdRole };

    using QAbstractTableModel::QAbstractTableModel;
    void setChannel(core::Channel* c);          // nullptr: empty
    core::Channel* channel() const { return m_ch; }
    void refresh();                             // the channel's videos changed (rows stay if only their states did)
    void refreshVideo(const QString& videoId);
    void setProgress(const QString& videoId, int percent);   // -1: no longer downloading
    void setDataUnit(const QString& unit);
    void setColors(const QColor& ok, const QColor& err, const QColor& muted);
    const core::Video* videoAt(int row) const;
    int rowOf(const QString& videoId) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;

signals:
    void chosenChanged();                       // a check box was ticked or unticked

private:
    QString statusText(const core::Video& v) const;
    static QString typeText(core::Kind k);      // the Type column: Video, Short, Live
    QStringList currentIds() const;
    core::Channel* m_ch = nullptr;
    QStringList m_ids;                          // the videos the rows show, in order (as of the last reset)
    QHash<QString, int> m_progress;
    QString m_unit = QStringLiteral("auto");
    QColor m_ok, m_err, m_muted;
};

class VideoFilter : public QSortFilterProxyModel {
    Q_OBJECT
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setKinds(const QStringList& kinds);
    void setRange(const QString& range);        // any, week, month, year
    void setText(const QString& text);

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    void startChange();
    void finishChange();
    QSet<QString> m_kinds;
    QDate m_since;
    QString m_text;
};
