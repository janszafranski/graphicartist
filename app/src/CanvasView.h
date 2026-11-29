#pragma once

#include "doc/Curve.h"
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

    // -------------------------------------------------- gradients on canvas ---

    /** The node whose gradient axis the Fill tool is showing handles for, or 0.
     *  That is the first selected node with a gradient fill, and only while the
     *  Fill tool is active — a gradient is edited where it is drawn. */
    int gradientTarget() const;

    /** The axis's two ends in widget coordinates, for the handles and for the
     *  test. Returns false when there is no gradient to show. */
    bool gradientHandles(QPointF *from, QPointF *to) const;

    /** The style new shapes are created with, and what the Fill tool applies. */
    Doc::Paint fillPaint() const { return m_fill; }
    Doc::Stroke strokeStyle() const { return m_stroke; }
    void setFillPaint(const Doc::Paint &p);
    void setStrokeStyle(const Doc::Stroke &s);

    // ------------------------------------------------------------ the pen ---

    /** UI-SPEC §7.5's Creation Mode. Smooth drags handles out of each click,
     *  Line makes every node a corner, Smart leaves the clicks alone and fits
     *  smooth handles to the finished curve. */
    enum class PenMode { Smooth, Smart, Line };
    void setPenMode(PenMode m) { m_penMode = m; }
    PenMode penMode() const { return m_penMode; }

    /** Close and commit whatever the pen is drawing — the Close Curve button
     *  in the pen's own context toolbar. */
    void closePenCurve();
    bool penActive() const { return m_penActive; }

    /** The Pencil tool's Smoothness slider, 0–100 (§7.4). */
    void setPencilSmoothness(qreal percent) { m_smoothness = qBound(0.0, percent, 100.0); }
    qreal pencilSmoothness() const { return m_smoothness; }

    // ---------------------------------------------------- node operations ---
    // The Node tool's context toolbar (§7.2) and the tests drive these. They
    // all act on the selected nodes of the first selected path, and they all go
    // through Editor::editCurve, so each one is a single undo entry.

    /** The path node the Node tool is editing, or 0. */
    int curveTarget() const;
    QVector<int> nodeSelection() const { return m_nodeSel; }
    int nodeCount() const;
    Curve::Kind nodeKind() const;

    void nodeSetKind(Curve::Kind k);
    void nodeAdd();
    void nodeDelete();
    void nodeJoin();
    void nodeBreak();
    void nodeClose();
    void nodeReverse();
    void nodeAverage(bool horizontal, bool vertical);
    void nodeClean(qreal percent);
    void nodeSelectAll();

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
        PointMove,
        HandleMove,
        PenHandle,
        GradientFrom,
        GradientTo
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

    /** Bounding-box units of the gradient target, both ways. A gradient axis is
     *  stored relative to the object's own bounds (FORMATS §13), so dragging a
     *  handle is a conversion in and out of that space. */
    QPointF gradientUnitAt(QPointF docPt) const;
    QPointF gradientDocAt(QPointF unit) const;

    /** The target's anchors, or empty if there is no path being edited. */
    QVector<Curve::Sub> targetCurve() const;
    /** Local to screen for the node being edited. */
    QTransform targetToScreen() const;
    /** Keep the node selection inside the anchor count after an edit. */
    void clampNodeSelection();
    /** Run @a fn over the target's anchors as one undo entry, then repaint. */
    void withTargetCurve(const QString &what, const QString &mergeKey,
                         const std::function<void(QVector<Curve::Sub> &)> &fn);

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
    qreal m_smoothness = 50; // the Pencil's Smoothness slider

    Curve::Sub m_pen;        // the curve being drawn, in document space
    bool m_penActive = false;
    PenMode m_penMode = PenMode::Smooth;

    int m_pointNode = 0;     // the node whose points are being dragged
    int m_pointIndex = -1;   // flat anchor index under the pointer
    QVector<int> m_nodeSel;  // flat anchor indices selected in the node tool
    bool m_handleIsOut = false;
    Curve::Kind m_handleKind = Curve::Kind::Sharp;
    QVector<QPointF> m_dragAnchors; // anchor positions at pointer-down
    QPointF m_panOrigin;
    bool m_spaceDown = false;

    Doc::Paint m_fill = Doc::Paint::solid(QColor(0x3f, 0x8e, 0xf0));
    Doc::Stroke m_stroke;
};
