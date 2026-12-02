#include "Migrate.h"

#include "Version.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace Migrate {
namespace {

// The spelling the application carried for one morning: the 2026-12-02 rename
// off the working name landed on it, and the correction later the same day
// added the S the product name has. It is written out here, and this is the
// only place in app/ allowed to say it — a directory already on disk is the
// one thing that still answers to it. tools/check-app-name.mjs permits the
// superseded spelling on a line naming this constant and nowhere else, so a
// regression that puts it back in App::kName is still a failed build.
constexpr const char *kLegacyNameAscii = "just a... GRAPHICartist";

/** @a current with the product name replaced by the superseded spelling.
 *
 *  QStandardPaths builds these paths out of the organisation and application
 *  names, which main.cpp sets to App::kNameAscii — both of them. Substituting
 *  the old name into the resolved path therefore reproduces exactly the path
 *  the old build resolved, without this file needing to know whether the
 *  platform spells it ~/.config/Org/App, Library/Preferences or AppData. */
QString legacyOf(const QString &current)
{
    QString s = current;
    s.replace(QString::fromUtf8(App::kNameAscii), QString::fromUtf8(kLegacyNameAscii));
    return s;
}

void carry(const QString &current)
{
    if (current.isEmpty())
        return;
    const QString legacy = legacyOf(current);
    if (legacy == current)
        return; // the name is not in the path, so there is nothing to carry
    if (moveDirectory(legacy, current)) {
        qInfo().noquote() << "carried settings forward from" << legacy << "to" << current;
        // The organisation level of the path is now an empty directory of the
        // old name. rmdir only removes an empty one, so a directory with
        // anything else under it — another application of the suite — stays.
        QDir().rmdir(QFileInfo(legacy).absolutePath());
    }
}

} // namespace

bool moveDirectory(const QString &legacy, const QString &current)
{
    if (QFileInfo::exists(current) || !QFileInfo(legacy).isDir())
        return false;
    QDir().mkpath(QFileInfo(current).absolutePath());
    if (QDir().rename(legacy, current))
        return true;
    // Not fatal: the application starts with its defaults, and the old
    // directory is still there to be copied across by hand. Worth saying out
    // loud, though, because the symptom on its own looks like lost settings.
    qWarning().noquote() << "could not carry settings forward from" << legacy << "to" << current;
    return false;
}

void legacyDirectories()
{
    carry(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    carry(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
}

} // namespace Migrate
