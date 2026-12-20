#pragma once

#include "doc/Doc.h"

#include <QPainter>
#include <QSet>
#include <QTransform>
#include <QVector>

// The scene walk and hit-testing: docs/FORMATS.md §§6, 9.
//
// Every entry point takes a **base matrix** rather than reading the viewport,
// so the same code draws the screen, the PNG export at 300dpi and the page
// thumbnails. What you export is what you saw.
namespace Scene {

/** §K's off-screen culling (FORMATS §26): skip a node whose ink cannot land
 *  inside what is being painted.
 *
 *  On by default, and a switch only so that a drawing bug can be told apart
 *  from a culling bug without a rebuild — the Performance page of the
 *  Preferences dialog carries it, and says as much. The property that makes it
 *  safe is a test, not a review: with it on and off the same document renders
 *  byte-identical images.
 *
 *  Not read from Prefs here on purpose. The renderer draws the screen, the
 *  PNG export and the page thumbnails, and a renderer that reached into
 *  application settings would be a renderer whose output depended on which
 *  machine it ran on. main() sets it; nothing else does. */
void setCulling(bool on);
bool culling();

/** How many nodes the last paint skipped, and how many it considered. For the
 *  test, and for the measurement in FORMATS §26 — "it got faster" is a claim
 *  that needs a number behind it. */
int lastCulled();
int lastConsidered();

/** Local bounds including everything the node actually puts ink on: the stroke
 *  straddles the outline, an arrowhead sticks out past the end, and §D's brush
 *  reaches further than its own width (FORMATS §30.4).
 *
 *  The effect layer is sized from this and the culling test measures it, so
 *  getting it wrong clips the artwork rather than just the effect — which is
 *  why it is named here rather than being a detail of the walk.
 *
 *  @a chain is §H's warp on the groups above @a n, which moves the ink without
 *  the node's own geometry knowing it has (FORMATS §29.10). Empty for a
 *  top-level object, which is why it is the last argument and defaulted. */
QRectF paintedBounds(const Doc::Node &n, const Doc::Document *d = nullptr,
                     const Doc::WarpChain &chain = Doc::WarpChain());

/** The ink @a n's stroke lays down, in @a n's own local space: §D's brush or
 *  §C's pressure profile, whichever the stroke carries — and never both, since
 *  a profiled brush stroke is the brush's own stamps scaled by the curve
 *  (FORMATS §35.3). Empty for a plain pen, which is the signal to draw one.
 *
 *  @a spine is the node's outline, which a caller usually already has; the
 *  one-argument form computes it. Both exist so that the canvas, the SVG, the
 *  EPS and the printer ask one function rather than each composing the two
 *  engines itself and one of them getting it wrong. */
QPainterPath strokeInk(const Doc::Node &n, const QPainterPath &spine,
                       const Doc::Document *d = nullptr);
QPainterPath strokeInk(const Doc::Node &n, const Doc::Document *d = nullptr);

/** §12.6's solo mode: when non-null, only top-level objects whose id is in the
 *  set are painted — the master page included, because solo is "this stroke on
 *  an empty canvas" and a master is not empty.
 *
 *  **An argument and not a Scene-wide switch**, which is the opposite of the
 *  choice `setCulling` made above, and deliberately: culling cannot change the
 *  picture and solo is nothing *but* a change to the picture. A switch would
 *  put it in force for the PNG export, the printer and the Pages panel's
 *  thumbnails as well, and "what you export is what you saw" would stop being
 *  true the moment someone left solo on. So the canvas passes it and the eight
 *  other callers do not pass anything, which is the whole guarantee, stated at
 *  the call site where it can be read.
 *
 *  Matched against the **top level** of each layer and not recursively: solo
 *  shows whole objects, and a group with three of its five children hidden is
 *  not a thing the document can express (FORMATS §6). CanvasView resolves a
 *  selected child to the top-level object that contains it before it gets
 *  here. */
using SoloSet = QSet<int>;

/** Artwork only — step 5 of the frame. Layers bottom to top, nodes back to
 *  front, invisible layers and nodes skipped. */
void paintArtwork(QPainter *p, const Doc::Document &d, const QTransform &base,
                  const SoloSet *solo = nullptr);

/** One named page's layers, master underneath. The page thumbnails in the
 *  Pages panel go through here, which is why a thumbnail cannot disagree with
 *  the canvas about what the page looks like. */
void paintPage(QPainter *p, const Doc::Document &d, const Doc::Page &page,
               const QTransform &base, const SoloSet *solo = nullptr);

/** One node on its own — a swatch preview, a drag preview. @a d is needed only
 *  by a linked text frame, which cannot know where its text starts without the
 *  frames before it. */
void paintNode(QPainter *p, const Doc::Node &n, const QTransform &base,
               const Doc::Document *d = nullptr);

/** The front-most node under @a docPt, or 0.
 *  @a screenTolerance is in screen pixels and is divided by the zoom and by the
 *  node's own scale before use, so a hairline is as easy to grab at 25% as at
 *  400% — and correspondingly precise when you zoom in. */
int hitTest(const Doc::Document &d, QPointF docPt, qreal screenTolerance, qreal zoom);

/** The front-most member of @a groupId under @a docPt, or 0 when nothing in
 *  the group is hit. This is what Arrange ▸ Enter Group changes: clicking
 *  resolves one level in rather than selecting the group as a unit. */
int hitTestInGroup(const Doc::Document &d, int groupId, QPointF docPt, qreal screenTolerance,
                   qreal zoom);

/** Every node under @a docPt, front-most first, on the same terms as hitTest().
 *  hitTest() answers this list's first entry.
 *
 *  This is what g. 24's "if objects overlap, use the Alt key while clicking
 *  repeatedly" needs: the whole stack under the pointer, in the order the eye
 *  sees it, so a click can step to the next one down. */
QVector<int> hitTestAll(const Doc::Document &d, QPointF docPt, qreal screenTolerance, qreal zoom);

/** Top-level nodes whose world bounds fall inside @a docRect — the marquee. */
QVector<int> hitTestRect(const Doc::Document &d, const QRectF &docRect);

/** Top-level nodes whose world bounds fall inside @a lasso — g. 26's lasso,
 *  "for very precise object selection". Enclosure, exactly as the marquee: the
 *  shape of the region is the only difference between the two gestures. */
QVector<int> hitTestPath(const Doc::Document &d, const QPainterPath &lasso);

} // namespace Scene
