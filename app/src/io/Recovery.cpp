#include "Recovery.h"

#include "Jai.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

#if defined(Q_OS_UNIX)
#include <csignal>
#endif

namespace Recovery {

namespace {

constexpr auto kMarkerSuffix = ".json";
constexpr auto kDocumentSuffix = ".jai";

QString markerFor(const QString &recoveryPath)
{
    QString m = recoveryPath;
    m.chop(int(qstrlen(kDocumentSuffix)));
    return m + QLatin1String(kMarkerSuffix);
}

} // namespace

QString defaultDirectory()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty())
        return QString();
    const QString dir = QDir(base).filePath(QStringLiteral("recovery"));
    QDir().mkpath(dir);
    return dir;
}

bool processIsAlive(qint64 pid)
{
    if (pid <= 0)
        return false;
    if (pid == QCoreApplication::applicationPid())
        return true;
#if defined(Q_OS_UNIX)
    // ESRCH means no such process. EPERM means there is one and it is not
    // ours, which still answers the question being asked.
    if (::kill(pid_t(pid), 0) == 0)
        return true;
    return errno == EPERM;
#elif defined(Q_OS_LINUX)
    return QFileInfo::exists(QStringLiteral("/proc/%1").arg(pid));
#else
    // Nothing to ask. Treating the file as stale offers the document back,
    // which is the safer way to be wrong.
    return false;
#endif
}

bool Entry::ownerIsAlive() const
{
    return processIsAlive(pid);
}

Session::Session(const QString &dir)
    : m_dir(dir)
{
    if (m_dir.isEmpty())
        return;
    QDir().mkpath(m_dir);
    // The name carries the pid so a directory listing is readable, and a uuid
    // so two windows of one process cannot collide.
    const QString stem = QStringLiteral("session-%1-%2")
                                 .arg(QCoreApplication::applicationPid())
                                 .arg(QUuid::createUuid().toString(QUuid::Id128).left(8));
    m_recoveryPath = QDir(m_dir).filePath(stem + QLatin1String(kDocumentSuffix));
    m_markerPath = QDir(m_dir).filePath(stem + QLatin1String(kMarkerSuffix));
}

Session::~Session()
{
    discard();
}

bool Session::write(const Doc::Document &d, const QVector<int> &selection,
                    const QString &documentPath, QString *error)
{
    if (!isActive()) {
        if (error)
            *error = QStringLiteral("autosave is off");
        return false;
    }

    // Written to a sibling and renamed over the top, so a crash *during* an
    // autosave leaves the previous good autosave rather than half of a new one.
    const QString temp = m_recoveryPath + QLatin1String(".part");
    QFile::remove(temp);
    if (!Jai::save(temp, d, selection, error))
        return false;
    QFile::remove(m_recoveryPath);
    if (!QFile::rename(temp, m_recoveryPath)) {
        if (error)
            *error = QStringLiteral("could not replace %1").arg(m_recoveryPath);
        QFile::remove(temp);
        return false;
    }

    QJsonObject marker;
    marker.insert(QStringLiteral("pid"), QCoreApplication::applicationPid());
    marker.insert(QStringLiteral("documentPath"), documentPath);
    marker.insert(QStringLiteral("title"), d.title);
    marker.insert(QStringLiteral("savedAt"),
                  QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    QFile mf(m_markerPath);
    if (!mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("could not write %1").arg(m_markerPath);
        return false;
    }
    mf.write(QJsonDocument(marker).toJson(QJsonDocument::Compact));
    mf.close();
    return true;
}

void Session::discard()
{
    if (!m_recoveryPath.isEmpty())
        QFile::remove(m_recoveryPath);
    if (!m_markerPath.isEmpty())
        QFile::remove(m_markerPath);
    QFile::remove(m_recoveryPath + QLatin1String(".part"));
}

QVector<Entry> stale(const QString &dir)
{
    QVector<Entry> out;
    if (dir.isEmpty())
        return out;
    const QFileInfoList files =
            QDir(dir).entryInfoList({QStringLiteral("*%1").arg(QLatin1String(kDocumentSuffix))},
                                    QDir::Files, QDir::Time);
    for (const QFileInfo &fi : files) {
        Entry e;
        e.recoveryPath = fi.absoluteFilePath();
        e.markerPath = markerFor(e.recoveryPath);
        QFile mf(e.markerPath);
        if (!mf.open(QIODevice::ReadOnly)) {
            // A document with no marker beside it: a write that was interrupted
            // between the two. Still offered, named by its own file.
            e.title = fi.completeBaseName();
            e.savedAt = fi.lastModified();
            out.push_back(e);
            continue;
        }
        const QJsonObject o = QJsonDocument::fromJson(mf.readAll()).object();
        e.pid = qint64(o.value(QStringLiteral("pid")).toDouble());
        e.documentPath = o.value(QStringLiteral("documentPath")).toString();
        e.title = o.value(QStringLiteral("title")).toString(fi.completeBaseName());
        e.savedAt = QDateTime::fromString(o.value(QStringLiteral("savedAt")).toString(),
                                          Qt::ISODate);
        if (!e.savedAt.isValid())
            e.savedAt = fi.lastModified();
        if (e.ownerIsAlive())
            continue; // a window that is open right now, not a casualty
        out.push_back(e);
    }
    return out;
}

bool load(const Entry &e, Doc::Document *out, QVector<int> *selection, QString *error)
{
    return Jai::load(e.recoveryPath, out, selection, error);
}

void drop(const Entry &e)
{
    QFile::remove(e.recoveryPath);
    if (!e.markerPath.isEmpty())
        QFile::remove(e.markerPath);
}

} // namespace Recovery
