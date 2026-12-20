#include "Scene.h"

#include "Arrows.h"
#include "Composite.h"

#include "doc/Blend.h"
#include "doc/Brushes.h"
#include "doc/Doubles.h"
#include "doc/Effects.h"
#include "doc/Pressure.h"
#include "doc/Raster.h"
#include "doc/Replicate.h"
#include "doc/TextLayout.h"

#include <QPaintDevice>
#include <QPainterPathStroker>
#include <QtMath>

#include <cmath>
#include <functional>

using namespace Doc;

namespace Scene {

namespace {

bool g_culling = true;
int g_culled = 0;
int g_considered = 0;

/** The rectangle being painted, in the space `base` maps into — which is the
 *  painter with no world transform, since every paint call below sets the
 *  world transform rather than concatenating onto it.
 *
 *  Qt's own clip is not enough on its own: during a widget paintEvent the clip
 *  is set on the paint *engine* and `QPainter::hasClipping()` is false, so the
 *  device's own extent is what there is to go on. Both are used where both
 *  exist, and an empty result means "cull nothing", never "cull everything" —
 *  a culling rect that came out wrong must lose the speed, not the artwork. */
QRectF paintedExtent(QPainter *p)
{
    const QPaintDevice *dev = p->device();
    if (!dev || dev->width() <= 0 || dev->height() <= 0)
        return QRectF();
    const qreal dpr = dev->devicePixelRatioF() > 0 ? dev->devicePixelRatioF() : 1.0;
    QRectF extent(0, 0, dev->width() / dpr, dev->height() / dpr);

    if (p->hasClipping()) {
        // Read with the world transform out of the way, so the clip comes
        // back in the same space as `extent`.
        p->save();
        p->setWorldTransform(QTransform(), false);
        const QRectF clip = p->clipBoundingRect();
        p->restore();
        if (!clip.isEmpty())
            extent = extent.intersected(clip);
    }
    // One pixel of slack, so a node whose edge lands exactly on the boundary
    // is kept rather than argued about in floating point.
    return extent.isEmpty() ? QRectF() : extent.adjusted(-1, -1, 1, 1);
}

/** Whether anything in @a n's subtree composites with what is beneath it, and
 *  so needs a backdrop to read. Asked once per page rather than per node: the
 *  off-screen surface it decides on is the page's, and a drawing with no blend
 *  mode anywhere must not pay for one. */
bool blendsAnywhere(const Node &n)
{
    if (n.blendMode != BlendMode::Normal)
        return true;
    for (const Node &c : n.children) {
        if (blendsAnywhere(c))
            return true;
    }
    return false;
}

bool blendsAnywhere(const Page &pg)
{
    for (const Layer &l : pg.layers) {
        if (!l.visible)
            continue;
        for (const Node &n : l.children) {
            if (blendsAnywhere(n))
                return true;
        }
    }
    return false;
}

/** How many device pixels one of @a p's current logical units is about to
 *  become — what a vector pattern's tile and a plasma's field have to be
 *  rendered at (`Doc::Pattern::image`, `Doc::Plasma::image`).
 *
 *  Read off the painter's own matrix rather than passed down from the
 *  viewport, so the canvas at 800%, the PNG export at 300dpi, the printer and
 *  a 60px page thumbnail each get the right answer without the renderer being
 *  told what it is drawing for. A gradient is resolution-free and ignores it,
 *  and so does a bitmap fill — that one has a resolution of its own, and the
 *  painter's matrix is what scales it (FORMATS §13.12). */
qreal pixelsPerUnit(const QPainter *p)
{
    const QTransform m = p->combinedTransform();
    return qMax(0.05, std::hypot(m.m11(), m.m12()));
}

QPen penFor(const Node &n, const QRectF &bounds, qreal ppu, const Document *d)
{
    if (n.stroke.paint.kind == Paint::None || (n.stroke.width <= 0 && !n.stroke.hairline))
        return QPen(Qt::NoPen);
    QPen pen(n.stroke.paint.brush(bounds, ppu, d), n.stroke.width);
    // A hairline is one device pixel whatever the zoom, which is Qt's cosmetic
    // pen — not a very thin scaled one, and not the same as width 0 either way.
    pen.setWidthF(n.stroke.hairline ? 0 : n.stroke.width);
    pen.setCosmetic(n.stroke.hairline);
    pen.setCapStyle(n.stroke.cap);
    pen.setJoinStyle(n.stroke.join);
    pen.setMiterLimit(qMax(1.0, n.stroke.mitre));
    if (!n.stroke.dash.isEmpty())
        pen.setDashPattern(n.stroke.dash); // already in multiples of the width
    return pen;
}

/** §10.3's Align stroke, as a clip. The stroke is drawn at double width and
 *  half of it clipped away, which puts the whole weight on one side of the
 *  outline without offsetting any geometry. */
bool clipForAlign(QPainter *p, const Node &n, const QPainterPath &shape)
{
    if (n.stroke.align == StrokeAlign::Centre || shape.isEmpty())
        return false;
    if (n.stroke.align == StrokeAlign::Inside) {
        p->setClipPath(shape, Qt::IntersectClip);
        return true;
    }
    QPainterPath outside;
    const qreal pad = qMax(n.stroke.width, 1.0) * 4;
    outside.addRect(shape.boundingRect().adjusted(-pad, -pad, pad, pad));
    p->setClipPath(outside.subtracted(shape), Qt::IntersectClip);
    return true;
}

void paintArrows(QPainter *p, const Node &n, const QRectF &bounds, const Document *d)
{
    // The heads are geometry, built once in Arrows and drawn here, in the SVG,
    // in the EPS and in the PDF from the same call.
    const QPainterPath heads = Arrows::outline(n);
    if (heads.isEmpty())
        return;
    p->save();
    p->setPen(Qt::NoPen);
    p->setBrush(n.stroke.paint.brush(bounds, pixelsPerUnit(p), d));
    p->drawPath(heads);
    p->restore();
}

/** A picture's pixels, into its frame. The image is already cropped, cut out,
 *  filtered and feathered by the time it gets here — Raster owns all of that —
 *  so this is the one place the raster pipeline touches the renderer.
 *
 *  §H's warp goes on the pixels and not just on the frame (FORMATS §29.11):
 *  `Doc::warpImage` is one call because the frame it is given and the mapping
 *  it is given are the same two the outline above went through. @a mapping is
 *  the *whole* of it — the picture's own warp as well as any inherited from a
 *  group — because there is no `path()` here to have applied the first half. */
void paintPicture(QPainter *p, const Node &n, const Document *d,
                  const Doc::WarpChain &mapping)
{
    const QRectF frame(0, 0, n.w, n.h);
    const QImage img = Raster::processed(d, n.pic, frame.size());
    if (img.isNull()) {
        // A linked picture whose file has gone. Drawn rather than skipped: a
        // silently empty frame is indistinguishable from a bug. Warped with
        // everything else, or the marker would be the one thing on the page
        // ignoring the warp.
        QPainterPath box;
        box.addRect(frame);
        p->setPen(QPen(QColor(0xc0, 0x39, 0x2b), 0));
        p->setBrush(QColor(0xc0, 0x39, 0x2b, 24));
        p->drawPath(mapping.map(box));
        p->drawLine(mapping.map(frame.topLeft()), mapping.map(frame.bottomRight()));
        p->drawLine(mapping.map(frame.topRight()), mapping.map(frame.bottomLeft()));
        return;
    }
    Doc::warpImage(p, img, frame, mapping);
}

void paintOne(QPainter *p, const Node &n, const QTransform &base, qreal opacity,
              const Document *d, const QRectF *cull = nullptr,
              const Doc::WarpChain &chain = Doc::WarpChain());

} // namespace

QRectF paintedBounds(const Node &n, const Document *d, const Doc::WarpChain &chain)
{
    QRectF r = n.type == NodeType::Text && !Doc::warpActive(n.warp) ? TextLayout::bounds(n, d)
                                                                   : n.localBounds();
    // A group above this one can be warped, and then the ink is not where the
    // node's own geometry says. The padding below is still in the node's own
    // units, which is the same approximation §29.5 already makes for a stroke.
    r = chain.mapRect(r);
    const qreal sw = n.stroke.paint.kind == Paint::None
            ? 0.0
            : (n.stroke.hairline ? 1.0 : qMax(0.0, n.stroke.width));
    const bool arrows = n.stroke.startArrow != Arrow::None || n.stroke.endArrow != Arrow::None;
    // A brush reaches further than its width: a scatter brush throws stamps
    // clear of the spine, and a long nib rotated across it sticks out by its
    // length rather than by its width (FORMATS §30.4). A double line reaches
    // further for the plainer reason that its outer stroke starts where a
    // single one would have ended (§30.11).
    const qreal pad = qMax(qMax(sw, Brushes::reachFor(n, d)), Doubles::reachFor(n.stroke, sw))
            + (arrows ? sw * 4 : 0.0) + 1.0;
    return r.adjusted(-pad, -pad, pad, pad);
}

namespace {

/** §H's effect stack, §10.3's Blend Mode and §7.15's bitmap transparency. The
 *  node is rasterised once into a padded offscreen layer, the stack is run over
 *  it, and the result is composited back in base space — which is why the whole
 *  thing is one wrapper rather than a change to every paint call.
 *
 *  The three share this path because they all need exactly what an effect
 *  needs: the object as finished pixels, separate from the page, before it
 *  meets the page. Compositing the fill and the stroke through the mode
 *  individually — which is what setting the mode on the painter would do —
 *  would blend an inside-aligned stroke against its *own* fill and call it the
 *  backdrop. A blend mode is a statement about the object against the drawing,
 *  and the layer is what makes "the object" a thing there is one of.
 *
 *  Two decisions worth knowing:
 *
 *  · **The layer is in device pixels, not document pixels.** Effect parameters
 *    are document lengths multiplied by the object's own world scale and the
 *    display's pixel ratio, so a 6px shadow is 6 document pixels at any zoom
 *    and is crisp on a 2× screen. A shadow that stopped scaling with the zoom
 *    would visibly detach from its object.
 *  · **Hit-testing ignores effects.** You grab the object, never its shadow;
 *    an effect is appearance, and a glow you cannot see the edge of would
 *    otherwise be a 20px dead zone around everything. */
void paintEffects(QPainter *p, const Node &n, const QTransform &base, qreal opacity,
                  const Document *d, const Doc::WarpChain &chain)
{
    const QTransform world = Geom::mul(base, n.t);
    const QRectF local = paintedBounds(n, d, chain);
    if (local.isEmpty())
        return;

    const Geom::Decomposed dec = Geom::decompose(world);
    const qreal worldScale = std::sqrt(qAbs(dec.scaleX * dec.scaleY));
    const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
    if (worldScale <= 1e-6 || dpr <= 0)
        return;

    const QMarginsF pad = Fx::padding(n.effects, local.size());
    const QRectF art = Geom::mapRect(world, local);
    const QRectF boxF = art.adjusted(-pad.left() * worldScale, -pad.top() * worldScale,
                                     pad.right() * worldScale, pad.bottom() * worldScale);
    const QRect box = boxF.toAlignedRect();
    const QSize pixels = QSize(int(std::ceil(box.width() * dpr)),
                               int(std::ceil(box.height() * dpr)));
    if (pixels.width() < 1 || pixels.height() < 1)
        return;

    // A deep zoom into a big glow can ask for a layer larger than the machine
    // will allocate. Drawing the object without its effects is wrong, but it is
    // the kind of wrong you can see and recover from; a failed allocation is
    // not.
    //
    // The blend mode and the transparency mask go with them, and have to: they
    // are the other two reasons this function was entered, so a fallback that
    // cleared only the effects would come straight back in here and keep
    // coming.
    const auto bareNode = [&n] {
        Node bare = n;
        bare.effects.clear();
        bare.blendMode = BlendMode::Normal;
        bare.transparency = Doc::Bitmap();
        return bare;
    };
    constexpr qint64 kMaxPixels = 64ll * 1024 * 1024;
    if (qint64(pixels.width()) * pixels.height() > kMaxPixels) {
        paintOne(p, bareNode(), base, opacity, d, nullptr, chain);
        return;
    }

    QImage layer(pixels, QImage::Format_ARGB32_Premultiplied);
    if (layer.isNull()) {
        paintOne(p, bareNode(), base, opacity, d, nullptr, chain);
        return;
    }
    layer.setDevicePixelRatio(dpr);
    layer.fill(Qt::transparent);

    {
        QPainter lp(&layer);
        lp.setRenderHint(QPainter::Antialiasing, true);
        lp.setRenderHint(QPainter::TextAntialiasing, true);
        Node bare = bareNode();
        // The object's own opacity is applied to the *composite*, not inside
        // the layer: a half-transparent object fades with its shadow rather
        // than showing its shadow through itself.
        bare.opacity = 1.0;
        const QTransform into = Geom::mul(Geom::scale(dpr, dpr),
                                          Geom::mul(Geom::translate(-box.x(), -box.y()), base));
        paintOne(&lp, bare, into, 1.0, d, nullptr, chain);
    }

    const QRectF artInLayer((art.x() - box.x()) * dpr, (art.y() - box.y()) * dpr,
                            art.width() * dpr, art.height() * dpr);
    Fx::apply(layer, n.effects, worldScale * dpr, artInLayer);

    // §7.15's bitmap transparency, **after** the effect stack (FORMATS §13.18).
    // The ordering is a real choice and it is `opacity`'s, three lines down and
    // written out above: a half-transparent object fades with its shadow rather
    // than showing its shadow through itself. A mask applied before the stack
    // would instead have the shadow cast by the faded object, which is the
    // picture you get if you think of a mask as part of the artwork rather than
    // as something done to the finished object.
    //
    // The mask resolves through `Paint::brush`, so a mask and a bitmap fill
    // made from one texture tile on one grid. Pixels that will not resolve mean
    // **no mask** rather than the paint's fallback colour — a grey wash over
    // everything is the one degradation worse than the feature being absent.
    if (n.masked()) {
        if (const QImage px = n.transparency.image(d); !px.isNull()) {
            const QTransform into = Geom::mul(
                    Geom::scale(dpr, dpr),
                    Geom::mul(Geom::translate(-box.x(), -box.y()), world));
            Composite::mask(layer, Paint::bitmap(n.transparency).brush(local, 1.0, d), into);
        }
    }

    p->save();
    p->setWorldTransform(QTransform(), false);
    Composite::blit(p, QPointF(box.topLeft()), layer, opacity * qBound(0.0, n.opacity, 1.0),
                    n.blendMode);
    p->restore();
}

/** Whether @a n can put ink inside @a cull. Conservative in the only direction
 *  that matters: the bounds used are the node's *painted* ones — the stroke
 *  straddles the outline and an arrowhead sticks out past the end — grown by
 *  whatever its effect stack adds, and a group's own bounds already contain
 *  its children's. A clip can only ever shrink what is drawn, so ignoring it
 *  here is safe too. */
bool mightBeVisible(const Node &n, const QTransform &base, const Document *d,
                    const QRectF &cull, const Doc::WarpChain &chain)
{
    const QRectF local = paintedBounds(n, d, chain);
    if (local.isNull())
        return true; // nothing to measure; draw it and find out
    const QTransform world = Geom::mul(base, n.t);
    QRectF box = Geom::mapRect(world, local);
    if (Fx::active(n.effects)) {
        const Geom::Decomposed dec = Geom::decompose(world);
        const qreal scale = std::sqrt(qAbs(dec.scaleX * dec.scaleY));
        const QMarginsF pad = Fx::padding(n.effects, local.size());
        box = box.adjusted(-pad.left() * scale, -pad.top() * scale, pad.right() * scale,
                           pad.bottom() * scale);
    }
    return box.intersects(cull);
}

void paintOne(QPainter *p, const Node &n, const QTransform &base, qreal opacity,
              const Document *d, const QRectF *cull, const Doc::WarpChain &chain)
{
    if (!n.visible || n.opacity <= 0)
        return;
    if (cull && !cull->isEmpty()) {
        ++g_considered;
        if (!mightBeVisible(n, base, d, *cull, chain)) {
            ++g_culled;
            return;
        }
    }
    // Any of the three reasons to need the object as its own pixels first
    // (FORMATS §13.17, §13.18).
    if (Fx::active(n.effects) || n.blendMode != BlendMode::Normal || n.masked()) {
        paintEffects(p, n, base, opacity, d, chain);
        return;
    }
    const QTransform world = Geom::mul(base, n.t);
    const qreal alpha = opacity * qBound(0.0, n.opacity, 1.0);

    if (n.type == NodeType::Group) {
        // A group's clip is in the group's own local space, so it has to be set
        // under `world` and before the children — which is also why the clip
        // lives on the node rather than being a property of the picture.
        const QPainterPath clip = chain.map(n.clipPath());
        if (!clip.isEmpty()) {
            p->save();
            p->setWorldTransform(world, false);
            p->setClipPath(clip, Qt::IntersectClip);
        }
        // §H's warp on a group, threaded down (FORMATS §29.10). This is the
        // whole of it: a group has no outline to warp, so its warp goes onto
        // the chain each child is drawn through, conjugated by that child's own
        // transform so the child carries on working in its own space.
        const auto into = [&](const Node &c) {
            paintOne(p, c, world, alpha, d, cull, chain.with(n.warp, c.t));
        };
        if (n.isBlend()) {
            // §H's blend. The two objects you blended are real children; what
            // goes between them is generated and nowhere stored, which is what
            // makes the step count an edit to one integer.
            for (const Node &c : blendPaintList(n))
                into(c);
        } else if (n.isReplicate()) {
            // §7.23's replication, on exactly the same terms: the object you
            // replicated is a real child and every copy of it is generated.
            for (const Node &c : replicatePaintList(n))
                into(c);
        } else {
            for (const Node &c : n.children)
                into(c);
        }
        if (!clip.isEmpty())
            p->restore();
        return;
    }

    // Whether anything stands between this node's geometry and where it is
    // drawn: its own warp, or one inherited from a group above it.
    const bool mapped = Doc::warpActive(n.warp) || !chain.isEmpty();

    // Text is the one type whose outline depends on more than the node: a
    // continuation frame cannot know where its text starts without the frames
    // before it, which is why the document comes this far down (FORMATS §15.2).
    // Built here, it has to go through the node's own warp by hand — `path()`
    // would have done that, and this is the one place that does not call it.
    const QPainterPath shape = n.type == NodeType::Line
            ? QPainterPath()
            : chain.map(n.type == NodeType::Text ? n.warped(TextLayout::outline(n, d))
                                                 : n.path());
    // Gradients are in bounding-box units, so every paint needs the node's own
    // local bounds — which is also why this is read once and passed down. A
    // warped text frame measures the warped glyphs: a gradient anchored to the
    // frame the text was typed in would start somewhere the object no longer is.
    const QRectF bounds = n.type == NodeType::Text
            ? (mapped ? shape.boundingRect() : TextLayout::bounds(n, d))
            : chain.mapRect(n.localBounds());

    p->save();
    p->setOpacity(alpha);
    p->setWorldTransform(world, false);

    if (const QPainterPath clip = chain.map(n.clipPath()); !clip.isEmpty())
        p->setClipPath(clip, Qt::IntersectClip);

    // The fill goes down first and unclipped: an inside-aligned stroke must not
    // take the fill with it. Glyphs are filled by exactly this code, which is
    // what gets text a gradient fill for free.
    // A pattern tile and a plasma field are the paints whose rendering depends
    // on the zoom, so the scale the painter is about to apply is measured once
    // here and handed to every paint below it. The document goes down with it,
    // for the one paint that keeps its pixels in the asset store (§13.13).
    const qreal ppu = pixelsPerUnit(p);

    if (n.fill.kind != Paint::None && n.type != NodeType::Line) {
        p->setPen(Qt::NoPen);
        p->setBrush(n.fill.brush(bounds, ppu, d));
        p->drawPath(shape);
    }

    // Pixels sit between the fill and the stroke: the fill shows through a
    // cut-out or a transparent PNG as a backdrop, and the outline the Line
    // panel gives a photograph is drawn on top of it rather than under it.
    if (n.type == NodeType::Picture)
        paintPicture(p, n, d, chain.with(n.warp));

    // §D's brush, where the pen would have gone. A brush stroke is *ink*, not
    // a pen: a filled outline whose width varies along the stroke and whose
    // edge is a rhythm of stamps (FORMATS §30). Nothing else changes — it
    // takes the same paint the pen would have taken, so a gradient or a
    // transparency ramp applies across the whole stroke, and the arrowheads
    // below still go on the ends.
    //
    // §C's pressure profile goes in the same slot, and only one of the two can
    // be in it: a brush already lays ink down, so a profiled *brush* stroke is
    // the brush's own stamps scaled by the curve (Brushes::outlineFor reads the
    // profile) rather than a second ribbon over the top (FORMATS §35.3).
    //
    // §7.16's Photo category is the one brush whose ink carries pixels, and
    // this is still one line: the ink is the same single filled path, and the
    // tone beside it is what the paint gets cut down to (FORMATS §30.10).
    // `toneFor` answers null for the other thirty-one brushes and for a
    // pressure ribbon, so `Brushes::paintInk` is the plain fill for all of them.
    const QPainterPath spine = n.type == NodeType::Line ? chain.map(n.path()) : shape;
    const QPainterPath ink = strokeInk(n, spine, d);
    if (!ink.isEmpty()) {
        Brushes::paintInk(p, ink, n.stroke.paint.brush(bounds, ppu, d),
                          Brushes::toneFor(n, spine, d, ppu), Brushes::inkOpacity(n, d));
    }

    const QPen pen = ink.isEmpty() ? penFor(n, bounds, ppu, d) : QPen(Qt::NoPen);
    if (pen.style() != Qt::NoPen) {
        p->save();
        const bool clipped = clipForAlign(p, n, shape);
        p->setPen(pen);
        p->setBrush(Qt::NoBrush);
        if (clipped) {
            // Double width, half clipped away: the visible edge then lands on
            // the outline instead of straddling it.
            QPen wide = pen;
            wide.setWidthF(pen.widthF() * 2);
            p->setPen(wide);
        }
        // A warped line is drawn where the mapping put it: `spine` has been
        // through it and `drawLine` would not have been. Unwarped, the two are
        // the same two points and the direct call is the cheaper one.
        if (n.type != NodeType::Line)
            p->drawPath(shape);
        else if (mapped)
            p->drawPath(spine);
        else
            p->drawLine(n.p1, n.p2);
        p->restore();
    }

    paintArrows(p, n, bounds, d);
    p->restore();
}

/** The node's own uniform scale, for turning a screen tolerance into a local
 *  one. The geometric mean handles non-uniform scales without favouring an
 *  axis. */
qreal nodeScale(const QTransform &world)
{
    const Geom::Decomposed d = Geom::decompose(world);
    const qreal s = std::sqrt(qAbs(d.scaleX * d.scaleY));
    return s > 1e-9 ? s : 1e-9;
}

bool hitsGeometry(const Node &n, QPointF local, qreal tol, const Document *d,
                  const Doc::WarpChain &chain)
{
    const bool filled = n.fill.kind != Paint::None;
    // §D's brush widens the grab region to the brush's whole reach, rather
    // than testing the ink itself (FORMATS §30.4). Deliberate, and the spray
    // brushes are the argument: their ink *is* a scatter of specks with gaps
    // between them, and a hit test that demanded one would leave most of a
    // stroke you can plainly see unclickable. The spine is what you drew, so
    // the region around it is what you reach for. A double line widens it the
    // same way and for a simpler reason: the gap between the two strokes is
    // empty, and you still grabbed the line by it (§30.11).
    const qreal nominal = n.stroke.hairline ? 1.0 : n.stroke.width;
    const qreal halfWidth = qMax(qMax(nominal / 2, Brushes::reachFor(n, d)),
                                 Doubles::reachFor(n.stroke, nominal));
    const qreal edge = tol + halfWidth;

    // §H's warp, ahead of the per-type shortcuts below. Each of those answers
    // from the geometry the object *says* — a rect from its box, an ellipse
    // from its own equation, text from its frame — and under a warp the
    // artwork is somewhere else entirely. Left to them, a warped object would
    // be grabbable in the empty space its box used to fill and not grabbable
    // where it is now drawn. Its outline is the only honest answer, and it is
    // the one the renderer put on screen.
    if ((Doc::warpActive(n.warp) || !chain.isEmpty()) && n.type != NodeType::Group) {
        QPainterPath path = chain.map(n.path());
        if (n.type == NodeType::Text) {
            // A text frame is hit anywhere inside it, which is the only way an
            // empty one can be picked up at all — so the warped frame goes in
            // alongside the warped glyphs.
            QPainterPath frame;
            frame.addRect(TextLayout::bounds(n, d));
            path.addPath(chain.map(n.warped(frame)));
        }
        // A frame is grabbable anywhere inside it whether or not it is filled,
        // and both types that work that way reach this branch: an empty text
        // frame could not be picked up at all otherwise, and a picture's is
        // §16.5's deliberate decision — a cut-out photograph is still
        // grabbable by the empty corner it used to fill.
        const bool inside = filled || n.type == NodeType::Text || n.type == NodeType::Picture;
        if (inside && path.contains(local))
            return true;
        QPainterPathStroker stroker;
        stroker.setWidth(qMax(0.01, 2 * edge));
        return stroker.createStroke(path).contains(local);
    }

    switch (n.type) {
    case NodeType::Rect: {
        const QRectF box(0, 0, n.w, n.h);
        if (filled)
            return box.adjusted(-edge, -edge, edge, edge).contains(local);
        // Unfilled: the outline only.
        const QVector<QPointF> c = {box.topLeft(), box.topRight(), box.bottomRight(),
                                    box.bottomLeft()};
        for (int i = 0; i < 4; ++i) {
            if (Geom::distanceToSegment(local, c.at(i), c.at((i + 1) % 4)) <= edge)
                return true;
        }
        return false;
    }
    case NodeType::Ellipse: {
        const qreal rx = n.w / 2, ry = n.h / 2;
        if (rx <= 0 || ry <= 0)
            return false;
        const qreal nx = (local.x() - rx) / rx;
        const qreal ny = (local.y() - ry) / ry;
        const qreal r = std::hypot(nx, ny);
        const qreal minR = qMin(rx, ry);
        if (filled)
            return r <= 1 + edge / minR;
        return qAbs(r - 1) * minR <= edge;
    }
    case NodeType::Line:
        return Geom::distanceToSegment(local, n.p1, n.p2) <= edge;
    case NodeType::Path: {
        const QPainterPath path = n.path();
        if (filled && path.contains(local))
            return true;
        QPainterPathStroker stroker;
        stroker.setWidth(qMax(0.01, 2 * edge));
        return stroker.createStroke(path).contains(local);
    }
    case NodeType::Text:
        // A frame is hit anywhere inside it, which is the only way an empty
        // frame can be picked up at all. Artistic text and text on a path are
        // hit by their inked box, for the same reason — and so is shape text,
        // whose box is where the glyphs landed inside its container, so the
        // container is still grabbable everywhere the text is not.
        return TextLayout::bounds(n, d).adjusted(-edge, -edge, edge, edge).contains(local);
    case NodeType::Picture:
        // The frame, not the opaque pixels. A cut-out photograph is still
        // grabbable by the empty corner it used to fill, which is deliberate:
        // the alternative is an object you can see a handle of and cannot
        // click (FORMATS §16.5).
        return QRectF(0, 0, n.w, n.h).adjusted(-edge, -edge, edge, edge).contains(local);
    case NodeType::Group:
        break;
    }
    return false;
}

int hitNode(const Node &n, const QTransform &parentWorld, QPointF docPt, qreal tolDoc,
            const Document *d, const Doc::WarpChain &chain = Doc::WarpChain())
{
    if (!n.visible)
        return 0;
    const QTransform world = Geom::mul(parentWorld, n.t);

    if (n.type == NodeType::Group) {
        // A group hits if any descendant does, and selects as a unit.
        // FORMATS §10: this is O(n) in the group's size on every pointer move,
        // and wants a cached bounds check in front of it when that matters.
        //
        // Its warp goes down the same way it does in the paint, and from the
        // same expression: a warped group has to be grabbable where it is drawn
        // and not where its children's own geometry says (§29.10).
        for (int i = n.children.size() - 1; i >= 0; --i) {
            const Node &c = n.children.at(i);
            if (hitNode(c, world, docPt, tolDoc, d, chain.with(n.warp, c.t)))
                return n.id;
        }
        // A blend's generated steps are the artwork between its two objects,
        // so clicking one has to pick up the blend. They are not in the
        // children, so testing only those would leave most of what you can see
        // unclickable.
        if (n.isBlend()) {
            for (const Node &step : blendSteps(n)) {
                // A step carries id 0 — it is not in the document — so it is
                // asked under the blend's own id, which is what it answers for.
                Node probe = step;
                probe.id = n.id;
                if (hitNode(probe, world, docPt, tolDoc, d, chain.with(n.warp, probe.t)))
                    return n.id;
            }
        }
        // §7.23's copies, for the same reason and under the same id: clicking a
        // copy picks up the replication, which is what g. 72's "select the
        // Replicate Tool and click the group" asks of the artwork a person can
        // actually see.
        if (n.isReplicate()) {
            for (const Node &copy : replicateCopies(n)) {
                Node probe = copy;
                probe.id = n.id;
                if (hitNode(probe, world, docPt, tolDoc, d, chain.with(n.warp, probe.t)))
                    return n.id;
            }
        }
        return 0;
    }

    bool invertible = false;
    const QTransform inv = world.inverted(&invertible);
    if (!invertible)
        return 0;
    const qreal tolLocal = tolDoc / nodeScale(world);
    return hitsGeometry(n, inv.map(docPt), tolLocal, d, chain) ? n.id : 0;
}

} // namespace

QPainterPath strokeInk(const Node &n, const QPainterPath &spine, const Document *d)
{
    if (const QPainterPath brush = Brushes::outlineFor(n, spine, d); !brush.isEmpty())
        return brush;
    if (const QPainterPath profiled = Pressure::outlineFor(n, spine, d); !profiled.isEmpty())
        return profiled;
    // §10.3's Double, third and last (FORMATS §30.11). Last because the Line
    // Style radio is a choice between seven and the three before it already
    // clear each other, so a stroke carrying both a brush and a gap arrived
    // from a file rather than from the panel — and a brush is the more
    // specific claim of the two.
    return Doubles::outlineFor(n, spine);
}

QPainterPath strokeInk(const Node &n, const Document *d)
{
    return strokeInk(n, n.path(), d);
}

void setCulling(bool on)
{
    g_culling = on;
}

bool culling()
{
    return g_culling;
}

int lastCulled()
{
    return g_culled;
}

int lastConsidered()
{
    return g_considered;
}

void paintPage(QPainter *p, const Document &d, const Page &page, const QTransform &base,
               const SoloSet *solo)
{
    // Whatever the caller already set up stays in force: the base matrix is
    // composed onto it rather than replacing it.
    const QTransform host = Geom::mul(p->worldTransform(), base);
    // Computed once per page rather than once per node: it is a property of
    // the painter, and it needs the world transform taken out of the way.
    const QRectF extent = paintedExtent(p);
    const QRectF cull = g_culling ? extent : QRectF();
    g_culled = 0;
    g_considered = 0;

    // The master is underneath, which is the whole point of one.
    const Page *master = d.masterById(page.master);
    const auto walk = [&](QPainter *into, const QTransform &at, const QRectF &region) {
        const auto layers = [&](const Page &src) {
            for (const Layer &l : src.layers) {
                if (!l.visible)
                    continue;
                for (const Node &n : l.children) {
                    // §12.6's solo mode. An invisible layer and a soloed-out
                    // object are skipped in the same place and for the same
                    // reason: neither is ink on this frame.
                    if (solo && !solo->contains(n.id))
                        continue;
                    paintOne(into, n, at, 1.0, &d, &region);
                }
            }
        };
        if (master)
            layers(*master);
        layers(page);
    };

    // §10.3's Blend Mode is a function of the pixels already underneath, so a
    // page that blends is composed into an off-screen surface and blitted in a
    // single pass. Two things make that necessary rather than tidy.
    //
    // **A widget cannot be read back.** `CanvasView::paintEvent` paints straight
    // onto the widget, so on the canvas there is no backdrop to sample at all.
    //
    // **And the artwork is an isolated group** — which is why this happens even
    // when the surface *could* be read. The caller decides what is behind the
    // artwork: `renderPage` in the test suite fills white, the canvas has
    // already drawn the page and the furniture, a transparent PNG export has
    // filled nothing. Sampling whatever that happens to be would make Screen
    // against white paper and Screen against nothing two different pictures of
    // the same drawing, and the promise at the top of this file is that what
    // you export is what you saw. `paintArtwork` is artwork only — step 5 of
    // FORMATS §9's frame, where the page fill is step 3 — so the artwork
    // composites against itself on a transparent surface and that surface goes
    // over the paper. It is also what the reference application does: a blend
    // mode blends with other objects, not with the page.
    //
    // A drawing with no blend mode anywhere never allocates any of this.
    //
    // And neither does a **vector** target. Composing onto a printer or a PDF
    // writer would turn a page of curves into one big image because one object
    // on it blends, which is a far worse trade than the blend is worth — and it
    // is not this function's call to make. `Print::nodeUsesTransparency` counts
    // a blend mode, so a published page is either flattened deliberately, at a
    // stated resolution and reported, or written source-over (FORMATS §13.17).
    const QPaintDevice *dev = p->device();
    const bool vectorTarget = dev && dev->devType() == QInternal::Printer;
    if (!extent.isEmpty() && !vectorTarget
        && (blendsAnywhere(page) || (master && blendsAnywhere(*master)))) {
        const qreal dpr = dev && dev->devicePixelRatioF() > 0 ? dev->devicePixelRatioF() : 1.0;
        const QSize pixels(int(std::ceil(extent.width() * dpr)),
                           int(std::ceil(extent.height() * dpr)));
        // The same ceiling, and for the same reason, as the effect layer's: a
        // surface the machine will not allocate must cost the blend mode, not
        // the artwork. Falling through draws the page source-over.
        constexpr qint64 kMaxPixels = 64ll * 1024 * 1024;
        if (pixels.width() >= 1 && pixels.height() >= 1
            && qint64(pixels.width()) * pixels.height() <= kMaxPixels) {
            QImage surface(pixels, QImage::Format_ARGB32_Premultiplied);
            if (!surface.isNull()) {
                surface.setDevicePixelRatio(dpr);
                surface.fill(Qt::transparent);
                {
                    QPainter sp(&surface);
                    for (QPainter::RenderHint hint :
                         {QPainter::Antialiasing, QPainter::TextAntialiasing,
                          QPainter::SmoothPixmapTransform})
                        sp.setRenderHint(hint, p->testRenderHint(hint));
                    // `paintOne` replaces the world transform rather than
                    // concatenating onto it, so the ratio Qt installed for the
                    // surface has to be put back by hand — exactly as the
                    // effect layer does it.
                    const QTransform into = Geom::mul(
                            Geom::scale(dpr, dpr),
                            Geom::mul(Geom::translate(-extent.x(), -extent.y()), host));
                    // The culling rect has to go through the *same* two steps.
                    // `paintOne` measures a node through `into`, so on a 2×
                    // screen its boxes come out in the surface's device pixels
                    // while `cull` is still in the host's logical ones — and a
                    // cull rect half the size it should be culls artwork that
                    // is on the page.
                    const QRectF region = cull.isEmpty()
                            ? QRectF()
                            : QTransform::fromScale(dpr, dpr)
                                      .mapRect(cull.translated(-extent.topLeft()));
                    walk(&sp, into, region);
                }
                p->save();
                p->setWorldTransform(QTransform(), false);
                p->drawImage(extent.topLeft(), surface);
                p->restore();
                return;
            }
        }
    }

    walk(p, host, cull);
}

void paintArtwork(QPainter *p, const Document &d, const QTransform &base, const SoloSet *solo)
{
    if (const Page *page = d.page()) {
        // While a master is being edited it *is* the active page, and
        // Document::masterById(0) is null, so it paints alone.
        paintPage(p, d, *page, base, solo);
    }
}

void paintNode(QPainter *p, const Node &n, const QTransform &base, const Document *d)
{
    paintOne(p, n, Geom::mul(p->worldTransform(), base), 1.0, d);
}

int hitTest(const Document &d, QPointF docPt, qreal screenTolerance, qreal zoom)
{
    const Page *page = d.page();
    if (!page)
        return 0;
    const qreal tolDoc = screenTolerance / qMax(1e-6, zoom);
    for (int li = page->layers.size() - 1; li >= 0; --li) {
        const Layer &l = page->layers.at(li);
        if (!l.visible || l.locked)
            continue;
        // Edit All Layers off means exactly this: the other layers are still
        // drawn, but nothing on them can be picked up (§10.3, Layers).
        if (!d.editAllLayers && li != page->activeLayer)
            continue;
        for (int i = l.children.size() - 1; i >= 0; --i) {
            if (const int id = hitNode(l.children.at(i), QTransform(), docPt, tolDoc, &d))
                return id;
        }
    }
    return 0;
}

int hitTestInGroup(const Document &d, int groupId, QPointF docPt, qreal screenTolerance,
                   qreal zoom)
{
    const Node *g = find(d, groupId);
    if (!g || g->type != NodeType::Group)
        return 0;
    const qreal tolDoc = screenTolerance / qMax(1e-6, zoom);
    const QTransform world = worldTransform(d, groupId);
    // Everything warped above this group, and then the group's own warp as the
    // child is entered: resolving one level in must not lose the mapping the
    // artwork was drawn through.
    const Doc::WarpChain above = Doc::warpChainFor(d, groupId);
    for (int i = g->children.size() - 1; i >= 0; --i) {
        const Node &c = g->children.at(i);
        if (const int id = hitNode(c, world, docPt, tolDoc, &d, above.with(g->warp, c.t)))
            return id;
    }
    return 0;
}

QVector<int> hitTestAll(const Document &d, QPointF docPt, qreal screenTolerance, qreal zoom)
{
    QVector<int> out;
    const Page *page = d.page();
    if (!page)
        return out;
    const qreal tolDoc = screenTolerance / qMax(1e-6, zoom);
    for (int li = page->layers.size() - 1; li >= 0; --li) {
        const Layer &l = page->layers.at(li);
        if (!l.visible || l.locked)
            continue;
        if (!d.editAllLayers && li != page->activeLayer)
            continue;
        for (int i = l.children.size() - 1; i >= 0; --i) {
            if (const int id = hitNode(l.children.at(i), QTransform(), docPt, tolDoc, &d))
                out.push_back(id);
        }
    }
    return out;
}

namespace {

/** The marquee and the lasso differ only in the shape of the region, so they
 *  share the walk and take the enclosure test as an argument.
 *
 *  Fully enclosed, not merely touched: a region that grabbed everything it
 *  brushed past would be unusable in a dense drawing. */
QVector<int> enclosed(const Document &d, const std::function<bool(const QRectF &)> &contains)
{
    QVector<int> out;
    const Page *page = d.page();
    if (!page)
        return out;
    for (int li = 0; li < page->layers.size(); ++li) {
        const Layer &l = page->layers.at(li);
        if (!l.visible || l.locked)
            continue;
        if (!d.editAllLayers && li != page->activeLayer)
            continue;
        for (const Node &n : l.children) {
            if (!n.visible)
                continue;
            const QRectF b = n.t.mapRect(n.localBounds());
            if (!b.isNull() && contains(b))
                out.push_back(n.id);
        }
    }
    return out;
}

} // namespace

QVector<int> hitTestRect(const Document &d, const QRectF &docRect)
{
    const QRectF r = docRect.normalized();
    return enclosed(d, [&](const QRectF &b) { return r.contains(b); });
}

QVector<int> hitTestPath(const Document &d, const QPainterPath &lasso)
{
    return enclosed(d, [&](const QRectF &b) { return lasso.contains(b); });
}

} // namespace Scene
