#include "Fonts.h"

#include <QDir>
#include <QFontDatabase>
#include <QSet>

namespace Fonts {
namespace {

QStringList g_families;

} // namespace

int loadBundled()
{
    g_families.clear();

    const QDir dir(QStringLiteral(":/assets/fonts"));
    const QStringList files =
            dir.entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files,
                          QDir::Name);
    if (files.isEmpty()) {
        // Not fatal, and not silent either. The only way this happens is a
        // target built without the fonts resource, and a font picker that is
        // suddenly 64 families shorter deserves a line in the log rather than
        // a bug report about missing fonts.
        qWarning("fonts: :/assets/fonts is empty — no bundled faces registered");
        return 0;
    }

    QSet<QString> families;
    int loaded = 0;
    for (const QString &file : files) {
        const QString path = dir.filePath(file);
        const int id = QFontDatabase::addApplicationFont(path);
        if (id < 0) {
            qWarning("fonts: Qt refused %s", qPrintable(file));
            continue;
        }
        ++loaded;
        const QStringList added = QFontDatabase::applicationFontFamilies(id);
        for (const QString &f : added)
            families.insert(f);
    }

    g_families = QStringList(families.cbegin(), families.cend());
    g_families.sort(Qt::CaseInsensitive);
    return loaded;
}

QStringList bundledFamilies()
{
    return g_families;
}

} // namespace Fonts
