#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

// Saved workspace layouts — UI-SPEC §11.5.
//
// A workspace is what the chrome looked like: the dock's width and group
// composition, which tab was up in each group, what was collapsed, where the
// floating panels were, the bottom dock, and which toolbars were showing. The
// widgets serialise themselves (`StudioDock::saveLayout`); this is the file
// they are kept in and the four built-ins they can be reset to.
//
// Three rules out of §11.5 that are easy to get wrong:
//
//  · **Built-ins are read-only.** Saving over one makes a copy, so the thing
//    View ▸ Workspace ▸ Default resets to cannot be edited away.
//  · **A layout is per *user*, never per document.** Opening somebody else's
//    drawing must not rearrange your window, so nothing here goes in the
//    `.jai`.
//  · **The layout in effect at exit comes back at launch**, which is a
//    different thing from Restore Last Session (g. 16) — that one is about
//    documents.
namespace Workspace {

/** The four built-ins, in §11.5's menu order. */
QStringList builtIns();

/** What a built-in name means. Empty for a name that is not one of them. */
QJsonObject builtIn(const QString &name);

/** AppConfigLocation/workspaces.json, or `$GRAPHICARTIST_CONFIG_DIR/
 *  workspaces.json` when that is set — the same override Prefs::path() takes,
 *  so a test and a side-by-side build get their own. */
QString path();

struct File
{
    /** The layout the window was in when it last closed, and the workspace it
     *  started from. The name is remembered so the menu's tick survives a
     *  restart; the layout is what is actually applied. */
    QJsonObject current;
    QString currentName;
    /** The window's own size and place at the last close,
     *  `QWidget::saveGeometry()` (JAN-981). Empty on a first run, and then
     *  the window opens at its default size. */
    QByteArray geometry;
    /** The user's own, by name. */
    QMap<QString, QJsonObject> saved;

    bool operator==(const File &o) const;
};

/** Everything in @a file. A missing or unreadable file is not an error: it is
 *  a first run, and the window opens on the Default workspace. */
File load(const QString &file);
bool save(const File &f, const QString &file);

/** The layout @a name names, user workspaces first so that a copy of a
 *  built-in can keep a name of its own choosing. Empty if unknown. */
QJsonObject layoutFor(const QString &name, const File &f);

/** Every name the menu should offer: the built-ins, then the user's. */
QStringList names(const File &f);

/** The name a Save Current… should use for @a wanted. §11.5's "saving over a
 *  built-in creates a copy": `Drawing` becomes `Drawing 2`, and then
 *  `Drawing 3`, rather than silently overwriting something read-only. */
QString nameForSaving(const QString &wanted, const File &f);

} // namespace Workspace
