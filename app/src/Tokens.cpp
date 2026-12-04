#include "Tokens.h"

#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <iterator>

namespace {

QJsonObject g_shared;
QJsonObject g_light;
QJsonObject g_dark;
Tokens::Theme g_theme = Tokens::Theme::Light;
qreal g_scale = 1.0;
QSet<QString> g_unknown;
QString g_qssTemplate;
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
 *  the surface it sits on. */
QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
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
    {"surface-chrome", "Window", [](const QPalette &p, bool) { return p.color(QPalette::Window); }},
    // The palette has one chrome background, so the dock bodies take it too;
    // the border between a panel and the toolbar above it is what separated
    // them in the baked sets anyway.
    {"surface-panel", "Window", [](const QPalette &p, bool) { return p.color(QPalette::Window); }},
    {"surface-field", "Base", [](const QPalette &p, bool) { return p.color(QPalette::Base); }},
    // A popup is not a field, but Base is the one surface the desktop puts
    // *on top of* Window, and a flyout's 1px border does the lifting.
    {"surface-raised", "Base", [](const QPalette &p, bool) { return p.color(QPalette::Base); }},
    {"surface-sunken", "Window",
     [](const QPalette &p, bool dark) { return step(p.color(QPalette::Window), dark, 106); }},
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

/** The desktop's colour for @a name, if it has one and we are following it. */
bool desktopColour(const QString &name, QColor *out)
{
    if (g_theme != Tokens::Theme::Desktop)
        return false;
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

    const QJsonObject &t = themeObject();
    if (t.contains(name))
        return t.value(name);
    if (g_shared.contains(name))
        return g_shared.value(name);
    g_unknown.insert(name);
    return {};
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

    if (g_shared.isEmpty() || g_light.isEmpty() || g_dark.isEmpty()) {
        if (error)
            *error = QStringLiteral("spec/tokens.json is missing shared/light/dark tokens");
        return false;
    }

    g_qssTemplate = readAll(QStringLiteral(":/app/app.qss"), error);
    return !g_qssTemplate.isEmpty();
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

int px(const QString &name)
{
    const QJsonValue v = lookup(name);
    if (v.isDouble())
        return qRound(v.toDouble() * g_scale);
    // Tokens like "flex" or "220–480" are prose and have no single value.
    return 0;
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
    const QJsonValue v = lookup(name);
    // Scaled, like px(): the stylesheet substitutes these straight into QSS
    // lengths, so a scale that stopped at the C++ metrics would grow the
    // regions and leave every padding and border inside them where it was.
    return v.isDouble() ? QString::number(qRound(v.toDouble() * g_scale)) : v.toString();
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

QString styleSheet()
{
    static const QRegularExpression ref(QStringLiteral("%\\{([\\w-]+)\\}"));
    QString out;
    out.reserve(g_qssTemplate.size());

    qsizetype at = 0;
    QRegularExpressionMatchIterator it = ref.globalMatch(g_qssTemplate);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += g_qssTemplate.mid(at, m.capturedStart() - at);
        out += value(m.captured(1));
        at = m.capturedEnd();
    }
    out += g_qssTemplate.mid(at);
    return out;
}

QStringList unknownTokens()
{
    QStringList out(g_unknown.cbegin(), g_unknown.cend());
    out.sort();
    return out;
}

} // namespace Tokens
