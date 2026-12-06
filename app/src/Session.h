#pragma once

#include <QString>
#include <QStringList>

// Restore Last Session — the user guide's g. 16, and docs/FORMATS.md §33.
//
// "Instead of launching the Startup Assistant, DrawPlus can restore your last
// session. This option opens the file you most recently saved. You can do this
// on an ad hoc basis when you open DrawPlus, or choose to always restore the
// last session by default."
//
// Three things it is not, each of which already exists and is a different
// promise:
//
//  · **Not a workspace** (`Workspace.h`, UI-SPEC §11.5). A workspace is the
//    shape of the *chrome* and comes back at launch unconditionally. This is
//    the list of *documents*, and comes back only when it is asked for.
//  · **Not the recent list** (`Recent.h`). The recent list is everything you
//    have opened, newest first, and nothing is ever removed from it by
//    closing a document. A session is what was open *at the end*, which is
//    why File ▸ Close takes a document out of it and File ▸ Exit does not.
//    That is the guide's own note: "remember to close the DrawPlus program at
//    the end of your session (as opposed to closing individual drawings)".
//  · **Not recovery** (`io/Recovery.h`). A snapshot left behind means a crash
//    and offers back work that was never saved. This holds paths to files that
//    *were* saved, and opening one is an ordinary open.
//
// It is written every time the set of open documents changes rather than at
// exit, because a session written only on the way out is a session lost to the
// one thing nobody controls.
namespace Session {

/** AppConfigLocation/session.json, or `$GRAPHICARTIST_CONFIG_DIR/
 *  session.json` when that is set — the same override Prefs::path() takes, so
 *  a test and a side-by-side build get their own. */
QString path();

struct File
{
    /** The documents that were open, **most recently touched first**. "The
     *  file you most recently saved" is therefore `documents.first()`, which
     *  is what the single-document form of this feature restores. */
    QStringList documents;

    bool operator==(const File &o) const { return documents == o.documents; }
    bool operator!=(const File &o) const { return !(*this == o); }
};

/** Everything in @a file. A missing or unreadable file is not an error — it is
 *  a first run, and there is nothing to restore. Paths that no longer exist
 *  are dropped on the way out, never on the way in: a document on a share that
 *  is not mounted today is not gone, and pruning it on *write* would lose it
 *  for good the first time the application ran without the share. */
File load(const QString &file);
bool save(const File &f, const QString &file);

/** Put @a document at the top of the session in @a file. Called when a
 *  document is opened and when one is saved — the two moments at which a path
 *  becomes the thing you were last working on. */
bool note(const QString &document, const QString &file);

/** Take @a document out of the session in @a file — File ▸ Close, and nothing
 *  else. Exiting deliberately leaves the list alone, because the list *is*
 *  what exiting is supposed to leave behind. */
bool forget(const QString &document, const QString &file);

} // namespace Session
