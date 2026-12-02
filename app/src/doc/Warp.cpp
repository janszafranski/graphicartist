#include "Warp.h"

#include "geom/Geom.h"

#include <QPolygonF>
#include <QtMath>

#include <array>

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
    const qreal longest = isMesh ? qMax(qMax(w.box.width(), w.box.height()) / 64.0, 0.25) : 0.0;

    const auto mapped = [&](QPointF p) {
        if (!isMesh)
            return quad.map(p);
        return warpPoint(w, p);
    };

    QPainterPath out;
    out.setFillRule(src.fillRule());
    for (const QPolygonF &poly : src.toSubpathPolygons()) {
        if (poly.size() < 2)
            continue;
        const bool closed = poly.isClosed();
        const int last = closed ? poly.size() - 1 : poly.size();
        out.moveTo(mapped(poly.first()));
        for (int i = 1; i < last; ++i) {
            const QPointF a = poly.at(i - 1), b = poly.at(i);
            if (longest > 0) {
                const qreal len = QLineF(a, b).length();
                const int cuts = int(len / longest);
                for (int k = 1; k < cuts; ++k)
                    out.lineTo(mapped(a + (b - a) * (qreal(k) / cuts)));
            }
            out.lineTo(mapped(b));
        }
        if (closed) {
            if (longest > 0) {
                const QPointF a = poly.at(last - 1), b = poly.first();
                const qreal len = QLineF(a, b).length();
                const int cuts = int(len / longest);
                for (int k = 1; k < cuts; ++k)
                    out.lineTo(mapped(a + (b - a) * (qreal(k) / cuts)));
            }
            out.closeSubpath();
        }
    }
    return out;
}

} // namespace Doc
