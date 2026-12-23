#include "SuiteTheme.h"

#include "Tokens.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>

#include <cmath>

namespace SuiteTheme {

namespace {

bool g_pinned = false;

/** The collection's spelling of a mode, from ours. An unrecognised preference
 *  becomes `auto` for the same reason Tokens::themeFromName treats one as
 *  "follow the desktop": that is the default, and a file nobody can read is
 *  worse than a file that says the default. */
QString suiteMode(const QString &pref)
{
    if (pref == QLatin1String("light") || pref == QLatin1String("dark"))
        return pref;
    return QStringLiteral("auto");
}

/** Ours, from theirs. Null for anything that is not one of the three.
 *
 *  `auto` becomes an **empty but not null** string, which is the whole reason
 *  this is a function and not a lookup: Qt's `==` cannot tell the two apart,
 *  so every caller that needs to compares `isNull()` first. */
QString prefMode(const QString &mode)
{
    if (mode == QLatin1String("auto"))
        return QString::fromLatin1("", 0);
    if (mode == QLatin1String("light") || mode == QLatin1String("dark"))
        return mode;
    return QString();
}

/** A QPalette role and the scheme roles it is read from, first one the file
 *  actually carries. Five is the longest chain there is (Window's). */
struct SchemeRole
{
    QPalette::ColorRole role;
    const char *from[5]; // in order of preference, nullptr-padded
};

/** QPalette role ← the first scheme role the file carries. `THEME_ROLES` in
 *  `apps/draw/draw.py`, quoted rather than re-derived: this is the table that
 *  makes "Follow desktop" one answer in all eight applications, so the two
 *  copies being the same table is the entire point of it. Its reasoning is
 *  measured on JAN-206/JAN-208 and the parts that would otherwise look
 *  arbitrary are these.
 *
 *  **`surfaceContainer` is Window, not `background`.** Qt's Window is a
 *  panel/window background; Material You's `background` is the backdrop
 *  *behind* everything and is where the canvas desk's own rung comes from.
 *  Mapping `background` onto Window left no headroom under it on Jan's own
 *  scheme, whose `background` is pure `#000000`: the step below it clamped and
 *  handed the base back, so the canvas stage and the dock beside it were one
 *  unbroken black field exactly where the screenshot Jan pointed at has a
 *  clear edge. Off `surfaceContainer` the desk lands on `#000000` — mocha's
 *  own `background`, the relationship the screenshot has — and the rungs
 *  separate. (That was measured in their tree, where the desk is computed off
 *  `Window`; ours keeps a baked `--pasteboard` per §3.10 and so would not have
 *  shown it. It binds here anyway: the point of this table is that it is the
 *  same table, and `--surface-sunken` steps off `Window` exactly that way.)
 *  The chain therefore never falls through to `background` while any
 *  container role exists; a scheme carrying nothing but `background` reaches
 *  it and has no desk rung, which is a property of that scheme rather than of
 *  this table. caelestia's 110 roles and matugen's 50 both carry
 *  `surfaceContainer`.
 *
 *  **Base is `surfaceContainerHigh`**, the role `surfaceContainer` vacated:
 *  the only candidate that steps *toward* the text colour in both polarities,
 *  which is the direction the whole tone ladder is defined in, and a field
 *  sitting on a panel is one container step above it in Material You's own
 *  terms. `surface` and `surfaceContainerLow` were both measured and both go
 *  the wrong way, so a text field would recede behind its own panel.
 *
 *  **Mid is `outlineVariant` and Dark is `outline`**, which is JAN-206's
 *  `outline → Mid/Dark` split in two: one colour in both roles makes every
 *  `--border` / `--border-strong` pair in the window invisible against each
 *  other, and this is the right way round in both polarities. Ratified on
 *  JAN-208.
 *
 *  Roles §3.9 does not read are here anyway. They are what Qt paints with
 *  itself where our stylesheet does not reach, and a window whose chrome is
 *  the desktop's colours and whose combo-box popup is the platform's is the
 *  mismatch this file exists to remove. */
const SchemeRole kScheme[] = {
    {QPalette::Window, {"surfaceContainer", "surfaceContainerLow", "surfaceContainerHigh",
                        "surface", "background"}},
    {QPalette::WindowText, {"onSurface", "onBackground"}},
    {QPalette::Base,
     {"surfaceContainerHigh", "surfaceContainerHighest", "surfaceBright", "surface"}},
    {QPalette::AlternateBase, {"surfaceContainerHigh", "surfaceContainer"}},
    {QPalette::Text, {"onSurface", "onBackground"}},
    {QPalette::Button, {"surfaceContainerHigh", "surfaceContainer", "surface"}},
    {QPalette::ButtonText, {"onSurface", "onBackground"}},
    {QPalette::Light, {"surfaceBright", "surfaceContainerHighest"}},
    {QPalette::Midlight, {"surfaceContainerHighest", "surfaceContainerHigh"}},
    {QPalette::Mid, {"outlineVariant", "outline"}},
    {QPalette::Dark, {"outline", "outlineVariant"}},
    {QPalette::Shadow, {"shadow"}},
    {QPalette::Highlight, {"primary"}},
    {QPalette::HighlightedText, {"onPrimary"}},
    {QPalette::ToolTipBase, {"surfaceContainerHighest", "surfaceContainer"}},
    {QPalette::ToolTipText, {"onSurface", "onBackground"}},
    {QPalette::PlaceholderText, {"onSurfaceVariant", "outline"}},
    {QPalette::Link, {"primary"}},
    {QPalette::LinkVisited, {"tertiary", "secondary"}},
    {QPalette::BrightText, {"error"}},
};

/** The disabled group — `THEME_DISABLED` there — so that a disabled control is
 *  quiet rather than invisible on a near-black window. `--text-faint` and
 *  `--icon-disabled` are §3.9's two tokens off Disabled WindowText, and this
 *  is where that colour comes from. */
const SchemeRole kSchemeDisabled[] = {
    {QPalette::WindowText, {"outline", "outlineVariant"}},
    {QPalette::Text, {"outline", "outlineVariant"}},
    {QPalette::ButtonText, {"outline", "outlineVariant"}},
    {QPalette::Base, {"surfaceContainerLow", "surfaceContainer"}},
    {QPalette::Button, {"surfaceContainer", "surface"}},
    {QPalette::Highlight, {"surfaceContainerHigh", "surfaceContainer"}},
    {QPalette::HighlightedText, {"onSurfaceVariant", "outline"}},
};

/** The Window entry's chain, which is also the answer to "is there a window
 *  colour at all?". Asked of the table rather than of a second copy of the
 *  list, because the two must not be able to disagree. */
const SchemeRole &windowRole()
{
    for (const SchemeRole &r : kScheme) {
        if (r.role == QPalette::Window)
            return r;
    }
    Q_UNREACHABLE();
}

/** The scheme file as role → colour, empty when there is no usable one — no
 *  file, not JSON, or no colours in it, every one of which is an ordinary
 *  situation on a machine that is not Jan's rather than a fault.
 *
 *  caelestia writes the colours without a leading `#`, so they are normalised
 *  here rather than at each use. Both spellings of the key are accepted
 *  because their reader accepts both. */
QHash<QString, QColor> schemeColours()
{
    QFile f(schemePath());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return {};
    const QJsonObject root = doc.object();
    QJsonObject raw = root.value(QStringLiteral("colours")).toObject();
    if (raw.isEmpty())
        raw = root.value(QStringLiteral("colors")).toObject();

    QHash<QString, QColor> out;
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        const QString text = it.value().toString().trimmed();
        if (text.isEmpty())
            continue;
        const QColor col(text.startsWith(QLatin1Char('#')) ? text : QLatin1Char('#') + text);
        if (col.isValid())
            out.insert(it.key(), col);
    }
    return out;
}

/** @a r's colour, or an invalid one when the scheme carries none of its
 *  roles. */
QColor pick(const QHash<QString, QColor> &colours, const SchemeRole &r)
{
    for (const char *name : r.from) {
        if (!name)
            break;
        const auto it = colours.constFind(QLatin1String(name));
        if (it != colours.cend())
            return *it;
    }
    return {};
}

/** Watch @a file and the directory holding it, and only those — called again
 *  on every wake, because the file is replaced by rename and the inode being
 *  watched is gone after the first change. Shared by the two followers: they
 *  watch different files for the same reason. */
void rewatch(QFileSystemWatcher *watcher, const QString &file)
{
    QStringList want;
    for (const QString &p : {file, QFileInfo(file).absolutePath()}) {
        if (QFileInfo::exists(p))
            want << p;
    }
    const QStringList have = watcher->files() + watcher->directories();
    for (const QString &gone : have) {
        if (!want.contains(gone))
            watcher->removePath(gone);
    }
    for (const QString &fresh : want) {
        if (!have.contains(fresh))
            watcher->addPath(fresh);
    }
}

} // namespace

QString path()
{
    const QString override = qEnvironmentVariable("GRAPHICARTIST_SUITE_THEME_FILE");
    if (!override.isEmpty())
        return override;
    // Expanded the way the seven Python applications expand it, and not
    // through QStandardPaths — see the note in the header.
    return QDir(QDir::homePath())
            .filePath(QStringLiteral(".local/share/justapps/theme.json"));
}

QString read()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return QString();
    return prefMode(doc.object().value(QStringLiteral("mode")).toString());
}

QString envOverride()
{
    return prefMode(qEnvironmentVariable("JUSTA_THEME").trimmed().toLower());
}

bool write(const QString &pref)
{
    const QString mode = suiteMode(pref);
    // Nothing to say: the file already says this, and a window repainting
    // itself in the scheme it is already in has no business touching a file
    // seven other applications read. `isNull` first — an absent file compares
    // equal to "auto" otherwise, and the file would never get written.
    const QString have = read();
    if (!have.isNull() && have == prefMode(mode))
        return true;

    const QString file = path();
    if (!QDir().mkpath(QFileInfo(file).absolutePath()))
        return false;
    QJsonObject o;
    o.insert(QStringLiteral("mode"), mode);
    // QSaveFile, for the reason Prefs::save uses it and with one more on top:
    // an interrupted write here would hand a half-written file to seven
    // applications that are not this one.
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    out.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return out.commit();
}

void pinForThisRun()
{
    g_pinned = true;
}

bool isPinned()
{
    return g_pinned;
}

QString schemePath()
{
    const QString override = qEnvironmentVariable("JUSTA_SCHEME_FILE");
    if (!override.isEmpty())
        return override;
    // $XDG_STATE_HOME, then ~/.local/state — `theme_scheme_path()`'s own two
    // lines, and theirs honours the variable, so ours does.
    const QString state = qEnvironmentVariable("XDG_STATE_HOME");
    const QDir root(state.isEmpty() ? QDir(QDir::homePath()).filePath(QStringLiteral(".local/state"))
                                    : state);
    return root.filePath(QStringLiteral("caelestia/scheme.json"));
}

QPalette schemePalette(bool *found)
{
    if (found)
        *found = false;
    const QHash<QString, QColor> colours = schemeColours();
    // The one role the rest is hung off: a scheme with no window colour is a
    // scheme this cannot build a window from, and half a palette would be
    // worse than the platform's whole one.
    if (!pick(colours, windowRole()).isValid())
        return {};

    // Default-constructed, so a role the scheme has nothing for keeps the
    // value it would have had — the same thing `_TPalette()` does there.
    QPalette pal;
    for (const SchemeRole &r : kScheme) {
        const QColor col = pick(colours, r);
        if (col.isValid())
            pal.setColor(r.role, col);
    }
    for (const SchemeRole &r : kSchemeDisabled) {
        const QColor col = pick(colours, r);
        if (col.isValid())
            pal.setColor(QPalette::Disabled, r.role, col);
    }
    if (found)
        *found = true;
    return pal;
}

namespace {

/** WCAG relative luminance, for picking the ink that reads on a fill. */
double luminance(const QColor &c)
{
    const auto lin = [](double v) {
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

/** The scheme's accent for the other polarity, for `Tokens::setOppositeAccent`
 *  (JAN-982, Sites-1). Material You's `inversePrimary` *is* primary for the
 *  opposite polarity; the ink on it is whichever of the scheme's two surface
 *  extremes reads on it, by contrast ratio. Python's `theme_mirror_accent`
 *  (JAN-743) is the twin. Both invalid when the scheme has no such role. */
void stateOppositeAccent(const QHash<QString, QColor> &colours)
{
    const QColor fill = colours.value(QStringLiteral("inversePrimary"));
    const QColor onSurface = colours.value(QStringLiteral("onSurface"),
                                           colours.value(QStringLiteral("onBackground")));
    const QColor surface = colours.value(QStringLiteral("surface"),
                                         colours.value(QStringLiteral("background")));
    if (!fill.isValid() || !onSurface.isValid() || !surface.isValid()) {
        Tokens::setOppositeAccent({}, {});
        return;
    }
    Tokens::setOppositeAccent(fill, contrast(fill, surface) > contrast(fill, onSurface)
                                        ? surface
                                        : onSurface);
}

} // namespace

bool applyScheme()
{
    stateOppositeAccent(schemeColours());
    bool found = false;
    const QPalette pal = schemePalette(&found);
    if (!found || !qGuiApp)
        return false;

    // Has it actually moved? QGuiApplication::setPalette compares the two by
    // identity and not by colour, so setting a palette rebuilt from an
    // unchanged file would announce a scheme change and rebuild the whole
    // stylesheet for a window that is already wearing it. The suite's
    // `_wearing` mark is the same guard.
    //
    // There is no mirroring counterpart to their `theme_mirror` here, and
    // there should not be: an explicit Light or Dark is answered by the baked
    // token sets (§3.9/§3.10), so this file only ever has to say what the
    // desktop is wearing.
    const QPalette now = qGuiApp->palette();
    bool same = true;
    for (const SchemeRole &r : kScheme)
        same = same && now.color(QPalette::Active, r.role) == pal.color(QPalette::Active, r.role);
    for (const SchemeRole &r : kSchemeDisabled)
        same = same
                && now.color(QPalette::Disabled, r.role) == pal.color(QPalette::Disabled, r.role);
    if (same)
        return true;

    QGuiApplication::setPalette(pal);
    return true;
}

Follower::Follower(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_settle(new QTimer(this))
    , m_seen(read())
{
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_settle->start(); });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { m_settle->start(); });
    // One re-read per burst, and the file is finished being written by the
    // time it is read: a replace-by-rename arrives as several events in a row.
    // The suite settles on 120ms and there is no reason for the two to differ.
    m_settle->setSingleShot(true);
    m_settle->setInterval(120);
    connect(m_settle, &QTimer::timeout, this, &Follower::check);
    rewatch();
}

void Follower::setMode(const QString &pref)
{
    m_seen = pref;
    write(pref);
    // The directory may have only just been created, so there may be something
    // to watch now that there was not at construction.
    rewatch();
}

void Follower::check()
{
    rewatch();
    if (isPinned())
        return;
    const QString now = read();
    // Null is "the suite has no opinion", which is not a reason to change the
    // scheme: the file being deleted leaves the window in whatever it was in.
    if (now.isNull())
        return;
    // And a null m_seen is "we had never seen one", so a file that appears
    // saying `auto` is news even though `==` cannot tell "" from null.
    if (!m_seen.isNull() && now == m_seen)
        return;
    m_seen = now;
    emit modeChanged(now);
}

void Follower::rewatch()
{
    SuiteTheme::rewatch(m_watcher, path());
}

SchemeFollower::SchemeFollower(QObject *parent)
    : QObject(parent)
    , m_watcher(new QFileSystemWatcher(this))
    , m_settle(new QTimer(this))
{
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_settle->start(); });
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { m_settle->start(); });
    // 120ms, as Follower's: matugen's replace-by-rename arrives as several
    // events in a row, and one re-read per burst also means the file has
    // finished being written by the time it is read.
    m_settle->setSingleShot(true);
    m_settle->setInterval(120);
    connect(m_settle, &QTimer::timeout, this, &SchemeFollower::check);
    rewatch(m_watcher, schemePath());
    // Not an apply: main() has already put the scheme on the application
    // before the style and the first window were built, and this is only here
    // to follow it from now on.
}

void SchemeFollower::check()
{
    rewatch(m_watcher, schemePath());
    // No pin check, and no mode check either. A new wallpaper is news whatever
    // the mode is — the palette is what Qt paints with where the stylesheet
    // does not reach, in every mode — and `--theme` pins which *scheme* the
    // chrome is in, not what the desktop is wearing. Under a fixed Light or
    // Dark only the accent tokens read it (JAN-982), and ModernStyle repaints
    // for that too.
    applyScheme();
}

} // namespace SuiteTheme
