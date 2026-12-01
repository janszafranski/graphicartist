#pragma once

#include "doc/Doc.h"
#include "geom/Geom.h"

#include <QString>

// Application preferences — docs/FORMATS.md §25, UI-SPEC §13.2.
//
// Deliberately *not* document state. The rule the whole thing is built on:
// a drawing you send someone must look the same on their machine as on yours,
// so nothing that changes how a document *renders or exports* lives here. What
// lives here is what a person wants this installation of the application to do
// — which units a new drawing starts in, how often to autosave, how much undo
// history to keep.
//
// The units, the grid and the snapping flags are the interesting case. They are
// saved per document (FORMATS §4), so preferences hold the values a **new**
// document starts with and never reach into one that is already open. Opening
// a file from someone whose ruler is in inches does not reset your units, and
// changing your units here does not silently rewrite their drawing.
//
// Stored through QSettings, so the location is the platform's own.
namespace Prefs {

struct Settings
{
    // --- Units: what File ▸ New starts a document in ---
    Geom::Unit units = Geom::Unit::Mm;

    // --- Snapping and the grid: a new document's own defaults ---
    Doc::Snap snap;
    Doc::Grid grid;

    // --- Autosave (FORMATS §26) ---
    bool autosave = true;
    int autosaveMinutes = 5;
    /** Whether to offer the recovered document again next time if the user
     *  declines it once. Off means "ask me once"; the file is dropped. */
    bool keepDeclinedRecovery = false;

    // --- Tablet ---
    // Stored and read back, and nothing consumes them yet: no drawing tool has
    // a variable-width stroke to apply pressure to until §D's brush engine
    // lands. The page says so rather than offering knobs that do nothing in
    // silence.
    bool tabletPressure = true;
    bool tabletTilt = false;
    int tabletMinWidth = 10; // percent of the nominal width at the lightest touch

    // --- Performance ---
    /** How many edits the undo stack keeps. Snapshot undo costs edits ×
     *  document size (FORMATS §10), so this is the one number that trades
     *  memory for history, and it is the user's to make. */
    int undoLimit = 200;
    bool antialias = true;
    /** Skip objects whose bounds fall outside what is being painted
     *  (FORMATS §27). On by default; the switch exists because turning it off
     *  is how you find out whether a missing object is a culling bug. */
    bool cullOffscreen = true;
    /** Megabytes of decoded picture pixels to keep. */
    int imageCacheMb = 128;

    bool operator==(const Settings &o) const;
    bool operator!=(const Settings &o) const { return !(*this == o); }
};

/** The current settings. Loaded on first use. */
const Settings &get();

/** Replace them, write them through to QSettings, and tell the application.
 *  Everything that reacts to a preference reads it through get(), so the only
 *  thing a caller has to do is call this. */
void set(const Settings &s);

/** Forget the stored values and start from the defaults — the dialog's Reset.
 *  Does not write; call set() to keep it. */
Settings defaults();

/** Point the store somewhere else, for the tests: a settings file nobody's
 *  real preferences live in. Empty restores the platform default. */
void useFile(const QString &path);

/** A new document with the preferences applied — File ▸ New's starting point.
 *  Document::blank() stays as it is, because a blank document has to mean one
 *  fixed thing to the file format and to every test. */
Doc::Document newDocument();

} // namespace Prefs
