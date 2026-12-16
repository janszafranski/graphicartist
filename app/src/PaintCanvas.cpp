#include "PaintCanvas.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace PaintCanvas {
namespace {

constexpr const char *kCommand = "paint";

} // namespace

QString command()
{
    const QString named = qEnvironmentVariable("GRAPHICARTIST_PAINTCANVAS");
    if (!named.isEmpty())
        return QFileInfo(named).isExecutable() ? named : QString();

    const QString onPath = QStandardPaths::findExecutable(QString::fromLatin1(kCommand));
    if (!onPath.isEmpty())
        return onPath;

    const QString local = QDir(QDir::homePath())
                                  .absoluteFilePath(QStringLiteral(".local/bin/")
                                                    + QString::fromLatin1(kCommand));
    return QFileInfo(local).isExecutable() ? local : QString();
}

QString picturesDir()
{
    const QString override = qEnvironmentVariable("GRAPHICARTIST_PICTURES_DIR");
    const QString path = override.isEmpty()
            ? QDir(QDir::homePath()).filePath(QStringLiteral("Pictures/just a..."))
            : override;
    // Made here rather than left to the PNG writer: QImage::save on a path
    // whose directory does not exist fails with nothing to say, and "could not
    // export" over a folder that was never created is the wrong message.
    return QDir().mkpath(path) ? path : QString();
}

} // namespace PaintCanvas
