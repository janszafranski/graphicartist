#include "UiState.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace UiState {

namespace {

QJsonObject read()
{
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

} // namespace

QString path()
{
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("ui-state.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("ui-state.json"));
}

bool flag(const QString &key, bool fallback)
{
    const QJsonValue v = read().value(key);
    return v.isBool() ? v.toBool() : fallback;
}

void setFlag(const QString &key, bool on)
{
    QJsonObject o = read();
    if (o.value(key) == QJsonValue(on))
        return;
    o.insert(key, on);
    QDir().mkpath(QFileInfo(path()).absolutePath());
    QSaveFile f(path());
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

} // namespace UiState
