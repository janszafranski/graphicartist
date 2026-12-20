#include "Doc.h"

// The one thing `LineStyles::apply` needs that is not in this file: the gap
// table behind the Double style. Its *geometry* is Doubles' alone (§30.11);
// this is the drop-down's list of gaps.
#include "Doubles.h"
#include "Raster.h"
#include "TextLayout.h"

#include <QCryptographicHash>
#include <QPainter>
#include <QSet>
#include <QStringList>
#include <QtMath>

#include <algorithm>

namespace Doc {

namespace {
/** Declared here and defined with the rest of the geometry below: a vector
 *  pattern's tile is a command list too, and a paint is painted long before a
 *  node is. */
QPainterPath pathOfCmds(const QVector<PathCmd> &cmds, bool evenOdd);
} // namespace

QString nodeTypeName(NodeType t)
{
    switch (t) {
    case NodeType::Rect:
        return QStringLiteral("rect");
    case NodeType::Ellipse:
        return QStringLiteral("ellipse");
    case NodeType::Line:
        return QStringLiteral("line");
    case NodeType::Path:
        return QStringLiteral("path");
    case NodeType::Text:
        return QStringLiteral("text");
    case NodeType::Picture:
        return QStringLiteral("picture");
    case NodeType::Group:
        return QStringLiteral("group");
    case NodeType::Dimension:
        return QStringLiteral("dimension");
    case NodeType::Connector:
        return QStringLiteral("connector");
    }
    return QStringLiteral("rect");
}

bool nodeTypeFromName(const QString &name, NodeType *out)
{
    static const struct
    {
        const char *name;
        NodeType type;
    } table[] = {{"rect", NodeType::Rect},
                 {"ellipse", NodeType::Ellipse},
                 {"line", NodeType::Line},
                 {"path", NodeType::Path},
                 {"text", NodeType::Text},
                 {"picture", NodeType::Picture},
                 {"group", NodeType::Group},
                 {"dimension", NodeType::Dimension},
                 {"connector", NodeType::Connector}};
    for (const auto &e : table) {
        if (name == QLatin1String(e.name)) {
            *out = e.type;
            return true;
        }
    }
    return false; // an unknown type is dropped, not fatal (§4)
}

bool canHoldShapeText(const Node &n)
{
    switch (n.type) {
    case NodeType::Rect:
    case NodeType::Ellipse:
        return n.w > 0 && n.h > 0;
    case NodeType::Path:
        // Open or closed: an open curve still encloses the region its own
        // fill rule says it does, and that is the region being poured into.
        return n.cmds.size() > 1;
    case NodeType::Line:
    case NodeType::Text:
    case NodeType::Picture:
    case NodeType::Group:
    // A dimension line and a connector are derived outlines, so there is
    // nothing stable to pour text into: the container would be rebuilt from
    // its anchors the next time anything moved and the text would reflow with
    // no edit behind it. A connector's own label is Connector::label.
    case NodeType::Dimension:
    case NodeType::Connector:
        break;
    }
    return false;
}

// ------------------------------------------------------------------ paint ---

bool Stop::operator==(const Stop &o) const
{
    return qFuzzyCompare(at + 1, o.at + 1) && colour.rgb() == o.colour.rgb()
            && qFuzzyCompare(alpha + 1, o.alpha + 1);
}

QColor Stop::effective() const
{
    QColor c = colour;
    c.setAlphaF(qBound(0.0, alpha, 1.0));
    return c;
}

// ---------------------------------------------------------------- pattern ---

bool PatternElement::operator==(const PatternElement &o) const
{
    return cmds == o.cmds && stroked == o.stroked && qFuzzyCompare(width + 1, o.width + 1)
            && paper == o.paper && evenOdd == o.evenOdd;
}

bool Pattern::operator==(const Pattern &o) const
{
    return name == o.name && category == o.category && tile == o.tile && elements == o.elements
            && qFuzzyCompare(scale + 1, o.scale + 1)
            && qFuzzyCompare(spacing + 1, o.spacing + 1)
            && qFuzzyCompare(rotation + 1, o.rotation + 1) && ink.rgba() == o.ink.rgba()
            && paper.rgba() == o.paper.rgba();
}

namespace {

// The spec's 1–1000% on §7.14 #8 and #9, as the multipliers they are. Clamped
// here rather than at the spin boxes so a file cannot arrive with a scale that
// asks for a tile the size of the page.
constexpr qreal kPatternMin = 0.01;
constexpr qreal kPatternMax = 10.0;

QColor withAlpha(QColor c, qreal alpha)
{
    c.setAlphaF(qBound(0.0, c.alphaF() * qBound(0.0, alpha, 1.0), 1.0));
    return c;
}

} // namespace

QSizeF Pattern::pitch() const
{
    const qreal s = qBound(kPatternMin, scale, kPatternMax);
    const qreal g = qBound(kPatternMin, spacing, kPatternMax);
    return QSizeF(qMax(0.01, tile.width() * s * g), qMax(0.01, tile.height() * s * g));
}

QVector<PatternElement> Pattern::placed() const
{
    const qreal s = qBound(kPatternMin, scale, kPatternMax);
    const QSizeF step = pitch();
    // `scale` grows the ink, `spacing` only grows the gap — which is the whole
    // difference between the spec's two spin boxes. So the content is drawn at
    // its scaled size and centred in whatever room the pitch leaves it, and a
    // dot screen at 400% spacing is the same dot further apart.
    const QTransform m = QTransform::fromScale(s, s)
            * QTransform::fromTranslate((step.width() - tile.width() * s) / 2.0,
                                        (step.height() - tile.height() * s) / 2.0);

    QVector<PatternElement> out;
    out.reserve(elements.size());
    for (const PatternElement &e : elements) {
        PatternElement c = e;
        c.width = e.width * s;
        for (PathCmd &cmd : c.cmds) {
            cmd.c1 = m.map(cmd.c1);
            cmd.c2 = m.map(cmd.c2);
            cmd.p = m.map(cmd.p);
        }
        out.push_back(c);
    }
    return out;
}

QImage Pattern::image(qreal pixelsPerUnit, qreal alpha) const
{
    const QSizeF step = pitch();
    // 4096 is the ceiling a 1000%-scaled tile at 800% zoom would otherwise go
    // past; beyond it the tile stops getting crisper and starts costing
    // megabytes, so it clamps rather than refusing to paint.
    const qreal ppu = qBound(0.05, pixelsPerUnit, 256.0);
    const int w = qBound(1, qRound(step.width() * ppu), 4096);
    const int h = qBound(1, qRound(step.height() * ppu), 4096);

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ground = withAlpha(paper, alpha);
    if (ground.alpha() > 0)
        p.fillRect(QRect(0, 0, w, h), ground);

    // Tile units to the image's own pixels, taken from the rounded size rather
    // than from `ppu`: the brush below undoes exactly this matrix, so a tile
    // that rounded up by half a pixel still repeats seamlessly.
    p.scale(w / step.width(), h / step.height());

    const QVector<PatternElement> items = placed();
    const QColor inkc = withAlpha(ink, alpha);
    const QColor paperc = ground;
    // The eight neighbours as well as this tile, so geometry that crosses an
    // edge arrives back on the other side. That is what makes a 45° hatch a
    // continuous line across the fill instead of a row of dashes.
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            p.save();
            p.translate(dx * step.width(), dy * step.height());
            for (const PatternElement &e : items) {
                const QColor c = e.paper ? paperc : inkc;
                if (c.alpha() == 0)
                    continue;
                const QPainterPath path = pathOfCmds(e.cmds, e.evenOdd);
                if (path.isEmpty())
                    continue;
                if (e.stroked) {
                    p.setPen(QPen(c, qMax(0.01, e.width), Qt::SolidLine, Qt::RoundCap,
                                  Qt::RoundJoin));
                    p.setBrush(Qt::NoBrush);
                    p.drawPath(path);
                } else {
                    p.setPen(Qt::NoPen);
                    p.setBrush(c);
                    p.drawPath(path);
                }
            }
            p.restore();
        }
    }
    p.end();
    return img;
}

// ----------------------------------------------------------------- bitmap ---

bool Bitmap::operator==(const Bitmap &o) const
{
    return name == o.name && category == o.category && asset == o.asset
            && pixelSize == o.pixelSize && qFuzzyCompare(dpi + 1, o.dpi + 1)
            && qFuzzyCompare(scale + 1, o.scale + 1)
            && qFuzzyCompare(rotation + 1, o.rotation + 1);
}

QSizeF Bitmap::pitch() const
{
    const qreal s = qBound(kPatternMin, scale, kPatternMax);
    // The pixels at their own dpi, which is what "insert at 100%" means for a
    // photograph (`Raster::naturalSize`) and so what Scale 100% has to mean
    // for one used as a fill.
    const qreal unit = 96.0 / qMax(1.0, dpi);
    return QSizeF(qMax(0.01, pixelSize.width() * unit * s),
                  qMax(0.01, pixelSize.height() * unit * s));
}

QImage Bitmap::image(const Document *d, qreal alpha) const
{
    if (!d || asset.isEmpty())
        return QImage();
    const QByteArray bytes = d->assets.value(asset);
    if (bytes.isEmpty())
        return QImage();
    // Decoded here rather than through `Raster::source`, which answers a
    // *picture* — a crop, a cutout mask and a filter stack are a picture node's
    // instructions over its bytes and mean nothing to a fill (§16.1).
    QImage img = QImage::fromData(bytes);
    if (img.isNull())
        return QImage();
    const qreal a = qBound(0.0, alpha, 1.0);
    if (qFuzzyCompare(a + 1, 2.0))
        return img;
    // One pass over the pixels, which is the only thing `alpha` can honestly
    // mean on an image: the brush below has no opacity of its own.
    QImage faded(img.size(), QImage::Format_ARGB32_Premultiplied);
    faded.fill(Qt::transparent);
    QPainter p(&faded);
    p.setOpacity(a);
    p.drawImage(0, 0, img);
    p.end();
    return faded;
}

// ----------------------------------------------------------------- plasma ---

namespace {

// A plasma is deterministic from its seed and periodic across its tile, and
// both of those are properties of this hash rather than of a random generator:
// there is no state to carry, so the same cell answers the same value whoever
// asks and in whatever order. The constants are the usual odd 32-bit mixers.
quint32 noiseHash(quint32 x, quint32 y, quint32 seed)
{
    quint32 h = seed * 0x9e3779b9u;
    h ^= x * 0x85ebca6bu;
    h = (h << 13) | (h >> 19);
    h ^= y * 0xc2b2ae35u;
    h = (h << 11) | (h >> 21);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    return h;
}

/** Value noise on a @a period × @a period lattice, wrapping at the edge so the
 *  field is periodic in both directions — which is the whole of why a plasma
 *  tile has no seam. Smoothstep interpolation: a plasma wants round blobs, and
 *  linear interpolation puts a visible diamond grid through them. */
qreal valueNoise(qreal u, qreal v, int period, quint32 seed)
{
    const auto lattice = [period, seed](int x, int y) {
        const quint32 wx = quint32(((x % period) + period) % period);
        const quint32 wy = quint32(((y % period) + period) % period);
        return noiseHash(wx, wy, seed) / qreal(0xffffffffu);
    };
    const qreal fx = u * period;
    const qreal fy = v * period;
    const int x0 = int(std::floor(fx));
    const int y0 = int(std::floor(fy));
    const qreal tx = fx - x0;
    const qreal ty = fy - y0;
    const qreal sx = tx * tx * (3.0 - 2.0 * tx);
    const qreal sy = ty * ty * (3.0 - 2.0 * ty);
    const qreal a = lattice(x0, y0) + (lattice(x0 + 1, y0) - lattice(x0, y0)) * sx;
    const qreal b = lattice(x0, y0 + 1) + (lattice(x0 + 1, y0 + 1) - lattice(x0, y0 + 1)) * sx;
    return a + (b - a) * sy;
}

/** @a ramp as 256 entries, with @a alpha folded in — so colouring a field is a
 *  table lookup per pixel rather than two stop searches and an interpolation.
 *  Shared by the plasma and by the four gradients `Paint::brush()` renders
 *  itself, which is the only reason it is out here. */
QVector<QRgb> rampTable(const QVector<Stop> &ramp, qreal alpha)
{
    const qreal a = qBound(0.0, alpha, 1.0);
    QVector<Stop> stops = ramp;
    std::sort(stops.begin(), stops.end(),
              [](const Stop &x, const Stop &y) { return x.at < y.at; });
    if (stops.isEmpty())
        stops = {Stop{0.0, Qt::black, 1.0}, Stop{1.0, Qt::white, 1.0}};
    if (stops.size() == 1)
        stops.push_back(Stop{1.0, stops.first().colour.lighter(185), stops.first().alpha});
    QVector<QRgb> lut(256);
    for (int i = 0; i < 256; ++i) {
        const qreal t = i / 255.0;
        int hi = 0;
        while (hi < stops.size() && stops.at(hi).at < t)
            ++hi;
        const Stop &after = stops.at(qMin(hi, stops.size() - 1));
        const Stop &before = stops.at(qMax(0, hi - 1));
        const qreal span = after.at - before.at;
        const qreal f = span > 1e-9 ? qBound(0.0, (t - before.at) / span, 1.0) : 0.0;
        const QColor c0 = before.effective();
        const QColor c1 = after.effective();
        const QColor c = QColor::fromRgbF(
                c0.redF() + (c1.redF() - c0.redF()) * f,
                c0.greenF() + (c1.greenF() - c0.greenF()) * f,
                c0.blueF() + (c1.blueF() - c0.blueF()) * f,
                qBound(0.0, (c0.alphaF() + (c1.alphaF() - c0.alphaF()) * f) * a, 1.0));
        lut[i] = c.rgba();
    }
    return lut;
}

} // namespace

bool Plasma::operator==(const Plasma &o) const
{
    return name == o.name && category == o.category && seed == o.seed
            && qFuzzyCompare(scale + 1, o.scale + 1) && tile == o.tile && octaves == o.octaves
            && qFuzzyCompare(roughness + 1, o.roughness + 1) && ridged == o.ridged;
}

QSizeF Plasma::pitch() const
{
    const qreal s = qBound(kPatternMin, scale, kPatternMax);
    return QSizeF(qMax(0.01, tile.width() * s), qMax(0.01, tile.height() * s));
}

qreal Plasma::at(qreal u, qreal v) const
{
    // Octaves on 2, 4, 8, … lattices. Each period divides the tile exactly, so
    // every octave is periodic and the sum of them is too.
    const int n = qBound(1, octaves, 8);
    const qreal gain = qBound(0.05, roughness, 0.95);
    qreal sum = 0;
    qreal weight = 0;
    qreal amp = 1.0;
    int period = 2;
    for (int i = 0; i < n; ++i) {
        sum += amp * valueNoise(u, v, period, seed + quint32(i) * 0x1000193u);
        weight += amp;
        amp *= gain;
        period *= 2;
    }
    qreal f = weight > 0 ? sum / weight : 0.5;
    if (ridged) {
        // Folded about the middle: the ramp is then walked out and back, which
        // reads as veining rather than as cloud.
        f = 1.0 - qAbs(f * 2.0 - 1.0);
    }
    return qBound(0.0, f, 1.0);
}

QImage Plasma::image(qreal pixelsPerUnit, const QVector<Stop> &ramp, qreal alpha) const
{
    const QSizeF step = pitch();
    // The same clamp a pattern tile takes, and for the same two reasons: past
    // 4096 it stops getting smoother and starts costing megabytes, and below
    // 1px there is nothing to paint.
    const qreal ppu = qBound(0.05, pixelsPerUnit, 256.0);
    const int w = qBound(1, qRound(step.width() * ppu), 4096);
    const int h = qBound(1, qRound(step.height() * ppu), 4096);
    const qreal a = qBound(0.0, alpha, 1.0);

    const QVector<QRgb> lut = rampTable(ramp, a);

    QImage img(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        // The pixel *centre*, so the field is sampled symmetrically and the
        // first and last rows of the tile are not the same lattice row twice.
        const qreal v = (y + 0.5) / h;
        for (int x = 0; x < w; ++x)
            line[x] = lut.at(int(qBound(0.0, at((x + 0.5) / w, v), 1.0) * 255.0 + 0.5));
    }
    return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// ------------------------------------------------------------------ paint ---

bool Paint::operator==(const Paint &o) const
{
    if (kind != o.kind || !qFuzzyCompare(alpha + 1, o.alpha + 1))
        return false;
    if (isPattern())
        return pat == o.pat;
    if (isBitmap())
        return bmp == o.bmp && colour.rgb() == o.colour.rgb();
    if (isPlasma())
        return plas == o.plas && stops == o.stops;
    if (!isGradient())
        return colour.rgb() == o.colour.rgb();
    // A patch's fill path *is* `corners`, and it reads neither end of the axis,
    // so comparing the axis as well would call two identical three-colour fills
    // different over two numbers neither of them paints with.
    if (isPatch())
        return stops == o.stops && corners == o.corners;
    return stops == o.stops && from == o.from && to == o.to;
}

QColor Paint::effective() const
{
    // A pattern's one colour is its ink: it is what the Colour panel shows, what
    // the colour picker lifts, and what a `.jai` or an SVG reader that does not
    // understand patterns degrades to.
    if (isPattern())
        return withAlpha(pat.ink, alpha);
    // A bitmap's one colour is its fallback and nothing cleverer: averaging the
    // pixels would need the document, which is the one thing every caller of
    // this is asking *because* it has not got.
    if (isBitmap())
        return withAlpha(colour, alpha);
    if ((isPlasma() || isGradient()) && !stops.isEmpty()) {
        QColor c = rampStops().first().effective();
        c.setAlphaF(qBound(0.0, c.alphaF() * alpha, 1.0));
        return c;
    }
    QColor c = colour;
    c.setAlphaF(qBound(0.0, alpha, 1.0));
    return c;
}

Paint Paint::none()
{
    Paint p;
    p.kind = None;
    return p;
}

Paint Paint::solid(const QColor &c, qreal a)
{
    Paint p;
    p.kind = Solid;
    p.colour = c;
    p.alpha = a;
    return p;
}

Paint Paint::pattern(const Doc::Pattern &tile)
{
    Paint p;
    p.kind = Pattern;
    p.pat = tile;
    // The swatch a reader that does not understand patterns falls back to —
    // §4's "degrade rather than fail", the same rule a gradient follows.
    p.colour = tile.ink;
    return p;
}

Paint Paint::bitmap(const Doc::Bitmap &image, const QColor &fallback)
{
    Paint p;
    p.kind = Bitmap;
    p.bmp = image;
    // §4's "degrade rather than fail" again, and it carries more weight here
    // than for a pattern: a bitmap fill can fail to resolve *in this build*
    // too, when the asset is not in the document the brush was handed.
    p.colour = fallback.isValid() ? fallback : QColor(Qt::lightGray);
    return p;
}

Paint Paint::plasma(const Doc::Plasma &field, const QColor &a, const QColor &b)
{
    Paint p;
    p.kind = Plasma;
    p.plas = field;
    p.colour = a;
    p.stops = {Stop{0.0, a, a.alphaF()}, Stop{1.0, b, b.alphaF()}};
    return p;
}

int Paint::defaultCornerCount(Kind k)
{
    switch (k) {
    case ThreeColour:
        return 3;
    case FourColour:
        return 4;
    case Mesh:
        // The box's four corners *and* its four edge midpoints. "Mesh fills work
        // like gradient fills but with a more complex fill path" (g. 92) is the
        // whole of what the guide says about them, and eight nodes round the box
        // is that sentence read literally — the same interpolation as the three-
        // and four-colour fills over a path with more corners in it.
        return 8;
    default:
        return 0;
    }
}

QVector<QPointF> Paint::defaultCorners(Kind k)
{
    switch (k) {
    case ThreeColour:
        // Apex at the top, base along the bottom: the triangle g. 102 prints,
        // and the one arrangement where all three corners are on the box.
        return {QPointF(0.5, 0), QPointF(0, 1), QPointF(1, 1)};
    case FourColour:
        return {QPointF(0, 0), QPointF(1, 0), QPointF(1, 1), QPointF(0, 1)};
    case Mesh:
        return {QPointF(0, 0),   QPointF(0.5, 0), QPointF(1, 0),   QPointF(1, 0.5),
                QPointF(1, 1),   QPointF(0.5, 1), QPointF(0, 1),   QPointF(0, 0.5)};
    default:
        return {};
    }
}

Paint Paint::gradient(Kind kind, const QColor &a, const QColor &b)
{
    Paint p;
    p.kind = kind < Linear ? Linear : kind;
    p.colour = a;
    p.stops = {Stop{0.0, a, a.alphaF()}, Stop{1.0, b, b.alphaF()}};
    switch (p.kind) {
    case Linear:
        p.from = QPointF(0, 0.5);
        p.to = QPointF(1, 0.5);
        break;
    case Radial:
    case Elliptical:
    case Conical:
    case Square:
        // Centred, with the handle out to the right-hand edge: a radial ramp
        // then reaches the sides of the bounding box exactly, and a square one
        // reaches the left and right edges.
        p.from = QPointF(0.5, 0.5);
        p.to = QPointF(1, 0.5);
        break;
    case ThreeColour:
    case FourColour:
    case Mesh: {
        p.corners = defaultCorners(p.kind);
        // One stop per corner, spread evenly between the two colours asked for,
        // because a patch with two stops and eight corners would leave six of
        // them reading the same end of a ramp nobody aimed.
        const int n = p.corners.size();
        QVector<Stop> spread;
        for (int i = 0; i < n; ++i) {
            spread.push_back(p.rampAt(n > 1 ? qreal(i) / (n - 1) : 0.0));
        }
        p.stops = spread;
        break;
    }
    default:
        break;
    }
    return p;
}

Stop Paint::rampAt(qreal t) const
{
    const QVector<Stop> ramp = rampStops();
    const qreal u = qBound(0.0, t, 1.0);
    int hi = 0;
    while (hi < ramp.size() && ramp.at(hi).at < u)
        ++hi;
    const Stop &after = ramp.at(qMin(hi, ramp.size() - 1));
    const Stop &before = ramp.at(qMax(0, hi - 1));
    const qreal span = after.at - before.at;
    const qreal f = span > 1e-9 ? qBound(0.0, (u - before.at) / span, 1.0) : 0.0;
    Stop out;
    out.at = u;
    out.colour = QColor::fromRgbF(
            before.colour.redF() + (after.colour.redF() - before.colour.redF()) * f,
            before.colour.greenF() + (after.colour.greenF() - before.colour.greenF()) * f,
            before.colour.blueF() + (after.colour.blueF() - before.colour.blueF()) * f);
    out.alpha = qBound(0.0, before.alpha + (after.alpha - before.alpha) * f, 1.0);
    return out;
}

namespace {

/** The one colour a paint is showing — what §10.3's "automatic gradients track
 *  the object's current colour" and g. 106's same rule for patterns both need.
 *
 *  Not `effective()`: that folds `alpha` in, and every caller here is building
 *  a paint that carries `alpha` itself, so folding it twice would darken the
 *  object on every change of fill type. */
QColor showing(const Paint &p)
{
    if (p.isPattern())
        return p.pat.ink;
    if ((p.isPlasma() || p.isGradient()) && !p.stops.isEmpty())
        return p.rampStops().first().colour;
    return p.colour;
}

} // namespace

Paint Paint::asGradient(Kind kind) const
{
    const QColor base = (isGradient() || isPlasma()) && !stops.isEmpty()
            ? rampStops().first().colour
            : (kind == None ? Qt::black : colour);
    // Tracking the object's current colour means the first stop is that colour;
    // the second is the same hue taken to white, which reads as a highlight
    // rather than as an arbitrary second colour.
    QColor pale = base.lighter(185);
    Paint out = gradient(kind, base, pale);
    out.alpha = alpha;
    if (isGradient()) {
        if (out.isPatch()) {
            // A patch's stops are one per corner, so a ramp already in hand is
            // *sampled* at the corners rather than copied: nine stops on a
            // three-colour fill would be six nobody can see and a mesh built
            // from two would be six corners reading one end of the ramp.
            const int n = out.corners.size();
            QVector<Stop> spread;
            for (int i = 0; i < n; ++i)
                spread.push_back(rampAt(n > 1 ? qreal(i) / (n - 1) : 0.0));
            out.stops = spread;
            // And a fill path the user has already dragged survives a change of
            // kind only when the new kind has the same number of corners to put
            // it on — three points are not a mesh and eight are not a triangle.
            if (isPatch() && corners.size() == n)
                out.corners = corners;
        } else {
            out.stops = stops;
        }
        // Keep an axis the user has already dragged, unless the kind's own
        // geometry means something different by it. A patch reads neither end,
        // so there is nothing to carry either way.
        if (!out.isPatch() && !isPatch() && out.isCentred() == isCentred()) {
            out.from = from;
            out.to = to;
        }
    }
    return out;
}

Paint Paint::asPattern(const Doc::Pattern &tile) const
{
    Paint out = pattern(tile);
    out.alpha = alpha;
    if (isPattern()) {
        out.pat.scale = pat.scale;
        out.pat.spacing = pat.spacing;
        out.pat.rotation = pat.rotation;
        out.pat.ink = pat.ink;
        out.pat.paper = pat.paper;
    } else {
        QColor base = showing(*this);
        if (!base.isValid())
            base = Qt::black;
        out.pat.ink = base;
    }
    out.colour = out.pat.ink;
    return out;
}

Paint Paint::asBitmap(const Doc::Bitmap &image) const
{
    QColor base = showing(*this);
    if (!base.isValid())
        base = Qt::lightGray;
    Paint out = bitmap(image, base);
    out.alpha = alpha;
    // Scale and Rotation are statements about the object and not about the
    // picture, so swapping one bitmap for another keeps them — the same rule
    // `asPattern` follows for its four knobs. A *bitmap's* own two come from
    // whichever of the three textured kinds was there before, because the Fill
    // row's spins are one pair of controls over all three (§7.14 #8, #10).
    if (isBitmap()) {
        out.bmp.scale = bmp.scale;
        out.bmp.rotation = bmp.rotation;
    } else if (isPattern()) {
        out.bmp.scale = pat.scale;
        out.bmp.rotation = pat.rotation;
    } else if (isPlasma()) {
        out.bmp.scale = plas.scale;
    }
    return out;
}

Paint Paint::asPlasma(const Doc::Plasma &field) const
{
    QColor base = showing(*this);
    if (!base.isValid())
        base = Qt::black;
    Paint out = plasma(field, base, base.lighter(185));
    out.alpha = alpha;
    // A ramp already in hand is kept, so what this returns is always a plasma
    // with something to colour it. Not the last word on the colours: a preset
    // overwrites them in `Editor::setFillPlasma`, because Cloud, Fire, Ice and
    // Spectrum are palettes and a gallery of twelve cells that all came out
    // the object's own blue would be a gallery of one.
    if ((isPlasma() || isGradient()) && stops.size() >= 2)
        out.stops = stops;
    if (isPlasma())
        out.plas.scale = plas.scale;
    else if (isPattern())
        out.plas.scale = pat.scale;
    else if (isBitmap())
        out.plas.scale = bmp.scale;
    return out;
}

QVector<Stop> Paint::rampStops() const
{
    QVector<Stop> out = stops;
    std::sort(out.begin(), out.end(),
              [](const Stop &a, const Stop &b) { return a.at < b.at; });
    if (out.isEmpty())
        out.push_back(Stop{0.0, colour, 1.0});
    if (out.size() == 1)
        out.push_back(Stop{1.0, out.first().colour.lighter(185), out.first().alpha});
    return out;
}

namespace {

/** The longest side of a rendered gradient's raster, in device pixels.
 *
 *  Lower than the 4096 a plasma tile takes, and for a reason that is the other
 *  way round: a plasma tile is one small image repeated, so a big one costs
 *  little and buys detail, where one of these covers a whole object and has no
 *  detail to buy — it is a *smooth* field, so a 1024-pixel raster stretched over
 *  a page-sized shape is as good as the gradient it approximates. Past that it
 *  is only megabytes and, for a patch, a transcendental per pixel.
 *
 *  The soft spot this leaves is the same one a plasma has (FORMATS §13.16): a
 *  shape bigger than the cap is painted from an upsampled raster, and whether
 *  that is smoothed is the painter's `SmoothPixmapTransform` and not ours. */
constexpr int kSampledMax = 1024;

/** The most corners a patch is rendered from. Not a limit on the *model* — a
 *  file is free to carry more and they survive a round trip — only on how many
 *  the per-pixel weights are computed over, so the inner loop can keep them on
 *  the stack. Eight is the biggest one this application makes. */
constexpr int kPatchMax = 32;

QRgb mixRgba(QRgb a, QRgb b, qreal f)
{
    const qreal g = qBound(0.0, f, 1.0);
    const auto chan = [g](int x, int y) { return int(x + (y - x) * g + 0.5); };
    return qRgba(chan(qRed(a), qRed(b)), chan(qGreen(a), qGreen(b)), chan(qBlue(a), qBlue(b)),
                 chan(qAlpha(a), qAlpha(b)));
}

/** The colour at @a v of the patch whose @a n corners are @a poly, each wearing
 *  the colour in @a cc, by **mean value coordinates**.
 *
 *  One interpolation for all three patch kinds, which is why there is one
 *  function here and not three: over a triangle the weights *are* barycentric
 *  coordinates, so a three-colour fill is exactly the triangle g. 102 prints;
 *  over four corners they are the smooth quad DrawPlus's four-colour fill is;
 *  and over any number from three up they are the mesh. They are also defined
 *  **outside** the polygon, which is what a three-colour fill needs — the
 *  triangle does not reach the corners of the box, and the honest answer there
 *  is the same ramp carried on rather than a hard edge.
 *
 *  tan(α/2) is taken as cross/(r₁r₂ + dot) rather than through `atan2`: the
 *  identity is exact, and the inner loop is then one square root per corner
 *  instead of a square root and an arc tangent. */
QRgb patchColourAt(const QPointF *poly, const QRgb *cc, int n, QPointF v)
{
    constexpr qreal eps = 1e-9;
    qreal dx[kPatchMax], dy[kPatchMax], r[kPatchMax], half[kPatchMax], wt[kPatchMax];
    for (int i = 0; i < n; ++i) {
        dx[i] = poly[i].x() - v.x();
        dy[i] = poly[i].y() - v.y();
        r[i] = std::sqrt(dx[i] * dx[i] + dy[i] * dy[i]);
        // On a corner, the corner's own colour: the weights below would divide
        // by nothing, and the limit is this anyway.
        if (r[i] < eps)
            return cc[i];
    }
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const qreal cross = dx[i] * dy[j] - dy[i] * dx[j];
        const qreal dot = dx[i] * dx[j] + dy[i] * dy[j];
        const qreal denom = r[i] * r[j] + dot;
        // Zero denominator means the two corners are at 180° from here, which
        // happens on the edge between them and nowhere else. The colour there
        // is that edge's own interpolation.
        if (qAbs(denom) < eps)
            return mixRgba(cc[i], cc[j], r[i] / (r[i] + r[j]));
        half[i] = cross / denom;
    }
    qreal sum = 0;
    for (int i = 0; i < n; ++i) {
        wt[i] = (half[(i + n - 1) % n] + half[i]) / r[i];
        sum += wt[i];
    }
    if (qAbs(sum) < eps)
        return cc[0];
    qreal cr = 0, cg = 0, cb = 0, ca = 0;
    for (int i = 0; i < n; ++i) {
        const qreal f = wt[i] / sum;
        cr += qRed(cc[i]) * f;
        cg += qGreen(cc[i]) * f;
        cb += qBlue(cc[i]) * f;
        ca += qAlpha(cc[i]) * f;
    }
    // Outside the polygon a weight can be negative, so the extrapolated colour
    // can leave the cube it came from. Clamped rather than renormalised: the
    // channel that ran out is the one to hold, and scaling all four would shift
    // the hue of a colour that was only a little over.
    const auto clamp = [](qreal x) { return qBound(0, int(x + 0.5), 255); };
    return qRgba(clamp(cr), clamp(cg), clamp(cb), clamp(ca));
}

/** The raster `brush()` paints `Square` and the three patch kinds from, over
 *  @a bounds at @a pixelsPerUnit device pixels per document unit. */
QImage sampledImage(const Paint &p, const QRectF &b, qreal pixelsPerUnit)
{
    const qreal ppu = qBound(0.05, pixelsPerUnit, 256.0);
    const int w = qBound(1, qRound(b.width() * ppu), kSampledMax);
    const int h = qBound(1, qRound(b.height() * ppu), kSampledMax);
    const QVector<QRgb> lut = rampTable(p.rampStops(), p.alpha);
    const auto toLocal = [&b](QPointF u) {
        return QPointF(b.left() + u.x() * b.width(), b.top() + u.y() * b.height());
    };
    // The pixel *centre*, the same sampling a plasma tile uses and for the same
    // reason: a field read at the pixel's corner is half a pixel off.
    const auto pixel = [&b, w, h](int x, int y) {
        return QPointF(b.left() + (x + 0.5) / w * b.width(),
                       b.top() + (y + 0.5) / h * b.height());
    };

    QImage img(w, h, QImage::Format_ARGB32);
    if (p.kind == Paint::Square) {
        // A true square in the node's own local units — the Chebyshev twin of
        // Radial's true circle, rather than Elliptical's circle squashed by the
        // box. `to` gives both the half-side and the angle, so the one handle
        // sizes the square *and* turns it; a radial handle only sizes.
        const QPointF c = toLocal(p.from);
        const QPointF e = toLocal(p.to);
        const qreal rx = e.x() - c.x();
        const qreal ry = e.y() - c.y();
        const qreal r = qMax(std::sqrt(rx * rx + ry * ry), 1e-6);
        const qreal cosT = rx / r;
        const qreal sinT = ry / r;
        for (int y = 0; y < h; ++y) {
            auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QPointF q = pixel(x, y);
                const qreal ux = q.x() - c.x();
                const qreal uy = q.y() - c.y();
                const qreal fx = ux * cosT + uy * sinT;
                const qreal fy = -ux * sinT + uy * cosT;
                const qreal t = qBound(0.0, qMax(qAbs(fx), qAbs(fy)) / r, 1.0);
                line[x] = lut.at(int(t * 255.0 + 0.5));
            }
        }
        return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    // A patch interpolates in **bounding-box units**, where Square above works
    // in local ones. Mean value coordinates are not invariant under an
    // anisotropic scale, so the choice is real and this is the side Elliptical
    // is already on: the fill is then defined by the corners alone, the same
    // object on two differently-proportioned shapes reads the same way, and the
    // SVG writer's raster over a unit box is *these* pixels rather than nearly
    // them. `bounds` therefore only fixes how many pixels to render.
    const int n = qMin(p.corners.size(), kPatchMax);
    QPointF poly[kPatchMax];
    QRgb cc[kPatchMax];
    for (int i = 0; i < n; ++i) {
        poly[i] = p.corners.at(i);
        // Corner `i` is the ramp at `i / (n - 1)` — which is where `gradient()`
        // put stop `i`, so this reads the stop the panels edit and does not keep
        // a second opinion about which colour belongs to which corner.
        cc[i] = lut.at(int((n > 1 ? qreal(i) / (n - 1) : 0.0) * 255.0 + 0.5));
    }
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        const qreal v = (y + 0.5) / h;
        for (int x = 0; x < w; ++x)
            line[x] = patchColourAt(poly, cc, n, QPointF((x + 0.5) / w, v));
    }
    return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

} // namespace

QImage Paint::sampled(const QRectF &bounds, qreal pixelsPerUnit) const
{
    // A patch with fewer than three corners is not a patch, so there is nothing
    // to render: `brush()` reads the null image as "degrade to the solid you
    // already carry", the same answer a one-stop gradient gets.
    if (!isSampled() || (isPatch() && corners.size() < 3))
        return QImage();
    const QRectF b = bounds.normalized();
    if (b.width() <= 0 || b.height() <= 0)
        return QImage();
    return sampledImage(*this, b, pixelsPerUnit);
}

QBrush Paint::brush(const QRectF &bounds, qreal pixelsPerUnit, const Document *d) const
{
    if (kind == None)
        return QBrush(Qt::NoBrush);
    if (kind == Solid)
        return QBrush(effective());

    // A bitmap and a plasma are anchored at the object's **local origin** for
    // the same reason a pattern is (§13.11): the node's own transform then
    // carries the fill with it, reshaping a node does not slide the texture
    // under the artwork, and the SVG writer can say it in one `<pattern>` at
    // the origin rather than one per object. `bounds` is unused by all three.
    if (kind == Bitmap) {
        const QImage img = bmp.image(d, alpha);
        if (img.isNull() || img.width() < 1 || img.height() < 1)
            return QBrush(effective());
        const QSizeF step = bmp.pitch();
        QBrush out(img);
        // The image at its own resolution, scaled by the matrix the painter is
        // about to apply — which is why a bitmap fill does not read
        // `pixelsPerUnit`. There is no re-rendering to do: the pixels are the
        // pixels, and asking for more of them would be inventing some.
        QTransform m;
        m.rotate(bmp.rotation);
        m.scale(step.width() / img.width(), step.height() / img.height());
        out.setTransform(m);
        return out;
    }

    if (kind == Plasma) {
        const QImage img = plas.image(pixelsPerUnit, rampStops(), alpha);
        if (img.isNull() || img.width() < 1 || img.height() < 1)
            return QBrush(effective());
        const QSizeF step = plas.pitch();
        QBrush out(img);
        // Taken from the rounded size rather than from `pixelsPerUnit`, so a
        // field that rounded up by half a pixel still repeats seamlessly — the
        // same arithmetic `Pattern::image` relies on. No rotation: §7.14 #10 is
        // bitmap and vector only.
        QTransform m;
        m.scale(step.width() / img.width(), step.height() / img.height());
        out.setTransform(m);
        return out;
    }

    if (kind == Pattern) {
        if (pat.elements.isEmpty())
            return QBrush(effective());
        const QImage img = pat.image(pixelsPerUnit, alpha);
        if (img.isNull() || img.width() < 1 || img.height() < 1)
            return QBrush(effective());
        const QSizeF step = pat.pitch();
        QBrush out(img);
        // Anchored at the object's **local origin**, not at its bounding box:
        // the tiling then moves, scales and rotates with the object (which is
        // what a gradient's bounding-box axis buys it) *and* stays put when a
        // node is reshaped, which a box-anchored pattern would not. It is also
        // what lets the SVG writer say this in one `<pattern>` at x=0,y=0
        // instead of one per object. `bounds` is unused here for that reason.
        QTransform m;
        m.rotate(pat.rotation);
        m.scale(step.width() / img.width(), step.height() / img.height());
        out.setTransform(m);
        return out;
    }

    // Bounding-box units to local coordinates. A zero-extent box (a flat line,
    // a degenerate shape) has no bounding box to be relative to, so the paint
    // falls back to its first stop rather than drawing nothing.
    const QRectF b = bounds.normalized();
    if (b.width() <= 0 || b.height() <= 0)
        return QBrush(effective());

    // The four Qt has no gradient for are rendered over the box and handed back
    // as a texture (FORMATS §13.16). A patch with fewer than three corners is
    // not a patch — it degrades to the solid it carries, the same answer a
    // one-stop gradient gets, so a hand-edited file cannot paint a guess.
    if (isSampled()) {
        const QImage img = sampled(b, pixelsPerUnit);
        if (img.isNull() || img.width() < 1 || img.height() < 1)
            return QBrush(effective());
        QBrush out(img);
        // Anchored at the box, not at the origin: unlike a tile this raster
        // *is* the bounding box, which is what makes `corners` and the axis
        // mean the same thing here that they do everywhere else.
        out.setTransform(QTransform::fromScale(b.width() / img.width(), b.height() / img.height())
                         * QTransform::fromTranslate(b.left(), b.top()));
        return out;
    }

    const auto toLocal = [&b](QPointF u) {
        return QPointF(b.left() + u.x() * b.width(), b.top() + u.y() * b.height());
    };
    const QPointF c = toLocal(from);
    const QPointF e = toLocal(to);

    QGradient *g = nullptr;
    switch (kind) {
    case Linear:
        g = new QLinearGradient(c, e);
        break;
    case Radial: {
        const qreal r = std::hypot(e.x() - c.x(), e.y() - c.y());
        g = new QRadialGradient(c, qMax(r, 1e-6));
        break;
    }
    case Elliptical: {
        // Qt has no elliptical gradient, so this is a circular one left in
        // bounding-box space and squashed by Qt's ObjectMode — which is also
        // exactly how SVG's objectBoundingBox radial gradient behaves on a
        // box that is not square.
        const qreal r = std::hypot(to.x() - from.x(), to.y() - from.y());
        auto *rg = new QRadialGradient(from, qMax(r, 1e-6));
        rg->setCoordinateMode(QGradient::ObjectMode);
        g = rg;
        break;
    }
    case Conical: {
        const qreal angle = -std::atan2(e.y() - c.y(), e.x() - c.x()) * 180.0 / M_PI;
        g = new QConicalGradient(c, angle);
        break;
    }
    default:
        break;
    }
    if (!g)
        return QBrush(effective());

    for (const Stop &s : rampStops()) {
        QColor sc = s.effective();
        sc.setAlphaF(qBound(0.0, sc.alphaF() * qBound(0.0, alpha, 1.0), 1.0));
        g->setColorAt(qBound(0.0, s.at, 1.0), sc);
    }
    const QBrush out(*g);
    delete g;
    return out;
}

QString paintKindName(Paint::Kind k)
{
    switch (k) {
    case Paint::None:
        return QStringLiteral("none");
    case Paint::Solid:
        return QStringLiteral("solid");
    case Paint::Pattern:
        return QStringLiteral("pattern");
    case Paint::Bitmap:
        return QStringLiteral("bitmap");
    case Paint::Plasma:
        return QStringLiteral("plasma");
    case Paint::Linear:
        return QStringLiteral("linear");
    case Paint::Radial:
        return QStringLiteral("radial");
    case Paint::Elliptical:
        return QStringLiteral("elliptical");
    case Paint::Conical:
        return QStringLiteral("conical");
    case Paint::Square:
        return QStringLiteral("square");
    case Paint::ThreeColour:
        return QStringLiteral("three-colour");
    case Paint::FourColour:
        return QStringLiteral("four-colour");
    case Paint::Mesh:
        return QStringLiteral("mesh");
    }
    return QStringLiteral("solid");
}

bool paintKindFromName(const QString &name, Paint::Kind *out)
{
    static const struct
    {
        const char *name;
        Paint::Kind kind;
    } table[] = {{"none", Paint::None},
                 {"solid", Paint::Solid},
                 {"pattern", Paint::Pattern},
                 {"bitmap", Paint::Bitmap},
                 {"plasma", Paint::Plasma},
                 {"linear", Paint::Linear},
                 {"radial", Paint::Radial},
                 {"elliptical", Paint::Elliptical},
                 {"conical", Paint::Conical},
                 {"square", Paint::Square},
                 {"three-colour", Paint::ThreeColour},
                 {"four-colour", Paint::FourColour},
                 {"mesh", Paint::Mesh}};
    for (const auto &e : table) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.kind;
            return true;
        }
    }
    return false;
}

// ----------------------------------------------------------------- stroke ---

namespace {

struct ArrowName
{
    Arrow a;
    const char *name;
};

const ArrowName g_arrows[] = {{Arrow::None, "none"},
                              {Arrow::Arrow, "arrow"},
                              {Arrow::Triangle, "triangle"},
                              {Arrow::Hollow, "hollow"},
                              {Arrow::Concave, "concave"},
                              {Arrow::Diamond, "diamond"},
                              {Arrow::Square, "square"},
                              {Arrow::Circle, "circle"},
                              {Arrow::Dot, "dot"},
                              {Arrow::Bar, "bar"},
                              {Arrow::Fork, "fork"},
                              {Arrow::Tail, "tail"},
                              {Arrow::Inverted, "inverted"}};

} // namespace

QString arrowName(Arrow a)
{
    for (const ArrowName &e : g_arrows) {
        if (e.a == a)
            return QLatin1String(e.name);
    }
    return QStringLiteral("none");
}

bool arrowFromName(const QString &name, Arrow *out)
{
    for (const ArrowName &e : g_arrows) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.a;
            return true;
        }
    }
    return false;
}

QVector<Arrow> allArrows()
{
    QVector<Arrow> out;
    for (const ArrowName &e : g_arrows)
        out.push_back(e.a);
    return out;
}

QString strokeAlignName(StrokeAlign a)
{
    switch (a) {
    case StrokeAlign::Inside:
        return QStringLiteral("inside");
    case StrokeAlign::Outside:
        return QStringLiteral("outside");
    case StrokeAlign::Centre:
        break;
    }
    return QStringLiteral("centre");
}

bool strokeAlignFromName(const QString &name, StrokeAlign *out)
{
    if (name.compare(QLatin1String("inside"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Inside;
        return true;
    }
    if (name.compare(QLatin1String("outside"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Outside;
        return true;
    }
    if (name.compare(QLatin1String("centre"), Qt::CaseInsensitive) == 0
        || name.compare(QLatin1String("center"), Qt::CaseInsensitive) == 0) {
        *out = StrokeAlign::Centre;
        return true;
    }
    return false;
}

bool Stroke::operator==(const Stroke &o) const
{
    return paint == o.paint && qFuzzyCompare(width + 1, o.width + 1) && hairline == o.hairline
            && cap == o.cap && join == o.join && qFuzzyCompare(mitre + 1, o.mitre + 1)
            && dash == o.dash && startArrow == o.startArrow && endArrow == o.endArrow
            && align == o.align && brush == o.brush && profile == o.profile
            && brushRepeat == o.brushRepeat && qFuzzyCompare(doubleGap + 1, o.doubleGap + 1);
}

bool BrushDef::operator==(const BrushDef &o) const
{
    const auto same = [](qreal a, qreal b) { return qFuzzyCompare(a + 1, b + 1); };
    return name == o.name && category == o.category && nib == o.nib && same(aspect, o.aspect)
            && same(angle, o.angle) && follow == o.follow && same(spacing, o.spacing)
            && same(scatter, o.scatter) && same(sizeJitter, o.sizeJitter)
            && same(angleJitter, o.angleJitter) && same(dropout, o.dropout)
            && same(taper, o.taper) && same(wave, o.wave) && same(wavePitch, o.wavePitch)
            && bristles == o.bristles && seed == o.seed && photo == o.photo
            // §30.12's editor fields. In here rather than left out because the
            // gallery compares brushes to decide whether to rebuild a cell, and
            // two brushes that differ only in their trim draw differently.
            && same(trimLeft, o.trimLeft) && same(trimRight, o.trimRight)
            && same(headSplit, o.headSplit) && same(tailSplit, o.tailSplit)
            && same(minPressure, o.minPressure) && same(jitterAlong, o.jitterAlong)
            && same(opacity, o.opacity) && repeat == o.repeat;
}

bool PressureDef::operator==(const PressureDef &o) const
{
    const auto same = [](qreal a, qreal b) { return qFuzzyCompare(a + 1, b + 1); };
    if (name != o.name || samples.size() != o.samples.size() || !same(min, o.min)
        || !same(max, o.max))
        return false;
    for (int i = 0; i < samples.size(); ++i) {
        if (!same(samples.at(i), o.samples.at(i)))
            return false;
    }
    return true;
}

// ------------------------------------------------- §B's technical drawing ---

namespace {

/** One table serves the name, the lookup and the ordered list for every one of
 *  §B's four small enumerations, so a spelling cannot drift between the file
 *  format and the drop-down that writes it. */
template<typename T, int N>
QString enumName(const std::pair<const char *, T> (&table)[N], T v, const char *fallback)
{
    for (const auto &e : table) {
        if (e.second == v)
            return QString::fromLatin1(e.first);
    }
    return QString::fromLatin1(fallback);
}

template<typename T, int N>
bool enumFrom(const std::pair<const char *, T> (&table)[N], const QString &name, T *out)
{
    for (const auto &e : table) {
        if (name == QLatin1String(e.first)) {
            *out = e.second;
            return true;
        }
    }
    return false;
}

const std::pair<const char *, DimKind> kDimKinds[] = {
        {"auto", DimKind::Auto},
        {"horizontal", DimKind::Horizontal},
        {"vertical", DimKind::Vertical},
        {"slanted", DimKind::Slanted},
        {"angular", DimKind::Angular}};

const std::pair<const char *, DimLabelPos> kDimLabelPos[] = {{"above", DimLabelPos::Above},
                                                             {"centre", DimLabelPos::Centre},
                                                             {"below", DimLabelPos::Below}};

const std::pair<const char *, ConnKind> kConnKinds[] = {{"straight", ConnKind::Straight},
                                                        {"right-angle", ConnKind::RightAngle},
                                                        {"curved", ConnKind::Curved}};

const std::pair<const char *, JumpStyle> kJumpStyles[] = {{"none", JumpStyle::None},
                                                          {"arc", JumpStyle::Arc},
                                                          {"gap", JumpStyle::Gap},
                                                          {"square", JumpStyle::Square}};

} // namespace

QString dimKindName(DimKind k)
{
    return enumName(kDimKinds, k, "auto");
}

bool dimKindFromName(const QString &name, DimKind *out)
{
    return enumFrom(kDimKinds, name, out);
}

QVector<DimKind> allDimKinds()
{
    QVector<DimKind> out;
    for (const auto &e : kDimKinds)
        out.push_back(e.second);
    return out;
}

QString dimLabelPosName(DimLabelPos p)
{
    return enumName(kDimLabelPos, p, "above");
}

bool dimLabelPosFromName(const QString &name, DimLabelPos *out)
{
    return enumFrom(kDimLabelPos, name, out);
}

QString connKindName(ConnKind k)
{
    return enumName(kConnKinds, k, "right-angle");
}

bool connKindFromName(const QString &name, ConnKind *out)
{
    return enumFrom(kConnKinds, name, out);
}

QString jumpStyleName(JumpStyle j)
{
    return enumName(kJumpStyles, j, "arc");
}

bool jumpStyleFromName(const QString &name, JumpStyle *out)
{
    return enumFrom(kJumpStyles, name, out);
}

bool Dimension::operator==(const Dimension &o) const
{
    const auto same = [](qreal x, qreal y) { return qFuzzyCompare(x + 1, y + 1); };
    return kind == o.kind && a == o.a && b == o.b && useDocUnit == o.useDocUnit
            && unit == o.unit && precision == o.precision && showUnits == o.showUnits
            && prefix == o.prefix && suffix == o.suffix && labelPos == o.labelPos
            && same(labelSize, o.labelSize) && same(extOffset, o.extOffset)
            && same(extOvershoot, o.extOvershoot) && same(lineOffset, o.lineOffset)
            && arrow == o.arrow && label == o.label;
}

bool Connector::operator==(const Connector &o) const
{
    return kind == o.kind && from == o.from && to == o.to && routeAround == o.routeAround
            && jump == o.jump && qFuzzyCompare(cornerRadius + 1, o.cornerRadius + 1)
            && startCap == o.startCap && endCap == o.endCap && label == o.label
            && qFuzzyCompare(labelSize + 1, o.labelSize + 1);
}

QString brushNibName(BrushDef::Nib n)
{
    switch (n) {
    case BrushDef::Nib::Round:
        return QStringLiteral("round");
    case BrushDef::Nib::Square:
        return QStringLiteral("square");
    case BrushDef::Nib::Diamond:
        return QStringLiteral("diamond");
    case BrushDef::Nib::Chisel:
        return QStringLiteral("chisel");
    case BrushDef::Nib::Star:
        return QStringLiteral("star");
    }
    return QStringLiteral("round");
}

bool brushNibFromName(const QString &name, BrushDef::Nib *out)
{
    static const QVector<BrushDef::Nib> all = {BrushDef::Nib::Round, BrushDef::Nib::Square,
                                               BrushDef::Nib::Diamond, BrushDef::Nib::Chisel,
                                               BrushDef::Nib::Star};
    for (BrushDef::Nib n : all) {
        if (brushNibName(n) == name) {
            if (out)
                *out = n;
            return true;
        }
    }
    return false;
}

QString brushRepeatName(BrushRepeat r)
{
    switch (r) {
    case BrushRepeat::Stretch:
        return QStringLiteral("stretch");
    case BrushRepeat::Repeat:
        return QStringLiteral("repeat");
    case BrushRepeat::RepeatToFit:
        return QStringLiteral("repeat-to-fit");
    }
    return QStringLiteral("stretch");
}

bool brushRepeatFromName(const QString &name, BrushRepeat *out)
{
    for (BrushRepeat r : allBrushRepeats()) {
        if (brushRepeatName(r) == name) {
            if (out)
                *out = r;
            return true;
        }
    }
    return false;
}

QVector<BrushRepeat> allBrushRepeats()
{
    return {BrushRepeat::Stretch, BrushRepeat::Repeat, BrushRepeat::RepeatToFit};
}

QString brushRepeatLabel(BrushRepeat r)
{
    switch (r) {
    case BrushRepeat::Stretch:
        return QStringLiteral("Stretch");
    case BrushRepeat::Repeat:
        return QStringLiteral("Repeat");
    case BrushRepeat::RepeatToFit:
        return QStringLiteral("Repeat to fit");
    }
    return QStringLiteral("Stretch");
}

namespace Dashes {

const QVector<Preset> &presets()
{
    static const QVector<Preset> table = {
            {QStringLiteral("Solid"), {}},
            {QStringLiteral("Dot"), {1, 2}},
            {QStringLiteral("Dash"), {4, 3}},
            {QStringLiteral("Long Dash"), {8, 3}},
            {QStringLiteral("Dash Dot"), {6, 3, 1, 3}},
            {QStringLiteral("Dash Dot Dot"), {6, 3, 1, 3, 1, 3}},
            {QStringLiteral("Sparse Dot"), {1, 5}},
            {QStringLiteral("Fine Dash"), {2, 2}},
    };
    return table;
}

int indexOf(const QVector<qreal> &pattern)
{
    const QVector<Preset> &all = presets();
    for (int i = 0; i < all.size(); ++i) {
        if (all.at(i).pattern == pattern)
            return i;
    }
    return 0;
}

int defaultPreset()
{
    const QVector<Preset> &all = presets();
    for (int i = 0; i < all.size(); ++i) {
        if (all.at(i).name == QLatin1String("Dash"))
            return i;
    }
    return 1; // the first real pattern; 0 is Solid, which is not one
}

} // namespace Dashes

namespace LineStyles {

QStringList names()
{
    return {QStringLiteral("None"), QStringLiteral("Solid"), QStringLiteral("Dash"),
            QStringLiteral("Double"), QStringLiteral("Calligraphic")};
}

QString calligraphicBrush()
{
    return QStringLiteral("Calligraphy Flat");
}

bool apply(const QString &name, Stroke *s, int dashPreset, int doublePreset)
{
    if (!s)
        return false;
    // Matched on the start of the name rather than on equality, because the
    // controls that show these also show them with their variation attached —
    // the connector row's drop is refilled through `tr()`, and a drop-down
    // entry may read "Dash — Long Dash".
    const auto is = [&name](const char *style) {
        return name.startsWith(QLatin1String(style), Qt::CaseInsensitive);
    };
    bool known = false;
    for (const QString &n : names())
        known = known || name.startsWith(n, Qt::CaseInsensitive);
    if (!known)
        return false;
    if (is("None")) {
        s->paint = Paint::none();
        return true;
    }
    // Everything below draws, so a style picked on a stroke that `None` took
    // the paint from has to put one back.
    if (s->paint.kind == Paint::None)
        s->paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
    s->dash.clear();
    s->brush.clear();
    s->doubleGap = 0;
    if (is("Dash")) {
        const QVector<Dashes::Preset> &all = Dashes::presets();
        const int at = dashPreset < 0 ? Dashes::defaultPreset()
                                      : qBound(0, dashPreset, int(all.size()) - 1);
        s->dash = all.at(at).pattern;
    } else if (is("Double")) {
        const QVector<Doubles::Preset> &all = Doubles::presets();
        const int at = doublePreset < 0 ? Doubles::defaultPreset()
                                        : qBound(0, doublePreset, int(all.size()) - 1);
        s->doubleGap = all.at(at).gap;
    } else if (is("Calligraphic")) {
        // One stroke drawn with a shaped nib, which is what §D's brush engine
        // makes — so the style *is* a brush, and the flat nib held at a fixed
        // angle is the one the guide calls calligraphic (FORMATS §30.7).
        s->brush = calligraphicBrush();
    }
    return true;
}

QString of(const Stroke &s)
{
    if (s.paint.kind == Paint::None)
        return QStringLiteral("None");
    if (s.doubleGap > 0)
        return QStringLiteral("Double");
    if (!s.brush.isEmpty())
        return QStringLiteral("Calligraphic");
    if (!s.dash.isEmpty())
        return QStringLiteral("Dash");
    return QStringLiteral("Solid");
}

} // namespace LineStyles

// ------------------------------------------------------------------- text ---

namespace {

/** The name tables are written once and read both ways, so a name that saves
 *  is a name that loads. */
template<typename T>
struct Named
{
    const char *name;
    T value;
};

template<typename T, size_t N>
QString nameOf(const Named<T> (&table)[N], T v)
{
    for (const auto &e : table) {
        if (e.value == v)
            return QString::fromLatin1(e.name);
    }
    return QString::fromLatin1(table[0].name);
}

template<typename T, size_t N>
bool valueOf(const Named<T> (&table)[N], const QString &name, T *out)
{
    for (const auto &e : table) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            *out = e.value;
            return true;
        }
    }
    return false;
}

const Named<TextBody::Flow> kFlows[] = {{"artistic", TextBody::Artistic},
                                        {"frame", TextBody::Frame},
                                        {"path", TextBody::OnPath},
                                        {"shape", TextBody::InShape}};
const Named<TextBody::Fit> kFits[] = {{"none", TextBody::NoFit},
                                      {"shrink", TextBody::ShrinkText},
                                      {"grow", TextBody::GrowFrame}};
const Named<ParaFmt::Align> kAligns[] = {{"left", ParaFmt::Left},
                                         {"centre", ParaFmt::Centre},
                                         {"right", ParaFmt::Right},
                                         {"justify", ParaFmt::Justify}};
const Named<TextBody::VAlign> kVAligns[] = {{"top", TextBody::Top},
                                            {"middle", TextBody::Middle},
                                            {"bottom", TextBody::Bottom}};
const Named<CharFmt::Underline> kUnderlines[] = {{"none", CharFmt::NoUnderline},
                                                 {"single", CharFmt::Single},
                                                 {"double", CharFmt::Double},
                                                 {"thick", CharFmt::Thick}};
const Named<CharFmt::Script> kScripts[] = {{"baseline", CharFmt::Baseline},
                                           {"super", CharFmt::Super},
                                           {"sub", CharFmt::Sub}};
const Named<ParaFmt::Bullet> kBullets[] = {{"none", ParaFmt::NoBullet},
                                           {"disc", ParaFmt::Disc},
                                           {"circle", ParaFmt::Circle},
                                           {"square", ParaFmt::Square},
                                           {"number", ParaFmt::Number}};

} // namespace

QString textFlowName(TextBody::Flow f) { return nameOf(kFlows, f); }
bool textFlowFromName(const QString &n, TextBody::Flow *out) { return valueOf(kFlows, n, out); }
QString textFitName(TextBody::Fit f) { return nameOf(kFits, f); }
bool textFitFromName(const QString &n, TextBody::Fit *out) { return valueOf(kFits, n, out); }
QString textAlignName(ParaFmt::Align a) { return nameOf(kAligns, a); }
bool textAlignFromName(const QString &n, ParaFmt::Align *out) { return valueOf(kAligns, n, out); }
QString textVAlignName(TextBody::VAlign v) { return nameOf(kVAligns, v); }
bool textVAlignFromName(const QString &n, TextBody::VAlign *out)
{
    return valueOf(kVAligns, n, out);
}
QString underlineName(CharFmt::Underline u) { return nameOf(kUnderlines, u); }
bool underlineFromName(const QString &n, CharFmt::Underline *out)
{
    return valueOf(kUnderlines, n, out);
}
QString scriptName(CharFmt::Script s) { return nameOf(kScripts, s); }
bool scriptFromName(const QString &n, CharFmt::Script *out) { return valueOf(kScripts, n, out); }
QString bulletName(ParaFmt::Bullet b) { return nameOf(kBullets, b); }
bool bulletFromName(const QString &n, ParaFmt::Bullet *out) { return valueOf(kBullets, n, out); }

bool CharFmt::operator==(const CharFmt &o) const
{
    return family == o.family && qFuzzyCompare(size + 1, o.size + 1) && bold == o.bold
            && italic == o.italic && underline == o.underline && script == o.script
            && qFuzzyCompare(tracking + 1, o.tracking + 1) && features == o.features;
}

bool ParaFmt::operator==(const ParaFmt &o) const
{
    return align == o.align && qFuzzyCompare(leading + 1, o.leading + 1)
            && qFuzzyCompare(spaceBefore + 1, o.spaceBefore + 1)
            && qFuzzyCompare(spaceAfter + 1, o.spaceAfter + 1)
            && qFuzzyCompare(indent + 1, o.indent + 1) && level == o.level && bullet == o.bullet;
}

QString TextPara::plain() const
{
    QString s;
    for (const TextRun &r : runs)
        s += r.text;
    return s;
}

int TextPara::length() const
{
    int n = 0;
    for (const TextRun &r : runs)
        n += r.text.size();
    return n;
}

bool TextBody::operator==(const TextBody &o) const
{
    return flow == o.flow && paras == o.paras && fit == o.fit && columns == o.columns
            && qFuzzyCompare(gutter + 1, o.gutter + 1) && qFuzzyCompare(inset + 1, o.inset + 1)
            && vAlign == o.vAlign && wrap == o.wrap && next == o.next && prev == o.prev
            && shape == o.shape
            && qFuzzyCompare(pathStart + 1, o.pathStart + 1) && pathAbove == o.pathAbove
            && pathFrom == o.pathFrom;
}

QString TextBody::plain() const
{
    QStringList out;
    out.reserve(paras.size());
    for (const TextPara &p : paras)
        out.push_back(p.plain());
    return out.join(QLatin1Char('\n'));
}

int TextBody::length() const
{
    int n = paras.isEmpty() ? 0 : paras.size() - 1; // the newlines between them
    for (const TextPara &p : paras)
        n += p.length();
    return n;
}

TextBody TextBody::of(const QString &text, const CharFmt &fmt)
{
    TextBody b;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        TextPara p;
        p.runs.push_back(TextRun{line, fmt});
        b.paras.push_back(p);
    }
    if (b.paras.isEmpty())
        b.paras.push_back(TextPara{{TextRun{QString(), fmt}}, ParaFmt()});
    return b;
}

// ---------------------------------------------------------------- pictures ---

bool Filter::operator==(const Filter &o) const
{
    return id == o.id && enabled == o.enabled && params == o.params && mask == o.mask
            && maskFrom == o.maskFrom && maskTo == o.maskTo && maskInvert == o.maskInvert;
}

qreal Filter::param(const QString &key) const
{
    const auto it = params.constFind(key);
    return it != params.constEnd() ? *it : Raster::defaultParam(id, key);
}

QString filterMaskName(Filter::Mask m)
{
    switch (m) {
    case Filter::Whole:
        return QStringLiteral("whole");
    case Filter::Linear:
        return QStringLiteral("linear");
    case Filter::Radial:
        return QStringLiteral("radial");
    }
    return QStringLiteral("whole");
}

bool filterMaskFromName(const QString &name, Filter::Mask *out)
{
    if (name == QLatin1String("whole")) {
        *out = Filter::Whole;
        return true;
    }
    if (name == QLatin1String("linear")) {
        *out = Filter::Linear;
        return true;
    }
    if (name == QLatin1String("radial")) {
        *out = Filter::Radial;
        return true;
    }
    return false;
}

bool CloneDab::operator==(const CloneDab &o) const
{
    return from == o.from && to == o.to && qFuzzyCompare(radius + 1, o.radius + 1)
            && qFuzzyCompare(opacity + 1, o.opacity + 1);
}

bool RetouchDab::operator==(const RetouchDab &o) const
{
    return kind == o.kind && at == o.at && qFuzzyCompare(radius + 1, o.radius + 1)
            && qFuzzyCompare(strength + 1, o.strength + 1);
}

QString retouchKindName(RetouchDab::Kind k)
{
    return k == RetouchDab::SpotRepair ? QStringLiteral("spot-repair")
                                       : QStringLiteral("red-eye");
}

bool retouchKindFromName(const QString &name, RetouchDab::Kind *out)
{
    for (const RetouchDab::Kind k : {RetouchDab::RedEye, RetouchDab::SpotRepair}) {
        if (retouchKindName(k).compare(name, Qt::CaseInsensitive) == 0) {
            if (out)
                *out = k;
            return true;
        }
    }
    return false;
}

bool Picture::operator==(const Picture &o) const
{
    return linked == o.linked && source == o.source && asset == o.asset
            && pixelSize == o.pixelSize && qFuzzyCompare(dpi + 1, o.dpi + 1) && crop == o.crop
            && qFuzzyCompare(feather + 1, o.feather + 1) && mask == o.mask
            && clone == o.clone && retouch == o.retouch && filters == o.filters;
}

QByteArray Picture::digest() const
{
    // Everything that changes the pixels, and nothing that does not: the frame
    // size is deliberately absent, because scaling a picture on the page does
    // not re-run its filter stack. The feather does depend on the frame and is
    // folded in by the caller (Raster::processed).
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(linked ? QByteArrayLiteral("L") : QByteArrayLiteral("E"));
    h.addData(source.toUtf8());
    h.addData(asset.toUtf8());
    h.addData(mask.toUtf8());
    const auto num = [&h](qreal v) {
        const double d = v;
        h.addData(QByteArray(reinterpret_cast<const char *>(&d), sizeof d));
    };
    num(crop.x());
    num(crop.y());
    num(crop.width());
    num(crop.height());
    for (const CloneDab &c : clone) {
        num(c.from.x());
        num(c.from.y());
        num(c.to.x());
        num(c.to.y());
        num(c.radius);
        num(c.opacity);
    }
    for (const RetouchDab &r : retouch) {
        h.addData(retouchKindName(r.kind).toUtf8());
        num(r.at.x());
        num(r.at.y());
        num(r.radius);
        num(r.strength);
    }
    for (const Filter &f : filters) {
        if (!f.enabled)
            continue;
        h.addData(f.id.toUtf8());
        for (auto it = f.params.cbegin(); it != f.params.cend(); ++it) {
            h.addData(it.key().toUtf8());
            num(it.value());
        }
        h.addData(filterMaskName(f.mask).toUtf8());
        num(f.maskFrom.x());
        num(f.maskFrom.y());
        num(f.maskTo.x());
        num(f.maskTo.y());
        h.addData(f.maskInvert ? QByteArrayLiteral("i") : QByteArrayLiteral("-"));
    }
    return h.result();
}

// ------------------------------------------------------------- object key ---

bool ObjectKey::operator==(const ObjectKey &o) const
{
    return ms == o.ms && t == o.t && qFuzzyCompare(opacity + 1, o.opacity + 1)
            && qFuzzyCompare(w + 1, o.w + 1) && qFuzzyCompare(h + 1, o.h + 1)
            && qFuzzyCompare(rx + 1, o.rx + 1) && p1 == o.p1 && p2 == o.p2 && cmds == o.cmds
            && fill == o.fill && stroke == o.stroke && easing == o.easing;
}

// ------------------------------------------------------------------- node ---

ObjectKey Node::keyAt(int ms) const
{
    ObjectKey k;
    k.ms = ms;
    k.t = t;
    k.opacity = opacity;
    k.w = w;
    k.h = h;
    k.rx = rx;
    k.p1 = p1;
    k.p2 = p2;
    k.cmds = cmds;
    k.fill = fill;
    k.stroke = stroke;
    k.easing = easing;
    return k;
}

Node Node::wearing(const ObjectKey &k) const
{
    Node n = *this;
    n.t = k.t;
    n.opacity = k.opacity;
    n.w = k.w;
    n.h = k.h;
    n.rx = k.rx;
    n.p1 = k.p1;
    n.p2 = k.p2;
    // A key taken before the outline was reshaped holds a different number of
    // points. Substituting it would redraw the object as the shape it has
    // stopped being; the live outline is the honest answer, and the morph
    // weight then has nothing to interpolate, which is what "it snaps" already
    // means everywhere else in §I.
    if (k.cmds.size() == cmds.size())
        n.cmds = k.cmds;
    n.fill = k.fill;
    n.stroke = k.stroke;
    n.easing = k.easing;
    return n;
}

bool Node::operator==(const Node &o) const
{
    if (id != o.id || type != o.type || name != o.name || t != o.t || visible != o.visible
        || locked != o.locked || !qFuzzyCompare(opacity + 1, o.opacity + 1)
        || blendMode != o.blendMode || transparency != o.transparency)
        return false;
    if (fill != o.fill || stroke != o.stroke || clip != o.clip)
        return false;
    if (effects != o.effects || style != o.style || warp != o.warp)
        return false;
    if (tween != o.tween || easing != o.easing || actions != o.actions || keys != o.keys)
        return false;
    switch (type) {
    case NodeType::Rect:
        if (!qFuzzyCompare(rx + 1, o.rx + 1))
            return false;
        Q_FALLTHROUGH();
    case NodeType::Ellipse:
        return qFuzzyCompare(w + 1, o.w + 1) && qFuzzyCompare(h + 1, o.h + 1);
    case NodeType::Line:
        return p1 == o.p1 && p2 == o.p2;
    case NodeType::Path:
        return cmds == o.cmds && evenOdd == o.evenOdd && stencil == o.stencil;
    case NodeType::Text:
        // A frame's size is w × h and a text path's baseline is in cmds, so a
        // text node compares both of those as well as the body.
        return text == o.text && cmds == o.cmds
                && qFuzzyCompare(w + 1, o.w + 1) && qFuzzyCompare(h + 1, o.h + 1);
    case NodeType::Picture:
        return pic == o.pic && qFuzzyCompare(w + 1, o.w + 1) && qFuzzyCompare(h + 1, o.h + 1);
    case NodeType::Group:
        return children == o.children && blend == o.blend && replicate == o.replicate;
    case NodeType::Dimension:
        // `cmds` and `dim.label` are derived from the rest of `dim`, so
        // comparing the record alone would be enough — except that the
        // comparison is what Editor::apply uses to decide whether an edit
        // happened at all, and a dimension whose *measured object* moved has
        // the same record and a different outline. Both, therefore.
        return dim == o.dim && cmds == o.cmds;
    case NodeType::Connector:
        return conn == o.conn && cmds == o.cmds;
    }
    return true;
}

namespace {

/** The SVG command subset as a Qt path. Shared by Node::path() and
 *  Node::clipPath(), which differ only in which command list they read. */
QPainterPath pathOfCmds(const QVector<PathCmd> &cmds, bool evenOdd)
{
    QPainterPath p;
    p.setFillRule(evenOdd ? Qt::OddEvenFill : Qt::WindingFill);
    for (const PathCmd &c : cmds) {
        switch (c.k) {
        case 'M':
            p.moveTo(c.p);
            break;
        case 'L':
            if (p.elementCount() == 0)
                p.moveTo(c.p);
            else
                p.lineTo(c.p);
            break;
        case 'C':
            if (p.elementCount() == 0)
                p.moveTo(c.p);
            else
                p.cubicTo(c.c1, c.c2, c.p);
            break;
        case 'Z':
            p.closeSubpath();
            break;
        default:
            break;
        }
    }
    return p;
}

} // namespace

QPainterPath Node::clipPath() const
{
    if (clip.isEmpty())
        return QPainterPath();
    QPainterPath p = pathOfCmds(clip, true);
    p.closeSubpath();
    return warped(p);
}

QPainterPath Node::warped(const QPainterPath &p) const
{
    return warpActive(warp) ? warpPath(p, warp) : p;
}

QRectF Node::unwarpedBounds() const
{
    if (!warpActive(warp))
        return localBounds();
    Node flat = *this;
    flat.warp = Warp();
    return flat.localBounds();
}

QPainterPath Node::path() const
{
    QPainterPath p;
    switch (type) {
    case NodeType::Rect:
        if (rx > 0)
            p.addRoundedRect(QRectF(0, 0, w, h), rx, rx);
        else
            p.addRect(QRectF(0, 0, w, h));
        break;
    case NodeType::Ellipse:
        p.addEllipse(QRectF(0, 0, w, h));
        break;
    case NodeType::Line:
        p.moveTo(p1);
        p.lineTo(p2);
        break;
    case NodeType::Path:
        p = pathOfCmds(cmds, evenOdd);
        break;
    case NodeType::Picture:
        // The frame. A picture strokes and clips like a rect, which is what
        // gets it the Line panel and the Crop tool for nothing.
        p.addRect(QRectF(0, 0, w, h));
        break;
    case NodeType::Text:
        // The glyph outline, so a text object fills, strokes, exports and
        // converts to curves through exactly the same code as a path. The cost
        // (FORMATS §15.6) is that this re-shapes the text on every call.
        p = TextLayout::outline(*this);
        break;
    case NodeType::Group:
        break;
    case NodeType::Dimension:
    case NodeType::Connector:
        // The derived outline, which Measure::refresh put in `cmds`. Non-zero
        // winding rather than even-odd: a dimension line is one filled path
        // made of ribbons, arrowheads and glyphs that routinely overlap, and
        // even-odd would punch a hole wherever two of them did.
        p = pathOfCmds(cmds, false);
        break;
    }
    // §H's warp, last: every consumer of an outline — the renderer, the
    // exporters, hit-testing, the marquee, Create Contour, a blend's morph —
    // asks for it here, so one call is the whole of "a warped object is warped
    // everywhere" rather than a change at each of them.
    return warped(p);
}

bool Node::isBlend() const
{
    return type == NodeType::Group && blend.on && children.size() == 2;
}

bool Node::isReplicate() const
{
    return type == NodeType::Group && replicate.on && children.size() == 1;
}

namespace {

/** @a cmds up to the start of its second subpath — the stencil's card. */
QVector<PathCmd> firstSubpath(const QVector<PathCmd> &cmds)
{
    QVector<PathCmd> out;
    for (int i = 0; i < cmds.size(); ++i) {
        if (i > 0 && cmds.at(i).k == 'M')
            break;
        out.push_back(cmds.at(i));
    }
    return out;
}

} // namespace

bool Node::isStencil() const
{
    if (type != NodeType::Path || !stencil.on)
        return false;
    // A card with nothing cut out of it is a shape, not a stencil: lifting it
    // would take every brush stroke with it and leave a blank page.
    return firstSubpath(cmds).size() < cmds.size();
}

QPainterPath Node::stencilCard() const
{
    if (!isStencil())
        return QPainterPath();
    Node card;
    card.type = NodeType::Path;
    card.cmds = firstSubpath(cmds);
    card.evenOdd = evenOdd;
    // The card goes through the same warp as the openings, or a warped stencil
    // would mask through a card that is not where it is drawn.
    card.warp = warp;
    return card.path();
}

QPainterPath Node::stencilOpening() const
{
    const QPainterPath card = stencilCard();
    if (card.isEmpty())
        return QPainterPath();
    // Derived rather than stored: whatever the node actually fills is the
    // card, and what is left of the card is what paint can get through. A
    // stencil reshaped with the Node tool therefore still masks the shape it
    // now looks like.
    return card.subtracted(path());
}

QRectF Node::localBounds() const
{
    if (type == NodeType::Group) {
        QRectF box;
        const auto add = [&box](const Node &c) {
            const QRectF b = c.t.mapRect(c.localBounds());
            box = box.isNull() ? b : box.united(b);
        };
        for (const Node &c : children)
            add(c);
        // The generated steps are measured too, not assumed to lie inside the
        // box the two endpoints make: Fit Blend to Curve strings them along a
        // curve that can bulge well clear of the straight line between them,
        // and bounds that missed that would cull visible artwork and hand the
        // marquee the wrong box.
        for (const Node &s : blendSteps(*this))
            add(s);
        // §7.23's copies are measured the same way and for the same reason —
        // they are artwork on the page and bounds that missed them would cull
        // them and hand the marquee the wrong box — but *not* by generating
        // them: the four corner cells bound the lattice exactly, which is what
        // keeps a 200×200 replication's bounds the cost of four rectangles.
        if (const QRectF copies = replicateBox(*this); !copies.isNull())
            box = box.isNull() ? copies : box.united(copies);
        // §H's warp on a group (FORMATS §29.10). The children do not know
        // about it — their own bounds are measured in their own space, which is
        // the whole point of conjugating the mapping — so the group is where
        // the box they make goes through it. The *outline* of that box, not the
        // box: a transformed rectangle is not where a warped one lands.
        if (warpActive(warp) && !box.isNull()) {
            QPainterPath outline;
            outline.addRect(box);
            return warpPath(outline, warp).boundingRect();
        }
        return box;
    }
    // A warped object's bounds are its warped outline's, whatever its type: the
    // four shortcuts below are the box the geometry *says*, and under a warp
    // that box is not where the ink is. Handles drawn from it would float off
    // the artwork, the marquee would miss, a gradient would start in the wrong
    // place and culling would skip an object that is on screen.
    if (warpActive(warp))
        return path().boundingRect();
    if (type == NodeType::Rect || type == NodeType::Ellipse || type == NodeType::Picture)
        return QRectF(0, 0, w, h);
    if (type == NodeType::Line)
        return QRectF(p1, p2).normalized();
    if (type == NodeType::Text)
        return TextLayout::bounds(*this);
    return path().boundingRect();
}

bool Layer::operator==(const Layer &o) const
{
    return id == o.id && name == o.name && visible == o.visible && locked == o.locked
            && children == o.children;
}

// ---------------------------------------------------------------- §I ---

QString modeName(Mode m)
{
    switch (m) {
    case Mode::Drawing:
        return QStringLiteral("drawing");
    case Mode::Stopframe:
        return QStringLiteral("stopframe");
    case Mode::Keyframe:
        return QStringLiteral("keyframe");
    case Mode::Presentation:
        return QStringLiteral("presentation");
    }
    return QStringLiteral("drawing");
}

bool modeFromName(const QString &name, Mode *out)
{
    static const struct
    {
        const char *name;
        Mode mode;
    } table[] = {{"drawing", Mode::Drawing},
                 {"stopframe", Mode::Stopframe},
                 {"keyframe", Mode::Keyframe},
                 {"presentation", Mode::Presentation}};
    for (const auto &e : table) {
        if (name.compare(QLatin1String(e.name), Qt::CaseInsensitive) == 0) {
            if (out)
                *out = e.mode;
            return true;
        }
    }
    return false;
}

QString modeMenuLabel(Mode m)
{
    switch (m) {
    case Mode::Drawing:
        return QStringLiteral("Drawing");
    case Mode::Stopframe:
        return QStringLiteral("Stopframe Animation");
    case Mode::Keyframe:
        return QStringLiteral("Keyframe Animation");
    case Mode::Presentation:
        return QStringLiteral("Presentation");
    }
    return QStringLiteral("Drawing");
}

QStringList easingAttributes()
{
    // UI-SPEC §10.3's Easing panel Attribute drop, in its order.
    return {QStringLiteral("Position"),  QStringLiteral("Morph"),
            QStringLiteral("Scale"),     QStringLiteral("Rotation"),
            QStringLiteral("Skew"),      QStringLiteral("Colour"),
            QStringLiteral("Transparency")};
}

QStringList blendModeNames()
{
    // UI-SPEC §10.3's Colour panel Blend Mode drop, in its order. The guide
    // itself only counts them ("Normal + 15 modes", g. 97) and sends the reader
    // to DrawPlus Help for the list; these are the fifteen the Serif
    // applications share, which is also the PDF/CSS compositing set.
    return {QStringLiteral("Normal"),       QStringLiteral("Multiply"),
            QStringLiteral("Screen"),       QStringLiteral("Overlay"),
            QStringLiteral("Darken"),       QStringLiteral("Lighten"),
            QStringLiteral("Colour Dodge"), QStringLiteral("Colour Burn"),
            QStringLiteral("Hard Light"),   QStringLiteral("Soft Light"),
            QStringLiteral("Difference"),   QStringLiteral("Exclusion"),
            QStringLiteral("Hue"),          QStringLiteral("Saturation"),
            QStringLiteral("Colour"),       QStringLiteral("Luminosity")};
}

QString blendModeName(BlendMode m)
{
    return blendModeNames().value(int(m), QStringLiteral("Normal"));
}

bool blendModeFromName(const QString &name, BlendMode *out)
{
    const int at = blendModeNames().indexOf(name);
    if (at < 0)
        return false;
    if (out)
        *out = BlendMode(at);
    return true;
}

bool blendModeSeparable(BlendMode m)
{
    return m < BlendMode::Hue;
}

bool Easing::operator==(const Easing &o) const
{
    return preset == o.preset && c1 == o.c1 && c2 == o.c2;
}

bool Blend::operator==(const Blend &o) const
{
    return on == o.on && steps == o.steps && position == o.position && attribute == o.attribute
            && colour == o.colour && line == o.line && path == o.path;
}

QString blendSpaceName(Blend::Space s)
{
    switch (s) {
    case Blend::HslShort:
        return QStringLiteral("HSL short");
    case Blend::HslLong:
        return QStringLiteral("HSL long");
    case Blend::Rgb:
        break;
    }
    return QStringLiteral("RGB");
}

bool blendSpaceFromName(const QString &name, Blend::Space *out)
{
    for (const Blend::Space s : {Blend::Rgb, Blend::HslShort, Blend::HslLong}) {
        if (blendSpaceName(s).compare(name, Qt::CaseInsensitive) == 0) {
            if (out)
                *out = s;
            return true;
        }
    }
    return false;
}

QStringList Easing::presets()
{
    return {QStringLiteral("Linear"),   QStringLiteral("Ease In"),
            QStringLiteral("Ease Out"), QStringLiteral("Ease Both"),
            QStringLiteral("Bounce"),   QStringLiteral("Custom…")};
}

Easing Easing::fromPreset(const QString &name)
{
    Easing e;
    e.preset = name;
    if (name.compare(QStringLiteral("Ease In"), Qt::CaseInsensitive) == 0) {
        e.c1 = QPointF(0.42, 0);
        e.c2 = QPointF(1, 1);
    } else if (name.compare(QStringLiteral("Ease Out"), Qt::CaseInsensitive) == 0) {
        e.c1 = QPointF(0, 0);
        e.c2 = QPointF(0.58, 1);
    } else if (name.compare(QStringLiteral("Ease Both"), Qt::CaseInsensitive) == 0) {
        e.c1 = QPointF(0.42, 0);
        e.c2 = QPointF(0.58, 1);
    } else if (name.compare(QStringLiteral("Bounce"), Qt::CaseInsensitive) == 0) {
        // Not a cubic; at() evaluates it in closed form. The points are what
        // the panel draws when it shows the envelope read-only.
        e.c1 = QPointF(0.3, 1.4);
        e.c2 = QPointF(0.7, 0.9);
    } else if (name.compare(QStringLiteral("Linear"), Qt::CaseInsensitive) != 0) {
        // Custom… keeps whatever the envelope was dragged to; a name this
        // build does not know is Linear rather than an error (FORMATS §21.4).
        e.preset = name.isEmpty() ? QStringLiteral("Linear") : name;
    }
    return e;
}

qreal Easing::at(qreal t) const
{
    t = qBound(0.0, t, 1.0);
    if (preset.compare(QStringLiteral("Bounce"), Qt::CaseInsensitive) == 0) {
        // Three decaying bounces onto 1. Closed form, because a cubic cannot
        // overshoot and come back twice.
        const qreal n = 7.5625, d = 2.75;
        qreal u = 1 - t;
        qreal y;
        if (u < 1 / d)
            y = n * u * u;
        else if (u < 2 / d)
            y = n * (u -= 1.5 / d) * u + 0.75;
        else if (u < 2.5 / d)
            y = n * (u -= 2.25 / d) * u + 0.9375;
        else
            y = n * (u -= 2.625 / d) * u + 0.984375;
        return 1 - y;
    }
    if (preset.compare(QStringLiteral("Linear"), Qt::CaseInsensitive) == 0)
        return t;

    // Solve x(s) = t by bisection, then answer y(s). 24 halvings of [0,1] is
    // 6e-8 — well inside a pixel at any zoom — and needs no curve inversion.
    const auto bez = [](qreal a, qreal b, qreal s) {
        const qreal u = 1 - s;
        return 3 * u * u * s * a + 3 * u * s * s * b + s * s * s;
    };
    qreal lo = 0, hi = 1;
    for (int i = 0; i < 24; ++i) {
        const qreal mid = (lo + hi) / 2;
        if (bez(c1.x(), c2.x(), mid) < t)
            lo = mid;
        else
            hi = mid;
    }
    return bez(c1.y(), c2.y(), (lo + hi) / 2);
}

bool Margins::operator==(const Margins &o) const
{
    return qFuzzyCompare(left + 1, o.left + 1) && qFuzzyCompare(top + 1, o.top + 1)
            && qFuzzyCompare(right + 1, o.right + 1) && qFuzzyCompare(bottom + 1, o.bottom + 1);
}

bool Page::operator==(const Page &o) const
{
    return id == o.id && name == o.name && qFuzzyCompare(width + 1, o.width + 1)
            && qFuzzyCompare(height + 1, o.height + 1) && margins == o.margins
            && guides == o.guides && activeLayer == o.activeLayer && layers == o.layers
            && master == o.master && duration == o.duration;
}

bool Grid::operator==(const Grid &o) const
{
    return qFuzzyCompare(spacing + 1, o.spacing + 1) && divisions == o.divisions
            && visible == o.visible;
}

bool Snap::operator==(const Snap &o) const
{
    return enabled == o.enabled && toGrid == o.toGrid && toGuides == o.toGuides
            && toObjects == o.toObjects && toPage == o.toPage
            && qFuzzyCompare(radius + 1, o.radius + 1);
}

qreal DrawingScale::factor() const
{
    if (!enabled || doc <= 0 || real <= 0)
        return 1;
    return real / doc;
}

bool DrawingScale::operator==(const DrawingScale &o) const
{
    return enabled == o.enabled && qFuzzyCompare(doc + 1, o.doc + 1)
            && qFuzzyCompare(real + 1, o.real + 1);
}

bool Document::operator==(const Document &o) const
{
    return schema == o.schema && title == o.title && units == o.units
            && drawingScale == o.drawingScale && activePage == o.activePage && grid == o.grid
            && snap == o.snap && guidesVisible == o.guidesVisible
            && exportOverlay == o.exportOverlay && printOverlay == o.printOverlay
            && nextId == o.nextId
            && pages == o.pages && masters == o.masters && editingMaster == o.editingMaster
            && assets == o.assets && styles == o.styles && stencils == o.stencils
            && brushes == o.brushes && profiles == o.profiles && patterns == o.patterns
            && palettes == o.palettes && bitmaps == o.bitmaps && designs == o.designs
            && mode == o.mode && anim == o.anim
            && slides == o.slides && slideRatio == o.slideRatio;
}

bool AnimSettings::operator==(const AnimSettings &o) const
{
    return loop == o.loop && onionSkin == o.onionSkin && onionPrev == o.onionPrev
            && onionNext == o.onionNext && defaultDuration == o.defaultDuration;
}

bool Slide::operator==(const Slide &o) const
{
    return id == o.id && name == o.name && page == o.page && camera == o.camera
            && transition == o.transition && transitionMs == o.transitionMs
            && holdMs == o.holdMs && reveal == o.reveal;
}

bool Style::operator==(const Style &o) const
{
    return name == o.name && category == o.category && subcategory == o.subcategory
            && setsFill == o.setsFill && setsStroke == o.setsStroke
            && setsEffects == o.setsEffects && fill == o.fill && stroke == o.stroke
            && effects == o.effects;
}

bool Palette::operator==(const Palette &o) const
{
    return name == o.name && category == o.category && paints == o.paints;
}

void Document::collectAssets()
{
    QSet<QString> live;
    // A §7.14 bitmap fill references the asset store too, which is the whole
    // of its design (FORMATS §13.13) — and a fill is reached from a *style* as
    // well as from a node, so a style in My Styles that sets a bitmap fill
    // keeps its pixels even when nothing in the drawing is wearing it.
    const auto note = [&live](const Paint &p) {
        if (p.isBitmap() && !p.bmp.asset.isEmpty())
            live.insert(p.bmp.asset);
    };
    const auto walk = [&live, &note](const QVector<Node> &nodes, const auto &self) -> void {
        for (const Node &n : nodes) {
            if (n.type == NodeType::Picture) {
                if (!n.pic.asset.isEmpty())
                    live.insert(n.pic.asset);
                if (!n.pic.mask.isEmpty())
                    live.insert(n.pic.mask);
            }
            // §7.15's bitmap transparency reads the same store (§13.18): the
            // mask is a reference exactly as a bitmap fill is, so its pixels
            // are live while an object wears it.
            if (!n.transparency.asset.isEmpty())
                live.insert(n.transparency.asset);
            note(n.fill);
            note(n.stroke.paint);
            self(n.children, self);
        }
    };
    for (const QVector<Page> *list : {&pages, &masters}) {
        for (const Page &p : *list) {
            for (const Layer &l : p.layers)
                walk(l.children, walk);
        }
    }
    for (const Style &s : styles) {
        if (s.setsFill)
            note(s.fill);
        if (s.setsStroke)
            note(s.stroke.paint);
    }
    // And a swatch in one of your palettes, on exactly those terms: the swatch
    // *is* the reference (FORMATS §40.2), so a bitmap fill kept in a palette
    // keeps its pixels while it is in the palette — otherwise adding one to a
    // palette and saving would hand back a grey cell.
    for (const Palette &p : palettes) {
        for (const Paint &paint : p.paints)
            note(paint);
    }
    // And a photo brush in My Brushes, on exactly the terms a style's bitmap
    // fill is kept on (§30.10): the brush is the reference, so its pixels stay
    // while it is in the library and not while something is drawn with it —
    // otherwise a brush you made would survive a save with nothing to stamp.
    for (const BrushDef &b : brushes) {
        if (!b.photo.asset.isEmpty())
            live.insert(b.photo.asset);
    }
    // And My Bitmaps, on exactly those terms: an entry in the library is the
    // reference that keeps its pixels, so a fill made from the Export Overlay
    // survives the save that happens before it has been painted on anything
    // (§34.3).
    for (const Bitmap &b : bitmaps) {
        if (!b.asset.isEmpty())
            live.insert(b.asset);
    }
    for (const QString &key : assets.keys()) {
        if (!live.contains(key))
            assets.remove(key);
    }
}

Document Document::blank()
{
    Document d;
    Page p;
    p.id = d.takeId();
    Layer l;
    l.id = d.takeId();
    l.name = QStringLiteral("Layer 1");
    p.layers.push_back(l);
    d.pages.push_back(p);
    return d;
}

const Page *Document::page() const
{
    const QVector<Page> &list = activeList();
    return activePage >= 0 && activePage < list.size() ? &list.at(activePage) : nullptr;
}

Page *Document::page()
{
    QVector<Page> &list = activeList();
    return activePage >= 0 && activePage < list.size() ? &list[activePage] : nullptr;
}

const Page *Document::masterById(int id) const
{
    if (id <= 0)
        return nullptr;
    for (const Page &m : masters) {
        if (m.id == id)
            return &m;
    }
    return nullptr;
}

const Page *Document::activeMaster() const
{
    if (editingMaster)
        return nullptr;
    const Page *p = page();
    return p ? masterById(p->master) : nullptr;
}

const Layer *Document::layer() const
{
    const Page *p = page();
    if (!p || p->activeLayer < 0 || p->activeLayer >= p->layers.size())
        return nullptr;
    return &p->layers.at(p->activeLayer);
}

Layer *Document::layer()
{
    Page *p = page();
    if (!p || p->activeLayer < 0 || p->activeLayer >= p->layers.size())
        return nullptr;
    return &p->layers[p->activeLayer];
}

// ------------------------------------------------------------- navigation ---

namespace {

bool locateIn(const QVector<Node> &nodes, int id, QVector<int> *path)
{
    for (int i = 0; i < nodes.size(); ++i) {
        path->push_back(i);
        if (nodes.at(i).id == id)
            return true;
        if (locateIn(nodes.at(i).children, id, path))
            return true;
        path->removeLast();
    }
    return false;
}

void collectIds(const QVector<Node> &nodes, QVector<int> *out)
{
    for (const Node &n : nodes) {
        out->push_back(n.id);
        collectIds(n.children, out);
    }
}

void maxId(const QVector<Node> &nodes, int *out)
{
    for (const Node &n : nodes) {
        *out = qMax(*out, n.id);
        maxId(n.children, out);
    }
}

} // namespace

NodeRef locate(const Document &d, int id)
{
    const auto scan = [&id](const QVector<Page> &list, int pi, bool master) {
        const Page &p = list.at(pi);
        for (int li = 0; li < p.layers.size(); ++li) {
            QVector<int> path;
            if (locateIn(p.layers.at(li).children, id, &path))
                return NodeRef{pi, li, master, path};
        }
        return NodeRef{};
    };

    // The page being edited is searched first. Everywhere else an id is unique
    // across the document and this changes nothing — but a Keyframe animation
    // deliberately carries the *same* id in every keyframe, which is what makes
    // an object the same object to tween against (FORMATS §21.3). Without this,
    // an edit on keyframe 3 would land on keyframe 1.
    const QVector<Page> &active = d.activeList();
    const int here = d.activePage;
    if (here >= 0 && here < active.size()) {
        const NodeRef r = scan(active, here, d.editingMaster);
        if (r.isValid())
            return r;
    }
    for (int pass = 0; pass < 2; ++pass) {
        const QVector<Page> &list = pass == 0 ? d.pages : d.masters;
        const bool master = pass == 1;
        for (int pi = 0; pi < list.size(); ++pi) {
            if (master == d.editingMaster && pi == here)
                continue; // already scanned
            const NodeRef r = scan(list, pi, master);
            if (r.isValid())
                return r;
        }
    }
    return NodeRef{};
}

const Node *find(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    const QVector<Node> *level =
            &(r.master ? d.masters : d.pages).at(r.page).layers.at(r.layer).children;
    const Node *n = nullptr;
    for (int idx : r.path) {
        n = &level->at(idx);
        level = &n->children;
    }
    return n;
}

Node *find(Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    QVector<Node> *level = &(r.master ? d.masters : d.pages)[r.page].layers[r.layer].children;
    Node *n = nullptr;
    for (int idx : r.path) {
        n = &(*level)[idx];
        level = &n->children;
    }
    return n;
}

QTransform parentTransform(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return QTransform();

    QTransform acc;
    const QVector<Node> *level =
            &(r.master ? d.masters : d.pages).at(r.page).layers.at(r.layer).children;
    for (int i = 0; i < r.path.size() - 1; ++i) {
        const Node &n = level->at(r.path.at(i));
        acc = Geom::mul(acc, n.t); // apply the child's transform first
        level = &n.children;
    }
    return acc;
}

QTransform worldTransform(const Document &d, int id)
{
    const Node *n = find(d, id);
    if (!n)
        return QTransform();
    return Geom::mul(parentTransform(d, id), n->t);
}

WarpChain warpChainFor(const Document &d, int id)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return WarpChain();

    WarpChain chain;
    const QVector<Node> *level =
            &(r.master ? d.masters : d.pages).at(r.page).layers.at(r.layer).children;
    for (int i = 0; i < r.path.size() - 1; ++i) {
        const Node &n = level->at(r.path.at(i));
        // The child's own transform is what the level above it is conjugated
        // through, which is why this walks pairs rather than nodes.
        chain = chain.with(n.warp, n.children.at(r.path.at(i + 1)).t);
        level = &n.children;
    }
    return chain;
}

QRectF worldBounds(const Document &d, int id)
{
    const Node *n = find(d, id);
    if (!n)
        return QRectF();
    // Through the ancestors' warps first: a child of a warped group is drawn
    // where the mapping puts it, and a selection frame or a marquee measured
    // from the unwarped box would sit clear of the artwork (§29.10).
    return worldTransform(d, id).mapRect(warpChainFor(d, id).mapRect(n->localBounds()));
}

QRectF worldBounds(const Document &d, const QVector<int> &ids)
{
    QRectF box;
    for (int id : ids) {
        const QRectF b = worldBounds(d, id);
        if (b.isNull())
            continue;
        box = box.isNull() ? b : box.united(b);
    }
    return box;
}

QVector<int> allIds(const Document &d)
{
    QVector<int> out;
    for (const Page &p : d.pages)
        for (const Layer &l : p.layers)
            collectIds(l.children, &out);
    return out;
}

void reseedNextId(Document *d)
{
    int top = 0;
    QVector<Page> every = d->pages;
    every += d->masters; // a master's ids share the one counter
    for (const Page &p : every) {
        top = qMax(top, p.id);
        for (const Layer &l : p.layers) {
            top = qMax(top, l.id);
            maxId(l.children, &top);
            for (const Guide &g : p.guides)
                top = qMax(top, g.id);
        }
    }
    d->nextId = qMax(d->nextId, top + 1);
}

} // namespace Doc
