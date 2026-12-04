#pragma once

#include <QSize>
#include <QString>
#include <QStringList>

// `--export` — a *document* out to one file, with no window: FORMATS §23.8.
//
// §23's writer already decides the area, the resolution and the scene walk, and
// §4 and §5 already read `.jai` and SVG. This is only the join between them,
// kept out of main.cpp so the suite can call it: a command-line export whose
// behaviour is only reachable by starting a process is a command-line export
// nothing checks.
//
// It exists because something that is not this application needs to render a
// `.jai` — `just a... PAGEdesigner` places one as a linked picture (JAN-207),
// and the alternative was a second copy of this renderer living in that
// codebase. Both projects' STACK.md say the same thing instead: one parser, one
// renderer, called as a helper process.
//
// Deliberately not `--screenshot`, which grabs the *window* — chrome, docks and
// all, at whatever size the window happens to be.
namespace ExportCommand {

struct Request
{
    /** The document to read. `.jai`, or an SVG. */
    QString input;
    /** Where to write it. The suffix chooses the format, and an absent or
     *  unknown one is refused rather than guessed — see run(). */
    QString output;
    /** Raster formats only; 96 is 1:1 with document pixels (§23.3). 0 means
     *  "not asked for", which is how a dpi given for a vector format can be
     *  told from the default and said out loud. */
    qreal dpi = 0;
    /** 1-based. 0 means the page the document was saved on. */
    int page = 0;
    /** Written where the format has an alpha channel, and warned about where it
     *  has not (§23.4). */
    bool transparent = false;
};

struct Outcome
{
    /** 0 written; 2 the request or the input could not be read; 3 the output
     *  could not be written. Two failure codes rather than one because the
     *  caller can act on the difference: "the file you gave me is not a
     *  drawing" is the user's problem and "I could not write that" is not. */
    int exitCode = 2;
    /** One line for stderr when exitCode is not 0, and it names the file it is
     *  about — the caller is reporting on a file it chose, not one it is
     *  looking at. */
    QString error;
    /** For stderr whether or not it worked: a format that cannot carry what the
     *  drawing contains has still written a file (§23.4). */
    QStringList warnings;
    /** Of the file written; for a vector format, the page in document pixels. */
    QSize pixelSize;
    /** Whether the file written carries curves rather than pixels, so a caller
     *  printing pixelSize can say which of the two it is. */
    bool vector = false;

    bool ok() const { return exitCode == 0; }
};

/** Reads @a r.input, writes @a r.output, and touches no window. Every way this
 *  can be asked for something impossible — no file, a suffix that is not a
 *  format, a dpi or a page outside the dialog's own range — comes back as a
 *  named error rather than a file that is not what it claims. */
Outcome run(const Request &r);

} // namespace ExportCommand
