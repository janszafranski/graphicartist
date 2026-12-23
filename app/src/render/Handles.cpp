#include "Handles.h"

#include "Tokens.h"

#include <QtMath>

using namespace Doc;

namespace Handles {

QPointF pointOn(const QRectF &box, Kind k)
{
    const qreal l = box.left(), r = box.right(), t = box.top(), b = box.bottom();
    const qreal cx = box.center().x(), cy = box.center().y();
    switch (k) {
    case Kind::NW:
        return QPointF(l, t);
    case Kind::N:
        return QPointF(cx, t);
    case Kind::NE:
        return QPointF(r, t);
    case Kind::E:
        return QPointF(r, cy);
    case Kind::SE:
        return QPointF(r, b);
    case Kind::S:
        return QPointF(cx, b);
    case Kind::SW:
        return QPointF(l, b);
    case Kind::W:
        return QPointF(l, cy);
    case Kind::Rotate:
    case Kind::Pivot:
    case Kind::None:
        return QPointF(cx, cy);
    }
    return QPointF(cx, cy);
}

QPointF Frame::localFor(Kind k) const
{
    return pointOn(box, k);
}

Frame frameFor(const Document &d, const QVector<int> &ids)
{
    Frame f;
    f.ids = ids;
    if (ids.isEmpty())
        return f;

    if (ids.size() == 1) {
        const Node *n = find(d, ids.first());
        if (!n)
            return f;
        f.box = n->localBounds();
        if (f.box.isNull())
            return f;
        f.world = worldTransform(d, ids.first());
        f.single = true;
        f.valid = true;
        return f;
    }

    const QRectF box = worldBounds(d, ids);
    if (box.isNull())
        return f;
    f.box = box;
    f.world = QTransform();
    f.valid = true;
    return f;
}

QPointF screenPos(const Frame &f, const Viewport &v, Kind k)
{
    if (!f.valid)
        return QPointF();
    const QTransform toScreen = Geom::mul(v.matrix(), f.world);

    if (k == Kind::Rotate) {
        // A fixed 22px beyond the top edge, along the frame's own "up"
        // direction, so the grip stays outside a rotated frame too.
        const QPointF top = toScreen.map(f.localFor(Kind::N));
        const QPointF centre = toScreen.map(f.localFor(Kind::None));
        QPointF up = top - centre;
        const qreal len = std::hypot(up.x(), up.y());
        if (len < 1e-6)
            up = QPointF(0, -1);
        else
            up /= len;
        return top + up * kGripOffset;
    }
    return toScreen.map(f.localFor(k));
}

Kind hitHandle(const Frame &f, const Viewport &v, QPointF screenPt)
{
    if (!f.valid)
        return Kind::None;
    const Kind order[] = {Kind::Rotate, Kind::NW, Kind::NE, Kind::SE, Kind::SW,
                          Kind::N,      Kind::E,  Kind::S,  Kind::W};
    for (Kind k : order) {
        const qreal reach = (k == Kind::Rotate ? kGrip : kHandle) / 2.0 + 2;
        const QPointF c = screenPos(f, v, k);
        if (qAbs(screenPt.x() - c.x()) <= reach && qAbs(screenPt.y() - c.y()) <= reach)
            return k;
    }
    return Kind::None;
}

Kind opposite(Kind k)
{
    switch (k) {
    case Kind::NW:
        return Kind::SE;
    case Kind::N:
        return Kind::S;
    case Kind::NE:
        return Kind::SW;
    case Kind::E:
        return Kind::W;
    case Kind::SE:
        return Kind::NW;
    case Kind::S:
        return Kind::N;
    case Kind::SW:
        return Kind::NE;
    case Kind::W:
        return Kind::E;
    default:
        return Kind::None;
    }
}

Qt::CursorShape cursorFor(const Frame &f, const Viewport &v, Kind k)
{
    if (k == Kind::Rotate)
        return Qt::CrossCursor;
    if (k == Kind::None)
        return Qt::ArrowCursor;

    // Pick the cursor from where the handle actually points on screen, so a
    // rotated frame gets the arrow that matches what the drag will do.
    const QPointF c = screenPos(f, v, Kind::None);
    const QPointF h = screenPos(f, v, k);
    qreal a = qRadiansToDegrees(std::atan2(h.y() - c.y(), h.x() - c.x()));
    if (a < 0)
        a += 360;
    // atan2 grows clockwise on screen, so octant 1 (45°) points down-right.
    const int octant = int(std::round(a / 45.0)) % 8;
    static const Qt::CursorShape shapes[8] = {
        Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
        Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
    return shapes[octant];
}

void paint(QPainter *p, const Document &d, const Frame &f, const Viewport &v)
{
    if (!f.valid)
        return;

    p->save();
    p->setWorldTransform(QTransform()); // §9: steps 7–9 run in screen space
    p->setRenderHint(QPainter::Antialiasing, true);

    const QColor accent = Tokens::colour(QStringLiteral("selection"));
    const QColor fillCol = Tokens::colour(QStringLiteral("handle-fill"));
    const QColor edgeCol = Tokens::colour(QStringLiteral("handle-stroke"));

    const QTransform toScreen = Geom::mul(v.matrix(), f.world);
    QPolygonF quad;
    quad << toScreen.map(f.box.topLeft()) << toScreen.map(f.box.topRight())
         << toScreen.map(f.box.bottomRight()) << toScreen.map(f.box.bottomLeft());

    // Smart Sizing swaps which of the two outlines is the solid one, because it
    // swaps which of them the gesture is about: normally you are resizing the
    // union box and the members come along, and under Smart Sizing you are
    // resizing the members and the union box is only where they happen to
    // reach. The guide asks for the box to "change appearance to signify it is
    // active", and reversing the two is a change that says *what* is active
    // rather than merely that something is.
    //
    // With a primary member the handles below sit on *its* box, so `quad` is
    // that member and the union is drawn here from the members instead: the
    // bounding box is still on screen, dashed, but it is only where the
    // selection reaches — nothing on it is a handle.
    p->setBrush(Qt::NoBrush);
    if (f.primary) {
        const QRectF all = worldBounds(d, f.ids);
        const QTransform m = v.matrix();
        p->setPen(QPen(accent, 1, Qt::DashLine));
        p->drawPolygon(QPolygonF() << m.map(all.topLeft()) << m.map(all.topRight())
                                   << m.map(all.bottomRight()) << m.map(all.bottomLeft()));
        // The marker: the member you are sizing from, twice the weight of the
        // others, so "this is the one" reads before you reach for a handle.
        p->setPen(QPen(accent, 2));
    } else {
        p->setPen(f.smart ? QPen(accent, 1, Qt::DashLine) : QPen(accent, 1));
    }
    p->drawPolygon(quad);

    // Several selected: outline each member as well as the union box.
    if (!f.single) {
        QPen member(accent, 1, f.smart ? Qt::SolidLine : Qt::DotLine);
        p->setPen(member);
        for (int id : f.ids) {
            const Node *n = find(d, id);
            if (!n)
                continue;
            const QTransform t = Geom::mul(v.matrix(), worldTransform(d, id));
            QPolygonF q;
            const QRectF b = n->localBounds();
            q << t.map(b.topLeft()) << t.map(b.topRight()) << t.map(b.bottomRight())
              << t.map(b.bottomLeft());
            p->drawPolygon(q);
        }
    }

    // The rotation grip and its tether.
    const QPointF grip = screenPos(f, v, Kind::Rotate);
    p->setPen(QPen(accent, 1));
    p->drawLine(screenPos(f, v, Kind::N), grip);
    p->setBrush(fillCol);
    p->setPen(QPen(edgeCol, 1));
    p->drawEllipse(grip, kGrip / 2.0, kGrip / 2.0);

    const Kind handles[] = {Kind::NW, Kind::N, Kind::NE, Kind::E,
                            Kind::SE, Kind::S, Kind::SW, Kind::W};
    p->setRenderHint(QPainter::Antialiasing, false);
    for (Kind k : handles) {
        const QPointF c = screenPos(f, v, k);
        const QRectF r(std::round(c.x()) - kHandle / 2, std::round(c.y()) - kHandle / 2, kHandle,
                       kHandle);
        // Filled with the accent under Smart Sizing: the dashed box above reads
        // as *less* at a glance, and on its own it could be mistaken for a
        // selection that is somehow weaker rather than a mode that is on.
        p->setBrush(f.smart ? accent : fillCol);
        p->setPen(QPen(edgeCol, 1));
        p->drawRect(r);
    }

    p->restore();
}

} // namespace Handles
