#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QPointF>
#include <QVector>

// Curves and node editing — docs/FORMATS.md §12.
//
// `Doc::Node::cmds` is the storage format: the SVG subset, flat, and direct to
// write to a file. It is the wrong shape to *edit*, because a node of a curve
// is one anchor with two handles while the commands either side of it each own
// half of that. So node editing converts to `Sub` (an anchor list), works
// there, and converts back. The conversion is lossless both ways, which the
// engine test pins down.
//
// Handles are absolute local-space points, as `PathCmd::c1`/`c2` are. A handle
// that is absent (`hasIn`/`hasOut` false) means the segment on that side is a
// straight line, not a cubic with a degenerate handle: the distinction is what
// keeps a polyline a polyline through an edit.
namespace Curve {

struct Anchor
{
    QPointF p;
    QPointF in;  // handle for the segment arriving at p
    QPointF out; // handle for the segment leaving p
    bool hasIn = false;
    bool hasOut = false;
};

/** One subpath. A path node holds several after a boolean or a Combine. */
struct Sub
{
    QVector<Anchor> anchors;
    bool closed = false;
};

/** The node types of UI-SPEC §7.2's Node tool.
 *
 *  Deliberately **not stored** in the document: the type is read back out of
 *  the geometry (are the two handles collinear? the same length?), so a file
 *  needs no extra field and an imported SVG reports node types as readily as
 *  one of our own drawings. The cost is that Smooth → Sharp → Smooth does not
 *  restore the original handle lengths, because nothing remembered them.
 */
enum class Kind { Sharp, Smooth, Symmetric };

QString kindName(Kind k);

// --------------------------------------------------------------- conversion ---

QVector<Sub> fromCmds(const QVector<Doc::PathCmd> &cmds);
QVector<Doc::PathCmd> toCmds(const QVector<Sub> &subs);

/** Qt's path, element by element, as commands. The boolean operations and the
 *  shape conversions both come back through here. */
QVector<Doc::PathCmd> fromPainterPath(const QPainterPath &p);

QPainterPath toPainterPath(const QVector<Sub> &subs);

// -------------------------------------------------------------- node editing ---

/** Index of one anchor in a multi-subpath curve. */
struct Site
{
    int sub = -1;
    int index = -1;
    bool isValid() const { return sub >= 0 && index >= 0; }
};

/** Total anchor count, so the canvas can address nodes by a flat index. */
int anchorCount(const QVector<Sub> &subs);
Site siteAt(const QVector<Sub> &subs, int flat);
int flatIndex(const QVector<Sub> &subs, Site s);

/** Every anchor position, in flat order. */
QVector<QPointF> anchorPoints(const QVector<Sub> &subs);

Kind kindAt(const Sub &s, int i);

/** Sharp retracts both handles — the segments either side become straight.
 *  Smooth makes them collinear, keeping each one's length. Symmetric makes them
 *  collinear and equal. Smooth and Symmetric synthesise a missing handle from
 *  the neighbouring anchor at a third of the span, which is the length that
 *  leaves a straight segment visually unchanged. */
void setKindAt(Sub *s, int i, Kind k);

/** Split the segment leaving anchor @a segment at parameter @a t, inserting a
 *  node that does not move the curve. Returns the new anchor's index, or -1. */
int insertAt(Sub *s, int segment, qreal t);

/** Remove one anchor, joining its neighbours into a single segment that keeps
 *  their outer handles. Refuses to leave a subpath with fewer than two
 *  anchors — that is a Delete Object, not a Delete Node. */
bool removeAt(Sub *s, int i);

void reverse(Sub *s);

/** Close an open subpath, or open a closed one at anchor @a i. */
bool close(Sub *s);
bool open(Sub *s, int i);

/** Break the subpath at one anchor: an open subpath becomes two, a closed one
 *  becomes a single open subpath starting there. */
bool breakAt(QVector<Sub> *subs, Site at);

/** Join the two open subpaths whose endpoints are nearest each other. Within
 *  @a weld (local units) the endpoints merge into one anchor; further apart a
 *  straight segment bridges them. */
bool join(QVector<Sub> *subs, qreal weld);

void average(QVector<Sub> *subs, const QVector<int> &flat, bool horizontal, bool vertical);

struct Hit
{
    Site site;           // the anchor the segment leaves
    int segment = -1;    // same as site.index, kept for readability at call sites
    qreal t = 0;
    qreal distance = 0;  // local units
    QPointF point;
    bool isValid() const { return site.isValid(); }
};

/** The closest point on the curve to @a local, for click-to-insert. */
Hit nearestSegment(const QVector<Sub> &subs, QPointF local);

// ------------------------------------------------------------- simplification ---

/** Drop anchors that the curve does not need, within @a tolerance local units.
 *  Handles survive on the anchors that remain. */
QVector<Sub> simplify(const QVector<Sub> &subs, qreal tolerance);

/** Freehand points to a cubic path. @a smoothness is the spec's 0–100 slider:
 *  0 keeps every sample as a corner, 100 fits the loosest curve. */
QVector<Doc::PathCmd> fitFreehand(const QVector<QPointF> &points, qreal smoothness);

// ------------------------------------------------------------ shape to curves ---

/** Rewrite a rect, ellipse or line as an equivalent path node, in place. The
 *  transform and the style are untouched, so nothing moves. Returns false for
 *  a node that is already a path, or for a group (recurse yourself). */
bool toCurves(Doc::Node *n);

} // namespace Curve
