#include "Anim.h"

#include "geom/Geom.h"

#include <QHash>
#include <QtMath>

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

/** The short way round. 350° → 10° is +20°, not −340° (FORMATS §21.3). */
qreal lerpAngle(qreal a, qreal b, qreal u)
{
    qreal delta = std::fmod(b - a + 540.0, 360.0) - 180.0;
    return a + delta * u;
}

QColor lerp(const QColor &a, const QColor &b, qreal u)
{
    const auto mix = [u](int x, int y) { return qRound(lerp(x, y, u)); };
    return QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()),
                  mix(a.alpha(), b.alpha()));
}

qreal ease(const Node &n, const QString &attribute, qreal u)
{
    const auto it = n.easing.constFind(attribute);
    return it == n.easing.cend() ? u : it->at(u);
}

/** Two paths can morph only when they have the same command structure. */
bool sameStructure(const QVector<PathCmd> &a, const QVector<PathCmd> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i).k != b.at(i).k)
            return false;
    }
    return true;
}

Paint blendPaint(const Paint &a, const Paint &b, qreal uColour, qreal uAlpha)
{
    Paint out = a;
    if (a.kind != b.kind)
        return out; // a gradient cannot become a solid halfway
    out.colour = lerp(a.colour, b.colour, uColour);
    out.alpha = lerp(a.alpha, b.alpha, uAlpha);
    out.from = lerp(a.from, b.from, uColour);
    out.to = lerp(a.to, b.to, uColour);
    if (a.stops.size() == b.stops.size()) {
        for (int i = 0; i < out.stops.size(); ++i) {
            out.stops[i].at = lerp(a.stops.at(i).at, b.stops.at(i).at, uColour);
            out.stops[i].colour = lerp(a.stops.at(i).colour, b.stops.at(i).colour, uColour);
            out.stops[i].alpha = lerp(a.stops.at(i).alpha, b.stops.at(i).alpha, uAlpha);
        }
    }
    return out;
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
    Node out = a;
    if (!a.tween || a.type != b.type || u <= 0)
        return out;
    if (u >= 1)
        u = 1;

    // Transform, through the decomposition — never the raw matrix.
    const Geom::Decomposed da = Geom::decompose(a.t);
    const Geom::Decomposed db = Geom::decompose(b.t);
    Geom::Decomposed mix;
    mix.translate = lerp(da.translate, db.translate, ease(a, QStringLiteral("Position"), u));
    const qreal us = ease(a, QStringLiteral("Scale"), u);
    mix.scaleX = lerp(da.scaleX, db.scaleX, us);
    mix.scaleY = lerp(da.scaleY, db.scaleY, us);
    mix.rotation = lerpAngle(da.rotation, db.rotation, ease(a, QStringLiteral("Rotation"), u));
    mix.skewX = lerp(da.skewX, db.skewX, ease(a, QStringLiteral("Skew"), u));
    out.t = Geom::recompose(mix);

    const qreal ut = ease(a, QStringLiteral("Transparency"), u);
    out.opacity = lerp(a.opacity, b.opacity, ut);

    const qreal uc = ease(a, QStringLiteral("Colour"), u);
    out.fill = blendPaint(a.fill, b.fill, uc, ut);
    out.stroke.paint = blendPaint(a.stroke.paint, b.stroke.paint, uc, ut);
    out.stroke.width = lerp(a.stroke.width, b.stroke.width, us);

    // Geometry — the Morph attribute. A rect growing is as much a morph as a
    // path's points moving.
    const qreal um = ease(a, QStringLiteral("Morph"), u);
    out.w = lerp(a.w, b.w, um);
    out.h = lerp(a.h, b.h, um);
    out.rx = lerp(a.rx, b.rx, um);
    out.p1 = lerp(a.p1, b.p1, um);
    out.p2 = lerp(a.p2, b.p2, um);
    if (sameStructure(a.cmds, b.cmds)) {
        for (int i = 0; i < out.cmds.size(); ++i) {
            out.cmds[i].c1 = lerp(a.cmds.at(i).c1, b.cmds.at(i).c1, um);
            out.cmds[i].c2 = lerp(a.cmds.at(i).c2, b.cmds.at(i).c2, um);
            out.cmds[i].p = lerp(a.cmds.at(i).p, b.cmds.at(i).p, um);
        }
    }

    if (a.type == NodeType::Group) {
        QHash<int, const Node *> next;
        collect(b.children, &next);
        for (Node &child : out.children) {
            const auto match = next.constFind(child.id);
            if (match != next.cend())
                child = blend(child, *match.value(), u);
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

    for (Layer &l : out.layers) {
        for (Node &n : l.children) {
            const auto match = next.constFind(n.id);
            if (match != next.cend())
                n = blend(n, *match.value(), u);
        }
    }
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
