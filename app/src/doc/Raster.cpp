#include "Raster.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QQueue>
#include <QtMath>

#include <algorithm>
#include <array>

using namespace Doc;

namespace Raster {

namespace {

// ------------------------------------------------------------ declarations ---

QVector<Decl> buildDecls()
{
    const auto p = [](const char *id, const char *label, qreal min, qreal max, qreal def,
                      qreal step = 1) {
        return Param{QString::fromLatin1(id), QString::fromLatin1(label), min, max, def, step};
    };
    const QString adj = QStringLiteral("Adjustments");
    const QString eff = QStringLiteral("Effects");

    QVector<Decl> out;
    const auto add = [&out](const char *id, const char *label, const QString &group,
                            const QVector<Param> &params) {
        out.push_back({QString::fromLatin1(id), QString::fromLatin1(label), group, params});
    };

    add("brightness", "Brightness", adj, {p("amount", "Amount", -100, 100, 0)});
    add("contrast", "Contrast", adj, {p("amount", "Amount", -100, 100, 0)});
    add("levels", "Levels", adj,
        {p("black", "Black point", 0, 254, 0), p("white", "White point", 1, 255, 255),
         p("gamma", "Gamma", 0.1, 5, 1, 0.05)});
    add("saturation", "Saturation", adj, {p("amount", "Amount", -100, 100, 0)});
    // Vibrance is not Saturation with a different label: it weights each pixel
    // by how unsaturated it already is, which is why it lifts a dull sky
    // without taking an already-saturated red past the gamut.
    add("vibrance", "Vibrance", adj, {p("amount", "Amount", -100, 100, 30)});
    add("hue", "Hue", adj, {p("shift", "Shift", -180, 180, 0)});
    add("temperature", "Temperature", adj, {p("amount", "Amount", -100, 100, 0)});
    add("clarity", "Clarity", adj,
        {p("amount", "Amount", -100, 100, 40), p("radius", "Radius", 1, 64, 16)});
    add("split-tone", "Split Tone", adj,
        {p("shadow", "Shadow hue", 0, 359, 210), p("highlight", "Highlight hue", 0, 359, 40),
         p("strength", "Strength", 0, 100, 40), p("balance", "Balance", -100, 100, 0)});
    add("greyscale", "Greyscale", adj, {p("amount", "Amount", 0, 100, 100)});
    add("sepia", "Sepia", adj, {p("amount", "Amount", 0, 100, 100)});
    add("invert", "Invert", adj, {p("amount", "Amount", 0, 100, 100)});
    add("threshold", "Threshold", adj, {p("level", "Level", 0, 255, 128)});
    add("posterise", "Posterise", adj, {p("levels", "Levels", 2, 32, 6)});

    add("blur", "Blur", eff, {p("radius", "Radius", 0, 64, 6)});
    add("sharpen", "Sharpen", eff,
        {p("amount", "Amount", 0, 200, 60), p("radius", "Radius", 1, 16, 2)});
    add("glow", "Diffuse Glow", eff,
        {p("amount", "Amount", 0, 100, 40), p("radius", "Radius", 1, 64, 12)});
    add("vignette", "Vignette", eff,
        {p("amount", "Amount", -100, 100, 50), p("size", "Size", 10, 150, 75),
         p("softness", "Softness", 0, 100, 50), p("x", "Centre X", 0, 100, 50),
         p("y", "Centre Y", 0, 100, 50)});
    add("tilt-shift", "Tilt Shift", eff,
        {p("radius", "Blur", 0, 64, 12), p("position", "Position", 0, 100, 50),
         p("width", "Band width", 1, 100, 30), p("angle", "Angle", -90, 90, 0)});
    add("pixelate", "Pixelate", eff, {p("size", "Cell", 2, 64, 8)});
    return out;
}

// ------------------------------------------------------------ pixel helpers ---

inline int clamp8(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

inline int clamp8(qreal v)
{
    return clamp8(int(qRound(v)));
}

/** Rec. 601 luma, which is what every "greyscale" expectation in a drawing
 *  application is actually calibrated against. */
inline int luma(int r, int g, int b)
{
    return (r * 77 + g * 151 + b * 28) >> 8;
}

/** A working copy in a format the per-pixel code can assume. Not premultiplied:
 *  the colour maths below would have to divide the alpha back out of every
 *  channel, and a half-transparent pixel would drift on every filter. */
void toWorking(QImage *img)
{
    if (img->format() != QImage::Format_ARGB32)
        *img = img->convertToFormat(QImage::Format_ARGB32);
}

using Rows = QVector<QRgb *>;

Rows scanlines(QImage *img)
{
    Rows r;
    r.reserve(img->height());
    for (int y = 0; y < img->height(); ++y)
        r.push_back(reinterpret_cast<QRgb *>(img->scanLine(y)));
    return r;
}

/** Run @a fn over every pixel. The one loop every per-pixel filter below uses,
 *  so none of them repeats the scanline walk. */
template<typename F>
void forEachPixel(QImage *img, F fn)
{
    const int w = img->width(), h = img->height();
    for (int y = 0; y < h; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(img->scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb c = row[x];
            int r = qRed(c), g = qGreen(c), b = qBlue(c);
            fn(x, y, r, g, b);
            row[x] = qRgba(clamp8(r), clamp8(g), clamp8(b), qAlpha(c));
        }
    }
}

// ------------------------------------------------------------------- blur ---

/** One box pass along x, with a running sum: O(pixels) whatever the radius,
 *  which is what makes a 64px blur on a photograph interactive. Alpha is
 *  blurred with the colour, and the colour is premultiplied first, or a
 *  transparent pixel's undefined RGB bleeds into its neighbours. */
void boxPassX(QImage *src, QImage *dst, int radius)
{
    const int w = src->width(), h = src->height();
    const int span = 2 * radius + 1;
    for (int y = 0; y < h; ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src->constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(dst->scanLine(y));
        int a = 0, r = 0, g = 0, b = 0;
        // Prime the window with the clamped left edge.
        for (int i = -radius; i <= radius; ++i) {
            const QRgb c = in[qBound(0, i, w - 1)];
            a += qAlpha(c);
            r += qRed(c);
            g += qGreen(c);
            b += qBlue(c);
        }
        for (int x = 0; x < w; ++x) {
            out[x] = qRgba(r / span, g / span, b / span, a / span);
            const QRgb drop = in[qBound(0, x - radius, w - 1)];
            const QRgb take = in[qBound(0, x + radius + 1, w - 1)];
            a += qAlpha(take) - qAlpha(drop);
            r += qRed(take) - qRed(drop);
            g += qGreen(take) - qGreen(drop);
            b += qBlue(take) - qBlue(drop);
        }
    }
}

QImage transposed(const QImage &src)
{
    QImage out(src.height(), src.width(), src.format());
    for (int y = 0; y < src.height(); ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < src.width(); ++x)
            reinterpret_cast<QRgb *>(out.scanLine(x))[y] = in[x];
    }
    return out;
}

} // namespace

void blur(QImage *img, qreal radius)
{
    const int r = int(qRound(radius));
    if (!img || img->isNull() || r < 1)
        return;
    // Premultiplied for the duration: see boxPassX.
    const QImage::Format was = img->format();
    QImage work = img->convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage tmp(work.size(), work.format());
    // Three box passes approximate a Gaussian closely enough that the
    // difference is invisible at 8 bits, at a third of the cost of a real one.
    for (int pass = 0; pass < 3; ++pass) {
        boxPassX(&work, &tmp, r);
        work = transposed(tmp);
        tmp = QImage(work.size(), work.format());
        boxPassX(&work, &tmp, r);
        work = transposed(tmp);
        tmp = QImage(work.size(), work.format());
    }
    *img = work.convertToFormat(was);
}

namespace {

/** A blurred copy, for the filters that need a low-frequency reference. */
QImage blurred(const QImage &img, qreal radius)
{
    QImage out = img;
    blur(&out, radius);
    toWorking(&out);
    return out;
}

// ---------------------------------------------------------- the filters ---

void runBrightness(QImage *img, qreal amount)
{
    const qreal k = amount * 2.55;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        r = clamp8(r + k);
        g = clamp8(g + k);
        b = clamp8(b + k);
    });
}

void runContrast(QImage *img, qreal amount)
{
    const qreal c = qBound(-255.0, amount * 2.55, 255.0);
    const qreal f = (259.0 * (c + 255.0)) / (255.0 * (259.0 - c));
    forEachPixel(img, [f](int, int, int &r, int &g, int &b) {
        r = clamp8(f * (r - 128) + 128);
        g = clamp8(f * (g - 128) + 128);
        b = clamp8(f * (b - 128) + 128);
    });
}

void runLevels(QImage *img, qreal black, qreal white, qreal gamma)
{
    if (white <= black)
        white = black + 1;
    const qreal inv = 1.0 / qMax(0.01, gamma);
    std::array<int, 256> lut{};
    for (int v = 0; v < 256; ++v) {
        const qreal t = qBound(0.0, (v - black) / (white - black), 1.0);
        lut[size_t(v)] = clamp8(std::pow(t, inv) * 255.0);
    }
    forEachPixel(img, [&lut](int, int, int &r, int &g, int &b) {
        r = lut[size_t(r)];
        g = lut[size_t(g)];
        b = lut[size_t(b)];
    });
}

void runSaturation(QImage *img, qreal amount)
{
    const qreal s = 1.0 + amount / 100.0;
    forEachPixel(img, [s](int, int, int &r, int &g, int &b) {
        const int y = luma(r, g, b);
        r = clamp8(y + (r - y) * s);
        g = clamp8(y + (g - y) * s);
        b = clamp8(y + (b - y) * s);
    });
}

void runVibrance(QImage *img, qreal amount)
{
    const qreal k = amount / 100.0;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        const int mx = qMax(r, qMax(g, b));
        const int mn = qMin(r, qMin(g, b));
        // How saturated this pixel already is, 0–1. The boost is scaled by its
        // complement, which is the whole difference from Saturation.
        const qreal sat = mx > 0 ? qreal(mx - mn) / mx : 0.0;
        const qreal s = 1.0 + k * (1.0 - sat);
        const int y = luma(r, g, b);
        r = clamp8(y + (r - y) * s);
        g = clamp8(y + (g - y) * s);
        b = clamp8(y + (b - y) * s);
    });
}

void runHue(QImage *img, qreal shift)
{
    forEachPixel(img, [shift](int, int, int &r, int &g, int &b) {
        QColor c = QColor(r, g, b).toHsl();
        const int h = c.hslHue();
        if (h < 0)
            return; // grey has no hue to rotate
        qreal nh = std::fmod(h + shift, 360.0);
        if (nh < 0)
            nh += 360;
        c = QColor::fromHsl(int(nh), c.hslSaturation(), c.lightness());
        r = c.red();
        g = c.green();
        b = c.blue();
    });
}

void runTemperature(QImage *img, qreal amount)
{
    const qreal k = amount * 0.6;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        r = clamp8(r + k);
        b = clamp8(b - k);
    });
}

void runClarity(QImage *img, qreal amount, qreal radius)
{
    const QImage low = blurred(*img, radius);
    const qreal k = amount / 100.0;
    forEachPixel(img, [&low, k](int x, int y, int &r, int &g, int &b) {
        const QRgb l = reinterpret_cast<const QRgb *>(low.constScanLine(y))[x];
        // Local contrast on the luminance only: boosting the channels directly
        // is what turns a clarity slider into a saturation slider by accident.
        const int ly = luma(qRed(l), qGreen(l), qBlue(l));
        const int cy = luma(r, g, b);
        const qreal d = k * (cy - ly);
        r = clamp8(r + d);
        g = clamp8(g + d);
        b = clamp8(b + d);
    });
}

void runSplitTone(QImage *img, qreal shadowHue, qreal highlightHue, qreal strength,
                  qreal balance)
{
    const QColor sh = QColor::fromHsl(int(shadowHue) % 360, 200, 128);
    const QColor hi = QColor::fromHsl(int(highlightHue) % 360, 200, 128);
    const qreal k = strength / 100.0;
    const qreal pivot = qBound(0.05, 0.5 + balance / 250.0, 0.95);
    forEachPixel(img, [&](int, int, int &r, int &g, int &b) {
        const qreal y = luma(r, g, b) / 255.0;
        // One weight either side of the pivot, so the midtones are left alone
        // and the two tints never fight over the same pixel.
        const qreal wHi = y > pivot ? (y - pivot) / (1.0 - pivot) : 0.0;
        const qreal wLo = y < pivot ? (pivot - y) / pivot : 0.0;
        const QColor tint = wHi > wLo ? hi : sh;
        const qreal w = k * qMax(wHi, wLo);
        r = clamp8(r * (1 - w) + tint.red() * w);
        g = clamp8(g * (1 - w) + tint.green() * w);
        b = clamp8(b * (1 - w) + tint.blue() * w);
    });
}

void runGreyscale(QImage *img, qreal amount)
{
    const qreal k = amount / 100.0;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        const int y = luma(r, g, b);
        r = clamp8(r + (y - r) * k);
        g = clamp8(g + (y - g) * k);
        b = clamp8(b + (y - b) * k);
    });
}

void runSepia(QImage *img, qreal amount)
{
    const qreal k = amount / 100.0;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        const int sr = clamp8(0.393 * r + 0.769 * g + 0.189 * b);
        const int sg = clamp8(0.349 * r + 0.686 * g + 0.168 * b);
        const int sb = clamp8(0.272 * r + 0.534 * g + 0.131 * b);
        r = clamp8(r + (sr - r) * k);
        g = clamp8(g + (sg - g) * k);
        b = clamp8(b + (sb - b) * k);
    });
}

void runInvert(QImage *img, qreal amount)
{
    const qreal k = amount / 100.0;
    forEachPixel(img, [k](int, int, int &r, int &g, int &b) {
        r = clamp8(r + (255 - 2 * r) * k);
        g = clamp8(g + (255 - 2 * g) * k);
        b = clamp8(b + (255 - 2 * b) * k);
    });
}

void runThreshold(QImage *img, qreal level)
{
    const int l = clamp8(level);
    forEachPixel(img, [l](int, int, int &r, int &g, int &b) {
        const int v = luma(r, g, b) >= l ? 255 : 0;
        r = g = b = v;
    });
}

void runPosterise(QImage *img, qreal levels)
{
    const int n = qMax(2, int(qRound(levels)));
    std::array<int, 256> lut{};
    for (int v = 0; v < 256; ++v) {
        const int step = (v * n) / 256;
        lut[size_t(v)] = clamp8(step * 255 / (n - 1));
    }
    forEachPixel(img, [&lut](int, int, int &r, int &g, int &b) {
        r = lut[size_t(r)];
        g = lut[size_t(g)];
        b = lut[size_t(b)];
    });
}

void runSharpen(QImage *img, qreal amount, qreal radius)
{
    const QImage low = blurred(*img, radius);
    const qreal k = amount / 100.0;
    forEachPixel(img, [&low, k](int x, int y, int &r, int &g, int &b) {
        const QRgb l = reinterpret_cast<const QRgb *>(low.constScanLine(y))[x];
        r = clamp8(r + k * (r - qRed(l)));
        g = clamp8(g + k * (g - qGreen(l)));
        b = clamp8(b + k * (b - qBlue(l)));
    });
}

void runGlow(QImage *img, qreal amount, qreal radius)
{
    const QImage low = blurred(*img, radius);
    const qreal k = amount / 100.0;
    forEachPixel(img, [&low, k](int x, int y, int &r, int &g, int &b) {
        const QRgb l = reinterpret_cast<const QRgb *>(low.constScanLine(y))[x];
        // Screen blend with the blurred copy: bright areas bloom, dark areas
        // are left where they are, which is what distinguishes a glow from a
        // brightness lift.
        const auto screen = [k](int base, int over) {
            const int s = 255 - ((255 - base) * (255 - over)) / 255;
            return clamp8(base + (s - base) * k);
        };
        r = screen(r, qRed(l));
        g = screen(g, qGreen(l));
        b = screen(b, qBlue(l));
    });
}

void runVignette(QImage *img, qreal amount, qreal size, qreal softness, qreal cx, qreal cy)
{
    const int w = img->width(), h = img->height();
    if (w < 1 || h < 1)
        return;
    const QPointF centre(cx / 100.0 * w, cy / 100.0 * h);
    const qreal reach = size / 100.0 * std::hypot(w, h) / 2.0;
    const qreal soft = qMax(1.0, softness / 100.0 * reach);
    const qreal k = amount / 100.0;
    forEachPixel(img, [&](int x, int y, int &r, int &g, int &b) {
        const qreal d = std::hypot(x + 0.5 - centre.x(), y + 0.5 - centre.y());
        const qreal t = qBound(0.0, (d - reach) / soft, 1.0);
        if (t <= 0)
            return;
        const qreal f = 1.0 - k * t; // >1 for a negative amount, i.e. a lift
        r = clamp8(r * f);
        g = clamp8(g * f);
        b = clamp8(b * f);
    });
}

void runTiltShift(QImage *img, qreal radius, qreal position, qreal width, qreal angle)
{
    if (radius < 1)
        return;
    const int w = img->width(), h = img->height();
    const QImage soft = blurred(*img, radius);
    const qreal rad = qDegreesToRadians(angle);
    // The band's normal: the distance that matters is measured across the band,
    // which is what lets the focal strip be tilted rather than only horizontal.
    const qreal nx = -std::sin(rad), ny = std::cos(rad);
    const qreal centre = position / 100.0 * h;
    const qreal half = qMax(1.0, width / 100.0 * h / 2.0);
    forEachPixel(img, [&](int x, int y, int &r, int &g, int &b) {
        const qreal d = qAbs((x - w / 2.0) * nx + (y - centre) * ny);
        const qreal t = qBound(0.0, (d - half) / half, 1.0);
        if (t <= 0)
            return;
        const QRgb s = reinterpret_cast<const QRgb *>(soft.constScanLine(y))[x];
        r = clamp8(r + (qRed(s) - r) * t);
        g = clamp8(g + (qGreen(s) - g) * t);
        b = clamp8(b + (qBlue(s) - b) * t);
    });
}

void runPixelate(QImage *img, qreal size)
{
    const int n = qMax(2, int(qRound(size)));
    const int w = img->width(), h = img->height();
    Rows rows = scanlines(img);
    for (int y0 = 0; y0 < h; y0 += n) {
        for (int x0 = 0; x0 < w; x0 += n) {
            const int y1 = qMin(h, y0 + n), x1 = qMin(w, x0 + n);
            qint64 a = 0, r = 0, g = 0, b = 0, count = 0;
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x) {
                    const QRgb c = rows[y][x];
                    a += qAlpha(c);
                    r += qRed(c);
                    g += qGreen(c);
                    b += qBlue(c);
                    ++count;
                }
            }
            if (count == 0)
                continue;
            const QRgb avg = qRgba(int(r / count), int(g / count), int(b / count),
                                   int(a / count));
            for (int y = y0; y < y1; ++y) {
                for (int x = x0; x < x1; ++x)
                    rows[y][x] = avg;
            }
        }
    }
}

/** Run one filter's own effect, mask aside. */
void runRaw(QImage *img, const Filter &f)
{
    const auto v = [&f](const char *id) { return f.param(QString::fromLatin1(id)); };
    if (f.id == QLatin1String("brightness"))
        runBrightness(img, v("amount"));
    else if (f.id == QLatin1String("contrast"))
        runContrast(img, v("amount"));
    else if (f.id == QLatin1String("levels"))
        runLevels(img, v("black"), v("white"), v("gamma"));
    else if (f.id == QLatin1String("saturation"))
        runSaturation(img, v("amount"));
    else if (f.id == QLatin1String("vibrance"))
        runVibrance(img, v("amount"));
    else if (f.id == QLatin1String("hue"))
        runHue(img, v("shift"));
    else if (f.id == QLatin1String("temperature"))
        runTemperature(img, v("amount"));
    else if (f.id == QLatin1String("clarity"))
        runClarity(img, v("amount"), v("radius"));
    else if (f.id == QLatin1String("split-tone"))
        runSplitTone(img, v("shadow"), v("highlight"), v("strength"), v("balance"));
    else if (f.id == QLatin1String("greyscale"))
        runGreyscale(img, v("amount"));
    else if (f.id == QLatin1String("sepia"))
        runSepia(img, v("amount"));
    else if (f.id == QLatin1String("invert"))
        runInvert(img, v("amount"));
    else if (f.id == QLatin1String("threshold"))
        runThreshold(img, v("level"));
    else if (f.id == QLatin1String("posterise"))
        runPosterise(img, v("levels"));
    else if (f.id == QLatin1String("blur"))
        blur(img, v("radius"));
    else if (f.id == QLatin1String("sharpen"))
        runSharpen(img, v("amount"), v("radius"));
    else if (f.id == QLatin1String("glow"))
        runGlow(img, v("amount"), v("radius"));
    else if (f.id == QLatin1String("vignette"))
        runVignette(img, v("amount"), v("size"), v("softness"), v("x"), v("y"));
    else if (f.id == QLatin1String("tilt-shift"))
        runTiltShift(img, v("radius"), v("position"), v("width"), v("angle"));
    else if (f.id == QLatin1String("pixelate"))
        runPixelate(img, v("size"));
}

/** Blend @a over back into @a img by the filter's gradient mask. */
void blendMasked(QImage *img, const QImage &over, const Filter &f)
{
    const int w = img->width(), h = img->height();
    if (w < 1 || h < 1)
        return;
    // The axis is in bounding-box units, so it scales with the picture.
    const QPointF a(f.maskFrom.x() * w, f.maskFrom.y() * h);
    const QPointF b(f.maskTo.x() * w, f.maskTo.y() * h);
    const QPointF axis = b - a;
    const qreal len2 = axis.x() * axis.x() + axis.y() * axis.y();
    const qreal radius = std::hypot(axis.x(), axis.y());

    forEachPixel(img, [&](int x, int y, int &r, int &g, int &b2) {
        qreal t = 1.0;
        if (f.mask == Filter::Linear) {
            if (len2 < 1e-9)
                t = 1.0;
            else {
                const QPointF d(x + 0.5 - a.x(), y + 0.5 - a.y());
                t = qBound(0.0, (d.x() * axis.x() + d.y() * axis.y()) / len2, 1.0);
            }
        } else if (f.mask == Filter::Radial) {
            t = radius < 1e-9
                    ? 1.0
                    : qBound(0.0, 1.0 - std::hypot(x + 0.5 - a.x(), y + 0.5 - a.y()) / radius,
                             1.0);
        }
        if (f.maskInvert)
            t = 1.0 - t;
        if (t <= 0)
            return;
        const QRgb o = reinterpret_cast<const QRgb *>(over.constScanLine(y))[x];
        r = clamp8(r + (qRed(o) - r) * t);
        g = clamp8(g + (qGreen(o) - g) * t);
        b2 = clamp8(b2 + (qBlue(o) - b2) * t);
    });
}

/** §7.20 #3's Feather, applied to the crop edge: an alpha ramp @a px pixels
 *  wide inside the image's own border. Distance to the nearest edge, which is
 *  exact for the rectangular crops the Crop tool makes and is the only shape
 *  this needs to serve. */
void featherEdge(QImage *img, qreal px)
{
    const int w = img->width(), h = img->height();
    const qreal r = qMin(px, qMin(w, h) / 2.0);
    if (r < 1)
        return;
    for (int y = 0; y < h; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(img->scanLine(y));
        const qreal dy = qMin(y + 0.5, h - y - 0.5);
        for (int x = 0; x < w; ++x) {
            const qreal d = qMin(qMin(x + 0.5, w - x - 0.5), dy);
            if (d >= r)
                continue;
            const QRgb c = row[x];
            row[x] = qRgba(qRed(c), qGreen(c), qBlue(c), clamp8(qAlpha(c) * d / r));
        }
    }
}

// ------------------------------------------------------------------ cache ---

/** Decoded sources and processed results, keyed by digest. Bounded, because a
 *  drawing full of photographs would otherwise hold every intermediate the
 *  studio produced while a slider was moving. */
struct Cache
{
    struct Entry
    {
        QByteArray key;
        QImage image;
    };
    QVector<Entry> entries;
    int limit = 24;

    QImage get(const QByteArray &key) const
    {
        for (const Entry &e : entries) {
            if (e.key == key)
                return e.image;
        }
        return QImage();
    }

    void put(const QByteArray &key, const QImage &img)
    {
        for (Entry &e : entries) {
            if (e.key == key) {
                e.image = img;
                return;
            }
        }
        entries.push_front({key, img});
        while (entries.size() > limit)
            entries.pop_back();
    }
};

Cache &cache()
{
    static Cache c;
    return c;
}

QByteArray sha(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex();
}

} // namespace

// ------------------------------------------------------------ declarations ---

const QVector<Decl> &filters()
{
    static const QVector<Decl> all = buildDecls();
    return all;
}

const Decl *filter(const QString &id)
{
    for (const Decl &d : filters()) {
        if (d.id == id)
            return &d;
    }
    return nullptr;
}

qreal defaultParam(const QString &filterId, const QString &paramId)
{
    const Decl *d = filter(filterId);
    if (!d)
        return 0;
    for (const Param &p : d->params) {
        if (p.id == paramId)
            return p.def;
    }
    return 0;
}

Filter make(const QString &filterId)
{
    Filter f;
    f.id = filterId;
    const Decl *d = filter(filterId);
    if (d) {
        for (const Param &p : d->params)
            f.params.insert(p.id, p.def);
    }
    return f;
}

// ------------------------------------------------------------- the pixels ---

QImage source(const Document *d, const Picture &pic)
{
    const QByteArray key = QByteArrayLiteral("src:")
            + (pic.linked ? pic.source.toUtf8() : pic.asset.toUtf8());
    if (QImage hit = cache().get(key); !hit.isNull())
        return hit;

    QImage img;
    if (pic.linked) {
        // Re-read every time the cache misses, which is what "linked" promises:
        // edit the file on disk and the drawing follows.
        img.load(pic.source);
    } else if (d) {
        const QByteArray bytes = d->assets.value(pic.asset);
        if (!bytes.isEmpty())
            img.loadFromData(bytes);
    }
    if (img.isNull())
        return img;
    toWorking(&img);
    cache().put(key, img);
    return img;
}

void apply(QImage *img, const Filter &f)
{
    if (!img || img->isNull() || !f.enabled || !filter(f.id))
        return;
    toWorking(img);
    QImage over = *img;
    runRaw(&over, f);
    toWorking(&over);
    if (f.mask == Filter::Whole && !f.maskInvert) {
        *img = over;
        return;
    }
    blendMasked(img, over, f);
}

void applyClone(QImage *img, const QVector<CloneDab> &dabs)
{
    if (!img || img->isNull() || dabs.isEmpty())
        return;
    toWorking(img);
    const QImage from = *img; // the unretouched pixels every dab samples
    const int w = img->width(), h = img->height();

    for (const CloneDab &dab : dabs) {
        const qreal r = qMax(0.5, dab.radius);
        const qreal alpha = qBound(0.0, dab.opacity, 1.0);
        if (alpha <= 0)
            continue;
        const QPoint shift = (dab.from - dab.to).toPoint();
        const int x0 = qMax(0, int(std::floor(dab.to.x() - r)));
        const int x1 = qMin(w - 1, int(std::ceil(dab.to.x() + r)));
        const int y0 = qMax(0, int(std::floor(dab.to.y() - r)));
        const int y1 = qMin(h - 1, int(std::ceil(dab.to.y() + r)));
        for (int y = y0; y <= y1; ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(img->scanLine(y));
            for (int x = x0; x <= x1; ++x) {
                const qreal t = std::hypot(x - dab.to.x(), y - dab.to.y()) / r;
                if (t > 1)
                    continue;
                // Hard to half the radius, then a smooth ramp out.
                const qreal edge = t <= 0.5 ? 1.0 : 1.0 - (t - 0.5) / 0.5;
                const qreal k = alpha * edge * edge * (3 - 2 * edge);
                const int sx = x + shift.x(), sy = y + shift.y();
                if (sx < 0 || sy < 0 || sx >= w || sy >= h)
                    continue;
                const QRgb lifted = reinterpret_cast<const QRgb *>(from.constScanLine(sy))[sx];
                const QRgb under = row[x];
                const auto mix = [k](int a, int b) {
                    return int(qRound(a * (1 - k) + b * k));
                };
                row[x] = qRgba(mix(qRed(under), qRed(lifted)),
                               mix(qGreen(under), qGreen(lifted)),
                               mix(qBlue(under), qBlue(lifted)),
                               mix(qAlpha(under), qAlpha(lifted)));
            }
        }
    }
}

namespace {

/** The soft-edged disc every retouch dab shares with the clone dab: hard to
 *  half the radius, then a smooth ramp to nothing. One definition, because a
 *  red-eye dab with a different falloff from a clone dab would be a visible
 *  seam where the two were used on the same face. */
qreal dabWeight(qreal distance, qreal radius)
{
    const qreal t = distance / qMax(0.5, radius);
    if (t > 1)
        return 0;
    const qreal edge = t <= 0.5 ? 1.0 : 1.0 - (t - 0.5) / 0.5;
    return edge * edge * (3 - 2 * edge);
}

/** Whether @a c is red enough to be red eye: red has to beat both other
 *  channels by a margin *and* be bright enough to be a pupil rather than a dark
 *  reddish shadow. Both halves are needed — the ratio alone fires on the brown
 *  of an iris, the brightness alone fires on anything pale. */
bool isRedEye(QRgb c)
{
    const int r = qRed(c);
    const int other = qMax(qGreen(c), qBlue(c));
    return r > 60 && r > other * 7 / 5;
}

} // namespace

int redEyePixels(const QImage &img, const RetouchDab &dab)
{
    if (img.isNull() || dab.kind != RetouchDab::RedEye)
        return 0;
    const qreal r = qMax(0.5, dab.radius);
    const int x0 = qMax(0, int(std::floor(dab.at.x() - r)));
    const int x1 = qMin(img.width() - 1, int(std::ceil(dab.at.x() + r)));
    const int y0 = qMax(0, int(std::floor(dab.at.y() - r)));
    const int y1 = qMin(img.height() - 1, int(std::ceil(dab.at.y() + r)));
    int count = 0;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (dabWeight(std::hypot(x - dab.at.x(), y - dab.at.y()), r) <= 0)
                continue;
            if (isRedEye(img.pixel(x, y)))
                ++count;
        }
    }
    return count;
}

void applyRetouch(QImage *img, const QVector<RetouchDab> &dabs)
{
    if (!img || img->isNull() || dabs.isEmpty())
        return;
    toWorking(img);
    const int w = img->width(), h = img->height();

    for (const RetouchDab &dab : dabs) {
        const qreal r = qMax(0.5, dab.radius);
        const qreal strength = qBound(0.0, dab.strength, 1.0);
        if (strength <= 0)
            continue;
        const int x0 = qMax(0, int(std::floor(dab.at.x() - r)));
        const int x1 = qMin(w - 1, int(std::ceil(dab.at.x() + r)));
        const int y0 = qMax(0, int(std::floor(dab.at.y() - r)));
        const int y1 = qMin(h - 1, int(std::ceil(dab.at.y() + r)));

        // Spot-repair's fill: the mean of the ring between r and 1.5r, read off
        // the image as it is now. Measured before the interior is written, or
        // the far side of the ring would be sampled from pixels this same dab
        // had already replaced.
        qreal ringR = 0, ringG = 0, ringB = 0, ringA = 0;
        int ringN = 0;
        if (dab.kind == RetouchDab::SpotRepair) {
            const qreal outer = r * 1.5;
            const int rx0 = qMax(0, int(std::floor(dab.at.x() - outer)));
            const int rx1 = qMin(w - 1, int(std::ceil(dab.at.x() + outer)));
            const int ry0 = qMax(0, int(std::floor(dab.at.y() - outer)));
            const int ry1 = qMin(h - 1, int(std::ceil(dab.at.y() + outer)));
            for (int y = ry0; y <= ry1; ++y) {
                const QRgb *row = reinterpret_cast<const QRgb *>(img->constScanLine(y));
                for (int x = rx0; x <= rx1; ++x) {
                    const qreal d = std::hypot(x - dab.at.x(), y - dab.at.y());
                    if (d < r || d > outer)
                        continue;
                    ringR += qRed(row[x]);
                    ringG += qGreen(row[x]);
                    ringB += qBlue(row[x]);
                    ringA += qAlpha(row[x]);
                    ++ringN;
                }
            }
            // A dab whose ring is entirely off the image has nothing to heal
            // from. Skipped rather than filled with black, for the reason a
            // clone dab off the edge is skipped rather than clamped.
            if (ringN == 0)
                continue;
        }

        for (int y = y0; y <= y1; ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(img->scanLine(y));
            for (int x = x0; x <= x1; ++x) {
                const qreal weight = dabWeight(std::hypot(x - dab.at.x(), y - dab.at.y()), r);
                if (weight <= 0)
                    continue;
                const QRgb under = row[x];
                const qreal k = strength * weight;
                const auto mix = [k](int a, int b) {
                    return int(qRound(a * (1 - k) + b * k));
                };
                if (dab.kind == RetouchDab::SpotRepair) {
                    row[x] = qRgba(mix(qRed(under), int(qRound(ringR / ringN))),
                                   mix(qGreen(under), int(qRound(ringG / ringN))),
                                   mix(qBlue(under), int(qRound(ringB / ringN))),
                                   mix(qAlpha(under), int(qRound(ringA / ringN))));
                    continue;
                }
                // Red-eye: nothing happens to a pixel that is not red. The
                // target keeps the pixel's own lightness — the average of the
                // two channels that are *not* the problem — so a pupil comes
                // out dark grey rather than flat black, and a red highlight on
                // it stays a highlight.
                if (!isRedEye(under))
                    continue;
                const int grey = (qGreen(under) + qBlue(under)) / 2;
                row[x] = qRgba(mix(qRed(under), grey), qGreen(under), qBlue(under),
                               qAlpha(under));
            }
        }
    }
}

QImage processed(const Document *d, const Picture &pic, const QSizeF &frame)
{
    const QImage src = source(d, pic);
    if (src.isNull())
        return src;

    // The feather is in document pixels and the mask is in source pixels, so
    // the conversion depends on the frame — which is why it is in the cache key
    // and the picture's own digest leaves it out.
    const qreal cropW = qMax(1.0, pic.crop.width() * src.width());
    const qreal featherPx = pic.feather > 0 && frame.width() > 1
            ? pic.feather * cropW / frame.width()
            : 0.0;

    QByteArray key = QByteArrayLiteral("out:") + pic.digest();
    if (featherPx > 0)
        key += QByteArrayLiteral(":f") + QByteArray::number(qRound(featherPx));
    if (QImage hit = cache().get(key); !hit.isNull())
        return hit;

    QImage out = src;

    // The clone dabs are over the source and go on first, so a cutout, a crop
    // and the filter stack all see the retouched pixels — which is the order
    // the studio's own preview shows and the order a reader would assume.
    applyClone(&out, pic.clone);
    // And the other two retouch tools straight after, for the reason the clone
    // dabs go first: all three are over the source, so a cutout, a crop and the
    // filter stack see the retouched pixels (FORMATS §16.5).
    applyRetouch(&out, pic.retouch);

    // The cutout mask is over the source, so it goes on before the crop.
    if (!pic.mask.isEmpty() && d) {
        const QByteArray bytes = d->assets.value(pic.mask);
        QImage mask;
        if (!bytes.isEmpty())
            mask.loadFromData(bytes);
        if (!mask.isNull()) {
            if (mask.size() != out.size())
                mask = mask.scaled(out.size(), Qt::IgnoreAspectRatio,
                                   Qt::SmoothTransformation);
            mask = mask.convertToFormat(QImage::Format_Grayscale8);
            for (int y = 0; y < out.height(); ++y) {
                QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
                const uchar *m = mask.constScanLine(y);
                for (int x = 0; x < out.width(); ++x) {
                    const QRgb c = row[x];
                    row[x] = qRgba(qRed(c), qGreen(c), qBlue(c), qAlpha(c) * m[x] / 255);
                }
            }
        }
    }

    const QRect cropRect = QRect(qRound(pic.crop.x() * src.width()),
                                 qRound(pic.crop.y() * src.height()),
                                 qMax(1, qRound(pic.crop.width() * src.width())),
                                 qMax(1, qRound(pic.crop.height() * src.height())))
                                   .intersected(QRect(QPoint(0, 0), src.size()));
    if (cropRect.isValid() && cropRect.size() != src.size())
        out = out.copy(cropRect);
    toWorking(&out);

    for (const Filter &f : pic.filters)
        apply(&out, f);

    if (featherPx >= 1)
        featherEdge(&out, featherPx);

    cache().put(key, out);
    return out;
}

// ------------------------------------------------------------- the assets ---

QString store(Document *d, const QByteArray &bytes, const QString &extension)
{
    if (!d || bytes.isEmpty())
        return QString();
    const QString key = QStringLiteral("%1.%2")
                                .arg(QString::fromLatin1(sha(bytes)),
                                     extension.isEmpty() ? QStringLiteral("bin") : extension);
    d->assets.insert(key, bytes);
    return key;
}

QString storeImage(Document *d, const QImage &img)
{
    if (img.isNull())
        return QString();
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return store(d, bytes, QStringLiteral("png"));
}

QSizeF naturalSize(const Picture &pic)
{
    if (pic.pixelSize.isEmpty())
        return QSizeF(0, 0);
    // One document pixel is 1/96 inch (FORMATS §1), so a 300dpi photograph
    // comes in at a third of its pixel count and a screenshot comes in 1:1.
    const qreal scale = 96.0 / qMax(1.0, pic.dpi);
    return QSizeF(pic.pixelSize.width() * scale, pic.pixelSize.height() * scale);
}

bool load(Document *d, const QString &path, bool linked, Picture *out, QSizeF *size,
          QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("cannot read %1").arg(QFileInfo(path).fileName());
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    QImage img;
    if (!img.loadFromData(bytes)) {
        if (error)
            *error = QStringLiteral("%1 is not an image this build can decode")
                             .arg(QFileInfo(path).fileName());
        return false;
    }

    Picture pic;
    pic.linked = linked;
    pic.source = path;
    pic.pixelSize = img.size();
    // Qt reports dots per metre; 0 means the file did not say, and 96 is then
    // the only answer that keeps a screenshot the size it was taken at.
    pic.dpi = img.dotsPerMeterX() > 0 ? img.dotsPerMeterX() * 0.0254 : 96.0;
    if (!linked)
        pic.asset = store(d, bytes, QFileInfo(path).suffix().toLower());

    if (out)
        *out = pic;
    if (size)
        *size = naturalSize(pic);
    return true;
}

// ------------------------------------------------------------- the cutout ---

QImage cutoutMask(const QImage &src, const QVector<Dab> &dabs, qreal tolerance, qreal feather)
{
    if (src.isNull())
        return QImage();
    const int w = src.width(), h = src.height();
    QImage rgb = src.convertToFormat(QImage::Format_ARGB32);
    QImage mask(w, h, QImage::Format_Grayscale8);
    mask.fill(255); // untouched pixels stay — see the header

    if (dabs.isEmpty())
        return mask;

    // Flood from every dab at once rather than one stroke at a time, so where
    // a keep run and a discard run meet they stop at each other instead of
    // whichever ran first taking the whole region.
    QVector<qint8> label(w * h, 0); // 0 unvisited, 1 keep, -1 discard
    QQueue<int> queue;
    const auto seed = [&](const Dab &dab) {
        const int r = qMax(1, int(qRound(dab.radius)));
        const int cx = int(qRound(dab.at.x())), cy = int(qRound(dab.at.y()));
        for (int y = qMax(0, cy - r); y < qMin(h, cy + r + 1); ++y) {
            for (int x = qMax(0, cx - r); x < qMin(w, cx + r + 1); ++x) {
                if (std::hypot(x - cx, y - cy) > r)
                    continue;
                const int i = y * w + x;
                if (label[i] != 0)
                    continue;
                label[i] = dab.keep ? 1 : -1;
                queue.enqueue(i);
            }
        }
    };
    for (const Dab &dab : dabs)
        seed(dab);

    // Grow Tolerance 0 paints only what the brush covered; 100 crosses any
    // colour boundary, i.e. floods the whole connected region.
    const int reach = int(qRound(qBound(0.0, tolerance, 100.0) / 100.0 * 160.0));
    if (reach > 0) {
        while (!queue.isEmpty()) {
            const int i = queue.dequeue();
            const int x = i % w, y = i / w;
            const QRgb from = reinterpret_cast<const QRgb *>(rgb.constScanLine(y))[x];
            static const int dx[4] = {1, -1, 0, 0};
            static const int dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                const int nx = x + dx[k], ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                    continue;
                const int j = ny * w + nx;
                if (label[j] != 0)
                    continue;
                const QRgb to = reinterpret_cast<const QRgb *>(rgb.constScanLine(ny))[nx];
                const int diff = qAbs(qRed(from) - qRed(to)) + qAbs(qGreen(from) - qGreen(to))
                        + qAbs(qBlue(from) - qBlue(to));
                if (diff > reach)
                    continue;
                label[j] = label[i];
                queue.enqueue(j);
            }
        }
    }

    for (int y = 0; y < h; ++y) {
        uchar *row = mask.scanLine(y);
        for (int x = 0; x < w; ++x)
            row[x] = label[y * w + x] == -1 ? 0 : 255;
    }

    if (feather >= 1) {
        QImage soft = mask.convertToFormat(QImage::Format_ARGB32);
        blur(&soft, feather);
        for (int y = 0; y < h; ++y) {
            uchar *row = mask.scanLine(y);
            const QRgb *in = reinterpret_cast<const QRgb *>(soft.constScanLine(y));
            for (int x = 0; x < w; ++x)
                row[x] = uchar(qRed(in[x]));
        }
    }
    return mask;
}

// -------------------------------------------------------------- the cache ---

void clearCache()
{
    cache().entries.clear();
}

int cacheCount()
{
    return cache().entries.size();
}

} // namespace Raster
