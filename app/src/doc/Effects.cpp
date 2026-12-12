#include "Effects.h"

#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Fx {

namespace {

struct KindInfo
{
    Kind kind;
    const char *name;  // the file format's name — never translated, never changed
    const char *label; // what the UI shows
    bool colour;
    quint32 defaultColour;
};

// The names on the left are what `.jai` stores, so they are frozen. The labels
// on the right are ours and are the strings §7.31 and the dialog show.
const KindInfo kKinds[] = {
    {Kind::DropShadow, "dropShadow", "Drop Shadow", true, 0x80000000},
    {Kind::InnerShadow, "innerShadow", "Inner Shadow", true, 0x99000000},
    {Kind::OuterGlow, "outerGlow", "Outer Glow", true, 0xffffd24d},
    {Kind::InnerGlow, "innerGlow", "Inner Glow", true, 0xffffffff},
    {Kind::Bevel, "bevel", "Bevel", false, 0xff000000},
    {Kind::Emboss, "emboss", "Emboss", false, 0xff808080},
    {Kind::Blur, "blur", "Blur", false, 0xff000000},
    {Kind::Feather, "feather", "Feather", false, 0xff000000},
    {Kind::Outline, "outline", "Outline", true, 0xff1b2026},
    {Kind::ColourFill, "colourFill", "Colour Fill", true, 0xff3f8ef0},
    {Kind::Reflection, "reflection", "Reflection", false, 0xff000000},
    {Kind::Trail, "trail", "Trail", false, 0xff000000},
    {Kind::ThreeD, "threeD", "3D", true, 0xffffffff},
};

const KindInfo &info(Kind k)
{
    for (const KindInfo &i : kKinds) {
        if (i.kind == k)
            return i;
    }
    return kKinds[0];
}

// --------------------------------------------------------------- schemas ---
// `isLength` is the load-bearing column: a parameter marked true is multiplied
// by the render scale, so it stays the same size relative to the object at any
// zoom. A degree or a percentage must not be.

Param len(const QString &key, const QString &label, qreal max, qreal def)
{
    return {key, label, 0, max, def, QStringLiteral("px"), true};
}
Param pct(const QString &key, const QString &label, qreal def, qreal max = 100)
{
    return {key, label, 0, max, def, QStringLiteral("%"), false};
}
Param deg(const QString &key, const QString &label, qreal def)
{
    return {key, label, 0, 360, def, QStringLiteral("°"), false};
}
Param num(const QString &key, const QString &label, qreal min, qreal max, qreal def)
{
    return {key, label, min, max, def, QString(), false};
}

QMap<Kind, QVector<Param>> buildSchemas()
{
    QMap<Kind, QVector<Param>> s;

    // Drop shadow's first three are what §7.31's row exposes without opening
    // the dialog, so blur, distance and angle come first — "contoured" and
    // "variable intensity" (g. 128) are the two after them.
    //
    // The angle is the direction the shadow *mass* moves, and 0° is to the
    // right with angles increasing anticlockwise, so the default 315° drops it
    // down and to the right: light from over your left shoulder, which is the
    // convention every other drawing application follows and the one a user
    // will not have to correct on the first shadow they add. (The guide does
    // not fix a convention for this, so it is our choice rather than parity.)
    s[Kind::DropShadow] = {len(QStringLiteral("blur"), QStringLiteral("Blur"), 100, 6),
                           len(QStringLiteral("distance"), QStringLiteral("Distance"), 200, 5),
                           deg(QStringLiteral("angle"), QStringLiteral("Angle"), 315),
                           pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 50),
                           pct(QStringLiteral("intensity"), QStringLiteral("Intensity"), 0),
                           pct(QStringLiteral("contour"), QStringLiteral("Contour"), 0)};

    s[Kind::InnerShadow] = {len(QStringLiteral("blur"), QStringLiteral("Blur"), 100, 5),
                            len(QStringLiteral("distance"), QStringLiteral("Distance"), 100, 4),
                            deg(QStringLiteral("angle"), QStringLiteral("Angle"), 315),
                            pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 60)};

    s[Kind::OuterGlow] = {len(QStringLiteral("radius"), QStringLiteral("Radius"), 100, 8),
                          pct(QStringLiteral("intensity"), QStringLiteral("Intensity"), 50),
                          pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 75)};

    s[Kind::InnerGlow] = {len(QStringLiteral("radius"), QStringLiteral("Radius"), 100, 6),
                          pct(QStringLiteral("intensity"), QStringLiteral("Intensity"), 50),
                          pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 75)};

    s[Kind::Bevel] = {len(QStringLiteral("depth"), QStringLiteral("Depth"), 100, 6),
                      pct(QStringLiteral("strength"), QStringLiteral("Strength"), 70),
                      deg(QStringLiteral("angle"), QStringLiteral("Light Angle"), 135),
                      num(QStringLiteral("profile"), QStringLiteral("Profile"), 0, 4, 0),
                      len(QStringLiteral("soften"), QStringLiteral("Soften"), 40, 1)};

    s[Kind::Emboss] = {len(QStringLiteral("depth"), QStringLiteral("Depth"), 100, 5),
                       pct(QStringLiteral("strength"), QStringLiteral("Strength"), 80),
                       deg(QStringLiteral("angle"), QStringLiteral("Light Angle"), 135),
                       pct(QStringLiteral("flatten"), QStringLiteral("Flatten Fill"), 100)};

    s[Kind::Blur] = {len(QStringLiteral("radius"), QStringLiteral("Radius"), 200, 4)};

    // §H's "feather (with cutoff and directional/gradient feather)". Direction
    // and Gradient together are the directional feather: at Gradient 0 the
    // feather is even all round, at 100 it is entirely on one side.
    s[Kind::Feather] = {len(QStringLiteral("size"), QStringLiteral("Size"), 100, 6),
                        pct(QStringLiteral("cutoff"), QStringLiteral("Cutoff"), 0),
                        pct(QStringLiteral("gradient"), QStringLiteral("Gradient"), 0),
                        deg(QStringLiteral("direction"), QStringLiteral("Direction"), 90)};

    s[Kind::Outline] = {len(QStringLiteral("width"), QStringLiteral("Width"), 100, 3),
                        num(QStringLiteral("position"), QStringLiteral("Position"), 0, 2, 0),
                        pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 100)};

    s[Kind::ColourFill] = {pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 100)};

    s[Kind::Reflection] = {pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 45),
                           pct(QStringLiteral("length"), QStringLiteral("Length"), 60),
                           len(QStringLiteral("gap"), QStringLiteral("Offset"), 100, 2),
                           len(QStringLiteral("ripple"), QStringLiteral("Ripple"), 40, 0),
                           len(QStringLiteral("period"), QStringLiteral("Ripple Period"), 200, 24)};

    s[Kind::Trail] = {num(QStringLiteral("copies"), QStringLiteral("Copies"), 1, 20, 5),
                      len(QStringLiteral("distance"), QStringLiteral("Distance"), 200, 8),
                      deg(QStringLiteral("angle"), QStringLiteral("Angle"), 180),
                      pct(QStringLiteral("opacity"), QStringLiteral("Opacity"), 60),
                      len(QStringLiteral("blur"), QStringLiteral("Blur"), 60, 0)};

    // One kind, four knobs: lighting, the bevel profile, the texture and the
    // pattern depth of g. 129 are all the same shaded height map.
    s[Kind::ThreeD] = {len(QStringLiteral("depth"), QStringLiteral("Depth"), 100, 10),
                       num(QStringLiteral("profile"), QStringLiteral("Bevel Profile"), 0, 4, 0),
                       pct(QStringLiteral("strength"), QStringLiteral("Light Strength"), 80),
                       deg(QStringLiteral("angle"), QStringLiteral("Light Angle"), 135),
                       num(QStringLiteral("elevation"), QStringLiteral("Light Elevation"), 5, 85,
                           45),
                       pct(QStringLiteral("ambient"), QStringLiteral("Ambient"), 45),
                       pct(QStringLiteral("gloss"), QStringLiteral("Gloss"), 35),
                       pct(QStringLiteral("texture"), QStringLiteral("Texture"), 0),
                       len(QStringLiteral("grain"), QStringLiteral("Texture Scale"), 64, 8),
                       pct(QStringLiteral("pattern"), QStringLiteral("Pattern Depth"), 0),
                       len(QStringLiteral("soften"), QStringLiteral("Soften"), 40, 2)};

    return s;
}

const QMap<Kind, QVector<Param>> &schemas()
{
    static const QMap<Kind, QVector<Param>> s = buildSchemas();
    return s;
}

// ------------------------------------------------------------- primitives ---

inline qreal clamp01(qreal v)
{
    return v < 0 ? 0 : (v > 1 ? 1 : v);
}

/** The box widths of three passes that approximate a Gaussian of @a sigma —
 *  the standard decomposition, so a 3-pass box blur lands within about 3% of a
 *  true Gaussian at a fraction of the cost. */
void boxesForGauss(qreal sigma, int out[3])
{
    const qreal wIdeal = std::sqrt(12.0 * sigma * sigma / 3.0 + 1.0);
    int wl = int(std::floor(wIdeal));
    if (wl % 2 == 0)
        --wl;
    if (wl < 1)
        wl = 1;
    const int wu = wl + 2;
    const qreal mIdeal =
            (12.0 * sigma * sigma - 3.0 * wl * wl - 12.0 * wl - 9.0) / (-4.0 * wl - 4.0);
    const int m = int(std::lround(mIdeal));
    for (int i = 0; i < 3; ++i)
        out[i] = i < m ? wl : wu;
}

/** One separable box pass over all four channels. Horizontal when
 *  @a horizontal, otherwise vertical. */
void boxPass(QImage &img, int radius, bool horizontal)
{
    if (radius < 1)
        return;
    const int w = img.width();
    const int h = img.height();
    const int outer = horizontal ? h : w;
    const int inner = horizontal ? w : h;
    if (inner < 2)
        return;

    QVector<int> acc(4);
    QVector<uchar> line(size_t(inner) * 4);

    for (int o = 0; o < outer; ++o) {
        // Gather the row or column into a contiguous buffer: a vertical pass
        // over a QImage otherwise strides the cache for every single pixel.
        for (int i = 0; i < inner; ++i) {
            const uchar *src = horizontal ? img.constScanLine(o) + size_t(i) * 4
                                          : img.constScanLine(i) + size_t(o) * 4;
            std::copy(src, src + 4, line.begin() + size_t(i) * 4);
        }

        acc.fill(0);
        const int window = radius * 2 + 1;
        // Prime the window with the clamped left edge.
        for (int i = -radius; i <= radius; ++i) {
            const int at = qBound(0, i, inner - 1);
            for (int c = 0; c < 4; ++c)
                acc[c] += line.at(size_t(at) * 4 + c);
        }
        for (int i = 0; i < inner; ++i) {
            uchar *dst = horizontal ? img.scanLine(o) + size_t(i) * 4
                                    : img.scanLine(i) + size_t(o) * 4;
            for (int c = 0; c < 4; ++c)
                dst[c] = uchar(acc.at(c) / window);
            const int drop = qBound(0, i - radius, inner - 1);
            const int add = qBound(0, i + radius + 1, inner - 1);
            for (int c = 0; c < 4; ++c)
                acc[c] += line.at(size_t(add) * 4 + c) - line.at(size_t(drop) * 4 + c);
        }
    }
}

/** 1D squared distance transform — Felzenszwalb & Huttenlocher, the lower
 *  envelope of parabolas. O(n) and exact.
 *
 *  @a f marks a non-seed with a large *finite* value, never infinity. That is
 *  not a detail: two infinite parabolas give `inf - inf` = NaN in the
 *  intersection, every NaN comparison is false, so the envelope never pops and
 *  the second pass reads vertex 0 for the whole row. The symptom is a field
 *  that answers "infinitely far" for every pixel outside the shape — which
 *  silently killed Outline and would have killed any future effect that reads
 *  the outside of the field. See `kNoSeed` in squaredDistance(). */
void dt1d(const float *f, float *d, int n, int *v, float *z)
{
    const float inf = std::numeric_limits<float>::infinity();
    int k = 0;
    v[0] = 0;
    z[0] = -inf;
    z[1] = inf;
    for (int q = 1; q < n; ++q) {
        float s = ((f[q] + float(q) * q) - (f[v[k]] + float(v[k]) * v[k]))
                / (2.0f * float(q) - 2.0f * float(v[k]));
        while (s <= z[k]) {
            --k;
            s = ((f[q] + float(q) * q) - (f[v[k]] + float(v[k]) * v[k]))
                    / (2.0f * float(q) - 2.0f * float(v[k]));
        }
        ++k;
        v[k] = q;
        z[k] = s;
        z[k + 1] = inf;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[k + 1] < float(q))
            ++k;
        const float dq = float(q) - float(v[k]);
        d[q] = dq * dq + f[v[k]];
    }
}

/** The "no seed here" marker: larger than any squared distance the image can
 *  contain, and finite and small enough that adding one of those distances to
 *  it is still exact in a float. Both properties are load-bearing — see
 *  dt1d(). */
float noSeed(int w, int h)
{
    return float(4 * (qint64(w) * w + qint64(h) * h) + 16);
}

/** Squared distance to the nearest seed, where @a seeds is 0 at a seed and
 *  noSeed() elsewhere. Modified in place. */
void squaredDistance(QVector<float> &seeds, int w, int h)
{
    const int n = qMax(w, h);
    QVector<float> f(n), d(n), z(n + 1);
    QVector<int> v(n);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x)
            f[x] = seeds.at(size_t(y) * w + x);
        dt1d(f.constData(), d.data(), w, v.data(), z.data());
        for (int x = 0; x < w; ++x)
            seeds[size_t(y) * w + x] = d.at(x);
    }
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y)
            f[y] = seeds.at(size_t(y) * w + x);
        dt1d(f.constData(), d.data(), h, v.data(), z.data());
        for (int y = 0; y < h; ++y)
            seeds[size_t(y) * w + x] = d.at(y);
    }
}

/** The layer's alpha channel as 0–1 floats. */
QVector<float> alphaOf(const QImage &img)
{
    const int w = img.width();
    const int h = img.height();
    QVector<float> a(size_t(w) * h, 0.0f);
    for (int y = 0; y < h; ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x)
            a[size_t(y) * w + x] = float(qAlpha(s[x])) / 255.0f;
    }
    return a;
}

/** A premultiplied image of @a colour masked by @a mask. The one place a mask
 *  becomes pixels, so every effect that tints one does it identically. */
QImage tint(const QVector<float> &mask, int w, int h, const QColor &colour, qreal opacity)
{
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const qreal cr = colour.redF(), cg = colour.greenF(), cb = colour.blueF();
    const qreal ca = colour.alphaF() * qBound(0.0, opacity, 1.0);
    for (int y = 0; y < h; ++y) {
        QRgb *d = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const qreal a = clamp01(qreal(mask.at(size_t(y) * w + x))) * ca;
            // Written premultiplied by hand rather than through qPremultiply:
            // the colour is constant, so colour × alpha *is* the premultiplied
            // value and there is no rounding trip through unpremultiplied.
            d[x] = qRgba(int(std::lround(cr * a * 255.0)), int(std::lround(cg * a * 255.0)),
                         int(std::lround(cb * a * 255.0)), int(std::lround(a * 255.0)));
        }
    }
    return out;
}

/** Multiply every pixel of @a img by a per-pixel factor. Premultiplied colour
 *  scales with alpha, so all four channels take the same factor — which is
 *  exactly why the layer is premultiplied. */
template<typename F>
void scaleAlpha(QImage &img, F factor)
{
    const int w = img.width();
    const int h = img.height();
    for (int y = 0; y < h; ++y) {
        QRgb *d = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const qreal f = clamp01(factor(x, y));
            const QRgb px = d[x];
            d[x] = qRgba(int(std::lround(qRed(px) * f)), int(std::lround(qGreen(px) * f)),
                         int(std::lround(qBlue(px) * f)), int(std::lround(qAlpha(px) * f)));
        }
    }
}

QImage blank(const QImage &like)
{
    QImage out(like.size(), QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(like.devicePixelRatio());
    out.fill(Qt::transparent);
    return out;
}

/** @a under beneath @a layer. */
void compositeUnder(QImage &layer, const QImage &under)
{
    QImage out = blank(layer);
    QPainter p(&out);
    p.drawImage(0, 0, under);
    p.drawImage(0, 0, layer);
    p.end();
    layer = out;
}

void compositeOver(QImage &layer, const QImage &over)
{
    QPainter p(&layer);
    p.drawImage(0, 0, over);
}

QPointF offsetFor(qreal distance, qreal angleDegrees)
{
    // Angles are measured the way a user reads a compass over the page: 0° to
    // the right, increasing anticlockwise, which on screen means negating y.
    const qreal r = qDegreesToRadians(angleDegrees);
    return QPointF(distance * std::cos(r), -distance * std::sin(r));
}

/** A shifted copy of @a mask, zero where it comes from outside. */
QVector<float> shifted(const QVector<float> &mask, int w, int h, QPointF by)
{
    const int dx = int(std::lround(by.x()));
    const int dy = int(std::lround(by.y()));
    if (dx == 0 && dy == 0)
        return mask;
    QVector<float> out(size_t(w) * h, 0.0f);
    for (int y = 0; y < h; ++y) {
        const int sy = y - dy;
        if (sy < 0 || sy >= h)
            continue;
        for (int x = 0; x < w; ++x) {
            const int sx = x - dx;
            if (sx < 0 || sx >= w)
                continue;
            out[size_t(y) * w + x] = mask.at(size_t(sy) * w + sx);
        }
    }
    return out;
}

/** Blur a mask by borrowing the image blur: one allocation, but it keeps a
 *  single blur implementation rather than a second one for masks. */
QVector<float> blurMask(const QVector<float> &mask, int w, int h, qreal radius)
{
    if (radius <= 0)
        return mask;
    QImage tmp = tint(mask, w, h, Qt::white, 1.0);
    blur(tmp, radius);
    return alphaOf(tmp);
}

/** t remapped through the bevel profile @a which: 0 Round, 1 Linear,
 *  2 Concave, 3 Two Step, 4 Ridge. */
qreal profiled(qreal t, int which)
{
    t = clamp01(t);
    switch (which) {
    case 1:
        return t;
    case 2:
        return 1.0 - std::sqrt(qMax(0.0, 1.0 - t * t));
    case 3:
        return t < 0.5 ? t * 0.5 : 0.25 + (t - 0.5) * 1.5;
    case 4:
        return t < 0.5 ? t * 2.0 : (1.0 - t) * 2.0;
    default:
        return std::sqrt(qMax(0.0, 1.0 - (1.0 - t) * (1.0 - t)));
    }
}

/** Value noise with bilinear interpolation, for the 3D effect's texture. Hash
 *  based rather than a stored table, so the same object textures identically
 *  every repaint and in every export — a texture that shimmers between frames
 *  is worse than no texture. */
qreal valueNoise(qreal x, qreal y)
{
    auto hash = [](int a, int b) {
        quint32 h = quint32(a) * 374761393u + quint32(b) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return qreal((h ^ (h >> 16)) & 0xffffu) / 65535.0;
    };
    const int xi = int(std::floor(x)), yi = int(std::floor(y));
    const qreal fx = x - xi, fy = y - yi;
    const qreal sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const qreal a = hash(xi, yi), b = hash(xi + 1, yi);
    const qreal c = hash(xi, yi + 1), d = hash(xi + 1, yi + 1);
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

// ------------------------------------------------------- the effects ------

void applyDropShadow(QImage &layer, const Effect &e, qreal s)
{
    const int w = layer.width(), h = layer.height();
    QVector<float> mask = blurMask(alphaOf(layer), w, h, e.value(QStringLiteral("blur")) * s);

    // "Contoured" (g. 128): the blurred falloff pushed towards a hard edge, so
    // the shadow gets a defined rim instead of an even gradient. "Variable
    // intensity" is the gain on top of it.
    const qreal contour = e.value(QStringLiteral("contour")) / 100.0;
    const qreal gain = 1.0 + e.value(QStringLiteral("intensity")) / 100.0 * 3.0;
    if (contour > 0 || gain != 1.0) {
        for (float &v : mask) {
            qreal a = clamp01(qreal(v) * gain);
            if (contour > 0) {
                const qreal hard = a > 0.001 ? 1.0 : 0.0;
                const qreal step = a * a * (3 - 2 * a);
                a = a + (step * (1 - contour) + hard * contour - a) * contour;
            }
            v = float(clamp01(a));
        }
    }

    mask = shifted(mask, w, h,
                   offsetFor(e.value(QStringLiteral("distance")) * s,
                             e.value(QStringLiteral("angle"))));
    compositeUnder(layer,
                   tint(mask, w, h, e.colour, e.value(QStringLiteral("opacity")) / 100.0));
}

void applyInnerShadow(QImage &layer, const Effect &e, qreal s)
{
    const int w = layer.width(), h = layer.height();
    const QVector<float> alpha = alphaOf(layer);
    QVector<float> inv(alpha.size());
    for (int i = 0; i < alpha.size(); ++i)
        inv[i] = 1.0f - alpha.at(i);

    inv = shifted(inv, w, h,
                  offsetFor(e.value(QStringLiteral("distance")) * s,
                            e.value(QStringLiteral("angle"))));
    inv = blurMask(inv, w, h, e.value(QStringLiteral("blur")) * s);
    // Clipped to the object: an inner shadow that leaked outside would just be
    // a badly aimed drop shadow.
    for (int i = 0; i < inv.size(); ++i)
        inv[i] *= alpha.at(i);
    compositeOver(layer, tint(inv, w, h, e.colour, e.value(QStringLiteral("opacity")) / 100.0));
}

void applyGlow(QImage &layer, const Effect &e, qreal s, bool inner)
{
    const int w = layer.width(), h = layer.height();
    const QVector<float> alpha = alphaOf(layer);
    QVector<float> mask(alpha.size());
    for (int i = 0; i < alpha.size(); ++i)
        mask[i] = inner ? 1.0f - alpha.at(i) : alpha.at(i);

    mask = blurMask(mask, w, h, e.value(QStringLiteral("radius")) * s);
    const qreal gain = 1.0 + e.value(QStringLiteral("intensity")) / 100.0 * 3.0;
    for (int i = 0; i < mask.size(); ++i) {
        qreal v = clamp01(qreal(mask.at(i)) * gain);
        if (inner)
            v *= alpha.at(i);
        mask[i] = float(v);
    }

    const QImage glow = tint(mask, w, h, e.colour, e.value(QStringLiteral("opacity")) / 100.0);
    if (inner)
        compositeOver(layer, glow);
    else
        compositeUnder(layer, glow);
}

void applyFeather(QImage &layer, const Effect &e, qreal s, const QRectF &artwork)
{
    const qreal size = e.value(QStringLiteral("size")) * s;
    if (size <= 0)
        return;
    const int w = layer.width();
    const QVector<float> d = distanceField(layer);
    const qreal cutoff = e.value(QStringLiteral("cutoff")) / 100.0;
    const qreal gradient = e.value(QStringLiteral("gradient")) / 100.0;
    const qreal dir = qDegreesToRadians(e.value(QStringLiteral("direction")));
    const QPointF axis(std::cos(dir), -std::sin(dir));
    // The gradient feather is a feather whose *size* varies across the object,
    // which is why the projection is onto the artwork box rather than onto the
    // padded layer: padding must not change where the gradient starts.
    const qreal span = qAbs(axis.x()) * artwork.width() + qAbs(axis.y()) * artwork.height();
    const QPointF centre = artwork.center();

    scaleAlpha(layer, [&](int x, int y) {
        qreal reach = size;
        if (gradient > 0 && span > 0) {
            const qreal t = clamp01(0.5
                                    + (QPointF::dotProduct(QPointF(x, y) - centre, axis)) / span);
            reach = size * (1.0 - gradient + gradient * t);
        }
        if (reach <= 0)
            return 1.0;
        // Inside the shape d is negative; fade from the edge inwards.
        const qreal inside = -qreal(d.at(size_t(y) * w + x));
        const qreal t = clamp01(inside / reach);
        // Cutoff moves the half-way point, so a feather can be a soft haze or
        // a near-hard edge that only takes the last pixel off.
        const qreal shaped = cutoff > 0 ? std::pow(t, 1.0 + cutoff * 4.0) : t;
        return shaped * shaped * (3 - 2 * shaped);
    });
}

void applyOutline(QImage &layer, const Effect &e, qreal s)
{
    const qreal width = e.value(QStringLiteral("width")) * s;
    if (width <= 0)
        return;
    const int w = layer.width(), h = layer.height();
    const QVector<float> d = distanceField(layer);
    const int position = int(std::lround(e.value(QStringLiteral("position")))); // 0 out 1 centre 2 in

    QVector<float> mask(size_t(w) * h, 0.0f);
    for (int i = 0; i < mask.size(); ++i) {
        const qreal dist = qreal(d.at(i));
        qreal v = 0;
        if (position == 2)
            v = (dist <= 0 && dist >= -width) ? qMin(1.0, (width - qAbs(dist)) + 0.5) : 0.0;
        else if (position == 1)
            v = qBound(0.0, width / 2 - qAbs(dist) + 0.5, 1.0);
        else
            v = qBound(0.0, width - dist + 0.5, 1.0);
        mask[i] = float(clamp01(v));
    }

    const QImage ring = tint(mask, w, h, e.colour, e.value(QStringLiteral("opacity")) / 100.0);
    // Outside goes under so the object keeps its own edge; centre and inside go
    // over, because that is the whole point of them.
    if (position == 0)
        compositeUnder(layer, ring);
    else
        compositeOver(layer, ring);
}

void applyColourFill(QImage &layer, const Effect &e, qreal)
{
    const qreal mix = qBound(0.0, e.value(QStringLiteral("opacity")) / 100.0, 1.0);
    if (mix <= 0)
        return;
    const QVector<float> alpha = alphaOf(layer);
    const QImage flat = tint(alpha, layer.width(), layer.height(), e.colour, mix);
    compositeOver(layer, flat);
}

void applyReflection(QImage &layer, const Effect &e, qreal s, const QRectF &artwork)
{
    const qreal opacity = e.value(QStringLiteral("opacity")) / 100.0;
    const qreal length = e.value(QStringLiteral("length")) / 100.0;
    if (opacity <= 0 || length <= 0)
        return;
    const qreal gap = e.value(QStringLiteral("gap")) * s;
    const qreal ripple = e.value(QStringLiteral("ripple")) * s;
    const qreal period = qMax(1.0, e.value(QStringLiteral("period")) * s);

    // mirrored() and not flipped(): QImage::flipped() arrived in Qt 6.9, and
    // the floor this project declares is 6.8 (app/CMakeLists.txt), which is
    // what Debian 13 ships and therefore what the `.deb` is built against.
    // The two are the same operation; only one of them compiles at the floor.
    QImage mirror = layer.mirrored(false, true);
    // After mirroring, the artwork's bottom edge is at this y in the mirror.
    const qreal mirrorTop = qreal(layer.height()) - artwork.bottom();
    const qreal fade = qMax(1.0, artwork.height() * length);
    scaleAlpha(mirror, [&](int, int y) {
        const qreal below = qreal(y) - mirrorTop;
        if (below < 0)
            return 0.0;
        return opacity * clamp01(1.0 - below / fade);
    });

    QImage placed = blank(layer);
    QPainter p(&placed);
    const qreal dy = artwork.bottom() + gap - mirrorTop;
    if (ripple <= 0) {
        p.drawImage(QPointF(0, dy), mirror);
    } else {
        // A ripple is a per-row horizontal displacement, so it has to be drawn
        // row by row; a transform cannot express it.
        for (int y = 0; y < mirror.height(); ++y) {
            const qreal phase = (qreal(y) - mirrorTop) / period * 2 * M_PI;
            const qreal dx = ripple * std::sin(phase);
            p.drawImage(QPointF(dx, dy + y), mirror.copy(0, y, mirror.width(), 1));
        }
    }
    p.end();
    compositeUnder(layer, placed);
}

void applyTrail(QImage &layer, const Effect &e, qreal s)
{
    const int copies = qBound(1, int(std::lround(e.value(QStringLiteral("copies")))), 20);
    const qreal step = e.value(QStringLiteral("distance")) * s;
    const qreal opacity = e.value(QStringLiteral("opacity")) / 100.0;
    if (step <= 0 || opacity <= 0)
        return;
    const QPointF dir = offsetFor(1.0, e.value(QStringLiteral("angle")));
    const qreal blurBy = e.value(QStringLiteral("blur")) * s;

    QImage trail = blank(layer);
    QPainter p(&trail);
    // Back to front, so the faintest copy is furthest away and the nearest one
    // is drawn last and reads as attached to the object.
    for (int i = copies; i >= 1; --i) {
        const qreal t = qreal(i) / qreal(copies);
        QImage ghost = layer;
        if (blurBy > 0)
            blur(ghost, blurBy * t);
        p.setOpacity(opacity * (1.0 - t + 1.0 / copies));
        p.drawImage(dir * (step * i), ghost);
    }
    p.end();
    compositeUnder(layer, trail);
}

/** The height map and its lighting, shared by Bevel, Emboss and 3D. Returns
 *  the diffuse term in [-1, 1] per pixel: positive is lit, negative is in
 *  shadow. */
QVector<float> lighting(const QImage &layer, const QVector<float> &height, qreal angle,
                        qreal elevation)
{
    const int w = layer.width(), h = layer.height();
    const qreal a = qDegreesToRadians(angle);
    const qreal el = qDegreesToRadians(elevation);
    const QVector<qreal> L = {std::cos(a) * std::cos(el), -std::sin(a) * std::cos(el),
                              std::sin(el)};

    QVector<float> out(size_t(w) * h, 0.0f);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int xm = qMax(0, x - 1), xp = qMin(w - 1, x + 1);
            const int ym = qMax(0, y - 1), yp = qMin(h - 1, y + 1);
            const qreal gx = qreal(height.at(size_t(y) * w + xp))
                    - qreal(height.at(size_t(y) * w + xm));
            const qreal gy = qreal(height.at(size_t(yp) * w + x))
                    - qreal(height.at(size_t(ym) * w + x));
            // The surface normal of a height field is (-dh/dx, -dh/dy, 1).
            const qreal nx = -gx, ny = -gy, nz = 1.0;
            const qreal len = std::sqrt(nx * nx + ny * ny + nz * nz);
            const qreal dot = (nx * L.at(0) + ny * L.at(1) + nz * L.at(2)) / len;
            // Flat ground faces straight up, so subtract what a flat surface
            // would receive: an unbevelled interior must come out unchanged.
            out[size_t(y) * w + x] = float(qBound(-1.0, (dot - L.at(2)) * 4.0, 1.0));
        }
    }
    return out;
}

/** The inside-the-shape height map: 0 at the edge rising to 1 at @a depth in,
 *  through the chosen profile. */
QVector<float> heightMap(const QImage &layer, qreal depth, int profile, qreal soften)
{
    const int w = layer.width(), h = layer.height();
    const QVector<float> d = distanceField(layer);
    QVector<float> height(size_t(w) * h, 0.0f);
    const qreal dd = qMax(0.5, depth);
    for (int i = 0; i < height.size(); ++i) {
        const qreal inside = -qreal(d.at(i));
        height[i] = inside <= 0 ? 0.0f : float(profiled(inside / dd, profile));
    }
    return soften > 0 ? blurMask(height, w, h, soften) : height;
}

void applyBevel(QImage &layer, const Effect &e, qreal s)
{
    const int w = layer.width(), h = layer.height();
    const qreal strength = e.value(QStringLiteral("strength")) / 100.0;
    if (strength <= 0)
        return;
    const QVector<float> height =
            heightMap(layer, e.value(QStringLiteral("depth")) * s,
                      int(std::lround(e.value(QStringLiteral("profile")))),
                      e.value(QStringLiteral("soften")) * s);
    const QVector<float> lit = lighting(layer, height, e.value(QStringLiteral("angle")), 45);
    const QVector<float> alpha = alphaOf(layer);

    QVector<float> highlight(size_t(w) * h, 0.0f), shade(size_t(w) * h, 0.0f);
    for (int i = 0; i < lit.size(); ++i) {
        const qreal v = qreal(lit.at(i)) * strength * qreal(alpha.at(i));
        if (v > 0)
            highlight[i] = float(v);
        else
            shade[i] = float(-v);
    }
    compositeOver(layer, tint(highlight, w, h, Qt::white, 1.0));
    compositeOver(layer, tint(shade, w, h, Qt::black, 1.0));
}

void applyEmboss(QImage &layer, const Effect &e, qreal s)
{
    const int w = layer.width(), h = layer.height();
    const qreal strength = e.value(QStringLiteral("strength")) / 100.0;
    const qreal flatten = e.value(QStringLiteral("flatten")) / 100.0;
    const QVector<float> height = heightMap(layer, e.value(QStringLiteral("depth")) * s, 0,
                                            qMax(0.5, e.value(QStringLiteral("depth")) * s / 3));
    const QVector<float> lit = lighting(layer, height, e.value(QStringLiteral("angle")), 30);
    const QVector<float> alpha = alphaOf(layer);

    // Emboss flattens the fill towards neutral grey and shows the relief:
    // that is the difference from Bevel, which lights the fill it is given.
    if (flatten > 0)
        compositeOver(layer, tint(alpha, w, h, QColor(0x80, 0x80, 0x80), flatten));

    QVector<float> highlight(size_t(w) * h, 0.0f), shade(size_t(w) * h, 0.0f);
    for (int i = 0; i < lit.size(); ++i) {
        const qreal v = qreal(lit.at(i)) * strength * qreal(alpha.at(i));
        if (v > 0)
            highlight[i] = float(v);
        else
            shade[i] = float(-v);
    }
    compositeOver(layer, tint(highlight, w, h, Qt::white, 1.0));
    compositeOver(layer, tint(shade, w, h, Qt::black, 1.0));
}

void applyThreeD(QImage &layer, const Effect &e, qreal s)
{
    const int w = layer.width(), h = layer.height();
    const qreal strength = e.value(QStringLiteral("strength")) / 100.0;
    const qreal ambient = e.value(QStringLiteral("ambient")) / 100.0;
    const qreal gloss = e.value(QStringLiteral("gloss")) / 100.0;
    const qreal texture = e.value(QStringLiteral("texture")) / 100.0;
    const qreal grain = qMax(1.0, e.value(QStringLiteral("grain")) * s);
    const qreal pattern = e.value(QStringLiteral("pattern")) / 100.0;

    QVector<float> height =
            heightMap(layer, e.value(QStringLiteral("depth")) * s,
                      int(std::lround(e.value(QStringLiteral("profile")))),
                      e.value(QStringLiteral("soften")) * s);

    // Texture and pattern depth both perturb the same height map, which is
    // what makes them live alongside the bevel profile rather than fighting it:
    // texture is noise, pattern is a regular relief.
    if (texture > 0 || pattern > 0) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float &v = height[size_t(y) * w + x];
                if (v <= 0.0f)
                    continue;
                qreal d = 0;
                if (texture > 0)
                    d += (valueNoise(x / grain, y / grain) - 0.5) * texture;
                if (pattern > 0)
                    d += 0.5 * pattern
                            * std::sin(x / grain * 2 * M_PI) * std::sin(y / grain * 2 * M_PI);
                v = float(qBound(0.0, qreal(v) + d, 1.5));
            }
        }
    }

    const qreal elevation = e.value(QStringLiteral("elevation"));
    const QVector<float> lit = lighting(layer, height, e.value(QStringLiteral("angle")), elevation);
    const QVector<float> alpha = alphaOf(layer);

    QVector<float> highlight(size_t(w) * h, 0.0f), shade(size_t(w) * h, 0.0f);
    for (int i = 0; i < lit.size(); ++i) {
        const qreal a = qreal(alpha.at(i));
        if (a <= 0)
            continue;
        const qreal v = qreal(lit.at(i));
        // Ambient lifts the whole interior; the specular term is the gloss.
        const qreal diffuse = qMax(0.0, v) * strength;
        const qreal spec = gloss > 0 ? std::pow(qMax(0.0, v), 8.0) * gloss : 0.0;
        const qreal up = qBound(0.0, (diffuse + spec + ambient * qreal(height.at(i)) * 0.5), 1.0);
        if (v >= 0)
            highlight[i] = float(up * a);
        else
            shade[i] = float(qMin(1.0, -v * strength) * a);
    }
    compositeOver(layer, tint(highlight, w, h, e.colour, 1.0));
    compositeOver(layer, tint(shade, w, h, Qt::black, 1.0));
}

} // namespace

// ------------------------------------------------------------------ kinds ---

QString kindName(Kind k)
{
    return QString::fromLatin1(info(k).name);
}

QString kindLabel(Kind k)
{
    return QString::fromLatin1(info(k).label);
}

QString kindIcon(Kind k)
{
    // camelCase -> kebab-case, which is the icon set's naming convention.
    QString out;
    for (QChar ch : kindName(k)) {
        if (ch.isUpper()) {
            out += QLatin1Char('-');
            out += ch.toLower();
        } else {
            out += ch;
        }
    }
    return QStringLiteral("fx-") + out;
}

bool kindFromName(const QString &name, Kind *out)
{
    for (const KindInfo &i : kKinds) {
        if (name == QLatin1String(i.name)) {
            if (out)
                *out = i.kind;
            return true;
        }
    }
    return false;
}

const QVector<Kind> &allKinds()
{
    static const QVector<Kind> all = [] {
        QVector<Kind> v;
        for (const KindInfo &i : kKinds)
            v.push_back(i.kind);
        return v;
    }();
    return all;
}

const QVector<Param> &schema(Kind k)
{
    static const QVector<Param> empty;
    const auto it = schemas().constFind(k);
    return it == schemas().constEnd() ? empty : *it;
}

const Param *param(Kind k, const QString &key)
{
    for (const Param &p : schema(k)) {
        if (p.key == key)
            return &p;
    }
    return nullptr;
}

bool hasColour(Kind k)
{
    return info(k).colour;
}

QColor defaultColour(Kind k)
{
    return QColor::fromRgba(info(k).defaultColour);
}

// ----------------------------------------------------------------- effect ---

bool Effect::operator==(const Effect &o) const
{
    return kind == o.kind && enabled == o.enabled && colour == o.colour && params == o.params;
}

qreal Effect::value(const QString &key) const
{
    const auto it = params.constFind(key);
    if (it != params.constEnd())
        return *it;
    const Param *p = param(kind, key);
    return p ? p->def : 0.0;
}

void Effect::set(const QString &key, qreal v)
{
    const Param *p = param(kind, key);
    if (p)
        v = qBound(p->min, v, p->max);
    params.insert(key, v);
}

void Effect::reset()
{
    params.clear();
    colour = defaultColour(kind);
}

Effect Effect::make(Kind k)
{
    Effect e;
    e.kind = k;
    e.colour = defaultColour(k);
    return e;
}

QString describe(const Effect &e)
{
    QStringList bits;
    const QVector<Param> &ps = schema(e.kind);
    for (int i = 0; i < ps.size() && i < 3; ++i) {
        const Param &p = ps.at(i);
        const qreal v = e.value(p.key);
        if (p.suffix.isEmpty())
            bits << QString::number(v, 'g', 3);
        else
            bits << QString::number(v, 'f', p.isLength ? 1 : 0) + p.suffix;
    }
    if (bits.isEmpty())
        return kindLabel(e.kind);
    return QStringLiteral("%1 — %2").arg(kindLabel(e.kind), bits.join(QStringLiteral(", ")));
}

// ---------------------------------------------------------------- padding ---

QMarginsF padding(const QVector<Effect> &stack, QSizeF localSize)
{
    QMarginsF m(0, 0, 0, 0);
    auto grow = [&m](qreal all) { m += QMarginsF(all, all, all, all); };

    for (const Effect &e : stack) {
        if (!e.enabled)
            continue;
        switch (e.kind) {
        case Kind::DropShadow:
            grow(e.value(QStringLiteral("distance")) + e.value(QStringLiteral("blur")) * 2 + 2);
            break;
        case Kind::OuterGlow:
            grow(e.value(QStringLiteral("radius")) * 2 + 2);
            break;
        case Kind::Blur:
            grow(e.value(QStringLiteral("radius")) * 2 + 2);
            break;
        case Kind::Outline:
            grow(e.value(QStringLiteral("width")) + 2);
            break;
        case Kind::Trail:
            grow(e.value(QStringLiteral("distance")) * e.value(QStringLiteral("copies"))
                 + e.value(QStringLiteral("blur")) * 2 + 2);
            break;
        case Kind::Reflection: {
            // The one effect whose reach is a fraction of the object itself,
            // which is why padding() has to be told the size.
            const qreal reach = localSize.height() * e.value(QStringLiteral("length")) / 100.0
                    + e.value(QStringLiteral("gap")) + 2;
            m += QMarginsF(e.value(QStringLiteral("ripple")) + 1, 0,
                           e.value(QStringLiteral("ripple")) + 1, reach);
            break;
        }
        case Kind::ThreeD:
            grow(e.value(QStringLiteral("soften")) * 2 + 2);
            break;
        case Kind::InnerShadow:
        case Kind::InnerGlow:
        case Kind::Bevel:
        case Kind::Emboss:
        case Kind::Feather:
        case Kind::ColourFill:
            // Inside-only: they cannot paint past the object's own alpha.
            break;
        }
    }
    return m;
}

bool active(const QVector<Effect> &stack)
{
    for (const Effect &e : stack) {
        if (e.enabled)
            return true;
    }
    return false;
}

// ----------------------------------------------------------------- render ---

void apply(QImage &layer, const QVector<Effect> &stack, qreal scale, const QRectF &artwork)
{
    if (layer.isNull() || layer.width() < 1 || layer.height() < 1)
        return;
    if (layer.format() != QImage::Format_ARGB32_Premultiplied)
        layer = layer.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const qreal s = scale > 0 ? scale : 1.0;

    for (const Effect &e : stack) {
        if (!e.enabled)
            continue;
        switch (e.kind) {
        case Kind::DropShadow:
            applyDropShadow(layer, e, s);
            break;
        case Kind::InnerShadow:
            applyInnerShadow(layer, e, s);
            break;
        case Kind::OuterGlow:
            applyGlow(layer, e, s, false);
            break;
        case Kind::InnerGlow:
            applyGlow(layer, e, s, true);
            break;
        case Kind::Bevel:
            applyBevel(layer, e, s);
            break;
        case Kind::Emboss:
            applyEmboss(layer, e, s);
            break;
        case Kind::Blur:
            blur(layer, e.value(QStringLiteral("radius")) * s);
            break;
        case Kind::Feather:
            applyFeather(layer, e, s, artwork);
            break;
        case Kind::Outline:
            applyOutline(layer, e, s);
            break;
        case Kind::ColourFill:
            applyColourFill(layer, e, s);
            break;
        case Kind::Reflection:
            applyReflection(layer, e, s, artwork);
            break;
        case Kind::Trail:
            applyTrail(layer, e, s);
            break;
        case Kind::ThreeD:
            applyThreeD(layer, e, s);
            break;
        }
    }
}

// ------------------------------------------------------------- primitives ---

void blur(QImage &img, qreal radius)
{
    if (radius <= 0 || img.isNull())
        return;
    if (img.format() != QImage::Format_ARGB32_Premultiplied)
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int boxes[3];
    boxesForGauss(radius / 2.0, boxes);
    for (int i = 0; i < 3; ++i) {
        const int r = (boxes[i] - 1) / 2;
        boxPass(img, r, true);
        boxPass(img, r, false);
    }
}

QVector<float> distanceField(const QImage &img)
{
    const int w = img.width();
    const int h = img.height();
    const float blank = noSeed(w, h);
    QVector<float> toInside(size_t(w) * h), toOutside(size_t(w) * h);
    QVector<bool> inside(size_t(w) * h);

    for (int y = 0; y < h; ++y) {
        const QRgb *s = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const bool in = qAlpha(s[x]) >= 128;
            inside[size_t(y) * w + x] = in;
            toInside[size_t(y) * w + x] = in ? 0.0f : blank;
            toOutside[size_t(y) * w + x] = in ? blank : 0.0f;
        }
    }
    squaredDistance(toInside, w, h);
    squaredDistance(toOutside, w, h);

    QVector<float> out(size_t(w) * h);
    for (int i = 0; i < out.size(); ++i) {
        // Half a pixel off each side puts the zero crossing on the edge rather
        // than on the first pixel inside it.
        out[i] = inside.at(i) ? -(std::sqrt(toOutside.at(i)) - 0.5f)
                              : (std::sqrt(toInside.at(i)) - 0.5f);
    }
    return out;
}

} // namespace Fx
