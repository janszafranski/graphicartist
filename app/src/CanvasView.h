#pragma once

#include "doc/Curve.h"
#include "doc/Doc.h"
#include "doc/Editor.h"
#include "doc/ShapeBuild.h"
#include "render/Flood.h"
#include "render/Handles.h"
#include "render/Snapping.h"
#include "render/Viewport.h"

#include <QSet>
#include <QStringList>
#include <QPixmap>
#include <QWidget>

class QContextMenuEvent;
class QMimeData;
class QMouseEvent;
class QTabletEvent;
class QTimer;

#include <functional>

// The canvas: §12 of the UI spec, and the frame order in FORMATS §9.
//
// This is where the three coordinate spaces meet, so they are named apart
// everywhere: `doc*` is document pixels, `screen*`/`pos` is widget-logical
// pixels, and nothing above this widget thinks about device pixels at all.

class Ruler : public QWidget
{
public:
    Ruler(Qt::Orientation orientation, QWidget *parent = nullptr);

    /** The mapping the canvas is using, so the numerals are real. @a scale is
     *  the document's drawing scale in ruler units per page unit (g. 20) — 1
     *  for an unscaled drawing, 50 for one page centimetre to half a metre. */
    void setViewport(qreal zoom, qreal docAtZero, Geom::Unit unit, qreal pageExtent,
                     qreal scale = 1);
    void setCursor(int pos);

    /** §12.1's ruler origin, in document pixels: where this ruler's zero sits.
     *  The numerals are measured from here and the page band is not, because
     *  the page does not move when the origin does. View state, owned by the
     *  window — see MainWindow::setRulerOrigin for why it is not the
     *  document's. */
    void setOrigin(qreal docAtZero);
    qreal origin() const { return m_origin; }

    // The two gestures §12.1 puts on a ruler. Both are reported in **global**
    // coordinates and the window maps them onto the canvas: a guide drag
    // starts on this widget and finishes on another one, so the position that
    // matters is not in either widget's own space, and a ruler that converted
    // for itself would have to know what it is next to.
    std::function<void(QPoint globalPos, Qt::KeyboardModifiers mods, bool finished)> onGuideDrag;
    std::function<void(QPoint globalPos)> onContextMenu;

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;

private:
    Qt::Orientation m_orientation;
    qreal m_zoom = 1;
    qreal m_doc0 = 0;
    qreal m_pageExtent = 0;
    Geom::Unit m_unit = Geom::Unit::Mm;
    qreal m_scale = 1;
    qreal m_origin = 0;
    int m_cursor = -1;
    bool m_pulling = false;
};

/** §12.1's corner box, where the two rulers meet: drag it to move the origin,
 *  double-click it to put the origin back.
 *
 *  Its own widget rather than an event filter on the plain QWidget it used to
 *  be, so the two gestures are declared where the thing they do is named — and
 *  so the test can drive them without reaching through MainWindow's filter. */
class RulerCorner : public QWidget
{
public:
    explicit RulerCorner(QWidget *parent = nullptr);

    /** Each move reports the step since the last one, in widget pixels, so the
     *  window can convert it at the zoom it is showing. */
    std::function<void(QPoint step)> onDrag;
    std::function<void()> onReset;

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;

private:
    QPoint m_last;
    bool m_dragging = false;
};

class CanvasView : public QWidget
{
    Q_OBJECT
public:
    explicit CanvasView(Editor *editor, QWidget *parent = nullptr);

    /** The page's rectangle in widget coordinates. */
    QRect pageRect() const;

    void setShowGrid(bool on);
    void setShowMargins(bool on);
    bool showGrid() const;
    bool showMargins() const { return m_margins; }
    void setShowGuides(bool on);

    /** §12.3's dynamic guides: whether the line a snap caught is *drawn*
     *  during the drag. Separate from whether snapping happens at all, which
     *  is `Document::snap.enabled` and lives in §12.5's Snap toggle — one
     *  switch for the behaviour and one for its feedback, because turning the
     *  dashed lines off is not the same request as turning snapping off. */
    void setShowDynamicGuides(bool on);
    bool showDynamicGuides() const { return m_dynamicGuides; }

    /** §12.2's `View ▸ Pasteboard`: whether the band around the page is drawn
     *  as a pasteboard at all. Off leaves the page standing on
     *  `--surface-sunken` with no board around it. It does not hide what is
     *  parked out there — the item toggles the pasteboard, not the objects on
     *  it. */
    void setShowPasteboard(bool on);
    bool showPasteboard() const { return m_pasteboard; }

    /** §12.1's guide gesture while it is still a gesture.
     *
     *  A guide being pulled off a ruler, or dragged on the canvas, is drawn
     *  from here and is **not** in the document yet: the Editor is told once,
     *  on release. That is what makes one gesture one undo entry whose text
     *  says what the gesture actually did — a live edit followed by a delete
     *  would be two entries, or one labelled "Move Guide" that deleted
     *  something.
     *
     *  @a existing is the guide the preview stands in for, which is hidden
     *  while it is being dragged, or 0 for one that does not exist yet. */
    void setGuidePreview(bool active, bool vertical, qreal at, int existing = 0);

    /** The guide under @a screenPt — within §12.4's grab distance — or 0. */
    int guideAt(QPointF screenPt) const;

    // --------------------------------------------- §4 item 18's overlays ---

    /** Where an overlay actually sits, which is its own rect once it has one
     *  and the page until then: an overlay that first appeared as a dot in
     *  the corner would be a control nobody could find. */
    QRectF overlayRect(Editor::OverlayKind kind) const;
    /** The overlay being dragged, drawn in place of the document's own while
     *  the gesture is live — same reason as setGuidePreview. */
    bool overlayDragActive() const { return m_overlayDrag; }

    /** §8's and §9's **Export overlay** selection: whether an overlay is the
     *  selected thing, and which one.
     *
     *  It is held here and not in the editor's `selection()` because an
     *  overlay is not a node — it has no id to put in that list, and
     *  everything that reads it (align, group, delete, style) would then have
     *  to learn about a member that is not an object. What the two have in
     *  common is only that one of them is what the context toolbar is about,
     *  which is why they are **exclusive**: selecting an overlay clears the
     *  object selection and selecting an object clears the overlay. That is
     *  what makes the delete key answerable — with both live at once, Delete
     *  would have had to guess between hiding a region and deleting artwork. */
    bool overlaySelected() const { return m_overlaySel; }
    Editor::OverlayKind selectedOverlay() const { return m_overlaySelKind; }
    /** Select @a kind, which turns it on if it was off: a selection you cannot
     *  see is the one state this must not get into. Clears the objects. */
    void selectOverlay(Editor::OverlayKind kind);
    void clearOverlaySelection();

    /** Delete's canvas half: the two selections `Editor::deleteSelection` has
     *  no way to see — the Node tool's selected *nodes*, and the overlay above.
     *  @returns true when it acted, false when Delete means the document
     *  selection and the caller is to ask the editor instead.
     *
     *  Public because `Edit ▸ Delete` has to come through here too, and not
     *  only the key. `Del` is a **window** shortcut (§3.1) and a QShortcut is
     *  matched before the focus widget ever sees the key, so on an active
     *  window — which is every window a user has — `keyPressEvent` below is
     *  never reached for it and the menu item is the only path there is. With
     *  the item going straight to the editor, Delete did nothing at all to a
     *  selected region and silently deleted the whole *object* out from under
     *  a node edit (JAN-813). */
    bool deleteOwnSelection();

    /** g. 166's Make Bitmap Fill and Make Vector Fill, over the selected
     *  overlay's region: the area becomes a fill in the document's own library
     *  and the active Fill swatch, so the next object drawn wears it.
     *
     *  Here rather than in the window because both of §8's and §9's paths into
     *  it need it, and because the *active* swatch is the canvas's (FORMATS
     *  §34.3). @returns false when there was nothing to make a fill out of.
     */
    bool makeBitmapFillFromOverlay();
    bool makeVectorFillFromOverlay();

    /** §8's Export and §9's Export button: the window's `Export ▸ Picture…`,
     *  because a dialog belongs to the window. A seam rather than a signal for
     *  the same reason `onHint` is one — the test sets it to count the asks. */
    std::function<void()> onExportOverlay;

    /** §7.23 #1's Mode, changed from the object bar rather than from the row:
     *  the two rows that show it have to follow, and the canvas does not know
     *  where they are. Same arrangement as onExportOverlay above. */
    std::function<void()> onReplicateModeChanged;

    /** Where a guide dragged to @a docPt should actually land, on its own axis
     *  only — a vertical guide has no y to catch on. One definition, because
     *  the window asks it for a guide coming off a ruler and the canvas asks
     *  it for one already on the page, and two copies of a snap rule drift.
     *  @a suspended is §12.3's Alt. */
    qreal snapGuide(bool vertical, QPointF docPt, bool suspended) const;

    /** §12.3: whether this drag is currently holding `Alt`, which suspends
     *  snapping. Read at the moment the snap is asked for and not at the
     *  moment the drag began, so it suspends and resumes *within* one drag —
     *  the only reading that is any use, because you reach for Alt after the
     *  thing you are dragging has already caught on something. */
    static bool snapSuspended(Qt::KeyboardModifiers mods) { return mods & Qt::AltModifier; }

    // ----------------------------------------------------- smart sizing ---

    /** UI-SPEC §7.2 #8 and §7.4 #9's Smart Sizing, as the context rows' toggle
     *  leaves it. The state lives here rather than in the document because it
     *  is a property of the *gesture* — like Show connection points, it changes
     *  what the next drag means and nothing about what is on the page. One
     *  copy, because the spec puts the toggle on two rows and §8's Multiple
     *  selection overlay puts it on a third. */
    bool smartSizing() const { return m_smartSizing; }
    void setSmartSizing(bool on);

    /** The toggle as the current gesture sees it: the sticky state, flipped
     *  while `Alt` is down — "enabled from the context toolbar, or by holding
     *  Alt before a normal resize" (guide p. 68), and *toggles* rather than
     *  forces, which is what §7.2 #8's note says and is also the only reading
     *  under which Alt is any use once the toggle is already on.
     *
     *  Alt is free to mean this on a handle drag: §12.3's Alt suspends snapping
     *  and g. 24's steps through the stack under the pointer, and neither a
     *  scale nor a rotate drag consults either. */
    bool smartSizingActive() const { return m_smartSizing != m_altHeld; }

    /** The selection frame as it would be painted now, Smart Sizing's dashed
     *  appearance included. The suite reads this; the canvas paints from it. */
    Handles::Frame selectionFrame() const;

    /** Guide p. 69 steps 2–3: "DrawPlus will pick a particular object for smart
     *  sizing, but you can change it" by selecting "another object in the
     *  bounding box". The member whose own handles a Smart Sizing drag uses and
     *  whose size the drag's proportions are measured against — the one picked
     *  last (the guide does not say which it picks, and the last one you added
     *  is the one you were just looking at) until a click inside the selection
     *  re-picks it. 0 whenever the mode is not doing anything: off, or fewer
     *  than two objects selected. */
    int primaryMember() const;

    /** The active tool, as a spec tool id. Unknown ids leave the canvas inert
     *  rather than guessing at a behaviour. */
    void setTool(const QString &toolId);
    QString tool() const { return m_toolId; }

    /** What the canvas is showing, in document coordinates — the camera a new
     *  Presentation slide frames (§7.32). */
    QRectF visibleDocRect() const;

    /** Zoom and pan so @a docRect fills the canvas: how choosing a slide moves
     *  the camera, and the same call the preview's Pan + Zoom interpolates. */
    void showDocRect(const QRectF &docRect);

    const Viewport &viewport() const { return m_vp; }
    /** The document point at the middle of the window — where a panel that
     *  places an object should put it, so it lands where you are looking. */
    QPointF viewCentreDoc() const { return m_vp.screenToDoc(QRectF(rect()).center()); }
    qreal zoom() const { return m_vp.zoom; }
    void setZoom(qreal z);
    void zoomBy(qreal factor, QPointF screenAnchor);
    void fitPage();
    void fitWidth();
    void fitSelection();

    // -------------------------------------------------- gradients on canvas ---

    /** The node whose gradient axis the Fill tool is showing handles for, or 0.
     *  That is the first selected node with a gradient fill, and only while the
     *  Fill tool is active — a gradient is edited where it is drawn. */
    int gradientTarget() const;

    /** The axis's two ends in widget coordinates, for the handles and for the
     *  test. Returns false when there is no gradient to show — and for the three
     *  patch kinds, which have a fill *path* and no axis: those answer
     *  `gradientCorners` instead. */
    bool gradientHandles(QPointF *from, QPointF *to) const;

    /** A patch fill's corners in widget coordinates, in the order the paint
     *  carries them, so handle *i* is stop *i*'s colour. Empty for every other
     *  kind (FORMATS §13.16). */
    QVector<QPointF> gradientCorners() const;

    /** The style new shapes are created with, and what the Fill tool applies. */
    Doc::Paint fillPaint() const { return m_fill; }
    Doc::Stroke strokeStyle() const { return m_stroke; }

    /** The fill a shape gets before anyone has chosen one. Named rather than
     *  written twice: picking a swatch deliberately outlives the document it
     *  was picked in, so the suite's reset() has to put this back, and a
     *  second copy of the colour is a copy that drifts. */
    static Doc::Paint defaultFill() { return Doc::Paint::solid(QColor(0x3f, 0x8e, 0xf0)); }

    /** Pen pressure for the stroke being drawn, 0..1 — §K's Tablet page.
     *
     *  Set from tabletEvent() for every point of a real pen stroke, and
     *  directly by the test, which cannot manufacture a tablet device. The
     *  stroke keeps the *mean* pressure over its own samples and applies
     *  Prefs::widthFactor to its width when it is committed: a path in this
     *  document carries one width, so pressure varies the width of each
     *  stroke rather than the width along one. Said plainly in the dialog
     *  too, because a tapering stroke is what people will expect. */
    void setPenPressure(qreal pressure);
    /** The mean pressure of the stroke in progress, or -1 when none has been
     *  reported — which is what a mouse looks like. */
    qreal penPressure() const;

    /** Pen tilt for the stroke being drawn, 0 upright and 1 laid right over —
     *  §G's Pressure panel Tilt toggle, and the one thing in that box that had
     *  nothing behind it.
     *
     *  Accumulated and applied exactly as the pressure is, and for the same
     *  reason: one width per path means the stroke keeps the *mean* lean over
     *  its own samples. Set from tabletEvent() for a real pen, and directly by
     *  the test, which cannot manufacture a tablet device. Whether it does
     *  anything is `Prefs::Settings::tilt`, which is the panel's toggle. */
    void setPenTilt(qreal tilt);
    /** The mean tilt of the stroke in progress, or -1 when none has been
     *  reported — a mouse, and also a pen that reports no tilt at all. */
    qreal penTilt() const;
    void setFillPaint(const Doc::Paint &p);
    void setStrokeStyle(const Doc::Stroke &s);

    // ------------------------------------------------------------ the pen ---

    /** UI-SPEC §7.5's Creation Mode. Smooth drags handles out of each click,
     *  Line makes every node a corner, Smart leaves the clicks alone and fits
     *  smooth handles to the finished curve. */
    enum class PenMode { Smooth, Smart, Line };
    void setPenMode(PenMode m) { m_penMode = m; }
    PenMode penMode() const { return m_penMode; }

    /** Close and commit whatever the pen is drawing — the Close Curve button
     *  in the pen's own context toolbar. */
    void closePenCurve();
    bool penActive() const { return m_penActive; }

    // -------------------------------------------------------- the text ---
    // The caret lives here rather than on the document: it is a view concern,
    // and putting it in the snapshot would make moving the caret undoable.

    /** The text object being edited on canvas, or 0. */
    int textNode() const { return m_textNode; }
    int textCaret() const { return m_caret; }
    int textAnchor() const { return m_anchor; }
    bool hasTextSelection() const { return m_textNode && m_caret != m_anchor; }

    /** Start editing @a id with the caret at flat index @a at. */
    void beginTextEdit(int id, int at);
    /** Stop editing. An object with no characters in it is removed, because a
     *  text object you cannot see is a trap. */
    void endTextEdit();

    /** The style the next text object is created with, and what the text tools
     *  apply when nothing is selected. */
    Doc::CharFmt textFormat() const { return m_charFmt; }
    void setTextFormat(const Doc::CharFmt &f) { m_charFmt = f; }

    /** Character formatting from a toolbar: the selected characters when there
     *  is a selection, the whole object being edited, or every selected text
     *  object — in that order, which is what the user means in each case. */
    void applyTextFormat(const QString &what, const std::function<void(Doc::CharFmt &)> &fn);
    void applyTextParaFormat(const QString &what, const std::function<void(Doc::ParaFmt &)> &fn);
    /** The format the toolbar should be showing. */
    Doc::CharFmt currentTextFormat() const;
    Doc::ParaFmt currentTextParaFormat() const;

    /** Preset Text Paths (§7.28 #15): give the selected text a ready-made
     *  baseline of @a preset — "arch", "arc", "circle" or "wave". */
    bool applyTextPathPreset(const QString &preset);

    // ------------------------------------------------------- pictures ---

    /** §7.30 #1's two placement modes. Drag sizes the frame; Click drops the
     *  picture at its natural size. */
    enum class Placement { Drag, Click };
    void setPicturePlacement(Placement p) { m_placement = p; }
    Placement picturePlacement() const { return m_placement; }

    /** §7.30 #3's Picture List: the files the tool will place, in order. Each
     *  placement consumes the first, so a multi-select import is placed one
     *  click at a time rather than all on top of each other. */
    void setPendingPictures(const QStringList &paths);
    QStringList pendingPictures() const { return m_pending; }

    /** §7.30 #2. Applies to the next placement, not to what is already on the
     *  page — that is §8's Link/Embed. */
    void setPictureEmbeds(bool embed) { m_pictureEmbed = embed; }
    bool pictureEmbeds() const { return m_pictureEmbed; }

    /** §7.20 #1. Crop edits the picture's own crop rectangle; Clip puts a live
     *  outline on whatever is selected, picture or not. */
    enum class CropMode { Crop, Clip };
    void setCropMode(CropMode m) { m_cropMode = m; }
    CropMode cropMode() const { return m_cropMode; }

    /** The Pencil tool's Smoothness slider, 0–100 (§7.4). The Brush carries
     *  the same control and the same value: both are freehand curve fitting,
     *  and two sliders that meant the same thing would be two to keep in step
     *  (§7.16 #7). */
    void setPencilSmoothness(qreal percent) { m_smoothness = qBound(0.0, percent, 100.0); }
    qreal pencilSmoothness() const { return m_smoothness; }

    // ------------------------------- the five curve tools' two create flags ---
    // §7.7 #7/#8, §7.8 #2, §7.9 #8, §7.10 #11, §7.16 #9/#10. One pair of flags
    // and not one per row: the Pencil, the Pen, the B-Spline, the Straight Line
    // and the Paintbrush all end in "a curve has just been made", and five
    // copies of "was Fill on Create on" is five things to keep in step. §6.4
    // already says a row's values are the *tool's* and persist for the session,
    // which is what these are.

    /** §7.7 #7's Fill on Create: the new curve is filled with the current fill
     *  colour **without being closed** (g. 32). That is the whole feature and
     *  the reason it is not just "close it and fill it" — an open curve with a
     *  fill paints the region between its ends, which is what the tutorial's
     *  brush stroke does. Off by default, as all five rows say. */
    void setFillOnCreate(bool on) { m_fillOnCreate = on; }
    bool fillOnCreate() const { return m_fillOnCreate; }

    /** §7.7 #8's Select on Create: whether the curve just drawn is left
     *  selected. On by default. Only the freehand tools carry it, because only
     *  §7.7 and §7.16 declare it — the Pen and the B-Spline do not, and a flag
     *  that quietly applied to rows with no control for it would be a setting
     *  nobody on screen could see. */
    void setSelectOnCreate(bool on) { m_selectOnCreate = on; }
    bool selectOnCreate() const { return m_selectOnCreate; }

    // ----------------------------------------------------- §12.6's solo mode ---
    // The eye on the hint bar: the selected stroke is shown on an otherwise
    // empty canvas, you keep painting on it, and clicking the eye again puts
    // the drawing back with the new strokes in it.
    //
    // Cited to the spec and not to a guide page because the X8 guide does not
    // have it — it is `lIV0SQs_mWg` *Painting*'s, "click the eye icon on the
    // hint bar", which is how JAN-802 found it.
    //
    // **View state and not a document edit**, which is the one decision the
    // whole feature rests on. Hiding the other objects by writing
    // `Node::visible` would be undoable, would travel in the file, and would
    // leave a drawing saved mid-solo with most of itself switched off — so the
    // ids live here, on the view, and the renderer is *asked* for them
    // (Scene::SoloSet). Nothing in the document changes and nothing needs
    // putting back.

    /** Turn solo on over the current selection, resolved to the top-level
     *  objects that contain it. Returns false, with the reason in the hint,
     *  when nothing is selected — "solo nothing" is a blank canvas you cannot
     *  get out of by looking at it. */
    bool enterSolo();
    /** Turn it off. Harmless when it is already off. */
    void leaveSolo();
    bool soloActive() const { return m_soloActive; }

    /** What solo is currently showing, sorted — the ids it was turned on with
     *  plus everything drawn since. For the suite; nothing in the application
     *  reads it. */
    QVector<int> soloShowing() const;

    /** Whether solo is letting @a id be seen. Always true when solo is off,
     *  which is what makes it safe to ask unconditionally. */
    bool soloShows(int id) const;

    /** The front-most object under @a docPt that can actually be clicked — the
     *  one hit test the whole canvas goes through.
     *
     *  It exists because of solo: `Scene::hitTest` answers the front-most node
     *  whatever the view is showing, and in solo that is routinely something
     *  invisible. Putting the rule in one function rather than at each of the
     *  seventeen presses that needed it is also the only way the next press
     *  added gets it for free. */
    int pick(QPointF docPt) const;

    // --------------------------------------------- the Brush tool (§7.16) ---

    /** Which brush the Brush tool draws with, and what the Line panel's Brush
     *  Stroke style applies — a name, resolved against the built-in library
     *  and the document's own My Brushes (FORMATS §30.5). */
    void setBrush(const QString &name);
    /** Never empty: a name nothing resolves answers the library's first brush,
     *  so the Brush tool always has one to draw with. */
    QString brushName() const;

    /** §7.16 #4's Width, in document pixels. Kept apart from the pen's own
     *  width on purpose: a brush is used at a scale a line is not, and a
     *  shared number would make switching tools resize both. */
    void setBrushWidth(qreal px);
    qreal brushWidth() const { return m_brushWidth; }

    /** §7.16 #5's Opacity, 0–100. Applies to the stroke's paint, which is the
     *  same place a gradient's own alpha lives (FORMATS §13.2). */
    void setBrushOpacity(qreal percent);
    qreal brushOpacity() const { return m_brushOpacity * 100; }

    // ------------------------------------------------- the object bar (§9) ---
    // A small bar under the selection holding at most four buttons, chosen by
    // what is selected. The guide puts several commands here rather than on a
    // toolbar — Group and Ungroup (g. 80), Lift Stencil (g. 138) — and
    // UI-SPEC §9 is the table of which buttons go with which selection.

    /** The spec row that applies to the current selection — the spec's own
     *  wording, "Blend group" — or empty when no bar is showing. */
    QString objectBarSelection() const;
    /** The whole bar in widget coordinates, or a null rect when none shows. */
    QRectF objectBarRect() const;
    /** One button's rectangle, by its spec label, or a null rect. */
    QRectF objectBarButton(const QString &label) const;
    /** Run a button by label, as a click on it would. False when there is no
     *  such button on the bar right now — which is what makes it a *click*
     *  rather than a command, and what the test wants. */
    bool pressObjectBarButton(const QString &label, Qt::KeyboardModifiers mods = {});

    /** Run one of §9's commands whether or not the bar is showing.
     *
     *  §8's overlays carry the same commands — Lift Stencil, Release — and
     *  they have to work when the bar does not: below 25% zoom there is no
     *  bar, and a panel button that silently did nothing at one zoom and
     *  worked at another would be the worst kind of bug to report. One
     *  implementation either way. */
    void runObjectBarCommand(const QString &label, Qt::KeyboardModifiers mods = {});

    // --------------------------------------------------------- the flood ---

    /** §7.13's settings, as the Flood tool's own — the same division the shape
     *  tools draw between the row's fill colour and the selection: these decide
     *  what the *next* click floods, and the shape it makes is an ordinary
     *  object from the moment it exists. */
    void setFloodOptions(const Flood::Options &o) { m_flood = o; }
    Flood::Options floodOptions() const { return m_flood; }

    /** One flood at @a docPoint with the current settings and the current Fill
     *  swatch: the new object's id, or 0 when there was nothing to flood there.
     *
     *  Public because the row's own Clean Curves and the test both need to
     *  flood without manufacturing a mouse event, and because a click is the
     *  only caller that should have to know where the pointer was. */
    int floodAt(QPointF docPoint);

    // ----------------------------------------- §B's two drawing tools ---

    /** §7.25's and §7.26's settings, held the way the Flood tool's are and for
     *  the same reason: they decide what the *next* gesture will make, and what
     *  it makes is an ordinary object from the moment it exists. The two
     *  records' pins are ignored here — the gesture supplies those. */
    void setDimensionOptions(const Doc::Dimension &o) { m_dimOptions = o; }
    Doc::Dimension dimensionOptions() const { return m_dimOptions; }
    void setConnectorOptions(const Doc::Connector &o) { m_connOptions = o; }
    Doc::Connector connectorOptions() const { return m_connOptions; }

    /** §7.26 #10: whether the connection-point overlay is drawn. Only ever
     *  visible under the two tools that can use one — a page of boxes covered
     *  in dots under the Pointer would be chrome nobody asked for. */
    void setShowConnectionPoints(bool on);
    bool showConnectionPoints() const { return m_showPorts; }

    /** The pin a press at @a docPoint means: the connection point within reach
     *  of it, or a free pin at the point itself.
     *
     *  This is the whole of "snapping to connection points" — a port inside the
     *  snap radius wins over the bare coordinate, and the pin that comes back
     *  carries the *object*, so the thing it is attached to is decided by the
     *  same reach that drew the highlight under the pointer. Public so the two
     *  tools can be driven without manufacturing a mouse event. */
    Doc::Pin pinAt(QPointF docPoint) const;

    /** The dimension line's second stage, g. 50's third point: after the span
     *  drag is let go the tool is *armed*, the pointer sets the offset live, and
     *  the next click commits. True while that is going on. Esc gives up.
     *
     *  A stage rather than a drag because the guide's gesture has three points
     *  and a mouse has two ends — and because the offset is the one part of a
     *  dimension line a person adjusts by eye against the artwork, which they
     *  cannot do while holding the button that fixed the span. */
    bool dimensionArmed() const { return m_dimArmed; }

    /** What a dimension gesture in progress currently measures, written as its
     *  label would be — §7.25's live readout, and what the scope's "measure
     *  readout" asks for. Empty when no gesture is in progress. */
    QString measureReadout() const;

    /** §7.13 #9's Clean Curves. The flood's Feature Size *is* the tolerance, so
     *  the button has no second dial — and the command underneath it is the
     *  Node tool's own `nodeClean`, not a second simplifier. */
    void floodClean();

    // --------------------------------------------------------- the blend ---

    /** §7.21's settings, as the Blend tool's defaults — what the *next* blend
     *  drawn will use. A blend that already exists carries its own copy and is
     *  edited through the Editor, which is the same division the shape tools
     *  draw between the row's fill colour and the selection's. */
    void setBlendSettings(const Doc::Blend &b) { m_blend = b; }
    Doc::Blend blendSettings() const { return m_blend; }

    // ------------------------------------------------- the shape builder ---

    /** §7.12's settings, held the way the Flood tool's and §B's are: they decide
     *  what the *next* gesture will make, and what it makes is an ordinary
     *  object from the moment it exists.
     *
     *  #6's Line Colour and #7's Fill are not set through here — they are the
     *  canvas's own current defaults, and are copied into the options when a
     *  gesture runs so that "Current defaults" means the swatches as they are
     *  now rather than as they were when the row was built. */
    void setShapeBuilderOptions(const ShapeBuild::Options &o) { m_shapeBuild = o; }
    ShapeBuild::Options shapeBuilderOptions() const { return m_shapeBuild; }

    // ----------------------------------------------------- the replicate ---

    /** §7.23's settings, as the Replicate tool's defaults, on exactly the
     *  division `setBlendSettings` above describes. */
    void setReplicateSettings(const Doc::Replicate &r) { m_replicate = r; }
    Doc::Replicate replicateSettings() const { return m_replicate; }

    /** §7.23 #1's Mode, which is tool state and not document state: g. 72 is
     *  explicit that one replication is dragged in both modes, so the mode
     *  cannot live on the group. True is Spacing, false is Replicate — and it
     *  starts false, because "when you select the Replicate tool, it is always
     *  started in Replicate mode". */
    void setReplicateSpacingMode(bool on) { m_replicateSpacing = on; }
    bool replicateSpacingMode() const { return m_replicateSpacing; }

    // ---------------------------------------------------- node operations ---
    // The Node tool's context toolbar (§7.2) and the tests drive these. They
    // all act on the selected nodes of the first selected path, and they all go
    // through Editor::editCurve, so each one is a single undo entry.

    /** The path node the Node tool is editing, or 0. */
    int curveTarget() const;
    QVector<int> nodeSelection() const { return m_nodeSel; }
    int nodeCount() const;
    Curve::Kind nodeKind() const;

    void nodeSetKind(Curve::Kind k);
    void nodeAdd();
    void nodeDelete();
    void nodeJoin();
    void nodeBreak();
    void nodeClose();
    void nodeReverse();
    void nodeAverage(bool horizontal, bool vertical);
    void nodeClean(qreal percent);
    void nodeSelectAll();

    /** Render the active page to an image at @a dpi — used by PNG export and
     *  by the tests, and it goes through the same scene walk as the screen. */
    QImage renderPage(qreal dpi, bool transparent = false) const;

    // ------------------------------------------------------ animation (§I) ---

    /** The slide whose camera is being dragged, or 0. Drawing a camera with
     *  the Presentation Camera tool edits the active slide's rectangle; there
     *  is no second mode. */
    int cameraTarget() const;

    // Called by the window to keep the rulers and status bar in step.
    std::function<void(QPoint)> onPointerMoved;
    std::function<void()> onResized;
    std::function<void(QString)> onHint;

    /** Runs g. 53's drag out of the canvas. A replaceable seam for the same
     *  reason the window's file choosers are: `QDrag::exec` enters the
     *  platform's own drag loop and only a real pointer can end it, so a test
     *  that drove the gesture for real would stop there and never come back.
     *  Takes ownership of the data, exactly as `QDrag::setMimeData` does. */
    std::function<void(QMimeData *, QPixmap)> dragRunner;

Q_SIGNALS:
    void zoomChanged(qreal zoom);
    /** The §8 row has to swap when an overlay becomes the selected thing, and
     *  `Editor::selectionChanged` cannot say so — the overlay is not in the
     *  editor's selection at all. Emitted whenever `overlaySelected()` or
     *  which overlay it is changes. */
    void overlaySelectionChanged();

protected:
    /** Only for QEvent::ShortcutOverride — see the implementation. */
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    /** Alt is also how the menu bar is opened, which takes the focus away and
     *  means the release this widget is waiting for never arrives. Forgetting
     *  that Alt is down on the way out is what stops the frame from being left
     *  dashed over a mode that is no longer on. */
    void focusOutEvent(QFocusEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    /** g. 52's "drag any preset design directly onto the page". The payload is
     *  a design's *name*, resolved here against the library and the document —
     *  so what lands is what the gallery is showing (FORMATS §36.2). */
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    /** Records the pressure and hands the event on: Qt then synthesises the
     *  mouse press/move/release this widget already handles, so there is one
     *  drawing path rather than a second one for pens. */
    void tabletEvent(QTabletEvent *e) override;

private:
    /** The top-level object on the active page that contains @a id, or 0.
     *  §12.6's solo set is kept in these terms; see Scene::SoloSet. */
    int topLevelIdOf(int id) const;
    /** @a ids with everything solo is hiding taken out — the marquee's and the
     *  lasso's form of pick(). */
    QVector<int> soloFilter(const QVector<int> &ids) const;

    enum class Mode {
        Inert, Select, NodeEdit, Rotate, Pan, Zoom, Shape, Line, Pencil, Pen, Fill, Picker,
        Text, Picture, Crop, Camera, Blend, Brush, Flood, Dimension, Connector,
        ShapeBuilder, Replicate
    };
    enum class Drag {
        None,
        Marquee,
        /** g. 26's lasso — Alt held with a selection tool, dragged round the
         *  objects. The marquee's rule with a drawn region instead of a
         *  rectangle, "for very precise object selection". */
        Lasso,
        Move,
        Scale,
        Rotate,
        Create,
        Freehand,
        Panning,
        ZoomMarquee,
        PointMove,
        HandleMove,
        PenHandle,
        GradientFrom,
        GradientTo,
        /** §13.16: one corner of a three-colour, four-colour or mesh fill's own
         *  path. `m_gradientCorner` says which. */
        GradientCorner,
        TextSelect,
        /** §7.21's drag: from the object under the press to the object under
         *  the release, drawing a dashed line as it goes (g. 135). */
        BlendTo,
        /** §7.12's drag: structurally BlendTo, and the dashed line it draws is
         *  the same line. What is at the far end differs — a blend keeps both
         *  objects and puts a group round them, a weld consumes them. */
        ShapeBuildTo,
        /** §H: one control point of a perspective quad or an envelope net. */
        WarpPoint,
        /** §H: Instant 3D's centre grip — sideways swings the object, up and
         *  down tips it. */
        WarpOrbit,
        /** §12.1: an existing guide, carried on the canvas. Drawn as a preview
         *  until it is let go — see setGuidePreview. */
        GuideMove,
        /** §4 item 18: an overlay dragged by its middle, or resized by one of
         *  its eight handles. One undo entry per gesture, for the same reason
         *  and by the same means as GuideMove. */
        OverlayMove,
        OverlayScale,
        /** §7.25: g. 50's first stage — the drag that says *what is being
         *  measured*. The offset the dimension line is drawn at is the second
         *  stage and is not a drag at all (see `m_dimArmed`). */
        DimensionSpan,
        /** §7.26: from the connection point under the press to the one under
         *  the release. Structurally §7.21's BlendTo, and deliberately so —
         *  "drag from one object to another" is one gesture with two readings. */
        ConnectorTo,
        /** §7.23: g. 71 step 4's "drag a corner handle on the boundary box".
         *  The box runs from the replicated object's top-left corner to the
         *  pointer, and which of the two things it means — how many copies, or
         *  how far apart — is the tool's mode and not the gesture. */
        ReplicateBoundary
    };


    /** §7.12 #1 with `Alt` applied (g. 76). Read at the moment a gesture
     *  commits rather than when it started, so letting go of Alt part way
     *  through a drag changes what the release will do — which is what
     *  "inverts" means for a modifier that is not latched. */
    ShapeBuild::Mode effectiveShapeBuildMode(Qt::KeyboardModifiers mods) const;

    QPointF docAt(QPointF pos) const { return m_vp.screenToDoc(pos); }
    QPointF screenAt(QPointF doc) const { return m_vp.docToScreen(doc); }

    void paintFurniture(QPainter *p);
    void paintGrid(QPainter *p);
    void paintGuides(QPainter *p);
    void paintToolOverlay(QPainter *p);
    void paintNodePoints(QPainter *p);
    void paintTextFurniture(QPainter *p);
    /** §7.32: every slide's camera rectangle, numbered, the active one
     *  highlighted. Drawn whenever the document is a presentation, not only
     *  under the camera tool — they are what the mode is about. */
    void paintSlideCameras(QPainter *p);
    /** §9's on-canvas object bar under the selection. */
    void paintObjectBar(QPainter *p);
    /** §4 item 18's overlays, each in `--accent` with a dashed edge and a 10%
     *  wash — deliberately not what a selection looks like, because an export
     *  region is a thing you *aim* and a box that looked selected would invite
     *  the delete key. */
    void paintOverlays(QPainter *p);
    /** The overlay under @a screenPt and which of its handles, if any. Returns
     *  false when the press is on neither. */
    bool overlayHit(QPointF screenPt, Editor::OverlayKind *kind, Handles::Kind *handle) const;
    /** One overlay's eight handle centres in screen space, by §7's kinds. One
     *  definition, read by the paint and by the press, so a handle can never
     *  be drawn where it cannot be grabbed. */
    static QPointF overlayHandlePos(const QRectF &screenRect, Handles::Kind k);
    /** @a rect with @a handle dragged to @a to, keeping the opposite corner
     *  still. */
    static QRectF resizedBy(const QRectF &rect, Handles::Kind handle, QPointF to);

    /** §H: the single selected object whose warp has handles, or 0. */
    int warpTarget() const;
    /** Those handles in screen coordinates: the control net, or one centre
     *  grip for Instant 3D. One definition, read by both the paint and the
     *  press, so a handle can never be drawn where it cannot be grabbed. */
    QVector<QPointF> warpHandles() const;
    void paintWarpHandles(QPainter *p);
    /** The bar's buttons, in order, with their rectangles. */
    QVector<QPair<QString, QRectF>> objectBarLayout() const;

    /** Local coordinates of the text object being edited. */
    QPointF textLocalAt(QPointF pos) const;
    /** The flat index under the pointer, for a click or a drag. */
    int textIndexAt(QPointF pos) const;
    /** Insert at the caret, replacing the selection. One undo entry per burst. */
    void textType(const QString &s);
    void textEraseSelection();
    /** True when the key was consumed by the text being edited. */
    bool textKeyPress(QKeyEvent *e);
    void moveCaret(int to, bool extend);
    /** A new text object at @a doc, in the current text format. */
    int createTextAt(QPointF docPt, const QRectF &frame);
    /** The text object already flowing inside @a shapeId, or 0. */
    int shapeTextIn(int shapeId) const;
    /** A new shape-text object poured into @a shapeId, which keeps its own
     *  fill, stroke and nodes (p. 61, FORMATS §15.8). */
    int createShapeTextIn(int shapeId);

    /** Place the next pending picture into @a box, or at its natural size when
     *  the box is a click rather than a drag. Consumes the list's head. */
    void placePicture(const QRectF &box);

    void applyStyle(Doc::Node *n) const;
    void finishPen(bool close);
    void hint(const QString &text);
    void updateCursorShape(QPointF pos);

    /** m_lasso as a closed region in document space. Closed by the path rather
     *  than by the user: a lasso you had to finish on the point you started is
     *  a lasso nobody can draw. */
    QPainterPath lassoPath() const;

    /** Local-space points of a line or path node, for the node tool. */
    QVector<QPointF> editPoints(const Doc::Node &n) const;
    void setEditPoint(Doc::Node *n, int index, QPointF local) const;

    /** Bounding-box units of the gradient target, both ways. A gradient axis is
     *  stored relative to the object's own bounds (FORMATS §13), so dragging a
     *  handle is a conversion in and out of that space. */
    QPointF gradientUnitAt(QPointF docPt) const;
    QPointF gradientDocAt(QPointF unit) const;

    /** The target's anchors, or empty if there is no path being edited. */
    QVector<Curve::Sub> targetCurve() const;
    /** Local to screen for the node being edited. */
    QTransform targetToScreen() const;
    /** Keep the node selection inside the anchor count after an edit. */
    void clampNodeSelection();
    /** Run @a fn over the target's anchors as one undo entry, then repaint. */
    void withTargetCurve(const QString &what, const QString &mergeKey,
                         const std::function<void(QVector<Curve::Sub> &)> &fn);

    Editor *m_editor;
    Viewport m_vp;
    bool m_margins = true;
    bool m_guides = true;
    bool m_dynamicGuides = true;
    bool m_pasteboard = true;
    /** §12.1's guide preview: where the gesture currently is, which guide it
     *  stands in for, and whether there is one at all. */
    bool m_guidePreview = false;
    bool m_guidePreviewVertical = true;
    qreal m_guidePreviewAt = 0;
    int m_guideDragged = 0;
    /** §4 item 18's drag, held here until the release for the same reason the
     *  guide's is: one gesture, one undo entry, with the right text on it. */
    /** What a fill made from the selected overlay is called: its Export Name,
     *  or a numbered one when nobody has typed one. */
    QString overlayFillName() const;

    bool m_overlayDrag = false;
    bool m_overlaySel = false;
    Editor::OverlayKind m_overlaySelKind = Editor::OverlayKind::Export;
    Editor::OverlayKind m_overlayKind = Editor::OverlayKind::Export;
    Handles::Kind m_overlayHandle = Handles::Kind::None;
    QRectF m_overlayLive;   // document pixels, as the drag currently has it
    QPointF m_overlayGrab;  // the document point the press landed on
    bool m_fitPending = true;
    /** Which fit the viewport is still *standing on*, if any — see
     *  resizeEvent for what it buys and why a boolean would not do. */
    enum class AutoFit { None, Page, Width };
    AutoFit m_autoFit = AutoFit::Page;

    QString m_toolId;
    Mode m_mode = Mode::Select;
    QString m_shapeId;

    /** g. 53's "drag the object from the page and drop it onto the gallery":
     *  a Move drag that leaves the canvas hands itself to a QDrag.
     *
     *  Carries nothing, because the selection it came from is still the
     *  selection — an in-process drag of a document's own objects does not need
     *  a wire format, and inventing one would be a second thing to keep in step
     *  with the file (FORMATS §36.2). What it does need is to put the objects
     *  *back*: a drop into the gallery is a copy, so the partial move is undone
     *  on the way out, which one `undo()` does exactly because a whole gesture
     *  is one entry (§24.2). */
    void handOffToDrag();

    /** Remember whether Alt is down, and repaint when that changes what Smart
     *  Sizing is doing. Guarded rather than assigned so Alt over a single
     *  object — where the mode means nothing — does not repaint the canvas on
     *  every key event. */
    void setAltHeld(bool held);

    /** Fix what Smart Sizing means for the gesture about to start, from the
     *  modifiers the press carried. */
    void latchSmartDrag(Qt::KeyboardModifiers mods);

    Drag m_drag = Drag::None;
    /** The undo stack's depth when the current gesture began, so handing off
     *  can tell a drag that has moved something from one that has not. */
    int m_gestureUndoIndex = -1;
    QPointF m_pressPos;
    QPointF m_pressDoc;
    QPointF m_lastPos;
    QPointF m_dragDoc;
    Handles::Frame m_frame;
    Handles::Kind m_handle = Handles::Kind::None;
    /** §7.2 #8's toggle, and whether Alt is down. The second is kept rather
     *  than read off the event because the bounding box has to change
     *  appearance the moment Alt goes down — before any drag, and therefore
     *  with no mouse event to read the modifiers out of. */
    bool m_smartSizing = false;
    bool m_altHeld = false;
    /** What the gesture under way decided at its press: whether Smart Sizing is
     *  on for it, and whether Ctrl asked for each object's own centre. */
    bool m_smartDrag = false;
    bool m_smartAboutCentres = false;
    /** The primary member a click re-picked, kept only while it is still in
     *  the selection — primaryMember() falls back to the automatic pick when it
     *  is not, so this never needs clearing on a selection change. */
    int m_primary = 0;
    Snapping::Result m_snap;
    QVector<QPointF> m_freehand;
    /** g. 26's lasso, in **document** space — the same choice m_freehand makes,
     *  so a lasso drawn while the view is scrolled by the autoscroll still
     *  encloses what it was drawn round. */
    QVector<QPointF> m_lasso;
    qreal m_smoothness = 50; // the Pencil's Smoothness slider
    bool m_fillOnCreate = false; // §7.7 #7 and its four siblings
    bool m_selectOnCreate = true; // §7.7 #8, §7.16 #10

    // §12.6's solo mode. Two fields rather than a set that is kept up to date,
    // because "and everything drawn since" has to survive an undo and a redo:
    // ids are allocated by Document::takeId and undo rolls the counter back
    // with the object, so the id a redrawn stroke gets is the id it had — and
    // a watermark is therefore exactly right where a set the create sites had
    // to remember to insert into would have holes in it wherever a create path
    // was added later and nobody noticed.
    bool m_soloActive = false;
    QSet<int> m_soloIds;  // the top-level objects solo was turned on with
    int m_soloFrom = 0;   // Document::nextId at that moment; anything from here up is new
    QString m_brush;         // §7.16: the Brush tool's brush, set on first use
    qreal m_brushWidth = 8 * 96.0 / 72.0; // §7.16 #4's default, 8pt in document px
    qreal m_brushOpacity = 1.0;           // §7.16 #5, 0–1
    Doc::Blend m_blend;      // the Blend tool's defaults; see setBlendSettings
    Flood::Options m_flood;  // the Flood tool's settings; see setFloodOptions
    int m_blendFrom = 0;     // the object a blend drag started on
    // §7.23. The settings are the next replication's; the mode is the tool's
    // and belongs to neither (see setReplicateSpacingMode).
    Doc::Replicate m_replicate;
    bool m_replicateSpacing = false;
    int m_replicateOn = 0;   // the object or group a boundary drag is reshaping

    // §7.12. Two fields, for the same reason the blend has two: the settings
    // outlive the gesture, the object the press landed on does not.
    ShapeBuild::Options m_shapeBuild;
    int m_shapeBuildFrom = 0;

    // §B. The two records hold everything but the pins; the gesture holds those.
    Doc::Dimension m_dimOptions;
    Doc::Connector m_connOptions;
    bool m_showPorts = true;  // §7.26 #10
    Doc::Pin m_connFrom;      // the connection point a connector drag started at
    Doc::Pin m_dimA, m_dimB;  // the span of the dimension being placed
    bool m_dimArmed = false;  // the offset stage is running — see dimensionArmed()
    qreal m_dimOffset = 0;    // the offset the pointer is currently proposing
    int m_warpNode = 0;      // §H: the object whose warp is being dragged
    int m_warpIndex = -1;    // which control point, or 0 for the orbit grip
    QPointF m_warpFrom;      // the angles the orbit drag started from

    Curve::Sub m_pen;        // the curve being drawn, in document space
    bool m_penActive = false;
    PenMode m_penMode = PenMode::Smooth;

    int m_pointNode = 0;     // the node whose points are being dragged
    int m_pointIndex = -1;   // flat anchor index under the pointer
    QVector<int> m_nodeSel;  // flat anchor indices selected in the node tool
    bool m_handleIsOut = false;
    Curve::Kind m_handleKind = Curve::Kind::Sharp;
    QVector<QPointF> m_dragAnchors; // anchor positions at pointer-down
    int m_gradientCorner = -1;      // which patch corner Drag::GradientCorner moves
    QPointF m_panOrigin;
    bool m_spaceDown = false;

    /** JAN-417: right-drag pans, without the right button losing what it
     *  already means. A right-press cannot act and cannot pan either, so it
     *  arms a candidate and the pointer decides: past
     *  `QApplication::startDragDistance()` it is a pan and the right-click for
     *  that press is cancelled for good; released under it, the press and the
     *  release are replayed into this canvas as the click they turned out to
     *  be. Replaying rather than re-implementing is deliberate — a right-press
     *  reaches a dozen button-agnostic paths in `mousePressEvent` (the Colour
     *  Picker, the Fill tool's gradient handles, the Zoom tool's zoom-out) and
     *  every one of them stays reached by the code that always reached it. */
    enum class RightPan { None, Armed, Panning };
    RightPan m_rightPan = RightPan::None;
    QPointF m_rightPanOrigin;    // m_vp.origin when the button went down
    QPointF m_rightPressPos;     // where it went down, in widget pixels
    Qt::KeyboardModifiers m_rightPressMods = Qt::NoModifier;
    bool m_rightReplay = false;  // inside the replay, so it cannot re-arm

    int m_textNode = 0;
    int m_caret = 0;
    int m_anchor = 0;
    /** Bumped whenever a typing burst should end — a caret move, a click, a
     *  format change. The merge key carries it, so undo steps back one burst
     *  at a time instead of one character or the whole session. */
    int m_typeSeq = 0;
    bool m_caretVisible = true;
    QTimer *m_blink = nullptr;
    Doc::CharFmt m_charFmt;

    Placement m_placement = Placement::Drag;
    QStringList m_pending;        // §7.30 #3's Picture List
    bool m_pictureEmbed = true;   // §7.30 #2
    CropMode m_cropMode = CropMode::Crop;

    Doc::Paint m_fill = defaultFill();
    Doc::Stroke m_stroke;
    // §K's tablet pressure, accumulated over the stroke being drawn.
    qreal m_pressureSum = 0;
    int m_pressureCount = 0;
    // And §G's tilt, accumulated the same way.
    qreal m_tiltSum = 0;
    int m_tiltCount = 0;
};
