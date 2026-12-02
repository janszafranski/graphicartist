#include "Recovery.h"

#include "Jai.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace Recovery {

namespace {

constexpr auto kLockSuffix = ".lock";
constexpr auto kSnapSuffix = ".jai";
constexpr auto kSideSuffix = ".json";

QString sidecarFor(const QString &snapshot)
{
    QString s = snapshot;
    s.chop(int(qstrlen(kSnapSuffix)));
    return s + QLatin1String(kSideSuffix);
}

} // namespace

QString directory()
{
    const QString dir = qEnvironmentVariable("GRAPHICSARTIST_RECOVERY_DIR");
    if (!dir.isEmpty())
        return dir;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath(QStringLiteral("recovery"));
}

bool sessionIsDead(const QString &lockPath)
{
    QLockFile probe(lockPath);
    // No wait: a live session holds its lock for its whole life, so failing
    // immediately *is* the answer rather than a timeout.
    probe.setStaleLockTime(0);
    if (!probe.tryLock(0))
        return false;
    probe.unlock();
    return true;
}

QVector<Orphan> orphans(const QString &dir, const std::function<bool(const QString &)> &isDead)
{
    QVector<Orphan> out;
    QDir d(dir);
    if (!d.exists())
        return out;

    // Walk the snapshots, not the locks. A snapshot is the thing there is to
    // recover, and its session's lock may well have gone: QLockFile removes
    // its own file when it is destroyed, so an orderly teardown that never
    // reached finish() — the application killed with its windows still up —
    // leaves the snapshot with no lock beside it at all. A missing lock is the
    // clearest evidence of a dead session there is, so it counts as one.
    for (const QFileInfo &snap :
         d.entryInfoList({QStringLiteral("*-*%1").arg(QLatin1String(kSnapSuffix))}, QDir::Files)) {
        const QString stem = snap.completeBaseName();
        const QString id = stem.left(stem.lastIndexOf(QLatin1Char('-')));
        if (id.isEmpty())
            continue;
        const QString lock = d.filePath(id + QLatin1String(kLockSuffix));
        if (QFile::exists(lock) && !isDead(lock))
            continue;

        Orphan o;
        o.snapshot = snap.absoluteFilePath();
        o.lock = QFile::exists(lock) ? lock : QString();
        o.savedAt = snap.lastModified();
        o.title = stem;

        // The sidecar is a convenience and the artwork is the point, so a
        // snapshot whose metadata is missing or unreadable is still offered —
        // just without the filename it came from.
        QFile side(sidecarFor(o.snapshot));
        if (side.open(QIODevice::ReadOnly)) {
            const QJsonObject j = QJsonDocument::fromJson(side.readAll()).object();
            o.origin = j.value(QStringLiteral("origin")).toString();
            o.title = j.value(QStringLiteral("title")).toString(o.title);
            const QString when = j.value(QStringLiteral("savedAt")).toString();
            if (const QDateTime t = QDateTime::fromString(when, Qt::ISODate); t.isValid())
                o.savedAt = t;
        }
        out.push_back(o);
    }

    // Then the locks of dead sessions with nothing left under them: a session
    // that exited without ever changing anything, or one whose snapshots have
    // been recovered already. Without this the directory accumulates a lock
    // per run for ever.
    for (const QFileInfo &lock :
         d.entryInfoList({QStringLiteral("*%1").arg(QLatin1String(kLockSuffix))}, QDir::Files)) {
        if (!isDead(lock.absoluteFilePath()))
            continue;
        const QStringList left = d.entryList({QStringLiteral("%1-*").arg(lock.completeBaseName())},
                                             QDir::Files);
        if (left.isEmpty())
            QFile::remove(lock.absoluteFilePath());
    }

    std::sort(out.begin(), out.end(),
              [](const Orphan &a, const Orphan &b) { return a.savedAt > b.savedAt; });
    return out;
}

void discard(const Orphan &o)
{
    QFile::remove(o.snapshot);
    QFile::remove(sidecarFor(o.snapshot));
    if (o.lock.isEmpty())
        return;
    const QFileInfo lock(o.lock);
    const QString id = lock.completeBaseName();
    const QStringList left = QDir(lock.absolutePath())
                                     .entryList({QStringLiteral("%1-*%2").arg(
                                                        id, QLatin1String(kSnapSuffix))},
                                                QDir::Files);
    if (left.isEmpty())
        QFile::remove(o.lock);
}

Session::Session(const QString &dir)
    : m_dir(dir.isEmpty() ? Recovery::directory() : dir)
{
    if (!QDir().mkpath(m_dir))
        return;
    m_id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    m_lock = QDir(m_dir).filePath(m_id + QLatin1String(kLockSuffix));
    m_held = std::make_unique<QLockFile>(m_lock);
    m_held->setStaleLockTime(0);
    if (!m_held->tryLock(0)) {
        // A fresh uuid collided with a live lock, which does not happen; if it
        // somehow does, the honest thing is to run without autosave rather
        // than to share another session's slot.
        m_held.reset();
        m_lock.clear();
    }
}

Session::~Session()
{
    // Deliberately *not* finish(): a destructor runs on the way out of a crash
    // handler as readily as on a clean exit, and a snapshot deleted by a crash
    // is the one thing this whole file exists to prevent. The window calls
    // finish() from closeEvent, which a crash does not reach.
    //
    // ~QLockFile does still remove the lock, which is why orphans() treats a
    // snapshot with no lock beside it as a dead session's rather than
    // requiring a stale one to be found.
}

bool Session::isActive() const
{
    return m_held != nullptr;
}

QString Session::snapshot(int slot, const Doc::Document &doc, const QVector<int> &selection,
                          const QString &origin)
{
    if (!isActive())
        return QString();
    const QString base = QDir(m_dir).filePath(QStringLiteral("%1-%2").arg(m_id).arg(slot));
    const QString snap = base + QLatin1String(kSnapSuffix);

    QSaveFile f(snap);
    if (!f.open(QIODevice::WriteOnly))
        return QString();
    f.write(Jai::write(doc, selection));
    if (!f.commit())
        return QString();

    QJsonObject side;
    side.insert(QStringLiteral("origin"), origin);
    side.insert(QStringLiteral("title"), doc.title);
    side.insert(QStringLiteral("savedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    QSaveFile s(base + QLatin1String(kSideSuffix));
    if (s.open(QIODevice::WriteOnly)) {
        s.write(QJsonDocument(side).toJson(QJsonDocument::Compact));
        s.commit();
    }
    return snap;
}

void Session::clear(int slot)
{
    if (!isActive())
        return;
    const QString base = QDir(m_dir).filePath(QStringLiteral("%1-%2").arg(m_id).arg(slot));
    QFile::remove(base + QLatin1String(kSnapSuffix));
    QFile::remove(base + QLatin1String(kSideSuffix));
}

void Session::finish()
{
    if (!isActive())
        return;
    for (const QString &name :
         QDir(m_dir).entryList({QStringLiteral("%1-*").arg(m_id)}, QDir::Files))
        QFile::remove(QDir(m_dir).filePath(name));
    m_held->unlock();
    m_held.reset();
    QFile::remove(m_lock);
}

} // namespace Recovery
