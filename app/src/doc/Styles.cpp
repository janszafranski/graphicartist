#include "Styles.h"

#include <functional>

namespace Styles {

namespace {

using Doc::Paint;
using Doc::Style;
using Fx::Effect;
using Fx::Kind;

Effect fx(Kind k, const QColor &colour, const QVector<QPair<QString, qreal>> &params)
{
    Effect e = Effect::make(k);
    if (colour.isValid())
        e.colour = colour;
    for (const auto &p : params)
        e.set(p.first, p.second);
    return e;
}

Style effectStyle(const QString &category, const QString &sub, const QString &name,
                  const QVector<Effect> &stack)
{
    Style s;
    s.category = category;
    s.subcategory = sub;
    s.name = name;
    s.setsEffects = true;
    s.effects = stack;
    return s;
}

QVector<Style> build()
{
    QVector<Style> v;
    const QColor black(0, 0, 0);
    const QColor white(255, 255, 255);

    // ------------------------------------------------------------ shadows ---
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Drop"),
                     QStringLiteral("Soft Drop"),
                     {fx(Kind::DropShadow, QColor(0, 0, 0, 128),
                         {{QStringLiteral("blur"), 8}, {QStringLiteral("distance"), 5}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Drop"),
                     QStringLiteral("Hard Drop"),
                     {fx(Kind::DropShadow, QColor(0, 0, 0, 180),
                         {{QStringLiteral("blur"), 1}, {QStringLiteral("distance"), 4}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Drop"),
                     QStringLiteral("Long Drop"),
                     {fx(Kind::DropShadow, QColor(0, 0, 0, 100),
                         {{QStringLiteral("blur"), 14},
                          {QStringLiteral("distance"), 22},
                          {QStringLiteral("angle"), 250}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Drop"),
                     QStringLiteral("Contoured Drop"),
                     {fx(Kind::DropShadow, QColor(0, 0, 0, 150),
                         {{QStringLiteral("blur"), 10},
                          {QStringLiteral("distance"), 6},
                          {QStringLiteral("contour"), 70},
                          {QStringLiteral("intensity"), 40}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Inner"),
                     QStringLiteral("Inset"),
                     {fx(Kind::InnerShadow, QColor(0, 0, 0, 160),
                         {{QStringLiteral("blur"), 6}, {QStringLiteral("distance"), 4}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Inner"),
                     QStringLiteral("Deep Inset"),
                     {fx(Kind::InnerShadow, QColor(0, 0, 0, 200),
                         {{QStringLiteral("blur"), 12}, {QStringLiteral("distance"), 9}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Ground"),
                     QStringLiteral("Reflected"),
                     {fx(Kind::Reflection, QColor(),
                         {{QStringLiteral("opacity"), 40}, {QStringLiteral("length"), 55}})});
    v << effectStyle(QStringLiteral("Shadows"), QStringLiteral("Ground"),
                     QStringLiteral("Rippled Reflection"),
                     {fx(Kind::Reflection, QColor(),
                         {{QStringLiteral("opacity"), 45},
                          {QStringLiteral("length"), 70},
                          {QStringLiteral("ripple"), 3}})});

    // ------------------------------------------------------------- bevels ---
    for (const auto &p : QVector<QPair<QString, int>>{{QStringLiteral("Round"), 0},
                                                      {QStringLiteral("Linear"), 1},
                                                      {QStringLiteral("Concave"), 2},
                                                      {QStringLiteral("Two Step"), 3},
                                                      {QStringLiteral("Ridge"), 4}}) {
        v << effectStyle(QStringLiteral("Bevels"), QStringLiteral("Profile"), p.first,
                         {fx(Kind::Bevel, QColor(),
                             {{QStringLiteral("depth"), 7},
                              {QStringLiteral("profile"), p.second},
                              {QStringLiteral("strength"), 75}})});
    }
    v << effectStyle(QStringLiteral("Bevels"), QStringLiteral("Emboss"),
                     QStringLiteral("Emboss"),
                     {fx(Kind::Emboss, QColor(), {{QStringLiteral("depth"), 5}})});
    v << effectStyle(QStringLiteral("Bevels"), QStringLiteral("Emboss"),
                     QStringLiteral("Pillow Emboss"),
                     {fx(Kind::Emboss, QColor(),
                         {{QStringLiteral("depth"), 9}, {QStringLiteral("flatten"), 40}}),
                      fx(Kind::InnerShadow, QColor(0, 0, 0, 90),
                         {{QStringLiteral("blur"), 5}, {QStringLiteral("distance"), 2}})});

    // -------------------------------------------------------------- blurs ---
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Gaussian"),
                     QStringLiteral("Slight Blur"),
                     {fx(Kind::Blur, QColor(), {{QStringLiteral("radius"), 2}})});
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Gaussian"),
                     QStringLiteral("Soft Blur"),
                     {fx(Kind::Blur, QColor(), {{QStringLiteral("radius"), 6}})});
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Gaussian"),
                     QStringLiteral("Heavy Blur"),
                     {fx(Kind::Blur, QColor(), {{QStringLiteral("radius"), 16}})});
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Motion"),
                     QStringLiteral("Motion Trail"),
                     {fx(Kind::Trail, QColor(),
                         {{QStringLiteral("copies"), 8},
                          {QStringLiteral("distance"), 5},
                          {QStringLiteral("blur"), 3}})});
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Feather"),
                     QStringLiteral("Feathered Edge"),
                     {fx(Kind::Feather, QColor(), {{QStringLiteral("size"), 8}})});
    v << effectStyle(QStringLiteral("Blurs"), QStringLiteral("Feather"),
                     QStringLiteral("Fade Out"),
                     {fx(Kind::Feather, QColor(),
                         {{QStringLiteral("size"), 30}, {QStringLiteral("gradient"), 100}})});

    // -------------------------------------------------------------- edges ---
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Outline"),
                     QStringLiteral("Thin Outline"),
                     {fx(Kind::Outline, QColor(0x1b, 0x20, 0x26),
                         {{QStringLiteral("width"), 2}})});
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Outline"),
                     QStringLiteral("Bold Outline"),
                     {fx(Kind::Outline, QColor(0x1b, 0x20, 0x26),
                         {{QStringLiteral("width"), 6}})});
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Outline"),
                     QStringLiteral("Sticker"),
                     {fx(Kind::Outline, white, {{QStringLiteral("width"), 7}}),
                      fx(Kind::DropShadow, QColor(0, 0, 0, 120),
                         {{QStringLiteral("blur"), 5}, {QStringLiteral("distance"), 3}})});
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Glow"),
                     QStringLiteral("Warm Glow"),
                     {fx(Kind::OuterGlow, QColor(0xff, 0xd2, 0x4d),
                         {{QStringLiteral("radius"), 10}})});
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Glow"),
                     QStringLiteral("Cool Glow"),
                     {fx(Kind::OuterGlow, QColor(0x5e, 0xc8, 0xff),
                         {{QStringLiteral("radius"), 12},
                          {QStringLiteral("intensity"), 70}})});
    v << effectStyle(QStringLiteral("Edges"), QStringLiteral("Glow"),
                     QStringLiteral("Inner Light"),
                     {fx(Kind::InnerGlow, white, {{QStringLiteral("radius"), 8}})});

    // -------------------------------------------------- instant effects ----
    // Compound styles: these are the ones that set a fill as well, which is
    // what makes them "instant" rather than an adjustment.
    {
        Style s = effectStyle(QStringLiteral("Instant Effects"), QStringLiteral("Buttons"),
                              QStringLiteral("Glass Button"),
                              {fx(Kind::Bevel, QColor(),
                                  {{QStringLiteral("depth"), 6},
                                   {QStringLiteral("strength"), 90}}),
                               fx(Kind::InnerGlow, white, {{QStringLiteral("radius"), 10}}),
                               fx(Kind::DropShadow, QColor(0, 0, 0, 110),
                                  {{QStringLiteral("blur"), 7},
                                   {QStringLiteral("distance"), 4}})});
        s.setsFill = true;
        s.fill = Paint::gradient(Paint::Linear, QColor(0x8f, 0xd3, 0xff), QColor(0x2a, 0x7a, 0xc4));
        v << s;
    }
    {
        Style s = effectStyle(QStringLiteral("Instant Effects"), QStringLiteral("Buttons"),
                              QStringLiteral("Matte Chip"),
                              {fx(Kind::Emboss, QColor(), {{QStringLiteral("depth"), 3},
                                                           {QStringLiteral("flatten"), 0}}),
                               fx(Kind::DropShadow, QColor(0, 0, 0, 90),
                                  {{QStringLiteral("blur"), 3},
                                   {QStringLiteral("distance"), 2}})});
        s.setsFill = true;
        s.fill = Paint::solid(QColor(0x4a, 0x51, 0x5c));
        v << s;
    }
    {
        Style s = effectStyle(QStringLiteral("Instant Effects"), QStringLiteral("Metal"),
                              QStringLiteral("Brushed Steel"),
                              {fx(Kind::ThreeD, white,
                                  {{QStringLiteral("depth"), 6},
                                   {QStringLiteral("gloss"), 80},
                                   {QStringLiteral("texture"), 35},
                                   {QStringLiteral("grain"), 3}})});
        s.setsFill = true;
        s.fill = Paint::gradient(Paint::Linear, QColor(0xe6, 0xe9, 0xee), QColor(0x8a, 0x91, 0x9b));
        v << s;
    }
    {
        Style s = effectStyle(QStringLiteral("Instant Effects"), QStringLiteral("Metal"),
                              QStringLiteral("Polished Gold"),
                              {fx(Kind::ThreeD, QColor(0xff, 0xf2, 0xc0),
                                  {{QStringLiteral("depth"), 8},
                                   {QStringLiteral("gloss"), 95},
                                   {QStringLiteral("profile"), 0}})});
        s.setsFill = true;
        s.fill = Paint::gradient(Paint::Linear, QColor(0xff, 0xe2, 0x8a), QColor(0xa8, 0x76, 0x12));
        v << s;
    }
    {
        Style s = effectStyle(QStringLiteral("Instant Effects"), QStringLiteral("Paper"),
                              QStringLiteral("Cut Paper"),
                              {fx(Kind::DropShadow, QColor(0, 0, 0, 90),
                                  {{QStringLiteral("blur"), 4},
                                   {QStringLiteral("distance"), 3},
                                   {QStringLiteral("angle"), 300}})});
        s.setsFill = true;
        s.fill = Paint::solid(QColor(0xfa, 0xf7, 0xf0));
        s.setsStroke = true;
        s.stroke.paint = Paint::none();
        v << s;
    }

    // ----------------------------------------------------------- textures ---
    for (const auto &t : QVector<QPair<QString, qreal>>{{QStringLiteral("Fine Grain"), 3},
                                                        {QStringLiteral("Coarse Grain"), 10},
                                                        {QStringLiteral("Hammered"), 20}}) {
        v << effectStyle(QStringLiteral("Textures"), QStringLiteral("Noise"), t.first,
                         {fx(Kind::ThreeD, white,
                             {{QStringLiteral("depth"), 5},
                              {QStringLiteral("texture"), 60},
                              {QStringLiteral("grain"), t.second},
                              {QStringLiteral("ambient"), 30}})});
    }
    v << effectStyle(QStringLiteral("Textures"), QStringLiteral("Pattern"),
                     QStringLiteral("Quilted"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 8},
                          {QStringLiteral("pattern"), 70},
                          {QStringLiteral("grain"), 14}})});
    v << effectStyle(QStringLiteral("Textures"), QStringLiteral("Pattern"),
                     QStringLiteral("Dimpled"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 5},
                          {QStringLiteral("pattern"), 45},
                          {QStringLiteral("grain"), 6},
                          {QStringLiteral("gloss"), 60}})});

    // ----------------------------------------------------------------- 3D ---
    v << effectStyle(QStringLiteral("3D"), QStringLiteral("Lighting"),
                     QStringLiteral("Top Light"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 10}, {QStringLiteral("angle"), 90}})});
    v << effectStyle(QStringLiteral("3D"), QStringLiteral("Lighting"),
                     QStringLiteral("Raking Light"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 10},
                          {QStringLiteral("angle"), 200},
                          {QStringLiteral("elevation"), 15},
                          {QStringLiteral("ambient"), 25}})});
    v << effectStyle(QStringLiteral("3D"), QStringLiteral("Relief"),
                     QStringLiteral("Deep Round"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 18}, {QStringLiteral("profile"), 0}})});
    v << effectStyle(QStringLiteral("3D"), QStringLiteral("Relief"),
                     QStringLiteral("Chiselled"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 12},
                          {QStringLiteral("profile"), 1},
                          {QStringLiteral("gloss"), 70}})});
    v << effectStyle(QStringLiteral("3D"), QStringLiteral("Relief"),
                     QStringLiteral("Carved"),
                     {fx(Kind::ThreeD, white,
                         {{QStringLiteral("depth"), 14},
                          {QStringLiteral("profile"), 2},
                          {QStringLiteral("angle"), 315}})});
    {
        Style s = effectStyle(QStringLiteral("3D"), QStringLiteral("Relief"),
                              QStringLiteral("Jelly"),
                              {fx(Kind::ThreeD, white,
                                  {{QStringLiteral("depth"), 16},
                                   {QStringLiteral("profile"), 0},
                                   {QStringLiteral("gloss"), 90},
                                   {QStringLiteral("ambient"), 60}}),
                               fx(Kind::DropShadow, QColor(0, 0, 0, 100),
                                  {{QStringLiteral("blur"), 9},
                                   {QStringLiteral("distance"), 5}})});
        s.setsFill = true;
        s.fill = Paint::solid(QColor(0xe0, 0x4b, 0x6a));
        v << s;
    }
    Q_UNUSED(black);
    return v;
}

const Fx::Effect *firstOf(const Doc::Node &n, Fx::Kind k)
{
    for (const Fx::Effect &e : n.effects) {
        if (e.kind == k)
            return &e;
    }
    return nullptr;
}

void setSingle(Doc::Node &n, Fx::Kind k, bool wanted,
               const std::function<void(Fx::Effect &)> &configure)
{
    for (int i = 0; i < n.effects.size(); ++i) {
        if (n.effects.at(i).kind != k)
            continue;
        if (!wanted) {
            n.effects.remove(i);
            return;
        }
        configure(n.effects[i]);
        return;
    }
    if (!wanted)
        return;
    Fx::Effect e = Fx::Effect::make(k);
    configure(e);
    n.effects.push_back(e);
}

} // namespace

const QVector<Doc::Style> &builtIn()
{
    static const QVector<Doc::Style> all = build();
    return all;
}

QVector<Doc::Style> available(const QVector<Doc::Style> &documentStyles)
{
    QVector<Doc::Style> all = builtIn();
    for (Doc::Style s : documentStyles) {
        // Anything the document carries lands in My Styles whatever it says
        // its category is: the panel's eight categories are ours, and a file
        // must not be able to invent a ninth.
        s.category = QStringLiteral("My Styles");
        all.push_back(s);
    }
    return all;
}

QStringList categories(const QVector<Doc::Style> &all)
{
    QStringList out;
    for (const Doc::Style &s : all) {
        if (!out.contains(s.category))
            out << s.category;
    }
    return out;
}

QStringList subcategories(const QVector<Doc::Style> &all, const QString &category)
{
    QStringList out;
    for (const Doc::Style &s : all) {
        if (s.category == category && !out.contains(s.subcategory))
            out << s.subcategory;
    }
    return out;
}

QVector<Doc::Style> inCategory(const QVector<Doc::Style> &all, const QString &category,
                               const QString &subcategory)
{
    QVector<Doc::Style> out;
    for (const Doc::Style &s : all) {
        if (s.category != category)
            continue;
        if (!subcategory.isEmpty() && s.subcategory != subcategory)
            continue;
        out.push_back(s);
    }
    return out;
}

const Doc::Style *byName(const QVector<Doc::Style> &all, const QString &name)
{
    for (const Doc::Style &s : all) {
        if (s.name == name)
            return &s;
    }
    return nullptr;
}

void applyTo(Doc::Node &n, const Doc::Style &s)
{
    if (s.setsFill)
        n.fill = s.fill;
    if (s.setsStroke)
        n.stroke = s.stroke;
    if (s.setsEffects)
        n.effects = s.effects;
    n.style = s.name;
}

Doc::Style fromNode(const Doc::Node &n, const QString &name)
{
    Doc::Style s;
    s.name = name;
    s.category = QStringLiteral("My Styles");
    s.subcategory = QStringLiteral("Mine");
    s.setsFill = true;
    s.fill = n.fill;
    s.setsStroke = true;
    s.stroke = n.stroke;
    s.setsEffects = true;
    s.effects = n.effects;
    return s;
}

int wearers(const Doc::Document &d, const QString &name)
{
    if (name.isEmpty())
        return 0;
    // Recursive because a group's children each carry their own style label —
    // styling a group styles what is inside it, so the children are where the
    // names end up.
    const std::function<int(const QVector<Doc::Node> &)> count =
            [&](const QVector<Doc::Node> &nodes) {
                int n = 0;
                for (const Doc::Node &node : nodes) {
                    if (node.style == name)
                        ++n;
                    n += count(node.children);
                }
                return n;
            };
    int total = 0;
    for (const QVector<Doc::Page> *list : {&d.pages, &d.masters}) {
        for (const Doc::Page &p : *list) {
            for (const Doc::Layer &l : p.layers)
                total += count(l.children);
        }
    }
    return total;
}

Doc::Node previewNode(const Doc::Style &s, QSizeF size)
{
    // A rounded rectangle, because it has to show a bevel, an outline, a
    // gradient and a shadow all legibly at 44px — a circle hides a bevel
    // profile and a star is unreadable at that size.
    Doc::Node n;
    n.type = Doc::NodeType::Rect;
    n.w = size.width();
    n.h = size.height();
    n.rx = qMin(size.width(), size.height()) * 0.22;
    n.fill = Doc::Paint::solid(QColor(0x7d, 0x8a, 0x99));
    n.stroke.paint = Doc::Paint::none();
    applyTo(n, s);
    return n;
}

void setBevelAmount(Doc::Node &n, qreal amount)
{
    const qreal a = qBound(0.0, amount, 100.0);
    setSingle(n, Fx::Kind::Bevel, a > 0, [a](Fx::Effect &e) {
        e.set(QStringLiteral("strength"), a);
        // The slider is one number, so depth tracks it: a 10% bevel with a 6px
        // depth looks like a mistake rather than a subtle bevel.
        e.set(QStringLiteral("depth"), 2 + a / 100.0 * 10.0);
    });
}

void setFeatherEdge(Doc::Node &n, qreal pixels)
{
    const qreal px = qBound(0.0, pixels, 100.0);
    setSingle(n, Fx::Kind::Feather, px > 0,
              [px](Fx::Effect &e) { e.set(QStringLiteral("size"), px); });
}

qreal bevelAmount(const Doc::Node &n)
{
    const Fx::Effect *e = firstOf(n, Fx::Kind::Bevel);
    return e ? e->value(QStringLiteral("strength")) : 0.0;
}

qreal featherEdge(const Doc::Node &n)
{
    const Fx::Effect *e = firstOf(n, Fx::Kind::Feather);
    return e ? e->value(QStringLiteral("size")) : 0.0;
}

} // namespace Styles
