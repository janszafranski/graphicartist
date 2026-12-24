#pragma once

#include "doc/Doc.h"

#include <QListWidget>
#include <QTreeWidget>
#include <QVector>
#include <QWidget>

class QAbstractButton;

// The composite controls of the Layers, Pages and Transform panels — the
// `tree`, `grid` and `anchor` types of UI-SPEC §1.1.
//
// Same rule as ColourWidgets: the generated panel body declares the slot, and
// one of these drops into it. They read Doc types and emit intent; the Editor
// is never touched from here, so a tree can be shown in a test with a plain
// Doc::Page and no application around it.

/** §10.3's Layers panel layer list. Visibility and lock are real checkboxes
 *  rather than clickable icons: a checkbox is the one control every toolkit,
 *  every screen reader and every test driver already agrees about. */
class LayerTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit LayerTree(QWidget *parent = nullptr);

    /** Fill from a page. Top of the stack first, which is how a layer panel is
     *  read and the opposite of how Page::layers is stored. */
    void setPage(const Doc::Page &p);

    int currentLayerId() const;

    /** How many times setPage() has been entered while one of our own items was
     *  still inside its own setData() — i.e. how many times a rebuild has
     *  deleted the row that was notifying us. Must stay 0; see setPage(). */
    int reentrantRebuilds() const { return m_reentrantRebuilds; }

Q_SIGNALS:
    void layerActivated(int layerId);
    void visibilityChanged(int layerId, bool visible);
    void lockChanged(int layerId, bool locked);
    void nameChanged(int layerId, const QString &name);

private:
    bool m_filling = false;
    // The item currently inside its own setData(), if any, and a count of the
    // times a rebuild landed while one was. Both exist so the invariant in
    // setPage() can be asserted rather than hoped for.
    QTreeWidgetItem *m_notifying = nullptr;
    int m_reentrantRebuilds = 0;
    // What is already on screen. The panels sync on every document change,
    // including every frame of a drag, and a rebuild would delete the row the
    // user is mid-rename in. So an unchanged stack is left alone.
    QString m_shown;
};

/** §10.3's Layers panel object tree: what is on the active layer, groups
 *  expandable. Selecting here selects on the canvas and the other way round. */
class ObjectTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit ObjectTree(QWidget *parent = nullptr);

    void setLayer(const Doc::Layer &l, const QVector<int> &selection);

    /** The same tripwire as LayerTree::reentrantRebuilds(), for the same
     *  reason: how many times setLayer() has been entered while one of our own
     *  rows was still inside the call that is notifying us. Must stay 0; see
     *  setLayer(). */
    int reentrantRebuilds() const { return m_reentrantRebuilds; }

Q_SIGNALS:
    void selectionRequested(const QVector<int> &ids);
    void visibilityChanged(int nodeId, bool visible);
    void nameChanged(int nodeId, const QString &name);

private:
    bool m_filling = false;
    // Whether a row's own notification is being read right now, and a count of
    // the rebuilds that landed while one was. Same pair, same purpose, as
    // LayerTree's.
    bool m_notifying = false;
    int m_reentrantRebuilds = 0;
    QString m_shown;
};

/** §10.3's Pages panel thumbnail list. The thumbnails are rendered by
 *  Scene::paintPage, so a thumbnail cannot disagree with the canvas. */
class PageList : public QListWidget
{
    Q_OBJECT
public:
    enum class Mode { Thumbnails, List };

    explicit PageList(int thumbWidth, QWidget *parent = nullptr);

    /** Show the document's pages — or its masters, when it is editing those. */
    void setDocument(const Doc::Document &d);

    void setMode(Mode m);
    Mode mode() const { return m_mode; }

    /** Page id of the row at @a index, or 0. */
    int pageIdAt(int index) const;

Q_SIGNALS:
    void pageActivated(int index);
    void nameChanged(int pageId, const QString &name);

private:
    void refill();

    Mode m_mode = Mode::Thumbnails;
    int m_thumbWidth;
    Doc::Document m_doc;
    bool m_filling = false;
    // Rebuilding means re-rendering every thumbnail, so it only happens when
    // the pages have actually changed. A thumbnail shows the artwork, so the
    // test has to be the whole page — which value semantics make a comparison
    // rather than a hash. Cost: while the Pages panel is open, a drag
    // re-renders the thumbnails each frame.
    QVector<Doc::Page> m_shownPages;
    bool m_shownMaster = false;
    int m_shownActive = -1;
    Mode m_shownMode = Mode::List;
    bool m_everFilled = false;
};

/** §10.3's Styles panel gallery: 44px thumbnails of graphic styles, each drawn
 *  on the one neutral preview shape so they are comparable.
 *
 *  The thumbnails go through `Scene::paintNode` — the same walk the canvas
 *  uses — so a style's thumbnail cannot disagree with what applying it does,
 *  which is the same argument the page thumbnails make. */
class StyleGrid : public QListWidget
{
    Q_OBJECT
public:
    explicit StyleGrid(int cell, QWidget *parent = nullptr);

    void setStyles(const QVector<Doc::Style> &styles);
    const QVector<Doc::Style> &styles() const { return m_styles; }

    /** The style under row @a index, or nullptr. */
    const Doc::Style *styleAt(int index) const;

Q_SIGNALS:
    void styleChosen(const Doc::Style &s);

private:
    int m_cell;
    QVector<Doc::Style> m_styles;
    QVector<Doc::Style> m_shown;
};

/** §10.3's Stencils panel gallery (g. 136): a grid of stencils, each drawn as
 *  the card it actually is.
 *
 *  Its own widget rather than the Styles one because what it renders is a
 *  *stencil*, not a paint on a neutral shape — and the thumbnail has to show
 *  the hole, which is the whole of what you are choosing between. */
class StencilGrid : public QListWidget
{
    Q_OBJECT
public:
    explicit StencilGrid(int cell, QWidget *parent = nullptr);

    void setStencils(const QVector<Doc::StencilDef> &stencils);
    const QVector<Doc::StencilDef> &stencils() const { return m_stencils; }
    const Doc::StencilDef *stencilAt(int index) const;
    /** The one under the cursor, or nullptr — what Delete acts on. */
    const Doc::StencilDef *chosen() const;

Q_SIGNALS:
    void stencilChosen(const Doc::StencilDef &s);

private:
    int m_cell;
    QVector<Doc::StencilDef> m_stencils;
    QVector<Doc::StencilDef> m_shown;
};

/** §10.3's Gallery panel grid: 64px thumbnails **with names**, which is the one
 *  thing that makes it different from the three galleries beside it — a design
 *  is a thing you went looking for by name, not a style you recognise.
 *
 *  It is also the only grid in the window you can drag out of and drop onto
 *  (g. 52–53, FORMATS §36.2). Two mime types, both of them *identifiers* and
 *  not payloads: a design leaves carrying its name, and an object arrives
 *  carrying nothing at all, because the selection it came from is still the
 *  selection. An in-process drag of a document's own objects does not need a
 *  wire format, and inventing one would be a second thing to keep in step with
 *  the file. */
class DesignGrid : public QListWidget
{
    Q_OBJECT
public:
    explicit DesignGrid(int cell, QWidget *parent = nullptr);

    /** What a design being dragged onto the page carries: its name. */
    static const char *designMime();
    /** What an object being dragged off the page carries: nothing. The canvas
     *  sets this on its own drags so that the grid can tell one from a file. */
    static const char *selectionMime();

    void setDesigns(const QVector<Doc::DesignDef> &designs);
    const Doc::DesignDef *designAt(int index) const;
    /** The one selected, or nullptr — what Delete and Rename act on. */
    const Doc::DesignDef *chosen() const;

    /** One design's thumbnail at @a cell pixels square. Static, because the
     *  drag's own cursor wants the same picture and has no item to ask. */
    static QPixmap thumbnail(const Doc::DesignDef &def, int cell, qreal dpr = 1.0);

Q_SIGNALS:
    /** A click: the same gesture as the drag without the aim (UI-SPEC §9's
     *  rule — a shortcut, never the only path). */
    void designChosen(const Doc::DesignDef &def);
    /** An object was dropped on the grid. The handler stores the selection. */
    void objectDropped();

protected:
    void startDrag(Qt::DropActions supported) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    int m_cell;
    QVector<Doc::DesignDef> m_designs;
    QVector<Doc::DesignDef> m_shown;
};

/** §10.3's Brushes panel gallery: a grid of stroke previews.
 *
 *  A stencil's thumbnail is the stencil; a brush's cannot be, because a brush
 *  has no shape of its own until something is drawn with it. So the cell holds
 *  an S-stroke of the brush, built by the same `Brushes::outline` the canvas
 *  uses — which is what stops a gallery from promising a rhythm the stroke
 *  does not have. */
class BrushGrid : public QListWidget
{
    Q_OBJECT
public:
    explicit BrushGrid(int cell, QWidget *parent = nullptr);

    /** @a d is the document the My Brushes cells came out of, and it is read
     *  only while this call runs: a brush you made holds its pixels as an asset
     *  key, and a cell with no document to resolve it against would draw the
     *  grey-ribbon fallback (FORMATS §30.12). */
    void setBrushes(const QVector<Doc::BrushDef> &brushes, const Doc::Document *d = nullptr);
    const Doc::BrushDef *brushAt(int index) const;
    /** The one selected, or nullptr — what Delete acts on. */
    const Doc::BrushDef *chosen() const;
    /** Show @a name as the selected cell, if it is in the grid. */
    void select(const QString &name);

    /** One brush's stroke preview at @a cell pixels square, ready for a
     *  QIcon. Static, because the context toolbar's gallery button wants the
     *  same picture at 20px and has no grid to ask. */
    static QPixmap thumbnail(const Doc::BrushDef &b, int cell, qreal dpr = 1.0,
                             const Doc::Document *d = nullptr);
    /** What a thumbnail's stroke is drawn in: the theme's `text`, which is
     *  the one colour every theme guarantees reads on `surface-field`. */
    static QColor inkColour();

Q_SIGNALS:
    void brushChosen(const Doc::BrushDef &b);
    /** A double-click, which is g. 56's way into the brush editor — and the
     *  reason it is a *double* click is that a single one already means
     *  something here, and it is the thing you do far more often. */
    void brushEditRequested(const Doc::BrushDef &b);
    /** The theme's ink moved under cells painted in the old one. Whoever fills
     *  the grid answers with `setBrushes` again, because only it holds the
     *  document a My Brushes cell is drawn from. */
    void inkChanged();

protected:
    /** Reads the double-click straight off the item under the cursor, because
     *  `itemDoubleClicked` does not survive the gallery being rebuilt by the
     *  single click that precedes it. The implementation carries the account. */
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    int m_cell;
    QVector<Doc::BrushDef> m_brushes;
    QColor m_ink; // what the cells were last painted in
};

/** §10.3's Pressure panel chart: the profile's width along the stroke, with
 *  every sample draggable (g. 59, "pressure along the stroke; drag points to
 *  edit").
 *
 *  Not `EasingCurve`, although both are a curve in a unit box, and the
 *  difference is the whole reason this exists: an easing curve is a *cubic*
 *  with two control points off the curve, and a profile is a **list of
 *  samples** with every one of them on it (FORMATS §35). So this drags points
 *  that are the data rather than handles that shape it, and it draws the ink
 *  the profile makes underneath — which is the only honest preview, because
 *  what the user is editing is a shape of ink and not a graph.
 *
 *  The chart emits on every drag. That is deliberate and is what the panel
 *  relies on: an edit to a saved profile has to reach every stroke that names
 *  it while the mouse is still down, or the chart is a form to fill in rather
 *  than a control. */
class PressureCurve : public QWidget
{
    Q_OBJECT
public:
    explicit PressureCurve(QWidget *parent = nullptr);

    void setProfile(const Doc::PressureDef &p);
    Doc::PressureDef profile() const { return m_profile; }

    /** Drag sample @a index to @a value, 0–1, as a drag on the chart does.
     *  Exposed so a test drives the real edit path rather than a setter. */
    void dragSample(int index, qreal value);
    int sampleCount() const { return int(m_profile.samples.size()); }

Q_SIGNALS:
    void changed(const Doc::PressureDef &p);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QPointF widgetAt(int index) const;
    /** The sample nearest @a pos, or -1 when nothing is near enough. */
    int sampleNear(QPointF pos) const;

    Doc::PressureDef m_profile;
    int m_dragging = -1;
};

/** §10.3's Transform panel anchor pad: the nine points a numeric resize or
 *  rotation can hold still. */
class AnchorPad : public QWidget
{
    Q_OBJECT
public:
    explicit AnchorPad(QWidget *parent = nullptr);

    /** 0 = top-left, 4 = centre, 8 = bottom-right — the order of
     *  Editor::Anchor, which this is the picker for. */
    int anchor() const { return m_anchor; }
    void setAnchor(int index);

Q_SIGNALS:
    void anchorChanged(int index);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    int m_anchor = 0;
    QVector<QAbstractButton *> m_cells;
};
