#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QVector>

// §10.3's **Double** line style — two parallel strokes with a gap between them,
// which is the fifth of the guide's five base styles: "No line, Solid, Dash,
// Double, and Calligraphic styles can be applied to freeform lines, and outlines
// of shapes, images and artistic text alike" (g. 98). docs/FORMATS.md §30.11.
//
// **Why it is not in Brushes.** The other three open line styles — Calligraphic,
// Edge Effect, Brush Stroke — turned out to be one mechanism with three names,
// because each of them is *one* stroke drawn with a shaped nib (§30.7). Double
// is two strokes, and no nib makes two of anything. So it is its own geometry,
// and this is the only file that knows it.
//
// **Two strokes, built as one region.** The pair is the set of points whose
// distance from the spine falls between half the gap and half the gap plus the
// width — which is exactly one stroker pass at `gap + 2·width` with another at
// `gap` taken back out of it. That identity is the whole implementation, and it
// is worth stating why it was preferred to offsetting the curve by ±gap/2 and
// stroking each result: offsetting a *closed* outline — a rectangle, an
// ellipse, a glyph — folds on itself at every concave corner, and an offsetter
// that handles those is a boolean operation with extra steps. Qt's stroker
// already handles them, so the two passes are both shorter and exact.
//
// The inner pass comes out by being added **reversed** under a winding rule
// rather than by `QPainterPath::subtracted`, which is a correctness choice and
// not a micro-optimisation: `subtracted()` hands back an even-odd path, and
// `Svg.cpp` writes `fill-rule: nonzero` for stroke ink, so an even-odd pair
// would export with its gap closed up. `Doubles.cpp` has the long version.
//
// The ink that comes out is a filled path, like a brush's and a pressure
// profile's and for the same reasons (§30.1): one object an SVG, an EPS and a
// PDF can each say once, that hit-testing can ask `contains()` of, and that a
// gradient or a transparency ramp applies across as a whole.
namespace Doubles {

/** One entry of the guide's "double line options" (g. 99) — the drop-down the
 *  Line panel's `Style variations` becomes when Double is the style.
 *
 *  **The guide names no options**, only that there are some, so this list is
 *  ours — the same footing the brush library and the pressure profiles are on,
 *  and stated here rather than left implicit. What the guide gives is the shape
 *  of the feature: a drop-down of variations beside the style that has them.
 *
 *  `gap` is in multiples of the line width, as `Dashes::Preset::pattern` is. */
struct Preset
{
    QString name;
    qreal gap;
};

/** Every option, in the order the drop-down shows them. */
const QVector<Preset> &presets();

/** The option the drop-down should show for @a gap: the one that matches, or
 *  failing that the nearest.
 *
 *  Nearest and not "none", because `gap` is a length and not an index — a file
 *  may carry a gap this build has no preset for (an older table, a wider one,
 *  a hand-edited `.jai`), and a drop-down that showed nothing for it would read
 *  as "this stroke is not a double line" about a stroke that plainly is. */
int indexOf(qreal gap);

/** The gap the Double button applies when nothing has chosen otherwise — the
 *  gap of `presets().at(defaultPreset())`, one line width. */
int defaultPreset();

/** Whether @a s is a double line at all. The gap is the whole flag: 0 is a
 *  single stroke, which is what every other style leaves behind.
 *
 *  Says nothing about `brush` or `profile`. Precedence between the inks is the
 *  renderer's to decide and `Scene::strokeInk` decides it, so that one function
 *  answers "what ink does this stroke lay down" and this one answers only the
 *  question it is named for. */
bool isDouble(const Doc::Stroke &s);

/** The furthest the pair reaches from the spine — half the gap plus a whole
 *  width, which is the *outer* edge of the outer stroke and not its centre.
 *  `paintedBounds` and the hit test both measure this, the same way they
 *  measure a brush's reach (FORMATS §30.4). 0 for a single stroke. */
qreal reachFor(const Doc::Stroke &s, qreal width);

/** The ink the pair lays down along @a spine, at @a width per stroke, as one
 *  path with a winding fill rule. Empty when @a s is not a double line.
 *
 *  @a width is passed rather than read off @a s because the two callers resolve
 *  `Hairline` differently and both are right to: a pen hairline is one *device*
 *  pixel (`Scene::penFor` makes it cosmetic), while a derived node has no pen
 *  and `Measure::ribbon` builds it as the thinnest length that still prints.
 *
 *  The ends are butted — flat, square to the spine — whatever `s.cap` says. A
 *  double line's ends are the ends of a *pair*, and the cap radio aims the pen;
 *  `Measure::ribbon` already takes the same position for the same reason, and a
 *  round cap applied to the region rather than to each stroke would turn the
 *  two ends into one U-turn. `s.join` and `s.mitre` *are* honoured: a corner is
 *  a corner on both strokes at once. */
QPainterPath outline(const QPainterPath &spine, const Doc::Stroke &s, qreal width);

/** The same for @a n's own stroke, resolving `Hairline` the pen's way. Empty
 *  for a stroke that is not a double line and for one with no paint — a line
 *  style cannot draw what `No line` has taken away. */
QPainterPath outlineFor(const Doc::Node &n, const QPainterPath &spine);

} // namespace Doubles
