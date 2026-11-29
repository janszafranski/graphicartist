#include "CanvasView.h"

#include "Tokens.h"

#include <QMouseEvent>
#include <QPainter>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

// A4 at 96dpi, which is what "Actual Size" means on screen at 100%.
constexpr int kPageW = 794;
constexpr int kPageH = 1123;
constexpr int kMargin = 48; // 12.7mm
constexpr int kGridStep = 24;

/** Tokens §3.8: a hairline lands on a device pixel, not between two. */
qreal hairline(QPainter *p)
{
    const qreal dpr = p->device()->devicePixelRatio();
    return dpr >= 2 ? 0.25 : 0.5;
}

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

void Ruler::setOrigin(int pagePixels)
{
    if (m_origin == pagePixels)
        return;
    m_origin = pagePixels;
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

    // 10mm major divisions with 5 minor ticks, measured from the page origin.
    constexpr int major = 38; // 10mm at 96dpi
    const QColor tick = Tokens::colour(QStringLiteral("text-faint"));
    const QColor text = Tokens::colour(QStringLiteral("text-muted"));
    QFont f = Tokens::uiFont(tk("type-micro-size"));
    p.setFont(f);

    const int first = -((m_origin % major) + major) % major;
    for (int at = first; at <= length; at += major) {
        for (int m = 0; m < 5; ++m) {
            const qreal pos = at + major * m / 5.0 + half;
            const int len = m == 0 ? 7 : 3;
            p.setPen(QPen(tick, 1));
            if (horizontal)
                p.drawLine(QPointF(pos, thickness - len), QPointF(pos, thickness));
            else
                p.drawLine(QPointF(thickness - len, pos), QPointF(thickness, pos));
        }
        if (at < 0)
            continue; // the tick before the viewport has nowhere to put its label
        const int mm = qRound((at - m_origin) / qreal(major)) * 10;
        p.setPen(text);
        if (horizontal) {
            p.drawText(QRectF(at + 2, 1, major - 2, thickness - 8),
                       Qt::AlignLeft | Qt::AlignVCenter, QString::number(mm));
        } else {
            p.save();
            p.translate(1, at + major - 2);
            p.rotate(-90);
            p.drawText(QRectF(0, 0, major - 2, thickness - 8),
                       Qt::AlignLeft | Qt::AlignVCenter, QString::number(mm));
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

CanvasView::CanvasView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("canvas"));
    setMouseTracking(true);
    setMinimumSize(320, 240); // §2.2
}

QRect CanvasView::pageRect() const
{
    // Fit the page into the viewport with a pasteboard margin, never above 100%.
    const qreal fit = qMin(qreal(width() - 56) / kPageW, qreal(height() - 56) / kPageH);
    const qreal zoom = qBound(0.05, fit, 1.0);
    const int w = qRound(kPageW * zoom);
    const int h = qRound(kPageH * zoom);
    return QRect((width() - w) / 2, (height() - h) / 2, w, h);
}

void CanvasView::setShowGrid(bool on)
{
    m_grid = on;
    update();
}

void CanvasView::setShowMargins(bool on)
{
    m_margins = on;
    update();
}

void CanvasView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    const qreal half = hairline(&p);

    p.fillRect(rect(), Tokens::colour(QStringLiteral("pasteboard")));

    const QRect page = pageRect();

    // §12.2 the page sits on the pasteboard and casts a soft shadow.
    const QColor shadow(0, 0, 0, 60);
    for (int i = 4; i >= 1; --i) {
        p.setPen(Qt::NoPen);
        QColor c = shadow;
        c.setAlpha(14 * i / 4);
        p.setBrush(c);
        p.drawRect(page.adjusted(i, i, i + 1, i + 1));
    }

    p.setBrush(Tokens::colour(QStringLiteral("page")));
    p.setPen(Qt::NoPen);
    p.drawRect(page);

    if (m_grid) {
        const qreal zoom = page.width() / qreal(kPageW);
        const int step = qRound(kGridStep * zoom);
        if (step >= 6) {
            p.setPen(QPen(Tokens::colour(QStringLiteral("grid")), 1));
            for (int x = page.left() + step; x < page.right(); x += step)
                p.drawLine(QPointF(x + half, page.top()), QPointF(x + half, page.bottom()));
            for (int y = page.top() + step; y < page.bottom(); y += step)
                p.drawLine(QPointF(page.left(), y + half), QPointF(page.right(), y + half));
        }
    }

    if (m_margins) {
        const qreal zoom = page.width() / qreal(kPageW);
        const int inset = qRound(kMargin * zoom);
        QPen pen(Tokens::colour(QStringLiteral("margin-line")), 1, Qt::DashLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(page.adjusted(inset, inset, -inset, -inset));
    }

    p.setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(page).adjusted(-half, -half, half, half));
}

void CanvasView::resizeEvent(QResizeEvent *e)
{
    if (onResized)
        onResized();
    QWidget::resizeEvent(e);
}

void CanvasView::mouseMoveEvent(QMouseEvent *e)
{
    if (onPointerMoved)
        onPointerMoved(e->pos());
    QWidget::mouseMoveEvent(e);
}
