#include "Curve.h"

#include "geom/Geom.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Doc;

namespace {

constexpr qreal kWeld = 0.001; // two points this close are the same point

bool same(QPointF a, QPointF b, qreal tol = kWeld)
{
    return QLineF(a, b).length() <= tol;
}

QPointF lerp(QPointF a, QPointF b, qreal t)
{
    return a + (b - a) * t;
}

/** The four control points of the segment leaving @a i, straight or not. */
struct Segment
{
    QPointF p0, p1, p2, p3;
    bool straight = true;
};

Segment segmentOf(const Curve::Sub &s, int i)
{
    Segment seg;
    const int n = s.anchors.size();
    const int j = (i + 1) % n;
    const Curve::Anchor &a = s.anchors.at(i);
    const Curve::Anchor &b = s.anchors.at(j);
    seg.p0 = a.p;
    seg.p3 = b.p;
    seg.straight = !a.hasOut && !b.hasIn;
    seg.p1 = a.hasOut ? a.out : lerp(a.p, b.p, 1.0 / 3.0);
    seg.p2 = b.hasIn ? b.in : lerp(a.p, b.p, 2.0 / 3.0);
    return seg;
}

QPointF evalSegment(const Segment &seg, qreal t)
{
    if (seg.straight)
        return lerp(seg.p0, seg.p3, t);
    const qreal u = 1 - t;
    return seg.p0 * (u * u * u) + seg.p1 * (3 * u * u * t) + seg.p2 * (3 * u * t * t)
            + seg.p3 * (t * t * t);
}

/** How many segments a subpath has: one per gap, plus the closing one. */
int segmentCount(const Curve::Sub &s)
{
    const int n = s.anchors.size();
    if (n < 2)
        return 0;
    return s.closed ? n : n - 1;
}

void moveAnchor(Curve::Anchor *a, QPointF to)
{
    const QPointF delta = to - a->p;
    a->p = to;
    a->in += delta;
    a->out += delta;
}

// ---------------------------------------------------------------- simplify ---

/** Ramer–Douglas–Peucker over the anchor positions. */
void rdp(const QVector<QPointF> &pts, int first, int last, qreal tol, QVector<int> *keep)
{
    if (last <= first + 1)
        return;
    qreal worst = -1;
    int at = first;
    for (int i = first + 1; i < last; ++i) {
        const qreal d = Geom::distanceToSegment(pts.at(i), pts.at(first), pts.at(last));
        if (d > worst) {
            worst = d;
            at = i;
        }
    }
    if (worst <= tol)
        return;
    keep->push_back(at);
    rdp(pts, first, at, tol, keep);
    rdp(pts, at, last, tol, keep);
}

QVector<int> survivors(const QVector<QPointF> &pts, qreal tol, bool closed)
{
    QVector<int> keep{0};
    if (pts.size() > 1) {
        if (closed) {
            // Split the ring at the point furthest from the start, so the
            // recursion has two honest endpoints to work between.
            int far = 0;
            qreal best = -1;
            for (int i = 1; i < pts.size(); ++i) {
                const qreal d = QLineF(pts.at(0), pts.at(i)).length();
                if (d > best) {
                    best = d;
                    far = i;
                }
            }
            keep.push_back(far);
            rdp(pts, 0, far, tol, &keep);
            // The second chain runs from `far` *round to the start again*, and
            // the closing anchor has to be in the list it is measured against.
            // It used to end at `pts.size() - 1`, and `rdp` only ever keeps
            // anchors strictly between its two endpoints — so the last anchor
            // of a closed subpath was dropped **unconditionally**, whatever the
            // tolerance. On a traced flood that is one node out of hundreds and
            // nobody saw it; on §7.12's weld of two rectangles into an L it was
            // a missing corner, and the outline closed diagonally across the
            // shape (JAN-799).
            QVector<QPointF> ring = pts.mid(far);
            ring.push_back(pts.at(0));
            QVector<int> tail;
            rdp(ring, 0, ring.size() - 1, tol, &tail);
            for (int i : tail)
                keep.push_back(far + i);
        } else {
            keep.push_back(pts.size() - 1);
            rdp(pts, 0, pts.size() - 1, tol, &keep);
        }
    }
    std::sort(keep.begin(), keep.end());
    keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
    return keep;
}

// ----------------------------------------------------------------- roughen ---

/** A 32-bit linear congruential generator (Numerical Recipes' constants)
 *  yielding qreal in [-1, 1). See Curve::roughenPolyline for why Roughen
 *  carries its own rather than using one of the two in the standard library. */
class Lcg
{
public:
    explicit Lcg(quint32 seed)
        : m_state(seed)
    {
    }
    qreal next()
    {
        m_state = 1664525u * m_state + 1013904223u; // unsigned, so the wrap is defined
        return qreal(m_state) / qreal(0xFFFFFFFFu) * 2.0 - 1.0;
    }

private:
    quint32 m_state;
};

/** One subpath as a polyline, fine enough that the arc-length resample in
 *  roughenPolyline cannot see the difference: a straight segment needs only its
 *  two ends, a curve a sample every few pixels of its chord. The closing point
 *  of a ring is not repeated. */
QVector<QPointF> flatten(const Curve::Sub &s)
{
    QVector<QPointF> pts;
    if (s.anchors.isEmpty())
        return pts;
    pts.push_back(s.anchors.first().p);
    const int segs = segmentCount(s);
    for (int i = 0; i < segs; ++i) {
        const Segment seg = segmentOf(s, i);
        const int steps =
                seg.straight
                ? 1
                : qBound(2, int(std::ceil(QLineF(seg.p0, seg.p3).length() / 3.0)), 64);
        for (int k = 1; k <= steps; ++k)
            pts.push_back(evalSegment(seg, qreal(k) / steps));
    }
    if (s.closed && pts.size() > 1 && same(pts.first(), pts.last()))
        pts.removeLast();
    return pts;
}

/** A polyline as anchors. @a smoothness 0 leaves corner nodes, which is the
 *  spiky end of the slider; above it each anchor takes collinear handles along
 *  the line between its neighbours, scaled by @a smoothness — the same
 *  Catmull-Rom third fitFreehand uses, so a roughened outline and a drawn one
 *  flow the same way. */
Curve::Sub anchorsFrom(const QVector<QPointF> &pts, bool closed, qreal smoothness)
{
    Curve::Sub s;
    s.closed = closed;
    const int n = pts.size();
    for (int i = 0; i < n; ++i) {
        Curve::Anchor a;
        a.p = pts.at(i);
        if (smoothness > 0 && n >= 3) {
            const QPointF prev = closed ? pts.at((i - 1 + n) % n) : pts.at(qMax(0, i - 1));
            const QPointF next = closed ? pts.at((i + 1) % n) : pts.at(qMin(n - 1, i + 1));
            const QPointF tangent = (next - prev) * (smoothness / 3.0);
            a.in = a.p - tangent;
            a.out = a.p + tangent;
            a.hasIn = a.hasOut = true;
        }
        s.anchors.push_back(a);
    }
    return s;
}

} // namespace

namespace Curve {

QString kindName(Kind k)
{
    switch (k) {
    case Kind::Sharp:
        return QStringLiteral("Sharp");
    case Kind::Smooth:
        return QStringLiteral("Smooth");
    case Kind::Symmetric:
        return QStringLiteral("Symmetric");
    }
    return {};
}

// ------------------------------------------------------------- conversion ---

QVector<Sub> fromCmds(const QVector<PathCmd> &cmds)
{
    QVector<Sub> subs;
    Sub cur;
    bool open = false;

    const auto flush = [&] {
        if (open && !cur.anchors.isEmpty())
            subs.push_back(cur);
        cur = Sub();
        open = false;
    };

    for (const PathCmd &c : cmds) {
        switch (c.k) {
        case 'M':
            flush();
            open = true;
            cur.anchors.push_back(Anchor{c.p, c.p, c.p, false, false});
            break;
        case 'L':
            if (!open) {
                open = true;
                cur.anchors.push_back(Anchor{c.p, c.p, c.p, false, false});
                break;
            }
            cur.anchors.push_back(Anchor{c.p, c.p, c.p, false, false});
            break;
        case 'C': {
            if (!open) {
                open = true;
                cur.anchors.push_back(Anchor{c.p, c.p, c.p, false, false});
                break;
            }
            Anchor &prev = cur.anchors.last();
            if (!same(c.c1, prev.p)) {
                prev.out = c.c1;
                prev.hasOut = true;
            }
            Anchor next{c.p, c.p, c.p, false, false};
            if (!same(c.c2, c.p)) {
                next.in = c.c2;
                next.hasIn = true;
            }
            cur.anchors.push_back(next);
            break;
        }
        case 'Z':
            if (open && cur.anchors.size() >= 2) {
                cur.closed = true;
                // A closing 'C' or 'L' usually lands a second anchor on the
                // start point. Fold it back in, carrying its in-handle, or the
                // subpath grows an anchor on every round trip.
                if (cur.anchors.size() > 2 && same(cur.anchors.last().p, cur.anchors.first().p)) {
                    const Anchor dup = cur.anchors.takeLast();
                    Anchor &first = cur.anchors.first();
                    first.in = dup.in;
                    first.hasIn = dup.hasIn;
                }
            }
            flush();
            break;
        default:
            break;
        }
    }
    flush();
    return subs;
}

QVector<PathCmd> toCmds(const QVector<Sub> &subs)
{
    QVector<PathCmd> out;
    for (const Sub &s : subs) {
        if (s.anchors.isEmpty())
            continue;
        PathCmd m;
        m.k = 'M';
        m.p = s.anchors.first().p;
        out.push_back(m);

        const int segs = segmentCount(s);
        for (int i = 0; i < segs; ++i) {
            const int j = (i + 1) % s.anchors.size();
            const Anchor &a = s.anchors.at(i);
            const Anchor &b = s.anchors.at(j);
            const bool closing = j == 0;
            if (!a.hasOut && !b.hasIn) {
                if (closing)
                    break; // 'Z' draws the straight closing segment itself
                PathCmd l;
                l.k = 'L';
                l.p = b.p;
                out.push_back(l);
                continue;
            }
            PathCmd c;
            c.k = 'C';
            c.c1 = a.hasOut ? a.out : lerp(a.p, b.p, 1.0 / 3.0);
            c.c2 = b.hasIn ? b.in : lerp(a.p, b.p, 2.0 / 3.0);
            c.p = b.p;
            out.push_back(c);
        }
        if (s.closed) {
            PathCmd z;
            z.k = 'Z';
            out.push_back(z);
        }
    }
    return out;
}

QVector<PathCmd> fromPainterPath(const QPainterPath &p)
{
    QVector<PathCmd> out;
    QPointF subStart;
    int subFirst = -1; // index in `out` of the current subpath's 'M'

    const auto closeIfRing = [&] {
        if (subFirst < 0 || out.size() - subFirst < 3)
            return;
        if (!same(out.last().p, subStart, 0.01))
            return;
        if (out.last().k == 'L')
            out.removeLast(); // the straight closing segment is implied by 'Z'
        PathCmd z;
        z.k = 'Z';
        out.push_back(z);
    };

    for (int i = 0; i < p.elementCount(); ++i) {
        const QPainterPath::Element e = p.elementAt(i);
        if (e.type == QPainterPath::MoveToElement) {
            closeIfRing();
            PathCmd m;
            m.k = 'M';
            m.p = QPointF(e.x, e.y);
            subStart = m.p;
            subFirst = out.size();
            out.push_back(m);
        } else if (e.type == QPainterPath::LineToElement) {
            PathCmd l;
            l.k = 'L';
            l.p = QPointF(e.x, e.y);
            out.push_back(l);
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < p.elementCount()) {
            const QPainterPath::Element d1 = p.elementAt(i + 1);
            const QPainterPath::Element d2 = p.elementAt(i + 2);
            PathCmd c;
            c.k = 'C';
            c.c1 = QPointF(e.x, e.y);
            c.c2 = QPointF(d1.x, d1.y);
            c.p = QPointF(d2.x, d2.y);
            out.push_back(c);
            i += 2;
        }
    }
    closeIfRing();
    return out;
}

QPainterPath toPainterPath(const QVector<Sub> &subs)
{
    Node n;
    n.type = NodeType::Path;
    n.cmds = toCmds(subs);
    return n.path();
}

// ------------------------------------------------------------ node editing ---

int anchorCount(const QVector<Sub> &subs)
{
    int n = 0;
    for (const Sub &s : subs)
        n += s.anchors.size();
    return n;
}

Site siteAt(const QVector<Sub> &subs, int flat)
{
    int seen = 0;
    for (int i = 0; i < subs.size(); ++i) {
        const int n = subs.at(i).anchors.size();
        if (flat < seen + n)
            return Site{i, flat - seen};
        seen += n;
    }
    return Site{};
}

int flatIndex(const QVector<Sub> &subs, Site s)
{
    if (!s.isValid() || s.sub >= subs.size())
        return -1;
    int seen = 0;
    for (int i = 0; i < s.sub; ++i)
        seen += subs.at(i).anchors.size();
    return seen + s.index;
}

QVector<QPointF> anchorPoints(const QVector<Sub> &subs)
{
    QVector<QPointF> pts;
    for (const Sub &s : subs) {
        for (const Anchor &a : s.anchors)
            pts.push_back(a.p);
    }
    return pts;
}

Kind kindAt(const Sub &s, int i)
{
    if (i < 0 || i >= s.anchors.size())
        return Kind::Sharp;
    const Anchor &a = s.anchors.at(i);
    if (!a.hasIn || !a.hasOut)
        return Kind::Sharp;
    const QPointF u = a.p - a.in;
    const QPointF v = a.out - a.p;
    const qreal lu = std::hypot(u.x(), u.y());
    const qreal lv = std::hypot(v.x(), v.y());
    if (lu < kWeld || lv < kWeld)
        return Kind::Sharp;
    const qreal cross = (u.x() * v.y() - u.y() * v.x()) / (lu * lv);
    const qreal dot = (u.x() * v.x() + u.y() * v.y()) / (lu * lv);
    if (std::abs(cross) > 0.01 || dot < 0)
        return Kind::Sharp;
    return std::abs(lu - lv) <= 0.01 * qMax(lu, lv) ? Kind::Symmetric : Kind::Smooth;
}

void setKindAt(Sub *s, int i, Kind k)
{
    if (!s || i < 0 || i >= s->anchors.size())
        return;
    Anchor &a = s->anchors[i];
    const int n = s->anchors.size();

    if (k == Kind::Sharp) {
        a.hasIn = a.hasOut = false;
        a.in = a.out = a.p;
        return;
    }

    // Synthesise whatever is missing from the neighbours, at a third of the
    // span — the length that leaves a straight segment looking straight.
    const bool hasPrev = s->closed || i > 0;
    const bool hasNext = s->closed || i < n - 1;
    const QPointF prev = hasPrev ? s->anchors.at((i - 1 + n) % n).p : a.p;
    const QPointF next = hasNext ? s->anchors.at((i + 1) % n).p : a.p;
    if (!a.hasIn)
        a.in = hasPrev ? lerp(a.p, prev, 1.0 / 3.0) : a.p - (next - a.p) / 3.0;
    if (!a.hasOut)
        a.out = hasNext ? lerp(a.p, next, 1.0 / 3.0) : a.p + (a.p - prev) / 3.0;

    QPointF dir = a.out - a.in;
    qreal len = std::hypot(dir.x(), dir.y());
    if (len < kWeld) {
        dir = next - prev;
        len = std::hypot(dir.x(), dir.y());
    }
    if (len < kWeld) {
        a.hasIn = a.hasOut = true;
        return;
    }
    dir /= len;

    qreal lin = QLineF(a.p, a.in).length();
    qreal lout = QLineF(a.p, a.out).length();
    if (k == Kind::Symmetric)
        lin = lout = (lin + lout) / 2.0;
    a.in = a.p - dir * lin;
    a.out = a.p + dir * lout;
    a.hasIn = a.hasOut = true;
}

int insertAt(Sub *s, int segment, qreal t)
{
    if (!s || segment < 0 || segment >= segmentCount(*s))
        return -1;
    t = qBound(0.001, t, 0.999);
    const int n = s->anchors.size();
    const int j = (segment + 1) % n;
    const Segment seg = segmentOf(*s, segment);

    Anchor fresh;
    if (seg.straight) {
        fresh.p = lerp(seg.p0, seg.p3, t);
        fresh.in = fresh.out = fresh.p;
    } else {
        // de Casteljau: the split point and both halves' handles fall out of
        // the same three rounds of interpolation, so the curve does not move.
        const QPointF q0 = lerp(seg.p0, seg.p1, t);
        const QPointF q1 = lerp(seg.p1, seg.p2, t);
        const QPointF q2 = lerp(seg.p2, seg.p3, t);
        const QPointF r0 = lerp(q0, q1, t);
        const QPointF r1 = lerp(q1, q2, t);
        fresh.p = lerp(r0, r1, t);
        fresh.in = r0;
        fresh.out = r1;
        fresh.hasIn = fresh.hasOut = true;

        Anchor &a = s->anchors[segment];
        a.out = q0;
        a.hasOut = true;
        Anchor &b = s->anchors[j];
        b.in = q2;
        b.hasIn = true;
    }
    s->anchors.insert(segment + 1, fresh);
    return segment + 1;
}

bool removeAt(Sub *s, int i)
{
    if (!s || i < 0 || i >= s->anchors.size() || s->anchors.size() <= 2)
        return false;
    s->anchors.removeAt(i);
    if (!s->closed) {
        // The ends of an open subpath have no segment outside them, so a
        // handle pointing that way would be invisible and confusing.
        if (i == 0) {
            s->anchors.first().hasIn = false;
            s->anchors.first().in = s->anchors.first().p;
        }
        if (i == s->anchors.size()) {
            s->anchors.last().hasOut = false;
            s->anchors.last().out = s->anchors.last().p;
        }
    }
    return true;
}

void reverse(Sub *s)
{
    if (!s)
        return;
    std::reverse(s->anchors.begin(), s->anchors.end());
    for (Anchor &a : s->anchors) {
        std::swap(a.in, a.out);
        std::swap(a.hasIn, a.hasOut);
    }
}

bool close(Sub *s)
{
    if (!s || s->closed || s->anchors.size() < 2)
        return false;
    // Drawing round to a start point that is already there should not leave a
    // duplicate anchor behind.
    if (s->anchors.size() > 2 && same(s->anchors.last().p, s->anchors.first().p, 0.01)) {
        const Anchor dup = s->anchors.takeLast();
        Anchor &first = s->anchors.first();
        first.in = dup.in;
        first.hasIn = dup.hasIn;
    }
    s->closed = true;
    return true;
}

bool open(Sub *s, int i)
{
    if (!s || !s->closed || i < 0 || i >= s->anchors.size())
        return false;
    std::rotate(s->anchors.begin(), s->anchors.begin() + i, s->anchors.end());
    s->closed = false;
    s->anchors.first().hasIn = false;
    s->anchors.first().in = s->anchors.first().p;
    s->anchors.last().hasOut = false;
    s->anchors.last().out = s->anchors.last().p;
    return true;
}

bool breakAt(QVector<Sub> *subs, Site at)
{
    if (!subs || !at.isValid() || at.sub >= subs->size())
        return false;
    Sub &s = (*subs)[at.sub];
    if (at.index >= s.anchors.size())
        return false;

    if (s.closed) {
        // Breaking a ring leaves the drawing unchanged: the closing segment
        // becomes an explicit one, and the break node appears at both ends.
        std::rotate(s.anchors.begin(), s.anchors.begin() + at.index, s.anchors.end());
        Anchor tail = s.anchors.first();
        tail.hasOut = false;
        tail.out = tail.p;
        s.anchors.first().hasIn = false;
        s.anchors.first().in = s.anchors.first().p;
        s.anchors.push_back(tail);
        s.closed = false;
        return true;
    }

    if (at.index == 0 || at.index == s.anchors.size() - 1)
        return false; // nothing on one side to break off

    Sub left;
    left.anchors = s.anchors.mid(0, at.index + 1);
    left.anchors.last().hasOut = false;
    left.anchors.last().out = left.anchors.last().p;
    Sub right;
    right.anchors = s.anchors.mid(at.index);
    right.anchors.first().hasIn = false;
    right.anchors.first().in = right.anchors.first().p;

    (*subs)[at.sub] = left;
    subs->insert(at.sub + 1, right);
    return true;
}

bool join(QVector<Sub> *subs, qreal weld)
{
    if (!subs || subs->isEmpty())
        return false;

    // Endpoints of every open subpath: (sub, atEnd).
    struct End
    {
        int sub;
        bool atEnd;
        QPointF p;
    };
    QVector<End> ends;
    for (int i = 0; i < subs->size(); ++i) {
        const Sub &s = subs->at(i);
        if (s.closed || s.anchors.size() < 2)
            continue;
        ends.push_back(End{i, false, s.anchors.first().p});
        ends.push_back(End{i, true, s.anchors.last().p});
    }
    if (ends.size() < 2)
        return false;

    // With two curves to join, joining one of them to itself is never what was
    // meant — that is Close Curve, and it has its own button. Self-closing is
    // the fallback for when there is only one open subpath to work with.
    const bool crossOnly = ends.size() > 2;

    int bestA = -1, bestB = -1;
    qreal best = std::numeric_limits<qreal>::max();
    for (int i = 0; i < ends.size(); ++i) {
        for (int j = i + 1; j < ends.size(); ++j) {
            if (ends.at(i).sub == ends.at(j).sub
                && (crossOnly || ends.at(i).atEnd == ends.at(j).atEnd))
                continue;
            const qreal d = QLineF(ends.at(i).p, ends.at(j).p).length();
            if (d < best) {
                best = d;
                bestA = i;
                bestB = j;
            }
        }
    }
    if (bestA < 0)
        return false;

    End a = ends.at(bestA);
    End b = ends.at(bestB);
    if (a.sub == b.sub)
        return close(&(*subs)[a.sub]); // its own two ends: that is a close

    Sub first = subs->at(a.sub);
    Sub second = subs->at(b.sub);
    if (!a.atEnd)
        reverse(&first);
    if (b.atEnd)
        reverse(&second);

    if (best <= weld) {
        // Weld the two coincident anchors into one, keeping the handle that
        // faces outwards on each side.
        Anchor tail = first.anchors.takeLast();
        Anchor head = second.anchors.first();
        head.in = tail.in;
        head.hasIn = tail.hasIn;
        head.p = tail.p;
        second.anchors[0] = head;
    }
    first.anchors += second.anchors;

    const int keep = qMin(a.sub, b.sub);
    const int drop = qMax(a.sub, b.sub);
    subs->removeAt(drop);
    (*subs)[keep] = first;
    return true;
}

void average(QVector<Sub> *subs, const QVector<int> &flat, bool horizontal, bool vertical)
{
    if (!subs || flat.size() < 2 || (!horizontal && !vertical))
        return;
    QPointF sum;
    int count = 0;
    for (int f : flat) {
        const Site s = siteAt(*subs, f);
        if (!s.isValid())
            continue;
        sum += subs->at(s.sub).anchors.at(s.index).p;
        ++count;
    }
    if (count < 2)
        return;
    const QPointF mean = sum / count;
    for (int f : flat) {
        const Site s = siteAt(*subs, f);
        if (!s.isValid())
            continue;
        Anchor &a = (*subs)[s.sub].anchors[s.index];
        moveAnchor(&a, QPointF(horizontal ? mean.x() : a.p.x(), vertical ? mean.y() : a.p.y()));
    }
}

Hit nearestSegment(const QVector<Sub> &subs, QPointF local)
{
    Hit best;
    best.distance = std::numeric_limits<qreal>::max();
    for (int si = 0; si < subs.size(); ++si) {
        const Sub &s = subs.at(si);
        const int segs = segmentCount(s);
        for (int i = 0; i < segs; ++i) {
            const Segment seg = segmentOf(s, i);
            // Coarse scan, then one refinement pass around the winner: enough
            // for click-to-insert, and it costs nothing per click.
            qreal bt = 0;
            qreal bd = std::numeric_limits<qreal>::max();
            const int steps = seg.straight ? 1 : 24;
            for (int k = 0; k <= steps; ++k) {
                const qreal t = qreal(k) / steps;
                const qreal d = QLineF(local, evalSegment(seg, t)).length();
                if (d < bd) {
                    bd = d;
                    bt = t;
                }
            }
            const qreal span = 1.0 / qMax(1, steps);
            for (int k = -8; k <= 8; ++k) {
                const qreal t = qBound(0.0, bt + span * k / 8.0, 1.0);
                const qreal d = QLineF(local, evalSegment(seg, t)).length();
                if (d < bd) {
                    bd = d;
                    bt = t;
                }
            }
            if (bd < best.distance) {
                best.distance = bd;
                best.site = Site{si, i};
                best.segment = i;
                best.t = bt;
                best.point = evalSegment(seg, bt);
            }
        }
    }
    return best;
}

// --------------------------------------------------------------- simplify ---

QVector<Sub> simplify(const QVector<Sub> &subs, qreal tolerance)
{
    if (tolerance <= 0)
        return subs;
    QVector<Sub> out;
    for (const Sub &s : subs) {
        if (s.anchors.size() < 3) {
            out.push_back(s);
            continue;
        }
        QVector<QPointF> pts;
        for (const Anchor &a : s.anchors)
            pts.push_back(a.p);
        const QVector<int> keep = survivors(pts, tolerance, s.closed);
        Sub next;
        next.closed = s.closed;
        for (int i : keep)
            next.anchors.push_back(s.anchors.at(i));
        out.push_back(next.anchors.size() >= 2 ? next : s);
    }
    return out;
}

QVector<PathCmd> fitFreehand(const QVector<QPointF> &points, qreal smoothness)
{
    QVector<PathCmd> out;
    if (points.isEmpty())
        return out;
    const qreal k = qBound(0.0, smoothness, 100.0) / 100.0;

    // Thin the samples first. A tablet or a fast mouse hands us points a
    // fraction of a pixel apart, and fitting through all of them produces a
    // path that is both heavy and visibly lumpy.
    QVector<QPointF> pts{points.first()};
    const qreal minStep = 0.6 + 1.4 * k;
    for (const QPointF &p : points) {
        if (QLineF(pts.last(), p).length() >= minStep)
            pts.push_back(p);
    }
    if (pts.size() < 2 && points.size() >= 2)
        pts = {points.first(), points.last()};
    if (pts.size() > 2) {
        const QVector<int> keep = survivors(pts, 0.25 + 2.75 * k, false);
        QVector<QPointF> thinned;
        for (int i : keep)
            thinned.push_back(pts.at(i));
        pts = thinned;
    }

    PathCmd m;
    m.k = 'M';
    m.p = pts.first();
    out.push_back(m);
    if (pts.size() == 1)
        return out;

    if (k <= 0.0) {
        for (int i = 1; i < pts.size(); ++i) {
            PathCmd l;
            l.k = 'L';
            l.p = pts.at(i);
            out.push_back(l);
        }
        return out;
    }

    // Catmull-Rom through the samples, expressed as cubics. The 1/6 is what
    // makes the spline pass through its points; `k` relaxes it towards the
    // straight polyline as the Smoothness slider comes down.
    const auto at = [&pts](int i) { return pts.at(qBound(0, i, pts.size() - 1)); };
    for (int i = 0; i + 1 < pts.size(); ++i) {
        PathCmd c;
        c.k = 'C';
        c.c1 = at(i) + (at(i + 1) - at(i - 1)) * (k / 6.0);
        c.c2 = at(i + 1) - (at(i + 2) - at(i)) * (k / 6.0);
        c.p = at(i + 1);
        out.push_back(c);
    }
    return out;
}

// ---------------------------------------------------------------- roughen ---

QVector<QPointF> roughenPolyline(const QVector<QPointF> &points, bool closed, const Roughen &r)
{
    if (points.size() < 2)
        return points;

    // A ring's closing segment is part of its length and part of its outline,
    // so the working copy carries it even though the result does not.
    QVector<QPointF> work = points;
    if (closed && !same(work.first(), work.last()))
        work.push_back(work.first());

    QVector<qreal> cum{0.0};
    for (int i = 0; i + 1 < work.size(); ++i)
        cum.push_back(cum.last() + QLineF(work.at(i), work.at(i + 1)).length());
    const qreal total = cum.last();
    if (total <= kWeld)
        return points;

    // `detail` jitter points per 100px, and never fewer points than came in: an
    // outline that arrived with detail in it does not lose any to being
    // roughened.
    const int segs = work.size() - 1;
    const int n = qMax(points.size(), int(total / 100.0 * qMax(1.0, r.detail)) + 1);
    const int count = closed ? n : n + 1; // an open path ends *on* its last point

    QVector<QPointF> samples;
    samples.reserve(count);
    int seg = 0;
    for (int k = 0; k < count; ++k) {
        const qreal d = total * k / n;
        while (seg + 1 < segs && cum.at(seg + 1) < d)
            ++seg;
        const qreal len = cum.at(seg + 1) - cum.at(seg);
        samples.push_back(lerp(work.at(seg), work.at(seg + 1), len > 0 ? (d - cum.at(seg)) / len : 0.0));
    }

    Lcg rng(r.seed);
    const int m = samples.size();
    QVector<QPointF> out;
    out.reserve(m);
    for (int i = 0; i < m; ++i) {
        // The normal is taken from the neighbours rather than from one
        // adjoining segment, so a sample that landed on a corner is pushed
        // along the corner's bisector instead of along one of its two sides.
        const QPointF a = closed ? samples.at((i - 1 + m) % m) : samples.at(qMax(0, i - 1));
        const QPointF b = closed ? samples.at((i + 1) % m) : samples.at(qMin(m - 1, i + 1));
        const QPointF tangent = b - a;
        const qreal len = QLineF(QPointF(), tangent).length();
        // Drawn whether or not it is used, so the sequence depends on the
        // settings and the seed alone — not on which samples happen to be
        // pinned, which would make an open path and a ring of the same points
        // diverge from their second sample on.
        const qreal jitter = rng.next() * r.amplitude;
        const bool pinned = !closed && (i == 0 || i == m - 1);
        out.push_back(pinned || len <= 0
                              ? samples.at(i)
                              : samples.at(i) + QPointF(-tangent.y(), tangent.x()) / len * jitter);
    }

    // Smoothing: blend each point towards the average of its neighbours. One
    // pass at the bottom of the slider up to four at the top, which is what
    // takes the spikes off without taking the roughness with them.
    const qreal s = qBound(0.0, r.smoothness / 100.0, 1.0);
    const int passes = s > 0 ? 1 + int(s * 3) : 0;
    for (int pass = 0; pass < passes; ++pass) {
        QVector<QPointF> next;
        next.reserve(m);
        for (int i = 0; i < m; ++i) {
            if (!closed && (i == 0 || i == m - 1)) {
                next.push_back(out.at(i)); // still pinned
                continue;
            }
            const QPointF a = closed ? out.at((i - 1 + m) % m) : out.at(i - 1);
            const QPointF b = closed ? out.at((i + 1) % m) : out.at(i + 1);
            next.push_back(out.at(i) * (1 - s) + (a + b) / 2.0 * s);
        }
        out = next;
    }
    return out;
}

QVector<Sub> roughen(const QVector<Sub> &subs, const Roughen &r)
{
    const qreal smoothness = qBound(0.0, r.smoothness / 100.0, 1.0);
    QVector<Sub> out;
    out.reserve(subs.size());
    quint32 seed = r.seed;
    for (const Sub &s : subs) {
        if (s.anchors.size() < 2) {
            out.push_back(s);
            continue;
        }
        Roughen own = r;
        own.seed = seed++;
        const QVector<QPointF> pts = roughenPolyline(flatten(s), s.closed, own);
        if (pts.size() < 2) {
            out.push_back(s);
            continue;
        }
        out.push_back(anchorsFrom(pts, s.closed, smoothness));
    }
    return out;
}

// -------------------------------------------------------- shape to curves ---

bool toCurves(Node *n)
{
    if (!n || n->type == NodeType::Path || n->type == NodeType::Group)
        return false;

    QVector<PathCmd> cmds;
    switch (n->type) {
    case NodeType::Line: {
        PathCmd m;
        m.k = 'M';
        m.p = n->p1;
        PathCmd l;
        l.k = 'L';
        l.p = n->p2;
        cmds << m << l;
        break;
    }
    case NodeType::Rect:
        if (n->rx > 0) {
            cmds = fromPainterPath(n->path());
        } else {
            const QRectF b(0, 0, n->w, n->h);
            PathCmd m;
            m.k = 'M';
            m.p = b.topLeft();
            cmds.push_back(m);
            for (const QPointF &p : {b.topRight(), b.bottomRight(), b.bottomLeft()}) {
                PathCmd l;
                l.k = 'L';
                l.p = p;
                cmds.push_back(l);
            }
            PathCmd z;
            z.k = 'Z';
            cmds.push_back(z);
        }
        break;
    case NodeType::Ellipse:
        // Qt's own four-arc cubic approximation, rather than a second one of
        // ours that would disagree with what was on screen a moment ago.
        cmds = fromPainterPath(n->path());
        break;
    case NodeType::Dimension:
    case NodeType::Connector:
        // §B's two derived types, and this is the only way to **stop** being
        // one: Convert to Curves hands back the drawing of a measurement
        // instead of the measurement, which is what Release does to a blend and
        // for the same reason (FORMATS §37.8). The commands are already the
        // outline `Measure::refresh` built, so there is nothing to convert —
        // what changes is that nothing will rebuild them again, which is the
        // whole of the command. Clearing the two records below is not
        // housekeeping: a stale `Dimension` left on a path is a measurement
        // that would come back to life if the type were ever set back.
        cmds = n->cmds;
        break;
    default:
        return false;
    }

    n->type = NodeType::Path;
    n->cmds = cmds;
    n->w = n->h = n->rx = 0;
    n->p1 = n->p2 = QPointF();
    n->dim = Dimension();
    n->conn = Connector();
    return true;
}

} // namespace Curve
