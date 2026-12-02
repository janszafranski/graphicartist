#pragma once

#include "doc/Doc.h"

#include <QDateTime>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

class QLockFile;

// Autosave and crash recovery — docs/FORMATS.md §25.6.
//
// The shape of the problem, which is what the design follows from: autosave
// has to be able to hand back work the application lost *without ever being
// mistaken for the user's own save*. Two consequences:
//
//  · **An autosave is never written over the document.** It goes to its own
//    file in a recovery directory, so an autosave of a file you had opened
//    read-only, or had not saved yet, or had changed your mind about, cannot
//    overwrite anything. Recovering is then an explicit act — it loads the
//    snapshot and leaves you to save it where you want.
//  · **A snapshot left behind means a crash, and nothing else.** A clean exit
//    deletes its own snapshots. So the question "did we crash?" is the
//    question "is there a snapshot belonging to a session that is no longer
//    running?", and that is decided by a lock file the live session holds, not
//    by a timestamp or a heuristic.
//
// The snapshot is a whole `.jai` file written by Jai::write, not a diff. It
// therefore opens in the application like any other document, which is the
// property that matters when the thing you are recovering from is a crash.
namespace Recovery {

/** One snapshot of one document belonging to a session that has gone. */
struct Orphan
{
    /** The snapshot itself — a readable `.jai`. */
    QString snapshot;

    /** Where the document had come from, or empty when it had never been
     *  saved. Recovery offers to save back here, but does not do it. */
    QString origin;

    QString title;
    QDateTime savedAt;

    /** The session lock the snapshot belonged to, so it can be cleared once
     *  the snapshots under it have been dealt with. Empty when the lock has
     *  already gone, which is the usual case: QLockFile removes its own file
     *  when it is destroyed, so only a process that died outright leaves one
     *  behind. */
    QString lock;
};

/** The recovery directory: AppDataLocation/recovery, or
 *  GRAPHICSARTIST_RECOVERY_DIR when it is set. */
QString directory();

/** Whether @a lockPath belongs to a session that is no longer running.
 *
 *  QLockFile already answers this properly on every platform we target — it
 *  records the pid and the host and will take over a lock whose owner has
 *  gone — so this is a two-line function. It is a named function and a
 *  parameter of orphans() below only because a test cannot credibly kill its
 *  own process to produce a dead session. */
bool sessionIsDead(const QString &lockPath);

/** Snapshots in @a dir belonging to sessions that are no longer running,
 *  newest first. Snapshots belonging to a *live* session — this one, or a
 *  second window of the application — are never returned, which is what stops
 *  two instances offering each other's work back to each other.
 *
 *  A session counts as gone when its lock is dead *or absent*. Absent is the
 *  ordinary case rather than the exotic one: QLockFile removes its own file
 *  when it is destroyed, so only a process killed outright leaves a lock
 *  behind to be found stale. A snapshot with no lock beside it cannot belong
 *  to anything that is running.
 *
 *  A snapshot whose sidecar is missing or unreadable is still returned, with
 *  an empty origin: the metadata is a convenience and the artwork is the
 *  point. */
QVector<Orphan> orphans(const QString &dir,
                        const std::function<bool(const QString &)> &isDead = sessionIsDead);

/** Delete a snapshot and its sidecar, and the session lock once that session
 *  has nothing left under it. Called once the user has recovered or discarded
 *  the work — not before, so a crash during recovery still leaves it there. */
void discard(const Orphan &o);

/** One run of the application. Holds a lock for as long as it lives, writes
 *  snapshots under it, and removes them on a clean close.
 *
 *  A session covers the process, not the document: a window that opens three
 *  documents in turn keeps three slots, because the one you had open two
 *  documents ago is exactly the work a crash would otherwise lose. */
class Session
{
public:
    /** @a dir defaults to directory(). */
    explicit Session(const QString &dir = QString());
    ~Session();

    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    bool isActive() const;
    QString lockPath() const { return m_lock; }
    QString directory() const { return m_dir; }

    /** Write a snapshot of @a doc for the document whose own path is @a origin
     *  (empty when it has never been saved).
     *
     *  @a slot identifies the document within the session, so autosaving the
     *  same document twice replaces its snapshot rather than accumulating. Use
     *  0 for a window with one document, which is all this build has.
     *
     *  @returns the snapshot's path, or empty on failure. Failure is not
     *  fatal and is not reported to the user mid-edit: an autosave that cannot
     *  write is worth a status-bar line, not a modal. */
    QString snapshot(int slot, const Doc::Document &doc, const QVector<int> &selection,
                     const QString &origin);

    /** Forget the snapshot for @a slot — the document was saved, so there is
     *  nothing to recover. */
    void clear(int slot);

    /** A clean exit: every snapshot and the lock itself. After this a
     *  start-up sweep finds nothing, which is the whole definition of a clean
     *  exit. */
    void finish();

private:
    QString m_dir;
    QString m_lock;
    QString m_id;
    std::unique_ptr<QLockFile> m_held;
};

} // namespace Recovery
