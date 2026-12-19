#include "Svg.h"

#include "doc/Blend.h"
#include "doc/Brushes.h"
#include "doc/Curve.h"
#include "doc/Raster.h"
#include "doc/Replicate.h"
#include "doc/Shapes.h"
#include "doc/TextLayout.h"
#include "render/Arrows.h"
#include "render/Scene.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QFontMetricsF>
#include <QtMath>

#include <algorithm>

using namespace Doc;

namespace Svg {

namespace {

QString num(qreal v)
{
    // Six decimals is below a thousandth of a device pixel at any sane zoom,
    // and keeps the file from filling up with float noise.
    QString s = QString::number(v, 'f', 6);
    while (s.contains(QLatin1Char('.')) && (s.endsWith(QLatin1Char('0'))))
        s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    return s == QLatin1String("-0") ? QStringLiteral("0") : s;
}

QString matrixAttr(const QTransform &t)
{
    return QStringLiteral("matrix(%1 %2 %3 %4 %5 %6)")
            .arg(num(t.m11()), num(t.m12()), num(t.m21()), num(t.m22()), num(t.dx()),
                 num(t.dy()));
}

QString pathData(const QVector<PathCmd> &cmds)
{
    QStringList out;
    for (const PathCmd &c : cmds) {
        switch (c.k) {
        case 'M':
            out << QStringLiteral("M %1 %2").arg(num(c.p.x()), num(c.p.y()));
            break;
        case 'L':
            out << QStringLiteral("L %1 %2").arg(num(c.p.x()), num(c.p.y()));
            break;
        case 'C':
            out << QStringLiteral("C %1 %2 %3 %4 %5 %6")
                           .arg(num(c.c1.x()), num(c.c1.y()), num(c.c2.x()), num(c.c2.y()),
                                num(c.p.x()), num(c.p.y()));
            break;
        case 'Z':
            out << QStringLiteral("Z");
            break;
        default:
            break;
        }
    }
    return out.join(QLatin1Char(' '));
}

// --------------------------------------------------------------- the defs ---
//
// Gradients and arrowheads both have to live in <defs> and be referenced by id,
// so the writer walks the document once to collect them before it writes
// anything. Identical paints share one definition, which is what keeps a
// hundred objects on the same gradient from writing a hundred ramps.

/** A paint's identity as a string, so equal gradients collapse to one def. */
QString paintKey(const Paint &p)
{
    QStringList bits{paintKindName(p.kind), num(p.from.x()), num(p.from.y()), num(p.to.x()),
                     num(p.to.y())};
    for (const Stop &s : p.stops)
        bits << num(s.at) << s.colour.name(QColor::HexRgb) << num(s.alpha);
    if (p.isBitmap()) {
        // A bitmap's identity is the asset *and* its two knobs: the same photo
        // at two scales is two `<pattern>` elements, and twenty objects wearing
        // it at the same settings are one.
        bits << QStringLiteral("bmp") << p.bmp.asset << num(p.bmp.scale) << num(p.bmp.rotation)
             << QString::number(p.bmp.pixelSize.width())
             << QString::number(p.bmp.pixelSize.height()) << num(p.bmp.dpi);
    }
    if (p.isPlasma()) {
        // And a plasma's is its field and its ramp, both of which are already
        // above for the stops and here for the rest.
        bits << QStringLiteral("plas") << QString::number(p.plas.seed) << num(p.plas.scale)
             << num(p.plas.tile.width()) << num(p.plas.tile.height())
             << QString::number(p.plas.octaves) << num(p.plas.roughness)
             << (p.plas.ridged ? QStringLiteral("r") : QStringLiteral("f"));
    }
    if (p.isPatch()) {
        // And a patch's is its fill path. The stops are already above, and the
        // corners are in bounding-box units — which is what lets two objects
        // wearing the same three-colour fill share one def, exactly as two on
        // the same linear ramp do.
        bits << QStringLiteral("patch");
        for (const QPointF &c : p.corners)
            bits << num(c.x()) << num(c.y());
    }
    if (p.isPattern()) {
        // A pattern's identity is its tile *and* its four knobs: a brick at
        // 200% and the same brick at 100% are two `<pattern>` elements, and
        // two objects wearing the same brick at the same settings are one.
        bits << p.pat.name << num(p.pat.scale) << num(p.pat.spacing) << num(p.pat.rotation)
             << p.pat.ink.name(QColor::HexArgb) << p.pat.paper.name(QColor::HexArgb)
             << num(p.pat.tile.width()) << num(p.pat.tile.height()) << num(p.alpha);
        for (const PatternElement &e : p.pat.elements) {
            bits << (e.stroked ? QStringLiteral("s") : QStringLiteral("f")) << num(e.width)
                 << (e.paper ? QStringLiteral("p") : QStringLiteral("i"))
                 << pathData(e.cmds).remove(QLatin1Char(' '));
        }
    }
    return bits.join(QLatin1Char('|'));
}

QString arrowKey(Arrow a, const QColor &c, bool start)
{
    return QStringLiteral("%1|%2|%3").arg(arrowName(a), c.name(QColor::HexRgb),
                                          start ? QStringLiteral("s") : QStringLiteral("e"));
}

/** An effect stack's identity, so a hundred objects sharing a style write one
 *  `<filter>` rather than a hundred. */
QString effectStackKey(const QVector<Fx::Effect> &stack)
{
    QStringList bits;
    for (const Fx::Effect &e : stack) {
        if (!e.enabled)
            continue;
        bits << Fx::kindName(e.kind) << e.colour.name(QColor::HexArgb);
        for (const Fx::Param &p : Fx::schema(e.kind))
            bits << num(e.value(p.key));
    }
    return bits.join(QLatin1Char('|'));
}

/** Two device pixels per document unit, for the one thing in a drawing that is
 *  pixels and has no source resolution of its own to be faithful to: a photo
 *  brush's tone, which is generated (FORMATS §30.10). The same number
 *  `writePlasmaPattern` picks, for the same reason and stated the same way —
 *  the file has to choose one, and 2× is smooth at the size artwork is looked
 *  at. `Brushes::tone`'s own 4-megapixel cap keeps a page-long stroke bounded. */
constexpr qreal kToneResolution = 2.0;

struct Defs
{
    QMap<QString, QString> gradientIds; // paintKey -> "grad1"
    QMap<QString, Paint> gradients;     // id -> the paint
    QMap<QString, QString> arrowIds;    // arrowKey -> "arrow1"
    QMap<QString, Arrow> arrowShapes;
    QMap<QString, QColor> arrowColours;
    QMap<QString, bool> arrowStarts;
    QMap<QString, QString> filterIds;              // stack key -> "fx1"
    QMap<QString, QVector<Fx::Effect>> filters;    // id -> the stack
    QMap<QString, QString> patternIds;             // paintKey -> "pat1"
    QMap<QString, Paint> patterns;                 // id -> the paint

    QString gradient(const Paint &p)
    {
        const QString key = paintKey(p);
        if (!gradientIds.contains(key)) {
            const QString id = QStringLiteral("grad%1").arg(gradientIds.size() + 1);
            gradientIds.insert(key, id);
            gradients.insert(id, p);
        }
        return gradientIds.value(key);
    }

    QString pattern(const Paint &p)
    {
        const QString key = paintKey(p);
        if (!patternIds.contains(key)) {
            const QString id = QStringLiteral("pat%1").arg(patternIds.size() + 1);
            patternIds.insert(key, id);
            patterns.insert(id, p);
        }
        return patternIds.value(key);
    }

    QString filter(const QVector<Fx::Effect> &stack)
    {
        const QString key = effectStackKey(stack);
        if (!filterIds.contains(key)) {
            const QString id = QStringLiteral("fx%1").arg(filterIds.size() + 1);
            filterIds.insert(key, id);
            filters.insert(id, stack);
        }
        return filterIds.value(key);
    }

    /** §7.16's photo brushes, one per stroke and never shared: a tone is the
     *  photo mapped along *this* spine, so two strokes of the same brush do not
     *  have the same one (FORMATS §30.10). Counted rather than keyed off the
     *  node id, because a blend's generated steps are written out like any
     *  other object and carry an id that is not their own. */
    int inkMasks = 0;

    QString inkMask() { return QStringLiteral("inkmask%1").arg(++inkMasks); }

    /** §7.15's bitmap transparency, counted for `inkMask`'s reason: the
     *  `<pattern>` the mask is painted with *is* shared through `pattern()`,
     *  but the rectangle it is painted over is this object's bounds and so is
     *  not (FORMATS §13.18). */
    int nodeMasks = 0;

    QString nodeMask() { return QStringLiteral("alphamask%1").arg(++nodeMasks); }

    QString arrow(Arrow a, const QColor &c, bool start)
    {
        const QString key = arrowKey(a, c, start);
        if (!arrowIds.contains(key)) {
            const QString id = QStringLiteral("arrow%1").arg(arrowIds.size() + 1);
            arrowIds.insert(key, id);
            arrowShapes.insert(id, a);
            arrowColours.insert(id, c);
            arrowStarts.insert(id, start);
        }
        return arrowIds.value(key);
    }
};

void collectDefs(const Node &n, Defs *defs)
{
    // Effects apply to a group as a whole, so this is before the recursion and
    // not inside the leaf-only part below.
    if (Fx::active(n.effects))
        defs->filter(n.effects);
    // And so does a transparency mask, for the same reason (FORMATS §13.18).
    // The mask's own pixels go out as the `<pattern>` a bitmap *fill* of the
    // same texture would write — one definition shared by both, which is the
    // file saying what the renderer says.
    if (n.masked())
        defs->pattern(Paint::bitmap(n.transparency));
    if (n.type == NodeType::Group) {
        // A blend's generated steps are written out like any other object, so
        // their gradients and arrowheads need defs like any other object's.
        if (n.isBlend()) {
            for (const Node &c : blendPaintList(n))
                collectDefs(c, defs);
            return;
        }
        // §7.23's copies, likewise: a copy of a gradient-filled star needs the
        // gradient, and the original's own def is not enough — each copy is
        // written as its own element.
        if (n.isReplicate()) {
            for (const Node &c : replicatePaintList(n))
                collectDefs(c, defs);
            return;
        }
        for (const Node &c : n.children)
            collectDefs(c, defs);
        return;
    }
    // A patch is a gradient here and a `<pattern>` in the file: SVG 1.1 has no
    // element for a 2D fill path, so it goes out as the same raster the canvas
    // paints (FORMATS §13.16). The test is before `isGradient()` because a patch
    // answers both.
    if (n.fill.isPatch() && n.type != NodeType::Line)
        defs->pattern(n.fill);
    else if (n.fill.isGradient() && n.type != NodeType::Line)
        defs->gradient(n.fill);
    // All three textured kinds go out as a `<pattern>`, which is also all SVG
    // has to offer any of them: a tile of paths for a vector pattern, a tile
    // holding one `<image>` for a bitmap and for a plasma (FORMATS §13.12).
    if (n.fill.isTextured() && n.type != NodeType::Line)
        defs->pattern(n.fill);
    if (n.stroke.paint.kind == Paint::None)
        return;
    if (n.stroke.paint.isPatch())
        defs->pattern(n.stroke.paint);
    else if (n.stroke.paint.isGradient())
        defs->gradient(n.stroke.paint);
    if (n.stroke.paint.isTextured())
        defs->pattern(n.stroke.paint);
    const QColor head = n.stroke.paint.effective();
    if (n.stroke.startArrow != Arrow::None)
        defs->arrow(n.stroke.startArrow, head, true);
    if (n.stroke.endArrow != Arrow::None)
        defs->arrow(n.stroke.endArrow, head, false);
}

void writeGradient(QXmlStreamWriter *w, const QString &id, const Paint &p)
{
    const bool linear = p.kind == Paint::Linear;
    // Conical has no SVG equivalent at all. Writing it as a linear ramp along
    // the same axis is a visible approximation rather than a silent one: the
    // colours and the direction survive, the sweep does not. FORMATS §13.
    //
    // Square is the same bargain the other way up: a radial ramp about the same
    // centre, whose circle is the square's own inscribed circle, so the colours
    // and the size survive and the corners round off. `data-kind` carries the
    // kind back, which is what makes both lossless for this reader.
    w->writeStartElement(linear || p.kind == Paint::Conical ? QStringLiteral("linearGradient")
                                                            : QStringLiteral("radialGradient"));
    w->writeAttribute(QStringLiteral("id"), id);
    w->writeAttribute(QStringLiteral("gradientUnits"), QStringLiteral("objectBoundingBox"));
    if (linear || p.kind == Paint::Conical) {
        w->writeAttribute(QStringLiteral("x1"), num(p.from.x()));
        w->writeAttribute(QStringLiteral("y1"), num(p.from.y()));
        w->writeAttribute(QStringLiteral("x2"), num(p.to.x()));
        w->writeAttribute(QStringLiteral("y2"), num(p.to.y()));
    } else {
        const qreal r = std::hypot(p.to.x() - p.from.x(), p.to.y() - p.from.y());
        w->writeAttribute(QStringLiteral("cx"), num(p.from.x()));
        w->writeAttribute(QStringLiteral("cy"), num(p.from.y()));
        w->writeAttribute(QStringLiteral("r"), num(qMax(r, 1e-6)));
    }
    w->writeAttribute(QStringLiteral("data-kind"), paintKindName(p.kind));
    if (p.kind == Paint::Square) {
        // The one kind whose axis does not survive the element it is written
        // as: `cx`/`cy`/`r` carry the centre and the half-side, and a square's
        // handle carries an *angle* as well. Four numbers rather than lose it.
        w->writeAttribute(QStringLiteral("data-axis"),
                          QStringLiteral("%1 %2 %3 %4")
                                  .arg(num(p.from.x()), num(p.from.y()), num(p.to.x()),
                                       num(p.to.y())));
    }
    for (const Stop &s : p.stops) {
        w->writeStartElement(QStringLiteral("stop"));
        w->writeAttribute(QStringLiteral("offset"), num(s.at));
        w->writeAttribute(QStringLiteral("stop-color"), s.colour.name(QColor::HexRgb));
        if (!qFuzzyCompare(s.alpha, 1.0))
            w->writeAttribute(QStringLiteral("stop-opacity"), num(s.alpha));
        w->writeEndElement();
    }
    w->writeEndElement();
}

/** §7.14's vector pattern as one SVG `<pattern>` — geometry, not a raster, so
 *  the export is as crisp as the canvas at any size (FORMATS §13.12).
 *
 *  `patternUnits="userSpaceOnUse"` at x=0,y=0 is exactly what `Paint::brush`
 *  does: the tile is anchored to the object's own local origin, so the node's
 *  `transform` attribute carries the pattern with the object for free and one
 *  def serves every object wearing the same pattern.
 *
 *  The element set is written over the eight neighbouring tile positions as
 *  well as its own, for the same reason the raster tile is drawn that way —
 *  `<pattern>` clips its content to the tile, so a 45° hatch written once
 *  would export as a row of dashes. */
void writePattern(QXmlStreamWriter *w, const QString &id, const Paint &paint)
{
    const Doc::Pattern &pat = paint.pat;
    const QSizeF step = pat.pitch();
    const auto fold = [a = qBound(0.0, paint.alpha, 1.0)](const QColor &c) {
        return qBound(0.0, c.alphaF() * a, 1.0);
    };

    w->writeStartElement(QStringLiteral("pattern"));
    w->writeAttribute(QStringLiteral("id"), id);
    w->writeAttribute(QStringLiteral("patternUnits"), QStringLiteral("userSpaceOnUse"));
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("width"), num(step.width()));
    w->writeAttribute(QStringLiteral("height"), num(step.height()));
    if (!qFuzzyCompare(pat.rotation + 1, 1.0)) {
        w->writeAttribute(QStringLiteral("patternTransform"),
                          QStringLiteral("rotate(%1)").arg(num(pat.rotation)));
    }
    // Enough to rebuild the paint on the way back in, beside the geometry that
    // any other renderer reads. The same trick `data-kind` plays for a conical
    // gradient and `data-arrow` for an arrowhead.
    w->writeAttribute(QStringLiteral("data-pattern"), pat.name);
    w->writeAttribute(QStringLiteral("data-pattern-tile"),
                      QStringLiteral("%1 %2").arg(num(pat.tile.width()), num(pat.tile.height())));
    w->writeAttribute(QStringLiteral("data-pattern-scale"), num(pat.scale));
    w->writeAttribute(QStringLiteral("data-pattern-spacing"), num(pat.spacing));
    w->writeAttribute(QStringLiteral("data-pattern-rotation"), num(pat.rotation));
    w->writeAttribute(QStringLiteral("data-pattern-ink"), pat.ink.name(QColor::HexArgb));
    w->writeAttribute(QStringLiteral("data-pattern-paper"), pat.paper.name(QColor::HexArgb));

    if (pat.paper.alpha() > 0) {
        w->writeStartElement(QStringLiteral("rect"));
        w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
        w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
        w->writeAttribute(QStringLiteral("width"), num(step.width()));
        w->writeAttribute(QStringLiteral("height"), num(step.height()));
        w->writeAttribute(QStringLiteral("fill"), pat.paper.name(QColor::HexRgb));
        if (!qFuzzyCompare(fold(pat.paper) + 1, 2.0))
            w->writeAttribute(QStringLiteral("fill-opacity"), num(fold(pat.paper)));
        w->writeEndElement();
    }

    const QVector<PatternElement> items = pat.placed();
    // The tile's own cell first and labelled, so our own reader can find the
    // one copy of the geometry among the eight that are only there to stop
    // `<pattern>` clipping the edges.
    QVector<QPoint> cells{QPoint(0, 0)};
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx != 0 || dy != 0)
                cells.push_back(QPoint(dx, dy));
        }
    }
    for (const QPoint &cell : cells) {
        const int dx = cell.x();
        const int dy = cell.y();
        {
            if (items.isEmpty())
                break;
            w->writeStartElement(QStringLiteral("g"));
            if (dx == 0 && dy == 0) {
                w->writeAttribute(QStringLiteral("data-pattern-cell"),
                                  QStringLiteral("origin"));
            } else {
                w->writeAttribute(QStringLiteral("transform"),
                                  QStringLiteral("translate(%1,%2)")
                                          .arg(num(dx * step.width()), num(dy * step.height())));
            }
            for (const PatternElement &e : items) {
                const QColor c = e.paper ? pat.paper : pat.ink;
                if (c.alpha() == 0)
                    continue;
                w->writeStartElement(QStringLiteral("path"));
                w->writeAttribute(QStringLiteral("d"), pathData(e.cmds));
                if (e.stroked) {
                    w->writeAttribute(QStringLiteral("fill"), QStringLiteral("none"));
                    w->writeAttribute(QStringLiteral("stroke"), c.name(QColor::HexRgb));
                    w->writeAttribute(QStringLiteral("stroke-width"), num(qMax(0.01, e.width)));
                    w->writeAttribute(QStringLiteral("stroke-linecap"), QStringLiteral("round"));
                    w->writeAttribute(QStringLiteral("stroke-linejoin"), QStringLiteral("round"));
                    if (!qFuzzyCompare(fold(c) + 1, 2.0))
                        w->writeAttribute(QStringLiteral("stroke-opacity"), num(fold(c)));
                } else {
                    w->writeAttribute(QStringLiteral("fill"), c.name(QColor::HexRgb));
                    if (e.evenOdd)
                        w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("evenodd"));
                    if (!qFuzzyCompare(fold(c) + 1, 2.0))
                        w->writeAttribute(QStringLiteral("fill-opacity"), num(fold(c)));
                }
                w->writeEndElement();
            }
            w->writeEndElement();
        }
    }
    w->writeEndElement();
}

/** A PNG data URI of @a img, which is how an `<image>` travels in a
 *  self-contained SVG. The same encoding `writeImage` uses for a picture node. */
QString dataUri(const QImage &img)
{
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
}

/** The `<pattern>` the two **pixel** fills of §7.14 share: one `<image>`,
 *  stretched over the tile, anchored at the origin like every other texture
 *  here (FORMATS §13.12).
 *
 *  `preserveAspectRatio="none"` because the tile's extent and the image's
 *  aspect agree by construction — the extent *is* the pixels at their own dpi
 *  — so `none` is the honest declaration rather than a stretch.
 *
 *  `paint.alpha` is **not** folded into the pixels: `writePaint` already puts
 *  it on the element as `fill-opacity`, which SVG applies to a pattern fill
 *  like any other, and folding it here as well would square it. */
void writePixelPattern(QXmlStreamWriter *w, const QString &id, const QSizeF &step,
                       qreal rotation, const QImage &img,
                       const QVector<QPair<QString, QString>> &note)
{
    w->writeStartElement(QStringLiteral("pattern"));
    w->writeAttribute(QStringLiteral("id"), id);
    w->writeAttribute(QStringLiteral("patternUnits"), QStringLiteral("userSpaceOnUse"));
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("width"), num(step.width()));
    w->writeAttribute(QStringLiteral("height"), num(step.height()));
    if (!qFuzzyCompare(rotation + 1, 1.0)) {
        w->writeAttribute(QStringLiteral("patternTransform"),
                          QStringLiteral("rotate(%1)").arg(num(rotation)));
    }
    for (const auto &kv : note)
        w->writeAttribute(kv.first, kv.second);

    w->writeStartElement(QStringLiteral("image"));
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("width"), num(step.width()));
    w->writeAttribute(QStringLiteral("height"), num(step.height()));
    w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
    w->writeAttribute(QStringLiteral("href"), dataUri(img));
    w->writeEndElement();
    w->writeEndElement();
}

/** §7.14's Bitmap fill (FORMATS §13.13). Lossless in both directions: the
 *  pixels go out in full and the `data-bitmap-*` note carries the two knobs,
 *  so a file this build wrote reopens as the same fill. */
void writeBitmapPattern(QXmlStreamWriter *w, const QString &id, const Paint &paint,
                        const Document *doc, QStringList *warnings)
{
    const Doc::Bitmap &b = paint.bmp;
    const QSizeF step = b.pitch();
    const QImage img = b.image(doc);
    if (img.isNull()) {
        // The `fill` attribute already points here, so the def has to exist or
        // the file is broken. A flat tile of the fallback colour is what the
        // canvas would have drawn too, and the warning names it.
        if (warnings) {
            *warnings << QStringLiteral("a bitmap fill's pixels were not in the document, so "
                                        "it was written as its fallback colour");
        }
        w->writeStartElement(QStringLiteral("pattern"));
        w->writeAttribute(QStringLiteral("id"), id);
        w->writeAttribute(QStringLiteral("patternUnits"), QStringLiteral("userSpaceOnUse"));
        w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
        w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
        w->writeAttribute(QStringLiteral("width"), num(step.width()));
        w->writeAttribute(QStringLiteral("height"), num(step.height()));
        w->writeStartElement(QStringLiteral("rect"));
        w->writeAttribute(QStringLiteral("width"), num(step.width()));
        w->writeAttribute(QStringLiteral("height"), num(step.height()));
        w->writeAttribute(QStringLiteral("fill"), paint.colour.name(QColor::HexRgb));
        w->writeEndElement();
        w->writeEndElement();
        return;
    }
    writePixelPattern(
            w, id, step, b.rotation, img,
            {{QStringLiteral("data-bitmap"), b.name},
             {QStringLiteral("data-bitmap-pixels"),
              QStringLiteral("%1 %2").arg(b.pixelSize.width()).arg(b.pixelSize.height())},
             {QStringLiteral("data-bitmap-dpi"), num(b.dpi)},
             {QStringLiteral("data-bitmap-scale"), num(b.scale)},
             {QStringLiteral("data-bitmap-rotation"), num(b.rotation)},
             {QStringLiteral("data-bitmap-fallback"), paint.colour.name(QColor::HexRgb)}});
}

/** §7.14's Plasma fill (FORMATS §13.14), and the one export in this file that
 *  is **pixels by nature rather than by compromise**.
 *
 *  A plasma has no vector form at all: it is a noise field, not an outline, and
 *  there is nothing SVG could be given that would be more faithful than its own
 *  pixels. So this writes the field as an `<image>` rather than approximating
 *  it with a gradient — which would be the §13.9 mistake of a fill that looks
 *  wrong instead of a stated gap — and it says so in the warnings, because
 *  "exports to SVG" has to mean the same thing here as it does for a pattern
 *  and it does not: another renderer gets a raster at the resolution stated
 *  below, where a `<pattern>` of paths would have been resolution-free.
 *
 *  The `data-plasma-*` note is what makes it lossless *for us*: the field is a
 *  seed and five numbers, so our own reader rebuilds it exactly and re-renders
 *  it at whatever zoom it is asked for. */
void writePlasmaPattern(QXmlStreamWriter *w, const QString &id, const Paint &paint,
                        QStringList *warnings)
{
    const Doc::Plasma &f = paint.plas;
    const QSizeF step = f.pitch();
    // The ramp, as one attribute. Not as `<stop>` children: a `<stop>` is only
    // legal inside a gradient element, and a `<pattern>` full of them would be
    // a file that fails validation to carry something only this reader looks
    // at. One attribute is the same information and is legal everywhere.
    QStringList ramp;
    for (const Stop &st : paint.rampStops()) {
        ramp << QStringLiteral("%1 %2 %3")
                        .arg(num(st.at), st.colour.name(QColor::HexRgb), num(st.alpha));
    }
    // Two device pixels per document unit. A field has no source resolution to
    // be faithful to, so the file has to pick one and state it: 2× is smooth at
    // the size a fill is normally looked at, and the 4096 clamp inside
    // `image()` keeps a 300-unit tile off the far side of a megabyte.
    const qreal exportPpu = 2.0;
    if (warnings) {
        *warnings << QStringLiteral("a plasma fill has no vector form, so it was written as a "
                                    "<pattern> of pixels at %1x document resolution; it "
                                    "reopens here exactly and scales like an image elsewhere")
                             .arg(exportPpu);
    }
    writePixelPattern(
            w, id, step, 0, f.image(exportPpu, paint.rampStops()),
            {{QStringLiteral("data-plasma"), f.name},
             {QStringLiteral("data-plasma-seed"), QString::number(f.seed)},
             {QStringLiteral("data-plasma-tile"),
              QStringLiteral("%1 %2").arg(num(f.tile.width()), num(f.tile.height()))},
             {QStringLiteral("data-plasma-scale"), num(f.scale)},
             {QStringLiteral("data-plasma-octaves"), QString::number(f.octaves)},
             {QStringLiteral("data-plasma-roughness"), num(f.roughness)},
             {QStringLiteral("data-plasma-ridged"),
              f.ridged ? QStringLiteral("1") : QStringLiteral("0")},
             {QStringLiteral("data-plasma-stops"), ramp.join(QLatin1Char('|'))}});
}

/** Two device pixels per bounding-box unit is meaningless — a box is one unit
 *  across — so a patch states its raster as a side instead: 256 pixels over the
 *  object's own box, in both directions, whatever size the object is.
 *
 *  That is the one number this export has to pick, for the plasma's reason
 *  (there is no source resolution to be faithful to) and with a different
 *  answer, because a patch is *smooth*: there is no grain in it that 256 would
 *  lose, where a plasma's whole content is grain. */
constexpr int kPatchRaster = 256;

/** §7.14's Three Colour, Four Colour and Mesh fills (FORMATS §13.16).
 *
 *  SVG 1.1 has no mesh element and no element for any 2D fill path — SVG 2's
 *  `<meshgradient>` was never shipped by a renderer worth writing for — so this
 *  takes the answer §13.14 settled for the plasma and takes it for the same
 *  reason: an `<image>` of what the canvas actually paints is more faithful than
 *  a linear ramp that would look wrong, and the warning says which it is.
 *
 *  The one difference from the two pixel fills is the units. A bitmap and a
 *  plasma tile the plane from the object's local origin, so their `<pattern>`
 *  is `userSpaceOnUse` at x=0,y=0; a patch *is* the bounding box, so this one is
 *  `objectBoundingBox` over the whole of it with a `viewBox` to scale the image
 *  into. That is also what makes the def shareable: the corners are in box
 *  units, so twenty objects wearing the same patch are one `<pattern>`.
 *
 *  `data-patch-*` is what makes it lossless for us — the corners and the ramp
 *  are the whole fill, so our own reader rebuilds it and re-renders it at
 *  whatever zoom it is asked for, exactly as it does a plasma. */
void writePatchPattern(QXmlStreamWriter *w, const QString &id, const Paint &paint,
                       QStringList *warnings)
{
    QStringList ramp;
    for (const Stop &st : paint.rampStops()) {
        ramp << QStringLiteral("%1 %2 %3")
                        .arg(num(st.at), st.colour.name(QColor::HexRgb), num(st.alpha));
    }
    QStringList corners;
    for (const QPointF &c : paint.corners)
        corners << QStringLiteral("%1 %2").arg(num(c.x()), num(c.y()));
    if (warnings) {
        *warnings << QStringLiteral("a %1 fill has no SVG 1.1 element, so it was written as a "
                                    "<pattern> of pixels %2 across the object's own box; it "
                                    "reopens here exactly and scales like an image elsewhere")
                             .arg(Doc::paintKindName(paint.kind))
                             .arg(kPatchRaster);
    }

    w->writeStartElement(QStringLiteral("pattern"));
    w->writeAttribute(QStringLiteral("id"), id);
    w->writeAttribute(QStringLiteral("patternUnits"), QStringLiteral("objectBoundingBox"));
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("width"), QStringLiteral("1"));
    w->writeAttribute(QStringLiteral("height"), QStringLiteral("1"));
    w->writeAttribute(QStringLiteral("viewBox"), QStringLiteral("0 0 1 1"));
    w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
    w->writeAttribute(QStringLiteral("data-kind"), Doc::paintKindName(paint.kind));
    w->writeAttribute(QStringLiteral("data-patch-corners"), corners.join(QLatin1Char('|')));
    w->writeAttribute(QStringLiteral("data-patch-stops"), ramp.join(QLatin1Char('|')));

    w->writeStartElement(QStringLiteral("image"));
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("width"), QStringLiteral("1"));
    w->writeAttribute(QStringLiteral("height"), QStringLiteral("1"));
    w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
    // `alpha` is on the element as `fill-opacity` already, the same reason
    // `writePixelPattern` leaves it out of a bitmap's pixels — folding it here
    // as well would square it.
    Paint opaque = paint;
    opaque.alpha = 1.0;
    w->writeAttribute(QStringLiteral("href"),
                      dataUri(opaque.sampled(QRectF(0, 0, 1, 1), kPatchRaster)));
    w->writeEndElement();
    w->writeEndElement();
}

/** Whichever of the four a paint is. One entry point, so the `<defs>` loop does
 *  not have to know there are four. */
void writeTexture(QXmlStreamWriter *w, const QString &id, const Paint &paint,
                  const Document *doc, QStringList *warnings)
{
    if (paint.isBitmap())
        writeBitmapPattern(w, id, paint, doc, warnings);
    else if (paint.isPlasma())
        writePlasmaPattern(w, id, paint, warnings);
    else if (paint.isPatch())
        writePatchPattern(w, id, paint, warnings);
    else
        writePattern(w, id, paint);
}

void writeMarker(QXmlStreamWriter *w, const QString &id, Arrow a, const QColor &colour, bool start)
{
    // markerUnits="strokeWidth" is SVG's own "scale with the line", so the
    // geometry is defined at width 1 and the renderer does the scaling.
    QPainterPath head = Arrows::path(a, 1.0);
    if (start) {
        // orient="auto" points a start marker *along* the path, i.e. into the
        // shape. Turning the geometry round instead of relying on SVG 2's
        // auto-start-reverse keeps the file working in older renderers.
        head = QTransform().rotate(180).map(head);
    }
    const QRectF box = head.boundingRect().adjusted(-0.2, -0.2, 0.2, 0.2);

    w->writeStartElement(QStringLiteral("marker"));
    w->writeAttribute(QStringLiteral("id"), id);
    w->writeAttribute(QStringLiteral("markerUnits"), QStringLiteral("strokeWidth"));
    w->writeAttribute(QStringLiteral("orient"), QStringLiteral("auto"));
    w->writeAttribute(QStringLiteral("viewBox"),
                      QStringLiteral("%1 %2 %3 %4")
                              .arg(num(box.left()), num(box.top()), num(box.width()),
                                   num(box.height())));
    w->writeAttribute(QStringLiteral("refX"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("refY"), QStringLiteral("0"));
    w->writeAttribute(QStringLiteral("markerWidth"), num(box.width()));
    w->writeAttribute(QStringLiteral("markerHeight"), num(box.height()));
    w->writeAttribute(QStringLiteral("data-arrow"), arrowName(a));

    w->writeStartElement(QStringLiteral("path"));
    w->writeAttribute(QStringLiteral("d"), pathData(Shapes::fromPainterPath(head)));
    w->writeAttribute(QStringLiteral("fill"), colour.name(QColor::HexRgb));
    if (head.fillRule() == Qt::OddEvenFill)
        w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("evenodd"));
    w->writeEndElement();
    w->writeEndElement();
}

QString paintRef(const Paint &p, Defs *defs)
{
    // A patch first, for `collectDefs`'s reason: it is a gradient here and a
    // `<pattern>` in the file.
    if (p.isPatch())
        return QStringLiteral("url(#%1)").arg(defs->pattern(p));
    if (p.isGradient())
        return QStringLiteral("url(#%1)").arg(defs->gradient(p));
    if (p.isTextured())
        return QStringLiteral("url(#%1)").arg(defs->pattern(p));
    return p.colour.name(QColor::HexRgb);
}

void writePaint(QXmlStreamWriter *w, const Node &n, Defs *defs)
{
    if (n.type == NodeType::Line || n.fill.kind == Paint::None) {
        w->writeAttribute(QStringLiteral("fill"), QStringLiteral("none"));
    } else {
        w->writeAttribute(QStringLiteral("fill"), paintRef(n.fill, defs));
        if (!qFuzzyCompare(n.fill.alpha, 1.0))
            w->writeAttribute(QStringLiteral("fill-opacity"), num(n.fill.alpha));
    }

    if (n.stroke.paint.kind == Paint::None || (n.stroke.width <= 0 && !n.stroke.hairline)) {
        w->writeAttribute(QStringLiteral("stroke"), QStringLiteral("none"));
        return;
    }
    w->writeAttribute(QStringLiteral("stroke"), paintRef(n.stroke.paint, defs));
    if (!qFuzzyCompare(n.stroke.paint.alpha, 1.0))
        w->writeAttribute(QStringLiteral("stroke-opacity"), num(n.stroke.paint.alpha));
    w->writeAttribute(QStringLiteral("stroke-width"), num(n.stroke.hairline ? 1 : n.stroke.width));
    if (n.stroke.hairline) {
        // SVG's own name for a cosmetic stroke, and it round-trips.
        w->writeAttribute(QStringLiteral("vector-effect"), QStringLiteral("non-scaling-stroke"));
    }
    if (n.stroke.cap != Qt::FlatCap) {
        w->writeAttribute(QStringLiteral("stroke-linecap"),
                          n.stroke.cap == Qt::RoundCap ? QStringLiteral("round")
                                                       : QStringLiteral("square"));
    }
    if (n.stroke.join != Qt::MiterJoin) {
        w->writeAttribute(QStringLiteral("stroke-linejoin"),
                          n.stroke.join == Qt::RoundJoin ? QStringLiteral("round")
                                                         : QStringLiteral("bevel"));
    }
    if (!qFuzzyCompare(n.stroke.mitre, 4.0))
        w->writeAttribute(QStringLiteral("stroke-miterlimit"), num(n.stroke.mitre));
    if (!n.stroke.dash.isEmpty()) {
        const qreal unit = n.stroke.hairline ? 1 : n.stroke.width;
        QStringList d;
        for (qreal v : n.stroke.dash)
            d << num(v * unit); // SVG dashes are lengths, Qt's are ratios
        w->writeAttribute(QStringLiteral("stroke-dasharray"), d.join(QLatin1Char(' ')));
    }
    if (n.stroke.startArrow != Arrow::None) {
        w->writeAttribute(QStringLiteral("marker-start"),
                          QStringLiteral("url(#%1)").arg(defs->arrow(
                                  n.stroke.startArrow, n.stroke.paint.effective(), true)));
    }
    if (n.stroke.endArrow != Arrow::None) {
        w->writeAttribute(QStringLiteral("marker-end"),
                          QStringLiteral("url(#%1)").arg(defs->arrow(
                                  n.stroke.endArrow, n.stroke.paint.effective(), false)));
    }
    // Stroke alignment has no SVG equivalent, so it goes out as our own
    // attribute: other renderers ignore it, and our own files round-trip.
    if (n.stroke.align != StrokeAlign::Centre)
        w->writeAttribute(QStringLiteral("data-stroke-align"), strokeAlignName(n.stroke.align));
}

/** Font attributes for one run, written on the element that carries its
 *  glyphs. Sizes go out in user units — the document's own pixels — so the
 *  text lands where we laid it out rather than where the reader's idea of a
 *  point happens to put it. */
void writeFontAttrs(QXmlStreamWriter *w, const CharFmt &f)
{
    w->writeAttribute(QStringLiteral("font-family"),
                      f.family.isEmpty() ? TextLayout::defaultFamily() : f.family);
    w->writeAttribute(QStringLiteral("font-size"), num(TextLayout::emPixels(f)));
    if (f.bold)
        w->writeAttribute(QStringLiteral("font-weight"), QStringLiteral("bold"));
    if (f.italic)
        w->writeAttribute(QStringLiteral("font-style"), QStringLiteral("italic"));
    if (f.underline != CharFmt::NoUnderline)
        w->writeAttribute(QStringLiteral("text-decoration"), QStringLiteral("underline"));
    if (!qFuzzyIsNull(f.tracking)) {
        w->writeAttribute(QStringLiteral("letter-spacing"),
                          num(TextLayout::emPixels(f) * f.tracking / 1000.0));
    }
}

/** Text goes out as real `<text>`, not as outlines: it stays editable in
 *  another editor, and it stays searchable. The positions are ours — one
 *  absolutely placed span per format run — so a reader that breaks lines
 *  differently still puts every glyph where we did (FORMATS §15.5). */
void writeText(QXmlStreamWriter *w, const Node &n, const QString &id, Defs *defs,
               const Document *doc)
{
    const TextLayout::Laid laid = TextLayout::layout(n, doc);
    w->writeStartElement(QStringLiteral("g"));
    w->writeAttribute(QStringLiteral("id"), id);
    if (!n.name.isEmpty())
        w->writeAttribute(QStringLiteral("data-name"), n.name);
    if (!n.t.isIdentity())
        w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
    if (!qFuzzyCompare(n.opacity, 1.0))
        w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));
    w->writeAttribute(QStringLiteral("data-text-flow"), textFlowName(n.text.flow));
    if (n.text.flow == TextBody::Frame) {
        w->writeAttribute(QStringLiteral("data-frame"),
                          QStringLiteral("%1 %2").arg(num(n.w), num(n.h)));
    }

    for (const TextLayout::Line &L : laid.lines) {
        for (const TextLayout::Segment &seg : L.segments) {
            if (seg.text.isEmpty())
                continue;
            w->writeStartElement(QStringLiteral("text"));
            if (qFuzzyIsNull(seg.angle)) {
                w->writeAttribute(QStringLiteral("x"), num(seg.pos.x()));
                w->writeAttribute(QStringLiteral("y"), num(seg.pos.y()));
            } else {
                // A glyph on a path has its own angle, which no x/y pair can
                // carry, so the span is placed by a transform instead.
                w->writeAttribute(QStringLiteral("transform"),
                                  matrixAttr(Geom::mul(Geom::translate(seg.pos.x(), seg.pos.y()),
                                                       Geom::rotate(seg.angle))));
            }
            w->writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
            writeFontAttrs(w, seg.fmt);
            writePaint(w, n, defs);
            w->writeCharacters(seg.text);
            w->writeEndElement();
        }
    }
    w->writeEndElement();
}

/** A picture as an `<image>` carrying the **processed** pixels as a data URI.
 *
 *  Deliberately the processed ones, not the source plus a description of the
 *  crop and the filter stack: SVG has no vocabulary for Vibrance or Split Tone,
 *  and a reader that ignored them would show a different picture from the one
 *  on our canvas. So the exported file looks right everywhere and the editable
 *  stack lives in `.jai`, which is the format that promises to be lossless
 *  (FORMATS §16.4). */
void writeImage(QXmlStreamWriter *w, const Node &n, const QString &id, const Document *doc)
{
    const QImage img = Raster::processed(doc, n.pic, QSizeF(n.w, n.h));
    w->writeStartElement(QStringLiteral("image"));
    w->writeAttribute(QStringLiteral("id"), id);
    if (!n.name.isEmpty())
        w->writeAttribute(QStringLiteral("data-name"), n.name);
    w->writeAttribute(QStringLiteral("width"), num(n.w));
    w->writeAttribute(QStringLiteral("height"), num(n.h));
    if (!n.t.isIdentity())
        w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
    if (!qFuzzyCompare(n.opacity, 1.0))
        w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));
    // Pixels do not stretch to fit a frame of another aspect ratio: our crop
    // already decided what shows, so the frame and the image agree by
    // construction and `none` is the honest declaration of that.
    w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
    if (!img.isNull()) {
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        w->writeAttribute(QStringLiteral("href"),
                          QStringLiteral("data:image/png;base64,")
                                  + QString::fromLatin1(png.toBase64()));
    } else if (n.pic.linked) {
        w->writeAttribute(QStringLiteral("href"), n.pic.source);
    }
    w->writeEndElement();
}

// ------------------------------------------------------------- the filters ---
//
// SVG's filter primitives and our effect stack are not the same vocabulary, and
// pretending otherwise would export a drawing that looks wrong rather than one
// that looks plainer. Five of the thirteen kinds map (FORMATS §19.6):
//
//   Blur        feGaussianBlur
//   Drop Shadow feDropShadow
//   Outer Glow  feDropShadow with no offset — which is exactly what it is
//   Colour Fill feFlood + feComposite + feMerge
//   Outline     feMorphology dilate, which is a *square* kernel and so an
//               approximation of our round one
//
// The other eight — the inner pair, the three lit ones, feather, reflection
// and trail — are named in @a warnings and left out. An effect silently
// missing from an export is the kind of thing nobody notices until the printer
// has run.

/** Write @a stack as an SVG `<filter>`. Returns the kinds it could not express. */
QStringList writeFilter(QXmlStreamWriter *w, const QString &id, const QVector<Fx::Effect> &stack)
{
    QStringList dropped;
    w->writeStartElement(QStringLiteral("filter"));
    w->writeAttribute(QStringLiteral("id"), id);
    // A filter region of 200% either way: the default -10%/120% clips a shadow
    // of any size, which is the single most common SVG filter defect.
    w->writeAttribute(QStringLiteral("x"), QStringLiteral("-50%"));
    w->writeAttribute(QStringLiteral("y"), QStringLiteral("-50%"));
    w->writeAttribute(QStringLiteral("width"), QStringLiteral("200%"));
    w->writeAttribute(QStringLiteral("height"), QStringLiteral("200%"));
    w->writeAttribute(QStringLiteral("color-interpolation-filters"), QStringLiteral("sRGB"));

    QString prev = QStringLiteral("SourceGraphic");
    int step = 0;
    const auto next = [&step] { return QStringLiteral("s%1").arg(++step); };

    for (const Fx::Effect &e : stack) {
        if (!e.enabled)
            continue;
        switch (e.kind) {
        case Fx::Kind::Blur: {
            const QString out = next();
            w->writeStartElement(QStringLiteral("feGaussianBlur"));
            w->writeAttribute(QStringLiteral("in"), prev);
            w->writeAttribute(QStringLiteral("stdDeviation"),
                              num(e.value(QStringLiteral("radius")) / 2));
            w->writeAttribute(QStringLiteral("result"), out);
            w->writeEndElement();
            prev = out;
            break;
        }
        case Fx::Kind::DropShadow:
        case Fx::Kind::OuterGlow: {
            const bool glow = e.kind == Fx::Kind::OuterGlow;
            const qreal distance = glow ? 0.0 : e.value(QStringLiteral("distance"));
            const qreal radians = qDegreesToRadians(e.value(QStringLiteral("angle")));
            const qreal blur = glow ? e.value(QStringLiteral("radius"))
                                    : e.value(QStringLiteral("blur"));
            const QString out = next();
            w->writeStartElement(QStringLiteral("feDropShadow"));
            w->writeAttribute(QStringLiteral("in"), prev);
            w->writeAttribute(QStringLiteral("dx"), num(distance * std::cos(radians)));
            w->writeAttribute(QStringLiteral("dy"), num(-distance * std::sin(radians)));
            w->writeAttribute(QStringLiteral("stdDeviation"), num(blur / 2));
            w->writeAttribute(QStringLiteral("flood-color"), e.colour.name(QColor::HexRgb));
            w->writeAttribute(QStringLiteral("flood-opacity"),
                              num(e.colour.alphaF() * e.value(QStringLiteral("opacity")) / 100));
            w->writeAttribute(QStringLiteral("result"), out);
            w->writeEndElement();
            prev = out;
            break;
        }
        case Fx::Kind::ColourFill: {
            const QString flood = next();
            w->writeStartElement(QStringLiteral("feFlood"));
            w->writeAttribute(QStringLiteral("flood-color"), e.colour.name(QColor::HexRgb));
            w->writeAttribute(QStringLiteral("flood-opacity"),
                              num(e.colour.alphaF() * e.value(QStringLiteral("opacity")) / 100));
            w->writeAttribute(QStringLiteral("result"), flood);
            w->writeEndElement();
            const QString clipped = next();
            w->writeStartElement(QStringLiteral("feComposite"));
            w->writeAttribute(QStringLiteral("in"), flood);
            w->writeAttribute(QStringLiteral("in2"), prev);
            w->writeAttribute(QStringLiteral("operator"), QStringLiteral("in"));
            w->writeAttribute(QStringLiteral("result"), clipped);
            w->writeEndElement();
            const QString out = next();
            w->writeStartElement(QStringLiteral("feMerge"));
            w->writeAttribute(QStringLiteral("result"), out);
            for (const QString &layer : {prev, clipped}) {
                w->writeStartElement(QStringLiteral("feMergeNode"));
                w->writeAttribute(QStringLiteral("in"), layer);
                w->writeEndElement();
            }
            w->writeEndElement();
            prev = out;
            break;
        }
        case Fx::Kind::Outline: {
            const QString grown = next();
            w->writeStartElement(QStringLiteral("feMorphology"));
            w->writeAttribute(QStringLiteral("in"), prev);
            w->writeAttribute(QStringLiteral("operator"), QStringLiteral("dilate"));
            w->writeAttribute(QStringLiteral("radius"), num(e.value(QStringLiteral("width"))));
            w->writeAttribute(QStringLiteral("result"), grown);
            w->writeEndElement();
            const QString flood = next();
            w->writeStartElement(QStringLiteral("feFlood"));
            w->writeAttribute(QStringLiteral("flood-color"), e.colour.name(QColor::HexRgb));
            w->writeAttribute(QStringLiteral("flood-opacity"),
                              num(e.colour.alphaF() * e.value(QStringLiteral("opacity")) / 100));
            w->writeAttribute(QStringLiteral("result"), flood);
            w->writeEndElement();
            const QString ring = next();
            w->writeStartElement(QStringLiteral("feComposite"));
            w->writeAttribute(QStringLiteral("in"), flood);
            w->writeAttribute(QStringLiteral("in2"), grown);
            w->writeAttribute(QStringLiteral("operator"), QStringLiteral("in"));
            w->writeAttribute(QStringLiteral("result"), ring);
            w->writeEndElement();
            const QString out = next();
            w->writeStartElement(QStringLiteral("feMerge"));
            w->writeAttribute(QStringLiteral("result"), out);
            // The ring first: an outside outline goes under the object.
            for (const QString &layer : {ring, prev}) {
                w->writeStartElement(QStringLiteral("feMergeNode"));
                w->writeAttribute(QStringLiteral("in"), layer);
                w->writeEndElement();
            }
            w->writeEndElement();
            prev = out;
            break;
        }
        default:
            dropped << Fx::kindLabel(e.kind);
            break;
        }
    }

    if (step == 0) {
        // A filter with no primitives renders as *nothing* in SVG, not as the
        // source — so a stack that mapped to nothing must still pass the
        // artwork through.
        w->writeStartElement(QStringLiteral("feOffset"));
        w->writeAttribute(QStringLiteral("in"), QStringLiteral("SourceGraphic"));
        w->writeEndElement();
    }
    w->writeEndElement();
    return dropped;
}

void writeNode(QXmlStreamWriter *w, const Node &n, Defs *defs, const Document *doc,
               QStringList *warnings, const Doc::WarpChain &chain = Doc::WarpChain());

/** A warped picture's pixels, pre-warped into one image (FORMATS §29.11).
 *
 *  SVG 1.1 has neither a projective transform nor a patch, so there is no
 *  `transform` attribute that puts a photograph through either kind of warp.
 *  The honest degradation is therefore the *result*: the pixels are drawn
 *  through the mapping here and written as one image at the warped frame's
 *  bounds. Nothing visible is lost — what is lost is the warp itself, which
 *  the file could not have carried in any form, and that is said in
 *  @a warnings and in docs/IO-NOTES.md rather than left for the reader to
 *  notice.
 *
 *  The same answer, for the same reason, as §30.10's photo brush tone: when a
 *  thing genuinely is pixels, write the pixels and say at what resolution. */
void writeWarpedImage(QXmlStreamWriter *w, const Node &n, const QString &id,
                      const Document *doc, const Doc::WarpChain &mapping,
                      QStringList *warnings)
{
    const QRectF frame(0, 0, n.w, n.h);
    QRectF at;
    const QImage out = Doc::warpedImage(Raster::processed(doc, n.pic, frame.size()), frame,
                                        mapping, kToneResolution, &at);
    if (out.isNull())
        return;

    w->writeStartElement(QStringLiteral("image"));
    w->writeAttribute(QStringLiteral("id"), id);
    if (!n.name.isEmpty())
        w->writeAttribute(QStringLiteral("data-name"), n.name);
    w->writeAttribute(QStringLiteral("x"), num(at.x()));
    w->writeAttribute(QStringLiteral("y"), num(at.y()));
    w->writeAttribute(QStringLiteral("width"), num(at.width()));
    w->writeAttribute(QStringLiteral("height"), num(at.height()));
    if (!n.t.isIdentity())
        w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
    if (!qFuzzyCompare(n.opacity, 1.0))
        w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));
    w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
    w->writeAttribute(QStringLiteral("href"), dataUri(out));
    w->writeEndElement();

    if (warnings) {
        *warnings << QObject::tr("a warped picture was written as its warped pixels at %1× "
                                 "document resolution: SVG has neither a projective transform "
                                 "nor a mesh, so the picture is what the warp produced and the "
                                 "warp itself is not in the file")
                             .arg(kToneResolution);
    }
}

void writeNode(QXmlStreamWriter *w, const Node &n, Defs *defs, const Document *doc,
               QStringList *warnings, const Doc::WarpChain &chain)
{
    if (!n.visible)
        return;

    // §7.15's bitmap transparency wraps everything, *outside* the filter group
    // below — which is the ordering and not an accident. SVG applies a filter
    // before a mask on one element, and on nested elements the outer one is
    // applied last, so a mask on the outer group fades the object's shadow
    // along with it. That is what the canvas does too (FORMATS §13.18).
    //
    // The content is a rectangle of the object's painted bounds filled with the
    // texture's `<pattern>`, inside the node's own transform: the pattern is
    // anchored at the object's local origin exactly as a bitmap fill's is
    // (§13.11), so a mask and a fill of one texture land on one grid here as
    // well as on the canvas.
    QString nodeMaskId;
    if (n.masked() && !n.transparency.image(doc).isNull()) {
        const QRectF local = Scene::paintedBounds(n, doc, chain);
        if (!local.isEmpty()) {
            const QRectF inParent = n.t.mapRect(local);
            nodeMaskId = defs->nodeMask();
            w->writeStartElement(QStringLiteral("defs"));
            w->writeStartElement(QStringLiteral("mask"));
            w->writeAttribute(QStringLiteral("id"), nodeMaskId);
            w->writeAttribute(QStringLiteral("maskUnits"), QStringLiteral("userSpaceOnUse"));
            w->writeAttribute(QStringLiteral("x"), num(inParent.x()));
            w->writeAttribute(QStringLiteral("y"), num(inParent.y()));
            w->writeAttribute(QStringLiteral("width"), num(inParent.width()));
            w->writeAttribute(QStringLiteral("height"), num(inParent.height()));
            w->writeAttribute(QStringLiteral("data-transparency"), n.transparency.name);
            w->writeStartElement(QStringLiteral("g"));
            if (!n.t.isIdentity())
                w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
            w->writeStartElement(QStringLiteral("rect"));
            w->writeAttribute(QStringLiteral("x"), num(local.x()));
            w->writeAttribute(QStringLiteral("y"), num(local.y()));
            w->writeAttribute(QStringLiteral("width"), num(local.width()));
            w->writeAttribute(QStringLiteral("height"), num(local.height()));
            w->writeAttribute(
                    QStringLiteral("fill"),
                    QStringLiteral("url(#%1)").arg(defs->pattern(Paint::bitmap(n.transparency))));
            w->writeEndElement();
            w->writeEndElement();
            w->writeEndElement();
            w->writeEndElement();
            w->writeStartElement(QStringLiteral("g"));
            w->writeAttribute(QStringLiteral("mask"),
                              QStringLiteral("url(#%1)").arg(nodeMaskId));
        }
    }
    struct CloseMask
    {
        QXmlStreamWriter *w;
        bool on;
        ~CloseMask()
        {
            if (on)
                w->writeEndElement();
        }
    } closeMask{w, !nodeMaskId.isEmpty()};

    // The effect stack wraps whatever the node writes, which is the one place
    // it can be applied uniformly to a rect, a text run, a photograph and a
    // group.
    const bool filtered = Fx::active(n.effects);
    if (filtered) {
        w->writeStartElement(QStringLiteral("g"));
        w->writeAttribute(QStringLiteral("filter"),
                          QStringLiteral("url(#%1)").arg(defs->filter(n.effects)));
    }
    struct CloseFilter
    {
        QXmlStreamWriter *w;
        bool on;
        ~CloseFilter()
        {
            if (on)
                w->writeEndElement();
        }
    } closeFilter{w, filtered};

    const QString id = QStringLiteral("n%1").arg(n.id);

    // §D's brush or §C's pressure profile, before the warp and before the
    // switch. Either one's ink is a *fill*, so it cannot be an attribute on the
    // shape the way a pen is — it is a path of its own beside it, and the
    // arrowheads go in with it because SVG draws a marker only on an element
    // that has a stroke (FORMATS §30.6, §35.5).
    if (const QPainterPath ink = Scene::strokeInk(n, chain.map(n.path()), doc);
        !ink.isEmpty() && n.type != NodeType::Group) {
        w->writeStartElement(QStringLiteral("g"));
        w->writeAttribute(QStringLiteral("id"), id);
        if (!n.name.isEmpty())
            w->writeAttribute(QStringLiteral("data-name"), n.name);
        if (!n.t.isIdentity())
            w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
        if (!qFuzzyCompare(n.opacity, 1.0))
            w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));

        // The fill goes down first and under its own element, exactly as the
        // renderer puts it under the ink.
        if (n.fill.kind != Paint::None && n.type != NodeType::Line) {
            w->writeStartElement(QStringLiteral("path"));
            w->writeAttribute(QStringLiteral("d"),
                              pathData(Curve::fromPainterPath(chain.map(n.path()))));
            if (n.type == NodeType::Path && n.evenOdd)
                w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("evenodd"));
            w->writeAttribute(QStringLiteral("fill"), paintRef(n.fill, defs));
            if (!qFuzzyCompare(n.fill.alpha, 1.0))
                w->writeAttribute(QStringLiteral("fill-opacity"), num(n.fill.alpha));
            w->writeAttribute(QStringLiteral("stroke"), QStringLiteral("none"));
            w->writeEndElement();
        }

        // §7.16's Photo category, and SVG is the one export that can say it
        // properly (FORMATS §30.10). The tone goes out as a `<mask>` holding
        // one `<image>`, and the ink path keeps its real `fill` — so a
        // gradient-filled photo brush stroke is still a vector gradient in the
        // file and only the *tone* is pixels. A luminance mask of white × alpha
        // is alpha, which is why `Brushes::Tone` is already in the right form
        // and nothing is re-encoded here.
        QString maskId;
        if (const Brushes::Tone tone = Brushes::toneFor(n, doc, kToneResolution);
            !tone.isNull()) {
            maskId = defs->inkMask();
            w->writeStartElement(QStringLiteral("defs"));
            w->writeStartElement(QStringLiteral("mask"));
            w->writeAttribute(QStringLiteral("id"), maskId);
            w->writeAttribute(QStringLiteral("maskUnits"), QStringLiteral("userSpaceOnUse"));
            w->writeAttribute(QStringLiteral("maskContentUnits"),
                              QStringLiteral("userSpaceOnUse"));
            w->writeAttribute(QStringLiteral("x"), num(tone.at.x()));
            w->writeAttribute(QStringLiteral("y"), num(tone.at.y()));
            w->writeAttribute(QStringLiteral("width"), num(tone.at.width()));
            w->writeAttribute(QStringLiteral("height"), num(tone.at.height()));
            w->writeStartElement(QStringLiteral("image"));
            w->writeAttribute(QStringLiteral("x"), num(tone.at.x()));
            w->writeAttribute(QStringLiteral("y"), num(tone.at.y()));
            w->writeAttribute(QStringLiteral("width"), num(tone.at.width()));
            w->writeAttribute(QStringLiteral("height"), num(tone.at.height()));
            w->writeAttribute(QStringLiteral("preserveAspectRatio"), QStringLiteral("none"));
            w->writeAttribute(QStringLiteral("href"), dataUri(tone.mask));
            w->writeEndElement();
            w->writeEndElement();
            w->writeEndElement();
            if (warnings) {
                *warnings << QObject::tr("a photo brush stroke's tone was written as an image "
                                         "at %1× document resolution: a photo brush is pixels "
                                         "and SVG has no other way to say one. Its colour is "
                                         "still a real SVG paint")
                                     .arg(kToneResolution);
            }
        }

        QPainterPath marks = ink;
        marks.addPath(Arrows::outline(n));
        w->writeStartElement(QStringLiteral("path"));
        w->writeAttribute(QStringLiteral("d"), pathData(Curve::fromPainterPath(marks)));
        // Stamps overlap, and a winding fill is what makes the overlap read as
        // one body of ink rather than as holes where two of them cross.
        w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("nonzero"));
        w->writeAttribute(QStringLiteral("fill"), paintRef(n.stroke.paint, defs));
        // §30.12's brush opacity multiplies the paint's own, which is exactly
        // what it means on the canvas: one number over the one path, so the
        // file says it in one attribute and nothing is rasterised for it.
        const qreal inkAlpha = n.stroke.paint.alpha * Brushes::inkOpacity(n, doc);
        if (!qFuzzyCompare(inkAlpha, 1.0))
            w->writeAttribute(QStringLiteral("fill-opacity"), num(inkAlpha));
        w->writeAttribute(QStringLiteral("stroke"), QStringLiteral("none"));
        if (!maskId.isEmpty())
            w->writeAttribute(QStringLiteral("mask"), QStringLiteral("url(#%1)").arg(maskId));
        // Which brush drew it, so our own files round-trip the name rather than
        // reading back as a pile of stamps.
        w->writeAttribute(QStringLiteral("data-brush"), n.stroke.brush);
        w->writeEndElement();

        w->writeEndElement();
        return;
    }

    // §H's warp, before the switch. A warped rectangle is not a rectangle and
    // a warped text run is not text: SVG 1.1 has neither a projective
    // transform nor a patch, so the one honest thing to write is the outline
    // the warp actually produced. `path()` has already applied the node's own,
    // and `chain` is whatever a group above it added (§29.10) — which is what
    // makes this one branch rather than one per type.
    const bool mapped = Doc::warpActive(n.warp) || !chain.isEmpty();
    if (mapped && n.type == NodeType::Picture) {
        // The one type whose appearance is not its outline, so the outline is
        // not what to write for it.
        writeWarpedImage(w, n, id, doc, chain.with(n.warp), warnings);
        return;
    }
    if (mapped && n.type != NodeType::Group) {
        w->writeStartElement(QStringLiteral("path"));
        w->writeAttribute(QStringLiteral("d"),
                          pathData(Curve::fromPainterPath(chain.map(n.path()))));
        if (n.type == NodeType::Path && n.evenOdd)
            w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("evenodd"));
        w->writeAttribute(QStringLiteral("id"), id);
        if (!n.name.isEmpty())
            w->writeAttribute(QStringLiteral("data-name"), n.name);
        if (!n.t.isIdentity())
            w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
        if (!qFuzzyCompare(n.opacity, 1.0))
            w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));
        writePaint(w, n, defs);
        w->writeEndElement();
        return;
    }

    switch (n.type) {
    case NodeType::Group:
        w->writeStartElement(QStringLiteral("g"));
        w->writeAttribute(QStringLiteral("id"), id);
        if (!n.t.isIdentity())
            w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
        // §H: a blend writes its two objects and the steps between them.
        // Walking `children` alone would export the two ends of a blend and
        // nothing in between — the file would not be what was on screen.
        // §H's warp on a group, threaded down to each child exactly as the
        // renderer threads it (§29.10): a `<g>` cannot carry a projective
        // transform either, so what SVG gets is the children already mapped.
        if (n.isBlend()) {
            for (const Node &c : blendPaintList(n))
                writeNode(w, c, defs, doc, warnings, chain.with(n.warp, c.t));
        } else if (n.isReplicate()) {
            // §7.23, for the same reason: `children` is the original alone, and
            // a file with one star where the page had forty is not the page.
            for (const Node &c : replicatePaintList(n))
                writeNode(w, c, defs, doc, warnings, chain.with(n.warp, c.t));
        } else {
            for (const Node &c : n.children)
                writeNode(w, c, defs, doc, warnings, chain.with(n.warp, c.t));
        }
        w->writeEndElement();
        return;
    case NodeType::Rect:
        w->writeStartElement(QStringLiteral("rect"));
        // x/y fold into the transform, keeping local geometry at the origin —
        // the same convention the scene graph uses.
        w->writeAttribute(QStringLiteral("width"), num(n.w));
        w->writeAttribute(QStringLiteral("height"), num(n.h));
        if (n.rx > 0) {
            w->writeAttribute(QStringLiteral("rx"), num(n.rx));
            w->writeAttribute(QStringLiteral("ry"), num(n.rx));
        }
        break;
    case NodeType::Ellipse:
        w->writeStartElement(QStringLiteral("ellipse"));
        w->writeAttribute(QStringLiteral("cx"), num(n.w / 2));
        w->writeAttribute(QStringLiteral("cy"), num(n.h / 2));
        w->writeAttribute(QStringLiteral("rx"), num(n.w / 2));
        w->writeAttribute(QStringLiteral("ry"), num(n.h / 2));
        break;
    case NodeType::Line:
        w->writeStartElement(QStringLiteral("line"));
        w->writeAttribute(QStringLiteral("x1"), num(n.p1.x()));
        w->writeAttribute(QStringLiteral("y1"), num(n.p1.y()));
        w->writeAttribute(QStringLiteral("x2"), num(n.p2.x()));
        w->writeAttribute(QStringLiteral("y2"), num(n.p2.y()));
        break;
    case NodeType::Path:
    // §B's two derived types. By the time this writer sees one it *is* a path —
    // its commands are the ribbons, arrowheads and glyphs `Measure::refresh`
    // built (FORMATS §37.3) — so the element and the attribute are the same
    // ones a path gets. This is the only place outside the document model that
    // names either type, and it is here because this writer picks an element
    // per node type and there is no SVG element for "whatever path() says".
    // The renderer, hit-testing, the printer, the PDF and the EPS all go
    // through `Node::path()` and needed nothing.
    case NodeType::Dimension:
    case NodeType::Connector:
        w->writeStartElement(QStringLiteral("path"));
        w->writeAttribute(QStringLiteral("d"), pathData(n.cmds));
        if (n.evenOdd)
            w->writeAttribute(QStringLiteral("fill-rule"), QStringLiteral("evenodd"));
        break;
    case NodeType::Text:
        writeText(w, n, id, defs, doc);
        return;
    case NodeType::Picture:
        writeImage(w, n, id, doc);
        return;
    }

    w->writeAttribute(QStringLiteral("id"), id);
    if (!n.name.isEmpty())
        w->writeAttribute(QStringLiteral("data-name"), n.name);
    if (!n.t.isIdentity())
        w->writeAttribute(QStringLiteral("transform"), matrixAttr(n.t));
    if (!qFuzzyCompare(n.opacity, 1.0))
        w->writeAttribute(QStringLiteral("opacity"), num(n.opacity));
    writePaint(w, n, defs);
    w->writeEndElement();
}

// -------------------------------------------------------------- the parser ---

/** A number scanner that accepts SVG's comma-or-space separation and its
 *  "1.5.5" style of running two numbers together. */
class Scanner
{
public:
    explicit Scanner(const QString &s)
        : m_s(s)
    {
    }

    void skipSeparators()
    {
        while (m_i < m_s.size()) {
            const QChar c = m_s.at(m_i);
            if (c.isSpace() || c == QLatin1Char(','))
                ++m_i;
            else
                break;
        }
    }

    bool atEnd()
    {
        skipSeparators();
        return m_i >= m_s.size();
    }

    QChar peek()
    {
        skipSeparators();
        return m_i < m_s.size() ? m_s.at(m_i) : QChar();
    }

    QChar takeChar() { return m_s.at(m_i++); }

    bool number(qreal *out)
    {
        skipSeparators();
        const int start = m_i;
        if (m_i < m_s.size()
            && (m_s.at(m_i) == QLatin1Char('+') || m_s.at(m_i) == QLatin1Char('-')))
            ++m_i;
        bool digits = false;
        while (m_i < m_s.size() && m_s.at(m_i).isDigit()) {
            ++m_i;
            digits = true;
        }
        if (m_i < m_s.size() && m_s.at(m_i) == QLatin1Char('.')) {
            ++m_i;
            while (m_i < m_s.size() && m_s.at(m_i).isDigit()) {
                ++m_i;
                digits = true;
            }
        }
        if (!digits) {
            m_i = start;
            return false;
        }
        if (m_i < m_s.size()
            && (m_s.at(m_i) == QLatin1Char('e') || m_s.at(m_i) == QLatin1Char('E'))) {
            const int save = m_i;
            ++m_i;
            if (m_i < m_s.size()
                && (m_s.at(m_i) == QLatin1Char('+') || m_s.at(m_i) == QLatin1Char('-')))
                ++m_i;
            bool expDigits = false;
            while (m_i < m_s.size() && m_s.at(m_i).isDigit()) {
                ++m_i;
                expDigits = true;
            }
            if (!expDigits)
                m_i = save;
        }
        bool ok = false;
        *out = m_s.mid(start, m_i - start).toDouble(&ok);
        return ok;
    }

    /** An arc flag is a single '0' or '1' and may be jammed against the next
     *  number, so it cannot go through number(). */
    bool flag(bool *out)
    {
        skipSeparators();
        if (m_i >= m_s.size())
            return false;
        const QChar c = m_s.at(m_i);
        if (c != QLatin1Char('0') && c != QLatin1Char('1'))
            return false;
        *out = c == QLatin1Char('1');
        ++m_i;
        return true;
    }

private:
    QString m_s;
    int m_i = 0;
};

/** One SVG elliptical arc as cubics. The endpoint parameterisation from the
 *  specification's own appendix; approximate, and the caller says so. */
void arcToCubics(QPointF from, qreal rx, qreal ry, qreal xRotDeg, bool largeArc, bool sweep,
                 QPointF to, QVector<PathCmd> *out)
{
    if (qFuzzyIsNull(rx) || qFuzzyIsNull(ry) || from == to) {
        PathCmd c;
        c.k = 'L';
        c.p = to;
        out->push_back(c);
        return;
    }
    rx = qAbs(rx);
    ry = qAbs(ry);
    const qreal phi = qDegreesToRadians(xRotDeg);
    const qreal cosPhi = std::cos(phi), sinPhi = std::sin(phi);

    const qreal dx2 = (from.x() - to.x()) / 2.0;
    const qreal dy2 = (from.y() - to.y()) / 2.0;
    const qreal x1p = cosPhi * dx2 + sinPhi * dy2;
    const qreal y1p = -sinPhi * dx2 + cosPhi * dy2;

    // Scale the radii up if they are too small to span the chord.
    const qreal lambda = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
    if (lambda > 1) {
        const qreal s = std::sqrt(lambda);
        rx *= s;
        ry *= s;
    }

    const qreal sign = largeArc != sweep ? 1.0 : -1.0;
    const qreal numerator = qMax(0.0, rx * rx * ry * ry - rx * rx * y1p * y1p
                                              - ry * ry * x1p * x1p);
    const qreal denominator = rx * rx * y1p * y1p + ry * ry * x1p * x1p;
    const qreal coef = denominator > 0 ? sign * std::sqrt(numerator / denominator) : 0;
    const qreal cxp = coef * rx * y1p / ry;
    const qreal cyp = -coef * ry * x1p / rx;

    const QPointF centre(cosPhi * cxp - sinPhi * cyp + (from.x() + to.x()) / 2.0,
                         sinPhi * cxp + cosPhi * cyp + (from.y() + to.y()) / 2.0);

    const auto angle = [&](qreal x, qreal y) { return std::atan2(y, x); };
    const qreal theta1 = angle((x1p - cxp) / rx, (y1p - cyp) / ry);
    qreal dTheta = angle((-x1p - cxp) / rx, (-y1p - cyp) / ry) - theta1;
    if (!sweep && dTheta > 0)
        dTheta -= 2 * M_PI;
    else if (sweep && dTheta < 0)
        dTheta += 2 * M_PI;

    // A cubic approximates at most 90° of arc well, so split.
    const int segments = qMax(1, int(std::ceil(qAbs(dTheta) / (M_PI / 2))));
    const qreal delta = dTheta / segments;
    const qreal k = 4.0 / 3.0 * std::tan(delta / 4.0);

    qreal theta = theta1;
    for (int i = 0; i < segments; ++i) {
        const qreal cosT1 = std::cos(theta), sinT1 = std::sin(theta);
        const qreal t2 = theta + delta;
        const qreal cosT2 = std::cos(t2), sinT2 = std::sin(t2);

        const auto onEllipse = [&](qreal ct, qreal st) {
            return QPointF(centre.x() + rx * cosPhi * ct - ry * sinPhi * st,
                           centre.y() + rx * sinPhi * ct + ry * cosPhi * st);
        };
        const auto derivative = [&](qreal ct, qreal st) {
            return QPointF(-rx * cosPhi * st - ry * sinPhi * ct,
                           -rx * sinPhi * st + ry * cosPhi * ct);
        };

        const QPointF p0 = onEllipse(cosT1, sinT1);
        const QPointF p3 = onEllipse(cosT2, sinT2);
        PathCmd c;
        c.k = 'C';
        c.c1 = p0 + k * derivative(cosT1, sinT1);
        c.c2 = p3 - k * derivative(cosT2, sinT2);
        c.p = p3;
        out->push_back(c);
        theta = t2;
    }
}

QColor parseColour(const QString &raw, bool *none)
{
    *none = false;
    const QString s = raw.trimmed().toLower();
    if (s.isEmpty() || s == QLatin1String("none") || s == QLatin1String("transparent")
        || s.startsWith(QLatin1String("url("))) {
        // A gradient paint is "none" until gradients land — honest rather than
        // wrong.
        *none = true;
        return QColor();
    }
    if (s.startsWith(QLatin1String("rgb"))) {
        static const QRegularExpression re(QStringLiteral("[-0-9.]+%?"));
        auto it = re.globalMatch(s);
        QVector<qreal> parts;
        while (it.hasNext()) {
            const QString t = it.next().captured(0);
            if (t.endsWith(QLatin1Char('%')))
                parts << t.chopped(1).toDouble() * 255.0 / 100.0;
            else
                parts << t.toDouble();
        }
        if (parts.size() >= 3) {
            QColor c(qBound(0, int(std::round(parts.at(0))), 255),
                     qBound(0, int(std::round(parts.at(1))), 255),
                     qBound(0, int(std::round(parts.at(2))), 255));
            return c;
        }
        *none = true;
        return QColor();
    }
    const QColor c(s); // #rgb, #rrggbb and the named colours, which Qt knows
    if (!c.isValid())
        *none = true;
    return c;
}

struct Inherited
{
    Paint fill = Paint::solid(Qt::black); // SVG's initial fill is black
    Stroke stroke;
    qreal opacity = 1.0;
    bool strokeSet = false;

    Inherited() { stroke.paint = Paint::none(); }
};

QMap<QString, QString> splitStyle(const QString &style)
{
    QMap<QString, QString> out;
    for (const QString &decl : style.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const int colon = decl.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        out.insert(decl.left(colon).trimmed().toLower(), decl.mid(colon + 1).trimmed());
    }
    return out;
}

// ------------------------------------------------------- gradients, coming in ---

/** An SVG length that may be a percentage, as a 0–1 fraction. */
qreal fraction(const QString &s, qreal fallback)
{
    const QString v = s.trimmed();
    if (v.isEmpty())
        return fallback;
    bool ok = false;
    if (v.endsWith(QLatin1Char('%'))) {
        const qreal n = QStringView(v).left(v.size() - 1).toDouble(&ok);
        return ok ? n / 100.0 : fallback;
    }
    const qreal n = v.toDouble(&ok);
    return ok ? n : fallback;
}

struct GradRec
{
    bool radial = false;
    bool userSpace = false;
    QString href;
    Paint::Kind kind = Paint::Linear;
    QPointF from = QPointF(0, 0);
    QPointF to = QPointF(1, 0);
    bool coordsSet = false;
    QVector<Stop> stops;
};

/** §7.14 vector patterns, by id — the `<pattern>` elements our own writer
 *  produced (FORMATS §13.12).
 *
 *  A pass of its own for the same reason the gradients are: a `fill` can point
 *  at a `<pattern>` that appears later in the file. Only patterns carrying our
 *  `data-pattern-*` note are rebuilt; a `<pattern>` from another editor has no
 *  tile, scale or recolour to recover and is reported rather than guessed at,
 *  exactly as a user-space gradient axis is. */
/** A `<pattern>` of ours carrying one of §7.14's two pixel fills. @a r is
 *  positioned on the `<pattern>` start element and is left on its end element.
 *
 *  Both are rebuilt from the `data-*` note and not from the `<image>` the
 *  writer put there for other renderers — which is the difference between
 *  reopening a fill and reopening a photograph *of* one. The plasma does not
 *  even read the image: a seed and five numbers are the field, so it is
 *  re-rendered at whatever zoom it is next asked for. The bitmap does, because
 *  pixels are all a bitmap fill is, and they go into the asset store where a
 *  picture node's pixels go. */
Paint readPixelPattern(QXmlStreamReader *r, const QXmlStreamAttributes &at, Document *d)
{
    const auto number = [&at](const char *name, qreal fallback) {
        bool ok = false;
        const qreal v = at.value(QLatin1String(name)).toString().toDouble(&ok);
        return ok ? v : fallback;
    };

    Paint out = Paint::none();
    if (at.hasAttribute(QStringLiteral("data-plasma-seed"))) {
        Doc::Plasma f;
        f.name = at.value(QStringLiteral("data-plasma")).toString();
        f.seed = at.value(QStringLiteral("data-plasma-seed")).toString().toUInt();
        const QStringList tile = at.value(QStringLiteral("data-plasma-tile"))
                                         .toString()
                                         .split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (tile.size() == 2 && tile.at(0).toDouble() > 0 && tile.at(1).toDouble() > 0)
            f.tile = QSizeF(tile.at(0).toDouble(), tile.at(1).toDouble());
        f.scale = qMax(0.01, number("data-plasma-scale", 1.0));
        f.octaves = at.value(QStringLiteral("data-plasma-octaves")).toString().toInt();
        if (f.octaves <= 0)
            f.octaves = 4;
        f.roughness = number("data-plasma-roughness", 0.5);
        f.ridged = at.value(QStringLiteral("data-plasma-ridged")) == QLatin1String("1");
        out = Paint::plasma(f, Qt::black, Qt::white);
        QVector<Stop> stops;
        const QStringList written = at.value(QStringLiteral("data-plasma-stops"))
                                            .toString()
                                            .split(QLatin1Char('|'), Qt::SkipEmptyParts);
        for (const QString &entry : written) {
            const QStringList bits = entry.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (bits.size() != 3)
                continue;
            Stop s;
            s.at = bits.at(0).toDouble();
            s.colour = QColor(bits.at(1));
            if (!s.colour.isValid())
                s.colour = Qt::black;
            s.alpha = qBound(0.0, bits.at(2).toDouble(), 1.0);
            stops.push_back(s);
        }
        if (stops.size() >= 2)
            out.stops = stops;
        out.colour = out.rampStops().first().colour;
    }

    // Past the attributes, the only child either of them has is the `<image>`,
    // and only the bitmap reads it.
    QImage pixels;
    int depth = 0;
    while (!r->atEnd()) {
        r->readNext();
        if (r->isEndElement()) {
            if (r->name() == QLatin1String("pattern") && depth == 0)
                break;
            --depth;
            continue;
        }
        if (!r->isStartElement())
            continue;
        ++depth;
        if (r->name() != QLatin1String("image"))
            continue;
        const QString href = r->attributes().value(QStringLiteral("href")).toString();
        const int comma = href.indexOf(QLatin1Char(','));
        if (href.startsWith(QLatin1String("data:")) && comma > 0)
            pixels = QImage::fromData(QByteArray::fromBase64(href.mid(comma + 1).toLatin1()));
    }

    if (out.isPlasma())
        return out;

    // A bitmap, then. No pixels is no fill: the `data-bitmap-fallback` colour
    // is what it degrades to, which is the same answer `Jai` gives an asset key
    // nothing resolves.
    Doc::Bitmap b;
    b.name = at.value(QStringLiteral("data-bitmap")).toString();
    const QStringList px = at.value(QStringLiteral("data-bitmap-pixels"))
                                   .toString()
                                   .split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (px.size() == 2 && px.at(0).toInt() > 0 && px.at(1).toInt() > 0)
        b.pixelSize = QSize(px.at(0).toInt(), px.at(1).toInt());
    b.dpi = qMax(1.0, number("data-bitmap-dpi", 96.0));
    b.scale = qMax(0.01, number("data-bitmap-scale", 1.0));
    b.rotation = number("data-bitmap-rotation", 0.0);
    QColor fallback(at.value(QStringLiteral("data-bitmap-fallback")).toString());
    if (!fallback.isValid())
        fallback = Qt::lightGray;
    if (pixels.isNull())
        return Paint::solid(fallback);
    if (d) {
        b.asset = Raster::storeImage(d, pixels);
        // Trust the pixels over the note: a file edited by hand could disagree
        // with itself, and the extent has to match what will actually be drawn.
        b.pixelSize = pixels.size();
    }
    return Paint::bitmap(b, fallback);
}

/** A `<pattern>` of ours carrying one of §13.16's three patch fills. Rebuilt
 *  from the note and never from the `<image>`, for the plasma's reason: the
 *  corners and the ramp *are* the fill, so it re-renders at whatever zoom it is
 *  next asked for rather than coming back as a picture of itself. */
Paint readPatchPattern(const QXmlStreamAttributes &at)
{
    Paint probe;
    probe.kind = Paint::ThreeColour;
    paintKindFromName(at.value(QStringLiteral("data-kind")).toString(), &probe.kind);
    if (!probe.isPatch())
        return Paint::none();
    const Paint::Kind kind = probe.kind;

    QVector<QPointF> corners;
    const QStringList written = at.value(QStringLiteral("data-patch-corners"))
                                        .toString()
                                        .split(QLatin1Char('|'), Qt::SkipEmptyParts);
    for (const QString &entry : written) {
        const QStringList bits = entry.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (bits.size() == 2)
            corners.push_back(QPointF(bits.at(0).toDouble(), bits.at(1).toDouble()));
    }
    // Fewer than three corners is not a fill path, and there is nothing here to
    // degrade *to* — the colour the `<pattern>` would have fallen back to is in
    // the stops below, so the paint is built first and dropped if they are
    // missing too.
    QVector<Stop> stops;
    for (const QString &entry : at.value(QStringLiteral("data-patch-stops"))
                                        .toString()
                                        .split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
        const QStringList bits = entry.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (bits.size() != 3)
            continue;
        Stop s;
        s.at = bits.at(0).toDouble();
        s.colour = QColor(bits.at(1));
        if (!s.colour.isValid())
            s.colour = Qt::black;
        s.alpha = qBound(0.0, bits.at(2).toDouble(), 1.0);
        stops.push_back(s);
    }
    if (stops.size() < 2)
        return Paint::none();
    if (corners.size() < 3)
        return Paint::solid(stops.first().colour);

    Paint out = Paint::gradient(kind, stops.first().colour, stops.last().colour);
    out.corners = corners;
    out.stops = stops;
    out.colour = stops.first().colour;
    return out;
}

QMap<QString, Paint> readPatterns(const QByteArray &bytes, Document *d, QStringList *warnings)
{
    QMap<QString, Paint> out;
    QXmlStreamReader r(bytes);
    while (!r.atEnd()) {
        r.readNext();
        if (!r.isStartElement() || r.name() != QLatin1String("pattern"))
            continue;

        const QXmlStreamAttributes at = r.attributes();
        const QString id = at.value(QStringLiteral("id")).toString();
        const bool ours = at.hasAttribute(QStringLiteral("data-pattern-tile"));

        // §13.16's three patch fills, which are the one kind of `<pattern>`
        // rebuilt from attributes alone — so unlike the two below this does not
        // walk to the element's end, and the `<image>` the writer left for other
        // renderers is simply skipped by the loop.
        if (at.hasAttribute(QStringLiteral("data-patch-corners"))) {
            if (!id.isEmpty()) {
                if (Paint p = readPatchPattern(at); p.kind != Paint::None)
                    out.insert(id, p);
            }
            continue;
        }

        // §7.14's two pixel fills come back in here too, because they went out
        // as a `<pattern>` as well. Each is its own note and its own early
        // return: a bitmap's pixels have to enter the asset store, a plasma's
        // field is five numbers and is rebuilt rather than read back off the
        // image we wrote for other renderers (FORMATS §§13.13–13.14).
        if (at.hasAttribute(QStringLiteral("data-bitmap-pixels"))
            || at.hasAttribute(QStringLiteral("data-plasma-seed"))) {
            if (!id.isEmpty()) {
                if (Paint p = readPixelPattern(&r, at, d); p.kind != Paint::None)
                    out.insert(id, p);
            }
            continue;
        }

        Doc::Pattern pat;
        pat.name = at.value(QStringLiteral("data-pattern")).toString();
        const QStringList tile = at.value(QStringLiteral("data-pattern-tile"))
                                         .toString()
                                         .split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (tile.size() == 2 && tile.at(0).toDouble() > 0 && tile.at(1).toDouble() > 0)
            pat.tile = QSizeF(tile.at(0).toDouble(), tile.at(1).toDouble());
        pat.scale = at.value(QStringLiteral("data-pattern-scale")).toString().toDouble();
        pat.spacing = at.value(QStringLiteral("data-pattern-spacing")).toString().toDouble();
        pat.rotation = at.value(QStringLiteral("data-pattern-rotation")).toString().toDouble();
        if (pat.scale <= 0)
            pat.scale = 1.0;
        if (pat.spacing <= 0)
            pat.spacing = 1.0;
        if (const QColor c(at.value(QStringLiteral("data-pattern-ink")).toString()); c.isValid())
            pat.ink = c;
        if (const QColor c(at.value(QStringLiteral("data-pattern-paper")).toString()); c.isValid())
            pat.paper = c;

        // `placed()` scaled the geometry and centred it in the pitch on the way
        // out; the same matrix inverted takes it back to tile units, so what
        // comes in is the tile that went out rather than a tile at the size it
        // happened to be exported at.
        const qreal s = qBound(0.01, pat.scale, 10.0);
        const QSizeF step = pat.pitch();
        const QTransform place = QTransform::fromScale(s, s)
                * QTransform::fromTranslate((step.width() - pat.tile.width() * s) / 2.0,
                                            (step.height() - pat.tile.height() * s) / 2.0);
        const QTransform back = place.inverted();

        bool inOrigin = false;
        int depth = 0;
        while (!r.atEnd()) {
            r.readNext();
            if (r.isEndElement()) {
                if (r.name() == QLatin1String("pattern"))
                    break;
                if (r.name() == QLatin1String("g") && depth-- == 1)
                    inOrigin = false;
                continue;
            }
            if (!r.isStartElement())
                continue;
            if (r.name() == QLatin1String("g")) {
                ++depth;
                if (depth == 1) {
                    inOrigin = r.attributes().value(QStringLiteral("data-pattern-cell"))
                            == QLatin1String("origin");
                }
                continue;
            }
            if (!inOrigin || r.name() != QLatin1String("path"))
                continue;
            const QXmlStreamAttributes pa = r.attributes();
            PatternElement e;
            e.cmds = parsePathData(pa.value(QStringLiteral("d")).toString(), nullptr);
            if (e.cmds.isEmpty())
                continue;
            const QString strokeAttr = pa.value(QStringLiteral("stroke")).toString();
            e.stroked = !strokeAttr.isEmpty() && strokeAttr != QLatin1String("none");
            if (e.stroked) {
                e.width = pa.value(QStringLiteral("stroke-width")).toString().toDouble() / s;
                if (e.width <= 0)
                    e.width = 1.0;
            }
            e.evenOdd = pa.value(QStringLiteral("fill-rule")) == QLatin1String("evenodd");
            // Which of the fill's two colours this element wore. Written as the
            // colour itself, so it is read back by comparison rather than by a
            // flag nothing else would understand.
            const QString worn = e.stroked ? strokeAttr
                                           : pa.value(QStringLiteral("fill")).toString();
            e.paper = QColor(worn).isValid()
                    && QColor(worn).rgb() == pat.paper.rgb()
                    && pat.paper.rgb() != pat.ink.rgb();
            for (PathCmd &c : e.cmds) {
                c.c1 = back.map(c.c1);
                c.c2 = back.map(c.c2);
                c.p = back.map(c.p);
            }
            pat.elements.push_back(e);
        }

        if (id.isEmpty())
            continue;
        if (!ours || pat.elements.isEmpty()) {
            if (warnings) {
                *warnings << QStringLiteral("pattern #%1 is not one this build wrote and its "
                                            "tile could not be recovered; the objects using it "
                                            "were left unfilled")
                                     .arg(id);
            }
            continue;
        }
        out.insert(id, Paint::pattern(pat));
    }
    return out;
}

/** Gradient definitions, by id.
 *
 *  A gradient can be referenced before the `<defs>` that holds it, and it can
 *  inherit its stops from another gradient through `href`, so this is a pass of
 *  its own over the bytes rather than something the main walk can do inline. */
QMap<QString, Paint> readGradients(const QByteArray &bytes, QStringList *warnings)
{
    QMap<QString, GradRec> recs;
    QXmlStreamReader r(bytes);
    while (!r.atEnd()) {
        r.readNext();
        if (!r.isStartElement())
            continue;
        const QString tag = r.name().toString();
        const bool linear = tag == QLatin1String("linearGradient");
        const bool radial = tag == QLatin1String("radialGradient");
        if (!linear && !radial)
            continue;

        const QXmlStreamAttributes at = r.attributes();
        const QString id = at.value(QStringLiteral("id")).toString();
        GradRec rec;
        rec.radial = radial;
        rec.userSpace = at.value(QStringLiteral("gradientUnits")).toString()
                == QLatin1String("userSpaceOnUse");
        // SVG 2 spells it `href`; every file an editor wrote before that spells
        // it `xlink:href`, which a namespace-aware reader only answers to by
        // its namespace URI and not by the prefix.
        rec.href = at.value(QStringLiteral("href")).toString();
        if (rec.href.isEmpty()) {
            rec.href = at.value(QStringLiteral("http://www.w3.org/1999/xlink"),
                                QStringLiteral("href"))
                               .toString();
        }
        if (rec.href.startsWith(QLatin1Char('#')))
            rec.href = rec.href.mid(1);

        if (radial) {
            const qreal cx = fraction(at.value(QStringLiteral("cx")).toString(), 0.5);
            const qreal cy = fraction(at.value(QStringLiteral("cy")).toString(), 0.5);
            const qreal rad = fraction(at.value(QStringLiteral("r")).toString(), 0.5);
            rec.from = QPointF(cx, cy);
            rec.to = QPointF(cx + rad, cy);
            // objectBoundingBox radial gradients are elliptical on a box that
            // is not square, which is what our Elliptical kind means.
            rec.kind = Paint::Elliptical;
            rec.coordsSet = at.hasAttribute(QStringLiteral("cx"))
                    || at.hasAttribute(QStringLiteral("cy"))
                    || at.hasAttribute(QStringLiteral("r"));
        } else {
            rec.from = QPointF(fraction(at.value(QStringLiteral("x1")).toString(), 0),
                               fraction(at.value(QStringLiteral("y1")).toString(), 0));
            rec.to = QPointF(fraction(at.value(QStringLiteral("x2")).toString(), 1),
                             fraction(at.value(QStringLiteral("y2")).toString(), 0));
            rec.kind = Paint::Linear;
            rec.coordsSet = at.hasAttribute(QStringLiteral("x1"))
                    || at.hasAttribute(QStringLiteral("x2"));
        }
        // Our own writer leaves a note saying what the ramp really was, so a
        // conical and a square gradient survive our own round-trip even though
        // SVG has no way to express either. A *patch* kind is refused here: it
        // never goes out as a gradient element, and a `data-kind` claiming one
        // on a `<radialGradient>` would arrive with no corners to paint.
        Paint declared;
        declared.kind = rec.kind;
        if (paintKindFromName(at.value(QStringLiteral("data-kind")).toString(), &declared.kind)
            && declared.isGradient() && !declared.isPatch())
            rec.kind = declared.kind;
        const QStringList axis = at.value(QStringLiteral("data-axis"))
                                         .toString()
                                         .split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (rec.kind == Paint::Square && axis.size() == 4) {
            rec.from = QPointF(axis.at(0).toDouble(), axis.at(1).toDouble());
            rec.to = QPointF(axis.at(2).toDouble(), axis.at(3).toDouble());
            rec.coordsSet = true;
        }

        const QString end = tag;
        while (!r.atEnd()) {
            r.readNext();
            if (r.isEndElement() && r.name() == end)
                break;
            if (!r.isStartElement() || r.name() != QLatin1String("stop"))
                continue;
            const QXmlStreamAttributes sa = r.attributes();
            const QMap<QString, QString> style =
                    splitStyle(sa.value(QStringLiteral("style")).toString());
            const auto look = [&](const QString &name) -> QString {
                if (style.contains(name))
                    return style.value(name);
                return sa.value(name).toString();
            };
            Stop s;
            s.at = qBound(0.0, fraction(sa.value(QStringLiteral("offset")).toString(), 0), 1.0);
            bool none = false;
            s.colour = parseColour(look(QStringLiteral("stop-color")), &none);
            if (none || !s.colour.isValid())
                s.colour = Qt::black;
            const QString op = look(QStringLiteral("stop-opacity"));
            if (!op.isEmpty())
                s.alpha = qBound(0.0, op.toDouble(), 1.0);
            rec.stops.push_back(s);
        }
        if (!id.isEmpty())
            recs.insert(id, rec);
    }

    // href inheritance: stops, and coordinates the child did not state. Bounded
    // so a file that points two gradients at each other cannot spin.
    for (int pass = 0; pass < 4; ++pass) {
        bool changed = false;
        for (auto it = recs.begin(); it != recs.end(); ++it) {
            GradRec &rec = it.value();
            if (rec.href.isEmpty() || !recs.contains(rec.href))
                continue;
            const GradRec parent = recs.value(rec.href);
            if (rec.stops.isEmpty() && !parent.stops.isEmpty()) {
                rec.stops = parent.stops;
                changed = true;
            }
            if (!rec.coordsSet && parent.coordsSet && parent.radial == rec.radial) {
                rec.from = parent.from;
                rec.to = parent.to;
                rec.coordsSet = true;
                changed = true;
            }
            if (!parent.href.isEmpty() && parent.href != rec.href)
                rec.href = parent.href;
            else
                rec.href.clear();
        }
        if (!changed)
            break;
    }

    QMap<QString, Paint> out;
    for (auto it = recs.cbegin(); it != recs.cend(); ++it) {
        const GradRec &rec = it.value();
        if (rec.stops.isEmpty()) {
            if (warnings)
                *warnings << QStringLiteral("gradient #%1 has no stops; ignored").arg(it.key());
            continue;
        }
        if (rec.stops.size() == 1) {
            out.insert(it.key(), Paint::solid(rec.stops.first().colour, rec.stops.first().alpha));
            continue;
        }
        if (rec.userSpace) {
            // Our axis is in bounding-box units and a user-space axis cannot be
            // converted without knowing which object it is painting — which
            // varies per object. The first stop is a defensible fallback; a
            // wrong-looking ramp is not.
            if (warnings)
                *warnings << QStringLiteral(
                                     "gradient #%1 uses gradientUnits=\"userSpaceOnUse\", which "
                                     "this build cannot place; read as its first colour")
                                     .arg(it.key());
            out.insert(it.key(), Paint::solid(rec.stops.first().colour, rec.stops.first().alpha));
            continue;
        }
        Paint p;
        p.kind = rec.kind;
        p.stops = rec.stops;
        p.from = rec.from;
        p.to = rec.to;
        p.colour = rec.stops.first().colour;
        out.insert(it.key(), p);
    }
    return out;
}

/** Arrowheads, by marker id.
 *
 *  Only our own markers are recognised, by the `data-arrow` note the writer
 *  leaves: a marker from another editor is an arbitrary piece of artwork and
 *  there is no sound way to guess which of our thirteen shapes it meant. */
QMap<QString, Arrow> readMarkers(const QByteArray &bytes, QStringList *warnings)
{
    QMap<QString, Arrow> out;
    QXmlStreamReader r(bytes);
    while (!r.atEnd()) {
        r.readNext();
        if (!r.isStartElement() || r.name() != QLatin1String("marker"))
            continue;
        const QXmlStreamAttributes at = r.attributes();
        const QString id = at.value(QStringLiteral("id")).toString();
        Arrow a = Arrow::None;
        if (arrowFromName(at.value(QStringLiteral("data-arrow")).toString(), &a)) {
            if (!id.isEmpty())
                out.insert(id, a);
        } else if (warnings) {
            *warnings << QStringLiteral("marker #%1 is not one of our arrowheads; line ends "
                                        "dropped")
                                 .arg(id);
        }
    }
    return out;
}

/** The id inside `url(#thing)`, or empty. */
QString urlRef(const QString &value)
{
    const QString v = value.trimmed();
    if (!v.startsWith(QLatin1String("url(")) || !v.endsWith(QLatin1Char(')')))
        return QString();
    QString inner = v.mid(4, v.size() - 5).trimmed();
    if (inner.startsWith(QLatin1Char('"')) || inner.startsWith(QLatin1Char('\'')))
        inner = inner.mid(1, inner.size() - 2);
    return inner.startsWith(QLatin1Char('#')) ? inner.mid(1) : QString();
}

/** A root `width`/`height` in document pixels, or 0 when it says nothing
 *  usable. A bare number is already in user units; `50%` is a share of a
 *  viewport we do not have, so it is "nothing usable" rather than a guess. */
qreal rootLengthPx(const QString &text)
{
    const QString value = text.trimmed();
    if (value.isEmpty() || value.endsWith(QLatin1Char('%')))
        return 0;
    int end = 0;
    while (end < value.size()
           && (value.at(end).isDigit() || value.at(end) == QLatin1Char('.')
               || value.at(end) == QLatin1Char('+') || value.at(end) == QLatin1Char('-')
               || value.at(end) == QLatin1Char('e') || value.at(end) == QLatin1Char('E')))
        ++end;
    bool ok = false;
    const qreal number = value.left(end).toDouble(&ok);
    if (!ok || number <= 0)
        return 0;
    const QString suffix = value.mid(end).trimmed();
    // Geom::unitFromName answers Px for anything it does not know, which is
    // the right answer for both "no suffix" and SVG's own "px".
    return number * Geom::perUnit(Geom::unitFromName(suffix));
}

} // namespace

QTransform parseTransformList(const QString &spec)
{
    QTransform result;
    static const QRegularExpression re(
            QStringLiteral("(matrix|translate|scale|rotate|skewX|skewY)\\s*\\(([^)]*)\\)"));
    auto it = re.globalMatch(spec);
    while (it.hasNext()) {
        const auto m = it.next();
        const QString fn = m.captured(1);
        QVector<qreal> a;
        Scanner sc(m.captured(2));
        qreal v = 0;
        while (sc.number(&v))
            a << v;

        QTransform t;
        if (fn == QLatin1String("matrix") && a.size() == 6) {
            t = QTransform(a[0], a[1], a[2], a[3], a[4], a[5]);
        } else if (fn == QLatin1String("translate") && !a.isEmpty()) {
            t = Geom::translate(a[0], a.size() > 1 ? a[1] : 0);
        } else if (fn == QLatin1String("scale") && !a.isEmpty()) {
            t = Geom::scale(a[0], a.size() > 1 ? a[1] : a[0]);
        } else if (fn == QLatin1String("rotate") && !a.isEmpty()) {
            if (a.size() >= 3)
                t = Geom::about(Geom::rotate(a[0]), QPointF(a[1], a[2]));
            else
                t = Geom::rotate(a[0]);
        } else if (fn == QLatin1String("skewX") && !a.isEmpty()) {
            t = QTransform(1, 0, std::tan(qDegreesToRadians(a[0])), 1, 0, 0);
        } else if (fn == QLatin1String("skewY") && !a.isEmpty()) {
            t = QTransform(1, std::tan(qDegreesToRadians(a[0])), 0, 1, 0, 0);
        } else {
            continue;
        }
        // Transform lists apply left to right, outermost first:
        // translate(10 0) scale(2) scales, then translates by an unscaled 10.
        result = Geom::mul(result, t);
    }
    return result;
}

QVector<PathCmd> parsePathData(const QString &d, QStringList *warnings)
{
    QVector<PathCmd> out;
    Scanner sc(d);
    QPointF cursor, start;
    QPointF lastControl;
    char lastCmd = 0;
    char cmd = 0;

    const auto push = [&](char k, QPointF c1, QPointF c2, QPointF p) {
        PathCmd c;
        c.k = k;
        c.c1 = c1;
        c.c2 = c2;
        c.p = p;
        out.push_back(c);
    };

    while (!sc.atEnd()) {
        const QChar peeked = sc.peek();
        if (peeked.isLetter()) {
            cmd = sc.takeChar().toLatin1();
        } else if (cmd == 0) {
            break;
        } else if (cmd == 'M') {
            cmd = 'L'; // a bare moveto followed by more pairs means linetos
        } else if (cmd == 'm') {
            cmd = 'l';
        }

        const bool rel = QChar::fromLatin1(cmd).isLower();
        const QPointF base = rel ? cursor : QPointF();
        qreal a = 0, b = 0, c = 0, e = 0, f = 0, g = 0;

        switch (QChar::fromLatin1(cmd).toUpper().toLatin1()) {
        case 'M':
            if (!sc.number(&a) || !sc.number(&b))
                return out;
            cursor = base + QPointF(a, b);
            start = cursor;
            push('M', {}, {}, cursor);
            break;
        case 'L':
            if (!sc.number(&a) || !sc.number(&b))
                return out;
            cursor = base + QPointF(a, b);
            push('L', {}, {}, cursor);
            break;
        case 'H':
            if (!sc.number(&a))
                return out;
            cursor = QPointF((rel ? cursor.x() : 0) + a, cursor.y());
            push('L', {}, {}, cursor);
            break;
        case 'V':
            if (!sc.number(&a))
                return out;
            cursor = QPointF(cursor.x(), (rel ? cursor.y() : 0) + a);
            push('L', {}, {}, cursor);
            break;
        case 'C': {
            if (!sc.number(&a) || !sc.number(&b) || !sc.number(&c) || !sc.number(&e)
                || !sc.number(&f) || !sc.number(&g))
                return out;
            const QPointF c1 = base + QPointF(a, b);
            const QPointF c2 = base + QPointF(c, e);
            cursor = base + QPointF(f, g);
            push('C', c1, c2, cursor);
            lastControl = c2;
            break;
        }
        case 'S': {
            if (!sc.number(&a) || !sc.number(&b) || !sc.number(&c) || !sc.number(&e))
                return out;
            // S reflects the previous control point, and only when the previous
            // command was of the matching kind.
            const bool reflect = lastCmd == 'C' || lastCmd == 'S';
            const QPointF c1 = reflect ? cursor * 2 - lastControl : cursor;
            const QPointF c2 = base + QPointF(a, b);
            cursor = base + QPointF(c, e);
            push('C', c1, c2, cursor);
            lastControl = c2;
            break;
        }
        case 'Q': {
            if (!sc.number(&a) || !sc.number(&b) || !sc.number(&c) || !sc.number(&e))
                return out;
            const QPointF q = base + QPointF(a, b);
            const QPointF p1 = base + QPointF(c, e);
            // Quadratics convert to cubics exactly.
            push('C', cursor + (q - cursor) * 2.0 / 3.0, p1 + (q - p1) * 2.0 / 3.0, p1);
            lastControl = q;
            cursor = p1;
            break;
        }
        case 'T': {
            if (!sc.number(&a) || !sc.number(&b))
                return out;
            const bool reflect = lastCmd == 'Q' || lastCmd == 'T';
            const QPointF q = reflect ? cursor * 2 - lastControl : cursor;
            const QPointF p1 = base + QPointF(a, b);
            push('C', cursor + (q - cursor) * 2.0 / 3.0, p1 + (q - p1) * 2.0 / 3.0, p1);
            lastControl = q;
            cursor = p1;
            break;
        }
        case 'A': {
            bool large = false, sweep = false;
            if (!sc.number(&a) || !sc.number(&b) || !sc.number(&c) || !sc.flag(&large)
                || !sc.flag(&sweep) || !sc.number(&e) || !sc.number(&f))
                return out;
            const QPointF to = base + QPointF(e, f);
            arcToCubics(cursor, a, b, c, large, sweep, to, &out);
            if (warnings && !warnings->contains(QStringLiteral("elliptical arcs approximated")))
                warnings->append(QStringLiteral("elliptical arcs approximated"));
            cursor = to;
            break;
        }
        case 'Z':
            push('Z', {}, {}, start);
            cursor = start;
            break;
        default:
            if (warnings) {
                warnings->append(
                        QStringLiteral("skipped unsupported path command '%1'").arg(QChar(cmd)));
            }
            return out;
        }
        lastCmd = QChar::fromLatin1(cmd).toUpper().toLatin1();
    }
    return out;
}

QByteArray write(const Document &d, QStringList *warnings)
{
    const Page *page = d.page();
    if (!page)
        return QByteArray();

    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.setAutoFormattingIndent(2);
    w.writeStartDocument();
    w.writeStartElement(QStringLiteral("svg"));
    w.writeAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.w3.org/2000/svg"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("1.1"));
    w.writeAttribute(QStringLiteral("width"),
                     QStringLiteral("%1mm").arg(num(Geom::toUnit(page->width, Geom::Unit::Mm))));
    w.writeAttribute(QStringLiteral("height"),
                     QStringLiteral("%1mm").arg(num(Geom::toUnit(page->height, Geom::Unit::Mm))));
    w.writeAttribute(QStringLiteral("viewBox"),
                     QStringLiteral("0 0 %1 %2").arg(num(page->width), num(page->height)));
    if (!d.title.isEmpty())
        w.writeTextElement(QStringLiteral("title"), d.title);

    // Collect first, write second: a reference cannot be emitted before the
    // <defs> it points at without the file being invalid in a strict reader.
    Defs defs;
    for (const Layer &l : page->layers) {
        for (const Node &n : l.children)
            collectDefs(n, &defs);
    }
    if (!defs.gradients.isEmpty() || !defs.arrowShapes.isEmpty() || !defs.filters.isEmpty()
        || !defs.patterns.isEmpty()) {
        w.writeStartElement(QStringLiteral("defs"));
        for (auto it = defs.gradients.cbegin(); it != defs.gradients.cend(); ++it)
            writeGradient(&w, it.key(), it.value());
        for (auto it = defs.patterns.cbegin(); it != defs.patterns.cend(); ++it)
            writeTexture(&w, it.key(), it.value(), &d, warnings);
        for (auto it = defs.arrowShapes.cbegin(); it != defs.arrowShapes.cend(); ++it) {
            writeMarker(&w, it.key(), it.value(), defs.arrowColours.value(it.key()),
                        defs.arrowStarts.value(it.key()));
        }
        QStringList dropped;
        for (auto it = defs.filters.cbegin(); it != defs.filters.cend(); ++it)
            dropped += writeFilter(&w, it.key(), it.value());
        dropped.removeDuplicates();
        if (warnings && !dropped.isEmpty()) {
            warnings->append(QStringLiteral("SVG cannot express these effects, so they were "
                                            "left out: %1")
                                     .arg(dropped.join(QStringLiteral(", "))));
        }
        w.writeEndElement();
    }

    for (const Layer &l : page->layers) {
        w.writeStartElement(QStringLiteral("g"));
        w.writeAttribute(QStringLiteral("id"), QStringLiteral("n%1").arg(l.id));
        w.writeAttribute(QStringLiteral("data-name"), l.name);
        if (!l.visible)
            w.writeAttribute(QStringLiteral("display"), QStringLiteral("none"));
        for (const Node &n : l.children)
            writeNode(&w, n, &defs, &d, warnings);
        w.writeEndElement();
    }

    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

bool save(const QString &path, const Document &d, QString *error, QStringList *warnings)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const QByteArray bytes = write(d, warnings);
    if (f.write(bytes) != bytes.size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    if (error)
        error->clear();
    return true;
}

bool read(const QByteArray &bytes, Document *out, QString *error, QStringList *warnings,
          const QString &baseDir)
{
    // The document is built first, before the def passes rather than after
    // them, because one kind of def *writes to it*: a §7.14 bitmap fill's
    // pixels belong in the asset store, which is where a picture node's go
    // (FORMATS §13.13). Everything else about the order is unchanged.
    Document d = Document::blank();
    Page &page = d.pages[0];
    page.layers[0].children.clear();

    // Two passes over the bytes before the walk: a reference can point forwards
    // and a gradient can inherit from another one.
    // One map of paints by id. A `fill` does not care whether the thing it
    // points at was a ramp or a tile, so neither does the lookup.
    QMap<QString, Paint> gradients = readGradients(bytes, warnings);
    const QMap<QString, Paint> readPats = readPatterns(bytes, &d, warnings);
    for (auto it = readPats.cbegin(); it != readPats.cend(); ++it)
        gradients.insert(it.key(), it.value());
    const QMap<QString, Arrow> markers = readMarkers(bytes, warnings);

    QXmlStreamReader r(bytes);

    // Document pixels per user unit, from the root element — see the `<svg>`
    // branch below. 1 until a file says otherwise, and applied to the finished
    // layers at the end rather than during the walk, because a group's
    // children are relative to the group and a scale folded in twice is a
    // scale squared.
    qreal perUserUnit = 1.0;

    // Children are collected into their own buffer per nesting level and
    // attached when the group closes. Holding pointers into a growing QVector
    // would be a reallocation waiting to happen.
    QVector<Inherited> stack{Inherited()};
    QVector<QVector<Node>> levels{QVector<Node>()};
    QVector<Node> groups;
    int depth = 0;

    // A top-level, untransformed <g> is read as a **layer**, because that is
    // what the writer emits one of per layer — so our own files round-trip
    // without every layer coming back as a group. (It is also what SVG editors
    // use for layers.) A top-level <g> that carries a transform is a group:
    // layers have no transform of their own and reading it as one would lose
    // the matrix.
    QVector<Layer> layers;
    bool inLayer = false;
    Layer currentLayer;

    const auto styleOf = [&](const QXmlStreamAttributes &at, Inherited base) {
        // style wins over the presentation attributes, as the cascade requires.
        const QMap<QString, QString> style =
                splitStyle(at.value(QStringLiteral("style")).toString());
        const auto look = [&](const QString &name) -> QString {
            if (style.contains(name))
                return style.value(name);
            if (at.hasAttribute(name))
                return at.value(name).toString();
            return QString();
        };

        /** A paint value: `url(#grad)` resolves against the gradients pass,
         *  anything else is a colour. */
        const auto paintOf = [&gradients](const QString &value, bool *none) {
            const QString ref = urlRef(value);
            if (!ref.isEmpty()) {
                if (gradients.contains(ref)) {
                    *none = false;
                    return gradients.value(ref);
                }
                *none = true; // a reference to something we did not find
                return Paint::none();
            }
            const QColor c = parseColour(value, none);
            return *none ? Paint::none() : Paint::solid(c);
        };

        const QString fill = look(QStringLiteral("fill"));
        if (!fill.isEmpty()) {
            bool none = false;
            base.fill = paintOf(fill, &none);
        }
        const QString fillOpacity = look(QStringLiteral("fill-opacity"));
        if (!fillOpacity.isEmpty() && base.fill.kind != Paint::None)
            base.fill.alpha = fillOpacity.toDouble();

        const QString stroke = look(QStringLiteral("stroke"));
        if (!stroke.isEmpty()) {
            bool none = false;
            base.stroke.paint = paintOf(stroke, &none);
            base.strokeSet = true;
        }
        const QString strokeOpacity = look(QStringLiteral("stroke-opacity"));
        if (!strokeOpacity.isEmpty() && base.stroke.paint.kind != Paint::None)
            base.stroke.paint.alpha = strokeOpacity.toDouble();
        const QString strokeWidth = look(QStringLiteral("stroke-width"));
        if (!strokeWidth.isEmpty())
            base.stroke.width = strokeWidth.toDouble();
        const QString cap = look(QStringLiteral("stroke-linecap"));
        if (cap == QLatin1String("round"))
            base.stroke.cap = Qt::RoundCap;
        else if (cap == QLatin1String("square"))
            base.stroke.cap = Qt::SquareCap;
        const QString join = look(QStringLiteral("stroke-linejoin"));
        if (join == QLatin1String("round"))
            base.stroke.join = Qt::RoundJoin;
        else if (join == QLatin1String("bevel"))
            base.stroke.join = Qt::BevelJoin;
        const QString dash = look(QStringLiteral("stroke-dasharray"));
        if (!dash.isEmpty() && dash != QLatin1String("none")) {
            base.stroke.dash.clear();
            Scanner sc(dash);
            qreal v = 0;
            while (sc.number(&v)) {
                if (base.stroke.width > 0)
                    base.stroke.dash << v / base.stroke.width;
            }
        }
        const QString mitre = look(QStringLiteral("stroke-miterlimit"));
        if (!mitre.isEmpty())
            base.stroke.mitre = qMax(1.0, mitre.toDouble());
        // SVG's own name for a cosmetic stroke, which is what a hairline is.
        if (look(QStringLiteral("vector-effect")) == QLatin1String("non-scaling-stroke"))
            base.stroke.hairline = true;
        StrokeAlign align = StrokeAlign::Centre;
        if (strokeAlignFromName(look(QStringLiteral("data-stroke-align")), &align))
            base.stroke.align = align;
        const auto readMarker = [&](const QString &attr, Arrow *into) {
            const QString ref = urlRef(look(attr));
            if (!ref.isEmpty() && markers.contains(ref))
                *into = markers.value(ref);
        };
        readMarker(QStringLiteral("marker-start"), &base.stroke.startArrow);
        readMarker(QStringLiteral("marker-end"), &base.stroke.endArrow);

        const QString opacity = look(QStringLiteral("opacity"));
        if (!opacity.isEmpty())
            base.opacity = opacity.toDouble();
        else
            base.opacity = 1.0; // opacity does not inherit multiplicatively here
        return base;
    };

    /** Font attributes off one element, cascading over @a base. */
    const auto fontOf = [](const QXmlStreamAttributes &at, CharFmt base) {
        const QMap<QString, QString> style =
                splitStyle(at.value(QStringLiteral("style")).toString());
        const auto look = [&](const QString &name) -> QString {
            if (style.contains(name))
                return style.value(name);
            if (at.hasAttribute(name))
                return at.value(name).toString();
            return QString();
        };
        const QString family = look(QStringLiteral("font-family"));
        if (!family.isEmpty()) {
            // A font-family list is a fallback chain; the first name is the one
            // we would use anyway, and quotes are the CSS spelling.
            base.family = family.split(QLatin1Char(',')).first().trimmed();
            base.family.remove(QLatin1Char('\''));
            base.family.remove(QLatin1Char('"'));
        }
        const QString size = look(QStringLiteral("font-size"));
        if (!size.isEmpty()) {
            // User units are document pixels; a pt or px suffix is explicit.
            QString v = size.trimmed();
            qreal mult = 72.0 / 96.0; // user units -> points
            if (v.endsWith(QLatin1String("pt"))) {
                v.chop(2);
                mult = 1.0;
            } else if (v.endsWith(QLatin1String("px"))) {
                v.chop(2);
            }
            bool ok = false;
            const qreal n = v.toDouble(&ok);
            if (ok && n > 0)
                base.size = n * mult;
        }
        const QString weight = look(QStringLiteral("font-weight"));
        if (!weight.isEmpty()) {
            bool numeric = false;
            const int n = weight.toInt(&numeric);
            base.bold = numeric ? n >= 600 : weight == QLatin1String("bold");
        }
        const QString slant = look(QStringLiteral("font-style"));
        if (!slant.isEmpty())
            base.italic = slant == QLatin1String("italic") || slant == QLatin1String("oblique");
        const QString deco = look(QStringLiteral("text-decoration"));
        if (!deco.isEmpty()) {
            base.underline = deco.contains(QLatin1String("underline")) ? CharFmt::Single
                                                                       : CharFmt::NoUnderline;
        }
        const QString track = look(QStringLiteral("letter-spacing"));
        if (!track.isEmpty()) {
            bool ok = false;
            const qreal px = track.toDouble(&ok);
            const qreal em = TextLayout::emPixels(base);
            if (ok && em > 0)
                base.tracking = px / em * 1000.0;
        }
        return base;
    };

    /** One placed span of characters, as the file put it. */
    struct Span
    {
        QPointF pos;
        CharFmt fmt;
        QString text;
    };

    /** Consume a `<text>` or a whole text `<g>` and fold its spans back into
     *  one text object — one object, not one per span, so an SVG we wrote
     *  reopens as the single object it left as. Run-level formatting does not
     *  survive the trip: each line takes its first span's format (§15.5). */
    const auto readTextInto = [&](QVector<Span> *spans, CharFmt base) {
        int depth = 1;
        while (!r.atEnd()) {
            r.readNext();
            if (r.isEndElement()) {
                if (--depth == 0)
                    return;
                continue;
            }
            if (!r.isStartElement())
                continue;
            const QString tag = r.name().toString();
            if (tag == QLatin1String("text") || tag == QLatin1String("tspan")) {
                const QXmlStreamAttributes sa = r.attributes();
                const CharFmt fmt = fontOf(sa, base);
                QPointF at(0, 0);
                Scanner sx(sa.value(QStringLiteral("x")).toString());
                Scanner sy(sa.value(QStringLiteral("y")).toString());
                qreal vx = 0, vy = 0;
                if (sx.number(&vx))
                    at.setX(vx);
                if (sy.number(&vy))
                    at.setY(vy);
                if (sa.hasAttribute(QStringLiteral("transform"))) {
                    const QTransform st =
                            parseTransformList(sa.value(QStringLiteral("transform")).toString());
                    at = st.map(at);
                }
                const QString txt =
                        r.readElementText(QXmlStreamReader::IncludeChildElements);
                if (!txt.isEmpty())
                    spans->push_back(Span{at, fmt, txt});
                continue; // readElementText already consumed the end element
            }
            ++depth;
        }
    };

    /** Spans to a text body: same baseline means same line. */
    const auto bodyFromSpans = [](QVector<Span> spans, QPointF *originOut, qreal *ascentOut) {
        std::sort(spans.begin(), spans.end(), [](const Span &a, const Span &b) {
            if (!qFuzzyCompare(a.pos.y() + 1000, b.pos.y() + 1000))
                return a.pos.y() < b.pos.y();
            return a.pos.x() < b.pos.x();
        });
        TextBody body;
        qreal minX = 0, firstY = 0, ascent = 0;
        bool first = true;
        for (int i = 0; i < spans.size();) {
            int j = i;
            TextPara para;
            QString text;
            while (j < spans.size()
                   && qFuzzyCompare(spans.at(j).pos.y() + 1000, spans.at(i).pos.y() + 1000)) {
                text += spans.at(j).text;
                ++j;
            }
            para.runs.push_back(TextRun{text, spans.at(i).fmt});
            body.paras.push_back(para);
            if (first) {
                minX = spans.at(i).pos.x();
                firstY = spans.at(i).pos.y();
                ascent = QFontMetricsF(TextLayout::shapingFont(spans.at(i).fmt)).ascent()
                        / TextLayout::oversample();
                first = false;
            } else {
                minX = qMin(minX, spans.at(i).pos.x());
            }
            i = j;
        }
        if (body.paras.isEmpty())
            body.paras.push_back(TextPara{{TextRun{}}, ParaFmt()});
        // The file places a baseline; our local origin is the block's top-left.
        *originOut = QPointF(minX, firstY - ascent);
        *ascentOut = ascent;
        return body;
    };

    while (!r.atEnd()) {
        r.readNext();
        if (r.isEndElement()) {
            if (r.name() != QLatin1String("g"))
                continue;
            if (depth > 0) {
                --depth;
                Node g = groups.takeLast();
                g.children = levels.takeLast();
                stack.removeLast();
                levels.last().push_back(g);
            } else if (inLayer) {
                currentLayer.children = levels.takeLast();
                layers.push_back(currentLayer);
                stack.removeLast();
                inLayer = false;
            }
            continue;
        }
        if (!r.isStartElement())
            continue;

        const QString tag = r.name().toString();
        const QXmlStreamAttributes at = r.attributes();
        const Inherited style = styleOf(at, stack.last());
        const QTransform t = at.hasAttribute(QStringLiteral("transform"))
                ? parseTransformList(at.value(QStringLiteral("transform")).toString())
                : QTransform();

        if (tag == QLatin1String("svg")) {
            const QString vb = at.value(QStringLiteral("viewBox")).toString();
            Scanner sc(vb);
            qreal v[4];
            const bool haveBox = sc.number(&v[0]) && sc.number(&v[1]) && sc.number(&v[2])
                    && sc.number(&v[3]) && v[2] > 0 && v[3] > 0;
            if (haveBox) {
                page.width = v[2];
                page.height = v[3];
            }

            // `width`/`height` state what the page is physically; the viewBox
            // states how many user units span it. The ratio is what one user
            // unit is worth, and ignoring it imported every file whose unit is
            // not our own at the wrong size: a Serif application's unit is the
            // point, so a drawing arriving through DRAWcreator (§32) came in
            // at 72/96 — three-quarter size, with no warning.
            //
            // Our own writer emits millimetres against a pixel viewBox, where
            // the ratio is 1 but for rounding, hence the 0.1% band: a real
            // unit mismatch is 4/3 or 25.4/96 and nowhere near it.
            const qreal pw = rootLengthPx(at.value(QStringLiteral("width")).toString());
            const qreal ph = rootLengthPx(at.value(QStringLiteral("height")).toString());
            if (pw > 0 && ph > 0) {
                if (!haveBox) {
                    page.width = pw;
                    page.height = ph;
                } else {
                    const qreal kx = pw / v[2];
                    const qreal ky = ph / v[3];
                    // Uniform only. A file whose two ratios disagree is
                    // stretching its own viewBox, and the honest reading of
                    // that is the viewBox, not an aspect change nobody asked
                    // for.
                    if (qAbs(kx - ky) < 1e-3 * kx && qAbs(kx - 1.0) > 1e-3) {
                        perUserUnit = kx;
                        page.width = pw;
                        page.height = ph;
                    }
                }
            }
            continue;
        }
        if (tag == QLatin1String("title")) {
            d.title = r.readElementText();
            continue;
        }
        if (tag == QLatin1String("defs") || tag == QLatin1String("style")
            || tag == QLatin1String("metadata")
            // `sodipodi:namedview` is the editor's own view state — the page
            // colour, the grid, which layer was current. Not artwork, so
            // skipping it is right; skipping it *here* is what stops every
            // SVG written by an editor arriving with "skipped unsupported
            // element <namedview>" attached to it.
            || tag == QLatin1String("namedview")) {
            r.skipCurrentElement();
            continue;
        }

        // Text — either a group we wrote, or another editor's bare <text>.
        if (tag == QLatin1String("text")
            || (tag == QLatin1String("g")
                && at.hasAttribute(QStringLiteral("data-text-flow")))) {
            QVector<Span> spans;
            const CharFmt base = fontOf(at, CharFmt());
            if (tag == QLatin1String("text")) {
                // The element itself carries the first span.
                QPointF pos;
                Scanner sx(at.value(QStringLiteral("x")).toString());
                Scanner sy(at.value(QStringLiteral("y")).toString());
                qreal vx = 0, vy = 0;
                if (sx.number(&vx))
                    pos.setX(vx);
                if (sy.number(&vy))
                    pos.setY(vy);
                QString own;
                int inner = 1;
                while (!r.atEnd()) {
                    r.readNext();
                    if (r.isEndElement()) {
                        if (--inner == 0)
                            break;
                        continue;
                    }
                    if (r.isCharacters() && inner == 1) {
                        own += r.text().toString();
                        continue;
                    }
                    if (!r.isStartElement())
                        continue;
                    if (r.name() == QLatin1String("tspan")) {
                        const QXmlStreamAttributes sa = r.attributes();
                        const CharFmt fmt = fontOf(sa, base);
                        QPointF sp = pos;
                        Scanner tx(sa.value(QStringLiteral("x")).toString());
                        Scanner ty(sa.value(QStringLiteral("y")).toString());
                        qreal a = 0, b = 0;
                        if (tx.number(&a))
                            sp.setX(a);
                        if (ty.number(&b))
                            sp.setY(b);
                        const QString txt =
                                r.readElementText(QXmlStreamReader::IncludeChildElements);
                        if (!txt.isEmpty())
                            spans.push_back(Span{sp, fmt, txt});
                        continue;
                    }
                    ++inner;
                }
                if (!own.trimmed().isEmpty())
                    spans.push_back(Span{pos, base, own});
            } else {
                readTextInto(&spans, base);
            }
            if (spans.isEmpty())
                continue;

            QPointF origin;
            qreal ascent = 0;
            Node n;
            n.id = d.takeId();
            n.type = NodeType::Text;
            n.text = bodyFromSpans(spans, &origin, &ascent);
            TextBody::Flow flow = TextBody::Artistic;
            textFlowFromName(at.value(QStringLiteral("data-text-flow")).toString(), &flow);
            // A frame or a path we cannot reconstruct reads as artistic text:
            // the characters and their place on the page are what matter, and
            // claiming a frame we have no size for would be worse than honest.
            Scanner fs(at.value(QStringLiteral("data-frame")).toString());
            qreal fw = 0, fh = 0;
            if (flow == TextBody::Frame && fs.number(&fw) && fs.number(&fh) && fw > 0) {
                n.text.flow = TextBody::Frame;
                n.w = fw;
                n.h = fh;
                origin = QPointF(0, 0); // a frame's spans are already inside it
            }
            n.name = at.value(QStringLiteral("data-name")).toString();
            if (n.name.isEmpty())
                n.name = QStringLiteral("Text");
            n.t = Geom::mul(t, Geom::translate(origin.x(), origin.y()));
            n.fill = style.fill;
            n.stroke = style.stroke;
            if (!style.strokeSet)
                n.stroke.paint = Paint::none(); // SVG text defaults to fill only
            n.opacity = style.opacity;
            levels.last().push_back(n);
            continue;
        }

        if (tag == QLatin1String("g")) {
            if (depth == 0 && !inLayer && t.isIdentity()) {
                currentLayer = Layer();
                currentLayer.id = d.takeId();
                // `data-name` is what our own writer emits. `inkscape:label`
                // and `sodipodi:insensitive` are what every other editor
                // writes for a layer's name and its lock, and reading them is
                // what stops an imported drawing's layers all coming back
                // called "Layer N" — which is what a DrawPlus drawing
                // arriving through DRAWcreator looked like (§32).
                QString layerName = at.value(QStringLiteral("data-name")).toString();
                if (layerName.isEmpty()) {
                    layerName =
                            at.value(QStringLiteral("http://www.inkscape.org/namespaces/inkscape"),
                                     QStringLiteral("label"))
                                    .toString();
                }
                currentLayer.name = layerName.isEmpty()
                        ? QStringLiteral("Layer %1").arg(layers.size() + 1)
                        : layerName;
                currentLayer.visible =
                        at.value(QStringLiteral("display")).toString() != QLatin1String("none");
                currentLayer.locked =
                        at.value(QStringLiteral("http://sodipodi.sourceforge.net/DTD/"
                                                "sodipodi-0.dtd"),
                                 QStringLiteral("insensitive"))
                                .toString()
                        == QLatin1String("true");
                levels.push_back(QVector<Node>());
                stack.push_back(style);
                inLayer = true;
                continue;
            }
            Node g;
            g.id = d.takeId();
            g.type = NodeType::Group;
            g.name = at.value(QStringLiteral("data-name")).toString();
            g.t = t;
            g.visible = at.value(QStringLiteral("display")).toString() != QLatin1String("none");
            g.opacity = style.opacity;
            groups.push_back(g);
            levels.push_back(QVector<Node>());
            stack.push_back(style);
            ++depth;
            continue;
        }

        Node n;
        n.id = d.takeId();
        n.name = at.value(QStringLiteral("data-name")).toString();
        n.t = t;
        n.fill = style.fill;
        n.stroke = style.stroke;
        n.opacity = style.opacity;

        const auto f = [&](const char *name, qreal fallback = 0) {
            const QString v = at.value(QLatin1String(name)).toString();
            return v.isEmpty() ? fallback : v.toDouble();
        };

        if (tag == QLatin1String("rect")) {
            n.type = NodeType::Rect;
            n.w = f("width");
            n.h = f("height");
            n.rx = f("rx", f("ry"));
            n.t = Geom::mul(n.t, Geom::translate(f("x"), f("y")));
            if (n.name.isEmpty())
                n.name = QStringLiteral("Rectangle");
        } else if (tag == QLatin1String("circle") || tag == QLatin1String("ellipse")) {
            n.type = NodeType::Ellipse;
            const qreal rx = tag == QLatin1String("circle") ? f("r") : f("rx");
            const qreal ry = tag == QLatin1String("circle") ? f("r") : f("ry");
            n.w = rx * 2;
            n.h = ry * 2;
            n.t = Geom::mul(n.t, Geom::translate(f("cx") - rx, f("cy") - ry));
            if (n.name.isEmpty())
                n.name = QStringLiteral("Ellipse");
        } else if (tag == QLatin1String("line")) {
            n.type = NodeType::Line;
            n.p1 = QPointF(f("x1"), f("y1"));
            n.p2 = QPointF(f("x2"), f("y2"));
            n.fill = Paint::none();
            if (n.name.isEmpty())
                n.name = QStringLiteral("Line");
        } else if (tag == QLatin1String("polyline") || tag == QLatin1String("polygon")) {
            n.type = NodeType::Path;
            Scanner sc(at.value(QStringLiteral("points")).toString());
            qreal x = 0, y = 0;
            bool first = true;
            while (sc.number(&x) && sc.number(&y)) {
                PathCmd c;
                c.k = first ? 'M' : 'L';
                c.p = QPointF(x, y);
                n.cmds.push_back(c);
                first = false;
            }
            if (tag == QLatin1String("polygon")) {
                PathCmd z;
                z.k = 'Z';
                n.cmds.push_back(z);
            } else if (!at.hasAttribute(QStringLiteral("fill"))) {
                n.fill = Paint::none();
            }
            if (n.name.isEmpty())
                n.name = tag == QLatin1String("polygon") ? QStringLiteral("Polygon")
                                                         : QStringLiteral("Polyline");
        } else if (tag == QLatin1String("image")) {
            // Same two spellings as a gradient's href, and for the same reason:
            // SVG 2 says `href`, everything written before it says `xlink:href`,
            // and a namespace-aware reader only answers to the second one by
            // its namespace URI rather than by its prefix.
            QString href = at.value(QStringLiteral("href")).toString();
            if (href.isEmpty()) {
                href = at.value(QStringLiteral("http://www.w3.org/1999/xlink"),
                                QStringLiteral("href"))
                               .toString();
            }
            n.type = NodeType::Picture;
            n.w = f("width");
            n.h = f("height");
            n.t = Geom::mul(n.t, Geom::translate(f("x"), f("y")));
            n.fill = Paint::none();
            n.stroke.paint = Paint::none();

            static const QString dataPrefix = QStringLiteral("data:");
            if (href.startsWith(dataPrefix)) {
                const int comma = href.indexOf(QLatin1Char(','));
                const QString head = href.left(comma);
                const QByteArray body = href.mid(comma + 1).toLatin1();
                const QByteArray bytes = head.contains(QLatin1String(";base64"))
                        ? QByteArray::fromBase64(body)
                        : QByteArray::fromPercentEncoding(body);
                QImage probe;
                if (comma > 0 && probe.loadFromData(bytes)) {
                    n.pic.pixelSize = probe.size();
                    n.pic.asset = Raster::store(&d, bytes, QStringLiteral("png"));
                } else if (warnings) {
                    warnings->append(QStringLiteral("could not decode an inline <image>"));
                }
            } else if (!href.isEmpty()) {
                // A relative href is relative to the file it came from, which is
                // the only interpretation that survives moving the pair.
                n.pic.linked = true;
                n.pic.source = QFileInfo(href).isAbsolute() || baseDir.isEmpty()
                        ? href
                        : QDir(baseDir).absoluteFilePath(href);
                QImage probe(n.pic.source);
                n.pic.pixelSize = probe.size();
            }
            if (n.w <= 0 || n.h <= 0) {
                // No frame stated: fall back to the pixels' own size, which is
                // what a bare <image> means in practice.
                const QSizeF natural = Raster::naturalSize(n.pic);
                n.w = n.w > 0 ? n.w : natural.width();
                n.h = n.h > 0 ? n.h : natural.height();
            }
            if (n.name.isEmpty())
                n.name = QStringLiteral("Picture");
        } else if (tag == QLatin1String("path")) {
            n.type = NodeType::Path;
            n.cmds = parsePathData(at.value(QStringLiteral("d")).toString(), warnings);
            n.evenOdd = at.value(QStringLiteral("fill-rule")).toString()
                    == QLatin1String("evenodd");
            if (n.name.isEmpty())
                n.name = QStringLiteral("Path");
        } else {
            if (warnings) {
                const QString note = QStringLiteral("skipped unsupported element <%1>").arg(tag);
                if (!warnings->contains(note))
                    warnings->append(note);
            }
            continue;
        }

        if (!style.strokeSet && n.type == NodeType::Line) {
            // A line with no stroke would be invisible; SVG's default is none,
            // but a file that draws nothing is more likely a file we misread.
            n.stroke.paint = Paint::solid(Qt::black);
        }
        levels.last().push_back(n);
    }

    if (r.hasError()) {
        if (error)
            *error = QStringLiteral("line %1: %2").arg(r.lineNumber()).arg(r.errorString());
        return false;
    }

    // An unterminated <g> closes itself rather than losing its children.
    while (!groups.isEmpty()) {
        Node g = groups.takeLast();
        g.children = levels.takeLast();
        levels.last().push_back(g);
    }
    if (inLayer) {
        currentLayer.children = levels.takeLast();
        layers.push_back(currentLayer);
    }

    // Anything that sat outside a layer goes into the first one, so a file with
    // no <g> at all still opens.
    if (layers.isEmpty()) {
        page.layers[0].children = levels.first();
    } else {
        page.layers = layers;
        if (!levels.first().isEmpty())
            page.layers[0].children = levels.first() + page.layers[0].children;
    }
    page.activeLayer = 0;

    // The root's unit, once, over the top of everything. A node's own matrix
    // is relative to its parent, so scaling the outermost one scales the whole
    // subtree underneath it and nothing is touched twice.
    if (!qFuzzyCompare(perUserUnit, 1.0)) {
        const QTransform k = Geom::scale(perUserUnit, perUserUnit);
        for (Layer &l : page.layers) {
            for (Node &n : l.children)
                n.t = Geom::mul(k, n.t);
        }
    }

    reseedNextId(&d);
    *out = d;
    if (error)
        error->clear();
    return true;
}

bool load(const QString &path, Document *out, QString *error, QStringList *warnings)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return read(f.readAll(), out, error, warnings, QFileInfo(path).absolutePath());
}

} // namespace Svg
