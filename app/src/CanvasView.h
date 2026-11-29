#pragma once

#include "doc/Doc.h"
#include "doc/Editor.h"
#include "render/Handles.h"
#include "render/Snapping.h"
#include "render/Viewport.h"

#include <QWidget>

#include <functional>

// The canvas: §12 of the UI spec, and the frame order in FORMATS §9.
//
// This is where the three coordinate spaces meet, so they are named apart
// everywhere: `doc*` is document pixels, `screen*`/`pos` is widget-logical
// pixels, and nothing above this widget thinks about device pixels at all.

class Ruler : public QWidget
{
public:
    Ruler(Qt::Orientation orientation, QWidget *parent = nullptr);

    /** The mapping the canvas is using, so the numerals are real. */
    void setViewport(qreal zoom, qreal docAtZero, Geom::Unit unit, qreal pageExtent);
    void setCursor(int pos);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    Qt::Orientation m_orientation;
    qreal m_zoom = 1;
    qreal m_doc0 = 0;
    qreal m_pageExtent = 0;
    Geom::Unit m_unit = Geom::Unit::Mm;
    int m_cursor = -1;
};

class CanvasView : public QWidget
{
    Q_OBJECT
public:
    explicit CanvasView(Editor *editor, QWidget *parent = nullptr);

    /** The page's rectangle in widget coordinates. */
    QRect pageRect() const;

    void setShowGrid(bool on);
    void setShowMargins(bool on);
    bool showGrid() const;
    bool showMargins() const { return m_margins; }
    void setShowGuides(bool on);

    /** The active tool, as a spec tool id. Unknown ids leave the canvas inert
     *  rather than guessing at a behaviour. */
    void setTool(const QString &toolId);
    QString tool() const { return m_toolId; }

    const Viewport &viewport() const { return m_vp; }
    qreal zoom() const { return m_vp.zoom; }
    void setZoom(qreal z);
    void zoomBy(qreal factor, QPointF screenAnchor);
    void fitPage();
    void fitWidth();
    void fitSelection();

    /** The style new shapes are created with, and what the Fill tool applies. */
    Doc::Paint fillPaint() const { return m_fill; }
    Doc::Stroke strokeStyle() const { return m_stroke; }
    void setFillPaint(const Doc::Paint &p);
    void setStrokeStyle(const Doc::Stroke &s);

    /** Render the active page to an image at @a dpi — used by PNG export and
     *  by the tests, and it goes through the same scene walk as the screen. */
    QImage renderPage(qreal dpi, bool transparent = false) const;

    // Called by the window to keep the rulers and status bar in step.
    std::function<void(QPoint)> onPointerMoved;
    std::function<void()> onResized;
    std::function<void(QString)> onHint;

Q_SIGNALS:
    void zoomChanged(qreal zoom);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    enum class Mode { Inert, Select, NodeEdit, Rotate, Pan, Zoom, Shape, Line, Pencil, Pen, Fill, Picker };
    enum class Drag {
        None,
        Marquee,
        Move,
        Scale,
        Rotate,
        Create,
        Freehand,
        Panning,
        ZoomMarquee,
        PointMove
    };

    QPointF docAt(QPointF pos) const { return m_vp.screenToDoc(pos); }
    QPointF screenAt(QPointF doc) const { return m_vp.docToScreen(doc); }

    void paintFurniture(QPainter *p);
    void paintGrid(QPainter *p);
    void paintGuides(QPainter *p);
    void paintToolOverlay(QPainter *p);
    void paintNodePoints(QPainter *p);

    void applyStyle(Doc::Node *n) const;
    void finishPen(bool close);
    void hint(const QString &text);
    void updateCursorShape(QPointF pos);

    /** Local-space points of a line or path node, for the node tool. */
    QVector<QPointF> editPoints(const Doc::Node &n) const;
    void setEditPoint(Doc::Node *n, int index, QPointF local) const;

    Editor *m_editor;
    Viewport m_vp;
    bool m_margins = true;
    bool m_guides = true;
    bool m_fitPending = true;

    QString m_toolId;
    Mode m_mode = Mode::Select;
    QString m_shapeId;

    Drag m_drag = Drag::None;
    QPointF m_pressPos;
    QPointF m_pressDoc;
    QPointF m_lastPos;
    QPointF m_dragDoc;
    Handles::Frame m_frame;
    Handles::Kind m_handle = Handles::Kind::None;
    Snapping::Result m_snap;
    QVector<QPointF> m_freehand;
    QVector<QPointF> m_penPoints;
    bool m_penActive = false;
    int m_pointNode = 0;
    int m_pointIndex = -1;
    QPointF m_panOrigin;
    bool m_spaceDown = false;

    Doc::Paint m_fill = Doc::Paint::solid(QColor(0x3f, 0x8e, 0xf0));
    Doc::Stroke m_stroke;
};
