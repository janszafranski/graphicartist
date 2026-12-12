#include "Patterns.h"

#include "Shapes.h"

#include <QPainterPath>
#include <QSet>

using namespace Doc;

namespace Patterns {

namespace {

PatternElement filled(const QPainterPath &path)
{
    PatternElement e;
    e.cmds = Shapes::fromPainterPath(path);
    e.stroked = false;
    e.evenOdd = path.fillRule() == Qt::OddEvenFill;
    return e;
}

PatternElement stroked(const QPainterPath &path, qreal width)
{
    PatternElement e;
    e.cmds = Shapes::fromPainterPath(path);
    e.stroked = true;
    e.width = width;
    return e;
}

QPainterPath rect(qreal x, qreal y, qreal w, qreal h)
{
    QPainterPath p;
    p.addRect(QRectF(x, y, w, h));
    return p;
}

QPainterPath disc(qreal cx, qreal cy, qreal r)
{
    QPainterPath p;
    p.addEllipse(QPointF(cx, cy), r, r);
    return p;
}

QPainterPath segment(qreal x1, qreal y1, qreal x2, qreal y2)
{
    QPainterPath p;
    p.moveTo(x1, y1);
    p.lineTo(x2, y2);
    return p;
}

Pattern def(const QString &name, const QString &category, QSizeF tile,
            const QVector<PatternElement> &elements)
{
    Pattern p;
    p.name = name;
    p.category = category;
    p.tile = tile;
    p.elements = elements;
    return p;
}

/** The dot radius that covers @a coverage of an @a side × @a side tile — how a
 *  halftone screen percentage becomes geometry rather than a guess. */
qreal screenRadius(qreal side, qreal coverage)
{
    return std::sqrt(side * side * coverage / M_PI);
}

QVector<Pattern> makeLibrary()
{
    QVector<Pattern> v;

    // --- Brick: courses of bricks drawn as their mortar, so the brick face is
    // the paper and the joint is the ink. One stroke per joint rather than an
    // outline per brick, which halves the geometry and leaves no doubled lines
    // where two bricks meet.
    v << def(QStringLiteral("Running Bond"), QStringLiteral("Brick"), QSizeF(32, 16),
             {stroked(segment(0, 0, 32, 0), 1.0), stroked(segment(0, 8, 32, 8), 1.0),
              stroked(segment(0, 0, 0, 8), 1.0), stroked(segment(16, 0, 16, 8), 1.0),
              stroked(segment(8, 8, 8, 16), 1.0), stroked(segment(24, 8, 24, 16), 1.0)});
    v << def(QStringLiteral("Stack Bond"), QStringLiteral("Brick"), QSizeF(16, 8),
             {stroked(segment(0, 0, 16, 0), 1.0), stroked(segment(0, 0, 0, 8), 1.0)});
    v << def(QStringLiteral("Soldier Course"), QStringLiteral("Brick"), QSizeF(16, 32),
             {stroked(segment(0, 0, 16, 0), 1.0), stroked(segment(8, 0, 8, 32), 1.0),
              stroked(segment(0, 16, 16, 16), 1.0), stroked(segment(0, 0, 0, 16), 1.0)});

    // --- Tile: a filled face with the grout left as paper, which is the other
    // way round from brick and reads as glazed rather than as masonry.
    v << def(QStringLiteral("Square Tile"), QStringLiteral("Tile"), QSizeF(16, 16),
             {filled(rect(1, 1, 14, 14))});
    {
        QPainterPath diamond;
        diamond.moveTo(8, 1);
        diamond.lineTo(15, 8);
        diamond.lineTo(8, 15);
        diamond.lineTo(1, 8);
        diamond.closeSubpath();
        v << def(QStringLiteral("Diamond Tile"), QStringLiteral("Tile"), QSizeF(16, 16),
                 {filled(diamond)});
    }
    // Basket weave: four blocks of two bars, the pairs alternating direction.
    v << def(QStringLiteral("Basket Weave"), QStringLiteral("Tile"), QSizeF(16, 16),
             {filled(rect(0.5, 0.5, 7, 3)), filled(rect(0.5, 4.5, 7, 3)),
              filled(rect(8.5, 0.5, 3, 7)), filled(rect(12.5, 0.5, 3, 7)),
              filled(rect(0.5, 8.5, 3, 7)), filled(rect(4.5, 8.5, 3, 7)),
              filled(rect(8.5, 8.5, 7, 3)), filled(rect(8.5, 12.5, 7, 3))});

    // --- Dot.
    v << def(QStringLiteral("Dot Grid"), QStringLiteral("Dot"), QSizeF(16, 16),
             {filled(disc(8, 8, 2.5))});
    v << def(QStringLiteral("Fine Dots"), QStringLiteral("Dot"), QSizeF(8, 8),
             {filled(disc(4, 4, 1.2))});
    // A dot at the centre and one at each corner is a half-drop grid: the
    // corners land on their neighbours' corners, which the seamless tiling in
    // `Doc::Pattern::image` draws for free.
    v << def(QStringLiteral("Polka Dots"), QStringLiteral("Dot"), QSizeF(16, 16),
             {filled(disc(8, 8, 3.5)), filled(disc(0, 0, 3.5)), filled(disc(16, 0, 3.5)),
              filled(disc(0, 16, 3.5)), filled(disc(16, 16, 3.5))});

    // --- Screen: three halftone coverages, the dot sized from the percentage.
    for (const auto &s : {std::pair<const char *, qreal>{"Screen 25%", 0.25},
                          {"Screen 50%", 0.50},
                          {"Screen 75%", 0.75}}) {
        v << def(QString::fromUtf8(s.first), QStringLiteral("Screen"), QSizeF(8, 8),
                 {filled(disc(4, 4, screenRadius(8, s.second)))});
    }

    // --- Line.
    v << def(QStringLiteral("Horizontal Lines"), QStringLiteral("Line"), QSizeF(8, 8),
             {stroked(segment(0, 4, 8, 4), 1.5)});
    v << def(QStringLiteral("Vertical Lines"), QStringLiteral("Line"), QSizeF(8, 8),
             {stroked(segment(4, 0, 4, 8), 1.5)});
    v << def(QStringLiteral("Grid"), QStringLiteral("Line"), QSizeF(16, 16),
             {stroked(segment(0, 0, 16, 0), 1.0), stroked(segment(0, 0, 0, 16), 1.0)});

    // --- Hatch: a diagonal that meets its own copy in the next tile, so the
    // run is continuous rather than a row of dashes.
    v << def(QStringLiteral("Hatch 45°"), QStringLiteral("Hatch"), QSizeF(8, 8),
             {stroked(segment(0, 8, 8, 0), 1.2)});
    v << def(QStringLiteral("Cross Hatch"), QStringLiteral("Hatch"), QSizeF(8, 8),
             {stroked(segment(0, 8, 8, 0), 1.0), stroked(segment(0, 0, 8, 8), 1.0)});
    v << def(QStringLiteral("Steep Hatch"), QStringLiteral("Hatch"), QSizeF(8, 16),
             {stroked(segment(0, 16, 8, 0), 1.2)});

    return v;
}

/** Every pattern a node and its children fill or stroke with. */
void collectUsed(const Node &n, QVector<Pattern> *out, QSet<QString> *seen)
{
    for (const Paint *p : {&n.fill, &n.stroke.paint}) {
        if (!p->isPattern())
            continue;
        // Keyed on the name *and* the knobs, so "the patterns in this drawing"
        // lists a brick at 200% once rather than once per object.
        const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6")
                                    .arg(p->pat.name)
                                    .arg(p->pat.scale)
                                    .arg(p->pat.spacing)
                                    .arg(p->pat.rotation)
                                    .arg(p->pat.ink.name(QColor::HexArgb),
                                         p->pat.paper.name(QColor::HexArgb));
        if (seen->contains(key))
            continue;
        seen->insert(key);
        out->push_back(p->pat);
    }
    for (const Node &c : n.children)
        collectUsed(c, out, seen);
}

} // namespace

const QVector<Pattern> &builtIn()
{
    static const QVector<Pattern> library = makeLibrary();
    return library;
}

QString defaultName()
{
    return QStringLiteral("Hatch 45°");
}

QStringList panelCategories()
{
    return {QStringLiteral("Document"), QStringLiteral("Brick"),  QStringLiteral("Tile"),
            QStringLiteral("Dot"),      QStringLiteral("Screen"), QStringLiteral("Line"),
            QStringLiteral("Hatch"),    QStringLiteral("My Patterns")};
}

QVector<Pattern> forCategory(const Document &d, const QString &category)
{
    if (category == QLatin1String("Document"))
        return used(d);
    if (category == QLatin1String("My Patterns"))
        return d.patterns;
    QVector<Pattern> out;
    for (const Pattern &p : builtIn()) {
        if (p.category == category)
            out.push_back(p);
    }
    return out;
}

QVector<Pattern> available(const QVector<Pattern> &documentPatterns)
{
    QVector<Pattern> out = builtIn();
    for (const Pattern &p : documentPatterns) {
        Pattern mine = p;
        mine.category = QStringLiteral("My Patterns");
        out.push_back(mine);
    }
    return out;
}

QVector<Pattern> available(const Document &d)
{
    return available(d.patterns);
}

const Pattern *byName(const QVector<Pattern> &all, const QString &name)
{
    for (const Pattern &p : all) {
        if (p.name == name)
            return &p;
    }
    return nullptr;
}

const Pattern *resolve(const QString &name, const Document *d)
{
    if (const Pattern *p = byName(builtIn(), name))
        return p;
    if (d) {
        if (const Pattern *p = byName(d->patterns, name))
            return p;
    }
    return nullptr;
}

QVector<Pattern> used(const Document &d)
{
    QVector<Pattern> out;
    QSet<QString> seen;
    for (const Page &page : d.pages) {
        for (const Layer &layer : page.layers) {
            for (const Node &n : layer.children)
                collectUsed(n, &out, &seen);
        }
    }
    return out;
}

Pattern fromNodes(const QVector<Node> &nodes, const QString &name, const QRectF &given)
{
    Pattern out;
    out.name = name;
    out.category = QStringLiteral("My Patterns");

    QRectF box = given.normalized();
    QVector<QPair<QPainterPath, const Node *>> paths;
    for (const Node &n : nodes) {
        const QPainterPath local = n.path();
        if (local.isEmpty())
            continue;
        const QPainterPath mapped = n.t.map(local);
        paths.push_back({mapped, &n});
        if (given.isNull())
            box = box.isNull() ? mapped.boundingRect() : box.united(mapped.boundingRect());
    }
    if (paths.isEmpty() || box.width() <= 0 || box.height() <= 0) {
        // Nothing with an outline to tile. An empty tile is a paint that would
        // show its paper and nothing else, which is a worse answer than the
        // library's own default.
        return builtIn().isEmpty() ? out : builtIn().first();
    }

    // Normalised into a 16-unit tile on its long side, so a custom pattern
    // arrives at the same working size as a built-in and Scale still means
    // what it says.
    const qreal k = 16.0 / qMax(box.width(), box.height());
    out.tile = QSizeF(box.width() * k, box.height() * k);
    const QTransform m = QTransform::fromTranslate(-box.left(), -box.top())
            * QTransform::fromScale(k, k);

    for (const auto &entry : paths) {
        const QPainterPath mapped = m.map(entry.first);
        const Node *n = entry.second;
        if (n->fill.kind != Paint::None)
            out.elements.push_back(filled(mapped));
        if (n->stroke.paint.kind != Paint::None && (n->stroke.width > 0 || n->stroke.hairline))
            out.elements.push_back(stroked(mapped, qMax(0.2, n->stroke.width * k)));
        if (n->fill.kind == Paint::None && n->stroke.paint.kind == Paint::None)
            out.elements.push_back(filled(mapped));
    }
    return out;
}

Paint swatch(const Pattern &p, int side)
{
    Paint out = Paint::pattern(p);
    const QSizeF step = p.pitch();
    const qreal longest = qMax(step.width(), step.height());
    if (longest > 0.01 && side > 0) {
        // About three repeats across the cell: one repeat is a crop of a
        // pattern and twenty is a texture, and the spec's cells are 18px.
        const qreal want = qMax(3.0, side / 3.0);
        out.pat.scale = qBound(0.05, p.scale * want / longest, 10.0);
    }
    return out;
}

} // namespace Patterns
