#include "Eps.h"

#include "PageStream.h"
#include "Version.h"
#include "doc/Blend.h"
#include "doc/Brushes.h"
#include "doc/Raster.h"
#include "doc/Replicate.h"
#include "geom/Geom.h"
#include "render/Arrows.h"
#include "render/Scene.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QPainterPath>
#include <QSaveFile>
#include <QSet>
#include <QtMath>

namespace Eps {
namespace {

using namespace Doc;

constexpr qreal kPtPerPx = 72.0 / 96.0;

/** How many pixels a document unit becomes when a warped picture has to be
 *  pre-warped into one image (FORMATS §29.11). Two, the same as the SVG
 *  writer's photo-brush tone: enough that the warp's own resampling is not
 *  what you see, and not so much that one photograph doubles the file. */
constexpr qreal kWarpResolution = 2.0;

QByteArray num(qreal v)
{
    // Six significant figures is a tenth of a micron at this scale and keeps
    // the file diffable; trailing zeroes are trimmed so a whole number stays
    // one character.
    QByteArray s = QByteArray::number(v, 'f', 4);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.')))
        s.chop(1);
    return s.isEmpty() ? QByteArray("0") : s;
}

QByteArray pt(QPointF p)
{
    return num(p.x()) + ' ' + num(p.y());
}

QByteArray colour(const QColor &c)
{
    return num(c.redF()) + ' ' + num(c.greenF()) + ' ' + num(c.blueF()) + " setrgbcolor\n";
}

/** The path, in the space the body is written in. */
QByteArray pathOps(const QPainterPath &path)
{
    QByteArray out;
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        switch (e.type) {
        case QPainterPath::MoveToElement:
            out += pt(QPointF(e.x, e.y)) + " moveto\n";
            break;
        case QPainterPath::LineToElement:
            out += pt(QPointF(e.x, e.y)) + " lineto\n";
            break;
        case QPainterPath::CurveToElement: {
            // Qt gives a cubic as CurveTo plus its two data points; PostScript
            // takes all three in one operator.
            const QPainterPath::Element c2 = path.elementAt(i + 1);
            const QPainterPath::Element to = path.elementAt(i + 2);
            out += pt(QPointF(e.x, e.y)) + ' ' + pt(QPointF(c2.x, c2.y)) + ' '
                    + pt(QPointF(to.x, to.y)) + " curveto\n";
            i += 2;
            break;
        }
        case QPainterPath::CurveToDataElement:
            break; // consumed above
        }
    }
    return out;
}

/** ASCII85, as PostScript's `/ASCII85Decode` filter reads it. */
QByteArray ascii85(const QByteArray &in)
{
    QByteArray out;
    int column = 0;
    const auto put = [&](char c) {
        out += c;
        if (++column == 72) {
            out += '\n';
            column = 0;
        }
    };
    int i = 0;
    while (i < in.size()) {
        const int n = qMin(4, in.size() - i);
        quint32 word = 0;
        for (int k = 0; k < 4; ++k)
            word = (word << 8) | quint8(k < n ? in.at(i + k) : 0);
        if (word == 0 && n == 4) {
            put('z');
        } else {
            char group[5];
            for (int k = 4; k >= 0; --k) {
                group[k] = char('!' + word % 85);
                word /= 85;
            }
            for (int k = 0; k < n + 1; ++k)
                put(group[k]);
        }
        i += n;
    }
    out += "~>\n";
    return out;
}

qreal averageScale(const QTransform &t)
{
    const Geom::Decomposed d = Geom::decompose(t);
    return (qAbs(d.scaleX) + qAbs(d.scaleY)) / 2.0;
}

struct Writer
{
    QByteArray body;
    QStringList *warnings = nullptr;
    QSet<QString> said;
    const Document *doc = nullptr;

    void say(const QString &what)
    {
        if (!warnings || said.contains(what))
            return;
        said.insert(what);
        *warnings << what;
    }

    void paintFill(const Node &n, const QPainterPath &world, const QRectF &localBounds,
                   const QTransform &t)
    {
        if (n.fill.kind == Paint::None || world.isEmpty())
            return;
        const QByteArray fillOp = n.evenOdd ? "eofill\n" : "fill\n";

        if (!n.fill.isGradient()) {
            if (n.fill.alpha < 1.0 || n.fill.colour.alpha() < 255)
                say(QStringLiteral("PostScript has no transparency: partly transparent fills "
                                   "were written opaque"));
            if (n.fill.isPattern()) {
                // A PostScript tiling pattern (PatternType 1) could carry this,
                // and this writer does not emit one — so the tile is written as
                // its ink and the warning says so, rather than the file quietly
                // claiming to be the pattern. SVG and PNG do carry it
                // (FORMATS §13.12).
                say(QStringLiteral("a vector pattern fill has no tiling pattern in this "
                                   "PostScript writer and was written as its ink colour"));
            }
            // The two pixel fills of §7.14 land in the same place and for the
            // same reason, and it is worth being exact about which gap each is.
            // A bitmap *could* be carried: PostScript Level 2 has image
            // operators and `PatternType 1`, and this writer emits neither, so
            // it is the pattern gap again. A plasma could only ever be carried
            // as pixels, since it has no vector form at all (FORMATS §13.12) —
            // so SVG gets a raster from it and PostScript gets a colour, and
            // both say so rather than claiming to be the field.
            if (n.fill.isBitmap()) {
                say(QStringLiteral("a bitmap fill has no image or tiling pattern in this "
                                   "PostScript writer and was written as its fallback "
                                   "colour"));
            }
            if (n.fill.isPlasma()) {
                say(QStringLiteral("a plasma fill has no vector form and no raster in this "
                                   "PostScript writer, so it was written as the first colour "
                                   "of its ramp"));
            }
            body += colour(n.fill.effective()) + pathOps(world) + fillOp;
            return;
        }

        // A shading fills its clip, so the path becomes the clip and the
        // shading is painted through it. Axial and radial are ShadingType 2
        // and 3; the other five kinds have no PostScript equivalent.
        //
        // ShadingType 4 and 6 — a free-form triangle mesh and a Coons patch —
        // could in principle carry §13.16's three patch fills, and this writer
        // emits neither: it writes ShadingType 2 and 3 and nothing else, so the
        // gap is the same one the pattern fills have, and the warning names the
        // kind rather than claiming to be it. Square has no shading type at all,
        // any more than conical does.
        const bool axial = n.fill.kind == Paint::Linear;
        const bool radial = n.fill.kind == Paint::Radial || n.fill.kind == Paint::Elliptical;
        if (!axial && !radial) {
            say(QStringLiteral("a %1 gradient has no PostScript shading in this writer and was "
                               "written as its first colour")
                        .arg(paintKindName(n.fill.kind)));
            body += colour(n.fill.effective()) + pathOps(world) + fillOp;
            return;
        }
        if (n.fill.kind == Paint::Elliptical)
            say(QStringLiteral("an elliptical gradient was written as a circular PostScript "
                               "shading"));

        // The axis is in bounding-box units, so it is mapped the same way the
        // artwork is: through the object's own bounds and then its transform.
        const auto toWorld = [&](QPointF unit) {
            const QPointF local(localBounds.x() + unit.x() * localBounds.width(),
                                localBounds.y() + unit.y() * localBounds.height());
            return t.map(local);
        };
        const QPointF from = toWorld(n.fill.from);
        const QPointF to = toWorld(n.fill.to);

        const QVector<Stop> stops = n.fill.rampStops();
        QByteArray fn;
        // One stitched function over the stops, each leg a linear ramp between
        // two colours — which is exactly what a stop list is.
        if (stops.size() == 2) {
            fn = "<< /FunctionType 2 /Domain [0 1] /C0 [" + num(stops.at(0).colour.redF()) + ' '
                    + num(stops.at(0).colour.greenF()) + ' ' + num(stops.at(0).colour.blueF())
                    + "] /C1 [" + num(stops.at(1).colour.redF()) + ' '
                    + num(stops.at(1).colour.greenF()) + ' ' + num(stops.at(1).colour.blueF())
                    + "] /N 1 >>";
        } else {
            QByteArray legs, bounds, encode;
            for (int i = 0; i + 1 < stops.size(); ++i) {
                legs += "<< /FunctionType 2 /Domain [0 1] /C0 [" + num(stops.at(i).colour.redF())
                        + ' ' + num(stops.at(i).colour.greenF()) + ' '
                        + num(stops.at(i).colour.blueF()) + "] /C1 ["
                        + num(stops.at(i + 1).colour.redF()) + ' '
                        + num(stops.at(i + 1).colour.greenF()) + ' '
                        + num(stops.at(i + 1).colour.blueF()) + "] /N 1 >> ";
                if (i + 2 < stops.size())
                    bounds += num(stops.at(i + 1).at) + ' ';
                encode += "0 1 ";
            }
            fn = "<< /FunctionType 3 /Domain [0 1] /Functions [" + legs + "] /Bounds [" + bounds
                    + "] /Encode [" + encode + "] >>";
        }

        body += "gsave\n" + pathOps(world) + (n.evenOdd ? "eoclip\n" : "clip\n");
        body += "<< /ShadingType " + QByteArray(axial ? "2" : "3") + " /ColorSpace /DeviceRGB "
                + "/Coords [";
        if (axial)
            body += pt(from) + ' ' + pt(to);
        else
            body += pt(from) + " 0 " + pt(from) + ' '
                    + num(QLineF(from, to).length()); // r0 = 0, r1 = |to-from|
        body += "] /Extend [true true] /Function " + fn + " >> shfill\ngrestore\n";
    }

    void paintStroke(const Node &n, const QPainterPath &world, const QTransform &t)
    {
        if (n.stroke.paint.kind == Paint::None || world.isEmpty())
            return;
        const qreal scale = averageScale(t);
        const qreal width = n.stroke.hairline ? 1.0 / qMax(scale, 1e-6) : n.stroke.width;
        if (width <= 0)
            return;
        if (n.stroke.paint.isGradient())
            say(QStringLiteral("a gradient line was written as its first colour: PostScript "
                               "strokes take a colour, not a shading"));

        body += colour(n.stroke.paint.effective());
        body += num(width * scale) + " setlinewidth\n";
        body += QByteArray::number(n.stroke.cap == Qt::RoundCap ? 1
                                           : n.stroke.cap == Qt::SquareCap ? 2
                                                                           : 0)
                + " setlinecap\n";
        body += QByteArray::number(n.stroke.join == Qt::RoundJoin ? 1
                                           : n.stroke.join == Qt::BevelJoin ? 2
                                                                            : 0)
                + " setlinejoin\n";
        body += num(qMax(1.0, n.stroke.mitre)) + " setmiterlimit\n";
        if (n.stroke.dash.isEmpty()) {
            body += "[] 0 setdash\n";
        } else {
            QByteArray dash;
            for (qreal d : n.stroke.dash)
                dash += num(d * width * scale) + ' ';
            body += '[' + dash.trimmed() + "] 0 setdash\n";
        }
        body += pathOps(world) + "stroke\n";
    }

    /** §D's brush ink, and the arrowheads, which are the two things this
     *  writer paints as a *fill* taken from the stroke's own colour
     *  (FORMATS §30.6). @a local is in the node's own space. */
    void paintInk(const Node &n, const QPainterPath &local, const QTransform &t)
    {
        if (local.isEmpty() || n.stroke.paint.kind == Paint::None)
            return;
        if (n.stroke.paint.isGradient())
            say(QStringLiteral("a gradient brush stroke was written as its first colour: "
                               "PostScript fills a path with a colour, not a shading"));
        // §30.12's brush opacity, said rather than approximated. PostScript has
        // no alpha at all — the same shortfall the fill reports, and the same
        // answer: one honest note beats a colour lightened towards a paper the
        // page may not be.
        if (!qFuzzyCompare(Brushes::inkOpacity(n, doc), 1.0))
            say(QStringLiteral("a brush stroke's opacity was written opaque: PostScript has "
                               "no alpha"));
        body += colour(n.stroke.paint.effective()) + pathOps(t.map(local)) + "fill\n";
    }

    /** A picture's pixels. @a mapping is §H's whole warp on it — its own and
     *  any inherited from a group — and when there is one the pixels are
     *  pre-warped, because `concat` is affine and PostScript has no projective
     *  transform and no patch to put a photograph through (FORMATS §29.11).
     *  The same answer SVG gives, for the same reason, and said the same way. */
    void paintPicture(const Node &n, const QTransform &t, const Doc::WarpChain &mapping)
    {
        const QRectF frame(0, 0, n.w, n.h);
        QRectF at = frame;
        QImage pixels = Raster::processed(doc, n.pic, frame.size());
        if (!mapping.isEmpty()) {
            pixels = Doc::warpedImage(pixels, frame, mapping, kWarpResolution, &at);
            say(QStringLiteral("a warped picture was written as its warped pixels at %1× "
                               "document resolution: PostScript's concat is affine, so there "
                               "is no way to say either kind of warp to it")
                        .arg(kWarpResolution));
        }
        const QImage img = pixels.convertToFormat(QImage::Format_RGB888);
        if (img.isNull() || at.width() <= 0 || at.height() <= 0)
            return;
        if (pixels.hasAlphaChannel() || !n.pic.mask.isEmpty() || n.pic.feather > 0)
            say(QStringLiteral("a picture's transparency was written opaque: PostScript images "
                               "have no alpha"));

        QByteArray rgb;
        rgb.reserve(img.width() * img.height() * 3);
        for (int y = 0; y < img.height(); ++y)
            rgb += QByteArray(reinterpret_cast<const char *>(img.constScanLine(y)),
                              img.width() * 3);

        // The frame's own space: the image is drawn into a unit square and the
        // frame's transform does the rest, which is how the crop, the scale and
        // any rotation come out right without a second calculation.
        body += "gsave\n[" + num(t.m11()) + ' ' + num(t.m12()) + ' ' + num(t.m21()) + ' '
                + num(t.m22()) + ' ' + num(t.dx()) + ' ' + num(t.dy()) + "] concat\n";
        if (at.topLeft() != QPointF(0, 0))
            body += pt(at.topLeft()) + " translate\n";
        body += num(at.width()) + ' ' + num(at.height()) + " scale\n";
        body += "/DeviceRGB setcolorspace\n";
        body += "<< /ImageType 1 /Width " + QByteArray::number(img.width()) + " /Height "
                + QByteArray::number(img.height())
                + " /BitsPerComponent 8 /Decode [0 1 0 1 0 1] /ImageMatrix ["
                + QByteArray::number(img.width()) + " 0 0 " + QByteArray::number(-img.height())
                + " 0 " + QByteArray::number(img.height())
                + "] /DataSource currentfile /ASCII85Decode filter >> image\n";
        body += ascii85(rgb);
        body += "grestore\n";
    }

    void node(const Node &n, const QTransform &parent,
              const Doc::WarpChain &chain = Doc::WarpChain())
    {
        if (!n.visible)
            return;
        const QTransform t = Geom::mul(parent, n.t);

        if (!n.effects.isEmpty())
            say(QStringLiteral("the effect stack is not in the EPS: PostScript has no filters, "
                               "so the objects were written as they are drawn without them"));
        // Object opacity is transparency too, and it is the easiest kind to
        // write out silently: the object simply comes out solid.
        if (n.opacity < 1.0)
            say(QStringLiteral("PostScript has no transparency: partly transparent objects were "
                               "written opaque"));
        // §7.15's bitmap transparency is the same gap said about the same
        // thing, and worth its own sentence because this one has no partial
        // version at all: there is no soft mask in PostScript, so the object
        // comes out whole.
        if (n.masked())
            say(QStringLiteral("a bitmap transparency was dropped: PostScript has no soft mask, "
                               "so the object was written whole"));

        const QPainterPath clip = chain.map(n.clipPath());
        const bool clipped = !clip.isEmpty();
        if (clipped)
            body += "gsave\n" + pathOps(t.map(clip)) + "clip\n";

        if (n.type == NodeType::Group) {
            // §H: a blend's steps are written like any other object. Walking
            // `children` alone would put the two ends of a blend in the file
            // and nothing in between. The group's own warp goes down the chain
            // with them, exactly as it does in the renderer (§29.10).
            if (n.isBlend()) {
                for (const Node &c : Doc::blendPaintList(n))
                    node(c, t, chain.with(n.warp, c.t));
            } else if (n.isReplicate()) {
                // §7.23's copies, on the same terms as a blend's steps.
                for (const Node &c : Doc::replicatePaintList(n))
                    node(c, t, chain.with(n.warp, c.t));
            } else {
                for (const Node &c : n.children)
                    node(c, t, chain.with(n.warp, c.t));
            }
        } else if (n.type == NodeType::Picture) {
            paintPicture(n, t, chain.with(n.warp));
        } else {
            const QPainterPath local = chain.map(n.path());
            const QPainterPath world = t.map(local);
            paintFill(n, world, chain.mapRect(n.localBounds()), t);
            // §D's brush or §C's profile: ink where the pen would have gone,
            // never both (FORMATS §35.5).
            const QPainterPath ink = Scene::strokeInk(n, local, doc);
            if (ink.isEmpty()) {
                paintStroke(n, world, t);
            } else {
                // §7.16's Photo category, stated rather than approximated
                // (FORMATS §30.10). The ribbon goes down flat in the stroke's
                // own colour, which is the same answer this writer gives a
                // bitmap and a plasma fill and for the same reason: PostScript
                // fills a path with a colour. An image mask of the tone would
                // be Level 3, and a writer that emitted one for a brush while
                // writing a photograph as opaque RGB would be two writers.
                if (Brushes::isPhotoStroke(n, doc)) {
                    say(QStringLiteral("a photo brush stroke was written as its flat ink: "
                                       "PostScript fills a path with a colour, so the photo's "
                                       "tone is gone and the ribbon it was mapped along is "
                                       "what is left"));
                }
                paintInk(n, ink, t);
            }
            paintInk(n, Arrows::outline(n), t);
        }

        if (clipped)
            body += "grestore\n";
    }

    void page(const Page &p)
    {
        for (const Layer &l : p.layers) {
            if (!l.visible)
                continue;
            for (const Node &n : l.children)
                node(n, QTransform());
        }
    }
};

} // namespace

QByteArray write(const Document &d, const QRectF &area, QStringList *warnings)
{
    const Page *page = d.page();
    const QRectF box = area.isValid() && !area.isEmpty() ? area
                                                         : (page ? page->rect() : QRectF(0, 0, 1, 1));

    Writer w;
    w.warnings = warnings;
    w.doc = &d;
    if (const Page *master = page ? d.masterById(page->master) : nullptr)
        w.page(*master);
    if (page)
        w.page(*page);

    const qreal wpt = box.width() * kPtPerPx;
    const qreal hpt = box.height() * kPtPerPx;

    QByteArray out;
    out += "%!PS-Adobe-3.0 EPSF-3.0\n";
    out += "%%BoundingBox: 0 0 " + QByteArray::number(int(qCeil(wpt))) + ' '
            + QByteArray::number(int(qCeil(hpt))) + '\n';
    out += "%%HiResBoundingBox: 0 0 " + num(wpt) + ' ' + num(hpt) + '\n';
    // kNameAscii, not kName: a DSC comment is ASCII by contract.
    out += "%%Creator: " + QByteArray(App::kNameAscii) + ' ' + QByteArray(App::kVersion) + '\n';
    out += "%%Title: " + d.title.toUtf8() + '\n';
    out += "%%LanguageLevel: 3\n";
    // No %%CreationDate: the same drawing has to produce the same bytes, the
    // same rule §4 holds the `.jai` writer to.
    out += "%%EndComments\n";
    out += "%%BeginProlog\n%%EndProlog\n";
    out += "gsave\n";
    // Document pixels to points, y flipped, the chosen area's top-left at the
    // origin — stated once so the body reads in document coordinates.
    out += '[' + num(kPtPerPx) + " 0 0 " + num(-kPtPerPx) + ' ' + num(-box.x() * kPtPerPx) + ' '
            + num(hpt + box.y() * kPtPerPx) + "] concat\n";
    out += "0 0 0 setrgbcolor\n"; // a defined initial colour rather than whatever was left set
    out += w.body;
    out += "grestore\n%%EOF\n";
    return out;
}

bool save(const QString &path, const Document &d, const QRectF &area, QString *error,
               QStringList *warnings)
{
    const QByteArray bytes = write(d, area, warnings);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (error)
            *error = QStringLiteral("could not write %1").arg(path);
        return false;
    }
    return true;
}

// ================================================================ reading ===

namespace {

/** The ASCII PostScript out of a file that may be wrapped in one.
 *
 *  A "DOS EPS" starts with the four bytes C5 D0 D3 C6 and is a tiny binary
 *  header naming three sections — the PostScript, a TIFF preview and a WMF
 *  preview — rather than being PostScript itself. Unwrapping it is thirty
 *  bytes of arithmetic and the alternative is refusing a file that every other
 *  reader opens. */
QByteArray postScriptSection(const QByteArray &bytes, QStringList *warnings)
{
    if (bytes.size() < 30 || quint8(bytes.at(0)) != 0xC5 || quint8(bytes.at(1)) != 0xD0
        || quint8(bytes.at(2)) != 0xD3 || quint8(bytes.at(3)) != 0xC6)
        return bytes;
    const auto word = [&bytes](int at) {
        return quint32(quint8(bytes.at(at))) | (quint32(quint8(bytes.at(at + 1))) << 8)
                | (quint32(quint8(bytes.at(at + 2))) << 16)
                | (quint32(quint8(bytes.at(at + 3))) << 24);
    };
    const int at = int(word(4));
    const int length = int(word(8));
    if (at <= 0 || length <= 0 || at + length > bytes.size())
        return bytes;
    if (warnings) {
        const QString note = QStringLiteral("this EPS carries a bitmap preview; the page was "
                                            "read from the PostScript beside it and not from "
                                            "the preview");
        if (!warnings->contains(note))
            warnings->append(note);
    }
    return bytes.mid(at, length);
}

/** A `%%BoundingBox:`/`%%HiResBoundingBox:` value, in points. Invalid when the
 *  file has neither, which is the one thing that makes a file not an EPS. */
QRectF boundingBox(const QByteArray &ps)
{
    const auto parse = [&ps](const char *key) {
        QRectF out;
        int at = 0;
        // The last one wins: a `(atend)` in the header is answered by the real
        // one in the trailer, and the trailer comes later.
        forever {
            at = ps.indexOf(key, at);
            if (at < 0)
                return out;
            const int eol = ps.indexOf('\n', at);
            const QByteArray line =
                    ps.mid(at + int(qstrlen(key)), (eol < 0 ? ps.size() : eol) - at
                                   - int(qstrlen(key)));
            at = eol < 0 ? int(ps.size()) : eol;
            const QList<QByteArray> parts = line.simplified().split(' ');
            if (parts.size() < 4)
                continue;
            qreal v[4] = {0, 0, 0, 0};
            bool ok = true;
            for (int i = 0; i < 4; ++i) {
                bool one = false;
                v[i] = parts.at(i).toDouble(&one);
                ok = ok && one;
            }
            if (!ok)
                continue;
            const QRectF r(QPointF(qMin(v[0], v[2]), qMin(v[1], v[3])),
                           QPointF(qMax(v[0], v[2]), qMax(v[1], v[3])));
            if (r.width() >= 1 && r.height() >= 1)
                out = r;
        }
    };
    // The high-resolution one first: it is the same box to more figures, and a
    // box rounded out to whole points puts the artwork half a point off ours.
    const QRectF hires = parse("%%HiResBoundingBox:");
    return hires.isValid() ? hires : parse("%%BoundingBox:");
}

/** Everything between @a begin and @a end removed, markers included. An EPSI
 *  preview is hexadecimal inside `%`-comments, so it would be skipped anyway —
 *  but it is megabytes of it, and the lexer should not walk them. */
QByteArray without(const QByteArray &in, const char *begin, const char *end)
{
    QByteArray out = in;
    forever {
        const int from = out.indexOf(begin);
        if (from < 0)
            return out;
        const int to = out.indexOf(end, from);
        if (to < 0)
            return out.left(from);
        out = out.left(from) + out.mid(to + int(qstrlen(end)));
    }
}

} // namespace

bool isEps(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("eps") || suffix == QLatin1String("epsf")
            || suffix == QLatin1String("epsi");
}

bool read(const QByteArray &bytes, Document *out, QString *error, QStringList *warnings)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QByteArray ps = postScriptSection(bytes, warnings);
    if (!ps.startsWith("%!")) {
        return fail(QCoreApplication::translate(
                "Eps", "This file does not begin with %!, so it is not PostScript."));
    }
    ps = without(ps, "%%BeginPreview", "%%EndPreview");

    const QRectF box = boundingBox(ps);
    if (!box.isValid()) {
        // The one failure, and it is the right one: the bounding box is what
        // makes an EPS a thing that can be placed on a page. Without it there
        // is no page to make and no size to make it.
        return fail(QCoreApplication::translate(
                "Eps", "This file has no %%BoundingBox, so there is no page size in it. A "
                       "PostScript document of several pages is not an EPS and cannot be "
                       "imported here."));
    }

    // Where the prolog ends and the page begins. The latest of the four
    // markers, because a definition may be in the prolog *or* in the document
    // or page setup, and everything before the page is read for definitions.
    int bodyAt = 0;
    for (const char *marker : {"%%EndComments", "%%EndProlog", "%%EndSetup", "%%EndPageSetup"}) {
        const int at = ps.lastIndexOf(marker);
        if (at >= 0)
            bodyAt = qMax(bodyAt, at + int(qstrlen(marker)));
    }
    int bodyEnd = int(ps.size());
    for (const char *marker : {"%%Trailer", "%%EOF"}) {
        const int at = ps.indexOf(marker, bodyAt);
        if (at >= 0)
            bodyEnd = qMin(bodyEnd, at);
    }

    PageStream::Lookup lookup;
    lookup.definitions = PageStream::readDefinitions(ps.left(bodyAt));

    // Points to document pixels, the y-axis turned over, and the box's own
    // origin brought to the top left — the exact inverse of the three numbers
    // `write` above puts in its one `concat`.
    constexpr qreal kPxPerPt = 96.0 / 72.0;
    const QTransform base(kPxPerPt, 0, 0, -kPxPerPt, -box.left() * kPxPerPt,
                          box.bottom() * kPxPerPt);

    const PageStream::Result marks =
            PageStream::run(ps.mid(bodyAt, bodyEnd - bodyAt), PageStream::Spelling::PostScript,
                            base, lookup, warnings);

    Document d = Document::blank();
    Page &page = d.pages[0];
    page.width = box.width() * kPxPerPt;
    page.height = box.height() * kPxPerPt;
    page.layers[0].children.clear();
    for (const Node &n : marks.nodes) {
        Node copy = n;
        copy.id = d.takeId();
        page.layers[0].children.push_back(copy);
    }

    if (marks.nodes.isEmpty() && warnings) {
        // A read that drew nothing is a successful read of a page with nothing
        // on it, and that is a sentence somebody has to be told rather than
        // left to infer from an empty window (JAN-272).
        const QString note =
                QCoreApplication::translate("Eps",
                                            "nothing in this EPS came in as shapes — every "
                                            "mark on it is something this reader refuses, "
                                            "listed above");
        if (!warnings->contains(note))
            warnings->append(note);
    }

    reseedNextId(&d);
    *out = d;
    if (error)
        error->clear();
    return true;
}

bool load(const QString &path, Document *out, QString *error, QStringList *warnings)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    if (!read(f.readAll(), out, error, warnings))
        return false;
    out->title = QFileInfo(path).completeBaseName();
    return true;
}

} // namespace Eps
