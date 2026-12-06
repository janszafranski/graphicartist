#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QStringList>
#include <QVector>

// Pressure profiles — FEATURE-PARITY §C's "pressure-profiled strokes" and the
// Pressure Profile `drop` that UI-SPEC gives the Pencil (§7.4 #2), the Brush
// (§7.16 #6) and the Line panel (§10.3). docs/FORMATS.md §35.
//
// A profile is a **width along the stroke**: the guide's Pressure tab "can
// simulate pressure sensitivity when using your mouse", and what that buys is
// "realistic lines of varying width" (g. 27, g. 59). The curve is the whole
// definition, and `Doc::Stroke::profile` names one — a name and not a copy, for
// the same reason a brush is a name (FORMATS §30.1): editing a profile has to
// change every stroke that points at it.
//
// **The guide names no profiles**, so this library is ours, exactly as the
// brushes and the stencils are. What the guide gives is the shape of the
// feature — a drop-down of presets, a chart you can drag, and a stroke that
// adopts the chosen one — not a list to match.
//
// `PressureDef` lives here rather than in Doc.h, unlike `Doc::BrushDef`,
// because a document does not carry profiles: a stroke carries a name and the
// name resolves out of this library. My Profiles — the panel's Save, and the
// `profiles` field in the file that would need — belongs with the Pressure
// panel in §G and is deliberately not anticipated here.
namespace Pressure {

struct Def
{
    QString name;
    /** The curve, as width multipliers evenly spaced along the stroke and read
     *  by linear interpolation between them. Two entries or more.
     *
     *  Samples rather than a formula because the panel's chart is draggable
     *  (UI-SPEC §10.3): a curve you can pull a point out of has to be stored
     *  as points. */
    QVector<qreal> samples;
    /** The ends of the range the samples run between, as fractions of the
     *  stroke's nominal width — the panel's Min / Max width. A sample of 0 is
     *  `min` wide and one of 1 is `max` wide. */
    qreal min = 0;
    qreal max = 1;

    bool operator==(const Def &o) const;
    bool operator!=(const Def &o) const { return !(*this == o); }
};

/** Every built-in profile, in the order the drop-down shows them. */
const QVector<Def> &builtIn();

/** The names the drop-downs list, with `None` first — which is the empty
 *  profile name and not a `Def`, because "no profile" is the absence of one
 *  rather than a flat curve that happens to be 1 everywhere. */
QStringList names();

/** What @a name means, or nullptr for the empty name and for one the library
 *  has not got. A name nothing resolves draws as the plain pen, which is the
 *  same fallback an unknown brush name takes (FORMATS §30.5). */
const Def *resolve(const QString &name);

/** The width multiplier @a p gives at @a t along the stroke, 0 at the start and
 *  1 at the end. Clamped, so a caller that oversteps gets the end sample
 *  rather than an extrapolation. */
qreal widthAt(const Def &p, qreal t);

/** Whether @a n's stroke is drawn through a profile — the question the renderer
 *  and the exporters ask before building an outline. False for a brush stroke:
 *  a brush already lays its own ink down and the profile modulates *that*
 *  (FORMATS §35.3), so there is only ever one ink per stroke. */
bool isProfiled(const Doc::Node &n);

/** The ink a profiled stroke lays down along @a spine, nominally @a width wide,
 *  as one path with a winding fill rule.
 *
 *  **One filled path, like a brush stroke and for the same reasons** (FORMATS
 *  §30.1): something an SVG, an EPS and a PDF can each say in one object, that
 *  hit-testing can ask `contains()` of, and that a gradient or a transparency
 *  ramp applies across as a whole.
 *
 *  Built from a quad per flattened segment plus a disc at each joint, unioned
 *  by the winding rule rather than offset analytically. That is what makes it
 *  robust at a hairpin, where an offset curve crosses itself — and it is why a
 *  profiled stroke's joins are round whatever `Doc::Stroke::join` says, which
 *  is what a nib does anyway. @a cap is honoured. */
QPainterPath outline(const QPainterPath &spine, const Def &p, qreal width,
                     Qt::PenCapStyle cap = Qt::FlatCap);

/** The ink @a n's stroke lays down, in @a n's own local space, or an empty path
 *  when the stroke has no profile or names one the library has not got.
 *  @a spine is the node's outline, which the caller usually already has. */
QPainterPath outlineFor(const Doc::Node &n, const QPainterPath &spine);

/** A left-to-right S-stroke through @a p across a @a w × @a h box, for the
 *  drop-down's row previews and the panel's chart swatch. */
QPainterPath preview(const Def &p, qreal w, qreal h);

} // namespace Pressure
