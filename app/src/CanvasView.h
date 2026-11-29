#pragma once

#include <QWidget>

#include <functional>

// The canvas area: §12 of the UI spec.
//
// Nothing here is a drawing surface yet — no scene graph, no tools, no input.
// It paints the furniture the spec describes (pasteboard, page, shadow,
// margins, grid) so the window's proportions are the real ones, and the rulers
// track the pointer so the metrics can be checked against the spec by eye.

class Ruler : public QWidget
{
public:
    Ruler(Qt::Orientation orientation, QWidget *parent = nullptr);

    void setOrigin(int pagePixels);
    void setCursor(int pos);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    Qt::Orientation m_orientation;
    int m_origin = 0;
    int m_cursor = -1;
};

class CanvasView : public QWidget
{
public:
    explicit CanvasView(QWidget *parent = nullptr);

    /** A4 portrait at the current zoom, in device-independent pixels. */
    QRect pageRect() const;

    void setShowGrid(bool on);
    void setShowMargins(bool on);
    bool showGrid() const { return m_grid; }
    bool showMargins() const { return m_margins; }

    /** Called by the window to keep the rulers and status bar in step. */
    std::function<void(QPoint)> onPointerMoved;
    std::function<void()> onResized;

protected:
    void paintEvent(QPaintEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    bool m_grid = true;
    bool m_margins = true;
};
