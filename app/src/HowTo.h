#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// The How-To panel's recipes — UI-SPEC §10.3's How-To table, decided in §16.6.
//
// Not the user guide and not a tutorial. Each recipe is one job somebody came
// to this application to do, in the fewest steps that do it, and — where there
// is one — the **menu path** of the command it is about. The panel's Do It
// button triggers that item, so a recipe is a thing you can read *and* a thing
// you can run, which is what makes it worth having over a page of the manual.
//
// The steps are written out here rather than generated. A step that said
// "trigger the item whose path is Tools ▸ Roughen…" would be a worse sentence
// than "Tools ▸ Roughen, then drag Displacement until the edge looks drawn
// rather than printed", and the sentence is the whole product.
//
// Nothing here is Serif's wording. docs/CLEAN-ROOM.md forbids shipping their
// help text, and this is the one panel in the window whose entire content
// would otherwise be exactly that, so every recipe was written from the tool
// it describes — §16.6 says so at more length.
namespace HowTo {

/** One picture in a recipe (JAN-1005, PAGEdesigner's JAN-998): the part of the
 *  window a step points at, cut out of the real window with the thing to
 *  click ringed in the theme's accent.
 *
 *  The pictures are *captured*, not drawn — `graphicartist --howto-shots`
 *  stages @a target in a live window and photographs it, once per theme — so
 *  when the window changes, `tools/howto-shots.sh` again is the whole of
 *  keeping them true. @a target is what that capture stages:
 *
 *    menu:<§3 menu path>        the menu open on that item, submenus cascaded
 *    tool:<slot>[/<member>]     the tool column round that tool, its flyout
 *                               open on @a member when one is named
 *    panel:<panel name>         the Studio group with that panel up */
struct Shot
{
    /** `<topic>-<n>`, counting from 1 — the file's name without the theme. */
    QString key;
    /** The step it sits under, counting from 0. */
    int step = 0;
    QString target;
};

/** Where in How-To a part of the window is explained: a recipe, and the step
 *  in it, counted from 0, or -1 for the recipe as a whole. */
struct Place
{
    QString topic;
    int step = -1;

    bool isNull() const { return topic.isEmpty(); }
};

struct Topic
{
    QString id;
    /** The branch in the Topics tree — "Starting out", "Text"… */
    QString group;
    QString title;
    /** The numbered steps, in order. */
    QStringList steps;
    /** The UI-SPEC §3 menu path Do It triggers, or empty when the recipe is
     *  about a *tool* and there is no menu item to run. */
    QString action;
    QStringList keywords;
    /** At least one per recipe, in step order. */
    QVector<Shot> shots;

    bool isNull() const { return id.isEmpty(); }
};

/** Every recipe, in the tree's order. */
const QVector<Topic> &topics();
/** The groups, in order. */
QStringList groups();
/** The recipes in @a group. */
QVector<Topic> topicsIn(const QString &group);
Topic topic(const QString &id);
/** The recipes whose title, group, steps or keywords contain every word of
 *  @a query. Empty for an empty query — "everything" is what the unfiltered
 *  tree already shows. */
QVector<Topic> search(const QString &query);

/** The resource a shot is compiled in as — `:/assets/howto/<key>-dark.png` or
 *  `-light.png`. */
QString shotPath(const QString &key, bool dark);

// ------------------------------------------------------------ in context ---
// What How-To turns to when something is clicked (JAN-1005, PAGEdesigner's
// JAN-1003 e). Every tool slot, every flyout member, every Studio panel and
// every menu title has one; the suite fails on one that does not.

/** The recipe for a drawing-toolbar tool. @a slot is the slot a flyout member
 *  belongs to, whose recipe it takes if it has none of its own. Empty if none. */
QString topicForTool(const QString &tool, const QString &slot = QString());
/** The recipe for a Studio or bottom-dock panel, by its spec name. */
QString topicForPanel(const QString &panel);
/** The recipe for a menu-bar title — "File", "Arrange". */
QString topicForMenu(const QString &menu);
/** topicForTool, with the step whose picture shows that tool when it has one. */
Place placeForTool(const QString &tool, const QString &slot = QString());
/** topicForPanel, with the step whose picture shows that panel. */
Place placeForPanel(const QString &panel);
/** The recipe and step for a menu command, by its §3 path: the recipe whose
 *  picture shows it, else the one whose Do It runs it, else its menu's. */
Place placeForCommand(const QString &path);

} // namespace HowTo
