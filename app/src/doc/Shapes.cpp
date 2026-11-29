#include "Shapes.h"

#include <QtMath>

using namespace Doc;

namespace Shapes {

namespace {

struct Entry
{
    const char *id;
    const char *label;
    bool outlineOnly;
};

// The flyout's order, from UI-SPEC §5.3.
const Entry kShapes[] = {
    {"square", "Square", false},         {"rounded-square", "Rounded Square", false},
    {"ellipse", "Ellipse", false},       {"triangle", "Triangle", false},
    {"pentagon", "Pentagon", false},     {"star", "Star", false},
    {"arrow", "Arrow", false},           {"heart", "Heart", false},
    {"spiral", "Spiral", true},          {"arc", "Arc", true},
    {"cross", "Cross", false},           {"speech-bubble", "Speech Bubble", false},
    {"lightning", "Lightning", false},   {"crescent", "Crescent", false},
};

const Entry *entry(const QString &id)
{
    for (const Entry &e : kShapes) {
        if (id == QLatin1String(e.id))
            return &e;
    }
    return nullptr;
}

/** A closed polygon from unit-box coordinates. */
QPainterPath polygon(const QVector<QPointF> &pts)
{
    QPainterPath p;
    for (int i = 0; i < pts.size(); ++i) {
        if (i == 0)
            p.moveTo(pts.at(i));
        else
            p.lineTo(pts.at(i));
    }
    p.closeSubpath();
    return p;
}

/** @a sides points on the unit circle, first point at the top. */
QVector<QPointF> regular(int sides, qreal radius = 0.5)
{
    QVector<QPointF> pts;
    for (int i = 0; i < sides; ++i) {
        const qreal a = -M_PI / 2 + 2 * M_PI * i / sides;
        pts.push_back(QPointF(0.5 + radius * std::cos(a), 0.5 + radius * std::sin(a)));
    }
    return pts;
}

QPainterPath unitShape(const QString &id)
{
    if (id == QLatin1String("triangle"))
        return polygon({{0.5, 0.0}, {1.0, 1.0}, {0.0, 1.0}});

    if (id == QLatin1String("pentagon"))
        return polygon(regular(5));

    if (id == QLatin1String("star")) {
        QVector<QPointF> pts;
        const QVector<QPointF> outer = regular(5, 0.5);
        const QVector<QPointF> inner = regular(5, 0.21);
        for (int i = 0; i < 5; ++i) {
            pts.push_back(outer.at(i));
            // The inner vertex sits half a step round from the outer one.
            const qreal a = -M_PI / 2 + 2 * M_PI * (i + 0.5) / 5;
            pts.push_back(QPointF(0.5 + 0.21 * std::cos(a), 0.5 + 0.21 * std::sin(a)));
            Q_UNUSED(inner);
        }
        return polygon(pts);
    }

    if (id == QLatin1String("arrow"))
        return polygon({{0.00, 0.30},
                        {0.62, 0.30},
                        {0.62, 0.08},
                        {1.00, 0.50},
                        {0.62, 0.92},
                        {0.62, 0.70},
                        {0.00, 0.70}});

    if (id == QLatin1String("cross")) {
        const qreal a = 1.0 / 3.0, b = 2.0 / 3.0;
        return polygon({{a, 0}, {b, 0}, {b, a}, {1, a}, {1, b}, {b, b},
                        {b, 1}, {a, 1}, {a, b}, {0, b}, {0, a}, {a, a}});
    }

    if (id == QLatin1String("lightning"))
        return polygon({{0.55, 0.00},
                        {0.18, 0.56},
                        {0.44, 0.56},
                        {0.28, 1.00},
                        {0.82, 0.40},
                        {0.52, 0.40},
                        {0.78, 0.00}});

    if (id == QLatin1String("heart")) {
        QPainterPath p;
        p.moveTo(0.5, 1.0);
        p.cubicTo(0.08, 0.66, 0.00, 0.34, 0.25, 0.14);
        p.cubicTo(0.40, 0.02, 0.50, 0.18, 0.50, 0.30);
        p.cubicTo(0.50, 0.18, 0.60, 0.02, 0.75, 0.14);
        p.cubicTo(1.00, 0.34, 0.92, 0.66, 0.50, 1.00);
        p.closeSubpath();
        return p;
    }

    if (id == QLatin1String("speech-bubble")) {
        QPainterPath p;
        const QRectF body(0, 0, 1, 0.78);
        p.addRoundedRect(body, 0.16, 0.16);
        QPainterPath tail;
        tail.moveTo(0.24, 0.70);
        tail.lineTo(0.20, 1.00);
        tail.lineTo(0.46, 0.74);
        tail.closeSubpath();
        return p.united(tail);
    }

    if (id == QLatin1String("crescent")) {
        // Outer disc minus a disc offset to the right. Even-odd makes the
        // overlap drop out, which is exactly the crescent — no arc arithmetic.
        QPainterPath p;
        p.setFillRule(Qt::OddEvenFill);
        p.addEllipse(QRectF(0, 0, 1, 1));
        p.addEllipse(QRectF(0.30, -0.06, 1.12, 1.12));
        return p;
    }

    if (id == QLatin1String("arc")) {
        QPainterPath p;
        p.arcMoveTo(QRectF(0, 0, 1, 2), 0);
        p.arcTo(QRectF(0, 0, 1, 2), 0, 180);
        return p;
    }

    if (id == QLatin1String("spiral")) {
        // Three turns of an Archimedean spiral, as a polyline. 24 segments per
        // turn is smooth at any size the transform will ask for.
        QPainterPath p;
        constexpr int turns = 3;
        constexpr int perTurn = 24;
        for (int i = 0; i <= turns * perTurn; ++i) {
            const qreal t = qreal(i) / (turns * perTurn);
            const qreal a = t * turns * 2 * M_PI;
            const qreal r = 0.5 * t;
            const QPointF pt(0.5 + r * std::cos(a), 0.5 + r * std::sin(a));
            if (i == 0)
                p.moveTo(pt);
            else
                p.lineTo(pt);
        }
        return p;
    }

    return QPainterPath();
}

} // namespace

QStringList known()
{
    QStringList out;
    for (const Entry &e : kShapes)
        out << QLatin1String(e.id);
    return out;
}

bool exists(const QString &shapeId)
{
    return entry(shapeId) != nullptr;
}

bool isOutlineOnly(const QString &shapeId)
{
    const Entry *e = entry(shapeId);
    return e && e->outlineOnly;
}

QVector<PathCmd> fromPainterPath(const QPainterPath &p)
{
    QVector<PathCmd> out;
    for (int i = 0; i < p.elementCount(); ++i) {
        const QPainterPath::Element e = p.elementAt(i);
        PathCmd c;
        switch (e.type) {
        case QPainterPath::MoveToElement:
            c.k = 'M';
            c.p = QPointF(e.x, e.y);
            out.push_back(c);
            break;
        case QPainterPath::LineToElement:
            c.k = 'L';
            c.p = QPointF(e.x, e.y);
            out.push_back(c);
            break;
        case QPainterPath::CurveToElement:
            c.k = 'C';
            c.c1 = QPointF(e.x, e.y);
            // A cubic is always followed by two CurveToData elements.
            c.c2 = QPointF(p.elementAt(i + 1).x, p.elementAt(i + 1).y);
            c.p = QPointF(p.elementAt(i + 2).x, p.elementAt(i + 2).y);
            i += 2;
            out.push_back(c);
            break;
        case QPainterPath::CurveToDataElement:
            break; // consumed above
        }
    }
    return out;
}

Node make(const QString &shapeId, const QRectF &box)
{
    const QRectF b = box.normalized();
    Node n;
    const Entry *e = entry(shapeId);
    n.name = e ? QString::fromLatin1(e->label) : QStringLiteral("Rectangle");
    n.t = Geom::translate(b.left(), b.top());

    if (shapeId == QLatin1String("ellipse")) {
        n.type = NodeType::Ellipse;
        n.w = b.width();
        n.h = b.height();
        return n;
    }
    if (shapeId.isEmpty() || shapeId == QLatin1String("square")
        || shapeId == QLatin1String("rounded-square")) {
        n.type = NodeType::Rect;
        n.w = b.width();
        n.h = b.height();
        if (shapeId == QLatin1String("rounded-square"))
            n.rx = qMin(b.width(), b.height()) * 0.16;
        if (n.name.isEmpty())
            n.name = QStringLiteral("Rectangle");
        return n;
    }

    const QPainterPath unit = unitShape(shapeId);
    if (unit.isEmpty()) {
        n.type = NodeType::Rect;
        n.w = b.width();
        n.h = b.height();
        return n;
    }

    n.type = NodeType::Path;
    n.evenOdd = unit.fillRule() == Qt::OddEvenFill;

    // Fit the unit drawing to the box **in the geometry**, leaving the node's
    // transform a plain translation.
    //
    // Putting the size in the transform instead looks tidier and is wrong: a
    // stroke width is in the node's own local units and scales with its
    // transform, so a star whose geometry was one unit across carried a scale
    // of ~180 and drew its nominal 2px outline 360px wide. A rectangle has
    // never had the problem because its size lives in `w`/`h`; this makes the
    // smart shapes agree with it. Resizing later still scales the stroke,
    // which is what resizing an object is supposed to do.
    const QRectF u = unit.boundingRect();
    const qreal sx = u.width() > 0 ? b.width() / u.width() : 1;
    const qreal sy = u.height() > 0 ? b.height() / u.height() : 1;
    const QTransform fit =
            Geom::mul(Geom::scale(sx, sy), Geom::translate(-u.left(), -u.top()));
    n.cmds = fromPainterPath(fit.map(unit));
    n.t = Geom::translate(b.left(), b.top());

    if (isOutlineOnly(shapeId)) {
        n.fill = Paint::none();
        n.stroke.width = 1.5;
    }
    return n;
}

} // namespace Shapes
