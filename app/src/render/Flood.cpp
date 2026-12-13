#include "Flood.h"

#include "doc/Trace.h"
#include "geom/Geom.h"
#include "render/Scene.h"

#include <QPainter>
#include <QQueue>

#include <functional>

#include <cmath>

using Doc::Document;
using Doc::Layer;
using Doc::Node;
using Doc::Page;
using Doc::Paint;
using Doc::PathCmd;
using Doc::Stroke;

namespace Flood {

namespace {

/** The sample grid's longest side. A 1px Feature Size over an A0 page would
 *  otherwise be a 92-megapixel render for one click; the same ceiling §13.12
 *  puts on a pattern tile, and for the same reason. */
constexpr int kMaxSamples = 4096;

/** Chebyshev distance between two colours, 0–255: the largest difference on any
 *  of the three channels.
 *
 *  Chebyshev and not Euclidean because the guide describes Tolerance as "the
 *  difference from the starting pixel" on a 0–100 scale, and a channel-wise
 *  maximum is the reading under which 50 means "half a channel" rather than
 *  "half of a diagonal nobody can picture". */
inline int difference(QRgb a, QRgb b)
{
    return qMax(qMax(qAbs(qRed(a) - qRed(b)), qAbs(qGreen(a) - qGreen(b))),
                qAbs(qBlue(a) - qBlue(b)));
}

/** Distance from every cell to the nearest cell @a set answers true for, in
 *  cells. Two chamfer passes with 1 and √2, which is within 4% of Euclidean —
 *  far closer than one sample, which is the unit Inflate is rounded to anyway.
 *
 *  @a outsideIsSet treats everything beyond the grid as a member, so an erosion
 *  pulls away from the page edge as well as from the ink. Without it a flood
 *  that reaches the edge keeps a straight side no Deflate can move. */
QVector<float> chamfer(int w, int h, const std::function<bool(int)> &set, bool outsideIsSet)
{
    const float big = float(w + h) * 2;
    QVector<float> d(w * h, big);
    const float edge = outsideIsSet ? 0.0f : big;

    for (int i = 0; i < w * h; ++i) {
        if (set(i))
            d[i] = 0;
    }
    const float diag = std::sqrt(2.0f);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float v = d.at(y * w + x);
            const auto take = [&v](float other, float cost) { v = qMin(v, other + cost); };
            take(x > 0 ? d.at(y * w + x - 1) : edge, 1);
            take(y > 0 ? d.at((y - 1) * w + x) : edge, 1);
            take(x > 0 && y > 0 ? d.at((y - 1) * w + x - 1) : edge, diag);
            take(x + 1 < w && y > 0 ? d.at((y - 1) * w + x + 1) : edge, diag);
            d[y * w + x] = v;
        }
    }
    for (int y = h - 1; y >= 0; --y) {
        for (int x = w - 1; x >= 0; --x) {
            float v = d.at(y * w + x);
            const auto take = [&v](float other, float cost) { v = qMin(v, other + cost); };
            take(x + 1 < w ? d.at(y * w + x + 1) : edge, 1);
            take(y + 1 < h ? d.at((y + 1) * w + x) : edge, 1);
            take(x + 1 < w && y + 1 < h ? d.at((y + 1) * w + x + 1) : edge, diag);
            take(x > 0 && y + 1 < h ? d.at((y + 1) * w + x - 1) : edge, diag);
            d[y * w + x] = v;
        }
    }
    return d;
}

} // namespace

QPointF Canvas::toDoc(QPointF sample) const
{
    return rect.topLeft() + QPointF(sample.x() * step, sample.y() * step);
}

QPoint Canvas::toSample(QPointF doc) const
{
    const QPointF local = (doc - rect.topLeft()) / step;
    return QPoint(int(std::floor(local.x())), int(std::floor(local.y())));
}

Canvas look(const Document &d, const Options &opt)
{
    Canvas c;
    const Page *page = d.page();
    if (!page)
        return c;

    // The page and nothing else. A flood has to be bounded by something, and
    // the page edge is the one boundary every drawing has — clicking the paper
    // outside a closed shape then floods the paper, which is the honest answer
    // rather than a region that runs to wherever the pasteboard happens to end.
    c.rect = page->rect();
    c.step = qBound(1.0, opt.featureSize, 40.0);
    int w = qMax(1, qRound(c.rect.width() / c.step));
    int h = qMax(1, qRound(c.rect.height() / c.step));
    if (w > kMaxSamples || h > kMaxSamples) {
        c.step *= qreal(qMax(w, h)) / kMaxSamples;
        w = qMax(1, qRound(c.rect.width() / c.step));
        h = qMax(1, qRound(c.rect.height() / c.step));
    }

    // §7.13 #4's Sample. Current layer is a copy of the document with the other
    // layers switched off, so it goes through the *same* scene walk rather than
    // a second one that could disagree with the screen about what is visible.
    const Document *source = &d;
    Document oneLayer;
    if (!opt.allLayers) {
        oneLayer = d;
        if (Page *p = oneLayer.page()) {
            for (int i = 0; i < p->layers.size(); ++i)
                p->layers[i].visible = (i == p->activeLayer);
        }
        source = &oneLayer;
    }

    c.pixels = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
    if (c.pixels.isNull())
        return Canvas();
    c.pixels.fill(Qt::white); // the paper, which is part of what the eye sees

    QPainter p(&c.pixels);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    // The same scene walk as the screen and the PNG export, with a different
    // base matrix (FORMATS §9) — so a flood cannot find an edge the canvas is
    // not showing.
    QTransform base;
    base.scale(1.0 / c.step, 1.0 / c.step);
    base.translate(-c.rect.x(), -c.rect.y());
    if (const Page *shown = source->page())
        Scene::paintPage(&p, *source, *shown, base);
    p.end();
    return c;
}

QImage region(const Canvas &c, QPointF docPoint, const Options &opt)
{
    if (c.isNull())
        return QImage();
    const int w = c.pixels.width(), h = c.pixels.height();
    const QPoint seed = c.toSample(docPoint);
    if (seed.x() < 0 || seed.y() < 0 || seed.x() >= w || seed.y() >= h)
        return QImage();

    const auto rgbAt = [&c](int x, int y) {
        return reinterpret_cast<const QRgb *>(c.pixels.constScanLine(y))[x];
    };
    const QRgb want = rgbAt(seed.x(), seed.y());
    const int limit = qRound(qBound(0.0, opt.tolerance, 100.0) / 100.0 * 255.0);

    QVector<quint8> in(w * h, 0);
    QQueue<int> queue;
    queue.enqueue(seed.y() * w + seed.x());
    in[seed.y() * w + seed.x()] = 1;
    while (!queue.isEmpty()) {
        const int i = queue.dequeue();
        const int x = i % w, y = i / w;
        static const int dx[4] = {1, -1, 0, 0};
        static const int dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
            const int nx = x + dx[k], ny = y + dy[k];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                continue;
            const int j = ny * w + nx;
            if (in.at(j))
                continue;
            // Every pixel is measured against the one under the pointer, not
            // against its own neighbour: the guide says "difference to the
            // starting pixel", and a neighbour-to-neighbour test creeps across
            // a gradient until it has flooded the whole page.
            if (difference(rgbAt(nx, ny), want) > limit)
                continue;
            in[j] = 1;
            queue.enqueue(j);
        }
    }

    // §7.13 #3's Inflate / Deflate, in document pixels and so in samples after
    // the division. Rounded to the grid, which is Feature Size's business.
    const qreal px = qBound(-20.0, opt.inflate, 20.0);
    const float r = float(qAbs(px) / c.step);
    if (r >= 0.5f) {
        const QVector<quint8> seedSet = in;
        if (px > 0) {
            const QVector<float> d = chamfer(
                    w, h, [&seedSet](int i) { return seedSet.at(i) != 0; }, false);
            for (int i = 0; i < w * h; ++i) {
                if (d.at(i) <= r)
                    in[i] = 1;
            }
        } else {
            const QVector<float> d = chamfer(
                    w, h, [&seedSet](int i) { return seedSet.at(i) == 0; }, true);
            for (int i = 0; i < w * h; ++i) {
                if (d.at(i) <= r)
                    in[i] = 0;
            }
        }
    }

    QImage mask(w, h, QImage::Format_Alpha8);
    if (mask.isNull())
        return QImage();
    for (int y = 0; y < h; ++y) {
        uchar *row = mask.scanLine(y);
        for (int x = 0; x < w; ++x)
            row[x] = in.at(y * w + x) ? 255 : 0;
    }
    return mask;
}

Node shape(const Canvas &c, const QImage &mask, const Paint &fill, const Stroke &stroke,
           const Options &opt)
{
    Node n;
    n.type = Doc::NodeType::Path;
    n.name = QStringLiteral("Flood");
    n.evenOdd = true; // a flooded ring has a hole in it
    n.fill = fill;
    if (opt.applyLineStyle) {
        n.stroke = stroke;
    } else {
        n.stroke.paint = Paint::none();
    }
    if (mask.isNull() || c.isNull())
        return n;

    const int w = mask.width(), h = mask.height();
    QVector<QPoint> pixels;
    for (int y = 0; y < h; ++y) {
        const uchar *row = mask.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            if (row[x])
                pixels.push_back(QPoint(x, y));
        }
    }
    if (pixels.isEmpty())
        return n;

    const auto inside = [&mask, w, h](int x, int y) {
        return x >= 0 && y >= 0 && x < w && y < h && mask.constScanLine(y)[x] != 0;
    };
    // The grid is the accuracy dial, so the simplifier is left near-exact on
    // it: three quarters of a sample, which drops the staircase and keeps every
    // corner the samples actually saw.
    Trace::Fit fit;
    fit.tolerance = 0.75;
    const QVector<PathCmd> cmds = Trace::traceRegion(w, h, pixels, inside, fit);

    // Into document coordinates, baked rather than carried in the node's
    // transform: a flood is placed where it was found, and a shape whose local
    // space is the sample grid would node-edit in sample units.
    n.cmds.reserve(cmds.size());
    for (const PathCmd &in : cmds) {
        PathCmd out = in;
        // A `Z` carries no point, and giving it one is how a path stops
        // round-tripping exactly: `.jai` writes no x/y for a close and reads
        // the field back as the origin (FORMATS §13.8).
        if (in.k != 'Z')
            out.p = c.toDoc(in.p);
        if (in.k == 'C') {
            out.c1 = c.toDoc(in.c1);
            out.c2 = c.toDoc(in.c2);
        }
        n.cmds.push_back(out);
    }
    return n;
}

Node at(const Document &d, QPointF docPoint, const Paint &fill, const Stroke &stroke,
        const Options &opt)
{
    const Canvas c = look(d, opt);
    return shape(c, region(c, docPoint, opt), fill, stroke, opt);
}

} // namespace Flood
