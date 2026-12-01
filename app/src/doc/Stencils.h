#pragma once

#include "Doc.h"

#include <QStringList>
#include <QVector>

// The stencil library behind UI-SPEC §10.3's Stencils panel — docs/FORMATS.md
// §28.
//
// Every stencil here is **ours**. The guide calls them "ready-to-go, fun
// stencils" and shows a few without naming one (g. 136), so there is no list
// to match and nothing to copy; what there is is the *shape* of the feature —
// a category drop-down over a gallery of thumbnails — and a library of our own
// behind it.
//
// Each one is built from the geometry in Doc.h rather than from an asset, for
// the same reason the graphic styles are a table: a new stencil is a few lines
// and the whole library costs nothing in the binary.
namespace Stencils {

/** Every built-in stencil, in panel order. */
const QVector<Doc::StencilDef> &builtIn();

/** The categories present in @a all, in first-seen order. Pass a document's
 *  own stencils to get My Stencils alongside the built-ins. */
QStringList categories(const QVector<Doc::StencilDef> &all);
QVector<Doc::StencilDef> inCategory(const QVector<Doc::StencilDef> &all,
                                    const QString &category);

/** The built-ins plus @a documentStencils, which land in My Stencils. */
QVector<Doc::StencilDef> available(const QVector<Doc::StencilDef> &documentStencils);

const Doc::StencilDef *byName(const QVector<Doc::StencilDef> &all, const QString &name);

/** @a def as a node ready to place, its card @a width wide and in proportion.
 *  The card is opaque and light; that it *reads* as a physical card is the
 *  whole of the interface, because nothing else says the page is underneath
 *  it rather than behind it. */
Doc::Node nodeFor(const Doc::StencilDef &def, qreal width = 320);

/** g. 136's "create your own stencils by dragging objects to the Stencils
 *  tab": @a nodes' outlines cut out of a card that fits around them.
 *
 *  Returns a definition with no openings — and so one `Node::isStencil()`
 *  refuses — when the selection has no outline to cut, which is what an empty
 *  text frame or a picture amounts to here. */
Doc::StencilDef fromNodes(const QVector<Doc::Node> &nodes, const QString &name);

} // namespace Stencils
