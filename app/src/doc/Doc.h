#pragma once

#include "geom/Geom.h"

#include <QColor>
#include <QPainterPath>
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

enum class NodeType { Rect, Ellipse, Line, Path, Group };

QString nodeTypeName(NodeType t);
bool nodeTypeFromName(const QString &name, NodeType *out);

struct Paint
{
    enum Kind { None, Solid };
    Kind kind = Solid;
    QColor colour = QColor(0x3f, 0x8e, 0xf0);
    qreal alpha = 1.0;

    bool operator==(const Paint &o) const
    {
        return kind == o.kind && colour.rgb() == o.colour.rgb() && qFuzzyCompare(alpha + 1, o.alpha + 1);
    }
    bool operator!=(const Paint &o) const { return !(*this == o); }

    /** The colour with `alpha` folded in, for painting. */
    QColor effective() const;
    static Paint none();
    static Paint solid(const QColor &c, qreal a = 1.0);
};

struct Stroke
{
    Paint paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
    qreal width = 1.0; // document pixels, scaled with the object
    Qt::PenCapStyle cap = Qt::FlatCap;
    Qt::PenJoinStyle join = Qt::MiterJoin;
    QVector<qreal> dash; // in multiples of the width, as SVG and Qt both do

    bool operator==(const Stroke &o) const;
    bool operator!=(const Stroke &o) const { return !(*this == o); }
};

/** One path command — the SVG subset, so import and export are both direct. */
struct PathCmd
{
    char k = 'M'; // 'M' | 'L' | 'C' | 'Z'
    QPointF c1, c2, p;

    bool operator==(const PathCmd &o) const
    {
        return k == o.k && c1 == o.c1 && c2 == o.c2 && p == o.p;
    }
};

struct Node
{
    int id = 0;
    QString name;
    NodeType type = NodeType::Rect;
    QTransform t;      // local to the parent
    bool visible = true;
    bool locked = false;
    qreal opacity = 1.0;

    // rect, ellipse
    qreal w = 0, h = 0, rx = 0;
    // line
    QPointF p1, p2;
    // path
    QVector<PathCmd> cmds;
    bool evenOdd = true;

    Paint fill;
    Stroke stroke;

    QVector<Node> children; // group

    bool operator==(const Node &o) const;
    bool operator!=(const Node &o) const { return !(*this == o); }

    /** The outline in local space. Empty for a group. */
    QPainterPath path() const;

    /** Local bounds, stroke excluded. A group unions its mapped children. */
    QRectF localBounds() const;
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

struct DrawingScale
{
    qreal doc = 1;
    qreal real = 1;
    bool operator==(const DrawingScale &o) const;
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
    int nextId = 1;
    QVector<Page> pages;

    bool operator==(const Document &o) const;
    bool operator!=(const Document &o) const { return !(*this == o); }

    /** A fresh single-page, single-layer A4 document. */
    static Document blank();

    /** Ids come from the document, not a global, so undo rolls the counter
     *  back with the object it allocated (FORMATS §2). */
    int takeId() { return nextId++; }

    const Page *page() const;
    Page *page();
    const Layer *layer() const;
    Layer *layer();
};

// ------------------------------------------------------------- navigation ---

/** Where a node sits: which layer, then the child index at each depth. */
struct NodeRef
{
    int page = -1;
    int layer = -1;
    QVector<int> path; // path.last() is the node's own index in its parent

    bool isValid() const { return page >= 0 && layer >= 0 && !path.isEmpty(); }
};

NodeRef locate(const Document &d, int id);
const Node *find(const Document &d, int id);
Node *find(Document &d, int id);

/** The parent's accumulated transform, i.e. everything above @a id. */
QTransform parentTransform(const Document &d, int id);

/** The node's own transform concatenated with every ancestor's. */
QTransform worldTransform(const Document &d, int id);

/** Axis-aligned world bounds of one node, stroke excluded. */
QRectF worldBounds(const Document &d, int id);

/** Axis-aligned world bounds of a set of nodes; null if none resolve. */
QRectF worldBounds(const Document &d, const QVector<int> &ids);

/** Every node id in the document, bottom to top, groups before their children. */
QVector<int> allIds(const Document &d);

/** Raise nextId above every id present, whatever the file claimed (§4). */
void reseedNextId(Document *d);

} // namespace Doc
