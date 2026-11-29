#include "Doc.h"

#include <QtMath>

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

QColor Paint::effective() const
{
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

bool Stroke::operator==(const Stroke &o) const
{
    return paint == o.paint && qFuzzyCompare(width + 1, o.width + 1) && cap == o.cap
            && join == o.join && dash == o.dash;
}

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
            && guides == o.guides && activeLayer == o.activeLayer && layers == o.layers;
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
            && pages == o.pages;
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
    return activePage >= 0 && activePage < pages.size() ? &pages.at(activePage) : nullptr;
}

Page *Document::page()
{
    return activePage >= 0 && activePage < pages.size() ? &pages[activePage] : nullptr;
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
    for (int pi = 0; pi < d.pages.size(); ++pi) {
        const Page &p = d.pages.at(pi);
        for (int li = 0; li < p.layers.size(); ++li) {
            QVector<int> path;
            if (locateIn(p.layers.at(li).children, id, &path))
                return NodeRef{pi, li, path};
        }
    }
    return NodeRef{};
}

const Node *find(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    const QVector<Node> *level = &d.pages.at(r.page).layers.at(r.layer).children;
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
    QVector<Node> *level = &d.pages[r.page].layers[r.layer].children;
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
    const QVector<Node> *level = &d.pages.at(r.page).layers.at(r.layer).children;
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
    for (const Page &p : d->pages) {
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
