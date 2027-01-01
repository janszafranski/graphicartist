#include "Tokens.h"

#include <QFile>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <iterator>

namespace {

QJsonObject g_shared;
QJsonObject g_light;
QJsonObject g_dark;
QJsonObject g_hidpi; // DESIGN-TOKENS §2's `min-resolution: 1.5dppx` scope
Tokens::Theme g_theme = Tokens::Theme::Light;
qreal g_scale = 1.0;
QSet<QString> g_unknown;
QString g_qssTemplate;
QString g_glassTemplate;
QString g_popupsTemplate;
bool g_glass = false;
bool g_glassPopups = false;
struct GlassEntry
{
    QString tint;
    double solidity = 1;
};
QHash<QString, GlassEntry> g_glassLight;
QHash<QString, GlassEntry> g_glassDark;
bool g_havePalette = false;
QPalette g_palette;

// ----------------------------------------------------- "Follow desktop" (§3.9) ---

/** Away from the surface: darker on a light scheme, lighter on a dark one, so
 *  that "a step down" means the same thing in both. The baked sets already
 *  work this way — light's `--accent-press` is darker than `--accent` and
 *  dark's is lighter — and this is that rule with the desktop's colours in it
 *  rather than two hand-picked hexes. */
QColor step(const QColor &c, bool dark, int percent)
{
    return dark ? c.lighter(percent) : c.darker(percent);
}

/** @a a with @a t of @a b mixed into it. The one derivation the palette cannot
 *  give us a role for: an accent-tinted *background* — a selected row, a
 *  hovered button — which is the highlight at a fraction of its strength over
 *  the surface it sits on.
 *
 *  Clamped, because a negative @a t is a real caller rather than a mistake:
 *  `rung()` below is asked for L(-1) and L(-2) by the field lift, and those
 *  extrapolate *past* @a a. Qt 6 does not reject an out-of-range
 *  `fromRgbF` — it quietly builds an `ExtendedRgb` colour instead, and
 *  `QColor::name()` on one of those renders the channel it was handed rather
 *  than the colour a screen can show. The clamp is also what "there is no
 *  headroom this way" looks like from inside: an already-black window asked for
 *  one step away from its ink hands back black, the lift sees no separation,
 *  and it tries the other direction. PAGEdesigner's `Flat.cpp` clamps in the
 *  same place for the same reason. */
QColor mix(const QColor &a, const QColor &b, qreal t)
{
    const auto channel = [t](qreal from, qreal to) {
        return qBound(0.0, from + (to - from) * t, 1.0);
    };
    return QColor::fromRgbF(channel(a.redF(), b.redF()), channel(a.greenF(), b.greenF()),
                            channel(a.blueF(), b.blueF()));
}

/** One tone-step, as a fraction of the way from the window to its text colour.
 *  The same 6% PAGEdesigner's `Flat::ToneStep` uses, and deliberately the same
 *  number: JAN-509's decisions transfer between the two builds as *rungs*, so a
 *  rung has to mean one thing. */
constexpr qreal kToneStep = 0.06;

/** The chrome tone ladder: @a n steps off the desktop's @a window, toward its
 *  @a ink. L0 is the window's own field; the rungs climb away from it.
 *
 *  Toward the ink rather than "darker", because the two are the same direction
 *  only on a light scheme. On Jan's — dark, matugen off the wallpaper — a step
 *  toward the ink is a step lighter, which is what makes one ladder answer for
 *  both polarities. PAGEdesigner's `Flat::step(window, n, ink)` is this
 *  function and the rungs below are the rungs it settled on in JAN-509:
 *
 *   L0  the window's own field, and the second of two rows under the canvas;
 *   L1  panels and dock bodies;
 *   L2  **the icon bars**, and every border drawn inside a dock or a tab strip;
 *   L3+ not worn by any chrome surface, and so what `liftedClearOfTheChrome`
 *       below reaches for when a scheme's `Base` is no use (JAN-548).
 *
 *  Before JAN-536 there was no ladder: `--surface-chrome` and `--surface-panel`
 *  both took `QPalette::Window` verbatim, so a bar, the dock under it, a block
 *  heading and the window itself all painted one value — measured `#727272` for
 *  all four on the installed build. A rung is the whole of what tells them
 *  apart, because spec R1 says surfaces are told apart by tone and not by a
 *  drawn line.
 *
 *  The two colours are passed in rather than read off a QPalette here, so that
 *  each row below names `QPalette::Window` in its own body: tools/check-theme.mjs
 *  checks that a row reads the role it claims, and it checks by reading the
 *  text of the row. A helper that hid the role would pass the eye and fail the
 *  guard, which is the right way round. */
QColor rung(const QColor &window, const QColor &ink, int n)
{
    return mix(window, ink, n * kToneStep);
}

/** The rungs the chrome ladder actually occupies: L0, L1 and L2. */
constexpr int kChromeRungs = 2;

/** How far off the ladder the lift below will look. The same four as
 *  PAGEdesigner's `Flat::DeskMaxSteps`: a window at either end of the range
 *  takes two steps to clear a visible gap, and four is the whole ladder and one
 *  more. A scheme that cannot separate inside four steps either way is a scheme
 *  whose ink is the colour of its window. */
constexpr int kLiftMaxSteps = 4;

/** CIE L* of @a c: 0 for black, 100 for white.
 *
 *  A separation between two surfaces is stated in L* and not in sRGB channels,
 *  because sRGB is not linear in lightness and the ends of the range are where
 *  that stops being a detail: 13/255 off black is dL* 3.6 and the same 13/255
 *  off white is dL* 0.5. "`Base` is seven levels off `Window`, that will do"
 *  is therefore a sentence with no fixed meaning, which is half of why
 *  JAN-548's fault could sit in a green suite. */
qreal lstar(const QColor &c)
{
    const auto linear = [](qreal channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    const qreal y = 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF())
            + 0.0722 * linear(c.blueF());
    return y > 0.008856 ? 116.0 * std::cbrt(y) - 16.0 : 903.3 * y;
}

/** How far apart @a a and @a b are in CIE L*. See `lstar`. */
qreal dl(const QColor &a, const QColor &b)
{
    return std::fabs(lstar(a) - lstar(b));
}

/** Where a step across a large flat chrome field stops being visible.
 *  PAGEdesigner's `Flat::ToneMinDL`, and the same number for the same reason as
 *  `kToneStep` is the same 6%: the floor has to mean one thing in both builds.
 *  tst_shell.cpp measures the installed window against its own copy of it. */
constexpr qreal kToneMinDL = 2.0;

/** @a candidate if it is a tone of its own against every chrome rung, and the
 *  nearest rung that is when it is not.
 *
 *  This is JAN-548, and it is PAGEdesigner's JAN-461 decision ported to this
 *  build's ladder. Since JAN-536 no control is outlined at rest, so a field's
 *  *fill* is the whole of what tells a text box from the panel it sits in — and
 *  a colour scheme is free to hand back a `Base` equal to its `Window`. Some do.
 *  When that happens every line edit, combo, spin box, menu, tooltip and flyout
 *  in the window paints within a whisker of the surface behind it, and until
 *  the outlines came off the outline was what hid it.
 *
 *  Against **every** rung and not just the window's, which is the one place this
 *  differs from PAGEdesigner's version. There the chrome is L0 and the panels
 *  L1, so two rungs are the whole ladder a field can sit on; here the bars are
 *  L2 (§3.9, JAN-536's note on L2-and-not-L3), and a spin box sits in a bar as
 *  readily as a line edit sits on a panel. A menu is the same test from the
 *  other side: it opens *over* whichever of the three happens to be under it,
 *  so the set it has to clear is all of them.
 *
 *  One step **away from the ink** first. That is the direction both baked sets
 *  already take — `--surface-field` is `--grey-000` in §3.3 and `--grey-900` in
 *  §3.4, lighter and darker than their own panels respectively — and the other
 *  direction second, for a palette with no headroom that way, which is the same
 *  two-pass shape `Flat::deskColour` uses. Note that away-from-the-ink's first
 *  candidate is L(-1) while toward-the-ink's is L(3): L1 and L2 are chrome
 *  rungs, so they fail their own test by construction. */
QColor liftedClearOfTheChrome(const QPalette &p, const QColor &candidate)
{
    const QColor window = p.color(QPalette::Window);
    const QColor ink = p.color(QPalette::WindowText);

    const auto separates = [&](const QColor &c) {
        for (int n = 0; n <= kChromeRungs; ++n)
            if (dl(c, rung(window, ink, n)) < kToneMinDL)
                return false;
        return true;
    };

    if (separates(candidate))
        return candidate;
    for (const int sign : {-1, 1})
        for (int n = 1; n <= kLiftMaxSteps; ++n)
            if (const QColor lifted = rung(window, ink, sign * n); separates(lifted))
                return lifted;

    // No room in either direction: a scheme whose ink is the colour of its
    // window has no fourth surface to give. Hand the candidate back rather than
    // an arbitrary rung — it is at least the role the desktop nominated — and
    // let tst_shell's ladder case name the palette.
    return candidate;
}

/** One colour token's desktop resolution.
 *
 *  `role` is the QPalette role it borrows, spelled exactly as the §3.9 table
 *  in docs/DESIGN-TOKENS.md spells it: tools/check-theme.mjs reads both and
 *  fails the build when they stop agreeing, because the colours of a C++
 *  application do not show up in a diff.
 *
 *  Where a token needs more than the role itself the resolver derives it from
 *  that role and §3.9's "How" column says how. A token with no honest role —
 *  a state, a guide, the paper — is not in this table at all; §3.10 lists
 *  those and says why each one keeps its own ink. */
struct DesktopColour
{
    const char *token;
    const char *role;
    QColor (*resolve)(const QPalette &, bool dark);
};

const DesktopColour kDesktop[] = {
    // --- surfaces ---------------------------------------------------------
    // The icon bars, the ruler, a block heading, and every border drawn inside
    // a dock or a tab strip — one token, so they cannot drift apart (JAN-509's
    // items 1 and 2 are one edit and not two). L2, the rung JAN-509 settled on
    // after Jan looked at L3 and asked for the bars a rung back.
    //
    // It used to be `QPalette::Window` verbatim, and so did `--surface-panel`
    // below: a bar, the dock under it and the window were one measured
    // `#727272`, which is item 1's fault stated in pixels.
    {"surface-chrome", "Window",
     [](const QPalette &p, bool) {
         return rung(p.color(QPalette::Window), p.color(QPalette::WindowText), 2);
     }},
    // The dock bodies, one rung under the bars. Far enough that the three
    // Studio groups do not read as one scrolling field, which is what the band
    // round each group used to be doing on its own.
    {"surface-panel", "Window",
     [](const QPalette &p, bool) {
         return rung(p.color(QPalette::Window), p.color(QPalette::WindowText), 1);
     }},
    // Base, but only while Base is a tone of its own against the ladder — see
    // `liftedClearOfTheChrome` above for why (JAN-548). The role is unchanged
    // and so is the answer on a scheme that separates; what the lift removes is
    // a scheme's freedom to put a text box in the exact colour of the panel
    // under it.
    {"surface-field", "Base",
     [](const QPalette &p, bool) {
         return liftedClearOfTheChrome(p, p.color(QPalette::Base));
     }},
    // A popup is not a field, but Base is the one surface the desktop puts
    // *on top of* Window. Through the same lift, because a menu over a bar is
    // the fault in its most visible form: a flyout's 1px border was doing the
    // lifting on its own, and a border is the thing spec R1 says a surface is
    // *not* told apart by.
    {"surface-raised", "Base",
     [](const QPalette &p, bool) {
         return liftedClearOfTheChrome(p, p.color(QPalette::Base));
     }},
    // The window's own field, which is L0 exactly rather than a step off it.
    // That is what makes the *second* of the two rows under the canvas "the
    // window tone" in item 6's words: the first row is the status bar on the
    // bars' grey, and two rows in one grey would be one row again.
    {"surface-sunken", "Window",
     [](const QPalette &p, bool) {
         return rung(p.color(QPalette::Window), p.color(QPalette::WindowText), 0);
     }},
    {"surface-hover", "Window",
     [](const QPalette &p, bool) {
         return mix(p.color(QPalette::Window), p.color(QPalette::Highlight), 0.12);
     }},
    {"surface-active", "Window",
     [](const QPalette &p, bool) {
         return mix(p.color(QPalette::Window), p.color(QPalette::Highlight), 0.22);
     }},
    {"accent-wash", "Window",
     [](const QPalette &p, bool) {
         return mix(p.color(QPalette::Window), p.color(QPalette::Highlight), 0.22);
     }},

    // --- the accent -------------------------------------------------------
    {"accent", "Highlight", [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    {"accent-strong", "Highlight",
     [](const QPalette &p, bool dark) { return step(p.color(QPalette::Highlight), dark, 112); }},
    {"accent-hover", "Highlight",
     [](const QPalette &p, bool dark) { return step(p.color(QPalette::Highlight), dark, 108); }},
    {"accent-press", "Highlight",
     [](const QPalette &p, bool dark) { return step(p.color(QPalette::Highlight), dark, 112); }},
    {"border-focus", "Highlight",
     [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    // On the canvas but not *of* it: a selection box and a resize handle are
    // the interface reaching on to the page, and the desktop's highlight is
    // what every other application selects with.
    {"selection", "Highlight", [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    {"handle-stroke", "Highlight",
     [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    {"icon-accent", "Highlight",
     [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    {"icon-accent-active", "Highlight",
     [](const QPalette &p, bool) { return p.color(QPalette::Highlight); }},
    {"icon-base-active", "Highlight",
     [](const QPalette &p, bool dark) { return step(p.color(QPalette::Highlight), dark, 112); }},

    // --- lines ------------------------------------------------------------
    {"border", "Mid", [](const QPalette &p, bool) { return p.color(QPalette::Mid); }},
    {"border-strong", "Dark", [](const QPalette &p, bool) { return p.color(QPalette::Dark); }},
    {"border-subtle", "Mid",
     [](const QPalette &p, bool) {
         return mix(p.color(QPalette::Mid), p.color(QPalette::Window), 0.5);
     }},

    // --- ink --------------------------------------------------------------
    // One text colour for two roles: the token set has a single `--text`, used
    // for a label on the chrome and for what you type into a field. WindowText
    // is the chrome's, and the chrome is most of the window.
    {"text", "WindowText", [](const QPalette &p, bool) { return p.color(QPalette::WindowText); }},
    {"text-muted", "PlaceholderText",
     [](const QPalette &p, bool) { return p.color(QPalette::PlaceholderText); }},
    // The same ink as a secondary label, which is what it already was: both
    // are `--grey-600` in the baked light set.
    {"icon-base", "PlaceholderText",
     [](const QPalette &p, bool) { return p.color(QPalette::PlaceholderText); }},
    {"text-faint", "Disabled WindowText",
     [](const QPalette &p, bool) {
         return p.color(QPalette::Disabled, QPalette::WindowText);
     }},
    {"icon-disabled", "Disabled WindowText",
     [](const QPalette &p, bool) {
         return p.color(QPalette::Disabled, QPalette::WindowText);
     }},
    {"text-on-accent", "HighlightedText",
     [](const QPalette &p, bool) { return p.color(QPalette::HighlightedText); }},
};

/** The desktop colours for the palette in force, resolved once per palette.
 *  QPalette::cacheKey() changes when any colour in it does, which is exactly
 *  when this has to be rebuilt. */
const QHash<QString, QColor> &desktopColours()
{
    static QHash<QString, QColor> cache;
    static qint64 key = 0;

    const QPalette p = Tokens::desktopPalette();
    if (cache.isEmpty() || p.cacheKey() != key) {
        const bool dark = Tokens::desktopIsDark();
        cache.clear();
        cache.reserve(int(std::size(kDesktop)));
        for (const DesktopColour &d : kDesktop)
            cache.insert(QLatin1String(d.token), d.resolve(p, dark));
        key = p.cacheKey();
    }
    return cache;
}

QColor g_oppositeFill;
QColor g_oppositeInk;

/** Under an explicit Light or Dark, the desktop's accent for that polarity —
 *  see `Tokens::setOppositeAccent`. False for every token that is not read off
 *  the accent, and when there is no accent of the right polarity to take. */
bool chosenAccent(const QString &name, QColor *out)
{
    static const QHash<QString, const DesktopColour *> accents = [] {
        QHash<QString, const DesktopColour *> out;
        for (const DesktopColour &d : kDesktop) {
            if (qstrcmp(d.role, "Highlight") == 0 || qstrcmp(d.role, "HighlightedText") == 0)
                out.insert(QLatin1String(d.token), &d);
        }
        return out;
    }();
    const DesktopColour *entry = accents.value(name);
    if (!entry)
        return false;

    const bool dark = g_theme == Tokens::Theme::Dark;
    QPalette p = Tokens::desktopPalette();
    if (Tokens::desktopIsDark() != dark) {
        if (!g_oppositeFill.isValid() || !g_oppositeInk.isValid())
            return false;
        p.setColor(QPalette::Highlight, g_oppositeFill);
        p.setColor(QPalette::HighlightedText, g_oppositeInk);
    }
    *out = entry->resolve(p, dark);
    return true;
}

/** The desktop's colour for @a name, if it has one and we are following it. */
bool desktopColour(const QString &name, QColor *out)
{
    if (g_theme != Tokens::Theme::Desktop)
        return chosenAccent(name, out);
    const QHash<QString, QColor> &colours = desktopColours();
    const auto it = colours.constFind(name);
    if (it == colours.cend())
        return false;
    *out = *it;
    return true;
}

const QJsonObject &themeObject()
{
    // Under Desktop the baked set still answers for everything §3.9 does not
    // map — the metrics, the fonts, the canvas furniture, `--theme-name` and
    // so the chevron images — and which of the two answers is the desktop's
    // own choice of a light or a dark scheme.
    if (g_theme == Tokens::Theme::Desktop)
        return Tokens::desktopIsDark() ? g_dark : g_light;
    return g_theme == Tokens::Theme::Dark ? g_dark : g_light;
}

QJsonValue lookup(const QString &name)
{
    QColor fromDesktop;
    if (desktopColour(name, &fromDesktop))
        return fromDesktop.name();

    // §2's conditional scope comes first, and is the whole of "never scale a
    // border": at and above 150% a hairline is 2 device pixels, below it 1,
    // and in neither case is it the scale factor times anything.
    if (g_scale >= 1.5 && g_hidpi.contains(name))
        return g_hidpi.value(name);

    const QJsonObject &t = themeObject();
    if (t.contains(name))
        return t.value(name);
    if (g_shared.contains(name))
        return g_shared.value(name);
    g_unknown.insert(name);
    return {};
}

/** The width of the box a `%{pill-<metric>}` reference is asking for.
 *
 *  `scroll-rest` is the one that is not a token: the thumb at rest is the bar's
 *  room less the inset either side of it, which `spec/shared-metrics.json`
 *  states as `scrollbar-thumb` and checks as the derivation rather than as a
 *  number of its own. Computed here off the two tokens rather than read from
 *  the shared file, so that changing `--scrollbar` moves the pill with it and
 *  the two cannot come apart inside one build. */
bool pillBox(const QString &metric, int *out)
{
    if (metric == QLatin1String("scroll-rest")) {
        *out = qMax(0, Tokens::px(QStringLiteral("scrollbar"))
                           - 2 * Tokens::px(QStringLiteral("scrollbar-inset")));
        return true;
    }
    *out = Tokens::px(metric);
    return *out > 0;
}

/** The metrics the spec cannot state as a bare number.
 *
 *  Two kinds, and neither is a new *value*: both are arithmetic over tokens
 *  that are in docs/DESIGN-TOKENS.md, which is what keeps that file the only
 *  source of sizes the window has.
 *
 *  `pill-<metric>` is `--radius-pill` clamped to half the box named by
 *  `<metric>`, which is the whole of what a pill is in a Qt stylesheet (see
 *  `Tokens::pill`). It takes an argument in its name because a pill is a
 *  function of the box and not a length — `%{pill-slider-thumb}` and
 *  `%{pill-scroll-rest}` are different numbers off the same token.
 *
 *  `menubar-item-pad-v` depends on the platform face `--font-ui` actually
 *  resolved to on this machine. It is the air above and below the lettering in
 *  the menu bar. `--region-menubar` is 48px — double, §5.3, because Jan could not read
 *  the bar at 24 — and it is the one region that is *not* the size of what it
 *  holds, so its items do not fill it and something has to centre them. What
 *  centring costs is `(48 − the lettering's own height − the seam) / 2`, and
 *  the lettering's height is Inter's, or Noto Sans's, or DejaVu Sans's,
 *  depending on which of `--font-ui`'s families is installed. Writing a
 *  padding down instead would centre the bar on exactly one machine.
 *
 *  Clamped at zero because a face taller than the region would otherwise
 *  produce `padding: -3px`, which Qt parses, discards, and reports nowhere —
 *  the items would silently go back to being flush with the top. */
bool derivedMetric(const QString &name, int *out)
{
    if (name.startsWith(QLatin1String("pill-"))) {
        int box = 0;
        if (!pillBox(name.mid(5), &box))
            return false;   // an unknown box: let lookup() report the token
        *out = Tokens::pill(box);
        return true;
    }
    if (name != QLatin1String("menubar-item-pad-v"))
        return false;
    // The bar draws a hairline along its own bottom edge (app.qss's QMenuBar),
    // and that line is inside the region. Centring in the whole 48 would push
    // the lettering half a pixel low once the border is at 2px.
    const int seam = Tokens::px(QStringLiteral("hairline"));
    const int lettering = QFontMetrics(Tokens::uiFont()).height();
    *out = qMax(0, (Tokens::px(QStringLiteral("region-menubar")) - lettering - seam) / 2);
    return true;
}

QString readAll(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error)
            *error = QStringLiteral("cannot open %1").arg(path);
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

} // namespace

namespace Tokens {

bool load(QString *error)
{
    const QString text = readAll(QStringLiteral(":/spec/tokens.json"), error);
    if (text.isEmpty())
        return false;

    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &parse);
    if (doc.isNull()) {
        if (error)
            *error = QStringLiteral("spec/tokens.json: %1").arg(parse.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    g_shared = root.value(QStringLiteral("shared")).toObject();
    const QJsonObject themes = root.value(QStringLiteral("themes")).toObject();
    g_light = themes.value(QStringLiteral("light")).toObject();
    g_dark = themes.value(QStringLiteral("dark")).toObject();
    g_hidpi = root.value(QStringLiteral("overrides"))
                      .toObject()
                      .value(QStringLiteral("hidpi"))
                      .toObject();

    if (g_shared.isEmpty() || g_light.isEmpty() || g_dark.isEmpty() || g_hidpi.isEmpty()) {
        if (error)
            *error = QStringLiteral(
                    "spec/tokens.json is missing shared/light/dark tokens or the hidpi scope");
        return false;
    }

    // §3.11's glass table, per theme: the tint as written (a token name or a
    // `#rrggbb` literal) and its solidity. PAGEdesigner's table, value for
    // value (tools/check-glass.mjs). Never in g_light / g_dark: glass is a
    // layer only the see-through main window wears.
    const QString glassText = readAll(QStringLiteral(":/spec/glass-tokens.json"), error);
    if (glassText.isEmpty())
        return false;
    const QJsonObject glassTable =
            QJsonDocument::fromJson(glassText.toUtf8()).object().value(QStringLiteral("glass")).toObject();
    for (int t = 0; t < 2; ++t) {
        QHash<QString, GlassEntry> &into = t == 0 ? g_glassLight : g_glassDark;
        into.clear();
        const QJsonObject rows =
                glassTable.value(t == 0 ? QStringLiteral("light") : QStringLiteral("dark")).toObject();
        for (auto it = rows.constBegin(); it != rows.constEnd(); ++it) {
            const QJsonObject row = it.value().toObject();
            QString key = it.key();
            if (key.startsWith(QLatin1String("--")))
                key = key.mid(2);
            into.insert(key, {row.value(QStringLiteral("tint")).toString(),
                              row.value(QStringLiteral("solidity")).toDouble(1)});
        }
    }
    if (g_glassLight.isEmpty() || g_glassDark.isEmpty()) {
        if (error)
            *error = QStringLiteral("spec/glass-tokens.json has no light or no dark glass");
        return false;
    }

    g_glassTemplate = readAll(QStringLiteral(":/app/glass.qss"), error);
    g_popupsTemplate = readAll(QStringLiteral(":/app/glass-popups.qss"), error);
    g_qssTemplate = readAll(QStringLiteral(":/app/app.qss"), error);
    return !g_qssTemplate.isEmpty() && !g_glassTemplate.isEmpty() && !g_popupsTemplate.isEmpty();
}

Theme theme()
{
    return g_theme;
}

void setTheme(Theme t)
{
    g_theme = t;
}

Theme themeFromName(const QString &name, bool *unknown)
{
    if (unknown)
        *unknown = false;
    if (name.compare(QLatin1String("light"), Qt::CaseInsensitive) == 0)
        return Theme::Light;
    if (name.compare(QLatin1String("dark"), Qt::CaseInsensitive) == 0)
        return Theme::Dark;
    if (unknown)
        *unknown = !name.isEmpty() && name.compare(QLatin1String("desktop"), Qt::CaseInsensitive) != 0;
    return Theme::Desktop;
}

void setOppositeAccent(const QColor &fill, const QColor &ink)
{
    g_oppositeFill = fill;
    g_oppositeInk = ink;
}

void setDesktopPalette(const QPalette &palette)
{
    g_havePalette = true;
    g_palette = palette;
}

void clearDesktopPalette()
{
    g_havePalette = false;
    g_palette = QPalette();
}

QPalette desktopPalette()
{
    if (g_havePalette)
        return g_palette;
    // qApp is there whenever a window is: the one caller that could arrive
    // first is a test, and a test sets the palette it wants to measure.
    return qGuiApp ? qGuiApp->palette() : g_palette;
}

bool desktopIsDark()
{
    // The window background, not the text: a scheme is dark when its chrome
    // is, and QStyleHints::colorScheme() is only told the truth by some
    // platforms. This is read from the colours we are actually going to paint.
    return desktopPalette().color(QPalette::Window).lightness() < 128;
}

QStringList desktopTokens()
{
    QStringList out;
    out.reserve(int(std::size(kDesktop)));
    for (const DesktopColour &d : kDesktop)
        out << QLatin1String(d.token);
    return out;
}

void setScale(qreal factor)
{
    g_scale = qBound(qreal(0.75), factor, qreal(2.0));
}

qreal scale()
{
    return g_scale;
}

int scalePx(qreal authored)
{
    // §2: "Multiply the token by the scale factor, then round to the nearest
    // even integer." Identity at 100%, because the authored value *is* the
    // 100% value and an even-rounding pass over it would turn the 1px tokens
    // into 0 or 2 at the one scale where nothing is supposed to move. And a
    // positive token never rounds away to nothing — a region of 0 is a region
    // that is not there, which is a harder bug to see than a rounding error.
    if (qFuzzyCompare(g_scale, qreal(1)))
        return qRound(authored);
    const qreal want = authored * g_scale;
    const int even = qRound(want / 2) * 2;
    if (even == 0 && want > 0)
        return 1;
    return even;
}

int px(const QString &name)
{
    if (int derived = 0; derivedMetric(name, &derived))
        return derived;

    const QJsonValue v = lookup(name);
    if (!v.isDouble())
        return 0; // "flex", "220–480" and the like are prose, not a length
    // §2.2's region metrics are the ones the spec rounds to an even integer:
    // they are the lengths the whole layout is measured off, and an odd one
    // puts every hairline inside it on a half pixel. Everything else scales
    // continuously — a 7px handle is 7px because it centres on a pixel, not
    // because 7 is an approximation of something.
    if (name.startsWith(QLatin1String("region-")))
        return scalePx(v.toDouble());
    // A border is never scaled at all (§2). lookup() has already chosen
    // between 1 and 2 for the scale in force; multiplying that by the scale
    // again is the blurry chrome the rule exists to prevent.
    if (name == QLatin1String("hairline"))
        return qRound(v.toDouble());
    // And the minimum window is not scaled either, which is §2 rather than an
    // exception to it: every other metric here is measured against the window,
    // and these two are measured against the **screen**. 1024 × 700 at 150% is
    // 1536 × 1050, and Jan's display is 1440 wide — a window with a minimum
    // size larger than the display is one there is no way to put down. So
    // asking for larger text must not be able to cost somebody the window.
    //
    // UI-SPEC §15 used to ask for the opposite ("1024 × 700 at 100% is
    // 1280 × 875 at 125%") and JAN-480 changed it, on PAGEdesigner's JAN-456
    // finding and for the same display. Spelled out rather than keyed off a
    // prefix because there are two of them and a third would be a decision,
    // not a rename.
    if (name == QLatin1String("win-min-w") || name == QLatin1String("win-min-h"))
        return qRound(v.toDouble());
    return qRound(v.toDouble() * g_scale);
}

int pill(int boxPx)
{
    // Not scaled: `boxPx` is already scaled, being px() of a token, and half of
    // a scaled box is the scaled half. Scaling here would square the factor.
    return qMin(px(QStringLiteral("radius-pill")), qMax(0, boxPx / 2));
}

QColor colour(const QString &name)
{
    // Straight out of the desktop cache rather than through lookup(), which
    // would format a hex string for us to parse again — and this is called
    // from ModernStyle while it is painting.
    QColor fromDesktop;
    if (desktopColour(name, &fromDesktop))
        return fromDesktop;

    const QColor c(lookup(name).toString());
    return c.isValid() ? c : QColor(Qt::magenta); // loud on purpose
}

QString value(const QString &name)
{
    // Before lookup(), or the stylesheet's one derived metric would be
    // reported as a token that does not exist — which is what
    // unknownTokens() is for and would be a false positive there.
    if (int derived = 0; derivedMetric(name, &derived))
        return QString::number(derived);

    const QJsonValue v = lookup(name);
    // Through px(), not a second copy of its arithmetic: the stylesheet
    // substitutes these straight into QSS lengths, so a region metric that
    // rounded one way in C++ and another way in the QSS would put a widget's
    // own border a pixel inside the region drawn around it.
    return v.isDouble() ? QString::number(px(name)) : v.toString();
}

QFont uiFont(int pixelSize)
{
    // --font-ui is a CSS stack: "Inter", "Segoe UI", … Hand the whole stack to
    // Qt and let it pick; QFont::setFamilies does the same job as CSS fallback.
    static const QStringList stack = [] {
        QStringList out;
        const QString raw = value(QStringLiteral("font-ui"));
        for (const QString &part : raw.split(QLatin1Char(','))) {
            QString name = part.trimmed();
            name.remove(QLatin1Char('"'));
            if (!name.isEmpty() && !name.startsWith(QLatin1Char('-')))
                out << name;
        }
        return out;
    }();

    QFont f;
    f.setFamilies(stack);
    f.setPixelSize(pixelSize > 0 ? pixelSize : px(QStringLiteral("type-body-size")));
    return f;
}

namespace {

/** @a qss with every %{token} substituted. In the glass layer (@a glass) a
 *  `%{glass-…}` is §3.11's colour, alpha and all, as `rgba(…)`; nowhere else
 *  does it resolve (app.qss is solid mode). */
QString substitute(const QString &qss, bool glass)
{
    static const QRegularExpression ref(QStringLiteral("%\\{([\\w-]+)\\}"));
    QString out;
    out.reserve(qss.size());

    qsizetype at = 0;
    QRegularExpressionMatchIterator it = ref.globalMatch(qss);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += qss.mid(at, m.capturedStart() - at);
        const QString name = m.captured(1);
        const QColor g = glass && name.startsWith(QLatin1String("glass-"))
                ? Tokens::glassColour(name)
                : QColor();
        if (g.isValid())
            out += QStringLiteral("rgba(%1, %2, %3, %4)")
                           .arg(g.red())
                           .arg(g.green())
                           .arg(g.blue())
                           .arg(g.alpha());
        else
            out += Tokens::value(name);
        at = m.capturedEnd();
    }
    out += qss.mid(at);
    return out;
}

} // namespace

QString styleSheet()
{
    QString out = substitute(g_qssTemplate, false);
    // The glass layer last, so that where its selectors are as specific as
    // app.qss's the later rule wins. Only while the main window wears glass:
    // with glass off the sheet is exactly app.qss.
    if (g_glass)
        out += QLatin1Char('\n') + glassSheet();
    // And the pop-ups' layer after it, only while they wear glass too (JAN-1156).
    if (g_glass && g_glassPopups)
        out += QLatin1Char('\n') + popupGlassSheet();
    return out;
}

void setGlass(bool glass)
{
    g_glass = glass;
}

bool glass()
{
    return g_glass;
}

QString glassSheet()
{
    return substitute(g_glassTemplate, true);
}

void setGlassPopups(bool glass)
{
    g_glassPopups = glass;
}

bool glassPopups()
{
    return g_glassPopups;
}

QString popupGlassSheet()
{
    return substitute(g_popupsTemplate, true);
}

bool glassIsDark()
{
    return g_theme == Theme::Dark || (g_theme == Theme::Desktop && desktopIsDark());
}

QColor glassColour(const QString &name)
{
    const QHash<QString, GlassEntry> &table = glassIsDark() ? g_glassDark : g_glassLight;
    QString key = name;
    if (key.startsWith(QLatin1String("--")))
        key = key.mid(2);
    const auto found = table.constFind(key);
    if (found == table.cend())
        return {};
    // A token tint goes through colour(), so it follows the live desktop scheme
    // the way the solid surface does; a literal is Jan's chosen colour as is.
    QColor c = found->tint.startsWith(QLatin1String("--")) ? colour(found->tint.mid(2))
                                                           : QColor(found->tint);
    if (c.isValid())
        c.setAlphaF(float(qBound(0.0, found->solidity, 1.0) * c.alphaF()));
    return c;
}

QStringList glassNames()
{
    QStringList out = g_glassLight.keys();
    out.sort();
    return out;
}

QStringList unknownTokens()
{
    QStringList out(g_unknown.cbegin(), g_unknown.cend());
    out.sort();
    return out;
}

} // namespace Tokens
