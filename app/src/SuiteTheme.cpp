#include "SuiteTheme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTimer>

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
    const QString file = path();
    QStringList want;
    for (const QString &p : {file, QFileInfo(file).absolutePath()}) {
        if (QFileInfo::exists(p))
            want << p;
    }
    const QStringList have = m_watcher->files() + m_watcher->directories();
    for (const QString &gone : have) {
        if (!want.contains(gone))
            m_watcher->removePath(gone);
    }
    for (const QString &fresh : want) {
        if (!have.contains(fresh))
            m_watcher->addPath(fresh);
    }
}

} // namespace SuiteTheme
