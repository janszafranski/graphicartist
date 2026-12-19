#include "Jai.h"

#include "Version.h"
#include "Zip.h"

#include "doc/Gallery.h"
#include "doc/Measure.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

using namespace Doc;

namespace Jai {

namespace {

// Ids are written as "n<integer>". Opaque to a reader, which is the point —
// the only rule a reader must follow is to raise nextId above every id it sees.
QString idString(int id)
{
    return QStringLiteral("n%1").arg(id);
}

int idValue(const QString &s)
{
    QString digits;
    for (QChar c : s) {
        if (c.isDigit())
            digits.append(c);
    }
    return digits.isEmpty() ? 0 : digits.toInt();
}

QJsonArray transformJson(const QTransform &t)
{
    return QJsonArray{t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy()};
}

// A vector pattern's tile is a command list, and a paint is written long before
// the path writer below. Declared, not moved: the command writer belongs with
// the other geometry.
QJsonArray cmdsJson(const QVector<PathCmd> &cmds);
QVector<PathCmd> cmdsFrom(const QJsonArray &a);

/** §7.14's vector pattern, FORMATS §13.11. The tile travels with the paint, so
 *  a drawing opened by a build whose library has moved on still paints exactly
 *  as it was saved. */
QJsonObject patternJson(const Doc::Pattern &p)
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), p.name);
    if (!p.category.isEmpty())
        o.insert(QStringLiteral("category"), p.category);
    o.insert(QStringLiteral("tile"), QJsonArray{p.tile.width(), p.tile.height()});
    if (!qFuzzyCompare(p.scale, 1.0))
        o.insert(QStringLiteral("scale"), p.scale);
    if (!qFuzzyCompare(p.spacing, 1.0))
        o.insert(QStringLiteral("spacing"), p.spacing);
    if (!qFuzzyCompare(p.rotation + 1, 1.0))
        o.insert(QStringLiteral("rotation"), p.rotation);
    o.insert(QStringLiteral("ink"), p.ink.name(QColor::HexArgb));
    o.insert(QStringLiteral("paper"), p.paper.name(QColor::HexArgb));

    QJsonArray elements;
    for (const PatternElement &e : p.elements) {
        QJsonObject eo;
        eo.insert(QStringLiteral("commands"), cmdsJson(e.cmds));
        if (e.stroked) {
            eo.insert(QStringLiteral("stroked"), true);
            eo.insert(QStringLiteral("width"), e.width);
        }
        if (e.paper)
            eo.insert(QStringLiteral("paper"), true);
        if (e.evenOdd)
            eo.insert(QStringLiteral("evenOdd"), true);
        elements.append(eo);
    }
    o.insert(QStringLiteral("elements"), elements);
    return o;
}

Doc::Pattern patternFrom(const QJsonObject &o)
{
    Doc::Pattern p;
    p.name = o.value(QStringLiteral("name")).toString();
    p.category = o.value(QStringLiteral("category")).toString();
    const QJsonArray tile = o.value(QStringLiteral("tile")).toArray();
    if (tile.size() == 2 && tile.at(0).toDouble() > 0 && tile.at(1).toDouble() > 0)
        p.tile = QSizeF(tile.at(0).toDouble(), tile.at(1).toDouble());
    p.scale = o.value(QStringLiteral("scale")).toDouble(1.0);
    p.spacing = o.value(QStringLiteral("spacing")).toDouble(1.0);
    p.rotation = o.value(QStringLiteral("rotation")).toDouble(0.0);
    if (const QColor c(o.value(QStringLiteral("ink")).toString()); c.isValid())
        p.ink = c;
    if (const QColor c(o.value(QStringLiteral("paper")).toString()); c.isValid())
        p.paper = c;
    for (const QJsonValue &v : o.value(QStringLiteral("elements")).toArray()) {
        const QJsonObject eo = v.toObject();
        PatternElement e;
        e.cmds = cmdsFrom(eo.value(QStringLiteral("commands")).toArray());
        if (e.cmds.isEmpty())
            continue;
        e.stroked = eo.value(QStringLiteral("stroked")).toBool(false);
        e.width = eo.value(QStringLiteral("width")).toDouble(1.0);
        e.paper = eo.value(QStringLiteral("paper")).toBool(false);
        e.evenOdd = eo.value(QStringLiteral("evenOdd")).toBool(false);
        p.elements.push_back(e);
    }
    return p;
}

/** §7.14's Bitmap fill, FORMATS §13.13. A *reference*: the pixels are a zip
 *  entry of their own in the asset store, exactly as an embedded picture's are,
 *  and this is the key plus the two knobs.
 *
 *  `pixels` and `dpi` are written even though the asset holds both, so the
 *  tile's extent is readable without decoding anything — which is what lets a
 *  reader lay out a document before it has touched the images. */
QJsonObject bitmapJson(const Doc::Bitmap &b)
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), b.name);
    if (!b.category.isEmpty())
        o.insert(QStringLiteral("category"), b.category);
    o.insert(QStringLiteral("asset"), b.asset);
    o.insert(QStringLiteral("pixels"), QJsonArray{b.pixelSize.width(), b.pixelSize.height()});
    if (!qFuzzyCompare(b.dpi, 96.0))
        o.insert(QStringLiteral("dpi"), b.dpi);
    if (!qFuzzyCompare(b.scale, 1.0))
        o.insert(QStringLiteral("scale"), b.scale);
    if (!qFuzzyCompare(b.rotation + 1, 1.0))
        o.insert(QStringLiteral("rotation"), b.rotation);
    return o;
}

Doc::Bitmap bitmapFrom(const QJsonObject &o)
{
    Doc::Bitmap b;
    b.name = o.value(QStringLiteral("name")).toString();
    b.category = o.value(QStringLiteral("category")).toString();
    b.asset = o.value(QStringLiteral("asset")).toString();
    const QJsonArray px = o.value(QStringLiteral("pixels")).toArray();
    if (px.size() == 2 && px.at(0).toInt() > 0 && px.at(1).toInt() > 0)
        b.pixelSize = QSize(px.at(0).toInt(), px.at(1).toInt());
    b.dpi = o.value(QStringLiteral("dpi")).toDouble(96.0);
    b.scale = o.value(QStringLiteral("scale")).toDouble(1.0);
    b.rotation = o.value(QStringLiteral("rotation")).toDouble(0.0);
    return b;
}

/** §7.14's Plasma fill, FORMATS §13.14 — the whole field, because a seed and
 *  five numbers *is* the whole field. The colours are not here: they are the
 *  paint's own `stops`, which is the one decision this type rests on. */
QJsonObject plasmaJson(const Doc::Plasma &p)
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), p.name);
    if (!p.category.isEmpty())
        o.insert(QStringLiteral("category"), p.category);
    o.insert(QStringLiteral("seed"), double(p.seed));
    o.insert(QStringLiteral("tile"), QJsonArray{p.tile.width(), p.tile.height()});
    if (!qFuzzyCompare(p.scale, 1.0))
        o.insert(QStringLiteral("scale"), p.scale);
    o.insert(QStringLiteral("octaves"), p.octaves);
    o.insert(QStringLiteral("roughness"), p.roughness);
    if (p.ridged)
        o.insert(QStringLiteral("ridged"), true);
    return o;
}

Doc::Plasma plasmaFrom(const QJsonObject &o)
{
    Doc::Plasma p;
    p.name = o.value(QStringLiteral("name")).toString();
    p.category = o.value(QStringLiteral("category")).toString();
    // Through double and back: JSON has one number type, and a seed is the one
    // field here where a silent change of value changes the picture.
    p.seed = quint32(qBound(0.0, o.value(QStringLiteral("seed")).toDouble(1.0), 4294967295.0));
    const QJsonArray tile = o.value(QStringLiteral("tile")).toArray();
    if (tile.size() == 2 && tile.at(0).toDouble() > 0 && tile.at(1).toDouble() > 0)
        p.tile = QSizeF(tile.at(0).toDouble(), tile.at(1).toDouble());
    p.scale = o.value(QStringLiteral("scale")).toDouble(1.0);
    p.octaves = o.value(QStringLiteral("octaves")).toInt(4);
    p.roughness = o.value(QStringLiteral("roughness")).toDouble(0.5);
    p.ridged = o.value(QStringLiteral("ridged")).toBool(false);
    return p;
}

QTransform transformFrom(const QJsonValue &v)
{
    const QJsonArray a = v.toArray();
    if (a.size() != 6)
        return QTransform();
    return QTransform(a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(),
                      a.at(3).toDouble(), a.at(4).toDouble(), a.at(5).toDouble());
}

QJsonObject paintJson(const Paint &p)
{
    QJsonObject o;
    o.insert(QStringLiteral("kind"), paintKindName(p.kind));
    if (p.kind == Paint::None)
        return o;
    // A gradient still writes `colour`: it is the swatch a reader that does not
    // understand gradients should fall back to, and §4's rule is that an older
    // reader degrades rather than fails.
    o.insert(QStringLiteral("colour"), p.effective().name(QColor::HexRgb));
    if (!qFuzzyCompare(p.alpha, 1.0))
        o.insert(QStringLiteral("alpha"), p.alpha);
    if (p.isPattern()) {
        o.insert(QStringLiteral("pattern"), patternJson(p.pat));
        return o;
    }
    if (p.isBitmap()) {
        o.insert(QStringLiteral("bitmap"), bitmapJson(p.bmp));
        return o;
    }
    if (p.isPlasma())
        o.insert(QStringLiteral("plasma"), plasmaJson(p.plas));
    else if (!p.isGradient())
        return o;

    // A plasma falls through to here on purpose: its colours *are* a gradient's
    // `stops`, so there is one writer for both and nothing to keep in step
    // (§13.14). `from` and `to` go out with them and are simply unread for a
    // plasma, which costs two pairs of numbers and saves a second branch.
    QJsonArray stops;
    for (const Stop &s : p.stops) {
        QJsonObject so;
        so.insert(QStringLiteral("at"), s.at);
        so.insert(QStringLiteral("colour"), s.colour.name(QColor::HexRgb));
        if (!qFuzzyCompare(s.alpha, 1.0))
            so.insert(QStringLiteral("alpha"), s.alpha);
        stops.append(so);
    }
    o.insert(QStringLiteral("stops"), stops);
    o.insert(QStringLiteral("from"), QJsonArray{p.from.x(), p.from.y()});
    o.insert(QStringLiteral("to"), QJsonArray{p.to.x(), p.to.y()});
    // §13.16's three patch kinds, whose fill path is a list of corners and not
    // an axis. Written only when there is one, so nothing else in the format
    // gains a field — and the axis above still goes out, unread, for the same
    // two-pairs-of-numbers-to-save-a-branch reason a plasma's does.
    if (!p.corners.isEmpty()) {
        QJsonArray corners;
        for (const QPointF &c : p.corners)
            corners.append(QJsonArray{c.x(), c.y()});
        o.insert(QStringLiteral("corners"), corners);
    }
    return o;
}

QPointF pointFrom(const QJsonValue &v, QPointF fallback)
{
    const QJsonArray a = v.toArray();
    if (a.size() != 2)
        return fallback;
    return QPointF(a.at(0).toDouble(), a.at(1).toDouble());
}

Paint paintFrom(const QJsonObject &o, const Paint &fallback)
{
    if (o.isEmpty())
        return fallback;
    Paint::Kind kind = Paint::Solid;
    // §4: an unknown kind from a newer writer reads as a solid of the colour it
    // helpfully left behind, rather than as nothing at all.
    paintKindFromName(o.value(QStringLiteral("kind")).toString(), &kind);
    if (kind == Paint::None)
        return Paint::none();

    Paint p;
    p.kind = kind;
    p.colour = QColor(o.value(QStringLiteral("colour")).toString(QStringLiteral("#000000")));
    if (!p.colour.isValid())
        p.colour = Qt::black;
    p.alpha = o.value(QStringLiteral("alpha")).toDouble(1.0);
    if (p.isPattern()) {
        p.pat = patternFrom(o.value(QStringLiteral("pattern")).toObject());
        // A pattern with no tile is not a pattern. Degrade to the solid it
        // already carries rather than painting a blank — the same §4 rule a
        // gradient with one stop follows.
        if (p.pat.elements.isEmpty())
            p.kind = Paint::Solid;
        return p;
    }
    if (p.isBitmap()) {
        p.bmp = bitmapFrom(o.value(QStringLiteral("bitmap")).toObject());
        // A bitmap fill with no asset key is not a bitmap fill. It degrades to
        // the solid it carries, which is also what a *resolvable* key with no
        // asset behind it paints — §4's rule and §13.13's fallback meeting in
        // the same place.
        if (p.bmp.asset.isEmpty())
            p.kind = Paint::Solid;
        return p;
    }
    if (p.isPlasma())
        p.plas = plasmaFrom(o.value(QStringLiteral("plasma")).toObject());
    else if (!p.isGradient())
        return p;

    for (const QJsonValue &v : o.value(QStringLiteral("stops")).toArray()) {
        const QJsonObject so = v.toObject();
        Stop s;
        s.at = so.value(QStringLiteral("at")).toDouble();
        s.colour = QColor(so.value(QStringLiteral("colour")).toString());
        if (!s.colour.isValid())
            s.colour = Qt::black;
        s.alpha = so.value(QStringLiteral("alpha")).toDouble(1.0);
        p.stops.push_back(s);
    }
    if (p.stops.size() < 2) {
        // A gradient with nothing to ramp between is not a gradient, and a
        // plasma with nothing to colour its field is not a plasma. Both degrade
        // to the solid they already carry instead of painting a guess.
        p.kind = Paint::Solid;
        p.stops.clear();
        return p;
    }
    p.from = pointFrom(o.value(QStringLiteral("from")), p.from);
    p.to = pointFrom(o.value(QStringLiteral("to")), p.to);
    for (const QJsonValue &v : o.value(QStringLiteral("corners")).toArray())
        p.corners.push_back(pointFrom(v, QPointF()));
    if (p.isPatch() && p.corners.size() < 3) {
        // Two corners are not a fill path. §4's rule again: degrade to the solid
        // the paint already carries rather than inventing a third corner, which
        // is also what a patch written by a build that only knew about `from`
        // and `to` would arrive as.
        p.kind = Paint::Solid;
        p.stops.clear();
        p.corners.clear();
    }
    return p;
}

QString capName(Qt::PenCapStyle c)
{
    return c == Qt::RoundCap ? QStringLiteral("round")
                             : c == Qt::SquareCap ? QStringLiteral("square")
                                                  : QStringLiteral("butt");
}

Qt::PenCapStyle capFrom(const QString &s)
{
    if (s == QLatin1String("round"))
        return Qt::RoundCap;
    if (s == QLatin1String("square"))
        return Qt::SquareCap;
    return Qt::FlatCap;
}

QString joinName(Qt::PenJoinStyle j)
{
    return j == Qt::RoundJoin ? QStringLiteral("round")
                              : j == Qt::BevelJoin ? QStringLiteral("bevel")
                                                   : QStringLiteral("miter");
}

Qt::PenJoinStyle joinFrom(const QString &s)
{
    if (s == QLatin1String("round"))
        return Qt::RoundJoin;
    if (s == QLatin1String("bevel"))
        return Qt::BevelJoin;
    return Qt::MiterJoin;
}

QJsonObject strokeJson(const Stroke &s)
{
    QJsonObject o;
    o.insert(QStringLiteral("paint"), paintJson(s.paint));
    o.insert(QStringLiteral("width"), s.width);
    if (s.cap != Qt::FlatCap)
        o.insert(QStringLiteral("cap"), capName(s.cap));
    if (s.join != Qt::MiterJoin)
        o.insert(QStringLiteral("join"), joinName(s.join));
    if (!s.dash.isEmpty()) {
        QJsonArray dash;
        for (qreal d : s.dash)
            dash.append(d);
        o.insert(QStringLiteral("dash"), dash);
    }
    // Everything below is written only when it differs from the default, so a
    // plain stroke's JSON is exactly as small as it was before these existed.
    if (s.hairline)
        o.insert(QStringLiteral("hairline"), true);
    if (!qFuzzyCompare(s.mitre, 4.0))
        o.insert(QStringLiteral("mitre"), s.mitre);
    if (s.startArrow != Arrow::None)
        o.insert(QStringLiteral("startArrow"), arrowName(s.startArrow));
    if (s.endArrow != Arrow::None)
        o.insert(QStringLiteral("endArrow"), arrowName(s.endArrow));
    if (s.align != StrokeAlign::Centre)
        o.insert(QStringLiteral("align"), strokeAlignName(s.align));
    // §D's brush, by name. A built-in resolves out of the library; one of your
    // own resolves out of the document's `brushes` below; a name neither has
    // resolves to nothing, and the stroke draws as the plain pen the rest of
    // this object already describes (FORMATS §30.5).
    if (!s.brush.isEmpty())
        o.insert(QStringLiteral("brush"), s.brush);
    // §C's pressure profile, by name, on the same terms: a name this build does
    // not know resolves to nothing and the stroke draws as the plain pen the
    // rest of this object already describes (FORMATS §35.4).
    if (!s.profile.isEmpty())
        o.insert(QStringLiteral("profile"), s.profile);
    // §7.16 #8's Repeat, which means something only under a photo brush — and
    // is written on the stroke all the same, because it is a statement about
    // *this* stroke's length and not about the brush (FORMATS §30.10).
    if (s.brushRepeat != Doc::BrushRepeat::Stretch)
        o.insert(QStringLiteral("brushRepeat"), Doc::brushRepeatName(s.brushRepeat));
    // §10.3's Double, as the gap between the pair in multiples of the width —
    // a number and not a preset name, for the same reason `dash` is a pattern
    // and not one: a build whose options table has changed still draws the gap
    // the drawing was made with (FORMATS §30.11).
    if (s.doubleGap > 0)
        o.insert(QStringLiteral("doubleGap"), s.doubleGap);
    return o;
}

Stroke strokeFrom(const QJsonObject &o)
{
    Stroke s;
    if (o.isEmpty())
        return s;
    s.paint = paintFrom(o.value(QStringLiteral("paint")).toObject(), s.paint);
    s.width = o.value(QStringLiteral("width")).toDouble(1.0);
    s.hairline = o.value(QStringLiteral("hairline")).toBool(false);
    s.cap = capFrom(o.value(QStringLiteral("cap")).toString());
    s.join = joinFrom(o.value(QStringLiteral("join")).toString());
    s.mitre = o.value(QStringLiteral("mitre")).toDouble(4.0);
    s.dash.clear();
    for (const QJsonValue &v : o.value(QStringLiteral("dash")).toArray())
        s.dash.push_back(v.toDouble());
    // An arrowhead or an alignment this build does not know reads as the
    // default rather than refusing the file (§4).
    arrowFromName(o.value(QStringLiteral("startArrow")).toString(), &s.startArrow);
    arrowFromName(o.value(QStringLiteral("endArrow")).toString(), &s.endArrow);
    strokeAlignFromName(o.value(QStringLiteral("align")).toString(), &s.align);
    s.brush = o.value(QStringLiteral("brush")).toString();
    s.profile = o.value(QStringLiteral("profile")).toString();
    // A mapping this build does not know reads as Stretch rather than refusing
    // the file (§4) — the same terms as the nib, the arrowhead and the
    // alignment above.
    Doc::brushRepeatFromName(o.value(QStringLiteral("brushRepeat")).toString(), &s.brushRepeat);
    s.doubleGap = qMax(0.0, o.value(QStringLiteral("doubleGap")).toDouble(0.0));
    return s;
}

// ---------------------------------------------------------------- effects ---
// An effect writes its kind, its colour and only the parameters that differ
// from the schema default (FORMATS §19). Two consequences worth the sentence:
// a drop shadow left at its defaults is four keys rather than ten, and a
// parameter a later build adds is absent here rather than wrong.

QJsonObject effectJson(const Fx::Effect &e)
{
    QJsonObject o;
    o.insert(QStringLiteral("kind"), Fx::kindName(e.kind));
    if (!e.enabled)
        o.insert(QStringLiteral("enabled"), false);
    if (Fx::hasColour(e.kind) && e.colour.isValid())
        o.insert(QStringLiteral("colour"), e.colour.name(QColor::HexArgb));
    if (!e.params.isEmpty()) {
        QJsonObject params;
        for (auto it = e.params.constBegin(); it != e.params.constEnd(); ++it)
            params.insert(it.key(), it.value());
        o.insert(QStringLiteral("params"), params);
    }
    return o;
}

QJsonArray effectsJson(const QVector<Fx::Effect> &stack)
{
    QJsonArray a;
    for (const Fx::Effect &e : stack)
        a.append(effectJson(e));
    return a;
}

QVector<Fx::Effect> effectsFrom(const QJsonArray &a, QStringList *warnings)
{
    QVector<Fx::Effect> out;
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("kind")).toString();
        Fx::Kind k;
        if (!Fx::kindFromName(name, &k)) {
            // An effect this build has never heard of is dropped with a note,
            // not silently: the file still opens, and the person who saved it
            // in a later build finds out what was lost.
            if (warnings)
                warnings->append(
                        QStringLiteral("dropped an effect of unknown kind \"%1\"").arg(name));
            continue;
        }
        Fx::Effect e = Fx::Effect::make(k);
        e.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        if (const QString c = o.value(QStringLiteral("colour")).toString(); !c.isEmpty()) {
            const QColor parsed(c);
            if (parsed.isValid())
                e.colour = parsed;
        }
        const QJsonObject params = o.value(QStringLiteral("params")).toObject();
        for (auto it = params.constBegin(); it != params.constEnd(); ++it) {
            // set() clamps to the schema, so a corrupt or out-of-range value
            // cannot reach the renderer. An unknown key is kept as-is: it is
            // worth nothing to this build but it survives a round trip.
            if (Fx::param(k, it.key()))
                e.set(it.key(), it.value().toDouble());
            else
                e.params.insert(it.key(), it.value().toDouble());
        }
        out.push_back(e);
    }
    return out;
}


// ------------------------------------------------------------------- text ---
// Defaults are omitted on write and restored on read, as everywhere else here,
// which is what keeps a plain line of text a short object in the file.

QJsonObject charFmtJson(const CharFmt &f)
{
    QJsonObject o;
    o.insert(QStringLiteral("family"), f.family);
    o.insert(QStringLiteral("size"), f.size);
    if (f.bold)
        o.insert(QStringLiteral("bold"), true);
    if (f.italic)
        o.insert(QStringLiteral("italic"), true);
    if (f.underline != CharFmt::NoUnderline)
        o.insert(QStringLiteral("underline"), underlineName(f.underline));
    if (f.script != CharFmt::Baseline)
        o.insert(QStringLiteral("script"), scriptName(f.script));
    if (!qFuzzyIsNull(f.tracking))
        o.insert(QStringLiteral("tracking"), f.tracking);
    // §7.28 #7. Written only when the run asks for something other than what a
    // font does unasked — so the common case costs no bytes, and a file from
    // before this existed reads back as that same default rather than as "no
    // features at all", which would turn every ligature off on reopening.
    if (f.features != OpenType::byDefault())
        o.insert(QStringLiteral("features"), QJsonArray::fromStringList(f.features));
    return o;
}

CharFmt charFmtFrom(const QJsonObject &o)
{
    CharFmt f;
    f.family = o.value(QStringLiteral("family")).toString();
    f.size = o.value(QStringLiteral("size")).toDouble(24);
    f.bold = o.value(QStringLiteral("bold")).toBool(false);
    f.italic = o.value(QStringLiteral("italic")).toBool(false);
    underlineFromName(o.value(QStringLiteral("underline")).toString(), &f.underline);
    scriptFromName(o.value(QStringLiteral("script")).toString(), &f.script);
    f.tracking = o.value(QStringLiteral("tracking")).toDouble(0);
    if (o.contains(QStringLiteral("features"))) {
        // Only tags this build knows, and in the table's order: a list written
        // by a later version comes back as the features this one can actually
        // ask a font for, rather than as tags nothing would ever apply.
        QStringList asked;
        for (const QJsonValue &v : o.value(QStringLiteral("features")).toArray())
            asked << v.toString();
        f.features.clear();
        for (const OpenType::Feature &one : OpenType::features()) {
            if (asked.contains(one.tag))
                f.features << one.tag;
        }
    }
    return f;
}

QJsonObject textBodyJson(const TextBody &b)
{
    QJsonObject o;
    o.insert(QStringLiteral("flow"), textFlowName(b.flow));
    if (b.fit != TextBody::NoFit)
        o.insert(QStringLiteral("fit"), textFitName(b.fit));

    QJsonArray paras;
    for (const TextPara &p : b.paras) {
        QJsonObject po;
        if (p.fmt.align != ParaFmt::Left)
            po.insert(QStringLiteral("align"), textAlignName(p.fmt.align));
        if (!qFuzzyCompare(p.fmt.leading, 120.0))
            po.insert(QStringLiteral("leading"), p.fmt.leading);
        if (!qFuzzyIsNull(p.fmt.spaceBefore))
            po.insert(QStringLiteral("spaceBefore"), p.fmt.spaceBefore);
        if (!qFuzzyIsNull(p.fmt.spaceAfter))
            po.insert(QStringLiteral("spaceAfter"), p.fmt.spaceAfter);
        if (!qFuzzyIsNull(p.fmt.indent))
            po.insert(QStringLiteral("indent"), p.fmt.indent);
        if (p.fmt.level)
            po.insert(QStringLiteral("level"), p.fmt.level);
        if (p.fmt.bullet != ParaFmt::NoBullet)
            po.insert(QStringLiteral("bullet"), bulletName(p.fmt.bullet));
        QJsonArray runs;
        for (const TextRun &r : p.runs) {
            QJsonObject ro = charFmtJson(r.fmt);
            ro.insert(QStringLiteral("text"), r.text);
            runs.append(ro);
        }
        po.insert(QStringLiteral("runs"), runs);
        paras.append(po);
    }
    o.insert(QStringLiteral("paragraphs"), paras);

    if (b.flow == TextBody::InShape) {
        // The container is a reference to another object, not a copy of its
        // geometry: one shape, edited in one place (FORMATS §15.8).
        if (b.shape)
            o.insert(QStringLiteral("shape"), idString(b.shape));
    }
    if (b.flow == TextBody::Frame || b.flow == TextBody::InShape) {
        if (b.columns != 1)
            o.insert(QStringLiteral("columns"), b.columns);
        o.insert(QStringLiteral("gutter"), b.gutter);
        o.insert(QStringLiteral("inset"), b.inset);
        if (b.vAlign != TextBody::Top)
            o.insert(QStringLiteral("vAlign"), textVAlignName(b.vAlign));
        if (b.wrap)
            o.insert(QStringLiteral("wrap"), true);
        // The chain is written both ways. Only `next` is load-bearing — `prev`
        // is rebuilt from it on read — but writing both makes a hand-inspected
        // file say what it means.
        if (b.next)
            o.insert(QStringLiteral("next"), idString(b.next));
        if (b.prev)
            o.insert(QStringLiteral("prev"), idString(b.prev));
    }
    if (b.flow == TextBody::OnPath) {
        if (!qFuzzyIsNull(b.pathStart))
            o.insert(QStringLiteral("pathStart"), b.pathStart);
        if (!b.pathAbove)
            o.insert(QStringLiteral("pathAbove"), false);
        // What Detach Text from Path takes it back to. Written only when it is
        // not the default, so a file whose text was always artistic says
        // exactly the bytes it did before.
        if (b.pathFrom != TextBody::Artistic)
            o.insert(QStringLiteral("pathFrom"), textFlowName(b.pathFrom));
    }
    return o;
}

TextBody textBodyFrom(const QJsonObject &o)
{
    TextBody b;
    textFlowFromName(o.value(QStringLiteral("flow")).toString(), &b.flow);
    textFitFromName(o.value(QStringLiteral("fit")).toString(), &b.fit);
    for (const QJsonValue &pv : o.value(QStringLiteral("paragraphs")).toArray()) {
        const QJsonObject po = pv.toObject();
        TextPara p;
        textAlignFromName(po.value(QStringLiteral("align")).toString(), &p.fmt.align);
        p.fmt.leading = po.value(QStringLiteral("leading")).toDouble(120);
        p.fmt.spaceBefore = po.value(QStringLiteral("spaceBefore")).toDouble(0);
        p.fmt.spaceAfter = po.value(QStringLiteral("spaceAfter")).toDouble(0);
        p.fmt.indent = po.value(QStringLiteral("indent")).toDouble(0);
        p.fmt.level = po.value(QStringLiteral("level")).toInt(0);
        bulletFromName(po.value(QStringLiteral("bullet")).toString(), &p.fmt.bullet);
        for (const QJsonValue &rv : po.value(QStringLiteral("runs")).toArray()) {
            const QJsonObject ro = rv.toObject();
            p.runs.push_back(TextRun{ro.value(QStringLiteral("text")).toString(),
                                     charFmtFrom(ro)});
        }
        if (p.runs.isEmpty())
            p.runs.push_back(TextRun{});
        b.paras.push_back(p);
    }
    if (b.paras.isEmpty())
        b.paras.push_back(TextPara{{TextRun{}}, ParaFmt()});
    b.columns = qBound(1, o.value(QStringLiteral("columns")).toInt(1), 20);
    b.gutter = o.value(QStringLiteral("gutter")).toDouble(15.118);
    b.inset = o.value(QStringLiteral("inset")).toDouble(3.780);
    textVAlignFromName(o.value(QStringLiteral("vAlign")).toString(), &b.vAlign);
    b.wrap = o.value(QStringLiteral("wrap")).toBool(false);
    b.next = idValue(o.value(QStringLiteral("next")).toString());
    b.prev = idValue(o.value(QStringLiteral("prev")).toString());
    b.shape = idValue(o.value(QStringLiteral("shape")).toString());
    b.pathStart = o.value(QStringLiteral("pathStart")).toDouble(0);
    b.pathAbove = o.value(QStringLiteral("pathAbove")).toBool(true);
    // Absent in every file written before Detach existed, and in every file
    // whose text was artistic before the fit: the default stands.
    textFlowFromName(o.value(QStringLiteral("pathFrom")).toString(), &b.pathFrom);
    return b;
}

// ---------------------------------------------------------------- pictures ---

QJsonObject filterJson(const Filter &f)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), f.id);
    if (!f.enabled)
        o.insert(QStringLiteral("enabled"), false);
    QJsonObject params;
    for (auto it = f.params.cbegin(); it != f.params.cend(); ++it)
        params.insert(it.key(), it.value());
    if (!params.isEmpty())
        o.insert(QStringLiteral("params"), params);
    if (f.mask != Filter::Whole) {
        o.insert(QStringLiteral("mask"), filterMaskName(f.mask));
        o.insert(QStringLiteral("maskFrom"),
                 QJsonArray{f.maskFrom.x(), f.maskFrom.y()});
        o.insert(QStringLiteral("maskTo"), QJsonArray{f.maskTo.x(), f.maskTo.y()});
    }
    if (f.maskInvert)
        o.insert(QStringLiteral("maskInvert"), true);
    return o;
}

Filter filterFrom(const QJsonObject &o)
{
    Filter f;
    f.id = o.value(QStringLiteral("id")).toString();
    f.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    const QJsonObject params = o.value(QStringLiteral("params")).toObject();
    for (auto it = params.constBegin(); it != params.constEnd(); ++it)
        f.params.insert(it.key(), it.value().toDouble());
    filterMaskFromName(o.value(QStringLiteral("mask")).toString(), &f.mask);
    f.maskFrom = pointFrom(o.value(QStringLiteral("maskFrom")), f.maskFrom);
    f.maskTo = pointFrom(o.value(QStringLiteral("maskTo")), f.maskTo);
    f.maskInvert = o.value(QStringLiteral("maskInvert")).toBool(false);
    return f;
}

QJsonObject pictureJson(const Picture &p)
{
    QJsonObject o;
    o.insert(QStringLiteral("linked"), p.linked);
    if (!p.source.isEmpty())
        o.insert(QStringLiteral("source"), p.source);
    if (!p.asset.isEmpty())
        o.insert(QStringLiteral("asset"), p.asset);
    if (!p.pixelSize.isEmpty()) {
        o.insert(QStringLiteral("pixelWidth"), p.pixelSize.width());
        o.insert(QStringLiteral("pixelHeight"), p.pixelSize.height());
    }
    if (!qFuzzyCompare(p.dpi, 96.0))
        o.insert(QStringLiteral("dpi"), p.dpi);
    if (p.crop != QRectF(0, 0, 1, 1)) {
        o.insert(QStringLiteral("crop"),
                 QJsonArray{p.crop.x(), p.crop.y(), p.crop.width(), p.crop.height()});
    }
    if (p.feather > 0)
        o.insert(QStringLiteral("feather"), p.feather);
    if (!p.mask.isEmpty())
        o.insert(QStringLiteral("mask"), p.mask);
    // Six numbers a dab, flat: a clone stroke is hundreds of them, and an
    // object per dab would be most of the file for a feature that is a list of
    // points (FORMATS §16.5).
    if (!p.clone.isEmpty()) {
        QJsonArray dabs;
        for (const CloneDab &c : p.clone) {
            dabs.append(QJsonArray{c.from.x(), c.from.y(), c.to.x(), c.to.y(), c.radius,
                                   c.opacity});
        }
        o.insert(QStringLiteral("clone"), dabs);
    }
    // The same shape with a name in front: which of the two tools laid a retouch
    // dab down is the one thing about it that is not a number (FORMATS §16.5).
    if (!p.retouch.isEmpty()) {
        QJsonArray dabs;
        for (const RetouchDab &t : p.retouch) {
            dabs.append(QJsonArray{Doc::retouchKindName(t.kind), t.at.x(), t.at.y(), t.radius,
                                   t.strength});
        }
        o.insert(QStringLiteral("retouch"), dabs);
    }
    if (!p.filters.isEmpty()) {
        QJsonArray fs;
        for (const Filter &f : p.filters)
            fs.append(filterJson(f));
        o.insert(QStringLiteral("filters"), fs);
    }
    return o;
}

Picture pictureFrom(const QJsonObject &o)
{
    Picture p;
    p.linked = o.value(QStringLiteral("linked")).toBool(false);
    p.source = o.value(QStringLiteral("source")).toString();
    p.asset = o.value(QStringLiteral("asset")).toString();
    p.pixelSize = QSize(o.value(QStringLiteral("pixelWidth")).toInt(),
                        o.value(QStringLiteral("pixelHeight")).toInt());
    p.dpi = o.value(QStringLiteral("dpi")).toDouble(96);
    const QJsonArray crop = o.value(QStringLiteral("crop")).toArray();
    if (crop.size() == 4) {
        p.crop = QRectF(crop.at(0).toDouble(), crop.at(1).toDouble(), crop.at(2).toDouble(),
                        crop.at(3).toDouble());
    }
    p.feather = o.value(QStringLiteral("feather")).toDouble(0);
    p.mask = o.value(QStringLiteral("mask")).toString();
    for (const QJsonValue &v : o.value(QStringLiteral("clone")).toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() != 6)
            continue; // a dab we cannot read is dropped, not guessed at
        CloneDab c;
        c.from = QPointF(a.at(0).toDouble(), a.at(1).toDouble());
        c.to = QPointF(a.at(2).toDouble(), a.at(3).toDouble());
        c.radius = qMax(0.5, a.at(4).toDouble(1));
        c.opacity = qBound(0.0, a.at(5).toDouble(1), 1.0);
        p.clone.push_back(c);
    }
    for (const QJsonValue &v : o.value(QStringLiteral("retouch")).toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() != 5)
            continue; // dropped, not guessed at — the same rule as a clone dab
        RetouchDab t;
        // A kind that is neither of the two is dropped for the reason a dab
        // that is four numbers is: a retouch nobody can name is a retouch
        // nothing can replay, and guessing would put the wrong tool's edit on
        // somebody's photograph.
        if (!Doc::retouchKindFromName(a.at(0).toString(), &t.kind))
            continue;
        t.at = QPointF(a.at(1).toDouble(), a.at(2).toDouble());
        t.radius = qMax(0.5, a.at(3).toDouble(12));
        t.strength = qBound(0.0, a.at(4).toDouble(1), 1.0);
        p.retouch.push_back(t);
    }
    for (const QJsonValue &v : o.value(QStringLiteral("filters")).toArray())
        p.filters.push_back(filterFrom(v.toObject()));
    return p;
}

QJsonArray cmdsJson(const QVector<PathCmd> &cmds)
{
    QJsonArray out;
    for (const PathCmd &c : cmds) {
        QJsonObject e;
        e.insert(QStringLiteral("k"), QString(QChar(c.k)));
        if (c.k == 'C') {
            e.insert(QStringLiteral("x1"), c.c1.x());
            e.insert(QStringLiteral("y1"), c.c1.y());
            e.insert(QStringLiteral("x2"), c.c2.x());
            e.insert(QStringLiteral("y2"), c.c2.y());
        }
        if (c.k != 'Z') {
            e.insert(QStringLiteral("x"), c.p.x());
            e.insert(QStringLiteral("y"), c.p.y());
        }
        out.append(e);
    }
    return out;
}

QVector<PathCmd> cmdsFrom(const QJsonArray &a)
{
    QVector<PathCmd> out;
    out.reserve(a.size());
    for (const QJsonValue &v : a) {
        const QJsonObject e = v.toObject();
        PathCmd c;
        const QString k = e.value(QStringLiteral("k")).toString();
        c.k = k.isEmpty() ? 'M' : k.at(0).toLatin1();
        c.c1 = QPointF(e.value(QStringLiteral("x1")).toDouble(),
                       e.value(QStringLiteral("y1")).toDouble());
        c.c2 = QPointF(e.value(QStringLiteral("x2")).toDouble(),
                       e.value(QStringLiteral("y2")).toDouble());
        c.p = QPointF(e.value(QStringLiteral("x")).toDouble(),
                      e.value(QStringLiteral("y")).toDouble());
        out.push_back(c);
    }
    return out;
}

QJsonObject easingJson(const Doc::Easing &e)
{
    return QJsonObject{{QStringLiteral("preset"), e.preset},
                       {QStringLiteral("c1"), QJsonArray{e.c1.x(), e.c1.y()}},
                       {QStringLiteral("c2"), QJsonArray{e.c2.x(), e.c2.y()}}};
}

Doc::Easing easingFrom(const QJsonObject &o)
{
    // The preset carries the control points for every preset but Custom…, so a
    // file written by a build with different curves still eases the way that
    // build meant — and an unknown name reads as Linear rather than failing.
    Doc::Easing e = Doc::Easing::fromPreset(o.value(QStringLiteral("preset")).toString());
    const QJsonArray c1 = o.value(QStringLiteral("c1")).toArray();
    const QJsonArray c2 = o.value(QStringLiteral("c2")).toArray();
    if (c1.size() == 2)
        e.c1 = QPointF(c1.at(0).toDouble(), c1.at(1).toDouble());
    if (c2.size() == 2)
        e.c2 = QPointF(c2.at(0).toDouble(), c2.at(1).toDouble());
    return e;
}

/** §B's anchor (FORMATS §37.4): the object and port a dimension or a connector
 *  is pinned to, and the page point it falls back to.
 *
 *  `at` is written even for an anchor that is on an object, and that is the
 *  point of it: a drawing whose flowchart box was deleted in the build that
 *  wrote the file still has somewhere for its connectors to be, and one opened
 *  by a build that cannot find the id for any other reason degrades to a line
 *  in the right place rather than to a line at the origin. */
QJsonObject anchorJson(const Doc::Pin &a)
{
    QJsonObject o{{QStringLiteral("x"), a.at.x()}, {QStringLiteral("y"), a.at.y()}};
    if (a.node)
        o.insert(QStringLiteral("node"), a.node);
    if (a.port >= 0)
        o.insert(QStringLiteral("port"), a.port);
    return o;
}

Doc::Pin anchorFrom(const QJsonObject &o)
{
    Doc::Pin a;
    a.node = o.value(QStringLiteral("node")).toInt(0);
    a.port = o.contains(QStringLiteral("port"))
            ? qBound(-1, o.value(QStringLiteral("port")).toInt(-1), Measure::portCount() - 1)
            : -1;
    a.at = QPointF(o.value(QStringLiteral("x")).toDouble(),
                   o.value(QStringLiteral("y")).toDouble());
    return a;
}

/** §B's dimension line. The derived outline is deliberately absent — see the
 *  writer's own note at `case NodeType::Dimension`. */
QJsonObject dimensionJson(const Doc::Dimension &m)
{
    QJsonObject o{{QStringLiteral("kind"), Doc::dimKindName(m.kind)},
                  {QStringLiteral("a"), anchorJson(m.a)},
                  {QStringLiteral("b"), anchorJson(m.b)},
                  {QStringLiteral("precision"), m.precision},
                  {QStringLiteral("showUnits"), m.showUnits},
                  {QStringLiteral("labelPosition"), Doc::dimLabelPosName(m.labelPos)},
                  {QStringLiteral("labelSize"), m.labelSize},
                  {QStringLiteral("extensionOffset"), m.extOffset},
                  {QStringLiteral("extensionOvershoot"), m.extOvershoot},
                  {QStringLiteral("lineOffset"), m.lineOffset},
                  {QStringLiteral("arrow"), Doc::arrowName(m.arrow)}};
    // The unit is written only when it is not the document's, so the usual
    // dimension line carries no unit at all and follows the document wherever
    // it goes.
    if (!m.useDocUnit)
        o.insert(QStringLiteral("unit"), Geom::unitName(m.unit));
    if (!m.prefix.isEmpty())
        o.insert(QStringLiteral("prefix"), m.prefix);
    if (!m.suffix.isEmpty())
        o.insert(QStringLiteral("suffix"), m.suffix);
    return o;
}

Doc::Dimension dimensionFrom(const QJsonObject &o)
{
    Doc::Dimension m;
    Doc::dimKindFromName(o.value(QStringLiteral("kind")).toString(), &m.kind);
    m.a = anchorFrom(o.value(QStringLiteral("a")).toObject());
    m.b = anchorFrom(o.value(QStringLiteral("b")).toObject());
    if (o.contains(QStringLiteral("unit"))) {
        m.useDocUnit = false;
        m.unit = Geom::unitFromName(o.value(QStringLiteral("unit")).toString());
    }
    m.precision = qBound(0, o.value(QStringLiteral("precision")).toInt(2), 4);
    m.showUnits = o.value(QStringLiteral("showUnits")).toBool(true);
    m.prefix = o.value(QStringLiteral("prefix")).toString();
    m.suffix = o.value(QStringLiteral("suffix")).toString();
    Doc::dimLabelPosFromName(o.value(QStringLiteral("labelPosition")).toString(), &m.labelPos);
    m.labelSize = qBound(4.0, o.value(QStringLiteral("labelSize")).toDouble(8), 96.0);
    m.extOffset = o.value(QStringLiteral("extensionOffset")).toDouble(7.559);
    m.extOvershoot = o.value(QStringLiteral("extensionOvershoot")).toDouble(3.78);
    m.lineOffset = o.value(QStringLiteral("lineOffset")).toDouble(30);
    Doc::arrowFromName(o.value(QStringLiteral("arrow")).toString(), &m.arrow);
    return m;
}

/** §B's connector. */
QJsonObject connectorJson(const Doc::Connector &c)
{
    QJsonObject o{{QStringLiteral("kind"), Doc::connKindName(c.kind)},
                  {QStringLiteral("from"), anchorJson(c.from)},
                  {QStringLiteral("to"), anchorJson(c.to)},
                  {QStringLiteral("routeAround"), c.routeAround},
                  {QStringLiteral("jump"), Doc::jumpStyleName(c.jump)},
                  {QStringLiteral("cornerRadius"), c.cornerRadius},
                  {QStringLiteral("startCap"), Doc::arrowName(c.startCap)},
                  {QStringLiteral("endCap"), Doc::arrowName(c.endCap)}};
    if (!c.label.isEmpty()) {
        o.insert(QStringLiteral("label"), c.label);
        o.insert(QStringLiteral("labelSize"), c.labelSize);
    }
    return o;
}

Doc::Connector connectorFrom(const QJsonObject &o)
{
    Doc::Connector c;
    Doc::connKindFromName(o.value(QStringLiteral("kind")).toString(), &c.kind);
    c.from = anchorFrom(o.value(QStringLiteral("from")).toObject());
    c.to = anchorFrom(o.value(QStringLiteral("to")).toObject());
    c.routeAround = o.value(QStringLiteral("routeAround")).toBool(true);
    Doc::jumpStyleFromName(o.value(QStringLiteral("jump")).toString(), &c.jump);
    c.cornerRadius = qBound(0.0, o.value(QStringLiteral("cornerRadius")).toDouble(3), 20.0);
    Doc::arrowFromName(o.value(QStringLiteral("startCap")).toString(), &c.startCap);
    Doc::arrowFromName(o.value(QStringLiteral("endCap")).toString(), &c.endCap);
    c.label = o.value(QStringLiteral("label")).toString();
    c.labelSize = qBound(4.0, o.value(QStringLiteral("labelSize")).toDouble(8), 96.0);
    return c;
}

/** §H's warp (FORMATS §29.7). Each kind writes only the fields it uses: a
 *  perspective has no angles and a rotation has no point list, so neither
 *  carries the other's defaults around in the file. */
QJsonObject warpJson(const Doc::Warp &w)
{
    QJsonObject o{{QStringLiteral("kind"), Doc::warpKindName(w.kind)},
                  {QStringLiteral("box"),
                   QJsonArray{w.box.x(), w.box.y(), w.box.width(), w.box.height()}}};
    if (!w.pts.isEmpty()) {
        QJsonArray pts;
        for (const QPointF &p : w.pts) {
            pts.append(p.x());
            pts.append(p.y());
        }
        o.insert(QStringLiteral("points"), pts);
    }
    if (w.kind == Doc::Warp::Rotate) {
        o.insert(QStringLiteral("rx"), w.rx);
        o.insert(QStringLiteral("ry"), w.ry);
        if (!qFuzzyIsNull(w.rz))
            o.insert(QStringLiteral("rz"), w.rz);
        o.insert(QStringLiteral("distance"), w.distance);
    }
    if (!w.preset.isEmpty())
        o.insert(QStringLiteral("preset"), w.preset);
    return o;
}

Doc::Warp warpFrom(const QJsonObject &o)
{
    Doc::Warp w;
    // An unknown kind reads as no warp rather than as an error, the same way an
    // unknown easing preset reads as Linear: a file from a later build should
    // open, showing the artwork it has rather than nothing at all.
    Doc::warpKindFromName(o.value(QStringLiteral("kind")).toString(), &w.kind);
    const QJsonArray box = o.value(QStringLiteral("box")).toArray();
    if (box.size() == 4) {
        w.box = QRectF(box.at(0).toDouble(), box.at(1).toDouble(), box.at(2).toDouble(),
                       box.at(3).toDouble());
    }
    const QJsonArray pts = o.value(QStringLiteral("points")).toArray();
    for (int i = 0; i + 1 < pts.size(); i += 2)
        w.pts.push_back(QPointF(pts.at(i).toDouble(), pts.at(i + 1).toDouble()));
    w.rx = o.value(QStringLiteral("rx")).toDouble();
    w.ry = o.value(QStringLiteral("ry")).toDouble();
    w.rz = o.value(QStringLiteral("rz")).toDouble();
    w.distance = o.value(QStringLiteral("distance")).toDouble(3.0);
    w.preset = o.value(QStringLiteral("preset")).toString();
    return w;
}

QJsonObject nodeJson(const Node &n);

QJsonArray nodesJson(const QVector<Node> &nodes)
{
    QJsonArray a;
    for (const Node &n : nodes)
        a.append(nodeJson(n));
    return a;
}

QJsonObject nodeJson(const Node &n)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), idString(n.id));
    if (!n.name.isEmpty())
        o.insert(QStringLiteral("name"), n.name);
    o.insert(QStringLiteral("type"), nodeTypeName(n.type));
    if (!n.t.isIdentity())
        o.insert(QStringLiteral("t"), transformJson(n.t));
    // Defaults are omitted on write and restored on read.
    if (!n.visible)
        o.insert(QStringLiteral("visible"), false);
    if (n.locked)
        o.insert(QStringLiteral("locked"), true);
    if (!qFuzzyCompare(n.opacity, 1.0))
        o.insert(QStringLiteral("opacity"), n.opacity);
    // §10.3's Blend Mode, written by name rather than by index — the drop-down
    // may grow a mode and must not renumber the sixteen already in files.
    if (n.blendMode != Doc::BlendMode::Normal)
        o.insert(QStringLiteral("blendMode"), Doc::blendModeName(n.blendMode));
    // §7.15's bitmap transparency, omitted when there is no mask — the *same*
    // `bitmapJson` a bitmap fill and a photo brush write, because it is the
    // same type referencing the same store (FORMATS §13.18). The ramp half of
    // the Transparency panel is not here and must not be: it is a gradient
    // whose stops carry alpha and it goes out with the fill (§13.2).
    if (n.masked())
        o.insert(QStringLiteral("transparency"), bitmapJson(n.transparency));

    switch (n.type) {
    case NodeType::Rect:
        o.insert(QStringLiteral("w"), n.w);
        o.insert(QStringLiteral("h"), n.h);
        if (n.rx > 0)
            o.insert(QStringLiteral("rx"), n.rx);
        o.insert(QStringLiteral("fill"), paintJson(n.fill));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    case NodeType::Ellipse:
        o.insert(QStringLiteral("w"), n.w);
        o.insert(QStringLiteral("h"), n.h);
        o.insert(QStringLiteral("fill"), paintJson(n.fill));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    case NodeType::Line:
        o.insert(QStringLiteral("x1"), n.p1.x());
        o.insert(QStringLiteral("y1"), n.p1.y());
        o.insert(QStringLiteral("x2"), n.p2.x());
        o.insert(QStringLiteral("y2"), n.p2.y());
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    case NodeType::Path: {
        // §H. Written only on a stencil, so an ordinary path is unchanged. The
        // geometry *is* the stencil (FORMATS §28.1) — the card and its
        // openings are already in `commands` — so this is a flag and a label
        // and nothing else.
        if (n.stencil.on) {
            o.insert(QStringLiteral("stencil"),
                     QJsonObject{{QStringLiteral("name"), n.stencil.name}});
        }
        o.insert(QStringLiteral("commands"), cmdsJson(n.cmds));
        o.insert(QStringLiteral("fillRule"),
                 n.evenOdd ? QStringLiteral("evenodd") : QStringLiteral("nonzero"));
        o.insert(QStringLiteral("fill"), paintJson(n.fill));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    }
    case NodeType::Text: {
        o.insert(QStringLiteral("text"), textBodyJson(n.text));
        if (n.text.flow == TextBody::Frame || n.text.flow == TextBody::InShape) {
            // Shape text writes its box as well as its container: it is what
            // the text falls back to when the container has gone.
            o.insert(QStringLiteral("w"), n.w);
            o.insert(QStringLiteral("h"), n.h);
        }
        // Any curve the node carries, not only the one it is riding. A text on
        // a path *is* its baseline, and a text that has been detached from one
        // keeps it — Detach Text from Path takes the text off the curve and
        // does not throw the curve away — so the condition is "has a curve"
        // rather than "is on a curve". Written on the flow alone, a reopened
        // drawing was not the one that had been saved. Every text created the
        // ordinary way has no commands and writes none, as before.
        if (!n.cmds.isEmpty())
            o.insert(QStringLiteral("commands"), cmdsJson(n.cmds));
        // A frame that went on a curve kept its box, and Detach gives it back:
        // write it, or the way out of the curve lasts only until the drawing is
        // saved.
        if (n.text.flow == TextBody::OnPath && textFlowHasBox(n.text.pathFrom)) {
            o.insert(QStringLiteral("w"), n.w);
            o.insert(QStringLiteral("h"), n.h);
        }
        o.insert(QStringLiteral("fill"), paintJson(n.fill));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    }
    case NodeType::Picture:
        o.insert(QStringLiteral("w"), n.w);
        o.insert(QStringLiteral("h"), n.h);
        o.insert(QStringLiteral("picture"), pictureJson(n.pic));
        o.insert(QStringLiteral("fill"), paintJson(n.fill));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    case NodeType::Group:
        o.insert(QStringLiteral("children"), nodesJson(n.children));
        // §H. Only written when the group is a blend, so every ordinary group
        // writes exactly the bytes it did before (FORMATS §27.6).
        if (n.blend.on) {
            QJsonObject b{{QStringLiteral("steps"), n.blend.steps},
                          {QStringLiteral("position"), easingJson(n.blend.position)},
                          {QStringLiteral("attribute"), easingJson(n.blend.attribute)},
                          {QStringLiteral("colour"), Doc::blendSpaceName(n.blend.colour)},
                          {QStringLiteral("line"), n.blend.line}};
            if (!n.blend.path.isEmpty())
                b.insert(QStringLiteral("path"), cmdsJson(n.blend.path));
            o.insert(QStringLiteral("blend"), b);
        }
        // §7.23, on the same terms: only written when the group is a
        // replication, so every ordinary group and every blend writes exactly
        // the bytes it did before (FORMATS §41.5).
        if (n.replicate.on) {
            o.insert(QStringLiteral("replicate"),
                     QJsonObject{{QStringLiteral("columns"), n.replicate.columns},
                                 {QStringLiteral("rows"), n.replicate.rows},
                                 {QStringLiteral("hSpacing"), n.replicate.hSpacing},
                                 {QStringLiteral("vSpacing"), n.replicate.vSpacing},
                                 {QStringLiteral("angle"), n.replicate.angle},
                                 {QStringLiteral("group"), n.replicate.group}});
        }
        break;
    case NodeType::Dimension:
        // The record, and **not** the outline. `commands` is derived from these
        // fields by Measure::refresh, which Editor::reset runs on every file it
        // opens — so writing the path as well would be writing a second,
        // staler copy of the same thing, and a file whose drawing and whose
        // measurement disagreed would be a file with no way to tell which was
        // right (FORMATS §37.4).
        o.insert(QStringLiteral("dimension"), dimensionJson(n.dim));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    case NodeType::Connector:
        o.insert(QStringLiteral("connector"), connectorJson(n.conn));
        o.insert(QStringLiteral("stroke"), strokeJson(n.stroke));
        break;
    }
    if (!n.clip.isEmpty())
        o.insert(QStringLiteral("clip"), cmdsJson(n.clip));
    // §H's warp. Written only when there is one, so every unwarped object in
    // every existing file writes exactly the bytes it did before.
    if (n.warp.kind != Doc::Warp::None)
        o.insert(QStringLiteral("warp"), warpJson(n.warp));
    if (!n.effects.isEmpty())
        o.insert(QStringLiteral("effects"), effectsJson(n.effects));
    if (!n.style.isEmpty())
        o.insert(QStringLiteral("style"), n.style);
    // §I. All optional, so a drawing with no animation in it writes nothing new
    // and an older file reads unchanged (FORMATS §21.8).
    if (!n.tween)
        o.insert(QStringLiteral("tween"), false);
    if (!n.easing.isEmpty()) {
        QJsonObject easings;
        for (auto it = n.easing.cbegin(); it != n.easing.cend(); ++it) {
            easings.insert(it.key(),
                           QJsonObject{{QStringLiteral("preset"), it->preset},
                                       {QStringLiteral("c1"),
                                        QJsonArray{it->c1.x(), it->c1.y()}},
                                       {QStringLiteral("c2"),
                                        QJsonArray{it->c2.x(), it->c2.y()}}});
        }
        o.insert(QStringLiteral("easing"), easings);
    }
    if (!n.actions.isEmpty()) {
        QJsonArray actions;
        for (const Doc::Action &a : n.actions) {
            actions.append(QJsonObject{{QStringLiteral("event"), a.event},
                                       {QStringLiteral("action"), a.action},
                                       {QStringLiteral("parameter"), a.parameter}});
        }
        o.insert(QStringLiteral("actions"), actions);
    }
    // §I's per-object keys. A key writes what a key holds and nothing else:
    // the object's body is on the node above and would be a second, staler
    // copy of it here (FORMATS §21.11).
    if (!n.keys.isEmpty()) {
        QJsonArray keys;
        for (const Doc::ObjectKey &k : n.keys) {
            QJsonObject ko{{QStringLiteral("ms"), k.ms},
                           {QStringLiteral("transform"), transformJson(k.t)},
                           {QStringLiteral("opacity"), k.opacity},
                           {QStringLiteral("fill"), paintJson(k.fill)},
                           {QStringLiteral("stroke"), strokeJson(k.stroke)}};
            if (!qFuzzyIsNull(k.w) || !qFuzzyIsNull(k.h)) {
                ko.insert(QStringLiteral("w"), k.w);
                ko.insert(QStringLiteral("h"), k.h);
            }
            if (!qFuzzyIsNull(k.rx))
                ko.insert(QStringLiteral("rx"), k.rx);
            if (!k.p1.isNull() || !k.p2.isNull()) {
                ko.insert(QStringLiteral("p1"), QJsonArray{k.p1.x(), k.p1.y()});
                ko.insert(QStringLiteral("p2"), QJsonArray{k.p2.x(), k.p2.y()});
            }
            if (!k.cmds.isEmpty())
                ko.insert(QStringLiteral("commands"), cmdsJson(k.cmds));
            if (!k.easing.isEmpty()) {
                QJsonObject easings;
                for (auto it = k.easing.cbegin(); it != k.easing.cend(); ++it)
                    easings.insert(it.key(), easingJson(it.value()));
                ko.insert(QStringLiteral("easing"), easings);
            }
            keys.append(ko);
        }
        o.insert(QStringLiteral("keys"), keys);
    }
    return o;
}

bool nodeFrom(const QJsonObject &o, Node *out, QStringList *warnings);

QVector<Node> nodesFrom(const QJsonArray &a, QStringList *warnings)
{
    QVector<Node> out;
    for (const QJsonValue &v : a) {
        Node n;
        if (nodeFrom(v.toObject(), &n, warnings))
            out.push_back(n);
    }
    return out;
}

bool nodeFrom(const QJsonObject &o, Node *out, QStringList *warnings)
{
    const QString type = o.value(QStringLiteral("type")).toString();
    NodeType t;
    if (!nodeTypeFromName(type, &t)) {
        if (warnings)
            warnings->append(QStringLiteral("dropped a node of unknown type \"%1\"").arg(type));
        return false;
    }

    Node n;
    n.id = idValue(o.value(QStringLiteral("id")).toString());
    n.name = o.value(QStringLiteral("name")).toString();
    n.type = t;
    n.t = transformFrom(o.value(QStringLiteral("t")));
    n.visible = o.value(QStringLiteral("visible")).toBool(true);
    n.locked = o.value(QStringLiteral("locked")).toBool(false);
    n.opacity = o.value(QStringLiteral("opacity")).toDouble(1.0);
    // An unknown mode leaves the node Normal and says so, rather than opening
    // the drawing silently composited a way nobody chose. A file from a later
    // build with a seventeenth mode is the case this is for.
    if (const QString mode = o.value(QStringLiteral("blendMode")).toString(); !mode.isEmpty()) {
        if (!Doc::blendModeFromName(mode, &n.blendMode) && warnings)
            warnings->append(QStringLiteral("an object used the unknown blend mode \"%1\" and "
                                            "opened as Normal")
                                     .arg(mode));
    }
    // §7.15's bitmap transparency. A mask with no asset key is not a mask — the
    // rule a bitmap *fill* already follows one screen up — and it says so
    // rather than opening an object quietly more opaque than it was saved.
    // There is nothing to degrade *to* here, which is why this warns where the
    // fill merely falls back to its colour.
    if (const QJsonValue tr = o.value(QStringLiteral("transparency")); tr.isObject()) {
        const Doc::Bitmap m = bitmapFrom(tr.toObject());
        if (m.asset.isEmpty()) {
            if (warnings) {
                warnings->append(QStringLiteral("an object's bitmap transparency named no "
                                                "pixels (\"%1\") and opened fully opaque")
                                         .arg(m.name));
            }
        } else {
            n.transparency = m;
        }
    }

    switch (t) {
    case NodeType::Rect:
    case NodeType::Ellipse:
        n.w = o.value(QStringLiteral("w")).toDouble();
        n.h = o.value(QStringLiteral("h")).toDouble();
        n.rx = o.value(QStringLiteral("rx")).toDouble();
        n.fill = paintFrom(o.value(QStringLiteral("fill")).toObject(), Paint());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        break;
    case NodeType::Line:
        n.p1 = QPointF(o.value(QStringLiteral("x1")).toDouble(),
                       o.value(QStringLiteral("y1")).toDouble());
        n.p2 = QPointF(o.value(QStringLiteral("x2")).toDouble(),
                       o.value(QStringLiteral("y2")).toDouble());
        n.fill = Paint::none();
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        break;
    case NodeType::Path:
        if (o.contains(QStringLiteral("stencil"))) {
            n.stencil.on = true;
            n.stencil.name = o.value(QStringLiteral("stencil"))
                                     .toObject()
                                     .value(QStringLiteral("name"))
                                     .toString();
        }
        n.cmds = cmdsFrom(o.value(QStringLiteral("commands")).toArray());
        n.evenOdd = o.value(QStringLiteral("fillRule")).toString() != QLatin1String("nonzero");
        n.fill = paintFrom(o.value(QStringLiteral("fill")).toObject(), Paint());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        break;
    case NodeType::Text:
        n.text = textBodyFrom(o.value(QStringLiteral("text")).toObject());
        n.w = o.value(QStringLiteral("w")).toDouble();
        n.h = o.value(QStringLiteral("h")).toDouble();
        n.cmds = cmdsFrom(o.value(QStringLiteral("commands")).toArray());
        n.fill = paintFrom(o.value(QStringLiteral("fill")).toObject(), Paint());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        break;
    case NodeType::Picture:
        n.w = o.value(QStringLiteral("w")).toDouble();
        n.h = o.value(QStringLiteral("h")).toDouble();
        n.pic = pictureFrom(o.value(QStringLiteral("picture")).toObject());
        n.fill = paintFrom(o.value(QStringLiteral("fill")).toObject(), Paint::none());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        break;
    case NodeType::Group:
        n.children = nodesFrom(o.value(QStringLiteral("children")).toArray(), warnings);
        if (o.contains(QStringLiteral("blend"))) {
            const QJsonObject b = o.value(QStringLiteral("blend")).toObject();
            n.blend.on = true;
            n.blend.steps = qBound(1, b.value(QStringLiteral("steps")).toInt(5), 200);
            n.blend.position = easingFrom(b.value(QStringLiteral("position")).toObject());
            n.blend.attribute = easingFrom(b.value(QStringLiteral("attribute")).toObject());
            // An unknown colour type reads as RGB rather than as an error, for
            // the same reason an unknown easing preset reads as Linear: a file
            // from a later build should open.
            Doc::blendSpaceFromName(b.value(QStringLiteral("colour")).toString(),
                                    &n.blend.colour);
            n.blend.line = b.value(QStringLiteral("line")).toBool(true);
            n.blend.path = cmdsFrom(b.value(QStringLiteral("path")).toArray());
            if (n.children.size() != 2 && warnings) {
                warnings->append(QStringLiteral("a blend with %1 object(s) rather than two opened "
                                                "as an ordinary group")
                                         .arg(n.children.size()));
            }
        }
        if (o.contains(QStringLiteral("replicate"))) {
            const QJsonObject r = o.value(QStringLiteral("replicate")).toObject();
            n.replicate.on = true;
            n.replicate.columns = qBound(1, r.value(QStringLiteral("columns")).toInt(1), 200);
            n.replicate.rows = qBound(1, r.value(QStringLiteral("rows")).toInt(1), 200);
            n.replicate.hSpacing = qMax(0.0, r.value(QStringLiteral("hSpacing")).toDouble());
            n.replicate.vSpacing = qMax(0.0, r.value(QStringLiteral("vSpacing")).toDouble());
            n.replicate.angle = qBound(-180.0, r.value(QStringLiteral("angle")).toDouble(), 180.0);
            n.replicate.group = r.value(QStringLiteral("group")).toBool(true);
            if (n.children.size() != 1 && warnings) {
                warnings->append(QStringLiteral("a replication of %1 object(s) rather than one "
                                                "opened as an ordinary group")
                                         .arg(n.children.size()));
            }
        }
        break;
    case NodeType::Dimension:
        n.dim = dimensionFrom(o.value(QStringLiteral("dimension")).toObject());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        n.fill = Paint::solid(n.stroke.paint.colour);
        n.evenOdd = false;
        break;
    case NodeType::Connector:
        n.conn = connectorFrom(o.value(QStringLiteral("connector")).toObject());
        n.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
        n.fill = Paint::solid(n.stroke.paint.colour);
        n.evenOdd = false;
        break;
    }
    n.clip = cmdsFrom(o.value(QStringLiteral("clip")).toArray());
    // §H's warp, on any node type (FORMATS §§29.9–29.11). Read with no check
    // on the type: a group threads its warp down to its children and a
    // picture's pixels go through the mapping with its frame, so there is no
    // longer a type whose warp this reader has to drop. A file written by the
    // build that *did* drop them reads back identically — the field it refused
    // was never written.
    if (o.contains(QStringLiteral("warp")))
        n.warp = warpFrom(o.value(QStringLiteral("warp")).toObject());
    n.effects = effectsFrom(o.value(QStringLiteral("effects")).toArray(), warnings);
    n.style = o.value(QStringLiteral("style")).toString();
    n.tween = o.value(QStringLiteral("tween")).toBool(true);
    const QJsonObject easings = o.value(QStringLiteral("easing")).toObject();
    for (auto it = easings.constBegin(); it != easings.constEnd(); ++it) {
        const QJsonObject eo = it->toObject();
        // The preset carries the control points for every preset but Custom…,
        // so a file written by a build with different curves still eases the
        // way that build meant.
        Doc::Easing e = Doc::Easing::fromPreset(eo.value(QStringLiteral("preset")).toString());
        const QJsonArray c1 = eo.value(QStringLiteral("c1")).toArray();
        const QJsonArray c2 = eo.value(QStringLiteral("c2")).toArray();
        if (c1.size() == 2)
            e.c1 = QPointF(c1.at(0).toDouble(), c1.at(1).toDouble());
        if (c2.size() == 2)
            e.c2 = QPointF(c2.at(0).toDouble(), c2.at(1).toDouble());
        n.easing.insert(it.key(), e);
    }
    for (const QJsonValue &av : o.value(QStringLiteral("actions")).toArray()) {
        const QJsonObject ao = av.toObject();
        Doc::Action a;
        a.event = ao.value(QStringLiteral("event")).toString();
        a.action = ao.value(QStringLiteral("action")).toString();
        a.parameter = ao.value(QStringLiteral("parameter")).toString();
        n.actions.push_back(a);
    }
    for (const QJsonValue &kv : o.value(QStringLiteral("keys")).toArray()) {
        const QJsonObject ko = kv.toObject();
        // The pose a key does not name is the object's own, which is what
        // keyAt() hands back for the attributes a type does not use — so a key
        // starts from the node and takes what the file has.
        Doc::ObjectKey k = n.keyAt(ko.value(QStringLiteral("ms")).toInt());
        if (ko.contains(QStringLiteral("transform")))
            k.t = transformFrom(ko.value(QStringLiteral("transform")));
        k.opacity = ko.value(QStringLiteral("opacity")).toDouble(n.opacity);
        k.w = ko.value(QStringLiteral("w")).toDouble(n.w);
        k.h = ko.value(QStringLiteral("h")).toDouble(n.h);
        k.rx = ko.value(QStringLiteral("rx")).toDouble(n.rx);
        const QJsonArray p1 = ko.value(QStringLiteral("p1")).toArray();
        const QJsonArray p2 = ko.value(QStringLiteral("p2")).toArray();
        if (p1.size() == 2)
            k.p1 = QPointF(p1.at(0).toDouble(), p1.at(1).toDouble());
        if (p2.size() == 2)
            k.p2 = QPointF(p2.at(0).toDouble(), p2.at(1).toDouble());
        if (ko.contains(QStringLiteral("commands")))
            k.cmds = cmdsFrom(ko.value(QStringLiteral("commands")).toArray());
        if (ko.contains(QStringLiteral("fill")))
            k.fill = paintFrom(ko.value(QStringLiteral("fill")).toObject(), n.fill);
        if (ko.contains(QStringLiteral("stroke")))
            k.stroke = strokeFrom(ko.value(QStringLiteral("stroke")).toObject());
        k.easing.clear();
        const QJsonObject keyEasings = ko.value(QStringLiteral("easing")).toObject();
        for (auto it = keyEasings.constBegin(); it != keyEasings.constEnd(); ++it)
            k.easing.insert(it.key(), easingFrom(it->toObject()));
        n.keys.push_back(k);
    }
    *out = n;
    return true;
}

/** A My Styles entry (FORMATS §20). Only the parts the style declares are
 *  written, which is also what the `sets` flags mean on the way back in:
 *  the presence of the key *is* the flag, so the two cannot disagree. */
QJsonObject styleJson(const Style &s)
{
    QJsonObject o;
    o.insert(QStringLiteral("name"), s.name);
    if (!s.subcategory.isEmpty())
        o.insert(QStringLiteral("subcategory"), s.subcategory);
    if (s.setsFill)
        o.insert(QStringLiteral("fill"), paintJson(s.fill));
    if (s.setsStroke)
        o.insert(QStringLiteral("stroke"), strokeJson(s.stroke));
    if (s.setsEffects)
        o.insert(QStringLiteral("effects"), effectsJson(s.effects));
    return o;
}

Style styleFrom(const QJsonObject &o, QStringList *warnings)
{
    Style s;
    s.name = o.value(QStringLiteral("name")).toString();
    // The category is not read: a document's styles are My Styles by
    // definition, and a file must not be able to invent a ninth category.
    s.category = QStringLiteral("My Styles");
    s.subcategory = o.value(QStringLiteral("subcategory")).toString(QStringLiteral("Mine"));
    if (o.contains(QStringLiteral("fill"))) {
        s.setsFill = true;
        s.fill = paintFrom(o.value(QStringLiteral("fill")).toObject(), Paint());
    }
    if (o.contains(QStringLiteral("stroke"))) {
        s.setsStroke = true;
        s.stroke = strokeFrom(o.value(QStringLiteral("stroke")).toObject());
    }
    if (o.contains(QStringLiteral("effects"))) {
        s.setsEffects = true;
        s.effects = effectsFrom(o.value(QStringLiteral("effects")).toArray(), warnings);
    }
    return s;
}

QJsonObject documentJson(const Document &d)
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), kSchema);
    o.insert(QStringLiteral("title"), d.title);
    o.insert(QStringLiteral("units"), Geom::unitName(d.units));
    o.insert(QStringLiteral("drawingScale"),
             QJsonObject{{QStringLiteral("enabled"), d.drawingScale.enabled},
                         {QStringLiteral("doc"), d.drawingScale.doc},
                         {QStringLiteral("real"), d.drawingScale.real}});
    o.insert(QStringLiteral("activePage"), d.activePage);
    o.insert(QStringLiteral("grid"),
             QJsonObject{{QStringLiteral("spacing"), d.grid.spacing},
                         {QStringLiteral("divisions"), d.grid.divisions},
                         {QStringLiteral("visible"), d.grid.visible}});
    o.insert(QStringLiteral("snap"),
             QJsonObject{{QStringLiteral("enabled"), d.snap.enabled},
                         {QStringLiteral("toGrid"), d.snap.toGrid},
                         {QStringLiteral("toGuides"), d.snap.toGuides},
                         {QStringLiteral("toObjects"), d.snap.toObjects},
                         {QStringLiteral("toPage"), d.snap.toPage},
                         {QStringLiteral("radius"), d.snap.radius}});
    o.insert(QStringLiteral("guidesVisible"), d.guidesVisible);
    // §4 item 18's overlays. The rect is written whether or not the overlay is
    // shown, because turning one off must not lose the region it was aimed at
    // — that is the whole of what separates `visible` from `rect` (FORMATS
    // §34). A null rect is written as an absent one and read back as null.
    const auto overlayJson = [](const Doc::Overlay &ov) {
        QJsonObject j{{QStringLiteral("visible"), ov.visible}};
        if (!ov.rect.isNull()) {
            j.insert(QStringLiteral("rect"),
                     QJsonArray{ov.rect.x(), ov.rect.y(), ov.rect.width(), ov.rect.height()});
        }
        // g. 166's Export Name, absent when nobody has typed one — so a file
        // written by the build before the field existed and a file whose field
        // is empty are the same file.
        if (!ov.name.isEmpty())
            j.insert(QStringLiteral("name"), ov.name);
        return j;
    };
    o.insert(QStringLiteral("exportOverlay"), overlayJson(d.exportOverlay));
    o.insert(QStringLiteral("printOverlay"), overlayJson(d.printOverlay));
    o.insert(QStringLiteral("nextId"), d.nextId);

    // One writer for both lists: a master page is a Page, so it serialises
    // through exactly the same code (FORMATS §14).
    const auto pageJson = [](const Page &p) {
        QJsonObject po;
        po.insert(QStringLiteral("id"), idString(p.id));
        po.insert(QStringLiteral("name"), p.name);
        po.insert(QStringLiteral("width"), p.width);
        po.insert(QStringLiteral("height"), p.height);
        po.insert(QStringLiteral("margins"),
                  QJsonObject{{QStringLiteral("left"), p.margins.left},
                              {QStringLiteral("top"), p.margins.top},
                              {QStringLiteral("right"), p.margins.right},
                              {QStringLiteral("bottom"), p.margins.bottom}});
        QJsonArray guides;
        for (const Guide &g : p.guides) {
            guides.append(QJsonObject{
                    {QStringLiteral("id"), idString(g.id)},
                    {QStringLiteral("axis"), g.vertical ? QStringLiteral("x") : QStringLiteral("y")},
                    {QStringLiteral("at"), g.at}});
        }
        po.insert(QStringLiteral("guides"), guides);
        po.insert(QStringLiteral("activeLayer"), p.activeLayer);
        if (p.duration != 100)
            po.insert(QStringLiteral("duration"), p.duration);

        QJsonArray layers;
        for (const Layer &l : p.layers) {
            QJsonObject lo;
            lo.insert(QStringLiteral("id"), idString(l.id));
            lo.insert(QStringLiteral("name"), l.name);
            if (!l.visible)
                lo.insert(QStringLiteral("visible"), false);
            if (l.locked)
                lo.insert(QStringLiteral("locked"), true);
            lo.insert(QStringLiteral("children"), nodesJson(l.children));
            layers.append(lo);
        }
        po.insert(QStringLiteral("layers"), layers);
        if (p.master)
            po.insert(QStringLiteral("master"), idString(p.master));
        return po;
    };

    QJsonArray pages;
    for (const Page &p : d.pages)
        pages.append(pageJson(p));
    o.insert(QStringLiteral("pages"), pages);
    if (!d.masters.isEmpty()) {
        QJsonArray masters;
        for (const Page &p : d.masters)
            masters.append(pageJson(p));
        o.insert(QStringLiteral("masters"), masters);
    }
    if (!d.styles.isEmpty()) {
        QJsonArray styles;
        for (const Style &s : d.styles)
            styles.append(styleJson(s));
        o.insert(QStringLiteral("styles"), styles);
    }
    if (!d.stencils.isEmpty()) {
        QJsonArray stencils;
        for (const StencilDef &s : d.stencils) {
            stencils.append(QJsonObject{{QStringLiteral("name"), s.name},
                                        {QStringLiteral("category"), s.category},
                                        {QStringLiteral("commands"), cmdsJson(s.cmds)}});
        }
        o.insert(QStringLiteral("stencils"), stencils);
    }
    // §D's My Brushes. Thirteen numbers and a nib name, which is the whole of
    // what a brush is here (FORMATS §30.1) — so a document carries the brushes
    // it was drawn with rather than a reference to a library the other machine
    // may not have. A brush out of §30.12's editor carries as many of eight
    // more as it is using, each written only when it is not the default.
    if (!d.brushes.isEmpty()) {
        QJsonArray brushes;
        for (const BrushDef &b : d.brushes) {
            QJsonObject bo{{QStringLiteral("name"), b.name},
                           {QStringLiteral("nib"), brushNibName(b.nib)},
                           {QStringLiteral("aspect"), b.aspect},
                           {QStringLiteral("angle"), b.angle},
                           {QStringLiteral("follow"), b.follow},
                           {QStringLiteral("spacing"), b.spacing},
                           {QStringLiteral("scatter"), b.scatter},
                           {QStringLiteral("sizeJitter"), b.sizeJitter},
                           {QStringLiteral("angleJitter"), b.angleJitter},
                           {QStringLiteral("dropout"), b.dropout},
                           {QStringLiteral("taper"), b.taper},
                           {QStringLiteral("wave"), b.wave},
                           {QStringLiteral("wavePitch"), b.wavePitch},
                           {QStringLiteral("bristles"), b.bristles},
                           {QStringLiteral("seed"), b.seed}};
            // §7.16's Photo category — the fourteenth number is an image, and
            // it is the *same* `bitmapJson` a bitmap fill writes, because it is
            // the same question answered once (§13.13, §30.10): the pixels are
            // in `assets` under a content-addressed key and this is the
            // reference to them. A built-in's `asset` is empty and its `name`
            // keys the generator, so one of those costs eleven bytes.
            if (b.isPhoto())
                bo.insert(QStringLiteral("photo"), bitmapJson(b.photo));
            // §30.12's eight editor fields, each written only when it is not
            // the default. A brush made before the editor existed — and a
            // duplicate of a built-in, which is still what the panel's Add
            // makes — therefore writes exactly the bytes it wrote then, and
            // this is a file-format addition nobody who did not use it pays
            // for (§4's rule applied forwards).
            if (!qFuzzyIsNull(b.trimLeft))
                bo.insert(QStringLiteral("trimLeft"), b.trimLeft);
            if (!qFuzzyIsNull(b.trimRight))
                bo.insert(QStringLiteral("trimRight"), b.trimRight);
            if (!qFuzzyIsNull(b.headSplit))
                bo.insert(QStringLiteral("headSplit"), b.headSplit);
            if (!qFuzzyCompare(b.tailSplit, 1.0))
                bo.insert(QStringLiteral("tailSplit"), b.tailSplit);
            if (!qFuzzyIsNull(b.minPressure))
                bo.insert(QStringLiteral("minPressure"), b.minPressure);
            if (!qFuzzyIsNull(b.jitterAlong))
                bo.insert(QStringLiteral("jitterAlong"), b.jitterAlong);
            if (!qFuzzyCompare(b.opacity, 1.0))
                bo.insert(QStringLiteral("opacity"), b.opacity);
            if (b.repeat != BrushRepeat::Stretch)
                bo.insert(QStringLiteral("repeat"), brushRepeatName(b.repeat));
            brushes.append(bo);
        }
        o.insert(QStringLiteral("brushes"), brushes);
    }
    // §G's My Profiles. Load-bearing for the same reason My Brushes is:
    // `Stroke::profile` is a name, so a drawing that arrived without the
    // profile it was drawn with would arrive drawn with an even pen
    // (FORMATS §35.1).
    if (!d.profiles.isEmpty()) {
        QJsonArray profiles;
        for (const PressureDef &p : d.profiles) {
            QJsonArray samples;
            for (qreal v : p.samples)
                samples.append(v);
            profiles.append(QJsonObject{{QStringLiteral("name"), p.name},
                                        {QStringLiteral("samples"), samples},
                                        {QStringLiteral("min"), p.min},
                                        {QStringLiteral("max"), p.max}});
        }
        o.insert(QStringLiteral("profiles"), profiles);
    }
    // The Swatch panel's My Patterns. A convenience rather than load-bearing —
    // a pattern fill carries its own tile — so a file written without this
    // still paints right; it is carried for the same reason My Brushes is.
    if (!d.patterns.isEmpty()) {
        QJsonArray patterns;
        for (const Doc::Pattern &p : d.patterns)
            patterns.append(patternJson(p));
        o.insert(QStringLiteral("patterns"), patterns);
    }
    // The Swatch panel's My Palettes (FORMATS §40). A palette is a list of
    // paints, so this is `paintJson` and nothing new — which is the whole
    // reason Import…/Export… needed no format of their own: a palette library
    // is a drawing that happens to carry only palettes, exactly as a style
    // library is.
    if (!d.palettes.isEmpty()) {
        QJsonArray palettes;
        for (const Doc::Palette &p : d.palettes) {
            QJsonArray paints;
            for (const Paint &paint : p.paints)
                paints.append(paintJson(paint));
            palettes.append(QJsonObject{{QStringLiteral("name"), p.name},
                                        {QStringLiteral("category"), p.category},
                                        {QStringLiteral("paints"), paints}});
        }
        o.insert(QStringLiteral("palettes"), palettes);
    }
    // The pixel half of that list, and this one *is* load-bearing: an entry
    // here is what keeps an asset alive through `collectAssets()`, so a file
    // written without it is a file whose made-from-the-page fills lost their
    // pixels (FORMATS §34.3). The same `bitmapJson` a bitmap fill writes,
    // because it is the same record.
    if (!d.bitmaps.isEmpty()) {
        QJsonArray bitmaps;
        for (const Doc::Bitmap &b : d.bitmaps)
            bitmaps.append(bitmapJson(b));
        o.insert(QStringLiteral("bitmaps"), bitmaps);
    }
    // §C's My Designs. A design is a whole object, so its artwork goes through
    // the same `nodeJson` every object on a page does — which is what makes a
    // design able to hold anything a drawing can, effects and groups included,
    // without a second serialiser to keep in step (FORMATS §36.4).
    if (!d.designs.isEmpty()) {
        QJsonArray designs;
        for (const DesignDef &def : d.designs) {
            designs.append(QJsonObject{{QStringLiteral("name"), def.name},
                                       {QStringLiteral("folder"), def.folder},
                                       {QStringLiteral("category"), def.category},
                                       {QStringLiteral("node"), nodeJson(def.node)}});
        }
        o.insert(QStringLiteral("designs"), designs);
    }

    // §I (FORMATS §21.8). The mode is always written — it is what the window
    // opens into — and the rest only when there is something to say.
    o.insert(QStringLiteral("mode"), modeName(d.mode));
    if (d.anim != Doc::AnimSettings()) {
        o.insert(QStringLiteral("anim"),
                 QJsonObject{{QStringLiteral("loop"), d.anim.loop},
                             {QStringLiteral("onionSkin"), d.anim.onionSkin},
                             {QStringLiteral("onionPrev"), d.anim.onionPrev},
                             {QStringLiteral("onionNext"), d.anim.onionNext},
                             {QStringLiteral("defaultDuration"), d.anim.defaultDuration}});
    }
    if (!d.slides.isEmpty()) {
        QJsonArray slides;
        for (const Slide &s : d.slides) {
            slides.append(QJsonObject{
                    {QStringLiteral("id"), idString(s.id)},
                    {QStringLiteral("name"), s.name},
                    {QStringLiteral("page"), idString(s.page)},
                    {QStringLiteral("camera"),
                     QJsonObject{{QStringLiteral("x"), s.camera.x()},
                                 {QStringLiteral("y"), s.camera.y()},
                                 {QStringLiteral("w"), s.camera.width()},
                                 {QStringLiteral("h"), s.camera.height()}}},
                    {QStringLiteral("transition"), s.transition},
                    {QStringLiteral("transitionMs"), s.transitionMs},
                    {QStringLiteral("holdMs"), s.holdMs},
                    {QStringLiteral("reveal"), s.reveal}});
        }
        o.insert(QStringLiteral("slides"), slides);
        o.insert(QStringLiteral("slideRatio"), d.slideRatio);
    }
    return o;
}

} // namespace

QByteArray write(const Document &d, const QVector<int> &selection)
{
    // `schema` is what a reader must understand; `appVersion` is only ever a
    // breadcrumb for a human reading a file that misbehaves — nothing branches
    // on it, so it cannot become a second, informal compatibility rule. It is
    // the build's version string, decade.year+month-increment (VERSIONING.md).
    const QJsonObject meta{
            {QStringLiteral("format"), QStringLiteral("just-a-graphicartist")},
            {QStringLiteral("schema"), kSchema},
            {QStringLiteral("application"), QString::fromUtf8(App::kName)},
            {QStringLiteral("appVersion"), QString::fromLatin1(App::kVersion)},
    };

    QJsonArray sel;
    for (int id : selection)
        sel.append(idString(id));

    // Embedded pictures go in as their own zip entries rather than as base64
    // inside document.json: the JSON stays readable, and an unzip gets the
    // original photographs back as files (FORMATS §16.2). Unreferenced assets
    // are dropped here and only here — an undone delete has to be able to
    // bring its pixels back, so nothing collects during an edit.
    Document saved = d;
    saved.collectAssets();

    QJsonArray index;
    QVector<QPair<QString, QByteArray>> assetEntries;
    for (auto it = saved.assets.cbegin(); it != saved.assets.cend(); ++it) {
        const QString path = QStringLiteral("assets/%1").arg(it.key());
        index.append(QJsonObject{{QStringLiteral("key"), it.key()},
                                 {QStringLiteral("path"), path},
                                 {QStringLiteral("bytes"), it.value().size()}});
        assetEntries.push_back({path, it.value()});
    }

    QVector<QPair<QString, QByteArray>> entries;
    entries.push_back({QStringLiteral("meta.json"),
                       QJsonDocument(meta).toJson(QJsonDocument::Compact)});
    entries.push_back({QStringLiteral("document.json"),
                       QJsonDocument(documentJson(saved)).toJson(QJsonDocument::Compact)});
    entries.push_back({QStringLiteral("selection.json"),
                       QJsonDocument(sel).toJson(QJsonDocument::Compact)});
    entries.push_back({QStringLiteral("assets/index.json"),
                       QJsonDocument(index).toJson(QJsonDocument::Compact)});
    entries += assetEntries;
    return Zip::write(entries);
}

bool read(const QByteArray &bytes, Document *out, QVector<int> *selection, QString *error,
          QStringList *warnings)
{
    QString zipError;
    const QMap<QString, QByteArray> parts = Zip::read(bytes, &zipError);
    if (!zipError.isEmpty()) {
        if (error)
            *error = zipError;
        return false;
    }
    if (!parts.contains(QStringLiteral("document.json"))) {
        if (error)
            *error = QStringLiteral("not a .jai file: document.json is missing");
        return false;
    }

    QJsonParseError pe{};
    const QJsonDocument jd =
            QJsonDocument::fromJson(parts.value(QStringLiteral("document.json")), &pe);
    if (pe.error != QJsonParseError::NoError || !jd.isObject()) {
        if (error)
            *error = QStringLiteral("document.json is not valid JSON: %1").arg(pe.errorString());
        return false;
    }
    const QJsonObject o = jd.object();

    const int schema = o.value(QStringLiteral("schema")).toInt(1);
    if (schema > kSchema) {
        if (error)
            *error = QStringLiteral("this file is schema %1; this build reads up to schema %2")
                             .arg(schema)
                             .arg(kSchema);
        return false;
    }

    Document d;
    d.schema = schema;
    d.title = o.value(QStringLiteral("title")).toString(QStringLiteral("untitled-1"));
    d.units = Geom::unitFromName(o.value(QStringLiteral("units")).toString());
    const QJsonObject ds = o.value(QStringLiteral("drawingScale")).toObject();
    d.drawingScale.doc = ds.value(QStringLiteral("doc")).toDouble(1);
    d.drawingScale.real = ds.value(QStringLiteral("real")).toDouble(1);
    // `enabled` is newer than the ratio it governs. A file written before it
    // existed carries only doc and real, and a file that bothered to say 1:50
    // meant it — so its absence reads as "scaled if the ratio is not 1:1"
    // rather than as false, which would silently unscale those drawings.
    d.drawingScale.enabled = ds.value(QStringLiteral("enabled"))
                                     .toBool(!qFuzzyCompare(d.drawingScale.doc + 1,
                                                            d.drawingScale.real + 1));
    d.activePage = o.value(QStringLiteral("activePage")).toInt(0);
    const QJsonObject g = o.value(QStringLiteral("grid")).toObject();
    d.grid.spacing = g.value(QStringLiteral("spacing")).toDouble(18.898);
    d.grid.divisions = g.value(QStringLiteral("divisions")).toInt(5);
    d.grid.visible = g.value(QStringLiteral("visible")).toBool(false);
    const QJsonObject s = o.value(QStringLiteral("snap")).toObject();
    d.snap.enabled = s.value(QStringLiteral("enabled")).toBool(true);
    d.snap.toGrid = s.value(QStringLiteral("toGrid")).toBool(true);
    d.snap.toGuides = s.value(QStringLiteral("toGuides")).toBool(true);
    d.snap.toObjects = s.value(QStringLiteral("toObjects")).toBool(true);
    d.snap.toPage = s.value(QStringLiteral("toPage")).toBool(true);
    d.snap.radius = s.value(QStringLiteral("radius")).toDouble(7);
    d.guidesVisible = o.value(QStringLiteral("guidesVisible")).toBool(true);
    const auto readOverlay = [&o](const char *key) {
        Doc::Overlay ov;
        const QJsonObject j = o.value(QLatin1String(key)).toObject();
        ov.visible = j.value(QStringLiteral("visible")).toBool(false);
        const QJsonArray r = j.value(QStringLiteral("rect")).toArray();
        if (r.size() == 4) {
            ov.rect = QRectF(r.at(0).toDouble(), r.at(1).toDouble(), r.at(2).toDouble(),
                             r.at(3).toDouble());
        }
        ov.name = j.value(QStringLiteral("name")).toString();
        return ov;
    };
    d.exportOverlay = readOverlay("exportOverlay");
    d.printOverlay = readOverlay("printOverlay");
    d.nextId = o.value(QStringLiteral("nextId")).toInt(1);

    // Assets come from the zip entries themselves, not from assets/index.json.
    // The index is a convenience for anything reading the archive by hand; the
    // entries are the truth, so a file whose index is stale still opens with
    // its pictures.
    for (auto it = parts.cbegin(); it != parts.cend(); ++it) {
        static const QString prefix = QStringLiteral("assets/");
        if (!it.key().startsWith(prefix) || it.key() == QStringLiteral("assets/index.json"))
            continue;
        d.assets.insert(it.key().mid(prefix.size()), it.value());
    }

    const auto pageFrom = [&warnings](const QJsonObject &po) {
        Page p;
        p.id = idValue(po.value(QStringLiteral("id")).toString());
        p.name = po.value(QStringLiteral("name")).toString(QStringLiteral("Page 1"));
        p.width = po.value(QStringLiteral("width")).toDouble(793.701);
        p.height = po.value(QStringLiteral("height")).toDouble(1122.52);
        const QJsonObject m = po.value(QStringLiteral("margins")).toObject();
        p.margins.left = m.value(QStringLiteral("left")).toDouble(37.8);
        p.margins.top = m.value(QStringLiteral("top")).toDouble(37.8);
        p.margins.right = m.value(QStringLiteral("right")).toDouble(37.8);
        p.margins.bottom = m.value(QStringLiteral("bottom")).toDouble(37.8);
        for (const QJsonValue &gv : po.value(QStringLiteral("guides")).toArray()) {
            const QJsonObject go = gv.toObject();
            Guide guide;
            guide.id = idValue(go.value(QStringLiteral("id")).toString());
            guide.vertical = go.value(QStringLiteral("axis")).toString() != QLatin1String("y");
            guide.at = go.value(QStringLiteral("at")).toDouble();
            p.guides.push_back(guide);
        }
        p.activeLayer = po.value(QStringLiteral("activeLayer")).toInt(0);
        p.duration = qBound(10, po.value(QStringLiteral("duration")).toInt(100), 60000);
        for (const QJsonValue &lv : po.value(QStringLiteral("layers")).toArray()) {
            const QJsonObject lo = lv.toObject();
            Layer l;
            l.id = idValue(lo.value(QStringLiteral("id")).toString());
            l.name = lo.value(QStringLiteral("name")).toString();
            l.visible = lo.value(QStringLiteral("visible")).toBool(true);
            l.locked = lo.value(QStringLiteral("locked")).toBool(false);
            l.children = nodesFrom(lo.value(QStringLiteral("children")).toArray(), warnings);
            p.layers.push_back(l);
        }
        if (p.layers.isEmpty()) {
            Layer l;
            l.name = QStringLiteral("Layer 1");
            p.layers.push_back(l);
        }
        p.master = idValue(po.value(QStringLiteral("master")).toString());
        return p;
    };

    for (const QJsonValue &pv : o.value(QStringLiteral("pages")).toArray())
        d.pages.push_back(pageFrom(pv.toObject()));
    for (const QJsonValue &pv : o.value(QStringLiteral("masters")).toArray())
        d.masters.push_back(pageFrom(pv.toObject()));
    // §I. Every field is optional, so a file written before §I opens in
    // Drawing mode with no slides — which is exactly what it was.
    Doc::modeFromName(o.value(QStringLiteral("mode")).toString(), &d.mode);
    if (o.contains(QStringLiteral("anim"))) {
        const QJsonObject ao = o.value(QStringLiteral("anim")).toObject();
        d.anim.loop = ao.value(QStringLiteral("loop")).toBool(true);
        d.anim.onionSkin = ao.value(QStringLiteral("onionSkin")).toBool(false);
        d.anim.onionPrev = qBound(0, ao.value(QStringLiteral("onionPrev")).toInt(1), 10);
        d.anim.onionNext = qBound(0, ao.value(QStringLiteral("onionNext")).toInt(0), 10);
        d.anim.defaultDuration =
                qBound(10, ao.value(QStringLiteral("defaultDuration")).toInt(100), 60000);
    }
    for (const QJsonValue &sv : o.value(QStringLiteral("slides")).toArray()) {
        const QJsonObject so = sv.toObject();
        Slide slide;
        slide.id = idValue(so.value(QStringLiteral("id")).toString());
        slide.name = so.value(QStringLiteral("name")).toString();
        slide.page = idValue(so.value(QStringLiteral("page")).toString());
        const QJsonObject c = so.value(QStringLiteral("camera")).toObject();
        slide.camera = QRectF(c.value(QStringLiteral("x")).toDouble(),
                              c.value(QStringLiteral("y")).toDouble(),
                              c.value(QStringLiteral("w")).toDouble(),
                              c.value(QStringLiteral("h")).toDouble());
        slide.transition = so.value(QStringLiteral("transition"))
                                   .toString(QStringLiteral("Pan + Zoom"));
        slide.transitionMs = qBound(0, so.value(QStringLiteral("transitionMs")).toInt(1000), 10000);
        slide.holdMs = qBound(0, so.value(QStringLiteral("holdMs")).toInt(2000), 60000);
        slide.reveal = so.value(QStringLiteral("reveal")).toString(QStringLiteral("All at once"));
        d.slides.push_back(slide);
    }
    d.slideRatio = o.value(QStringLiteral("slideRatio")).toString(QStringLiteral("16:9"));
    for (const QJsonValue &sv : o.value(QStringLiteral("styles")).toArray()) {
        const Style s = styleFrom(sv.toObject(), warnings);
        if (!s.name.isEmpty())
            d.styles.push_back(s);
    }
    for (const QJsonValue &sv : o.value(QStringLiteral("stencils")).toArray()) {
        const QJsonObject so = sv.toObject();
        StencilDef def;
        def.name = so.value(QStringLiteral("name")).toString();
        def.category = so.value(QStringLiteral("category"))
                               .toString(QStringLiteral("My Stencils"));
        def.cmds = cmdsFrom(so.value(QStringLiteral("commands")).toArray());
        if (!def.name.isEmpty() && !def.cmds.isEmpty())
            d.stencils.push_back(def);
    }
    for (const QJsonValue &bv : o.value(QStringLiteral("brushes")).toArray()) {
        const QJsonObject bo = bv.toObject();
        BrushDef b;
        b.name = bo.value(QStringLiteral("name")).toString();
        if (b.name.isEmpty())
            continue;
        b.category = QStringLiteral("My Brushes");
        // A nib this build does not know reads as Round rather than refusing
        // the file (§4), and the rest default to the plain pen's own rhythm.
        brushNibFromName(bo.value(QStringLiteral("nib")).toString(), &b.nib);
        b.aspect = bo.value(QStringLiteral("aspect")).toDouble(1.0);
        b.angle = bo.value(QStringLiteral("angle")).toDouble(0.0);
        b.follow = bo.value(QStringLiteral("follow")).toBool(true);
        b.spacing = bo.value(QStringLiteral("spacing")).toDouble(0.12);
        b.scatter = bo.value(QStringLiteral("scatter")).toDouble(0.0);
        b.sizeJitter = bo.value(QStringLiteral("sizeJitter")).toDouble(0.0);
        b.angleJitter = bo.value(QStringLiteral("angleJitter")).toDouble(0.0);
        b.dropout = bo.value(QStringLiteral("dropout")).toDouble(0.0);
        b.taper = bo.value(QStringLiteral("taper")).toDouble(0.0);
        b.wave = bo.value(QStringLiteral("wave")).toDouble(0.0);
        b.wavePitch = bo.value(QStringLiteral("wavePitch")).toDouble(4.0);
        b.bristles = bo.value(QStringLiteral("bristles")).toInt(1);
        b.seed = bo.value(QStringLiteral("seed")).toInt(1);
        if (bo.contains(QStringLiteral("photo")))
            b.photo = bitmapFrom(bo.value(QStringLiteral("photo")).toObject());
        // §30.12's editor fields. Bounded on the way in rather than trusted,
        // like every other number in this reader: a trim of 2 would be a brush
        // with no artwork left in it, and a file is not a promise.
        b.trimLeft = qBound(0.0, bo.value(QStringLiteral("trimLeft")).toDouble(0.0), 0.45);
        b.trimRight = qBound(0.0, bo.value(QStringLiteral("trimRight")).toDouble(0.0), 0.45);
        b.headSplit = qBound(0.0, bo.value(QStringLiteral("headSplit")).toDouble(0.0), 1.0);
        b.tailSplit = qBound(b.headSplit,
                             bo.value(QStringLiteral("tailSplit")).toDouble(1.0), 1.0);
        b.minPressure = qBound(0.0, bo.value(QStringLiteral("minPressure")).toDouble(0.0), 1.0);
        b.jitterAlong = qBound(0.0, bo.value(QStringLiteral("jitterAlong")).toDouble(0.0), 4.0);
        b.opacity = qBound(0.0, bo.value(QStringLiteral("opacity")).toDouble(1.0), 1.0);
        // A mapping this build does not know reads as Stretch, which is the
        // same answer §4 gives an unknown nib: the file opens.
        brushRepeatFromName(bo.value(QStringLiteral("repeat")).toString(), &b.repeat);
        d.brushes.push_back(b);
    }
    for (const QJsonValue &pv : o.value(QStringLiteral("profiles")).toArray()) {
        const QJsonObject po = pv.toObject();
        PressureDef p;
        p.name = po.value(QStringLiteral("name")).toString();
        for (const QJsonValue &sv : po.value(QStringLiteral("samples")).toArray())
            p.samples.push_back(qBound(0.0, sv.toDouble(), 1.0));
        p.min = qBound(0.0, po.value(QStringLiteral("min")).toDouble(0.0), 1.0);
        p.max = qBound(0.0, po.value(QStringLiteral("max")).toDouble(1.0), 1.0);
        // Under two samples is not a curve, so it is dropped rather than
        // read as a flat one nobody asked for (§4).
        if (!p.name.isEmpty() && p.samples.size() >= 2)
            d.profiles.push_back(p);
    }
    for (const QJsonValue &pv : o.value(QStringLiteral("patterns")).toArray()) {
        Doc::Pattern p = patternFrom(pv.toObject());
        if (p.name.isEmpty() || p.elements.isEmpty())
            continue;
        p.category = QStringLiteral("My Patterns");
        d.patterns.push_back(p);
    }
    for (const QJsonValue &pv : o.value(QStringLiteral("palettes")).toArray()) {
        const QJsonObject po = pv.toObject();
        Doc::Palette p;
        p.name = po.value(QStringLiteral("name")).toString();
        if (p.name.isEmpty())
            continue;
        p.category = po.value(QStringLiteral("category")).toString(QStringLiteral("Mine"));
        for (const QJsonValue &sv : po.value(QStringLiteral("paints")).toArray())
            p.paints.push_back(paintFrom(sv.toObject(), Paint()));
        // An empty palette is kept rather than dropped: New Palette makes one,
        // and a reader that threw it away would quietly undo the command on the
        // first round trip.
        d.palettes.push_back(p);
    }
    for (const QJsonValue &bv : o.value(QStringLiteral("bitmaps")).toArray()) {
        const Doc::Bitmap b = bitmapFrom(bv.toObject());
        // An entry with no asset is a library row pointing at nothing: it
        // would show as an empty cell and paint as the fallback grey, which is
        // worse than not being in the gallery at all.
        if (b.name.isEmpty() || b.asset.isEmpty())
            continue;
        d.bitmaps.push_back(b);
    }
    for (const QJsonValue &dv : o.value(QStringLiteral("designs")).toArray()) {
        const QJsonObject dobj = dv.toObject();
        DesignDef def;
        def.name = dobj.value(QStringLiteral("name")).toString();
        if (def.name.isEmpty())
            continue;
        // The folder is forced rather than read: a design in a file is one of
        // *yours*, and one claiming to be in Clipart would sit beside the
        // built-ins answering to a name they own (FORMATS §36.3).
        def.folder = Gallery::myFolder();
        def.category = dobj.value(QStringLiteral("category"))
                               .toString(QStringLiteral("Untitled"));
        if (!nodeFrom(dobj.value(QStringLiteral("node")).toObject(), &def.node, warnings))
            continue;
        d.designs.push_back(def);
    }
    if (d.pages.isEmpty())
        d = Document::blank();
    // A master id that does not resolve is dropped rather than left dangling:
    // §4's rule is that a file we half understand still opens.
    for (Page &p : d.pages) {
        if (p.master && !d.masterById(p.master)) {
            if (warnings)
                warnings->append(QStringLiteral("page \"%1\" references an unknown master")
                                         .arg(p.name));
            p.master = 0;
        }
    }

    // The text chains are rebuilt from `next` rather than trusted: `prev` is
    // derived state (FORMATS §15.1), so a file whose two directions disagree
    // loads as whatever `next` says and nothing dangles.
    {
        const QVector<int> ids = allIds(d);
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->type != NodeType::Text)
                continue;
            n->text.prev = 0;
        }
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->type != NodeType::Text || !n->text.next)
                continue;
            Node *nx = find(d, n->text.next);
            if (!nx || nx->type != NodeType::Text || nx->text.prev || nx->id == n->id) {
                if (warnings)
                    warnings->append(
                            QStringLiteral("dropped a text frame link that does not resolve"));
                n->text.next = 0;
                continue;
            }
            nx->text.prev = n->id;
        }

        // A shape-text container that does not resolve is dropped rather than
        // left dangling. The text does not disappear with it: a shape-text
        // node with no container lays out in its own w × h (FORMATS §15.8).
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->type != NodeType::Text || !n->text.shape)
                continue;
            const Node *s = find(d, n->text.shape);
            if (s && s->id != n->id && s->type != NodeType::Text
                && s->type != NodeType::Group)
                continue;
            if (warnings)
                warnings->append(
                        QStringLiteral("dropped a shape-text container that does not resolve"));
            n->text.shape = 0;
        }
    }

    // Whatever the file claimed, nextId continues past every id in it.
    reseedNextId(&d);

    // §B's derived geometry, built here because this is where a document enters
    // the application from a file and the file deliberately does not carry it
    // (FORMATS §37.4). Last, after the ids are reseeded and after the
    // shape-text pass above has dropped what does not resolve, because a
    // dimension pinned to an object this reader has just discarded has to see
    // the document it is actually going to be part of.
    //
    // `Editor::reset` refreshes as well and that is not redundant: a document
    // built in code — a template, `Document::blank`, a drop out of the gallery
    // — never passes through this reader at all.
    Measure::refresh(&d);

    if (selection) {
        selection->clear();
        if (parts.contains(QStringLiteral("selection.json"))) {
            const QJsonDocument sd =
                    QJsonDocument::fromJson(parts.value(QStringLiteral("selection.json")));
            for (const QJsonValue &v : sd.array()) {
                const int id = idValue(v.toString());
                if (find(d, id))
                    selection->push_back(id);
            }
        }
    }

    *out = d;
    if (error)
        error->clear();
    return true;
}

bool save(const QString &path, const Document &d, const QVector<int> &selection, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const QByteArray bytes = write(d, selection);
    if (f.write(bytes) != bytes.size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    if (error)
        error->clear();
    return true;
}

bool load(const QString &path, Document *out, QVector<int> *selection, QString *error,
          QStringList *warnings)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return read(f.readAll(), out, selection, error, warnings);
}

} // namespace Jai
