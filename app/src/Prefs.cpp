#include "Prefs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>

namespace Prefs {

namespace {

Settings g_current;

QString pressureName(Pressure p)
{
    return p == Pressure::Ignore ? QStringLiteral("ignore") : QStringLiteral("per-stroke");
}

Pressure pressureFromName(const QString &s, Pressure fallback)
{
    if (s == QLatin1String("ignore"))
        return Pressure::Ignore;
    if (s == QLatin1String("per-stroke"))
        return Pressure::PerStroke;
    return fallback;
}

/** Read @a key as a number, clamp it, and say so when it had to be clamped.
 *  The saying-so is the whole reason this is not three lines inline: a value
 *  silently corrected is a value the user will set again tomorrow. */
template<typename T>
T clamped(const QJsonObject &o, const QString &key, T fallback, T lo, T hi, QStringList *fixed)
{
    if (!o.contains(key))
        return fallback;
    const double raw = o.value(key).toDouble(double(fallback));
    const T v = T(raw);
    if (v < lo || v > hi) {
        if (fixed)
            fixed->append(QStringLiteral("%1 was %2; using %3")
                                  .arg(key)
                                  .arg(raw)
                                  .arg(double(qBound(lo, v, hi))));
        return qBound(lo, v, hi);
    }
    return v;
}

bool boolOr(const QJsonObject &o, const QString &key, bool fallback)
{
    return o.contains(key) ? o.value(key).toBool(fallback) : fallback;
}

} // namespace

bool Settings::operator==(const Settings &o) const
{
    return units == o.units && theme == o.theme && recentLimit == o.recentLimit
            && showStartScreen == o.showStartScreen
            && restoreLastSession == o.restoreLastSession && autosave == o.autosave
            && autosaveMinutes == o.autosaveMinutes && snap == o.snap
            && pressure == o.pressure && qFuzzyCompare(pressureGamma, o.pressureGamma)
            && qFuzzyCompare(pressureRange, o.pressureRange)
            && qFuzzyCompare(pressureFloor, o.pressureFloor)
            && qFuzzyCompare(pressureCeiling, o.pressureCeiling) && tilt == o.tilt
            && undoLimit == o.undoLimit
            && cullOffscreen == o.cullOffscreen && qFuzzyCompare(uiScale, o.uiScale)
            && highContrast == o.highContrast && glass == o.glass
            && glassDesktopFrosts == o.glassDesktopFrosts
            && glassDesktopFrostsPopups == o.glassDesktopFrostsPopups
            && qFuzzyCompare(glassPopupFloor, o.glassPopupFloor);
}

QString path()
{
    // The override exists for the test, and for running two builds side by
    // side without one inheriting the other's settings.
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("preferences.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("preferences.json"));
}

QByteArray write(const Settings &s)
{
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QStringLiteral("units"), Geom::unitName(s.units));
    o.insert(QStringLiteral("theme"), s.theme);
    o.insert(QStringLiteral("recentLimit"), s.recentLimit);
    o.insert(QStringLiteral("showStartScreen"), s.showStartScreen);
    o.insert(QStringLiteral("restoreLastSession"), s.restoreLastSession);

    o.insert(QStringLiteral("autosave"), s.autosave);
    o.insert(QStringLiteral("autosaveMinutes"), s.autosaveMinutes);

    QJsonObject snap;
    snap.insert(QStringLiteral("enabled"), s.snap.enabled);
    snap.insert(QStringLiteral("toGrid"), s.snap.toGrid);
    snap.insert(QStringLiteral("toGuides"), s.snap.toGuides);
    snap.insert(QStringLiteral("toObjects"), s.snap.toObjects);
    snap.insert(QStringLiteral("toPage"), s.snap.toPage);
    snap.insert(QStringLiteral("radius"), s.snap.radius);
    o.insert(QStringLiteral("snap"), snap);

    o.insert(QStringLiteral("pressure"), pressureName(s.pressure));
    o.insert(QStringLiteral("pressureGamma"), s.pressureGamma);
    o.insert(QStringLiteral("pressureRange"), s.pressureRange);
    o.insert(QStringLiteral("pressureFloor"), s.pressureFloor);
    o.insert(QStringLiteral("pressureCeiling"), s.pressureCeiling);
    o.insert(QStringLiteral("tilt"), s.tilt);

    o.insert(QStringLiteral("undoLimit"), s.undoLimit);
    o.insert(QStringLiteral("cullOffscreen"), s.cullOffscreen);

    o.insert(QStringLiteral("uiScale"), s.uiScale);
    o.insert(QStringLiteral("highContrast"), s.highContrast);
    o.insert(QStringLiteral("glass"), s.glass);
    QJsonObject desktop;
    desktop.insert(QStringLiteral("frosts"), s.glassDesktopFrosts);
    desktop.insert(QStringLiteral("frostsPopups"), s.glassDesktopFrostsPopups);
    desktop.insert(QStringLiteral("popupFloor"), s.glassPopupFloor);
    o.insert(QStringLiteral("glassDesktop"), desktop);

    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

Settings read(const QByteArray &json, QStringList *fixed)
{
    Settings s;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (fixed && !json.isEmpty())
            fixed->append(QStringLiteral("the file could not be parsed; using the defaults"));
        return s;
    }
    const QJsonObject o = doc.object();

    if (o.contains(QStringLiteral("units")))
        s.units = Geom::unitFromName(o.value(QStringLiteral("units")).toString());
    s.theme = o.value(QStringLiteral("theme")).toString(s.theme);
    s.recentLimit = clamped(o, QStringLiteral("recentLimit"), s.recentLimit, 0, 50, fixed);
    s.showStartScreen = boolOr(o, QStringLiteral("showStartScreen"), s.showStartScreen);
    s.restoreLastSession =
            boolOr(o, QStringLiteral("restoreLastSession"), s.restoreLastSession);

    s.autosave = boolOr(o, QStringLiteral("autosave"), s.autosave);
    s.autosaveMinutes =
            clamped(o, QStringLiteral("autosaveMinutes"), s.autosaveMinutes, 1, 60, fixed);

    const QJsonObject snap = o.value(QStringLiteral("snap")).toObject();
    s.snap.enabled = boolOr(snap, QStringLiteral("enabled"), s.snap.enabled);
    s.snap.toGrid = boolOr(snap, QStringLiteral("toGrid"), s.snap.toGrid);
    s.snap.toGuides = boolOr(snap, QStringLiteral("toGuides"), s.snap.toGuides);
    s.snap.toObjects = boolOr(snap, QStringLiteral("toObjects"), s.snap.toObjects);
    s.snap.toPage = boolOr(snap, QStringLiteral("toPage"), s.snap.toPage);
    s.snap.radius = clamped(snap, QStringLiteral("radius"), s.snap.radius, qreal(1), qreal(64),
                            fixed);

    s.pressure = pressureFromName(o.value(QStringLiteral("pressure")).toString(), s.pressure);
    s.pressureGamma = clamped(o, QStringLiteral("pressureGamma"), s.pressureGamma, qreal(0.2),
                              qreal(5.0), fixed);
    s.tilt = o.value(QStringLiteral("tilt")).toBool(s.tilt);
    s.pressureRange = clamped(o, QStringLiteral("pressureRange"), s.pressureRange, qreal(1.0),
                              qreal(8.0), fixed);
    // The calibration. Each end is clamped to the unit range on its own and
    // then the pair is made to span at least 0.05, so a hand-edited file that
    // says "every pressure is 0.4" arrives as a usable range rather than as a
    // pen that has stopped responding — and says it was corrected.
    s.pressureFloor = clamped(o, QStringLiteral("pressureFloor"), s.pressureFloor, qreal(0.0),
                              qreal(1.0), fixed);
    s.pressureCeiling = clamped(o, QStringLiteral("pressureCeiling"), s.pressureCeiling,
                                qreal(0.0), qreal(1.0), fixed);
    if (s.pressureCeiling - s.pressureFloor < 0.05) {
        s.pressureCeiling = qMin(qreal(1.0), s.pressureFloor + qreal(0.05));
        s.pressureFloor = s.pressureCeiling - 0.05;
        if (fixed)
            *fixed << QStringLiteral("pressureFloor/pressureCeiling");
    }

    s.undoLimit = clamped(o, QStringLiteral("undoLimit"), s.undoLimit, 10, 1000, fixed);
    s.cullOffscreen = boolOr(o, QStringLiteral("cullOffscreen"), s.cullOffscreen);

    s.uiScale = clamped(o, QStringLiteral("uiScale"), s.uiScale, qreal(0.75), qreal(2.0), fixed);
    s.highContrast = boolOr(o, QStringLiteral("highContrast"), s.highContrast);
    s.glass = boolOr(o, QStringLiteral("glass"), s.glass);
    const QJsonObject desktop = o.value(QStringLiteral("glassDesktop")).toObject();
    s.glassDesktopFrosts = boolOr(desktop, QStringLiteral("frosts"), s.glassDesktopFrosts);
    s.glassDesktopFrostsPopups =
            boolOr(desktop, QStringLiteral("frostsPopups"), s.glassDesktopFrostsPopups);
    s.glassPopupFloor = clamped(desktop, QStringLiteral("popupFloor"), s.glassPopupFloor,
                                qreal(0.0), qreal(1.0), fixed);
    return s;
}

Settings load(const QString &file, QStringList *fixed)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return Settings();
    return read(f.readAll(), fixed);
}

bool save(const Settings &s, const QString &file)
{
    const QFileInfo info(file);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    // QSaveFile, so an interrupted write leaves yesterday's preferences rather
    // than half of today's — the same reason the document uses it.
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(write(s));
    return f.commit();
}

const Settings &current()
{
    return g_current;
}

void setCurrent(const Settings &s)
{
    g_current = s;
}

qreal calibrate(const Settings &s, qreal raw)
{
    const qreal lo = qBound(qreal(0), s.pressureFloor, qreal(1));
    const qreal hi = qBound(qreal(0), s.pressureCeiling, qreal(1));
    // load() keeps the pair 0.05 apart, but current() can be set directly by
    // the dialog and by the test, so the guard is here as well and not only
    // where the file is read.
    if (hi - lo < 1e-6)
        return qBound(qreal(0), raw, qreal(1));
    return qBound(qreal(0), (qBound(qreal(0), raw, qreal(1)) - lo) / (hi - lo), qreal(1));
}

qreal widthFactor(const Settings &s, qreal pressure)
{
    if (s.pressure == Pressure::Ignore)
        return 1.0;
    const qreal t = std::pow(qBound(qreal(0), pressure, qreal(1)),
                             qBound(qreal(0.2), s.pressureGamma, qreal(5)));
    const qreal range = qBound(qreal(1), s.pressureRange, qreal(8));
    // Geometric, not linear: half pressure is then the width you would get
    // without a tablet, and the lightest and heaviest touch are the same
    // factor either side of it.
    return std::pow(range, 2 * t - 1);
}

qreal tiltFactor(const Settings &s, qreal tilt)
{
    if (!s.tilt)
        return 1.0;
    return 1.0 + 0.5 * qBound(qreal(0), tilt, qreal(1));
}

} // namespace Prefs
