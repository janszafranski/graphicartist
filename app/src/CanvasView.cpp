#include "CanvasView.h"

#include "Tokens.h"
#include "doc/Shapes.h"
#include "render/Scene.h"

#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QtMath>

using namespace Doc;

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** Tokens §3.8: a hairline lands on a device pixel, not between two. */
qreal hairline(QPainter *p)
{
    const qreal dpr = p->device()->devicePixelRatio();
    return dpr >= 2 ? 0.25 : 0.5;
}

constexpr qreal kMinDrag = 3.0; // screen px before a press counts as a drag

} // namespace

// ------------------------------------------------------------------ ruler ---

Ruler::Ruler(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent)
    , m_orientation(orientation)
{
    const int thickness = tk("region-ruler");
    if (orientation == Qt::Horizontal)
        setFixedHeight(thickness);
    else
        setFixedWidth(thickness);
    setObjectName(QStringLiteral("ruler"));
}

void Ruler::setViewport(qreal zoom, qreal docAtZero, Geom::Unit unit, qreal pageExtent)
{
    if (qFuzzyCompare(m_zoom, zoom) && qFuzzyCompare(m_doc0 + 1, docAtZero + 1) && m_unit == unit
        && qFuzzyCompare(m_pageExtent + 1, pageExtent + 1))
        return;
    m_zoom = zoom;
    m_doc0 = docAtZero;
    m_unit = unit;
    m_pageExtent = pageExtent;
    update();
}

void Ruler::setCursor(int pos)
{
    if (m_cursor == pos)
        return;
    m_cursor = pos;
    update();
}

void Ruler::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool horizontal = m_orientation == Qt::Horizontal;
    const int length = horizontal ? width() : height();
    const int thickness = horizontal ? height() : width();
    const qreal half = hairline(&p);

    p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-chrome")));

    // The page's own extent reads lighter than the pasteboard either side of it.
    const qreal pageStart = (0 - m_doc0) * m_zoom;
    const qreal pageEnd = (m_pageExtent - m_doc0) * m_zoom;
    QRectF pageBand = horizontal ? QRectF(pageStart, 0, pageEnd - pageStart, thickness)
                                 : QRectF(0, pageStart, thickness, pageEnd - pageStart);
    p.fillRect(pageBand, Tokens::colour(QStringLiteral("surface-raised")));

    // Choose a major division that leaves at least 48px between numerals, from
    // the 1-2-5 sequence in the document's own unit.
    const qreal perUnit = Geom::perUnit(m_unit) * m_zoom; // screen px per unit
    qreal step = 1;
    const qreal steps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    for (qreal s : steps) {
        step = s;
        if (s * perUnit >= 48)
            break;
    }
    const qreal majorPx = step * perUnit;
    const int minors = step >= 2 ? (int(step) % 5 == 0 ? 5 : int(step) % 2 == 0 ? 2 : 1) : 1;

    const QColor tick = Tokens::colour(QStringLiteral("text-faint"));
    const QColor text = Tokens::colour(QStringLiteral("text-muted"));
    p.setFont(Tokens::uiFont(tk("type-micro-size")));

    const qreal firstUnit = std::floor(Geom::toUnit(m_doc0, m_unit) / step) * step;
    for (int i = 0;; ++i) {
        const qreal unitValue = firstUnit + i * step;
        const qreal pos = (Geom::fromUnit(unitValue, m_unit) - m_doc0) * m_zoom;
        if (pos > length + majorPx)
            break;
        if (i > 4000)
            break; // a wildly zoomed-out view must not spin here

        for (int m = 0; m < minors; ++m) {
            const qreal at = pos + majorPx * m / minors + half;
            if (at < 0 || at > length)
                continue;
            const int len = m == 0 ? 7 : 3;
            p.setPen(QPen(tick, 1));
            if (horizontal)
                p.drawLine(QPointF(at, thickness - len), QPointF(at, thickness));
            else
                p.drawLine(QPointF(thickness - len, at), QPointF(thickness, at));
        }

        if (pos < -majorPx || pos > length)
            continue;
        const QString label = QString::number(unitValue, 'f', step < 1 ? 1 : 0);
        p.setPen(text);
        if (horizontal) {
            p.drawText(QRectF(pos + 2, 1, majorPx - 2, thickness - 8),
                       Qt::AlignLeft | Qt::AlignVCenter, label);
        } else {
            p.save();
            p.translate(1, pos + majorPx - 2);
            p.rotate(-90);
            p.drawText(QRectF(0, 0, majorPx - 2, thickness - 8),
                       Qt::AlignLeft | Qt::AlignVCenter, label);
            p.restore();
        }
    }

    if (m_cursor >= 0) {
        p.setPen(QPen(Tokens::colour(QStringLiteral("accent")), 1));
        const qreal pos = m_cursor + half;
        if (horizontal)
            p.drawLine(QPointF(pos, 0), QPointF(pos, thickness));
        else
            p.drawLine(QPointF(0, pos), QPointF(thickness, pos));
    }

    p.setPen(QPen(Tokens::colour(QStringLiteral("border")), 1));
    if (horizontal)
        p.drawLine(QPointF(0, thickness - half), QPointF(length, thickness - half));
    else
        p.drawLine(QPointF(thickness - half, 0), QPointF(thickness - half, length));
}

// ------------------------------------------------------------- canvasview ---

CanvasView::CanvasView(Editor *editor, QWidget *parent)
    : QWidget(parent)
    , m_editor(editor)
{
    setObjectName(QStringLiteral("canvas"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(320, 240); // §2.2

    connect(m_editor, &Editor::changed, this, [this] { update(); });
    m_stroke.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
    m_stroke.width = 1;
}

QRect CanvasView::pageRect() const
{
    const Page *page = m_editor->doc().page();
    if (!page)
        return QRect();
    const QRectF r(screenAt(QPointF(0, 0)), screenAt(QPointF(page->width, page->height)));
    return r.toAlignedRect();
}

bool CanvasView::showGrid() const
{
    return m_editor->doc().grid.visible;
}

void CanvasView::setShowGrid(bool on)
{
    m_editor->setGridVisible(on);
}

void CanvasView::setShowMargins(bool on)
{
    m_margins = on;
    update();
}

void CanvasView::setShowGuides(bool on)
{
    m_guides = on;
    m_editor->setGuidesVisible(on);
    update();
}

void CanvasView::setTool(const QString &toolId)
{
    if (m_penActive)
        finishPen(false);

    m_toolId = toolId;
    m_shapeId.clear();
    m_drag = Drag::None;

    static const QHash<QString, Mode> direct = {
        {QStringLiteral("pointer"), Mode::Select},
        {QStringLiteral("node"), Mode::NodeEdit},
        {QStringLiteral("rotate"), Mode::Rotate},
        {QStringLiteral("pan"), Mode::Pan},
        {QStringLiteral("zoom"), Mode::Zoom},
        {QStringLiteral("straight-line"), Mode::Line},
        {QStringLiteral("pencil"), Mode::Pencil},
        {QStringLiteral("pen"), Mode::Pen},
        {QStringLiteral("b-spline"), Mode::Pen},
        {QStringLiteral("fill"), Mode::Fill},
        {QStringLiteral("colour-picker"), Mode::Picker},
    };

    if (direct.contains(toolId)) {
        m_mode = direct.value(toolId);
    } else if (toolId == QLatin1String("smart-shapes")) {
        m_mode = Mode::Shape;
        m_shapeId = QStringLiteral("square");
    } else if (Shapes::exists(toolId)) {
        m_mode = Mode::Shape;
        m_shapeId = toolId;
    } else {
        m_mode = Mode::Inert;
    }

    switch (m_mode) {
    case Mode::Pan:
        setCursor(Qt::OpenHandCursor);
        break;
    case Mode::Zoom:
    case Mode::Picker:
        setCursor(Qt::CrossCursor);
        break;
    case Mode::Shape:
    case Mode::Line:
    case Mode::Pencil:
    case Mode::Pen:
        setCursor(Qt::CrossCursor);
        break;
    default:
        setCursor(Qt::ArrowCursor);
        break;
    }
    update();
}

void CanvasView::setFillPaint(const Paint &p)
{
    m_fill = p;
    if (!m_editor->selection().isEmpty())
        m_editor->setFill(p);
}

void CanvasView::setStrokeStyle(const Stroke &s)
{
    m_stroke = s;
    if (!m_editor->selection().isEmpty()) {
        m_editor->setStrokePaint(s.paint);
        m_editor->setStrokeWidth(s.width);
    }
}

void CanvasView::applyStyle(Node *n) const
{
    if (n->fill.kind != Paint::None)
        n->fill = m_fill;
    if (n->stroke.paint.kind != Paint::None) {
        n->stroke.paint = m_stroke.paint;
        n->stroke.width = m_stroke.width;
    }
}

// ------------------------------------------------------------------- zoom ---

void CanvasView::setZoom(qreal z)
{
    zoomBy(z / m_vp.zoom, QPointF(width() / 2.0, height() / 2.0));
}

void CanvasView::zoomBy(qreal factor, QPointF screenAnchor)
{
    const qreal before = m_vp.zoom;
    m_vp.zoomAt(m_vp.zoom * factor, screenAnchor);
    if (!qFuzzyCompare(before, m_vp.zoom))
        Q_EMIT zoomChanged(m_vp.zoom);
    if (onResized)
        onResized();
    update();
}

void CanvasView::fitPage()
{
    const Page *page = m_editor->doc().page();
    if (!page)
        return;
    m_vp.fitRect(page->rect(), size(), 28);
    m_fitPending = false;
    Q_EMIT zoomChanged(m_vp.zoom);
    if (onResized)
        onResized();
    update();
}

void CanvasView::fitWidth()
{
    const Page *page = m_editor->doc().page();
    if (!page)
        return;
    m_vp.zoom = qBound(Viewport::kMinZoom, (width() - 56) / page->width, Viewport::kMaxZoom);
    m_vp.origin = QPointF(page->rect().center().x() - width() / (2 * m_vp.zoom), m_vp.origin.y());
    m_fitPending = false;
    Q_EMIT zoomChanged(m_vp.zoom);
    if (onResized)
        onResized();
    update();
}

void CanvasView::fitSelection()
{
    const QRectF box = worldBounds(m_editor->doc(), m_editor->selection());
    if (box.isNull()) {
        fitPage();
        return;
    }
    m_vp.fitRect(box, size(), 48);
    m_fitPending = false;
    Q_EMIT zoomChanged(m_vp.zoom);
    if (onResized)
        onResized();
    update();
}

// ---------------------------------------------------------------- painting ---

void CanvasView::paintEvent(QPaintEvent *)
{
    if (m_fitPending)
        fitPage();

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    // Frame order, FORMATS §9.
    paintFurniture(&p);                                 // 2-3
    paintGrid(&p);                                      // 4
    p.setRenderHint(QPainter::Antialiasing, true);
    p.save();
    const QRect page = pageRect();
    Q_UNUSED(page);
    Scene::paintArtwork(&p, m_editor->doc(), m_vp.matrix()); // 5
    p.restore();
    p.setRenderHint(QPainter::Antialiasing, false);
    paintGuides(&p);                                    // 6

    const Handles::Frame frame = m_drag == Drag::Scale || m_drag == Drag::Rotate
            ? m_frame
            : Handles::frameFor(m_editor->doc(), m_editor->selection());
    if (m_mode == Mode::NodeEdit)
        paintNodePoints(&p);
    else
        Handles::paint(&p, m_editor->doc(), frame, m_vp); // 7

    // 8 — the dynamic guides the current snap caught.
    if (m_snap.snappedX || m_snap.snappedY) {
        p.setPen(QPen(Tokens::colour(QStringLiteral("guide-dynamic")), 1, Qt::DashLine));
        if (m_snap.snappedX) {
            const qreal x = screenAt(QPointF(m_snap.lineX, 0)).x();
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        }
        if (m_snap.snappedY) {
            const qreal y = screenAt(QPointF(0, m_snap.lineY)).y();
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
    }

    paintToolOverlay(&p); // 9
}

void CanvasView::paintFurniture(QPainter *p)
{
    const qreal half = hairline(p);
    p->fillRect(rect(), Tokens::colour(QStringLiteral("pasteboard")));

    const Page *page = m_editor->doc().page();
    if (!page)
        return;
    const QRectF pageR(screenAt(QPointF(0, 0)), screenAt(QPointF(page->width, page->height)));

    // §12.2: the page sits on the pasteboard and casts a soft shadow.
    p->setPen(Qt::NoPen);
    for (int i = 4; i >= 1; --i) {
        QColor c(0, 0, 0);
        c.setAlpha(14 * i / 4);
        p->setBrush(c);
        p->drawRect(pageR.adjusted(i, i, i + 1, i + 1));
    }

    p->setBrush(Tokens::colour(QStringLiteral("page")));
    p->setPen(Qt::NoPen);
    p->drawRect(pageR);

    if (m_margins) {
        const Margins &m = page->margins;
        const QRectF inner(screenAt(QPointF(m.left, m.top)),
                           screenAt(QPointF(page->width - m.right, page->height - m.bottom)));
        p->setPen(QPen(Tokens::colour(QStringLiteral("margin-line")), 1, Qt::DashLine));
        p->setBrush(Qt::NoBrush);
        p->drawRect(inner);
    }

    p->setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
    p->setBrush(Qt::NoBrush);
    p->drawRect(pageR.adjusted(-half, -half, half, half));
}

void CanvasView::paintGrid(QPainter *p)
{
    const Document &d = m_editor->doc();
    if (!d.grid.visible || d.grid.spacing <= 0)
        return;
    const Page *page = d.page();
    if (!page)
        return;

    const qreal half = hairline(p);
    const qreal majorPx = d.grid.spacing * m_vp.zoom;
    const int divisions = qMax(1, d.grid.divisions);
    const qreal minorPx = majorPx / divisions;

    // Minor lines are promoted away as the zoom falls: below 4px apart they
    // would read as a flat tint rather than a grid.
    const bool drawMinor = minorPx >= 4;
    if (majorPx < 4)
        return;

    const QRectF pageR(screenAt(QPointF(0, 0)), screenAt(QPointF(page->width, page->height)));
    const QColor minorCol = Tokens::colour(QStringLiteral("grid"));
    const QColor majorCol = Tokens::colour(QStringLiteral("grid-major"));

    const qreal step = drawMinor ? minorPx : majorPx;
    const int perMajor = drawMinor ? divisions : 1;
    int i = 0;
    for (qreal x = pageR.left(); x <= pageR.right() + 0.5; x += step, ++i) {
        p->setPen(QPen(i % perMajor == 0 ? majorCol : minorCol, 1));
        p->drawLine(QPointF(x + half, pageR.top()), QPointF(x + half, pageR.bottom()));
    }
    i = 0;
    for (qreal y = pageR.top(); y <= pageR.bottom() + 0.5; y += step, ++i) {
        p->setPen(QPen(i % perMajor == 0 ? majorCol : minorCol, 1));
        p->drawLine(QPointF(pageR.left(), y + half), QPointF(pageR.right(), y + half));
    }
}

void CanvasView::paintGuides(QPainter *p)
{
    const Document &d = m_editor->doc();
    if (!m_guides || !d.guidesVisible)
        return;
    const Page *page = d.page();
    if (!page)
        return;
    const qreal half = hairline(p);
    p->setPen(QPen(Tokens::colour(QStringLiteral("guide")), 1));
    for (const Guide &g : page->guides) {
        if (g.vertical) {
            const qreal x = screenAt(QPointF(g.at, 0)).x() + half;
            p->drawLine(QPointF(x, 0), QPointF(x, height()));
        } else {
            const qreal y = screenAt(QPointF(0, g.at)).y() + half;
            p->drawLine(QPointF(0, y), QPointF(width(), y));
        }
    }
}

void CanvasView::paintNodePoints(QPainter *p)
{
    const Document &d = m_editor->doc();
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(Tokens::colour(QStringLiteral("handle-stroke")), 1));
    for (int id : m_editor->selection()) {
        const Node *n = Doc::find(d, id);
        if (!n)
            continue;
        const QTransform toScreen = Geom::mul(m_vp.matrix(), worldTransform(d, id));
        const QVector<QPointF> pts = editPoints(*n);
        for (const QPointF &local : pts) {
            const QPointF c = toScreen.map(local);
            p->setBrush(Tokens::colour(QStringLiteral("handle-fill")));
            QPolygonF diamond;
            diamond << c + QPointF(0, -4) << c + QPointF(4, 0) << c + QPointF(0, 4)
                    << c + QPointF(-4, 0);
            p->drawPolygon(diamond);
        }
    }
    p->restore();
}

void CanvasView::paintToolOverlay(QPainter *p)
{
    p->save();
    p->setWorldTransform(QTransform());
    const QColor accent = Tokens::colour(QStringLiteral("selection"));

    if (m_drag == Drag::Marquee || m_drag == Drag::ZoomMarquee) {
        QColor wash = accent;
        wash.setAlpha(28);
        const QRectF r = QRectF(m_pressPos, m_lastPos).normalized();
        p->setPen(QPen(accent, 1, Qt::DashLine));
        p->setBrush(wash);
        p->drawRect(r);
    }

    if (m_drag == Drag::Create) {
        p->setRenderHint(QPainter::Antialiasing, true);
        Node preview;
        if (m_mode == Mode::Line) {
            preview.type = NodeType::Line;
            preview.p1 = m_pressDoc;
            preview.p2 = m_dragDoc;
            preview.fill = Paint::none();
            preview.stroke = m_stroke;
        } else {
            preview = Shapes::make(m_shapeId, QRectF(m_pressDoc, m_dragDoc).normalized());
            applyStyle(&preview);
        }
        preview.opacity = 0.7;
        Scene::paintNode(p, preview, m_vp.matrix());
        p->setWorldTransform(QTransform());
    }

    if (m_drag == Drag::Freehand && m_freehand.size() > 1) {
        p->setRenderHint(QPainter::Antialiasing, true);
        QPolygonF poly;
        for (const QPointF &d : m_freehand)
            poly << screenAt(d);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(m_stroke.paint.effective(), qMax(1.0, m_stroke.width * m_vp.zoom)));
        p->drawPolyline(poly);
    }

    if (m_penActive && !m_penPoints.isEmpty()) {
        p->setRenderHint(QPainter::Antialiasing, true);
        QPolygonF poly;
        for (const QPointF &d : m_penPoints)
            poly << screenAt(d);
        poly << m_lastPos;
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(m_stroke.paint.effective(), qMax(1.0, m_stroke.width * m_vp.zoom)));
        p->drawPolyline(poly);
        p->setPen(QPen(accent, 1));
        p->setBrush(Tokens::colour(QStringLiteral("handle-fill")));
        for (const QPointF &d : m_penPoints) {
            const QPointF c = screenAt(d);
            p->drawRect(QRectF(c.x() - 2.5, c.y() - 2.5, 5, 5));
        }
    }

    p->restore();
}

// ------------------------------------------------------------------- input ---

void CanvasView::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    const QPointF pos = e->position();
    const QPointF doc = docAt(pos);
    m_pressPos = pos;
    m_lastPos = pos;
    m_pressDoc = doc;
    m_dragDoc = doc;
    m_snap = Snapping::Result{};

    // Middle button, or space held, pans in every tool.
    if (e->button() == Qt::MiddleButton || m_spaceDown || m_mode == Mode::Pan) {
        m_drag = Drag::Panning;
        m_panOrigin = m_vp.origin;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    if (m_mode == Mode::Zoom) {
        m_drag = Drag::ZoomMarquee;
        return;
    }

    if (m_mode == Mode::Picker) {
        const QImage shot = grab(QRect(pos.toPoint(), QSize(1, 1))).toImage();
        if (!shot.isNull()) {
            const QColor picked = shot.pixelColor(0, 0);
            setFillPaint(Paint::solid(picked, m_fill.alpha));
            hint(QStringLiteral("Colour Picker — picked %1").arg(picked.name()));
        }
        return;
    }

    if (m_mode == Mode::Fill) {
        const int id = Scene::hitTest(m_editor->doc(), doc, 4, m_vp.zoom);
        if (id) {
            m_editor->setSelection({id});
            m_editor->setFill(m_fill);
            hint(QStringLiteral("Fill — applied %1").arg(m_fill.colour.name()));
        }
        return;
    }

    if (m_mode == Mode::Shape || m_mode == Mode::Line) {
        m_pressDoc = Snapping::snapPoint(m_editor->doc(), m_vp, doc).point;
        m_dragDoc = m_pressDoc;
        m_drag = Drag::Create;
        return;
    }

    if (m_mode == Mode::Pencil) {
        m_freehand = {doc};
        m_drag = Drag::Freehand;
        return;
    }

    if (m_mode == Mode::Pen) {
        // Clicking the first point again closes the shape.
        if (m_penActive && m_penPoints.size() > 2
            && QLineF(pos, screenAt(m_penPoints.first())).length() <= 6) {
            finishPen(true);
            return;
        }
        m_penActive = true;
        m_penPoints.push_back(Snapping::snapPoint(m_editor->doc(), m_vp, doc).point);
        update();
        return;
    }

    if (m_mode == Mode::NodeEdit) {
        const Document &d = m_editor->doc();
        for (int id : m_editor->selection()) {
            const Node *n = Doc::find(d, id);
            if (!n)
                continue;
            const QTransform toScreen = Geom::mul(m_vp.matrix(), worldTransform(d, id));
            const QVector<QPointF> pts = editPoints(*n);
            for (int i = 0; i < pts.size(); ++i) {
                if (QLineF(pos, toScreen.map(pts.at(i))).length() <= 5) {
                    m_pointNode = id;
                    m_pointIndex = i;
                    m_drag = Drag::PointMove;
                    return;
                }
            }
        }
        // No point under the pointer: fall through to plain selection, so the
        // node tool can pick the object it is about to edit.
    }

    if (m_mode == Mode::Rotate) {
        if (m_editor->selection().isEmpty()) {
            const int id = Scene::hitTest(m_editor->doc(), doc, 4, m_vp.zoom);
            if (id)
                m_editor->setSelection({id});
        }
        m_frame = Handles::frameFor(m_editor->doc(), m_editor->selection());
        if (m_frame.valid) {
            m_drag = Drag::Rotate;
            m_editor->beginGesture(QStringLiteral("Rotate"));
        }
        return;
    }

    // Pointer, and the node tool's fallback.
    const Handles::Frame frame = Handles::frameFor(m_editor->doc(), m_editor->selection());
    const Handles::Kind handle = Handles::hitHandle(frame, m_vp, pos);
    if (handle != Handles::Kind::None) {
        m_frame = frame;
        m_handle = handle;
        m_drag = handle == Handles::Kind::Rotate ? Drag::Rotate : Drag::Scale;
        m_editor->beginGesture(handle == Handles::Kind::Rotate ? QStringLiteral("Rotate")
                                                               : QStringLiteral("Resize"));
        return;
    }

    const int id = Scene::hitTest(m_editor->doc(), doc, 4, m_vp.zoom);
    const bool additive = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    if (id) {
        if (!m_editor->isSelected(id))
            m_editor->select(id, additive);
        else if (additive)
            m_editor->select(id, true); // shift-click an already selected object drops it
        if (m_editor->isSelected(id)) {
            m_drag = Drag::Move;
            m_editor->beginGesture(QStringLiteral("Move"));
        }
        return;
    }

    if (!additive)
        m_editor->clearSelection();
    m_drag = Drag::Marquee;
}

void CanvasView::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    m_lastPos = pos;
    const QPointF doc = docAt(pos);
    const bool shift = e->modifiers() & Qt::ShiftModifier;

    if (onPointerMoved)
        onPointerMoved(pos.toPoint());

    switch (m_drag) {
    case Drag::Panning: {
        m_vp.origin = m_panOrigin - (pos - m_pressPos) / m_vp.zoom;
        if (onResized)
            onResized();
        update();
        return;
    }
    case Drag::Marquee:
    case Drag::ZoomMarquee:
        update();
        return;

    case Drag::Create: {
        QPointF to = Snapping::snapPoint(m_editor->doc(), m_vp, doc, {}).point;
        if (m_mode == Mode::Line && shift) {
            // Constrain to 15° increments, which is what a drawing program
            // means by "straight".
            const QPointF v = to - m_pressDoc;
            const qreal len = std::hypot(v.x(), v.y());
            const qreal a = qDegreesToRadians(std::round(qRadiansToDegrees(std::atan2(v.y(), v.x()))
                                                         / 15.0)
                                              * 15.0);
            to = m_pressDoc + QPointF(len * std::cos(a), len * std::sin(a));
        } else if (m_mode == Mode::Shape && shift) {
            const qreal side = qMax(qAbs(to.x() - m_pressDoc.x()), qAbs(to.y() - m_pressDoc.y()));
            to = m_pressDoc
                    + QPointF(to.x() >= m_pressDoc.x() ? side : -side,
                              to.y() >= m_pressDoc.y() ? side : -side);
        }
        m_dragDoc = to;
        update();
        return;
    }

    case Drag::Freehand: {
        // One point every 1.5 screen pixels: enough to look smooth, few enough
        // that a long stroke does not become thousands of commands.
        if (m_freehand.isEmpty()
            || QLineF(screenAt(m_freehand.last()), pos).length() >= 1.5)
            m_freehand.push_back(doc);
        update();
        return;
    }

    case Drag::Move: {
        QPointF delta = doc - m_pressDoc;
        const QRectF box = worldBounds(m_editor->doc(), m_editor->selection());
        if (!box.isNull()) {
            const QRectF moved = box.translated(delta);
            Snapping::Result info;
            delta += Snapping::snapBox(m_editor->doc(), m_vp, moved, m_editor->selection(), &info);
            m_snap = info;
        }
        if (shift) {
            // Lock to the dominant axis.
            if (qAbs(delta.x()) > qAbs(delta.y()))
                delta.setY(0);
            else
                delta.setX(0);
        }
        m_editor->transformSelection(Geom::translate(delta.x(), delta.y()));
        return;
    }

    case Drag::Scale: {
        bool ok = false;
        const QTransform toLocal = m_frame.world.inverted(&ok);
        if (!ok)
            return;
        const QPointF pivot = m_frame.localFor(Handles::opposite(m_handle));
        const QPointF from = toLocal.map(m_pressDoc);
        const QPointF to = toLocal.map(doc);

        const bool freeX = m_handle != Handles::Kind::N && m_handle != Handles::Kind::S;
        const bool freeY = m_handle != Handles::Kind::E && m_handle != Handles::Kind::W;
        qreal sx = 1, sy = 1;
        if (freeX && qAbs(from.x() - pivot.x()) > 1e-6)
            sx = (to.x() - pivot.x()) / (from.x() - pivot.x());
        if (freeY && qAbs(from.y() - pivot.y()) > 1e-6)
            sy = (to.y() - pivot.y()) / (from.y() - pivot.y());
        if (shift && freeX && freeY) {
            const qreal s = qMax(qAbs(sx), qAbs(sy));
            sx = sx < 0 ? -s : s;
            sy = sy < 0 ? -s : s;
        }

        // One world transform against the drag baseline: the result depends
        // only on where the pointer is now, so there is no accumulated drift.
        const QTransform local = Geom::about(Geom::scale(sx, sy), pivot);
        m_editor->transformSelection(
                Geom::mul(m_frame.world, Geom::mul(local, m_frame.world.inverted())));
        return;
    }

    case Drag::Rotate: {
        const QPointF centre = m_frame.world.map(m_frame.box.center());
        const qreal a0 = std::atan2(m_pressDoc.y() - centre.y(), m_pressDoc.x() - centre.x());
        const qreal a1 = std::atan2(doc.y() - centre.y(), doc.x() - centre.x());
        qreal deg = qRadiansToDegrees(a1 - a0);
        if (shift)
            deg = std::round(deg / 15.0) * 15.0;
        m_editor->transformSelection(Geom::about(Geom::rotate(deg), centre));
        hint(QStringLiteral("Rotate — %1°").arg(deg, 0, 'f', 1));
        return;
    }

    case Drag::PointMove: {
        const Document &d = m_editor->doc();
        bool ok = false;
        const QTransform toLocal = worldTransform(d, m_pointNode).inverted(&ok);
        if (!ok)
            return;
        const QPointF local = toLocal.map(Snapping::snapPoint(d, m_vp, doc, {m_pointNode}).point);
        const int index = m_pointIndex;
        m_editor->editNode(m_pointNode, QStringLiteral("Move Point"),
                           QStringLiteral("point-%1-%2").arg(m_pointNode).arg(index),
                           [this, index, local](Node &n) { setEditPoint(&n, index, local); });
        return;
    }

    case Drag::None:
        break;
    }

    updateCursorShape(pos);
    if (m_penActive)
        update();
}

void CanvasView::mouseReleaseEvent(QMouseEvent *e)
{
    const QPointF pos = e->position();
    const bool moved = QLineF(m_pressPos, pos).length() >= kMinDrag;

    switch (m_drag) {
    case Drag::Panning:
        setCursor(m_mode == Mode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
        break;

    case Drag::Marquee:
        if (moved) {
            const QRectF r = m_vp.screenToDoc(QRectF(m_pressPos, pos).normalized());
            const QVector<int> ids = Scene::hitTestRect(m_editor->doc(), r);
            QVector<int> next = ids;
            if (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
                next = m_editor->selection();
                for (int id : ids) {
                    if (!next.contains(id))
                        next.push_back(id);
                }
            }
            m_editor->setSelection(next);
            hint(QStringLiteral("%1 object(s) selected").arg(next.size()));
        }
        break;

    case Drag::ZoomMarquee:
        if (moved) {
            m_vp.fitRect(m_vp.screenToDoc(QRectF(m_pressPos, pos).normalized()), size(), 8);
            Q_EMIT zoomChanged(m_vp.zoom);
        } else {
            const bool out = (e->modifiers() & Qt::AltModifier) || e->button() == Qt::RightButton;
            zoomBy(out ? 0.5 : 2.0, pos);
        }
        if (onResized)
            onResized();
        break;

    case Drag::Create: {
        const QRectF box = QRectF(m_pressDoc, m_dragDoc).normalized();
        if (m_mode == Mode::Line) {
            if (QLineF(m_pressDoc, m_dragDoc).length() > 0.5) {
                Node n;
                n.type = NodeType::Line;
                n.name = QStringLiteral("Line");
                n.t = Geom::translate(m_pressDoc.x(), m_pressDoc.y());
                n.p1 = QPointF(0, 0);
                n.p2 = m_dragDoc - m_pressDoc;
                n.fill = Paint::none();
                n.stroke = m_stroke;
                m_editor->addNode(n, QStringLiteral("Draw Line"));
            }
        } else if (box.width() > 0.5 && box.height() > 0.5) {
            Node n = Shapes::make(m_shapeId, box);
            applyStyle(&n);
            m_editor->addNode(n, QStringLiteral("Draw %1").arg(n.name));
        }
        break;
    }

    case Drag::Freehand: {
        if (m_freehand.size() > 1) {
            Node n;
            n.type = NodeType::Path;
            n.name = QStringLiteral("Pencil");
            const QPointF first = m_freehand.first();
            n.t = Geom::translate(first.x(), first.y());
            for (int i = 0; i < m_freehand.size(); ++i) {
                PathCmd c;
                c.k = i == 0 ? 'M' : 'L';
                c.p = m_freehand.at(i) - first;
                n.cmds.push_back(c);
            }
            n.fill = Paint::none();
            n.stroke = m_stroke;
            m_editor->addNode(n, QStringLiteral("Pencil"));
        }
        m_freehand.clear();
        break;
    }

    case Drag::Move:
    case Drag::Scale:
    case Drag::Rotate:
        m_editor->endGesture();
        break;

    case Drag::PointMove:
        m_pointIndex = -1;
        m_pointNode = 0;
        break;

    case Drag::None:
        break;
    }

    m_drag = Drag::None;
    m_handle = Handles::Kind::None;
    m_snap = Snapping::Result{};
    update();
}

void CanvasView::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (m_mode == Mode::Pen && m_penActive) {
        finishPen(false);
        return;
    }
    // Double-clicking a group enters it by selecting the descendant under the
    // pointer, which is how a vector editor is expected to behave.
    const QPointF doc = docAt(e->position());
    const int id = Scene::hitTest(m_editor->doc(), doc, 4, m_vp.zoom);
    if (!id)
        return;
    const Node *n = Doc::find(m_editor->doc(), id);
    if (n && n->type == NodeType::Group) {
        for (int i = n->children.size() - 1; i >= 0; --i) {
            const QTransform world = worldTransform(m_editor->doc(), id);
            const Node &child = n->children.at(i);
            const QTransform childWorld = Geom::mul(world, child.t);
            bool ok = false;
            const QTransform inv = childWorld.inverted(&ok);
            if (ok && child.localBounds().adjusted(-2, -2, 2, 2).contains(inv.map(doc))) {
                m_editor->setSelection({child.id});
                return;
            }
        }
    }
}

void CanvasView::wheelEvent(QWheelEvent *e)
{
    const QPointF pos = e->position();
    const int dy = e->angleDelta().y();
    if (dy == 0)
        return;

    if (e->modifiers() & Qt::ShiftModifier) {
        // Shift-wheel pans horizontally; there are no scroll bars in this
        // chrome, so the wheel's plain job is the zoom.
        m_vp.origin += QPointF(-dy / m_vp.zoom, 0);
        if (onResized)
            onResized();
        update();
        return;
    }
    if (e->modifiers() & Qt::ControlModifier) {
        m_vp.origin += QPointF(0, -dy / m_vp.zoom);
        if (onResized)
            onResized();
        update();
        return;
    }
    zoomBy(dy > 0 ? 1.15 : 1 / 1.15, pos);
}

void CanvasView::keyPressEvent(QKeyEvent *e)
{
    const qreal step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    switch (e->key()) {
    case Qt::Key_Space:
        m_spaceDown = true;
        setCursor(Qt::OpenHandCursor);
        return;
    case Qt::Key_Escape:
        if (m_penActive) {
            m_penPoints.clear();
            m_penActive = false;
            update();
            return;
        }
        m_editor->clearSelection();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_penActive) {
            finishPen(false);
            return;
        }
        break;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        m_editor->deleteSelection();
        return;
    case Qt::Key_Left:
        m_editor->nudgeSelection(Geom::translate(-step, 0), QStringLiteral("Nudge"));
        return;
    case Qt::Key_Right:
        m_editor->nudgeSelection(Geom::translate(step, 0), QStringLiteral("Nudge"));
        return;
    case Qt::Key_Up:
        m_editor->nudgeSelection(Geom::translate(0, -step), QStringLiteral("Nudge"));
        return;
    case Qt::Key_Down:
        m_editor->nudgeSelection(Geom::translate(0, step), QStringLiteral("Nudge"));
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void CanvasView::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space) {
        m_spaceDown = false;
        setCursor(m_mode == Mode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void CanvasView::leaveEvent(QEvent *e)
{
    if (onPointerMoved)
        onPointerMoved(QPoint(-1, -1));
    QWidget::leaveEvent(e);
}

void CanvasView::resizeEvent(QResizeEvent *e)
{
    if (m_fitPending)
        fitPage();
    if (onResized)
        onResized();
    QWidget::resizeEvent(e);
}

void CanvasView::updateCursorShape(QPointF pos)
{
    if (m_mode != Mode::Select && m_mode != Mode::NodeEdit)
        return;
    const Handles::Frame frame = Handles::frameFor(m_editor->doc(), m_editor->selection());
    const Handles::Kind k = Handles::hitHandle(frame, m_vp, pos);
    if (k != Handles::Kind::None) {
        setCursor(Handles::cursorFor(frame, m_vp, k));
        return;
    }
    const int id = Scene::hitTest(m_editor->doc(), docAt(pos), 4, m_vp.zoom);
    setCursor(id ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

void CanvasView::finishPen(bool close)
{
    if (m_penPoints.size() > 1) {
        Node n;
        n.type = NodeType::Path;
        n.name = QStringLiteral("Curve");
        const QPointF first = m_penPoints.first();
        n.t = Geom::translate(first.x(), first.y());
        for (int i = 0; i < m_penPoints.size(); ++i) {
            PathCmd c;
            c.k = i == 0 ? 'M' : 'L';
            c.p = m_penPoints.at(i) - first;
            n.cmds.push_back(c);
        }
        if (close) {
            PathCmd z;
            z.k = 'Z';
            n.cmds.push_back(z);
            n.fill = m_fill;
        } else {
            n.fill = Paint::none();
        }
        n.stroke = m_stroke;
        m_editor->addNode(n, QStringLiteral("Draw Curve"));
    }
    m_penPoints.clear();
    m_penActive = false;
    update();
}

void CanvasView::hint(const QString &text)
{
    if (onHint)
        onHint(text);
}

// ------------------------------------------------------------ node editing ---

QVector<QPointF> CanvasView::editPoints(const Node &n) const
{
    QVector<QPointF> pts;
    if (n.type == NodeType::Line) {
        pts << n.p1 << n.p2;
    } else if (n.type == NodeType::Path) {
        for (const PathCmd &c : n.cmds) {
            if (c.k != 'Z')
                pts << c.p;
        }
    } else if (n.type == NodeType::Rect || n.type == NodeType::Ellipse) {
        const QRectF b(0, 0, n.w, n.h);
        pts << b.topLeft() << b.topRight() << b.bottomRight() << b.bottomLeft();
    }
    return pts;
}

void CanvasView::setEditPoint(Node *n, int index, QPointF local) const
{
    if (n->type == NodeType::Line) {
        if (index == 0)
            n->p1 = local;
        else
            n->p2 = local;
        return;
    }
    if (n->type == NodeType::Path) {
        int seen = 0;
        for (PathCmd &c : n->cmds) {
            if (c.k == 'Z')
                continue;
            if (seen++ == index) {
                // Carry the control points with the anchor, so dragging a point
                // of a curve does not flatten it.
                const QPointF delta = local - c.p;
                c.c1 += delta;
                c.c2 += delta;
                c.p = local;
                return;
            }
        }
    }
}

// ----------------------------------------------------------------- export ---

QImage CanvasView::renderPage(qreal dpi, bool transparent) const
{
    const Page *page = m_editor->doc().page();
    if (!page)
        return QImage();
    const qreal k = dpi / 96.0;
    const int w = qMax(1, qRound(page->width * k));
    const int h = qMax(1, qRound(page->height * k));

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(transparent ? Qt::transparent : QColor(Qt::white));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setClipRect(QRectF(0, 0, w, h));
    // The same scene walk as the screen, with a different base matrix. What you
    // export is what you saw (FORMATS §9).
    Scene::paintArtwork(&p, m_editor->doc(), Geom::scale(k, k));
    p.end();
    return img;
}
