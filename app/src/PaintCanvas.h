#pragma once

#include <QString>

// `File ▸ Edit in PAINTcanvas…` — UI-SPEC §3.
//
// Where the drawing goes when it leaves for a raster editor, and nothing else.
// **One-way**, which is the whole shape of the feature: the Python DRAWmaster
// this application replaces says it in its own docstring — "a vector drawing
// can't re-absorb an edited bitmap" — so there is no courier file, no watch on
// the PNG, no write-back and no undo entry. Two things get resolved here and
// `MainWindow::editInPaintCanvas()` does the rest.
//
// Deliberately **not** a sibling-app table. `draw.py` resolves one command by
// name and so does this; the collection's launcher is the thing that knows
// about seven applications, and a table here would be a second copy of it that
// can disagree.
namespace PaintCanvas {

/** The `paint` executable, or an empty string when there is none.
 *
 *  Resolved the way DrawPlus::converter() resolves `drawcreator`, for the same
 *  reasons: `$GRAPHICARTIST_PAINTCANVAS` is the whole answer when it is set —
 *  an install that is not on PATH, and what the test points at a stub with —
 *  and set to something that is not executable it means "not installed" rather
 *  than falling through to a program nobody named. Otherwise the PATH, then
 *  `~/.local/bin/paint`, which is where `install.sh` in the collection puts
 *  it. */
QString command();

/** `~/Pictures/just a...`, created on demand, or an empty string when it
 *  cannot be made.
 *
 *  The collection's own shared pictures folder (`_just_dir('pics')` in
 *  `draw.py`), expanded literally rather than through QStandardPaths for
 *  SuiteTheme's reason: the seven Python applications expand it that way, and
 *  a drawing exported to a different folder from the one PAINTcanvas opens on
 *  is not shared with anything.
 *
 *  `$GRAPHICARTIST_PICTURES_DIR` overrides it — the same kind of override
 *  Prefs::path() takes, so a test and a side-by-side build do not write into
 *  the real folder. */
QString picturesDir();

} // namespace PaintCanvas
