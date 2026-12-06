#pragma once

#include "Doc.h"

#include <QFont>
#include <QLineF>
#include <QPainterPath>
#include <QVector>

#include <functional>

// Text layout and text editing: docs/FORMATS.md §15.
//
// Everything here is a *function of the body*. Nothing is cached on the node
// and nothing is stored that could be derived: where a linked frame's text
// starts, whether a frame overflows, and the glyph outline are all answers
// this file computes, which is why none of them can go stale (§15.1).
//
// Two coordinate conventions, both local to the node:
//
//   · Artistic   (0,0) is the top-left of the laid-out block, as for a rect.
//   · Frame      (0,0) is the top-left of the frame, which is w × h.
//   · OnPath     the node's own `cmds` are the baseline; glyphs ride it.
//   · InShape    another object's outline, mapped in here; glyphs fill it.
//
// A flat character index runs over the whole body with paragraphs joined by
// '\n'. The caret, the selection and every range edit are expressed in it,
// rather than threading a (paragraph, run, offset) triple through every call.
namespace TextLayout {

/** The family an unnamed CharFmt resolves to — the platform's general UI face.
 *  A saved file always names a family, so this only ever applies to text being
 *  created now. */
QString defaultFamily();

/** Em size in document pixels. Point sizes are 1/72 inch and the document is
 *  1/96, so this is a conversion and not a copy. */
qreal emPixels(const Doc::CharFmt &f);

/** The font the layout and the outline both use. Its pixel size is
 *  oversampled (§15.6) — divide every coordinate it produces by
 *  oversample() to get document pixels. */
QFont shapingFont(const Doc::CharFmt &f);
int oversample();

/** A run of characters sharing a format, already placed. One per character
 *  when the text rides a path, since each one has its own angle. */
struct Segment
{
    QString text;
    Doc::CharFmt fmt;
    int start = 0;    // flat story index of text[0]
    QPointF pos;      // baseline origin, document pixels, local space
    qreal angle = 0;  // degrees clockwise; non-zero only on a path
    /** Cumulative advances from `pos` along the baseline, size() + 1 entries.
     *  Taken from the layout's own cursor positions, so the caret lands where
     *  the glyphs actually are rather than where re-measuring thinks they are. */
    QVector<qreal> caretX;
};

struct Line
{
    int para = 0;
    int start = 0;
    int length = 0;
    QRectF rect;        // the line's box including its leading
    qreal baseline = 0; // local y of the baseline
    qreal ascent = 0;
    qreal descent = 0;
    int column = 0;
    QVector<Segment> segments;
};

struct Laid
{
    QVector<Line> lines;
    int start = 0;        // flat index this node's text begins at
    int consumed = 0;     // characters laid out in this node
    int storyLength = 0;  // the whole chain's text length
    bool overflow = false;
    qreal fitScale = 1;   // what Shrink-text had to apply to make it fit
    QRectF box;           // the laid-out extent, local space
};

/** The outline shape text flows inside, in @a n's own local space — mapped
 *  through both transforms, so it follows the container wherever it is and
 *  whatever has been done to its nodes. Empty for every other flow, for a
 *  container that has gone, and for one that could not be a container (a text
 *  object, which would be a layout that asked for itself; a group, which has
 *  no outline). A shape-text node with no container reads as a frame of its
 *  own w × h (FORMATS §15.8). */
QPainterPath container(const Doc::Node &n, const Doc::Document *d);

/** Lay @a n out. @a d is needed only by a linked continuation frame, which
 *  cannot know where its text starts without the frames before it, and by
 *  shape text, which cannot know its container. */
Laid layout(const Doc::Node &n, const Doc::Document *d = nullptr);

/** The glyph outline, so text fills, strokes, exports and converts to curves
 *  through the same code as any path. */
QPainterPath outline(const Doc::Node &n, const Doc::Document *d = nullptr);

/** Local bounds: the block for artistic text, the frame for frame text, the
 *  inked extent on a path. Never null, so an empty text object is still
 *  selectable and still shows a caret. */
QRectF bounds(const Doc::Node &n, const Doc::Document *d = nullptr);

/** The underlines and bullets, which are not glyphs. Kept apart from
 *  outline() so a caller can have one without the other; outline() unions
 *  them in. */
QPainterPath decorations(const Doc::Node &n, const Doc::Document *d = nullptr);

// ----------------------------------------------------------------- caret ---

/** The caret at flat index @a index as a segment from ascent to descent.
 *  False when the index is not in this node's share of the story. */
bool caret(const Doc::Node &n, int index, QLineF *out, const Doc::Document *d = nullptr);

/** The flat index nearest @a local — what a click means. */
int indexAt(const Doc::Node &n, QPointF local, const Doc::Document *d = nullptr);

/** Index of the line holding @a index, or -1. */
int lineOf(const Laid &l, int index);

/** The selection's shape, for painting it behind the glyphs. */
QPainterPath selectionShape(const Doc::Node &n, int from, int to,
                            const Doc::Document *d = nullptr);

// ---------------------------------------------------------------- editing ---

/** One paragraph with its formatting spread over every character. Every edit
 *  below goes through this form and rebuilds the runs afterwards, which is why
 *  none of them has to reason about run boundaries. */
struct FlatPara
{
    QString text;
    QVector<Doc::CharFmt> fmt; // one per character
    Doc::ParaFmt para;
};

QVector<FlatPara> flatten(const Doc::TextBody &b);
void unflatten(const QVector<FlatPara> &flat, Doc::TextBody *b);

/** The format a character typed at @a index inherits: the one before it,
 *  falling back to the one after. */
Doc::CharFmt formatAt(const Doc::TextBody &b, int index);
Doc::ParaFmt paraFormatAt(const Doc::TextBody &b, int index);

void insert(Doc::TextBody *b, int index, const QString &text,
            const Doc::CharFmt *fmt = nullptr);
/** Erase [from, to). Paragraphs that merge keep the first one's formatting. */
void erase(Doc::TextBody *b, int from, int to);

/** Apply to every character in [from, to) — or, when the range is empty, to
 *  the whole body, which is what a context-toolbar click on a selected text
 *  object means. */
void applyChar(Doc::TextBody *b, int from, int to,
               const std::function<void(Doc::CharFmt &)> &fn);
/** Apply to every paragraph [from, to) touches, or to all of them when the
 *  range is empty. */
void applyPara(Doc::TextBody *b, int from, int to,
               const std::function<void(Doc::ParaFmt &)> &fn);

/** Merge adjacent runs of equal format, drop empty runs, guarantee one
 *  paragraph with one run. Every edit above ends with this. */
void normalise(Doc::TextBody *b);

/** Where index @a i sits: paragraph and offset within it. */
struct Loc
{
    int para = 0;
    int offset = 0;
};
Loc locate(const Doc::TextBody &b, int index);
int flatIndex(const Doc::TextBody &b, int para, int offset);

// -------------------------------------------------------------- the chain ---

/** The head of @a n's linked story — the frame whose `prev` is 0 — or @a n
 *  itself. Returns 0 when the chain is broken or cyclic. */
int storyHead(const Doc::Document &d, int id);

/** Every frame of the story from the head, in flow order. */
QVector<int> storyChain(const Doc::Document &d, int id);

} // namespace TextLayout
