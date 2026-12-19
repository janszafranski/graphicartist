#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QString>
#include <QVector>

// §7.12's Shape Builder — the geometry half.
//
// The tool is one idea used twice. Two outlines that cross divide the page into
// *regions*, and every gesture the tool has either welds regions together or
// takes one apart:
//
//   * the **drag**, from the object under the press to the object under the
//     release, combines the two — Add welds them into one region, Subtract
//     takes the upper one out of the lower (g. 76);
//   * the **click**, on one object, cuts it along the outlines crossing it, so
//     the regions a reader can already see become real objects. That is the
//     tutorial's second half: one click over the part of a fin that sticks out
//     past the body, and the fin is two shapes on the Layers tab.
//
// Both ends come back through `regions()`, which is the only part of this that
// is not a one-line call to Qt's clipper. A boolean result is a path of several
// subpaths, and splitting it on subpaths alone would turn a ring's hole into a
// filled disc — so an outline that another outline encloses stays with it, and
// what comes out is one path per *region* rather than one per outline.
namespace ShapeBuild {

/** §7.12 #1. `Alt` inverts whichever is current, for one gesture (g. 76). */
enum class Mode { Add, Subtract };

/** §7.12 #2: one object holding every region, or one object per region. */
enum class Result { Single, Separate };

/** §7.12 #3: whose fill and line the result wears. `CurrentDefaults` is the
 *  row's own two swatches, #6 and #7. */
enum class StyleFrom { Topmost, Bottommost, CurrentDefaults };

QString modeName(Mode m);
bool modeFromName(const QString &name, Mode *out);
QString resultName(Result r);
bool resultFromName(const QString &name, Result *out);
QString styleName(StyleFrom s);
bool styleFromName(const QString &name, StyleFrom *out);

/** The row's settings: what the *next* gesture will make. Held by the canvas
 *  the way the Flood tool's are, and for the same reason — a shape the tool has
 *  already built is an ordinary object from the moment it exists, so none of
 *  this is stored in the document. */
struct Options
{
    Mode mode = Mode::Add;                // #1
    Result result = Result::Single;       // #2
    StyleFrom style = StyleFrom::Topmost; // #3
    bool keepOriginals = false;           // #4
    bool cleanResult = true;              // #5

    /** #6's Line Colour and #7's Fill, read only when `style` is
     *  `CurrentDefaults`. The caller holds the current swatches — these are a
     *  copy taken when the gesture runs, not a second place to set them. */
    Doc::Paint fill;
    Doc::Stroke stroke;
};

/** @a bottom and @a top combined, both in world space and named by their place
 *  in the stack rather than by which end of the drag they were: Subtract takes
 *  the upper region out of the lower one, so the gesture's direction decides
 *  nothing and `Alt` can invert the mode mid-drag. */
QPainterPath combine(const QPainterPath &bottom, const QPainterPath &top, Mode mode);

/** @a path's disjoint regions: each outermost outline together with every
 *  outline it encloses, so a ring arrives as one region with a hole in it and
 *  not as a ring and a disc. One entry — @a path itself — when it is a single
 *  outline, which is the common case and costs no clipping. */
QVector<QPainterPath> regions(const QPainterPath &path);

/** @a path as document commands. @a clean is #5: the clipper emits a run of
 *  collinear anchors wherever it cut an outline, and dropping them within half
 *  a document pixel is invisible on the page and is the difference between a
 *  shape a person can node-edit and one they cannot. */
QVector<Doc::PathCmd> toCmds(const QPainterPath &path, bool clean);

} // namespace ShapeBuild
