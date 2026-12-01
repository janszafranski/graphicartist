#include "Prefs.h"

#include <QSettings>

#include <memory>

namespace Prefs {

namespace {

QString g_file;
std::unique_ptr<Settings> g_current;

std::unique_ptr<QSettings> store()
{
    if (!g_file.isEmpty())
        return std::make_unique<QSettings>(g_file, QSettings::IniFormat);
    return std::make_unique<QSettings>(QStringLiteral("just-a-illustration"),
                                       QStringLiteral("illustration"));
}

Settings read()
{
    const Settings d;
    Settings s;
    const auto st = store();

    st->beginGroup(QStringLiteral("units"));
    s.units = Geom::unitFromName(
            st->value(QStringLiteral("default"), Geom::unitName(d.units)).toString());
    st->endGroup();

    st->beginGroup(QStringLiteral("snapping"));
    s.snap.enabled = st->value(QStringLiteral("enabled"), d.snap.enabled).toBool();
    s.snap.toGrid = st->value(QStringLiteral("toGrid"), d.snap.toGrid).toBool();
    s.snap.toGuides = st->value(QStringLiteral("toGuides"), d.snap.toGuides).toBool();
    s.snap.toObjects = st->value(QStringLiteral("toObjects"), d.snap.toObjects).toBool();
    s.snap.toPage = st->value(QStringLiteral("toPage"), d.snap.toPage).toBool();
    s.snap.radius = st->value(QStringLiteral("radius"), d.snap.radius).toDouble();
    s.grid.spacing = st->value(QStringLiteral("gridSpacing"), d.grid.spacing).toDouble();
    s.grid.divisions = st->value(QStringLiteral("gridDivisions"), d.grid.divisions).toInt();
    s.grid.visible = st->value(QStringLiteral("gridVisible"), d.grid.visible).toBool();
    st->endGroup();

    st->beginGroup(QStringLiteral("autosave"));
    s.autosave = st->value(QStringLiteral("enabled"), d.autosave).toBool();
    s.autosaveMinutes = st->value(QStringLiteral("minutes"), d.autosaveMinutes).toInt();
    s.keepDeclinedRecovery =
            st->value(QStringLiteral("keepDeclined"), d.keepDeclinedRecovery).toBool();
    st->endGroup();

    st->beginGroup(QStringLiteral("tablet"));
    s.tabletPressure = st->value(QStringLiteral("pressure"), d.tabletPressure).toBool();
    s.tabletTilt = st->value(QStringLiteral("tilt"), d.tabletTilt).toBool();
    s.tabletMinWidth = st->value(QStringLiteral("minWidth"), d.tabletMinWidth).toInt();
    st->endGroup();

    st->beginGroup(QStringLiteral("performance"));
    s.undoLimit = st->value(QStringLiteral("undoLimit"), d.undoLimit).toInt();
    s.antialias = st->value(QStringLiteral("antialias"), d.antialias).toBool();
    s.cullOffscreen = st->value(QStringLiteral("cullOffscreen"), d.cullOffscreen).toBool();
    s.imageCacheMb = st->value(QStringLiteral("imageCacheMb"), d.imageCacheMb).toInt();
    st->endGroup();

    // A settings file can be hand-edited, and a nonsense value there must not
    // be able to wedge the application — a zero undo limit or a zero autosave
    // interval would.
    s.snap.radius = qBound(1.0, s.snap.radius, 64.0);
    s.grid.spacing = qBound(1.0, s.grid.spacing, 10000.0);
    s.grid.divisions = qBound(1, s.grid.divisions, 100);
    s.autosaveMinutes = qBound(1, s.autosaveMinutes, 120);
    s.tabletMinWidth = qBound(0, s.tabletMinWidth, 100);
    s.undoLimit = qBound(1, s.undoLimit, 10000);
    s.imageCacheMb = qBound(8, s.imageCacheMb, 8192);
    return s;
}

void write(const Settings &s)
{
    const auto st = store();

    st->beginGroup(QStringLiteral("units"));
    st->setValue(QStringLiteral("default"), Geom::unitName(s.units));
    st->endGroup();

    st->beginGroup(QStringLiteral("snapping"));
    st->setValue(QStringLiteral("enabled"), s.snap.enabled);
    st->setValue(QStringLiteral("toGrid"), s.snap.toGrid);
    st->setValue(QStringLiteral("toGuides"), s.snap.toGuides);
    st->setValue(QStringLiteral("toObjects"), s.snap.toObjects);
    st->setValue(QStringLiteral("toPage"), s.snap.toPage);
    st->setValue(QStringLiteral("radius"), s.snap.radius);
    st->setValue(QStringLiteral("gridSpacing"), s.grid.spacing);
    st->setValue(QStringLiteral("gridDivisions"), s.grid.divisions);
    st->setValue(QStringLiteral("gridVisible"), s.grid.visible);
    st->endGroup();

    st->beginGroup(QStringLiteral("autosave"));
    st->setValue(QStringLiteral("enabled"), s.autosave);
    st->setValue(QStringLiteral("minutes"), s.autosaveMinutes);
    st->setValue(QStringLiteral("keepDeclined"), s.keepDeclinedRecovery);
    st->endGroup();

    st->beginGroup(QStringLiteral("tablet"));
    st->setValue(QStringLiteral("pressure"), s.tabletPressure);
    st->setValue(QStringLiteral("tilt"), s.tabletTilt);
    st->setValue(QStringLiteral("minWidth"), s.tabletMinWidth);
    st->endGroup();

    st->beginGroup(QStringLiteral("performance"));
    st->setValue(QStringLiteral("undoLimit"), s.undoLimit);
    st->setValue(QStringLiteral("antialias"), s.antialias);
    st->setValue(QStringLiteral("cullOffscreen"), s.cullOffscreen);
    st->setValue(QStringLiteral("imageCacheMb"), s.imageCacheMb);
    st->endGroup();

    st->sync();
}

} // namespace

bool Settings::operator==(const Settings &o) const
{
    return units == o.units && snap == o.snap && grid == o.grid && autosave == o.autosave
            && autosaveMinutes == o.autosaveMinutes
            && keepDeclinedRecovery == o.keepDeclinedRecovery
            && tabletPressure == o.tabletPressure && tabletTilt == o.tabletTilt
            && tabletMinWidth == o.tabletMinWidth && undoLimit == o.undoLimit
            && antialias == o.antialias && cullOffscreen == o.cullOffscreen
            && imageCacheMb == o.imageCacheMb;
}

const Settings &get()
{
    if (!g_current)
        g_current = std::make_unique<Settings>(read());
    return *g_current;
}

void set(const Settings &s)
{
    g_current = std::make_unique<Settings>(s);
    write(*g_current);
}

Settings defaults()
{
    return Settings();
}

void useFile(const QString &path)
{
    g_file = path;
    g_current.reset(); // so the next get() reads the new store
}

Doc::Document newDocument()
{
    const Settings &p = get();
    Doc::Document d = Doc::Document::blank();
    d.units = p.units;
    d.snap = p.snap;
    d.grid = p.grid;
    return d;
}

} // namespace Prefs
