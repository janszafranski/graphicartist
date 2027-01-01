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

    /** How many files File ▸ Open Recent remembers. 0 switches the list off
     *  and empties the file it is kept in (see Recent.h). */
    int recentLimit = 10;

    /** Show the Startup Assistant when the application opens (UI-SPEC §3's
     *  File ▸ Start Screen…).
     *
     *  On by default, which is only defensible because dismissing the
     *  Assistant leaves a blank page and a usable window. The dialog's own
     *  `Don't show this at startup` box writes this on **both** outcomes —
     *  ticking it and then dismissing the dialog is precisely how someone says
     *  "not again", so an accept-only write would ignore the clearest case. */
    bool showStartScreen = true;

    /** Reopen the last session's document when the application opens, instead
     *  of the Startup Assistant (g. 16, UI-SPEC §3, FORMATS §33).
     *
     *  The guide offers this two ways — "on an ad hoc basis when you open
     *  DrawPlus, or choose to always restore the last session by default" —
     *  and this is the second. The first is File ▸ Restore Last Session, which
     *  does not consult this preference: asking for the session is asking for
     *  it, whatever the default is.
     *
     *  **It wins over showStartScreen**, because the guide's own wording is
     *  "*instead of* launching the Startup Assistant". Two settings rather
     *  than one three-way enum, because they answer different questions — one
     *  is "do I want the Assistant", the other "do I want my work back" — and
     *  because a person who turns restoring off should get the Assistant they
     *  had before rather than whatever a third state decided for them. Off by
     *  default: a first run has no session, and opening a document nobody
     *  asked for is a worse first impression than a blank page. */
    bool restoreLastSession = false;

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

    /** The **calibration**: the raw range this stylus actually reports, 0..1.
     *
     *  A tablet does not hand out the whole range. A worn nib bottoms out at
     *  0.15 before it registers at all and a light spring tops out around 0.7
     *  however hard it is pressed, and the application cannot know which
     *  without being told — so until this pass, `pressureGamma` was the only
     *  thing anyone could reach for, and it is the wrong tool: it bends the
     *  response, where what a stylus with no top end needs is the **ends moved
     *  in**. With the ceiling at 0.7 a hardest press is a hardest press again
     *  and the gamma goes back to being about taste.
     *
     *  Identity by default — floor 0, ceiling 1 — so a device that does report
     *  the whole range is calibrated correctly by having never been
     *  calibrated, and `calibrate()` is an exact no-op on every drawing made
     *  before this existed. Clamped to [0, 1] each, and a ceiling that does not
     *  clear the floor by at least 0.05 is widened rather than inverted: a
     *  calibration that mapped every pressure onto one number would be a pen
     *  that had stopped responding, which is not something a settings file
     *  should be able to ask for. */
    qreal pressureFloor = 0.0;
    qreal pressureCeiling = 1.0;

    /** §G's Pressure panel Tilt toggle: whether the pen's lean away from
     *  vertical widens the stroke on top of what pressure does.
     *
     *  Off by default, and that is not timidity. Tilt is reported by far fewer
     *  devices than pressure is, and a stylus that reports a constant tilt —
     *  which several do — would silently scale every stroke by a factor the
     *  user never asked for. So it is a toggle in the panel that owns it,
     *  rather than an always-on input. */
    bool tilt = false;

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

    /** Glass (JAN-1137; docs/DESIGN-TOKENS.md §3.12): a see-through main
     *  window the desktop frosts. **Off by default**, and off in the code; it
     *  is switched on for one computer at installation (`--glass on`) or by
     *  the Glass switch. `GRAPHICARTIST_GLASS=1`/`0` overrides it for one run
     *  without touching this (`Glass.h`). */
    bool glass = false;

    /** What the desktop last said about glass (JAN-1156): whether it frosts the
     *  main window, whether it frosts its pop-ups too, and how solid a pop-up's
     *  pixels must be for it to (`popups_ignorealpha`). Not a choice anyone
     *  makes — `MainWindow` keeps the desktop's answer here so the next start
     *  can wear glass from its first frame (`Glass::FrostWatch::presume`). The
     *  desktop is still asked every start, and its answer replaces this. */
    bool glassDesktopFrosts = false;
    bool glassDesktopFrostsPopups = false;
    qreal glassPopupFloor = 1.0;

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

/** @a raw, as the device reported it, mapped onto the full 0..1 range through
 *  `pressureFloor` and `pressureCeiling` — the Tablet page's calibration.
 *
 *  Applied where the device is read (`CanvasView::tabletEvent`) and not inside
 *  widthFactor() below, which is the decision worth stating: everything
 *  downstream of the stylus — the stroke's mean, the width, the hint that says
 *  what pressure the stroke was drawn at — then talks about **calibrated**
 *  pressure and only one function in the build knows what a raw reading is. A
 *  test or a tablet page that supplies a 0..1 figure of its own therefore does
 *  not get it calibrated twice.
 *
 *  Exactly `raw` for the default range, so this is a no-op until somebody
 *  calibrates. */
qreal calibrate(const Settings &s, qreal raw);

/** @a pressure (0..1, already calibrated) mapped through the gamma and the
 *  range to a width multiplier. Exactly 1.0 when pressure is off, so the
 *  caller never has to ask whether it is. */
qreal widthFactor(const Settings &s, qreal pressure);

/** The width multiplier @a tilt gives — 0 for an upright pen, 1 for one laid
 *  right over. Exactly 1.0 when `tilt` is off, like `widthFactor`, so the
 *  caller never has to ask whether it is.
 *
 *  A flat nib covers more paper than an upright one, so this only ever widens:
 *  up to half again at full lean. It multiplies `widthFactor` rather than
 *  replacing it, because pressure and tilt are two different things the hand
 *  does and a pen can do both at once. */
qreal tiltFactor(const Settings &s, qreal tilt);

} // namespace Prefs
