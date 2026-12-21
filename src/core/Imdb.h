// A local, searchable copy of IMDb's title list, made from IMDb's free data files (title.basics.tsv.gz and
// title.ratings.tsv.gz from https://datasets.imdbws.com, for personal and non-commercial use; "Information courtesy
// of IMDb (https://www.imdb.com). Used with permission."). Movies and series with at least a few votes; no keys, no
// limits, no network once it's made.
#pragma once

#include "ReleaseName.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <functional>

namespace core {

struct ImdbTitle {
    QString id;                 // "tt0381849"
    QString title;              // "3:10 to Yuma"
    int year = 0;
    Release::Kind kind = Release::Movie;   // Movie, or Episode for a series
    int votes = 0;
};

class ImdbIndex {
public:
    explicit ImdbIndex(const QString& dbPath);   // opens it if it exists (one per thread)
    ~ImdbIndex();
    ImdbIndex(const ImdbIndex&) = delete;
    ImdbIndex& operator=(const ImdbIndex&) = delete;

    bool isOpen() const { return m_open; }
    qint64 count() const;
    QDateTime builtAt() const;

    // The titles whose name is exactly this one (after normalizeTitle, and without a leading "the"/"a"/"an"),
    // of this kind (Movie, or Episode for series), best first: the same year, then a year off by one, then the most
    // votes.
    QList<ImdbTitle> find(const QString& title, int year, Release::Kind kind, int limit = 5) const;
    // For a search box: titles starting with the text (then containing it), most votes first. kind Unknown: both.
    QList<ImdbTitle> search(const QString& text, Release::Kind kind, int limit = 40) const;
    ImdbTitle byId(const QString& id) const;

    // Makes the database from the two downloaded .gz files (in a new file, then swapped in). progress(text) is
    // called now and then; returning false stops. Runs for a minute or two: call it on a worker thread.
    static bool build(const QString& basicsGz, const QString& ratingsGz, const QString& dbPath,
                      const std::function<bool(const QString&)>& progress, QString* error, int minVotes = 5);
    static QString key(const QString& title);   // what's compared: normalized, no leading article

    static const char* basicsUrl() { return "https://datasets.imdbws.com/title.basics.tsv.gz"; }
    static const char* ratingsUrl() { return "https://datasets.imdbws.com/title.ratings.tsv.gz"; }

private:
    QString m_connection;
    bool m_open = false;
};

}  // namespace core
