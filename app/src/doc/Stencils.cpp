#include "Stencils.h"

#include "Curve.h"
#include "geom/Geom.h"

#include <QPainterPath>
#include <QtMath>

namespace Stencils {
namespace {

using namespace Doc;

/** The card every built-in is cut out of: 4:3, with the corners rounded enough
 *  to read as a card rather than as a page. In unit coordinates, so one number
 *  at the call site scales the whole stencil. */
constexpr qreal kCardW = 1.0;
constexpr qreal kCardH = 0.75;

QPainterPath card()
{
    QPainterPath p;
    p.addRoundedRect(QRectF(0, 0, kCardW, kCardH), 0.04, 0.04);
    return p;
}

QPointF polar(QPointF c, qreal r, qreal degrees)
{
    const qreal a = qDegreesToRadians(degrees);
    return QPointF(c.x() + r * std::cos(a), c.y() - r * std::sin(a));
}

QPainterPath star(QPointF c, qreal outer, qreal inner, int points, qreal turn = 90)
{
    QPainterPath p;
    for (int i = 0; i < points * 2; ++i) {
        const qreal r = i % 2 == 0 ? outer : inner;
        const QPointF at = polar(c, r, turn + i * 180.0 / points);
        if (i == 0)
            p.moveTo(at);
        else
            p.lineTo(at);
    }
    p.closeSubpath();
    return p;
}

QPainterPath heart(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    const qreal x = c.x();
    const qreal y = c.y();
    p.moveTo(x, y + h / 2);
    p.cubicTo(x - w, y - h * 0.1, x - w * 0.42, y - h * 0.75, x, y - h * 0.22);
    p.cubicTo(x + w * 0.42, y - h * 0.75, x + w, y - h * 0.1, x, y + h / 2);
    p.closeSubpath();
    return p;
}

QPainterPath petals(QPointF c, qreal r, int count)
{
    QPainterPath p;
    for (int i = 0; i < count; ++i) {
        const qreal a = 360.0 * i / count;
        const QPointF tip = polar(c, r, a);
        const QPointF left = polar(c, r * 0.62, a + 180.0 / count);
        const QPointF right = polar(c, r * 0.62, a - 180.0 / count);
        QPainterPath petal;
        petal.moveTo(c);
        petal.quadTo(right, tip);
        petal.quadTo(left, c);
        petal.closeSubpath();
        p = p.united(petal);
    }
    return p;
}

QPainterPath cloud(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    const QPointF lobes[4] = {QPointF(c.x() - w * 0.28, c.y() + h * 0.05),
                              QPointF(c.x() - w * 0.05, c.y() - h * 0.12),
                              QPointF(c.x() + w * 0.22, c.y() - h * 0.02),
                              QPointF(c.x() + w * 0.05, c.y() + h * 0.14)};
    const qreal radii[4] = {h * 0.32, h * 0.44, h * 0.34, h * 0.3};
    for (int i = 0; i < 4; ++i) {
        QPainterPath lobe;
        lobe.addEllipse(lobes[i], radii[i], radii[i]);
        p = p.united(lobe);
    }
    QPainterPath base;
    base.addRoundedRect(QRectF(c.x() - w * 0.36, c.y(), w * 0.72, h * 0.26), h * 0.13, h * 0.13);
    return p.united(base);
}

QPainterPath leaf(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    p.moveTo(c.x() - w / 2, c.y() + h / 2);
    p.cubicTo(c.x() - w * 0.55, c.y() - h * 0.4, c.x() + w * 0.1, c.y() - h * 0.55,
              c.x() + w / 2, c.y() - h / 2);
    p.cubicTo(c.x() + w * 0.55, c.y() + h * 0.4, c.x() - w * 0.1, c.y() + h * 0.55,
              c.x() - w / 2, c.y() + h / 2);
    p.closeSubpath();
    return p;
}

QPainterPath arrow(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    const qreal shaft = h * 0.34;
    p.moveTo(c.x() - w / 2, c.y() - shaft / 2);
    p.lineTo(c.x() + w * 0.12, c.y() - shaft / 2);
    p.lineTo(c.x() + w * 0.12, c.y() - h / 2);
    p.lineTo(c.x() + w / 2, c.y());
    p.lineTo(c.x() + w * 0.12, c.y() + h / 2);
    p.lineTo(c.x() + w * 0.12, c.y() + shaft / 2);
    p.lineTo(c.x() - w / 2, c.y() + shaft / 2);
    p.closeSubpath();
    return p;
}

QPainterPath cross(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    const qreal aw = w * 0.3;
    const qreal ah = h * 0.3;
    p.moveTo(c.x() - aw / 2, c.y() - h / 2);
    p.lineTo(c.x() + aw / 2, c.y() - h / 2);
    p.lineTo(c.x() + aw / 2, c.y() - ah / 2);
    p.lineTo(c.x() + w / 2, c.y() - ah / 2);
    p.lineTo(c.x() + w / 2, c.y() + ah / 2);
    p.lineTo(c.x() + aw / 2, c.y() + ah / 2);
    p.lineTo(c.x() + aw / 2, c.y() + h / 2);
    p.lineTo(c.x() - aw / 2, c.y() + h / 2);
    p.lineTo(c.x() - aw / 2, c.y() + ah / 2);
    p.lineTo(c.x() - w / 2, c.y() + ah / 2);
    p.lineTo(c.x() - w / 2, c.y() - ah / 2);
    p.lineTo(c.x() - aw / 2, c.y() - ah / 2);
    p.closeSubpath();
    return p;
}

QPainterPath bolt(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    p.moveTo(c.x() + w * 0.18, c.y() - h / 2);
    p.lineTo(c.x() - w * 0.34, c.y() + h * 0.06);
    p.lineTo(c.x() - w * 0.02, c.y() + h * 0.06);
    p.lineTo(c.x() - w * 0.18, c.y() + h / 2);
    p.lineTo(c.x() + w * 0.34, c.y() - h * 0.1);
    p.lineTo(c.x() + w * 0.02, c.y() - h * 0.1);
    p.closeSubpath();
    return p;
}

QPainterPath arch(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    p.moveTo(c.x() - w / 2, c.y() + h / 2);
    p.lineTo(c.x() - w / 2, c.y() - h * 0.1);
    p.arcTo(QRectF(c.x() - w / 2, c.y() - h / 2 - w * 0.1, w, w), 180, -180);
    p.lineTo(c.x() + w / 2, c.y() + h / 2);
    p.closeSubpath();
    return p;
}

QPainterPath keyhole(QPointF c, qreal w, qreal h)
{
    QPainterPath top;
    top.addEllipse(QPointF(c.x(), c.y() - h * 0.16), w * 0.3, w * 0.3);
    QPainterPath stem;
    stem.moveTo(c.x() - w * 0.17, c.y());
    stem.lineTo(c.x() + w * 0.17, c.y());
    stem.lineTo(c.x() + w * 0.26, c.y() + h / 2);
    stem.lineTo(c.x() - w * 0.26, c.y() + h / 2);
    stem.closeSubpath();
    return top.united(stem);
}

/** A card with @a openings cut out of it, as a definition. The card goes in
 *  first on purpose: `Node::stencilCard()` is "subpath 0", and everything
 *  after it is what paint gets through. */
StencilDef define(const QString &category, const QString &name,
                  const QVector<QPainterPath> &openings)
{
    QPainterPath p = card();
    for (const QPainterPath &o : openings)
        p.addPath(o);
    p.setFillRule(Qt::OddEvenFill);

    StencilDef def;
    def.category = category;
    def.name = name;
    def.cmds = Curve::fromPainterPath(p);
    return def;
}

QVector<StencilDef> buildLibrary()
{
    const QPointF c(kCardW / 2, kCardH / 2);
    QVector<StencilDef> all;

    const QString shapes = QStringLiteral("Shapes");
    all << define(shapes, QStringLiteral("Star"), {star(c, 0.3, 0.13, 5)});
    all << define(shapes, QStringLiteral("Heart"), {heart(c, 0.34, 0.5)});
    {
        QPainterPath outer;
        outer.addEllipse(c, 0.3, 0.3);
        QPainterPath inner;
        inner.addEllipse(c, 0.16, 0.16);
        // Even-odd makes the inner circle solid again, which is exactly a ring.
        all << define(shapes, QStringLiteral("Ring"), {outer, inner});
    }
    {
        QPainterPath d;
        d.moveTo(c.x(), c.y() - 0.3);
        d.lineTo(c.x() + 0.24, c.y());
        d.lineTo(c.x(), c.y() + 0.3);
        d.lineTo(c.x() - 0.24, c.y());
        d.closeSubpath();
        all << define(shapes, QStringLiteral("Diamond"), {d});
    }

    const QString nature = QStringLiteral("Nature");
    all << define(nature, QStringLiteral("Leaf"), {leaf(c, 0.46, 0.44)});
    all << define(nature, QStringLiteral("Flower"), {petals(c, 0.3, 6)});
    all << define(nature, QStringLiteral("Cloud"), {cloud(c, 0.64, 0.34)});
    {
        QPainterPath sun;
        sun.addEllipse(c, 0.15, 0.15);
        all << define(nature, QStringLiteral("Sun"), {sun, star(c, 0.32, 0.2, 12)});
    }

    const QString frames = QStringLiteral("Frames");
    {
        QPainterPath oval;
        oval.addEllipse(c, 0.36, 0.26);
        all << define(frames, QStringLiteral("Oval Window"), {oval});
    }
    {
        QPainterPath r;
        r.addRoundedRect(QRectF(c.x() - 0.36, c.y() - 0.26, 0.72, 0.52), 0.06, 0.06);
        all << define(frames, QStringLiteral("Rounded Window"), {r});
    }
    all << define(frames, QStringLiteral("Arch"), {arch(c, 0.5, 0.5)});
    all << define(frames, QStringLiteral("Keyhole"), {keyhole(c, 0.42, 0.5)});

    const QString symbols = QStringLiteral("Symbols");
    all << define(symbols, QStringLiteral("Arrow"), {arrow(c, 0.56, 0.4)});
    all << define(symbols, QStringLiteral("Cross"), {cross(c, 0.44, 0.5)});
    all << define(symbols, QStringLiteral("Bolt"), {bolt(c, 0.44, 0.5)});
    {
        // Three dots is the one stencil with more than one opening of the same
        // shape, which is what the lift has to handle: paint through all three.
        QVector<QPainterPath> dots;
        for (int i = 0; i < 3; ++i) {
            QPainterPath d;
            d.addEllipse(QPointF(c.x() + (i - 1) * 0.22, c.y()), 0.08, 0.08);
            dots.push_back(d);
        }
        all << define(symbols, QStringLiteral("Three Dots"), dots);
    }
    return all;
}

} // namespace

const QVector<StencilDef> &builtIn()
{
    static const QVector<StencilDef> all = buildLibrary();
    return all;
}

QStringList categories(const QVector<StencilDef> &all)
{
    QStringList out;
    for (const StencilDef &s : all) {
        if (!out.contains(s.category))
            out << s.category;
    }
    return out;
}

QVector<StencilDef> inCategory(const QVector<StencilDef> &all, const QString &category)
{
    QVector<StencilDef> out;
    for (const StencilDef &s : all) {
        if (category.isEmpty() || s.category == category)
            out.push_back(s);
    }
    return out;
}

QVector<StencilDef> available(const QVector<StencilDef> &documentStencils)
{
    QVector<StencilDef> all = builtIn();
    for (StencilDef s : documentStencils) {
        if (s.category.isEmpty())
            s.category = QStringLiteral("My Stencils");
        all.push_back(s);
    }
    return all;
}

const StencilDef *byName(const QVector<StencilDef> &all, const QString &name)
{
    for (const StencilDef &s : all) {
        if (s.name == name)
            return &s;
    }
    return nullptr;
}

Node nodeFor(const StencilDef &def, qreal width)
{
    Node n;
    n.type = NodeType::Path;
    n.name = def.name;
    n.cmds = def.cmds;
    n.evenOdd = true;
    n.stencil.on = true;
    n.stencil.name = def.name;
    // The size is baked into the geometry rather than carried in the
    // transform. A library definition is in unit coordinates — a card one
    // wide — and a stroke scales with its object, so a card placed through
    // `t` would come out with a 320-pixel-wide edge that swallows the opening
    // and every other stencil in the gallery with it.
    const QRectF unit = n.localBounds();
    if (unit.width() > 1e-6 && width > 0) {
        const qreal scale = width / unit.width();
        n.cmds = Curve::fromPainterPath(Geom::scale(scale, scale).map(n.path()));
    }
    // A card, not a shape: opaque, light, and with an edge, because nothing
    // else on the canvas says the artwork is *underneath* this rather than
    // behind it.
    n.fill = Paint::solid(QColor(0xf2, 0xf4, 0xf7));
    n.stroke.paint = Paint::solid(QColor(0x5b, 0x6b, 0x7d));
    n.stroke.width = 1.0;
    return n;
}

StencilDef fromNodes(const QVector<Node> &nodes, const QString &name)
{
    QPainterPath cut;
    for (const Node &n : nodes) {
        const QPainterPath p = n.t.map(n.path());
        if (!p.isEmpty())
            cut = cut.united(p);
    }

    StencilDef def;
    def.name = name;
    def.category = QStringLiteral("My Stencils");
    if (cut.isEmpty())
        return def; // no outline to cut; the caller refuses rather than guesses

    // The card is the selection's own box with a margin, scaled into the same
    // unit space as the built-ins so that one library measures the same way.
    const QRectF box = cut.boundingRect();
    const qreal margin = qMax(box.width(), box.height()) * 0.22;
    const QRectF outer = box.adjusted(-margin, -margin, margin, margin);
    const qreal scale = outer.width() > 1e-6 ? kCardW / outer.width() : 1.0;
    const QTransform into = Geom::mul(Geom::scale(scale, scale),
                                      Geom::translate(-outer.x(), -outer.y()));

    QPainterPath p;
    p.addRoundedRect(QRectF(0, 0, kCardW, outer.height() * scale), 0.04, 0.04);
    p.addPath(into.map(cut));
    p.setFillRule(Qt::OddEvenFill);
    def.cmds = Curve::fromPainterPath(p);
    return def;
}

} // namespace Stencils
