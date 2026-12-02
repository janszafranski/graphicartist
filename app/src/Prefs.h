#pragma once

#include "doc/Doc.h"
#include "geom/Geom.h"

#include <QString>
#include <QStringList>

// Application preferences — docs/FORMATS.md §25.
//
// These are *ours*. The user guide has nothing to say about a preferences
// dialog, an autosave interval or a UI scale, so unlike §§A–J there is no
// parity to hold to and every default below is a decision rather than a
// measurement. FORMATS §25 writes down which.
//
// Two rules the rest of the application depends on:
//
//  · **A preference is not document state.** The units, the grid and the
//    snapping flags live in the *document*, because a drawing you send someone
//    has to arrive measured the way you drew it. What is kept here is the
//    default a *new* document starts from. Changing the preference therefore
//    never reaches into a document that is already open, which is the bug this
//    separation exists to prevent.
//  · **Settings round-trip through text.** load(write(s)) == s is a test, not
//    an aspiration, so a preference that gains a field and forgets its
//    serialisation fails the build rather than silently resetting itself.
namespace Prefs {

/** What the canvas does with a stroke's pressure. The document model carries
 *  one width per path (Doc::Stroke::width), so pressure varies the width of
 *  each stroke rather than the width *along* one — see FORMATS §25.5. */
enum class Pressure { Ignore, PerStroke };

struct Settings
{
    // ------------------------------------------------------------ general ---

    /** The unit a *new* document is created in. An open document keeps its
     *  own (see the note above). */
    Geom::Unit units = Geom::Unit::Mm;

    /** "light", "dark", or empty for whatever the desktop asks for. */
    QString theme;

    /** How many files File ▸ Open Recent remembers. */
    int recentLimit = 10;

    // ----------------------------------------------------------- autosave ---

    bool autosave = true;

    /** Minutes between autosaves. Clamped to [1, 60] on load: a corrupt or
     *  hand-edited 0 would otherwise spin the timer. */
    int autosaveMinutes = 5;

    // ----------------------------------------------------------- snapping ---
    // Defaults for a new document, mirroring Doc::Snap.

    Doc::Snap snap;

    // ------------------------------------------------------------- tablet ---

    Pressure pressure = Pressure::PerStroke;

    /** Pressure is raised to this power before it is used, so a value below 1
     *  makes a light touch count for more and above 1 makes it count for less.
     *  Clamped to [0.2, 5]. */
    qreal pressureGamma = 1.0;

    /** The width multiplier a stroke gets at full pressure; at no pressure it
     *  gets the reciprocal. 1 means pressure changes nothing. Clamped to
     *  [1, 8]. */
    qreal pressureRange = 3.0;

    // -------------------------------------------------------- performance ---

    /** Undo entries kept. Each is a whole-document snapshot (FORMATS §10), so
     *  this is a memory budget rather than a preference about history.
     *  Clamped to [10, 1000]. */
    int undoLimit = 200;

    /** Skip objects that fall outside what is being painted (FORMATS §26).
     *  A preference only so that a rendering bug can be told apart from a
     *  culling bug without a rebuild; on is the only sensible setting. */
    bool cullOffscreen = true;

    // ------------------------------------------------------ accessibility ---

    /** Every metric and font size in Tokens is multiplied by this, so the
     *  whole window scales rather than the text growing inside fixed boxes.
     *  Clamped to [0.75, 2.0]. */
    qreal uiScale = 1.0;

    /** Drop the accent tone from the icon set, so every icon is drawn in the
     *  base tone alone (docs/ICONS.md §3). Icons are two-tone, and a two-tone
     *  icon whose *meaning* lives in the accent is unreadable to someone who
     *  cannot tell the two tones apart — so ICONS.md rule 6 requires the base
     *  tone to carry the silhouette on its own, and this is the switch that
     *  takes it at its word. tools/lint-icons.mjs fails an icon with no base
     *  tone at all, which is the one way this could leave a blank button. */
    bool highContrast = false;

    bool operator==(const Settings &o) const;
    bool operator!=(const Settings &o) const { return !(*this == o); }
};

/** The file preferences are kept in: AppConfigLocation/preferences.json.
 *  Overridable with GRAPHICARTIST_CONFIG_DIR, which is what lets the test run
 *  against a temporary directory instead of the real user's settings. */
QString path();

/** Settings as the JSON text that goes in that file. */
QByteArray write(const Settings &s);

/** Parse @a json. Anything missing keeps its default and anything out of range
 *  is clamped, so a half-written or hand-edited file degrades to the defaults
 *  it cannot read rather than refusing to start. Names what it had to fix in
 *  @a fixed, which the dialog reports. */
Settings read(const QByteArray &json, QStringList *fixed = nullptr);

/** Read @a file, or the defaults when it does not exist. */
Settings load(const QString &file, QStringList *fixed = nullptr);

/** Write @a s to @a file, creating the directory. */
bool save(const Settings &s, const QString &file);

/** The process-wide settings. Loaded once at start-up by main(). */
const Settings &current();
void setCurrent(const Settings &s);

/** @a pressure (0..1) mapped through the gamma and the range to a width
 *  multiplier. Exactly 1.0 when pressure is off, so the caller never has to
 *  ask whether it is. */
qreal widthFactor(const Settings &s, qreal pressure);

} // namespace Prefs
