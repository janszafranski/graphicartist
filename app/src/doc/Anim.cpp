#include "Anim.h"

#include "Blend.h"

#include "geom/Geom.h"

#include <QHash>
#include <QtMath>

#include <algorithm>
#include <functional>

namespace Anim {
namespace {

using namespace Doc;

bool animated(const Document &d)
{
    return d.mode == Mode::Stopframe || d.mode == Mode::Keyframe;
}

qreal lerp(qreal a, qreal b, qreal u)
{
    return a + (b - a) * u;
}

QPointF lerp(QPointF a, QPointF b, qreal u)
{
    return QPointF(lerp(a.x(), b.x(), u), lerp(a.y(), b.y(), u));
}

qreal ease(const Node &n, const QString &attribute, qreal u)
{
    const auto it = n.easing.constFind(attribute);
    return it == n.easing.cend() ? u : it->at(u);
}

/** A Cut is instantaneous, whatever its Transition Time says. Stated once, so
 *  the clock in shotAt, presentationDuration and presentationStills cannot
 *  disagree about how long a slide change takes. */
int transitionMsOf(const Slide &s)
{
    if (s.transition.compare(QStringLiteral("Cut"), Qt::CaseInsensitive) == 0)
        return 0;
    return qMax(0, s.transitionMs);
}

void collect(const QVector<Node> &nodes, QHash<int, const Node *> *out)
{
    for (const Node &n : nodes) {
        out->insert(n.id, &n);
        if (n.type == NodeType::Group)
            collect(n.children, out);
    }
}

/** @a live's own keys, in order, clamped strictly inside a segment of @a span
 *  and with one key per time. The ends are the two keyframes and are never a
 *  key: a key at 0 would be the keyframe disagreeing with itself. */
QVector<ObjectKey> keysIn(const Node &live, int span)
{
    QVector<ObjectKey> out;
    for (const ObjectKey &k : live.keys) {
        if (k.ms <= 0 || k.ms >= span)
            continue;
        out.push_back(k);
    }
    std::sort(out.begin(), out.end(),
              [](const ObjectKey &a, const ObjectKey &b) { return a.ms < b.ms; });
    for (int i = out.size() - 1; i > 0; --i) {
        if (out.at(i).ms == out.at(i - 1).ms)
            out.remove(i - 1);
    }
    return out;
}

/** @a src's own tweened attributes onto @a dst, leaving everything a key does
 *  not hold — the children, the text, the pixels, the effects — as @a dst has
 *  them. The list is `mixNode`'s, which is what makes a sub-segment and a whole
 *  segment interpolate the same things. */
void wearOwn(Node *dst, const Node &src)
{
    dst->t = src.t;
    dst->opacity = src.opacity;
    dst->w = src.w;
    dst->h = src.h;
    dst->rx = src.rx;
    dst->p1 = src.p1;
    dst->p2 = src.p2;
    if (dst->cmds.size() == src.cmds.size())
        dst->cmds = src.cmds;
    dst->fill = src.fill;
    dst->stroke.paint = src.stroke.paint;
    dst->stroke.width = src.stroke.width;
}

} // namespace

int frameCount(const Document &d)
{
    return d.pages.size();
}

int totalDuration(const Document &d)
{
    int total = 0;
    for (const Page &p : d.pages)
        total += qBound(10, p.duration, 60000);
    return total;
}

Position positionAt(const Document &d, int ms)
{
    Position pos;
    if (d.pages.isEmpty())
        return pos;
    int at = qMax(0, ms);
    for (int i = 0; i < d.pages.size(); ++i) {
        const int span = qBound(10, d.pages.at(i).duration, 60000);
        if (at < span || i == d.pages.size() - 1) {
            pos.index = i;
            pos.u = qBound(0.0, qreal(at) / span, 1.0);
            return pos;
        }
        at -= span;
    }
    return pos;
}

Node blend(const Node &a, const Node &b, qreal u)
{
    if (!a.tween || a.type != b.type || u <= 0)
        return a;
    if (u >= 1)
        u = 1;

    // The arithmetic is Doc::mixNode's, shared with §H's blend (FORMATS §27.1).
    // What is §I's and only §I's is the weights: one per attribute, each eased
    // by this object's own envelope out of the Easing panel.
    Mix m;
    m.position = ease(a, QStringLiteral("Position"), u);
    m.scale = ease(a, QStringLiteral("Scale"), u);
    m.rotation = ease(a, QStringLiteral("Rotation"), u);
    m.skew = ease(a, QStringLiteral("Skew"), u);
    m.colour = ease(a, QStringLiteral("Colour"), u);
    m.transparency = ease(a, QStringLiteral("Transparency"), u);
    m.morph = ease(a, QStringLiteral("Morph"), u);
    // A keyframe does not morph two unrelated outlines into each other, and
    // its children are matched by id below rather than by list position —
    // both deliberate, both explained in Blend.h.
    Node out = mixNode(a, b, m);

    if (a.type == NodeType::Group) {
        QHash<int, const Node *> next;
        collect(b.children, &next);
        for (Node &child : out.children) {
            const auto match = next.constFind(child.id);
            // Recursed here rather than inside mixNode, because each child
            // brings its own Tween flag and its own easing envelopes: a child
            // with Tween off stays put while its siblings move.
            if (match != next.cend())
                child = blend(child, *match.value(), u);
        }
    }
    return out;
}

bool hasKeys(const Node &n)
{
    if (!n.keys.isEmpty())
        return true;
    for (const Node &c : n.children) {
        if (hasKeys(c))
            return true;
    }
    return false;
}

Node keyed(const Node &live, const Node &next, int t, int span)
{
    const qreal whole = span > 0 ? qBound(0.0, qreal(t) / span, 1.0) : 0.0;
    // The whole-segment answer first, and it is the answer for every object
    // that is not keyed. A key is an *override on the object's own
    // attributes*: its children, which a key does not hold, still travel the
    // segment end to end, and its text and its pixels still snap at the end.
    Node out = blend(live, next, whole);

    const QVector<ObjectKey> keys = keysIn(live, span);
    if (live.tween && !keys.isEmpty()) {
        // Which sub-segment t is in. -1 is the keyframe itself and keys.size()
        // is the next keyframe: the two implicit keys every segment has, and
        // the reason a keyed object with one key is three poses and not one.
        int i = -1;
        while (i + 1 < keys.size() && keys.at(i + 1).ms <= t)
            ++i;
        const int t0 = i < 0 ? 0 : keys.at(i).ms;
        const int t1 = i + 1 < keys.size() ? keys.at(i + 1).ms : span;
        const Node a = i < 0 ? live : live.wearing(keys.at(i));
        const Node b = i + 1 < keys.size() ? live.wearing(keys.at(i + 1)) : next;
        const qreal u = t1 > t0 ? qreal(t - t0) / (t1 - t0) : 1.0;
        wearOwn(&out, blend(a, b, u));
    }

    if (live.type == NodeType::Group && out.children.size() == live.children.size()) {
        QHash<int, const Node *> ahead;
        collect(next.children, &ahead);
        for (int c = 0; c < out.children.size(); ++c) {
            const Node &child = live.children.at(c);
            if (!hasKeys(child))
                continue; // blend has already done it, on the segment's own clock
            const auto match = ahead.constFind(child.id);
            out.children[c] = keyed(child, match != ahead.cend() ? *match.value() : child, t, span);
        }
    }
    return out;
}

Page tween(const Document &d, int index, qreal u)
{
    if (index < 0 || index >= d.pages.size())
        return Page();
    Page out = d.pages.at(index);
    if (d.mode != Mode::Keyframe || index + 1 >= d.pages.size() || u <= 0)
        return out;

    QHash<int, const Node *> next;
    for (const Layer &l : d.pages.at(index + 1).layers)
        collect(l.children, &next);

    const int span = qBound(10, out.duration, 60000);
    const int t = qRound(qBound(0.0, u, 1.0) * span);
    for (Layer &l : out.layers) {
        for (Node &n : l.children) {
            const auto match = next.constFind(n.id);
            if (match != next.cend())
                n = keyed(n, *match.value(), t, span);
            else if (hasKeys(n))
                // An object the next keyframe does not have still animates
                // through its own keys and ends where it started, because there
                // is no pose ahead of it to travel towards.
                n = keyed(n, n, t, span);
        }
    }
    return out;
}

QVector<int> sampleTimes(const Document &d, int index, int fps)
{
    QVector<int> out;
    if (index < 0 || index >= d.pages.size())
        return out;
    const int span = qBound(10, d.pages.at(index).duration, 60000);
    const int step = qMax(10, 1000 / qMax(1, fps));
    for (int at = 0; at < span; at += step)
        out.push_back(at);

    // A key at 180ms with a 40ms grid lands between two samples, and the pose
    // it was set for would never be rendered. Sampling the keys as well as the
    // grid is what keeps the file honest about the keys in it; it costs one
    // extra frame per key and no accuracy anywhere else.
    std::function<void(const Node &)> keysOf = [&](const Node &n) {
        for (const ObjectKey &k : keysIn(n, span))
            out.push_back(k.ms);
        for (const Node &c : n.children)
            keysOf(c);
    };
    for (const Layer &l : d.pages.at(index).layers) {
        for (const Node &n : l.children)
            keysOf(n);
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

Page frameAt(const Document &d, int ms)
{
    const Position pos = positionAt(d, ms);
    return tween(d, pos.index, pos.u);
}

QVector<Ghost> onionPlan(const Document &d)
{
    QVector<Ghost> out;
    if (!animated(d) || !d.anim.onionSkin || d.editingMaster)
        return out;
    const int here = d.activePage;
    // Furthest first, so they paint back to front and the nearest ghost is the
    // most opaque thing under the live frame.
    for (int back = d.anim.onionPrev; back >= 1; --back) {
        const int i = here - back;
        if (i >= 0)
            out.push_back({i, 0.45 / back});
    }
    for (int ahead = d.anim.onionNext; ahead >= 1; --ahead) {
        const int i = here + ahead;
        if (i < d.pages.size())
            out.push_back({i, 0.30 / ahead});
    }
    return out;
}

// ------------------------------------------------------------ presentation ---

qreal ratioValue(const QString &ratio)
{
    const QStringList parts = ratio.split(QLatin1Char(':'));
    if (parts.size() == 2) {
        const qreal w = parts.at(0).toDouble();
        const qreal h = parts.at(1).toDouble();
        if (w > 0 && h > 0)
            return w / h;
    }
    return 16.0 / 9.0;
}

QRectF snapToRatio(const QRectF &r, const QString &ratio)
{
    if (r.isEmpty())
        return r;
    const qreal want = ratioValue(ratio);
    QRectF out = r.normalized();
    const qreal have = out.width() / out.height();
    // Grow the short side: nothing the user framed should fall outside.
    if (have < want)
        out.setWidth(out.height() * want);
    else
        out.setHeight(out.width() / want);
    out.moveCenter(r.normalized().center());
    return out;
}

QRectF defaultCamera(const Document &d)
{
    const Page *p = d.pages.isEmpty() ? nullptr : &d.pages.first();
    const QRectF page = p ? p->rect() : QRectF(0, 0, 1024, 576);
    return snapToRatio(page, d.slideRatio);
}

int revealSteps(const Document &d, const Slide &s)
{
    const Page *page = nullptr;
    for (const Page &p : d.pages) {
        if (p.id == s.page || (s.page == 0 && !page))
            page = &p;
    }
    if (!page)
        return 1;
    if (s.reveal.compare(QStringLiteral("Progressive"), Qt::CaseInsensitive) == 0) {
        int objects = 0;
        for (const Layer &l : page->layers) {
            if (l.visible)
                objects += l.children.size();
        }
        return qMax(1, objects);
    }
    if (s.reveal.compare(QStringLiteral("Layer by layer"), Qt::CaseInsensitive) == 0) {
        int layers = 0;
        for (const Layer &l : page->layers) {
            if (l.visible)
                ++layers;
        }
        return qMax(1, layers);
    }
    return 1;
}

QVector<int> revealHidden(const Document &d, const Slide &s, int step)
{
    QVector<int> hidden;
    const int steps = revealSteps(d, s);
    if (step < 0 || steps <= 1 || step >= steps - 1)
        return hidden;

    const Page *page = nullptr;
    for (const Page &p : d.pages) {
        if (p.id == s.page || (s.page == 0 && !page))
            page = &p;
    }
    if (!page)
        return hidden;

    const bool byLayer =
            s.reveal.compare(QStringLiteral("Layer by layer"), Qt::CaseInsensitive) == 0;
    int seen = 0;
    for (const Layer &l : page->layers) {
        if (!l.visible)
            continue;
        if (byLayer) {
            if (seen > step) {
                for (const Node &n : l.children)
                    hidden.push_back(n.id);
            }
            ++seen;
            continue;
        }
        for (const Node &n : l.children) {
            if (seen > step)
                hidden.push_back(n.id);
            ++seen;
        }
    }
    return hidden;
}

int presentationDuration(const Document &d)
{
    int total = 0;
    for (int i = 0; i < d.slides.size(); ++i) {
        const Slide &s = d.slides.at(i);
        if (i > 0)
            total += transitionMsOf(s);
        total += qMax(10, s.holdMs) * qMax(1, revealSteps(d, s));
    }
    return total;
}

Shot shotAt(const Document &d, int ms)
{
    Shot shot;
    if (d.slides.isEmpty())
        return shot;

    int at = qMax(0, ms);
    for (int i = 0; i < d.slides.size(); ++i) {
        const Slide &s = d.slides.at(i);
        const int steps = qMax(1, revealSteps(d, s));
        const int trans = i > 0 ? transitionMsOf(s) : 0;
        if (at < trans) {
            const Slide &prev = d.slides.at(i - 1);
            const qreal u = qreal(at) / trans;
            shot.slide = i;
            shot.page = s.page;
            shot.revealStep = steps > 1 ? 0 : -1;
            if (s.transition.compare(QStringLiteral("Fade"), Qt::CaseInsensitive) == 0) {
                shot.camera = s.camera;
                shot.fade = u;
                return shot;
            }
            // Pan and Pan + Zoom are both a lerp of the camera rectangle; a
            // Pan holds the size, so only the centre travels.
            QRectF from = prev.camera;
            if (s.transition.compare(QStringLiteral("Pan"), Qt::CaseInsensitive) == 0) {
                from.setSize(s.camera.size());
                from.moveCenter(prev.camera.center());
            }
            shot.camera = QRectF(lerp(from.topLeft(), s.camera.topLeft(), u),
                                 QSizeF(lerp(from.width(), s.camera.width(), u),
                                        lerp(from.height(), s.camera.height(), u)));
            return shot;
        }
        at -= trans;

        const int hold = qMax(10, s.holdMs);
        const int span = hold * steps;
        if (at < span || i == d.slides.size() - 1) {
            shot.slide = i;
            shot.page = s.page;
            shot.camera = s.camera;
            shot.revealStep = steps > 1 ? qMin(steps - 1, at / hold) : -1;
            return shot;
        }
        at -= span;
    }
    return shot;
}

QVector<Still> presentationStills(const Document &d, int fps)
{
    QVector<Still> out;
    const int step = qMax(1, 1000 / qMax(1, fps));
    int clock = 0;
    for (int i = 0; i < d.slides.size(); ++i) {
        const Slide &s = d.slides.at(i);
        const int steps = qMax(1, revealSteps(d, s));
        if (i > 0) {
            const int trans = transitionMsOf(s);
            for (int at = 0; at < trans; at += step) {
                Still still;
                still.ms = qMin(step, trans - at);
                still.shot = shotAt(d, clock + at);
                out.push_back(still);
            }
            clock += trans;
        }
        const int hold = qMax(10, s.holdMs);
        for (int k = 0; k < steps; ++k) {
            Still still;
            still.ms = hold;
            still.shot = shotAt(d, clock);
            out.push_back(still);
            clock += hold;
        }
    }
    return out;
}

} // namespace Anim
