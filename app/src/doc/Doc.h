#pragma once

#include "geom/Geom.h"

#include <QBrush>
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

enum class NodeType { Rect, Ellipse, Line, Path, Text, Group };

QString nodeTypeName(NodeType t);
bool nodeTypeFromName(const QString &name, NodeType *out);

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

struct Paint
{
    // Order matters: everything from Linear up is a gradient, which isGradient()
    // relies on and the file format does not — it writes names.
    enum Kind { None, Solid, Linear, Radial, Elliptical, Conical };

    Kind kind = Solid;
    QColor colour = QColor(0x3f, 0x8e, 0xf0); // Solid
    qreal alpha = 1.0;                        // multiplies the whole paint
    QVector<Stop> stops;                      // a gradient has two or more

    // The gradient's axis in **bounding-box units**: (0,0) is the top-left of
    // the object's own local bounds and (1,1) the bottom-right. Storing it that
    // way is what makes a gradient survive a move, a scale and a rotation with
    // nothing to recompute, and it maps 1:1 onto SVG's objectBoundingBox.
    //
    //   Linear      from → to is the ramp's axis.
    //   Radial      from is the centre; |to − from| the radius, circular.
    //   Elliptical  from is the centre; to the corner of the bounding ellipse.
    //   Conical     from is the centre; to sets the start angle.
    QPointF from = QPointF(0, 0.5);
    QPointF to = QPointF(1, 0.5);

    bool isGradient() const { return kind >= Linear; }

    bool operator==(const Paint &o) const;
    bool operator!=(const Paint &o) const { return !(*this == o); }

    /** The colour with `alpha` folded in, for painting a solid. A gradient
     *  answers its first stop, so anything that wants one colour — a swatch
     *  preview, the colour picker — gets a sensible one. */
    QColor effective() const;

    static Paint none();
    static Paint solid(const QColor &c, qreal a = 1.0);

    /** A two-stop gradient of @a kind between @a a and @a b, with the axis the
     *  spec's automatic gradients use for that kind. */
    static Paint gradient(Kind kind, const QColor &a, const QColor &b);

    /** The spec's "automatic gradients track the object's current colour"
     *  (§10.3, Swatch): the same paint as a ramp of @a kind, from its own
     *  colour to transparent-or-white, keeping any axis already set. */
    Paint asGradient(Kind kind) const;

    /** Stops sorted by position, with at least two entries, for painting and
     *  for export. Never mutates; a gradient with one stop is a thing a file
     *  can legally contain. */
    QVector<Stop> rampStops() const;

    /** The brush this paint makes over @a bounds — the object's local bounds,
     *  which is what turns the bounding-box axis above into real coordinates.
     *  One definition, so the canvas, the swatch previews, the PNG export and
     *  the page thumbnails cannot disagree about what a gradient looks like. */
    QBrush brush(const QRectF &bounds) const;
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

} // namespace Dashes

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
        OnPath    /**< Fit Text to a Path: the node's own `cmds` are the path,
                   *   so a text-on-a-path node *is* a path node that paints
                   *   glyphs along itself (FORMATS §15.4). */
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

    // --- OnPath only. ---
    qreal pathStart = 0; // 0–1 along the path's length
    bool pathAbove = true;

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
    // path — and the baseline path of a text-on-a-path node
    QVector<PathCmd> cmds;
    bool evenOdd = true;
    // text
    TextBody text;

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

/** Axis-aligned world bounds of one node, stroke excluded. */
QRectF worldBounds(const Document &d, int id);

/** Axis-aligned world bounds of a set of nodes; null if none resolve. */
QRectF worldBounds(const Document &d, const QVector<int> &ids);

/** Every node id in the document, bottom to top, groups before their children. */
QVector<int> allIds(const Document &d);

/** Raise nextId above every id present, whatever the file claimed (§4). */
void reseedNextId(Document *d);

} // namespace Doc
