#include "Geom.h"

#include <QtMath>

namespace Geom {

QTransform rotate(qreal degrees)
{
    QTransform t;
    t.rotate(degrees);
    return t;
}

QTransform shearX(qreal degrees)
{
    // Clamp short of 90°, where tan runs away and the matrix stops being
    // invertible. The Transform panel's field is bounded at ±85° for the same
    // reason, but a file can contain anything.
    const qreal d = qBound(-89.0, degrees, 89.0);
    return QTransform(1, 0, std::tan(qDegreesToRadians(d)), 1, 0, 0);
}

// The six numbers, named as FORMATS §2 names them:
//
//   x' = a·x + c·y + e        a = m11   c = m21   e = dx
//   y' = b·x + d·y + f        b = m12   d = m22   f = dy

Decomposed decompose(const QTransform &t)
{
    const qreal a = t.m11(), b = t.m12(), c = t.m21(), d = t.m22();

    Decomposed out;
    out.translate = QPointF(t.dx(), t.dy());

    // The first column is rotation · scaleX, so its length is |scaleX| and its
    // angle is the rotation.
    const qreal len = std::hypot(a, b);
    if (qFuzzyIsNull(len)) {
        // A degenerate matrix has no rotation to recover. Report the second
        // column's length and leave the rest at zero rather than return a NaN.
        out.scaleX = 0;
        out.scaleY = std::hypot(c, d);
        out.rotation = 0;
        out.skewX = 0;
        return out;
    }

    const qreal theta = std::atan2(b, a);
    const qreal cs = std::cos(theta), sn = std::sin(theta);

    // Rotate the linear part back: what is left is skewX · scale, which is
    // upper triangular, so scaleY falls straight out of it.
    const qreal c2 = cs * c + sn * d;
    const qreal d2 = -sn * c + cs * d;

    out.scaleX = len;
    out.scaleY = d2; // negative for a reflection, which is what we want back
    out.rotation = qRadiansToDegrees(theta);
    // tan(skewX) = c2 / scaleY. atan rather than atan2 so a reflection reports
    // a shear inside (-90°, 90°) instead of one 180° away from it.
    out.skewX = qFuzzyIsNull(d2) ? 0 : qRadiansToDegrees(std::atan(c2 / d2));
    return out;
}

QTransform recompose(const Decomposed &d)
{
    const qreal th = qDegreesToRadians(d.rotation);
    const qreal cs = std::cos(th), sn = std::sin(th);
    const qreal tn = std::tan(qDegreesToRadians(d.skewX));

    // rotate · skewX · scale, multiplied out.
    const qreal a = d.scaleX * cs;
    const qreal b = d.scaleX * sn;
    const qreal c = d.scaleY * (cs * tn - sn);
    const qreal dd = d.scaleY * (sn * tn + cs);

    return QTransform(a, b, c, dd, d.translate.x(), d.translate.y());
}

QTransform about(const QTransform &m, QPointF centre)
{
    return mul(translate(centre.x(), centre.y()),
               mul(m, translate(-centre.x(), -centre.y())));
}

// ------------------------------------------------------------------ units ---

qreal perUnit(Unit u)
{
    switch (u) {
    case Unit::Px:
        return 1.0;
    case Unit::Mm:
        return 96.0 / 25.4;
    case Unit::Cm:
        return 96.0 / 2.54;
    case Unit::In:
        return 96.0;
    case Unit::Pt:
        return 96.0 / 72.0;
    case Unit::Pc:
        return 16.0;
    }
    return 1.0;
}

Unit unitFromName(const QString &name)
{
    const QString n = name.trimmed().toLower();
    if (n == QLatin1String("mm"))
        return Unit::Mm;
    if (n == QLatin1String("cm"))
        return Unit::Cm;
    if (n == QLatin1String("in") || n == QLatin1String("inch"))
        return Unit::In;
    if (n == QLatin1String("pt") || n == QLatin1String("point"))
        return Unit::Pt;
    if (n == QLatin1String("pc") || n == QLatin1String("pica"))
        return Unit::Pc;
    return Unit::Px;
}

QString unitName(Unit u)
{
    switch (u) {
    case Unit::Px:
        return QStringLiteral("px");
    case Unit::Mm:
        return QStringLiteral("mm");
    case Unit::Cm:
        return QStringLiteral("cm");
    case Unit::In:
        return QStringLiteral("in");
    case Unit::Pt:
        return QStringLiteral("pt");
    case Unit::Pc:
        return QStringLiteral("pc");
    }
    return QStringLiteral("px");
}

QString unitSuffix(Unit u)
{
    return unitName(u);
}

int unitPrecision(Unit u)
{
    switch (u) {
    case Unit::Px:
    case Unit::Pt:
        return 0;
    case Unit::Mm:
        return 1;
    case Unit::Cm:
    case Unit::In:
    case Unit::Pc:
        return 2;
    }
    return 1;
}

// --------------------------------------------------------------- distances ---

qreal distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const qreal len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (qFuzzyIsNull(len2))
        return QLineF(p, a).length();

    qreal t = ((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2;
    t = qBound(0.0, t, 1.0);
    return QLineF(p, a + ab * t).length();
}

bool pointInPolygon(QPointF p, const QVector<QPointF> &poly)
{
    bool inside = false;
    const int n = poly.size();
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const QPointF &pi = poly.at(i);
        const QPointF &pj = poly.at(j);
        const bool straddles = (pi.y() > p.y()) != (pj.y() > p.y());
        if (!straddles)
            continue;
        const qreal x = pi.x() + (p.y() - pi.y()) * (pj.x() - pi.x()) / (pj.y() - pi.y());
        if (p.x() < x)
            inside = !inside;
    }
    return inside;
}

QRectF mapRect(const QTransform &t, const QRectF &r)
{
    return t.mapRect(r);
}

} // namespace Geom
