// The Server page's file manager work: clipboard, copy and move on the server, drag and drop, transfers to and from
// this PC (folders too), the Trash, archives, Properties, bulk rename, the preview pane, Places and Undo.
#include "ServerPage.h"

#include "BulkRenameDialog.h"
#include "FileDialogs.h"
#include "PathBar.h"
#include "RemoteProperties.h"
#include "RemotePreview.h"
#include "SshConnection.h"
#include "core/Format.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QInputDialog>
#include <QLinearGradient>
#include <QPainter>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QHeaderView>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyle>
#include <QToolButton>
#include <QUrl>

using core::RemoteEntry;
namespace remote = core::remote;

QIcon serverIcon(QStyle::StandardPixmap which);   // ServerPage.cpp

namespace {
QString baseName(const QString& path) { return path.section(QLatin1Char('/'), -1); }
QString items(qsizetype n) { return core::fmt::countOf(n, QStringLiteral("item"), QStringLiteral("items")); }

// The app's own drag: one line per item, "D\t<path>" for a folder, "F\t<path>" for a file (ServerPage.cpp, makeDrag).
void decodeItems(const QByteArray& data, QStringList* paths, QSet<QString>* dirs)
{
    for (const QString& line : QString::fromUtf8(data).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString p = line.mid(2);
        if (p.isEmpty()) continue;
        *paths << p;
        if (line.startsWith(QLatin1String("D\t"))) *dirs << p;
    }
}

QStringList failedLines(const QString& out)
{
    QStringList f;
    for (const QString& l : out.split(QLatin1Char('\n')))
        if (l.startsWith(QLatin1String("FAIL\t")) || l.startsWith(QLatin1String("EXISTS\t"))) f << l.mid(l.indexOf(QLatin1Char('\t')) + 1);
    return f;
}

QString firstLine(const QString& s)
{
    for (const QString& l : s.split(QLatin1Char('\n')))
        if (!l.trimmed().isEmpty() && !l.startsWith(QLatin1String("FAIL\t"))) return l.trimmed();
    return {};
}

bool isImage(const QString& name)
{
    static const QStringList ext = {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"), QStringLiteral("gif"),
                                    QStringLiteral("bmp"), QStringLiteral("webp"), QStringLiteral("ico")};
    return ext.contains(QFileInfo(name).suffix().toLower());
}

bool isText(const QString& name)
{
    static const QStringList ext = {QStringLiteral("txt"), QStringLiteral("nfo"), QStringLiteral("srt"), QStringLiteral("ass"), QStringLiteral("vtt"),
                                    QStringLiteral("log"), QStringLiteral("md"), QStringLiteral("json"), QStringLiteral("xml"), QStringLiteral("yml"),
                                    QStringLiteral("yaml"), QStringLiteral("ini"), QStringLiteral("conf"), QStringLiteral("cfg"), QStringLiteral("sh"),
                                    QStringLiteral("py"), QStringLiteral("csv"), QStringLiteral("toml"), QStringLiteral("env"), QStringLiteral("service"),
                                    QStringLiteral("m3u"), QStringLiteral("cue"), QStringLiteral("html"), QStringLiteral("css"), QStringLiteral("js")};
    const QString n = name.toLower();
    return ext.contains(QFileInfo(n).suffix()) || n == QLatin1String("dockerfile") || n == QLatin1String("readme") ||
           n == QLatin1String(".bashrc") || n == QLatin1String(".profile");
}

bool isMedia(const QString& name)
{
    static const QStringList ext = {QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("webm"),
                                    QStringLiteral("m4v"), QStringLiteral("ts"),  QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("m4a"),
                                    QStringLiteral("opus"), QStringLiteral("wav"), QStringLiteral("ogg"), QStringLiteral("wmv")};
    return ext.contains(QFileInfo(name).suffix().toLower());
}
}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// Jobs on the server

void ServerPage::runJob(const Job& job, std::function<void(int, const QString&, const QString&)> done)
{
    if (!m_conn->isOpen()) {
        if (done) done(-1, QString(), QStringLiteral("Not connected."));
        return;
    }
    m_transferring = true;
    m_progress->setRange(0, 0);   // busy, how long unknown
    m_progress->show();
    updateButtons();
    log(job.what + QStringLiteral("…"));
    m_summary->setText(job.what + QStringLiteral("… (Stop ends it)"));
    auto stop = m_conn->stopFlag();
    m_conn->clearStop();
    struct R {
        int code = -1;
        QString out, err, error;
    };
    const QString cmd = remote::stoppable(job.command);
    QPointer<ServerPage> self(this);
    m_conn->run<R>([cmd, stop](core::SshSession& s) {
        R r;
        QByteArray o, e;
        s.exec(cmd, &o, &e, &r.code, &r.error, [stop] { return stop->load(); });
        r.out = QString::fromUtf8(o);
        r.err = QString::fromUtf8(e);
        return r;
    }, [self, job, done](const R& r) {
        if (!self) return;
        ServerPage* p = self;
        p->m_transferring = false;
        p->m_progress->hide();
        p->m_progress->setRange(0, 1000);
        if (r.code != 0) {
            QString why = r.error == QLatin1String("Stopped.") ? QStringLiteral("stopped") : firstLine(r.err);
            if (why.isEmpty()) why = firstLine(r.error);
            const QStringList failed = failedLines(r.out);
            if (!failed.isEmpty()) why = QStringLiteral("%1 didn't work: %2").arg(items(failed.size()), failed.mid(0, 5).join(QStringLiteral(", ")));
            p->log(QStringLiteral("%1: %2").arg(job.what, why.isEmpty() ? QStringLiteral("exit code %1").arg(r.code) : why));
        }
        p->updateButtons();
        p->updateStatusLine();
        if (done) done(r.code, r.out, r.err);
        emit p->jobDone(r.code == 0);
    });
}

void ServerPage::listNames(const QString& folder, std::function<void(bool, const QStringList&)> done)
{
    struct L {
        bool ok = false;
        QStringList names;
    };
    m_conn->run<L>([folder](core::SshSession& s) {
        L l;
        QList<RemoteEntry> e;
        QString err;
        l.ok = s.list(folder, &e, &err);
        for (const RemoteEntry& x : e) l.names << x.name;
        return l;
    }, [done](const L& l) { done(l.ok, l.names); });
}

ServerPage::Conflict ServerPage::askConflict(int count, const QString& folder, bool canMerge)
{
    if (m_testConflict != Conflict::Ask) return m_testConflict;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Already There"),
                    count == 1 ? QStringLiteral("An item of the same name is already in %1.").arg(folder)
                               : QStringLiteral("%1 of the same names are already in %2.").arg(items(count), folder),
                    QMessageBox::NoButton, this);
    box.setInformativeText(canMerge ? QStringLiteral("Replace: files are written over, folders are merged (what's in both is replaced). "
                                                     "Keep Both: the new ones get \"(2)\" in their names. Skip: those stay as they are.")
                                    : QStringLiteral("Keep Both: the new ones get \"(2)\" in their names. Skip: those stay as they are."));
    QPushButton* replace = canMerge ? box.addButton(QStringLiteral("Replace"), QMessageBox::DestructiveRole) : nullptr;
    QPushButton* both = box.addButton(QStringLiteral("Keep Both"), QMessageBox::AcceptRole);
    QPushButton* skip = box.addButton(QStringLiteral("Skip"), QMessageBox::ActionRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(both);
    box.exec();
    if (replace && box.clickedButton() == replace) return Conflict::Replace;
    if (box.clickedButton() == both) return Conflict::KeepBoth;
    if (box.clickedButton() == skip) return Conflict::Skip;
    return Conflict::Cancel;
}

// ---------------------------------------------------------------------------------------------------------------
// Copy, cut, paste, duplicate, drag and drop inside the server

void ServerPage::copySelection(bool cut)
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || m_view == View::Trash) return;
    m_clip = Clip();
    m_clip.cut = cut;
    m_clip.server = currentProfile() ? currentProfile()->name : QString();
    for (const RemoteEntry& e : sel) {
        m_clip.paths << pathOf(e);
        if (e.isDir) m_clipDirs << pathOf(e);
    }
    log(QStringLiteral("%1 %2: Paste (Ctrl+V) puts them in the folder you open.").arg(cut ? QStringLiteral("Cut") : QStringLiteral("Copied"), items(sel.size())));
}

void ServerPage::paste(const QString& intoFolder)
{
    if (m_clip.paths.isEmpty() || m_view == View::Trash) return;
    if (currentProfile() && m_clip.server != currentProfile()->name) {
        log(QStringLiteral("The items cut or copied are on %1: open that server to paste them.").arg(m_clip.server));
        return;
    }
    const bool cut = m_clip.cut;
    transferItems(m_clip.paths, intoFolder.isEmpty() ? m_path : intoFolder, cut);
    if (cut) m_clip = Clip();   // a cut is pasted once
}

void ServerPage::duplicateSelection()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || m_view == View::Trash) return;
    QStringList paths;
    for (const RemoteEntry& e : sel) {
        paths << pathOf(e);
        if (e.isDir) m_clipDirs << pathOf(e);
    }
    // Copies beside each one ("Movie (Copy).mkv"): a copy into its own folder.
    QHash<QString, QStringList> byFolder;
    for (const QString& p : paths) byFolder[core::parentRemote(p)] << p;
    for (auto it = byFolder.cbegin(); it != byFolder.cend(); ++it) transferItems(it.value(), it.key(), false);
}

void ServerPage::transferItems(const QStringList& sources, const QString& destFolder, bool move)
{
    if (sources.isEmpty() || destFolder.isEmpty()) return;
    for (const QString& s : sources) {
        // Never a folder into itself (or into one of its own folders).
        if (destFolder == s || destFolder.startsWith(s + QLatin1Char('/'))) {
            log(QStringLiteral("%1 can't go into itself.").arg(baseName(s)));
            return;
        }
    }
    const QSet<QString> dirs = m_clipDirs;
    QPointer<ServerPage> self(this);
    listNames(destFolder, [self, sources, destFolder, move, dirs](bool ok, const QStringList& names) {
        if (!self) return;
        ServerPage* p = self;
        if (!ok) {
            p->log(QStringLiteral("Can't open %1.").arg(destFolder));
            return;
        }
        QStringList taken = names;
        QList<QPair<QString, QString>> pairs;
        QSet<QString> replacing;   // targets that were there already (Replace): never undone, see below
        int clashes = 0;
        for (const QString& s : sources)
            if (core::parentRemote(s) != destFolder && names.contains(baseName(s))) ++clashes;
        Conflict answer = Conflict::KeepBoth;
        if (clashes > 0) answer = p->askConflict(clashes, destFolder, true);
        if (answer == Conflict::Cancel) return;
        for (const QString& s : sources) {
            const QString name = baseName(s);
            const bool sameFolder = core::parentRemote(s) == destFolder;
            if (sameFolder && move) continue;   // already there
            QString to = core::joinRemote(destFolder, name);
            if (sameFolder) {   // a copy into its own folder: "Name (Copy)"
                const QString n = remote::freeName(name, taken, dirs.contains(s), true);
                taken << n;
                to = core::joinRemote(destFolder, n);
            } else if (names.contains(name)) {
                if (answer == Conflict::Skip) continue;
                if (answer == Conflict::KeepBoth) {
                    const QString n = remote::freeName(name, taken, dirs.contains(s), false);
                    taken << n;
                    to = core::joinRemote(destFolder, n);
                } else {
                    replacing << to;
                }
            }
            pairs << qMakePair(s, to);
        }
        if (pairs.isEmpty()) {
            p->log(QStringLiteral("Nothing to %1.").arg(move ? QStringLiteral("move") : QStringLiteral("copy")));
            return;
        }
        const QString what = QStringLiteral("%1 %2 to %3").arg(move ? QStringLiteral("Moving") : QStringLiteral("Copying"), items(pairs.size()), destFolder);
        p->runJob({what, move ? remote::movePairsCommand(pairs) : remote::copyPairsCommand(pairs)},
                  [self, pairs, move, what, replacing](int code, const QString& out, const QString&) {
                      if (!self) return;
                      ServerPage* q = self;
                      const QStringList failed = failedLines(out);
                      // Undo never takes in what was there before: a target that was replaced (a folder merged
                      // into one of the same name) isn't moved back or sent to the Trash, since it holds files that
                      // were there first.
                      QList<QPair<QString, QString>> done;
                      for (const auto& pr : pairs)
                          if (!failed.contains(pr.first) && !replacing.contains(pr.second)) done << pr;
                      if (!replacing.isEmpty())
                          q->log(QStringLiteral("Undo isn't offered for the %1 that replaced others (what was there before would go with them).")
                                     .arg(items(replacing.size())));
                      if (!done.isEmpty())
                          q->m_undo << UndoStep{move ? UndoStep::Move : UndoStep::Copy, done, {},
                                                QStringLiteral("%1 of %2").arg(move ? QStringLiteral("Move") : QStringLiteral("Copy"), items(done.size()))};
                      if (code == 0) q->log(QStringLiteral("%1: done.").arg(what));
                      q->openFolder(q->m_path);
                  });
    });
}

void ServerPage::dropOnFolder(const QMimeData* data, Qt::DropAction action, const QString& folder)
{
    if (!m_conn->isOpen() || m_transferring || folder.isEmpty()) return;
    if (data->hasFormat(RemoteMime::internalFormat())) {
        QStringList paths;
        QSet<QString> dirs;
        decodeItems(data->data(RemoteMime::internalFormat()), &paths, &dirs);
        m_clipDirs.unite(dirs);
        // Dropped where they already are: nothing (a drag that didn't go anywhere).
        bool same = true;
        for (const QString& p : paths) same = same && core::parentRemote(p) == folder;
        if (same && action == Qt::MoveAction) return;
        transferItems(paths, folder, action == Qt::MoveAction);
        return;
    }
    QStringList local;
    for (const QUrl& u : data->urls())
        if (u.isLocalFile()) local << u.toLocalFile();
    if (!local.isEmpty()) uploadLocal(local, folder);
}

// ---------------------------------------------------------------------------------------------------------------
// To and from this PC

void ServerPage::uploadFiles()
{
    if (!m_conn->isOpen() || m_view != View::Folder) return;
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Upload Files to %1").arg(m_path), QDir::homePath(),
                                                            QString(), nullptr, filedialogs::options());
    if (!files.isEmpty()) uploadLocal(files, m_path);
}

void ServerPage::uploadLocal(const QStringList& localPaths, const QString& destFolder)
{
    if (localPaths.isEmpty() || !m_conn->isOpen()) return;
    QPointer<ServerPage> self(this);
    listNames(destFolder, [self, localPaths, destFolder](bool ok, const QStringList& names) {
        if (!self) return;
        ServerPage* p = self;
        if (!ok) {
            p->log(QStringLiteral("Can't open %1.").arg(destFolder));
            return;
        }
        int clashes = 0;
        for (const QString& l : localPaths) clashes += names.contains(QFileInfo(l).fileName());
        Conflict answer = Conflict::KeepBoth;
        if (clashes > 0) answer = p->askConflict(clashes, destFolder, true);
        if (answer == Conflict::Cancel) return;
        // The plan: folders to make, files to send (each to "<target>.yta-part", then moved into place at the end, so
        // a half-sent file never has the real name).
        QStringList folders, tops;
        QList<QPair<QString, QString>> files;
        qint64 total = 0;
        QStringList taken = names;
        bool replaced = false;
        for (const QString& l : localPaths) {
            const QFileInfo fi(l);
            QString name = fi.fileName();
            if (names.contains(name)) {
                if (answer == Conflict::Skip) continue;
                if (answer == Conflict::KeepBoth) name = remote::freeName(name, taken, fi.isDir(), false);
                else replaced = true;
            }
            taken << name;
            const QString target = core::joinRemote(destFolder, name);
            tops << target;
            if (fi.isDir()) {
                folders << target;
                QDirIterator it(l, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    const QFileInfo f(it.next());
                    const QString rel = QDir(l).relativeFilePath(f.absoluteFilePath());
                    const QString to = core::joinRemote(target, QDir::fromNativeSeparators(rel));
                    if (f.isDir()) folders << to;
                    else if (f.isFile()) {
                        files << qMakePair(f.absoluteFilePath(), to);
                        total += f.size();
                    }
                }
            } else if (fi.isFile()) {
                files << qMakePair(fi.absoluteFilePath(), target);
                total += fi.size();
            }
        }
        if (tops.isEmpty()) return;
        auto stop = p->m_conn->stopFlag();
        p->m_conn->clearStop();
        p->m_transferring = true;
        p->m_progress->setRange(0, 1000);
        p->m_progress->setValue(0);
        p->m_progress->show();
        p->updateButtons();
        p->log(QStringLiteral("Uploading %1 (%2) to %3…").arg(items(tops.size()), core::fmt::size(total), destFolder));
        p->m_conn->run<QStringList>([folders, files, total, stop, self](core::SshSession& s) {
            QStringList errors;
            for (const QString& f : folders) {
                QString err;
                if (!s.makeFolder(f, &err)) errors << QStringLiteral("%1: %2").arg(f, err);
            }
            qint64 before = 0;
            QList<QPair<QString, QString>> finish;
            for (const auto& [local, to] : files) {
                if (*stop) break;
                QString err;
                const qint64 size = QFileInfo(local).size();
                const QString part = to + QStringLiteral(".yta-part");
                const bool ok = s.upload(local, part, [&](qint64 d, qint64) {
                    const int v = total > 0 ? int((before + d) * 1000 / total) : 0;
                    QMetaObject::invokeMethod(qApp, [self, v] { if (self) self->m_progress->setValue(v); }, Qt::QueuedConnection);
                    return !*stop;
                }, &err);
                if (ok) finish << qMakePair(part, to);
                else errors << QStringLiteral("%1: %2").arg(QFileInfo(local).fileName(), err);
                before += size;
            }
            if (!finish.isEmpty()) {
                QByteArray out, err;
                int code = 0;
                QString e;
                s.exec(remote::movePairsCommand(finish), &out, &err, &code, &e);
                for (const QString& f : failedLines(QString::fromUtf8(out))) errors << QStringLiteral("%1: couldn't be put in place").arg(f);
            }
            if (*stop) errors << QStringLiteral("Stopped: the rest wasn't sent.");
            return errors;
        }, [self, tops, replaced](const QStringList& errors) {
            if (!self) return;
            ServerPage* q = self;
            q->m_transferring = false;
            q->m_progress->hide();
            q->log(errors.isEmpty() ? QStringLiteral("Uploaded %1.").arg(items(tops.size()))
                                    : QStringLiteral("Uploaded, with problems:"));
            for (const QString& e : errors) q->log(QStringLiteral("  ") + e);
            if (errors.isEmpty() && !replaced) q->m_undo << UndoStep{UndoStep::Created, {}, tops, QStringLiteral("Upload of %1").arg(items(tops.size()))};
            q->updateButtons();
            q->openFolder(q->m_path);
            emit q->jobDone(errors.isEmpty());
        });
    });
}

void ServerPage::downloadSelected()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen()) {
        log(QStringLiteral("Choose files or folders to download first."));
        return;
    }
    const QString to = QFileDialog::getExistingDirectory(this, QStringLiteral("Download To"), QDir::homePath(),
                                                         filedialogs::options(QFileDialog::ShowDirsOnly));
    if (to.isEmpty()) return;
    downloadTo(sel, to, [](const QStringList&, const QStringList&) {});
}

void ServerPage::downloadTo(const QList<RemoteEntry>& sel, const QString& localFolder,
                            std::function<void(const QStringList&, const QStringList&)> done, bool quiet)
{
    QStringList remotes;
    QSet<QString> dirs;
    for (const RemoteEntry& e : sel) {
        const QString p = m_view == View::Trash ? QString() : pathOf(e);
        if (p.isEmpty()) continue;
        remotes << p;
        if (e.isDir) dirs << p;
    }
    if (remotes.isEmpty()) {
        done({}, {QStringLiteral("Nothing to download.")});
        return;
    }
    auto stop = m_conn->stopFlag();
    m_conn->clearStop();
    m_transferring = true;
    m_progress->setRange(0, 1000);
    m_progress->setValue(0);
    m_progress->show();
    updateButtons();
    if (!quiet) log(QStringLiteral("Downloading %1 to %2…").arg(items(remotes.size()), QDir::toNativeSeparators(localFolder)));
    struct R {
        QStringList tops, errors;
    };
    QPointer<ServerPage> self(this);
    m_conn->run<R>([remotes, dirs, localFolder, stop, self](core::SshSession& s) {
        R r;
        // The plan: every file below the folders (one find on the server), local names that are free.
        QList<QPair<QString, QString>> files;
        QList<qint64> sizes;
        qint64 total = 0;
        QDir().mkpath(localFolder);
        for (const QString& rp : remotes) {
            QString name = baseName(rp);
            QString local = QDir(localFolder).filePath(name);
            for (int i = 2; QFileInfo::exists(local); ++i) local = QDir(localFolder).filePath(remote::freeName(name, {}, dirs.contains(rp), false).replace(QStringLiteral("(2)"), QStringLiteral("(%1)").arg(i)));
            r.tops << local;
            if (!dirs.contains(rp)) {
                RemoteEntry info;
                QString err;
                const qint64 size = s.stat(rp, &info, &err) ? info.size : 0;
                files << qMakePair(rp, local);
                sizes << size;
                total += size;
                continue;
            }
            QByteArray out;
            int code = 0;
            QString err;
            s.exec(QStringLiteral("cd -- %1 && find . -mindepth 1 -printf '%y\\t%s\\t%P\\n'").arg(core::shellQuote(rp)), &out, nullptr, &code, &err);
            QDir().mkpath(local);
            for (const QString& line : QString::fromUtf8(out).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const QStringList f = line.split(QLatin1Char('\t'));
                if (f.size() < 3) continue;
                const QString rel = f.mid(2).join(QLatin1Char('\t'));
                const QString localPath = QDir(local).filePath(rel);
                if (f.at(0) == QLatin1String("d")) QDir().mkpath(localPath);
                else if (f.at(0) == QLatin1String("f")) {
                    files << qMakePair(core::joinRemote(rp, rel), localPath);
                    sizes << f.at(1).toLongLong();
                    total += f.at(1).toLongLong();
                }
            }
        }
        qint64 before = 0;
        for (int i = 0; i < files.size() && !*stop; ++i) {
            QString err;
            QDir().mkpath(QFileInfo(files.at(i).second).absolutePath());
            const bool ok = s.download(files.at(i).first, files.at(i).second, [&](qint64 d, qint64) {
                const int v = total > 0 ? int((before + d) * 1000 / total) : 0;
                QMetaObject::invokeMethod(qApp, [self, v] { if (self) self->m_progress->setValue(v); }, Qt::QueuedConnection);
                return !*stop;
            }, &err);
            if (!ok) r.errors << QStringLiteral("%1: %2").arg(baseName(files.at(i).first), err);
            before += sizes.at(i);
        }
        if (*stop) r.errors << QStringLiteral("Stopped: the rest wasn't downloaded.");
        return r;
    }, [self, done, quiet, localFolder](const R& r) {
        if (!self) return;
        ServerPage* p = self;
        p->m_transferring = false;
        p->m_progress->hide();
        if (!quiet || !r.errors.isEmpty()) {
            p->log(r.errors.isEmpty() ? QStringLiteral("Downloaded %1 to %2.").arg(items(r.tops.size()), QDir::toNativeSeparators(localFolder))
                                      : QStringLiteral("Downloaded, with problems:"));
            for (const QString& e : r.errors) p->log(QStringLiteral("  ") + e);
        }
        p->updateButtons();
        done(r.tops, r.errors);
        emit p->jobDone(r.errors.isEmpty());
    });
}

QStringList ServerPage::downloadForDrag(const QList<RemoteEntry>& sel)
{
    // Windows waits for the drop while the files come down (into a folder of their own, which Explorer then moves
    // them out of). The window still repaints meanwhile; clicks and keys wait.
    const QString dir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                            .filePath(QStringLiteral("yt-arch-drag/%1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"))));
    QStringList result;
    bool finished = false;
    QEventLoop loop;
    log(QStringLiteral("Downloading %1 for the drop…").arg(items(sel.size())));
    downloadTo(sel, dir, [&](const QStringList& tops, const QStringList& errors) {
        if (errors.isEmpty()) result = tops;
        finished = true;
        loop.quit();
    }, true);
    if (!finished) loop.exec(QEventLoop::ExcludeUserInputEvents);
    return result;
}

// ---------------------------------------------------------------------------------------------------------------
// The Trash

void ServerPage::trashSelection()
{
    if (m_view == View::Trash) return;
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen()) return;
    QStringList paths;
    for (const RemoteEntry& e : sel) paths << pathOf(e);
    runJob({QStringLiteral("Moving %1 to the Trash").arg(items(paths.size())), remote::trashCommand(paths)},
           [this, paths](int, const QString& out, const QString&) {
               const QStringList failed = failedLines(out);
               QStringList moved;
               for (const QString& p : paths)
                   if (!failed.contains(p)) moved << p;
               if (!moved.isEmpty()) {
                   m_undo << UndoStep{UndoStep::Trash, {}, moved, QStringLiteral("Move to the Trash of %1").arg(items(moved.size()))};
                   log(QStringLiteral("Moved %1 to the Trash (Undo, Ctrl+Z, puts them back; so does Restore in Places > Trash).").arg(items(moved.size())));
               }
               openFolder(m_path);
           });
}

void ServerPage::deleteSelectedForever()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen()) return;
    int folders = 0;
    for (const RemoteEntry& e : sel) folders += e.isDir && !e.isLink;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Delete Permanently"),
                    sel.size() == 1 ? QStringLiteral("Delete %1 for good?").arg(baseName(sel.first().name))
                                    : QStringLiteral("Delete these %1 for good?").arg(items(sel.size())),
                    QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("They don't go to the Trash, and Undo can't bring them back.") +
                           (folders > 0 ? QStringLiteral(" Folders are deleted with everything in them.") : QString()));
    QPushButton* yes = box.addButton(QStringLiteral("Delete Permanently"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().last()));
    box.exec();
    if (box.clickedButton() != yes) return;
    if (m_view == View::Trash) {
        const QList<remote::TrashItem> t = selectedTrash();
        runJob({QStringLiteral("Deleting %1 from the Trash").arg(items(t.size())), remote::deleteFromTrashCommand(t)},
               [this](int, const QString&, const QString&) { openTrash(); });
        return;
    }
    QStringList paths;
    QSet<QString> dirs;
    for (const RemoteEntry& e : sel) {
        paths << pathOf(e);
        if (e.isDir && !e.isLink) dirs << pathOf(e);
    }
    m_conn->run<QStringList>([paths, dirs](core::SshSession& s) {
        QStringList errors;
        for (const QString& p : paths) {
            QString err;
            const bool ok = dirs.contains(p) ? s.removeTree(p, &err) : s.removeFile(p, &err);
            if (!ok) errors << QStringLiteral("%1: %2").arg(baseName(p), err);
        }
        return errors;
    }, [this, paths](const QStringList& errors) {
        log(QStringLiteral("Deleted %1 for good.").arg(items(paths.size() - errors.size())));
        for (const QString& e : errors) log(QStringLiteral("Couldn't delete %1").arg(e));
        openFolder(m_path);
    });
}

void ServerPage::openTrash()
{
    if (!m_conn->isOpen()) return;
    m_conn->run<QString>([](core::SshSession& s) {
        QByteArray out;
        int code = 0;
        QString err;
        s.exec(remote::trashListCommand(), &out, nullptr, &code, &err);
        return QString::fromUtf8(out);
    }, [this](const QString& out) { showTrash(remote::parseTrashList(out)); });
}

void ServerPage::showTrash(const QList<remote::TrashItem>& list)
{
    m_view = View::Trash;
    m_trashItems = list;
    QList<RemoteEntry> entries;
    QStringList where;
    for (const remote::TrashItem& t : list) {
        RemoteEntry e;
        e.name = baseName(t.originalPath);
        e.isDir = t.isDir;
        e.size = t.bytes;
        e.modified = t.deleted;
        entries << e;
        where << core::parentRemote(t.originalPath);
    }
    {
        const QSignalBlocker b(m_filter);
        m_filter->clear();
        m_sort->setFilterText(QString());
    }
    m_model->setKindHeader(QStringLiteral("Was In"));
    m_model->setEntries(entries, false, where);
    m_pathBar->setPath(QString());
    m_emptyText->setText(QStringLiteral("The Trash Is Empty"));
    m_emptyText->setVisible(list.isEmpty());
    m_emptyText->setGeometry(m_table->viewport()->rect());
    m_preview->showMessage(QStringLiteral("Items in the Trash: Restore puts them back where they were."));
    updateButtons();
    updateStatusLine();
    emit listed();
}

QList<remote::TrashItem> ServerPage::selectedTrash() const
{
    QList<remote::TrashItem> out;
    if (m_view != View::Trash) return out;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows()) {
        const int e = m_model->entryIndex(m_sort->mapToSource(i).row());
        if (e >= 0 && e < m_trashItems.size()) out << m_trashItems.at(e);
    }
    return out;
}

void ServerPage::restoreSelection()
{
    const QList<remote::TrashItem> t = selectedTrash();
    if (t.isEmpty()) return;
    runJob({QStringLiteral("Restoring %1").arg(items(t.size())), remote::restoreCommand(t)}, [this](int code, const QString& out, const QString&) {
        for (const QString& l : out.split(QLatin1Char('\n')))
            if (l.startsWith(QLatin1String("EXISTS\t")))
                log(QStringLiteral("Not restored: %1 is there again (rename or move that one first).").arg(l.mid(7)));
        if (code == 0) log(QStringLiteral("Restored."));
        openTrash();
    });
}

void ServerPage::emptyTrash()
{
    if (m_trashItems.isEmpty()) return;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Empty Trash"),
                    QStringLiteral("Delete the %1 in the Trash for good?").arg(items(m_trashItems.size())), QMessageBox::NoButton, this);
    box.setInformativeText(QStringLiteral("This can't be undone."));
    QPushButton* yes = box.addButton(QStringLiteral("Empty Trash"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().last()));
    box.exec();
    if (box.clickedButton() != yes) return;
    runJob({QStringLiteral("Emptying the Trash"), remote::deleteFromTrashCommand(m_trashItems)}, [this](int, const QString&, const QString&) { openTrash(); });
}

// ---------------------------------------------------------------------------------------------------------------
// Undo

QString ServerPage::undoText() const { return m_undo.isEmpty() ? QString() : m_undo.last().text; }

void ServerPage::undo()
{
    if (m_undo.isEmpty() || !m_conn->isOpen() || m_transferring) return;
    const UndoStep step = m_undo.takeLast();
    auto refresh = [this, step](int code, const QString&, const QString&) {
        log(code == 0 ? QStringLiteral("Undone: %1.").arg(step.text) : QStringLiteral("Undo of %1 didn't fully work (see above).").arg(step.text));
        if (m_view == View::Trash) openTrash();
        else openFolder(m_path);
    };
    switch (step.kind) {
    case UndoStep::Rename:
    case UndoStep::Move: {
        QList<QPair<QString, QString>> back;
        for (auto it = step.pairs.crbegin(); it != step.pairs.crend(); ++it) back << qMakePair(it->second, it->first);
        // Never over something that's at the old place now: that one is left, and the log says so.
        runJob({QStringLiteral("Undoing %1").arg(step.text), remote::moveBackCommand(back)}, refresh);
        break;
    }
    case UndoStep::Copy: {   // the copies go to the Trash (never deleted outright)
        QStringList made;
        for (const auto& pr : step.pairs) made << pr.second;
        runJob({QStringLiteral("Undoing %1").arg(step.text), remote::trashCommand(made)}, refresh);
        break;
    }
    case UndoStep::Created:
        runJob({QStringLiteral("Undoing %1").arg(step.text), remote::trashCommand(step.paths)}, refresh);
        break;
    case UndoStep::Trash:
        // Back from the Trash: the newest Trash item of each path.
        m_conn->run<QString>([](core::SshSession& s) {
            QByteArray out;
            int code = 0;
            QString err;
            s.exec(remote::trashListCommand(), &out, nullptr, &code, &err);
            return QString::fromUtf8(out);
        }, [this, step, refresh](const QString& out) {
            QHash<QString, remote::TrashItem> newest;
            for (const remote::TrashItem& t : remote::parseTrashList(out))
                if (step.paths.contains(t.originalPath) && (!newest.contains(t.originalPath) || newest.value(t.originalPath).deleted <= t.deleted))
                    newest.insert(t.originalPath, t);
            if (newest.isEmpty()) {
                log(QStringLiteral("Undo: the items aren't in the Trash any more."));
                return;
            }
            runJob({QStringLiteral("Undoing %1").arg(step.text), remote::restoreCommand(newest.values())}, refresh);
        });
        break;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Rename, new, Properties

void ServerPage::renameSelection()
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen() || m_view == View::Trash || m_transferring) return;
    QList<QPair<QString, QString>> pairs;
    if (sel.size() == 1) {
        const QString from = pathOf(sel.first());
        bool ok = false;
        const QString name = QInputDialog::getText(this, QStringLiteral("Rename"), QStringLiteral("New name for %1:").arg(baseName(from)),
                                                   QLineEdit::Normal, baseName(from), &ok).trimmed();
        if (!ok || name.isEmpty() || name == baseName(from)) return;
        if (name.contains(QLatin1Char('/'))) {
            log(QStringLiteral("A name can't contain /."));
            return;
        }
        pairs << qMakePair(from, core::joinRemote(core::parentRemote(from), name));
    } else {
        QStringList names, others;
        for (const RemoteEntry& e : sel) names << baseName(e.name);
        for (const RemoteEntry& e : m_model->entries())
            if (!names.contains(baseName(e.name))) others << baseName(e.name);
        BulkRenameDialog d(names, others, this);
        if (d.exec() != QDialog::Accepted) return;
        const QList<QPair<QString, QString>> r = d.renames();
        for (const RemoteEntry& e : sel)
            for (const auto& [o, n] : r)
                if (baseName(e.name) == o) pairs << qMakePair(pathOf(e), core::joinRemote(core::parentRemote(pathOf(e)), n));
    }
    if (pairs.isEmpty()) return;
    // A new name that's another chosen item's old one (a swap, a shift of numbers): through temporary names first.
    QSet<QString> olds;
    for (const auto& pr : pairs) olds << pr.first;
    bool chain = false;
    for (const auto& pr : pairs) chain = chain || (olds.contains(pr.second) && pr.second != pr.first);
    QList<QPair<QString, QString>> steps;
    if (chain) {
        QList<QPair<QString, QString>> second;
        for (int i = 0; i < pairs.size(); ++i) {
            const QString tmp = pairs.at(i).first + QStringLiteral(".yta-rename-%1").arg(i);
            steps << qMakePair(pairs.at(i).first, tmp);
            second << qMakePair(tmp, pairs.at(i).second);
        }
        steps += second;
    } else {
        steps = pairs;
    }
    // mv -n: a name that's taken is never written over (the dialog checks this too).
    QStringList parts;
    for (const auto& [from, to] : steps)
        parts << QStringLiteral("{ [ ! -e %2 ] && [ ! -L %2 ] && mv -T -- %1 %2; } || { echo \"FAIL\\t\"%1; s=1; }").arg(core::shellQuote(from), core::shellQuote(to));
    const QString cmd = QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")));
    runJob({QStringLiteral("Renaming %1").arg(items(pairs.size())), cmd}, [this, pairs](int code, const QString&, const QString&) {
        if (code == 0) m_undo << UndoStep{UndoStep::Rename, pairs, {}, pairs.size() == 1 ? QStringLiteral("Rename") : QStringLiteral("Rename of %1").arg(items(pairs.size()))};
        openFolder(m_path);
    });
}

void ServerPage::newFolder()
{
    if (!m_conn->isOpen() || m_view != View::Folder) return;
    QStringList names;
    for (const RemoteEntry& e : m_model->entries()) names << e.name;
    const QString suggested = names.contains(QStringLiteral("New Folder")) ? remote::freeName(QStringLiteral("New Folder"), names, true, false)
                                                                           : QStringLiteral("New Folder");
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("New Folder"), QStringLiteral("Name of the new folder in %1:").arg(m_path),
                                               QLineEdit::Normal, suggested, &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    if (name.contains(QLatin1Char('/')) || names.contains(name)) {
        log(names.contains(name) ? QStringLiteral("%1 is already there.").arg(name) : QStringLiteral("A name can't contain /."));
        return;
    }
    const QString path = core::joinRemote(m_path, name);
    m_conn->run<QString>([path](core::SshSession& s) {
        QString e;
        s.makeFolder(path, &e);
        return e;
    }, [this, path](const QString& e) {
        log(e.isEmpty() ? QStringLiteral("Made %1.").arg(path) : QStringLiteral("Couldn't make %1: %2").arg(path, e));
        if (e.isEmpty()) m_undo << UndoStep{UndoStep::Created, {}, {path}, QStringLiteral("New Folder")};
        openFolder(m_path);
        emit jobDone(e.isEmpty());
    });
}

void ServerPage::newTextFile()
{
    if (!m_conn->isOpen() || m_view != View::Folder) return;
    QStringList names;
    for (const RemoteEntry& e : m_model->entries()) names << e.name;
    const QString base = QStringLiteral("New Text File.txt");
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("New Text File"), QStringLiteral("Name of the new file in %1:").arg(m_path),
                                               QLineEdit::Normal, names.contains(base) ? remote::freeName(base, names, false, false) : base, &ok).trimmed();
    if (!ok || name.isEmpty() || name.contains(QLatin1Char('/'))) return;
    const QString path = core::joinRemote(m_path, name);
    // set -C: never over a file that's there.
    runJob({QStringLiteral("Making %1").arg(name), QStringLiteral("set -C; : > %1").arg(core::shellQuote(path))}, [this, path](int code, const QString&, const QString&) {
        if (code == 0) m_undo << UndoStep{UndoStep::Created, {}, {path}, QStringLiteral("New Text File")};
        openFolder(m_path);
    });
}

void ServerPage::showProperties()
{
    if (!m_conn->isOpen()) return;
    QList<RemoteEntry> sel = selectedEntries();
    QStringList paths;
    QString location = m_path;
    if (m_view == View::Trash) {
        for (const remote::TrashItem& t : selectedTrash()) paths << t.trashDir + QStringLiteral("/files/") + t.name;
        location = QStringLiteral("Trash");
    } else if (sel.isEmpty()) {   // the folder shown itself
        RemoteEntry me;
        me.name = m_path == QLatin1String("/") ? QStringLiteral("/") : baseName(m_path);
        me.isDir = true;
        sel << me;
        paths << m_path;
        location = core::parentRemote(m_path);
    } else {
        for (const RemoteEntry& e : sel) paths << pathOf(e);
        if (m_view == View::Search && sel.size() == 1) location = core::parentRemote(paths.first());
    }
    if (paths.isEmpty()) return;
    RemoteProperties d(sel, location, this);
    QPointer<RemoteProperties> dlg(&d);
    m_conn->run<QString>([paths](core::SshSession& s) {
        QByteArray out;
        int code = 0;
        QString err;
        s.exec(remote::propsCommand(paths), &out, nullptr, &code, &err);
        return QString::fromUtf8(out);
    }, [dlg](const QString& out) {
        if (dlg) dlg->setProps(remote::parseProps(out));
    });
    if (d.exec() != QDialog::Accepted || m_view == View::Trash) return;
    const bool mode = d.modeChanged(), owner = d.ownerChanged();
    const int m = d.mode();
    const bool rec = d.recursive();
    const QString who = d.owner(), group = d.group();
    auto chown = [this, paths, who, group, rec, owner] {
        if (!owner) return;
        runJob({QStringLiteral("Changing the owner of %1").arg(items(paths.size())), remote::chownCommand(paths, who, group, rec)},
               [this](int code, const QString&, const QString& err) {
                   if (code != 0 && err.contains(QLatin1String("not permitted")))
                       log(QStringLiteral("Changing the owner needs root on the server: run sudo chown in the Console."));
                   openFolder(m_path);
               });
    };
    if (mode)
        runJob({QStringLiteral("Changing the permissions of %1").arg(items(paths.size())), remote::chmodCommand(paths, m, rec)},
               [this, chown](int, const QString&, const QString&) {
                   chown();
                   openFolder(m_path);
               });
    else chown();
}

// ---------------------------------------------------------------------------------------------------------------
// Archives

void ServerPage::compressSelection(remote::ArchiveKind kind)
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty() || !m_conn->isOpen() || m_view == View::Trash) return;
    QStringList names, taken;
    for (const RemoteEntry& e : sel) names << e.name;   // relative to the folder shown (search results too)
    for (const RemoteEntry& e : m_model->entries()) taken << e.name;
    const QString ext = kind == remote::ArchiveKind::Zip ? QStringLiteral(".zip") : QStringLiteral(".tar.gz");
    QString base = sel.size() == 1 ? baseName(sel.first().name) : (m_path == QLatin1String("/") ? QStringLiteral("Archive") : baseName(m_path));
    if (sel.size() == 1 && !sel.first().isDir) {
        const QString b = base.left(base.lastIndexOf(QLatin1Char('.')) > 0 ? base.lastIndexOf(QLatin1Char('.')) : base.size());
        base = b;
    }
    QString archive = base + ext;
    if (taken.contains(archive)) archive = remote::freeName(archive, taken, false, false);
    const QString path = core::joinRemote(m_path, archive);
    runJob({QStringLiteral("Compressing %1 into %2").arg(items(names.size()), archive), remote::compressCommand(m_path, names, archive, kind)},
           [this, path](int code, const QString&, const QString&) {
               if (code == 0) {
                   m_undo << UndoStep{UndoStep::Created, {}, {path}, QStringLiteral("Compress")};
                   log(QStringLiteral("Made %1.").arg(path));
               }
               openFolder(m_path);
           });
}

void ServerPage::extractSelection(bool intoOwnFolder)
{
    const QList<RemoteEntry> sel = selectedEntries();
    if (!m_conn->isOpen() || m_view == View::Trash) return;
    QStringList taken;
    for (const RemoteEntry& e : m_model->entries()) taken << e.name;
    QStringList parts, made;
    for (const RemoteEntry& e : sel) {
        if (e.isDir || !remote::isArchive(e.name)) continue;
        const QString archive = pathOf(e);
        QString dest = core::parentRemote(archive);
        if (intoOwnFolder) {
            QString name = remote::archiveBaseName(baseName(archive));
            if (taken.contains(name)) name = remote::freeName(name, taken, true, false);
            taken << name;
            dest = core::joinRemote(dest, name);
            made << dest;
        }
        parts << QStringLiteral("( %1 ) || s=1").arg(remote::extractCommand(archive, dest));
    }
    if (parts.isEmpty()) {
        log(QStringLiteral("Choose an archive (.zip, .tar.gz, .7z, .rar...) to extract."));
        return;
    }
    runJob({QStringLiteral("Extracting %1").arg(items(parts.size())), QStringLiteral("s=0; %1; exit $s").arg(parts.join(QStringLiteral("; ")))},
           [this, made](int code, const QString&, const QString&) {
               if (code == 0 && !made.isEmpty()) m_undo << UndoStep{UndoStep::Created, {}, made, QStringLiteral("Extract")};
               if (code == 0) log(QStringLiteral("Extracted (files already there were left as they were)."));
               openFolder(m_path);
           });
}

// ---------------------------------------------------------------------------------------------------------------
// Search, hidden files, the preview pane

void ServerPage::searchBelow(const QString& text)
{
    if (text.isEmpty() || !m_conn->isOpen() || m_view == View::Trash || m_transferring) return;
    const int limit = 2000;
    const QString folder = m_path;
    runJob({QStringLiteral("Searching %1 for \"%2\"").arg(folder, text), remote::searchCommand(folder, text, m_s.serverShowHidden, limit)},
           [this, text, folder, limit](int code, const QString& out, const QString&) {
               if (code != 0 && out.isEmpty()) return;
               const QList<remote::Found> found = remote::parseSearch(out);
               QList<RemoteEntry> entries;
               for (const remote::Found& f : found) {
                   RemoteEntry e;
                   e.name = f.relPath;
                   e.isDir = f.isDir;
                   e.isLink = f.isLink;
                   e.size = f.isDir ? 0 : f.size;
                   e.modified = f.modified;
                   entries << e;
               }
               m_view = View::Search;
               m_searchText = text;
               m_path = folder;
               m_sort->setFilterText(QString());
               m_model->setKindHeader(QStringLiteral("Kind"));
               m_model->setEntries(entries, false);
               m_emptyText->setText(QStringLiteral("Nothing Found"));
               m_emptyText->setVisible(entries.isEmpty());
               m_emptyText->setGeometry(m_table->viewport()->rect());
               if (int(entries.size()) >= limit) log(QStringLiteral("Showing the first %1 found: type more of the name to narrow it.").arg(limit));
               updateButtons();
               updateStatusLine();
               emit listed();
           });
}

void ServerPage::setShowHidden(bool on)
{
    m_s.serverShowHidden = on;
    m_sort->setShowHidden(on);
    if (m_hiddenAct && m_hiddenAct->isChecked() != on) {
        const QSignalBlocker b(m_hiddenAct);
        m_hiddenAct->setChecked(on);
    }
    saveSettingsSoon();
    updateStatusLine();
}

void ServerPage::setPreviewShown(bool on)
{
    m_s.serverPreview = on;
    m_preview->setVisible(on);
    if (m_previewAct && m_previewAct->isChecked() != on) {
        const QSignalBlocker b(m_previewAct);
        m_previewAct->setChecked(on);
    }
    saveSettingsSoon();
    if (on) schedulePreview();
}

void ServerPage::schedulePreview()
{
    if (m_preview->isVisible() || m_s.serverPreview) m_previewTimer.start();
}

void ServerPage::loadPreview()
{
    const int seq = ++m_previewSeq;
    const QList<RemoteEntry> sel = selectedEntries();
    if (sel.isEmpty()) {
        m_preview->showMessage(m_view == View::Trash ? QStringLiteral("Items in the Trash: Restore puts them back where they were.")
                                                     : QStringLiteral("Choose a file to see it here."));
        emit previewShown();
        return;
    }
    if (sel.size() > 1) {
        qint64 bytes = 0;
        int dirs = 0;
        for (const RemoteEntry& e : sel) {
            bytes += e.isDir ? 0 : e.size;
            dirs += e.isDir;
        }
        m_preview->showMessage(QStringLiteral("%1 chosen\n%2%3").arg(items(sel.size()), core::fmt::size(bytes),
                                                                    dirs > 0 ? QStringLiteral(" in files (Properties counts the folders too)") : QString()));
        emit previewShown();
        return;
    }
    const RemoteEntry e = sel.first();
    const QString path = m_view == View::Trash ? QString() : pathOf(e);
    QStringList details;
    const QString ext = QFileInfo(e.name).suffix().toUpper();
    details << (e.isDir ? QStringLiteral("Folder") : QStringLiteral("%1 · %2").arg(ext.isEmpty() ? QStringLiteral("File") : QStringLiteral("%1 File").arg(ext),
                                                                                  core::fmt::size(e.size)));
    if (e.modified.isValid()) details << QStringLiteral("Modified %1").arg(QLocale::system().toString(e.modified, QLocale::ShortFormat));
    if (!path.isEmpty()) details << path;
    m_preview->showItem(serverIcon(e.isDir ? QStyle::SP_DirIcon : QStyle::SP_FileIcon), baseName(e.name), details);
    if (path.isEmpty() || !m_conn->isOpen()) {
        emit previewShown();
        return;
    }
    enum class What { Image, Text, Media, Folder, None };
    const What what = e.isDir ? What::Folder
                      : isImage(e.name) && e.size <= 20 * 1024 * 1024 ? What::Image
                      : isText(e.name) || (e.size > 0 && e.size <= 4096 && QFileInfo(e.name).suffix().isEmpty()) ? What::Text
                      : isMedia(e.name) ? What::Media
                                        : What::None;
    if (what == What::None) {
        emit previewShown();
        return;
    }
    struct P {
        QByteArray data;
        QStringList lines;
    };
    QPointer<ServerPage> self(this);
    m_conn->run<P>([path, what](core::SshSession& s) {
        P p;
        QString err;
        if (what == What::Image) s.readStart(path, 20 * 1024 * 1024, &p.data, &err);
        else if (what == What::Text) s.readStart(path, 64 * 1024, &p.data, &err);
        else if (what == What::Folder) {
            QList<RemoteEntry> inside;
            if (s.list(path, &inside, &err)) {
                int dirs = 0;
                for (const RemoteEntry& x : inside) dirs += x.isDir;
                p.lines << QStringLiteral("%1 folders, %2 files inside").arg(dirs).arg(inside.size() - dirs);
            }
        } else if (what == What::Media) {
            // ffprobe when the server has it (Jellyfin's own is in its container: not reachable from here).
            QByteArray out;
            int code = 0;
            s.exec(QStringLiteral("command -v ffprobe >/dev/null 2>&1 && ffprobe -v error -show_entries format=duration:stream=codec_type,codec_name,width,height "
                                  "-of default=nw=1 -- %1").arg(core::shellQuote(path)), &out, nullptr, &code, &err);
            QString video, audio;
            double seconds = 0;
            QString w, h, type, codec;
            for (const QString& line : QString::fromUtf8(out).split(QLatin1Char('\n'))) {
                const QString k = line.section(QLatin1Char('='), 0, 0), v = line.section(QLatin1Char('='), 1);
                if (k == QLatin1String("codec_name")) codec = v;
                else if (k == QLatin1String("codec_type")) {
                    type = v;
                    if (type == QLatin1String("audio") && audio.isEmpty()) audio = codec;
                } else if (k == QLatin1String("width")) w = v;
                else if (k == QLatin1String("height")) {
                    h = v;
                    if (video.isEmpty()) video = QStringLiteral("%1 %2×%3").arg(codec.toUpper(), w, h);
                } else if (k == QLatin1String("duration")) seconds = v.toDouble();
            }
            if (seconds > 0) p.lines << QStringLiteral("Length %1").arg(core::fmt::length(int(seconds + 0.5)));
            if (!video.isEmpty()) p.lines << QStringLiteral("Video %1").arg(video);
            if (!audio.isEmpty()) p.lines << QStringLiteral("Sound %1").arg(audio.toUpper());
        }
        return p;
    }, [self, seq, what](const P& p) {
        if (!self || seq != self->m_previewSeq) return;   // another item was chosen meanwhile
        if (what == What::Image) self->m_preview->setImage(QImage::fromData(p.data));
        else if (what == What::Text && !p.data.contains('\0')) self->m_preview->setText(QString::fromUtf8(p.data));
        if (!p.lines.isEmpty()) self->m_preview->addDetails(p.lines);
        emit self->previewShown();
    });
}

void ServerPage::updateStatusLine()
{
    if (!m_conn->isOpen()) return;
    const QList<RemoteEntry> sel = selectedEntries();
    QStringList parts;
    if (!sel.isEmpty()) {
        qint64 bytes = 0;
        int dirs = 0;
        for (const RemoteEntry& e : sel) {
            bytes += e.isDir ? 0 : e.size;
            dirs += e.isDir;
        }
        parts << QStringLiteral("%1 selected").arg(core::fmt::count(sel.size()));
        if (bytes > 0 || dirs == 0) parts << core::fmt::size(bytes) + (dirs > 0 ? QStringLiteral(" in files") : QString());
    } else {
        int dirs = 0, files = 0, hidden = 0;
        qint64 bytes = 0;
        for (int r = 0; r < m_sort->rowCount(); ++r) {
            const RemoteEntry* e = m_model->at(m_sort->mapToSource(m_sort->index(r, 0)).row());
            if (!e) continue;
            if (e->isDir) ++dirs;
            else {
                ++files;
                bytes += e->size;
            }
        }
        if (!m_s.serverShowHidden)
            for (const RemoteEntry& e : m_model->entries()) hidden += baseName(e.name).startsWith(QLatin1Char('.'));
        if (m_view == View::Search) parts << QStringLiteral("%1 found for \"%2\" below %3").arg(core::fmt::count(dirs + files), m_searchText, m_path);
        else if (m_view == View::Trash) parts << QStringLiteral("Trash: %1").arg(items(dirs + files));
        else {
            parts << core::fmt::countOf(dirs, QStringLiteral("folder"), QStringLiteral("folders"));
            parts << core::fmt::countOf(files, QStringLiteral("file"), QStringLiteral("files"));
        }
        parts << core::fmt::size(bytes);
        if (hidden > 0 && m_view != View::Trash) parts << QStringLiteral("%1 hidden (Ctrl+H)").arg(hidden);
    }
    if (m_freeBytes >= 0 && m_view == View::Folder) parts << QStringLiteral("%1 free of %2").arg(core::fmt::size(m_freeBytes), core::fmt::size(m_diskTotal));
    m_summary->setText(parts.join(QStringLiteral(" · ")));
}

// ---------------------------------------------------------------------------------------------------------------
// README pictures

void ServerPage::showSampleForScreenshot()
{
    m_path = QStringLiteral("/srv/media/Movies");
    m_home = QStringLiteral("/home/jellyfin");
    if (core::SshProfile* p = editableProfile()) {
        p->pinned = {QStringLiteral("/srv/media/TV"), QStringLiteral("/srv/downloads")};
        p->recent = {QStringLiteral("/srv/media/Movies"), QStringLiteral("/srv/media")};
    }
    const QDateTime base = QDateTime(QDate(2026, 12, 14), QTime(21, 12));
    QList<RemoteEntry> e;
    auto add = [&](const QString& name, bool dir, qint64 size, int daysAgo) {
        RemoteEntry x;
        x.name = name;
        x.isDir = dir;
        x.size = size;
        x.modified = base.addDays(-daysAgo).addSecs(daysAgo * 1931);
        e << x;
    };
    m_sample = true;
    setPreviewShown(true);
    add(QStringLiteral("Alien (1979)"), true, 0, 2);
    add(QStringLiteral("Arrival (2016)"), true, 0, 3);
    add(QStringLiteral("Night of the Living Dead (1968)"), true, 0, 9);
    add(QStringLiteral("Sintel (2010)"), true, 0, 11);
    add(QStringLiteral("The Matrix (1999)"), true, 0, 16);
    add(QStringLiteral("Collection.nfo"), false, 1843, 1);
    add(QStringLiteral("folder.jpg"), false, 241337, 1);
    m_model->setKindHeader(QStringLiteral("Kind"));
    m_model->setEntries(e, true);
    m_pathBar->setPath(m_path);
    m_freeBytes = 1530LL * 1024 * 1024 * 1024;
    m_diskTotal = 3726LL * 1024 * 1024 * 1024;
    m_status->setText(QStringLiteral("Connected to Media Server.\nMedia drive: 1.5T free of 3.6T (59% used) on /srv/media.\n"
                                     "Jellyfin: running in Docker (Up 2 weeks (healthy)).\nServer: up 2 weeks, 1 day."));
    m_emptyText->hide();
    fillPlaces();
    for (int i = 0; i < m_places->count(); ++i)   // as if connected
        if (!m_places->item(i)->data(Qt::UserRole).toString().isEmpty()) m_places->item(i)->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    // One folder chosen, with its preview.
    for (int r = 0; r < m_sort->rowCount(); ++r)
        if (m_sort->index(r, 0).data().toString().startsWith(QLatin1String("Night of the Living Dead"))) {
            m_table->selectionModel()->select(m_sort->index(r, 0), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            m_table->setCurrentIndex(m_sort->index(r, 0));
        }
    m_previewTimer.stop();
    m_preview->showItem(serverIcon(QStyle::SP_DirIcon), QStringLiteral("Night of the Living Dead (1968)"),
                        {QStringLiteral("Folder"), QStringLiteral("Modified 12/5/2026 2:01 AM"), QStringLiteral("/srv/media/Movies/Night of the Living Dead (1968)"),
                         QStringLiteral("0 folders, 4 files inside")});
    QImage poster(300, 440, QImage::Format_RGB32);   // a plain stand-in for a poster
    {
        QPainter p(&poster);
        QLinearGradient g(0, 0, 0, 440);
        g.setColorAt(0, QColor(0x2a, 0x2f, 0x3a));
        g.setColorAt(1, QColor(0x0d, 0x0f, 0x14));
        p.fillRect(poster.rect(), g);
        p.setPen(QColor(0xe8, 0xe8, 0xe8));
        QFont f = p.font();
        f.setPointSize(22);
        f.setBold(true);
        p.setFont(f);
        p.drawText(poster.rect().adjusted(20, 0, -20, -40), Qt::AlignCenter | Qt::TextWordWrap, QStringLiteral("NIGHT OF THE LIVING DEAD"));
        f.setPointSize(12);
        f.setBold(false);
        p.setFont(f);
        p.drawText(poster.rect().adjusted(0, 0, 0, -30), Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("1968"));
    }
    m_preview->setImage(poster);
    // The controls as when connected.
    const QList<QWidget*> controls = {static_cast<QWidget*>(m_pathBar), static_cast<QWidget*>(m_filter), static_cast<QWidget*>(m_places),
                                      static_cast<QWidget*>(m_newFolderBtn), static_cast<QWidget*>(m_uploadBtn),
                                      static_cast<QWidget*>(m_downloadBtn), static_cast<QWidget*>(m_backBtn)};
    for (QWidget* w : controls) w->setEnabled(true);
    m_connectBtn->setText(QStringLiteral("Disconnect"));
    m_connectBtn->setObjectName(QString());
    m_connectBtn->style()->unpolish(m_connectBtn);
    m_connectBtn->style()->polish(m_connectBtn);
    m_summary->setText(QStringLiteral("1 selected · 5 folders · 2 files · 237 KB · 1.5 TB free of 3.6 TB"));
    log(QStringLiteral("Connected to Media Server."));
    log(QStringLiteral("Copying 1 item to /srv/media/Movies: done."));
    // The list's columns narrow enough to all fit beside the preview at the pictures' width.
    m_previewTimer.stop();
    m_split->setSizes({140, 520, 220});
    m_table->horizontalHeader()->resizeSection(RemoteModel::Size, 65);
    m_table->horizontalHeader()->resizeSection(RemoteModel::Modified, 145);
    m_table->horizontalHeader()->resizeSection(RemoteModel::Kind, 90);
    m_emptyText->hide();
    emit statusChanged();
}

// ---------------------------------------------------------------------------------------------------------------
// Places

void ServerPage::fillPlaces()
{
    const QSignalBlocker b(m_places);
    m_places->clear();
    const core::SshProfile* p = currentProfile();
    const bool open = m_conn->isOpen();
    auto heading = [this](const QString& text) {
        auto* it = new QListWidgetItem(text);
        it->setFlags(Qt::NoItemFlags);
        QFont f = it->font();
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 0.85);
        it->setFont(f);
        m_places->addItem(it);
    };
    auto place = [this](const QString& text, const QString& data, QStyle::StandardPixmap icon, const QString& tip, bool on = true) {
        auto* it = new QListWidgetItem(serverIcon(icon), text);
        it->setData(Qt::UserRole, data);
        it->setToolTip(tip);
        if (!on) it->setFlags(Qt::NoItemFlags);
        m_places->addItem(it);
    };
    heading(QStringLiteral("PLACES"));
    place(QStringLiteral("Home"), QStringLiteral("home:"), QStyle::SP_DirHomeIcon, m_home.isEmpty() ? QStringLiteral("Your home folder on the server.") : m_home,
          open && !m_home.isEmpty());
    const QString noMedia = whyNoMediaFolder();
    place(QStringLiteral("Media Folder"), noMedia.isEmpty() ? QStringLiteral("media:") : QStringLiteral("media:none"), QStyle::SP_DriveHDIcon,
          noMedia.isEmpty() ? p->mediaFolder : noMedia, noMedia.isEmpty());
    place(QStringLiteral("Root"), QStringLiteral("/"), QStyle::SP_DriveNetIcon, QStringLiteral("/: the top of the server's folders."), open);
    place(QStringLiteral("Trash"), QStringLiteral("trash:"), QStyle::SP_TrashIcon, QStringLiteral("What was moved to the Trash: Restore puts it back."), open);
    if (p && !p->pinned.isEmpty()) {
        heading(QStringLiteral("PINNED"));
        for (const QString& f : p->pinned) place(baseName(f).isEmpty() ? f : baseName(f), f, QStyle::SP_DirIcon, f, open);
    }
    if (p && !p->recent.isEmpty()) {
        heading(QStringLiteral("RECENT"));
        for (const QString& f : p->recent)
            if (!p->pinned.contains(f)) place(baseName(f).isEmpty() ? f : baseName(f), f, QStyle::SP_DirIcon, f, open);
    }
}

void ServerPage::openPlace(QListWidgetItem* it)
{
    if (!it || !m_conn->isOpen() || m_transferring) return;
    const QString d = it->data(Qt::UserRole).toString();
    if (d == QLatin1String("home:")) openFolder(m_home);
    else if (d == QLatin1String("media:")) {
        if (const core::SshProfile* p = currentProfile(); p && !p->mediaFolder.isEmpty()) openFolder(p->mediaFolder);
    } else if (d == QLatin1String("trash:")) openTrash();
    else if (d.startsWith(QLatin1Char('/'))) openFolder(d);
}

void ServerPage::placesMenu(const QPoint& pos)
{
    QListWidgetItem* it = m_places->itemAt(pos);
    if (!it) return;
    const QString d = it->data(Qt::UserRole).toString();
    core::SshProfile* p = editableProfile();
    if (!p || !d.startsWith(QLatin1Char('/'))) return;
    QMenu m(this);
    m.addAction(QStringLiteral("Open"), this, [this, it] { openPlace(it); });
    if (p->pinned.contains(d)) m.addAction(QStringLiteral("Unpin"), this, [this, d] { pinFolder(d, false); });
    else if (d != QLatin1String("/")) m.addAction(QStringLiteral("Pin"), this, [this, d] { pinFolder(d, true); });
    if (p->recent.contains(d) && !p->pinned.contains(d))
        m.addAction(QStringLiteral("Remove from Recent"), this, [this, d] {
            if (core::SshProfile* q = editableProfile()) q->recent.removeAll(d);
            saveSettingsSoon();
            fillPlaces();
        });
    m.exec(m_places->viewport()->mapToGlobal(pos));
}

void ServerPage::pinFolder(const QString& path, bool pin)
{
    core::SshProfile* p = editableProfile();
    if (!p || path.isEmpty()) return;
    p->pinned.removeAll(path);
    if (pin) p->pinned << path;
    saveSettingsSoon();
    fillPlaces();
}

void ServerPage::rememberRecent(const QString& path)
{
    core::SshProfile* p = editableProfile();
    if (!p || path.isEmpty()) return;
    if (!p->recent.isEmpty() && p->recent.first() == path) return;
    p->recent.removeAll(path);
    p->recent.prepend(path);
    while (p->recent.size() > 8) p->recent.removeLast();
    saveSettingsSoon();
    fillPlaces();
}
