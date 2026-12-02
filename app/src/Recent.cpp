#include "Recent.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace Recent {
namespace {

constexpr const char *kFiles = "files";

QStringList read(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QStringList out;
    for (const QJsonValue &v : o.value(QLatin1String(kFiles)).toArray()) {
        const QString p = v.toString();
        // Duplicates and empties would come back as menu items, so they are
        // dropped here rather than everywhere the list is used.
        if (!p.isEmpty() && !out.contains(p))
            out << p;
    }
    return out;
}

bool write(const QString &file, const QStringList &files)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    QJsonArray a;
    for (const QString &p : files)
        a.append(p);
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QLatin1String(kFiles), a);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

} // namespace

QString path()
{
    const QString dir = qEnvironmentVariable("GRAPHICSARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("recents.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("recents.json"));
}

QStringList load(const QString &file)
{
    QStringList out;
    for (const QString &p : read(file)) {
        if (QFileInfo::exists(p))
            out << p;
    }
    return out;
}

bool note(const QString &document, const QString &file, int limit)
{
    if (limit <= 0)
        return write(file, {});

    QStringList files = read(file);
    const QString absolute = QFileInfo(document).absoluteFilePath();
    files.removeAll(absolute);
    files.prepend(absolute);
    while (files.size() > limit)
        files.removeLast();
    return write(file, files);
}

bool clear(const QString &file)
{
    return write(file, {});
}

} // namespace Recent
