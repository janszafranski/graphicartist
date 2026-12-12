#pragma once

#include "Doc.h"

#include <QStringList>
#include <QVector>

// The graphic style library behind UI-SPEC §10.3's Styles panel and Format ▸
// Graphic Style — docs/FORMATS.md §20.
//
// Every style here is ours, built out of the effect schema in Effects.h and
// the paints in Doc.h. That is the point of the clean-room rule working in our
// favour for once: a style is a handful of numbers, so the library is a table
// rather than a pile of assets, and a new category is a few lines.
//
// The categories are the eight §10.3 names. Subcategory is free text and the
// panel reads whatever the table declares, so neither list is hard-coded in a
// widget.
namespace Styles {

/** Every built-in style, in panel order. */
const QVector<Doc::Style> &builtIn();

/** The categories present in @a all, in first-seen order. Pass a document's
 *  own styles to get My Styles alongside the built-ins. */
QStringList categories(const QVector<Doc::Style> &all);
QStringList subcategories(const QVector<Doc::Style> &all, const QString &category);
QVector<Doc::Style> inCategory(const QVector<Doc::Style> &all, const QString &category,
                               const QString &subcategory = QString());

/** The built-ins plus @a documentStyles, which land in the My Styles
 *  category. */
QVector<Doc::Style> available(const QVector<Doc::Style> &documentStyles);

/** The style called @a name, or nullptr. */
const Doc::Style *byName(const QVector<Doc::Style> &all, const QString &name);

/** Write @a s onto @a n and record the link. Only the parts @a s declares are
 *  touched, so a Shadows style over a red object leaves it red. */
void applyTo(Doc::Node &n, const Doc::Style &s);

/** §10.3's Add Style from Selection: @a n's own appearance as a style. Captures
 *  all three parts, because a style made from an object is meant to reproduce
 *  that object. */
Doc::Style fromNode(const Doc::Node &n, const QString &name);

/** How many objects in @a d wear @a name. Under the recipe model that is the
 *  whole of what "uses this style" can mean — the label is the only link there
 *  is — and it is what §10.3's Style Manager counts in its Objects column and
 *  what Re-apply is about to write over. Pages and masters, groups included. */
int wearers(const Doc::Document &d, const QString &name);

/** The neutral shape the panel's 44px thumbnails are drawn on (§10.3), as a
 *  node ready to render at @a size. One definition, so every thumbnail in the
 *  gallery is comparable. */
Doc::Node previewNode(const Doc::Style &s, QSizeF size);

/** §10.3's two panel sliders, which are not a style but an adjustment applied
 *  over whatever the object already has: they add, replace or remove exactly
 *  one Bevel and one Feather in the object's stack. 0 removes. */
void setBevelAmount(Doc::Node &n, qreal amount);
void setFeatherEdge(Doc::Node &n, qreal pixels);
/** What those sliders should read for @a n — 0 when it has no such effect. */
qreal bevelAmount(const Doc::Node &n);
qreal featherEdge(const Doc::Node &n);

} // namespace Styles
