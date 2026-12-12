#pragma once

#include "Doc.h"

#include <QStringList>
#include <QVector>

// The Gallery's design library — FEATURE-PARITY §C's "gallery of ready-made
// objects, drag onto page, add your own" (g. 52) and UI-SPEC §10.3's Gallery
// panel. docs/FORMATS.md §36.
//
// Every design here is **ours**. The guide names the folders — Clipart, Home,
// Office, School, ShapeArt and Web — and one category inside one of them
// ("like Animals"); it names no design and shows none large enough to copy.
// So the folders are the guide's, the categories and the artwork are not, and
// what is being matched is the shape of the feature: a folder over a category
// over a grid of named thumbnails, dragged onto the page, with a My Designs
// section you can put your own work in.
//
// A design is **geometry, not an asset**, for exactly the reasons §30 gives
// for the brushes and §28 for the stencils: one definition the canvas, both
// vector exporters, the printer and the thumbnail all read, resolution
// independent by construction, and a library that costs nothing in the binary.
namespace Gallery {

/** The six built-in folders in panel order, then `My Designs` — which is last
 *  because it is the document's and not the library's, and it is in the list
 *  even when it is empty so that there is somewhere to drop an object. */
QStringList folders();

/** The name of the folder a design of your own goes in. */
QString myFolder();

/** Every built-in design, in panel order. */
const QVector<Doc::DesignDef> &builtIn();

/** The built-ins plus @a documentDesigns, which land in My Designs. This is
 *  the library every lookup below should be given. */
QVector<Doc::DesignDef> available(const QVector<Doc::DesignDef> &documentDesigns);
QVector<Doc::DesignDef> available(const Doc::Document &d);

/** The categories @a all holds for @a folder, in first-seen order. */
QStringList categories(const QVector<Doc::DesignDef> &all, const QString &folder);

/** The designs in @a folder and @a category, filtered by @a search when it is
 *  not empty.
 *
 *  Search looks at the name, the category and the folder, and it **ignores the
 *  folder and category selection** while it is being typed: a search that only
 *  looked inside the drawer you had open would be a search that cannot find
 *  anything you do not already know the location of. */
QVector<Doc::DesignDef> shown(const QVector<Doc::DesignDef> &all, const QString &folder,
                              const QString &category, const QString &search = QString());

const Doc::DesignDef *byName(const QVector<Doc::DesignDef> &all, const QString &name);

/** What @a name means in @a d — the built-in library first, then the document's
 *  own My Designs — or nullptr for a name neither has.
 *
 *  Built-ins first, so a document cannot shadow one by reusing its name: two
 *  thumbnails in the same drawing saying "Oak" and placing different artwork
 *  is a worse outcome than a design of yours that has to be renamed. */
const Doc::DesignDef *resolve(const QString &name, const Doc::Document *d);

/** @a def as a node ready to place, @a width wide and in proportion, centred
 *  on @a at.
 *
 *  The library's artwork is stored in a unit box, so this is where a design
 *  becomes a size on the page — and why dropping one at 25% zoom gives the
 *  same object as dropping it at 400%. */
Doc::Node nodeFor(const Doc::DesignDef &def, QPointF at, qreal width = 180);

/** g. 53's "drag the object from the page and drop it onto the gallery":
 *  @a nodes as a design named @a name in @a category of My Designs.
 *
 *  The nodes arrive in **world space** and are normalised into the unit box on
 *  the way in, so a design made from something you had scaled up on the page
 *  comes back at the gallery's own size like every other one. One node is
 *  stored as itself; several are grouped, because a design is one thing you
 *  drag out.
 *
 *  Returns a definition with an empty name when there is nothing to store. */
Doc::DesignDef fromNodes(const QVector<Doc::Node> &nodes, const QString &name,
                         const QString &category);

} // namespace Gallery
