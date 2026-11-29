#pragma once

#include "Curve.h"
#include "Doc.h"

#include <QHash>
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

    bool isDirty() const { return !m_undo.isClean(); }
    void markSaved() { m_undo.setClean(); }

    QString path() const { return m_path; }
    void setPath(const QString &p) { m_path = p; }

    /** Replace everything — New, Open. Clears the history and the dirty flag,
     *  which FORMATS §3 flags as the easy thing to forget. */
    void reset(const Doc::Document &d, const QString &path = QString());

    // ------------------------------------------------------- selection ---
    // Selecting is not an edit and makes no undo entry, but the selection does
    // live in the snapshot, so undoing a delete brings the objects back *and*
    // reselects them.
    void setSelection(const QVector<int> &ids);
    void select(int id, bool additive = false);
    void selectAll();
    void clearSelection();
    bool isSelected(int id) const { return m_state.selection.contains(id); }

    // -------------------------------------------------------- mutations ---
    int addNode(const Doc::Node &n, const QString &what);
    void deleteSelection();
    void duplicateSelection();

    /** Pointer-down: remember the selection's transforms, so a drag applies its
     *  *total* transform to a baseline every frame instead of accumulating. */
    void beginGesture(const QString &what);
    void transformSelection(const QTransform &world);
    void endGesture();

    /** A one-shot world transform on the selection, its own undo entry. */
    void nudgeSelection(const QTransform &world, const QString &what);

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

    /** The Transparency panel: a gradient of transparency over the existing
     *  colour, from @a fromAlpha to @a toAlpha. */
    void applyTransparencyRamp(Doc::Paint::Kind kind, qreal fromAlpha, qreal toAlpha);

    /** The Transparency panel's Remove: every stop back to opaque. */
    void clearTransparency();

    /** The first selected node, or nullptr — what the panels read to show the
     *  selection's current values. */
    const Doc::Node *firstSelected() const;

    enum class Order { Front, Forward, Backward, Back };
    void reorderSelection(Order o);

    void groupSelection();
    void ungroupSelection();

    enum class Align { Left, HCentre, Right, Top, VCentre, Bottom };
    void alignSelection(Align a);

    /** Equal gaps between the outermost two, along one axis. */
    void distributeSelection(bool horizontal);

    /** Rotate, flip or scale the selection about its own centre. */
    void transformAboutCentre(const QTransform &m, const QString &what);

    void copySelection();
    void cutSelection();
    void paste();
    bool canPaste() const { return !m_clipboard.isEmpty(); }

    void addGuide(bool vertical, qreal at);
    void removeGuide(int id);

    /** Document fields that are view state, not artwork: no undo entry. */
    void setGridVisible(bool on);
    void setGuidesVisible(bool on);
    void setSnap(const Doc::Snap &s);
    void setUnits(Geom::Unit u);
    void setPageSize(qreal w, qreal h);

Q_SIGNALS:
    void changed();
    void selectionChanged();

private:
    friend class SnapshotCommand;

    void apply(const QString &what, const QString &mergeKey,
               const std::function<void(Doc::Document &, QVector<int> &)> &fn);
    void restore(const State &s);

    /** Run @a fn over every selected node and, for a group, over every leaf
     *  inside it. One undo entry. */
    void styleSelection(const QString &what, const QString &mergeKey,
                        const std::function<void(Doc::Node &)> &fn);

    State m_state;
    QUndoStack m_undo;
    QString m_path;
    QHash<int, QTransform> m_baseline;
    QString m_gestureKey;
    QString m_gestureName;
    int m_gestureSeq = 0;
    QVector<Doc::Node> m_clipboard;
};
