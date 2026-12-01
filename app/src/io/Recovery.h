#pragma once

#include "doc/Doc.h"

#include <QDateTime>
#include <QString>
#include <QVector>

// Autosave and crash recovery — docs/FORMATS.md §26.
//
// Two rules decide the whole design.
//
// **An autosave never touches the file you opened.** It writes to its own
// directory under a name of its own. A background write into the user's `.jai`
// would mean a crash *during* an autosave could destroy the one copy of their
// drawing, which is a worse outcome than the one autosave exists to prevent.
//
// **A recovery file that is still there is the crash report.** The session
// removes its own files on a clean exit, so anything left behind belonged to a
// run that did not get that far. The owner's process id is written alongside,
// so a second window running right now is not mistaken for a corpse.
//
// Everything here is a function of a directory, so the engine suite drives it
// in a QTemporaryDir and a real crash is a tested case rather than a hope.
namespace Recovery {

/** Where recovery files live: the platform's app-data directory, plus
 *  `recovery`. Created on demand. */
QString defaultDirectory();

/** One recovery file found in a directory. */
struct Entry
{
    QString recoveryPath;  // the .jai this session wrote
    QString markerPath;    // the .json beside it
    QString documentPath;  // where the document came from, empty when untitled
    QString title;         // what to call it in the prompt
    QDateTime savedAt;
    qint64 pid = 0;

    /** Whether the process that wrote it is still running. */
    bool ownerIsAlive() const;
};

/** One running window's claim on the recovery directory.
 *
 *  Constructing one takes a slot and writes the marker; destroying one removes
 *  both files, which is what makes a surviving pair mean "that run died". */
class Session
{
public:
    /** @a dir is the recovery directory; pass defaultDirectory() outside the
     *  tests. A session with an empty directory does nothing at all, which is
     *  what `autosave off` looks like. */
    explicit Session(const QString &dir);
    ~Session();

    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    bool isActive() const { return !m_dir.isEmpty(); }

    /** Write the document out. @a documentPath is where it came from, for the
     *  prompt and for Save after a recovery; empty for an untitled one.
     *  Returns false with @a error set. */
    bool write(const Doc::Document &d, const QVector<int> &selection,
               const QString &documentPath, QString *error = nullptr);

    /** Drop this session's files. Called by the destructor; calling it early is
     *  what a clean File ▸ Close does. */
    void discard();

    QString recoveryPath() const { return m_recoveryPath; }

private:
    QString m_dir;
    QString m_recoveryPath;
    QString m_markerPath;
};

/** Everything in @a dir left behind by a process that is no longer running,
 *  most recent first. These are the documents to offer back. */
QVector<Entry> stale(const QString &dir);

/** Read one back. Returns false with @a error set. */
bool load(const Entry &e, Doc::Document *out, QVector<int> *selection, QString *error);

/** Forget one — the user said no. */
void drop(const Entry &e);

/** Whether @a pid names a process that is running right now.
 *
 *  POSIX `kill(pid, 0)` where there is one, and `/proc` as the fallback; on a
 *  platform with neither, every recovery file is treated as stale, which errs
 *  towards offering a document back rather than towards losing it. STACK.md
 *  §1 is Linux-first and this is the one place that shows. */
bool processIsAlive(qint64 pid);

} // namespace Recovery
