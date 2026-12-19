#include "Doubles.h"

#include <QPainterPathStroker>

using namespace Doc;

namespace Doubles {

const QVector<Preset> &presets()
{
    // Four, spaced so that each is plainly a different style rather than the
    // one before it nudged — a gap you cannot tell from its neighbour is a
    // drop-down entry that wastes a pick.
    static const QVector<Preset> table = {
            {QStringLiteral("Tight"), 0.5},
            {QStringLiteral("Even"), 1.0},
            {QStringLiteral("Wide"), 2.0},
            {QStringLiteral("Very Wide"), 3.5},
    };
    return table;
}

int defaultPreset()
{
    return 1; // "Even" — the gap and the strokes the same width
}

int indexOf(qreal gap)
{
    const QVector<Preset> &all = presets();
    int best = defaultPreset();
    qreal closest = -1;
    for (int i = 0; i < all.size(); ++i) {
        const qreal d = qAbs(all.at(i).gap - gap);
        if (closest < 0 || d < closest) {
            closest = d;
            best = i;
        }
    }
    return best;
}

bool isDouble(const Stroke &s)
{
    return s.doubleGap > 0;
}

qreal reachFor(const Stroke &s, qreal width)
{
    if (!isDouble(s) || width <= 0)
        return 0;
    return width * (s.doubleGap / 2 + 1);
}

QPainterPath outline(const QPainterPath &spine, const Stroke &s, qreal width)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    if (!isDouble(s) || width <= 0 || spine.elementCount() == 0)
        return out;

    // Both passes take the stroke's join and mitre limit and a flat cap. The
    // join matters — it is what keeps the pair parallel round a corner instead
    // of letting the outer stroke cut it — and the flat cap is what makes the
    // pair come out as two bars rather than as a channel joined at the ends
    // (see Doubles.h).
    QPainterPathStroker stroker;
    stroker.setCapStyle(Qt::FlatCap);
    stroker.setJoinStyle(s.join);
    stroker.setMiterLimit(qMax(1.0, s.mitre));

    const qreal gap = s.doubleGap * width;
    stroker.setWidth(gap + 2 * width);
    out = stroker.createStroke(spine);
    stroker.setWidth(gap);

    // The inner band is taken out by adding it **reversed** under a winding
    // rule, rather than by `subtracted()`. Both are exact — measured equal on a
    // straight line, a closed rectangle and a hairpin — and this one is chosen
    // for two reasons.
    //
    // The first is the fill rule, which is not cosmetic here. `subtracted()`
    // returns an *even-odd* path, and even-odd is not what this tree's
    // consumers assume: `Svg.cpp` writes `fill-rule: nonzero` for stroke ink
    // outright (it has to — a scatter brush's stamps overlap and the overlap
    // must read as ink, §30.1). An even-odd pair would therefore draw correctly
    // on the canvas and export as one filled slab, the gap closed up: right in
    // the window, wrong in the file, which is the same shape of fault as the
    // connector row's dots and no easier to notice. Winding is the convention,
    // so the ink is built to be correct under it.
    //
    // The second is that this does no boolean clipping at all — two stroker
    // passes and a concatenation — where `subtracted()` runs `QPathClipper`
    // over both outlines. On a glyph or a long freeform spine that is the
    // expensive and the fragile half of the work, and it buys nothing.
    //
    // Reversing is what makes the gap a hole: the outer band winds one way and
    // the inner the other, so the winding number between them is 1 and inside
    // the gap 0. It survives a spine that doubles back on itself for the same
    // arithmetic — a hairpin whose bands overlap counts 2 and −1 where one
    // stroke crosses the other's gap, which is ink, and 2 and −2 where both
    // gaps coincide, which is not.
    out.setFillRule(Qt::WindingFill);
    out.addPath(stroker.createStroke(spine).toReversed());
    return out;
}

QPainterPath outlineFor(const Node &n, const QPainterPath &spine)
{
    if (!isDouble(n.stroke) || n.stroke.paint.kind == Paint::None)
        return {};
    return outline(spine, n.stroke, n.stroke.hairline ? 1.0 : n.stroke.width);
}

} // namespace Doubles
