#include "Composite.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>

using Doc::BlendMode;

namespace Composite {

namespace {

/** One RGB colour, unpremultiplied, each channel 0–1. The blend formulas are
 *  written in that space because that is the space they are specified in;
 *  everything here converts in and out at the edges. */
struct Rgb
{
    qreal r = 0, g = 0, b = 0;
};

qreal lum(const Rgb &c)
{
    return 0.3 * c.r + 0.59 * c.g + 0.11 * c.b;
}

/** The spec's ClipColor: pull a colour whose channels have left 0–1 back
 *  inside it *without* moving its luminosity, which is the whole point —
 *  SetLum is allowed to produce out-of-range channels and this is what makes
 *  the result still mean what SetLum said. */
Rgb clipColour(Rgb c)
{
    const qreal l = lum(c);
    const qreal n = std::min({c.r, c.g, c.b});
    const qreal x = std::max({c.r, c.g, c.b});
    if (n < 0 && l - n > 1e-12) {
        const qreal k = l / (l - n);
        c.r = l + (c.r - l) * k;
        c.g = l + (c.g - l) * k;
        c.b = l + (c.b - l) * k;
    }
    if (x > 1 && x - l > 1e-12) {
        const qreal k = (1 - l) / (x - l);
        c.r = l + (c.r - l) * k;
        c.g = l + (c.g - l) * k;
        c.b = l + (c.b - l) * k;
    }
    return c;
}

Rgb setLum(Rgb c, qreal l)
{
    const qreal d = l - lum(c);
    c.r += d;
    c.g += d;
    c.b += d;
    return clipColour(c);
}

qreal sat(const Rgb &c)
{
    return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b});
}

/** The spec's SetSat, written over pointers so the min/mid/max channels are
 *  identified once rather than by a six-way branch on which is which. */
Rgb setSat(Rgb c, qreal s)
{
    qreal *lo = &c.r;
    qreal *mid = &c.g;
    qreal *hi = &c.b;
    if (*lo > *mid)
        std::swap(lo, mid);
    if (*mid > *hi)
        std::swap(mid, hi);
    if (*lo > *mid)
        std::swap(lo, mid);
    if (*hi > *lo) {
        *mid = (*mid - *lo) * s / (*hi - *lo);
        *hi = s;
    } else {
        *mid = 0;
        *hi = 0;
    }
    *lo = 0;
    return c;
}

qreal multiply(qreal b, qreal s)
{
    return b * s;
}

qreal screen(qreal b, qreal s)
{
    return b + s - b * s;
}

qreal hardLight(qreal b, qreal s)
{
    return s <= 0.5 ? multiply(b, 2 * s) : screen(b, 2 * s - 1);
}

qreal colourDodge(qreal b, qreal s)
{
    if (b <= 0)
        return 0;
    if (s >= 1)
        return 1;
    return qMin(1.0, b / (1 - s));
}

qreal colourBurn(qreal b, qreal s)
{
    if (b >= 1)
        return 1;
    if (s <= 0)
        return 0;
    return 1 - qMin(1.0, (1 - b) / s);
}

qreal softLight(qreal b, qreal s)
{
    if (s <= 0.5)
        return b - (1 - 2 * s) * b * (1 - b);
    const qreal d = b <= 0.25 ? ((16 * b - 12) * b + 4) * b : std::sqrt(b);
    return b + (2 * s - 1) * (d - b);
}

/** B(Cb, Cs) for the eleven separable modes, one channel at a time. */
qreal separable(BlendMode m, qreal b, qreal s)
{
    switch (m) {
    case BlendMode::Normal:
        return s;
    case BlendMode::Multiply:
        return multiply(b, s);
    case BlendMode::Screen:
        return screen(b, s);
    case BlendMode::Overlay:
        // Hard Light with the two colours exchanged — the spec's own definition,
        // and the reason it is not written out a second time.
        return hardLight(s, b);
    case BlendMode::Darken:
        return qMin(b, s);
    case BlendMode::Lighten:
        return qMax(b, s);
    case BlendMode::ColourDodge:
        return colourDodge(b, s);
    case BlendMode::ColourBurn:
        return colourBurn(b, s);
    case BlendMode::HardLight:
        return hardLight(b, s);
    case BlendMode::SoftLight:
        return softLight(b, s);
    case BlendMode::Difference:
        return qAbs(b - s);
    case BlendMode::Exclusion:
        return b + s - 2 * b * s;
    default:
        break;
    }
    return s;
}

/** B(Cb, Cs) for the four that read all three channels at once. */
Rgb nonSeparable(BlendMode m, const Rgb &b, const Rgb &s)
{
    switch (m) {
    case BlendMode::Hue:
        return setLum(setSat(s, sat(b)), lum(b));
    case BlendMode::Saturation:
        return setLum(setSat(b, sat(s)), lum(b));
    case BlendMode::Colour:
        return setLum(s, lum(b));
    case BlendMode::Luminosity:
        return setLum(b, lum(s));
    default:
        break;
    }
    return s;
}

int toByte(qreal v)
{
    return qBound(0, int(std::lround(v * 255.0)), 255);
}

} // namespace

QRgb blendPixel(QRgb backdrop, QRgb source, BlendMode mode)
{
    const qreal as = qAlpha(source) / 255.0;
    const qreal ab = qAlpha(backdrop) / 255.0;
    // Nothing to put down, or nothing to put it on. The second case is not an
    // optimisation: B(Cb, Cs) has no second operand when there is no backdrop,
    // and unpremultiplying one would divide by zero. Normal needs no early-out
    // of its own — B returns Cs, the mix below collapses to Cs, and what comes
    // out is source-over to the byte.
    if (as <= 0)
        return backdrop;
    if (ab <= 0)
        return source;

    // Both arrive premultiplied; the formulas want them not to be.
    const Rgb cs{qRed(source) / 255.0 / as, qGreen(source) / 255.0 / as,
                 qBlue(source) / 255.0 / as};
    const Rgb cb{qRed(backdrop) / 255.0 / ab, qGreen(backdrop) / 255.0 / ab,
                 qBlue(backdrop) / 255.0 / ab};

    Rgb blended;
    if (Doc::blendModeSeparable(mode)) {
        blended.r = separable(mode, cb.r, cs.r);
        blended.g = separable(mode, cb.g, cs.g);
        blended.b = separable(mode, cb.b, cs.b);
    } else {
        blended = nonSeparable(mode, cb, cs);
    }

    // The source colour the compositing step actually uses is the blend faded
    // back towards the plain source by however much backdrop there is to blend
    // with: Cs' = (1 − ab)·Cs + ab·B(Cb, Cs). Without this, an object over a
    // half-transparent one would blend as if it were over an opaque one.
    const Rgb mixed{(1 - ab) * cs.r + ab * blended.r, (1 - ab) * cs.g + ab * blended.g,
                    (1 - ab) * cs.b + ab * blended.b};

    // And then source-over, straight back into premultiplied bytes.
    const qreal ao = as + ab * (1 - as);
    const qreal keep = ab * (1 - as);
    return qRgba(toByte(as * mixed.r + keep * cb.r), toByte(as * mixed.g + keep * cb.g),
                 toByte(as * mixed.b + keep * cb.b), toByte(ao));
}

bool readable(QPainter *p)
{
    const QPaintDevice *dev = p ? p->device() : nullptr;
    return dev && dev->devType() == QInternal::Image;
}

void blit(QPainter *p, const QPointF &at, const QImage &layer, qreal opacity, BlendMode mode)
{
    // `at` and the layer's size are in the painter's logical coordinates; the
    // device's pixels are those times its ratio. Read, blend and write in
    // device pixels, so nothing is resampled on the way through.
    auto *dest = readable(p) ? static_cast<QImage *>(p->device()) : nullptr;
    // The backdrop is read a scanline at a time as `QRgb`, so the surface has
    // to be one of the two formats that *is* `QRgb` in memory. Two different
    // ways to get this wrong, and both are silent:
    //
    //  · an **unpremultiplied** ARGB32 read as if it were premultiplied washes
    //    out everything with partial alpha;
    //  · `RGBA8888_Premultiplied` is byte-ordered red-green-blue-alpha rather
    //    than a packed `0xAARRGGBB`, so reading it as `QRgb` swaps channels.
    //
    // `RGB32` qualifies because it is `0xffRRGGBB` — opaque, which is a
    // premultiplied pixel with nothing to divide by. Every surface the scene
    // walk composes onto is one of these two by construction; the guard is for
    // anything else that paints a node onto a device of its own.
    const bool composable = dest
            && (dest->format() == QImage::Format_ARGB32_Premultiplied
                || dest->format() == QImage::Format_RGB32);
    if (mode == BlendMode::Normal || !composable || layer.isNull()) {
        p->setOpacity(opacity);
        p->drawImage(at, layer);
        return;
    }

    const qreal dpr = dest->devicePixelRatio() > 0 ? dest->devicePixelRatio() : 1.0;
    const QImage src = layer.format() == QImage::Format_ARGB32_Premultiplied
            ? layer
            : layer.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    const QPoint origin(int(std::lround(at.x() * dpr)), int(std::lround(at.y() * dpr)));
    // Only the part that lands on the device is worth computing. An empty
    // intersection means the layer is entirely off-surface and there is
    // nothing to do — which is also what keeps the loops below in bounds.
    const QRect hit = QRect(origin, src.size()).intersected(dest->rect());
    if (hit.isEmpty())
        return;

    const qreal a = qBound(0.0, opacity, 1.0);
    QImage out(hit.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < hit.height(); ++y) {
        const QRgb *srcRow = reinterpret_cast<const QRgb *>(
                src.constScanLine(hit.y() - origin.y() + y));
        const QRgb *backRow = reinterpret_cast<const QRgb *>(dest->constScanLine(hit.y() + y));
        QRgb *outRow = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < hit.width(); ++x) {
            QRgb s = srcRow[hit.x() - origin.x() + x];
            // The object's own opacity scales a premultiplied pixel whole —
            // every channel including alpha — which is exactly what
            // QPainter::setOpacity does on the Normal path.
            if (a < 1.0)
                s = qRgba(int(qRed(s) * a), int(qGreen(s) * a), int(qBlue(s) * a),
                          int(qAlpha(s) * a));
            outRow[x] = blendPixel(backRow[hit.x() + x], s, mode);
        }
    }

    // Carrying the ratio on the image and drawing at a point, rather than into
    // a rectangle: the rectangle is the same size either way, but this is the
    // form that cannot resample, and it is what `Scene::paintEffects` already
    // does with its own layer.
    out.setDevicePixelRatio(dpr);

    // `Source`, not `SourceOver`: these pixels *are* the answer for this
    // rectangle — the backdrop is already folded into them — so compositing
    // them over the backdrop a second time would count it twice. The painter's
    // own clip still applies, which is what keeps a clipped blend clipped.
    p->save();
    p->setOpacity(1.0);
    p->setCompositionMode(QPainter::CompositionMode_Source);
    p->drawImage(QPointF(hit.x() / dpr, hit.y() / dpr), out);
    p->restore();
}

void mask(QImage &layer, const QBrush &field, const QTransform &into)
{
    if (layer.isNull() || field.style() == Qt::NoBrush)
        return;
    if (layer.format() != QImage::Format_ARGB32_Premultiplied)
        layer = layer.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    // The field is rasterised into a surface the layer's own size and with the
    // layer's own device-pixel ratio, so whatever QPainter does with that ratio
    // it does to both and the two grids cannot drift apart.
    QImage cover(layer.size(), QImage::Format_ARGB32_Premultiplied);
    if (cover.isNull())
        return; // a mask nobody can allocate is better dropped than half-applied
    cover.setDevicePixelRatio(layer.devicePixelRatio());
    cover.fill(Qt::transparent);
    {
        QPainter cp(&cover);
        cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        cp.setWorldTransform(into, false);
        cp.setPen(Qt::NoPen);
        cp.setBrush(field);
        // The whole layer, mapped back into the space the brush is anchored in.
        // Not the object's bounds: the effect stack has already put ink outside
        // them — a shadow, a glow — and that ink is the object's and fades with
        // it (the ordering §13.18 settles).
        const QTransform back = into.inverted();
        cp.drawRect(back.mapRect(QRectF(QPointF(0, 0), QSizeF(layer.size()))));
    }

    for (int y = 0; y < layer.height(); ++y) {
        const QRgb *coverRow = reinterpret_cast<const QRgb *>(cover.constScanLine(y));
        QRgb *row = reinterpret_cast<QRgb *>(layer.scanLine(y));
        for (int x = 0; x < layer.width(); ++x) {
            // `qGray` of a *premultiplied* pixel is already luminance × alpha,
            // which is the coverage wanted — no division and no second pass.
            const int keep = qGray(coverRow[x]);
            if (keep == 255)
                continue;
            const QRgb s = row[x];
            if (keep == 0) {
                row[x] = 0;
                continue;
            }
            // Premultiplied, so every channel scales with the alpha. Rounded
            // rather than truncated: a mask of 255 is identity and a mask of
            // 254 must not cost the pixel a whole level.
            row[x] = qRgba((qRed(s) * keep + 127) / 255, (qGreen(s) * keep + 127) / 255,
                           (qBlue(s) * keep + 127) / 255, (qAlpha(s) * keep + 127) / 255);
        }
    }
}

} // namespace Composite
