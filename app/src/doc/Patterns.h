#pragma once

#include "Doc.h"

#include <QStringList>
#include <QVector>

// The vector pattern library behind UI-SPEC §7.14's Fill tool and §10.3's
// Swatch panel — docs/FORMATS.md §13.11.
//
// Every pattern here is **ours**. The guide names six families (brick, tile,
// dot, screen, line, hatch) and shows a gallery of them (g. 106), so there is
// a shape of a feature to match and no list of artwork to copy — which is the
// clean-room rule landing in our favour again, as it did for §D's brushes.
//
// A pattern is **geometry**, not a bitmap, for the same reason a brush is: a
// tile made of paths is something the canvas can draw crisply at 800%, an SVG
// can say in one `<pattern>`, a PDF and an EPS can tile, and a recolour is two
// swatches rather than a pixel operation.
//
// The one structural difference from `Brushes` is where a definition lives. A
// stroke names its brush and the library resolves it; a pattern **fill carries
// its own tile** (`Doc::Pattern`). That is because §7.14 #8–#11 scale, space,
// rotate and recolour per object: a shared definition would have had to be
// copied on the first edit anyway, and a paint that carries its tile is a paint
// `Doc::Paint::brush()` can render with nothing else in hand. So this namespace
// is where a tile is *copied from*, not where one is looked up.
namespace Patterns {

/** Every built-in pattern, in gallery order. */
const QVector<Doc::Pattern> &builtIn();

/** The pattern the Fill tool's Vector type opens on. */
QString defaultName();

/** The categories of the Swatch panel's Vector gallery, in the order it shows
 *  them. Two of them are not lists of built-ins: Document is computed from the
 *  drawing and My Patterns comes out of it. */
QStringList panelCategories();

/** The patterns @a category holds, given @a d for the two categories that are
 *  the document's rather than the library's. */
QVector<Doc::Pattern> forCategory(const Doc::Document &d, const QString &category);

/** The built-ins plus @a documentPatterns, which land in My Patterns. */
QVector<Doc::Pattern> available(const QVector<Doc::Pattern> &documentPatterns);
QVector<Doc::Pattern> available(const Doc::Document &d);

const Doc::Pattern *byName(const QVector<Doc::Pattern> &all, const QString &name);

/** What @a name means in @a d — the built-in library first, then the
 *  document's own My Patterns — or nullptr for a name neither has.
 *
 *  Only the panels ask. Nothing in the renderer does, and that is the point of
 *  a pattern fill carrying its tile: a drawing from a build with a different
 *  library still paints exactly as it was saved. */
const Doc::Pattern *resolve(const QString &name, const Doc::Document *d);

/** The patterns the drawing actually uses, in first-seen order — the Document
 *  category, computed exactly like the document palette.
 *
 *  Taken from the fills themselves and not from a name list, so a pattern
 *  whose library entry has since gone still appears here. */
QVector<Doc::Pattern> used(const Doc::Document &d);

/** §7.14's custom pattern: @a nodes' own outlines as a tile, scaled so their
 *  combined bounds becomes the tile.
 *
 *  A tile has an ink and a paper and no more, so this is a **reduction** and
 *  says so: each node contributes its outline filled when it had a fill and
 *  stroked when it had a stroke, and whatever colours it was wearing are
 *  dropped in favour of the fill's own two. The alternative — a tile that
 *  carried a palette — would have made Recolour mean nothing.
 *
 *  @a box is the extent that becomes the tile, in the same world space the
 *  nodes' transforms are in — null for their combined bounds, which is what
 *  the Swatch panel's own Add means by "tile the selection". g. 166's Make
 *  Vector Fill passes the Export Overlay's rectangle instead, because there
 *  the tile is the region somebody aimed and not the ink that happens to be
 *  inside it: two shapes in the corner of a wide region tile wide, with the
 *  paper they were given. Geometry that leaves @a box is kept rather than
 *  clipped — `Doc::Pattern::image` draws the eight neighbouring tiles anyway,
 *  so what goes out of one edge arrives back through the other, which is the
 *  same seam-free construction a built-in tile relies on. */
Doc::Pattern fromNodes(const QVector<Doc::Node> &nodes, const QString &name,
                       const QRectF &box = QRectF());

/** @a p as it should look in a gallery cell @a side pixels across: the same
 *  tile with the pitch brought down to about a third of the cell, so a cell
 *  shows a pattern rather than a crop of one. */
Doc::Paint swatch(const Doc::Pattern &p, int side);

} // namespace Patterns
