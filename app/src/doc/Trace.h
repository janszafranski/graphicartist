#pragma once

#include "Doc.h"

#include <QImage>
#include <QPoint>
#include <QString>
#include <QVector>

#include <functional>

// AutoTrace: a bitmap to editable vectors — docs/FORMATS.md §17.
//
// The pipeline is the same for all three of §13's profiles and only its first
// stage differs:
//
//   1. **reduce** the image to a small set of flat colours — a threshold for
//      B/W, a median-cut palette for Logo and Photo;
//   2. **trace** each colour's region boundaries by marching squares, which
//      gives a closed pixel-accurate polygon per region and no gaps between
//      neighbours, because every boundary is walked on the lattice *between*
//      pixels rather than through their centres;
//   3. **simplify** each polygon with Douglas–Peucker, so a 4,000-point
//      staircase becomes a few dozen corners;
//   4. **fit** curves through what is left, with the same fitter the Pencil
//      uses — which is why a traced edge is editable with the Node tool and
//      looks like something that was drawn.
//
// Regions are emitted largest first, so a background sits behind the detail it
// surrounds with no z-order pass.
namespace Trace {

/** §13's three profiles. They differ in how step 1 reduces the image and in
 *  how hard steps 3 and 4 smooth, not in the pipeline. */
enum class Profile { BlackWhite, Logo, Photo };

QString profileName(Profile p);
bool profileFromName(const QString &name, Profile *out);

struct Options
{
    Profile profile = Profile::Logo;

    /** B/W only: the luminance above which a pixel is paper. */
    int threshold = 128;
    /** Logo and Photo: how many flat colours to reduce to, 2–64. */
    int colours = 8;
    /** 0–100. Drops regions smaller than this many pixels *squared*, which is
     *  what removes the speckle a scan leaves without touching real detail. */
    int minArea = 16;
    /** 0–100: how far a corner may move when the polygon is simplified. */
    qreal simplify = 40;
    /** 0–100, straight into Curve::fitFreehand. 0 traces corners exactly. */
    qreal smoothness = 55;
    /** Degrees. A vertex that turns by more than this is a **corner** and is
     *  fitted as one rather than smoothed through — without it, the right
     *  angles of a rectangular region come out rounded and the traced shape
     *  bulges past the pixels it came from. */
    qreal cornerAngle = 48;
    /** Photo only: blur the image first, so a noisy photograph does not become
     *  ten thousand islands. */
    qreal preBlur = 1.5;
};

/** One traced region. */
struct Region
{
    QColor colour;
    QVector<Doc::PathCmd> cmds; // closed, in image pixel coordinates
    qint64 area = 0;            // pixels, for ordering and for the tests
};

/** The three numbers that turn a set of pixels into closed curves — steps 2 to
 *  4 of the pipeline above.
 *
 *  Named apart from Options because §7.13's Flood is the second caller of those
 *  three steps and reaches them from its own single dial (FORMATS §13.15), and
 *  because Options::simplify is a 0–100 position on a slider whose ends this
 *  file chooses, which cannot express the twenty-pixel tolerance a coarse
 *  flood asks for. */
struct Fit
{
    qreal tolerance = 1;   // Douglas–Peucker, in pixels
    qreal smoothness = 55; // straight into Curve::fitFreehand
    qreal cornerAngle = 48;
};

/** One region's boundary as closed, fitted curves, in pixel coordinates.
 *
 *  @a pixels is the region; @a inside answers whether a *neighbour* is in it,
 *  which both callers can decide more cheaply than a search can — a trace reads
 *  its label buffer, a flood reads its mask. Holes come out wound the other way
 *  and so need `Node::evenOdd`. */
QVector<Doc::PathCmd> traceRegion(int w, int h, const QVector<QPoint> &pixels,
                                  const std::function<bool(int, int)> &inside, const Fit &fit);

/** Trace @a img. Regions are ordered by area, largest first. */
QVector<Region> regions(const QImage &img, const Options &opt);

/** The traced regions as one group node sized to @a frame — what the studio's
 *  Accept button puts on the page. The group's children are path nodes with a
 *  flat fill and no stroke, scaled from image pixels into the frame, so the
 *  result lands exactly over the picture it came from. */
Doc::Node node(const QImage &img, const Options &opt, const QRectF &frame);

/** Exposed for the tests: Douglas–Peucker over a closed polygon. */
QVector<QPointF> simplifyPolygon(const QVector<QPointF> &poly, qreal tolerance);

/** Exposed for the tests: the reduced image step 1 produces. */
QImage reduce(const QImage &img, const Options &opt);

} // namespace Trace
