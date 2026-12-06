#include "Session.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace Session {
namespace {

constexpr const char *kDocuments = "documents";

/** The list as it is written down, with no existence check — what `note` and
 *  `forget` have to edit, because they must not drop an unmounted share's
 *  document on the way through. */
QStringList read(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    QStringList out;
    for (const QJsonValue &v : o.value(QLatin1String(kDocuments)).toArray()) {
        const QString p = v.toString();
        if (!p.isEmpty() && !out.contains(p))
            out << p;
    }
    return out;
}

bool write(const QString &file, const QStringList &documents)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    QJsonArray a;
    for (const QString &p : documents)
        a.append(p);
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QLatin1String(kDocuments), a);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

} // namespace

QString path()
{
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("session.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("session.json"));
}

File load(const QString &file)
{
    File out;
    for (const QString &p : read(file)) {
        if (QFileInfo::exists(p))
            out.documents << p;
    }
    return out;
}

bool save(const File &f, const QString &file)
{
    return write(file, f.documents);
}

bool note(const QString &document, const QString &file)
{
    if (document.isEmpty())
        return false;
    QStringList documents = read(file);
    const QString absolute = QFileInfo(document).absoluteFilePath();
    documents.removeAll(absolute);
    documents.prepend(absolute);
    return write(file, documents);
}

bool forget(const QString &document, const QString &file)
{
    if (document.isEmpty())
        return false;
    QStringList documents = read(file);
    const QString absolute = QFileInfo(document).absoluteFilePath();
    if (!documents.removeAll(absolute))
        return true; // it was not in the session; nothing to write
    return write(file, documents);
}

} // namespace Session
