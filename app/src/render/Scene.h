#pragma once

#include "doc/Doc.h"

#include <QPainter>
#include <QTransform>
#include <QVector>

// The scene walk and hit-testing: docs/FORMATS.md §§6, 9.
//
// Every entry point takes a **base matrix** rather than reading the viewport,
// so the same code draws the screen, the PNG export at 300dpi and the page
// thumbnails. What you export is what you saw.
namespace Scene {

/** Artwork only — step 5 of the frame. Layers bottom to top, nodes back to
 *  front, invisible layers and nodes skipped. */
void paintArtwork(QPainter *p, const Doc::Document &d, const QTransform &base);

/** One named page's layers, master underneath. The page thumbnails in the
 *  Pages panel go through here, which is why a thumbnail cannot disagree with
 *  the canvas about what the page looks like. */
void paintPage(QPainter *p, const Doc::Document &d, const Doc::Page &page,
               const QTransform &base);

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

/** Top-level nodes whose world bounds fall inside @a docRect — the marquee. */
QVector<int> hitTestRect(const Doc::Document &d, const QRectF &docRect);

} // namespace Scene
