#include "Imdb.h"

#include <QAtomicInt>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <zlib.h>

namespace core {

namespace {

QAtomicInt g_connections;

// Reads a .gz file line by line (zlib, gzip header), without unpacking it to disk.
class GzLines {
public:
    explicit GzLines(const QString& path) : m_file(path)
    {
        m_ok = m_file.open(QIODevice::ReadOnly) && inflateInit2(&m_z, 16 + MAX_WBITS) == Z_OK;
        m_inited = m_ok;
    }
    ~GzLines()
    {
        if (m_inited) inflateEnd(&m_z);
    }
    bool ok() const { return m_ok; }
    qint64 position() const { return m_file.pos(); }
    qint64 size() const { return m_file.size(); }

    bool next(QByteArray* line)
    {
        for (;;) {
            const qsizetype nl = m_buf.indexOf('\n', m_from);
            if (nl >= 0) {
                *line = m_buf.mid(m_from, nl - m_from);
                if (line->endsWith('\r')) line->chop(1);
                m_from = nl + 1;
                return true;
            }
            if (m_from > 0) {
                m_buf.remove(0, m_from);
                m_from = 0;
            }
            if (m_eof) {
                if (m_buf.isEmpty()) return false;
                *line = m_buf;
                m_buf.clear();
                return true;
            }
            if (!fill()) {
                m_eof = true;
            }
        }
    }

private:
    bool fill()
    {
        if (m_streamEnd) return false;
        if (m_z.avail_in == 0) {
            m_in = m_file.read(1 << 18);
            if (m_in.isEmpty()) return false;
            m_z.next_in = reinterpret_cast<Bytef*>(m_in.data());
            m_z.avail_in = uInt(m_in.size());
        }
        char out[1 << 17];
        m_z.next_out = reinterpret_cast<Bytef*>(out);
        m_z.avail_out = sizeof(out);
        const int rc = inflate(&m_z, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) {
            m_ok = false;
            return false;
        }
        m_buf.append(out, qsizetype(sizeof(out) - m_z.avail_out));
        if (rc == Z_STREAM_END) m_streamEnd = true;
        return true;
    }

    QFile m_file;
    z_stream m_z{};
    QByteArray m_in, m_buf;
    qsizetype m_from = 0;
    bool m_ok = false, m_inited = false, m_eof = false, m_streamEnd = false;
};

int idNumber(const QByteArray& tconst) { return tconst.startsWith("tt") ? tconst.mid(2).toInt() : 0; }

QList<ImdbTitle> rows(QSqlQuery& q)
{
    QList<ImdbTitle> out;
    while (q.next()) {
        ImdbTitle t;
        t.id = QStringLiteral("tt%1").arg(q.value(0).toInt(), 7, 10, QLatin1Char('0'));
        t.title = q.value(1).toString();
        t.year = q.value(2).toInt();
        t.kind = q.value(3).toInt() == 1 ? Release::Episode : Release::Movie;
        t.votes = q.value(4).toInt();
        out << t;
    }
    return out;
}

}  // namespace

QString ImdbIndex::key(const QString& title)
{
    QString k = normalizeTitle(title);
    for (const char* article : {"the ", "a ", "an "}) {
        const QLatin1String a(article);
        if (k.startsWith(a) && k.size() > a.size()) {
            k = k.mid(a.size());
            break;
        }
    }
    return k;
}

ImdbIndex::ImdbIndex(const QString& dbPath)
{
    m_connection = QStringLiteral("imdb-%1").arg(g_connections.fetchAndAddRelaxed(1));
    if (!QFileInfo::exists(dbPath)) return;
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.setDatabaseName(dbPath);
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    m_open = db.open();
}

ImdbIndex::~ImdbIndex()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isValid()) db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

qint64 ImdbIndex::count() const
{
    if (!m_open) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // Recorded when the list was made: COUNT(*) would read the whole table (lessons-freereader 12.10), and the row
    // numbers are IMDb's own ids, so MAX(rowid) isn't a count.
    return q.exec(QStringLiteral("SELECT value FROM meta WHERE name = 'count'")) && q.next() ? q.value(0).toLongLong() : 0;
}

QDateTime ImdbIndex::builtAt() const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT value FROM meta WHERE name = 'built'")) && q.next())
        return QDateTime::fromString(q.value(0).toString(), Qt::ISODate);
    return {};
}

QList<ImdbTitle> ImdbIndex::find(const QString& title, int year, Release::Kind kind, int limit) const
{
    if (!m_open || title.trimmed().isEmpty()) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT id, title, year, kind, votes FROM titles WHERE (k = :k OR ok = :k) AND kind = :kind "
                             "ORDER BY CASE WHEN :y = 0 THEN 1 WHEN year = :y THEN 0 WHEN abs(year - :y) = 1 THEN 1 ELSE 2 END, "
                             "votes DESC LIMIT :n"));
    q.bindValue(QStringLiteral(":k"), key(title));
    q.bindValue(QStringLiteral(":kind"), kind == Release::Episode ? 1 : 0);
    q.bindValue(QStringLiteral(":y"), year);
    q.bindValue(QStringLiteral(":n"), limit);
    if (!q.exec()) return {};
    return rows(q);
}

QList<ImdbTitle> ImdbIndex::search(const QString& text, Release::Kind kind, int limit) const
{
    if (!m_open) return {};
    const QString k = key(text);
    if (k.isEmpty()) return {};
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const QString kindClause = kind == Release::Unknown ? QString() : QStringLiteral(" AND kind = %1").arg(kind == Release::Episode ? 1 : 0);
    QList<ImdbTitle> out;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT id, title, year, kind, votes FROM titles WHERE k >= :a AND k < :b%1 ORDER BY votes DESC LIMIT :n").arg(kindClause));
    q.bindValue(QStringLiteral(":a"), k);
    q.bindValue(QStringLiteral(":b"), k + QChar(0xFFFF));
    q.bindValue(QStringLiteral(":n"), limit);
    if (q.exec()) out = rows(q);
    if (out.size() < limit && k.size() >= 3) {   // then titles that contain the text
        QSqlQuery c(db);
        c.prepare(QStringLiteral("SELECT id, title, year, kind, votes FROM titles WHERE k LIKE :p%1 ORDER BY votes DESC LIMIT :n").arg(kindClause));
        c.bindValue(QStringLiteral(":p"), QLatin1Char('%') + k + QLatin1Char('%'));
        c.bindValue(QStringLiteral(":n"), limit);
        if (c.exec())
            for (const ImdbTitle& t : rows(c)) {
                bool have = false;
                for (const ImdbTitle& o : std::as_const(out)) have = have || o.id == t.id;
                if (!have && out.size() < limit) out << t;
            }
    }
    return out;
}

ImdbTitle ImdbIndex::byId(const QString& id) const
{
    if (!m_open || !id.startsWith(QLatin1String("tt"))) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT id, title, year, kind, votes FROM titles WHERE id = :id"));
    q.bindValue(QStringLiteral(":id"), id.mid(2).toInt());
    if (!q.exec()) return {};
    const QList<ImdbTitle> r = rows(q);
    return r.isEmpty() ? ImdbTitle() : r.first();
}

bool ImdbIndex::build(const QString& basicsGz, const QString& ratingsGz, const QString& dbPath,
                      const std::function<bool(const QString&)>& progress, QString* error, int minVotes)
{
    auto fail = [&](const QString& e) {
        if (error) *error = e;
        return false;
    };
    // 1) Votes per title, to keep the titles people know and to rank look-alikes.
    QHash<int, int> votes;
    {
        GzLines in(ratingsGz);
        if (!in.ok()) return fail(QStringLiteral("Can't read %1.").arg(QDir::toNativeSeparators(ratingsGz)));
        QByteArray line;
        in.next(&line);   // the header
        while (in.next(&line)) {
            const QList<QByteArray> f = line.split('\t');
            if (f.size() < 3) continue;
            const int n = f.at(2).toInt();
            if (n >= minVotes) votes.insert(idNumber(f.at(0)), n);
        }
        if (!in.ok()) return fail(QStringLiteral("The ratings file is damaged."));
    }
    if (progress && !progress(QStringLiteral("Read %1 rated titles.").arg(votes.size()))) return fail(QStringLiteral("Stopped."));

    // 2) The titles, into a new database file.
    const QString tmp = dbPath + QStringLiteral(".new");
    QFile::remove(tmp);
    const QString conn = QStringLiteral("imdb-build-%1").arg(g_connections.fetchAndAddRelaxed(1));
    bool ok = false;
    QString err;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(tmp);
        if (!db.open()) {
            err = db.lastError().text();
        } else {
            QSqlQuery q(db);
            q.exec(QStringLiteral("PRAGMA journal_mode = OFF"));
            q.exec(QStringLiteral("PRAGMA synchronous = OFF"));
            q.exec(QStringLiteral("CREATE TABLE titles (id INTEGER PRIMARY KEY, title TEXT, year INTEGER, kind INTEGER, votes INTEGER, k TEXT, ok TEXT)"));
            q.exec(QStringLiteral("CREATE TABLE meta (name TEXT PRIMARY KEY, value TEXT)"));
            db.transaction();
            QSqlQuery ins(db);
            ins.prepare(QStringLiteral("INSERT INTO titles VALUES (?, ?, ?, ?, ?, ?, ?)"));
            GzLines in(basicsGz);
            if (!in.ok()) {
                err = QStringLiteral("Can't read %1.").arg(QDir::toNativeSeparators(basicsGz));
            } else {
                QByteArray line;
                in.next(&line);
                qint64 lines = 0, kept = 0;
                bool stopped = false;
                while (in.next(&line)) {
                    if (++lines % 250000 == 0 && progress) {
                        const int pct = in.size() > 0 ? int(in.position() * 100 / in.size()) : 0;
                        if (!progress(QStringLiteral("Making the title list: %1 % (%2 titles kept)").arg(pct).arg(kept))) {
                            stopped = true;
                            break;
                        }
                    }
                    const QList<QByteArray> f = line.split('\t');
                    if (f.size() < 6) continue;
                    const QByteArray& type = f.at(1);
                    int kind;
                    if (type == "movie" || type == "tvMovie" || type == "video") kind = 0;
                    else if (type == "tvSeries" || type == "tvMiniSeries") kind = 1;
                    else continue;
                    if (f.at(4) == "1") continue;   // adult titles are left out
                    const int id = idNumber(f.at(0));
                    const auto v = votes.constFind(id);
                    if (v == votes.cend()) continue;
                    const QString title = QString::fromUtf8(f.at(2));
                    const QString original = QString::fromUtf8(f.at(3));
                    const QString k = key(title);
                    const QString ok2 = key(original);
                    ins.addBindValue(id);
                    ins.addBindValue(title);
                    ins.addBindValue(f.at(5) == "\\N" ? 0 : f.at(5).toInt());
                    ins.addBindValue(kind);
                    ins.addBindValue(*v);
                    ins.addBindValue(k);
                    ins.addBindValue(ok2 == k ? QString() : ok2);
                    if (!ins.exec()) {
                        err = ins.lastError().text();
                        break;
                    }
                    ++kept;
                }
                if (stopped) err = QStringLiteral("Stopped.");
                else if (!in.ok()) err = QStringLiteral("The title file is damaged.");
                if (err.isEmpty()) {
                    q.exec(QStringLiteral("CREATE INDEX titles_k ON titles (k)"));
                    q.exec(QStringLiteral("CREATE INDEX titles_ok ON titles (ok)"));
                    QSqlQuery m(db);
                    m.prepare(QStringLiteral("INSERT INTO meta VALUES ('built', ?)"));
                    m.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
                    m.exec();
                    m.prepare(QStringLiteral("INSERT INTO meta VALUES ('count', ?)"));
                    m.addBindValue(QString::number(kept));
                    m.exec();
                    ok = db.commit();
                    if (!ok) err = db.lastError().text();
                } else {
                    db.rollback();
                }
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(conn);
    if (!ok) {
        QFile::remove(tmp);
        return fail(err.isEmpty() ? QStringLiteral("The title list couldn't be made.") : err);
    }
    QFile::remove(dbPath);
    if (!QFile::rename(tmp, dbPath)) return fail(QStringLiteral("Can't replace %1.").arg(QDir::toNativeSeparators(dbPath)));
    return true;
}

}  // namespace core
