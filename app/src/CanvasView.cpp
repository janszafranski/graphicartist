#include "CanvasView.h"

#include "Glass.h"
#include "Prefs.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "doc/Brushes.h"
#include "doc/Gallery.h"
#include "doc/Measure.h"
#include "doc/Replicate.h"
#include "doc/Shapes.h"
#include "doc/Textures.h"
#include "doc/TextLayout.h"
#include "doc/Anim.h"
#include "io/Picture.h"
#include "render/Scene.h"
#include "DocWidgets.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QMimeData>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTabletEvent>
#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>
#include <QWheelEvent>
#include <QtMath>

using namespace Doc;

namespace {

/** Declared here and defined with §B's two tools below: the connection-point
 *  overlay is painted long before the tools that read it are implemented. */
QVector<int> portableIds(const Document &d);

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

void Ruler::setViewport(qreal zoom, qreal docAtZero, Geom::Unit unit, qreal pageExtent,
                        qreal scale)
{
    if (scale <= 0)
        scale = 1;
    if (qFuzzyCompare(m_zoom, zoom) && qFuzzyCompare(m_doc0 + 1, docAtZero + 1) && m_unit == unit
        && qFuzzyCompare(m_pageExtent + 1, pageExtent + 1)
        && qFuzzyCompare(m_scale, scale))
        return;
    m_zoom = zoom;
    m_doc0 = docAtZero;
    m_unit = unit;
    m_pageExtent = pageExtent;
    m_scale = scale;
    update();
}

void Ruler::setCursor(int pos)
{
    if (m_cursor == pos)
        return;
    m_cursor = pos;
    update();
}

void Ruler::setOrigin(qreal docAtZero)
{
    if (qFuzzyCompare(m_origin + 1, docAtZero + 1))
        return;
    m_origin = docAtZero;
    update();
}

void Ruler::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    m_pulling = true;
    if (onGuideDrag)
        onGuideDrag(e->globalPosition().toPoint(), e->modifiers(), false);
}

void Ruler::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_pulling) {
        QWidget::mouseMoveEvent(e);
        return;
    }
    if (onGuideDrag)
        onGuideDrag(e->globalPosition().toPoint(), e->modifiers(), false);
}

void Ruler::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_pulling) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    m_pulling = false;
    if (onGuideDrag)
        onGuideDrag(e->globalPosition().toPoint(), e->modifiers(), true);
}

void Ruler::contextMenuEvent(QContextMenuEvent *e)
{
    if (!onContextMenu) {
        QWidget::contextMenuEvent(e);
        return;
    }
    onContextMenu(e->globalPos());
    e->accept();
}

// ------------------------------------------------------------ corner box ---

RulerCorner::RulerCorner(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("rulerCorner"));
    setCursor(Qt::SizeAllCursor);
}

void RulerCorner::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    m_dragging = true;
    m_last = e->globalPosition().toPoint();
}

void RulerCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_dragging) {
        QWidget::mouseMoveEvent(e);
        return;
    }
    const QPoint now = e->globalPosition().toPoint();
    // The step since the last move rather than the distance from the press:
    // the window turns it into a document offset at the zoom it is showing,
    // and a zoom that changed mid-drag would make an absolute delta wrong for
    // every pixel of it that had already been applied.
    if (onDrag && now != m_last)
        onDrag(now - m_last);
    m_last = now;
}

void RulerCorner::mouseReleaseEvent(QMouseEvent *e)
{
    m_dragging = false;
    QWidget::mouseReleaseEvent(e);
}

void RulerCorner::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(e);
        return;
    }
    m_dragging = false;
    if (onReset)
        onReset();
}

void Ruler::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool horizontal = m_orientation == Qt::Horizontal;
    const int length = horizontal ? width() : height();
    const int thickness = horizontal ? height() : width();
    const qreal half = hairline(&p);

    const bool glass = Glass::paints(this);
    if (glass) {
        // Glass: the ruler is the window's one sheet, like the bars, so it and
        // the icon bar above it are one tone with nothing between them
        // (DESIGN-TOKENS §3.11). It *replaces* what is under it with the sheet
        // rather than painting nothing, because a ruler repaints a strip at a
        // time while scrolling and must not build up layers.
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Glass::sheetColour());
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    } else {
        p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-chrome")));
    }

    // The page's own extent reads lighter than the pasteboard either side of it.
    // Solid in glass mode too: it is the one part of the ruler that is meant to
    // stand out.
    const qreal pageStart = (0 - m_doc0) * m_zoom;
    const qreal pageEnd = (m_pageExtent - m_doc0) * m_zoom;
    QRectF pageBand = horizontal ? QRectF(pageStart, 0, pageEnd - pageStart, thickness)
                                 : QRectF(0, pageStart, thickness, pageEnd - pageStart);
    p.fillRect(pageBand, Tokens::colour(QStringLiteral("surface-raised")));

    // Choose a major division that leaves at least 48px between numerals, from
    // the 1-2-5 sequence in the document's own unit.
    //
    // The numerals are **ruler units**, not page units — UI-SPEC §12.1: "the
    // ruler always shows ruler units". With a 1:50 drawing scale a page
    // centimetre is fifty ruler centimetres, so one ruler unit is 1/50th of
    // the screen width it would otherwise have, and the 1-2-5 sequence picks a
    // coarser step to suit. m_scale is 1 for an unscaled drawing, which leaves
    // every line below exactly the arithmetic it had before the scale existed.
    const qreal perUnit = Geom::perUnit(m_unit) * m_zoom / m_scale; // screen px per ruler unit
    qreal step = 1;
    const qreal steps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000};
    for (qreal s : steps) {
        step = s;
        if (s * perUnit >= 48)
            break;
    }
    const qreal majorPx = step * perUnit;
    const int minors = step >= 2 ? (int(step) % 5 == 0 ? 5 : int(step) % 2 == 0 ? 2 : 1) : 1;

    // On glass the numerals stand on the sheet, so they are §3.11's glass text
    // like the bars': secondary text on glass is ordinary text.
    const QColor tick = glass ? Tokens::glassColour(QStringLiteral("glass-text-faint"))
                              : Tokens::colour(QStringLiteral("text-faint"));
    const QColor text = glass ? Tokens::glassColour(QStringLiteral("glass-text-muted"))
                              : Tokens::colour(QStringLiteral("text-muted"));
    p.setFont(Tokens::uiFont(tk("type-micro-size")));

    // Measured from the origin (§12.1), which is the page's top-left until
    // somebody moves it. The page band above is not, because moving the origin
    // moves what the numbers say and nothing else.
    const qreal firstUnit =
            std::floor(Geom::toUnit(m_doc0 - m_origin, m_unit) * m_scale / step) * step;
    for (int i = 0;; ++i) {
        const qreal unitValue = firstUnit + i * step;
        const qreal pos =
                (Geom::fromUnit(unitValue / m_scale, m_unit) + m_origin - m_doc0) * m_zoom;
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

    // No closing line on the canvas-facing edge. It was `--border`, measured
    // #575757 under a #727272 ruler on the installed build, and it is the
    // darker row JAN-509's item 3 removes — the ruler is a chrome bar (item 4)
    // and this was a line drawn on one.
    //
    // Nothing replaces it and nothing has to: what is under the ruler is the
    // pasteboard, which keeps its own ink (DESIGN-TOKENS §3.10) and is nowhere
    // near the chrome's rungs — measured #43474b against the bars' grey, a
    // separation this line was adding nothing to. The page band above keeps
    // `--surface-raised`; that is the one part of a ruler meant to stand out.
}

// ------------------------------------------------------------- canvasview ---

CanvasView::CanvasView(Editor *editor, QWidget *parent)
    : QWidget(parent)
    , m_editor(editor)
{
    setObjectName(QStringLiteral("canvas"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true); // g. 52's design dropped onto the page (FORMATS §36.2)
    setMinimumSize(320, 240); // §2.2

    connect(m_editor, &Editor::changed, this, [this] {
        // An overlay turned off — from the toolbar, the Pointer row, the menu
        // or an undo — stops being the selected thing. A selection nobody can
        // see would leave §8's row up over a region that is not on the page,
        // and Delete would then act on something invisible.
        if (m_overlaySel) {
            const Document &d = m_editor->doc();
            const Overlay &ov = m_overlaySelKind == Editor::OverlayKind::Export
                    ? d.exportOverlay
                    : d.printOverlay;
            if (!ov.visible)
                clearOverlaySelection();
        }
        update();
    });
    // The two selections are exclusive, and this is the half that cannot be
    // done at the press: an object can be selected from a panel, from Select
    // All or from the Layers tree, none of which comes through this widget.
    connect(m_editor, &Editor::selectionChanged, this, [this] {
        if (m_overlaySel && !m_editor->selection().isEmpty())
            clearOverlaySelection();
    });
    m_stroke.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
    m_stroke.width = 1;
    m_charFmt.family = TextLayout::defaultFamily();

    // The caret blinks at the platform's own rate so it reads as a caret and
    // not as a drawn line that happens to be thin.
    m_blink = new QTimer(this);
    m_blink->setInterval(530);
    connect(m_blink, &QTimer::timeout, this, [this] {
        m_caretVisible = !m_caretVisible;
        if (m_textNode)
            update();
    });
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

void CanvasView::setShowDynamicGuides(bool on)
{
    m_dynamicGuides = on;
    update();
}

void CanvasView::setTool(const QString &toolId)
{
    if (m_penActive)
        finishPen(false);
    // Changing tool commits whatever was being typed. A caret left behind
    // under a different tool is a caret that eats the next keystroke.
    if (m_textNode && toolId != QLatin1String("artistic-text")
        && toolId != QLatin1String("frame-text"))
        endTextEdit();

    m_toolId = toolId;
    m_shapeId.clear();
    m_drag = Drag::None;
    // A dimension line waiting for its third point belongs to the tool that
    // armed it. Left behind, the next click under another tool would commit it.
    m_dimArmed = false;
    m_nodeSel.clear(); // node selection belongs to the node tool, not to the object

    static const QHash<QString, Mode> direct = {
        {QStringLiteral("pointer"), Mode::Select},
        {QStringLiteral("node"), Mode::NodeEdit},
        {QStringLiteral("rotate"), Mode::Rotate},
        {QStringLiteral("pan"), Mode::Pan},
        {QStringLiteral("zoom"), Mode::Zoom},
        {QStringLiteral("straight-line"), Mode::Line},
        {QStringLiteral("pencil"), Mode::Pencil},
        {QStringLiteral("brush"), Mode::Brush},
        {QStringLiteral("pen"), Mode::Pen},
        {QStringLiteral("b-spline"), Mode::Pen},
        {QStringLiteral("fill"), Mode::Fill},
        {QStringLiteral("flood"), Mode::Flood},
        {QStringLiteral("colour-picker"), Mode::Picker},
        {QStringLiteral("artistic-text"), Mode::Text},
        {QStringLiteral("frame-text"), Mode::Text},
        {QStringLiteral("insert-picture"), Mode::Picture},
        {QStringLiteral("crop"), Mode::Crop},
        {QStringLiteral("presentation-camera"), Mode::Camera},
        {QStringLiteral("blend"), Mode::Blend},
        {QStringLiteral("shape-builder"), Mode::ShapeBuilder},
        {QStringLiteral("replicate"), Mode::Replicate},
        {QStringLiteral("dimension"), Mode::Dimension},
        {QStringLiteral("connector"), Mode::Connector},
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
    case Mode::Flood:
        setCursor(Qt::CrossCursor);
        break;
    case Mode::Shape:
    case Mode::Line:
    case Mode::Pencil:
    case Mode::Brush:
    case Mode::Pen:
    case Mode::Picture:
    case Mode::Crop:
    case Mode::Camera:
    case Mode::Blend:
    case Mode::ShapeBuilder:
    case Mode::Dimension:
    case Mode::Connector:
    case Mode::Replicate:
        setCursor(Qt::CrossCursor);
        break;
    case Mode::Text:
        setCursor(Qt::IBeamCursor);
        break;
    default:
        setCursor(Qt::ArrowCursor);
        break;
    }
    update();
}

// These two set the *default* style — what the next shape drawn will use, and
// what the Fill tool applies. They deliberately do not touch the selection:
// a caller that means to restyle what is selected says so through the Editor,
// and doing both here produced two undo entries for one panel click.
void CanvasView::setFillPaint(const Paint &p)
{
    m_fill = p;
    update();
}

void CanvasView::setStrokeStyle(const Stroke &s)
{
    m_stroke = s;
    update();
}

// ----------------------------------------------------- the Brush tool (§7.16) ---

void CanvasView::setBrush(const QString &name)
{
    m_brush = name;
}

// ----------------------------------------- the Shape Builder (§7.12) ---

ShapeBuild::Mode CanvasView::effectiveShapeBuildMode(Qt::KeyboardModifiers mods) const
{
    if (!(mods & Qt::AltModifier))
        return m_shapeBuild.mode;
    return m_shapeBuild.mode == ShapeBuild::Mode::Add ? ShapeBuild::Mode::Subtract
                                                      : ShapeBuild::Mode::Add;
}

QString CanvasView::brushName() const
{
    // Resolved on read rather than defaulted in the member, so the fallback is
    // the library's own first brush even if the library changes — and so a
    // name the document has lost does not silently become the plain pen while
    // the Brush tool is the active one.
    if (!m_brush.isEmpty() && Brushes::resolve(m_brush, &m_editor->doc()))
        return m_brush;
    return Brushes::defaultName();
}

void CanvasView::setBrushWidth(qreal px)
{
    m_brushWidth = qBound(0.1 * 96.0 / 72.0, px, 200.0 * 96.0 / 72.0);
}

void CanvasView::setBrushOpacity(qreal percent)
{
    m_brushOpacity = qBound(0.0, percent, 100.0) / 100.0;
}

// ---------------------------------------------------- gradients on canvas ---

int CanvasView::gradientTarget() const
{
    if (m_mode != Mode::Fill)
        return 0;
    for (int id : m_editor->selection()) {
        const Node *n = Doc::find(m_editor->doc(), id);
        if (n && n->fill.isGradient())
            return id;
    }
    return 0;
}

QPointF CanvasView::gradientUnitAt(QPointF docPt) const
{
    const int id = gradientTarget();
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n)
        return QPointF();
    const QRectF b = n->localBounds();
    if (b.width() <= 0 || b.height() <= 0)
        return QPointF();
    bool ok = false;
    const QTransform inv = Doc::worldTransform(m_editor->doc(), id).inverted(&ok);
    if (!ok)
        return QPointF();
    const QPointF local = inv.map(docPt);
    return QPointF((local.x() - b.left()) / b.width(), (local.y() - b.top()) / b.height());
}

QPointF CanvasView::gradientDocAt(QPointF unit) const
{
    const int id = gradientTarget();
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n)
        return QPointF();
    const QRectF b = n->localBounds();
    const QPointF local(b.left() + unit.x() * b.width(), b.top() + unit.y() * b.height());
    return Doc::worldTransform(m_editor->doc(), id).map(local);
}

bool CanvasView::gradientHandles(QPointF *from, QPointF *to) const
{
    const int id = gradientTarget();
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n)
        return false;
    // A patch has corners and no axis, and drawing one between `from` and `to`
    // would be two handles that move nothing.
    if (n->fill.isPatch())
        return false;
    const QRectF b = n->localBounds();
    if (b.width() <= 0 || b.height() <= 0)
        return false;
    *from = screenAt(gradientDocAt(n->fill.from));
    *to = screenAt(gradientDocAt(n->fill.to));
    return true;
}

QVector<QPointF> CanvasView::gradientCorners() const
{
    const int id = gradientTarget();
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n || !n->fill.isPatch())
        return {};
    const QRectF b = n->localBounds();
    if (b.width() <= 0 || b.height() <= 0)
        return {};
    QVector<QPointF> out;
    for (const QPointF &c : n->fill.corners)
        out.push_back(screenAt(gradientDocAt(c)));
    return out;
}

// --------------------------------------------------------- §12.6's solo mode ---

int CanvasView::topLevelIdOf(int id) const
{
    // A child of a group resolves to the object that contains it: solo shows
    // whole objects, because a group with some of its children hidden is not a
    // thing a document can be (see Scene::SoloSet).
    const Document &d = m_editor->doc();
    const NodeRef ref = Doc::locate(d, id);
    if (!ref.isValid())
        return 0;
    const QVector<Page> &list = ref.master ? d.masters : d.pages;
    if (ref.page < 0 || ref.page >= list.size())
        return 0;
    const Page &page = list.at(ref.page);
    if (ref.layer < 0 || ref.layer >= page.layers.size())
        return 0;
    const QVector<Node> &top = page.layers.at(ref.layer).children;
    const int index = ref.path.first();
    return index >= 0 && index < top.size() ? top.at(index).id : 0;
}

bool CanvasView::soloShows(int id) const
{
    if (!m_soloActive)
        return true;
    if (id <= 0)
        return false;
    // The watermark is checked on the id that was *asked about* as well as on
    // its top-level owner, so a stroke drawn into a group while solo is on is
    // still the stroke you just drew.
    if (id >= m_soloFrom)
        return true;
    const int top = topLevelIdOf(id);
    return top > 0 && (m_soloIds.contains(top) || top >= m_soloFrom);
}

int CanvasView::pick(QPointF docPt) const
{
    if (!m_soloActive)
        return Scene::hitTest(m_editor->doc(), docPt, 4, m_vp.zoom);
    // In solo, the front-most object is not necessarily one that is on screen,
    // and selecting something invisible would put handles round nothing. So the
    // whole stack is asked for and the front-most *visible* member wins —
    // which is the same rule the one-shot hit test applies to a hidden layer.
    for (int id : Scene::hitTestAll(m_editor->doc(), docPt, 4, m_vp.zoom)) {
        if (soloShows(id))
            return id;
    }
    return 0;
}

QVector<int> CanvasView::soloFilter(const QVector<int> &ids) const
{
    if (!m_soloActive)
        return ids;
    QVector<int> out;
    out.reserve(ids.size());
    for (int id : ids) {
        if (soloShows(id))
            out.push_back(id);
    }
    return out;
}

bool CanvasView::enterSolo()
{
    const QVector<int> sel = m_editor->selection();
    if (sel.isEmpty()) {
        hint(QStringLiteral("Solo — select the stroke you want to see on its own first"));
        return false;
    }
    const Document &d = m_editor->doc();
    m_soloIds.clear();
    for (int id : sel) {
        if (const int top = topLevelIdOf(id))
            m_soloIds.insert(top);
    }
    if (m_soloIds.isEmpty()) {
        hint(QStringLiteral("Solo — the selection is not on this page"));
        return false;
    }
    m_soloActive = true;
    m_soloFrom = d.nextId;
    hint(QStringLiteral("Solo — %1 object%2 on an empty canvas; the eye puts the drawing back")
                 .arg(m_soloIds.size())
                 .arg(m_soloIds.size() == 1 ? QString() : QStringLiteral("s")));
    update();
    return true;
}

void CanvasView::leaveSolo()
{
    if (!m_soloActive)
        return;
    m_soloActive = false;
    m_soloIds.clear();
    m_soloFrom = 0;
    hint(QStringLiteral("Solo off — the whole drawing is back"));
    update();
}

QVector<int> CanvasView::soloShowing() const
{
    QVector<int> out;
    if (!m_soloActive)
        return out;
    // The *top level* of the active page, which is the level the filter is
    // applied at — asking allIds() would list a soloed group's children as
    // well and report more than the frame is actually drawing.
    if (const Page *page = m_editor->doc().page()) {
        for (const Layer &l : page->layers) {
            for (const Node &n : l.children) {
                if (soloShows(n.id))
                    out.push_back(n.id);
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

// --------------------------------------------------------------- pictures ---

void CanvasView::setPenPressure(qreal pressure)
{
    m_pressureSum += qBound(qreal(0), pressure, qreal(1));
    ++m_pressureCount;
}

qreal CanvasView::penPressure() const
{
    return m_pressureCount > 0 ? m_pressureSum / m_pressureCount : qreal(-1);
}

void CanvasView::setPenTilt(qreal tilt)
{
    m_tiltSum += qBound(qreal(0), tilt, qreal(1));
    ++m_tiltCount;
}

qreal CanvasView::penTilt() const
{
    return m_tiltCount > 0 ? m_tiltSum / m_tiltCount : qreal(-1);
}

void CanvasView::tabletEvent(QTabletEvent *e)
{
    // Record and hand on. Not accepted, so Qt synthesises the mouse events
    // this widget already handles — one drawing path rather than a second one
    // for pens, which is the whole reason this function is short.
    if (e->type() == QEvent::TabletPress || e->type() == QEvent::TabletMove) {
        // §K's Tablet page calibration, applied here and nowhere else: this is
        // the one place in the build that sees a *raw* device reading, so
        // everything downstream — the stroke's mean, the width, the hint that
        // says what pressure it was drawn at — is in calibrated terms and only
        // this line knows the difference (Prefs::calibrate).
        setPenPressure(Prefs::calibrate(Prefs::current(), e->pressure()));
        // Qt reports the two tilt axes in degrees from vertical, ±60. What the
        // stroke wants is one number for how far over the pen is leaning, so
        // the two are combined and normalised — and a device that reports
        // neither axis therefore reports 0 rather than nothing, which is why
        // `tilt` is a preference and not an automatic input.
        const qreal lean = std::hypot(qreal(e->xTilt()), qreal(e->yTilt()));
        setPenTilt(qBound(qreal(0), lean / 60.0, qreal(1)));
    }
    e->ignore();
}

void CanvasView::setPendingPictures(const QStringList &paths)
{
    m_pending = paths;
    update();
}

void CanvasView::placePicture(const QRectF &box)
{
    if (m_pending.isEmpty()) {
        hint(QStringLiteral("Insert Picture — choose a file with Browse… first"));
        return;
    }
    const QString path = m_pending.first();
    // A box smaller than a couple of pixels was a click, not a drag, whichever
    // mode the toolbar is in — so Click placement is the fallback as well as a
    // setting, and a mis-drag does not produce an invisible picture.
    const bool sized = m_placement == Placement::Drag && box.width() > 2 && box.height() > 2;
    QString error;
    const int id = m_editor->insertPicture(path, !m_pictureEmbed,
                                           sized ? box : QRectF(), box.topLeft(), &error);
    if (!id) {
        hint(error.isEmpty() ? QStringLiteral("Insert Picture — could not place that file")
                             : error);
        return;
    }
    m_pending.removeFirst();
    const Node *n = Doc::find(m_editor->doc(), id);
    hint(m_pending.isEmpty()
                 ? QStringLiteral("Placed %1 at %2 × %3")
                           .arg(QFileInfo(path).fileName())
                           .arg(qRound(n ? n->w : 0))
                           .arg(qRound(n ? n->h : 0))
                 : QStringLiteral("Placed %1 — %2 more to place")
                           .arg(QFileInfo(path).fileName())
                           .arg(m_pending.size()));
    update();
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
    m_autoFit = AutoFit::None;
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
    m_autoFit = AutoFit::Page;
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
    m_autoFit = AutoFit::Width;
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
    // Not an AutoFit: "fit this selection" is an answer about one object, and
    // re-deriving it from a later resize would re-frame a view somebody chose.
    m_autoFit = AutoFit::None;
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
    // §12.6's solo mode: the set the renderer is asked for, or nothing at all
    // when solo is off. Built here rather than kept as a member so that an
    // object drawn since solo was turned on is in it without any create path
    // having to remember to say so — see m_soloFrom.
    Scene::SoloSet showing;
    const Scene::SoloSet *solo = nullptr;
    if (m_soloActive) {
        for (int id : soloShowing())
            showing.insert(id);
        solo = &showing;
    }
    // 4b — §I's onion skin: the neighbouring frames under the live one, at a
    // reducing opacity. Chrome, not artwork: never selectable, never exported
    // (FORMATS §21.5). Solo has no neighbouring frame to show, because the
    // canvas is one stroke on nothing.
    const QVector<Anim::Ghost> ghosts =
            m_soloActive ? QVector<Anim::Ghost>() : Anim::onionPlan(m_editor->doc());
    for (const Anim::Ghost &g : ghosts) {
        if (g.index < 0 || g.index >= m_editor->doc().pages.size())
            continue;
        p.save();
        p.setOpacity(g.opacity);
        Scene::paintPage(&p, m_editor->doc(), m_editor->doc().pages.at(g.index), m_vp.matrix());
        p.restore();
    }
    Scene::paintArtwork(&p, m_editor->doc(), m_vp.matrix(), solo); // 5
    p.restore();
    p.setRenderHint(QPainter::Antialiasing, false);
    paintGuides(&p);                                    // 6

    const Handles::Frame frame = selectionFrame();
    if (m_mode == Mode::NodeEdit)
        paintNodePoints(&p);
    else
        Handles::paint(&p, m_editor->doc(), frame, m_vp); // 7
    // §H's warp handles, over the frame: they are what a press lands on first
    // (see mousePressEvent), so they have to be drawn on top of it too.
    paintWarpHandles(&p);

    // 8 — the dynamic guides the current snap caught.
    if (m_dynamicGuides && (m_snap.snappedX || m_snap.snappedY)) {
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

    paintSlideCameras(&p); // 9 — chrome
    // §4 item 18, chrome for the same reason the slide cameras are: an export
    // region must never end up inside the picture it is aiming.
    paintOverlays(&p);      // 9 — chrome
    paintTextFurniture(&p); // 9 — chrome, so it never reaches an export
    paintObjectBar(&p);     // 9 — chrome
    paintToolOverlay(&p); // 9
}

QString CanvasView::objectBarSelection() const
{
    // §9's three rules about when it shows at all. A bar that stayed up during
    // a drag would follow the object around under the pointer, and one drawn
    // at 10% would be bigger than the object it belongs to.
    if (m_drag != Drag::None || m_textNode)
        return QString();
    if (m_vp.zoom < 0.25)
        return QString();

    // Ahead of the objects, because the two selections are exclusive: if an
    // overlay is the selected thing there is nothing in `selection()` for the
    // rows below to be about. Only the Export Overlay has a row — §8 and §9
    // both name one and not two, and the Print Overlay's commands are the
    // Print dialog's. It is still selectable, and Delete and Esc still mean
    // what they mean; it just has no bar.
    if (m_overlaySel) {
        return m_overlaySelKind == Editor::OverlayKind::Export
                ? QStringLiteral("Export overlay")
                : QString();
    }

    const QVector<int> &sel = m_editor->selection();
    if (sel.isEmpty())
        return QString();
    if (sel.size() > 1)
        return QStringLiteral("Multiple selection");

    const Node *n = Doc::find(m_editor->doc(), sel.first());
    if (!n)
        return QString();
    if (n->isStencil())
        return QStringLiteral("Stencil");
    if (n->isBlend())
        return QStringLiteral("Blend group");
    // Ahead of the plain Group row, like the blend above and for the same
    // reason: a replication *is* a group, so without the check it would offer
    // Enter Group — which reaches inside a replication whose copies are not
    // there to be entered.
    if (n->isReplicate())
        return QStringLiteral("Replicate group");
    if (n->type == NodeType::Group)
        return QStringLiteral("Group");
    return QString();
}

QVector<QPair<QString, QRectF>> CanvasView::objectBarLayout() const
{
    QVector<QPair<QString, QRectF>> out;
    const UiSpec::ObjectBarRow *row = UiSpec::objectBarRow(objectBarSelection());
    if (!row)
        return out;

    // §9 puts the bar under "the selection's bounding box", and for an overlay
    // that is the region itself: it is the selected thing, and `selection()`
    // is empty while it is.
    const QRectF world = m_overlaySel
            ? overlayRect(m_overlaySelKind)
            : worldBounds(m_editor->doc(), m_editor->selection());
    const QRectF box = Geom::mapRect(m_vp.matrix(), world);
    if (box.isNull())
        return out;

    const int h = Tokens::px("region-objectbar");
    const int pad = Tokens::px("sp-3");
    const int gap = Tokens::px("sp-1");
    QVector<qreal> widths;
    qreal total = 0;
    const QFontMetricsF fm(font());
    for (const QString &label : row->buttons) {
        const qreal w = fm.horizontalAdvance(label) + pad * 2;
        widths.push_back(w);
        total += w;
    }
    total += gap * qMax(0, int(row->buttons.size()) - 1);

    QRectF bar(box.center().x() - total / 2, box.bottom() + 8, total, h);
    // §9: it flips above the selection when there is no room below, and never
    // overlaps the status bar — which from in here is the bottom of the
    // viewport, since the status bar is the window's and sits under it.
    if (bar.bottom() > height() - 4)
        bar.moveTop(box.top() - 8 - h);
    bar.moveTop(qBound(4.0, bar.top(), qreal(height()) - h - 4));
    bar.moveLeft(qBound(4.0, bar.left(), qreal(width()) - total - 4));

    qreal x = bar.left();
    for (int i = 0; i < row->buttons.size(); ++i) {
        out.push_back(qMakePair(row->buttons.at(i),
                                QRectF(x, bar.top(), widths.at(i), h)));
        x += widths.at(i) + gap;
    }
    return out;
}

QRectF CanvasView::objectBarRect() const
{
    const QVector<QPair<QString, QRectF>> buttons = objectBarLayout();
    if (buttons.isEmpty())
        return QRectF();
    QRectF bar = buttons.first().second;
    for (const auto &b : buttons)
        bar = bar.united(b.second);
    return bar;
}

QRectF CanvasView::objectBarButton(const QString &label) const
{
    for (const auto &b : objectBarLayout()) {
        if (b.first.compare(label, Qt::CaseInsensitive) == 0)
            return b.second;
    }
    return QRectF();
}

bool CanvasView::pressObjectBarButton(const QString &label, Qt::KeyboardModifiers mods)
{
    const QRectF at = objectBarButton(label);
    if (at.isNull())
        return false;
    runObjectBarCommand(label, mods);
    return true;
}

void CanvasView::runObjectBarCommand(const QString &label, Qt::KeyboardModifiers mods)
{
    const int id = m_editor->selection().value(0);
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;

    if (label == QLatin1String("Group")) {
        m_editor->groupSelection();
        hint(QStringLiteral("Group — %1 objects are now one")
                     .arg(m_editor->selection().size()));
        return;
    }
    if (label == QLatin1String("Ungroup")) {
        // On a replication this cannot be the plain ungroup, and that is not a
        // nicety. g. 72's own procedure for deleting individual copies is
        // "select the replicated group, on the object toolbar select Ungroup,
        // click to select individual objects and press Delete" — and the copies
        // are *generated*, so a plain ungroup would hand back the one original
        // and silently throw the other thirty-nine away. It bakes first and
        // then ungroups, under one EditRun so that one press is one undo.
        if (n && n->isReplicate()) {
            const Editor::EditRun one(m_editor, QStringLiteral("replicate/ungroup"));
            const int made = m_editor->releaseReplicate();
            m_editor->ungroupSelection();
            hint(QStringLiteral("Ungroup — %1 copy/copies are now objects you can select and "
                                "delete one at a time")
                         .arg(made));
            return;
        }
        m_editor->ungroupSelection();
        hint(QStringLiteral("Ungroup — %1 object(s) are loose again")
                     .arg(m_editor->selection().size()));
        return;
    }
    if (label == QLatin1String("Enter Group")) {
        hint(m_editor->enterGroup()
                     ? QStringLiteral("Entered the group — clicking now selects its members")
                     : QStringLiteral("Enter Group — nothing to enter"));
        return;
    }
    if (label == QLatin1String("Lift Stencil")) {
        const QString name = n ? n->stencil.name : QString();
        // Ctrl is g. 139's note: it takes the strokes outside the card as well.
        const bool tidy = mods & Qt::ControlModifier;
        const int masked = m_editor->liftStencil(id, tidy);
        if (masked < 0)
            return;
        hint(tidy ? QStringLiteral("Lifted \"%1\" — %2 object(s) kept only where the openings "
                                   "were, and everything off the card went too")
                            .arg(name)
                            .arg(masked)
                  : QStringLiteral("Lifted \"%1\" — %2 object(s) kept only where the openings "
                                   "were; Ctrl-click also clears the paint outside the card")
                            .arg(name)
                            .arg(masked));
        return;
    }
    if (label == QLatin1String("Release")) {
        // Three places put a Release on screen — §7.21's row, §7.23's row and
        // the two §8 overlays — and it bakes two different kinds of generated
        // artwork. Which one is the *selection's* answer and not the row's, so
        // every one of them dispatches here rather than wiring a Release each.
        // Asked of the whole selection and not of `n`, because a row's Release
        // acts on all of it where the bar only ever shows for one object.
        if (m_editor->selectedReplicate()) {
            const int made = m_editor->releaseReplicate();
            hint(QStringLiteral("Release — %1 generated copy/copies are now real objects")
                         .arg(made));
            return;
        }
        if (m_editor->selectedBlend()) {
            const int made = m_editor->releaseBlend();
            hint(QStringLiteral("Release — %1 generated step(s) are now real objects")
                         .arg(made));
            return;
        }
        hint(QStringLiteral("Release — select a blend or a replication first"));
        return;
    }
    // §7.23 #1's two modes, which g. 72 puts on this bar: they switch what the
    // next boundary drag means and change nothing in the document, so there is
    // nothing here to undo.
    if (label == QLatin1String("Replicate") || label == QLatin1String("Spacing")) {
        const bool spacing = label == QLatin1String("Spacing");
        setReplicateSpacingMode(spacing);
        if (onReplicateModeChanged)
            onReplicateModeChanged();
        hint(spacing ? QStringLiteral("Spacing — drag a corner handle to set the gaps between "
                                      "the copies")
                     : QStringLiteral("Replicate — drag a corner handle to add or remove "
                                      "copies"));
        return;
    }
    // g. 166's three, on the Export overlay's bar and in §8's row for the same
    // selection — two paths into one implementation, which is what §9's own
    // rule asks for and what the two Make … Fill commands owed when they
    // landed (UI-SPEC §9).
    if (label == QLatin1String("Export")) {
        if (onExportOverlay) {
            onExportOverlay();
        } else {
            // No window to open the dialog: the honest answer, not a silent
            // no-op. Only reachable in a test that built the canvas alone.
            hint(QStringLiteral("Export — there is no window to open the dialog"));
        }
        return;
    }
    if (label == QLatin1String("Bitmap Fill") || label == QLatin1String("Make Bitmap Fill")) {
        makeBitmapFillFromOverlay();
        return;
    }
    if (label == QLatin1String("Vector Fill") || label == QLatin1String("Make Vector Fill")) {
        makeVectorFillFromOverlay();
        return;
    }
    // Every label the spec puts on this bar is handled above. A new row in
    // spec/ui-spec.json with a button nothing here knows says so rather than
    // appearing to have worked.
    hint(QStringLiteral("%1 — specified in UI-SPEC §9, not implemented yet").arg(label));
}

void CanvasView::paintObjectBar(QPainter *p)
{
    const QVector<QPair<QString, QRectF>> buttons = objectBarLayout();
    if (buttons.isEmpty())
        return;
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setWorldTransform(QTransform());
    const QRectF bar = objectBarRect();
    // One surface behind the whole row and a separator between the buttons,
    // so three buttons read as one bar rather than as three loose chips.
    p->setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
    p->setBrush(Tokens::colour(QStringLiteral("surface-raised")));
    p->drawRoundedRect(bar, 4, 4);
    p->setPen(Tokens::colour(QStringLiteral("text")));
    for (int i = 0; i < buttons.size(); ++i) {
        if (i > 0) {
            p->setPen(QPen(Tokens::colour(QStringLiteral("border")), 1));
            const qreal x = buttons.at(i).second.left() - Tokens::px("sp-1") / 2.0;
            p->drawLine(QPointF(x, bar.top() + 4), QPointF(x, bar.bottom() - 4));
            p->setPen(Tokens::colour(QStringLiteral("text")));
        }
        p->drawText(buttons.at(i).second, Qt::AlignCenter, buttons.at(i).first);
    }
    p->restore();
}

void CanvasView::paintFurniture(QPainter *p)
{
    const qreal half = hairline(p);
    // Beyond the pasteboard there is nothing, and it is drawn as nothing.
    //
    // With glass on it is the desk (DESIGN-TOKENS §3.11): see-through, more
    // solid than the chrome so the drawing stays the subject, and it has to
    // *replace* what is under it rather than blend over it — over a scroll the
    // strip Qt exposes would otherwise build up layer on layer. The page and
    // everything on it is painted over this as before, solid.
    const bool glass = Glass::paints(this);
    if (glass) {
        p->save();
        p->setCompositionMode(QPainter::CompositionMode_Source);
        p->fillRect(rect(), Glass::deskColour());
        p->restore();
    } else {
        p->fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
    }

    const Page *page = m_editor->doc().page();
    if (!page)
        return;
    const QRectF pageR(screenAt(QPointF(0, 0)), screenAt(QPointF(page->width, page->height)));

    // §12.2: the pasteboard is a **band** around the page — half the page size
    // in every direction — and not the whole viewport. The edge is the point:
    // it is what makes it a pasteboard somebody can park an object on rather
    // than a background colour, and with no edge there was no way to tell the
    // area you can work in from the empty space past it. `View ▸ Pasteboard`
    // takes the board away and leaves the page standing on the sunken tone; it
    // does not hide what is parked out there, because the item toggles the
    // pasteboard and not the objects on it.
    if (m_pasteboard) {
        const QRectF board = pageR.adjusted(-pageR.width() / 2, -pageR.height() / 2,
                                            pageR.width() / 2, pageR.height() / 2);
        // On glass the band is the desk laid twice, so its edge still shows
        // where an object can be parked; still not solid.
        p->fillRect(board, glass ? Glass::deskColour()
                                 : Tokens::colour(QStringLiteral("pasteboard")));
    }

    // The page sits on the pasteboard and casts a soft shadow.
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
    const QColor colour = Tokens::colour(QStringLiteral("guide"));
    const auto line = [this, p, half](bool vertical, qreal at) {
        if (vertical) {
            const qreal x = screenAt(QPointF(at, 0)).x() + half;
            p->drawLine(QPointF(x, 0), QPointF(x, height()));
        } else {
            const qreal y = screenAt(QPointF(0, at)).y() + half;
            p->drawLine(QPointF(0, y), QPointF(width(), y));
        }
    };

    p->setPen(QPen(colour, 1));
    for (const Guide &g : page->guides) {
        // The guide being dragged is drawn by the preview below and not here,
        // so it is in one place on screen rather than two: the document still
        // holds it where it was, and will until the drag is let go.
        if (g.id == m_guideDragged)
            continue;
        line(g.vertical, g.at);
    }

    if (m_guidePreview) {
        p->setPen(QPen(colour, 1, Qt::DashLine));
        line(m_guidePreviewVertical, m_guidePreviewAt);
    }
}

void CanvasView::setShowPasteboard(bool on)
{
    if (m_pasteboard == on)
        return;
    m_pasteboard = on;
    update();
}

void CanvasView::setGuidePreview(bool active, bool vertical, qreal at, int existing)
{
    m_guidePreview = active;
    m_guidePreviewVertical = vertical;
    m_guidePreviewAt = at;
    m_guideDragged = active ? existing : 0;
    update();
}

// --------------------------------------------------- overlays (§4 #18) ---

QRectF CanvasView::overlayRect(Editor::OverlayKind kind) const
{
    const Document &d = m_editor->doc();
    const Overlay &ov = kind == Editor::OverlayKind::Export ? d.exportOverlay : d.printOverlay;
    if (!ov.rect.isNull())
        return ov.rect;
    // Never placed: the page is the first answer, because an overlay that
    // appeared as a dot in the corner is a control nobody can find.
    const Page *page = d.page();
    return page ? QRectF(0, 0, page->width, page->height) : QRectF();
}

QPointF CanvasView::overlayHandlePos(const QRectF &r, Handles::Kind k)
{
    switch (k) {
    case Handles::Kind::NW: return r.topLeft();
    case Handles::Kind::N:  return QPointF(r.center().x(), r.top());
    case Handles::Kind::NE: return r.topRight();
    case Handles::Kind::E:  return QPointF(r.right(), r.center().y());
    case Handles::Kind::SE: return r.bottomRight();
    case Handles::Kind::S:  return QPointF(r.center().x(), r.bottom());
    case Handles::Kind::SW: return r.bottomLeft();
    case Handles::Kind::W:  return QPointF(r.left(), r.center().y());
    default: return QPointF();
    }
}

QRectF CanvasView::resizedBy(const QRectF &rect, Handles::Kind handle, QPointF to)
{
    QRectF r = rect;
    switch (handle) {
    case Handles::Kind::NW: r.setTopLeft(to); break;
    case Handles::Kind::N:  r.setTop(to.y()); break;
    case Handles::Kind::NE: r.setTopRight(to); break;
    case Handles::Kind::E:  r.setRight(to.x()); break;
    case Handles::Kind::SE: r.setBottomRight(to); break;
    case Handles::Kind::S:  r.setBottom(to.y()); break;
    case Handles::Kind::SW: r.setBottomLeft(to); break;
    case Handles::Kind::W:  r.setLeft(to.x()); break;
    default: break;
    }
    // Dragging an edge past its opposite flips the rectangle rather than
    // collapsing it, which is what every other box on this canvas does.
    return r.normalized();
}

void CanvasView::selectOverlay(Editor::OverlayKind kind)
{
    // Turning it on is part of selecting it: §9's bar and §8's row are drawn
    // about a region, and a region nobody can see is not one you are aiming.
    m_editor->setOverlayVisible(kind, true);
    if (!m_editor->selection().isEmpty())
        m_editor->clearSelection();
    if (m_overlaySel && m_overlaySelKind == kind)
        return;
    m_overlaySel = true;
    m_overlaySelKind = kind;
    update();
    Q_EMIT overlaySelectionChanged();
}

void CanvasView::clearOverlaySelection()
{
    if (!m_overlaySel)
        return;
    m_overlaySel = false;
    update();
    Q_EMIT overlaySelectionChanged();
}

bool CanvasView::deleteOwnSelection()
{
    // In the node tool, Delete means the selected *nodes*. Deleting the whole
    // object from under a node edit would be a nasty surprise.
    if (m_mode == Mode::NodeEdit && !m_nodeSel.isEmpty()) {
        nodeDelete();
        return true;
    }
    // §34.4: with an overlay selected, Delete takes the region **off the
    // page** and keeps the rectangle — the same thing the menu item's tick
    // does, because `visible` and `rect` are two fields for exactly this
    // reason (§34.1). It cannot mean "delete the artwork inside it": nothing
    // was selected, and a key that threw away a drawing because a chrome
    // rectangle was over it would be unforgivable. It cannot mean "forget the
    // region" either — that is the aiming, and it is the only work the feature
    // asks of anybody.
    if (m_overlaySel) {
        const Editor::OverlayKind kind = m_overlaySelKind;
        m_editor->setOverlayVisible(kind, false);
        clearOverlaySelection();
        hint(kind == Editor::OverlayKind::Export
                     ? tr("Export Overlay is off the page — the region it was aimed at is "
                          "kept; turn it back on from the Overlays control")
                     : tr("Print Overlay is off the page — the region it was aimed at is "
                          "kept; turn it back on from the Overlays control"));
        return true;
    }
    return false;
}

bool CanvasView::makeBitmapFillFromOverlay()
{
    if (!m_overlaySel)
        return false;
    const QRectF region = overlayRect(m_overlaySelKind);
    if (region.width() < 1 || region.height() < 1)
        return false;

    PictureExport::Options o;
    o.area = PictureExport::Area::SelectedArea;
    o.region = region;
    // The document's own resolution, so one document pixel is one image pixel:
    // a fill made from the page at 1:1 is the only scale that needs no
    // explaining, and §7.14 #8's Scale is where a different one belongs.
    o.dpi = 96;
    // Transparent, because the paper is not part of what was aimed at. A fill
    // carrying the page colour would put a white block behind every shape it
    // was painted on, and the page is the one thing the region always covers.
    o.transparent = true;
    const QImage pixels = PictureExport::render(m_editor->doc(), m_editor->selection(), o);
    if (pixels.isNull())
        return false;

    const QString name = overlayFillName();
    if (!m_editor->addBitmapFill(name, pixels))
        return false;
    const Doc::Bitmap *made = Textures::byName(m_editor->doc().bitmaps, name);
    if (!made)
        return false;
    setFillPaint(Textures::paintFor(*made));
    hint(tr("Make Bitmap Fill — \"%1\", %2 × %3, in the Swatch panel's Bitmap ▸ Document "
            "and on the Fill swatch")
                 .arg(name)
                 .arg(pixels.width())
                 .arg(pixels.height()));
    return true;
}

bool CanvasView::makeVectorFillFromOverlay()
{
    if (!m_overlaySel)
        return false;
    const QRectF region = overlayRect(m_overlaySelKind);
    const QString name = overlayFillName();
    if (!m_editor->addPatternFromRegion(name, region)) {
        hint(tr("Make Vector Fill — there is nothing inside the region to tile"));
        return false;
    }
    const Doc::Pattern *made = nullptr;
    for (const Doc::Pattern &p : m_editor->doc().patterns) {
        if (p.name == name)
            made = &p;
    }
    if (!made)
        return false;
    setFillPaint(Doc::Paint::pattern(*made));
    hint(tr("Make Vector Fill — \"%1\", %2 element(s), in the Swatch panel's "
            "Vector ▸ My Patterns and on the Fill swatch")
                 .arg(name)
                 .arg(made->elements.size()));
    return true;
}

QString CanvasView::overlayFillName() const
{
    // The Export Name names the fill too: one field, because a region with a
    // name has already been named and asking twice in a modal would be the
    // only dialog in this feature.
    const Document &d = m_editor->doc();
    const Overlay &ov = m_overlaySelKind == Editor::OverlayKind::Export ? d.exportOverlay
                                                                       : d.printOverlay;
    if (!ov.name.isEmpty())
        return ov.name;
    // Numbered off the two libraries together, so the pair made from one
    // region without naming it do not come out as one name twice.
    return tr("Region %1").arg(d.patterns.size() + d.bitmaps.size() + 1);
}

bool CanvasView::overlayHit(QPointF screenPt, Editor::OverlayKind *kind,
                            Handles::Kind *handle) const
{
    const Document &d = m_editor->doc();
    // Export first: the arrow calls it "the one people use", so when both are
    // on and overlapping it is the one a press picks up.
    const Editor::OverlayKind order[] = {Editor::OverlayKind::Export, Editor::OverlayKind::Print};
    for (Editor::OverlayKind k : order) {
        const Overlay &ov = k == Editor::OverlayKind::Export ? d.exportOverlay : d.printOverlay;
        if (!ov.visible)
            continue;
        const QRectF box(screenAt(overlayRect(k).topLeft()), screenAt(overlayRect(k).bottomRight()));
        static const Handles::Kind kinds[] = {Handles::Kind::NW, Handles::Kind::N,
                                              Handles::Kind::NE, Handles::Kind::E,
                                              Handles::Kind::SE, Handles::Kind::S,
                                              Handles::Kind::SW, Handles::Kind::W};
        for (Handles::Kind h : kinds) {
            const QPointF c = overlayHandlePos(box, h);
            // §12.4's 7px squares, grabbed the way everything else on the
            // canvas is.
            if (qAbs(c.x() - screenPt.x()) <= Handles::kHandle / 2.0 + 1
                && qAbs(c.y() - screenPt.y()) <= Handles::kHandle / 2.0 + 1) {
                *kind = k;
                *handle = h;
                return true;
            }
        }
        if (box.contains(screenPt)) {
            *kind = k;
            *handle = Handles::Kind::None; // the middle: a move
            return true;
        }
    }
    return false;
}

void CanvasView::paintOverlays(QPainter *p)
{
    const Document &d = m_editor->doc();
    const QColor accent = Tokens::colour(QStringLiteral("accent"));
    QColor wash = accent;
    wash.setAlphaF(0.10f);

    const Editor::OverlayKind order[] = {Editor::OverlayKind::Print, Editor::OverlayKind::Export};
    for (Editor::OverlayKind k : order) {
        const Overlay &ov = k == Editor::OverlayKind::Export ? d.exportOverlay : d.printOverlay;
        if (!ov.visible)
            continue;
        const QRectF docRect = m_overlayDrag && m_overlayKind == k ? m_overlayLive : overlayRect(k);
        if (docRect.isNull())
            continue;
        const QRectF box(screenAt(docRect.topLeft()), screenAt(docRect.bottomRight()));
        const bool chosen = m_overlaySel && m_overlaySelKind == k;

        p->save();
        p->setBrush(wash);
        // Selected reads as a solid edge and filled handles, the way a
        // selected object does; aimed-but-not-selected keeps the dashed one.
        // The overlay was drawn with handles before anything could select it,
        // so without this difference "selected" would be invisible.
        p->setPen(QPen(accent, chosen ? 2 : 1, chosen ? Qt::SolidLine : Qt::DashLine));
        p->drawRect(box);

        // Its Export Name, in the corner where the region starts, so the thing
        // §8's field names can be told from the other overlay on the page.
        const Overlay &named = k == Editor::OverlayKind::Export ? d.exportOverlay
                                                                : d.printOverlay;
        if (chosen && !named.name.isEmpty()) {
            const QFontMetricsF fm(font());
            const QRectF tab(box.left(), box.top() - fm.height() - 2,
                             fm.horizontalAdvance(named.name) + 8, fm.height() + 2);
            p->setPen(Qt::NoPen);
            p->setBrush(accent);
            p->drawRect(tab);
            p->setPen(Tokens::colour(QStringLiteral("text-on-accent")));
            p->drawText(tab, Qt::AlignCenter, named.name);
            p->setBrush(wash);
        }

        // The eight handles, drawn from the same function the press hits.
        p->setBrush(chosen ? accent : Tokens::colour(QStringLiteral("handle-fill")));
        p->setPen(QPen(accent, 1));
        static const Handles::Kind kinds[] = {Handles::Kind::NW, Handles::Kind::N,
                                              Handles::Kind::NE, Handles::Kind::E,
                                              Handles::Kind::SE, Handles::Kind::S,
                                              Handles::Kind::SW, Handles::Kind::W};
        const qreal h = Handles::kHandle;
        for (Handles::Kind kind : kinds) {
            const QPointF c = overlayHandlePos(box, kind);
            p->drawRect(QRectF(c.x() - h / 2, c.y() - h / 2, h, h));
        }
        p->restore();
    }
}

qreal CanvasView::snapGuide(bool vertical, QPointF docPt, bool suspended) const
{
    const qreal plain = vertical ? docPt.x() : docPt.y();
    if (suspended)
        return plain;
    const Snapping::Result r = Snapping::snapPoint(m_editor->doc(), m_vp, docPt);
    if (vertical)
        return r.snappedX ? r.point.x() : plain;
    return r.snappedY ? r.point.y() : plain;
}

int CanvasView::guideAt(QPointF screenPt) const
{
    const Document &d = m_editor->doc();
    if (!m_guides || !d.guidesVisible)
        return 0;
    const Page *page = d.page();
    if (!page)
        return 0;
    // Screen pixels, like every other handle on the canvas (§12.4), so a guide
    // is no harder to grab at 25% than at 400%.
    constexpr qreal kGrab = 4.0;
    for (const Guide &g : page->guides) {
        const QPointF on = screenAt(g.vertical ? QPointF(g.at, 0) : QPointF(0, g.at));
        const qreal away = g.vertical ? qAbs(on.x() - screenPt.x()) : qAbs(on.y() - screenPt.y());
        if (away <= kGrab)
            return g.id;
    }
    return 0;
}

// ------------------------------------------------------------- warps (§H) ---

int CanvasView::warpTarget() const
{
    // One object at a time. A warp is measured against *that* object's box, so
    // two selected objects have two different nets and one set of handles
    // could not stand for both.
    if (m_editor->selection().size() != 1)
        return 0;
    const int id = m_editor->selection().first();
    const Node *n = Doc::find(m_editor->doc(), id);
    return n && !n->locked && Doc::warpActive(n->warp) ? id : 0;
}

QVector<QPointF> CanvasView::warpHandles() const
{
    const int id = warpTarget();
    if (!id)
        return {};
    const Node *n = Doc::find(m_editor->doc(), id);
    const QTransform toScreen = Geom::mul(m_vp.matrix(), worldTransform(m_editor->doc(), id));
    // A control point is a position in the node's own local space — and if a
    // group above it is warped, that position is itself mapped on the way out
    // (FORMATS §29.10). Without this the handles of an object inside a warped
    // group would sit where the object is not, which is the one thing §29.8
    // says must not be expressible.
    const Doc::WarpChain above = Doc::warpChainFor(m_editor->doc(), id);
    const auto screen = [&](QPointF p) { return toScreen.map(above.map(p)); };
    QVector<QPointF> out;
    if (n->warp.kind == Doc::Warp::Rotate) {
        // Instant 3D has no control points — its corners are *computed* from
        // its angles, so a handle on one would be claiming the object is
        // somewhere the projection says it is not. What it has instead is one
        // grip at the centre: drag it to turn the object in space.
        out.push_back(screen(n->warp.box.center()));
        return out;
    }
    for (const QPointF &pt : n->warp.pts)
        out.push_back(screen(pt));
    return out;
}

void CanvasView::paintWarpHandles(QPainter *p)
{
    const QVector<QPointF> pts = warpHandles();
    if (pts.isEmpty())
        return;
    const int id = warpTarget();
    const Node *n = Doc::find(m_editor->doc(), id);
    const QColor stroke = Tokens::colour(QStringLiteral("handle-stroke"));
    const QColor accent = Tokens::colour(QStringLiteral("selection"));

    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);

    if (n->warp.kind == Doc::Warp::Rotate) {
        // A ring with the two axes through it: the shape of the gesture, which
        // is a drag sideways for one angle and up for the other.
        const QPointF c = pts.first();
        p->setPen(QPen(accent, 1.5));
        p->setBrush(Tokens::colour(QStringLiteral("handle-fill")));
        p->drawEllipse(c, 7, 7);
        p->setPen(QPen(accent, 1));
        p->drawLine(c - QPointF(4, 0), c + QPointF(4, 0));
        p->drawLine(c - QPointF(0, 4), c + QPointF(0, 4));
        p->restore();
        return;
    }

    // The net itself, so a mesh reads as a grid rather than as sixteen loose
    // dots. Perspective has four points and one quad; a mesh is four rows and
    // four columns of its own control net — not of the *patch*, which bends
    // between them, but the net is what the handles belong to and drawing the
    // bent patch would suggest you can drag the curve rather than the point.
    p->setPen(QPen(accent, 1, Qt::DotLine));
    p->setBrush(Qt::NoBrush);
    if (n->warp.kind == Doc::Warp::Mesh && pts.size() == 16) {
        for (int j = 0; j < 4; ++j) {
            for (int i = 0; i < 3; ++i) {
                p->drawLine(pts.at(j * 4 + i), pts.at(j * 4 + i + 1));
                p->drawLine(pts.at(i * 4 + j), pts.at((i + 1) * 4 + j));
            }
        }
    } else if (pts.size() == 4) {
        p->drawPolygon(QPolygonF(pts));
    }

    p->setPen(QPen(stroke, 1));
    for (int i = 0; i < pts.size(); ++i) {
        // The four corners are filled and the rest are hollow: a mesh's corner
        // is the point most people reach for, and sixteen identical dots give
        // no clue which of them frames the object.
        const bool corner = n->warp.kind != Doc::Warp::Mesh || i == 0 || i == 3 || i == 12
                || i == 15;
        p->setBrush(corner ? accent : Tokens::colour(QStringLiteral("handle-fill")));
        p->drawEllipse(pts.at(i), corner ? 3.5 : 2.5, corner ? 3.5 : 2.5);
    }
    p->restore();
}

void CanvasView::paintNodePoints(QPainter *p)
{
    const Document &d = m_editor->doc();
    const QColor stroke = Tokens::colour(QStringLiteral("handle-stroke"));
    const QColor fill = Tokens::colour(QStringLiteral("handle-fill"));
    const QColor accent = Tokens::colour(QStringLiteral("selection"));
    const int target = curveTarget();

    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);

    const auto diamond = [](QPointF c, qreal r) {
        QPolygonF poly;
        poly << c + QPointF(0, -r) << c + QPointF(r, 0) << c + QPointF(0, r) << c + QPointF(-r, 0);
        return poly;
    };

    for (int id : m_editor->selection()) {
        const Node *n = Doc::find(d, id);
        if (!n)
            continue;
        const QTransform toScreen = Geom::mul(m_vp.matrix(), worldTransform(d, id));

        if (id == target && n->type == NodeType::Path) {
            const QVector<Curve::Sub> subs = Curve::fromCmds(n->cmds);

            // Handles of the selected nodes only. Drawing every handle on a
            // 200-node path is unreadable, and nothing can be dragged that is
            // not selected anyway.
            p->setPen(QPen(accent, 1));
            for (int flat : m_nodeSel) {
                const Curve::Site s = Curve::siteAt(subs, flat);
                if (!s.isValid())
                    continue;
                const Curve::Anchor &a = subs.at(s.sub).anchors.at(s.index);
                const QPointF at = toScreen.map(a.p);
                for (const bool isOut : {true, false}) {
                    if (isOut ? !a.hasOut : !a.hasIn)
                        continue;
                    const QPointF h = toScreen.map(isOut ? a.out : a.in);
                    p->setBrush(Qt::NoBrush);
                    p->drawLine(at, h);
                    p->setBrush(accent);
                    p->drawEllipse(h, 3, 3);
                }
            }

            int flat = 0;
            for (const Curve::Sub &s : subs) {
                for (int i = 0; i < s.anchors.size(); ++i, ++flat) {
                    const QPointF c = toScreen.map(s.anchors.at(i).p);
                    const bool picked = m_nodeSel.contains(flat);
                    p->setPen(QPen(picked ? accent : stroke, 1));
                    p->setBrush(picked ? accent : fill);
                    // Symmetric and smooth nodes read as circles, corners as
                    // diamonds, so the node type is visible without clicking.
                    if (Curve::kindAt(s, i) == Curve::Kind::Sharp)
                        p->drawPolygon(diamond(c, 4));
                    else
                        p->drawEllipse(c, 3.6, 3.6);
                }
            }
            continue;
        }

        p->setPen(QPen(stroke, 1));
        const QVector<QPointF> pts = editPoints(*n);
        const bool editable = n->type == NodeType::Line || n->type == NodeType::Path;
        for (const QPointF &local : pts) {
            // A rect or an ellipse has no nodes to edit until it is converted,
            // so its markers are hollow — the shape of "not yet".
            p->setBrush(editable ? fill : Qt::NoBrush);
            p->drawPolygon(diamond(toScreen.map(local), 4));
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

    if (m_drag == Drag::Lasso && m_lasso.size() > 1) {
        // Drawn already closed, because that is the region it will test
        // against: a lasso that looked open and then behaved as though it were
        // shut would be selecting things the user did not see it round.
        QColor wash = accent;
        wash.setAlpha(28);
        p->setPen(QPen(accent, 1, Qt::DashLine));
        p->setBrush(wash);
        p->drawPath(m_vp.matrix().map(lassoPath()));
    }

    if (m_drag == Drag::ReplicateBoundary) {
        // §12.4's "Replicate boundary": a dashed accent box with corner
        // handles (g. 71). Drawn from the replicated object's own top-left
        // corner, because that is the corner the lattice counts from — a box
        // drawn from wherever the press landed would not be the box the release
        // is about to measure.
        const Node *g = Doc::find(m_editor->doc(), m_replicateOn);
        const QRectF cell = g && g->isReplicate() ? Doc::replicateCell(*g)
                                                 : Doc::worldBounds(m_editor->doc(),
                                                                    {m_replicateOn});
        const QRectF box = Geom::mapRect(m_vp.matrix(),
                                         QRectF(cell.topLeft(), m_dragDoc).normalized());
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 3));
        p->drawRect(box);
        p->setPen(QPen(accent, 1.5, Qt::DashLine));
        p->drawRect(box);
        p->setPen(QPen(accent, 1));
        p->setBrush(Tokens::colour(QStringLiteral("handle-fill")));
        for (const QPointF &corner : {box.topLeft(), box.topRight(), box.bottomLeft(),
                                      box.bottomRight()})
            p->drawRect(QRectF(corner.x() - 3.5, corner.y() - 3.5, 7, 7));
        p->restore();
        return;
    }

    if (m_drag == Drag::BlendTo || m_drag == Drag::ShapeBuildTo) {
        // g. 135's dashed line. Drawn to the pointer rather than to the object
        // under it, so that a drag which is not yet over anything looks
        // unfinished — which it is.
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 3));
        p->drawLine(m_pressPos, m_lastPos);
        p->setPen(QPen(accent, 1.5, Qt::DashLine));
        p->drawLine(m_pressPos, m_lastPos);
        p->restore();
        return;
    }

    // §7.26 #10's connection points, and the live preview of both §B gestures.
    // Chrome, so it is drawn in screen space over the artwork and never goes
    // anywhere near the document.
    if (m_mode == Mode::Dimension || m_mode == Mode::Connector) {
        p->setRenderHint(QPainter::Antialiasing, true);
        if (m_showPorts) {
            const QPointF under = docAt(m_lastPos);
            const Doc::Pin caught = pinAt(under);
            for (int id : portableIds(m_editor->doc())) {
                const QVector<QPointF> ports = Measure::ports(m_editor->doc(), id);
                for (int i = 0; i < ports.size(); ++i) {
                    const QPointF at = m_vp.docToScreen(ports.at(i));
                    // The one under the pointer is drawn larger and filled,
                    // because the overlay's job is not to list the ports but to
                    // say which one a press would take (`pinAt`).
                    const bool hot = caught.node == id && caught.port == i;
                    p->setPen(QPen(Qt::white, hot ? 2.0 : 1.0));
                    p->setBrush(hot ? QBrush(accent) : QBrush(QColor(255, 255, 255, 190)));
                    const qreal r = hot ? 4.5 : 2.5;
                    p->drawEllipse(at, r, r);
                }
            }
        }
        if (m_drag == Drag::DimensionSpan || m_drag == Drag::ConnectorTo) {
            const QPointF a = m_vp.docToScreen(m_pressDoc);
            const QPointF b = m_vp.docToScreen(m_dragDoc);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(Qt::white, 3));
            p->drawLine(a, b);
            p->setPen(QPen(accent, 1.5, Qt::DashLine));
            p->drawLine(a, b);
        }
        if (m_dimArmed) {
            // The dimension line itself, as it would land. The real geometry
            // rather than a sketch of it: the offset is the thing being chosen,
            // and a preview that did not show the extension lines and the label
            // would not show what is being decided.
            Doc::Dimension probe = m_dimOptions;
            probe.a = m_dimA;
            probe.b = m_dimB;
            probe.lineOffset = m_dimOffset;
            const Node preview =
                    Measure::dimensionNode(m_editor->doc(), probe, strokeStyle());
            p->setPen(Qt::NoPen);
            p->setBrush(accent);
            p->setOpacity(0.75);
            p->drawPath(m_vp.matrix().map(preview.path()));
            p->setOpacity(1.0);
        }
        p->restore();
        return;
    }

    if (m_drag == Drag::Create && m_mode == Mode::Camera) {
        // Snapped to the ratio as it is dragged, because a camera that jumps to
        // a different shape when you let go is a camera you cannot aim.
        const QRectF box = Anim::snapToRatio(QRectF(m_pressDoc, m_dragDoc).normalized(),
                                             m_editor->doc().slideRatio);
        const QRectF r = m_vp.docToScreen(box);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 2));
        p->drawRect(r);
        p->setPen(QPen(accent, 1, Qt::DashLine));
        p->drawRect(r);
        p->restore();
        return;
    }

    if (m_drag == Drag::Create && (m_mode == Mode::Picture || m_mode == Mode::Crop)) {
        // Both of these drag a rectangle whose *edges* are the answer, so they
        // are drawn as a marquee rather than as a preview object. The crop also
        // dims what the drag is about to throw away, which is the one thing
        // that makes a destructive gesture legible before you let go.
        const QRectF r(screenAt(m_pressDoc), screenAt(m_dragDoc));
        if (m_mode == Mode::Crop) {
            const int sel = m_editor->selection().isEmpty() ? 0 : m_editor->selection().first();
            if (sel) {
                QPainterPath outside;
                outside.addRect(rect());
                QPainterPath keep;
                keep.addRect(r.normalized());
                p->setPen(Qt::NoPen);
                p->setBrush(QColor(0, 0, 0, 90));
                p->drawPath(outside.subtracted(keep));
            }
        }
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 2));
        p->drawRect(r.normalized());
        p->setPen(QPen(accent, 1, Qt::DashLine));
        p->drawRect(r.normalized());
    } else if (m_drag == Drag::Create) {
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

    // The gradient axis, whenever the Fill tool has a gradient to aim. Drawn
    // persistently rather than only while dragging: the handles are how it is
    // picked up again.
    QPointF gFrom, gTo;
    if (gradientHandles(&gFrom, &gTo)) {
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 3));
        p->drawLine(gFrom, gTo);
        p->setPen(QPen(accent, 1.4));
        p->drawLine(gFrom, gTo);
        const QColor fillHandle = Tokens::colour(QStringLiteral("handle-fill"));
        const QColor edge = Tokens::colour(QStringLiteral("handle-stroke"));
        p->setPen(QPen(edge, 1.2));
        p->setBrush(fillHandle);
        p->drawEllipse(gFrom, 4.5, 4.5);
        // The far end is square, so the two are told apart at a glance.
        p->drawRect(QRectF(gTo.x() - 4, gTo.y() - 4, 8, 8));
    }

    // §13.16's patch fills instead of an axis: the fill path, and a handle per
    // corner **filled with that corner's own colour**, because which colour sits
    // where is the only question a four-colour fill raises.
    if (const QVector<QPointF> corners = gradientCorners(); corners.size() >= 3) {
        const Node *n = Doc::find(m_editor->doc(), gradientTarget());
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(Qt::white, 3));
        p->drawPolygon(QPolygonF(corners));
        p->setPen(QPen(accent, 1.4));
        p->drawPolygon(QPolygonF(corners));
        const QColor edge = Tokens::colour(QStringLiteral("handle-stroke"));
        for (int i = 0; i < corners.size(); ++i) {
            const qreal t = corners.size() > 1 ? qreal(i) / (corners.size() - 1) : 0.0;
            p->setPen(QPen(edge, 1.2));
            // The stop's colour and not its `effective()`: a corner the
            // Transparency panel has taken to clear is still a handle, and an
            // invisible one would be a handle you cannot find.
            p->setBrush(n ? n->fill.rampAt(t).colour : accent);
            p->drawEllipse(corners.at(i), 4.5, 4.5);
        }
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

    if (m_penActive && !m_pen.anchors.isEmpty()) {
        p->setRenderHint(QPainter::Antialiasing, true);

        // The committed part of the curve, plus a rubber-band segment to the
        // pointer that previews the next one with its handles.
        Curve::Sub preview = m_pen;
        if (m_drag != Drag::PenHandle) {
            Curve::Anchor live;
            live.p = docAt(m_lastPos);
            live.in = live.out = live.p;
            preview.anchors.push_back(live);
        }
        Node n;
        n.type = NodeType::Path;
        n.cmds = Curve::toCmds({preview});
        QPainterPath path = m_vp.matrix().map(n.path());
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(m_stroke.paint.effective(), qMax(1.0, m_stroke.width * m_vp.zoom)));
        p->drawPath(path);

        const Curve::Anchor &last = m_pen.anchors.last();
        if (last.hasOut) {
            p->setPen(QPen(accent, 1));
            p->drawLine(screenAt(last.p), screenAt(last.out));
            if (last.hasIn)
                p->drawLine(screenAt(last.p), screenAt(last.in));
            p->setBrush(accent);
            p->drawEllipse(screenAt(last.out), 3, 3);
            if (last.hasIn)
                p->drawEllipse(screenAt(last.in), 3, 3);
        }

        p->setPen(QPen(accent, 1));
        p->setBrush(Tokens::colour(QStringLiteral("handle-fill")));
        for (const Curve::Anchor &a : m_pen.anchors) {
            const QPointF c = screenAt(a.p);
            p->drawRect(QRectF(c.x() - 2.5, c.y() - 2.5, 5, 5));
        }
    }

    p->restore();
}

// ------------------------------------------------------------------- input ---

void CanvasView::mousePressEvent(QMouseEvent *e)
{
    // "Holding Alt *before* a normal resize": the press is where that is read,
    // because a modifier held since before the canvas had the keyboard never
    // produced a key event here at all.
    setAltHeld(e->modifiers() & Qt::AltModifier);

    // JAN-485: another button goes down while the right one is still held.
    // JAN-417's arm below answers `Qt::RightButton` only, so without this the
    // candidate pan stays armed underneath somebody else's gesture: the
    // release settles it and replays a right-click the user never made, and if
    // the chord travels at all the move handler pans the view out from under
    // the gesture and strands `m_drag` on the way out.
    //
    // Ahead of everything, because a press that lands on the object bar or on
    // a guide returns long before the arm is reached, and that press has to
    // disarm as much as any other.
    if (e->button() != Qt::RightButton && m_rightPan != RightPan::None) {
        // A pan already under way keeps the pointer; the press is dropped
        // rather than cancelling it. The move handler returns ahead of
        // `m_drag` while a pan is live, so a tool gesture started here would
        // never see a move event and would settle on a stale rectangle at its
        // own release — dropping the press is both the smaller change and the
        // only one that leaves nothing half-begun.
        if (m_rightPan == RightPan::Panning)
            return;
        m_rightPan = RightPan::None;
    }

    setFocus();
    const QPointF pos = e->position();
    const QPointF doc = docAt(pos);
    m_pressPos = pos;
    m_lastPos = pos;
    m_pressDoc = doc;
    m_dragDoc = doc;
    m_snap = Snapping::Result{};

    // §9's object bar. Ahead of every tool, because it is chrome drawn over
    // the canvas and a press that landed on it must not also start a drag on
    // whatever is underneath.
    if (e->button() == Qt::LeftButton) {
        for (const auto &button : objectBarLayout()) {
            if (button.second.contains(pos)) {
                runObjectBarCommand(button.first, e->modifiers());
                return;
            }
        }
    }

    // §4 item 18's overlay, ahead of the guide and of selection: it is chrome
    // drawn over the page, so a press that landed on it is a press on it and
    // not on the artwork underneath. Only with the Pointer, like the guide.
    if (e->button() == Qt::LeftButton && m_mode == Mode::Select && !m_spaceDown) {
        Editor::OverlayKind kind = Editor::OverlayKind::Export;
        Handles::Kind handle = Handles::Kind::None;
        if (overlayHit(pos, &kind, &handle)) {
            // The press selects it as well as starting the drag, which is how
            // every other press on this canvas works: the thing you grabbed is
            // the thing the context toolbar is now about (§8). Selecting it
            // clears the objects, so Delete has one answer (§34.4).
            selectOverlay(kind);
            m_overlayDrag = true;
            m_overlayKind = kind;
            m_overlayHandle = handle;
            m_overlayLive = overlayRect(kind);
            m_overlayGrab = doc;
            m_drag = handle == Handles::Kind::None ? Drag::OverlayMove : Drag::OverlayScale;
            hint(kind == Editor::OverlayKind::Export
                         ? QStringLiteral("Export Overlay — drag to aim it, handles resize; "
                                          "Delete takes it off the page")
                         : QStringLiteral("Print Overlay — drag to aim it, handles resize; "
                                          "Delete takes it off the page"));
            update();
            return;
        }
        // A press that missed both overlays is a press on the drawing, so the
        // overlay stops being the selected thing — before the branches below
        // run, because one of them is about to select an object.
        clearOverlaySelection();
    }

    // §12.1: a guide is grabbed with the Pointer, ahead of selection, because
    // a press within four pixels of a guide line is a press on the guide and
    // not on whatever happens to be behind it. Only the Pointer: every other
    // tool has its own job for a press on empty paper.
    if (e->button() == Qt::LeftButton && m_mode == Mode::Select && !m_spaceDown) {
        if (const int id = guideAt(pos)) {
            const Guide *g = nullptr;
            if (const Page *page = m_editor->doc().page()) {
                for (const Guide &candidate : page->guides) {
                    if (candidate.id == id)
                        g = &candidate;
                }
            }
            if (g) {
                m_drag = Drag::GuideMove;
                setGuidePreview(true, g->vertical, g->at, id);
                hint(QStringLiteral("Guide — drag to move it, or off the page to delete it"));
                return;
            }
        }
    }

    // Middle button, or space held, pans in every tool.
    if (e->button() == Qt::MiddleButton || m_spaceDown || m_mode == Mode::Pan) {
        m_drag = Drag::Panning;
        m_panOrigin = m_vp.origin;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    // JAN-417: and so does the right button — but a right-press has not decided
    // yet, so it does nothing at all. It arms a candidate pan; `mouseMoveEvent`
    // turns that into a pan once the pointer passes the drag threshold, and
    // `mouseReleaseEvent` replays the whole press as a right-click if it never
    // did. `m_rightReplay` is that replay, which must fall through to the tools.
    //
    // `m_drag == Drag::None` because a right-press *during* somebody else's
    // drag is not a candidate pan: there is already a gesture in flight, and
    // hijacking it would be a change to what a chorded press does today. It
    // falls through to the tools instead, exactly as it did.
    if (e->button() == Qt::RightButton && !m_rightReplay && m_drag == Drag::None) {
        m_rightPan = RightPan::Armed;
        m_rightPanOrigin = m_vp.origin;
        m_rightPressPos = pos;
        m_rightPressMods = e->modifiers();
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
            const Paint p = Paint::solid(picked, m_fill.alpha);
            setFillPaint(p);
            if (!m_editor->selection().isEmpty())
                m_editor->setFill(p);
            hint(QStringLiteral("Colour Picker — picked %1").arg(picked.name()));
        }
        return;
    }

    if (m_mode == Mode::Flood) {
        if (!floodAt(doc))
            hint(QStringLiteral("Flood — nothing to flood at that point"));
        return;
    }

    if (m_mode == Mode::Fill) {
        // An existing gradient's handles come first: the Fill tool is where a
        // gradient is aimed, and clicking its handle must not re-fill the
        // object out from under the drag.
        QPointF gFrom, gTo;
        if (gradientHandles(&gFrom, &gTo)) {
            if (QLineF(pos, gFrom).length() <= 7) {
                m_drag = Drag::GradientFrom;
                return;
            }
            if (QLineF(pos, gTo).length() <= 7) {
                m_drag = Drag::GradientTo;
                return;
            }
        }
        // And a patch's corners, for the same reason: they are how its fill path
        // is picked up again.
        const QVector<QPointF> corners = gradientCorners();
        for (int i = 0; i < corners.size(); ++i) {
            if (QLineF(pos, corners.at(i)).length() > 7)
                continue;
            m_drag = Drag::GradientCorner;
            m_gradientCorner = i;
            return;
        }

        const int id = pick(doc);
        if (id) {
            m_editor->setSelection({id});
            m_editor->setFill(m_fill);
            if (m_fill.isPatch()) {
                // Nothing to aim from a single drag — a patch is three corners
                // or more, so the gesture that edits one is dragging them, and
                // the handles this click just put on screen are where that
                // starts.
                hint(QStringLiteral("Fill — applied the %1 fill; drag its corner handles to "
                                    "aim it")
                             .arg(Doc::paintKindName(m_fill.kind)));
            } else if (m_fill.isGradient()) {
                // Dragging after the click aims the ramp, from where the
                // pointer went down to where it comes up.
                m_drag = Drag::GradientTo;
                const QPointF u = gradientUnitAt(doc);
                m_editor->setFillGradientAxis(u, u);
                hint(QStringLiteral("Fill — drag to aim the %1 gradient")
                             .arg(Doc::paintKindName(m_fill.kind)));
            } else {
                hint(QStringLiteral("Fill — applied %1").arg(m_fill.colour.name()));
            }
        }
        return;
    }

    // A click inside the text being edited moves the caret, whatever tool is
    // active — otherwise the caret and the pointer disagree about where you
    // are typing.
    if (m_textNode) {
        const int hit = pick(doc);
        if (hit == m_textNode) {
            const int at = textIndexAt(pos);
            moveCaret(at, e->modifiers() & Qt::ShiftModifier);
            m_drag = Drag::TextSelect;
            return;
        }
        // Outside it: commit, then let the press fall through to the tool so
        // one click both finishes the text and starts the next thing.
        endTextEdit();
    }

    if (m_mode == Mode::Text) {
        const int hit = pick(doc);
        const Node *n = hit ? Doc::find(m_editor->doc(), hit) : nullptr;
        if (n && n->type == NodeType::Text && !n->locked) {
            m_editor->setSelection({hit});
            beginTextEdit(hit, 0);
            moveCaret(textIndexAt(pos), false);
            return;
        }
        // Shape text, p. 61: "select the shape, then the Artistic Text Tool,
        // then begin typing." Clicking a shape that already holds some goes
        // back into it rather than pouring a second story into the same
        // outline — there is only one text in a shape, which is what makes it
        // feel like the shape's own.
        if (n && !n->locked && Doc::canHoldShapeText(*n)
            && m_toolId != QLatin1String("frame-text")) {
            const int existing = shapeTextIn(hit);
            const int id = existing ? existing : createShapeTextIn(hit);
            if (id) {
                m_editor->setSelection({id});
                beginTextEdit(id, 0);
                moveCaret(textIndexAt(pos), false);
                hint(existing ? QStringLiteral("Shape text — type to edit")
                              : QStringLiteral("Shape text — the words flow inside the "
                                               "shape, and reflow when you edit it"));
                return;
            }
        }
        if (m_toolId == QLatin1String("frame-text")) {
            // A frame is dragged out, like a rectangle: its size is the point.
            m_pressDoc = Snapping::snapPoint(m_editor->doc(), m_vp, doc).point;
            m_dragDoc = m_pressDoc;
            m_drag = Drag::Create;
            return;
        }
        // Artistic text has no frame, so one click is enough.
        const int id = createTextAt(doc, QRectF());
        if (id)
            beginTextEdit(id, 0);
        return;
    }

    if (m_mode == Mode::Shape || m_mode == Mode::Line || m_mode == Mode::Picture
        || m_mode == Mode::Crop || m_mode == Mode::Camera) {
        m_pressDoc = Snapping::snapPoint(m_editor->doc(), m_vp, doc).point;
        m_dragDoc = m_pressDoc;
        m_drag = Drag::Create;
        return;
    }

    if (m_mode == Mode::Dimension) {
        // g. 50's gesture has three points and a mouse drag has two, so this is
        // two stages. The *second* press is the one that commits, which is why
        // the armed case is tested first — otherwise the click that finishes a
        // dimension line would start the next one.
        if (m_dimArmed) {
            Doc::Dimension dim = m_dimOptions;
            dim.a = m_dimA;
            dim.b = m_dimB;
            dim.lineOffset = m_dimOffset;
            m_dimArmed = false;
            const Node made = Measure::dimensionNode(m_editor->doc(), dim, strokeStyle());
            if (m_editor->addNode(made, QStringLiteral("Dimension")))
                hint(QStringLiteral("Dimension — %1").arg(made.dim.label));
            else
                hint(QStringLiteral("Dimension — the layer is locked"));
            update();
            return;
        }
        m_dimA = pinAt(doc);
        m_pressDoc = m_dimA.at;
        m_dragDoc = m_dimA.at;
        m_drag = Drag::DimensionSpan;
        hint(QStringLiteral("Dimension — drag across what is being measured"));
        return;
    }

    if (m_mode == Mode::Connector) {
        // §7.26: a connector may start on blank paper, unlike a blend — a free
        // end is a legal pin and g. 52's connectors are routinely drawn before
        // the box at one end exists. So there is nothing to refuse here.
        m_connFrom = pinAt(doc);
        m_pressDoc = m_connFrom.at;
        m_dragDoc = m_connFrom.at;
        m_drag = Drag::ConnectorTo;
        hint(m_connFrom.node
                     ? QStringLiteral("Connector — drag to the object to join it to")
                     : QStringLiteral("Connector — starting on blank paper; drag to an object"));
        return;
    }

    if (m_mode == Mode::Blend) {
        // g. 134 step 5: the drag starts on an object and ends on one. A press
        // on empty paper is not the start of a blend, so it says so rather
        // than arming a drag that cannot finish.
        const int id = pick(doc);
        const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
        if (!n || n->locked) {
            hint(QStringLiteral("Blend — start the drag on an object"));
            return;
        }
        m_blendFrom = id;
        m_editor->setSelection({id});
        m_drag = Drag::BlendTo;
        hint(QStringLiteral("Blend — drag to the object to blend into"));
        return;
    }

    if (m_mode == Mode::ShapeBuilder) {
        // Both of §7.12's gestures start on an object — the drag because it has
        // to have something to weld, the click because it has to have something
        // to cut. So a press on bare paper is refused once here rather than
        // twice on release.
        const int id = pick(doc);
        const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
        if (!n || n->locked) {
            hint(QStringLiteral("Shape Builder — start on a shape: drag to another to join "
                                "them, or click to split one"));
            return;
        }
        m_shapeBuildFrom = id;
        m_editor->setSelection({id});
        m_drag = Drag::ShapeBuildTo;
        hint(QStringLiteral("Shape Builder — %1. Drag to a second shape, or let go here to "
                            "split this one.")
                     .arg(ShapeBuild::modeName(effectiveShapeBuildMode(e->modifiers()))));
        return;
    }

    if (m_mode == Mode::Replicate) {
        // g. 71 step 4: the drag starts on the object being replicated, or on a
        // replication already there — "select the Replicate Tool and click the
        // group" is how g. 72 adds and removes copies. A press on empty paper is
        // neither, so it says so rather than arming a drag that cannot finish.
        const int id = pick(doc);
        const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
        if (!n || n->locked) {
            hint(QStringLiteral("Replicate — start the drag on the object to replicate"));
            return;
        }
        m_replicateOn = id;
        m_editor->setSelection({id});
        m_pressDoc = doc;
        m_dragDoc = doc;
        m_drag = Drag::ReplicateBoundary;
        hint(m_replicateSpacing
                     ? QStringLiteral("Spacing — drag out the boundary box to set the gaps")
                     : QStringLiteral("Replicate — drag out the boundary box to fill it with "
                                      "copies"));
        return;
    }

    if (m_mode == Mode::Pencil || m_mode == Mode::Brush) {
        m_freehand = {doc};
        m_drag = Drag::Freehand;
        return;
    }

    if (m_mode == Mode::Pen) {
        // Clicking the first node again closes the shape.
        if (m_penActive && m_pen.anchors.size() > 2
            && QLineF(pos, screenAt(m_pen.anchors.first().p)).length() <= 6) {
            finishPen(true);
            return;
        }
        m_penActive = true;
        Curve::Anchor a;
        a.p = Snapping::snapPoint(m_editor->doc(), m_vp, doc).point;
        a.in = a.out = a.p;
        m_pen.anchors.push_back(a);
        // Dragging away from the click pulls the handles out, which is what
        // makes this a Bézier tool rather than a polyline tool. Line mode is
        // the spec's opt-out (§7.5).
        if (m_penMode != PenMode::Line)
            m_drag = Drag::PenHandle;
        hint(m_pen.anchors.size() == 1
                     ? QStringLiteral("Pen — click to add nodes, drag to curve them, "
                                      "click the first node to close")
                     : QStringLiteral("Pen — %1 nodes; Enter finishes, Esc cancels")
                               .arg(m_pen.anchors.size()));
        update();
        return;
    }

    if (m_mode == Mode::NodeEdit) {
        const int target = curveTarget();
        if (target) {
            const QVector<Curve::Sub> subs = targetCurve();
            const QTransform toScreen = targetToScreen();

            // Handles first: a selected anchor's handle sits on top of the
            // curve and is the smaller target of the two.
            for (int flat : m_nodeSel) {
                const Curve::Site s = Curve::siteAt(subs, flat);
                if (!s.isValid())
                    continue;
                const Curve::Anchor &a = subs.at(s.sub).anchors.at(s.index);
                for (const bool isOut : {true, false}) {
                    if (isOut ? !a.hasOut : !a.hasIn)
                        continue;
                    const QPointF at = toScreen.map(isOut ? a.out : a.in);
                    if (QLineF(pos, at).length() <= 5) {
                        m_pointNode = target;
                        m_pointIndex = flat;
                        m_handleIsOut = isOut;
                        m_handleKind = Curve::kindAt(subs.at(s.sub), s.index);
                        m_drag = Drag::HandleMove;
                        return;
                    }
                }
            }

            const QVector<QPointF> pts = Curve::anchorPoints(subs);
            for (int i = 0; i < pts.size(); ++i) {
                if (QLineF(pos, toScreen.map(pts.at(i))).length() > 5)
                    continue;
                if (e->modifiers() & Qt::AltModifier) {
                    m_nodeSel = {i};
                    nodeDelete();
                    return;
                }
                if (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
                    if (m_nodeSel.contains(i))
                        m_nodeSel.removeAll(i);
                    else
                        m_nodeSel.push_back(i);
                } else if (!m_nodeSel.contains(i)) {
                    m_nodeSel = {i};
                }
                m_pointNode = target;
                m_pointIndex = i;
                m_dragAnchors = pts;
                m_drag = Drag::PointMove;
                hint(QStringLiteral("Node %1 of %2 — %3")
                             .arg(i + 1)
                             .arg(pts.size())
                             .arg(Curve::kindName(nodeKind())));
                update();
                return;
            }

            // On the curve but not on a node: alt-click inserts one there.
            bool ok = false;
            const QTransform toLocal = toScreen.inverted(&ok);
            if (ok) {
                const Curve::Hit hit = Curve::nearestSegment(subs, toLocal.map(pos));
                if (hit.isValid() && QLineF(pos, toScreen.map(hit.point)).length() <= 6) {
                    if (e->modifiers() & Qt::AltModifier) {
                        withTargetCurve(QStringLiteral("Add Node"), QString(),
                                        [hit](QVector<Curve::Sub> &subs) {
                                            Curve::insertAt(&subs[hit.site.sub], hit.segment,
                                                            hit.t);
                                        });
                        hint(QStringLiteral("Add Node"));
                        return;
                    }
                }
            }
        }
        // No node under the pointer: fall through to plain selection, so the
        // node tool can pick the object it is about to edit.
        m_nodeSel.clear();
    }

    if (m_mode == Mode::Rotate) {
        if (m_editor->selection().isEmpty()) {
            const int id = pick(doc);
            if (id)
                m_editor->setSelection({id});
        }
        m_frame = selectionFrame();
        if (m_frame.valid) {
            m_drag = Drag::Rotate;
            latchSmartDrag(e->modifiers());
            m_editor->beginGesture(QStringLiteral("Rotate"));
        }
        return;
    }

    // §H's warp handles, ahead of the resize frame.
    //
    // They have to come first or the corners could not be reached at all: a
    // perspective corner sits at or near the box corner a resize handle is
    // drawn on. Resizing a warped object still works — the four mid-edge
    // handles are untouched, and no control point of either kind lands on an
    // edge *midpoint* (a 4×4 net sits at 0, ⅓, ⅔ and 1).
    if (const int warped = warpTarget(); warped && e->button() == Qt::LeftButton) {
        const QVector<QPointF> pts = warpHandles();
        const Node *n = Doc::find(m_editor->doc(), warped);
        const bool orbit = n->warp.kind == Doc::Warp::Rotate;
        for (int i = 0; i < pts.size(); ++i) {
            if (QLineF(pos, pts.at(i)).length() > (orbit ? 9 : 6))
                continue;
            m_warpNode = warped;
            m_warpIndex = i;
            m_warpFrom = QPointF(n->warp.rx, n->warp.ry);
            m_drag = orbit ? Drag::WarpOrbit : Drag::WarpPoint;
            m_editor->beginGesture(orbit ? QStringLiteral("3D Rotation")
                                         : QStringLiteral("Warp"));
            hint(orbit ? QStringLiteral("Instant 3D — drag to turn the object; sideways swings "
                                        "it, up and down tips it")
                       : QStringLiteral("Warp — point %1 of %2").arg(i + 1).arg(pts.size()));
            return;
        }
    }

    // Pointer, and the node tool's fallback. selectionFrame() and not the bare
    // frameFor(), so under Smart Sizing the handles a press can land on are the
    // primary member's (guide p. 69 step 4) and the union's are not handles.
    const Handles::Frame frame = selectionFrame();
    const Handles::Kind handle = Handles::hitHandle(frame, m_vp, pos);
    if (handle != Handles::Kind::None) {
        m_frame = frame;
        m_handle = handle;
        m_drag = handle == Handles::Kind::Rotate ? Drag::Rotate : Drag::Scale;
        latchSmartDrag(e->modifiers());
        m_editor->beginGesture(handle == Handles::Kind::Rotate ? QStringLiteral("Rotate")
                                                               : QStringLiteral("Resize"));
        return;
    }

    // Inside a group context, a click resolves one level in. Clicking outside
    // the group leaves the context rather than selecting the group again, which
    // is how you get out without a second command.
    int id = 0;
    if (const int group = m_editor->groupContext()) {
        id = Scene::hitTestInGroup(m_editor->doc(), group, doc, 4, m_vp.zoom);
        if (!soloShows(id))
            id = 0;
        if (!id)
            m_editor->leaveGroup();
    }
    if (!id)
        id = pick(doc);
    const bool additive = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    const bool alt = e->modifiers() & Qt::AltModifier;

    // Guide p. 69 step 3: "select another object in the bounding box". Under
    // Smart Sizing a plain click on a member of the selection re-picks the
    // primary member instead of doing anything to the selection — which a
    // click on an already selected object never did anyway, so all this adds
    // is the re-pick. Ahead of g. 24's Alt+click because Alt is also the
    // momentary way into this mode, and stepping through the pile would
    // collapse the very selection being sized. Still a Move gesture, as any
    // press on a selected object is, so a drag from here moves them all.
    if (id && !additive && primaryMember() && m_editor->isSelected(id)) {
        if (primaryMember() != id) {
            m_primary = id;
            update();
        }
        hint(QStringLiteral("Smart Sizing — sizing from %1 of %2; click another to change it")
                     .arg(m_editor->selection().indexOf(id) + 1)
                     .arg(m_editor->selection().size()));
        m_drag = Drag::Move;
        m_gestureUndoIndex = m_editor->undoStack()->index();
        m_editor->beginGesture(QStringLiteral("Move"));
        return;
    }

    // g. 24: "if objects overlap, use the Alt key while clicking repeatedly
    // until the desired item is selected." The whole stack under the pointer in
    // the order the eye sees it, stepped one place per click and wrapping at
    // the back — so repeating the click is a way *through* the pile rather than
    // a way to get stuck on the bottom of it.
    //
    // Not inside a group: there, a click already resolves one level in, and the
    // two meanings of "the next one down" would fight.
    if (id && alt && !m_editor->groupContext()) {
        const QVector<int> stack =
                soloFilter(Scene::hitTestAll(m_editor->doc(), doc, 4, m_vp.zoom));
        if (stack.size() > 1) {
            int at = -1;
            for (int i = 0; i < stack.size(); ++i) {
                if (m_editor->isSelected(stack.at(i))) {
                    at = i;
                    break;
                }
            }
            // at == -1 — nothing in the pile is selected yet — lands on 0, the
            // front-most, which is what a plain click would have given.
            id = stack.at((at + 1) % stack.size());
            hint(QStringLiteral("%1 of %2 under the pointer — Alt+click again for the next")
                         .arg(stack.indexOf(id) + 1)
                         .arg(stack.size()));
        }
    }

    // Shape text belongs to its shape. Its glyphs are laid out inside the
    // container wherever the container is (FORMATS §15.8), so dragging the
    // text object on its own would move nothing at all — a click picks up the
    // shape instead, which is the object p. 61 treats as one. Alt+click is
    // exempt: it is the one click that means "exactly this one".
    if (id && !alt) {
        const Node *n = Doc::find(m_editor->doc(), id);
        if (n && n->type == NodeType::Text && n->text.flow == TextBody::InShape
            && Doc::find(m_editor->doc(), n->text.shape))
            id = n->text.shape;
    }

    if (id) {
        if (!m_editor->isSelected(id))
            m_editor->select(id, additive);
        else if (additive)
            m_editor->select(id, true); // shift-click an already selected object drops it
        if (m_editor->isSelected(id)) {
            m_drag = Drag::Move;
            m_gestureUndoIndex = m_editor->undoStack()->index();
            m_editor->beginGesture(QStringLiteral("Move"));
        }
        return;
    }

    if (!additive)
        m_editor->clearSelection();
    // g. 26's lasso: Alt held, dragged from blank page. The marquee's own
    // restriction applies unchanged — a drag that starts *on* an object moves
    // it — so the lasso starts where the marquee starts, in a gap.
    if (alt) {
        m_drag = Drag::Lasso;
        m_lasso = {doc};
        hint(QStringLiteral("Lasso — draw round the objects to select them"));
        return;
    }
    m_drag = Drag::Marquee;
}

void CanvasView::mouseMoveEvent(QMouseEvent *e)
{
    if (m_drag == Drag::TextSelect) {
        moveCaret(textIndexAt(e->position()), true);
        m_lastPos = e->position();
        if (onPointerMoved)
            onPointerMoved(e->position().toPoint());
        return;
    }

    const QPointF pos = e->position();
    m_lastPos = pos;
    const QPointF doc = docAt(pos);
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    // §12.3's Alt, read here — per move event — and not at the press, so it
    // suspends and resumes *within* one drag. That is the only reading that is
    // any use: you reach for Alt because what you are dragging has caught on
    // something, which is after you started dragging it.
    const bool noSnap = snapSuspended(e->modifiers());

    if (onPointerMoved)
        onPointerMoved(pos.toPoint());

    // JAN-417: an undecided right-press, deciding. Ahead of `m_drag` because a
    // candidate right-pan is not a drag yet — no tool has been told anything
    // and none will be if the pointer keeps going.
    if (m_rightPan != RightPan::None) {
        const QPointF moved = pos - m_rightPressPos;
        if (m_rightPan == RightPan::Armed) {
            if (qAbs(moved.x()) + qAbs(moved.y())
                < QApplication::startDragDistance())
                return;
            m_rightPan = RightPan::Panning;
            setCursor(Qt::ClosedHandCursor);
        }
        // From where the button went down, so a right-drag covers exactly the
        // ground a middle-drag covers.
        m_vp.origin = m_rightPanOrigin - moved / m_vp.zoom;
        if (onResized)
            onResized();
        update();
        return;
    }

    // g. 50's third point. No button is down — the span was fixed by the drag
    // that has already been let go — so this is deliberately ahead of the drag
    // switch rather than a case in it. The offset is the signed perpendicular
    // distance from the span to the pointer, which is what makes dragging the
    // pointer to the other side of the object put the dimension line there.
    if (m_dimArmed && m_drag == Drag::None) {
        Doc::Dimension probe = m_dimOptions;
        probe.a = m_dimA;
        probe.b = m_dimB;
        QPointF from, to;
        Node measured;
        measured.type = NodeType::Dimension;
        measured.dim = probe;
        Measure::span(m_editor->doc(), measured, &from, &to);
        const QPointF along = to - from;
        const qreal len = std::hypot(along.x(), along.y());
        if (len > 1e-6) {
            const QPointF unit = along / len;
            const QPointF normal(-unit.y(), unit.x());
            m_dimOffset = QPointF::dotProduct(doc - from, normal);
        }
        hint(QStringLiteral("Dimension — %1; click to place, Esc to give up")
                     .arg(measureReadout()));
        update();
        return;
    }

    switch (m_drag) {
    case Drag::Panning: {
        m_autoFit = AutoFit::None;
        m_vp.origin = m_panOrigin - (pos - m_pressPos) / m_vp.zoom;
        if (onResized)
            onResized();
        update();
        return;
    }
    case Drag::OverlayMove: {
        // Snapped by its own corners, like any other box on the page, and the
        // document hears about it once, on release.
        const QPointF delta = doc - m_overlayGrab;
        QRectF moved = overlayRect(m_overlayKind).translated(delta);
        if (!noSnap) {
            Snapping::Result info;
            moved.translate(Snapping::snapBox(m_editor->doc(), m_vp, moved, {}, &info));
            m_snap = info;
        } else {
            m_snap = Snapping::Result{};
        }
        m_overlayLive = moved;
        update();
        return;
    }
    case Drag::OverlayScale: {
        const QPointF to = noSnap ? doc : Snapping::snapPoint(m_editor->doc(), m_vp, doc).point;
        m_overlayLive = resizedBy(overlayRect(m_overlayKind), m_overlayHandle, to);
        update();
        return;
    }
    case Drag::GuideMove: {
        // The guide follows the pointer and the document does not hear about
        // it until the release (setGuidePreview).
        setGuidePreview(true, m_guidePreviewVertical,
                        snapGuide(m_guidePreviewVertical, doc, noSnap), m_guideDragged);
        return;
    }
    case Drag::Lasso:
        // Thinned on the way in, like the Pencil's own trail: a point per
        // pixel of pointer movement is more than the region needs and makes
        // QPainterPath::contains slower for no gain in precision.
        if (m_lasso.isEmpty() || QLineF(m_lasso.last(), doc).length() > 2 / qMax(1e-6, m_vp.zoom))
            m_lasso.push_back(doc);
        update();
        return;

    case Drag::ReplicateBoundary:
        // A rectangle from the replicated object's own corner to the pointer,
        // so where the pointer is is the only thing the move has to keep.
        m_dragDoc = doc;
        update();
        return;

    case Drag::Marquee:
    case Drag::ZoomMarquee:
    case Drag::BlendTo:
    case Drag::ShapeBuildTo:
        update();
        return;

    case Drag::DimensionSpan:
    case Drag::ConnectorTo:
        // The end of the gesture snaps to a connection point the same way the
        // start did, so what the highlight under the pointer says is what the
        // release will attach to.
        m_dragDoc = pinAt(doc).at;
        if (m_mode == Mode::Dimension)
            hint(QStringLiteral("Dimension — %1").arg(measureReadout()));
        update();
        return;

    case Drag::WarpPoint: {
        // The point goes where the pointer is, in the node's own local space —
        // which is the space the net is measured in, so a warped object inside
        // a rotated group drags the way it looks rather than the way its
        // parent is turned.
        const Node *n = Doc::find(m_editor->doc(), m_warpNode);
        if (!n)
            return;
        bool ok = false;
        const QTransform toLocal =
                Geom::mul(m_vp.matrix(), worldTransform(m_editor->doc(), m_warpNode))
                        .inverted(&ok);
        if (!ok)
            return;
        // Back through whatever a warped group above it put the handle through,
        // so the point lands under the pointer rather than under where the
        // pointer would have been without that group's warp. One function and
        // its inverse, so the paint and the drag cannot disagree.
        const Doc::WarpChain above = Doc::warpChainFor(m_editor->doc(), m_warpNode);
        m_editor->moveWarpPoint(m_warpNode, m_warpIndex, above.unmap(toLocal.map(pos)));
        update();
        return;
    }

    case Drag::WarpOrbit: {
        // Half a degree per pixel: a 180px drag is a 90° turn, which is as far
        // as the projection goes before you are looking at the back of it.
        // Sideways swings the object (ry) and up and down tips it (rx) —
        // dragging *up* tips the top away, so the sign follows the screen.
        const QPointF moved = pos - m_pressPos;
        const qreal rx = qBound(-89.0, m_warpFrom.x() - moved.y() * 0.5, 89.0);
        const qreal ry = qBound(-89.0, m_warpFrom.y() + moved.x() * 0.5, 89.0);
        const Node *n = Doc::find(m_editor->doc(), m_warpNode);
        m_editor->setWarpRotation(rx, ry, n ? n->warp.rz : 0);
        hint(QStringLiteral("Instant 3D — %1° / %2°")
                     .arg(qRound(rx))
                     .arg(qRound(ry)));
        update();
        return;
    }

    case Drag::Create: {
        QPointF to = noSnap ? doc : Snapping::snapPoint(m_editor->doc(), m_vp, doc, {}).point;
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
        // Out of the canvas: the gesture stops being a move and becomes g. 53's
        // drag to the gallery. Checked before the move is applied, so the frame
        // that leaves does not also nudge the artwork.
        if (!rect().contains(pos.toPoint())) {
            handOffToDrag();
            return;
        }
        QPointF delta = doc - m_pressDoc;
        const QRectF box = worldBounds(m_editor->doc(), m_editor->selection());
        if (!box.isNull() && !noSnap) {
            const QRectF moved = box.translated(delta);
            Snapping::Result info;
            delta += Snapping::snapBox(m_editor->doc(), m_vp, moved, m_editor->selection(), &info);
            m_snap = info;
        } else if (noSnap) {
            // Alt also takes the dashed lines away, because a dynamic guide
            // drawn while nothing is snapping is a line claiming a catch that
            // did not happen.
            m_snap = Snapping::Result{};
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

        // §7.2 #8's Smart Sizing: the drag yields the same sx/sy, but each
        // object takes it about its own copy of the pivot corner instead of the
        // selection's one pivot. That is what holds the layout — the objects'
        // pivot corners do not move at all, so the distances between them are
        // the distances they were, and only the objects change size (guide
        // p. 68's flow chart). Ctrl moves that fixed point to each object's own
        // centre, so they grow both ways instead of down-right.
        //
        // The frame is identity for a multiple selection (Handles::frameFor),
        // which is the only selection where this differs from the branch below,
        // so the per-object matrix needs no re-framing. Its box is the primary
        // member's (selectionFrame()), so sx/sy above are that object's
        // proportions — guide p. 69 step 4 — and this hands them to the rest.
        //
        // Both flags were latched at the press — see latchSmartDrag().
        if (m_smartDrag && !m_frame.single) {
            const Handles::Kind corner = Handles::opposite(m_handle);
            const bool centres = m_smartAboutCentres;
            m_editor->transformSelectionEach([sx, sy, centres, corner](const QRectF &box) {
                const QPointF fixed = centres ? box.center() : Handles::pointOn(box, corner);
                return Geom::about(Geom::scale(sx, sy), fixed);
            });
            hint(centres ? QStringLiteral("Smart Sizing — %1% × %2%, each object about its own "
                                          "centre")
                                .arg(sx * 100, 0, 'f', 0)
                                .arg(sy * 100, 0, 'f', 0)
                      : QStringLiteral("Smart Sizing — %1% × %2%, relative positions held; "
                                       "Ctrl scales about each centre")
                                .arg(sx * 100, 0, 'f', 0)
                                .arg(sy * 100, 0, 'f', 0));
            return;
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
        // §7.4 #9, word for word: a regular rotate turns the selection about
        // the one shared centre below, and a smart one turns each object about
        // its own. m_smartAboutCentres is deliberately not consulted — the
        // caption scopes Ctrl to resizing, and on this tool §7.4 #10 already
        // spends it on Copy on transform.
        if (m_smartDrag && !m_frame.single) {
            m_editor->transformSelectionEach([deg](const QRectF &box) {
                return Geom::about(Geom::rotate(deg), box.center());
            });
            hint(QStringLiteral("Smart Sizing — %1°, each object about its own centre")
                         .arg(deg, 0, 'f', 1));
            return;
        }
        m_editor->transformSelection(Geom::about(Geom::rotate(deg), centre));
        hint(QStringLiteral("Rotate — %1°").arg(deg, 0, 'f', 1));
        return;
    }

    case Drag::PenHandle: {
        if (m_pen.anchors.isEmpty())
            return;
        Curve::Anchor &a = m_pen.anchors.last();
        if (QLineF(m_pressPos, pos).length() < kMinDrag)
            return;
        a.out = doc;
        a.hasOut = true;
        // Symmetric while drawing: the handle you can see is the one you are
        // dragging, and its mirror is what carries the curve into the node.
        a.in = a.p - (doc - a.p);
        a.hasIn = m_pen.anchors.size() > 1;
        update();
        return;
    }

    case Drag::HandleMove: {
        bool ok = false;
        const QTransform toLocal = targetToScreen().inverted(&ok);
        if (!ok)
            return;
        const QPointF local = toLocal.map(pos);
        const int flat = m_pointIndex;
        const bool isOut = m_handleIsOut;
        const Curve::Kind kind = m_handleKind;
        withTargetCurve(QStringLiteral("Move Handle"),
                        QStringLiteral("handle-%1-%2").arg(m_pointNode).arg(flat),
                        [flat, isOut, kind, local](QVector<Curve::Sub> &subs) {
                            const Curve::Site s = Curve::siteAt(subs, flat);
                            if (!s.isValid())
                                return;
                            Curve::Anchor &a = subs[s.sub].anchors[s.index];
                            if (isOut) {
                                a.out = local;
                                a.hasOut = true;
                            } else {
                                a.in = local;
                                a.hasIn = true;
                            }
                            // A smooth node stays smooth under the drag — the
                            // opposite handle follows round, keeping its own
                            // length unless the node was symmetric.
                            if (kind != Curve::Kind::Sharp) {
                                const qreal other = isOut ? QLineF(a.p, a.in).length()
                                                          : QLineF(a.p, a.out).length();
                                QPointF dir = (isOut ? a.out : a.in) - a.p;
                                const qreal len = std::hypot(dir.x(), dir.y());
                                if (len > 1e-6) {
                                    dir /= len;
                                    const qreal keep =
                                            kind == Curve::Kind::Symmetric ? len : other;
                                    if (isOut) {
                                        a.in = a.p - dir * keep;
                                        a.hasIn = true;
                                    } else {
                                        a.out = a.p + dir * keep;
                                        a.hasOut = true;
                                    }
                                }
                            }
                        });
        return;
    }

    case Drag::PointMove: {
        const Document &d = m_editor->doc();
        bool ok = false;
        const QTransform world = m_pointNode ? worldTransform(d, m_pointNode) : QTransform();
        const QTransform toLocal = world.inverted(&ok);
        if (!ok)
            return;
        const QPointF local = toLocal.map(
                noSnap ? doc : Snapping::snapPoint(d, m_vp, doc, {m_pointNode}).point);
        const int index = m_pointIndex;
        const Node *n = Doc::find(d, m_pointNode);
        if (n && n->type == NodeType::Path) {
            // Every selected node moves by the same local delta, so dragging
            // one of a run of selected nodes drags the run.
            const QVector<QPointF> start = m_dragAnchors;
            if (index < 0 || index >= start.size())
                return;
            const QPointF delta = local - start.at(index);
            const QVector<int> sel = m_nodeSel;
            withTargetCurve(QStringLiteral("Move Node"),
                            QStringLiteral("node-%1-%2").arg(m_pointNode).arg(index),
                            [sel, start, delta](QVector<Curve::Sub> &subs) {
                                for (int flat : sel) {
                                    const Curve::Site s = Curve::siteAt(subs, flat);
                                    if (!s.isValid() || flat >= start.size())
                                        continue;
                                    Curve::Anchor &a = subs[s.sub].anchors[s.index];
                                    const QPointF to = start.at(flat) + delta;
                                    const QPointF step = to - a.p;
                                    a.p = to;
                                    a.in += step;
                                    a.out += step;
                                }
                            });
            return;
        }
        m_editor->editNode(m_pointNode, QStringLiteral("Move Point"),
                           QStringLiteral("point-%1-%2").arg(m_pointNode).arg(index),
                           [this, index, local](Node &n) { setEditPoint(&n, index, local); });
        return;
    }

    case Drag::TextSelect:
        break; // handled at the top of this function, before the switch

    case Drag::GradientFrom:
    case Drag::GradientTo: {
        const int id = gradientTarget();
        const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
        if (!n)
            break;
        // Read the axis out before mutating: the Editor replaces the whole
        // document on every edit, so `n` does not survive the next line.
        const bool moveFrom = m_drag == Drag::GradientFrom;
        const QPointF u = gradientUnitAt(doc);
        const QPointF from = moveFrom ? u : n->fill.from;
        const QPointF to = moveFrom ? n->fill.to : u;
        m_editor->setFillGradientAxis(from, to);
        hint(QStringLiteral("Fill — gradient axis %1,%2 → %3,%4")
                     .arg(from.x(), 0, 'f', 2)
                     .arg(from.y(), 0, 'f', 2)
                     .arg(to.x(), 0, 'f', 2)
                     .arg(to.y(), 0, 'f', 2));
        update();
        return;
    }

    case Drag::GradientCorner: {
        const QPointF u = gradientUnitAt(doc);
        m_editor->setFillPatchCorner(m_gradientCorner, u);
        hint(QStringLiteral("Fill — corner %1 at %2,%3")
                     .arg(m_gradientCorner + 1)
                     .arg(u.x(), 0, 'f', 2)
                     .arg(u.y(), 0, 'f', 2));
        update();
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
    // The other end of the press's resync. A release carries the live modifier
    // state, so this is a free correction once per gesture for an Alt that went
    // down or came up while the keyboard was somewhere else and no key event
    // reached this widget at all.
    setAltHeld(e->modifiers() & Qt::AltModifier);

    const QPointF pos = e->position();

    // JAN-417: the right button comes up and the candidate is settled. A pan
    // that happened eats the right-click. One that never started is replayed as
    // the press-and-release pair the canvas would have had, so whatever the
    // right button meant in the current tool — zoom out, pick a colour, place a
    // gradient handle — is reached by the code that always reached it.
    //
    // JAN-485: the right button, and not merely *a* button. The press handler
    // disarms a candidate pan when another button goes down, so what reaches
    // here with a pan still live is the release of a button chorded onto a
    // right-drag — which must not end the drag while the right button is
    // still held, and must not be mistaken for a right-click.
    if (e->button() == Qt::RightButton && m_rightPan != RightPan::None) {
        const bool panned = m_rightPan == RightPan::Panning;
        m_rightPan = RightPan::None;
        if (panned) {
            setCursor(m_mode == Mode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
            return;
        }
        const QPointF global = e->globalPosition();
        m_rightReplay = true;
        QMouseEvent press(QEvent::MouseButtonPress, m_rightPressPos, global,
                          Qt::RightButton, Qt::RightButton, m_rightPressMods);
        mousePressEvent(&press);
        QMouseEvent release(QEvent::MouseButtonRelease, m_rightPressPos, global,
                            Qt::RightButton, Qt::NoButton, m_rightPressMods);
        mouseReleaseEvent(&release);
        m_rightReplay = false;
        return;
    }

    const bool moved = QLineF(m_pressPos, pos).length() >= kMinDrag;

    switch (m_drag) {
    case Drag::Panning:
        setCursor(m_mode == Mode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
        break;

    case Drag::OverlayMove:
    case Drag::OverlayScale: {
        // One call into the Editor for the whole gesture, so it is one undo
        // entry named for the overlay it moved.
        const QRectF was = overlayRect(m_overlayKind);
        m_overlayDrag = false;
        // A drag that collapsed the box to nothing is a drag that lost the
        // region: refuse it rather than storing a rectangle with no area.
        if (m_overlayLive.width() >= 1 && m_overlayLive.height() >= 1
            && m_overlayLive != was) {
            m_editor->setOverlay(m_overlayKind, m_overlayLive);
        }
        m_overlayHandle = Handles::Kind::None;
        break;
    }

    case Drag::GuideMove: {
        // §12.1: let go on the canvas and the guide moves; let go off it —
        // past either ruler — and the guide is gone. Exactly one call into the
        // Editor either way, so the gesture is one undo entry and the entry's
        // own text says which of the two things it did.
        const int id = m_guideDragged;
        const qreal at = m_guidePreviewAt;
        const bool offPage = !rect().contains(pos.toPoint());
        setGuidePreview(false, m_guidePreviewVertical, at);
        if (!id)
            break;
        if (offPage) {
            m_editor->removeGuide(id);
            hint(QStringLiteral("Guide deleted"));
        } else {
            m_editor->moveGuide(id, at);
            hint(QStringLiteral("Guide moved"));
        }
        break;
    }

    case Drag::Marquee:
        if (moved) {
            const QRectF r = m_vp.screenToDoc(QRectF(m_pressPos, pos).normalized());
            const QVector<int> ids = soloFilter(Scene::hitTestRect(m_editor->doc(), r));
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

    case Drag::Lasso: {
        // The region closes itself, because a lasso you had to finish on the
        // point you started is a lasso nobody can draw.
        const QVector<int> ids = m_lasso.size() > 2
                ? soloFilter(Scene::hitTestPath(m_editor->doc(), lassoPath()))
                : QVector<int>();
        QVector<int> next = ids;
        if (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
            next = m_editor->selection();
            for (int id : ids) {
                if (!next.contains(id))
                    next.push_back(id);
            }
        }
        m_editor->setSelection(next);
        hint(QStringLiteral("Lasso — %1 object(s) selected").arg(next.size()));
        m_lasso.clear();
        break;
    }

    case Drag::ZoomMarquee:
        if (moved) {
            m_autoFit = AutoFit::None;
            m_vp.fitRect(m_vp.screenToDoc(QRectF(m_pressPos, pos).normalized()), size(), 8);
            Q_EMIT zoomChanged(m_vp.zoom);
        } else {
            const bool out = (e->modifiers() & Qt::AltModifier) || e->button() == Qt::RightButton;
            zoomBy(out ? 0.5 : 2.0, pos);
        }
        if (onResized)
            onResized();
        break;

    case Drag::DimensionSpan: {
        m_dimB = pinAt(docAt(pos));
        const QPointF a = m_dimA.at;
        const QPointF b = m_dimB.at;
        if (std::hypot(b.x() - a.x(), b.y() - a.y()) < 2) {
            // A click rather than a drag. Nothing is being measured, and
            // arming the offset stage on a zero-length span would leave the
            // tool waiting for a click that cannot produce anything.
            hint(QStringLiteral("Dimension — drag across what is being measured"));
            break;
        }
        m_dimArmed = true;
        m_dimOffset = m_dimOptions.lineOffset;
        hint(QStringLiteral("Dimension — %1; move to set the offset, click to place, Esc to "
                            "give up")
                     .arg(measureReadout()));
        break;
    }

    case Drag::ConnectorTo: {
        Doc::Connector conn = m_connOptions;
        conn.from = m_connFrom;
        conn.to = pinAt(docAt(pos));
        m_connFrom = Doc::Pin();
        const QPointF a = conn.from.at;
        const QPointF b = conn.to.at;
        if (std::hypot(b.x() - a.x(), b.y() - a.y()) < 2) {
            hint(QStringLiteral("Connector — drag from one connection point to another"));
            break;
        }
        if (conn.from.node && conn.from.node == conn.to.node) {
            // Both ends on one object. Refused rather than drawn: a connector
            // from a box to itself has no route the search can improve, and the
            // thing it looks like you meant is a dimension line.
            hint(QStringLiteral("Connector — the two ends have to be on different objects"));
            break;
        }
        const Node made = Measure::connectorNode(m_editor->doc(), conn, strokeStyle());
        if (m_editor->addNode(made, QStringLiteral("Connector"))) {
            hint(conn.from.node && conn.to.node
                         ? QStringLiteral("Connector — %1, attached at both ends")
                                   .arg(Doc::connKindName(conn.kind))
                         : QStringLiteral("Connector — %1, with a free end")
                                   .arg(Doc::connKindName(conn.kind)));
        } else {
            hint(QStringLiteral("Connector — the layer is locked"));
        }
        break;
    }

    case Drag::BlendTo: {
        const int to = pick(docAt(pos));
        const int from = m_blendFrom;
        m_blendFrom = 0;
        if (!to || to == from) {
            // The guide is explicit that the destination has to be on an
            // object (g. 135). Said out loud, because a drag that silently
            // does nothing looks like a broken tool.
            hint(QStringLiteral("Blend — the drag has to end on a second object"));
            break;
        }
        if (m_editor->createBlend(from, to, m_blend)) {
            hint(QStringLiteral("Blend — %1 steps, %2 position profile, %3 colour")
                         .arg(m_blend.steps)
                         .arg(m_blend.position.preset, Doc::blendSpaceName(m_blend.colour)));
        } else {
            hint(QStringLiteral("Blend — the two objects have to be on the same layer and "
                                "unlocked"));
        }
        break;
    }

    case Drag::ShapeBuildTo: {
        const int from = m_shapeBuildFrom;
        m_shapeBuildFrom = 0;
        const QPointF at = docAt(pos);
        const int to = pick(at);

        // The two swatches, read now rather than when the row was built, so
        // "Current defaults" means the defaults as they are.
        ShapeBuild::Options opt = m_shapeBuild;
        opt.mode = effectiveShapeBuildMode(e->modifiers());
        opt.fill = m_fill;
        opt.stroke = m_stroke;
        const QString mode = ShapeBuild::modeName(opt.mode);

        // A click — or a drag that came back to where it started, or one that
        // never left the shape it began on — is the *split*. Anything else is
        // the weld, and that needs a second shape at the far end.
        if (!moved || to == from) {
            const QVector<int> made = m_editor->shapeBuilderSplit(from, at, opt);
            if (made.isEmpty()) {
                hint(QStringLiteral("Shape Builder — nothing crosses this shape to split it "
                                    "along; drag to another shape to join them"));
                break;
            }
            hint(opt.mode == ShapeBuild::Mode::Subtract
                         ? QStringLiteral("Shape Builder — Subtract: the region under the "
                                          "pointer is gone, %1 left")
                                   .arg(made.size())
                         : QStringLiteral("Shape Builder — Add: split into %1 shape(s)")
                                   .arg(made.size()));
            break;
        }
        if (!to) {
            hint(QStringLiteral("Shape Builder — the drag has to end on a second shape, or "
                                "finish where it started to split this one"));
            break;
        }
        const QVector<int> made = m_editor->shapeBuilderJoin(from, to, opt);
        if (made.isEmpty()) {
            hint(QStringLiteral("Shape Builder — the two shapes have to be on the same layer "
                                "and unlocked"));
            break;
        }
        hint(QStringLiteral("Shape Builder — %1, %2, style from %3%4")
                     .arg(mode, ShapeBuild::resultName(opt.result).toLower(),
                          ShapeBuild::styleName(opt.style).toLower(),
                          opt.keepOriginals ? QStringLiteral("; the originals are still there")
                                            : QString()));
        break;
    }

    case Drag::ReplicateBoundary: {
        const int on = m_replicateOn;
        m_replicateOn = 0;
        if (!on)
            break;
        // The object is wrapped first and measured afterwards, because the cell
        // the counting is against is the original's box *inside the group* —
        // and because createReplicate answers with the group's own id when the
        // artwork is a replication already, which is g. 72's second drag.
        const int group = m_editor->createReplicate(on, m_replicate);
        if (!group) {
            hint(QStringLiteral("Replicate — the object has to be unlocked and loose in its "
                                "layer"));
            break;
        }
        const Node *g = Doc::find(m_editor->doc(), group);
        if (!g || !g->isReplicate())
            break;
        // A top-level group's own transform is the identity (createReplicate
        // keeps it so, exactly as Group and Blend do) and a layer has none, so
        // the group's local space and the document's are one space here — which
        // is what lets the boundary the pointer dragged be handed straight to
        // the lattice.
        const QRectF boundary = QRectF(Doc::replicateCell(*g).topLeft(), docAt(pos)).normalized();
        if (m_replicateSpacing) {
            qreal h = 0;
            qreal v = 0;
            Doc::replicateSpacingFor(*g, boundary, &h, &v);
            m_editor->setReplicateSpacing(h, v);
            hint(QStringLiteral("Spacing — %1 × %2 px between the copies")
                         .arg(qRound(h))
                         .arg(qRound(v)));
        } else {
            int columns = 1;
            int rows = 1;
            Doc::replicateCountsFor(*g, boundary, &columns, &rows);
            m_editor->setReplicateCounts(columns, rows);
            hint(QStringLiteral("Replicate — %1 column(s) × %2 row(s), %3 cop(y/ies)")
                         .arg(columns)
                         .arg(rows)
                         .arg(columns * rows - 1));
        }
        if (onReplicateModeChanged)
            onReplicateModeChanged(); // the rows follow the counts this just set
        break;
    }

    case Drag::Create: {
        const QRectF box = QRectF(m_pressDoc, m_dragDoc).normalized();
        if (m_mode == Mode::Camera) {
            const Document &d = m_editor->doc();
            if (d.mode != Doc::Mode::Presentation) {
                hint(QStringLiteral("The Presentation Camera needs a presentation "
                                    "(File ▸ Mode ▸ Presentation)"));
                break;
            }
            if (box.width() < 8 || box.height() < 8) {
                // A click rather than a drag: pick the slide under it, which is
                // how you get back to a camera you have already framed.
                for (int i = d.slides.size() - 1; i >= 0; --i) {
                    if (d.slides.at(i).camera.contains(box.topLeft())) {
                        m_editor->setActiveSlide(i);
                        showDocRect(d.slides.at(i).camera);
                        hint(QStringLiteral("Slide %1 — the canvas is showing its camera")
                                     .arg(i + 1));
                        break;
                    }
                }
                break;
            }
            if (const Doc::Slide *s = m_editor->activeSlide()) {
                m_editor->mutateSlide(s->id, QStringLiteral("Aim Camera"),
                                      [box](Doc::Slide &slide) { slide.camera = box; });
                hint(QStringLiteral("Camera aimed — %1 × %2 at the %3 ratio")
                             .arg(qRound(box.width()))
                             .arg(qRound(box.height()))
                             .arg(m_editor->doc().slideRatio));
            } else {
                m_editor->addSlide(box);
                hint(QStringLiteral("Slide 1 — drag again to aim it, or Insert Slide for "
                                    "another"));
            }
            break;
        }
        if (m_mode == Mode::Picture) {
            placePicture(box);
            break;
        }
        if (m_mode == Mode::Crop) {
            if (box.width() < 2 || box.height() < 2) {
                hint(QStringLiteral("Crop — drag a rectangle over the selected object"));
                break;
            }
            const bool ok = m_cropMode == CropMode::Crop ? m_editor->cropSelection(box)
                                                         : m_editor->clipSelection(box);
            hint(ok ? (m_cropMode == CropMode::Crop
                               ? QStringLiteral("Cropped — Release Crop puts it back")
                               : QStringLiteral("Clipped — the object is whole underneath"))
                    : QStringLiteral("Crop — select an object first%1")
                              .arg(m_cropMode == CropMode::Crop
                                           ? QStringLiteral(" (Crop to Shape needs a picture)")
                                           : QString()));
            break;
        }
        if (m_mode == Mode::Text) {
            // A frame too small to hold a line of text is a mis-drag, so it
            // becomes a default-sized frame rather than an unusable sliver.
            QRectF frame = box;
            const qreal minW = TextLayout::emPixels(m_charFmt) * 6;
            const qreal minH = TextLayout::emPixels(m_charFmt) * 1.6;
            if (frame.width() < minW || frame.height() < minH)
                frame = QRectF(m_pressDoc, QSizeF(qMax(frame.width(), minW * 2),
                                                  qMax(frame.height(), minH * 3)));
            const int id = createTextAt(frame.topLeft(), frame);
            if (id)
                beginTextEdit(id, 0);
            break;
        }
        if (m_mode == Mode::Line) {
            if (QLineF(m_pressDoc, m_dragDoc).length() > 0.5) {
                Node n;
                n.type = NodeType::Line;
                n.name = QStringLiteral("Line");
                n.t = Geom::translate(m_pressDoc.x(), m_pressDoc.y());
                n.p1 = QPointF(0, 0);
                n.p2 = m_dragDoc - m_pressDoc;
                // §7.10 #11's Fill on Create. One straight segment encloses no
                // area, so this is the one of the five rows where the flag puts
                // a fill on the node without changing what is on screen — and
                // the fill is still the right thing to write, because Close
                // Curve (#12), Arrange ▸ Join and Convert to Curves all give it
                // an area later and would otherwise lose the colour that was
                // chosen when the line was drawn. The row says so rather than
                // leaving it to be discovered (see wireCreateFlagRows).
                n.fill = m_fillOnCreate ? m_fill : Paint::none();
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
            // One drag, two tools. The Brush draws the same fitted curve the
            // Pencil does and differs in what it hangs on it: a brush name and
            // the Brush row's own width and opacity (§7.16). Fitting it twice
            // in two places is how the two would end up disagreeing about what
            // a smooth stroke is.
            const bool brushing = m_mode == Mode::Brush;
            Node n;
            n.type = NodeType::Path;
            n.name = brushing ? QStringLiteral("Brush") : QStringLiteral("Pencil");
            const QPointF first = m_freehand.first();
            n.t = Geom::translate(first.x(), first.y());
            // Curve fitting, not a polyline of samples: the Smoothness slider
            // picks how hard the fit pulls (§7.4, parity B "freehand with
            // curve fitting").
            QVector<QPointF> local;
            local.reserve(m_freehand.size());
            for (const QPointF &p : m_freehand)
                local.push_back(p - first);
            n.cmds = Curve::fitFreehand(local, m_smoothness);
            // §7.7 #7 / §7.16 #9's Fill on Create, and the reason the control
            // is not "close it": the curve stays open and the fill paints the
            // region its two ends close implicitly, which is exactly the
            // tutorial's "fill the curve the brush stroke produced".
            n.fill = m_fillOnCreate ? m_fill : Paint::none();
            n.stroke = m_stroke;
            if (brushing) {
                n.stroke.brush = brushName();
                n.stroke.hairline = false;
                n.stroke.width = m_brushWidth;
                n.stroke.dash.clear(); // a dash is the pen's, and the pen is not drawing
                n.stroke.doubleGap = 0; // and a pair of them is two pens, not a brush
                if (n.stroke.paint.kind == Paint::None)
                    n.stroke.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
                n.stroke.paint.alpha = m_brushOpacity;
            }
            // §K's Tablet page. A mouse reports no pressure at all, and
            // penPressure() says so with -1 rather than with 0 — which would
            // be the lightest possible touch and would make every
            // mouse-drawn stroke a hairline.
            const qreal pressure = penPressure();
            const qreal tilt = penTilt();
            qreal factor = pressure < 0 ? 1.0
                                        : Prefs::widthFactor(Prefs::current(), pressure);
            if (tilt >= 0)
                factor *= Prefs::tiltFactor(Prefs::current(), tilt);
            if (!qFuzzyCompare(factor, 1.0) && !n.stroke.hairline)
                n.stroke.width = qMax(qreal(0.05), n.stroke.width * factor);
            // §7.7 #8 / §7.16 #10's Select on Create. The two freehand tools
            // are the only rows that declare it; see setSelectOnCreate.
            m_editor->addNode(n, n.name, m_selectOnCreate);
            const QString what = brushing ? QStringLiteral("%1 brush").arg(brushName()) : n.name;
            hint(pressure < 0
                         ? QStringLiteral("%1 — %2 samples fitted to %3 nodes")
                                   .arg(what)
                                   .arg(m_freehand.size())
                                   .arg(n.cmds.size())
                         : QStringLiteral("%1 — %2 samples fitted to %3 nodes, width ×%4 "
                                          "at %5% pressure%6")
                                   .arg(what)
                                   .arg(m_freehand.size())
                                   .arg(n.cmds.size())
                                   .arg(factor, 0, 'f', 2)
                                   .arg(qRound(pressure * 100))
                                   .arg(tilt > 0 && Prefs::current().tilt
                                                ? QStringLiteral(" and %1° of tilt")
                                                          .arg(qRound(tilt * 60))
                                                : QString()));
        }
        m_freehand.clear();
        m_pressureSum = 0;
        m_pressureCount = 0;
        m_tiltSum = 0;
        m_tiltCount = 0;
        break;
    }

    case Drag::PenHandle:
        if (m_penMode == PenMode::Line && !m_pen.anchors.isEmpty()) {
            Curve::Anchor &a = m_pen.anchors.last();
            a.hasIn = a.hasOut = false;
        }
        break;

    case Drag::Move:
    case Drag::Scale:
    case Drag::Rotate:
        m_editor->endGesture();
        break;

    case Drag::WarpPoint:
    case Drag::WarpOrbit:
        m_editor->endGesture();
        m_warpNode = 0;
        m_warpIndex = -1;
        break;

    case Drag::PointMove:
    case Drag::HandleMove:
        m_pointIndex = -1;
        m_pointNode = 0;
        m_dragAnchors.clear();
        break;

    case Drag::TextSelect:
        break;

    case Drag::GradientFrom:
    case Drag::GradientTo:
        // Nothing to finish: every frame of the drag was one merge-keyed edit,
        // so the whole drag is already a single undo entry.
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
    // Double-clicking inside text selects the word under the pointer.
    if (m_textNode) {
        const Node *t = Doc::find(m_editor->doc(), m_textNode);
        if (t) {
            const QString plain = t->text.plain();
            const int at = qBound(0, textIndexAt(e->position()), plain.size());
            int from = at, to = at;
            while (from > 0 && !plain.at(from - 1).isSpace())
                --from;
            while (to < plain.size() && !plain.at(to).isSpace())
                ++to;
            m_anchor = from;
            m_caret = to;
            ++m_typeSeq;
            update();
            return;
        }
    }
    // Double-clicking a group enters it by selecting the descendant under the
    // pointer, which is how a vector editor is expected to behave.
    const QPointF doc = docAt(e->position());
    const int id = pick(doc);
    if (!id)
        return;
    if (m_mode == Mode::NodeEdit) {
        // The node tool can only edit curves, so double-clicking a shape with
        // it converts — that is the whole reason you reached for it.
        const Node *shape = Doc::find(m_editor->doc(), id);
        if (shape && shape->type != NodeType::Path) {
            m_editor->setSelection({id});
            if (m_editor->convertSelectionToCurves() > 0) {
                m_nodeSel.clear();
                hint(QStringLiteral("Converted to curves — %1 nodes").arg(nodeCount()));
                update();
            }
            return;
        }
    }
    const Node *n = Doc::find(m_editor->doc(), id);
    // Double-clicking text edits it, from any tool. That is how a text object
    // is reached without first finding the text tool.
    if (n && n->type == NodeType::Text && !n->locked) {
        m_editor->setSelection({id});
        beginTextEdit(id, 0);
        moveCaret(textIndexAt(e->position()), false);
        return;
    }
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

    // A notch of a wheel is 120, in QWheelEvent's units, and a high-resolution
    // wheel — Jan's Compx, and most mice sold now — does not send one event of
    // 120 per detent. It sends several sub-notch ones, and a device that
    // reports smooth scrolling instead may send an angle of nothing at all and
    // put the whole of it in pixelDelta.
    //
    // Both were mishandled, in opposite directions. `if (dy == 0) return;`
    // discarded a pixel-only event in silence, which is the one shape of fault
    // that reads as *nothing at all happens* rather than as a wrong amount;
    // and one fixed 1.15 step per event meant eight sub-notch events for one
    // detent compounded to 1.15^8 — 2.8x for a single click of the wheel.
    //
    // So: take the angle where there is one and read the pixels where there is
    // not, and scale by how far the wheel actually turned. Eight events of 15
    // then come to exactly the 1.15 that one event of 120 does, nothing is
    // dropped, and nothing is counted twice. That is also why there is no
    // accumulated residual here: scaling continuously spends every event as it
    // arrives, where a residual would hold the first seven back and then spend
    // them in a jump.
    const qreal kDetent = 120;
    // A smooth-scrolling device reports distance, not rotation. 50px is one
    // detent's worth of it — the figure Qt's own scroll-per-line default works
    // out to on a 16px line, so a touchpad and a wheel cover the same ground.
    const qreal kPixelsPerDetent = 50;
    qreal dy = e->angleDelta().y();
    if (qFuzzyIsNull(dy))
        dy = e->pixelDelta().y() * (kDetent / kPixelsPerDetent);
    if (qFuzzyIsNull(dy))
        return;

    if (e->modifiers() & Qt::ShiftModifier) {
        // Shift-wheel pans horizontally; there are no scroll bars in this
        // chrome, so the wheel's plain job is the zoom.
        m_autoFit = AutoFit::None;
        m_vp.origin += QPointF(-dy / m_vp.zoom, 0);
        if (onResized)
            onResized();
        update();
        return;
    }
    // Ctrl-wheel used to pan vertically, which is the one binding on this
    // canvas that no other application has. Ctrl-wheel is zoom in browsers, in
    // Inkscape, Illustrator and GIMP, and — the one that settles it — in
    // PAGEdesigner, which is the other half of this suite. So Ctrl falls
    // through to the zoom below, and arrives at the same place a plain wheel
    // does: a modifier that does nothing surprising is worth more than one
    // that does something unique.
    //
    // Vertical panning does not lose its binding by this. Middle-drag and
    // space-drag already pan in every direction and in every tool, and that is
    // where panning belongs on a canvas with no scroll bars — a wheel moves
    // one axis at a time, a drag moves both.
    //
    // Nothing is lost by Ctrl no longer clearing the auto-fit itself: zoomBy()
    // clears it, which is the only reason the old branch did.
    zoomBy(qPow(1.15, dy / kDetent), pos);
}

bool CanvasView::event(QEvent *e)
{
    // While text is being edited the canvas owns the keyboard.
    //
    // Every tool has a one-letter shortcut (§5), and a shortcut is matched
    // before the focus widget ever sees the key. So typing "One" into a frame
    // put the O in and then the n selected the Node tool, which committed the
    // text and left the rest of the sentence driving the toolbar. Declining the
    // shortcut here is how QLineEdit and QTextEdit keep their own keys, and it
    // is the only thing that makes on-canvas typing work in a window that is
    // actually active.
    //
    // Modified keys are deliberately still let through, so Ctrl+S saves and
    // Ctrl+Z undoes while the caret is up.
    if (e->type() == QEvent::ShortcutOverride && m_textNode) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (!(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            e->accept();
            return true;
        }
    }
    return QWidget::event(e);
}

void CanvasView::keyPressEvent(QKeyEvent *e)
{
    // The caret owns the keyboard while it exists: nudging the object with the
    // arrow keys while typing into it would be unusable.
    if (m_textNode && textKeyPress(e))
        return;

    const qreal step = (e->modifiers() & Qt::ShiftModifier) ? 10 : 1;
    switch (e->key()) {
    case Qt::Key_Alt:
        // §7.2 #8's "holding Alt before a normal resize", and the half of it
        // that needs a key handler: the bounding box has to say the mode is on
        // *before* the drag, and until the pointer moves there is no mouse
        // event to read the modifier out of. Not consumed — Alt still opens the
        // menu bar and still suspends snapping (§12.3).
        setAltHeld(true);
        break;
    case Qt::Key_Space:
        m_spaceDown = true;
        setCursor(Qt::OpenHandCursor);
        return;
    case Qt::Key_Escape:
        // A dimension line waiting for its third point, first: it is the only
        // gesture in the application that is in progress with no button down,
        // so Esc is the only way out of it.
        if (m_dimArmed) {
            m_dimArmed = false;
            hint(QStringLiteral("Dimension — gave up on that one"));
            update();
            return;
        }
        if (m_penActive) {
            m_pen = Curve::Sub();
            m_penActive = false;
            update();
            return;
        }
        if (!m_nodeSel.isEmpty()) {
            m_nodeSel.clear();
            update();
            return;
        }
        // Esc deselects the overlay and leaves it *on* the page: it is the
        // key for "never mind", where Delete above is the one that acts.
        if (m_overlaySel) {
            clearOverlaySelection();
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
        // Backspace's path, and Delete's only on a window that is *not* the
        // active one — see deleteOwnSelection(). Both keys mean the same thing
        // and it lives there, so the menu item reaches it as well.
        if (deleteOwnSelection())
            return;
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
    if (e->key() == Qt::Key_Alt)
        setAltHeld(false);
    if (e->key() == Qt::Key_Space) {
        m_spaceDown = false;
        setCursor(m_mode == Mode::Pan ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void CanvasView::focusOutEvent(QFocusEvent *e)
{
    setAltHeld(false);
    QWidget::focusOutEvent(e);
}

void CanvasView::leaveEvent(QEvent *e)
{
    if (onPointerMoved)
        onPointerMoved(QPoint(-1, -1));
    QWidget::leaveEvent(e);
}

void CanvasView::resizeEvent(QResizeEvent *e)
{
    // JAN-337: the canvas is not the size it will be shown at when the window
    // is first laid out, and the viewport is two absolute numbers — a zoom and
    // the document point at the canvas *top-left*. A resize therefore spends
    // every pixel it adds on the right and the bottom, and a fit computed
    // before the last resize is a fit for a window that never existed.
    //
    // It happens twice on the way to a visible window. The Studio docks claim
    // their width after the first layout, which took 210 pixels off a 1024
    // window and left the page 105 off centre; and on a tiling compositor —
    // Jan's Hyprland — the window is mapped at the size Qt asked for and then
    // resized again to fill its tile, which on a 3440 x 1440 monitor is the
    // difference between a page that fills the height and a small one in the
    // corner. Both are "the application opens wrong", and neither is anything
    // the person did.
    //
    // So a fit the application chose is re-derived whenever the canvas
    // changes size, and a view the person chose is not: it keeps its zoom, and
    // keeps the document point in the *middle* rather than the corner, so a
    // window that grows grows evenly around what you were looking at.
    switch (m_autoFit) {
    case AutoFit::Page:
        fitPage();
        break;
    case AutoFit::Width:
        fitWidth();
        break;
    case AutoFit::None:
        if (e->oldSize().isValid() && !qFuzzyIsNull(m_vp.zoom)) {
            m_vp.origin += QPointF((e->oldSize().width() - e->size().width()) / (2 * m_vp.zoom),
                                   (e->oldSize().height() - e->size().height()) / (2 * m_vp.zoom));
        }
        break;
    }
    if (onResized)
        onResized();
    QWidget::resizeEvent(e);
}

void CanvasView::updateCursorShape(QPointF pos)
{
    if (m_mode == Mode::Dimension || m_mode == Mode::Connector) {
        // The cursor is what says a press will *attach* rather than land on
        // bare paper — the same job the Blend cursor does below, and the only
        // thing on screen that distinguishes the two outcomes before you press.
        setCursor(pinAt(docAt(pos)).node ? Qt::DragLinkCursor : Qt::CrossCursor);
        return;
    }
    if (m_mode == Mode::Blend || m_mode == Mode::ShapeBuilder) {
        // g. 134 step 4: "hover over the object to display the Blend cursor".
        // The change of cursor is the only thing that says the tool needs an
        // object to start from before you press. §7.12 needs one for the same
        // reason and so says the same thing.
        const int id = pick(docAt(pos));
        setCursor(id ? Qt::DragLinkCursor : Qt::CrossCursor);
        return;
    }
    if (m_mode != Mode::Select && m_mode != Mode::NodeEdit)
        return;
    const Handles::Frame frame = selectionFrame();
    const Handles::Kind k = Handles::hitHandle(frame, m_vp, pos);
    if (k != Handles::Kind::None) {
        setCursor(Handles::cursorFor(frame, m_vp, k));
        return;
    }
    const int id = pick(docAt(pos));
    setCursor(id ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

void CanvasView::finishPen(bool close)
{
    if (m_pen.anchors.size() > 1) {
        Curve::Sub sub = m_pen;
        sub.closed = close;
        if (m_penMode == PenMode::Smart) {
            // Smart mode leaves the clicks alone while drawing and fits the
            // curve at the end: every interior node that was never dragged
            // becomes smooth (§7.5).
            for (int i = 0; i < sub.anchors.size(); ++i) {
                const Curve::Anchor &a = sub.anchors.at(i);
                const bool interior = sub.closed || (i > 0 && i < sub.anchors.size() - 1);
                if (interior && !a.hasIn && !a.hasOut)
                    Curve::setKindAt(&sub, i, Curve::Kind::Smooth);
            }
        }

        // Local space starts at the first node, so the transform reads as the
        // position of the curve rather than an offset into the page.
        const QPointF first = sub.anchors.first().p;
        for (Curve::Anchor &a : sub.anchors) {
            a.p -= first;
            a.in -= first;
            a.out -= first;
        }

        Node n;
        n.type = NodeType::Path;
        n.name = QStringLiteral("Curve");
        n.t = Geom::translate(first.x(), first.y());
        n.cmds = Curve::toCmds({sub});
        // §7.8 #2 / §7.9 #8's Fill on Create. A closed curve is filled whatever
        // the flag says — closing it *is* asking for a region — so the flag is
        // what fills an **open** one, which is the whole of g. 32's "without
        // closing it".
        n.fill = (close || m_fillOnCreate) ? m_fill : Paint::none();
        n.stroke = m_stroke;
        m_editor->addNode(n, QStringLiteral("Draw Curve"));
        hint(QStringLiteral("Curve — %1 nodes%2")
                     .arg(sub.anchors.size())
                     .arg(close ? QStringLiteral(", closed") : QString()));
    }
    m_pen = Curve::Sub();
    m_penActive = false;
    update();
}

void CanvasView::closePenCurve()
{
    if (m_penActive)
        finishPen(true);
}

// ------------------------------------------------------------ node editing ---

int CanvasView::curveTarget() const
{
    const Document &d = m_editor->doc();
    for (int id : m_editor->selection()) {
        const Node *n = Doc::find(d, id);
        if (n && n->type == NodeType::Path)
            return id;
    }
    return 0;
}

QVector<Curve::Sub> CanvasView::targetCurve() const
{
    const Node *n = Doc::find(m_editor->doc(), curveTarget());
    return n ? Curve::fromCmds(n->cmds) : QVector<Curve::Sub>();
}

QTransform CanvasView::targetToScreen() const
{
    const int id = curveTarget();
    if (!id)
        return m_vp.matrix();
    return Geom::mul(m_vp.matrix(), worldTransform(m_editor->doc(), id));
}

int CanvasView::nodeCount() const
{
    return Curve::anchorCount(targetCurve());
}

Curve::Kind CanvasView::nodeKind() const
{
    const QVector<Curve::Sub> subs = targetCurve();
    if (m_nodeSel.isEmpty())
        return Curve::Kind::Sharp;
    const Curve::Site s = Curve::siteAt(subs, m_nodeSel.first());
    if (!s.isValid())
        return Curve::Kind::Sharp;
    return Curve::kindAt(subs.at(s.sub), s.index);
}

void CanvasView::clampNodeSelection()
{
    const int n = nodeCount();
    QVector<int> keep;
    for (int flat : m_nodeSel) {
        if (flat >= 0 && flat < n)
            keep.push_back(flat);
    }
    m_nodeSel = keep;
}

void CanvasView::withTargetCurve(const QString &what, const QString &mergeKey,
                                 const std::function<void(QVector<Curve::Sub> &)> &fn)
{
    const int id = curveTarget();
    if (!id)
        return;
    m_editor->editCurve(id, what, mergeKey, fn);
    clampNodeSelection();
    update();
}

void CanvasView::nodeSetKind(Curve::Kind k)
{
    const QVector<int> sel = m_nodeSel;
    if (sel.isEmpty())
        return;
    withTargetCurve(QStringLiteral("%1 Node").arg(Curve::kindName(k)), QString(),
                    [sel, k](QVector<Curve::Sub> &subs) {
                        for (int flat : sel) {
                            const Curve::Site s = Curve::siteAt(subs, flat);
                            if (s.isValid())
                                Curve::setKindAt(&subs[s.sub], s.index, k);
                        }
                    });
    hint(QStringLiteral("Node type — %1").arg(Curve::kindName(k)));
}

void CanvasView::nodeAdd()
{
    const QVector<Curve::Sub> subs = targetCurve();
    if (subs.isEmpty())
        return;
    // With a node selected, halve the segment leaving it; with nothing
    // selected, halve the first segment, so the button is never dead.
    Curve::Site at = m_nodeSel.isEmpty() ? Curve::Site{0, 0}
                                         : Curve::siteAt(subs, m_nodeSel.first());
    if (!at.isValid())
        return;
    const int sub = at.sub;
    const int segment = at.index;
    int added = -1;
    withTargetCurve(QStringLiteral("Add Node"), QString(),
                    [sub, segment, &added](QVector<Curve::Sub> &subs) {
                        if (sub < subs.size())
                            added = Curve::insertAt(&subs[sub], segment, 0.5);
                    });
    if (added >= 0) {
        const QVector<Curve::Sub> next = targetCurve();
        const int flat = Curve::flatIndex(next, Curve::Site{sub, added});
        if (flat >= 0)
            m_nodeSel = {flat};
    }
    hint(QStringLiteral("Add Node — %1 nodes").arg(nodeCount()));
}

void CanvasView::nodeDelete()
{
    QVector<int> sel = m_nodeSel;
    if (sel.isEmpty())
        return;
    // Highest flat index first, so removing one does not shift the next.
    std::sort(sel.begin(), sel.end(), std::greater<int>());
    withTargetCurve(QStringLiteral("Delete Node"), QString(), [sel](QVector<Curve::Sub> &subs) {
        for (int flat : sel) {
            const Curve::Site s = Curve::siteAt(subs, flat);
            if (s.isValid())
                Curve::removeAt(&subs[s.sub], s.index);
        }
    });
    m_nodeSel.clear();
    hint(QStringLiteral("Delete Node — %1 nodes left").arg(nodeCount()));
}

void CanvasView::nodeJoin()
{
    withTargetCurve(QStringLiteral("Join Curves"), QString(), [](QVector<Curve::Sub> &subs) {
        Curve::join(&subs, 2.0);
    });
    hint(QStringLiteral("Join Curves"));
}

void CanvasView::nodeBreak()
{
    if (m_nodeSel.isEmpty())
        return;
    const QVector<Curve::Sub> subs = targetCurve();
    const Curve::Site at = Curve::siteAt(subs, m_nodeSel.first());
    if (!at.isValid())
        return;
    withTargetCurve(QStringLiteral("Break Curve"), QString(),
                    [at](QVector<Curve::Sub> &subs) { Curve::breakAt(&subs, at); });
    hint(QStringLiteral("Break Curve"));
}

void CanvasView::nodeClose()
{
    const QVector<Curve::Sub> subs = targetCurve();
    const int sub = m_nodeSel.isEmpty() ? 0 : Curve::siteAt(subs, m_nodeSel.first()).sub;
    withTargetCurve(QStringLiteral("Close Curve"), QString(), [sub](QVector<Curve::Sub> &subs) {
        if (sub >= 0 && sub < subs.size())
            Curve::close(&subs[sub]);
    });
    // A closed curve that was drawn as an open stroke has no fill yet, and a
    // shape with no fill does not look closed.
    const Node *n = Doc::find(m_editor->doc(), curveTarget());
    if (n && n->fill.kind == Paint::None)
        m_editor->setFill(m_fill);
    hint(QStringLiteral("Close Curve"));
}

void CanvasView::nodeReverse()
{
    const QVector<Curve::Sub> subs = targetCurve();
    const int sub = m_nodeSel.isEmpty() ? -1 : Curve::siteAt(subs, m_nodeSel.first()).sub;
    withTargetCurve(QStringLiteral("Reverse Curve"), QString(), [sub](QVector<Curve::Sub> &subs) {
        for (int i = 0; i < subs.size(); ++i) {
            if (sub < 0 || sub == i)
                Curve::reverse(&subs[i]);
        }
    });
    hint(QStringLiteral("Reverse Curve"));
}

void CanvasView::nodeAverage(bool horizontal, bool vertical)
{
    const QVector<int> sel = m_nodeSel;
    if (sel.size() < 2)
        return;
    withTargetCurve(QStringLiteral("Average Nodes"), QString(),
                    [sel, horizontal, vertical](QVector<Curve::Sub> &subs) {
                        Curve::average(&subs, sel, horizontal, vertical);
                    });
    hint(QStringLiteral("Average Nodes"));
}

void CanvasView::nodeClean(qreal percent)
{
    const qreal tol = qBound(0.0, percent, 100.0) / 100.0 * 6.0;
    if (tol <= 0)
        return;
    const int before = nodeCount();
    withTargetCurve(QStringLiteral("Clean Curves"), QString(), [tol](QVector<Curve::Sub> &subs) {
        subs = Curve::simplify(subs, tol);
    });
    m_nodeSel.clear();
    hint(QStringLiteral("Clean Curves — %1 nodes to %2").arg(before).arg(nodeCount()));
}

// ------------------------------------------- §B's two drawing tools ---

void CanvasView::setShowConnectionPoints(bool on)
{
    if (m_showPorts == on)
        return;
    m_showPorts = on;
    update();
}

// ---------------------------------------------------------- smart sizing ---

void CanvasView::setSmartSizing(bool on)
{
    if (m_smartSizing == on)
        return;
    m_smartSizing = on;
    update(); // the frame says whether it is on, so it has to be redrawn
}

void CanvasView::latchSmartDrag(Qt::KeyboardModifiers mods)
{
    // "Enabled from the context toolbar, or by holding Alt **before** a normal
    // resize" — the guide's own word, and the reason both of these are decided
    // here and then left alone for the rest of the gesture rather than re-read
    // per move event the way §12.3's Alt is. A resize that changed what it
    // meant halfway through would also have to decide what to do with the half
    // it had already applied; the baseline the drag re-bases from every frame
    // is the press, so the mode belongs to the press too.
    setAltHeld(mods & Qt::AltModifier);
    m_smartDrag = smartSizingActive();
    // "Ctrl while smart sizing scales each object about its own centre, and
    // this modifier applies to resizing only, not to rotating or shearing" —
    // so it is latched here, where resizing and rotating still share a press,
    // and consulted only by Drag::Scale.
    m_smartAboutCentres = mods & Qt::ControlModifier;
}

void CanvasView::setAltHeld(bool held)
{
    if (m_altHeld == held)
        return;
    const bool wasSmart = selectionFrame().smart;
    m_altHeld = held;
    if (selectionFrame().smart != wasSmart)
        update();
}

Handles::Frame CanvasView::selectionFrame() const
{
    // During a scale or a rotate it is the frame the press captured, not a
    // recomputed one: the drag scales that frame's own box, so re-deriving it
    // here would chase the result the drag has already applied.
    Handles::Frame f = m_drag == Drag::Scale || m_drag == Drag::Rotate
            ? m_frame
            : Handles::frameFor(m_editor->doc(), m_editor->selection());
    // Only ever drawn for a multiple selection, because that is the only
    // selection the mode does anything to — one object's own box *is* the
    // frame, so a dashed box would promise a difference there is none of.
    f.smart = f.valid && !f.single && smartSizingActive();
    // Guide p. 69 step 4: under the mode you drag "the selected object's nodes
    // within your bounding box", so the frame's box *is* that member's — which
    // is all it takes for hitHandle(), the cursor and Drag::Scale's sx/sy to be
    // about it. Its world box and not its local one, so the frame stays the
    // identity the smart branches of Drag::Scale and Drag::Rotate rely on.
    // A captured frame already carries it, which is why this is skipped then.
    if (f.smart && !f.primary) {
        if (const int id = primaryMember()) {
            const QRectF box = Doc::worldBounds(m_editor->doc(), id);
            if (!box.isNull()) {
                f.primary = id;
                f.box = box;
            }
        }
    }
    return f;
}

int CanvasView::primaryMember() const
{
    const QVector<int> &sel = m_editor->selection();
    if (sel.size() < 2 || !smartSizingActive())
        return 0;
    return sel.contains(m_primary) ? m_primary : sel.last();
}

namespace {

/** Every object a connection point could belong to, on the page being edited:
 *  the top-level, visible, unlocked ones.
 *
 *  Top-level, because that is the level a flowchart is drawn at and the level
 *  hit-testing answers at — offering the members of a group as separate targets
 *  would let a connector attach to something you cannot select. Derived objects
 *  are left out because they are not legal targets (FORMATS §37.1). */
QVector<int> portableIds(const Document &d)
{
    QVector<int> out;
    const Page *page = d.page();
    if (!page)
        return out;
    for (const Layer &l : page->layers) {
        if (!l.visible)
            continue;
        for (const Node &n : l.children) {
            if (n.visible && !n.locked && !Doc::isDerived(n.type))
                out.push_back(n.id);
        }
    }
    return out;
}

} // namespace

Doc::Pin CanvasView::pinAt(QPointF docPoint) const
{
    Doc::Pin pin;
    pin.at = docPoint;
    const Document &d = m_editor->doc();
    // The snap radius is in *screen* pixels, like every other snap in the
    // application, so a connection point is as easy to catch at 25% as at 400%.
    const qreal reach = qMax(4.0, d.snap.radius) / qMax(0.01, m_vp.zoom);
    qreal best = reach;
    for (int id : portableIds(d)) {
        const QVector<QPointF> ports = Measure::ports(d, id);
        for (int i = 0; i < ports.size(); ++i) {
            const QPointF v = ports.at(i) - docPoint;
            const qreal dist = std::hypot(v.x(), v.y());
            if (dist > best)
                continue;
            best = dist;
            pin.node = id;
            pin.port = i;
            pin.at = ports.at(i);
        }
    }
    return pin;
}

QString CanvasView::measureReadout() const
{
    if (m_mode != Mode::Dimension)
        return QString();
    if (m_drag != Drag::DimensionSpan && !m_dimArmed)
        return QString();
    // Built from the node the gesture would make, so the readout and the label
    // that lands on the page are the same string computed the same way. A
    // readout with its own formatting is a readout that disagrees.
    // The first point is the same in both stages — the press fixed it. Only the
    // second end and the offset differ: while the span is being dragged the far
    // end is wherever the pointer is, and the offset is not being chosen yet.
    Doc::Dimension dim = m_dimOptions;
    dim.a = m_dimA;
    dim.b = m_dimArmed ? m_dimB : Doc::Pin{0, -1, m_dragDoc};
    dim.lineOffset = m_dimArmed ? m_dimOffset : m_dimOptions.lineOffset;
    Node n = Measure::dimensionNode(m_editor->doc(), dim, strokeStyle());
    return n.dim.label;
}

int CanvasView::floodAt(QPointF docPoint)
{
    // The whole of §7.13 in one expression: the row's settings, the row's Fill
    // swatch and the Line panel's style. The canvas supplies *where*, and
    // nothing else — which is why this is testable without a mouse.
    const Node flood = Flood::at(m_editor->doc(), docPoint, m_fill, m_stroke, m_flood);
    if (flood.cmds.isEmpty())
        return 0;
    const int id = m_editor->addFlood(flood, m_flood.selectOnCreate);
    if (!id)
        return 0;
    update();
    hint(QStringLiteral("Flood — %1 node(s) at feature size %2 px")
                 .arg(Curve::anchorCount(Curve::fromCmds(flood.cmds)))
                 .arg(m_flood.featureSize));
    return id;
}

void CanvasView::floodClean()
{
    // nodeClean's dial is 0–100 over six document pixels of tolerance, so this
    // is the conversion and not a second opinion about how much to clean: the
    // Feature Size the flood was measured at is the tolerance it is tidied to.
    nodeClean(qBound(0.0, m_flood.featureSize / 6.0 * 100.0, 100.0));
}

void CanvasView::nodeSelectAll()
{
    const int n = nodeCount();
    m_nodeSel.clear();
    for (int i = 0; i < n; ++i)
        m_nodeSel.push_back(i);
    update();
    hint(QStringLiteral("%1 node(s) selected").arg(n));
}

void CanvasView::hint(const QString &text)
{
    if (onHint)
        onHint(text);
}

// ------------------------------------------------------------ node editing ---

// ------------------------------------------------- the Gallery's two drags ---

void CanvasView::handOffToDrag()
{
    const QVector<int> ids = m_editor->selection();
    m_editor->endGesture();
    // Put the artwork back. A drop into the gallery is a *copy*, and the whole
    // sweep is one undo entry (§24.2), so one undo is exactly the partial move
    // and nothing else. Only when something was actually moved: a press at the
    // very edge that leaves on its first frame has pushed no entry, and undoing
    // then would undo whatever the user did before this.
    if (m_gestureUndoIndex >= 0 && m_editor->undoStack()->index() > m_gestureUndoIndex)
        m_editor->undoStack()->undo();
    m_gestureUndoIndex = -1;
    m_drag = Drag::None;
    m_snap = Snapping::Result{};
    update();
    if (ids.isEmpty())
        return;

    auto *data = new QMimeData;
    data->setData(QLatin1String(DesignGrid::selectionMime()), QByteArray());
    data->setText(ids.size() == 1 ? tr("1 object") : tr("%n objects", nullptr, ids.size()));

    // The selection as it looks, at a size a cursor can carry. Drawn by the
    // same scene walk as everything else, so what follows the pointer is the
    // artwork and not a generic badge.
    constexpr int kCursor = 64;
    QPixmap cursorArt;
    const QRectF box = worldBounds(m_editor->doc(), ids);
    if (!box.isEmpty()) {
        const qreal dpr = devicePixelRatioF();
        QPixmap pm(QSize(kCursor, kCursor) * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal scale = (kCursor - 8) / qMax(box.width(), box.height());
        p.translate((kCursor - box.width() * scale) / 2, (kCursor - box.height() * scale) / 2);
        p.scale(scale, scale);
        p.translate(-box.x(), -box.y());
        for (int id : ids) {
            const Node *n = Doc::find(m_editor->doc(), id);
            if (!n)
                continue;
            // paintNode composes the node's own transform, so the base it
            // wants is the node's *parent* in world space — which is the
            // node's own world matrix with its own transform taken back out.
            bool ok = false;
            const QTransform own = n->t.inverted(&ok);
            Scene::paintNode(&p, *n,
                             ok ? Geom::mul(worldTransform(m_editor->doc(), id), own)
                                : QTransform());
        }
        cursorArt = pm;
    }
    hint(QStringLiteral("Drop on the Gallery's My Designs to keep it"));
    if (dragRunner) {
        dragRunner(data, cursorArt);
        return;
    }
    auto *drag = new QDrag(this);
    drag->setMimeData(data);
    if (!cursorArt.isNull()) {
        drag->setPixmap(cursorArt);
        drag->setHotSpot(QPoint(kCursor / 2, kCursor / 2));
    }
    drag->exec(Qt::CopyAction);
}

void CanvasView::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(QLatin1String(DesignGrid::designMime())))
        e->acceptProposedAction();
    else
        e->ignore();
}

void CanvasView::dragMoveEvent(QDragMoveEvent *e)
{
    if (e->mimeData()->hasFormat(QLatin1String(DesignGrid::designMime())))
        e->acceptProposedAction();
    else
        e->ignore();
}

void CanvasView::dropEvent(QDropEvent *e)
{
    const QByteArray raw = e->mimeData()->data(QLatin1String(DesignGrid::designMime()));
    if (raw.isEmpty()) {
        e->ignore();
        return;
    }
    const QString name = QString::fromUtf8(raw);
    const Doc::DesignDef *def = Gallery::resolve(name, &m_editor->doc());
    if (!def) {
        // A name nothing resolves says so rather than dropping nothing, which
        // is indistinguishable from a drop that missed.
        hint(QStringLiteral("\"%1\" is not in the Gallery any more").arg(name));
        e->ignore();
        return;
    }
    e->acceptProposedAction();
    const int id = m_editor->placeDesign(*def, docAt(e->position()));
    if (!id) {
        hint(QStringLiteral("\"%1\" has no artwork to place").arg(name));
        return;
    }
    // Selected, because the next thing anybody does with a design they just
    // dropped is move or resize it — the same reason a stencil lands selected.
    m_editor->setSelection({id});
    hint(QStringLiteral("\"%1\" placed").arg(name));
}

QPainterPath CanvasView::lassoPath() const
{
    QPainterPath path;
    if (m_lasso.size() < 2)
        return path;
    path.moveTo(m_lasso.first());
    for (int i = 1; i < m_lasso.size(); ++i)
        path.lineTo(m_lasso.at(i));
    path.closeSubpath();
    return path;
}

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

// -------------------------------------------------------------- the text ---

int CanvasView::createTextAt(QPointF docPt, const QRectF &frame)
{
    Node n;
    n.type = NodeType::Text;
    n.text = TextBody::of(QString(), m_charFmt);
    if (frame.isNull()) {
        n.name = QStringLiteral("Artistic Text");
        n.text.flow = TextBody::Artistic;
        n.t = Geom::translate(docPt.x(), docPt.y());
    } else {
        n.name = QStringLiteral("Frame Text");
        n.text.flow = TextBody::Frame;
        n.t = Geom::translate(frame.left(), frame.top());
        n.w = frame.width();
        n.h = frame.height();
    }
    // Text is filled and not stroked: a 1px outline round every glyph at 24pt
    // is not what anyone means by "draw some text".
    n.fill = Paint::solid(m_stroke.paint.kind == Paint::None ? QColor(0x1b, 0x20, 0x26)
                                                            : m_stroke.paint.colour);
    n.stroke.paint = Paint::none();
    const int id = m_editor->addNode(n, frame.isNull() ? QStringLiteral("Artistic Text")
                                                       : QStringLiteral("Frame Text"));
    return id;
}

int CanvasView::shapeTextIn(int shapeId) const
{
    if (!shapeId)
        return 0;
    const Document &d = m_editor->doc();
    const Page *page = d.page();
    if (!page)
        return 0;
    int found = 0;
    std::function<void(const Node &)> visit = [&](const Node &n) {
        if (found)
            return;
        if (n.type == NodeType::Group) {
            for (const Node &c : n.children)
                visit(c);
            return;
        }
        if (n.type == NodeType::Text && n.text.flow == TextBody::InShape
            && n.text.shape == shapeId && !n.locked)
            found = n.id;
    };
    for (const Layer &l : page->layers) {
        for (const Node &n : l.children)
            visit(n);
    }
    return found;
}

int CanvasView::createShapeTextIn(int shapeId)
{
    const Node *s = Doc::find(m_editor->doc(), shapeId);
    if (!s || !Doc::canHoldShapeText(*s))
        return 0;

    Node n;
    n.type = NodeType::Text;
    n.name = QStringLiteral("Shape Text");
    n.text = TextBody::of(QString(), m_charFmt);
    n.text.flow = TextBody::InShape;
    n.text.shape = shapeId;
    // The container's own space, so the glyph coordinates are the shape's own
    // and the fallback box (FORMATS §15.8) lands where the shape is.
    n.t = Doc::worldTransform(m_editor->doc(), shapeId);
    const QRectF box = s->localBounds();
    n.w = qMax(1.0, box.width());
    n.h = qMax(1.0, box.height());
    // Filled, not stroked, like every other text object — but never in the
    // shape's own fill colour, which is the one colour the words could not be
    // read against.
    QColor ink = m_stroke.paint.kind == Paint::None ? QColor(0x1b, 0x20, 0x26)
                                                    : m_stroke.paint.colour;
    if (s->fill.kind == Paint::Solid && ink == s->fill.colour)
        ink = ink.lightnessF() > 0.5 ? QColor(0x1b, 0x20, 0x26) : QColor(Qt::white);
    n.fill = Paint::solid(ink);
    n.stroke.paint = Paint::none();
    return m_editor->addNode(n, QStringLiteral("Shape Text"));
}

void CanvasView::beginTextEdit(int id, int at)
{
    const Node *n = Doc::find(m_editor->doc(), id);
    if (!n || n->type != NodeType::Text || n->locked)
        return;
    if (m_textNode && m_textNode != id)
        endTextEdit();
    m_textNode = id;
    m_caret = m_anchor = qBound(0, at, n->text.length());
    ++m_typeSeq;
    m_caretVisible = true;
    m_charFmt = TextLayout::formatAt(n->text, m_caret);
    m_blink->start();
    setFocus();
    hint(QStringLiteral("Text — type to edit. Escape finishes; an empty text object is "
                        "discarded."));
    update();
}

void CanvasView::endTextEdit()
{
    if (!m_textNode)
        return;
    const int id = m_textNode;
    m_textNode = 0;
    m_caret = m_anchor = 0;
    m_blink->stop();
    // Artistic text with no characters would be invisible and unselectable, so
    // it goes rather than being left on the page as a trap. An empty *frame* is
    // a different thing: it has a box you can see and click, and §7.29's Link
    // Frames needs an empty one to pour the overflow into.
    //
    // Shape text goes with the artistic kind, for its reason and not the
    // frame's: what you can see and click there is the *container*, which is
    // its own object and stays — and clicking it with this tool again starts
    // another one straight away, so nothing is lost by not keeping an empty
    // satellite over it.
    const Node *n = Doc::find(m_editor->doc(), id);
    if (n && n->type == NodeType::Text && n->text.length() == 0
        && (n->text.flow == TextBody::Artistic || n->text.flow == TextBody::InShape)) {
        m_editor->setSelection({id});
        m_editor->deleteSelection();
    }
    update();
}

QPointF CanvasView::textLocalAt(QPointF pos) const
{
    if (!m_textNode)
        return QPointF();
    const QTransform world = Geom::mul(m_vp.matrix(), worldTransform(m_editor->doc(), m_textNode));
    bool ok = false;
    const QTransform inv = world.inverted(&ok);
    return ok ? inv.map(pos) : QPointF();
}

int CanvasView::textIndexAt(QPointF pos) const
{
    const Node *n = m_textNode ? Doc::find(m_editor->doc(), m_textNode) : nullptr;
    if (!n)
        return 0;
    return TextLayout::indexAt(*n, textLocalAt(pos), &m_editor->doc());
}

void CanvasView::moveCaret(int to, bool extend)
{
    const Node *n = m_textNode ? Doc::find(m_editor->doc(), m_textNode) : nullptr;
    if (!n)
        return;
    m_caret = qBound(0, to, n->text.length());
    if (!extend)
        m_anchor = m_caret;
    ++m_typeSeq; // a caret move ends the typing burst
    m_caretVisible = true;
    m_blink->start();
    m_charFmt = TextLayout::formatAt(n->text, m_caret);
    update();
}

void CanvasView::textEraseSelection()
{
    if (m_caret == m_anchor)
        return;
    const int lo = qMin(m_caret, m_anchor);
    m_editor->eraseText(m_textNode, lo, qMax(m_caret, m_anchor));
    m_caret = m_anchor = lo;
}

void CanvasView::textType(const QString &text)
{
    if (!m_textNode || text.isEmpty())
        return;
    textEraseSelection();
    const QString key = QStringLiteral("type-%1-%2").arg(m_textNode).arg(m_typeSeq);
    m_editor->insertText(m_textNode, m_caret, text, key);
    m_caret += text.size();
    m_anchor = m_caret;
    m_caretVisible = true;
    m_blink->start();
}

bool CanvasView::textKeyPress(QKeyEvent *e)
{
    const Node *n = Doc::find(m_editor->doc(), m_textNode);
    if (!n || n->type != NodeType::Text) {
        endTextEdit(); // the object went away under us
        return false;
    }
    const int len = n->text.length();
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const bool ctrl = e->modifiers() & Qt::ControlModifier;
    const QString plain = n->text.plain();

    // Lines, for the up/down keys. The caret keeps its x across a line change,
    // which is what makes paging through a paragraph with the arrows work.
    const TextLayout::Laid laid = TextLayout::layout(*n, &m_editor->doc());

    switch (e->key()) {
    case Qt::Key_Escape:
        endTextEdit();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        textType(QStringLiteral("\n"));
        return true;
    case Qt::Key_Backspace:
        if (m_caret != m_anchor) {
            textEraseSelection();
        } else if (m_caret > 0) {
            m_editor->eraseText(m_textNode, m_caret - 1, m_caret,
                                QStringLiteral("erase-%1-%2").arg(m_textNode).arg(m_typeSeq));
            m_caret = m_anchor = m_caret - 1;
        }
        update();
        return true;
    case Qt::Key_Delete:
        if (m_caret != m_anchor) {
            textEraseSelection();
        } else if (m_caret < len) {
            m_editor->eraseText(m_textNode, m_caret, m_caret + 1,
                                QStringLiteral("erase-%1-%2").arg(m_textNode).arg(m_typeSeq));
        }
        update();
        return true;
    case Qt::Key_Left:
        moveCaret(m_caret - 1, shift);
        return true;
    case Qt::Key_Right:
        moveCaret(m_caret + 1, shift);
        return true;
    case Qt::Key_Home:
    case Qt::Key_End: {
        const int li = TextLayout::lineOf(laid, m_caret);
        if (li < 0)
            return true;
        const TextLayout::Line &L = laid.lines.at(li);
        moveCaret(e->key() == Qt::Key_Home ? L.start : L.start + L.length, shift);
        return true;
    }
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int li = TextLayout::lineOf(laid, m_caret);
        const int next = li + (e->key() == Qt::Key_Up ? -1 : 1);
        if (li < 0 || next < 0 || next >= laid.lines.size()) {
            moveCaret(e->key() == Qt::Key_Up ? 0 : len, shift);
            return true;
        }
        QLineF here;
        if (!TextLayout::caret(*n, m_caret, &here, &m_editor->doc()))
            return true;
        const TextLayout::Line &L = laid.lines.at(next);
        moveCaret(TextLayout::indexAt(*n, QPointF(here.x1(), L.baseline), &m_editor->doc()),
                  shift);
        return true;
    }
    case Qt::Key_A:
        if (ctrl) {
            m_anchor = 0;
            m_caret = len;
            ++m_typeSeq;
            update();
            return true;
        }
        break;
    case Qt::Key_C:
    case Qt::Key_X:
        if (ctrl && m_caret != m_anchor) {
            const int lo = qMin(m_caret, m_anchor);
            QGuiApplication::clipboard()->setText(plain.mid(lo, qAbs(m_caret - m_anchor)));
            if (e->key() == Qt::Key_X) {
                textEraseSelection();
                update();
            }
            return true;
        }
        break;
    case Qt::Key_V:
        if (ctrl) {
            // Plain text only: pasting formatting from another application is
            // not something this build can honestly claim to do.
            const QString text = QGuiApplication::clipboard()->text();
            if (!text.isEmpty()) {
                ++m_typeSeq;
                textType(text);
                ++m_typeSeq;
            }
            return true;
        }
        break;
    default:
        break;
    }

    // Anything that produced characters is typing. Ctrl combinations are not:
    // they belong to the menus.
    if (!ctrl && !e->text().isEmpty() && e->text().at(0).isPrint()) {
        textType(e->text());
        update();
        return true;
    }
    return false;
}

void CanvasView::applyTextFormat(const QString &what,
                                 const std::function<void(Doc::CharFmt &)> &fn)
{
    // The style the *next* object gets follows the toolbar too, so clicking
    // Bold with nothing selected means "bold from now on".
    fn(m_charFmt);
    ++m_typeSeq;
    if (m_textNode) {
        const int lo = qMin(m_caret, m_anchor);
        const int hi = qMax(m_caret, m_anchor);
        m_editor->styleText(m_textNode, lo, hi, what, fn);
        return;
    }
    if (m_editor->firstSelectedText())
        m_editor->styleSelectedText(what, fn);
}

void CanvasView::applyTextParaFormat(const QString &what,
                                     const std::function<void(Doc::ParaFmt &)> &fn)
{
    ++m_typeSeq;
    if (m_textNode) {
        const int lo = qMin(m_caret, m_anchor);
        const int hi = qMax(m_caret, m_anchor);
        m_editor->styleTextPara(m_textNode, lo, hi, what, fn);
        return;
    }
    if (m_editor->firstSelectedText())
        m_editor->styleSelectedTextPara(what, fn);
}

Doc::CharFmt CanvasView::currentTextFormat() const
{
    if (m_textNode) {
        if (const Node *n = Doc::find(m_editor->doc(), m_textNode))
            return TextLayout::formatAt(n->text, qMin(m_caret, m_anchor));
    }
    if (const int id = m_editor->firstSelectedText()) {
        if (const Node *n = Doc::find(m_editor->doc(), id))
            return TextLayout::formatAt(n->text, 0);
    }
    return m_charFmt;
}

Doc::ParaFmt CanvasView::currentTextParaFormat() const
{
    if (m_textNode) {
        if (const Node *n = Doc::find(m_editor->doc(), m_textNode))
            return TextLayout::paraFormatAt(n->text, qMin(m_caret, m_anchor));
    }
    if (const int id = m_editor->firstSelectedText()) {
        if (const Node *n = Doc::find(m_editor->doc(), id))
            return TextLayout::paraFormatAt(n->text, 0);
    }
    return ParaFmt();
}

bool CanvasView::applyTextPathPreset(const QString &preset)
{
    const int id = m_textNode ? m_textNode : m_editor->firstSelectedText();
    const Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n)
        return false;

    // The preset is sized to the text it has to carry, so the words do not
    // bunch up at one end of a curve that knows nothing about them.
    Node measure = *n;
    measure.text.flow = TextBody::Artistic;
    const qreal width = qMax(TextLayout::bounds(measure).width(), 32.0);
    const qreal h = width * 0.22;

    QVector<PathCmd> cmds;
    const auto moveTo = [&cmds](QPointF p) {
        PathCmd c;
        c.k = 'M';
        c.p = p;
        cmds.push_back(c);
    };
    const auto curveTo = [&cmds](QPointF c1, QPointF c2, QPointF p) {
        PathCmd c;
        c.k = 'C';
        c.c1 = c1;
        c.c2 = c2;
        c.p = p;
        cmds.push_back(c);
    };

    if (preset == QLatin1String("arch")) {
        moveTo(QPointF(0, 0));
        curveTo(QPointF(width / 3, -h * 2), QPointF(width * 2 / 3, -h * 2), QPointF(width, 0));
    } else if (preset == QLatin1String("arc")) {
        moveTo(QPointF(0, 0));
        curveTo(QPointF(width / 3, h * 2), QPointF(width * 2 / 3, h * 2), QPointF(width, 0));
    } else if (preset == QLatin1String("wave")) {
        moveTo(QPointF(0, 0));
        curveTo(QPointF(width / 6, -h * 1.6), QPointF(width / 3, -h * 1.6), QPointF(width / 2, 0));
        curveTo(QPointF(width * 2 / 3, h * 1.6), QPointF(width * 5 / 6, h * 1.6),
                QPointF(width, 0));
    } else if (preset == QLatin1String("circle")) {
        // A circle whose circumference is the text's own length, so the words
        // go all the way round exactly once.
        const qreal r = width / (2 * M_PI);
        const qreal k = r * 0.5523; // the usual four-arc cubic constant
        moveTo(QPointF(0, r));
        curveTo(QPointF(-k, r), QPointF(-r, k), QPointF(-r, 0));
        curveTo(QPointF(-r, -k), QPointF(-k, -r), QPointF(0, -r));
        curveTo(QPointF(k, -r), QPointF(r, -k), QPointF(r, 0));
        curveTo(QPointF(r, k), QPointF(k, r), QPointF(0, r));
    } else {
        return false;
    }

    // One undo entry: the flow and the baseline are one change, and stepping
    // back through half of it would leave a text node with no path.
    m_editor->mutateTextNode(id, QStringLiteral("Text Path"), [&cmds](Node &t) {
        // What to go back to when Detach takes it off again, recorded on the
        // way in only — a second preset must not record `OnPath` as the thing
        // the text used to be. A frame's box rides along with it; artistic
        // text has none, and a size that means nothing on a path is zeroed.
        if (t.text.flow != TextBody::OnPath)
            t.text.pathFrom = t.text.flow;
        t.text.flow = TextBody::OnPath;
        t.cmds = cmds;
        if (!textFlowHasBox(t.text.pathFrom))
            t.w = t.h = 0;
    });
    update();
    return true;
}

void CanvasView::paintTextFurniture(QPainter *p)
{
    const Document &d = m_editor->doc();
    const Page *page = d.page();
    if (!page)
        return;

    // Every frame on the page, so an empty one is visible and an overflowing
    // one says so (§12.4). This is chrome: it is drawn after the artwork and
    // never reaches an export.
    std::function<void(const Node &, const QTransform &)> visit;
    visit = [&](const Node &n, const QTransform &parent) {
        const QTransform world = Geom::mul(parent, n.t);
        if (n.type == NodeType::Group) {
            for (const Node &c : n.children)
                visit(c, world);
            return;
        }
        if (n.type != NodeType::Text)
            return;
        const QTransform screen = Geom::mul(m_vp.matrix(), world);

        // The red badge of §12.4, wherever the text ran out of room: a frame's
        // bottom-right corner, or a shape's. One drawing of it, because a
        // shape overflows for the same reason a frame does and says so the
        // same way.
        const auto overflowBadge = [&](QPointF at) {
            const QRectF badge(at.x() - 13, at.y() - 13, 12, 12);
            p->setPen(QPen(Tokens::colour(QStringLiteral("danger")), 1));
            p->setBrush(Tokens::colour(QStringLiteral("danger")));
            p->drawRect(badge);
            p->setPen(QPen(Qt::white, 1));
            p->drawLine(badge.center() - QPointF(3, 0), badge.center() + QPointF(3, 0));
            p->drawLine(badge.center() - QPointF(0, 3), badge.center() + QPointF(0, 3));
            p->drawRect(badge.adjusted(2, 2, -2, -2));
        };

        if (n.text.flow == TextBody::InShape) {
            const QPainterPath shape = TextLayout::container(n, &d);
            if (shape.isEmpty())
                return;
            if (m_textNode == n.id) {
                // While the text is being edited, the outline it is pouring
                // into is worth seeing — the container may have no stroke.
                p->setBrush(Qt::NoBrush);
                p->setPen(QPen(Tokens::colour(QStringLiteral("guide-dynamic")), 1, Qt::DotLine));
                p->drawPath(screen.map(shape));
            }
            if (TextLayout::layout(n, &d).overflow)
                overflowBadge(screen.map(shape.boundingRect().bottomRight()));
            return;
        }

        if (n.text.flow == TextBody::Frame) {
            const QPolygonF box = screen.map(QPolygonF(QRectF(0, 0, n.w, n.h)));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(Tokens::colour(QStringLiteral("guide-dynamic")), 1, Qt::DotLine));
            p->drawPolygon(box);
            if (n.text.columns > 1) {
                // The column rules, so the gutter is something you can see
                // rather than a number in a panel.
                const qreal inner = n.w - 2 * n.text.inset;
                const qreal colW = (inner - (n.text.columns - 1) * n.text.gutter)
                        / n.text.columns;
                for (int c = 1; c < n.text.columns; ++c) {
                    const qreal x = n.text.inset + c * (colW + n.text.gutter) - n.text.gutter / 2;
                    p->drawLine(screen.map(QPointF(x, n.text.inset)),
                                screen.map(QPointF(x, n.h - n.text.inset)));
                }
            }
            // More text than this frame can show, and Link Frames is what it
            // wants.
            if (TextLayout::layout(n, &d).overflow)
                overflowBadge(screen.map(QPointF(n.w, n.h)));
        } else if (n.text.flow == TextBody::OnPath && m_textNode == n.id) {
            // While the text is being edited, its baseline is worth seeing.
            Node base = n;
            base.type = NodeType::Path;
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(Tokens::colour(QStringLiteral("fill-path")), 1, Qt::DashLine));
            p->drawPath(screen.map(base.path()));
        }
    };
    for (const Layer &l : page->layers) {
        if (!l.visible)
            continue;
        for (const Node &n : l.children)
            visit(n, QTransform());
    }

    if (!m_textNode)
        return;
    const Node *n = Doc::find(d, m_textNode);
    if (!n || n->type != NodeType::Text)
        return;
    const QTransform screen = Geom::mul(m_vp.matrix(), worldTransform(d, m_textNode));

    if (m_caret != m_anchor) {
        const QPainterPath sel =
                TextLayout::selectionShape(*n, qMin(m_caret, m_anchor), qMax(m_caret, m_anchor), &d);
        QColor wash = Tokens::colour(QStringLiteral("selection"));
        wash.setAlphaF(0.28);
        p->setPen(Qt::NoPen);
        p->setBrush(wash);
        p->drawPath(screen.map(sel));
    }

    QLineF bar;
    if (m_caretVisible && TextLayout::caret(*n, m_caret, &bar, &d)) {
        p->setPen(QPen(Tokens::colour(QStringLiteral("selection")), 1.5));
        p->drawLine(screen.map(bar));
    }
}

QRectF CanvasView::visibleDocRect() const
{
    return m_vp.screenToDoc(QRectF(0, 0, width(), height()));
}

void CanvasView::showDocRect(const QRectF &docRect)
{
    if (docRect.isEmpty())
        return;
    m_vp.fitRect(docRect, QSizeF(width(), height()), 0);
    m_fitPending = false;
    m_autoFit = AutoFit::None;
    Q_EMIT zoomChanged(m_vp.zoom);
    if (onResized)
        onResized();
    update();
}

int CanvasView::cameraTarget() const
{
    if (m_mode != Mode::Camera)
        return 0;
    const Doc::Slide *s = m_editor->activeSlide();
    return s ? s->id : 0;
}

void CanvasView::paintSlideCameras(QPainter *p)
{
    const Document &d = m_editor->doc();
    if (d.mode != Doc::Mode::Presentation || d.slides.isEmpty())
        return;
    p->save();
    p->setWorldTransform(QTransform());
    p->setRenderHint(QPainter::Antialiasing, false);
    const QColor accent = Tokens::colour(QStringLiteral("selection"));
    for (int i = 0; i < d.slides.size(); ++i) {
        const QRectF r = m_vp.docToScreen(d.slides.at(i).camera);
        const bool active = i == d.activeSlide;
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(active ? accent : Tokens::colour(QStringLiteral("guide")),
                       active ? 2 : 1, active ? Qt::SolidLine : Qt::DashLine));
        p->drawRect(r);
        // The number, so a presentation of overlapping cameras can be read.
        const QRectF tag(r.left(), r.top(), 20, 16);
        p->setBrush(active ? accent : Tokens::colour(QStringLiteral("surface-panel")));
        p->setPen(Qt::NoPen);
        p->drawRect(tag);
        p->setPen(active ? QColor(Qt::white) : Tokens::colour(QStringLiteral("text")));
        p->drawText(tag, Qt::AlignCenter, QString::number(i + 1));
    }
    p->restore();
}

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
