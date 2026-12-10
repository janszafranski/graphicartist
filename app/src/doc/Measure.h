#pragma once

#include "doc/Doc.h"

#include <QPainterPath>
#include <QPointF>
#include <QString>
#include <QVector>

// §B's technical drawing: dimension lines, connectors and the connection points
// they attach to — docs/FORMATS.md §37.
//
// The one idea in here is that **a dimension line and a connector are derived**.
// Neither carries the geometry you can see: a dimension carries two anchors and
// a format, a connector carries two anchors and a routing, and `refresh` turns
// those into the single filled path that the renderer, hit-testing, the four
// exporters and the printer already know how to deal with. Nothing downstream of
// the document model has a case for either type, which is the whole reason this
// phase did not have to be threaded through forty files.
//
// Being derived is also the behaviour: `Editor::apply` calls refresh() after
// every edit, inside the same undo snapshot, so moving a measured object changes
// what its dimension line says and dragging a flowchart node re-routes every
// connector on it. That is not an update mechanism bolted on afterwards — it is
// the only way the geometry ever comes into existence.
namespace Measure {

// --------------------------------------------------------- connection points ---

/** How many connection points every object has. */
int portCount();

/** The connection points of the object @a id, in **page space**, in the order
 *  `Doc::Pin::port` indexes them: 0–3 are the edge midpoints clockwise from
 *  the top, 4–7 the corners clockwise from the top-left, 8 the centre.
 *
 *  Measured off `worldBounds`, so an object inside a rotated group has
 *  connection points on the box it actually occupies on the page rather than on
 *  the box its own untransformed geometry describes. That is also why a path's
 *  points are its bounding box's and not its nodes': a flowchart connector wants
 *  the middle of the right-hand edge of a shape, which for a rounded rectangle
 *  drawn as a curve is not any node on it.
 *
 *  Empty for an id that does not resolve. */
QVector<QPointF> ports(const Doc::Document &d, int id);

/** The outward unit normal at @a port — which way a connector leaves it. The
 *  centre has no outward direction and answers (0, 0). */
QPointF portNormal(int port);

/** The port @a an actually uses. A port the user picked is held to; -1 means
 *  **nearest to @a towards**, re-chosen every refresh, and chosen among the four
 *  edge midpoints only — a connector that left from a corner would cross the
 *  shape it just came out of as soon as the shape moved. */
int resolvePort(const Doc::Document &d, const Doc::Pin &an, QPointF towards);

/** Where @a an currently is, page space. A free anchor is its own point; an
 *  anchor on an object that has gone falls back to that point too, so cutting
 *  the target of a connector does not collapse it to the origin while the cut is
 *  still undoable. */
QPointF anchorPoint(const Doc::Document &d, const Doc::Pin &an, QPointF towards);

// ------------------------------------------------------------------ dimensions ---

/** The two ends of @a n's measured span after its sub-tool has projected them —
 *  the pair the label is computed from and the dimension line is drawn parallel
 *  to. @a n must be a dimension. */
void span(const Doc::Document &d, const Doc::Node &n, QPointF *p, QPointF *q);

/** What @a n measures, in the unit its label is written in and **through the
 *  drawing scale** (g. 20) — so at 1:50 a 20mm span measures 1000mm. An angular
 *  dimension measures degrees and no scale applies to it. */
qreal value(const Doc::Document &d, const Doc::Node &n);

/** @a n's measured value written out: prefix, the number at its precision, the
 *  unit suffix when §7.25 #4 is on, then suffix. */
QString label(const Doc::Document &d, const Doc::Node &n);

// ------------------------------------------------------------------ connectors ---

/** The route @a n takes, page space, as the polyline its corners sit on —
 *  two points for a straight connector, four for the usual flowchart elbow.
 *
 *  A curved connector's route is still returned as this polyline: the curve is
 *  laid over the same corners, so "what does it join and which way does it
 *  leave" has one answer and only the drawing of it differs. */
QVector<QPointF> route(const Doc::Document &d, const Doc::Node &n);

// -------------------------------------------------------------------- outlines ---

/** @a text as a filled outline at @a sizePt points, baseline running right from
 *  the origin.
 *
 *  Built at an oversampled pixel size and scaled down, exactly as
 *  `TextLayout::shapingFont` does and for the same reason: a path built at the
 *  size it will be drawn at is a path whose shape depends on the hinting of the
 *  machine that built it, and a dimension label has to measure the same on every
 *  one of them. */
QPainterPath textOutline(const QString &text, qreal sizePt);

/** The whole derived outline of one dimension or connector, in **page** space:
 *  the lines as filled ribbons, the arrowheads, and the label's glyphs, unioned
 *  into the one path that `Doc::Node::path` hands out.
 *
 *  Filled ribbons rather than a stroked spine, which is the decision that got
 *  this phase its reuse. A pen would have needed the renderer and all four
 *  exporters to learn that these two types draw three different things at once —
 *  thin lines, solid heads and glyphs — with one `Stroke` between them. Ink is
 *  the same argument §D's brush makes (FORMATS §30), and once the geometry
 *  carries the width there is nothing left for anyone downstream to decide.
 *
 *  The cost is stated: `Stroke::hairline` cannot be honoured, because one device
 *  pixel at any zoom is not a length. A hairline dimension line is drawn half a
 *  document pixel wide, which is the thinnest fixed answer that still prints. */
QPainterPath outline(const Doc::Document &d, const Doc::Node &n);

/** Rebuild the derived outline and the derived label of every dimension and
 *  every connector in @a d — on every page, every master, every layer and inside
 *  every group.
 *
 *  @returns true when anything changed, which is what lets `Editor::apply` keep
 *  its "a no-op edit lands no undo entry" rule.
 *
 *  Cost (FORMATS §37.6): O(derived × objects on the page) when `routeAround` is
 *  on, because each connector tests its route against the page's top-level
 *  boxes. Measured in `EngineTest::aTwentyNodeFlowchartStaysJoinedWhileItIsDragged`
 *  rather than assumed. */
bool refresh(Doc::Document *d);

// ----------------------------------------------------------------- new objects ---

/** A dimension node measuring @a dim, styled with @a style, with its derived
 *  geometry already built. Ready to go straight into a layer. */
Doc::Node dimensionNode(const Doc::Document &d, const Doc::Dimension &dim,
                        const Doc::Stroke &style);

/** A connector node joining @a conn's two anchors, likewise ready to place. */
Doc::Node connectorNode(const Doc::Document &d, const Doc::Connector &conn,
                        const Doc::Stroke &style);

} // namespace Measure
