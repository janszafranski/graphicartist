#pragma once

#include <QObject>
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
//  · **The mode is shared; the palette is not.** "auto" / "Follow desktop"
//    means "read the desktop's colours", and the two builds do not read the
//    same thing for "the desktop": the suite builds a QPalette from
//    `~/.local/state/caelestia/scheme.json`, and this build takes
//    `QGuiApplication::palette()`. Both are matugen's output from the same
//    wallpaper and both are dark, but they are not the same colours — JAN-256
//    measured `#0d0d0d` against `#1d2027`. Sharing the mode does not close
//    that; see `docs/DESIGN-TOKENS.md` §3.9.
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

} // namespace SuiteTheme
