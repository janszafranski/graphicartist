#pragma once

#include "doc/Doc.h"

#include <QString>
#include <QStringList>

// Serif DrawPlus drawings — `.dpp`, `.dpa`, `.dpx`: docs/FORMATS.md §32.
//
// **Nothing in here parses a DrawPlus file.** docs/CLEAN-ROOM.md forbids
// reading Serif's own formats by working them out, and names the route that is
// allowed instead: convert the drawing to SVG with something that already
// reads it, and import that. `just a DRAWcreator` — `serif/drawplus.py` and
// `serif/drawplusole2.py` in the serif-linux repository — is that something.
// It reads both tiers of `.dpp`, which matters because they share nothing but
// the extension: X3-or-later is a ZIP of SerifXML, and the two drawings Jan
// made in November 2001 are MS-CFB compound files (JAN-100, JAN-105).
//
// So this is a converter driver, not a reader: run `drawcreator --export`, read
// the SVGs it writes with Svg::read, and staple them into one document, one
// page per page. What just a... GRAPHICartist knows about DrawPlus is therefore
// three extensions and one command line, and the format knowledge stays in the
// one repository that is allowed to have it.
//
// The `.dpp` is never written to — not by DRAWcreator, which says so itself,
// and not by us: MainWindow::openFile deliberately loads a converted drawing
// with **no path**, so the first Save asks where to put it and the archive
// copy is left exactly as it was.
namespace DrawPlus {

/** Whether @a path's extension is one `application/x-serif-drawplus` claims —
 *  the three globs serif-linux's `drawcreator.xml` declares for the type.
 *
 *  By extension and not by content, which is the same answer the MIME database
 *  gives and for the same reason: the one signature an X3 `.dpp` carries for
 *  certain is ZIP's own "PK\003\004", and a `.jai` is a ZIP too. */
bool isDrawPlus(const QString &path);

/** The `drawcreator` executable, or an empty string when there is none.
 *
 *  `$GRAPHICARTIST_DRAWCREATOR` is the whole answer when it is set — an
 *  install that is not on PATH, and what the tests point at a stub with. Set
 *  to something that is not executable it means "no converter", rather than
 *  falling through to one nobody asked for. */
QString converter();

/** Convert @a path and read the result into @a out: one document page per
 *  drawing page, in order.
 *
 *  @a warnings carries what the converter said it could not do — a pre-X3
 *  drawing has objects whose geometry is not in the file at all, and a page
 *  that arrives three objects short should say so rather than look complete.
 *
 *  @returns false with @a error set and @a out untouched. Every failure names
 *  what went wrong, including the one where DRAWcreator is not installed:
 *  "could not open" over an empty window is what this whole file exists to
 *  stop happening (JAN-272). */
bool load(const QString &path, Doc::Document *out, QString *error,
          QStringList *warnings = nullptr);

} // namespace DrawPlus
