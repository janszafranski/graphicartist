#include "TextLayout.h"

#include "OpenType.h"
#include "geom/Geom.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QTextLayout>
#include <QTextOption>
#include <QtMath>

#include <algorithm>
#include <limits>

using namespace Doc;

namespace TextLayout {

namespace {

/** The em is quantised to whole *oversampled* pixels, because QFont's pixel
 *  size is an integer and its point size is resolved against a device DPI we
 *  do not control. Shaping at four times the size and dividing the result
 *  takes that quantisation down to a quarter of a document pixel at any size,
 *  which is 1/384 inch (FORMATS §15.6). */
constexpr int kOS = 4;

/** A wrap width that nothing reaches, for text that does not wrap. */
constexpr qreal kNoWrap = 1.0e7;

/** Superscript and subscript are drawn rather than asked of the font: no
 *  general-purpose family has real superior figures for every glyph. */
constexpr qreal kScriptSize = 0.62;
constexpr qreal kSuperRise = 0.34; // ems above the baseline
constexpr qreal kSubDrop = 0.17;

qreal alignFactor(ParaFmt::Align a)
{
    switch (a) {
    case ParaFmt::Centre:
        return 0.5;
    case ParaFmt::Right:
        return 1.0;
    case ParaFmt::Left:
    case ParaFmt::Justify:
        break;
    }
    return 0.0;
}

/** Baseline shift for a script run, in oversampled pixels. */
qreal scriptShift(const CharFmt &f)
{
    const qreal em = emPixels(f) * kOS;
    switch (f.script) {
    case CharFmt::Super:
        return -em * kSuperRise;
    case CharFmt::Sub:
        return em * kSubDrop;
    case CharFmt::Baseline:
        break;
    }
    return 0;
}

/** Group a paragraph's per-character formats into the format ranges
 *  QTextLayout wants. */
QList<QTextLayout::FormatRange> formatRanges(const QVector<CharFmt> &fmts)
{
    QList<QTextLayout::FormatRange> out;
    int i = 0;
    while (i < fmts.size()) {
        int j = i + 1;
        while (j < fmts.size() && fmts.at(j) == fmts.at(i))
            ++j;
        QTextLayout::FormatRange r;
        r.start = i;
        r.length = j - i;
        r.format.setFont(shapingFont(fmts.at(i)));
        out.push_back(r);
        i = j;
    }
    return out;
}

struct Loc2
{
    int para = 0;
    int offset = 0;
};

Loc2 locateFlat(const QVector<FlatPara> &flat, int index)
{
    int i = qMax(0, index);
    for (int p = 0; p < flat.size(); ++p) {
        const int len = flat.at(p).text.size();
        if (i <= len)
            return Loc2{p, i};
        i -= len + 1; // the newline
    }
    const int last = qMax(0, flat.size() - 1);
    return Loc2{last, flat.isEmpty() ? 0 : int(flat.at(last).text.size())};
}

int flatIndexOf(const QVector<FlatPara> &flat, int para, int offset)
{
    int n = 0;
    for (int p = 0; p < para && p < flat.size(); ++p)
        n += flat.at(p).text.size() + 1;
    return n + offset;
}

int totalLength(const QVector<FlatPara> &flat)
{
    int n = flat.isEmpty() ? 0 : flat.size() - 1;
    for (const FlatPara &p : flat)
        n += p.text.size();
    return n;
}

/** Scale every character's size by @a s — how Shrink-to-fit is applied. */
QVector<FlatPara> scaled(const QVector<FlatPara> &flat, qreal s)
{
    if (qFuzzyCompare(s, 1.0))
        return flat;
    // Leading is a percentage of the line's own height, so it needs no scaling
    // and the block shrinks in proportion.
    QVector<FlatPara> out = flat;
    for (FlatPara &p : out) {
        for (CharFmt &f : p.fmt)
            f.size = qMax(0.5, f.size * s);
    }
    return out;
}

/** The characters of one line, cut into segments at format boundaries, with
 *  their cursor positions taken from the layout itself. */
void emitSegments(Line *out, const QTextLine &line, const FlatPara &fp, int paraOffset,
                  int flatStart, qreal xOff, qreal baseline)
{
    const int from = line.textStart();
    const int len = line.textLength();
    int i = from;
    while (i < from + len) {
        const int fi = paraOffset + i;
        if (fi >= fp.fmt.size())
            break;
        const CharFmt &fmt = fp.fmt.at(fi);
        int j = i + 1;
        while (j < from + len && paraOffset + j < fp.fmt.size()
               && fp.fmt.at(paraOffset + j) == fmt)
            ++j;

        Segment s;
        s.fmt = fmt;
        s.text = fp.text.mid(paraOffset + i, j - i);
        s.start = flatStart + i;
        const qreal x0 = line.cursorToX(i);
        s.pos = QPointF(xOff + x0, baseline + scriptShift(fmt));
        s.caretX.reserve(j - i + 1);
        for (int k = i; k <= j; ++k)
            s.caretX.push_back(line.cursorToX(k) - x0);
        out->segments.push_back(s);
        i = j;
    }
}

/** Qt justifies only when it is asked to lay out with Qt::AlignJustify, which
 *  needs the alignment set before the line is broken. Rather than give up the
 *  deterministic left-aligned layout everything else here depends on, the slack
 *  is handed out between words: each word after the first moves right by its
 *  share. That means one segment per word on a justified line. */
void justifyLine(Line *line, qreal slack)
{
    if (slack <= 0 || line->segments.isEmpty())
        return;

    // Cut the line into words first. The gaps are the spaces *between* words,
    // so a line that wraps after a space — which is most of them — does not
    // spend a share of the slack shifting nothing.
    QVector<Segment> words;
    for (const Segment &s : line->segments) {
        int from = 0;
        while (from < s.text.size()) {
            int to = from;
            while (to < s.text.size() && !s.text.at(to).isSpace())
                ++to;
            while (to < s.text.size() && s.text.at(to).isSpace())
                ++to; // the trailing spaces belong to the word they follow
            Segment w;
            w.fmt = s.fmt;
            w.text = s.text.mid(from, to - from);
            w.start = s.start + from;
            w.angle = s.angle;
            w.pos = QPointF(s.pos.x() + s.caretX.at(from), s.pos.y());
            for (int k = from; k <= to; ++k)
                w.caretX.push_back(s.caretX.at(k) - s.caretX.at(from));
            words.push_back(w);
            from = to;
        }
    }
    if (words.size() < 2)
        return; // one word cannot be justified, only aligned

    const qreal extra = slack / (words.size() - 1);
    for (int i = 1; i < words.size(); ++i)
        words[i].pos.rx() += extra * i;
    line->segments = words;
}

/** A horizontal run of the inside of a shape, oversampled. */
struct Span
{
    qreal a = 0;
    qreal b = 0;
    qreal width() const { return b - a; }
};

/** One edge crossing a scanline, with which way it was going. */
struct Cross
{
    qreal x = 0;
    int dir = 0;
};

/** The spans of the inside of @a polys at height @a y — the x ranges a
 *  horizontal line at that height spends inside the shape.
 *
 *  A scanline rather than QPainterPath::intersected(): the answer wanted here
 *  is "what is inside at this height", and the bounding rectangle of an
 *  intersection cannot say that for anything concave. Crossings are counted
 *  half-open in y, so a vertex shared by two edges counts once and a span does
 *  not double up where two subpaths meet. */
QVector<Span> spansAt(const QVector<QPolygonF> &polys, bool evenOdd, qreal y)
{
    QVector<Cross> xs;
    for (const QPolygonF &poly : polys) {
        const int n = poly.size();
        for (int i = 0; i < n; ++i) {
            const QPointF p = poly.at(i);
            const QPointF q = poly.at((i + 1) % n);
            if (qFuzzyCompare(p.y() + 1, q.y() + 1))
                continue; // a horizontal edge crosses nothing
            if (y < qMin(p.y(), q.y()) || y >= qMax(p.y(), q.y()))
                continue;
            const qreal t = (y - p.y()) / (q.y() - p.y());
            xs.push_back(Cross{p.x() + t * (q.x() - p.x()), q.y() > p.y() ? 1 : -1});
        }
    }
    std::sort(xs.begin(), xs.end(), [](const Cross &a, const Cross &b) { return a.x < b.x; });

    QVector<Span> out;
    int wind = 0;
    for (int i = 0; i + 1 < xs.size(); ++i) {
        wind += evenOdd ? 1 : xs.at(i).dir;
        const bool inside = evenOdd ? (wind % 2 != 0) : (wind != 0);
        if (!inside)
            continue;
        const Span s{xs.at(i).x, xs.at(i + 1).x};
        // Spans that meet — the usual case where two subpaths share an edge —
        // are one span, not two the text would be laid out in separately.
        if (!out.isEmpty() && s.a - out.last().b < 0.5)
            out.last().b = qMax(out.last().b, s.b);
        else if (s.width() > 0)
            out.push_back(s);
    }
    return out;
}

/** The runs both @a a and @a b are inside. Both are sorted and disjoint. */
QVector<Span> intersectSpans(const QVector<Span> &a, const QVector<Span> &b)
{
    QVector<Span> out;
    int i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const qreal lo = qMax(a.at(i).a, b.at(j).a);
        const qreal hi = qMin(a.at(i).b, b.at(j).b);
        if (hi > lo)
            out.push_back(Span{lo, hi});
        if (a.at(i).b < b.at(j).b)
            ++i;
        else
            ++j;
    }
    return out;
}

struct Box
{
    qreal wrapWidth = kNoWrap; // oversampled
    qreal colTop = 0;
    qreal colBottom = kNoWrap;
    int columns = 1;
    qreal columnStride = 0; // x step between columns
    qreal left = 0;
    bool wrapping = false;

    // Shape text: the container in this node's own local space, flattened once
    // (FORMATS §15.8). `wrapWidth` is then the widest a line could ever be and
    // every line's real measure comes from the shape at its own height.
    bool inShape = false;
    QVector<QPolygonF> polys;
    bool evenOdd = false;
    qreal inset = 0;
};

/** The widest run of the container a line of height @a h starting at @a y fits
 *  across, inset on both sides. False when there is no usable one — which is
 *  not a failure but the reason text pours into a triangle rather than
 *  stopping at its first narrow band.
 *
 *  The band is measured at rows two document pixels apart and the spans
 *  intersected, so what comes back is a run the *whole* line sits inside. That
 *  is deliberately conservative: a measure that fitted only the baseline would
 *  put ascenders and descenders outside the outline. */
bool bandAt(const Box &box, qreal y, qreal h, qreal minWidth, Span *out)
{
    const int rows = qBound(3, int(h / (2 * kOS)) + 1, 9);
    QVector<Span> spans;
    for (int r = 0; r < rows; ++r) {
        const qreal at = y + h * r / qreal(rows - 1);
        const QVector<Span> here =
                spansAt(box.polys, box.evenOdd, qBound(y + 0.01, at, y + h - 0.01));
        spans = r == 0 ? here : intersectSpans(spans, here);
        if (spans.isEmpty())
            return false;
    }
    bool found = false;
    for (const Span &s : spans) {
        const Span in{s.a + box.inset, s.b - box.inset};
        if (in.width() < minWidth || (found && in.width() <= out->width()))
            continue;
        *out = in;
        found = true;
    }
    return found;
}

Box boxFor(const Node &n, const QPainterPath &container)
{
    Box b;
    const TextBody &t = n.text;
    if (t.flow == TextBody::InShape && !container.isEmpty()) {
        const QPainterPath s = Geom::scale(kOS, kOS).map(container);
        b.polys = s.toSubpathPolygons();
        b.evenOdd = s.fillRule() == Qt::OddEvenFill;
        const QRectF r = s.boundingRect();
        b.inset = qMax(0.0, t.inset) * kOS;
        b.left = r.left();
        b.wrapWidth = qMax(1.0, r.width());
        b.colTop = r.top();
        b.colBottom = r.bottom();
        b.wrapping = true;
        b.inShape = !b.polys.isEmpty();
        if (b.inShape)
            return b;
    }
    if (t.flow != TextBody::Frame && t.flow != TextBody::InShape)
        return b;
    // A shape-text node whose container has gone reads as a frame of its own
    // w × h, which is the box the container was measured into when the text
    // was poured in. Nothing disappears and nothing has to be repaired.
    const qreal inset = t.inset * kOS;
    const qreal gutter = qMax(0.0, t.gutter) * kOS;
    const int cols = qBound(1, t.columns, 20);
    const qreal innerW = qMax(1.0, n.w * kOS - 2 * inset);
    const qreal colW = qMax(1.0, (innerW - (cols - 1) * gutter) / cols);
    b.wrapWidth = colW;
    b.columns = cols;
    b.columnStride = colW + gutter;
    b.left = inset;
    b.colTop = inset;
    b.colBottom = qMax(inset + 1.0, n.h * kOS - inset);
    b.wrapping = true;
    return b;
}

/** The tallest line @a fp could produce, oversampled: the height of its
 *  largest font. A shape's spans are measured over a band this tall, so the
 *  measure has to be an upper bound rather than the height of the line that
 *  came back — which is not known until after the line has been broken to a
 *  width this decides. */
qreal paraBandHeight(const FlatPara &fp)
{
    qreal h = 0;
    CharFmt last;
    bool first = true;
    for (const CharFmt &f : fp.fmt) {
        if (!first && f == last)
            continue;
        h = qMax(h, QFontMetricsF(shapingFont(f)).height());
        last = f;
        first = false;
    }
    return h > 0 ? h : QFontMetricsF(shapingFont(CharFmt())).height();
}

/** Artistic, frame and shape text. Everything is in oversampled pixels until
 *  the divide at the end. */
Laid layoutLinear(const QVector<FlatPara> &flat, const Node &n, int start,
                  const QPainterPath &container = QPainterPath())
{
    Laid out;
    out.start = start;
    out.storyLength = totalLength(flat);

    const Box box = boxFor(n, container);
    const Loc2 begin = locateFlat(flat, start);

    qreal y = box.colTop;
    int column = 0;
    bool stop = false;
    int consumedEnd = start; // flat index one past the last character laid out

    for (int pi = begin.para; pi < flat.size() && !stop; ++pi) {
        const FlatPara &fp = flat.at(pi);
        const int paraOffset = pi == begin.para ? begin.offset : 0;
        const int paraFlat = flatIndexOf(flat, pi, paraOffset);
        const qreal indent = fp.para.indent * kOS;
        const qreal leading = qBound(50.0, fp.para.leading, 400.0) / 100.0;
        // Shape text only: how tall a band each of this paragraph's lines
        // needs, and the narrowest one worth trying to set a word in.
        const qreal bandH = box.inShape ? paraBandHeight(fp) * leading : 0;
        const qreal minBand = box.inShape ? bandH * 0.9 : 0;

        y += fp.para.spaceBefore * kOS;

        QTextLayout tl(fp.text.mid(paraOffset));
        if (!fp.fmt.isEmpty())
            tl.setFont(shapingFont(fp.fmt.at(qMin(paraOffset, fp.fmt.size() - 1))));
        tl.setFormats(formatRanges(fp.fmt.mid(paraOffset)));
        QTextOption opt;
        // Deliberately always left: the alignment offset is applied below
        // against a width this function chooses, so artistic text (which has
        // no wrap width to align inside) and frame text share one code path.
        opt.setAlignment(Qt::AlignLeft);
        opt.setWrapMode(box.wrapping ? QTextOption::WrapAtWordBoundaryOrAnywhere
                                     : QTextOption::NoWrap);
        tl.setTextOption(opt);

        tl.beginLayout();
        while (true) {
            QTextLine line = tl.createLine();
            if (!line.isValid())
                break;

            // Where this line goes and how wide it is. In a box that is the
            // column; in a shape it is whatever the outline leaves at this
            // height, found by dropping down the shape until a band of the
            // paragraph's own line height fits across it. Skipping a band is
            // what pours text into a triangle instead of stopping at its
            // first narrow row.
            qreal lineLeft = box.left + column * box.columnStride;
            qreal lineWidth = box.wrapWidth;
            bool noRoom = false;
            if (box.inShape) {
                Span band;
                while (!bandAt(box, y, bandH, minBand, &band)) {
                    y += qMax(1.0, bandH * 0.25);
                    if (y + bandH > box.colBottom + 0.01) {
                        noRoom = true;
                        break;
                    }
                }
                if (!noRoom) {
                    lineLeft = band.a;
                    lineWidth = band.width();
                }
            }

            line.setLineWidth(qMax(1.0, lineWidth - indent));
            line.setPosition(QPointF(0, 0)); // positions are ours, not Qt's
            const qreal lh = line.height() * leading;

            bool forced = false;
            if (noRoom || (box.wrapping && y + lh > box.colBottom + 0.01)) {
                if (column + 1 < box.columns) {
                    ++column;
                    y = box.colTop;
                } else if (out.lines.isEmpty()) {
                    // A frame too short for even one line still shows that
                    // line, overhanging. Text that silently vanished would be
                    // worse — and in a linked chain a frame that consumed
                    // nothing would stall the story for every frame after it.
                    // A shape with no band wide enough anywhere shows its one
                    // line across the top of the outline for the same reason.
                    out.overflow = true;
                    forced = true;
                    if (box.inShape)
                        y = box.colTop;
                } else {
                    // The story continues in the next frame from here.
                    out.overflow = true;
                    consumedEnd = paraFlat + line.textStart();
                    stop = true;
                    break;
                }
            }

            Line L;
            L.para = pi;
            L.column = column;
            L.start = paraFlat + line.textStart();
            L.length = line.textLength();
            L.ascent = line.ascent();
            L.descent = line.descent();
            L.baseline = y + line.ascent();
            L.rect = QRectF(lineLeft + indent, y, line.naturalTextWidth(), lh);
            emitSegments(&L, line, fp, paraOffset, paraFlat, L.rect.left(), L.baseline);

            // Alignment, and justification for every line but a paragraph's
            // last — justifying the last line of a paragraph is what makes
            // justified text look broken.
            const bool lastOfPara = line.textStart() + line.textLength()
                    >= fp.text.size() - paraOffset;
            const qreal avail = box.wrapping ? lineWidth - indent : 0;
            const qreal slack = avail - line.naturalTextWidth();
            if (fp.para.align == ParaFmt::Justify && box.wrapping && !lastOfPara) {
                justifyLine(&L, slack);
                L.rect.setWidth(qMax(L.rect.width(), avail));
            } else if (box.wrapping) {
                const qreal shift = qMax(0.0, slack) * alignFactor(fp.para.align);
                if (shift > 0) {
                    L.rect.moveLeft(L.rect.left() + shift);
                    for (Segment &s : L.segments)
                        s.pos.rx() += shift;
                }
            }

            out.lines.push_back(L);
            consumedEnd = L.start + L.length;
            y += lh;
            if (forced) {
                stop = true;
                break;
            }
            if (lastOfPara)
                break;
        }
        tl.endLayout();

        if (stop)
            break;
        y += fp.para.spaceAfter * kOS;
        if (pi + 1 < flat.size())
            consumedEnd += 1; // the newline between paragraphs
    }

    // Artistic text has no wrap width, so it is aligned against its own
    // widest line — which is the only width that means anything here.
    if (!box.wrapping && !out.lines.isEmpty()) {
        qreal maxW = 0;
        for (const Line &L : out.lines)
            maxW = qMax(maxW, L.rect.width());
        for (Line &L : out.lines) {
            const int pi = qBound(0, L.para, flat.size() - 1);
            const qreal shift = (maxW - L.rect.width()) * alignFactor(flat.at(pi).para.align);
            if (shift > 0) {
                L.rect.moveLeft(L.rect.left() + shift);
                for (Segment &s : L.segments)
                    s.pos.rx() += shift;
            }
        }
    }

    // §7.29 #22: the block sits at the top, middle or bottom of its column.
    // A shape has no column and moving the block inside one would move every
    // line into a band of a different width, so it is a frame control only
    // (FORMATS §15.8).
    if (box.wrapping && !box.inShape && n.text.vAlign != TextBody::Top && !out.lines.isEmpty()) {
        for (int col = 0; col < box.columns; ++col) {
            qreal top = 0, bottom = 0;
            bool any = false;
            for (const Line &L : out.lines) {
                if (L.column != col)
                    continue;
                top = any ? qMin(top, L.rect.top()) : L.rect.top();
                bottom = any ? qMax(bottom, L.rect.bottom()) : L.rect.bottom();
                any = true;
            }
            if (!any)
                continue;
            const qreal slack = (box.colBottom - bottom) - (top - box.colTop);
            const qreal shift = n.text.vAlign == TextBody::Middle ? slack / 2 : slack;
            if (shift <= 0)
                continue;
            for (Line &L : out.lines) {
                if (L.column != col)
                    continue;
                L.rect.moveTop(L.rect.top() + shift);
                L.baseline += shift;
                for (Segment &s : L.segments)
                    s.pos.ry() += shift;
            }
        }
    }

    out.consumed = qMax(0, qMin(consumedEnd, out.storyLength) - start);

    // Down to document pixels, once, here.
    QRectF box2;
    for (Line &L : out.lines) {
        L.rect = QRectF(L.rect.topLeft() / kOS, L.rect.size() / kOS);
        L.baseline /= kOS;
        L.ascent /= kOS;
        L.descent /= kOS;
        for (Segment &s : L.segments) {
            s.pos /= kOS;
            for (qreal &x : s.caretX)
                x /= kOS;
        }
        box2 = box2.isNull() ? L.rect : box2.united(L.rect);
    }
    out.box = box2;
    return out;
}

/** Text riding the node's own path. One segment per character, because each
 *  one has its own angle. */
Laid layoutOnPath(const QVector<FlatPara> &flat, const Node &n, qreal sizeScale)
{
    Laid out;
    out.storyLength = totalLength(flat);
    out.fitScale = sizeScale;

    const QPainterPath base = [&n] {
        Node p = n;
        p.type = NodeType::Path; // ask for the baseline, not for the glyphs
        return p.path();
    }();
    const qreal pathLen = base.length();
    if (pathLen <= 0 || flat.isEmpty())
        return out;

    // Newlines cannot mean anything on a path, so the body reads as one line.
    QString text;
    QVector<CharFmt> fmts;
    for (int p = 0; p < flat.size(); ++p) {
        if (p) {
            text += QLatin1Char(' ');
            fmts.push_back(flat.at(p - 1).fmt.isEmpty() ? CharFmt() : flat.at(p - 1).fmt.last());
        }
        text += flat.at(p).text;
        fmts += flat.at(p).fmt;
    }
    if (text.isEmpty())
        return out;

    QTextLayout tl(text);
    tl.setFont(shapingFont(fmts.first()));
    tl.setFormats(formatRanges(fmts));
    QTextOption opt;
    opt.setWrapMode(QTextOption::NoWrap);
    tl.setTextOption(opt);
    tl.beginLayout();
    QTextLine line = tl.createLine();
    if (!line.isValid()) {
        tl.endLayout();
        return out;
    }
    line.setLineWidth(kNoWrap);
    line.setPosition(QPointF(0, 0));

    Line L;
    L.para = 0;
    L.start = 0;
    L.length = text.size();
    L.ascent = line.ascent() / kOS;
    L.descent = line.descent() / kOS;
    L.baseline = 0;
    const qreal start = qBound(0.0, n.text.pathStart, 1.0) * pathLen;

    for (int i = 0; i < text.size(); ++i) {
        const qreal x0 = line.cursorToX(i) / kOS;
        const qreal x1 = line.cursorToX(i + 1) / kOS;
        const qreal mid = start + (x0 + x1) / 2;
        if (mid < 0 || mid > pathLen)
            continue; // ran off the end of the path
        const qreal pct = base.percentAtLength(mid);
        const QPointF at = base.pointAtPercent(pct);
        const qreal angle = -base.angleAtPercent(pct); // Qt measures anticlockwise

        Segment s;
        s.text = text.mid(i, 1);
        s.fmt = fmts.at(qMin(i, fmts.size() - 1));
        s.start = i;
        s.angle = angle;
        const qreal half = (x1 - x0) / 2;
        const qreal rise = n.text.pathAbove ? 0 : (L.ascent + L.descent);
        // The glyph is placed by its own centre so it sits square on the curve.
        const QTransform place = Geom::mul(Geom::translate(at.x(), at.y()), Geom::rotate(angle));
        s.pos = place.map(QPointF(-half, rise));
        s.caretX = {0, x1 - x0};
        L.segments.push_back(s);
    }
    tl.endLayout();

    out.lines.push_back(L);
    out.consumed = text.size();
    out.overflow = L.segments.size() < text.size();

    QRectF b;
    for (const Segment &s : out.lines.first().segments) {
        const QRectF r(s.pos.x() - 1, s.pos.y() - L.ascent, s.caretX.last() + 2,
                       L.ascent + L.descent);
        b = b.isNull() ? r : b.united(r);
    }
    out.box = b.isNull() ? base.boundingRect() : b.united(base.boundingRect());
    return out;
}

/** True of the two flows that wrap, chain and overflow: a box and a shape. */
bool chains(const Node &n)
{
    return n.type == NodeType::Text
            && (n.text.flow == TextBody::Frame || n.text.flow == TextBody::InShape);
}

/** The chain's text, and where @a n's share of it begins. */
QVector<FlatPara> storyFlat(const Node &n, const Document *d, int *startOut)
{
    *startOut = 0;
    if (!chains(n) || n.text.prev == 0 || !d)
        return flatten(n.text);

    // Walk back to the head, then forward, laying out each predecessor to find
    // how much of the story it swallowed. Nothing stores that number (§15.1).
    QVector<int> back;
    int at = n.text.prev;
    for (int guard = 0; at && guard < 64; ++guard) {
        if (back.contains(at))
            break; // a cycle: treat this frame as its own head
        back.push_back(at);
        const Node *p = find(*d, at);
        if (!p || p->type != NodeType::Text)
            break;
        at = p->text.prev;
    }
    if (back.isEmpty())
        return flatten(n.text);
    std::reverse(back.begin(), back.end());

    const Node *head = find(*d, back.first());
    if (!head || head->type != NodeType::Text)
        return flatten(n.text);
    const QVector<FlatPara> flat = flatten(head->text);

    int start = 0;
    for (int id : back) {
        const Node *f = find(*d, id);
        if (!f || f->type != NodeType::Text)
            break;
        start += layoutLinear(flat, *f, start, container(*f, d)).consumed;
    }
    *startOut = start;
    return flat;
}

} // namespace

// ---------------------------------------------------------------- the font ---

QString defaultFamily()
{
    static const QString family =
            QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    return family;
}

qreal emPixels(const CharFmt &f)
{
    return qMax(0.5, f.size) * 96.0 / 72.0;
}

int oversample()
{
    return kOS;
}

QFont shapingFont(const CharFmt &f)
{
    QFont font(f.family.isEmpty() ? defaultFamily() : f.family);
    qreal em = emPixels(f) * kOS;
    if (f.script != CharFmt::Baseline)
        em *= kScriptSize;
    font.setPixelSize(qMax(1, qRound(em)));
    font.setBold(f.bold);
    font.setItalic(f.italic);
    // Tracking is thousandths of an em, so it has to be resolved against the
    // size rather than handed to Qt as a percentage of the glyph advance.
    if (!qFuzzyIsNull(f.tracking))
        font.setLetterSpacing(QFont::AbsoluteSpacing, em * f.tracking / 1000.0);
    font.setHintingPreference(QFont::PreferNoHinting); // we want outlines
    // §7.28 #7. This is the whole of the rendering change, and it is here
    // rather than at the painter because the layout measures with the font it
    // draws with — so a ligature narrows the line that contains it, and the
    // caret lands between the right two glyphs (§15.1).
    OpenType::apply(&font, f.features);
    return font;
}

// ----------------------------------------------------------------- layout ---

QPainterPath container(const Node &n, const Document *d)
{
    if (n.type != NodeType::Text || n.text.flow != TextBody::InShape || !d)
        return QPainterPath();
    const Node *s = find(*d, n.text.shape);
    // Not a text object — which would be a layout that asked for itself — and
    // not a group, which has no outline of its own.
    if (!s || s->id == n.id || s->type == NodeType::Text || s->type == NodeType::Group)
        return QPainterPath();

    // Into the text's own local space, through both transforms. Nothing is
    // copied and nothing is cached, which is the whole of why moving, scaling
    // or node-editing the container reflows the text (FORMATS §15.8).
    bool ok = false;
    const QTransform inv = worldTransform(*d, n.id).inverted(&ok);
    const QTransform into = ok ? Geom::mul(inv, worldTransform(*d, s->id)) : QTransform();
    return into.map(s->path());
}

Laid layout(const Node &n, const Document *d)
{
    if (n.type != NodeType::Text)
        return Laid();

    int start = 0;
    const QVector<FlatPara> flat = storyFlat(n, d, &start);

    if (n.text.flow == TextBody::OnPath) {
        qreal s = 1;
        Laid out = layoutOnPath(flat, n, s);
        if (n.text.fit != TextBody::NoFit) {
            // On a path, fitting means fitting the path's length: shrink until
            // every character is on it, or grow until it is full.
            const bool shrink = n.text.fit == TextBody::ShrinkText;
            for (int i = 0; i < 24; ++i) {
                if (shrink && !out.overflow)
                    break;
                if (!shrink && out.overflow)
                    break;
                const qreal next = s * (shrink ? 0.94 : 1.04);
                Laid attempt = layoutOnPath(scaled(flat, next), n, next);
                if (!shrink && attempt.overflow)
                    break; // the last size that fitted is the answer
                s = next;
                out = attempt;
            }
        }
        return out;
    }

    const QPainterPath shape = container(n, d);
    Laid out = layoutLinear(flat, n, start, shape);
    // Shrink to fit is a layout decision on either geometry, so a shape takes
    // it as a box does. Grow frame does not: growing a shape would be an edit
    // to somebody else's object (FORMATS §15.8).
    if (chains(n) && n.text.fit == TextBody::ShrinkText && out.overflow) {
        qreal s = 1;
        for (int i = 0; i < 30 && out.overflow; ++i) {
            s *= 0.94;
            out = layoutLinear(scaled(flat, s), n, start, shape);
            out.fitScale = s;
        }
        out.start = start;
    }
    return out;
}

QPainterPath decorations(const Node &n, const Document *d)
{
    QPainterPath deco;
    if (n.type != NodeType::Text)
        return deco;
    const Laid laid = layout(n, d);
    for (const Line &L : laid.lines) {
        for (const Segment &s : L.segments) {
            if (s.fmt.underline == CharFmt::NoUnderline || s.text.trimmed().isEmpty())
                continue;
            const qreal em = emPixels(s.fmt);
            const qreal w = s.caretX.isEmpty() ? 0 : s.caretX.last();
            const qreal thick = em * (s.fmt.underline == CharFmt::Thick ? 0.11 : 0.055);
            const qreal drop = em * 0.14;
            QPainterPath r;
            r.addRect(QRectF(0, drop, w, thick));
            if (s.fmt.underline == CharFmt::Double)
                r.addRect(QRectF(0, drop + thick * 2.2, w, thick));
            const QTransform place =
                    Geom::mul(Geom::translate(s.pos.x(), s.pos.y()), Geom::rotate(s.angle));
            deco.addPath(place.map(r));
        }
        // A bullet is drawn, not typed: it is not part of the text, so it
        // cannot be selected or deleted by accident.
        if (L.segments.isEmpty())
            continue;
        const ParaFmt::Bullet b = paraFormatAt(n.text, L.start).bullet;
        const bool firstOfPara = L.start == 0 || L.start == flatIndex(n.text, L.para, 0);
        if (b == ParaFmt::NoBullet || !firstOfPara)
            continue;
        const qreal em = emPixels(L.segments.first().fmt);
        const qreal r = em * 0.14;
        const QPointF c(L.rect.left() - em * 0.55, L.baseline - em * 0.28);
        QPainterPath bullet;
        switch (b) {
        case ParaFmt::Disc:
            bullet.addEllipse(c, r, r);
            break;
        case ParaFmt::Circle:
            bullet.addEllipse(c, r, r);
            bullet.addEllipse(c, r * 0.55, r * 0.55);
            break;
        case ParaFmt::Square:
            bullet.addRect(QRectF(c.x() - r, c.y() - r, r * 2, r * 2));
            break;
        case ParaFmt::Number:
        case ParaFmt::NoBullet:
            break;
        }
        deco.addPath(bullet);
    }
    return deco;
}

QPainterPath outline(const Node &n, const Document *d)
{
    QPainterPath path;
    if (n.type != NodeType::Text)
        return path;
    const Laid laid = layout(n, d);
    for (const Line &L : laid.lines) {
        for (const Segment &s : L.segments) {
            if (s.text.isEmpty())
                continue;
            QPainterPath glyphs;
            // The font is oversampled, so the glyphs come out kOS times too
            // big and are scaled back on the way into local space.
            glyphs.addText(0, 0, shapingFont(s.fmt), s.text);
            if (glyphs.isEmpty())
                continue;
            const QTransform place =
                    Geom::mul(Geom::mul(Geom::translate(s.pos.x(), s.pos.y()),
                                        Geom::rotate(s.angle)),
                              Geom::scale(1.0 / kOS, 1.0 / kOS));
            path.addPath(place.map(glyphs));
        }
    }
    path.addPath(decorations(n, d));
    path.setFillRule(Qt::WindingFill); // a glyph's counters are wound, not even-odd
    return path;
}

QRectF bounds(const Node &n, const Document *d)
{
    if (n.type != NodeType::Text)
        return QRectF();
    // Shape text is measured by its ink, like artistic text, so the container
    // stays grabbable everywhere the words are not. With no container to read
    // it is the frame it degrades to: its own w × h (FORMATS §15.8), which is
    // also the answer `Node::localBounds()` gets, since that has no document
    // to resolve one with.
    const QPainterPath shape = container(n, d);
    if (n.text.flow == TextBody::Frame
        || (n.text.flow == TextBody::InShape && shape.isEmpty()))
        return QRectF(0, 0, qMax(1.0, n.w), qMax(1.0, n.h)); // the frame is the object

    const Laid laid = layout(n, d);
    if (!laid.box.isNull())
        return laid.box;
    // Shape text with nothing typed in it yet is the container's box, so the
    // object is where the shape is rather than at the node's own origin.
    if (!shape.boundingRect().isNull())
        return shape.boundingRect();
    // Empty text still needs a box: one em square, so it can be clicked and
    // so the caret has somewhere to stand.
    const CharFmt f = formatAt(n.text, 0);
    const qreal em = emPixels(f);
    return QRectF(0, 0, em * 0.6, em * 1.2);
}

// ------------------------------------------------------------------ caret ---

int lineOf(const Laid &l, int index)
{
    for (int i = 0; i < l.lines.size(); ++i) {
        const Line &L = l.lines.at(i);
        if (index >= L.start && index <= L.start + L.length)
            return i;
    }
    return l.lines.isEmpty() ? -1 : (index < l.lines.first().start ? 0 : l.lines.size() - 1);
}

namespace {

/** The caret's x on a line, and the segment it came from. */
bool caretOnLine(const Line &L, int index, QPointF *at, qreal *angle)
{
    for (const Segment &s : L.segments) {
        const int off = index - s.start;
        if (off < 0 || off >= s.caretX.size())
            continue;
        const QTransform place =
                Geom::mul(Geom::translate(s.pos.x(), s.pos.y()), Geom::rotate(s.angle));
        *at = place.map(QPointF(s.caretX.at(off), 0));
        *angle = s.angle;
        return true;
    }
    if (L.segments.isEmpty()) {
        *at = QPointF(L.rect.left(), L.baseline);
        *angle = 0;
        return true;
    }
    // Past the last character of the line.
    const Segment &s = L.segments.last();
    const QTransform place =
            Geom::mul(Geom::translate(s.pos.x(), s.pos.y()), Geom::rotate(s.angle));
    *at = place.map(QPointF(s.caretX.isEmpty() ? 0 : s.caretX.last(), 0));
    *angle = s.angle;
    return true;
}

} // namespace

bool caret(const Node &n, int index, QLineF *out, const Document *d)
{
    if (n.type != NodeType::Text)
        return false;
    const Laid laid = layout(n, d);
    if (laid.lines.isEmpty()) {
        const QRectF b = bounds(n, d);
        *out = QLineF(b.left(), b.top(), b.left(), b.bottom());
        return index == 0;
    }
    const int li = lineOf(laid, index);
    if (li < 0)
        return false;
    const Line &L = laid.lines.at(li);
    QPointF at;
    qreal angle = 0;
    if (!caretOnLine(L, index, &at, &angle))
        return false;
    const qreal up = qMax(L.ascent, 1.0);
    const qreal down = qMax(L.descent, 1.0);
    const QTransform rot = Geom::rotate(angle);
    *out = QLineF(at + rot.map(QPointF(0, -up)), at + rot.map(QPointF(0, down)));
    return true;
}

int indexAt(const Node &n, QPointF local, const Document *d)
{
    if (n.type != NodeType::Text)
        return 0;
    const Laid laid = layout(n, d);
    if (laid.lines.isEmpty())
        return laid.start;

    // The nearest line vertically, then the nearest cursor position in it.
    int best = 0;
    qreal bestDy = std::numeric_limits<qreal>::max();
    for (int i = 0; i < laid.lines.size(); ++i) {
        const QRectF r = laid.lines.at(i).rect;
        const qreal dy = local.y() < r.top() ? r.top() - local.y()
                                            : (local.y() > r.bottom() ? local.y() - r.bottom() : 0);
        if (dy < bestDy) {
            bestDy = dy;
            best = i;
        }
    }
    const Line &L = laid.lines.at(best);
    int index = L.start;
    qreal bestDx = std::numeric_limits<qreal>::max();
    for (const Segment &s : L.segments) {
        const QTransform place =
                Geom::mul(Geom::translate(s.pos.x(), s.pos.y()), Geom::rotate(s.angle));
        for (int k = 0; k < s.caretX.size(); ++k) {
            const QPointF at = place.map(QPointF(s.caretX.at(k), 0));
            const qreal dx = QLineF(at, local).length();
            if (dx < bestDx) {
                bestDx = dx;
                index = s.start + k;
            }
        }
    }
    return index;
}

QPainterPath selectionShape(const Node &n, int from, int to, const Document *d)
{
    QPainterPath out;
    if (n.type != NodeType::Text || from == to)
        return out;
    const int lo = qMin(from, to), hi = qMax(from, to);
    const Laid laid = layout(n, d);
    for (const Line &L : laid.lines) {
        for (const Segment &s : L.segments) {
            const int a = qMax(lo, s.start);
            const int b = qMin(hi, s.start + s.caretX.size() - 1);
            if (b <= a)
                continue;
            const qreal x0 = s.caretX.at(a - s.start);
            const qreal x1 = s.caretX.at(b - s.start);
            QPainterPath r;
            r.addRect(QRectF(x0, -qMax(L.ascent, 1.0), x1 - x0, qMax(L.ascent + L.descent, 2.0)));
            const QTransform place =
                    Geom::mul(Geom::translate(s.pos.x(), s.pos.y()), Geom::rotate(s.angle));
            out.addPath(place.map(r));
        }
    }
    return out;
}

// ---------------------------------------------------------------- editing ---

QVector<FlatPara> flatten(const TextBody &b)
{
    QVector<FlatPara> out;
    out.reserve(b.paras.size());
    for (const TextPara &p : b.paras) {
        FlatPara f;
        f.para = p.fmt;
        for (const TextRun &r : p.runs) {
            f.text += r.text;
            for (int i = 0; i < r.text.size(); ++i)
                f.fmt.push_back(r.fmt);
        }
        out.push_back(f);
    }
    if (out.isEmpty())
        out.push_back(FlatPara());
    return out;
}

void unflatten(const QVector<FlatPara> &flat, TextBody *b)
{
    b->paras.clear();
    for (const FlatPara &f : flat) {
        TextPara p;
        p.fmt = f.para;
        int i = 0;
        while (i < f.text.size()) {
            int j = i + 1;
            while (j < f.text.size() && j < f.fmt.size() && f.fmt.at(j) == f.fmt.at(i))
                ++j;
            p.runs.push_back(TextRun{f.text.mid(i, j - i),
                                     f.fmt.isEmpty() ? CharFmt() : f.fmt.at(qMin(i, f.fmt.size() - 1))});
            i = j;
        }
        if (p.runs.isEmpty()) {
            // An empty paragraph still needs a format, or the next character
            // typed into it would have nothing to inherit.
            p.runs.push_back(TextRun{QString(), f.fmt.isEmpty() ? CharFmt() : f.fmt.first()});
        }
        b->paras.push_back(p);
    }
    if (b->paras.isEmpty())
        b->paras.push_back(TextPara{{TextRun{}}, ParaFmt()});
}

Loc locate(const TextBody &b, int index)
{
    const Loc2 l = locateFlat(flatten(b), index);
    return Loc{l.para, l.offset};
}

int flatIndex(const TextBody &b, int para, int offset)
{
    int n = 0;
    for (int p = 0; p < para && p < b.paras.size(); ++p)
        n += b.paras.at(p).length() + 1;
    return n + offset;
}

CharFmt formatAt(const TextBody &b, int index)
{
    const QVector<FlatPara> flat = flatten(b);
    const Loc2 l = locateFlat(flat, index);
    const FlatPara &p = flat.at(qBound(0, l.para, flat.size() - 1));
    if (p.fmt.isEmpty())
        return b.paras.isEmpty() || b.paras.first().runs.isEmpty() ? CharFmt()
                                                                   : b.paras.first().runs.first().fmt;
    return p.fmt.at(qBound(0, l.offset > 0 ? l.offset - 1 : 0, p.fmt.size() - 1));
}

ParaFmt paraFormatAt(const TextBody &b, int index)
{
    const QVector<FlatPara> flat = flatten(b);
    const Loc2 l = locateFlat(flat, index);
    return flat.at(qBound(0, l.para, flat.size() - 1)).para;
}

void insert(TextBody *b, int index, const QString &text, const CharFmt *fmt)
{
    if (text.isEmpty())
        return;
    QVector<FlatPara> flat = flatten(*b);
    const Loc2 at = locateFlat(flat, index);
    const CharFmt use = fmt ? *fmt : formatAt(*b, index);

    const QStringList chunks = text.split(QLatin1Char('\n'));
    FlatPara &host = flat[at.para];
    const QString tail = host.text.mid(at.offset);
    const QVector<CharFmt> tailFmt = host.fmt.mid(at.offset);
    host.text.truncate(at.offset);
    host.fmt.resize(at.offset);

    const auto append = [&use](FlatPara *p, const QString &s) {
        p->text += s;
        for (int i = 0; i < s.size(); ++i)
            p->fmt.push_back(use);
    };

    append(&host, chunks.first());
    int insertAt = at.para;
    for (int c = 1; c < chunks.size(); ++c) {
        FlatPara np;
        np.para = host.para; // a new paragraph inherits the one it was split off
        append(&np, chunks.at(c));
        flat.insert(++insertAt, np);
    }
    FlatPara &last = flat[insertAt];
    last.text += tail;
    last.fmt += tailFmt;

    unflatten(flat, b);
    normalise(b);
}

void erase(TextBody *b, int from, int to)
{
    const int lo = qMax(0, qMin(from, to));
    const int hi = qMin(b->length(), qMax(from, to));
    if (hi <= lo)
        return;
    QVector<FlatPara> flat = flatten(*b);
    const Loc2 a = locateFlat(flat, lo);
    const Loc2 z = locateFlat(flat, hi);

    if (a.para == z.para) {
        FlatPara &p = flat[a.para];
        p.text.remove(a.offset, z.offset - a.offset);
        p.fmt.remove(a.offset, z.offset - a.offset);
    } else {
        FlatPara &p = flat[a.para];
        p.text.truncate(a.offset);
        p.fmt.resize(a.offset);
        const FlatPara &end = flat.at(z.para);
        p.text += end.text.mid(z.offset);
        p.fmt += end.fmt.mid(z.offset);
        // The merged paragraph keeps the first one's formatting, which is what
        // backspacing at the start of a paragraph is understood to mean.
        flat.remove(a.para + 1, z.para - a.para);
    }
    unflatten(flat, b);
    normalise(b);
}

void applyChar(TextBody *b, int from, int to, const std::function<void(CharFmt &)> &fn)
{
    QVector<FlatPara> flat = flatten(*b);
    const bool all = from == to;
    const int lo = all ? 0 : qMin(from, to);
    const int hi = all ? b->length() : qMax(from, to);
    const Loc2 a = locateFlat(flat, lo);
    const Loc2 z = locateFlat(flat, hi);
    // An empty paragraph has no characters to carry a format, so its format
    // lives on its single empty run. Those are collected here and written back
    // after the flat form has been folded up again.
    QVector<CharFmt> empties(flat.size());
    QVector<bool> touched(flat.size(), false);

    for (int p = a.para; p <= z.para && p < flat.size(); ++p) {
        FlatPara &fp = flat[p];
        const int s = p == a.para ? a.offset : 0;
        const int e = p == z.para ? z.offset : fp.fmt.size();
        for (int i = s; i < e && i < fp.fmt.size(); ++i)
            fn(fp.fmt[i]);
        if (fp.text.isEmpty() && p < b->paras.size() && !b->paras.at(p).runs.isEmpty()) {
            CharFmt f = b->paras.at(p).runs.first().fmt;
            fn(f);
            empties[p] = f;
            touched[p] = true;
        }
    }
    unflatten(flat, b);
    for (int p = 0; p < b->paras.size() && p < touched.size(); ++p) {
        if (touched.at(p) && !b->paras.at(p).runs.isEmpty())
            b->paras[p].runs[0].fmt = empties.at(p);
    }
    normalise(b);
}

void applyPara(TextBody *b, int from, int to, const std::function<void(ParaFmt &)> &fn)
{
    const bool all = from == to;
    const int lo = all ? 0 : qMin(from, to);
    const int hi = all ? b->length() : qMax(from, to);
    const Loc a = locate(*b, lo);
    const Loc z = locate(*b, hi);
    for (int p = a.para; p <= z.para && p < b->paras.size(); ++p)
        fn(b->paras[p].fmt);
}

void normalise(TextBody *b)
{
    if (b->paras.isEmpty())
        b->paras.push_back(TextPara{{TextRun{}}, ParaFmt()});
    for (TextPara &p : b->paras) {
        QVector<TextRun> out;
        for (const TextRun &r : p.runs) {
            if (r.text.isEmpty())
                continue;
            if (!out.isEmpty() && out.last().fmt == r.fmt)
                out.last().text += r.text;
            else
                out.push_back(r);
        }
        if (out.isEmpty()) {
            // Keep one empty run so the paragraph still has a format.
            out.push_back(TextRun{QString(),
                                  p.runs.isEmpty() ? CharFmt() : p.runs.first().fmt});
        }
        p.runs = out;
    }
}

// -------------------------------------------------------------- the chain ---

int storyHead(const Document &d, int id)
{
    const Node *n = find(d, id);
    if (!n || n->type != NodeType::Text)
        return 0;
    QVector<int> seen{id};
    int at = n->text.prev;
    while (at) {
        if (seen.contains(at))
            return 0; // cyclic
        seen.push_back(at);
        const Node *p = find(d, at);
        if (!p || p->type != NodeType::Text)
            return 0;
        if (p->text.prev == 0)
            return at;
        at = p->text.prev;
    }
    return seen.first();
}

QVector<int> storyChain(const Document &d, int id)
{
    QVector<int> out;
    int at = storyHead(d, id);
    if (!at)
        at = id;
    while (at) {
        if (out.contains(at))
            break;
        out.push_back(at);
        const Node *n = find(d, at);
        if (!n || n->type != NodeType::Text)
            break;
        at = n->text.next;
    }
    return out;
}

} // namespace TextLayout
