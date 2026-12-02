#pragma once

#include <QString>

// The directories QStandardPaths names after the application, carried across a
// rename of the application.
//
// App::kNameAscii is both what the title bar says and — through
// QApplication's application and organisation name — the name of the
// directory holding preferences.json, recents.json and the recovery
// snapshots. So a correction to the product name silently moves a person's
// settings out from under them: the application comes up factory-fresh, with
// the recent list empty and an unrecovered crash snapshot left in a directory
// nothing will look in again. Nothing is lost, but nothing is found either,
// which is the worse failure of the two because it looks like working.
//
// The product name picked up a letter it does not have for part of
// 2026-12-02, and lost it again when Jan called that a typo, so a build from
// either half of that day wrote its settings under a name no later build
// resolves. This is the answer to it: the directory moves with the name, once,
// on the first run of a build that carries the current one.
// The superseded spelling itself is written down in Migrate.cpp and nowhere
// else, which is the only place the name check permits it.
namespace Migrate {

/** Move the directories of the superseded spelling onto the current ones.
 *
 *  Called once at startup, after QApplication has been given the application
 *  and organisation names QStandardPaths resolves against. Does nothing when
 *  there is nothing to move, which is every run but the first. */
void legacyDirectories();

/** Move @a legacy to @a current, and report whether it did.
 *
 *  Separate from legacyDirectories() so the rules can be tested without a
 *  test being able to reach the real user's settings. Those rules:
 *
 *   · @a current must not exist. A directory under the new name means
 *     settings have already been written there, and merging two sets of
 *     preferences is worse than leaving the old copy untouched for whoever
 *     wants to go and look at it.
 *   · @a legacy must be a directory. A stray file of that name is not ours.
 *   · The move is a rename, so it is atomic and cannot half-copy. A rename
 *     across filesystems fails rather than falling back to a copy: both paths
 *     are siblings under the same root, so it cannot arise, and a silent
 *     duplicate of a settings directory could. */
bool moveDirectory(const QString &legacy, const QString &current);

} // namespace Migrate
