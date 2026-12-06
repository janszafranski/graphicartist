#include "Trace.h"

#include "Curve.h"
#include "Raster.h"

#include <QHash>
#include <QQueue>
#include <QtMath>

#include <algorithm>

using namespace Doc;

namespace Trace {

namespace {

inline int luma(QRgb c)
{
    return (qRed(c) * 77 + qGreen(c) * 151 + qBlue(c) * 28) >> 8;
}

// ------------------------------------------------------------- quantisation ---

/** A distinct colour and how many pixels wear it. Median cut runs over these
 *  rather than over the raw pixels: a flat logo is three colours repeated ten
 *  thousand times each, and splitting *that* list at its median index cuts
 *  through the middle of one uniform cluster and loses another colour
 *  entirely. Weighting by count splits where the picture's colours actually
 *  divide. */
struct Bucket
{
    QRgb colour = 0;
    qint64 count = 0;
};

/** One box of the median cut: a set of buckets and the channel ranges they
 *  span. Splitting on the widest channel is what keeps the palette's entries
 *  where the picture's colours are, rather than on a fixed grid. */
struct Box
{
    QVector<Bucket> buckets;
    int rMin = 255, rMax = 0, gMin = 255, gMax = 0, bMin = 255, bMax = 0;

    void measure()
    {
        rMin = gMin = bMin = 255;
        rMax = gMax = bMax = 0;
        for (const Bucket &b : buckets) {
            rMin = qMin(rMin, qRed(b.colour));
            rMax = qMax(rMax, qRed(b.colour));
            gMin = qMin(gMin, qGreen(b.colour));
            gMax = qMax(gMax, qGreen(b.colour));
            bMin = qMin(bMin, qBlue(b.colour));
            bMax = qMax(bMax, qBlue(b.colour));
        }
    }

    int widest() const
    {
        const int dr = rMax - rMin, dg = gMax - gMin, db = bMax - bMin;
        if (dr >= dg && dr >= db)
            return 0;
        return dg >= db ? 1 : 2;
    }

    int span() const { return qMax(rMax - rMin, qMax(gMax - gMin, bMax - bMin)); }

    QRgb average() const
    {
        qint64 r = 0, g = 0, b = 0, n = 0;
        for (const Bucket &e : buckets) {
            r += qint64(qRed(e.colour)) * e.count;
            g += qint64(qGreen(e.colour)) * e.count;
            b += qint64(qBlue(e.colour)) * e.count;
            n += e.count;
        }
        if (n == 0)
            return qRgb(0, 0, 0);
        return qRgb(int(r / n), int(g / n), int(b / n));
    }
};

inline int channelOf(QRgb c, int ch)
{
    return ch == 0 ? qRed(c) : ch == 1 ? qGreen(c) : qBlue(c);
}

/** A palette of at most @a want entries. Sampled rather than exhaustive: every
 *  pixel of a twelve-megapixel photograph in one vector is not worth the
 *  accuracy it buys. */
QVector<QRgb> palette(const QImage &img, int want)
{
    // 5 bits per channel bounds the histogram at 32,768 entries whatever the
    // image, and is finer than the eye can tell apart in a flat region.
    QHash<quint32, Bucket> hist;
    const int step = qMax(1, int(std::sqrt(qreal(img.width()) * img.height() / 60000.0)));
    for (int y = 0; y < img.height(); y += step) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += step) {
            const QRgb c = row[x];
            const quint32 key = quint32((qRed(c) >> 3) << 10 | (qGreen(c) >> 3) << 5
                                        | (qBlue(c) >> 3));
            Bucket &b = hist[key];
            b.colour = c;
            ++b.count;
        }
    }
    if (hist.isEmpty())
        return {};

    QVector<Bucket> buckets;
    for (auto it = hist.cbegin(); it != hist.cend(); ++it)
        buckets.push_back(*it);

    // Already flat enough: use the colours the picture has instead of
    // inventing averages of them. This is the Logo case, and it is why a
    // three-colour logo traces as exactly three colours.
    if (buckets.size() <= want) {
        QVector<QRgb> out;
        for (const Bucket &b : buckets)
            out.push_back(b.colour);
        std::sort(out.begin(), out.end(), [](QRgb a, QRgb b) { return luma(a) < luma(b); });
        return out;
    }

    QVector<Box> boxes;
    Box first;
    first.buckets = buckets;
    first.measure();
    boxes.push_back(first);

    while (boxes.size() < want) {
        // Split the box that still spans the most: splitting in a fixed order
        // spends entries on distinctions nobody will see.
        int pick = -1, best = 0;
        for (int i = 0; i < boxes.size(); ++i) {
            if (boxes.at(i).buckets.size() < 2)
                continue;
            if (boxes.at(i).span() > best) {
                best = boxes.at(i).span();
                pick = i;
            }
        }
        if (pick < 0)
            break;

        Box box = boxes.at(pick);
        const int ch = box.widest();
        std::sort(box.buckets.begin(), box.buckets.end(),
                  [ch](const Bucket &a, const Bucket &b) {
                      return channelOf(a.colour, ch) < channelOf(b.colour, ch);
                  });
        qint64 total = 0;
        for (const Bucket &b : box.buckets)
            total += b.count;
        // The median by pixel count, not by entry count, so the two halves
        // carry about the same amount of the picture.
        qint64 run = 0;
        int cut = 1;
        for (int i = 0; i < box.buckets.size() - 1; ++i) {
            run += box.buckets.at(i).count;
            cut = i + 1;
            if (run * 2 >= total)
                break;
        }
        Box lo, hi;
        lo.buckets = box.buckets.mid(0, cut);
        hi.buckets = box.buckets.mid(cut);
        lo.measure();
        hi.measure();
        boxes[pick] = lo;
        boxes.push_back(hi);
    }

    QVector<QRgb> out;
    for (const Box &b : boxes)
        out.push_back(b.average());
    std::sort(out.begin(), out.end(), [](QRgb a, QRgb b) { return luma(a) < luma(b); });
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

int nearest(const QVector<QRgb> &pal, QRgb c)
{
    int best = 0, bestD = INT_MAX;
    for (int i = 0; i < pal.size(); ++i) {
        const int dr = qRed(c) - qRed(pal.at(i));
        const int dg = qGreen(c) - qGreen(pal.at(i));
        const int db = qBlue(c) - qBlue(pal.at(i));
        const int d = dr * dr + dg * dg + db * db;
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

// ---------------------------------------------------------- boundary tracing ---

/** Directed lattice edges, chained into closed loops.
 *
 *  Every inside pixel contributes one edge per side that faces outside, wound
 *  so the inside is on the right. Walking the lattice *between* pixels rather
 *  than through their centres is what makes two neighbouring regions share an
 *  exact boundary with no gap and no overlap — and it gets holes for nothing,
 *  because a hole's edges come from the pixels around it and come out wound
 *  the other way, which even-odd fill reads as a hole. */
class Loops
{
public:
    Loops(int w, int h)
        : m_w(w)
        , m_h(h)
    {
    }

    void addEdge(QPoint from, QPoint to) { m_out[key(from)].push_back(key(to)); }

    QVector<QVector<QPointF>> chain()
    {
        QVector<QVector<QPointF>> loops;
        for (auto it = m_out.begin(); it != m_out.end(); ++it) {
            while (!it.value().isEmpty()) {
                QVector<QPointF> loop;
                qint64 at = it.key();
                const qint64 start = at;
                // Follow edges until the walk returns to where it began. A
                // lattice vertex can carry two outgoing edges where two regions
                // touch only at a corner; taking either one is valid and
                // separates the pinch into two loops, which is the right answer
                // for a shape that is two blobs joined at a point.
                while (true) {
                    auto next = m_out.find(at);
                    if (next == m_out.end() || next.value().isEmpty())
                        break;
                    const qint64 to = next.value().takeFirst();
                    loop.push_back(point(at));
                    at = to;
                    if (at == start)
                        break;
                }
                if (loop.size() >= 4)
                    loops.push_back(loop);
            }
        }
        return loops;
    }

private:
    qint64 key(QPoint p) const { return qint64(p.y()) * (m_w + 1) + p.x(); }
    QPointF point(qint64 k) const
    {
        return QPointF(qreal(k % (m_w + 1)), qreal(k / (m_w + 1)));
    }

    int m_w, m_h;
    QHash<qint64, QVector<qint64>> m_out;
};

/** Collinear runs collapsed to their endpoints. Douglas–Peucker handles this
 *  too, but a traced boundary is one long staircase and dropping the exactly
 *  straight runs first makes the recursion a great deal cheaper. */
QVector<QPointF> dropCollinear(const QVector<QPointF> &poly)
{
    if (poly.size() < 3)
        return poly;
    QVector<QPointF> out;
    for (int i = 0; i < poly.size(); ++i) {
        const QPointF &prev = poly.at((i + poly.size() - 1) % poly.size());
        const QPointF &cur = poly.at(i);
        const QPointF &next = poly.at((i + 1) % poly.size());
        const QPointF a = cur - prev, b = next - cur;
        if (!qFuzzyIsNull(a.x() * b.y() - a.y() * b.x()))
            out.push_back(cur);
    }
    return out.size() >= 3 ? out : poly;
}

/** Fit a closed polygon to curves, breaking at its corners.
 *
 *  Fitting the whole ring in one go is what rounds a traced rectangle's
 *  corners, and a rounded corner does not just look wrong: the fitted curve
 *  bulges outside the pixels it came from, so a trace of a full-frame
 *  background ends up larger than the frame. Splitting at the sharp turns and
 *  fitting each run between them keeps a corner a corner and a curve a curve. */
QVector<PathCmd> fitRing(const QVector<QPointF> &poly, const Fit &fit)
{
    const int n = poly.size();
    if (n < 3)
        return {};

    QVector<int> corners;
    // The angle is between the two edge *directions*: 0° of turn is a cosine
    // of 1, a right angle is 0, a reversal is −1. So a turn larger than
    // cornerAngle is a cosine below its own cosine.
    const qreal limit = std::cos(qDegreesToRadians(qBound(1.0, fit.cornerAngle, 179.0)));
    for (int i = 0; i < n; ++i) {
        const QPointF a = poly.at(i) - poly.at((i + n - 1) % n);
        const QPointF b = poly.at((i + 1) % n) - poly.at(i);
        const qreal la = std::hypot(a.x(), a.y()), lb = std::hypot(b.x(), b.y());
        if (la < 1e-9 || lb < 1e-9)
            continue;
        // cos of the angle between the two edge directions: 1 is straight on,
        // and anything below the limit has turned more than cornerAngle.
        const qreal cosine = (a.x() * b.x() + a.y() * b.y()) / (la * lb);
        if (cosine < limit)
            corners.push_back(i);
    }

    QVector<QVector<QPointF>> runs;
    if (corners.size() < 2) {
        // No corners worth keeping: one closed run, which is the right answer
        // for a disc.
        QVector<QPointF> ring = poly;
        ring.push_back(poly.first());
        runs.push_back(ring);
    } else {
        for (int k = 0; k < corners.size(); ++k) {
            const int from = corners.at(k);
            const int to = corners.at((k + 1) % corners.size());
            QVector<QPointF> run;
            int i = from;
            while (true) {
                run.push_back(poly.at(i));
                if (i == to)
                    break;
                i = (i + 1) % n;
            }
            if (run.size() >= 2)
                runs.push_back(run);
        }
    }

    QVector<PathCmd> cmds;
    for (const QVector<QPointF> &run : runs) {
        QVector<PathCmd> part = Curve::fitFreehand(run, fit.smoothness);
        if (part.isEmpty())
            continue;
        if (cmds.isEmpty()) {
            cmds = part;
            continue;
        }
        // Every run after the first continues the path, so its opening moveTo
        // is dropped: the previous run already ended on that point.
        part.removeFirst();
        cmds += part;
    }
    return cmds;
}

} // namespace

QString profileName(Profile p)
{
    switch (p) {
    case Profile::BlackWhite:
        return QStringLiteral("B/W");
    case Profile::Logo:
        return QStringLiteral("Logo");
    case Profile::Photo:
        return QStringLiteral("Photo");
    }
    return QStringLiteral("Logo");
}

bool profileFromName(const QString &name, Profile *out)
{
    if (name.compare(QLatin1String("B/W"), Qt::CaseInsensitive) == 0
        || name.compare(QLatin1String("bw"), Qt::CaseInsensitive) == 0) {
        *out = Profile::BlackWhite;
        return true;
    }
    if (name.compare(QLatin1String("Logo"), Qt::CaseInsensitive) == 0) {
        *out = Profile::Logo;
        return true;
    }
    if (name.compare(QLatin1String("Photo"), Qt::CaseInsensitive) == 0) {
        *out = Profile::Photo;
        return true;
    }
    return false;
}

QVector<QPointF> simplifyPolygon(const QVector<QPointF> &poly, qreal tolerance)
{
    if (poly.size() < 4 || tolerance <= 0)
        return poly;

    // Closed, so there is no natural pair of endpoints to anchor the recursion.
    // The two points furthest apart are the stable choice: they do not depend
    // on where the boundary walk happened to start.
    int a = 0, b = 0;
    qreal best = -1;
    for (int i = 0; i < poly.size(); ++i) {
        const qreal d = QLineF(poly.at(0), poly.at(i)).length();
        if (d > best) {
            best = d;
            b = i;
        }
    }
    best = -1;
    for (int i = 0; i < poly.size(); ++i) {
        const qreal d = QLineF(poly.at(b), poly.at(i)).length();
        if (d > best) {
            best = d;
            a = i;
        }
    }
    if (a == b)
        return poly;

    const auto run = [&poly, tolerance](int from, int to) {
        // Iterative Douglas–Peucker over the inclusive index range, walking
        // forwards with wraparound.
        const int n = poly.size();
        const auto at = [&poly, n](int i) { return poly.at(((i % n) + n) % n); };
        QVector<int> keep{from};
        QVector<QPair<int, int>> todo{{from, to}};
        while (!todo.isEmpty()) {
            const auto seg = todo.takeLast();
            qreal worst = -1;
            int pick = -1;
            for (int i = seg.first + 1; i < seg.second; ++i) {
                const qreal d = Geom::distanceToSegment(at(i), at(seg.first), at(seg.second));
                if (d > worst) {
                    worst = d;
                    pick = i;
                }
            }
            if (pick > 0 && worst > tolerance) {
                todo.push_back({seg.first, pick});
                todo.push_back({pick, seg.second});
            } else {
                keep.push_back(seg.second);
            }
        }
        std::sort(keep.begin(), keep.end());
        keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
        QVector<QPointF> out;
        for (int i : keep)
            out.push_back(at(i));
        return out;
    };

    const int n = poly.size();
    const int forward = ((b - a) + n) % n;
    QVector<QPointF> half1 = run(a, a + forward);
    QVector<QPointF> half2 = run(a + forward, a + n);
    // The two halves share both ends; drop the duplicates so the ring closes
    // exactly once.
    if (!half2.isEmpty())
        half2.removeFirst();
    if (!half2.isEmpty())
        half2.removeLast();
    return half1 + half2;
}

QImage reduce(const QImage &img, const Options &opt)
{
    if (img.isNull())
        return img;
    QImage work = img.convertToFormat(QImage::Format_ARGB32);
    if (opt.profile == Profile::Photo && opt.preBlur > 0)
        Raster::blur(&work, opt.preBlur);

    if (opt.profile == Profile::BlackWhite) {
        for (int y = 0; y < work.height(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(work.scanLine(y));
            for (int x = 0; x < work.width(); ++x) {
                const int v = luma(row[x]) >= opt.threshold ? 255 : 0;
                row[x] = qRgb(v, v, v);
            }
        }
        return work;
    }

    const QVector<QRgb> pal = palette(work, qBound(2, opt.colours, 64));
    if (pal.isEmpty())
        return work;
    // A lookup over the 4,096 cells of a 16×16×16 grid rather than a nearest
    // search per pixel: the palette has at most 64 entries, so the error this
    // introduces is below one quantisation step and it is two orders of
    // magnitude faster on a photograph.
    QVector<quint8> lut(4096);
    for (int r = 0; r < 16; ++r) {
        for (int g = 0; g < 16; ++g) {
            for (int b = 0; b < 16; ++b) {
                lut[(r << 8) | (g << 4) | b] =
                        quint8(nearest(pal, qRgb(r * 17, g * 17, b * 17)));
            }
        }
    }
    for (int y = 0; y < work.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(work.scanLine(y));
        for (int x = 0; x < work.width(); ++x) {
            const QRgb c = row[x];
            const int cell = ((qRed(c) >> 4) << 8) | ((qGreen(c) >> 4) << 4) | (qBlue(c) >> 4);
            row[x] = pal.at(lut.at(cell)) | 0xff000000;
        }
    }
    return work;
}

QVector<PathCmd> traceRegion(int w, int h, const QVector<QPoint> &pixels,
                             const std::function<bool(int, int)> &inside, const Fit &fit)
{
    if (w <= 0 || h <= 0 || pixels.isEmpty() || !inside)
        return {};

    // One directed edge per side of a region pixel that faces something else,
    // wound inside-on-the-right.
    Loops loops(w, h);
    for (const QPoint &p : pixels) {
        const int x = p.x(), y = p.y();
        if (!inside(x, y - 1))
            loops.addEdge(QPoint(x, y), QPoint(x + 1, y));
        if (!inside(x + 1, y))
            loops.addEdge(QPoint(x + 1, y), QPoint(x + 1, y + 1));
        if (!inside(x, y + 1))
            loops.addEdge(QPoint(x + 1, y + 1), QPoint(x, y + 1));
        if (!inside(x - 1, y))
            loops.addEdge(QPoint(x, y + 1), QPoint(x, y));
    }

    QVector<PathCmd> out;
    for (QVector<QPointF> loop : loops.chain()) {
        loop = simplifyPolygon(dropCollinear(loop), fit.tolerance);
        if (loop.size() < 3)
            continue;
        // Through the Pencil's own fitter, which is why a traced edge is a
        // curve with editable nodes rather than a polyline — broken at the
        // corners, so a right angle stays one.
        QVector<PathCmd> cmds = fitRing(loop, fit);
        if (cmds.size() < 2)
            continue;
        PathCmd z;
        z.k = 'Z';
        cmds.push_back(z);
        out += cmds;
    }
    return out;
}

QVector<Region> regions(const QImage &img, const Options &opt)
{
    const QImage flat = reduce(img, opt);
    if (flat.isNull())
        return {};
    const int w = flat.width(), h = flat.height();

    // Connected components of equal colour, 4-connected. Components rather than
    // one path per colour, so two separate red shapes are two editable objects
    // and the largest-first ordering below is meaningful.
    QVector<int> label(w * h, -1);
    QVector<Region> out;
    QVector<QPoint> pixels;
    QQueue<int> queue;

    const auto colourAt = [&flat](int x, int y) {
        return reinterpret_cast<const QRgb *>(flat.constScanLine(y))[x] | 0xff000000;
    };

    const qint64 floor = qint64(opt.minArea) * opt.minArea;
    int next = 0;
    for (int y0 = 0; y0 < h; ++y0) {
        for (int x0 = 0; x0 < w; ++x0) {
            if (label.at(y0 * w + x0) >= 0)
                continue;
            const QRgb want = colourAt(x0, y0);
            const int id = next++;
            pixels.clear();
            queue.enqueue(y0 * w + x0);
            label[y0 * w + x0] = id;
            while (!queue.isEmpty()) {
                const int i = queue.dequeue();
                const int x = i % w, y = i / w;
                pixels.push_back(QPoint(x, y));
                static const int dx[4] = {1, -1, 0, 0};
                static const int dy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    const int nx = x + dx[k], ny = y + dy[k];
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                        continue;
                    const int j = ny * w + nx;
                    if (label.at(j) >= 0 || colourAt(nx, ny) != want)
                        continue;
                    label[j] = id;
                    queue.enqueue(j);
                }
            }
            if (qint64(pixels.size()) < floor)
                continue;

            const auto mine = [&label, id, w, h](int x, int y) {
                return x >= 0 && y >= 0 && x < w && y < h && label.at(y * w + x) == id;
            };

            Region region;
            region.colour = QColor(want);
            region.area = pixels.size();
            // Steps 2 to 4, shared with §7.13's Flood: the Simplify slider's
            // ends are chosen here and nowhere else.
            Fit fit;
            fit.tolerance = 0.25 + opt.simplify / 100.0 * 2.5;
            fit.smoothness = opt.smoothness;
            fit.cornerAngle = opt.cornerAngle;
            region.cmds = traceRegion(w, h, pixels, mine, fit);
            if (!region.cmds.isEmpty())
                out.push_back(region);
        }
    }

    std::sort(out.begin(), out.end(),
              [](const Region &a, const Region &b) { return a.area > b.area; });
    return out;
}

Node node(const QImage &img, const Options &opt, const QRectF &frame)
{
    Node group;
    group.type = NodeType::Group;
    group.name = QStringLiteral("Traced");
    if (img.isNull())
        return group;

    const QVector<Region> traced = regions(img, opt);
    const qreal sx = frame.width() > 0 ? frame.width() / img.width() : 1;
    const qreal sy = frame.height() > 0 ? frame.height() / img.height() : 1;

    for (const Region &r : traced) {
        Node n;
        n.type = NodeType::Path;
        n.name = QStringLiteral("Trace %1").arg(r.colour.name(QColor::HexRgb));
        n.cmds = r.cmds;
        n.evenOdd = true; // so a region's holes are holes
        n.fill = Paint::solid(r.colour);
        n.stroke.paint = Paint::none();
        n.t = Geom::scale(sx, sy);
        group.children.push_back(n);
    }
    group.t = Geom::translate(frame.x(), frame.y());
    return group;
}

} // namespace Trace
