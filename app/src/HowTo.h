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

} // namespace HowTo
