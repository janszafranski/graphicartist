#pragma once

#include <QObject>
#include <QPalette>
#include <QString>

class QFileSystemWatcher;
class QTimer;

// The colour-scheme **mode**, shared with the rest of the "just a..."
// collection — `~/.local/share/justapps/theme.json`, `{"mode": "auto"|
// "light"|"dark"}`. JAN-256 decided this: Jan sets the scheme once and expects
// every window in the suite to follow, and a build that keeps its own copy of
// the setting is the one window that does not.
//
// Three things are worth knowing before changing anything here.
//
//  · **It is their file, so it is resolved their way.** The seven Python
//    applications expand `~/.local/share/justapps/theme.json` literally
//    (`THEME_SETTINGS` in `apps/draw/draw.py`) and do not consult
//    `XDG_DATA_HOME`. Resolving it through QStandardPaths would be more
//    correct in the abstract and would silently stop sharing the file on a
//    machine that moves its data root — which is the entire point of the
//    change. So this expands the same path they do.
//  · **The palette is shared too, and through a second file.** "auto" /
//    "Follow desktop" means "read the desktop's colours", and sharing the
//    *mode* did not make the two builds read the same thing for "the desktop":
//    the suite built a QPalette from `~/.local/state/caelestia/scheme.json`
//    and this build took `QGuiApplication::palette()`, which in Jan's session
//    comes from `~/.config-ii/kdeglobals` — `#0d0d0d` against `#1d2027`, both
//    matugen's output from the same wallpaper, neither wrong, not the same
//    dark (measured on JAN-256, closed by JAN-311). So the scheme file is
//    read here as well, by the same table, and put on the application:
//    `schemePath`, `schemePalette`, `applyScheme` below.
//  · **The file is the home of the setting; our `theme` preference is its
//    shadow.** `preferences.json` still carries `theme` (FORMATS §25.2), so
//    `load(write(s)) == s` is still a test and a machine with no suite
//    installed still remembers a scheme. Where the shared file exists it wins,
//    and every change that passes through the window updates both.
namespace SuiteTheme {

/** `~/.local/share/justapps/theme.json`, or `$GRAPHICARTIST_SUITE_THEME_FILE`
 *  when that is set — which is what lets the test drive this without writing
 *  the settings of whoever is running it. */
QString path();

/** The mode in the file, spelled the way the `theme` preference and `--theme`
 *  spell it: the empty string for "Follow desktop", `light` or `dark`.
 *
 *  A **null** QString means the suite has no opinion — no file, an unreadable
 *  one, or a `mode` that is none of the three. Null and empty are different
 *  answers here and the callers rely on it: empty is "follow the desktop",
 *  null is "nothing on this machine said". */
QString read();

/** `JUSTA_THEME`, the collection's own one-launch override, as a `theme`
 *  preference spelling; null when it is unset or unrecognised. */
QString envOverride();

/** Write @a pref to the file, creating the directory. A no-op returning true
 *  when the file already says that, so that a window repainting itself in the
 *  scheme it is already in does not touch a file seven other applications
 *  read. */
bool write(const QString &pref);

/** Stop following the file for the rest of this run. `--theme` and
 *  `JUSTA_THEME` both call this: a per-launch override that the next write
 *  from another application could overturn is not an override. */
void pinForThisRun();
bool isPinned();

/** The file the desktop writes its live scheme into: `$JUSTA_SCHEME_FILE`,
 *  else `$XDG_STATE_HOME/caelestia/scheme.json`, else
 *  `~/.local/state/caelestia/scheme.json`.
 *
 *  Resolved exactly as `theme_scheme_path()` in `apps/draw/draw.py` resolves
 *  it, environment variable included — the override is theirs, not a test hook
 *  of ours, and it is how a light scheme gets tried on without touching Jan's
 *  desktop settings. caelestia and matugen regenerate this file from the
 *  wallpaper, so it is the one thing on the machine that knows the polarity
 *  *and* the colours. */
QString schemePath();

/** That file as a QPalette, built role by role by the table the seven Python
 *  applications build theirs from (`THEME_ROLES` there, `kScheme[]` here) —
 *  which is what makes "Follow desktop" one answer across the collection
 *  rather than eight.
 *
 *  @a found is false, and the palette a default-constructed one, when there is
 *  no readable scheme with a window colour in it. That is the ordinary case on
 *  every machine that is not Jan's, and it is not a fault: the caller leaves
 *  `QGuiApplication::palette()` alone, which is where this build read the
 *  desktop from before JAN-311 and still does where no scheme file exists. */
QPalette schemePalette(bool *found = nullptr);

/** Put that palette on the running application, if there is one.
 *
 *  `Tokens` resolves the Desktop theme's colours from
 *  `QGuiApplication::palette()` on every lookup (Tokens.h), so this is the
 *  whole of it: there is nothing to push into the tokens, Qt announces the
 *  change with `QEvent::ApplicationPaletteChange`, and `ModernStyle` already
 *  repaints the chrome when it hears one. Setting the palette rather than only
 *  the tokens is also what keeps the two in step — anything Qt draws itself
 *  would otherwise still be wearing the platform's colours inside a window
 *  painted in the desktop's.
 *
 *  @returns true when the application is now wearing the desktop's scheme,
 *  including when it already was — a palette rebuilt from an unchanged file is
 *  a different QPalette object, and setting it would raise the palette-change
 *  event and rebuild the whole stylesheet for nothing. */
bool applyScheme();

/** Watches the shared file and says when the mode in it has moved.
 *
 *  The window needs this because the only live signal this build had before
 *  was `QEvent::ApplicationPaletteChange`, which says nothing about a *fixed*
 *  Light or Dark chosen in another application (tokens §3.9).
 *
 *  Watched as both a file and a directory, and re-watched on every wake, for
 *  the reason the suite's own `_ThemeFollower` does the same: the file is
 *  replaced by a write-to-temp-and-rename — `QSaveFile` here, `matugen` there
 *  — so the inode being watched is gone after the first change and a path
 *  watch alone would follow exactly one and then go deaf. */
class Follower : public QObject
{
    Q_OBJECT

public:
    explicit Follower(QObject *parent = nullptr);

    /** The mode this follower last saw, which is null until the file has one. */
    QString mode() const { return m_seen; }

    /** Pick @a pref: write it to the shared file and remember it, so the
     *  change coming back through the watcher is not reported as somebody
     *  else's. The suite's `_ThemeFollower.set_mode` is the same call. */
    void setMode(const QString &pref);

    /** Re-read now rather than waiting out the settle timer. The test uses it;
     *  a QFileSystemWatcher is not synchronous and a test that waited on one
     *  would be a test that sometimes waits forever. */
    void check();

signals:
    /** The file now says @a pref, and it did not before. Not emitted for a
     *  change this follower made itself, nor while the run is pinned. */
    void modeChanged(const QString &pref);

private:
    void rewatch();

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_settle = nullptr;
    QString m_seen;
};

/** Watches the desktop's scheme file and keeps the application's palette equal
 *  to it, which is `Follower` one file along.
 *
 *  Watched the same way and for the same reason — path plus directory,
 *  re-watched on every wake, 120ms settle — and here the rename is matugen's
 *  rather than ours: a new wallpaper replaces `scheme.json` by
 *  write-to-temp-and-rename, so the inode being watched is gone after the
 *  first change and a path watch alone would follow one wallpaper and then go
 *  deaf. The suite's own `_ThemeFollower._rewatch` does exactly this.
 *
 *  `QEvent::ApplicationPaletteChange` is not a substitute and is not made
 *  redundant either: it is the portal's path, the one that works on a desktop
 *  that publishes the setting and on Windows and macOS, and it is what
 *  repaints the chrome once this has set the palette. */
class SchemeFollower : public QObject
{
    Q_OBJECT

public:
    explicit SchemeFollower(QObject *parent = nullptr);

    /** Re-read now rather than waiting out the settle timer. The test uses it,
     *  for the reason `Follower::check` does. */
    void check();

private:
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_settle = nullptr;
};

} // namespace SuiteTheme
