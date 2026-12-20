#pragma once

#include "Effects.h"
#include "OpenType.h"
#include "Warp.h"
#include "geom/Geom.h"

#include <QBrush>
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QMap>
#include <QPainterPath>
#include <QSize>
#include <QString>
#include <QTransform>
#include <QVector>

// The scene graph: docs/FORMATS.md §2.
//
// Value types throughout, with no parent pointers and no shared state. That is
// what makes snapshot undo (§3) a three-line operation instead of a system:
// copying a Document copies the drawing, and an undo entry is a pair of them.
//
// Geometry lives in local space and nothing is ever baked into it. Moving,
// scaling, rotating and shearing all edit `Node::t`, so a rotated rectangle
// still reports a clean 120 × 80 in the Transform fields.
namespace Doc {

struct Document;

/** §B's two derived types sit at the end deliberately: `Dimension` and
 *  `Connector` are **paths whose geometry nobody drew**, rebuilt from their
 *  anchors after every edit (`Measure::refresh`). Everything downstream of the
 *  model — the renderer, hit-testing, the four exporters, the printer — treats
 *  them as the filled paths they are and needed no case of its own. */
enum class NodeType { Rect, Ellipse, Line, Path, Text, Picture, Group, Dimension, Connector };

/** True for the two types whose outline is derived rather than drawn. They
 *  fill and export like a path, and they refuse every command that would
 *  reshape them by hand: a dimension line you could drag a node of would stop
 *  agreeing with the thing it measures. */
inline bool isDerived(NodeType t)
{
    return t == NodeType::Dimension || t == NodeType::Connector;
}

QString nodeTypeName(NodeType t);
bool nodeTypeFromName(const QString &name, NodeType *out);

struct Node;

/** Whether @a n can be the container shape text flows inside (p. 61): a shape
 *  with an area to pour text into. Not a line, which has none; not a text
 *  object, which would be a layout that asked for itself; not a group or a
 *  picture, neither of which is one outline (FORMATS §15.8). */
bool canHoldShapeText(const Node &n);

/** One path command — the SVG subset, so import and export are both direct.
 *
 *  Up here rather than beside `Node` because a vector pattern's tile is made
 *  of these too (`Paint::Pattern`), and a paint is declared before a node is. */
struct PathCmd
{
    char k = 'M'; // 'M' | 'L' | 'C' | 'Z'
    QPointF c1, c2, p;

    bool operator==(const PathCmd &o) const
    {
        return k == o.k && c1 == o.c1 && c2 == o.c2 && p == o.p;
    }
};

/** One stop of a gradient: a position along the ramp, a colour, and its own
 *  opacity.
 *
 *  Per-stop alpha is why a transparency gradient is the same object as a colour
 *  gradient here rather than a second parallel mechanism — the Transparency
 *  panel edits the stops' `alpha`, the Colour panel edits their `colour`, and
 *  both save and export through one code path. */
struct Stop
{
    qreal at = 0; // 0–1 along the ramp
    QColor colour = Qt::black;
    qreal alpha = 1.0;

    bool operator==(const Stop &o) const;
    bool operator!=(const Stop &o) const { return !(*this == o); }
    QColor effective() const;
};

/** One drawn item inside a vector pattern's tile, in tile units.
 *
 *  Two colours and no more: a pattern element is painted with the fill's `ink`
 *  or its `paper`, never with a colour of its own. That is what makes §7.14
 *  #11's Recolour a two-swatch control rather than a palette editor — a brick
 *  pattern recoloured is the same geometry with different ink. */
struct PatternElement
{
    QVector<PathCmd> cmds;
    /** Stroke the path @a width tile-units wide; otherwise fill it. */
    bool stroked = false;
    qreal width = 1.0;
    /** Paint with `paper` instead of `ink` — how a tile draws a hole. */
    bool paper = false;
    bool evenOdd = false;

    bool operator==(const PatternElement &o) const;
    bool operator!=(const PatternElement &o) const { return !(*this == o); }
};

/** §7.14's vector pattern fill: a tile of geometry plus the four knobs the
 *  context toolbar puts on it (FORMATS §13.11).
 *
 *  The tile travels **in the paint**, not as a name looked up in a library.
 *  That is the one place this differs from §D's brushes, and deliberately: a
 *  brush's definition is shared by every stroke drawn with it and wanted one
 *  home, while a pattern fill is recoloured, scaled and rotated per object —
 *  so the library is only where a tile is *copied from*. A paint that carries
 *  its own tile is a paint that `brush()` can render with nothing else in
 *  hand, which is why the canvas, the swatch grid, the PNG export, the
 *  printer and the page thumbnails need no pattern-specific code at all. */
struct Pattern
{
    /** The library entry this tile came from, for the panel to show. A label,
     *  like `Node::style` — nothing resolves it. */
    QString name;
    QString category;

    /** The tile's own extent in tile units; its content is drawn inside it. */
    QSizeF tile = QSizeF(16, 16);
    QVector<PatternElement> elements;

    qreal scale = 1.0;   // §7.14 #8, 0.01–10 (the spec's 1–1000%)
    qreal spacing = 1.0; // §7.14 #9, spreads the tiles without growing the ink
    qreal rotation = 0;  // §7.14 #10, degrees
    QColor ink = QColor(0x1b, 0x20, 0x26);  // §7.14 #11
    QColor paper = QColor(0xff, 0xff, 0xff);

    bool operator==(const Pattern &o) const;
    bool operator!=(const Pattern &o) const { return !(*this == o); }

    /** The pitch one tile repeats at, in document units — the tile's extent
     *  taken through `scale` and then `spacing`. */
    QSizeF pitch() const;

    /** The tile rendered at @a pixelsPerUnit device pixels per document unit,
     *  with @a alpha folded into both colours.
     *
     *  Seamless by construction: the element set is drawn over the eight
     *  neighbouring tile positions as well as its own, so geometry that
     *  crosses an edge arrives back on the other side instead of being
     *  clipped — which is the difference between a hatch and a row of dashes.
     *  @a pixelsPerUnit is what keeps a pattern crisp at 800% and cheap at
     *  25%; the renderer reads it off the painter rather than guessing. */
    QImage image(qreal pixelsPerUnit, qreal alpha = 1.0) const;

    /** The tile's geometry laid out once at its painting size — `scale`
     *  applied, centred in `pitch()`, rotation *not* applied. What a vector
     *  exporter writes into one `<pattern>` tile (FORMATS §13.12). */
    QVector<PatternElement> placed() const;
};

/** §7.14's Bitmap fill: an image the paint **references**, plus #8's Scale and
 *  #10's Rotation (FORMATS §13.13).
 *
 *  The opposite arrangement from §13.11's pattern, and the reason §13.11 gives
 *  for carrying a tile is what decides it. What made a tile travel was that
 *  every one of its knobs rewrites the thing being carried — #11's Recolour
 *  reinterprets the tile's own geometry — so a shared definition would have
 *  been copied on the first edit anyway. A Scale knob does not rewrite a
 *  photograph. So a bitmap splits where it already wants to: the pixels go
 *  into `Document::assets`, where a picture node's pixels already go and are
 *  already content-addressed (§16.2), and the paint carries the key and the
 *  two knobs. One decode serves a photograph used as a fill and as a picture.
 *
 *  The cost is stated rather than hidden. `Paint::brush()` takes a
 *  `const Document *` to resolve one — the shape `Raster::source(d, pic)` and
 *  `Scene::paintedBounds(n, d)` already have — and degrades to the paint's
 *  `colour` without it, which is the same fallback a reader that does not
 *  understand bitmap fills gets. */
struct Bitmap
{
    /** The gallery entry this came from, for the panel to show. A label, like
     *  `Pattern::name` — nothing resolves it. */
    QString name;
    QString category;

    /** Key into `Document::assets`. Empty is a bitmap fill with no pixels, and
     *  it paints as the fallback colour rather than as nothing. */
    QString asset;

    /** The asset's own dimensions and resolution, so the tile's extent is
     *  answerable **without decoding it** — which is what lets `pitch()`, the
     *  `.jai` writer and the SVG writer work from a paint alone. */
    QSize pixelSize = QSize(128, 128);
    qreal dpi = 96;

    qreal scale = 1.0;  // §7.14 #8, 0.01–10 (the spec's 1–1000%)
    qreal rotation = 0; // §7.14 #10, degrees

    bool operator==(const Bitmap &o) const;
    bool operator!=(const Bitmap &o) const { return !(*this == o); }

    /** The pitch one copy repeats at, in document units: the pixels at their
     *  own dpi, taken through `scale`. */
    QSizeF pitch() const;

    /** The pixels out of @a d's asset store, with @a alpha folded in. Null when
     *  there is no document, no asset or nothing that decodes — all three of
     *  which `brush()` answers with the fallback colour.
     *
     *  No `pixelsPerUnit`: the brush holds the image at its own resolution and
     *  the painter's matrix scales it, so a bitmap fill is as right at 800% as
     *  the image itself is (FORMATS §13.12). */
    QImage image(const Document *d, qreal alpha = 1.0) const;
};

/** §7.14's Plasma fill: a procedural noise field, coloured through the paint's
 *  own ramp (FORMATS §13.14).
 *
 *  Two rules carry the whole type. It is **deterministic from `seed`** — the
 *  rule `Doc::BrushDef::seed` follows, and for the same reason: a fill that
 *  re-rolled on repaint would be a flicker and not a texture. And the noise is
 *  **periodic**, so the field tiles seamlessly at `pitch()`; that is what lets
 *  one `QBrush` paint it exactly as a pattern's tile is painted, instead of a
 *  per-object render that the canvas, the printer and three exporters would
 *  each need their own copy of.
 *
 *  The colours are `Paint::stops` and not a list of this type's own. A plasma
 *  *is* a ramp that a noise field indexes, so the file format's `stops` array,
 *  `rampStops()` and everything that already edits a gradient's colours all
 *  mean the right thing with no second mechanism to keep in step — the same
 *  decision §13.2 made about transparency. */
struct Plasma
{
    QString name;
    QString category;

    /** The field is this and nothing else random. */
    quint32 seed = 1;

    qreal scale = 1.0; // §7.14 #8; #10's Rotation is bitmap/vector only

    /** The tile's extent in document units at scale 1. Large, because a plasma
     *  is meant to read as a field and not as a motif. */
    QSizeF tile = QSizeF(192, 192);

    /** How many octaves of noise are summed and how fast they fall off — what
     *  makes one preset a cloud and another a marble. */
    int octaves = 4;
    qreal roughness = 0.5;

    /** Fold the field about its middle before the ramp is indexed, which is
     *  what turns a cloud into veining. */
    bool ridged = false;

    bool operator==(const Plasma &o) const;
    bool operator!=(const Plasma &o) const { return !(*this == o); }

    /** The pitch one copy repeats at, in document units. */
    QSizeF pitch() const;

    /** The field's value in 0–1 at @a u, @a v in 0–1 across the tile. Periodic
     *  in both, which is what makes the tile seamless; exposed because that is
     *  the property worth asserting. */
    qreal at(qreal u, qreal v) const;

    /** The field rendered at @a pixelsPerUnit device pixels per document unit,
     *  coloured through @a ramp with @a alpha folded in.
     *
     *  Unlike a bitmap this *does* read `pixelsPerUnit`: there is no source
     *  resolution to be faithful to, so the field is evaluated at whatever
     *  resolution it is about to be drawn at (FORMATS §13.12). */
    QImage image(qreal pixelsPerUnit, const QVector<Stop> &ramp, qreal alpha = 1.0) const;
};

struct Paint
{
    // Order matters: everything from Linear up is a gradient, which isGradient()
    // relies on and the file format does not — it writes names. Pattern,
    // Bitmap and Plasma sit below Linear for exactly that reason — they are
    // fills, not ramps. A plasma uses `stops` all the same, which is why
    // isGradient() has to be the position in this list and not "has stops".
    //
    // The four after Conical are the rest of g. 102's list, and they arrived
    // last because they are the ones Qt has no gradient for: Square is a ramp
    // with a square iso-contour, and the three patch kinds interpolate across a
    // 2D fill path rather than along a 1D axis (FORMATS §13.16). Appending them
    // is what keeps isGradient() a comparison.
    enum Kind {
        None,
        Solid,
        Pattern,
        Bitmap,
        Plasma,
        Linear,
        Radial,
        Elliptical,
        Conical,
        Square,
        ThreeColour,
        FourColour,
        Mesh
    };

    Kind kind = Solid;
    QColor colour = QColor(0x3f, 0x8e, 0xf0); // Solid
    qreal alpha = 1.0;                        // multiplies the whole paint
    QVector<Stop> stops;                      // a gradient has two or more; so has a plasma
    Doc::Pattern pat;                         // the tile, when kind == Pattern
    Doc::Bitmap bmp;                          // the asset key, when kind == Bitmap
    Doc::Plasma plas;                         // the field, when kind == Plasma

    // The gradient's axis in **bounding-box units**: (0,0) is the top-left of
    // the object's own local bounds and (1,1) the bottom-right. Storing it that
    // way is what makes a gradient survive a move, a scale and a rotation with
    // nothing to recompute, and it maps 1:1 onto SVG's objectBoundingBox.
    //
    //   Linear      from → to is the ramp's axis.
    //   Radial      from is the centre; |to − from| the radius, circular.
    //   Elliptical  from is the centre; to the corner of the bounding ellipse.
    //   Conical     from is the centre; to sets the start angle.
    //   Square      from is the centre; |to − from| the half-side, and the
    //               handle's angle turns the square with it.
    //
    // The three patch kinds read neither: their fill path is `corners` below.
    QPointF from = QPointF(0, 0.5);
    QPointF to = QPointF(1, 0.5);

    /** The 2D fill path of ThreeColour, FourColour and Mesh, in the same
     *  bounding-box units as `from` and `to` — three corners, four, or a patch
     *  of any number from three up. Corner `i` takes its colour from the ramp
     *  sampled at `i / (n - 1)`, so `stops` stays the one colour list every
     *  panel, writer and reader already edits (FORMATS §13.16). Empty for other
     *  kind, and a patch that arrives with fewer than three degrades to the
     *  solid it carries, the way a one-stop gradient does. */
    QVector<QPointF> corners;

    bool isGradient() const { return kind >= Linear; }
    bool isPattern() const { return kind == Pattern; }
    bool isBitmap() const { return kind == Bitmap; }
    bool isPlasma() const { return kind == Plasma; }

    /** The ramp kinds whose `from` is a *centre* rather than the start of the
     *  axis — which is what decides whether an axis already dragged still means
     *  the same thing after a change of kind. */
    bool isCentred() const
    {
        return kind == Radial || kind == Elliptical || kind == Conical || kind == Square;
    }

    /** The three kinds whose fill path is `corners`: g. 102's three- and
     *  four-colour fills and g. 92's mesh. */
    bool isPatch() const { return kind == ThreeColour || kind == FourColour || kind == Mesh; }

    /** The gradients `brush()` has to **render** rather than hand to Qt, because
     *  Qt's three gradients cannot express them. They therefore read
     *  `pixelsPerUnit` where every other ramp is resolution-free, and the
     *  printer counts them with the pixel fills (FORMATS §13.16). */
    bool isSampled() const { return kind == Square || isPatch(); }

    /** How many corners @a k's default fill path has — three for a triangle,
     *  four for a quad, and eight for a mesh (the box's corners and its edge
     *  midpoints). Zero for everything that is not a patch. */
    static int defaultCornerCount(Kind k);

    /** @a k's default fill path, in bounding-box units. */
    static QVector<QPointF> defaultCorners(Kind k);

    /** The three fills that are neither a flat colour nor a ramp, and the set
     *  §7.14 #8's Scale applies to. #10's Rotation is the first two of them —
     *  the spec's own Notes cells say which, and the Fill row reads them from
     *  here rather than naming the kinds again. */
    bool isTextured() const { return kind == Pattern || kind == Bitmap || kind == Plasma; }

    bool operator==(const Paint &o) const;
    bool operator!=(const Paint &o) const { return !(*this == o); }

    /** The colour with `alpha` folded in, for painting a solid. A gradient
     *  answers its first stop, so anything that wants one colour — a swatch
     *  preview, the colour picker — gets a sensible one. */
    QColor effective() const;

    static Paint none();
    static Paint solid(const QColor &c, qreal a = 1.0);

    /** A vector pattern fill of @a tile, keeping @a tile's own ink and paper. */
    static Paint pattern(const Doc::Pattern &tile);

    /** A bitmap fill of @a image, with @a fallback as the colour everything
     *  that cannot resolve the asset shows instead. */
    static Paint bitmap(const Doc::Bitmap &image, const QColor &fallback = Qt::lightGray);

    /** A plasma fill of @a field between @a a and @a b — a two-stop ramp, the
     *  same shape `gradient()` builds, because a plasma's colours *are* stops. */
    static Paint plasma(const Doc::Plasma &field, const QColor &a, const QColor &b);

    /** The colour the ramp shows at @a t in 0–1 — the one place the stop list
     *  is interpolated, so a patch corner and a rendered pixel cannot disagree
     *  about what the ramp says. */
    Stop rampAt(qreal t) const;

    /** A gradient of @a kind between @a a and @a b, with the axis — or the fill
     *  path — the spec's automatic gradients use for that kind. Two stops for a
     *  ramp; one per corner for a patch, spread evenly between @a a and @a b. */
    static Paint gradient(Kind kind, const QColor &a, const QColor &b);

    /** The spec's "automatic gradients track the object's current colour"
     *  (§10.3, Swatch): the same paint as a ramp of @a kind, from its own
     *  colour to transparent-or-white, keeping any axis already set. */
    Paint asGradient(Kind kind) const;

    /** The same idea for §7.14's Vector type: @a tile applied to this paint,
     *  inked with the colour the object is already showing — g. 106's patterns
     *  track the current colour exactly as g. 103's automatic gradients do.
     *  Switching from one pattern to another keeps the scale, spacing,
     *  rotation and recolour already set, because those are statements about
     *  the object and not about the tile. */
    Paint asPattern(const Doc::Pattern &tile) const;

    /** The same idea again for §7.14's Bitmap type: @a image applied to this
     *  paint, keeping the Scale and Rotation already set — those are
     *  statements about the object, not about the picture — and keeping the
     *  colour the object is already showing as the fallback. */
    Paint asBitmap(const Doc::Bitmap &image) const;

    /** And for Plasma, with one difference worth stating because it is the
     *  opposite of `asPattern`'s: this leaves a *usable* ramp rather than the
     *  final one. A ramp already in hand survives and otherwise one is derived
     *  from the colour the object is showing, the way `asGradient` does — so a
     *  `Paint` built here alone is never a plasma with nothing to colour it,
     *  which is the shape the `.jai` reader degrades to a solid. But every
     *  plasma in the application arrives as a **preset**, and a preset's
     *  colours are the preset: Cloud, Fire, Ice and Spectrum are palettes and
     *  not just four fields, so `Editor::setFillPlasma` writes the preset's
     *  stops over whatever this left. Scale survives, for `asBitmap`'s
     *  reason. */
    Paint asPlasma(const Doc::Plasma &field) const;

    /** Stops sorted by position, with at least two entries, for painting and
     *  for export. Never mutates; a gradient with one stop is a thing a file
     *  can legally contain. */
    QVector<Stop> rampStops() const;

    /** The brush this paint makes over @a bounds — the object's local bounds,
     *  which is what turns the bounding-box axis above into real coordinates.
     *  One definition, so the canvas, the swatch previews, the PNG export and
     *  the page thumbnails cannot disagree about what a gradient looks like.
     *
     *  @a pixelsPerUnit is how many device pixels one document unit is about to
     *  become, and a pattern, a plasma and the four `isSampled()` ramps read it
     *  — Qt's own three gradients are resolution-free, and a bitmap has a
     *  resolution of its own that the
     *  painter's matrix scales. The renderer takes it off the painter's own
     *  matrix, so a tile is as crisp at 800% as at 100% and no coarser than it
     *  has to be at 25%. The default of 1 is right for everything that paints a
     *  paint at document scale: an 18px swatch cell, a 44px gallery thumbnail.
     *
     *  @a d is the document, and only a bitmap fill reads it: its pixels live
     *  in the asset store (FORMATS §13.13). Without one — a swatch cell, a
     *  gallery thumbnail, any caller that has a paint and no drawing — a
     *  bitmap paints as its fallback colour, which is what a reader that does
     *  not understand the kind would show too. */
    QBrush brush(const QRectF &bounds, qreal pixelsPerUnit = 1.0,
                 const Document *d = nullptr) const;

    /** The pixels `brush()` paints an `isSampled()` kind from, over @a bounds at
     *  @a pixelsPerUnit. A null image for every other kind.
     *
     *  Public for one caller: SVG has no element for any of these four, so the
     *  writer puts the same raster in a `<pattern>` over the object's own box
     *  and says so — the answer §13.14 already settled for the plasma — and it
     *  has to be *these* pixels and not a second opinion about them. */
    QImage sampled(const QRectF &bounds, qreal pixelsPerUnit = 1.0) const;
};

QString paintKindName(Paint::Kind k);
bool paintKindFromName(const QString &name, Paint::Kind *out);

/** The thirteen line ends of UI-SPEC §10.3 — none plus twelve arrowheads. The
 *  shapes and the names are ours; see Render::arrowPath for the geometry. */
enum class Arrow {
    None,
    Arrow,
    Triangle,
    Hollow,
    Concave,
    Diamond,
    Square,
    Circle,
    Dot,
    Bar,
    Fork,
    Tail,
    Inverted
};

QString arrowName(Arrow a);
bool arrowFromName(const QString &name, Arrow *out);
/** Every arrowhead in menu order, for the Line panel's two drop-downs. */
QVector<Arrow> allArrows();

/** §10.3's Align stroke. Inside and Outside are drawn by clipping the stroke to
 *  the fill shape, so they cost one clip and no path offsetting. */
enum class StrokeAlign { Centre, Inside, Outside };

QString strokeAlignName(StrokeAlign a);
bool strokeAlignFromName(const QString &name, StrokeAlign *out);

/** §7.16 #8's Repeat: how a photo brush's bitmap maps along the stroke it is
 *  drawn on (FORMATS §30.10).
 *
 *  This rides on `Stroke`, beside `profile`, rather than on `BrushDef` beside
 *  `taper` — and the reason is §35.3's distinction applied a second time. How
 *  long the stroke is decides how the photo falls along it, so the mapping
 *  belongs to the stroke; the photo itself is the same on every stroke drawn
 *  with that brush, so it belongs to the brush. */
enum class BrushRepeat {
    Stretch,     // one copy over the whole stroke, however long it is
    Repeat,      // copies at the photo's own aspect, the last one cut short
    RepeatToFit, // a whole number of copies, each stretched a little to fit
};

/** The file-format token, lowercase, like `brushNibName`'s. */
QString brushRepeatName(BrushRepeat r);
bool brushRepeatFromName(const QString &name, BrushRepeat *out);
/** The three in the order §7.16 #8's drop-down shows them. */
QVector<BrushRepeat> allBrushRepeats();
/** The label the drop-down shows — the spec's own words, not the token. */
QString brushRepeatLabel(BrushRepeat r);

struct Stroke
{
    Paint paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
    qreal width = 1.0; // document pixels, scaled with the object
    /** §10.3's literal `Hairline`: one device pixel at any zoom, which is not
     *  the same as width 0 scaled down and has to be a separate flag. */
    bool hairline = false;
    Qt::PenCapStyle cap = Qt::FlatCap;
    Qt::PenJoinStyle join = Qt::MiterJoin;
    qreal mitre = 4.0;   // SVG's default stroke-miterlimit
    QVector<qreal> dash; // in multiples of the width, as SVG and Qt both do
    Arrow startArrow = Arrow::None;
    Arrow endArrow = Arrow::None;
    StrokeAlign align = StrokeAlign::Centre;

    /** §D's brush: the name of the brush this stroke is drawn with, or empty
     *  for the plain pen above (FORMATS §30).
     *
     *  A *name*, not a definition. The built-in library is a table in
     *  Brushes.cpp and a brush you make yourself rides in the document beside
     *  My Styles and My Stencils, so a drawing arrives with what it was drawn
     *  with — and a name nothing resolves falls back to the pen rather than to
     *  nothing at all. */
    QString brush;

    /** §C's pressure profile: the name of the curve this stroke's width follows
     *  along its length, or empty for an even one (FORMATS §35).
     *
     *  A *name*, like `brush` and for the same reason — editing a profile has
     *  to change every stroke pointing at it. The built-in library is a table
     *  in Pressure.cpp and a profile you saved yourself rides in
     *  `Document::profiles`, exactly as a brush does and just as
     *  load-bearing (FORMATS §35.1). */
    QString profile;

    /** §7.16 #8: how a photo brush's bitmap maps along this stroke. Inert for
     *  the other twenty-six brushes and for the plain pen, which have no
     *  bitmap to map — the same way `dash` is inert under a brush
     *  (FORMATS §30.10). */
    BrushRepeat brushRepeat = BrushRepeat::Stretch;

    /** §10.3's **Double** line style: the clear gap between the two parallel
     *  strokes, in multiples of the width, or 0 for a single one
     *  (FORMATS §30.11).
     *
     *  A length and not a flag, because the gap *is* the guide's "double line
     *  options" (g. 99) — and in multiples of the width for the same reason
     *  `dash` is, so a double hairline and a double 12pt rule read as the same
     *  style rather than as one pair touching and one pair far apart.
     *
     *  Exclusive with `dash`: two parallel dashed strokes whose dashes do not
     *  line up is not a line style anything in the panel could explain, and the
     *  Line Style radio is a choice between seven in any case. The setters
     *  clear the other, and the geometry ignores `dash` if a file arrives with
     *  both. */
    qreal doubleGap = 0;

    bool operator==(const Stroke &o) const;
    bool operator!=(const Stroke &o) const { return !(*this == o); }
};

/** The dash patterns behind §10.3's "Style variations" drop-down. Lengths are
 *  multiples of the line width, which is what keeps a dashed hairline and a
 *  dashed 12pt rule looking like the same pattern. */
namespace Dashes {

struct Preset
{
    QString name;
    QVector<qreal> pattern;
};

const QVector<Preset> &presets();
/** The preset whose pattern matches, or 0 (Solid) when none does. */
int indexOf(const QVector<qreal> &pattern);
/** The pattern the Dash line style applies when nothing has chosen otherwise —
 *  "Dash" itself, the one the style is named after. Stated here for the reason
 *  `Doubles::defaultPreset()` is: a control that applies a variation has to
 *  name which one, and an index written at the call site is an index to get
 *  wrong. */
int defaultPreset();

} // namespace Dashes

/** §10.3's five base line styles — "No line, Solid, Dash, Double, and
 *  Calligraphic styles can be applied to freeform lines, and outlines of
 *  shapes, images and artistic text alike" (g. 98) — as the one mapping from
 *  the name a control shows to the fields a stroke carries.
 *
 *  One mapping because there are six controls that need it: the Line panel's
 *  radio (§10.3), the connector row's drop (§7.26 #8) and the four curve
 *  tools' (§§7.7–7.10 — three drops and a split). "Double is the stroke's own
 *  `doubleGap` and not a dash pattern that looks like one" is exactly the kind
 *  of sentence that goes wrong when it is written down more than once, and it
 *  already had (JAN-613). */
namespace LineStyles {

/** The five, in the order every Values cell that lists them lists them. */
QStringList names();

/** The brush the Calligraphic style is drawn with: the built-in flat nib held
 *  at a fixed angle. Named here because the Line panel reaches it through its
 *  own three-brush path (Edge Effect and Brush Stroke are the other two) and
 *  the rows reach it through `apply`, and a brush name spelled out twice is a
 *  brush name to get wrong once. */
QString calligraphicBrush();

/** Fold @a name's style into @a s, clearing the mechanisms it is not: a line
 *  style is a choice between alternatives and not a pile of them, so Solid
 *  after Calligraphic puts the pen back and Dash after Double takes the second
 *  stroke away.
 *
 *  @a dashPreset and @a doublePreset choose which variation Dash and Double
 *  apply (g. 99's two tables); -1 takes each table's default. `None` is the one
 *  style that leaves `dash`, `brush` and `doubleGap` where they are — it takes
 *  the *paint* away, and the style a stroke is not being drawn with is not a
 *  style to forget. Every other one puts a paint back if `None` had taken it,
 *  since a style that draws nothing is a control that reads as doing nothing.
 *
 *  False for a name this build does not know, so a Values cell the spec grows
 *  can be reported rather than quietly applied as Solid. */
bool apply(const QString &name, Stroke *s, int dashPreset = -1, int doublePreset = -1);

/** Which of names() @a s is wearing, read off the field each style sets rather
 *  than guessed out of the dash array — the half of JAN-613 that made the bug
 *  invisible. A stroke carrying any brush at all reads as `Calligraphic`: the
 *  three brush styles are one mechanism (FORMATS §30.7) and Calligraphic is the
 *  only one of them these five name. */
QString of(const Stroke &s);

} // namespace LineStyles

// ------------------------------------------------------------------- text ---
// UI-SPEC §§7.28–7.29 and FORMATS §15. Three things are deliberately *not*
// stored and are derived instead, for the same reason node types are not
// stored (§12): state that is computed cannot go stale.
//
//   · where a linked frame's text starts — computed by laying out the frames
//     before it in the chain;
//   · whether a frame overflows — a result of laying it out;
//   · the text's outline — built from the layout on demand.

/** Character formatting: §7.28 #1–7, 9. One of these covers a run of
 *  characters; a paragraph is a list of runs, which is what makes "bold this
 *  word" expressible rather than only "bold this text object". */
struct CharFmt
{
    /** Empty means the layout's default family, resolved at layout time. A
     *  saved file always names one, so reopening it cannot silently restyle. */
    QString family;
    qreal size = 24;    // points, §7.28's 4–1638
    bool bold = false;
    bool italic = false;

    /** §7.28 #5 — the toggle plus its arrow's three variants. */
    enum Underline { NoUnderline, Single, Double, Thick };
    Underline underline = NoUnderline;

    /** §7.28 #6. Both are drawn by shrinking the glyphs and shifting the
     *  baseline; neither asks the font for real superior figures. */
    enum Script { Baseline, Super, Sub };
    Script script = Baseline;

    /** §7.28 #9, in thousandths of an em so the value survives a size change. */
    qreal tracking = 0;

    /** §7.28 #7 — the OpenType features this run asks the font for, as
     *  four-character tags. Starts as the set a font applies unasked
     *  (`OpenType::byDefault()`), so dropping a tag from it is how "no
     *  ligatures here" is said; see doc/OpenType.h. */
    QStringList features = OpenType::byDefault();

    bool operator==(const CharFmt &o) const;
    bool operator!=(const CharFmt &o) const { return !(*this == o); }
};

/** Paragraph formatting: §7.28 #8, 10–12. */
struct ParaFmt
{
    enum Align { Left, Centre, Right, Justify };
    Align align = Left;
    qreal leading = 120; // percent of the line's natural height, §7.28's 50–400
    qreal spaceBefore = 0, spaceAfter = 0; // document pixels
    qreal indent = 0;                      // left indent, document pixels
    int level = 0;                          // §7.28 #12's promote/demote

    enum Bullet { NoBullet, Disc, Circle, Square, Number };
    Bullet bullet = NoBullet;

    bool operator==(const ParaFmt &o) const;
    bool operator!=(const ParaFmt &o) const { return !(*this == o); }
};

struct TextRun
{
    QString text;
    CharFmt fmt;

    bool operator==(const TextRun &o) const { return text == o.text && fmt == o.fmt; }
};

struct TextPara
{
    QVector<TextRun> runs;
    ParaFmt fmt;

    bool operator==(const TextPara &o) const { return runs == o.runs && fmt == o.fmt; }

    /** The paragraph's characters with the run boundaries dropped. */
    QString plain() const;
    int length() const;
};

/** A text object's body. The flow decides what the geometry means, and it is
 *  the one field that changes which of the others are read at all. */
struct TextBody
{
    enum Flow {
        Artistic, /**< §7.28: a free line of text. Breaks only where you typed
                   *   a newline, and the node's transform scales the glyphs. */
        Frame,    /**< §7.29: text poured into a box of w × h, wrapped, in
                   *   columns, overflowing into `nextFrame`. */
        OnPath,   /**< Fit Text to a Path: the node's own `cmds` are the path,
                   *   so a text-on-a-path node *is* a path node that paints
                   *   glyphs along itself (FORMATS §15.4). */
        InShape   /**< Shape text (p. 61): the text pours into another object's
                   *   outline, named by `shape`. Wraps and overflows like a
                   *   frame, measured against that outline rather than a box
                   *   (FORMATS §15.8). */
    };

    /** §7.28 #16 Text Fitting and §7.29 #26 Autofit, which are the same two
     *  choices read against different geometry. */
    enum Fit { NoFit, ShrinkText, GrowFrame };

    /** §7.29 #22. */
    enum VAlign { Top, Middle, Bottom };

    Flow flow = Artistic;
    QVector<TextPara> paras;
    Fit fit = NoFit;

    // --- Frame only. The frame's size is w × h on the node, like a rect's. ---
    int columns = 1;
    qreal gutter = 15.118; // 4mm
    qreal inset = 3.780;   // 1mm
    VAlign vAlign = Top;
    bool wrap = false; // §7.29 #23 — specified, see FEATURE-PARITY §F

    /** The chain. The story's text lives in the head — the frame whose `prev`
     *  is 0 — and a continuation frame holds no paragraphs of its own. Where it
     *  starts is therefore a question about the frames before it, which is why
     *  nothing stores a character offset. */
    int next = 0;
    int prev = 0;

    /** InShape only: the object whose outline the text flows inside. The
     *  container keeps its own fill, stroke and node editing — it is an
     *  ordinary object that the text reads, not a copy of one — so editing or
     *  moving it reflows the text with no second geometry to keep in step
     *  (FORMATS §15.8). A `shape` that no longer resolves is not an error: the
     *  text falls back to its own `w × h` box. */
    int shape = 0;

    // --- OnPath only. ---
    qreal pathStart = 0; // 0–1 along the path's length
    bool pathAbove = true;
    /** What this text was before it went on the curve, so Detach Text from
     *  Path has somewhere to go back to. Text *created* on a path has no
     *  earlier life, which is why the default is `Artistic` and not a fifth
     *  "unknown" value. The node's `w × h` is kept across the fit when this is
     *  `Frame` or `InShape`: a frame has a box to come back to. */
    Flow pathFrom = Artistic;

    bool operator==(const TextBody &o) const;
    bool operator!=(const TextBody &o) const { return !(*this == o); }

    /** The whole body as one string, paragraphs joined by '\n'. The flat index
     *  this produces is what the caret, the selection and every range edit are
     *  expressed in — one coordinate rather than a (paragraph, run, offset)
     *  triple threaded through every call. */
    QString plain() const;
    int length() const;

    /** A single-paragraph body of @a text in @a fmt. */
    static TextBody of(const QString &text, const CharFmt &fmt = CharFmt());
};

QString textFlowName(TextBody::Flow f);
bool textFlowFromName(const QString &name, TextBody::Flow *out);
/** The flows whose node carries a `w × h` box of its own — a frame, and shape
 *  text, which falls back to one when its container has gone. Fit Text to Path
 *  keeps that box across the fit so Detach Text from Path can give it back;
 *  artistic text has none to keep. */
inline bool textFlowHasBox(TextBody::Flow f)
{
    return f == TextBody::Frame || f == TextBody::InShape;
}
QString textFitName(TextBody::Fit f);
bool textFitFromName(const QString &name, TextBody::Fit *out);
QString textAlignName(ParaFmt::Align a);
bool textAlignFromName(const QString &name, ParaFmt::Align *out);
QString textVAlignName(TextBody::VAlign v);
bool textVAlignFromName(const QString &name, TextBody::VAlign *out);
QString underlineName(CharFmt::Underline u);
bool underlineFromName(const QString &name, CharFmt::Underline *out);
QString scriptName(CharFmt::Script s);
bool scriptFromName(const QString &name, CharFmt::Script *out);
QString bulletName(ParaFmt::Bullet b);
bool bulletFromName(const QString &name, ParaFmt::Bullet *out);

// ---------------------------------------------------------------- pictures ---
// UI-SPEC §7.30 (Insert Picture), §8's Picture overlay and §13's three raster
// studios; FORMATS §16.

/** One entry of a picture's filter stack — the Photo Filters studio (§13).
 *
 *  The **stack** is stored, never its result, which is what "non-destructive"
 *  means in practice: deleting a filter from a reopened file gets the original
 *  pixels back, because nothing ever wrote to the source asset. The price is
 *  that the stack is re-run whenever a parameter moves, which is why
 *  Raster::processed caches on Picture::digest(). */
struct Filter
{
    QString id; // one of Raster::filters()
    bool enabled = true;

    /** Only the parameters that differ from the declared default. A QMap, not
     *  a QHash: the `.jai` writer iterates it, and a reproducible file needs a
     *  deterministic order. */
    QMap<QString, qreal> params;

    /** Gradient-mask blending (g. 120): the filter fades in across the picture
     *  instead of applying flat. The axis is in the picture's own
     *  bounding-box units, exactly like a gradient's (FORMATS §13), so it
     *  survives a crop and a resize with nothing to recompute. */
    enum Mask { Whole, Linear, Radial };
    Mask mask = Whole;
    QPointF maskFrom = QPointF(0, 0);
    QPointF maskTo = QPointF(1, 0);
    bool maskInvert = false;

    bool operator==(const Filter &o) const;
    bool operator!=(const Filter &o) const { return !(*this == o); }

    /** The parameter's value, or the declared default when it is not set. */
    qreal param(const QString &id) const;
};

QString filterMaskName(Filter::Mask m);
bool filterMaskFromName(const QString &name, Filter::Mask *out);

/** One stamp of §13's clone brush: a disc of @a radius lifted from @a from and
 *  laid down at @a to, both in the **source image's** own pixels.
 *
 *  Stored rather than painted, which is the whole point. g. 121 lists the clone
 *  brush beside the red-eye and spot-repair tools as a *retouch* tool, and
 *  retouching is normally destructive — it edits pixels, not a description of an
 *  edit. Here it is a list of dabs over the original bytes, exactly as the crop,
 *  the cutout and the filter stack are (FORMATS §16), and that buys the one
 *  thing that matters: a clone you painted last week is still re-editable, and
 *  still removable, after a save and a reopen.
 *
 *  Every dab samples the **unretouched** source rather than the pixels the dabs
 *  before it left behind. That is a real difference from a paint program's clone
 *  tool, and it is deliberate: sampling the running result would make the stack
 *  order-dependent in a way nothing in the file could express, and cloning over
 *  your own clone is not what the tool is for. */
struct CloneDab
{
    QPointF from;
    QPointF to;
    qreal radius = 12;
    qreal opacity = 1.0;

    bool operator==(const CloneDab &o) const;
    bool operator!=(const CloneDab &o) const { return !(*this == o); }
};

/** One dab of g. 121's other two retouch tools, in source-image pixels.
 *
 *  Stored rather than painted, on exactly the terms `CloneDab` above is, and
 *  for the same reason: retouching is the one thing in section G that would
 *  normally have to edit pixels, and it does not here. A dab is a kind, a
 *  point, a radius and a strength — nothing else about either tool is an
 *  instruction, so nothing else is kept.
 *
 *  One record for both tools and not two, because they differ in what they do
 *  to the pixels under them and in nothing else. Two structs would have been
 *  two file formats, two replay loops and two ways to drop a dab. */
struct RetouchDab
{
    /** `RedEye` pulls a dominant red channel down to the green/blue average;
     *  `SpotRepair` fills the disc from the ring just outside it. FORMATS
     *  §16.5 has both, with the reason each is the right shape for its tool. */
    enum Kind { RedEye, SpotRepair };
    Kind kind = RedEye;
    QPointF at;
    qreal radius = 12;
    /** How much of the correction lands, 0–1 — the studio's Opacity slider,
     *  which all three retouch tools share. */
    qreal strength = 1.0;

    bool operator==(const RetouchDab &o) const;
    bool operator!=(const RetouchDab &o) const { return !(*this == o); }
};

QString retouchKindName(RetouchDab::Kind k);
bool retouchKindFromName(const QString &name, RetouchDab::Kind *out);

/** A placed raster image. The node's `w` × `h` is the frame it occupies on the
 *  page, exactly as for a rect, so every transform, alignment and placement
 *  operation in the application already works on one. */
struct Picture
{
    /** §7.30 #2. A linked picture reads `source` at paint time, so editing the
     *  file on disk updates the drawing; an embedded one carries its bytes in
     *  the document and keeps `source` only for the Images strip and Replace. */
    bool linked = false;
    QString source;

    /** Key into Document::assets for an embedded picture's encoded bytes.
     *  Content-addressed, so the same photo placed twice is stored once. */
    QString asset;

    QSize pixelSize; // the source's own dimensions, for the Images strip
    qreal dpi = 96;

    /** The part of the source that shows, in image units: (0,0)–(1,1) is all
     *  of it. Cropping edits this and the node's w × h together, which is what
     *  leaves the remaining pixels exactly where they were on the page. */
    QRectF crop = QRectF(0, 0, 1, 1);

    /** §7.20 #3, in document pixels. The crop edge fades out over this
     *  distance. */
    qreal feather = 0;

    /** The Cutout studio's result (§13): an alpha mask over the **source**,
     *  as an asset key. Over the source rather than over the crop, so
     *  cropping after a cutout does not invalidate it. */
    QString mask;

    /** §13's clone brush, as the dabs it painted. Over the source and before
     *  the cutout and the crop, for the same reason the mask is over the
     *  source: a dab names a pixel of the photograph, and cropping must not
     *  move what it names. */
    QVector<CloneDab> clone;

    /** g. 121's Red-eye and Spot-repair dabs, over the source and replayed
     *  immediately after the clone dabs — same place in the pipeline, same
     *  reason it is a list and not pixels. */
    QVector<RetouchDab> retouch;

    QVector<Filter> filters;

    bool operator==(const Picture &o) const;
    bool operator!=(const Picture &o) const { return !(*this == o); }

    /** A digest of everything that changes the pixels — the source, the crop,
     *  the mask and the whole stack. The render cache is keyed on it, so two
     *  copies of one photo with the same filters decode and process once. */
    QByteArray digest() const;
};

/** §I's easing: a cubic ramp in the unit square, two control points like CSS's
 *  `cubic-bezier`, plus the name of the preset that set them (FORMATS §21.4).
 *
 *  Bounce is not a cubic and is evaluated as a closed form instead, which is
 *  why the preset name is stored rather than derived from the points. */
struct Easing
{
    QString preset = QStringLiteral("Linear");
    QPointF c1 = QPointF(0, 0);
    QPointF c2 = QPointF(1, 1);

    /** The eased fraction at @a t, both in 0–1. */
    qreal at(qreal t) const;

    bool operator==(const Easing &o) const;
    bool operator!=(const Easing &o) const { return !(*this == o); }

    /** The Easing panel's preset list, and the control points for one of them.
     *  An unknown name is Linear rather than an error: a file from a later
     *  build should open. */
    static QStringList presets();
    static Easing fromPreset(const QString &name);
};

/** The Easing panel's attribute list (UI-SPEC §10.3) — the keys of
 *  Node::easing. Not an enum, because they are also the panel's labels and the
 *  file's keys, and three parallel spellings of the same seven things is how
 *  they drift apart. */
QStringList easingAttributes();

/** One row of the Actions panel. Stored and round-tripped; nothing fires them
 *  (FORMATS §21.9). */
struct Action
{
    QString event = QStringLiteral("Click");
    QString action = QStringLiteral("Go to URL");
    QString parameter;

    bool operator==(const Action &o) const
    {
        return event == o.event && action == o.action && parameter == o.parameter;
    }
};

/** §H's blend (g. 134), as a field on a group of exactly two objects.
 *
 *  The intermediate shapes are **generated on the way to the screen**, never
 *  stored — the same decision as the effect stack, for the same reason:
 *  changing the step count is then an edit to one integer rather than a
 *  delete-and-rebuild, and the two objects you blended stay the two objects
 *  you can still select, restyle and reshape afterwards. Release is what bakes
 *  them, and it is the only thing that does.
 *
 *  `position` and `attribute` are §I's easing type, not a second ramp
 *  mechanism. §7.21's two profile drop-downs list Easing::presets() and mean
 *  what the Easing panel's envelope means, so one implementation serves a
 *  keyframe segment and a blend. The guide's division of labour between them
 *  (g. 134, "use for rate or transform and blend, respectively") is what
 *  decides which attributes each one drives — see FORMATS §27.1. */
struct Blend
{
    /** Whether this group is a blend. False on every ordinary group, which is
     *  what keeps the field free in the file and in `operator==`. */
    bool on = false;
    int steps = 5; // §7.21's 1–200: how many shapes go *between* the two
    Easing position;
    Easing attribute;

    /** §7.21 #4's Colour Blend Type. RGB walks the cube; the two HSL modes walk
     *  the hue circle the short way round or the long way, which is the whole
     *  reason the control exists — blue to yellow through green is a different
     *  ramp from blue to yellow through magenta and red. */
    enum Space { Rgb, HslShort, HslLong };
    Space colour = Rgb;

    /** Whether the line properties blend too (§7.21 #5). Off, every step takes
     *  the first object's stroke unchanged. */
    bool line = true;

    /** Tools ▸ Fit Blend to Curve (g. 135): the curve the steps are strung
     *  along, in the group's own local space. Empty means the straight line
     *  between the two objects, which is what a new blend is. */
    QVector<PathCmd> path;

    bool operator==(const Blend &o) const;
    bool operator!=(const Blend &o) const { return !(*this == o); }
};

QString blendSpaceName(Blend::Space s);
bool blendSpaceFromName(const QString &name, Blend::Space *out);

/** §7.23's replicate group (g. 71–72), as a field on a group holding the one
 *  object being repeated.
 *
 *  The copies are **generated on the way to the screen and never stored**, for
 *  the reason written out on `Blend` above: the guide's whole claim for this
 *  tool is that you can "at any time, return to the replicated objects to add
 *  or remove copies", which a one-off duplicate cannot do. Changing the column
 *  count is then an edit to one integer, the original stays the object you can
 *  still restyle and reshape, and every copy follows it. Release is what bakes
 *  them, and it is the only thing that does.
 *
 *  The copies are **translations of the original and nothing else**. The guide
 *  gives this tool one direction control — "rotate the boundary box to set the
 *  direction in which duplicates of your selection will be made" — so `angle`
 *  turns the *lattice*, not the copies on it; g. 71's flag of upright stars is
 *  what that looks like. Anything that also turned each copy would be the Clone
 *  Selection tool of §7.24, which has its own Rotate per copy and is a
 *  different feature on the same flyout. */
struct Replicate
{
    /** Whether this group is a replication. False on every ordinary group,
     *  which is what keeps the field free in the file and in `operator==`. */
    bool on = false;

    int columns = 1; // §7.23 #2's 1–200, the original's own column included
    int rows = 1;    // #3, likewise

    /** #4 and #5, in document pixels and never negative: the gap *between*
     *  neighbours, which is what the guide's "controllable inter-object
     *  spacing" says and is why 0 abuts the copies edge to edge rather than
     *  stacking them on top of each other. The pitch is therefore the
     *  original's own width or height plus this. */
    qreal hSpacing = 0;
    qreal vSpacing = 0;

    /** #6, in degrees: the direction the copies run in. */
    qreal angle = 0;

    /** #7 Group result. Read by Release and by nothing else, because until
     *  Release there is nothing to group or not group — the copies are
     *  generated and the original is already inside a group. On, Release leaves
     *  one group holding the original and its copies; off, it scatters them
     *  into the layer the group was in. */
    bool group = true;

    bool operator==(const Replicate &o) const;
    bool operator!=(const Replicate &o) const { return !(*this == o); }
};

/** §H's stencil (g. 136), as a field on a path node.
 *
 *  A stencil is a **card with shapes cut out of it**, and the node's own
 *  geometry is both: the first subpath is the card and the rest are the
 *  openings, filled even-odd. Nothing is stored twice — the opening region is
 *  the card minus what the node actually fills — so a stencil edited with the
 *  Node tool is still a stencil, and a stencil is an ordinary path to every
 *  part of the application that does not know what one is.
 *
 *  What the flag buys is the behaviour the guide describes: a stencil sits
 *  *over* the artwork, you paint across it, and Lift Stencil takes the card
 *  away and keeps only the paint that went through the openings. */
struct Stencil
{
    bool on = false;
    /** Which stencil of the library this came from, for the hint bar. A label,
     *  like Node::style — nothing looks it up. */
    QString name;

    bool operator==(const Stencil &o) const { return on == o.on && name == o.name; }
    bool operator!=(const Stencil &o) const { return !(*this == o); }
};

/** One entry of the Stencils panel's gallery.
 *
 *  Geometry and a name, which is all a stencil is: the built-in library is a
 *  table in Stencils.cpp rather than a pile of assets, and a stencil made from
 *  the selection is the same type stored in the document. */
struct StencilDef
{
    QString name;
    QString category;
    QVector<PathCmd> cmds; // subpath 0 is the card, the rest are its openings

    bool operator==(const StencilDef &o) const
    {
        return name == o.name && category == o.category && cmds == o.cmds;
    }
    bool operator!=(const StencilDef &o) const { return !(*this == o); }
};

/** One entry of the Brushes panel's gallery — FORMATS §30.
 *
 *  A brush here is a **nib and a rhythm**, not a bitmap: a shape, how often it
 *  is stamped along the stroke, and how much each stamp is allowed to differ
 *  from the last. That is a deliberate choice and not a shortcut. A stamped
 *  bitmap would have to be resampled for the screen, again for a 1200dpi
 *  print, and would arrive at an EPS as a pile of pixels; geometry is one
 *  definition that the canvas, both vector exporters, hit-testing and the
 *  gallery thumbnail all read, and it is resolution-independent by
 *  construction. It also keeps the library free: a brush is a row in a table
 *  rather than an asset, exactly like a stencil.
 *
 *  Every number is a multiple of the stroke width, so one brush looks like
 *  itself at 2pt and at 60pt.
 */
struct BrushDef
{
    /** The five nib shapes. Deliberately few — a brush's character comes from
     *  its rhythm far more than from the outline of one stamp. */
    enum class Nib { Round, Square, Diamond, Chisel, Star };

    QString name;
    QString category;
    Nib nib = Nib::Round;

    qreal aspect = 1.0;  // the nib's length along the stroke ÷ its width
    qreal angle = 0;     // the nib's own rotation, degrees
    /** Whether the nib turns with the stroke. False is what makes a pen
     *  calligraphic: a flat nib held at one angle is wide across the sweep and
     *  thin along it, and that is the whole effect. */
    bool follow = true;

    qreal spacing = 0.12;  // stamp pitch, × width
    qreal scatter = 0;     // perpendicular offset, ± this × width
    qreal sizeJitter = 0;  // ± this fraction of the width
    qreal angleJitter = 0; // ± this many degrees
    qreal dropout = 0;     // 0–1: how often a stamp is skipped entirely
    qreal taper = 0;       // 0–1: the fraction of the stroke each end narrows over
    qreal wave = 0;        // perpendicular sine, ± this × width
    qreal wavePitch = 4;   // stamps per wave cycle
    int bristles = 1;      // >1: the nib is a comb of this many strips
    /** The seed of the one pseudo-random stream every jitter above draws from.
     *  Stored, so a brush stroke looks the same on every repaint, in every
     *  export and on every machine — scatter that changed under a redraw would
     *  not be a brush, it would be a flicker. */
    int seed = 1;

    /** §7.16's Photo category: the image this brush stamps, or an empty one for
     *  the twenty-six that are a nib and a rhythm (FORMATS §30.10).
     *
     *  A `Doc::Bitmap` and not a type of its own, because §13.13 has already
     *  answered the only question a photo brush asks about its pixels: they are
     *  **referenced** out of `Document::assets` by content-addressed key, so a
     *  photograph used as a picture, as a fill and as a brush is one asset and
     *  one decode. Answering it twice was the mistake available here.
     *
     *  A built-in's `asset` is empty and its `name` keys the generator in
     *  Brushes.cpp instead — `Textures`' arrangement, for `Textures`' reason: a
     *  generator is code, so the library stays free of artwork and costs the
     *  binary nothing (docs/CLEAN-ROOM.md).
     *
     *  Two of the seven fields mean nothing here, and that is the reuse's whole
     *  cost, stated: a brush stroke's `scale` is its width and its `rotation`
     *  is its tangent, so the stroke supplies both. */
    Doc::Bitmap photo;

    /** Whether this brush stamps pixels — the one question the renderer, both
     *  vector exporters and the gallery cell each ask once. */
    bool isPhoto() const { return !photo.name.isEmpty() || !photo.asset.isEmpty(); }

    // ------------------------------------------- §30.12's brush editor ---
    //
    // The eight fields below are what a brush you *made* has and a built-in
    // leaves at its default, so a document written before §30.12 reads back
    // byte-identical. All eight are the editor's (FORMATS §30.12).

    /** How much of the source image is transparent margin, as a fraction of
     *  its width, trimmed off each end before it is mapped along the stroke.
     *
     *  A crop and not a resize: the pixels stay in the asset store exactly as
     *  they were exported, so trimming is re-editable and costs no second
     *  copy of the image. Bounded to 0.45 each, because a brush trimmed down
     *  to nothing is not a brush. */
    qreal trimLeft = 0;
    qreal trimRight = 0;

    /** The two dividing lines of a **three-part** brush, as fractions of the
     *  *trimmed* width: the head is everything before `headSplit`, the tail
     *  everything after `tailSplit`, and only the body between them repeats.
     *
     *  Fractions of the trimmed width rather than of the source's, so moving
     *  a trim slider does not silently move the dividers with it. `0` and `1`
     *  is one piece and the ordinary mapping, which is what every built-in
     *  has — the one long snake instead of several snakes is this. */
    qreal headSplit = 0;
    qreal tailSplit = 1;

    /** A floor under §C's pressure profile, 0–1: at 0.2 a stroke drawn at the
     *  lightest pressure still lays a fifth of the width rather than nothing.
     *
     *  A floor and not a remap, because that is what the control says — the
     *  rest of the profile is untouched above it. Inert on a stroke with no
     *  profile, which has no pressure to be insensitive to. */
    qreal minPressure = 0;

    /** Spray's horizontal jitter: how far along the stroke a stamp may slide
     *  from its place in the rhythm, ± this × the width.
     *
     *  Beside `scatter`, which is the same displacement across the stroke —
     *  one of the two was always missing, and a spray that could only scatter
     *  perpendicular laid its specks in visible ranks. */
    qreal jitterAlong = 0;

    /** The ink's own opacity, 0–1 — Spray's Opacity.
     *
     *  **Not** per-stamp alpha: §30.2 rejected that and still does. This is
     *  one number over the one path, so all four of §30.2's purchases are
     *  untouched and a 30% spray is still one object in an EPS, an SVG and a
     *  PDF. It multiplies the stroke's own paint rather than replacing it. */
    qreal opacity = 1.0;

    /** §7.16 #8's Repeat, as the brush's own answer: the mapping a stroke is
     *  given when this brush is applied to it.
     *
     *  A **default and not a second authority** — `Stroke::brushRepeat` is
     *  still the only value anything renders from, and the context bar still
     *  edits it per stroke (§30.10's argument is unchanged). What this buys is
     *  the thing a brush editor has to have: a brush you made as a tiling one
     *  arrives tiling, instead of arriving stretched until you find the
     *  drop-down. */
    BrushRepeat repeat = BrushRepeat::Stretch;

    /** Whether the dividers actually cut the source into three. */
    bool isThreePart() const { return headSplit > 0 || tailSplit < 1; }

    bool operator==(const BrushDef &o) const;
    bool operator!=(const BrushDef &o) const { return !(*this == o); }
};

QString brushNibName(BrushDef::Nib n);
bool brushNibFromName(const QString &name, BrushDef::Nib *out);

/** One pressure profile — a width along the stroke, which is what §C's
 *  Pressure Profile drops and §G's Pressure panel both name (FORMATS §35).
 *
 *  In Doc.h rather than in Pressure.h, where it began, for exactly the reason
 *  `BrushDef` is: the Pressure panel's Save makes a profile a thing a
 *  *document* carries (`Document::profiles`), and `Stroke::profile` is a name,
 *  so a drawing that travelled without the profiles it was drawn with would
 *  arrive drawn with an even pen. `Pressure::Def` is an alias for this, so the
 *  library's own vocabulary is unchanged. */
struct PressureDef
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

    bool operator==(const PressureDef &o) const;
    bool operator!=(const PressureDef &o) const { return !(*this == o); }
};

// ------------------------------------------------- §B's technical drawing ---

/** One end of a dimension line or a connector — **not** `Editor::Anchor`,
 *  which is a corner of a selection's bounding box. Two different things that
 *  would both be called an anchor, so this one is not.
 *
 *  A point on the page, or a
 *  **connection point on an object**, which is the whole of what "connectors
 *  that stay attached" means (g. 52).
 *
 *  `node` of 0 is a free end and `at` is where it is, in the page's own space.
 *  Otherwise `at` is ignored and the end is wherever `port` of `node` has got
 *  to: that is the indirection, and it is the only reason a flowchart survives
 *  having its boxes dragged around. A node that has gone — deleted, or on
 *  another page — falls back to `at`, so a connector whose target is cut does
 *  not collapse to the origin while the delete is still undoable.
 *
 *  `port` of -1 means **whichever connection point is nearest the other end**,
 *  re-chosen every time either object moves. That is the default, and it is
 *  what makes a connector leave a box's right-hand side when you drag the box
 *  left of its neighbour instead of looping back around it. A port the user
 *  picked explicitly is held to. */
struct Pin
{
    int node = 0;
    int port = -1;
    QPointF at;

    bool operator==(const Pin &o) const
    {
        return node == o.node && port == o.port && at == o.at;
    }
    bool operator!=(const Pin &o) const { return !(*this == o); }
};

/** §7.25 #1's five sub-tools (g. 50–51). Auto measures the whole span between
 *  the two ends; the other three project it onto an axis, and Angular measures
 *  the angle at the first end rather than a length. */
enum class DimKind { Auto, Horizontal, Vertical, Slanted, Angular };

QString dimKindName(DimKind k);
bool dimKindFromName(const QString &name, DimKind *out);
QVector<DimKind> allDimKinds();

/** §7.25 #7: where the label sits relative to the dimension line. Centre
 *  breaks the line to make room for it, which is the convention a technical
 *  drawing uses and the reason this is not just an offset. */
enum class DimLabelPos { Above, Centre, Below };

QString dimLabelPosName(DimLabelPos p);
bool dimLabelPosFromName(const QString &name, DimLabelPos *out);

/** §B's dimension line: a measurement of the drawing, drawn on it (g. 50).
 *
 *  **Everything you can see is derived.** The node's `cmds` and the text in
 *  `label` are rebuilt from these fields and from whatever the two anchors
 *  currently resolve to, by `Measure::refresh`, which `Editor::apply` runs
 *  after every edit. So a dimension is not a drawing of a measurement that was
 *  true once — move the object it measures and the number changes, which is
 *  this phase's first acceptance test.
 *
 *  The lengths here (`extOffset`, `extOvershoot`, `lineOffset`, `labelSize`)
 *  are **page** measurements in document pixels, not ruler ones: at 1:50 a
 *  2mm gap between the object and its extension line is still 2mm of paper,
 *  for exactly the reason a stroke width is (Document::toRuler). The *measured
 *  value* is the one thing on a dimension line that goes through the drawing
 *  scale. */
struct Dimension
{
    DimKind kind = DimKind::Auto;
    Pin a, b;

    /** The unit the label is written in. `useDocUnit` is §7.25 #2's default —
     *  follow the document — and is a flag rather than a sentinel in `unit` so
     *  that switching the document's units carries a dimension line with it
     *  without forgetting a unit that was chosen on purpose. */
    bool useDocUnit = true;
    Geom::Unit unit = Geom::Unit::Mm;

    int precision = 2;      // §7.25 #3, 0–4 decimals
    bool showUnits = true;  // §7.25 #4
    QString prefix;         // §7.25 #5
    QString suffix;         // §7.25 #6

    DimLabelPos labelPos = DimLabelPos::Above;
    qreal labelSize = 8;    // §7.25 #8, points

    /** §7.25 #9 and #10: the gap left between the measured object and the
     *  start of the extension line, and how far the extension line carries on
     *  past the dimension line. Defaults are g. 51's 2mm and 1mm, in document
     *  pixels. */
    qreal extOffset = 7.559;
    qreal extOvershoot = 3.78;

    /** How far off the measured span the dimension line itself is drawn,
     *  positive meaning the side the label is on. Not a spec control: it is
     *  what the tool's own drag sets, the third point of g. 50's gesture. */
    qreal lineOffset = 30;

    Arrow arrow = Arrow::Arrow; // §7.25 #11

    /** The measured value as it is written on the drawing — **derived**, and
     *  stored only so that every consumer of a node (the renderer, the
     *  exporters, the Layers panel's row, a test) can read it without the
     *  document in hand. `Measure::refresh` is the one writer. */
    QString label;

    bool operator==(const Dimension &o) const;
    bool operator!=(const Dimension &o) const { return !(*this == o); }
};

/** §7.26 #1's three routings. Straight is the direct line; RightAngle is the
 *  flowchart elbow; Curved is the same elbow with its corners rounded into one
 *  continuous Bézier. */
enum class ConnKind { Straight, RightAngle, Curved };

QString connKindName(ConnKind k);
bool connKindFromName(const QString &name, ConnKind *out);

/** §7.26 #3: what a connector does where it crosses another one. */
enum class JumpStyle { None, Arc, Gap, Square };

QString jumpStyleName(JumpStyle j);
bool jumpStyleFromName(const QString &name, JumpStyle *out);

/** §B's connector: a line between two objects that stays between them (g. 52).
 *
 *  Derived in exactly the sense `Dimension` is, and for the same reason — the
 *  route is recomputed from the two anchors after every edit, so dragging a
 *  flowchart node drags every connector on it. The second acceptance test of
 *  this phase is twenty nodes dragged around with nothing detaching.
 *
 *  `routeAround` is §7.26 #2 and is the one expensive field: with it on, a
 *  right-angled route that would pass through an object is pushed out around
 *  it. See `Measure::route` for what that costs and what it does not promise. */
struct Connector
{
    ConnKind kind = ConnKind::RightAngle;
    Pin from, to;

    bool routeAround = true;        // §7.26 #2
    JumpStyle jump = JumpStyle::Arc; // §7.26 #3
    qreal cornerRadius = 3;          // §7.26 #4, document pixels

    Arrow startCap = Arrow::None;    // §7.26 #5
    Arrow endCap = Arrow::Arrow;     // §7.26 #6

    /** The connector's own text, riding at the middle of the route. Not a
     *  measurement, so unlike a dimension's it is typed rather than derived —
     *  but it is laid out from here for the same reason, so that one filled
     *  path is the whole of what a connector is. */
    QString label;
    qreal labelSize = 8; // points

    bool operator==(const Connector &o) const;
    bool operator!=(const Connector &o) const { return !(*this == o); }
};

/** §I's **per-object keyframe**: one object's own key at a time no document
 *  keyframe sits on (FORMATS §21.11).
 *
 *  `ms` is an offset into the segment that *starts* at the keyframe the node
 *  lives on — the same framing easing already uses — so editing another
 *  keyframe's duration never drags a key out from under the pose it was set
 *  for.
 *
 *  A key holds **only what tweens**: the transform, the geometry, the opacity
 *  and the two paints, which is exactly `Doc::mixNode`'s list, plus an easing
 *  map for the sub-segment that leaves it. Everything else — the text body,
 *  the pixels, the effect stack, the children — is read off the live object, so
 *  editing an object after keying it does not resurrect the body it had when
 *  the key was taken. */
struct ObjectKey
{
    int ms = 0;
    QTransform t;
    qreal opacity = 1.0;
    qreal w = 0, h = 0, rx = 0;
    QPointF p1, p2;
    QVector<PathCmd> cmds;
    Paint fill;
    Stroke stroke;
    QMap<QString, Easing> easing;

    bool operator==(const ObjectKey &o) const;
    bool operator!=(const ObjectKey &o) const { return !(*this == o); }
};

/** §10.3's Blend Mode: how an object's colours combine with what is already
 *  underneath it (g. 97). The spec's "Normal + 15 modes", named rather than
 *  counted.
 *
 *  Not to be confused with `Doc::Blend`, which is §H's blend *group* — two
 *  objects with generated steps between them. The collision is the guide's,
 *  not ours; this one is the compositing operator and is spelled `blendMode`
 *  everywhere it appears.
 *
 *  The order is the drop-down's order, and the first eleven are the
 *  **separable** modes — they work one channel at a time. The last four are
 *  **non-separable**: Hue, Saturation, Colour and Luminosity each read all
 *  three channels of both colours at once, which is why `separable()` exists
 *  and why the renderer cannot treat the two halves identically. */
enum class BlendMode {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColourDodge,
    ColourBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Hue,
    Saturation,
    Colour,
    Luminosity,
};

/** The sixteen in drop-down order, as the Colour tab shows them. */
QStringList blendModeNames();
QString blendModeName(BlendMode m);
/** @a name back to a mode. False — and @a out untouched — for anything not in
 *  `blendModeNames()`, so an unknown mode in a file degrades to whatever the
 *  caller already had rather than to a silent Normal. */
bool blendModeFromName(const QString &name, BlendMode *out);

/** Whether @a m works one colour channel at a time. The eleven that do are
 *  exactly the ones with a closed-form per-channel formula; the four that do
 *  not have to take both colours apart into hue, saturation and luminosity. */
bool blendModeSeparable(BlendMode m);

struct Node
{
    int id = 0;
    QString name;
    NodeType type = NodeType::Rect;
    QTransform t;      // local to the parent
    bool visible = true;
    bool locked = false;
    qreal opacity = 1.0;

    /** §10.3's Blend Mode. `Normal` is source-over, which is what every object
     *  did before this field existed — and the renderer still takes the plain
     *  path for it, so a document that uses no blend mode renders byte-identical
     *  to one from a build without the feature (FORMATS §13.17).
     *
     *  On a group it composites the group as a *unit*: the children blend
     *  against each other inside the group's own layer, and the finished layer
     *  blends with the page. Otherwise a group's mode would apply once per
     *  child and the result would depend on how the objects happen to be
     *  nested rather than on what you can see. */
    BlendMode blendMode = BlendMode::Normal;

    /** §7.15's **bitmap transparency**: an alpha field multiplied into this
     *  object's own alpha (FORMATS §13.18). Default-constructed — no name and
     *  no asset — is no mask, which is what `masked()` asks.
     *
     *  A `Doc::Bitmap` and not a type of its own, because a mask asks the same
     *  three questions a bitmap *fill* and a photo brush already ask — which
     *  pixels, at what scale, turned how far — and §7.15 #8 and #9 are
     *  `scale` and `rotation` by those names. The pixels are in
     *  `Document::assets` like every other image in the drawing (§13.13), so a
     *  photograph used as a fill and as a mask is one asset and one decode.
     *
     *  Note what this field is *not*: the Transparency panel's **gradient**
     *  half is still a gradient whose stops carry alpha, on `fill`, exactly as
     *  §13.2 says. A ramp is expressible as a paint and a bitmap alpha field is
     *  not, which is the whole of why one of the two needed a field and the
     *  other did not. */
    Doc::Bitmap transparency;

    // rect, ellipse
    qreal w = 0, h = 0, rx = 0;
    // line
    QPointF p1, p2;
    // path — and the baseline path of a text-on-a-path node
    QVector<PathCmd> cmds;
    bool evenOdd = true;
    // text
    TextBody text;
    // picture — the frame is w × h, like a rect's
    Picture pic;

    /** §7.20's Clip to Shape: a local-space outline the node is drawn through,
     *  empty for none. Live and reversible, which is the whole distinction the
     *  Crop tool's two modes draw — Crop to Shape edits the picture's own crop
     *  rect and cannot be undone except by Release Crop, while a clip leaves
     *  every pixel and every child where it was. Applies to a group too. */
    QVector<PathCmd> clip;

    Paint fill;
    Stroke stroke;

    /** §H's live, re-editable, reorderable effect stack, applied bottom of the
     *  list first. Nothing is baked: the stack is run on the way to the screen
     *  every repaint, which is what makes switching an effect off restore
     *  exactly the artwork that was there before it. */
    QVector<Fx::Effect> effects;

    /** The graphic style this object was last given, or empty. Only a label —
     *  the appearance it applied is in `fill`, `stroke` and `effects` like any
     *  other — so Detach Style is a one-field edit that changes nothing you can
     *  see, and a file from a build with a different style library still opens
     *  looking right. */
    QString style;

    /** §I: whether this object interpolates between keyframes, or snaps — the
     *  Storyboard panel's per-object Tween toggle (FORMATS §21.3). */
    bool tween = true;

    /** Per-attribute easing for the segment that *starts* at this keyframe,
     *  keyed by easingAttributes(). An attribute with no entry is linear. */
    QMap<QString, Easing> easing;

    /** §I's per-object keys inside this keyframe's segment, ascending by time
     *  and never at 0 or at the segment's end — those two are the keyframes
     *  themselves (FORMATS §21.11). Empty for all but a keyed object, which is
     *  why an animation with no per-object keys tweens through exactly the code
     *  it did before they existed. */
    QVector<ObjectKey> keys;

    /** The Actions panel's rows. Stored, never fired (FORMATS §21.9). */
    QVector<Action> actions;

    /** §H's blend, when this group is one (g. 134). Ignored on every other
     *  node type, and on a group that does not hold exactly two children. */
    Blend blend;

    /** §7.23's replication, when this group is one (g. 71). Ignored on every
     *  other node type, and on a group that does not hold exactly the one
     *  object being repeated. */
    Replicate replicate;

    /** §H's stencil, when this path is one (g. 136). Ignored on every other
     *  node type. */
    Stencil stencil;

    /** §B's dimension line, when this node is one. Ignored on every other
     *  type — the same arrangement `blend`, `stencil` and `warp` already use,
     *  rather than a ninth variant union. */
    Dimension dim;

    /** §B's connector, when this node is one. */
    Connector conn;

    /** §H's warp: perspective, envelope or Instant 3D, laid over this object's
     *  own outline (FORMATS §29).
     *
     *  Like the effect stack and a blend's steps, nothing is baked — the warp
     *  is applied by `path()` on the way out, so the geometry beside it is
     *  still the geometry you drew. That is what makes Reset Warp a one-field
     *  edit and reshaping a warped object with the Node tool reshape what goes
     *  *into* the warp. */
    Warp warp;

    QVector<Node> children; // group

    bool operator==(const Node &o) const;
    bool operator!=(const Node &o) const { return !(*this == o); }

    /** The outline in local space, through the warp. Empty for a group. */
    QPainterPath path() const;

    /** A key at @a ms holding this object's current pose and easing — what the
     *  Storyboard panel's Key Object records (FORMATS §21.11). */
    ObjectKey keyAt(int ms) const;

    /** This object wearing @a k: a copy with the key's attributes substituted
     *  and everything a key does not hold left exactly as it is. */
    Node wearing(const ObjectKey &k) const;

    /** The clip outline in local space, or an empty path for no clip. Through
     *  the warp as well: a clip is measured against the artwork, so a clip
     *  that stayed behind while the outline moved would mask the wrong part of
     *  the object. */
    QPainterPath clipPath() const;

    /** @a p through this node's warp, or @a p unchanged when there is none.
     *
     *  Public because text is the one type whose outline needs the document —
     *  a continuation frame cannot shape its own text — so the renderer builds
     *  that outline itself and has to be able to put it through the same warp
     *  `path()` would have. */
    QPainterPath warped(const QPainterPath &p) const;

    /** This object's bounds with the warp taken off: the box a new warp is
     *  measured against. */
    QRectF unwarpedBounds() const;

    /** Local bounds, stroke excluded. A group unions its mapped children — and
     *  a blend group unions its generated steps too, because with Fit Blend to
     *  Curve those steps leave the box its two endpoints make. */
    QRectF localBounds() const;

    /** Whether `transparency` names a mask at all. A name *or* an asset is
     *  enough: a gallery entry carries only a name until it is applied and the
     *  pixels enter the store, which is the arrangement a bitmap fill already
     *  has (§13.13). */
    bool masked() const { return !transparency.name.isEmpty() || !transparency.asset.isEmpty(); }

    /** True when this node is a blend the generator can actually run: a group,
     *  switched on, with exactly the two objects a blend is between. */
    bool isBlend() const;

    /** True when this node is a replication the generator can actually run: a
     *  group, switched on, holding exactly the one object being repeated.
     *
     *  One child and not several for the reason the guide gives in step 1 —
     *  "remember to size the object to be replicated", and, for the spacing
     *  mode, "ensure that the replicated objects are selected and grouped".
     *  Several objects are grouped first and the group is what repeats, which
     *  is one rule rather than two and makes the cell a box somebody can see. */
    bool isReplicate() const;

    /** True when this node is a stencil: a path, switched on, with a card and
     *  at least one opening cut in it. */
    bool isStencil() const;

    /** The card alone — the stencil's first subpath, in local space. Empty for
     *  a node that is not a stencil. */
    QPainterPath stencilCard() const;

    /** What the stencil lets through: the card minus everything the node
     *  fills, in local space. This is *derived*, never stored, which is what
     *  keeps a stencil edited with the Node tool honest. */
    QPainterPath stencilOpening() const;
};

/** §H's generated blend steps, back to front, in the group's own local space.
 *
 *  Declared here and defined in Blend.cpp, so that Node::localBounds can ask
 *  for them without the scene graph having to know how a morph works. Empty
 *  for anything that is not a blend group. The nodes come back with id 0: they
 *  are not in the document, cannot be selected and are never written to a
 *  file. Release is the one operation that turns them into real objects. */
QVector<Node> blendSteps(const Node &group);

/** §7.23's generated copies, back to front, in the group's own local space —
 *  the original's own cell excluded, since the original is a real child.
 *
 *  Declared here and defined in Replicate.cpp for the reason `blendSteps` is,
 *  and the nodes come back on the same terms: id 0, locked, not in the document
 *  and never written to a file. Empty for anything that is not a replication. */
QVector<Node> replicateCopies(const Node &group);

/** The box every copy of @a group lies in, in the group's own local space, or a
 *  null rectangle when it is not a replication.
 *
 *  Separate from `replicateCopies` and **not** written in terms of it, which is
 *  the one place this feature cannot copy `Blend`: `localBounds()` is asked for
 *  on every hit-test, every marquee and every paint, and §7.23 allows 200
 *  columns by 200 rows. Generating 40 000 nodes to measure a rectangle would
 *  make bounds the most expensive call in the application. Every copy is a
 *  translation of one box by a lattice offset, so the four corner cells bound
 *  all of them exactly — see FORMATS §41.2. */
QRectF replicateBox(const Node &group);

/** One entry of the Gallery panel's grid — FORMATS §36.
 *
 *  A design is a whole **object**, not an outline: it carries fills, strokes
 *  and, when it is more than one shape, a group. That is the difference between
 *  this and the `StencilDef` above, and it is why the artwork is a `Node`
 *  rather than a path — a drop onto the page has to give you the coloured thing
 *  the thumbnail showed.
 *
 *  Held in a **unit box**: the artwork fits (0,0)–(1,1), so `Gallery::nodeFor`
 *  is the one place a design becomes a size on the page. One stored at whatever
 *  size it happened to be drawn at would come out of the gallery bigger or
 *  smaller than its neighbours for no reason anybody could see.
 *
 *  Defined after `Node` because it holds one by value. */
struct DesignDef
{
    QString name;
    QString folder;
    QString category;
    Node node;

    bool operator==(const DesignDef &o) const
    {
        return name == o.name && folder == o.folder && category == o.category && node == o.node;
    }
    bool operator!=(const DesignDef &o) const { return !(*this == o); }
};

struct Layer
{
    int id = 0;
    QString name;
    bool visible = true;
    bool locked = false;
    QVector<Node> children; // children[0] is the bottom of the stack

    bool operator==(const Layer &o) const;
    bool operator!=(const Layer &o) const { return !(*this == o); }
};

/** A graphic style: UI-SPEC §10.3's Styles panel and Format ▸ Graphic Style.
 *
 *  A style is a *recipe*, not a link. Applying one writes its fill, its stroke
 *  and its effects onto the object and records the name in `Node::style`, and
 *  that is all the link ever is. So Detach Style clears one string and changes
 *  nothing you can see; a drawing opened in a build with a different style
 *  library still looks right; and editing an object that has a style does not
 *  have to decide whether it is "overriding" anything.
 *
 *  The three `sets` flags are what make a style composable: a Shadows style
 *  leaves the colour alone, a Textures style leaves the effects alone. */
struct Style
{
    QString name;
    QString category;
    QString subcategory;

    bool setsFill = false;
    Paint fill;
    bool setsStroke = false;
    Stroke stroke;
    bool setsEffects = false;
    QVector<Fx::Effect> effects;

    bool operator==(const Style &o) const;
    bool operator!=(const Style &o) const { return !(*this == o); }
};

/** One of the Swatch panel's own palettes — g. 93–94's "you can even create
 *  your own palettes and palette categories" (FORMATS §40).
 *
 *  A list of `Paint`, not of `QColor`, because the panel's Add button adds
 *  whatever the Fill swatch is holding and that can be a gradient, a pattern or
 *  a bitmap fill as easily as a colour — which is also what the guide's own
 *  figure means by a gradient palette. The cells the grid draws are paints
 *  either way, so there was no narrower type to pick.
 *
 *  The name is what the Palette drop-down shows and **nothing resolves it**:
 *  unlike `Node::style`, no object refers to the palette a colour came from, so
 *  renaming one here reaches nothing and cannot leave a dangling link. */
struct Palette
{
    QString name;
    /** The guide's "palette categories": a heading in the drop-down and in the
     *  Manager, carried per palette rather than as a second list, exactly as
     *  `Style::category` is. */
    QString category = QStringLiteral("Mine");
    QVector<Paint> paints;

    bool operator==(const Palette &o) const;
    bool operator!=(const Palette &o) const { return !(*this == o); }
};

struct Guide
{
    int id = 0;
    bool vertical = true; // a vertical guide sits at an x position
    qreal at = 0;

    bool operator==(const Guide &o) const
    {
        return id == o.id && vertical == o.vertical && qFuzzyCompare(at + 1, o.at + 1);
    }
};

struct Margins
{
    qreal left = 37.8, top = 37.8, right = 37.8, bottom = 37.8;
    bool operator==(const Margins &o) const;
};

/** §4 item 18's overlay — g. 165's "bounding box ... which can be resized,
 *  repositioned over the export area and shown/hidden".
 *
 *  A rectangle on the document, and deliberately **not** a layer as the guide
 *  calls it: a layer would appear in the Layers panel and in the drawing, and
 *  an overlay is neither. There are two, one per menu item, and what tells
 *  them apart is only who reads them — `Export ▸ Picture…`'s Selected area and
 *  `Print…`'s Overlay area.
 *
 *  `rect` outlives `visible` on purpose. Turning an overlay off must not
 *  forget where it was, or every trip through the menu would hand back the
 *  page instead of the region somebody aimed. A null rect means it has never
 *  been placed, and the page is the sensible first answer. */
struct Overlay
{
    bool visible = false;
    QRectF rect; // document pixels; null until it has been placed

    /** g. 166's Export Name: what the region is called, and the file name the
     *  export it feeds opens on. Empty means the document's own name, which is
     *  what `Export ▸ Picture…` offered before there was anywhere to type one.
     *
     *  A label and not a path: no directory and no suffix, because the format
     *  is chosen in the dialog and a name that carried `.png` would fight it.
     *  Only the Export Overlay has any use for one; the Print Overlay carries
     *  the field and nothing reads it, the same way both carry `rect`. */
    QString name;

    bool operator==(const Overlay &o) const
    {
        return visible == o.visible && rect == o.rect && name == o.name;
    }
    bool operator!=(const Overlay &o) const { return !(*this == o); }
};

struct Page
{
    int id = 0;
    QString name = QStringLiteral("Page 1");
    qreal width = 793.701;   // A4 portrait in document pixels
    qreal height = 1122.520;
    Margins margins;
    QVector<Guide> guides;
    int activeLayer = 0;
    QVector<Layer> layers;

    /** How long this page is shown for when it is a Stopframe frame or a
     *  Keyframe keyframe — milliseconds, 10–60000. A per-page duration is
     *  strictly more general than one document frame rate, and the Frames
     *  panel's Duration spin is the only thing that sets it (FORMATS §21.2).
     *  Ignored in Drawing and Presentation modes. */
    int duration = 100;

    /** Id of the master page painted underneath this one, or 0 for none. A
     *  master is itself a Page, held in Document::masters, so a master has
     *  layers and guides like any other page and needs no second model. A
     *  master never references a master; nothing enforces that beyond
     *  Editor::assignMaster refusing to set it. */
    int master = 0;

    bool operator==(const Page &o) const;
    bool operator!=(const Page &o) const { return !(*this == o); }

    QRectF rect() const { return QRectF(0, 0, width, height); }
};

struct Grid
{
    qreal spacing = 18.898; // 5mm
    int divisions = 5;
    bool visible = false;
    bool operator==(const Grid &o) const;
};

struct Snap
{
    bool enabled = true;
    bool toGrid = true;
    bool toGuides = true;
    bool toObjects = true;
    bool toPage = true;
    qreal radius = 7; // screen pixels
    bool operator==(const Snap &o) const;
};

/** g. 20's drawing scale: a ratio other than 1:1 between **page units**, which
 *  are the document's actual printing dimensions, and **ruler units**, which
 *  represent the real-world thing being depicted. A garden designed at one page
 *  centimetre to half a metre is `{true, 1, 50}` in centimetres.
 *
 *  Nothing in the artwork moves. A drawing scale changes what a measurement
 *  *says*, never where anything is — which is why Editor::setDrawingScale sits
 *  with setUnits and makes no undo entry, and why `enabled` is a field rather
 *  than `doc != real`: g. 20's "Scale Drawing" box can be unchecked without
 *  the ratio underneath it being forgotten. */
struct DrawingScale
{
    bool enabled = false;
    qreal doc = 1;  // Page Distance
    qreal real = 1; // Ruler Distance

    /** Ruler units per page unit — 1 when the drawing is not scaled. A
     *  Page Distance of zero would be a division by zero on every repaint, so
     *  it is refused here rather than validated at each of the call sites. */
    qreal factor() const;

    bool operator==(const DrawingScale &o) const;
};

/** UI-SPEC §14's four document modes. A lens on one document, not four
 *  document types: in Stopframe mode the pages are the frames, in Keyframe
 *  mode they are the keyframes, and switching discards nothing (FORMATS
 *  §21.1). */
enum class Mode { Drawing, Stopframe, Keyframe, Presentation };

QString modeName(Mode m);
bool modeFromName(const QString &name, Mode *out);
/** The label File ▸ Mode ▸ and File ▸ New ▸ use — "Stopframe Animation". */
QString modeMenuLabel(Mode m);

/** Document-level animation settings: the Frames panel's onion skinning and
 *  the loop flag the preview and the GIF carry (FORMATS §21.5). */
struct AnimSettings
{
    bool loop = true;
    bool onionSkin = false;
    int onionPrev = 1;
    int onionNext = 0;
    int defaultDuration = 100; // ms, what a new frame gets

    bool operator==(const AnimSettings &o) const;
    bool operator!=(const AnimSettings &o) const { return !(*this == o); }
};

/** One Presentation slide: a camera over the drawing, not a page (FORMATS
 *  §21.6). */
struct Slide
{
    int id = 0;
    QString name;
    int page = 0;    // the page the camera is over; 0 means the first
    QRectF camera;   // document space, at the document's slide ratio
    QString transition = QStringLiteral("Pan + Zoom");
    int transitionMs = 1000;
    int holdMs = 2000;
    QString reveal = QStringLiteral("All at once");

    bool operator==(const Slide &o) const;
    bool operator!=(const Slide &o) const { return !(*this == o); }
};

struct Document
{
    int schema = 1;
    QString title = QStringLiteral("untitled-1");
    Geom::Unit units = Geom::Unit::Mm;
    DrawingScale drawingScale;
    int activePage = 0;
    Grid grid;
    Snap snap;
    bool guidesVisible = true;
    /** §4 item 18's two overlays. On the document rather than on a page,
     *  because the things that read them are document-wide: the export
     *  region is one rectangle for the drawing, not one per page. */
    Overlay exportOverlay;
    Overlay printOverlay;
    int nextId = 1;
    QVector<Page> pages;

    /** Master pages. They are Pages, so everything that walks a page — the
     *  renderer, the thumbnails, the layer panel — works on a master with no
     *  second code path. */
    QVector<Page> masters;

    /** Whether activePage indexes `masters` rather than `pages`. Editing a
     *  master is therefore "the active list is the other one", which is why
     *  page() and layer() below are the only two functions that know. */
    bool editingMaster = false;

    /** The Layers panel's Edit All Layers. View state: it decides what
     *  hit-testing will pick up, not what the drawing contains. */
    bool editAllLayers = true;

    /** Embedded binary assets — the encoded bytes of every embedded picture
     *  and every cutout mask — keyed by a content hash of the bytes
     *  themselves. Content-addressed for two reasons: placing one photo twice
     *  stores it once, and an undo snapshot of a drawing full of photographs
     *  copies a QMap of shared QByteArrays rather than the pixels (FORMATS
     *  §16.2). In the file they are separate zip entries, not base64 inside
     *  document.json. */
    QMap<QString, QByteArray> assets;

    /** The Styles panel's My Styles. Kept in the document rather than in
     *  application settings, which is a deliberate difference: a drawing you
     *  send someone arrives with the styles it uses, and there is no hidden
     *  per-machine state for a style to disappear into. */
    QVector<Style> styles;

    /** The Stencils panel's own stencils — g. 136's "create your own stencils
     *  by dragging objects to the Stencils tab". In the document for the same
     *  reason My Styles is: a drawing you send someone arrives with what it
     *  was made from. */
    QVector<StencilDef> stencils;

    /** The Brushes panel's My Brushes. In the document for the same reason My
     *  Styles and My Stencils are, and here it is load-bearing rather than
     *  tidy: `Stroke::brush` is a *name*, so a drawing that travelled without
     *  the brushes it was drawn with would arrive drawn with the plain pen. */
    QVector<BrushDef> brushes;

    /** The Pressure panel's My Profiles (g. 59). In the document for exactly
     *  the reason My Brushes is, and just as load-bearing: `Stroke::profile` is
     *  a *name*, so a drawing that travelled without the profile it was drawn
     *  with would arrive drawn with an even pen. */
    QVector<PressureDef> profiles;

    /** The Swatch panel's My Patterns — g. 106's "create your own patterns from
     *  drawn shapes".
     *
     *  Unlike My Brushes this is a *convenience* and not load-bearing, because
     *  a pattern fill carries its own tile (`Doc::Pattern`): a drawing that
     *  arrived without this list would still paint every pattern on it
     *  correctly, you just could not reach for the tile again from the panel.
     *  Carried anyway, for the same reason the others are. */
    QVector<Pattern> patterns;

    /** The Swatch panel's My Palettes (FORMATS §40). In the document for the
     *  reason every list above is, and the storage question this answers is a
     *  real one: the guide's "create your own palettes" reads as per-machine
     *  state, and `designs` already took the other side of exactly that reading
     *  deliberately (§36.4). A palette is mixed *for* a drawing, and a palette
     *  of yours reaches another drawing through the Palette menu's Export… and
     *  Import… — an explicit move you can see, rather than a hidden per-machine
     *  store a palette can vanish into.
     *
     *  A convenience rather than load-bearing, like `patterns`: a paint carries
     *  everything it needs to render, so a drawing that arrived without this
     *  list still paints every object on it right — you just could not reach
     *  for the swatch again from the panel. */
    QVector<Palette> palettes;

    /** The pixel half of that list: bitmap fills made from the drawing rather
     *  than generated — g. 166's Make Bitmap Fill over the Export Overlay is
     *  the one thing that makes one (FORMATS §13.13, §34.3).
     *
     *  Unlike `patterns` this *is* load-bearing, and for the reason My Brushes
     *  is: a bitmap fill holds a key into `assets` and not its pixels, so an
     *  entry here is what keeps those pixels through `collectAssets()`. A fill
     *  made from the page and then not yet painted on anything would otherwise
     *  be collected on the first save — the region you aimed, encoded, and
     *  thrown away by the next Ctrl+S.
     *
     *  There is no new gallery category for it: `Textures::inDocument` already
     *  answers "the images this drawing can fill with", and a fill made from
     *  the page belongs in that answer beside the photographs on it. */
    QVector<Bitmap> bitmaps;

    /** The Gallery panel's My Designs — g. 53's "store your own designs in a My
     *  Designs section if you would like to reuse them".
     *
     *  Here the guide and this application disagree, and the disagreement is
     *  deliberate: g. 53 says a design of yours is "made available in any
     *  DrawPlus drawing", which is per-machine state. These ride in the
     *  document, like My Styles, My Stencils and My Brushes, for the reason
     *  that line gives every time — a drawing you send someone arrives with
     *  what it was made from, and there is no hidden per-machine store for a
     *  design to vanish into (FORMATS §36.4). */
    QVector<DesignDef> designs;

    // ------------------------------------------------------------- §I ---

    /** Which lens the document is seen through (FORMATS §21.1). */
    Mode mode = Mode::Drawing;
    AnimSettings anim;

    /** Presentation mode's slides, and which one the camera tool is on.
     *  activeSlide is view state and is not saved. */
    QVector<Slide> slides;
    int activeSlide = 0;
    QString slideRatio = QStringLiteral("16:9");

    /** Drop assets no picture references any more. Called on save, not on
     *  every edit: an undone delete has to be able to bring its pixels back. */
    void collectAssets();

    bool operator==(const Document &o) const;
    bool operator!=(const Document &o) const { return !(*this == o); }

    /** A fresh single-page, single-layer A4 document. */
    static Document blank();

    /** Ids come from the document, not a global, so undo rolls the counter
     *  back with the object it allocated (FORMATS §2). */
    int takeId() { return nextId++; }

    /** The page list being edited — `masters` when editingMaster, else `pages`. */
    const QVector<Page> &activeList() const { return editingMaster ? masters : pages; }
    QVector<Page> &activeList() { return editingMaster ? masters : pages; }

    const Page *page() const;
    Page *page();
    const Layer *layer() const;
    Layer *layer();

    /** The master assigned to the active page, or nullptr. Always nullptr
     *  while editing a master, so a master cannot paint itself. */
    const Page *activeMaster() const;

    const Page *masterById(int id) const;

    // ------------------------------------------------------ measurement ---

    /** A length in document pixels as the rulers and the measurement readouts
     *  show it: the document's units, scaled by the drawing scale (g. 20).
     *  `fromRuler` is its inverse, for a field the user types into.
     *
     *  These two are what "ruler units" means in UI-SPEC §12.1, and the pair
     *  every *position or size* readout goes through — the rulers, the status
     *  bar's cursor and selection lines, and the X/Y/W/H fields on the context
     *  row and in the geometry panel.
     *
     *  Deliberately **not** every length in the UI. A stroke width, a text
     *  inset and a paragraph's space-before are measurements of the printed
     *  page, not of the garden on it: at 1:50 a 2pt rule is still a 2pt rule,
     *  so those keep using Geom::toUnit directly and the SVG's `width="210mm"`
     *  stays the page's real printing size. */
    qreal toRuler(qreal px) const { return Geom::toUnit(px, units) * drawingScale.factor(); }
    qreal fromRuler(qreal value) const
    {
        return Geom::fromUnit(value / drawingScale.factor(), units);
    }
};

// ------------------------------------------------------------- navigation ---

/** Where a node sits: which layer, then the child index at each depth. */
struct NodeRef
{
    int page = -1;
    int layer = -1;
    bool master = false; // page indexes Document::masters rather than ::pages
    QVector<int> path;   // path.last() is the node's own index in its parent

    bool isValid() const { return page >= 0 && layer >= 0 && !path.isEmpty(); }
};

NodeRef locate(const Document &d, int id);
const Node *find(const Document &d, int id);
Node *find(Document &d, int id);

/** The parent's accumulated transform, i.e. everything above @a id. */
QTransform parentTransform(const Document &d, int id);

/** The node's own transform concatenated with every ancestor's. */
QTransform worldTransform(const Document &d, int id);

/** §H's warp on every ancestor group of @a id, conjugated into @a id's own
 *  local space (FORMATS §29.10). Empty when nothing above it is warped, which
 *  is the usual case and costs a walk of the path.
 *
 *  Why this and not a flag on the node: a child of a warped group is *drawn*
 *  somewhere its own geometry does not say, so the renderer, hit-testing, the
 *  selection frame and both exporters each need the mapping — and the node
 *  itself cannot know it, because it does not know its parents. */
WarpChain warpChainFor(const Document &d, int id);

/** Axis-aligned world bounds of one node, stroke excluded. */
QRectF worldBounds(const Document &d, int id);

/** Axis-aligned world bounds of a set of nodes; null if none resolve. */
QRectF worldBounds(const Document &d, const QVector<int> &ids);

/** Every node id in the document, bottom to top, groups before their children. */
QVector<int> allIds(const Document &d);

/** Raise nextId above every id present, whatever the file claimed (§4). */
void reseedNextId(Document *d);

} // namespace Doc
