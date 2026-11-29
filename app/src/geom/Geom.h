#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>
#include <QVector>

// The arithmetic the rest of the application stands on: docs/FORMATS.md §§1–2.
//
// Qt supplies the containers (QPointF, QRectF, QTransform), so only the parts
// that are genuinely ours live here — the multiplication convention, the
// decompose/recompose pair the Transform fields read and write, the unit table,
// and the two distance tests hit-testing needs.
namespace Geom {

/** Apply @a n first, then @a m — FORMATS §2.
 *
 *  Qt's own `t1 * t2` means the opposite ("t1 first, then t2"), which is the
 *  single most dangerous difference between the two conventions. Everything in
 *  this application composes through here so the convention is stated once.
 */
inline QTransform mul(const QTransform &m, const QTransform &n)
{
    return n * m;
}

inline QTransform translate(qreal dx, qreal dy)
{
    return QTransform::fromTranslate(dx, dy);
}

inline QTransform scale(qreal sx, qreal sy)
{
    return QTransform::fromScale(sx, sy);
}

QTransform rotate(qreal degrees);

/** Pure x-shear by @a degrees — the skew half of a Decomposed on its own.
 *
 *  Shears compose additively in tan, so shearX(a) · shearX(-b) is the shear
 *  that takes b to a. That is what makes the Transform panel's Shear field a
 *  delta rather than a rebuild of the whole matrix. */
QTransform shearX(qreal degrees);

/** M = translate · rotate · skewX · scale, in that order. */
struct Decomposed
{
    QPointF translate;
    qreal rotation = 0; // degrees, counter-clockwise on screen
    qreal skewX = 0;    // degrees
    qreal scaleX = 1;
    qreal scaleY = 1;
};

/** Must round-trip losslessly over reflections and shears, not just the easy
 *  cases — FORMATS §2. */
Decomposed decompose(const QTransform &t);
QTransform recompose(const Decomposed &d);

/** A transform about a fixed point: T(c) · M · T(-c). */
QTransform about(const QTransform &m, QPointF centre);

// ------------------------------------------------------------------ units ---

// One document pixel is 1/96 inch (FORMATS §1). Units are a display concern;
// the document never stores them.
enum class Unit { Px, Mm, Cm, In, Pt, Pc };

/** Document pixels per unit. */
qreal perUnit(Unit u);

Unit unitFromName(const QString &name);
QString unitName(Unit u);

/** Shortest unit suffix for a readout: "mm", "px", … */
QString unitSuffix(Unit u);

inline qreal toUnit(qreal px, Unit u)
{
    return px / perUnit(u);
}
inline qreal fromUnit(qreal value, Unit u)
{
    return value * perUnit(u);
}

/** How many decimals a readout in this unit wants. */
int unitPrecision(Unit u);

// --------------------------------------------------------------- distances ---

qreal distanceToSegment(QPointF p, QPointF a, QPointF b);

/** Even-odd containment, as SVG's default fill rule. */
bool pointInPolygon(QPointF p, const QVector<QPointF> &poly);

/** The axis-aligned box of @a r mapped through @a t. */
QRectF mapRect(const QTransform &t, const QRectF &r);

} // namespace Geom
