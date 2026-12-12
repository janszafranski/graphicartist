#pragma once

#include "Doc.h"

#include <QRectF>
#include <QVector>

// Animation: docs/FORMATS.md §21. UI-SPEC §14's four modes.
//
// Pure functions over Doc types — no widgets, no editor, no timers. The canvas,
// the preview dialog and all three exporters ask the same questions here, which
// is why what you export is what the preview showed.
//
// Frames and keyframes are Pages (FORMATS §21.1), so everything below indexes
// Document::pages. Masters are never animated.
namespace Anim {

/** Frames in Stopframe mode, keyframes in Keyframe mode, pages otherwise. */
int frameCount(const Doc::Document &d);

/** Sum of the frames' durations, in ms. */
int totalDuration(const Doc::Document &d);

/** Where playback is at @a ms: which frame, and how far into it. Past the end
 *  it clamps to the last frame; `loop` is the caller's business, because the
 *  preview loops and a GIF says so in a header instead. */
struct Position
{
    int index = 0;
    qreal u = 0; // 0–1 through the frame
};
Position positionAt(const Doc::Document &d, int ms);

/** One node blended towards @a b by @a u, easing each attribute by @a a's own
 *  easing map (FORMATS §§21.3–21.4). Matched children are blended too.
 *
 *  Anything that cannot be interpolated — a text body, a picture's pixels, an
 *  effect stack — is taken from @a a until the end of the segment, which is
 *  what "it snaps" means. */
Doc::Node blend(const Doc::Node &a, const Doc::Node &b, qreal u);

/** @a live on its way to @a next, @a t ms into a segment @a span ms long, with
 *  the object's **own** keys honoured (FORMATS §21.11).
 *
 *  With no keys this is `blend(live, next, t/span)` exactly. With keys the
 *  object's own attributes come from the sub-segment @a t falls in — the
 *  keyframe, each key, then the next keyframe — while anything a key does not
 *  hold still crosses the whole segment. Children with keys of their own
 *  recurse on the same clock. */
Doc::Node keyed(const Doc::Node &live, const Doc::Node &next, int t, int span);

/** True when @a n or anything inside it carries a per-object key. */
bool hasKeys(const Doc::Node &n);

/** Keyframe @a index blended u of the way towards the next one. Objects are
 *  matched by id; one that the next keyframe does not have is left alone. */
Doc::Page tween(const Doc::Document &d, int index, qreal u);

/** The times, in ms into the segment, that the frames of keyframe @a index
 *  have to be sampled at for nothing to be missed: the fps grid, plus every
 *  per-object key in the keyframe so a key never lands between two samples.
 *  Ascending, starting at 0 and inside the segment. */
QVector<int> sampleTimes(const Doc::Document &d, int index, int fps);

/** The page to draw at @a ms — the tween in Keyframe mode, the frame itself
 *  everywhere else. */
Doc::Page frameAt(const Doc::Document &d, int ms);

/** The frames the canvas paints under the live one, with the opacity to paint
 *  each at (FORMATS §21.5). Empty unless onion skinning is on in Stopframe or
 *  Keyframe mode. */
struct Ghost
{
    int index = 0;
    qreal opacity = 0;
};
QVector<Ghost> onionPlan(const Doc::Document &d);

// ------------------------------------------------------------ presentation ---

/** @a ratio as width/height — "16:9" is 1.777…. Unknown text is 16:9. */
qreal ratioValue(const QString &ratio);

/** @a r adjusted to @a ratio about its own centre, growing the short side so
 *  nothing the user framed falls outside the camera. */
QRectF snapToRatio(const QRectF &r, const QString &ratio);

/** A camera that frames the whole of @a page at the document's ratio — what a
 *  new presentation's first slide gets. */
QRectF defaultCamera(const Doc::Document &d);

/** How many steps slide @a s takes to reveal: 1 for All at once, one per
 *  top-level object for Progressive, one per visible layer for Layer by layer.
 *  Derived from the page, never stored (FORMATS §21.6). */
int revealSteps(const Doc::Document &d, const Doc::Slide &s);

/** Node ids hidden at reveal step @a step of slide @a s — what the preview and
 *  the export paint with. Step 0 shows nothing but the first group; the last
 *  step shows everything. */
QVector<int> revealHidden(const Doc::Document &d, const Doc::Slide &s, int step);

/** One moment of a presentation: where the camera is, which page is under it,
 *  and how far through a Fade we are. */
struct Shot
{
    int slide = 0;
    QRectF camera;
    int page = 0;
    qreal fade = 0;      // 0 = fully the slide, 1 = fully the next one
    int revealStep = -1; // -1 = everything visible
};

/** Total presentation length: every slide's hold plus the transition into it. */
int presentationDuration(const Doc::Document &d);
Shot shotAt(const Doc::Document &d, int ms);

/** Every shot a presentation export should render, in order, each with the ms
 *  it is held for. A Cut is one shot; a Pan or a Pan + Zoom is sampled at
 *  @a fps so the motion is in the file. */
struct Still
{
    Shot shot;
    int ms = 40;
};
QVector<Still> presentationStills(const Doc::Document &d, int fps = 25);

} // namespace Anim
