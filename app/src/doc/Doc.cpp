#include "Doc.h"

#include <QtMath>

#include <algorithm>

namespace Doc {

QString nodeTypeName(NodeType t)
{
    switch (t) {
    case NodeType::Rect:
        return QStringLiteral("rect");
    case NodeType::Ellipse:
        return QStringLiteral("ellipse");
    case NodeType::Line:
        return QStringLiteral("line");
    case NodeType::Path:
        return QStringLiteral("path");
    case NodeType::Group:
        return QStringLiteral("group");
    }
    return QStringLiteral("rect");
}

bool nodeTypeFromName(const QString &name, NodeType *out)
{
    static const struct
    {
        const char *name;
        NodeType type;
    } table[] = {{"rect", NodeType::Rect},
                 {"ellipse", NodeType::Ellipse},
                 {"line", NodeType::Line},
                 {"path", NodeType::Path},
                 {"group", NodeType::Group}};
    for (const auto &e : table) {
        if (name == QLatin1String(e.name)) {
            *out = e.type;
            return true;
        }
    }
    return false; // an unknown type is dropped, not fatal (§4)
}

// ------------------------------------------------------------------ paint ---

bool Stop::operator==(const Stop &o) const
{
    return qFuzzyCompare(at + 1, o.at + 1) && colour.rgb() == o.colour.rgb()
            && qFuzzyCompare(alpha + 1, o.alpha + 1);
}

QColor Stop::effective() const
{
    QColor c = colour;
    c.setAlphaF(qBound(0.0, alpha, 1.0));
    return c;
}

bool Paint::operator==(const Paint &o) const
{
    if (kind != o.kind || !qFuzzyCompare(alpha + 1, o.alpha + 1))
        return false;
    if (!isGradient())
        return colour.rgb() == o.colour.rgb();
    return stops == o.stops && from == o.from && to == o.to;
}

QColor Paint::effective() const
{
    if (isGradient() && !stops.isEmpty()) {
        QColor c = rampStops().first().effective();
        c.setAlphaF(qBound(0.0, c.alphaF() * alpha, 1.0));
        return c;
    }
    QColor c = colour;
    c.setAlphaF(qBound(0.0, alpha, 1.0));
    return c;
}

Paint Paint::none()
{
    Paint p;
    p.kind = None;
    return p;
}

Paint Paint::solid(const QColor &c, qreal a)
{
    Paint p;
    p.kind = Solid;
    p.colour = c;
    p.alpha = a;
    return p;
}

Paint Paint::gradient(Kind kind, const QColor &a, const QColor &b)
{
    Paint p;
    p.kind = kind < Linear ? Linear : kind;
    p.colour = a;
    p.stops = {Stop{0.0, a, a.alphaF()}, Stop{1.0, b, b.alphaF()}};
    switch (p.kind) {
    case Linear:
        p.from = QPointF(0, 0.5);
        p.to = QPointF(1, 0.5);
        break;
    case Radial:
    case Elliptical:
    case Conical:
        // Centred, with the handle out to the right-hand edge: a radial ramp
        // then reaches the sides of the bounding box exactly.
        p.from = QPointF(0.5, 0.5);
        p.to = QPointF(1, 0.5);
        break;
    default:
        break;
    }
    return p;
}

Paint Paint::asGradient(Kind kind) const
{
    const QColor base = isGradient() && !stops.isEmpty() ? rampStops().first().colour
                                                         : (kind == None ? Qt::black : colour);
    // Tracking the object's current colour means the first stop is that colour;
    // the second is the same hue taken to white, which reads as a highlight
    // rather than as an arbitrary second colour.
    QColor pale = base.lighter(185);
    Paint out = gradient(kind, base, pale);
    out.alpha = alpha;
    if (isGradient()) {
        out.stops = stops;
        // Keep an axis the user has already dragged, unless the kind's own
        // geometry means something different by it.
        const bool radialFamily = kind != Linear;
        const bool wasRadial = this->kind != Linear;
        if (radialFamily == wasRadial) {
            out.from = from;
            out.to = to;
        }
    }
    return out;
}

QVector<Stop> Paint::rampStops() const
{
    QVector<Stop> out = stops;
    std::sort(out.begin(), out.end(),
              [](const Stop &a, const Stop &b) { return a.at < b.at; });
    if (out.isEmpty())
        out.push_back(Stop{0.0, colour, 1.0});
    if (out.size() == 1)
        out.push_back(Stop{1.0, out.first().colour.lighter(185), out.first().alpha});
    return out;
}

QBrush Paint::brush(const QRectF &bounds) const
{
    if (kind == None)
        return QBrush(Qt::NoBrush);
    if (kind == Solid)
        return QBrush(effective());

    // Bounding-box units to local coordinates. A zero-extent box (a flat line,
    // a degenerate shape) has no bounding box to be relative to, so the paint
    // falls back to its first stop rather than drawing nothing.
    const QRectF b = bounds.normalized();
    if (b.width() <= 0 || b.height() <= 0)
        return QBrush(effective());
    const auto toLocal = [&b](QPointF u) {
        return QPointF(b.left() + u.x() * b.width(), b.top() + u.y() * b.height());
    };
    const QPointF c = toLocal(from);
    const QPointF e = toLocal(to);

    QGradient *g = nullptr;
    switch (kind) {
    case Linear:
        g = new QLinearGradient(c, e);
        break;
    case Radial: {
        const qreal r = std::hypot(e.x() - c.x(), e.y() - c.y());
        g = new QRadialGradient(c, qMax(r, 1e-6));
        break;
    }
    case Elliptical: {
        // Qt has no elliptical gradient, so this is a circular one left in
        // bounding-box space and squashed by Qt's ObjectMode — which is also
        // exactly how SVG's objectBoundingBox radial gradient behaves on a
        // box that is not square.
        const qreal r = std::hypot(to.x() - from.x(), to.y() - from.y());
        auto *rg = new QRadialGradient(from, qMax(r, 1e-6));
        rg->setCoordinateMode(QGradient::ObjectMode);
        g = rg;
        break;
    }
    case Conical: {
        const qreal angle = -std::atan2(e.y() - c.y(), e.x() - c.x()) * 180.0 / M_PI;
        g = new QConicalGradient(c, angle);
        break;
    }
    default:
        break;
    }
    if (!g)
        return QBrush(effective());

    for (const Stop &s : rampStops()) {
        QColor sc = s.effective();
        sc.setAlphaF(qBound(0.0, sc.alphaF() * qBound(0.0, alpha, 1.0), 1.0));
        g->setColorAt(qBound(0.0, s.at, 1.0), sc);
    }
    const QBrush out(*g);
    delete g;
    return out;
}

QString paintKindName(Paint::Kind k)
{
    switch (k) {
    case Paint::None:
        return QStringLiteral("none");
    case Paint::Solid:
        return QStringLiteral("solid");
    case Paint::Linear:
        return QStringLiteral("linear");
    case Paint::Radial:
        return QStringLiteral("radial");
    case Paint::Elliptical:
        return QStringLiteral("elliptical");
    case Paint::Conical:
        return QStringLiteral("conical");
    }
    return QStringLiteral("solid");
}

bool paintKindFromName(const QString &name, Paint::Kind *out)
{
    static const struct
    {
        const char *name;
        Paint::Kind kind;
    } table[] = {{"none", Paint::None},
                 {"solid", Paint::Solid},
                 {"linear", Paint::Linear},
                 {"radial", Paint::Radial},
                 {"elliptical", Paint::Elliptical},
                 {"conical", Paint::Conical}};
    for (const auto &e : table) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.kind;
            return true;
        }
    }
    return false;
}

// ----------------------------------------------------------------- stroke ---

namespace {

struct ArrowName
{
    Arrow a;
    const char *name;
};

const ArrowName g_arrows[] = {{Arrow::None, "none"},
                              {Arrow::Arrow, "arrow"},
                              {Arrow::Triangle, "triangle"},
                              {Arrow::Hollow, "hollow"},
                              {Arrow::Concave, "concave"},
                              {Arrow::Diamond, "diamond"},
                              {Arrow::Square, "square"},
                              {Arrow::Circle, "circle"},
                              {Arrow::Dot, "dot"},
                              {Arrow::Bar, "bar"},
                              {Arrow::Fork, "fork"},
                              {Arrow::Tail, "tail"},
                              {Arrow::Inverted, "inverted"}};

} // namespace

QString arrowName(Arrow a)
{
    for (const ArrowName &e : g_arrows) {
        if (e.a == a)
            return QLatin1String(e.name);
    }
    return QStringLiteral("none");
}

bool arrowFromName(const QString &name, Arrow *out)
{
    for (const ArrowName &e : g_arrows) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.a;
            return true;
        }
    }
    return false;
}

QVector<Arrow> allArrows()
{
    QVector<Arrow> out;
    for (const ArrowName &e : g_arrows)
        out.push_back(e.a);
    return out;
}

QString strokeAlignName(StrokeAlign a)
{
    switch (a) {
    case StrokeAlign::Inside:
        return QStringLiteral("inside");
    case StrokeAlign::Outside:
        return QStringLiteral("outside");
    case StrokeAlign::Centre:
        break;
    }
    return QStringLiteral("centre");
}

bool strokeAlignFromName(const QString &name, StrokeAlign *out)
{
    if (name.compare(QLatin1String("inside"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Inside;
        return true;
    }
    if (name.compare(QLatin1String("outside"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Outside;
        return true;
    }
    if (name.compare(QLatin1String("centre"), Qt::CaseInsensitive) == 0
        || name.compare(QLatin1String("center"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Centre;
        return true;
    }
    return false;
}

bool Stroke::operator==(const Stroke &o) const
{
    return paint == o.paint && qFuzzyCompare(width + 1, o.width + 1) && hairline == o.hairline
            && cap == o.cap && join == o.join && qFuzzyCompare(mitre + 1, o.mitre + 1)
            && dash == o.dash && startArrow == o.startArrow && endArrow == o.endArrow
            && align == o.align;
}

namespace Dashes {

const QVector<Preset> &presets()
{
    static const QVector<Preset> table = {
            {QStringLiteral("Solid"), {}},
            {QStringLiteral("Dot"), {1, 2}},
            {QStringLiteral("Dash"), {4, 3}},
            {QStringLiteral("Long Dash"), {8, 3}},
            {QStringLiteral("Dash Dot"), {6, 3, 1, 3}},
            {QStringLiteral("Dash Dot Dot"), {6, 3, 1, 3, 1, 3}},
            {QStringLiteral("Sparse Dot"), {1, 5}},
            {QStringLiteral("Fine Dash"), {2, 2}},
    };
    return table;
}

int indexOf(const QVector<qreal> &pattern)
{
    const QVector<Preset> &all = presets();
    for (int i = 0; i < all.size(); ++i) {
        if (all.at(i).pattern == pattern)
            return i;
    }
    return 0;
}

} // namespace Dashes

// ------------------------------------------------------------------- node ---

bool Node::operator==(const Node &o) const
{
    if (id != o.id || type != o.type || name != o.name || t != o.t || visible != o.visible
        || locked != o.locked || !qFuzzyCompare(opacity + 1, o.opacity + 1))
        return false;
    if (fill != o.fill || stroke != o.stroke)
        return false;
    switch (type) {
    case NodeType::Rect:
        if (!qFuzzyCompare(rx + 1, o.rx + 1))
            return false;
        Q_FALLTHROUGH();
    case NodeType::Ellipse:
        return qFuzzyCompare(w + 1, o.w + 1) && qFuzzyCompare(h + 1, o.h + 1);
    case NodeType::Line:
        return p1 == o.p1 && p2 == o.p2;
    case NodeType::Path:
        return cmds == o.cmds && evenOdd == o.evenOdd;
    case NodeType::Group:
        return children == o.children;
    }
    return true;
}

QPainterPath Node::path() const
{
    QPainterPath p;
    switch (type) {
    case NodeType::Rect:
        if (rx > 0)
            p.addRoundedRect(QRectF(0, 0, w, h), rx, rx);
        else
            p.addRect(QRectF(0, 0, w, h));
        break;
    case NodeType::Ellipse:
        p.addEllipse(QRectF(0, 0, w, h));
        break;
    case NodeType::Line:
        p.moveTo(p1);
        p.lineTo(p2);
        break;
    case NodeType::Path:
        p.setFillRule(evenOdd ? Qt::OddEvenFill : Qt::WindingFill);
        for (const PathCmd &c : cmds) {
            switch (c.k) {
            case 'M':
                p.moveTo(c.p);
                break;
            case 'L':
                if (p.elementCount() == 0)
                    p.moveTo(c.p);
                else
                    p.lineTo(c.p);
                break;
            case 'C':
                if (p.elementCount() == 0)
                    p.moveTo(c.p);
                else
                    p.cubicTo(c.c1, c.c2, c.p);
                break;
            case 'Z':
                p.closeSubpath();
                break;
            default:
                break;
            }
        }
        break;
    case NodeType::Group:
        break;
    }
    return p;
}

QRectF Node::localBounds() const
{
    if (type == NodeType::Group) {
        QRectF box;
        for (const Node &c : children) {
            const QRectF b = c.t.mapRect(c.localBounds());
            box = box.isNull() ? b : box.united(b);
        }
        return box;
    }
    if (type == NodeType::Rect || type == NodeType::Ellipse)
        return QRectF(0, 0, w, h);
    if (type == NodeType::Line)
        return QRectF(p1, p2).normalized();
    return path().boundingRect();
}

bool Layer::operator==(const Layer &o) const
{
    return id == o.id && name == o.name && visible == o.visible && locked == o.locked
            && children == o.children;
}

bool Margins::operator==(const Margins &o) const
{
    return qFuzzyCompare(left + 1, o.left + 1) && qFuzzyCompare(top + 1, o.top + 1)
            && qFuzzyCompare(right + 1, o.right + 1) && qFuzzyCompare(bottom + 1, o.bottom + 1);
}

bool Page::operator==(const Page &o) const
{
    return id == o.id && name == o.name && qFuzzyCompare(width + 1, o.width + 1)
            && qFuzzyCompare(height + 1, o.height + 1) && margins == o.margins
            && guides == o.guides && activeLayer == o.activeLayer && layers == o.layers
            && master == o.master;
}

bool Grid::operator==(const Grid &o) const
{
    return qFuzzyCompare(spacing + 1, o.spacing + 1) && divisions == o.divisions
            && visible == o.visible;
}

bool Snap::operator==(const Snap &o) const
{
    return enabled == o.enabled && toGrid == o.toGrid && toGuides == o.toGuides
            && toObjects == o.toObjects && toPage == o.toPage
            && qFuzzyCompare(radius + 1, o.radius + 1);
}

bool DrawingScale::operator==(const DrawingScale &o) const
{
    return qFuzzyCompare(doc + 1, o.doc + 1) && qFuzzyCompare(real + 1, o.real + 1);
}

bool Document::operator==(const Document &o) const
{
    return schema == o.schema && title == o.title && units == o.units
            && drawingScale == o.drawingScale && activePage == o.activePage && grid == o.grid
            && snap == o.snap && guidesVisible == o.guidesVisible && nextId == o.nextId
            && pages == o.pages && masters == o.masters && editingMaster == o.editingMaster;
}

Document Document::blank()
{
    Document d;
    Page p;
    p.id = d.takeId();
    Layer l;
    l.id = d.takeId();
    l.name = QStringLiteral("Layer 1");
    p.layers.push_back(l);
    d.pages.push_back(p);
    return d;
}

const Page *Document::page() const
{
    const QVector<Page> &list = activeList();
    return activePage >= 0 && activePage < list.size() ? &list.at(activePage) : nullptr;
}

Page *Document::page()
{
    QVector<Page> &list = activeList();
    return activePage >= 0 && activePage < list.size() ? &list[activePage] : nullptr;
}

const Page *Document::masterById(int id) const
{
    if (id <= 0)
        return nullptr;
    for (const Page &m : masters) {
        if (m.id == id)
            return &m;
    }
    return nullptr;
}

const Page *Document::activeMaster() const
{
    if (editingMaster)
        return nullptr;
    const Page *p = page();
    return p ? masterById(p->master) : nullptr;
}

const Layer *Document::layer() const
{
    const Page *p = page();
    if (!p || p->activeLayer < 0 || p->activeLayer >= p->layers.size())
        return nullptr;
    return &p->layers.at(p->activeLayer);
}

Layer *Document::layer()
{
    Page *p = page();
    if (!p || p->activeLayer < 0 || p->activeLayer >= p->layers.size())
        return nullptr;
    return &p->layers[p->activeLayer];
}

// ------------------------------------------------------------- navigation ---

namespace {

bool locateIn(const QVector<Node> &nodes, int id, QVector<int> *path)
{
    for (int i = 0; i < nodes.size(); ++i) {
        path->push_back(i);
        if (nodes.at(i).id == id)
            return true;
        if (locateIn(nodes.at(i).children, id, path))
            return true;
        path->removeLast();
    }
    return false;
}

void collectIds(const QVector<Node> &nodes, QVector<int> *out)
{
    for (const Node &n : nodes) {
        out->push_back(n.id);
        collectIds(n.children, out);
    }
}

void maxId(const QVector<Node> &nodes, int *out)
{
    for (const Node &n : nodes) {
        *out = qMax(*out, n.id);
        maxId(n.children, out);
    }
}

} // namespace

NodeRef locate(const Document &d, int id)
{
    // Pages first, then masters: a node id is unique across both, so the order
    // only decides which list is walked first.
    for (int pass = 0; pass < 2; ++pass) {
        const QVector<Page> &list = pass == 0 ? d.pages : d.masters;
        for (int pi = 0; pi < list.size(); ++pi) {
            const Page &p = list.at(pi);
            for (int li = 0; li < p.layers.size(); ++li) {
                QVector<int> path;
                if (locateIn(p.layers.at(li).children, id, &path))
                    return NodeRef{pi, li, pass == 1, path};
            }
        }
    }
    return NodeRef{};
}

const Node *find(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    const QVector<Node> *level =
            &(r.master ? d.masters : d.pages).at(r.page).layers.at(r.layer).children;
    const Node *n = nullptr;
    for (int idx : r.path) {
        n = &level->at(idx);
        level = &n->children;
    }
    return n;
}

Node *find(Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    QVector<Node> *level = &(r.master ? d.masters : d.pages)[r.page].layers[r.layer].children;
    Node *n = nullptr;
    for (int idx : r.path) {
        n = &(*level)[idx];
        level = &n->children;
    }
    return n;
}

QTransform parentTransform(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return QTransform();

    QTransform acc;
    const QVector<Node> *level =
            &(r.master ? d.masters : d.pages).at(r.page).layers.at(r.layer).children;
    for (int i = 0; i < r.path.size() - 1; ++i) {
        const Node &n = level->at(r.path.at(i));
        acc = Geom::mul(acc, n.t); // apply the child's transform first
        level = &n.children;
    }
    return acc;
}

QTransform worldTransform(const Document &d, int id)
{
    const Node *n = find(d, id);
    if (!n)
        return QTransform();
    return Geom::mul(parentTransform(d, id), n->t);
}

QRectF worldBounds(const Document &d, int id)
{
    const Node *n = find(d, id);
    if (!n)
        return QRectF();
    return worldTransform(d, id).mapRect(n->localBounds());
}

QRectF worldBounds(const Document &d, const QVector<int> &ids)
{
    QRectF box;
    for (int id : ids) {
        const QRectF b = worldBounds(d, id);
        if (b.isNull())
            continue;
        box = box.isNull() ? b : box.united(b);
    }
    return box;
}

QVector<int> allIds(const Document &d)
{
    QVector<int> out;
    for (const Page &p : d.pages)
        for (const Layer &l : p.layers)
            collectIds(l.children, &out);
    return out;
}

void reseedNextId(Document *d)
{
    int top = 0;
    QVector<Page> every = d->pages;
    every += d->masters; // a master's ids share the one counter
    for (const Page &p : every) {
        top = qMax(top, p.id);
        for (const Layer &l : p.layers) {
            top = qMax(top, l.id);
            maxId(l.children, &top);
            for (const Guide &g : p.guides)
                top = qMax(top, g.id);
        }
    }
    d->nextId = qMax(d->nextId, top + 1);
}

} // namespace Doc
