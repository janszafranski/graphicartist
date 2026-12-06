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
// A profile's definition is `Doc::PressureDef`, and is in Doc.h rather than
// here for the reason given there: §G's Pressure panel has a Save, so a profile
// you made yourself rides in the document beside My Brushes. `Def` is an alias,
// so the library's own vocabulary did not have to change for it — and every
// function below takes an optional document for the same reason
// `Brushes::resolve` does: the name in a stroke may be one of the seven here or
// one of the drawing's own, and the caller should not have to know which.
namespace Pressure {

using Def = Doc::PressureDef;

/** Every built-in profile, in the order the drop-down shows them. */
const QVector<Def> &builtIn();

/** The built-ins plus @a d's own My Profiles, which is the list the Pressure
 *  panel's Profile drop shows. A document profile whose name matches a built-in
 *  replaces it rather than appearing twice — editing a preset and saving it
 *  under its own name is a thing the panel lets you do, and two rows with one
 *  name would be unusable. */
QVector<Def> available(const Doc::Document &d);

/** The names the drop-downs list, with `None` first — which is the empty
 *  profile name and not a `Def`, because "no profile" is the absence of one
 *  rather than a flat curve that happens to be 1 everywhere. */
QStringList names(const Doc::Document *d = nullptr);

/** What @a name means, or nullptr for the empty name and for one neither the
 *  library nor @a d has got. A name nothing resolves draws as the plain pen,
 *  which is the same fallback an unknown brush name takes (FORMATS §30.5).
 *
 *  The pointer is into the library's own static table or into @a d, so it is
 *  valid for as long as the document is — the same contract
 *  `Brushes::resolve` has, and for the same reason: the renderer resolves a
 *  profile per node and a function that handed back a copy would copy the
 *  samples once per object per repaint. */
const Def *resolve(const QString &name, const Doc::Document *d = nullptr);

/** The width multiplier @a p gives at @a t along the stroke, 0 at the start and
 *  1 at the end. Clamped, so a caller that oversteps gets the end sample
 *  rather than an extrapolation. */
qreal widthAt(const Def &p, qreal t);

/** Whether @a n's stroke is drawn through a profile — the question the renderer
 *  and the exporters ask before building an outline. False for a brush stroke:
 *  a brush already lays its own ink down and the profile modulates *that*
 *  (FORMATS §35.3), so there is only ever one ink per stroke. */
bool isProfiled(const Doc::Node &n, const Doc::Document *d = nullptr);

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
QPainterPath outlineFor(const Doc::Node &n, const QPainterPath &spine,
                        const Doc::Document *d = nullptr);

/** A left-to-right S-stroke through @a p across a @a w × @a h box, for the
 *  drop-down's row previews and the panel's chart swatch. */
QPainterPath preview(const Def &p, qreal w, qreal h);

} // namespace Pressure
