#include "Warp.h"

#include "geom/Geom.h"

#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <QtMath>

#include <array>
#include <cmath>
#include <functional>

namespace Doc {
namespace {

/** The sides of the control net. Four is the Bézier patch's own degree plus
 *  one: three control points along an edge is a quadratic, which cannot make
 *  an S-bend, and five is a second mechanism (knots) for the same job. */
constexpr int kMeshSide = 4;
constexpr int kMeshPoints = kMeshSide * kMeshSide;

bool sameArea(const QRectF &r)
{
    return r.width() > 1e-9 && r.height() > 1e-9;
}

std::array<qreal, 4> bernstein(qreal t)
{
    const qreal s = 1.0 - t;
    return {s * s * s, 3 * t * s * s, 3 * t * t * s, t * t * t};
}

/** The box's corners, clockwise from the top-left. The one place that order is
 *  written down; every corner list in the application is in it. */
QPolygonF boxQuad(const QRectF &b)
{
    return QPolygonF({b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()});
}

/** The projective map from the box to the warp's four corners, or false when
 *  the quad is degenerate — collapsed to a line, or folded over itself.
 *
 *  A quad Qt cannot solve means the warp maps *nothing*: the artwork comes
 *  through unchanged. Drawing the garbage an unsolvable matrix produces would
 *  lose the drawing to a drag that went one pixel too far. */
bool quadMap(const Warp &w, QTransform *out)
{
    const QVector<QPointF> q = warpQuad(w);
    if (q.size() != 4)
        return false;
    return QTransform::quadToQuad(boxQuad(w.box), QPolygonF(q), *out);
}

/** @a src flattened and taken point by point through @a fn, cutting any
 *  segment longer than @a longest into pieces no longer than that. @a longest
 *  of 0 subdivides nothing.
 *
 *  §29.5's polyline, in the one place that makes it: `warpPath` and
 *  `WarpChain::map` are the same walk over a different mapping, and having
 *  written it twice once is why it is a function. */
QPainterPath mapPolylines(const QPainterPath &src, qreal longest,
                          const std::function<QPointF(QPointF)> &fn)
{
    QPainterPath out;
    out.setFillRule(src.fillRule());
    for (const QPolygonF &poly : src.toSubpathPolygons()) {
        if (poly.size() < 2)
            continue;
        const bool closed = poly.isClosed();
        const int last = closed ? poly.size() - 1 : poly.size();
        const auto edge = [&](QPointF a, QPointF b) {
            if (longest > 0) {
                const int cuts = int(QLineF(a, b).length() / longest);
                for (int k = 1; k < cuts; ++k)
                    out.lineTo(fn(a + (b - a) * (qreal(k) / cuts)));
            }
            out.lineTo(fn(b));
        };
        out.moveTo(fn(poly.first()));
        for (int i = 1; i < last; ++i)
            edge(poly.at(i - 1), poly.at(i));
        if (closed) {
            edge(poly.at(last - 1), poly.first());
            out.closeSubpath();
        }
    }
    return out;
}

/** The segment length a mesh over @a box wants, in @a box's own space: a
 *  sixty-fourth of the box, because a patch bends an edge a quad leaves
 *  straight. */
qreal meshStep(const QRectF &box)
{
    return qMax(qMax(box.width(), box.height()) / 64.0, 0.25);
}

/** @a t's own uniform scale — the geometric mean, so a non-uniform one does
 *  not favour an axis. */
qreal scaleOf(const QTransform &t)
{
    const Geom::Decomposed d = Geom::decompose(t);
    return qMax(1e-9, std::sqrt(qAbs(d.scaleX * d.scaleY)));
}

/** The rectangle as a path, for anything that has to warp a box rather than a
 *  point: the *outline* goes through the mapping, because a transformed
 *  rectangle is not where a warped one lands. */
QPainterPath rectPath(const QRectF &r)
{
    QPainterPath p;
    p.addRect(r);
    return p;
}

/** How many cells a side `warpImage` cuts an envelope-warped frame into.
 *  Twenty-four is the number at which the straight-edged cells stop being
 *  visible against the patch they approximate at 100%; the cost is 576 small
 *  images, and a warped photograph is not something a page has fifty of. */
constexpr int kImageCells = 24;

} // namespace

bool Warp::operator==(const Warp &o) const
{
    return kind == o.kind && box == o.box && pts == o.pts && qFuzzyCompare(rx + 1, o.rx + 1)
            && qFuzzyCompare(ry + 1, o.ry + 1) && qFuzzyCompare(rz + 1, o.rz + 1)
            && qFuzzyCompare(distance, o.distance) && preset == o.preset;
}

QString warpKindName(Warp::Kind k)
{
    switch (k) {
    case Warp::Perspective:
        return QStringLiteral("perspective");
    case Warp::Mesh:
        return QStringLiteral("mesh");
    case Warp::Rotate:
        return QStringLiteral("rotate");
    case Warp::None:
        break;
    }
    return QStringLiteral("none");
}

bool warpKindFromName(const QString &name, Warp::Kind *out)
{
    for (Warp::Kind k : {Warp::None, Warp::Perspective, Warp::Mesh, Warp::Rotate}) {
        if (warpKindName(k) == name) {
            if (out)
                *out = k;
            return true;
        }
    }
    return false;
}

bool warpActive(const Warp &w)
{
    if (w.kind == Warp::None || !sameArea(w.box))
        return false;
    if (w.kind == Warp::Perspective)
        return w.pts.size() == 4;
    if (w.kind == Warp::Mesh)
        return w.pts.size() == kMeshPoints;
    return true; // Rotate carries no points to be the wrong length
}

QVector<QPointF> warpQuad(const Warp &w)
{
    if (!warpActive(w) || w.kind == Warp::Mesh)
        return {};
    if (w.kind == Warp::Perspective)
        return w.pts;

    // Instant 3D. The box's corners are lifted into space, turned, and divided
    // through by their depth — which is all perspective is.
    //
    // Z first, then X, then Y: the in-plane spin happens to the object, and the
    // two tips then happen to the *view* of it. Turning them the other way
    // round makes the two angle fields interact, so dragging the tip handle
    // would move the spin.
    const QPointF c = w.box.center();
    const qreal hw = w.box.width() / 2, hh = w.box.height() / 2;
    const qreal ax = qDegreesToRadians(w.rx), ay = qDegreesToRadians(w.ry);
    // The eye distance is in box widths of the *larger* side. Measured against
    // the width alone, a tall thin object would be flung through the eye by a
    // perfectly ordinary setting.
    const qreal reach = qMax(w.box.width(), w.box.height());
    // Never closer than one box: the furthest corner is half a diagonal deep,
    // which is at most 0.71 boxes, so this is what keeps the divisor positive
    // and the projection finite at every angle.
    const qreal eye = qMax(1.0, w.distance) * reach;

    const QTransform spin = Geom::rotate(w.rz);
    QVector<QPointF> out;
    out.reserve(4);
    for (const QPointF &corner : {QPointF(-hw, -hh), QPointF(hw, -hh), QPointF(hw, hh),
                                  QPointF(-hw, hh)}) {
        const QPointF s = spin.map(corner);
        qreal x = s.x(), y = s.y(), z = 0;

        // x: the top edge goes away from you for a positive angle, because a
        // point above the centre has a negative y with the screen's axis.
        const qreal y1 = y * std::cos(ax) + z * std::sin(ax);
        const qreal z1 = -y * std::sin(ax) + z * std::cos(ax);
        y = y1;
        z = z1;

        // y: the left edge goes away from you for a positive angle.
        const qreal x1 = x * std::cos(ay) + z * std::sin(ay);
        const qreal z2 = -x * std::sin(ay) + z * std::cos(ay);
        x = x1;
        z = z2;

        const qreal k = eye / (eye + z);
        out.push_back(c + QPointF(x * k, y * k));
    }
    return out;
}

QVector<QPointF> meshLattice(const QRectF &box)
{
    QVector<QPointF> pts;
    pts.reserve(kMeshPoints);
    for (int j = 0; j < kMeshSide; ++j) {
        for (int i = 0; i < kMeshSide; ++i) {
            pts.push_back(QPointF(box.left() + box.width() * i / (kMeshSide - 1),
                                  box.top() + box.height() * j / (kMeshSide - 1)));
        }
    }
    return pts;
}

QStringList meshPresets()
{
    return {QStringLiteral("Envelope"), QStringLiteral("Arch"),  QStringLiteral("Arch Down"),
            QStringLiteral("Bulge"),    QStringLiteral("Pinch"), QStringLiteral("Flag"),
            QStringLiteral("Fisheye")};
}

QVector<QPointF> meshPreset(const QString &name, const QRectF &box)
{
    QVector<QPointF> pts = meshLattice(box);
    if (!sameArea(box))
        return pts;
    const qreal w = box.width(), h = box.height();

    // Each preset moves the lattice and nothing else, so an object can be
    // dragged on from a preset rather than starting again — the preset is a
    // starting net, not a mode.
    const auto at = [&pts](int i, int j) -> QPointF & { return pts[j * kMeshSide + i]; };
    const auto colShift = [&](int i, qreal dx) {
        for (int j = 0; j < kMeshSide; ++j)
            at(i, j).rx() += dx;
    };

    if (name == QStringLiteral("Arch")) {
        // The two middle columns of the top row lifted, the bottom row flat:
        // text on an arch, with its feet still on the line.
        at(1, 0).ry() -= h * 0.42;
        at(2, 0).ry() -= h * 0.42;
        at(1, 1).ry() -= h * 0.20;
        at(2, 1).ry() -= h * 0.20;
    } else if (name == QStringLiteral("Arch Down")) {
        at(1, 3).ry() += h * 0.42;
        at(2, 3).ry() += h * 0.42;
        at(1, 2).ry() += h * 0.20;
        at(2, 2).ry() += h * 0.20;
    } else if (name == QStringLiteral("Bulge")) {
        // Both edges pushed out, so the middle swells and the corners stay.
        at(1, 0).ry() -= h * 0.28;
        at(2, 0).ry() -= h * 0.28;
        at(1, 3).ry() += h * 0.28;
        at(2, 3).ry() += h * 0.28;
        colShift(0, -w * 0.04);
        colShift(3, w * 0.04);
    } else if (name == QStringLiteral("Pinch")) {
        at(1, 0).ry() += h * 0.22;
        at(2, 0).ry() += h * 0.22;
        at(1, 3).ry() -= h * 0.22;
        at(2, 3).ry() -= h * 0.22;
    } else if (name == QStringLiteral("Flag")) {
        // One wave along the length, every row riding it together.
        for (int j = 0; j < kMeshSide; ++j) {
            at(1, j).ry() -= h * 0.22;
            at(2, j).ry() += h * 0.22;
        }
    } else if (name == QStringLiteral("Fisheye")) {
        // The four inner points pushed out from the centre, the frame left
        // alone: the middle magnifies and the edges crowd.
        at(1, 1) += QPointF(-w * 0.18, -h * 0.18);
        at(2, 1) += QPointF(w * 0.18, -h * 0.18);
        at(1, 2) += QPointF(-w * 0.18, h * 0.18);
        at(2, 2) += QPointF(w * 0.18, h * 0.18);
    }
    return pts;
}

QPointF warpPoint(const Warp &w, QPointF p)
{
    if (!warpActive(w))
        return p;
    const qreal u = (p.x() - w.box.left()) / w.box.width();
    const qreal v = (p.y() - w.box.top()) / w.box.height();

    if (w.kind == Warp::Mesh) {
        const std::array<qreal, 4> bu = bernstein(u);
        const std::array<qreal, 4> bv = bernstein(v);
        qreal x = 0, y = 0;
        for (int j = 0; j < kMeshSide; ++j) {
            for (int i = 0; i < kMeshSide; ++i) {
                const qreal k = bu[i] * bv[j];
                x += k * w.pts[j * kMeshSide + i].x();
                y += k * w.pts[j * kMeshSide + i].y();
            }
        }
        return QPointF(x, y);
    }

    QTransform t;
    if (!quadMap(w, &t))
        return p;
    return t.map(p);
}

QPainterPath warpPath(const QPainterPath &src, const Warp &w)
{
    if (!warpActive(w) || src.isEmpty())
        return src;

    QTransform quad;
    const bool isMesh = w.kind == Warp::Mesh;
    if (!isMesh && !quadMap(w, &quad))
        return src;

    // A patch bends a straight line and a quad does not, so only a mesh has to
    // break one up. Subdividing under a perspective warp as well would be
    // forty times the points for an identical result, every repaint.
    const qreal longest = isMesh ? meshStep(w.box) : 0.0;

    return mapPolylines(src, longest, [&](QPointF p) {
        return isMesh ? warpPoint(w, p) : quad.map(p);
    });
}

// ------------------------------------------------------------------ chains ---
// FORMATS §29.10. A group's warp, conjugated into each child's own space.

WarpChain WarpChain::with(const Warp &w, const QTransform &up) const
{
    WarpChain out;
    out.levels.reserve(levels.size() + 1);

    // A level that cannot be inverted is dropped rather than guessed at: `up`
    // collapsed to a line means the child has no inside left to map, and the
    // same singular matrix would be in every level below it anyway.
    const auto push = [&out](const QTransform &u, const Warp &warp) {
        bool ok = false;
        const QTransform down = u.inverted(&ok);
        if (ok && warpActive(warp))
            out.levels.push_back({u, down, warp});
    };

    push(up, w);
    for (const Level &l : levels)
        push(Geom::mul(l.up, up), l.w);
    return out;
}

QPointF WarpChain::map(QPointF p) const
{
    for (const Level &l : levels)
        p = l.down.map(warpPoint(l.w, l.up.map(p)));
    return p;
}

QPainterPath WarpChain::map(const QPainterPath &src) const
{
    if (levels.isEmpty() || src.isEmpty())
        return src;

    // One matrix when there is one: an all-quad chain still has to be sampled
    // rather than applied to control points (§29.5), but it does not have to
    // be subdivided, because the composition of straight-line-preserving maps
    // preserves straight lines too.
    QTransform one;
    if (warpChainTransform(*this, &one))
        return mapPolylines(src, 0.0, [&one](QPointF p) { return one.map(p); });

    // An envelope anywhere in the chain bends every edge. The step is the
    // finest any level asks for, measured in that level's space and brought
    // down into this one — a mesh on a group scaled to a tenth wants ten times
    // the sampling in the child's own units, and the whole reason the chain
    // carries `up` is that it can work that out.
    qreal longest = 0;
    for (const Level &l : levels) {
        if (l.w.kind != Warp::Mesh)
            continue;
        const qreal want = meshStep(l.w.box) / scaleOf(l.up);
        longest = longest <= 0 ? want : qMin(longest, want);
    }
    return mapPolylines(src, longest, [this](QPointF p) { return map(p); });
}

QRectF WarpChain::mapRect(const QRectF &r) const
{
    if (levels.isEmpty() || !r.isValid())
        return r;
    return map(rectPath(r)).boundingRect();
}

QPointF WarpChain::unmap(QPointF p) const
{
    if (levels.isEmpty())
        return p;

    QTransform one;
    if (warpChainTransform(*this, &one)) {
        bool ok = false;
        const QTransform back = one.inverted(&ok);
        return ok ? back.map(p) : p;
    }

    // Twelve passes, which on the presets here lands inside a hundredth of a
    // pixel in three or four; the rest are for a hand-dragged net. Bailing out
    // when it is close enough keeps a drag's cost off the iteration count.
    QPointF guess = p;
    for (int i = 0; i < 12; ++i) {
        const QPointF err = p - map(guess);
        if (std::hypot(err.x(), err.y()) < 1e-4)
            break;
        guess += err;
    }
    return guess;
}

bool warpChainTransform(const WarpChain &c, QTransform *out)
{
    QTransform acc;
    for (const WarpChain::Level &l : c.levels) {
        if (l.w.kind == Warp::Mesh)
            return false;
        QTransform q;
        if (!quadMap(l.w, &q))
            continue; // unsolvable: maps nothing, exactly as warpPoint does
        acc = Geom::mul(Geom::mul(l.down, Geom::mul(q, l.up)), acc);
    }
    if (out)
        *out = acc;
    return true;
}

void warpImage(QPainter *p, const QImage &img, const QRectF &frame, const WarpChain &chain)
{
    if (img.isNull() || frame.width() <= 0 || frame.height() <= 0)
        return;
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (chain.isEmpty()) {
        p->drawImage(frame, img);
        return;
    }

    // A projective map is exactly what texture-mapping a quad is, and Qt's
    // painter takes one, so a perspective or an Instant 3D turn is one call
    // and is not approximated anywhere.
    QTransform one;
    if (warpChainTransform(chain, &one)) {
        p->save();
        p->setTransform(one, true);
        p->drawImage(frame, img);
        p->restore();
        return;
    }

    // An envelope, cell by cell. Each cell is small enough that the quad
    // through its four mapped corners is indistinguishable from the patch over
    // it, which is the same bargain §29.5 makes for an outline.
    //
    // Two things stop the grid showing as a lattice of hairlines. The source
    // rectangle is grown by a pixel each way so neighbouring cells overlap
    // instead of meeting, and the clip is the cell's own quad so that overlap
    // cannot spill past it.
    const qreal sx = img.width() / frame.width();
    const qreal sy = img.height() / frame.height();
    for (int j = 0; j < kImageCells; ++j) {
        for (int i = 0; i < kImageCells; ++i) {
            const QRectF cell(frame.left() + frame.width() * i / kImageCells,
                              frame.top() + frame.height() * j / kImageCells,
                              frame.width() / kImageCells, frame.height() / kImageCells);
            const QPolygonF quad({chain.map(cell.topLeft()), chain.map(cell.topRight()),
                                  chain.map(cell.bottomRight()), chain.map(cell.bottomLeft())});
            QTransform t;
            if (!QTransform::quadToQuad(boxQuad(cell), quad, t))
                continue; // a collapsed cell draws nothing, as §29.7 says

            const QRectF grown = cell.adjusted(-1 / sx, -1 / sy, 1 / sx, 1 / sy);
            const QRectF src = QRectF((grown.left() - frame.left()) * sx,
                                      (grown.top() - frame.top()) * sy, grown.width() * sx,
                                      grown.height() * sy)
                                       .intersected(QRectF(QPointF(0, 0), img.size()));
            if (src.isEmpty())
                continue;
            // The destination follows whatever the intersection left, so a
            // cell at the frame's edge is not stretched by the pixel of bleed
            // it could not have.
            const QRectF dst(frame.left() + src.left() / sx, frame.top() + src.top() / sy,
                             src.width() / sx, src.height() / sy);

            QPainterPath clip;
            clip.addPolygon(quad);
            clip.closeSubpath();
            p->save();
            p->setClipPath(clip, Qt::IntersectClip);
            p->setTransform(t, true);
            p->drawImage(dst, img, src);
            p->restore();
        }
    }
}

QImage warpedImage(const QImage &img, const QRectF &frame, const WarpChain &chain, qreal scale,
                   QRectF *at)
{
    const QRectF box = chain.mapRect(frame);
    if (at)
        *at = box;
    const QSize pixels(int(std::ceil(box.width() * scale)), int(std::ceil(box.height() * scale)));
    if (img.isNull() || box.isEmpty() || pixels.width() < 1 || pixels.height() < 1)
        return QImage();

    QImage out(pixels, QImage::Format_ARGB32_Premultiplied);
    if (out.isNull())
        return QImage();
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(scale, scale);
    p.translate(-box.topLeft());
    warpImage(&p, img, frame, chain);
    p.end();
    return out;
}

} // namespace Doc
