#include "Workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

namespace Workspace {
namespace {

/** A dock layout as the built-ins need to say it: only the keys that differ
 *  from what the window builds itself, because StudioDock::restoreLayout
 *  applies what it is given and leaves the rest alone. A built-in that spelled
 *  out every group height would freeze §10.1's table into four copies. */
QJsonObject group(const QString &active, bool collapsed = false)
{
    QJsonObject o;
    o.insert(QStringLiteral("active"), active);
    o.insert(QStringLiteral("collapsed"), collapsed);
    return o;
}

QJsonObject dock(const QJsonArray &groups, bool collapsed, int width)
{
    QJsonObject o;
    o.insert(QStringLiteral("collapsed"), collapsed);
    o.insert(QStringLiteral("width"), width);
    o.insert(QStringLiteral("groups"), groups);
    // An empty closed list is an instruction, not an omission: it says every
    // panel is docked, which is what resetting to a built-in has to mean.
    o.insert(QStringLiteral("closed"), QJsonArray());
    o.insert(QStringLiteral("floating"), QJsonArray());
    return o;
}

QJsonObject bottom(bool collapsed)
{
    QJsonObject o;
    o.insert(QStringLiteral("collapsed"), collapsed);
    return o;
}

QJsonObject layout(const QJsonObject &dockPart, const QJsonObject &bottomPart)
{
    QJsonObject o;
    o.insert(QStringLiteral("dock"), dockPart);
    o.insert(QStringLiteral("bottom"), bottomPart);
    QJsonObject toolbars;
    for (const QString &name : {QStringLiteral("Standard"), QStringLiteral("Context"),
                                QStringLiteral("Drawing"), QStringLiteral("Hint Bar")})
        toolbars.insert(name, true);
    o.insert(QStringLiteral("toolbars"), toolbars);
    return o;
}

} // namespace

QStringList builtIns()
{
    return {QStringLiteral("Default"), QStringLiteral("Drawing"),
            QStringLiteral("Animation"), QStringLiteral("Presentation")};
}

QJsonObject builtIn(const QString &name)
{
    if (name == QLatin1String("Default")) {
        return layout(dock({group(QStringLiteral("Colour")), group(QStringLiteral("Brushes")),
                            group(QStringLiteral("Layers"))},
                           false, 272),
                      bottom(true));
    }
    if (name == QLatin1String("Drawing")) {
        // Drawing is about the stroke and the stack: Line up where Colour
        // normally is, Styles over the asset galleries, Arrange over Layers.
        return layout(dock({group(QStringLiteral("Line")), group(QStringLiteral("Styles")),
                            group(QStringLiteral("Arrange"))},
                           false, 272),
                      bottom(true));
    }
    if (name == QLatin1String("Animation")) {
        // The timeline is the bottom dock, so the Studio narrows to its
        // minimum and the colour group folds to its strip.
        return layout(dock({group(QStringLiteral("Colour"), true),
                            group(QStringLiteral("Brushes")),
                            group(QStringLiteral("Layers"))},
                           false, 220),
                      bottom(false));
    }
    if (name == QLatin1String("Presentation")) {
        // Nothing to edit and everything to see: the dock goes to its rail.
        return layout(dock({group(QStringLiteral("Colour")), group(QStringLiteral("Brushes")),
                            group(QStringLiteral("Pages"))},
                           true, 272),
                      bottom(false));
    }
    return {};
}

QString path()
{
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("workspaces.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("workspaces.json"));
}

bool File::operator==(const File &o) const
{
    return current == o.current && currentName == o.currentName && geometry == o.geometry
            && saved == o.saved;
}

File load(const QString &file)
{
    File out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return out; // a first run, not a failure
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    out.current = root.value(QStringLiteral("current")).toObject();
    out.currentName = root.value(QStringLiteral("currentName")).toString();
    out.geometry =
            QByteArray::fromBase64(root.value(QStringLiteral("geometry")).toString().toLatin1());
    const QJsonObject saved = root.value(QStringLiteral("saved")).toObject();
    for (auto it = saved.constBegin(); it != saved.constEnd(); ++it)
        out.saved.insert(it.key(), it.value().toObject());
    return out;
}

bool save(const File &f, const QString &file)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QJsonObject root;
    root.insert(QStringLiteral("schema"), 1);
    root.insert(QStringLiteral("current"), f.current);
    root.insert(QStringLiteral("currentName"), f.currentName);
    if (!f.geometry.isEmpty())
        root.insert(QStringLiteral("geometry"), QString::fromLatin1(f.geometry.toBase64()));
    QJsonObject saved;
    for (auto it = f.saved.cbegin(); it != f.saved.cend(); ++it)
        saved.insert(it.key(), it.value());
    root.insert(QStringLiteral("saved"), saved);

    QFile out(file);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return out.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) > 0;
}

QJsonObject layoutFor(const QString &name, const File &f)
{
    if (f.saved.contains(name))
        return f.saved.value(name);
    return builtIn(name);
}

QStringList names(const File &f)
{
    QStringList out = builtIns();
    for (auto it = f.saved.cbegin(); it != f.saved.cend(); ++it) {
        if (!out.contains(it.key()))
            out << it.key();
    }
    return out;
}

QString nameForSaving(const QString &wanted, const File &f)
{
    if (!builtIns().contains(wanted))
        return wanted; // the user's own; saving over it is what Save means
    for (int n = 2;; ++n) {
        const QString candidate = QStringLiteral("%1 %2").arg(wanted).arg(n);
        if (!f.saved.contains(candidate) && !builtIns().contains(candidate))
            return candidate;
    }
}

} // namespace Workspace
