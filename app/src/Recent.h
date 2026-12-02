#pragma once

#include <QString>
#include <QStringList>

// File ▸ Open Recent ▸, and the Startup Assistant's recent list.
//
// A list of paths in AppConfigLocation/recents.json, newest first. Kept apart
// from Prefs for one reason: a preference is a *decision* a person made and
// this is a side effect of working, so mixing them would mean rewriting the
// preferences file every time a document is opened — and a corrupt write would
// then take the units, the theme and the autosave interval with it.
//
// Only `.jai` goes in. The suite's Python applications keep a shared
// `~/.local/share/justapps/recents.json` of SVGs, and this deliberately does
// not read it: those files are ones we can *import*, not reopen, so offering
// them under "Open Recent" would promise something File ▸ Open cannot do.
namespace Recent {

/** AppConfigLocation/recents.json, or `$GRAPHICSARTIST_CONFIG_DIR/recents.json`
 *  when that is set — the same override Prefs::path() takes, so a test and a
 *  side-by-side build get their own. */
QString path();

/** The list in @a file, newest first.
 *
 *  Paths that no longer exist are dropped on the way out rather than on the
 *  way in: a document on a USB stick or an unmounted share is not gone, and
 *  pruning it when the list is *written* would lose it for good the first time
 *  the application ran without the drive attached. */
QStringList load(const QString &file);

/** Put @a document at the top of the list in @a file, removing any earlier
 *  mention of it, and keep at most @a limit entries.
 *
 *  @a limit is Prefs::Settings::recentLimit; 0 switches the list off, and then
 *  this empties the file rather than quietly keeping what was already in it.
 *
 *  @returns false when the file could not be written, which is not an error
 *  worth stopping anybody for. */
bool note(const QString &document, const QString &file, int limit);

/** Forget everything in @a file. */
bool clear(const QString &file);

} // namespace Recent
