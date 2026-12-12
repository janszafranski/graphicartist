#include "Gallery.h"

#include "Curve.h"
#include "geom/Geom.h"

#include <QPainterPath>
#include <QtMath>

namespace Gallery {
namespace {

using namespace Doc;

// --- the palette ------------------------------------------------------------
//
// One palette across the whole library, so a page with four designs on it from
// four folders does not look like four clip-art packs. Seven hues plus two
// neutrals; every design picks from these and nothing mixes its own.
const QColor kInk(0x25, 0x2b, 0x33);
const QColor kPaper(0xf4, 0xf1, 0xe8);
const QColor kBlue(0x3f, 0x8e, 0xf0);
const QColor kDeep(0x27, 0x4f, 0x8a);
const QColor kGreen(0x4c, 0xa6, 0x6b);
const QColor kLeaf(0x2f, 0x7a, 0x4a);
const QColor kAmber(0xf0, 0xa8, 0x3f);
const QColor kRust(0xc4, 0x60, 0x3c);
const QColor kPlum(0x8b, 0x4f, 0x8f);

// --- building a piece of artwork --------------------------------------------

/** One shape of a design: a path, what fills it, and what outlines it.
 *
 *  Named rather than assembled inline because a design is a *list* of these,
 *  and that is what makes the library below readable as artwork instead of as
 *  a wall of node construction. */
struct Piece
{
    QPainterPath path;
    QColor fill;
    QColor stroke = QColor();   // invalid for none
    qreal width = 0.012;        // unit-box px, so it scales with the design
    bool evenOdd = true;
};

Piece filled(const QPainterPath &p, const QColor &fill)
{
    Piece piece;
    piece.path = p;
    piece.fill = fill;
    return piece;
}

Piece lined(const QPainterPath &p, const QColor &fill, const QColor &stroke,
            qreal width = 0.012)
{
    Piece piece = filled(p, fill);
    piece.stroke = stroke;
    piece.width = width;
    return piece;
}

Piece outlined(const QPainterPath &p, const QColor &stroke, qreal width = 0.02)
{
    Piece piece;
    piece.path = p;
    piece.fill = QColor();
    piece.stroke = stroke;
    piece.width = width;
    return piece;
}

Node pathNode(const Piece &piece)
{
    Node n;
    n.type = NodeType::Path;
    n.cmds = Curve::fromPainterPath(piece.path);
    n.evenOdd = piece.evenOdd;
    n.fill = piece.fill.isValid() ? Paint::solid(piece.fill) : Paint::none();
    if (piece.stroke.isValid()) {
        n.stroke.paint = Paint::solid(piece.stroke);
        n.stroke.width = piece.width;
        n.stroke.join = Qt::RoundJoin;
        n.stroke.cap = Qt::RoundCap;
    } else {
        n.stroke.paint = Paint::none();
    }
    return n;
}

/** A design: its pieces bottom-to-top, as one node. A single piece stays a
 *  path and several become a group, which is the same rule `fromNodes` follows
 *  for a design of your own — a design is one thing you drag out. */
DesignDef define(const QString &folder, const QString &category, const QString &name,
                 const QVector<Piece> &pieces)
{
    DesignDef def;
    def.folder = folder;
    def.category = category;
    def.name = name;
    if (pieces.isEmpty())
        return def;
    if (pieces.size() == 1) {
        def.node = pathNode(pieces.first());
    } else {
        def.node.type = NodeType::Group;
        def.node.fill = Paint::none();
        def.node.stroke.paint = Paint::none();
        for (const Piece &piece : pieces)
            def.node.children.push_back(pathNode(piece));
    }
    def.node.name = name;
    return def;
}

// --- shape vocabulary -------------------------------------------------------
//
// Unit coordinates throughout: the design lives in (0,0)–(1,1), y down.

QPainterPath box(qreal x, qreal y, qreal w, qreal h, qreal r = 0)
{
    QPainterPath p;
    if (r > 0)
        p.addRoundedRect(QRectF(x, y, w, h), r, r);
    else
        p.addRect(QRectF(x, y, w, h));
    return p;
}

QPainterPath disc(qreal cx, qreal cy, qreal rx, qreal ry = -1)
{
    QPainterPath p;
    p.addEllipse(QPointF(cx, cy), rx, ry < 0 ? rx : ry);
    return p;
}

QPainterPath poly(const QVector<QPointF> &pts)
{
    QPainterPath p;
    if (pts.isEmpty())
        return p;
    p.moveTo(pts.first());
    for (int i = 1; i < pts.size(); ++i)
        p.lineTo(pts.at(i));
    p.closeSubpath();
    return p;
}

QPainterPath open(const QVector<QPointF> &pts)
{
    QPainterPath p;
    if (pts.isEmpty())
        return p;
    p.moveTo(pts.first());
    for (int i = 1; i < pts.size(); ++i)
        p.lineTo(pts.at(i));
    return p;
}

QPointF polar(QPointF c, qreal r, qreal degrees)
{
    const qreal a = qDegreesToRadians(degrees);
    return QPointF(c.x() + r * std::cos(a), c.y() - r * std::sin(a));
}

QPainterPath star(QPointF c, qreal outer, qreal inner, int points, qreal turn = 90)
{
    QVector<QPointF> pts;
    for (int i = 0; i < points * 2; ++i)
        pts << polar(c, i % 2 == 0 ? outer : inner, turn + i * 180.0 / points);
    return poly(pts);
}

/** A half ring standing on @a baseY — a protractor, an arch, a rainbow. Drawn
 *  rather than clipped out of a full ring, because the flat edge is part of the
 *  shape and a full ring that overflowed the unit box would be stored wrong. */
QPainterPath halfRing(qreal cx, qreal baseY, qreal outer, qreal inner)
{
    QPainterPath p;
    p.moveTo(cx - outer, baseY);
    p.arcTo(QRectF(cx - outer, baseY - outer, outer * 2, outer * 2), 180, -180);
    p.lineTo(cx + inner, baseY);
    p.arcTo(QRectF(cx - inner, baseY - inner, inner * 2, inner * 2), 0, 180);
    p.closeSubpath();
    return p;
}

QPainterPath ring(qreal cx, qreal cy, qreal outer, qreal inner)
{
    QPainterPath p = disc(cx, cy, outer);
    p.addPath(disc(cx, cy, inner));
    p.setFillRule(Qt::OddEvenFill);
    return p;
}

QPainterPath leafBlade(QPointF c, qreal w, qreal h)
{
    QPainterPath p;
    p.moveTo(c.x(), c.y() + h / 2);
    p.cubicTo(c.x() - w, c.y() + h * 0.1, c.x() - w * 0.5, c.y() - h * 0.5, c.x(),
              c.y() - h / 2);
    p.cubicTo(c.x() + w * 0.5, c.y() - h * 0.5, c.x() + w, c.y() + h * 0.1, c.x(),
              c.y() + h / 2);
    p.closeSubpath();
    return p;
}

QPainterPath cloudBody(qreal cx, qreal cy, qreal w, qreal h)
{
    QPainterPath p = disc(cx - w * 0.24, cy, h * 0.48);
    p = p.united(disc(cx, cy - h * 0.2, h * 0.62));
    p = p.united(disc(cx + w * 0.26, cy, h * 0.44));
    p = p.united(box(cx - w * 0.3, cy, w * 0.6, h * 0.5, h * 0.2));
    return p;
}

QPainterPath pennant(qreal x, qreal y, qreal w, qreal h, qreal notch)
{
    return poly({QPointF(x, y), QPointF(x + w, y), QPointF(x + w - notch, y + h / 2),
                 QPointF(x + w, y + h), QPointF(x, y + h), QPointF(x + notch, y + h / 2)});
}

QPainterPath shield(qreal cx, qreal top, qreal w, qreal h)
{
    QPainterPath p;
    p.moveTo(cx - w / 2, top);
    p.lineTo(cx + w / 2, top);
    p.lineTo(cx + w / 2, top + h * 0.55);
    p.quadTo(cx + w / 2, top + h, cx, top + h);
    p.quadTo(cx - w / 2, top + h, cx - w / 2, top + h * 0.55);
    p.closeSubpath();
    return p;
}

QPainterPath chevronArrow(qreal cx, qreal cy, qreal w, qreal h, qreal turn)
{
    const qreal shaft = h * 0.36;
    QPainterPath p = poly({QPointF(cx - w / 2, cy - shaft / 2),
                           QPointF(cx + w * 0.1, cy - shaft / 2),
                           QPointF(cx + w * 0.1, cy - h / 2), QPointF(cx + w / 2, cy),
                           QPointF(cx + w * 0.1, cy + h / 2),
                           QPointF(cx + w * 0.1, cy + shaft / 2),
                           QPointF(cx - w / 2, cy + shaft / 2)});
    if (qFuzzyIsNull(turn))
        return p;
    QTransform t;
    t.translate(cx, cy);
    t.rotate(turn);
    t.translate(-cx, -cy);
    return t.map(p);
}

// --- the library ------------------------------------------------------------

QVector<DesignDef> buildLibrary()
{
    QVector<DesignDef> all;

    // --- Clipart -----------------------------------------------------------
    const QString clipart = QStringLiteral("Clipart");
    const QString animals = QStringLiteral("Animals"); // the one category g. 52 names
    {
        // A cat, read as a silhouette: the ears are the whole recognition.
        QPainterPath head = disc(0.5, 0.56, 0.3, 0.27);
        head = head.united(poly({QPointF(0.26, 0.4), QPointF(0.3, 0.14), QPointF(0.46, 0.34)}));
        head = head.united(poly({QPointF(0.74, 0.4), QPointF(0.7, 0.14), QPointF(0.54, 0.34)}));
        all << define(clipart, animals, QStringLiteral("Cat"),
                      {filled(head, kInk), filled(disc(0.4, 0.52, 0.035), kPaper),
                       filled(disc(0.6, 0.52, 0.035), kPaper),
                       filled(poly({QPointF(0.5, 0.6), QPointF(0.46, 0.66),
                                    QPointF(0.54, 0.66)}),
                              kAmber)});
    }
    {
        // A bird on the wing. One body, one wing, one eye, one beak.
        QPainterPath body;
        body.moveTo(0.16, 0.6);
        body.cubicTo(0.26, 0.3, 0.64, 0.24, 0.8, 0.44);
        body.cubicTo(0.92, 0.58, 0.66, 0.78, 0.4, 0.74);
        body.closeSubpath();
        all << define(clipart, animals, QStringLiteral("Bird"),
                      {filled(body, kBlue),
                       filled(poly({QPointF(0.42, 0.46), QPointF(0.68, 0.4),
                                    QPointF(0.52, 0.64)}),
                              kDeep),
                       filled(poly({QPointF(0.8, 0.44), QPointF(0.94, 0.47),
                                    QPointF(0.8, 0.5)}),
                              kAmber),
                       filled(disc(0.72, 0.42, 0.022), kPaper)});
    }
    {
        // A fish, which is two triangles and an oval with an eye.
        all << define(clipart, animals, QStringLiteral("Fish"),
                      {filled(disc(0.44, 0.5, 0.3, 0.2), kAmber),
                       filled(poly({QPointF(0.72, 0.5), QPointF(0.96, 0.32),
                                    QPointF(0.96, 0.68)}),
                              kRust),
                       filled(poly({QPointF(0.4, 0.3), QPointF(0.56, 0.18),
                                    QPointF(0.58, 0.32)}),
                              kRust),
                       filled(disc(0.26, 0.46, 0.03), kInk)});
    }

    const QString nature = QStringLiteral("Nature");
    all << define(clipart, nature, QStringLiteral("Oak Leaf"),
                  {filled(leafBlade(QPointF(0.5, 0.42), 0.34, 0.6), kLeaf),
                   outlined(open({QPointF(0.5, 0.72), QPointF(0.5, 0.2)}), kGreen, 0.016)});
    all << define(clipart, nature, QStringLiteral("Pine"),
                  {filled(poly({QPointF(0.5, 0.06), QPointF(0.78, 0.44), QPointF(0.22, 0.44)}),
                          kLeaf),
                   filled(poly({QPointF(0.5, 0.26), QPointF(0.84, 0.72), QPointF(0.16, 0.72)}),
                          kGreen),
                   filled(box(0.45, 0.7, 0.1, 0.24), kRust)});
    all << define(clipart, nature, QStringLiteral("Cloud"),
                  {filled(cloudBody(0.5, 0.5, 0.74, 0.4), kPaper)});
    all << define(clipart, nature, QStringLiteral("Sun"),
                  {filled(star(QPointF(0.5, 0.5), 0.48, 0.3, 12), kAmber),
                   filled(disc(0.5, 0.5, 0.24), kRust)});

    const QString food = QStringLiteral("Food");
    all << define(clipart, food, QStringLiteral("Apple"),
                  {filled(disc(0.5, 0.58, 0.34, 0.32), kRust),
                   outlined(open({QPointF(0.5, 0.28), QPointF(0.54, 0.08)}), kLeaf, 0.03),
                   filled(leafBlade(QPointF(0.66, 0.16), 0.2, 0.16), kGreen)});
    all << define(clipart, food, QStringLiteral("Cupcake"),
                  {filled(poly({QPointF(0.24, 0.5), QPointF(0.76, 0.5), QPointF(0.66, 0.92),
                                QPointF(0.34, 0.92)}),
                          kAmber),
                   filled(cloudBody(0.5, 0.38, 0.6, 0.3), kPlum),
                   filled(disc(0.5, 0.14, 0.05), kRust)});
    all << define(clipart, food, QStringLiteral("Mug"),
                  {filled(box(0.2, 0.3, 0.46, 0.5, 0.06), kBlue),
                   outlined(disc(0.72, 0.52, 0.14), kBlue, 0.06),
                   filled(box(0.2, 0.3, 0.46, 0.1, 0.04), kPaper)});

    const QString transport = QStringLiteral("Transport");
    all << define(clipart, transport, QStringLiteral("Car"),
                  {filled(box(0.06, 0.48, 0.88, 0.26, 0.07), kRust),
                   filled(poly({QPointF(0.24, 0.48), QPointF(0.36, 0.26), QPointF(0.68, 0.26),
                                QPointF(0.78, 0.48)}),
                          kRust),
                   filled(poly({QPointF(0.3, 0.46), QPointF(0.39, 0.3), QPointF(0.62, 0.3),
                                QPointF(0.69, 0.46)}),
                          kPaper),
                   filled(disc(0.28, 0.76, 0.1), kInk),
                   filled(disc(0.72, 0.76, 0.1), kInk)});
    all << define(clipart, transport, QStringLiteral("Sailboat"),
                  {filled(poly({QPointF(0.5, 0.08), QPointF(0.5, 0.62), QPointF(0.14, 0.62)}),
                          kPaper),
                   filled(poly({QPointF(0.56, 0.22), QPointF(0.86, 0.62), QPointF(0.56, 0.62)}),
                          kBlue),
                   filled(poly({QPointF(0.08, 0.66), QPointF(0.92, 0.66), QPointF(0.76, 0.86),
                                QPointF(0.24, 0.86)}),
                          kDeep)});
    all << define(clipart, transport, QStringLiteral("Aeroplane"),
                  {filled(disc(0.5, 0.5, 0.42, 0.1), kBlue),
                   filled(poly({QPointF(0.46, 0.5), QPointF(0.6, 0.12), QPointF(0.66, 0.5)}),
                          kDeep),
                   filled(poly({QPointF(0.46, 0.5), QPointF(0.6, 0.88), QPointF(0.66, 0.5)}),
                          kDeep),
                   filled(poly({QPointF(0.08, 0.5), QPointF(0.2, 0.3), QPointF(0.24, 0.5)}),
                          kDeep)});

    // --- Home --------------------------------------------------------------
    const QString home = QStringLiteral("Home");
    const QString furniture = QStringLiteral("Furniture");
    all << define(home, furniture, QStringLiteral("Armchair"),
                  {filled(box(0.14, 0.34, 0.72, 0.42, 0.08), kPlum),
                   filled(box(0.06, 0.42, 0.14, 0.34, 0.06), kDeep),
                   filled(box(0.8, 0.42, 0.14, 0.34, 0.06), kDeep),
                   filled(box(0.2, 0.76, 0.08, 0.16), kInk),
                   filled(box(0.72, 0.76, 0.08, 0.16), kInk)});
    all << define(home, furniture, QStringLiteral("Table Lamp"),
                  {filled(poly({QPointF(0.3, 0.42), QPointF(0.7, 0.42), QPointF(0.78, 0.1),
                                QPointF(0.22, 0.1)}),
                          kAmber),
                   filled(box(0.46, 0.42, 0.08, 0.38), kInk),
                   filled(box(0.28, 0.8, 0.44, 0.08, 0.04), kInk)});
    all << define(home, furniture, QStringLiteral("Bookshelf"),
                  {filled(box(0.12, 0.08, 0.76, 0.84, 0.03), kRust),
                   filled(box(0.18, 0.14, 0.64, 0.2), kPaper),
                   filled(box(0.18, 0.4, 0.64, 0.2), kPaper),
                   filled(box(0.18, 0.66, 0.64, 0.2), kPaper)});

    const QString garden = QStringLiteral("Garden");
    all << define(home, garden, QStringLiteral("Plant Pot"),
                  {filled(poly({QPointF(0.26, 0.56), QPointF(0.74, 0.56), QPointF(0.66, 0.94),
                                QPointF(0.34, 0.94)}),
                          kRust),
                   filled(leafBlade(QPointF(0.38, 0.34), 0.26, 0.42), kGreen),
                   filled(leafBlade(QPointF(0.64, 0.3), 0.24, 0.38), kLeaf)});
    all << define(home, garden, QStringLiteral("Watering Can"),
                  {filled(box(0.2, 0.4, 0.46, 0.46, 0.05), kGreen),
                   filled(poly({QPointF(0.64, 0.46), QPointF(0.94, 0.3), QPointF(0.96, 0.4),
                                QPointF(0.66, 0.56)}),
                          kLeaf),
                   outlined(disc(0.34, 0.3, 0.14), kGreen, 0.055)});
    all << define(home, garden, QStringLiteral("Flower"),
                  {filled(star(QPointF(0.5, 0.34), 0.3, 0.12, 6), kPlum),
                   filled(disc(0.5, 0.34, 0.1), kAmber),
                   outlined(open({QPointF(0.5, 0.44), QPointF(0.5, 0.94)}), kGreen, 0.03)});

    // --- Office ------------------------------------------------------------
    const QString office = QStringLiteral("Office");
    const QString business = QStringLiteral("Business");
    all << define(office, business, QStringLiteral("Folder"),
                  {filled(poly({QPointF(0.06, 0.26), QPointF(0.42, 0.26), QPointF(0.48, 0.36),
                                QPointF(0.94, 0.36), QPointF(0.94, 0.84),
                                QPointF(0.06, 0.84)}),
                          kAmber)});
    all << define(office, business, QStringLiteral("Clipboard"),
                  {filled(box(0.18, 0.12, 0.64, 0.8, 0.04), kRust),
                   filled(box(0.24, 0.22, 0.52, 0.64), kPaper),
                   filled(box(0.4, 0.06, 0.2, 0.12, 0.03), kInk),
                   filled(box(0.3, 0.34, 0.4, 0.04), kInk),
                   filled(box(0.3, 0.46, 0.4, 0.04), kInk)});
    all << define(office, business, QStringLiteral("Paperclip"),
                  {outlined(open({QPointF(0.36, 0.86), QPointF(0.36, 0.26),
                                  QPointF(0.64, 0.26), QPointF(0.64, 0.74),
                                  QPointF(0.48, 0.74), QPointF(0.48, 0.4)}),
                            kBlue, 0.07)});

    const QString charts = QStringLiteral("Charts");
    all << define(office, charts, QStringLiteral("Bar Chart"),
                  {filled(box(0.14, 0.56, 0.18, 0.34), kBlue),
                   filled(box(0.41, 0.34, 0.18, 0.56), kDeep),
                   filled(box(0.68, 0.18, 0.18, 0.72), kAmber)});
    all << define(office, charts, QStringLiteral("Pie Chart"),
                  {filled(disc(0.5, 0.5, 0.42), kBlue),
                   filled(poly({QPointF(0.5, 0.5), QPointF(0.5, 0.08), QPointF(0.92, 0.5)}),
                          kAmber),
                   filled(poly({QPointF(0.5, 0.5), QPointF(0.92, 0.5), QPointF(0.78, 0.82)}),
                          kRust)});
    all << define(office, charts, QStringLiteral("Trend Line"),
                  {outlined(open({QPointF(0.1, 0.84), QPointF(0.1, 0.1)}), kInk, 0.03),
                   outlined(open({QPointF(0.1, 0.84), QPointF(0.92, 0.84)}), kInk, 0.03),
                   outlined(open({QPointF(0.16, 0.72), QPointF(0.38, 0.5), QPointF(0.56, 0.6),
                                  QPointF(0.86, 0.2)}),
                            kGreen, 0.045)});

    // --- School ------------------------------------------------------------
    const QString school = QStringLiteral("School");
    const QString maths = QStringLiteral("Maths");
    all << define(school, maths, QStringLiteral("Set Square"),
                  {lined(poly({QPointF(0.1, 0.88), QPointF(0.9, 0.88), QPointF(0.1, 0.16)}),
                         kPaper, kInk, 0.02),
                   filled(poly({QPointF(0.26, 0.8), QPointF(0.62, 0.8), QPointF(0.26, 0.48)}),
                          kBlue)});
    all << define(school, maths, QStringLiteral("Protractor"),
                  {filled(halfRing(0.5, 0.86, 0.44, 0.15), kAmber),
                   filled(box(0.06, 0.86, 0.88, 0.08), kAmber),
                   outlined(open({QPointF(0.5, 0.86), QPointF(0.5, 0.48)}), kRust, 0.016)});
    all << define(school, maths, QStringLiteral("Compasses"),
                  {outlined(open({QPointF(0.5, 0.1), QPointF(0.26, 0.9)}), kInk, 0.05),
                   outlined(open({QPointF(0.5, 0.1), QPointF(0.74, 0.9)}), kInk, 0.05),
                   filled(disc(0.5, 0.1, 0.07), kRust)});

    const QString science = QStringLiteral("Science");
    all << define(school, science, QStringLiteral("Flask"),
                  {lined(poly({QPointF(0.42, 0.08), QPointF(0.58, 0.08), QPointF(0.58, 0.4),
                               QPointF(0.9, 0.9), QPointF(0.1, 0.9), QPointF(0.42, 0.4)}),
                         kPaper, kInk, 0.02),
                   filled(poly({QPointF(0.56, 0.62), QPointF(0.9, 0.9), QPointF(0.1, 0.9),
                                QPointF(0.44, 0.62)}),
                          kGreen)});
    all << define(school, science, QStringLiteral("Atom"),
                  {outlined(disc(0.5, 0.5, 0.44, 0.17), kBlue, 0.025),
                   outlined([] {
                       QTransform t;
                       t.translate(0.5, 0.5);
                       t.rotate(60);
                       t.translate(-0.5, -0.5);
                       return t.map(disc(0.5, 0.5, 0.44, 0.17));
                   }(),
                            kDeep, 0.025),
                   filled(disc(0.5, 0.5, 0.1), kRust)});
    all << define(school, science, QStringLiteral("Pencil"),
                  {filled(box(0.3, 0.2, 0.4, 0.58), kAmber),
                   filled(poly({QPointF(0.3, 0.78), QPointF(0.7, 0.78), QPointF(0.5, 0.95)}),
                          kPaper),
                   filled(poly({QPointF(0.42, 0.885), QPointF(0.58, 0.885), QPointF(0.5, 0.95)}),
                          kInk),
                   filled(box(0.3, 0.08, 0.4, 0.12), kPlum)});

    // --- ShapeArt ----------------------------------------------------------
    const QString shapeArt = QStringLiteral("ShapeArt");
    const QString arrows = QStringLiteral("Arrows");
    all << define(shapeArt, arrows, QStringLiteral("Block Arrow"),
                  {filled(chevronArrow(0.5, 0.5, 0.86, 0.6, 0), kBlue)});
    all << define(shapeArt, arrows, QStringLiteral("Arrow Up"),
                  {filled(chevronArrow(0.5, 0.5, 0.86, 0.6, -90), kGreen)});
    {
        QPainterPath both = chevronArrow(0.5, 0.5, 0.86, 0.6, 0);
        both = both.united(chevronArrow(0.5, 0.5, 0.86, 0.6, 180));
        all << define(shapeArt, arrows, QStringLiteral("Two-Way Arrow"),
                      {filled(both, kRust)});
    }

    const QString banners = QStringLiteral("Banners");
    all << define(shapeArt, banners, QStringLiteral("Ribbon"),
                  {filled(pennant(0.06, 0.34, 0.88, 0.32, 0.12), kRust),
                   filled(poly({QPointF(0.14, 0.66), QPointF(0.26, 0.66), QPointF(0.2, 0.82)}),
                          kInk),
                   filled(poly({QPointF(0.74, 0.66), QPointF(0.86, 0.66), QPointF(0.8, 0.82)}),
                          kInk)});
    all << define(shapeArt, banners, QStringLiteral("Scroll"),
                  {filled(box(0.1, 0.3, 0.8, 0.4, 0.04), kPaper),
                   outlined(box(0.1, 0.3, 0.8, 0.4, 0.04), kRust, 0.025),
                   filled(box(0.2, 0.42, 0.6, 0.035), kInk),
                   filled(box(0.2, 0.54, 0.44, 0.035), kInk)});

    const QString badges = QStringLiteral("Badges");
    all << define(shapeArt, badges, QStringLiteral("Shield"),
                  {filled(shield(0.5, 0.08, 0.76, 0.84), kDeep),
                   filled(star(QPointF(0.5, 0.44), 0.22, 0.1, 5), kAmber)});
    all << define(shapeArt, badges, QStringLiteral("Rosette"),
                  {filled(star(QPointF(0.5, 0.4), 0.38, 0.31, 16), kAmber),
                   filled(disc(0.5, 0.4, 0.21), kRust),
                   filled(poly({QPointF(0.38, 0.56), QPointF(0.5, 0.56), QPointF(0.44, 0.94),
                                QPointF(0.32, 0.86)}),
                          kRust),
                   filled(poly({QPointF(0.5, 0.56), QPointF(0.62, 0.56), QPointF(0.68, 0.86),
                                QPointF(0.56, 0.94)}),
                          kRust)});
    all << define(shapeArt, badges, QStringLiteral("Starburst"),
                  {filled(star(QPointF(0.5, 0.5), 0.48, 0.24, 10), kRust),
                   filled(disc(0.5, 0.5, 0.2), kPaper)});

    // --- Web ---------------------------------------------------------------
    const QString web = QStringLiteral("Web");
    const QString buttons = QStringLiteral("Buttons");
    all << define(web, buttons, QStringLiteral("Pill Button"),
                  {filled(box(0.04, 0.34, 0.92, 0.32, 0.16), kBlue),
                   filled(box(0.12, 0.4, 0.4, 0.05, 0.025), kPaper)});
    all << define(web, buttons, QStringLiteral("Tab"),
                  {filled(poly({QPointF(0.06, 0.74), QPointF(0.2, 0.28), QPointF(0.72, 0.28),
                                QPointF(0.86, 0.74)}),
                          kDeep),
                   filled(box(0.04, 0.74, 0.92, 0.08), kBlue)});
    const QString icons = QStringLiteral("Icons");
    all << define(web, icons, QStringLiteral("Speech Bubble"),
                  {filled(box(0.08, 0.14, 0.84, 0.52, 0.1), kPaper),
                   filled(poly({QPointF(0.24, 0.62), QPointF(0.46, 0.62), QPointF(0.26, 0.9)}),
                          kPaper),
                   filled(disc(0.34, 0.4, 0.05), kBlue),
                   filled(disc(0.5, 0.4, 0.05), kBlue),
                   filled(disc(0.66, 0.4, 0.05), kBlue)});
    all << define(web, icons, QStringLiteral("Tick"),
                  {filled(disc(0.5, 0.5, 0.46), kGreen),
                   outlined(open({QPointF(0.28, 0.52), QPointF(0.44, 0.68),
                                  QPointF(0.74, 0.34)}),
                            kPaper, 0.09)});
    all << define(web, icons, QStringLiteral("Cog"),
                  {filled(star(QPointF(0.5, 0.5), 0.48, 0.34, 8), kInk),
                   filled(ring(0.5, 0.5, 0.3, 0.14), kBlue)});

    return all;
}

} // namespace

QStringList folders()
{
    return {QStringLiteral("Clipart"), QStringLiteral("Home"),   QStringLiteral("Office"),
            QStringLiteral("School"),  QStringLiteral("ShapeArt"), QStringLiteral("Web"),
            myFolder()};
}

QString myFolder()
{
    return QStringLiteral("My Designs");
}

const QVector<DesignDef> &builtIn()
{
    static const QVector<DesignDef> all = buildLibrary();
    return all;
}

QVector<DesignDef> available(const QVector<DesignDef> &documentDesigns)
{
    QVector<DesignDef> all = builtIn();
    all += documentDesigns;
    return all;
}

QVector<DesignDef> available(const Document &d)
{
    return available(d.designs);
}

QStringList categories(const QVector<DesignDef> &all, const QString &folder)
{
    QStringList out;
    for (const DesignDef &def : all) {
        if (def.folder == folder && !out.contains(def.category))
            out << def.category;
    }
    return out;
}

QVector<DesignDef> shown(const QVector<DesignDef> &all, const QString &folder,
                         const QString &category, const QString &search)
{
    const QString needle = search.trimmed();
    QVector<DesignDef> out;
    for (const DesignDef &def : all) {
        if (needle.isEmpty()) {
            if (def.folder == folder && (category.isEmpty() || def.category == category))
                out.push_back(def);
            continue;
        }
        if (def.name.contains(needle, Qt::CaseInsensitive)
            || def.category.contains(needle, Qt::CaseInsensitive)
            || def.folder.contains(needle, Qt::CaseInsensitive))
            out.push_back(def);
    }
    return out;
}

const DesignDef *byName(const QVector<DesignDef> &all, const QString &name)
{
    for (const DesignDef &def : all) {
        if (def.name == name)
            return &def;
    }
    return nullptr;
}

const DesignDef *resolve(const QString &name, const Document *d)
{
    if (name.isEmpty())
        return nullptr;
    if (const DesignDef *def = byName(builtIn(), name))
        return def;
    return d ? byName(d->designs, name) : nullptr;
}

Node nodeFor(const DesignDef &def, QPointF at, qreal width)
{
    Node n = def.node;
    n.id = 0;
    if (n.name.isEmpty())
        n.name = def.name;
    // The artwork is in a unit box, so the scale *is* the width and the only
    // thing left is to centre it on the drop point. One transform, composed on
    // top of whatever the stored node already carries.
    const qreal w = qMax(qreal(1), width);
    n.t = Geom::mul(Geom::translate(at.x() - w / 2, at.y() - w / 2),
                    Geom::mul(Geom::scale(w, w), n.t));
    return n;
}

DesignDef fromNodes(const QVector<Node> &nodes, const QString &name, const QString &category)
{
    DesignDef def;
    if (nodes.isEmpty() || name.trimmed().isEmpty())
        return def;

    Node art;
    if (nodes.size() == 1) {
        art = nodes.first();
    } else {
        art.type = NodeType::Group;
        art.fill = Paint::none();
        art.stroke.paint = Paint::none();
        art.children = nodes;
    }
    art.id = 0;
    art.name = name;

    // Into the unit box. The bounds are measured *through* the node's own
    // transform, because that is where the artwork is; the fit is uniform, so
    // nothing in a design gets squashed by being stored.
    const QRectF bounds = art.t.mapRect(art.localBounds());
    if (bounds.isEmpty())
        return def;
    const qreal span = qMax(bounds.width(), bounds.height());
    const QTransform fit =
            Geom::mul(Geom::translate((1.0 - bounds.width() / span) / 2,
                                      (1.0 - bounds.height() / span) / 2),
                      Geom::mul(Geom::scale(1.0 / span, 1.0 / span),
                                Geom::translate(-bounds.x(), -bounds.y())));
    art.t = Geom::mul(fit, art.t);

    def.name = name;
    def.folder = myFolder();
    def.category = category.isEmpty() ? QStringLiteral("Untitled") : category;
    def.node = art;
    return def;
}

} // namespace Gallery
