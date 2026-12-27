#pragma once

#include "Curve.h"
#include "Doc.h"
#include "ShapeBuild.h"

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QUndoStack>

#include <functional>

// The editor: one document, one selection, one undo stack — docs/FORMATS.md §3.
//
// Every mutation goes through apply(), which snapshots the state before and
// after and pushes the pair onto the stack. "Every mutation is undoable" is
// then a property of the single entry point rather than a rule each new panel
// has to remember, which is where this kind of application usually starts
// leaking undo coverage.
//
// Known cost (FORMATS §10): a snapshot is a whole-document copy rather than a
// structurally shared one, so memory is edits × document size, bounded by the
// 200-entry limit. Fine at the object counts Phase 1 targets; a 5,000-object
// drawing will want sharing.
class Editor : public QObject
{
    Q_OBJECT
public:
    explicit Editor(QObject *parent = nullptr);

    struct State
    {
        Doc::Document doc;
        QVector<int> selection; // ordered, so "first selected" is meaningful
    };

    const Doc::Document &doc() const { return m_state.doc; }
    const QVector<int> &selection() const { return m_state.selection; }
    QUndoStack *undoStack() { return &m_undo; }

    /** Whether the document on screen differs from the one on disk.
     *
     *  Not the same question as "is the undo stack dirty", and §K found out the
     *  hard way why: a handful of document fields are *saved in the file* but
     *  deliberately make no undo entry — the active page, the active layer, the
     *  grid, the snapping flags, the units. Before `touch()` existed, changing
     *  any of them changed the bytes `Jai::write` produces while the window
     *  went on insisting the document was clean, so closing it threw the
     *  change away without so much as asking. See touch(). */
    bool isDirty() const { return !m_undo.isClean() || m_touched; }
    void markSaved() { m_undo.setClean(); m_touched = false; }

    /** "This changed the file, but it is not an edit."
     *
     *  Marks the document dirty without pushing an undo entry, which is the
     *  honest position for a field that is written to the file and yet should
     *  not sit in the history: Ctrl+Z after turning a page should undo your
     *  last *edit*, not the turn. The invariant the census test holds is that
     *  every operation which changes `Jai::write`'s bytes either pushes an
     *  entry or calls this — never neither. */
    void touch();

    /** One gesture, one undo entry — for a control rather than for a drag.
     *
     *  A `slide` or a `spin` reports a *value*, not a gesture: dragging the
     *  Line panel's Mitre limit from 1 to 20 fires nineteen value changes, and
     *  until §K each one of those was its own undo entry. Nineteen whole
     *  document snapshots for one movement of one finger, and with the stack
     *  limited to 200 entries, two slider drags threw away every real edit
     *  behind them.
     *
     *  So a continuous control constructs one of these around each change it
     *  reports, naming itself. While it is alive every edit the Editor makes
     *  merges under that name. Nothing has to say when the gesture *ends*,
     *  because QUndoStack only ever merges with the command immediately before
     *  it: the moment an edit arrives from somewhere else — another control, a
     *  canvas drag, a menu item — the run is over. The cost of that rule is
     *  the only one worth knowing: two separate turns of the same dial with
     *  nothing at all in between are one entry, not two.
     *
     *  A caller that passes its own merge key keeps it; this is the key for
     *  edits that did not bring one. */
    class EditRun
    {
    public:
        EditRun(Editor *ed, const QString &name)
            : m_ed(ed)
            , m_previous(ed ? ed->m_runKey : QString())
        {
            if (m_ed)
                m_ed->m_runKey = name;
        }
        ~EditRun()
        {
            if (m_ed)
                m_ed->m_runKey = m_previous;
        }
        EditRun(const EditRun &) = delete;
        EditRun &operator=(const EditRun &) = delete;

    private:
        Editor *m_ed;
        QString m_previous;
    };

    QString path() const { return m_path; }
    void setPath(const QString &p) { m_path = p; }

    /** How many undo entries to keep. A memory budget rather than a
     *  preference about history, because each entry is a whole-document
     *  snapshot (FORMATS §10) — which is why it is in the Performance page of
     *  the Preferences dialog and not the Documents one.
     *
     *  **QUndoStack only accepts a limit while its stack is empty**, and it
     *  warns and ignores the call otherwise. So the number is kept here and
     *  pushed down the moment the stack is empty — now, if it already is, and
     *  otherwise at the next New or Open. Silently dropping it would have
     *  meant the preference worked on a fresh document and did nothing at all
     *  on the one you were drawing in. */
    void setUndoLimit(int entries);
    int undoLimit() const { return m_undoLimit; }

    /** Replace everything — New, Open. Clears the history and the dirty flag,
     *  which FORMATS §3 flags as the easy thing to forget. */
    void reset(const Doc::Document &d, const QString &path = QString());

    // ------------------------------------------------------- selection ---
    // Selecting is not an edit and makes no undo entry, but the selection does
    // live in the snapshot, so undoing a delete brings the objects back *and*
    // reselects them.
    void setSelection(const QVector<int> &ids);
    void select(int id, bool additive = false);
    void clearSelection();
    bool isSelected(int id) const { return m_state.selection.contains(id); }

    /** The objects a selection command can reach, back to front: the members of
     *  the group being edited when there is one (Arrange ▸ Enter Group), and
     *  otherwise the top-level objects of every visible, unlocked layer.
     *
     *  Edit ▸ Select All, Invert Selection and Select by Type ▸ all run off
     *  this one list, which is what makes "select several" and "select inside
     *  groups" (g. 24–26) the same two sentences rather than three
     *  near-identical walks that disagree at the edges. */
    QVector<int> selectableIds() const;

    void selectAll();

    /** Edit ▸ Invert Selection (g. 26): everything reachable that is not
     *  selected now, and nothing that is. */
    void invertSelection();

    /** Edit ▸ Select by Type ▸: everything reachable of one node type. */
    void selectByType(Doc::NodeType type);

    // -------------------------------------------------------- mutations ---
    /** @a select is UI-SPEC §7.7 #8 / §7.16 #10's Select on Create, and
     *  defaults to the behaviour every other caller already relied on: the new
     *  object is left selected, because that is how a shape you have just drawn
     *  gets its handles. The freehand tools are the only ones that pass false,
     *  because they are the only rows with a control for it — see
     *  CanvasView::setSelectOnCreate.
     *
     *  Note it clears the selection either way. "Do not select the new one" is
     *  not "leave the old selection standing": the object that *was* selected
     *  is not the object under the pointer any more, and keeping its handles up
     *  would make the next drag move something the person stopped looking at. */
    int addNode(const Doc::Node &n, const QString &what, bool select = true);
    void deleteSelection();
    void duplicateSelection();

    /** UI-SPEC §7.2 #8 and §7.4 #9's Smart Sizing: how one transform is spread
     *  over a multiple selection.
     *
     *  `Whole` builds one world matrix and gives it to every object, so their
     *  positions scale along with their sizes — which is what resizing,
     *  rotating or shearing a selection normally does. `Each` rebuilds the
     *  matrix per object about that object's *own* box, so each one changes
     *  size on the spot and the gaps between them do not grow. That is the
     *  whole point of the feature: a flow chart can be made bigger without
     *  being re-laid out (guide p. 68).
     *
     *  One object selected makes the two identical — its own box *is* the
     *  selection frame — which is why nothing has to check the count. */
    enum class Spread { Whole, Each };

    /** Pointer-down: remember the selection's transforms, so a drag applies its
     *  *total* transform to a baseline every frame instead of accumulating. */
    void beginGesture(const QString &what);
    void transformSelection(const QTransform &world);

    /** `transformSelection` with Spread::Each. @a world is called once per
     *  object in the gesture with that object's axis-aligned world box *as it
     *  stood at `beginGesture()`* — baselined for the same reason the
     *  transforms are, so a drag depends only on where the pointer is now and
     *  not on how it got there. Handing back one matrix for every box is
     *  exactly `transformSelection`, and that is how it is implemented. */
    void transformSelectionEach(const std::function<QTransform(const QRectF &box)> &world);

    void endGesture();

    /** A one-shot world transform on the selection, its own undo entry — or
     *  merged with whatever shares @a mergeKey, for an edit that needs a second
     *  pass over the nodes to be complete. */
    void nudgeSelection(const QTransform &world, const QString &what,
                        const QString &mergeKey = QString());

    /** `nudgeSelection` with Spread::Each — what the numeric rows reach for
     *  when Smart Sizing is on, since they have no gesture to baseline. */
    void nudgeSelectionEach(const std::function<QTransform(const QRectF &box)> &world,
                            const QString &what, const QString &mergeKey = QString());

    /** Edit one node's own geometry. The node tool is the one place that is
     *  allowed to touch geometry rather than the transform: moving a point of a
     *  path *is* a geometry change, and baking it into the transform is not
     *  possible. Pass a merge key to collapse a drag into one undo entry. */
    void editNode(int id, const QString &what, const QString &mergeKey,
                  const std::function<void(Doc::Node &)> &fn);

    /** Edit one path node as anchors and handles rather than as commands: the
     *  conversion in and out is Curve's, so every node operation in the window
     *  is one of these and inherits the undo rules above. A node that is not a
     *  path is left alone. */
    void editCurve(int id, const QString &what, const QString &mergeKey,
                   const std::function<void(QVector<Curve::Sub> &)> &fn);

    /** Rect, ellipse and line become path nodes — Format ▸ Convert to Curves.
     *  Recurses into groups. Returns how many nodes changed. */
    int convertSelectionToCurves();

    /** §7.13's Flood: @a n goes in at the **bottom** of the active layer, and is
     *  selected only when #8's Select on Create says so.
     *
     *  Bottom, where every other create goes on top, and that is not a
     *  preference: the region a flood traces is bounded by the ink around it,
     *  and #3's Inflate is specified as the way to "ensure there are no gaps" —
     *  which means growing the shape *under* the lines that defined it. On top,
     *  a positive Inflate would paint over them (FORMATS §13.15). */
    int addFlood(const Doc::Node &n, bool select);

    /** Arrange ▸ Join. Operands are consumed and the result takes the
     *  bottom-most one's style and place in the stack, which is the
     *  convention a user of a drawing application will already expect. */
    enum class Boolean { Unite, Subtract, Intersect, Exclude, Divide };
    void booleanSelection(Boolean op);

    /** Arrange ▸ Combine: one path node holding every operand as a subpath,
     *  even-odd filled, so overlaps punch holes. No clipping is computed. */
    void combineSelection();

    /** Arrange ▸ Split: the inverse — one node per subpath. */
    void splitSelection();

    // ------------------------------------- §7.12's Shape Builder ---
    //
    // Deliberately *not* `booleanSelection` with a different name on it. The
    // booleans are an Arrange command over a selection the user made first;
    // these are a tool, and the four differences all come from that: the
    // operands are the two objects a gesture pointed at rather than a
    // selection, #4 can keep them, #3 chooses whose style the result wears
    // instead of always taking the bottom-most one's, and a click with no
    // second object at all is a legal gesture that takes one object *apart*.
    // Sharing a function would have meant four options the Arrange commands
    // must never see. The geometry is shared, which is the half worth sharing —
    // `ShapeBuild::regions` is the whole of what both ends have in common.

    /** The drag: the object under the press welded to the object under the
     *  release, by `o.mode`. Returns the ids it made, or empty when the two
     *  cannot be combined — a group, a locked object, an object with no
     *  outline, or two that are not in the same parent, which is the same rule
     *  `createBlend` holds and for the same reason. One undo entry. */
    QVector<int> shapeBuilderJoin(int pressId, int releaseId, const ShapeBuild::Options &o);

    /** The click: @a id cut along the outlines of everything beside it that
     *  overlaps it, so the regions already visible become objects — and in
     *  Subtract mode the region under @a at is then dropped, which is what
     *  makes the mode mean the same thing to a click as it does to a drag.
     *
     *  @a at is a world point. Returns the ids it made, or empty when there was
     *  nothing to cut along: a shape with nothing over it and only one region
     *  of its own is not a failed split, it is a shape, and the caller says so.
     *  One undo entry. */
    QVector<int> shapeBuilderSplit(int id, QPointF at, const ShapeBuild::Options &o);

    /** §7.12 #8's Release: every selected path becomes one object per region,
     *  which takes a shape the tool built apart again long after the undo entry
     *  that built it has gone. Returns how many objects the selection became. */
    int releaseShapeBuilder();

    /** Tools ▸ Create Contour… (g. 78): concentric copies of the selection,
     *  evenly spread between the original and the outermost (Outside) or
     *  innermost (Inside) contour.
     *
     *  Outside contours go *behind* the original and Inside ones in *front*,
     *  which is the only stacking that leaves every step visible: an outside
     *  contour is larger than the original and would hide it, an inside one
     *  is smaller and would be hidden by it.
     *
     *  `join` and `mitre` are the stroker's, so Bevelled/Round/Sharp mean here
     *  exactly what they mean on a line (§D) rather than approximately. */
    struct Contour
    {
        qreal difference = 12; // document px between the original and the last step
        int steps = 1;         // 1..50
        bool inside = false;
        Qt::PenJoinStyle join = Qt::MiterJoin;
        qreal mitre = 4;
    };
    /** Returns how many contour objects were made. */
    int createContour(const Contour &c);

    /** Tools ▸ Roughen…: every selected object's outline flattened, perturbed
     *  with a seeded generator and rebuilt as an editable curve.
     *
     *  Not DrawPlus's — it is one of the three commands Jan added to the Python
     *  DRAWmaster, which is why `Curve::Roughen` documents the determinism it
     *  is built around rather than pointing at the X8 guide. Each object in the
     *  selection takes the seed after the one before it, so roughening five
     *  identical shapes in one go does not stamp the same jaggedness on all
     *  five.
     *
     *  A rect, an ellipse or a line is converted to curves on the way through,
     *  as Convert to Curves would: there is no such thing as a roughened
     *  rectangle to store. Text and pictures are left alone — a picture has no
     *  outline, and a text object that silently stopped being text would be
     *  the thing bakeWarp() is a separate command in order to avoid. Recurses
     *  into groups. Returns how many objects changed. */
    int roughenSelection(const Curve::Roughen &r);

    // ------------------------------------------------------------ blends ---
    // §H and UI-SPEC §7.21 (g. 134). A blend is a group of exactly two
    // objects carrying a Doc::Blend; the shapes between them are generated by
    // Doc::blendSteps on the way to the screen and are never in the document.
    // So everything here edits one field of one node, and the only command
    // that creates artwork is releaseBlend().

    /** The Blend tool's drag, from @a firstId to @a secondId (g. 134 step 5):
     *  one group holding the two, in that order, with the blend switched on.
     *  Returns the group's id, or 0 when the two cannot be blended — the same
     *  object twice, a locked one, or two that are not in the same layer.
     *
     *  @a settings carries the context toolbar's current choices, so the row
     *  is the blend's settings before it exists as well as after. */
    int createBlend(int firstId, int secondId, const Doc::Blend &settings);

    /** The selected blend, or null. The context toolbar reads this to show the
     *  blend's own settings rather than the tool's defaults. */
    const Doc::Node *selectedBlend() const;

    void setBlendSteps(int steps);
    /** The two profile drop-downs; @a position picks which (§7.21 #2–3). */
    void setBlendProfile(bool position, const Doc::Easing &e);
    void setBlendColourSpace(Doc::Blend::Space s);
    void setBlendLine(bool on);

    /** §7.21 #6: swap the two ends, so the blend runs the other way. */
    void reverseBlend();

    /** Tools ▸ Fit Blend to Curve (g. 135). The selection must hold one blend
     *  and one line or curve; the curve is taken into the blend and its two
     *  objects move to the curve's ends. Returns false when the selection is
     *  not that. */
    bool fitBlendToCurve();

    /** §7.21 #8: bake. The generated steps become real objects inside an
     *  ordinary group, and the blend is gone. Returns how many steps were
     *  made, or 0 when nothing selected was a blend. */
    int releaseBlend();

    // ------------------------------------------------------- replications ---
    // UI-SPEC §7.23 (g. 71–72). Structurally the blends above and deliberately
    // so: a replication is a group holding the one object being repeated and
    // carrying a Doc::Replicate, the copies are generated by
    // Doc::replicateCopies on the way to the screen and are never in the
    // document, and releaseReplicate() is the only command here that makes
    // artwork.

    /** The Replicate tool's drag (g. 71 step 4): @a objectId wrapped in a group
     *  with the replication switched on. Returns the group's id, or 0 when it
     *  cannot be replicated — a locked object, or one that is not a direct
     *  child of a layer.
     *
     *  Already a replication, it is left alone and its own id comes back, so
     *  the tool's second drag on the same artwork edits the counts rather than
     *  wrapping a replication in a replication (g. 72's "to add or remove
     *  objects"). */
    int createReplicate(int objectId, const Doc::Replicate &settings);

    /** The selected replication, or null. Both rows read this to show the
     *  replication's own settings rather than the tool's defaults. */
    const Doc::Node *selectedReplicate() const;

    void setReplicateCounts(int columns, int rows);
    void setReplicateSpacing(qreal h, qreal v);
    void setReplicateAngle(qreal degrees);
    void setReplicateGroupResult(bool on);

    /** §7.23 #8: bake. The generated copies become real objects and the
     *  replication is gone — left in the group when Group result is on,
     *  scattered into the layer when it is off (§7.23 #7). Returns how many
     *  copies were made, or 0 when nothing selected was a replication. */
    int releaseReplicate();

    // ------------------------------------------------------------- warps ---
    // §H's last box and FORMATS §29: perspective, envelope and Instant 3D.
    // Every one of these edits `Node::warp` and nothing else — the geometry
    // beside it is untouched, which is what makes Reset Warp a one-field edit
    // and what makes a 3D rotation cost four numbers rather than a new outline.
    // Every object type can take one: a group threads its warp down to its
    // children through a Doc::WarpChain and a picture's pixels go through the
    // mapping with its frame (FORMATS §§29.10, 29.11). Convert Warp to Curves
    // is the one command here those two are still outside, and bakeWarp() says
    // why.

    /** Put a warp of @a kind on the selection, measured against each object's
     *  own unwarped bounds. `None` takes it off — the menu's Reset Warp.
     *
     *  Perspective and Mesh start as the **identity**: the object, with handles
     *  on it, and nothing visibly changed until a point moves. The one
     *  exception is Perspective taking over from a Rotate, which keeps that
     *  rotation's own four corners rather than snapping back to the box — the
     *  whole point of switching is to go on dragging what you were looking at.
     *
     *  Returns how many objects took it. */
    int setWarpKind(Doc::Warp::Kind kind);

    /** Drag one control point: a corner 0–3 of a Perspective, or 0–15 of a
     *  Mesh, to @a to in the node's own local space.
     *
     *  False for a Rotate, whose corners are *computed* from its angles — a
     *  handle that moved one of them would be claiming the object is somewhere
     *  the projection says it is not. The canvas turns a Rotate by dragging
     *  inside it instead (setWarpRotation). */
    bool moveWarpPoint(int id, int index, QPointF to);

    /** Instant 3D's angles, in degrees about the object's own centre. The
     *  canvas's orbit drag and the §8 row are the same call. */
    void setWarpRotation(qreal rx, qreal ry, qreal rz);

    /** How far the eye is from the object, in box widths. Clamped at 1, where
     *  the nearest corner would otherwise reach it. */
    void setWarpDistance(qreal boxWidths);

    /** An envelope preset by name (Doc::meshPresets), which switches the
     *  selection to Mesh. Switching presets keeps the box, so one can be tried
     *  after another without the object creeping. */
    int applyWarpPreset(const QString &name);

    /** Convert Warp to Curves: bake. The warped outline becomes the object's
     *  own geometry and the warp is gone — the one command here that changes
     *  the drawing rather than a field. A text object stops being text, which
     *  is why it is a command and not something that happens quietly.
     *
     *  A **group and a picture are skipped**, and this is the one place the old
     *  §29.6 line survives — for a reason that is about curves rather than
     *  about warps. The command's output is one `cmds` list, and a group's
     *  appearance is many while a picture's is pixels: there is nothing for
     *  either to become. Their warps stay live, which costs nothing, since live
     *  is what every warp is until this command is used (FORMATS §29.12).
     *
     *  Returns how many objects were baked. */
    int bakeWarp();

    /** The first selected object, or null — every type can take a warp since
     *  FORMATS §§29.10 and 29.11. The §8 row and the canvas handles read its
     *  `warp`, so they show the object's own warp rather than the last one the
     *  row was set to.
     *
     *  Still its own function, and still named for what it is for: the row has
     *  to read *one* object's warp, and "the first of the selection" is the
     *  rule it reads it by. */
    const Doc::Node *selectedWarpable() const;

    // ---------------------------------------------------------- stencils ---
    // §H and UI-SPEC §10.3's Stencils panel (g. 136). A stencil is a card with
    // shapes cut out of it, laid *over* the artwork; you draw across it and
    // Lift Stencil takes the card away, keeping only what went through the
    // openings. The masking is Node::clip, which is live and reversible — so
    // lifting a stencil throws nothing away that undo cannot bring back, and
    // neither does undoing it.

    /** Place @a def on the active layer with its card centred on @a at.
     *  Returns the new node's id. */
    int addStencil(const Doc::StencilDef &def, QPointF at);

    /** g. 136's "create your own stencils by dragging objects to the Stencils
     *  tab": the selection's outlines cut out of a card, stored in the
     *  document's own library. False when the selection has no outline to cut
     *  — an empty frame, a picture — rather than adding a card with no hole in
     *  it, which would lift away every stroke made across it. */
    bool addStencilFromSelection(const QString &name);
    void deleteStencil(const QString &name);

    // §D and UI-SPEC §10.3's Brushes panel. A brush you add rides in the
    // document, like My Styles and My Stencils, and for a stronger reason:
    // `Stroke::brush` is a name, so a drawing without them would arrive drawn
    // with the plain pen (FORMATS §30.5).

    /** Add @a def to My Brushes, replacing one of the same name. */
    void addBrush(const Doc::BrushDef &def);
    /** The same, for §30.12's brush editor: @a pixels enter the asset store and
     *  `def.photo.asset` is filled in with their content-addressed key, in the
     *  **same undo entry** as the brush.
     *
     *  One entry and not two, which is `addBitmapFill`'s arrangement and for
     *  `addBitmapFill`'s reason (FORMATS §13.13): a brush whose image arrived
     *  in a separate entry could be undone to a brush pointing at an asset that
     *  is no longer there. A null @a pixels leaves `photo` exactly as it came —
     *  which is how re-editing a brush keeps the image it already had. */
    void addBrush(const Doc::BrushDef &def, const QImage &pixels);
    void deleteBrush(const QString &name);

    // §G and UI-SPEC §10.3's Pressure panel. A profile you save rides in the
    // document for exactly the reason a brush does — `Stroke::profile` is a
    // name (FORMATS §35.1).

    /** Add @a def to My Profiles, replacing one of the same name — which is
     *  also how the panel's chart commits an edit to a profile it already
     *  saved, and why that edit reaches every stroke pointing at the name. */
    void addProfile(const Doc::PressureDef &def);
    void deleteProfile(const QString &name);

    // §C's Gallery and UI-SPEC §10.3's Gallery panel. A design of yours rides
    // in the document, like My Styles, My Stencils and My Brushes (FORMATS
    // §36.4).

    /** g. 52's "drag any preset design directly onto the page": @a def placed
     *  centred on @a at, @a width wide. @returns the new node's id, or 0.
     *
     *  The width is the caller's rather than the design's, because a design has
     *  no size of its own — it is stored in a unit box. */
    int placeDesign(const Doc::DesignDef &def, QPointF at, qreal width = 180);

    /** g. 53's "drag the object from the page and drop it onto the gallery":
     *  the selection stored in My Designs under @a name, in @a category.
     *  @returns false when there is nothing with an outline to store, or when
     *  @a name is blank. */
    bool addDesignFromSelection(const QString &name, const QString &category = QString());

    /** Add @a def to My Designs, replacing one of the same name. */
    void addDesign(const Doc::DesignDef &def);
    void deleteDesign(const QString &name);
    /** g. 53's Rename Design. @returns false when @a from is not one of the
     *  document's own, or @a to is blank or already taken. */
    bool renameDesign(const QString &from, const QString &to);

    /** g. 138's Lift Stencil. Everything the card covered is clipped to the
     *  openings and the card is removed; objects clear of the card are left
     *  alone, which is the guide's own note that paint outside the stencil
     *  shows when you lift it.
     *
     *  @a tidy is the guide's Ctrl — it clips the objects outside the card as
     *  well, so nothing survives but what went through an opening.
     *  @returns how many objects the lift masked, or -1 when @a id is not a
     *  stencil. */
    int liftStencil(int id, bool tidy);

    // ------------------------------------------------------------- text ---
    // Every text edit goes through editText(), which reflows the whole linked
    // chain and applies Autofit afterwards. "The frames stay consistent" is
    // then a property of the single entry point rather than a rule each caller
    // has to remember — the same argument as apply() and undo.

    void editText(int id, const QString &what, const QString &mergeKey,
                  const std::function<void(Doc::TextBody &)> &fn);

    /** One text object's whole node — the frame's size, its columns, its
     *  autofit. Reflows the chain afterwards, like editText(). */
    void mutateTextNode(int id, const QString &what, const std::function<void(Doc::Node &)> &fn);

    /** Type @a text in at flat index @a at. Pass a merge key to collapse a
     *  typing burst into one undo entry. */
    void insertText(int id, int at, const QString &text, const QString &mergeKey = QString());
    void eraseText(int id, int from, int to, const QString &mergeKey = QString());

    /** Character formatting over a flat range; an empty range means the whole
     *  body, which is what a toolbar click with no text selected means. */
    void styleText(int id, int from, int to, const QString &what,
                   const std::function<void(Doc::CharFmt &)> &fn);
    void styleTextPara(int id, int from, int to, const QString &what,
                       const std::function<void(Doc::ParaFmt &)> &fn);

    /** The same, over every selected text object — including the ones inside a
     *  selected group. */
    void styleSelectedText(const QString &what, const std::function<void(Doc::CharFmt &)> &fn);
    void styleSelectedTextPara(const QString &what,
                               const std::function<void(Doc::ParaFmt &)> &fn);
    /** Frame settings — columns, inset, autofit — over the selection. */
    void mutateSelectedText(const QString &what,
                            const std::function<void(Doc::Node &)> &fn);

    /** §7.29 #24: the second selected frame takes the first's overflow.
     *  Refuses a cycle and refuses a frame that already has a predecessor. */
    bool linkTextFrames();
    /** §7.29 #25: break the selection's frames out of their chains. */
    void unlinkTextFrames();

    /** Fit Text to a Path: the selected text object rides the selected curve,
     *  which becomes the text node's own baseline. */
    bool fitTextToPath();

    /** The inverse, and the reason the fit is not a one-way door: @a id — or
     *  the first selected text on a path — becomes ordinary text again, where
     *  the glyphs already are. The curve stays on the node; what goes is the
     *  text's riding of it. One undo entry, "Detach Text from Path". */
    bool detachTextFromPath(int id = 0);

    /** The first selected text object, or 0. */
    int firstSelectedText() const;
    /** The first selected unlocked text object that is on a path, or 0 —
     *  which is exactly when Detach Text from Path is offered. */
    int firstSelectedTextOnPath() const;

    // --------------------------------------------------------- pictures ---
    // UI-SPEC §7.30, §7.20 and §8's Picture overlay. Everything here goes
    // through the same apply() as the rest, so a filter added in the Photo
    // Filters studio is one undo entry like any other edit.

    /** Insert @a path as a picture filling @a frame — or, when @a frame is too
     *  small to have been a deliberate drag, at the image's natural size with
     *  its top-left at @a at. That is §7.30 #1's two placement modes. Returns
     *  the new node's id, or 0 with @a error set. */
    int insertPicture(const QString &path, bool linked, const QRectF &frame, QPointF at,
                      QString *error = nullptr);

    /** Insert an image we generated rather than read — the AutoTrace studio's
     *  preview, a pasted bitmap. Always embedded; there is no file to link. */
    int insertImage(const QImage &img, const QRectF &frame, const QString &name);

    /** §8's Replace…: the selected picture keeps its frame and its filters and
     *  shows different pixels. The crop is reset, because a crop is in the old
     *  image's units and silently means something else in the new one. */
    bool replacePicture(const QString &path, bool linked, QString *error = nullptr);

    /** §8's Link/Embed. Embedding reads the file in; linking drops the bytes
     *  and keeps the path, and refuses when there is no path to keep. */
    bool setPictureLinked(bool linked, QString *error = nullptr);

    /** Edit each selected picture's own record. */
    void mutatePicture(const QString &what, const QString &mergeKey,
                       const std::function<void(Doc::Picture &)> &fn);

    /** §7.20's Crop to Shape: @a docRect becomes the picture's new frame, and
     *  its crop rect is narrowed so the pixels that remain do not move. The
     *  rectangle is in document coordinates; a rotated picture is cropped in
     *  its own frame, which is what dragging its handles means. */
    bool cropSelection(const QRectF &docRect);

    /** §7.20's Clip to Shape: the same rectangle as a live clip, which works
     *  on any object and leaves every pixel where it was. */
    bool clipSelection(const QRectF &docRect);

    /** §7.20 #8 / §8's Reset Crop: the whole picture back, and any clip off. */
    void releaseCrop();

    /** The Cutout studio's result on picture @a id.
     *
     *  `alpha-edged` stores @a mask as an asset and hangs it on the picture, so
     *  the cut is soft and reversible. `vector-cropped` traces the mask's edge
     *  into the node's clip path instead and stores no mask — which is the real
     *  difference between §13's two Output Types rather than a quality
     *  setting. */
    bool applyCutout(int id, const QImage &mask, bool vectorCropped);

    /** AutoTrace's Accept: @a group goes in immediately above picture @a id, in
     *  the same layer, already positioned over it by the studio. */
    int addTracedGroup(int pictureId, const Doc::Node &group);

    /** The first selected picture node's id, or 0 — including one inside a
     *  selected group, so clicking a group and opening a studio works. */
    int firstSelectedPicture() const;

    void setSelectionLocked(bool locked);
    void unlockAll();

    // ------------------------------------------------------- appearance ---
    // Styling a group styles everything inside it, which is what a user who
    // selected a group and clicked a swatch meant. All of these go through
    // styleSelection(), so that rule is stated once.

    void setFill(const Doc::Paint &p);
    void setStrokePaint(const Doc::Paint &p);
    void setStrokeWidth(qreal w);
    void setOpacity(qreal opacity);

    /** §10.3's Blend Mode. Like opacity and unlike a fill, this goes on the
     *  selected objects themselves rather than down into a group's children: a
     *  group that multiplies with the page as a unit is a different picture
     *  from one whose every child multiplies with its siblings, and the group
     *  is the one the Colour tab is pointing at. */
    void setBlendMode(Doc::BlendMode mode);

    /** The selection's blend mode when they agree, and `Normal` when they do
     *  not or nothing is selected — the same "show something rather than
     *  nothing" rule the panel's other readbacks follow. */
    Doc::BlendMode selectionBlendMode() const;

    /** Edit each selected node's whole stroke in place — the Line panel's
     *  width, caps, joins, mitre, dashes, arrowheads and alignment all arrive
     *  through here rather than as a setter each. */
    void mutateStroke(const QString &what, const QString &mergeKey,
                      const std::function<void(Doc::Stroke &)> &fn);

    /** Edit each selected node's fill in place. */
    void mutateFill(const QString &what, const QString &mergeKey,
                    const std::function<void(Doc::Paint &)> &fn);

    /** Edit each selected leaf node — for the few appearance edits that touch
     *  both the fill and the stroke, like swapping them. */
    void mutateNodes(const QString &what, const QString &mergeKey,
                     const std::function<void(Doc::Node &)> &fn);

    /** Turn the selection's fill into a gradient of @a kind that tracks each
     *  object's own current colour (UI-SPEC §10.3, Swatch). `Solid` collapses a
     *  gradient back to its first stop. */
    void setFillGradientKind(Doc::Paint::Kind kind);

    /** Drag the gradient axis, in the object's own bounding-box units. One undo
     *  entry per drag, by merge key. */
    void setFillGradientAxis(QPointF from, QPointF to);

    /** Drag corner @a index of a patch fill's path to @a at, in the same
     *  bounding-box units, and with the same one-entry-per-drag merge key
     *  (FORMATS §13.16). A paint without that corner is left alone. */
    void setFillPatchCorner(int index, QPointF at);

    // §7.14's Vector fill type and its four knobs — docs/FORMATS.md §13.11.
    //
    // The tile is written onto the selection rather than named by it, because
    // that is what a pattern fill is here (`Doc::Pattern`). Each setter below
    // edits only the paints that are already patterns, so dragging Rotation
    // with a solid-filled object selected does nothing rather than turning it
    // into a pattern behind the user's back.

    /** Turn the selection's fill into @a tile, inked with the colour each
     *  object is already showing (g. 106). */
    void setFillPattern(const Doc::Pattern &tile);
    void setFillPatternSpacing(qreal spacing);
    /** §7.14 #11's two swatches. */
    void setFillPatternInk(const QColor &c);
    void setFillPatternPaper(const QColor &c);

    /** §7.14 #8's Scale and #10's Rotation, which are **one pair of controls
     *  over three fill types** and not three pairs (FORMATS §13.13). Each
     *  writes to whichever of a pattern, a bitmap or a plasma the paint
     *  already is — Scale to all three, Rotation to the first two, which is
     *  what the spec's own Notes cells say — and does nothing at all to a
     *  solid or a ramp, so spinning either with a plain object selected cannot
     *  turn it into a texture behind the user's back. */
    void setFillScale(qreal scale);
    void setFillRotation(qreal degrees);

    // §7.14's Bitmap and Plasma fill types — docs/FORMATS.md §§13.13–13.14.

    /** Fill the selection with @a image, whose @a pixels enter the asset store
     *  if they are not in it already.
     *
     *  One call and one undo entry, because the two halves are not separable:
     *  a paint naming an asset the document has not got is a paint that draws
     *  grey, and an asset nothing references is dropped by `collectAssets()`
     *  on the next save. @a pixels may be null when @a image already carries
     *  an asset this document holds — which is how the Document category of
     *  the gallery applies an image already on the page without a second copy
     *  of its bytes. */
    void setFillBitmap(const Doc::Bitmap &image, const QImage &pixels = QImage());

    /** The same for the selection's **line**. Two methods rather than a target
     *  flag because that is how every other paint on this class is written
     *  (`setFill` beside `setStrokePaint`), and because the census counts
     *  operations: "a bitmap fill" and "a bitmap line" are two of them. */
    void setStrokeBitmap(const Doc::Bitmap &image, const QImage &pixels = QImage());

    /** Fill the selection with @a plasma — a field *and* a ramp, since a
     *  plasma's colours are `Paint::stops`. Pass a paint whose kind is Plasma;
     *  anything else is ignored. */
    void setFillPlasma(const Doc::Paint &plasma);

    /** g. 106's "create your own patterns from drawn shapes": the selection's
     *  outlines as a tile in My Patterns. @returns false when the selection has
     *  no outline to tile. */
    bool addPatternFromSelection(const QString &name);
    void addPattern(const Doc::Pattern &def);
    void deletePattern(const QString &name);

    // ------------------------------------------------- palettes (§10.3) ---
    // The Swatch panel's Palette menu and its Add / Delete / Rename buttons.
    // A palette of yours rides in the document, like My Styles and for the
    // same reason (FORMATS §40.1) — which is also what makes these three
    // undoable, where the panel-local list they replaced died with the window.

    /** Put @a def in My Palettes, replacing one of the same name — which is
     *  how New Palette, Duplicate and the panel's Add swatch all write, since
     *  all three are "this palette, now in this state".
     *
     *  @a label names the undo entry, because those three are not the same
     *  edit to a reader of the undo history. Empty takes the default. */
    void addPalette(const Doc::Palette &def, const QString &label = QString());
    void deletePalette(const QString &name);

    /** §10.3's Palette Manager, applied in one go: @a palettes becomes the
     *  document's My Palettes, in that order, in one undo entry.
     *
     *  No rename map, unlike `applyStyleLibrary`: nothing in the document
     *  refers to the palette a swatch came from, so a rename here is just the
     *  new list and cannot leave a wearer behind.
     *
     *  @a label names the undo entry, because the panel's own Rename writes
     *  through here too and "Palette Manager" would be a lie in the history. */
    void applyPaletteLibrary(const QVector<Doc::Palette> &palettes,
                             const QString &label = QString());

    /** The Transparency panel: a gradient of transparency over the existing
     *  colour, from @a fromAlpha to @a toAlpha. */
    void applyTransparencyRamp(Doc::Paint::Kind kind, qreal fromAlpha, qreal toAlpha);

    /** §7.15 #2 and #3: one end of the selection's transparency ramp, given as
     *  a *level* — how much transparency, 0 opaque to 100 clear, which is the
     *  row's reading and the opposite of the panel's Level (FORMATS §13.18).
     *  @a atEnd picks the last stop rather than the first. A fill that is not a
     *  ramp yet becomes a Linear one of its own colour, opaque at the other end,
     *  because the row's Type defaults to Linear. */
    void setTransparencyLevel(bool atEnd, qreal level);

    /** §7.15 #5: the ramp's transparency turned end for end. Each stop takes
     *  the alpha the ramp had at the mirrored position; the colours stay where
     *  they are, because it is the transparency being reversed and not the
     *  fill. A no-op on a fill that is not a ramp. */
    void reverseTransparency();

    /** §7.15's **bitmap** transparency: @a mask over the selected objects, with
     *  @a pixels entering the asset store in the same undo entry — the
     *  arrangement a bitmap fill already has, and for the same reason, since
     *  these are the same assets (FORMATS §13.18).
     *
     *  Unlike `applyTransparencyRamp` this stops at the selected objects rather
     *  than reaching a group's leaves: a mask multiplies the alpha of the
     *  object it is on, and a group's object is the composited group. */
    void setTransparencyBitmap(const Doc::Bitmap &mask, const QImage &pixels = QImage());

    /** §7.15 #8 and #9, on whatever the selection is already masked with. Both
     *  are no-ops on an unmasked object: they are knobs on a mask, not a way to
     *  acquire one. */
    void setTransparencyScale(qreal scale);
    void setTransparencyRotation(qreal degrees);

    /** The first selected object's mask, or a default-constructed one when
     *  nothing is selected or it carries none — what the panel and the row read
     *  to show the selection's Scale and Rotation. */
    Doc::Bitmap selectionTransparency() const;

    /** The Transparency panel's Remove, and §7.15 #10: every stop back to
     *  opaque *and* the bitmap mask off. One button, both kinds. */
    void clearTransparency();

    /** The first selected node, or nullptr — what the panels read to show the
     *  selection's current values. */
    const Doc::Node *firstSelected() const;

    // ------------------------------------------------------- effects (§H) ---
    // UI-SPEC §7.31 and FORMATS §19. Unlike every other appearance edit, these
    // deliberately do **not** reach into a group's leaves: a drop shadow on a
    // group is one shadow cast by the whole group, not one per child. Applying
    // a style is the same — it goes on the object you selected.

    /** The first selected object's stack — what §7.31's row and the Filter
     *  Effects dialog display. */
    QVector<Fx::Effect> selectionEffects() const;

    /** Replace the whole stack on every selected object. The dialog's OK. */
    void setSelectionEffects(const QVector<Fx::Effect> &stack, const QString &what);

    /** Append an effect of @a k to every selected object that does not already
     *  have one. Returns the index it landed at in the first selection, so the
     *  caller can show it. */
    int addEffect(Fx::Kind k);

    /** The four stack operations, by index into the first selection's stack.
     *  An object whose stack is shorter is left alone rather than guessed at —
     *  which is why §7.31's Effect drop lists the *first* selection's stack. */
    void removeEffect(int index);
    void moveEffect(int index, int delta);
    void setEffectEnabled(int index, bool on);
    void clearEffects();

    /** One parameter, by schema key. Pass a merge key so a slider drag is one
     *  undo entry rather than forty. */
    void setEffectParam(int index, const QString &key, qreal value,
                        const QString &mergeKey = QString());
    void setEffectColour(int index, const QColor &c);

    // -------------------------------------------------------- styles (§H) ---

    /** Write @a s onto every selected object and record the link. */
    void applyStyle(const Doc::Style &s);
    /** §10.3's Detach Style: drop the name, keep every pixel. */
    void detachStyle();
    /** §10.3's Add Style from Selection — stored in the document (FORMATS §20),
     *  replacing a style of the same name. Returns false with nothing selected. */
    bool addStyleFromSelection(const QString &name);

    /** §10.3's Style Manager, applied in one go: @a styles becomes the
     *  document's My Styles library, in that order.
     *
     *  @a renames maps a style's old name to its new one, and every object
     *  wearing the old name has `Node::style` rewritten — because that label
     *  is the whole of what the link ever is (FORMATS §20). A name mapped to
     *  the empty string is one the Manager deleted, and its wearers are left
     *  looking exactly as they did with the label cleared, which is what
     *  Detach Style already promises.
     *
     *  @a reapply names styles to write back onto every object wearing them.
     *  That is the honest substitute for "update live": a recipe cannot
     *  propagate, so re-applying it is an explicit, undoable command rather
     *  than the model growing a link. Names are the *new* ones.
     *
     *  One undo entry, because one pass through the dialog is one edit. */
    void applyStyleLibrary(const QVector<Doc::Style> &styles,
                           const QHash<QString, QString> &renames,
                           const QStringList &reapply);
    /** The Styles panel's two sliders, which adjust the object's own stack
     *  rather than applying a style. */
    void setBevelAmount(qreal amount);
    void setFeatherEdge(qreal pixels);

    enum class Order { Front, Forward, Backward, Back };
    void reorderSelection(Order o);

    void groupSelection();
    void ungroupSelection();

    enum class Align { Left, HCentre, Right, Top, VCentre, Bottom };

    /** What the Align panel's "Relative to" chooses between. The reference box
     *  is the only thing that changes; the arithmetic below is identical, which
     *  is why Page lets a *single* object be aligned and Selection does not. */
    enum class Relative { Selection, Page, Margins, First, Last };

    void alignSelection(Align a, Relative rel = Relative::Selection);

    /** Equal gaps along one axis. @a spaced measures the gaps between the
     *  objects' facing edges rather than between their centres, which is what
     *  the panel's Spaced toggle means and is not the same thing whenever the
     *  objects are not all the same size. */
    void distributeSelection(bool horizontal, bool spaced = false,
                             Relative rel = Relative::Selection);

    /** Rotate, flip or scale the selection about its own centre. */
    void transformAboutCentre(const QTransform &m, const QString &what);

    // ------------------------------------------------ numeric placement ---

    /** The nine handles of the Transform panel's anchor pad. */
    enum class Anchor {
        TopLeft, Top, TopRight,
        Left, Centre, Right,
        BottomLeft, Bottom, BottomRight
    };

    /** What the Transform panel and the Pointer context row display.
     *
     *  For one selected object this is its *own* box — local bounds times its
     *  own scale — so a rectangle rotated 30° still reports a clean 120 × 80
     *  rather than the larger axis-aligned box it now covers. For several, the
     *  axis-aligned union, with no rotation to report. */
    struct Placement
    {
        bool valid = false;
        bool oriented = false; // false for a multiple selection
        QPointF pos;           // the anchor point, in document pixels
        qreal w = 0, h = 0;
        qreal rotation = 0; // degrees
        qreal skewX = 0;    // degrees
    };

    Placement placement(Anchor anchor = Anchor::TopLeft) const;

    /** Move the selection so its @a anchor point lands on @a pos. */
    void setPlacementPos(QPointF pos, Anchor anchor);

    /** Resize the selection to @a w × @a h about its @a anchor, measured in the
     *  object's own frame when one object is selected.
     *
     *  @a scaleLineWeights off divides the stroke width back out, so the
     *  outline keeps its weight while the shape changes size — the §10.3
     *  toggle, and the reason resizing is not just a matrix multiply. */
    /** @a scaleEffects is §E's "scale effects" option. Off divides the effect
     *  stack's length parameters back out, because the renderer scales them
     *  with the object by default. */
    /** @a spread is §7.2 #8's Smart Sizing: Each scales every object about its
     *  own @a anchor point rather than the selection's, so the objects grow
     *  where they stand. */
    void setPlacementSize(qreal w, qreal h, Anchor anchor, bool scaleLineWeights,
                          bool scaleEffects = true, Spread spread = Spread::Whole);

    /** Rotate to an absolute angle about @a anchor. @a spread Each turns each
     *  object about its own centre — §7.4 #9's wording exactly, and the reason
     *  the anchor is not consulted there. */
    void setPlacementRotation(qreal degrees, Anchor anchor, Spread spread = Spread::Whole);

    /** Shear to an absolute x-shear about @a anchor. @a spread Each shears each
     *  object about its own centre and leaves the others where they are, where
     *  Whole moves them relative to the first item. */
    void setPlacementSkew(qreal degrees, Anchor anchor, Spread spread = Spread::Whole);

    void copySelection();
    void cutSelection();
    void paste();

    /** Edit ▸ Paste in Place: no 10px offset, so a copy lands exactly on top of
     *  the original — or on the same spot on another page. */
    void pasteInPlace();

    /** Edit ▸ Paste Format: the clipboard's first object's fill, stroke and
     *  opacity onto the selection, leaving every geometry alone. */
    void pasteFormat();

    bool canPaste() const { return !m_clipboard.isEmpty(); }

    // ----------------------------------------------------------- layers ---
    // Layers are addressed by id rather than by index, so a panel row that was
    // built before a reorder cannot operate on the wrong layer.

    int addLayer(const QString &name = QString());
    void deleteLayer(int layerId);
    void duplicateLayer(int layerId);
    /** Merge a layer into the one below it, keeping the stacking order. */
    void mergeLayerDown(int layerId);
    void renameLayer(int layerId, const QString &name);
    void setLayerVisible(int layerId, bool visible);
    void setLayerLocked(int layerId, bool locked);
    /** Move a layer @a delta places up the stack; negative moves it down. */
    void moveLayer(int layerId, int delta);
    /** Which layer new objects land on. Written to the file, so it marks the
     *  document dirty, but it is not an edit: no undo entry. */
    void setActiveLayer(int layerId);
    void moveSelectionToLayer(int layerId);
    /** Whether hit-testing reaches layers other than the active one. View
     *  state proper: not written to the file, so no undo entry and no dirty
     *  flag either. */
    void setEditAllLayers(bool on);

    // ------------------------------------------------------------ pages ---

    /** A new empty page after the active one. Returns its id. */
    int addPage();
    /** A copy of @a pageId, with fresh ids, immediately after it. */
    int duplicatePage(int pageId);
    void deletePage(int pageId);
    void movePage(int pageId, int delta);
    void renamePage(int pageId, const QString &name);
    /** Turning a page: no undo entry, and it clears the selection, since a
     *  selection on a page you are no longer looking at is a trap. Written to
     *  the file, so it marks the document dirty. */
    void setActivePage(int index);

    /** Page Manager's Insert Page tab (FORMATS §14.8): @a count new pages with
     *  the first landing at @a atIndex, each inheriting the size, margins and
     *  master of the page it goes beside — which is what addPage() already does
     *  from the active page.
     *
     *  @a copyFrom is the page whose objects each new page starts with, or -1
     *  for empty pages; the copy reassigns every node and layer id and relinks
     *  the text chains, exactly as duplicatePage does, because two pages holding
     *  objects with the same ids is a document nothing here can reason about.
     *
     *  **One undo entry for the whole run**, which is the only reason this
     *  exists rather than a loop over addPage(): nine calls would be nine
     *  presses to undo a mistyped "insert 9". Returns how many went in. */
    int insertPages(int atIndex, int count, int copyFrom = -1);

    /** Page Manager's Delete Page tab: up to @a count pages from @a fromIndex,
     *  as one undo entry. A drawing keeps at least one page, so a request for
     *  more than there are takes what it can rather than being refused — the
     *  dialog's readout says how many that will be. Returns how many went. */
    int deletePages(int fromIndex, int count);

    /** A new master page. Returns its id. */
    int addMaster();
    void deleteMaster(int masterId);
    /** Assign @a masterId to the active page; 0 removes the assignment. */
    void assignMaster(int masterId);
    /** Switch between editing the pages and editing the masters. No undo
     *  entry, but it moves activePage, which is written: dirty. */
    void setEditingMaster(bool on);

    // ------------------------------------------------------ animation (§I) ---
    // UI-SPEC §14's modes and §10.3's Frames, Storyboard, Easing, Actions and
    // Slides panels. Frames and keyframes are Pages (FORMATS §21.1), so the
    // three frame commands are the page commands under different labels and
    // inherit undo rather than re-implementing it.

    /** File ▸ Mode ▸. One undo entry, because it is a document property —
     *  and it discards nothing, which is what UI-SPEC §14 promises. */
    void setMode(Doc::Mode m);

    /** Insert ▸ Frame / Keyframe, and the panels' Insert. A new empty frame
     *  after the current one, carrying the document's default duration. */
    int addFrame();
    /** The Frames panel's Clone: this frame again, ready to be nudged. */
    int cloneFrame();
    void deleteFrame();
    void setFrameDuration(int pageId, int ms);

    /** Onion skinning, the loop flag and the default duration. Like the grid:
     *  saved with the document and so dirtying, no undo entry (FORMATS
     *  §21.5). */
    void setAnim(const Doc::AnimSettings &a);

    /** Storyboard's Run Forward / Backward: copy every object the neighbouring
     *  keyframe does not have into it, **keeping its id**, which is what makes
     *  it the same object to tween against. Returns how many were copied. */
    int runObjects(bool forward);

    /** The Storyboard panel's per-object Tween toggle. */
    void setSelectionTween(bool on);
    bool selectionTweens() const;

    /** The Easing panel: the envelope for one attribute of the selection, for
     *  the segment that starts at the current keyframe. */
    void setSelectionEasing(const QString &attribute, const Doc::Easing &e);
    Doc::Easing selectionEasing(const QString &attribute) const;

    /** The Storyboard panel's Key Object: record the selection's current pose
     *  as its own key @a ms into the current keyframe's segment — a key at a
     *  time no keyframe sits on (FORMATS §21.11). A key already at that time is
     *  replaced, and a time outside the segment is refused. @returns how many
     *  objects were keyed. */
    int keySelection(int ms);

    /** Remove the selection's key at @a ms, or every one of its keys when
     *  @a ms is negative. @returns how many keys went. */
    int unkeySelection(int ms);

    /** The times the first selected object's keys sit at, ascending — the
     *  panel's readout and what Remove Key is offered against. */
    QVector<int> selectionKeyTimes() const;

    /** The Actions panel. Stored, never fired (FORMATS §21.9). */
    QVector<Doc::Action> selectionActions() const;
    void addAction(const Doc::Action &a);
    void removeAction(int index);

    // ------------------------------------------------------------- slides ---
    // A slide is a camera over the drawing, not a page (FORMATS §21.6).

    /** §7.32's Insert Slide. @a camera is snapped to the document's ratio. */
    int addSlide(const QRectF &camera);
    void deleteSlide(int slideId);
    void moveSlide(int slideId, int delta);
    /** Which slide the camera tool is editing. View state proper: not written
     *  to the file, so no undo entry and no dirty flag. */
    void setActiveSlide(int index);
    void mutateSlide(int slideId, const QString &what,
                     const std::function<void(Doc::Slide &)> &fn);
    /** The active slide, or nullptr when there is none. */
    const Doc::Slide *activeSlide() const;
    void setSlideRatio(const QString &ratio);

    // ---------------------------------------------------- group context ---

    /** Arrange ▸ Enter Group: the selected group becomes the context, so
     *  clicking selects the objects inside it rather than the group. Returns
     *  false when the selection is not a single group. */
    bool enterGroup();
    /** Leave the innermost group context, reselecting the group itself. */
    bool leaveGroup();
    /** The group currently being edited inside, or 0. */
    int groupContext() const { return m_groupContext.isEmpty() ? 0 : m_groupContext.last(); }
    /** The whole stack, outermost first — the status bar's breadcrumb. */
    const QVector<int> &groupContextStack() const { return m_groupContext; }

    /** §12.1's guide, pulled off a ruler. @returns the new guide's id — 0 when
     *  there is no page — because the caller usually wants to go on talking
     *  about the guide it has just made. */
    int addGuide(bool vertical, qreal at);
    /** Slide one guide to @a at. One call per gesture, not one per mouse move:
     *  the canvas draws the guide being dragged as a preview and comes here
     *  once, on release, so a drag is one undo entry whatever it ends up
     *  doing. */
    void moveGuide(int id, qreal at);
    void removeGuide(int id);
    /** The page's whole guide list at once, which is what §12.1's Guides
     *  Manager applies — one undo entry for a dialog's worth of edits, where
     *  add/move/remove per row would make Undo after it a dozen presses. A
     *  guide with no id is a new one and is given one here, so the dialog can
     *  hand back rows it invented without minting ids of its own. */
    void setGuides(const QVector<Doc::Guide> &guides);
    /** §12.1's View ▸ Clear Guides: every guide on the page gone as **one**
     *  entry, `Clear Guides`. A loop over removeGuide would make one entry per
     *  guide, so Undo afterwards would be one press per guide and not the one
     *  press that undoes the one thing that was asked for. @returns false when
     *  there is no page or no guide on it, leaving the stack untouched — an
     *  empty entry is worse than no entry, since Undo would then appear to do
     *  nothing. */
    bool clearGuides();

    /** §4 item 18's two overlays (g. 165). Which one a call is about. */
    enum class OverlayKind { Export, Print };

    /** Where an overlay sits. **Artwork-grade**: it is a rectangle somebody
     *  aimed and it is in the file, so moving it is an edit and one undo
     *  entry, told once on release like a guide (FORMATS §24.2). */
    void setOverlay(OverlayKind kind, const QRectF &rect);
    /** Whether it is on the page. An aid and not an edit, so no undo entry —
     *  the same row of FORMATS §24.1's table as the grid and the guides
     *  switch, and dirty for the same reason: it is written to the file. */
    void setOverlayVisible(OverlayKind kind, bool on);
    /** g. 166's Export Name. In `rect`'s row of §24.1's table and not
     *  `visible`'s — it is something somebody typed and would expect Ctrl+Z to
     *  take back — and merged under one key, so typing a name is one entry and
     *  not one per keystroke (§24.2). */
    void setOverlayName(OverlayKind kind, const QString &name);

    /** g. 166's Make Bitmap Fill: @a pixels enter the asset store and a
     *  library entry named @a name holds the key, so the fill survives the
     *  save before it has been painted on anything (FORMATS §34.3). One undo
     *  entry; false when there are no pixels to store.
     *
     *  The pixels are handed in rather than rendered here, because this layer
     *  has no renderer: the region on screen is `PictureExport::render`'s
     *  answer and the caller already holds it. */
    bool addBitmapFill(const QString &name, const QImage &pixels);
    /** The library entry itself, for the reader and for a caller that already
     *  has an asset in hand. Replaces an entry of the same name, the way
     *  `addPattern` does. */
    void addBitmap(const Doc::Bitmap &def);
    void deleteBitmap(const QString &name);

    /** g. 166's Make Vector Fill: every object the rectangle @a region touches
     *  becomes a tile in My Patterns under @a name. The *region* is the tile
     *  and not the objects' own bounds — it is the thing somebody aimed, and
     *  the empty paper they left inside it is part of the rhythm they aimed
     *  at. @returns false when nothing in reach has an outline to tile. */
    bool addPatternFromRegion(const QString &name, const QRectF &region);

    /** Drawing aids and measurement: saved in the file, so each one marks the
     *  document dirty (touch()), but none of them is an edit to the artwork and
     *  none makes an undo entry. */
    void setGridVisible(bool on);
    void setGuidesVisible(bool on);
    void setSnap(const Doc::Snap &s);
    void setUnits(Geom::Unit u);
    /** View ▸ Grid Spacing…'s two fields, as **one** undo entry — the one
     *  member of the group above that is an edit and not an aid. Whether the
     *  grid is *shown* is setGridVisible; what it is measured in is the step
     *  the snap moves by, so changing it moves the next thing you drag. */
    void setGrid(const Doc::Grid &g);
    /** g. 20's drawing scale. One of these rather than an artwork edit because
     *  it moves nothing: it changes what a measurement says. */
    void setDrawingScale(const Doc::DrawingScale &s);
    /** The page's own size: artwork, and one undo entry. */
    void setPageSize(qreal w, qreal h);

Q_SIGNALS:
    void changed();
    void selectionChanged();

private:
    friend class SnapshotCommand;
    friend class EditRun;

    void apply(const QString &what, const QString &mergeKey,
               const std::function<void(Doc::Document &, QVector<int> &)> &fn);

    /** The shared half of `setFillBitmap`, `setStrokeBitmap` and
     *  `setTransparencyBitmap`: the pixels enter the asset store and the field
     *  that references them is written in one undo entry.
     *
     *  @a intoGroups is the paint rule — a group carries no paint of its own,
     *  so a fill goes down to the leaves. A transparency mask passes false,
     *  because a mask over a group masks the composited group and not each
     *  child in turn, which is `blendMode`'s rule and for `blendMode`'s
     *  reason. */
    void applyBitmap(const QString &what, const Doc::Bitmap &image, const QImage &pixels,
                     const std::function<void(Doc::Node &, const Doc::Bitmap &)> &assign,
                     bool intoGroups = true);

    /** Edit the mask of every selected object that has one, skipping those that
     *  do not — the shared half of `setTransparencyScale` and
     *  `setTransparencyRotation`. */
    void mutateMasked(const QString &what, const QString &mergeKey,
                      const std::function<void(Doc::Bitmap &)> &fn);
    void restore(const State &s);

    /** Run @a fn over every selected node and, for a group, over every leaf
     *  inside it. One undo entry. */
    void styleSelection(const QString &what, const QString &mergeKey,
                        const std::function<void(Doc::Node &)> &fn);

    /** The same over the selected nodes *only*, never their children. Effects
     *  and styles go through here; see the §H section above for why. */
    void mutateSelectedTop(const QString &what, const QString &mergeKey,
                           const std::function<void(Doc::Node &)> &fn);

    /** Over every selected node that is a blend. One undo entry, and a
     *  selection holding no blend at all makes no entry: apply() discards an
     *  edit that changed nothing. */
    void mutateBlends(const QString &what, const QString &mergeKey,
                      const std::function<void(Doc::Blend &)> &fn);

    /** The same over every selected node that is a replication. */
    void mutateReplicates(const QString &what, const QString &mergeKey,
                          const std::function<void(Doc::Replicate &)> &fn);

    /** Autofit, applied to the chain @a id belongs to. Called by every text
     *  edit, so Grow frame cannot be left half-applied. */
    static void reflowText(Doc::Document &d, int id);

    /** Spread::Each over one object, downgraded to Whole.
     *
     *  The two are *meant* to agree there — Smart Sizing is about what happens
     *  between objects — and for a straight box they do. For a rotated one they
     *  would not: Each works off the axis-aligned world box and Whole off the
     *  oriented one, so "resize about the top-left" would pick a different
     *  top-left under a mode that is supposed to make no difference. Settled
     *  here, once, rather than in each of the three setters. */
    Spread spreadFor(Spread wanted) const;

    State m_state;
    QUndoStack m_undo;
    QString m_path;
    QHash<int, QTransform> m_baseline;
    /** The same objects' world boxes at pointer-down, for Spread::Each. Taken
     *  here rather than read live because a Smart Sizing drag scales each box
     *  it was handed: reading the box back out of a document this drag has
     *  already scaled once would compound the factor every move event. */
    QHash<int, QRectF> m_baselineBox;
    QString m_gestureKey;
    QString m_gestureName;
    int m_gestureSeq = 0;
    QVector<Doc::Node> m_clipboard;
    QVector<int> m_groupContext;
    bool m_touched = false; // see touch()
    QString m_runKey;       // see EditRun
    int m_undoLimit = 200;  // see setUndoLimit(); the stack has to be empty
};
