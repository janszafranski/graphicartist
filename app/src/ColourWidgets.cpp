#include "ColourWidgets.h"

#include "IconLoader.h"
#include "Tokens.h"

#include <QConicalGradient>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QtMath>

#include <functional>

using Doc::Paint;
using Doc::Stop;

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** The checkerboard behind a partly transparent swatch. Drawn rather than
 *  tiled from a resource so it follows the theme's own surface colours. */
void paintChecker(QPainter *p, const QRect &r)
{
    const QColor a = Tokens::colour(QStringLiteral("surface-raised"));
    const QColor b = Tokens::colour(QStringLiteral("surface-sunken"));
    p->fillRect(r, a);
    const int s = 4;
    for (int y = 0; y * s < r.height(); ++y) {
        for (int x = 0; x * s < r.width(); ++x) {
            if ((x + y) % 2)
                continue;
            p->fillRect(QRect(r.left() + x * s, r.top() + y * s, s, s).intersected(r), b);
        }
    }
}

void paintPaintInto(QPainter *p, const QRect &r, const Paint &paint,
                    const QImage &preview = QImage())
{
    if (paint.kind == Paint::None) {
        p->fillRect(r, Tokens::colour(QStringLiteral("surface-field")));
        p->setPen(QPen(QColor(0xd0, 0x45, 0x3c), 1.4));
        p->drawLine(r.bottomLeft(), r.topRight());
        return;
    }
    paintChecker(p, r);
    if (!preview.isNull()) {
        // One copy scaled to the cell, not a tiling. A bitmap fill's pixels
        // are a picture, and a cell showing a 14px crop of one would show a
        // colour (FORMATS §13.13) — which is the whole reason this argument
        // exists rather than the widget being handed a document.
        p->setRenderHint(QPainter::SmoothPixmapTransform, true);
        p->drawImage(r, preview);
        return;
    }
    p->setPen(Qt::NoPen);
    p->setBrush(paint.brush(QRectF(r)));
    p->drawRect(r);
}

QToolButton *tinyButton(const QString &iconId, const QString &tip, bool checkable,
                        QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setObjectName(QStringLiteral("panelHeaderButton"));
    const int side = tk("btn-sm");
    b->setFixedSize(side, side);
    b->setToolTip(tip);
    b->setCheckable(checkable);
    if (Icons::exists(iconId)) {
        b->setIcon(Icons::icon(iconId));
        b->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    } else {
        b->setText(tip.left(1));
    }
    b->setProperty("specLabel", QStringLiteral("Line / Fill swatch pair"));
    b->setProperty("specMember", tip);
    return b;
}

} // namespace

// ----------------------------------------------------------- PaintSwatch ---

PaintSwatch::PaintSwatch(int side, QWidget *parent)
    : QAbstractButton(parent)
{
    setFixedSize(side, side);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
}

void PaintSwatch::setPaint(const Paint &p, const QImage &preview)
{
    m_paint = p;
    m_preview = preview;
    update();
}

void PaintSwatch::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRect r = rect().adjusted(0, 0, -1, -1);
    paintPaintInto(&p, r.adjusted(1, 1, 0, 0), m_paint, m_preview);
    p.setBrush(Qt::NoBrush);
    p.setPen(Tokens::colour(isChecked() ? QStringLiteral("accent")
                                        : QStringLiteral("border-strong")));
    p.drawRect(r);
}

// ------------------------------------------------------------ SwatchPair ---

SwatchPair::SwatchPair(QWidget *parent)
    : QWidget(parent)
{
    setProperty("specLabel", QStringLiteral("Line / Fill swatch pair"));
    const int side = 30;
    m_fill = new PaintSwatch(side, this);
    m_fill->setToolTip(QStringLiteral("Fill"));
    m_fill->setProperty("specLabel", QStringLiteral("Line / Fill swatch pair"));
    m_fill->setProperty("specMember", QStringLiteral("Fill"));
    m_line = new PaintSwatch(side, this);
    m_line->setToolTip(QStringLiteral("Line"));
    m_line->setProperty("specLabel", QStringLiteral("Line / Fill swatch pair"));
    m_line->setProperty("specMember", QStringLiteral("Line"));
    m_fill->setPaint(Paint::solid(QColor(0x3f, 0x8e, 0xf0)));
    m_line->setPaint(Paint::solid(QColor(0x1b, 0x20, 0x26)));

    m_link = tinyButton(QStringLiteral("act-link"), QStringLiteral("Link"), true, this);
    auto *swap = tinyButton(QStringLiteral("act-swap"), QStringLiteral("Swap"), false, this);
    auto *none = tinyButton(QStringLiteral("act-none"), QStringLiteral("None"), false, this);

    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(tk("sp-1"));
    // The two swatches overlap, so they sit in a fixed-size holder of their own
    // rather than in the layout.
    auto *holder = new QWidget(this);
    holder->setFixedSize(side + 14, side + 12);
    m_fill->setParent(holder);
    m_line->setParent(holder);
    l->addWidget(holder);
    l->addStretch();
    l->addWidget(m_link);
    l->addWidget(swap);
    l->addWidget(none);

    m_fill->move(0, 0);
    m_line->move(14, 12);
    relayout();

    connect(m_fill, &QAbstractButton::clicked, this, [this] { setFillActive(true); });
    connect(m_line, &QAbstractButton::clicked, this, [this] { setFillActive(false); });
    connect(swap, &QAbstractButton::clicked, this, &SwatchPair::swapRequested);
    connect(none, &QAbstractButton::clicked, this, &SwatchPair::noneRequested);
}

void SwatchPair::setFillActive(bool on)
{
    if (m_fillFront == on)
        return;
    m_fillFront = on;
    relayout();
    Q_EMIT activeChanged(m_fillFront);
}

bool SwatchPair::linked() const
{
    return m_link && m_link->isChecked();
}

void SwatchPair::setPaints(const Paint &fill, const Paint &line, const QImage &fillPreview,
                           const QImage &linePreview)
{
    m_fill->setPaint(fill, fillPreview);
    m_line->setPaint(line, linePreview);
}

Paint SwatchPair::activePaint() const
{
    return m_fillFront ? m_fill->paint() : m_line->paint();
}

void SwatchPair::relayout()
{
    (m_fillFront ? m_fill : m_line)->raise();
    m_fill->setChecked(m_fillFront);
    m_line->setChecked(!m_fillFront);
}

// ---------------------------------------------------- the Colour panel's ---

/** A labelled slider with a numeric field, used by the three slider models and
 *  by Tinting. Not a QObject of its own: the callback is a plain function, the
 *  way CanvasView hands its readouts back to the window. */
class SliderRow : public QWidget
{
public:
    SliderRow(const QString &label, int lo, int hi, QWidget *parent)
        : QWidget(parent)
    {
        auto *l = new QHBoxLayout(this);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(tk("sp-2"));
        auto *name = new QLabel(label, this);
        name->setObjectName(QStringLiteral("ctlLabel"));
        name->setFixedWidth(16);
        m_slider = new QSlider(Qt::Horizontal, this);
        m_slider->setRange(lo, hi);
        m_spin = new QSpinBox(this);
        m_spin->setRange(lo, hi);
        m_spin->setFixedWidth(52);
        m_spin->setFixedHeight(tk("ctl-h"));
        m_spin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        l->addWidget(name);
        l->addWidget(m_slider, 1);
        l->addWidget(m_spin);

        connect(m_slider, &QSlider::valueChanged, m_spin, [this](int v) {
            if (m_syncing)
                return;
            m_syncing = true;
            m_spin->setValue(v);
            m_syncing = false;
            if (onValue)
                onValue(v);
        });
        connect(m_spin, &QSpinBox::valueChanged, m_slider, [this](int v) {
            if (m_syncing)
                return;
            m_syncing = true;
            m_slider->setValue(v);
            m_syncing = false;
            if (onValue)
                onValue(v);
        });
    }

    int value() const { return m_slider->value(); }

    /** Show a value without calling back. */
    void setValueQuietly(int v)
    {
        m_syncing = true;
        m_slider->setValue(v);
        m_spin->setValue(v);
        m_syncing = false;
    }

    std::function<void(int)> onValue;

private:
    QSlider *m_slider = nullptr;
    QSpinBox *m_spin = nullptr;
    bool m_syncing = false;
};

/** The HSL colour wheel: a hue ring around a hue/white/black triangle.
 *
 *  The triangle is the part worth explaining. Its three corners are the pure
 *  hue, white and black, and a point inside is read as barycentric weights of
 *  the three — so lightness is w(white) + ½·w(hue) and saturation is what is
 *  left after taking the lightness out. That is one expression rather than a
 *  special case per corner, and it is why the corners come out exactly white,
 *  exactly black and exactly the hue. */
class ColourWheel : public QWidget
{
public:
    explicit ColourWheel(QWidget *parent)
        : QWidget(parent)
    {
        // The Colour panel's default height is 196px (§10.1), and the tab
        // strip, the header and the controls above take most of it — so the
        // wheel's minimum is what fits there, not what looks generous. It
        // grows with the panel when the splitter is dragged.
        setMinimumSize(104, 104);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
    }

    void setColour(const QColor &c)
    {
        qreal h = c.hslHueF();
        if (h < 0)
            h = m_h; // a grey has no hue of its own; keep the one on show
        m_h = h;
        m_s = c.hslSaturationF();
        m_l = c.lightnessF();
        m_triangle = QImage();
        update();
    }

    QColor colour() const { return QColor::fromHslF(m_h, m_s, m_l); }

    std::function<void(QColor)> onPicked;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c = centre();
        const qreal outer = radius();
        const qreal inner = outer - ringWidth();

        // The ring. A conical gradient round the full turn, clipped to the
        // annulus, is one draw call instead of 360 wedges.
        QConicalGradient ring(c, 0);
        for (int i = 0; i <= 12; ++i)
            ring.setColorAt(i / 12.0, QColor::fromHslF(i / 12.0, 1.0, 0.5));
        QPainterPath annulus;
        annulus.addEllipse(c, outer, outer);
        QPainterPath hole;
        hole.addEllipse(c, inner, inner);
        p.setPen(Qt::NoPen);
        p.setBrush(ring);
        p.drawPath(annulus.subtracted(hole));

        // The triangle, rendered once per hue into an image.
        if (m_triangle.isNull())
            buildTriangle();
        p.drawImage(rect().topLeft(), m_triangle);

        // Markers: the hue on the ring, the colour in the triangle.
        const qreal mid = (outer + inner) / 2;
        const QPointF hueAt = c + QPointF(mid * std::cos(angle(m_h)), -mid * std::sin(angle(m_h)));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(hueAt, 4, 4);
        p.setPen(QPen(Qt::black, 1));
        p.drawEllipse(hueAt, 5.5, 5.5);

        const QPointF at = trianglePoint(m_s, m_l);
        p.setPen(QPen(m_l > 0.5 ? Qt::black : Qt::white, 2));
        p.drawEllipse(at, 4, 4);
    }

    void mousePressEvent(QMouseEvent *e) override { handle(e->position()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            handle(e->position());
    }
    void resizeEvent(QResizeEvent *) override { m_triangle = QImage(); }

private:
    QPointF centre() const { return QPointF(width() / 2.0, height() / 2.0); }
    qreal radius() const { return qMin(width(), height()) / 2.0 - 2; }
    qreal ringWidth() const { return qMax(10.0, radius() * 0.18); }
    static qreal angle(qreal hue) { return hue * 2 * M_PI; }

    /** The triangle's three corners: hue, white, black. */
    void corners(QPointF *v0, QPointF *v1, QPointF *v2) const
    {
        const QPointF c = centre();
        const qreal r = radius() - ringWidth() - 4;
        const auto at = [&](qreal turns) {
            const qreal a = angle(m_h) + turns * 2 * M_PI;
            return c + QPointF(r * std::cos(a), -r * std::sin(a));
        };
        *v0 = at(0);
        *v1 = at(1.0 / 3.0);
        *v2 = at(2.0 / 3.0);
    }

    /** Barycentric weights of @a p in the triangle. */
    bool weights(QPointF p, qreal *w0, qreal *w1, qreal *w2) const
    {
        QPointF a, b, c;
        corners(&a, &b, &c);
        const qreal det = (b.x() - a.x()) * (c.y() - a.y()) - (c.x() - a.x()) * (b.y() - a.y());
        if (qFuzzyIsNull(det))
            return false;
        const qreal l1 = ((p.x() - a.x()) * (c.y() - a.y()) - (c.x() - a.x()) * (p.y() - a.y()))
                / det;
        const qreal l2 = ((b.x() - a.x()) * (p.y() - a.y()) - (p.x() - a.x()) * (b.y() - a.y()))
                / det;
        *w1 = l1;
        *w2 = l2;
        *w0 = 1 - l1 - l2;
        return true;
    }

    /** Where a saturation and lightness sit inside the triangle. */
    QPointF trianglePoint(qreal s, qreal l) const
    {
        QPointF a, b, c;
        corners(&a, &b, &c);
        // Invert the reading below: lightness and saturation back to weights.
        const qreal chroma = s * (1 - qAbs(2 * l - 1));
        const qreal w0 = qBound(0.0, chroma, 1.0);
        const qreal w1 = qBound(0.0, l - w0 / 2, 1.0);
        const qreal w2 = qBound(0.0, 1 - w0 - w1, 1.0);
        return a * w0 + b * w1 + c * w2;
    }

    static QColor fromWeights(qreal h, qreal w0, qreal w1, qreal w2)
    {
        const qreal l = qBound(0.0, w1 + w0 / 2, 1.0);
        const qreal denom = 1 - qAbs(2 * l - 1);
        const qreal s = denom > 1e-6 ? qBound(0.0, w0 / denom, 1.0) : 0.0;
        Q_UNUSED(w2);
        return QColor::fromHslF(h, s, l);
    }

    void buildTriangle()
    {
        m_triangle = QImage(size(), QImage::Format_ARGB32_Premultiplied);
        m_triangle.fill(Qt::transparent);
        QPointF a, b, c;
        corners(&a, &b, &c);
        const QRect box = QPolygonF({a, b, c}).boundingRect().toAlignedRect().intersected(rect());
        for (int y = box.top(); y <= box.bottom(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(m_triangle.scanLine(y));
            for (int x = box.left(); x <= box.right(); ++x) {
                qreal w0 = 0, w1 = 0, w2 = 0;
                if (!weights(QPointF(x + 0.5, y + 0.5), &w0, &w1, &w2))
                    continue;
                if (w0 < 0 || w1 < 0 || w2 < 0)
                    continue;
                line[x] = fromWeights(m_h, w0, w1, w2).rgb();
            }
        }
    }

    void handle(QPointF pos)
    {
        const QPointF c = centre();
        const qreal d = std::hypot(pos.x() - c.x(), pos.y() - c.y());
        const qreal outer = radius();
        const qreal inner = outer - ringWidth();
        if (d >= inner - 1 && d <= outer + 2) {
            qreal a = std::atan2(-(pos.y() - c.y()), pos.x() - c.x());
            if (a < 0)
                a += 2 * M_PI;
            m_h = a / (2 * M_PI);
            m_triangle = QImage();
        } else {
            qreal w0 = 0, w1 = 0, w2 = 0;
            if (!weights(pos, &w0, &w1, &w2))
                return;
            // Clamp onto the triangle rather than ignoring the drag: letting the
            // pointer leave the shape and come back is how a user picks white.
            w0 = qMax(0.0, w0);
            w1 = qMax(0.0, w1);
            w2 = qMax(0.0, w2);
            const qreal sum = w0 + w1 + w2;
            if (sum <= 0)
                return;
            const QColor picked = fromWeights(m_h, w0 / sum, w1 / sum, w2 / sum);
            m_s = picked.hslSaturationF();
            m_l = picked.lightnessF();
        }
        update();
        if (onPicked)
            onPicked(colour());
    }

    qreal m_h = 0.58, m_s = 0.85, m_l = 0.59;
    QImage m_triangle;
};

/** The HSL colour box: a saturation × lightness field beside a hue strip. */
class ColourBox : public QWidget
{
public:
    explicit ColourBox(QWidget *parent)
        : QWidget(parent)
    {
        setMinimumSize(104, 92);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
    }

    void setColour(const QColor &c)
    {
        qreal h = c.hslHueF();
        if (h < 0)
            h = m_h;
        if (!qFuzzyCompare(h + 1, m_h + 1))
            m_field = QImage();
        m_h = h;
        m_s = c.hslSaturationF();
        m_l = c.lightnessF();
        update();
    }

    QColor colour() const { return QColor::fromHslF(m_h, m_s, m_l); }

    std::function<void(QColor)> onPicked;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        if (m_field.isNull() || m_field.size() != fieldRect().size())
            buildField();
        p.drawImage(fieldRect().topLeft(), m_field);
        p.setPen(Tokens::colour(QStringLiteral("border-strong")));
        p.setBrush(Qt::NoBrush);
        p.drawRect(fieldRect().adjusted(0, 0, -1, -1));

        // The hue strip.
        const QRect strip = stripRect();
        for (int y = 0; y < strip.height(); ++y) {
            p.setPen(QColor::fromHslF(qreal(y) / qMax(1, strip.height() - 1), 1.0, 0.5));
            p.drawLine(strip.left(), strip.top() + y, strip.right(), strip.top() + y);
        }
        p.setPen(Tokens::colour(QStringLiteral("border-strong")));
        p.drawRect(strip.adjusted(0, 0, -1, -1));

        const QRect f = fieldRect();
        const QPoint at(f.left() + int(m_s * (f.width() - 1)),
                        f.top() + int((1 - m_l) * (f.height() - 1)));
        p.setPen(QPen(m_l > 0.5 ? Qt::black : Qt::white, 2));
        p.drawEllipse(at, 4, 4);
        const int hy = strip.top() + int(m_h * (strip.height() - 1));
        p.setPen(QPen(Qt::white, 2));
        p.drawLine(strip.left(), hy, strip.right(), hy);
    }

    void mousePressEvent(QMouseEvent *e) override { handle(e->position().toPoint()); }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            handle(e->position().toPoint());
    }
    void resizeEvent(QResizeEvent *) override { m_field = QImage(); }

private:
    QRect stripRect() const { return QRect(width() - 18, 0, 18, height()); }
    QRect fieldRect() const { return QRect(0, 0, qMax(1, width() - 24), qMax(1, height())); }

    void buildField()
    {
        const QRect f = fieldRect();
        m_field = QImage(f.size(), QImage::Format_RGB32);
        for (int y = 0; y < f.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(m_field.scanLine(y));
            const qreal l = 1 - qreal(y) / qMax(1, f.height() - 1);
            for (int x = 0; x < f.width(); ++x) {
                const qreal s = qreal(x) / qMax(1, f.width() - 1);
                line[x] = QColor::fromHslF(m_h, s, l).rgb();
            }
        }
    }

    void handle(QPoint pos)
    {
        if (stripRect().adjusted(-3, 0, 0, 0).contains(pos)) {
            const QRect s = stripRect();
            m_h = qBound(0.0, qreal(pos.y() - s.top()) / qMax(1, s.height() - 1), 1.0);
            m_field = QImage();
        } else {
            const QRect f = fieldRect();
            m_s = qBound(0.0, qreal(pos.x() - f.left()) / qMax(1, f.width() - 1), 1.0);
            m_l = 1 - qBound(0.0, qreal(pos.y() - f.top()) / qMax(1, f.height() - 1), 1.0);
        }
        update();
        if (onPicked)
            onPicked(colour());
    }

    qreal m_h = 0.58, m_s = 0.85, m_l = 0.59;
    QImage m_field;
};

// ------------------------------------------------------------ ColourBody ---

namespace {

struct ModelName
{
    ColourBody::Model model;
    const char *name;
};

const ModelName g_models[] = {{ColourBody::Model::Wheel, "HSL Colour Wheel"},
                              {ColourBody::Model::Box, "HSL Colour Box"},
                              {ColourBody::Model::HslSliders, "HSL Sliders"},
                              {ColourBody::Model::RgbSliders, "RGB Sliders"},
                              {ColourBody::Model::Hex, "RGB Hex"},
                              {ColourBody::Model::CmykSliders, "CMYK Sliders"},
                              {ColourBody::Model::Tinting, "Tinting"}};

} // namespace

bool ColourBody::modelFromName(const QString &name, Model *out)
{
    for (const ModelName &e : g_models) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.model;
            return true;
        }
    }
    return false;
}

QStringList ColourBody::modelNames()
{
    QStringList out;
    for (const ModelName &e : g_models)
        out << QLatin1String(e.name);
    return out;
}

ColourBody::ColourBody(QWidget *parent)
    : QWidget(parent)
{
    setProperty("specLabel", QStringLiteral("Model body"));
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    m_stack = new QStackedWidget(this);
    l->addWidget(m_stack);

    m_wheel = new ColourWheel(m_stack);
    m_wheel->onPicked = [this](QColor c) { emitColour(c); };
    m_stack->addWidget(m_wheel);

    m_box = new ColourBox(m_stack);
    m_box->onPicked = [this](QColor c) { emitColour(c); };
    m_stack->addWidget(m_box);

    const auto sliderPage = [this](const QStringList &labels, const QVector<int> &highs,
                                   QVector<SliderRow *> *into) {
        auto *page = new QWidget(m_stack);
        auto *pl = new QVBoxLayout(page);
        pl->setContentsMargins(0, 0, 0, 0);
        pl->setSpacing(tk("sp-1"));
        for (int i = 0; i < labels.size(); ++i) {
            auto *row = new SliderRow(labels.at(i), 0, highs.at(i), page);
            into->push_back(row);
            pl->addWidget(row);
        }
        pl->addStretch();
        m_stack->addWidget(page);
        return page;
    };

    sliderPage({QStringLiteral("H"), QStringLiteral("S"), QStringLiteral("L")}, {359, 100, 100},
               &m_hsl);
    sliderPage({QStringLiteral("R"), QStringLiteral("G"), QStringLiteral("B")}, {255, 255, 255},
               &m_rgb);

    auto *hexPage = new QWidget(m_stack);
    {
        auto *hl = new QHBoxLayout(hexPage);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(tk("sp-2"));
        auto *name = new QLabel(QStringLiteral("Hex"), hexPage);
        name->setObjectName(QStringLiteral("ctlLabel"));
        m_hex = new QLineEdit(hexPage);
        m_hex->setObjectName(QStringLiteral("field"));
        m_hex->setFixedHeight(tk("ctl-h"));
        m_hex->setInputMask(QStringLiteral("\\#HHHHHH"));
        hl->addWidget(name);
        hl->addWidget(m_hex, 1);
        hl->addStretch();
        connect(m_hex, &QLineEdit::textEdited, this, [this](const QString &text) {
            // Only a complete #RRGGBB. Qt reads the half-typed "#225" as a
            // valid three-digit colour, which would apply #222255 on the way
            // past and leave it in the history.
            const QString t = text.trimmed();
            const QColor c(t);
            if (t.size() == 7 && c.isValid())
                emitColour(c);
        });
        m_stack->addWidget(hexPage);
    }

    sliderPage({QStringLiteral("C"), QStringLiteral("M"), QStringLiteral("Y"),
                QStringLiteral("K")},
               {100, 100, 100, 100}, &m_cmyk);

    auto *tintPage = new QWidget(m_stack);
    {
        auto *tl = new QVBoxLayout(tintPage);
        tl->setContentsMargins(0, 0, 0, 0);
        tl->setSpacing(tk("sp-1"));
        auto *note = new QLabel(QStringLiteral("Shade ← → Tint"), tintPage);
        note->setObjectName(QStringLiteral("ctlLabel"));
        m_tint = new SliderRow(QStringLiteral("%"), -100, 100, tintPage);
        // Tinting works off the colour the panel had when the model was chosen,
        // so dragging back to 0 returns exactly that colour instead of drifting.
        m_tint->onValue = [this](int v) {
            const QColor base = m_tintBase;
            QColor out = base;
            if (v > 0)
                out = base.lighter(100 + v);
            else if (v < 0)
                out = base.darker(100 - v);
            emitColour(out);
        };
        tl->addWidget(note);
        tl->addWidget(m_tint);
        tl->addStretch();
        m_stack->addWidget(tintPage);
    }

    const auto wire = [this](QVector<SliderRow *> &rows, std::function<QColor()> read) {
        for (SliderRow *row : rows)
            row->onValue = [this, read](int) { emitColour(read()); };
    };
    wire(m_hsl, [this] {
        return QColor::fromHsl(m_hsl.at(0)->value(), qRound(m_hsl.at(1)->value() * 2.55),
                               qRound(m_hsl.at(2)->value() * 2.55));
    });
    wire(m_rgb, [this] {
        return QColor(m_rgb.at(0)->value(), m_rgb.at(1)->value(), m_rgb.at(2)->value());
    });
    wire(m_cmyk, [this] {
        return QColor::fromCmyk(qRound(m_cmyk.at(0)->value() * 2.55),
                                qRound(m_cmyk.at(1)->value() * 2.55),
                                qRound(m_cmyk.at(2)->value() * 2.55),
                                qRound(m_cmyk.at(3)->value() * 2.55));
    });

    syncControls();
}

void ColourBody::setModel(Model m)
{
    m_model = m;
    m_stack->setCurrentIndex(int(m));
    if (m == Model::Tinting) {
        m_tintBase = m_colour;
        m_tint->setValueQuietly(0);
    }
}

QWidget *ColourBody::modelWidget() const
{
    return m_stack->currentWidget();
}

void ColourBody::setColour(const QColor &c)
{
    if (!c.isValid())
        return;
    m_colour = c;
    if (m_model != Model::Tinting)
        m_tintBase = c;
    syncControls();
}

void ColourBody::emitColour(const QColor &c)
{
    if (m_syncing || !c.isValid())
        return;
    m_colour = c;
    syncControls();
    Q_EMIT colourPicked(c);
}

void ColourBody::syncControls()
{
    m_syncing = true;
    m_wheel->setColour(m_colour);
    m_box->setColour(m_colour);
    m_hsl.at(0)->setValueQuietly(qMax(0, m_colour.hslHue()));
    m_hsl.at(1)->setValueQuietly(qRound(m_colour.hslSaturationF() * 100));
    m_hsl.at(2)->setValueQuietly(qRound(m_colour.lightnessF() * 100));
    m_rgb.at(0)->setValueQuietly(m_colour.red());
    m_rgb.at(1)->setValueQuietly(m_colour.green());
    m_rgb.at(2)->setValueQuietly(m_colour.blue());
    const QColor cmyk = m_colour.toCmyk();
    m_cmyk.at(0)->setValueQuietly(qRound(cmyk.cyanF() * 100));
    m_cmyk.at(1)->setValueQuietly(qRound(cmyk.magentaF() * 100));
    m_cmyk.at(2)->setValueQuietly(qRound(cmyk.yellowF() * 100));
    m_cmyk.at(3)->setValueQuietly(qRound(cmyk.blackF() * 100));
    // Never while it has focus: with an input mask, setText moves the cursor
    // back to the start and the next keystroke lands in the wrong digit.
    if (!m_hex->hasFocus()
        && m_hex->text().compare(m_colour.name(QColor::HexRgb), Qt::CaseInsensitive) != 0)
        m_hex->setText(m_colour.name(QColor::HexRgb));
    m_syncing = false;
}

// -------------------------------------------------------------- PaintGrid ---

PaintGrid::PaintGrid(int cell, QWidget *parent)
    : QWidget(parent)
    , m_cell(cell)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
}

void PaintGrid::setPaints(const QVector<Paint> &paints, const QVector<QImage> &previews)
{
    m_paints = paints;
    m_previews = previews;
    m_hover = -1;
    updateGeometry();
    update();
}

int PaintGrid::columns() const
{
    return qMax(1, width() / m_cell);
}

int PaintGrid::indexAt(QPoint pos) const
{
    if (pos.x() < 0 || pos.y() < 0)
        return -1;
    const int col = pos.x() / m_cell;
    const int rowIndex = pos.y() / m_cell;
    if (col >= columns())
        return -1;
    const int i = rowIndex * columns() + col;
    return i < m_paints.size() ? i : -1;
}

QSize PaintGrid::sizeHint() const
{
    const int cols = qMax(1, (width() > 0 ? width() : 240) / m_cell);
    const int rows = (m_paints.size() + cols - 1) / qMax(1, cols);
    return QSize(m_cell * cols, qMax(m_cell, rows * m_cell));
}

void PaintGrid::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const int cols = columns();
    for (int i = 0; i < m_paints.size(); ++i) {
        const QRect cell((i % cols) * m_cell, (i / cols) * m_cell, m_cell, m_cell);
        paintPaintInto(&p, cell.adjusted(1, 1, -1, -1), m_paints.at(i),
                       m_previews.value(i));
        p.setBrush(Qt::NoBrush);
        p.setPen(Tokens::colour(i == m_hover ? QStringLiteral("accent")
                                             : QStringLiteral("border")));
        p.drawRect(cell.adjusted(0, 0, -1, -1));
    }
}

void PaintGrid::mousePressEvent(QMouseEvent *e)
{
    const int i = indexAt(e->position().toPoint());
    if (i >= 0)
        pick(i);
}

bool PaintGrid::event(QEvent *e)
{
    if (e->type() == QEvent::MouseMove) {
        const int i = indexAt(static_cast<QMouseEvent *>(e)->position().toPoint());
        if (i != m_hover) {
            m_hover = i;
            update();
        }
    } else if (e->type() == QEvent::Leave) {
        m_hover = -1;
        update();
    } else if (e->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(e);
        const int i = indexAt(help->pos());
        if (i >= 0) {
            const Paint &paint = m_paints.at(i);
            QString what = paint.colour.name(QColor::HexRgb);
            if (paint.isGradient())
                what = QStringLiteral("%1 gradient").arg(Doc::paintKindName(paint.kind));
            else if (paint.isPattern())
                what = paint.pat.name;
            else if (paint.isBitmap())
                what = paint.bmp.name;
            else if (paint.isPlasma())
                what = paint.plas.name;
            QToolTip::showText(help->globalPos(), what, this);
            return true;
        }
    }
    return QWidget::event(e);
}

void PaintGrid::pick(int index)
{
    if (index < 0 || index >= m_paints.size())
        return;
    // Copied onto this frame before it goes out, not passed straight out of
    // m_paints. A handler is allowed to repopulate this grid — the Document
    // Palette lists the colours the drawing uses, so applying one refills the
    // cells — and the reference a direct connection hands the handler would
    // then point into storage that had just been freed underneath it. The
    // copy outlives every handler, because pick() returns after they do.
    const Doc::Paint chosen = m_paints.at(index);
    Q_EMIT picked(chosen);
}

// --------------------------------------------------------------- Palettes ---

namespace Palettes {

QVector<QColor> documentColours(const Doc::Document &d)
{
    QVector<QColor> out;
    const auto note = [&out](const Paint &p) {
        if (p.kind == Paint::None)
            return;
        const auto add = [&out](const QColor &c) {
            for (const QColor &seen : out) {
                if (seen.rgb() == c.rgb())
                    return;
            }
            out.push_back(c);
        };
        if (p.isGradient()) {
            for (const Doc::Stop &s : p.stops)
                add(s.colour);
        } else {
            add(p.colour);
        }
    };
    std::function<void(const Doc::Node &)> walk = [&](const Doc::Node &n) {
        if (n.type == Doc::NodeType::Group) {
            for (const Doc::Node &c : n.children)
                walk(c);
            return;
        }
        note(n.fill);
        note(n.stroke.paint);
    };
    if (const Doc::Page *page = d.page()) {
        for (const Doc::Layer &l : page->layers) {
            for (const Doc::Node &n : l.children)
                walk(n);
        }
    }
    return out;
}

QStringList names()
{
    return {QStringLiteral("Document Palette"), QStringLiteral("Standard RGB"),
            QStringLiteral("Standard CMYK"),    QStringLiteral("Greys"),
            QStringLiteral("Themed — Warm"),    QStringLiteral("Themed — Cool")};
}

namespace {

QVector<Paint> ramp(const QVector<QColor> &hues, const QVector<qreal> &lightnesses)
{
    QVector<Paint> out;
    for (qreal l : lightnesses) {
        for (const QColor &h : hues) {
            QColor c = QColor::fromHslF(qMax(0.0, h.hslHueF()), h.hslSaturationF(), l);
            out.push_back(Paint::solid(c));
        }
    }
    return out;
}

} // namespace

QVector<Paint> paints(const QString &name, const QVector<QColor> &document)
{
    if (name == QLatin1String("Document Palette")) {
        QVector<Paint> out;
        for (const QColor &c : document)
            out.push_back(Paint::solid(c));
        return out;
    }
    if (name == QLatin1String("Greys")) {
        QVector<Paint> out;
        for (int i = 0; i <= 10; ++i) {
            const int v = qRound(255.0 * i / 10.0);
            out.push_back(Paint::solid(QColor(v, v, v)));
        }
        return out;
    }

    // Twelve hues at five lightnesses, which is a palette a user can actually
    // find a colour in — unlike 216 web-safe cells.
    QVector<QColor> hues;
    const int steps = 12;
    for (int i = 0; i < steps; ++i)
        hues.push_back(QColor::fromHslF(qreal(i) / steps, 0.72, 0.5));

    if (name == QStringLiteral("Themed — Warm")) {
        QVector<QColor> warm;
        for (const QColor &c : hues) {
            const qreal h = c.hslHueF();
            if (h < 0.12 || h > 0.88)
                warm.push_back(c);
        }
        for (int i = 1; i < 5; ++i)
            warm.push_back(QColor::fromHslF(0.08, 0.5, 0.2 + 0.15 * i));
        return ramp(warm, {0.28, 0.44, 0.6, 0.78});
    }
    if (name == QStringLiteral("Themed — Cool")) {
        QVector<QColor> cool;
        for (const QColor &c : hues) {
            const qreal h = c.hslHueF();
            if (h > 0.4 && h < 0.78)
                cool.push_back(c);
        }
        return ramp(cool, {0.28, 0.44, 0.6, 0.78});
    }
    if (name == QLatin1String("Standard CMYK")) {
        // Built from the four process inks rather than from RGB hues, so the
        // palette is actually different from the one above and not a relabel.
        QVector<Paint> out;
        const QVector<QColor> inks = {QColor::fromCmykF(1, 0, 0, 0), QColor::fromCmykF(0, 1, 0, 0),
                                      QColor::fromCmykF(0, 0, 1, 0),
                                      QColor::fromCmykF(0, 0, 0, 1)};
        for (int tint = 4; tint >= 1; --tint) {
            for (const QColor &ink : inks) {
                const QColor c = QColor::fromCmykF(ink.cyanF() * tint / 4.0,
                                                   ink.magentaF() * tint / 4.0,
                                                   ink.yellowF() * tint / 4.0,
                                                   ink.blackF() * tint / 4.0);
                out.push_back(Paint::solid(c));
            }
        }
        for (int i = 0; i < 4; ++i) {
            const qreal v = i / 3.0;
            out.push_back(Paint::solid(QColor::fromCmykF(v, v * 0.8, v * 0.6, v * 0.2)));
        }
        return out;
    }
    return ramp(hues, {0.22, 0.38, 0.52, 0.68, 0.84});
}

QVector<Paint> automaticGradients(const QColor &base)
{
    const QColor other = base.lighter(185);
    return {Paint::gradient(Paint::Linear, base, other),
            Paint::gradient(Paint::Radial, base, other),
            Paint::gradient(Paint::Elliptical, base, other),
            Paint::gradient(Paint::Conical, base, other)};
}

QVector<Paint> gradientShapes(const QColor &base)
{
    const QColor other = base.lighter(185);
    return {Paint::gradient(Paint::Square, base, other),
            Paint::gradient(Paint::ThreeColour, base, other),
            Paint::gradient(Paint::FourColour, base, other),
            Paint::gradient(Paint::Mesh, base, other)};
}

QVector<Paint> transparencyRamps()
{
    // The cells are previews: the colour shown is a neutral, because what the
    // user is choosing is the alpha ramp, which the panel then applies over
    // whatever colour the object already has.
    const QColor neutral(0x5b, 0x6b, 0x7a);
    QVector<Paint> out;
    const struct
    {
        Paint::Kind kind;
        qreal a0;
        qreal a1;
    } table[] = {{Paint::Linear, 1.0, 0.0}, {Paint::Linear, 0.0, 1.0},
                 {Paint::Linear, 1.0, 0.5}, {Paint::Radial, 1.0, 0.0},
                 {Paint::Radial, 0.0, 1.0}, {Paint::Elliptical, 1.0, 0.0},
                 {Paint::Conical, 1.0, 0.0}, {Paint::Linear, 0.5, 0.0}};
    for (const auto &e : table) {
        Paint p = Paint::gradient(e.kind, neutral, neutral);
        p.stops = {Stop{0.0, neutral, e.a0}, Stop{1.0, neutral, e.a1}};
        out.push_back(p);
    }
    return out;
}

} // namespace Palettes
