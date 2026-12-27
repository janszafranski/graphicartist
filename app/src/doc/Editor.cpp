#include "Editor.h"

#include "Blend.h"
#include "Gallery.h"
#include "Measure.h"
#include "Patterns.h"
#include "Replicate.h"
#include "Stencils.h"
#include "Raster.h"
#include "Styles.h"
#include "TextLayout.h"
#include "Anim.h"
#include "Trace.h"

#include <QFileInfo>
#include <QImage>
#include <QPainterPathStroker>
#include <QSet>
#include <QUndoCommand>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Doc;

namespace {

/** Where a node's own index sits in its parent's child list. */
QVector<Node> *parentList(Document &d, int id, int *indexOut)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    QVector<Node> *level = &(r.master ? d.masters : d.pages)[r.page].layers[r.layer].children;
    for (int i = 0; i < r.path.size() - 1; ++i)
        level = &(*level)[r.path.at(i)].children;
    *indexOut = r.path.last();
    return level;
}

/** g. 4 and g. 78: a contour's copies "show with decreasing/increasing
 *  greyscale levels". @a t is 0 at the original and 1 at the outermost step,
 *  and @a inside picks which end of the ramp the tier runs towards — outside
 *  grows and lightens towards white, inside shrinks and darkens towards black.
 *
 *  The *level* comes off the paint the step inherited, so a contour on a dark
 *  object starts dark and one on a pale object starts pale rather than both
 *  running the same fixed ramp. A gradient answers its first stop (`effective`)
 *  and collapses to a solid: a tier of ramps is not a greyscale level, and the
 *  guide asks for a level.
 *
 *  `None` stays `None`. A shape with no fill has nothing to grey, and giving it
 *  one would make the tier appear out of a selection the user can see through. */
Paint greyed(const Paint &p, qreal t, bool inside)
{
    if (p.kind == Paint::None)
        return p;
    const int from = qGray(p.effective().rgb());
    const int to = inside ? 0 : 255;
    const int g = qRound(from + (to - from) * t);
    return Paint::solid(QColor(g, g, g), p.alpha);
}

bool sameParent(const NodeRef &a, const NodeRef &b)
{
    return a.page == b.page && a.layer == b.layer && a.master == b.master
            && a.path.mid(0, a.path.size() - 1) == b.path.mid(0, b.path.size() - 1);
}

/** The same list, resolved from a reference taken earlier. Removing nodes can
 *  move the elements a `QVector<Node> *` pointed at, so an operation that
 *  deletes its operands and then inserts a result re-resolves in between. */
QVector<Node> *parentListAt(Document &d, const NodeRef &r)
{
    QVector<Page> &pages = r.master ? d.masters : d.pages;
    if (!r.isValid() || r.page >= pages.size())
        return nullptr;
    Page &page = pages[r.page];
    if (r.layer >= page.layers.size())
        return nullptr;
    QVector<Node> *level = &page.layers[r.layer].children;
    for (int i = 0; i < r.path.size() - 1; ++i) {
        if (r.path.at(i) >= level->size())
            return nullptr;
        level = &(*level)[r.path.at(i)].children;
    }
    return level;
}

/** Fresh ids for @a n and everything inside it, recorded in @a map so that
 *  references *between* the copies can be re-pointed afterwards. */
void reassignIds(Node *n, Document *d, QHash<int, int> *map = nullptr)
{
    const int was = n->id;
    n->id = d->takeId();
    if (map)
        map->insert(was, n->id);
    for (Node &c : n->children)
        reassignIds(&c, d, map);
}

/** Point a copy's text references at the other copies rather than at the
 *  originals: the shape-text container (FORMATS §15.8) and the frame chain.
 *
 *  A reference between two copied objects is part of what was copied — a
 *  duplicated shape and its text must come out as a pair, or the duplicate's
 *  words land inside the original's shape. A reference *out* of the copied set
 *  is left pointing where it pointed. */
void relinkTextRefs(Node *n, const QHash<int, int> &map)
{
    if (n->type == NodeType::Text) {
        n->text.shape = map.value(n->text.shape, n->text.shape);
        n->text.next = map.value(n->text.next, n->text.next);
        n->text.prev = map.value(n->text.prev, n->text.prev);
    }
    for (Node &c : n->children)
        relinkTextRefs(&c, map);
}

} // namespace

// The undo entry: the state before and the state after. Undo assigns the
// "before" back. Consecutive commits sharing a merge key collapse into one, so
// a drag that fires sixty commits is a single undo (FORMATS §3).
class SnapshotCommand : public QUndoCommand
{
public:
    SnapshotCommand(Editor *editor, Editor::State before, Editor::State after, const QString &text,
                    const QString &mergeKey)
        : QUndoCommand(text)
        , m_editor(editor)
        , m_before(std::move(before))
        , m_after(std::move(after))
        , m_key(mergeKey)
    {
    }

    void undo() override { m_editor->restore(m_before); }
    void redo() override { m_editor->restore(m_after); }

    int id() const override
    {
        if (m_key.isEmpty())
            return -1; // -1 means "never merge", which is QUndoStack's own rule
        return int(qHash(m_key) & 0x7fffffff);
    }

    bool mergeWith(const QUndoCommand *other) override
    {
        const auto *o = static_cast<const SnapshotCommand *>(other);
        if (o->m_key != m_key || m_key.isEmpty())
            return false;
        m_after = o->m_after;
        return true;
    }

private:
    Editor *m_editor;
    Editor::State m_before;
    Editor::State m_after;
    QString m_key;
};

// ----------------------------------------------------------------- editor ---

Editor::Editor(QObject *parent)
    : QObject(parent)
{
    m_undo.setUndoLimit(m_undoLimit); // bounds what snapshot undo can cost (FORMATS §10)
    m_state.doc = Document::blank();
}

void Editor::setUndoLimit(int entries)
{
    m_undoLimit = qBound(10, entries, 1000);
    // QUndoStack refuses a limit while it holds anything, and warns rather
    // than failing. Applied here when it can be, and in reset() otherwise.
    if (m_undo.count() == 0)
        m_undo.setUndoLimit(m_undoLimit);
}

void Editor::reset(const Document &d, const QString &path)
{
    m_state.doc = d;
    // A file that arrived from a build with a different idea of how a connector
    // routes, or that was written before `cmds` was cached at all, gets its
    // derived geometry built from the anchors it does carry. No undo entry and
    // no dirty flag: nothing about the drawing changed, only our drawing of it.
    Measure::refresh(&m_state.doc);
    m_state.selection.clear();
    m_baseline.clear();
    m_path = path;
    m_groupContext.clear();
    m_undo.clear(); // clears the history *and* the dirty flag (FORMATS §3)
    // Now that it is empty, a limit set while it was not can finally land.
    m_undo.setUndoLimit(m_undoLimit);
    m_touched = false;
    Q_EMIT changed();
    Q_EMIT selectionChanged();
}

void Editor::touch()
{
    m_touched = true;
}

void Editor::restore(const State &s)
{
    const bool selectionDiffers = s.selection != m_state.selection;
    m_state = s;
    // The drag baseline deliberately survives this. QUndoStack calls redo() on
    // every command it is handed, including the ones that merge into the
    // gesture already in progress — clearing the baseline here would make a
    // drag stop moving after its first frame.
    Q_EMIT changed();
    if (selectionDiffers)
        Q_EMIT selectionChanged();
}

void Editor::apply(const QString &what, const QString &mergeKey,
                   const std::function<void(Document &, QVector<int> &)> &fn)
{
    // The edit is made on a *copy* and only reaches m_state through restore(),
    // which is the one place that decides what to tell the window.
    //
    // It used to run on m_state directly, and that quietly broke every edit
    // that changes the selection: restore() compares the selection it is handed
    // against the current one to decide whether to emit selectionChanged, and
    // against a state already mutated in place the answer was always "no". So
    // Group, Ungroup, the booleans, Create Contour, Blend — every command that
    // leaves its own result selected — changed the selection and told nobody,
    // and §7.1's two Pointer variants and §8's overlays went on showing the
    // row for whatever had been selected before. This is also no more copying
    // than before: one copy here instead of a `before` and an `after`.
    State before = m_state;
    State after = before;
    fn(after.doc, after.selection);
    // §B's derived geometry, here and nowhere else. A dimension line that
    // measures a moved object and a connector whose flowchart node was dragged
    // have to be rebuilt by the *same* edit that moved the thing — in the same
    // snapshot, so one gesture is still one undo entry and undoing a move
    // restores the number that was on the drawing before it (FORMATS §37.2).
    //
    // Doing it here rather than in each mutator is what makes "every dimension
    // updates" true of every edit there is and not of the handful somebody
    // remembered: a move, a resize, a rotate, a group, a delete, an undo, a
    // style change, a scale change, a paste. The mutators above do not know
    // this type exists.
    Measure::refresh(&after.doc);
    if (after.doc == before.doc && after.selection == before.selection)
        return; // a no-op edit should not land an undo entry
    // An EditRun is a statement about the gesture the *user* is making, so it
    // outranks a key a mutator minted for its own internal grouping —
    // setPlacementSize numbers each call so a resize's two halves merge with
    // each other, which left a spun W field at one entry per step.
    const QString key = m_runKey.isEmpty() ? mergeKey : m_runKey;
    m_undo.push(new SnapshotCommand(this, std::move(before), std::move(after), what, key));
}

// -------------------------------------------------------------- selection ---

void Editor::setSelection(const QVector<int> &ids)
{
    QVector<int> keep;
    for (int id : ids) {
        if (find(m_state.doc, id) && !keep.contains(id))
            keep.push_back(id);
    }
    if (keep == m_state.selection)
        return;
    m_state.selection = keep;
    Q_EMIT selectionChanged();
    Q_EMIT changed();
}

void Editor::select(int id, bool additive)
{
    QVector<int> next = additive ? m_state.selection : QVector<int>();
    if (id > 0) {
        if (next.contains(id))
            next.removeAll(id);
        else
            next.push_back(id);
    }
    setSelection(next);
}

QVector<int> Editor::selectableIds() const
{
    QVector<int> ids;
    // Inside a group, the group's members *are* the page as far as selecting
    // goes — that is what entering one means, and a Ctrl+A that jumped back out
    // to the whole page would be a way of leaving the group by accident.
    if (const int group = groupContext()) {
        if (const Node *g = Doc::find(m_state.doc, group)) {
            for (const Node &n : g->children)
                ids.push_back(n.id);
        }
        return ids;
    }
    const Page *p = m_state.doc.page();
    if (p) {
        for (const Layer &l : p->layers) {
            if (!l.visible || l.locked)
                continue;
            for (const Node &n : l.children)
                ids.push_back(n.id);
        }
    }
    return ids;
}

void Editor::selectAll()
{
    setSelection(selectableIds());
}

void Editor::invertSelection()
{
    QVector<int> next;
    for (int id : selectableIds()) {
        if (!isSelected(id))
            next.push_back(id);
    }
    setSelection(next);
}

void Editor::selectByType(NodeType type)
{
    QVector<int> next;
    for (int id : selectableIds()) {
        if (const Node *n = Doc::find(m_state.doc, id); n && n->type == type)
            next.push_back(id);
    }
    setSelection(next);
}

void Editor::clearSelection()
{
    setSelection({});
}

// -------------------------------------------------------------- mutations ---

int Editor::addNode(const Node &n, const QString &what, bool select)
{
    int newId = 0;
    apply(what, QString(), [&](Document &d, QVector<int> &sel) {
        Layer *l = d.layer();
        if (!l || l->locked)
            return;
        Node copy = n;
        // Allocating inside the command means undo rolls the counter back with
        // the object, so an id can never be issued twice for two live objects.
        copy.id = d.takeId();
        if (copy.name.isEmpty())
            copy.name = what;
        l->children.push_back(copy);
        newId = copy.id;
        sel = select ? QVector<int>{copy.id} : QVector<int>{};
    });
    return newId;
}

void Editor::deleteSelection()
{
    if (m_state.selection.isEmpty())
        return;
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Delete"), QString(), [&](Document &d, QVector<int> &sel) {
        for (int id : ids) {
            int idx = -1;
            if (QVector<Node> *list = parentList(d, id, &idx))
                list->removeAt(idx);
        }
        sel.clear();
    });
}

void Editor::duplicateSelection()
{
    if (m_state.selection.isEmpty())
        return;
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Duplicate"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> made;
        QHash<int, int> map;
        QVector<QPair<int, Node>> pending; // the source id, and its copy
        for (int id : ids) {
            const Node *src = find(d, id);
            int idx = -1;
            if (!src || !parentList(d, id, &idx))
                continue;
            Node copy = *src;
            reassignIds(&copy, &d, &map);
            copy.t = Geom::mul(Geom::translate(10, 10), copy.t);
            pending.push_back({id, copy});
            made.push_back(copy.id);
        }
        // Every new id is known before anything is linked, so a pair
        // duplicated together comes out as a pair. The parent list is resolved
        // again per copy rather than held across the loop: pushing into one
        // level can move the vector another level is nested inside.
        for (auto &p : pending) {
            relinkTextRefs(&p.second, map);
            int idx = -1;
            if (QVector<Node> *list = parentList(d, p.first, &idx))
                list->push_back(p.second);
        }
        sel = made;
    });
}

void Editor::beginGesture(const QString &what)
{
    m_baseline.clear();
    m_baselineBox.clear();
    for (int id : m_state.selection) {
        if (const Node *n = find(m_state.doc, id)) {
            m_baseline.insert(id, n->t);
            m_baselineBox.insert(id, worldBounds(m_state.doc, id));
        }
    }
    m_gestureName = what;
    m_gestureKey = QStringLiteral("gesture-%1").arg(++m_gestureSeq);
}

void Editor::transformSelection(const QTransform &world)
{
    transformSelectionEach([&world](const QRectF &) { return world; });
}

void Editor::transformSelectionEach(const std::function<QTransform(const QRectF &box)> &world)
{
    if (m_baseline.isEmpty() || !world)
        return;
    const QHash<int, QTransform> baseline = m_baseline;
    const QHash<int, QRectF> boxes = m_baselineBox;
    apply(m_gestureName, m_gestureKey, [&](Document &d, QVector<int> &) {
        for (auto it = baseline.cbegin(); it != baseline.cend(); ++it) {
            Node *n = find(d, it.key());
            if (!n || n->locked)
                continue;
            // Whole hands back the same matrix for every box, so this is one
            // call for both spreads and the conjugation below is written once.
            const QTransform m = world(boxes.value(it.key()));
            // A node's transform is local to its parent, so a world-space edit
            // has to be conjugated by the parent chain: local' = P⁻¹·M·P·local.
            const QTransform p = parentTransform(d, it.key());
            n->t = Geom::mul(p.inverted(), Geom::mul(m, Geom::mul(p, it.value())));
        }
    });
}

void Editor::endGesture()
{
    m_baseline.clear();
    m_baselineBox.clear();
    m_gestureKey.clear();
}

void Editor::nudgeSelection(const QTransform &world, const QString &what,
                            const QString &mergeKey)
{
    beginGesture(what);
    // A one-shot edit does not merge with the next one unless the caller hands
    // over a key of its own — which setPlacementSize does, so its transform and
    // its line-weight correction land as one undo entry rather than two.
    m_gestureKey = mergeKey;
    transformSelection(world);
    endGesture();
}

void Editor::nudgeSelectionEach(const std::function<QTransform(const QRectF &box)> &world,
                                const QString &what, const QString &mergeKey)
{
    beginGesture(what);
    m_gestureKey = mergeKey;
    transformSelectionEach(world);
    endGesture();
}

void Editor::editNode(int id, const QString &what, const QString &mergeKey,
                      const std::function<void(Node &)> &fn)
{
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (n && !n->locked)
            fn(*n);
    });
}

void Editor::editCurve(int id, const QString &what, const QString &mergeKey,
                       const std::function<void(QVector<Curve::Sub> &)> &fn)
{
    editNode(id, what, mergeKey, [&fn](Node &n) {
        if (n.type != NodeType::Path)
            return;
        QVector<Curve::Sub> subs = Curve::fromCmds(n.cmds);
        fn(subs);
        n.cmds = Curve::toCmds(subs);
    });
}

int Editor::convertSelectionToCurves()
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return 0;
    int changed = 0;
    apply(QStringLiteral("Convert to Curves"), QString(), [&](Document &d, QVector<int> &) {
        std::function<void(Node &)> convert = [&](Node &n) {
            if (n.type == NodeType::Group) {
                for (Node &c : n.children)
                    convert(c);
                return;
            }
            if (n.type == NodeType::Text) {
                // Text converts to its own glyph outline — the same path the
                // renderer was already filling, so the shape does not change.
                // The document is passed in because a linked frame's text
                // depends on the frames before it (§15.2).
                const QVector<PathCmd> cmds =
                        Curve::fromPainterPath(TextLayout::outline(n, &d));
                if (cmds.isEmpty())
                    return;
                if (Node *prev = n.text.prev ? find(d, n.text.prev) : nullptr)
                    prev->text.next = n.text.next;
                if (Node *next = n.text.next ? find(d, n.text.next) : nullptr)
                    next->text.prev = n.text.prev;
                n.type = NodeType::Path;
                n.cmds = cmds;
                n.evenOdd = false; // glyph counters are wound, not even-odd
                n.text = TextBody();
                n.w = n.h = 0;
                ++changed;
                return;
            }
            if (Curve::toCurves(&n))
                ++changed;
        };
        for (int id : ids) {
            if (Node *n = find(d, id); n && !n->locked)
                convert(*n);
        }
    });
    return changed;
}

int Editor::addFlood(const Node &n, bool select)
{
    if (n.cmds.isEmpty())
        return 0;
    int newId = 0;
    apply(tr("Flood"), QString(), [&](Document &d, QVector<int> &sel) {
        Layer *l = d.layer();
        if (!l || l->locked)
            return;
        Node copy = n;
        copy.id = d.takeId();
        // The bottom of the layer, not the top — see Editor.h for why that is
        // Inflate's doing and not a preference.
        l->children.prepend(copy);
        newId = copy.id;
        if (select)
            sel = {copy.id};
    });
    return newId;
}

void Editor::booleanSelection(Boolean op)
{
    if (m_state.selection.size() < 2)
        return;
    const QVector<int> ids = m_state.selection;
    const char *names[] = {"Add", "Subtract", "Intersect", "Exclude", "Divide"};
    apply(QLatin1String(names[int(op)]), QString(), [&](Document &d, QVector<int> &sel) {
        // Bottom to top, because every rule below — whose style the result
        // takes, what Subtract keeps — is stated in stacking order.
        QVector<int> order = ids;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int ia = -1, ib = -1;
            parentList(d, a, &ia);
            parentList(d, b, &ib);
            return ia < ib;
        });

        QVector<QPainterPath> paths;
        for (int id : order) {
            const Node *n = find(d, id);
            if (!n || n->type == NodeType::Group || n->path().isEmpty())
                continue;
            paths.push_back(worldTransform(d, id).map(n->path()));
        }
        if (paths.size() < 2)
            return;

        QVector<QPainterPath> results;
        if (op == Boolean::Divide) {
            // Every region of the arrangement, as its own object: the two
            // differences plus the overlap. Only defined for a pair.
            const QPainterPath a = paths.at(0);
            const QPainterPath b = paths.at(1);
            results << a.intersected(b) << a.subtracted(b) << b.subtracted(a);
        } else if (op == Boolean::Exclude) {
            // Exclude is **not** a fold, and that is a performance decision
            // with a number behind it (FORMATS §12.5). Written as one, each
            // step costs three clips of an accumulator that is getting more
            // fragmented, and fifty overlapping ellipses took 2.5 seconds —
            // twelve times the budget this operation is held to.
            //
            // The symmetric difference of n regions is the set of points
            // covered an *odd* number of times, which is exactly what an
            // even-odd fill of all the outlines together means. So say that,
            // and ask the clipper once for real outlines.
            QPainterPath odd;
            odd.setFillRule(Qt::OddEvenFill);
            for (const QPainterPath &p : paths)
                odd.addPath(p);
            results << odd.simplified();
        } else {
            QPainterPath acc = paths.first();
            for (int i = 1; i < paths.size(); ++i) {
                const QPainterPath &p = paths.at(i);
                switch (op) {
                case Boolean::Unite:
                    acc = acc.united(p);
                    break;
                case Boolean::Subtract:
                    acc = acc.subtracted(p);
                    break;
                case Boolean::Intersect:
                    acc = acc.intersected(p);
                    break;
                case Boolean::Exclude:
                case Boolean::Divide:
                    break;
                }
            }
            results << acc;
        }

        const Node *bottom = find(d, order.first());
        if (!bottom)
            return;
        Node style = *bottom;

        const NodeRef home = locate(d, order.first());
        int at = home.path.isEmpty() ? 0 : home.path.last();
        for (int id : order) {
            const NodeRef r = locate(d, id);
            int idx = -1;
            if (QVector<Node> *l = parentList(d, id, &idx)) {
                l->removeAt(idx);
                if (sameParent(r, home) && idx < at)
                    --at;
            }
        }
        QVector<Node> *list = parentListAt(d, home);
        if (!list)
            return;
        at = qBound(0, at, list->size());

        QVector<int> made;
        for (const QPainterPath &r : results) {
            if (r.isEmpty())
                continue;
            Node n;
            n.type = NodeType::Path;
            n.name = QLatin1String(names[int(op)]);
            // The operands' transforms are consumed by the clip, so the result
            // carries world geometry under the identity. That is the one place
            // in this application where geometry is baked, and it is forced:
            // two differently transformed outlines have no shared local space.
            n.cmds = Curve::fromPainterPath(r);
            n.evenOdd = r.fillRule() == Qt::OddEvenFill;
            n.fill = style.fill;
            n.stroke = style.stroke;
            n.opacity = style.opacity;
            n.id = d.takeId();
            list->insert(at++, n);
            made.push_back(n.id);
        }
        sel = made;
    });
}

void Editor::combineSelection()
{
    if (m_state.selection.size() < 2)
        return;
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Combine"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> order = ids;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int ia = -1, ib = -1;
            parentList(d, a, &ia);
            parentList(d, b, &ib);
            return ia < ib;
        });

        Node out;
        out.type = NodeType::Path;
        out.name = QStringLiteral("Combined");
        out.evenOdd = true;
        bool styled = false;
        for (int id : order) {
            const Node *n = find(d, id);
            if (!n || n->type == NodeType::Group)
                continue;
            const QPainterPath world = worldTransform(d, id).map(n->path());
            if (world.isEmpty())
                continue;
            out.cmds += Curve::fromPainterPath(world);
            if (!styled) {
                out.fill = n->fill;
                out.stroke = n->stroke;
                out.opacity = n->opacity;
                styled = true;
            }
        }
        if (out.cmds.isEmpty())
            return;

        const NodeRef home = locate(d, order.first());
        int at = home.path.isEmpty() ? 0 : home.path.last();
        for (int id : order) {
            const NodeRef r = locate(d, id);
            int idx = -1;
            if (QVector<Node> *l = parentList(d, id, &idx)) {
                l->removeAt(idx);
                if (sameParent(r, home) && idx < at)
                    --at;
            }
        }
        QVector<Node> *list = parentListAt(d, home);
        if (!list)
            return;
        out.id = d.takeId();
        list->insert(qBound(0, at, list->size()), out);
        sel = {out.id};
    });
}

void Editor::splitSelection()
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(QStringLiteral("Split"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> made;
        for (int id : ids) {
            const Node *src = find(d, id);
            if (!src || src->type != NodeType::Path)
                continue;
            const QVector<Curve::Sub> subs = Curve::fromCmds(src->cmds);
            if (subs.size() < 2) {
                made.push_back(id);
                continue;
            }
            int at = -1;
            QVector<Node> *list = parentList(d, id, &at);
            if (!list)
                continue;
            Node base = *src;
            list->removeAt(at);
            for (const Curve::Sub &s : subs) {
                Node n = base;
                n.cmds = Curve::toCmds({s});
                n.id = d.takeId();
                list->insert(at++, n);
                made.push_back(n.id);
            }
        }
        if (!made.isEmpty())
            sel = made;
    });
}

// --------------------------------------------- §7.12's Shape Builder ---

QVector<int> Editor::shapeBuilderJoin(int pressId, int releaseId, const ShapeBuild::Options &o)
{
    if (pressId <= 0 || releaseId <= 0 || pressId == releaseId)
        return {};
    QVector<int> made;
    apply(tr("Shape Builder"), QString(), [&](Document &d, QVector<int> &sel) {
        const Node *a = find(d, pressId);
        const Node *b = find(d, releaseId);
        if (!a || !b || a->locked || b->locked)
            return;
        if (a->type == NodeType::Group || b->type == NodeType::Group)
            return;
        // A dimension line or a connector is refused for the reason Doc.h gives
        // for every other reshaping command: its outline is derived from what it
        // measures, so a welded one would stop agreeing with it.
        if (isDerived(a->type) || isDerived(b->type))
            return;
        // Both in the same parent, which is the rule createBlend holds and for
        // the same reason: a result that replaces both operands needs one place
        // to land, and hit-testing only ever hands this tool top-level objects.
        const NodeRef ra = locate(d, pressId);
        const NodeRef rb = locate(d, releaseId);
        if (!ra.isValid() || !rb.isValid() || !sameParent(ra, rb))
            return;

        int ia = -1, ib = -1;
        QVector<Node> *list = parentList(d, pressId, &ia);
        parentList(d, releaseId, &ib);
        if (!list || ia < 0 || ib < 0)
            return;

        // Bottom-most first. Subtract takes the upper region out of the lower
        // one and #3's two "whose style" entries are stated in stacking order,
        // so which end of the drag was the press decides nothing — which is what
        // lets Alt invert the mode halfway through a drag.
        const int bottomId = ia < ib ? pressId : releaseId;
        const int topId = ia < ib ? releaseId : pressId;
        const QPainterPath bottom = worldTransform(d, bottomId).map(find(d, bottomId)->path());
        const QPainterPath top = worldTransform(d, topId).map(find(d, topId)->path());
        if (bottom.isEmpty() || top.isEmpty())
            return;
        const QPainterPath result = ShapeBuild::combine(bottom, top, o.mode);
        if (result.isEmpty())
            return; // Subtract took the whole of the lower shape away

        const QVector<QPainterPath> pieces = o.result == ShapeBuild::Result::Separate
                ? ShapeBuild::regions(result)
                : QVector<QPainterPath>{result};
        if (pieces.isEmpty())
            return;

        // #3. `CurrentDefaults` has no node behind it — #6 and #7's swatches
        // are in the options, which is where the caller put them.
        const Node *style = nullptr;
        switch (o.style) {
        case ShapeBuild::StyleFrom::Topmost:
            style = find(d, topId);
            break;
        case ShapeBuild::StyleFrom::Bottommost:
            style = find(d, bottomId);
            break;
        case ShapeBuild::StyleFrom::CurrentDefaults:
            break;
        }
        Node proto;
        proto.type = NodeType::Path;
        proto.name = tr("Shape Builder");
        if (style) {
            proto.fill = style->fill;
            proto.stroke = style->stroke;
            proto.opacity = style->opacity;
        } else {
            proto.fill = o.fill;
            proto.stroke = o.stroke;
        }

        // Where it lands: the lower operand's own slot, so a weld does not jump
        // to the front of the layer on its way into existence. With #4 on, the
        // operands are still there and the result goes above the upper one —
        // below it, the thing the gesture just made would be invisible.
        int at = qMin(ia, ib);
        if (o.keepOriginals) {
            at = qMax(ia, ib) + 1;
        } else {
            list->removeAt(qMax(ia, ib));
            list->removeAt(qMin(ia, ib));
        }
        at = qBound(0, at, list->size());
        for (const QPainterPath &piece : pieces) {
            Node n = proto;
            // World geometry under the identity, for the reason the booleans
            // bake theirs: two differently transformed outlines have no shared
            // local space to express the result in.
            n.cmds = ShapeBuild::toCmds(piece, o.cleanResult);
            if (n.cmds.isEmpty())
                continue;
            n.evenOdd = piece.fillRule() == Qt::OddEvenFill;
            n.id = d.takeId();
            list->insert(at++, n);
            made.push_back(n.id);
        }
        sel = made;
    });
    return made;
}

QVector<int> Editor::shapeBuilderSplit(int id, QPointF at, const ShapeBuild::Options &o)
{
    if (id <= 0)
        return {};
    QVector<int> made;
    apply(tr("Shape Builder"), QString(), [&](Document &d, QVector<int> &sel) {
        const Node *src = find(d, id);
        if (!src || src->locked || src->type == NodeType::Group || isDerived(src->type))
            return;
        const QPainterPath world = worldTransform(d, id).map(src->path());
        if (world.isEmpty())
            return;

        // The knife: every other drawn object beside it that its outline
        // actually crosses. Annotation is not artwork, so a dimension line
        // lying over the shape is not an edge of it.
        const NodeRef home = locate(d, id);
        QPainterPath knife;
        for (int other : allIds(d)) {
            if (other == id)
                continue;
            const Node *n = find(d, other);
            if (!n || n->type == NodeType::Group || isDerived(n->type))
                continue;
            if (!sameParent(locate(d, other), home))
                continue;
            const QPainterPath p = worldTransform(d, other).map(n->path());
            if (p.isEmpty() || !p.intersects(world))
                continue;
            knife.addPath(p);
        }

        // Inside the knife and outside it, each taken apart into regions. With
        // no neighbour over it the shape's own outlines are still a knife of a
        // kind — a Combine result, or anything else holding two regions, comes
        // apart here with nothing else on the page.
        QVector<QPainterPath> pieces;
        if (knife.isEmpty()) {
            pieces = ShapeBuild::regions(world);
        } else {
            pieces = ShapeBuild::regions(world.subtracted(knife));
            pieces += ShapeBuild::regions(world.intersected(knife));
        }
        if (pieces.size() < 2)
            return;

        int index = -1;
        QVector<Node> *list = parentList(d, id, &index);
        if (!list || index < 0)
            return;

        // Built fresh rather than copied: a Picture's outline is its frame, and
        // a copy would be a path node still carrying the pixels.
        Node proto;
        proto.type = NodeType::Path;
        proto.name = src->name;
        proto.fill = src->fill;
        proto.stroke = src->stroke;
        proto.opacity = src->opacity;

        list->removeAt(index);
        int slot = index;
        int clicked = 0;
        for (const QPainterPath &piece : pieces) {
            // Subtract drops the region under the click. That is the whole of
            // what #1 means to a click, and it is the same thing it means to a
            // drag: the upper region goes away.
            const bool under = piece.contains(at);
            if (under && o.mode == ShapeBuild::Mode::Subtract)
                continue;
            Node n = proto;
            n.cmds = ShapeBuild::toCmds(piece, o.cleanResult);
            if (n.cmds.isEmpty())
                continue;
            n.evenOdd = piece.fillRule() == Qt::OddEvenFill;
            n.id = d.takeId();
            list->insert(slot++, n);
            made.push_back(n.id);
            if (under)
                clicked = n.id;
        }
        // The piece under the pointer is what the click was about, so it is
        // what comes out selected — the Layers tab then shows the split *and*
        // which half you asked for.
        sel = clicked ? QVector<int>{clicked} : made;
    });
    return made;
}

int Editor::releaseShapeBuilder()
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return 0;
    int made = 0;
    apply(tr("Release"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> result;
        for (int id : ids) {
            const Node *src = find(d, id);
            int index = -1;
            QVector<Node> *list = src ? parentList(d, id, &index) : nullptr;
            // Local geometry and the node keeps its own transform, unlike the
            // two gestures above: Release takes one object apart where it
            // stands, so there is nothing to bake.
            const QVector<QPainterPath> pieces =
                    src && !src->locked && src->type == NodeType::Path
                    ? ShapeBuild::regions(src->path())
                    : QVector<QPainterPath>();
            if (pieces.size() < 2 || !list || index < 0) {
                result.push_back(id);
                continue;
            }
            Node base = *src;
            list->removeAt(index);
            for (const QPainterPath &piece : pieces) {
                Node n = base;
                n.cmds = Curve::fromPainterPath(piece);
                n.evenOdd = piece.fillRule() == Qt::OddEvenFill;
                n.id = d.takeId();
                list->insert(index++, n);
                result.push_back(n.id);
                ++made;
            }
        }
        sel = result;
    });
    return made;
}

int Editor::createContour(const Contour &c)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return 0;
    const int steps = qBound(1, c.steps, 50);
    const qreal difference = qAbs(c.difference);
    if (difference < 0.01)
        return 0;

    int made = 0;
    apply(QStringLiteral("Create Contour"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> result;
        for (int id : ids) {
            const Node *src = find(d, id);
            if (!src || src->type == NodeType::Group)
                continue;
            // World geometry, for the same reason the booleans bake theirs: a
            // contour is an offset by a distance on the page, and a distance on
            // the page has no meaning in a scaled object's local space.
            const QPainterPath world = worldTransform(d, id).map(src->path());
            if (world.isEmpty())
                continue;

            int at = -1;
            QVector<Node> *list = parentList(d, id, &at);
            if (!list)
                continue;
            const Node base = *src;

            QVector<Node> tier;
            for (int i = 1; i <= steps; ++i) {
                const qreal dist = difference * i / steps;
                QPainterPathStroker stroker;
                // The stroker makes a ribbon centred on the outline, so a
                // ribbon 2·dist wide reaches dist to each side of it.
                stroker.setWidth(dist * 2);
                stroker.setJoinStyle(c.join);
                stroker.setMiterLimit(c.mitre);
                stroker.setCapStyle(Qt::FlatCap);
                const QPainterPath ribbon = stroker.createStroke(world);
                const QPainterPath p = c.inside ? world.subtracted(ribbon)
                                                : world.united(ribbon);
                if (p.isEmpty())
                    break; // an inside contour eats the shape and then has nothing left

                Node n = base;
                n.type = NodeType::Path;
                n.name = tr("Contour %1").arg(i);
                n.cmds = Curve::fromPainterPath(p);
                n.evenOdd = p.fillRule() == Qt::OddEvenFill;
                n.t = QTransform();
                n.clip.clear();
                n.children.clear();
                // An effect is sized for the object it was authored on; copying
                // it onto a larger outline is a worse guess than not copying it.
                n.effects.clear();
                n.style.clear();
                // g. 78's greyscale ramp. Everything else about the paint
                // travels — width, dash, caps, join, arrowheads — because the
                // guide tiers the *levels* and not the pen.
                const qreal t = qreal(i) / steps;
                n.fill = greyed(base.fill, t, c.inside);
                n.stroke.paint = greyed(base.stroke.paint, t, c.inside);
                n.id = d.takeId();
                tier.push_back(n);
            }
            if (tier.isEmpty())
                continue;

            // `tier` runs by increasing distance from the original, so tier[0]
            // is the narrowest outside contour and the *widest* inside one.
            //
            // Index 0 of the child list is the back, and a wider shape covers a
            // narrower one, so the widest step has to be furthest from the eye
            // or the tiering is invisible:
            //
            //   outside   [ widest … narrowest, original ]
            //   inside    [ original, widest … narrowest ]
            //
            // Outside grows away from the original and inside shrinks towards
            // the front, which is why one loop direction serves both: a fixed
            // insertion point at `at` reverses the tier, an advancing one at
            // `at + 1 + i` preserves it.
            for (int i = 0; i < tier.size(); ++i)
                list->insert(c.inside ? at + 1 + i : at, tier[i]);
            for (const Node &n : tier)
                result.push_back(n.id);
            made += tier.size();
        }
        if (!result.isEmpty())
            sel = result;
    });
    return made;
}

int Editor::roughenSelection(const Curve::Roughen &r)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return 0;

    int changed = 0;
    apply(tr("Roughen"), QString(), [&](Document &d, QVector<int> &) {
        // Local space, unlike createContour's world space: roughening perturbs
        // the object's *own* outline, so a scaled object keeps its scale and
        // comes out with jitter scaled to match. A contour is a distance on the
        // page and has to be measured there; a wobble is part of the drawing.
        quint32 seed = r.seed;
        std::function<void(Node &)> rough = [&](Node &n) {
            if (n.type == NodeType::Group) {
                for (Node &c : n.children)
                    rough(c);
                return;
            }
            // On a copy, so an object that turns out to have no outline is not
            // left converted to a curve it was never roughened into.
            Node work = n;
            if (work.type != NodeType::Path && !Curve::toCurves(&work))
                return; // a picture or a text object: nothing to perturb
            Curve::Roughen own = r;
            own.seed = seed++;
            const QVector<PathCmd> cmds =
                    Curve::toCmds(Curve::roughen(Curve::fromCmds(work.cmds), own));
            if (cmds.isEmpty())
                return;
            work.cmds = cmds;
            n = work;
            ++changed;
        };
        for (int id : ids) {
            if (Node *n = find(d, id); n && !n->locked)
                rough(*n);
        }
    });
    return changed;
}

// ----------------------------------------------------------------- blends ---

int Editor::createBlend(int firstId, int secondId, const Blend &settings)
{
    if (firstId <= 0 || secondId <= 0 || firstId == secondId)
        return 0;
    int made = 0;
    apply(tr("Blend"), QString(), [&](Document &d, QVector<int> &sel) {
        const Node *a = find(d, firstId);
        const Node *b = find(d, secondId);
        if (!a || !b || a->locked || b->locked)
            return;
        // Both have to be direct children of the same layer: the two end up in
        // one group, and a group cannot straddle two layers or reach into
        // another group. Which is also everything the Blend tool can hand us —
        // hit-testing answers with top-level objects.
        const NodeRef ra = locate(d, firstId);
        const NodeRef rb = locate(d, secondId);
        if (!ra.isValid() || !rb.isValid() || ra.page != rb.page || ra.layer != rb.layer
            || ra.master != rb.master || ra.path.size() != 1 || rb.path.size() != 1)
            return;

        Node g;
        g.type = NodeType::Group;
        g.name = tr("Blend");
        g.blend = settings;
        g.blend.on = true;
        g.blend.path.clear(); // a new blend is straight; Fit to Curve bends it
        // The group takes the identity transform and the two keep their own, so
        // blending never moves anything — the same rule as Group.
        Node first = *a;
        first.t = Geom::mul(parentTransform(d, firstId), first.t);
        Node second = *b;
        second.t = Geom::mul(parentTransform(d, secondId), second.t);
        g.children = {first, second};

        int ia = -1;
        QVector<Node> *list = parentList(d, firstId, &ia);
        int ib = -1;
        parentList(d, secondId, &ib);
        if (!list || ia < 0 || ib < 0)
            return;
        // The blend lands where the further-back of the two was, so it does not
        // jump to the front of the layer on its way into existence. Removing
        // the higher index first is what keeps the lower one valid.
        const int at = qMin(ia, ib);
        list->removeAt(qMax(ia, ib));
        list->removeAt(at);
        g.id = d.takeId();
        list->insert(at, g);
        sel = {g.id};
        made = g.id;
    });
    return made;
}

const Node *Editor::selectedBlend() const
{
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (n && n->isBlend())
            return n;
    }
    return nullptr;
}

void Editor::mutateBlends(const QString &what, const QString &mergeKey,
                          const std::function<void(Doc::Blend &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (n && n->isBlend())
                fn(n->blend);
        }
    });
}

void Editor::setBlendSteps(int steps)
{
    const int want = qBound(1, steps, 200);
    mutateBlends(tr("Blend Steps"), QStringLiteral("blend-steps"),
                 [want](Blend &b) { b.steps = want; });
}

void Editor::setBlendProfile(bool position, const Easing &e)
{
    mutateBlends(position ? tr("Position Profile") : tr("Attribute Profile"), QString(),
                 [position, e](Blend &b) {
                     if (position)
                         b.position = e;
                     else
                         b.attribute = e;
                 });
}

void Editor::setBlendColourSpace(Blend::Space s)
{
    mutateBlends(tr("Colour Blend Type"), QString(), [s](Blend &b) { b.colour = s; });
}

void Editor::setBlendLine(bool on)
{
    mutateBlends(tr("Blend line"), QString(), [on](Blend &b) { b.line = on; });
}

void Editor::reverseBlend()
{
    const QVector<int> ids = m_state.selection;
    apply(tr("Reverse Blend"), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (n && n->isBlend())
                std::swap(n->children[0], n->children[1]);
        }
    });
}

bool Editor::fitBlendToCurve()
{
    const QVector<int> ids = m_state.selection;
    bool fitted = false;
    apply(tr("Fit Blend to Curve"), QString(), [&](Document &d, QVector<int> &sel) {
        int blendId = 0;
        int curveId = 0;
        for (int id : ids) {
            const Node *n = find(d, id);
            if (!n)
                continue;
            if (!blendId && n->isBlend())
                blendId = id;
            else if (!curveId && (n->type == NodeType::Line || n->type == NodeType::Path))
                curveId = id;
        }
        if (!blendId || !curveId)
            return;

        bool invertible = false;
        const QTransform host = worldTransform(d, blendId).inverted(&invertible);
        if (!invertible)
            return;
        const Node *curve = find(d, curveId);
        // The curve is stored in the blend group's own local space, because
        // that is the space the steps are generated in. Store it in world
        // space and the blend would come adrift the moment the group moved.
        const QPainterPath local =
                Geom::mul(host, worldTransform(d, curveId)).map(curve->path());
        if (local.length() <= 1e-6)
            return;

        Node *g = find(d, blendId);
        g->blend.path = Curve::fromPainterPath(local);
        // The two ends go on the two ends of the curve. Without that the blend
        // would start and finish off the line it is supposed to be fitted to,
        // and the first and last steps would jump.
        for (int i = 0; i < 2; ++i) {
            Node &child = g->children[i];
            const QPointF want = local.pointAtPercent(i == 0 ? 0.0 : 1.0);
            const QPointF have = child.t.mapRect(child.localBounds()).center();
            child.t = Geom::mul(Geom::translate(want.x() - have.x(), want.y() - have.y()),
                                child.t);
        }

        // The curve goes last, and nothing above touches `g` afterwards: it
        // points into the very list this removal shuffles.
        int idx = -1;
        if (QVector<Node> *list = parentList(d, curveId, &idx))
            list->removeAt(idx);
        sel = {blendId};
        fitted = true;
    });
    return fitted;
}

int Editor::releaseBlend()
{
    const QVector<int> ids = m_state.selection;
    int made = 0;
    apply(tr("Release Blend"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> result;
        for (int id : ids) {
            Node *g = find(d, id);
            if (!g || !g->isBlend())
                continue;
            QVector<Node> steps = blendSteps(*g);
            int at = 1;
            for (Node &s : steps) {
                // A generated step has no id and is locked; a released one is
                // an object like any other, and that is the whole difference.
                s.id = d.takeId();
                s.locked = false;
                s.name = tr("Blend step %1").arg(at++);
            }
            QVector<Node> members;
            members.push_back(g->children.at(0));
            members += steps;
            members.push_back(g->children.at(1));
            g->children = members;
            // Released, so no longer a blend: the group stays, because the
            // steps were one object a moment ago and scattering them across
            // the layer would be a surprise.
            g->blend = Blend();
            g->name = tr("Released Blend");
            made += steps.size();
            result.push_back(g->id);
        }
        if (!result.isEmpty())
            sel = result;
    });
    return made;
}

// ----------------------------------------------------------- replications ---

int Editor::createReplicate(int objectId, const Replicate &settings)
{
    if (objectId <= 0)
        return 0;
    // g. 72's "to add or remove objects" is the same tool on the same artwork a
    // second time, so a replication is not wrapped in another one — it is the
    // thing the second drag edits. Answered before apply(), because nothing is
    // being changed here and an empty edit would make no undo entry anyway.
    if (const Node *already = find(m_state.doc, objectId); already && already->isReplicate())
        return objectId;

    int made = 0;
    apply(tr("Replicate"), QString(), [&](Document &d, QVector<int> &sel) {
        const Node *one = find(d, objectId);
        if (!one || one->locked)
            return;
        // A direct child of a layer, for the reason createBlend needs the same:
        // the object ends up inside a new group, and a group cannot straddle
        // two layers or reach into another group.
        const NodeRef r = locate(d, objectId);
        if (!r.isValid() || r.path.size() != 1)
            return;

        Node g;
        g.type = NodeType::Group;
        g.name = tr("Replicate");
        g.replicate = settings;
        g.replicate.on = true;

        // The group takes the identity transform and the original keeps its
        // own, so replicating never moves anything — the same rule as Group and
        // as Blend. It is also what makes the copies' lattice start at the
        // original's own corner rather than at the group's origin.
        Node child = *one;
        child.t = Geom::mul(parentTransform(d, objectId), child.t);
        g.children = {child};

        int at = -1;
        QVector<Node> *list = parentList(d, objectId, &at);
        if (!list || at < 0)
            return;
        list->removeAt(at);
        g.id = d.takeId();
        list->insert(at, g);
        sel = {g.id};
        made = g.id;
    });
    return made;
}

const Node *Editor::selectedReplicate() const
{
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (n && n->isReplicate())
            return n;
    }
    return nullptr;
}

void Editor::mutateReplicates(const QString &what, const QString &mergeKey,
                              const std::function<void(Doc::Replicate &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (n && n->isReplicate())
                fn(n->replicate);
        }
    });
}

void Editor::setReplicateCounts(int columns, int rows)
{
    const int wantColumns = qBound(1, columns, 200);
    const int wantRows = qBound(1, rows, 200);
    // One entry for the pair: a handle drag in g. 72's Replicate mode changes
    // both at once, and two entries would need two undos to put one gesture
    // back.
    mutateReplicates(tr("Replicate Columns / Rows"), QStringLiteral("replicate-counts"),
                     [wantColumns, wantRows](Replicate &rep) {
                         rep.columns = wantColumns;
                         rep.rows = wantRows;
                     });
}

void Editor::setReplicateSpacing(qreal h, qreal v)
{
    const qreal wantH = qMax(0.0, h);
    const qreal wantV = qMax(0.0, v);
    mutateReplicates(tr("Replicate Spacing"), QStringLiteral("replicate-spacing"),
                     [wantH, wantV](Replicate &rep) {
                         rep.hSpacing = wantH;
                         rep.vSpacing = wantV;
                     });
}

void Editor::setReplicateAngle(qreal degrees)
{
    const qreal want = qBound(-180.0, degrees, 180.0);
    mutateReplicates(tr("Replicate Angle"), QStringLiteral("replicate-angle"),
                     [want](Replicate &rep) { rep.angle = want; });
}

void Editor::setReplicateGroupResult(bool on)
{
    mutateReplicates(tr("Group result"), QString(),
                     [on](Replicate &rep) { rep.group = on; });
}

int Editor::releaseReplicate()
{
    const QVector<int> ids = m_state.selection;
    int made = 0;
    apply(tr("Release Replicate"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> result;
        for (int id : ids) {
            Node *g = find(d, id);
            if (!g || !g->isReplicate())
                continue;
            QVector<Node> copies = replicateCopies(*g);
            for (Node &c : copies) {
                // A generated copy has no id and is locked; a released one is an
                // object like any other, and that is the whole difference.
                c.id = d.takeId();
                c.locked = false;
            }
            const bool keepGroup = g->replicate.group;
            made += copies.size();
            // Released, so no longer a replication. The group itself stays or
            // goes by §7.23 #7: on, the copies were one object a moment ago and
            // keeping them one is the least surprising thing; off, the whole
            // point of the toggle is that they come out loose.
            g->replicate = Replicate();
            if (keepGroup) {
                g->children += copies;
                g->name = tr("Released Replicate");
                result.push_back(g->id);
                continue;
            }
            int at = -1;
            QVector<Node> *list = parentList(d, g->id, &at);
            if (!list || at < 0) {
                // Nowhere to scatter them to. Keeping them is the only answer
                // that does not lose artwork, so the group result stands.
                g->children += copies;
                g->name = tr("Released Replicate");
                result.push_back(g->id);
                continue;
            }
            // The original keeps the transform the group gave it, exactly as
            // Ungroup does — the copies already carry theirs, since the lattice
            // was laid out in the group's own space.
            QVector<Node> loose;
            for (const Node &child : g->children) {
                Node out = child;
                out.t = Geom::mul(g->t, out.t);
                loose.push_back(out);
            }
            for (const Node &c : copies) {
                Node out = c;
                out.t = Geom::mul(g->t, out.t);
                loose.push_back(out);
            }
            list->removeAt(at);
            for (int i = 0; i < loose.size(); ++i)
                list->insert(at + i, loose.at(i));
            for (const Node &n : loose)
                result.push_back(n.id);
        }
        if (!result.isEmpty())
            sel = result;
    });
    return made;
}

// ------------------------------------------------------------------ warps ---

const Node *Editor::selectedWarpable() const
{
    return m_state.selection.isEmpty() ? nullptr : find(m_state.doc, m_state.selection.first());
}

namespace {

/** Every object in the selection a warp can go on, which since FORMATS §29.10
 *  and §29.11 is every object there is: a group threads its warp down to its
 *  children and a picture's pixels go through the mapping with its frame, so
 *  there is no type left whose appearance a warp cannot reach. The one rule
 *  still here is the one every other mutator has — a locked object is not
 *  edited. */
void eachWarpable(Document &d, const QVector<int> &ids, const std::function<void(Node &)> &fn)
{
    for (int id : ids) {
        Node *n = find(d, id);
        if (n && !n->locked)
            fn(*n);
    }
}

} // namespace

int Editor::setWarpKind(Warp::Kind kind)
{
    const QVector<int> ids = m_state.selection;
    int took = 0;
    apply(kind == Warp::None ? tr("Reset Warp") : tr("Warp"), QString(),
          [&](Document &d, QVector<int> &) {
              eachWarpable(d, ids, [&](Node &n) {
                  if (kind == Warp::None) {
                      if (n.warp.kind == Warp::None)
                          return;
                      n.warp = Warp();
                      ++took;
                      return;
                  }
                  // Perspective taking over from a rotation keeps that
                  // rotation's corners *and its box*. Recomputing the box here
                  // would move the artwork: the box is what the corners are
                  // measured against, so a new box under old corners is a
                  // different warp.
                  const bool inherit = kind == Warp::Perspective && warpActive(n.warp)
                          && (n.warp.kind == Warp::Rotate || n.warp.kind == Warp::Perspective);
                  if (inherit) {
                      const QVector<QPointF> quad = warpQuad(n.warp);
                      n.warp.pts = quad;
                      n.warp.kind = Warp::Perspective;
                      n.warp.preset.clear();
                      ++took;
                      return;
                  }

                  const QRectF box = n.unwarpedBounds();
                  if (box.width() <= 0 || box.height() <= 0)
                      return; // nothing with no inside to map
                  Warp w;
                  w.kind = kind;
                  w.box = box;
                  if (kind == Warp::Perspective) {
                      w.pts = {box.topLeft(), box.topRight(), box.bottomRight(),
                               box.bottomLeft()};
                  } else if (kind == Warp::Mesh) {
                      w.pts = meshLattice(box);
                      w.preset = QStringLiteral("Envelope");
                  } else {
                      // A rotation that is already on keeps its angles, so
                      // Perspective → 3D → Perspective does not lose them.
                      w.rx = n.warp.rx;
                      w.ry = n.warp.ry;
                      w.rz = n.warp.rz;
                      w.distance = n.warp.distance;
                  }
                  n.warp = w;
                  ++took;
              });
          });
    return took;
}

bool Editor::moveWarpPoint(int id, int index, QPointF to)
{
    const Node *probe = find(m_state.doc, id);
    if (!probe || probe->locked || !warpActive(probe->warp))
        return false;
    if (probe->warp.kind == Warp::Rotate)
        return false; // its corners are computed; see the header
    if (index < 0 || index >= probe->warp.pts.size())
        return false;

    // One merge key for the whole drag, so a handle dragged across the canvas
    // is one undo entry rather than one per mouse move. The point's own index
    // is in the key: letting go of one corner and picking up another is two
    // edits, and merging them would undo both.
    apply(tr("Warp"), QStringLiteral("warp-point-%1-%2").arg(id).arg(index),
          [&](Document &d, QVector<int> &) {
              if (Node *n = find(d, id); n && index < n->warp.pts.size())
                  n->warp.pts[index] = to;
          });
    return true;
}

void Editor::setWarpRotation(qreal rx, qreal ry, qreal rz)
{
    const QVector<int> ids = m_state.selection;
    apply(tr("3D Rotation"), QStringLiteral("warp-rotate"), [&](Document &d, QVector<int> &) {
        eachWarpable(d, ids, [&](Node &n) {
            if (n.warp.kind != Warp::Rotate)
                return;
            n.warp.rx = rx;
            n.warp.ry = ry;
            n.warp.rz = rz;
        });
    });
}

void Editor::setWarpDistance(qreal boxWidths)
{
    const qreal want = qBound(1.0, boxWidths, 50.0);
    const QVector<int> ids = m_state.selection;
    apply(tr("Perspective Distance"), QStringLiteral("warp-distance"),
          [&](Document &d, QVector<int> &) {
              eachWarpable(d, ids, [&](Node &n) {
                  if (n.warp.kind == Warp::Rotate)
                      n.warp.distance = want;
              });
          });
}

int Editor::applyWarpPreset(const QString &name)
{
    const QVector<int> ids = m_state.selection;
    int took = 0;
    apply(tr("Envelope"), QString(), [&](Document &d, QVector<int> &) {
        eachWarpable(d, ids, [&](Node &n) {
            // An existing mesh keeps its box, so one preset can be tried after
            // another without the object creeping across the page each time.
            const QRectF box = n.warp.kind == Warp::Mesh && warpActive(n.warp)
                    ? n.warp.box
                    : n.unwarpedBounds();
            if (box.width() <= 0 || box.height() <= 0)
                return;
            Warp w;
            w.kind = Warp::Mesh;
            w.box = box;
            w.pts = meshPreset(name, box);
            w.preset = name;
            n.warp = w;
            ++took;
        });
    });
    return took;
}

int Editor::bakeWarp()
{
    const QVector<int> ids = m_state.selection;
    int baked = 0;
    apply(tr("Convert Warp to Curves"), QString(), [&](Document &d, QVector<int> &) {
        eachWarpable(d, ids, [&](Node &n) {
            if (!warpActive(n.warp))
                return;
            // A group and a picture are skipped, and this is the only place
            // left where the type matters — for a reason about *curves* rather
            // than about warps. What this command produces is one `cmds` list,
            // and a group's appearance is many outlines while a picture's is
            // pixels: there is nothing for either of them to become. Their
            // warps stay live, which is what every warp is until this command
            // is used anyway (FORMATS §29.12).
            if (n.type == NodeType::Group || n.type == NodeType::Picture)
                return;
            // Text is the one type whose outline needs the document: a
            // continuation frame cannot shape its own text without the frames
            // before it, and `path()` cannot see them (§15.2).
            const QPainterPath out = n.type == NodeType::Text
                    ? n.warped(TextLayout::outline(n, &d))
                    : n.path();
            const QVector<PathCmd> cmds = Curve::fromPainterPath(out);
            if (cmds.isEmpty())
                return;
            // Text stops being text, and a linked frame has to leave the chain
            // on its way out — the same two things Convert to Curves does,
            // because this is Convert to Curves with a warp in front of it.
            if (n.type == NodeType::Text) {
                if (Node *prev = n.text.prev ? find(d, n.text.prev) : nullptr)
                    prev->text.next = n.text.next;
                if (Node *next = n.text.next ? find(d, n.text.next) : nullptr)
                    next->text.prev = n.text.prev;
                n.text = TextBody();
                n.w = n.h = 0;
            }
            n.type = NodeType::Path;
            n.cmds = cmds;
            n.evenOdd = false;
            n.warp = Warp();
            ++baked;
        });
    });
    return baked;
}

// --------------------------------------------------------------- stencils ---

int Editor::addStencil(const StencilDef &def, QPointF at)
{
    Node n = Stencils::nodeFor(def);
    if (!n.isStencil())
        return 0;
    const QRectF box = Geom::mapRect(n.t, n.localBounds());
    n.t = Geom::mul(Geom::translate(at.x() - box.center().x(), at.y() - box.center().y()), n.t);
    return addNode(n, tr("Add Stencil"));
}

bool Editor::addStencilFromSelection(const QString &name)
{
    QVector<Node> chosen;
    for (int id : m_state.selection) {
        if (const Node *n = find(m_state.doc, id))
            chosen.push_back(*n);
    }
    const StencilDef def = Stencils::fromNodes(chosen, name);
    // A card with no hole in it is not a stencil: lifting it would take every
    // stroke made across it and leave the page blank. Refused here rather than
    // stored and discovered later — and asked of the *node*, which is the one
    // place that decides what a stencil is, rather than by re-checking the
    // definition against a second set of rules.
    if (!Stencils::nodeFor(def).isStencil())
        return false;
    apply(tr("Add Stencil from Selection"), QString(), [&](Document &d, QVector<int> &) {
        d.stencils.push_back(def);
    });
    return true;
}

void Editor::deleteStencil(const QString &name)
{
    apply(tr("Delete Stencil"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = d.stencils.size() - 1; i >= 0; --i) {
            if (d.stencils.at(i).name == name)
                d.stencils.removeAt(i);
        }
    });
}

void Editor::addBrush(const BrushDef &def)
{
    if (def.name.isEmpty())
        return;
    apply(tr("Add Brush"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.brushes.size(); ++i) {
            if (d.brushes.at(i).name == def.name) {
                d.brushes[i] = def;
                return;
            }
        }
        d.brushes.push_back(def);
    });
}

void Editor::addBrush(const BrushDef &def, const QImage &pixels)
{
    if (def.name.isEmpty())
        return;
    if (pixels.isNull()) {
        addBrush(def);
        return;
    }
    BrushDef made = def;
    apply(tr("Edit Brush"), QString(), [&](Document &d, QVector<int> &) {
        // Content-addressed, so a brush made twice from the same export stores
        // one asset — and so a photograph already on the page used as a brush
        // is one asset and one decode (§13.13, §30.10).
        made.photo.asset = Raster::storeImage(&d, pixels);
        made.photo.pixelSize = pixels.size();
        for (int i = 0; i < d.brushes.size(); ++i) {
            if (d.brushes.at(i).name == made.name) {
                d.brushes[i] = made;
                return;
            }
        }
        d.brushes.push_back(made);
    });
}

void Editor::addProfile(const PressureDef &def)
{
    if (def.name.isEmpty() || def.samples.size() < 2)
        return;
    apply(tr("Save Profile"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.profiles.size(); ++i) {
            if (d.profiles.at(i).name == def.name) {
                d.profiles[i] = def;
                return;
            }
        }
        d.profiles.push_back(def);
    });
}

void Editor::deleteProfile(const QString &name)
{
    // The strokes keep the name, exactly as they do when a brush is deleted
    // and for the same reason: the profile comes back by name, so undoing the
    // delete restores every stroke it shaped.
    apply(tr("Delete Profile"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = d.profiles.size() - 1; i >= 0; --i) {
            if (d.profiles.at(i).name == name)
                d.profiles.removeAt(i);
        }
    });
}

int Editor::placeDesign(const DesignDef &def, QPointF at, qreal width)
{
    const Node n = Gallery::nodeFor(def, at, width);
    if (n.type == NodeType::Group && n.children.isEmpty())
        return 0;
    return addNode(n, tr("Place Design"));
}

bool Editor::addDesignFromSelection(const QString &name, const QString &category)
{
    QVector<Node> chosen;
    for (int id : m_state.selection) {
        if (const Node *n = find(m_state.doc, id)) {
            // World space, like the clipboard's: a design made from an object
            // inside a scaled group has to arrive the size it looked.
            Node copy = *n;
            copy.t = worldTransform(m_state.doc, id);
            chosen.push_back(copy);
        }
    }
    const DesignDef def = Gallery::fromNodes(chosen, name, category);
    if (def.name.isEmpty())
        return false;
    addDesign(def);
    return true;
}

void Editor::addDesign(const DesignDef &def)
{
    if (def.name.isEmpty())
        return;
    apply(tr("Add Design"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.designs.size(); ++i) {
            if (d.designs.at(i).name == def.name) {
                d.designs[i] = def;
                return;
            }
        }
        d.designs.push_back(def);
    });
}

void Editor::deleteDesign(const QString &name)
{
    apply(tr("Delete Design"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = d.designs.size() - 1; i >= 0; --i) {
            if (d.designs.at(i).name == name)
                d.designs.removeAt(i);
        }
    });
}

bool Editor::renameDesign(const QString &from, const QString &to)
{
    const QString name = to.trimmed();
    if (name.isEmpty() || name == from)
        return false;
    // Nothing anywhere in the library may already answer to it, built-in
    // included: a design is addressed by name (FORMATS §36.3), and two of them
    // sharing one would make a placement a coin toss.
    if (Gallery::resolve(name, &m_state.doc))
        return false;
    if (!Gallery::byName(m_state.doc.designs, from))
        return false;
    apply(tr("Rename Design"), QString(), [&](Document &d, QVector<int> &) {
        for (DesignDef &def : d.designs) {
            if (def.name == from) {
                def.name = name;
                def.node.name = name;
            }
        }
    });
    return true;
}

void Editor::deleteBrush(const QString &name)
{
    // The strokes drawn with it keep the name. That is deliberate: a brush
    // comes back by name, so deleting one and undoing the delete restores
    // every stroke it drew, and a document that had the name scrubbed out of
    // its objects could not. Until then they draw as the plain pen, which is
    // the same fallback a file from another machine gets (FORMATS §30.5).
    apply(tr("Delete Brush"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = d.brushes.size() - 1; i >= 0; --i) {
            if (d.brushes.at(i).name == name)
                d.brushes.removeAt(i);
        }
    });
}

int Editor::liftStencil(int id, bool tidy)
{
    const Node *stencil = find(m_state.doc, id);
    if (!stencil || !stencil->isStencil())
        return -1;

    int masked = 0;
    apply(tr("Lift Stencil"), QString(), [&](Document &d, QVector<int> &sel) {
        const Node *src = find(d, id);
        if (!src)
            return;
        const QTransform world = worldTransform(d, id);
        const QPainterPath card = world.map(src->stencilCard());
        const QPainterPath opening = world.map(src->stencilOpening());
        if (opening.isEmpty())
            return;

        int at = -1;
        QVector<Node> *list = parentList(d, id, &at);
        if (!list || at < 0)
            return;

        // Only what is *above* the stencil was painted across it. Anything
        // underneath was already on the page when the card went down, and a
        // stencil that masked that would be a stencil that ate your drawing.
        QVector<int> doomed;
        for (int i = list->size() - 1; i > at; --i) {
            Node &n = (*list)[i];
            const QPainterPath reach = Geom::mul(parentTransform(d, n.id), n.t).map(n.path());
            const bool overCard = !reach.isEmpty() && reach.intersects(card);
            // g. 139: paint applied outside the card shows when you lift it,
            // unless you hold Ctrl. That note is the whole difference between
            // the two, so it is one condition rather than two code paths.
            if (!overCard && !tidy)
                continue;

            bool invertible = false;
            const QTransform toLocal =
                    Geom::mul(parentTransform(d, n.id), n.t).inverted(&invertible);
            if (!invertible)
                continue;
            const QPainterPath want = toLocal.map(opening);
            const QPainterPath had = n.clipPath();
            const QPainterPath now = had.isEmpty() ? want : had.intersected(want);
            if (now.isEmpty() || !now.intersects(n.path())) {
                // Every bit of it landed on the card, so it came away with the
                // card. Removed rather than left clipped to nothing, which
                // would be an object you can select and cannot see.
                doomed.push_back(n.id);
                continue;
            }
            n.clip = Curve::fromPainterPath(now);
            ++masked;
        }

        for (int gone : doomed) {
            int idx = -1;
            if (QVector<Node> *owner = parentList(d, gone, &idx))
                owner->removeAt(idx);
        }
        int idx = -1;
        if (QVector<Node> *owner = parentList(d, id, &idx))
            owner->removeAt(idx);
        sel.removeAll(id);
    });
    return masked;
}

// ------------------------------------------------------------------- text ---

void Editor::reflowText(Document &d, int id)
{
    // Grow frame (§7.29 #26) is the one fit that changes the document rather
    // than the layout, so it is applied here, after the edit, over the whole
    // chain. Shrink text is a layout decision and needs nothing stored.
    for (int frame : TextLayout::storyChain(d, id)) {
        Node *n = find(d, frame);
        if (!n || n->type != NodeType::Text || n->text.flow != TextBody::Frame)
            continue;
        if (n->text.fit != TextBody::GrowFrame)
            continue;
        if (n->text.next)
            continue; // a frame with somewhere to overflow to does not grow
        for (int i = 0; i < 40; ++i) {
            if (!TextLayout::layout(*n, &d).overflow)
                break;
            n->h = n->h * 1.1 + 1;
        }
    }
}

void Editor::editText(int id, const QString &what, const QString &mergeKey,
                      const std::function<void(TextBody &)> &fn)
{
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (!n || n->type != NodeType::Text || n->locked)
            return;
        fn(n->text);
        TextLayout::normalise(&n->text);
        reflowText(d, id);
    });
}

void Editor::mutateTextNode(int id, const QString &what,
                            const std::function<void(Node &)> &fn)
{
    apply(what, QString(), [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (!n || n->type != NodeType::Text || n->locked)
            return;
        fn(*n);
        TextLayout::normalise(&n->text);
        reflowText(d, id);
    });
}

void Editor::insertText(int id, int at, const QString &text, const QString &mergeKey)
{
    if (text.isEmpty())
        return;
    editText(id, tr("Type"), mergeKey,
             [at, &text](TextBody &b) { TextLayout::insert(&b, at, text); });
}

void Editor::eraseText(int id, int from, int to, const QString &mergeKey)
{
    editText(id, tr("Delete Text"), mergeKey,
             [from, to](TextBody &b) { TextLayout::erase(&b, from, to); });
}

void Editor::styleText(int id, int from, int to, const QString &what,
                       const std::function<void(CharFmt &)> &fn)
{
    editText(id, what, QString(),
             [from, to, &fn](TextBody &b) { TextLayout::applyChar(&b, from, to, fn); });
}

void Editor::styleTextPara(int id, int from, int to, const QString &what,
                           const std::function<void(ParaFmt &)> &fn)
{
    editText(id, what, QString(),
             [from, to, &fn](TextBody &b) { TextLayout::applyPara(&b, from, to, fn); });
}

namespace {

/** Every text node in @a n, including the ones inside groups. */
void collectText(Node &n, const std::function<void(Node &)> &fn)
{
    if (n.type == NodeType::Group) {
        for (Node &c : n.children)
            collectText(c, fn);
        return;
    }
    if (n.type == NodeType::Text)
        fn(n);
}

} // namespace

void Editor::styleSelectedText(const QString &what,
                               const std::function<void(CharFmt &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    apply(what, QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            collectText(*n, [&fn](Node &t) {
                TextLayout::applyChar(&t.text, 0, 0, fn); // an empty range is "all"
            });
        }
        for (int id : ids)
            reflowText(d, id);
    });
}

void Editor::styleSelectedTextPara(const QString &what,
                                   const std::function<void(ParaFmt &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    apply(what, QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            collectText(*n, [&fn](Node &t) { TextLayout::applyPara(&t.text, 0, 0, fn); });
        }
        for (int id : ids)
            reflowText(d, id);
    });
}

void Editor::mutateSelectedText(const QString &what, const std::function<void(Node &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    apply(what, QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            collectText(*n, fn);
        }
        for (int id : ids)
            reflowText(d, id);
    });
}

int Editor::firstSelectedText() const
{
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (n && n->type == NodeType::Text)
            return id;
    }
    return 0;
}

bool Editor::linkTextFrames()
{
    QVector<int> frames;
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        // A shape links like a frame: both wrap, both overflow, and the guide
        // calls what runs out of one "overflowed shape text" (p. 62). The
        // chain does not care which geometry each link has.
        if (n && n->type == NodeType::Text
            && (n->text.flow == TextBody::Frame || n->text.flow == TextBody::InShape))
            frames.push_back(id);
    }
    if (frames.size() < 2)
        return false;

    bool linked = false;
    apply(tr("Link Frames"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i + 1 < frames.size(); ++i) {
            Node *a = find(d, frames.at(i));
            Node *b = find(d, frames.at(i + 1));
            if (!a || !b || a->locked || b->locked)
                continue;
            // A frame that already holds a story of its own, or that is
            // already somebody's continuation, is not available: linking it
            // would silently throw text away.
            if (a->text.next || b->text.prev || b->id == a->id)
                continue;
            if (TextLayout::storyChain(d, b->id).contains(a->id))
                continue; // would close a loop
            a->text.next = b->id;
            b->text.prev = a->id;
            // The continuation holds no text of its own: the story lives in
            // the head (§15.2). Anything already typed into it would be
            // unreachable, so it is not quietly dropped — it is appended.
            if (b->text.length() > 0) {
                Node *head = find(d, TextLayout::storyHead(d, b->id));
                if (head) {
                    const QString tail = b->text.plain();
                    TextLayout::insert(&head->text, head->text.length(),
                                       QLatin1String("\n") + tail,
                                       &b->text.paras.first().runs.first().fmt);
                }
            }
            b->text.paras = {TextPara{{TextRun{}}, ParaFmt()}};
            linked = true;
        }
        if (linked && !frames.isEmpty())
            reflowText(d, frames.first());
    });
    return linked;
}

void Editor::unlinkTextFrames()
{
    const QVector<int> ids = m_state.selection;
    apply(tr("Unlink"), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->type != NodeType::Text || n->locked)
                continue;
            // Unlinking keeps the text it was showing, so nothing disappears:
            // the frame becomes the head of a story of its own.
            const TextLayout::Laid laid = TextLayout::layout(*n, &d);
            if (n->text.prev) {
                const Node *head = find(d, TextLayout::storyHead(d, id));
                const QString mine =
                        head ? head->text.plain().mid(laid.start, laid.consumed) : QString();
                const CharFmt fmt =
                        TextLayout::formatAt(head ? head->text : n->text, laid.start);
                if (Node *p = find(d, n->text.prev))
                    p->text.next = 0;
                n->text.prev = 0;
                n->text.paras = TextBody::of(mine, fmt).paras;
            }
            if (Node *nx = find(d, n->text.next)) {
                nx->text.prev = 0;
                n->text.next = 0;
            }
        }
        for (int id : ids)
            reflowText(d, id);
    });
}

bool Editor::fitTextToPath()
{
    int textId = 0, pathId = 0;
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (!n)
            continue;
        if (!textId && n->type == NodeType::Text)
            textId = id;
        else if (!pathId && (n->type == NodeType::Path || n->type == NodeType::Line))
            pathId = id;
    }
    if (!textId || !pathId)
        return false;

    bool done = false;
    apply(tr("Fit Text to Path"), QString(), [&](Document &d, QVector<int> &sel) {
        Node *t = find(d, textId);
        Node *p = find(d, pathId);
        if (!t || !p || t->locked)
            return;
        // The curve becomes the text node's own baseline, which is what makes
        // text-on-a-path a text node rather than a pair of linked objects
        // (§15.4). It is taken into the text's local space first, so the shape
        // does not jump.
        Node copy = *p;
        Curve::toCurves(&copy);
        bool ok = false;
        const QTransform inv = t->t.inverted(&ok);
        const QTransform into = ok ? Geom::mul(inv, p->t) : p->t;
        QVector<PathCmd> cmds = copy.cmds;
        for (PathCmd &c : cmds) {
            // Only the points the command has. Mapping `c1`/`c2` on an 'M' or
            // an 'L' put the transform's own offset into two fields nothing
            // reads and the `.jai` does not carry — which the file format then
            // reported as a drawing that did not reopen as the one that was
            // saved, because `PathCmd` compares all three points.
            if (c.k == 'C') {
                c.c1 = into.map(c.c1);
                c.c2 = into.map(c.c2);
            }
            c.p = into.map(c.p);
        }
        t->cmds = cmds;
        // Where to go back to when the text comes off again (§7.28 #15's
        // Detach). Only on the way *in*: re-fitting a text that is already on
        // a curve must not record `OnPath` as the thing it used to be.
        if (t->text.flow != TextBody::OnPath)
            t->text.pathFrom = t->text.flow;
        t->text.flow = TextBody::OnPath;
        // A frame keeps its box across the fit, because Detach gives it back.
        // Artistic text has no box, and a number that means nothing on a path
        // is better zeroed than left to be read by mistake.
        if (!textFlowHasBox(t->text.pathFrom))
            t->w = t->h = 0;

        // The curve itself is consumed: leaving it behind would put an
        // invisible duplicate under the text.
        const NodeRef ref = locate(d, pathId);
        if (ref.isValid() && ref.path.size() == 1) {
            Page &page = (ref.master ? d.masters : d.pages)[ref.page];
            page.layers[ref.layer].children.remove(ref.path.first());
        }
        sel = {textId};
        done = true;
    });
    return done;
}

int Editor::firstSelectedTextOnPath() const
{
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (n && n->type == NodeType::Text && n->text.flow == TextBody::OnPath && !n->locked)
            return id;
    }
    return 0;
}

bool Editor::detachTextFromPath(int id)
{
    if (!id)
        id = firstSelectedTextOnPath();
    const Node *on = find(m_state.doc, id);
    if (!on || on->type != NodeType::Text || on->text.flow != TextBody::OnPath || on->locked)
        return false;

    bool done = false;
    apply(tr("Detach Text from Path"), QString(), [&](Document &d, QVector<int> &sel) {
        Node *t = find(d, id);
        if (!t)
            return;
        // Where the ink is *now*, before the flow changes under it. Detaching
        // is the inverse of the fit and not a second transformation: the
        // glyphs keep the place they were laid out at, which is what makes it
        // look like nothing moved rather than like the text jumping back to
        // wherever it sat before the curve.
        const QRectF was = TextLayout::outline(*t, &d).boundingRect();

        // Back to what it was before the curve. Artistic unless a frame went
        // on, in which case `w × h` — kept across the fit — is its box again.
        t->text.flow = t->text.pathFrom;
        // Every field the curve put into service stops applying (Doc.h's
        // "OnPath only"), and clearing them is not tidiness: a `pathStart` the
        // user had dragged along would otherwise still be there on a second
        // fit, which would start the text half way down the new curve.
        t->text.pathFrom = TextBody::Artistic;
        t->text.pathStart = 0;
        t->text.pathAbove = true;
        // `cmds` is left alone. The curve itself stays — the text just stops
        // riding it — and it is what a re-fit overwrites wholesale.
        reflowText(d, id);

        const QRectF now = TextLayout::outline(*t, &d).boundingRect();
        if (!was.isNull() && !now.isNull()) {
            const QPointF by = was.center() - now.center();
            t->t = Geom::mul(t->t, Geom::translate(by.x(), by.y()));
        }
        sel = {id};
        done = true;
    });
    return done;
}

// ---------------------------------------------------------------- pictures ---

namespace {

/** A node ready to hold @a pic in a @a w × @a h frame. Neither a fill nor a
 *  stroke by default: a picture that arrived with the shape tools' blue fill
 *  over it would look like a bug, and one with an outline is a decision. */
Node pictureNode(const Picture &pic, qreal w, qreal h, const QString &name)
{
    Node n;
    n.type = NodeType::Picture;
    n.name = name;
    n.w = w;
    n.h = h;
    n.pic = pic;
    n.fill = Paint::none();
    n.stroke.paint = Paint::none();
    return n;
}

/** The first picture in @a nodes, depth first — so a group opens a studio on
 *  the photograph inside it rather than refusing. */
int findPicture(const QVector<Node> &nodes)
{
    for (const Node &n : nodes) {
        if (n.type == NodeType::Picture)
            return n.id;
        if (const int inner = findPicture(n.children))
            return inner;
    }
    return 0;
}

} // namespace

int Editor::insertPicture(const QString &path, bool linked, const QRectF &frame, QPointF at,
                          QString *error)
{
    // Loaded against the live document first, because embedding stores the
    // bytes as an asset and apply() would otherwise snapshot a document that
    // does not have them yet.
    Document probe = m_state.doc;
    Picture pic;
    QSizeF natural;
    if (!Raster::load(&probe, path, linked, &pic, &natural, error))
        return 0;

    const QString name = QFileInfo(path).completeBaseName();
    const QRectF box = frame.isValid() && frame.width() > 1 && frame.height() > 1
            ? frame
            : QRectF(at, natural);
    Node n = pictureNode(pic, box.width(), box.height(), name);
    n.t = Geom::translate(box.x(), box.y());

    const QMap<QString, QByteArray> assets = probe.assets;
    int newId = 0;
    apply(tr("Insert Picture"), QString(), [&](Document &d, QVector<int> &sel) {
        Layer *l = d.layer();
        if (!l || l->locked)
            return;
        d.assets = assets;
        Node copy = n;
        copy.id = d.takeId();
        l->children.push_back(copy);
        newId = copy.id;
        sel = {copy.id};
    });
    return newId;
}

int Editor::insertImage(const QImage &img, const QRectF &frame, const QString &name)
{
    if (img.isNull())
        return 0;
    Document probe = m_state.doc;
    Picture pic;
    pic.pixelSize = img.size();
    pic.asset = Raster::storeImage(&probe, img);
    if (pic.asset.isEmpty())
        return 0;

    const QRectF box = frame.isValid() ? frame : QRectF(QPointF(0, 0), QSizeF(img.size()));
    Node n = pictureNode(pic, box.width(), box.height(), name);
    n.t = Geom::translate(box.x(), box.y());

    const QMap<QString, QByteArray> assets = probe.assets;
    int newId = 0;
    apply(name.isEmpty() ? tr("Insert Picture") : name, QString(),
          [&](Document &d, QVector<int> &sel) {
              Layer *l = d.layer();
              if (!l || l->locked)
                  return;
              d.assets = assets;
              Node copy = n;
              copy.id = d.takeId();
              l->children.push_back(copy);
              newId = copy.id;
              sel = {copy.id};
          });
    return newId;
}

bool Editor::replacePicture(const QString &path, bool linked, QString *error)
{
    const int id = firstSelectedPicture();
    if (!id) {
        if (error)
            *error = tr("no picture is selected");
        return false;
    }
    Document probe = m_state.doc;
    Picture pic;
    QSizeF natural;
    if (!Raster::load(&probe, path, linked, &pic, &natural, error))
        return false;

    const QMap<QString, QByteArray> assets = probe.assets;
    bool done = false;
    apply(tr("Replace Picture"), QString(), [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (!n || n->locked)
            return;
        d.assets = assets;
        // The filter stack carries over — it is a list of adjustments, not a
        // record of these pixels. The crop and the cutout mask do not: both are
        // in the old image's units and would mean something different here.
        pic.filters = n->pic.filters;
        n->pic = pic;
        done = true;
    });
    return done;
}

bool Editor::setPictureLinked(bool linked, QString *error)
{
    const int id = firstSelectedPicture();
    const Node *node = id ? find(m_state.doc, id) : nullptr;
    if (!node) {
        if (error)
            *error = tr("no picture is selected");
        return false;
    }
    if (node->pic.linked == linked)
        return true;
    if (linked && node->pic.source.isEmpty()) {
        if (error)
            *error = tr("this picture has no file to link to");
        return false;
    }

    Document probe = m_state.doc;
    Picture next = node->pic;
    if (linked) {
        // The bytes stay in the store until the next save collects them, so
        // undoing this does not have to re-read the file.
        next.linked = true;
        next.asset.clear();
    } else {
        Picture reread;
        QSizeF natural;
        if (!Raster::load(&probe, next.source, false, &reread, &natural, error))
            return false;
        next.linked = false;
        next.asset = reread.asset;
    }

    const QMap<QString, QByteArray> assets = probe.assets;
    bool done = false;
    apply(linked ? tr("Link Picture") : tr("Embed Picture"), QString(),
          [&](Document &d, QVector<int> &) {
              Node *n = find(d, id);
              if (!n || n->locked)
                  return;
              d.assets = assets;
              n->pic = next;
              done = true;
          });
    return done;
}

void Editor::mutatePicture(const QString &what, const QString &mergeKey,
                           const std::function<void(Picture &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            if (n->type == NodeType::Picture) {
                fn(n->pic);
            } else {
                // Reach inside a group, so selecting a group and moving a
                // slider does what the Styles panels already do.
                for (Node &c : n->children) {
                    if (c.type == NodeType::Picture && !c.locked)
                        fn(c.pic);
                }
            }
        }
    });
}

bool Editor::cropSelection(const QRectF &docRect)
{
    const int id = firstSelectedPicture();
    if (!id || !docRect.isValid() || docRect.width() < 1 || docRect.height() < 1)
        return false;

    bool done = false;
    apply(tr("Crop"), QString(), [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (!n || n->locked || n->w <= 0 || n->h <= 0)
            return;
        // Into the picture's own frame, so a rotated photograph crops along its
        // own edges rather than along the screen's.
        bool ok = false;
        const QTransform inv = worldTransform(d, id).inverted(&ok);
        if (!ok)
            return;
        const QRectF local = inv.mapRect(docRect).intersected(QRectF(0, 0, n->w, n->h));
        if (local.width() < 1 || local.height() < 1)
            return;

        // The new crop is a sub-rectangle of the old one, in image units, so
        // cropping twice composes instead of resetting.
        const QRectF old = n->pic.crop;
        n->pic.crop = QRectF(old.x() + local.x() / n->w * old.width(),
                             old.y() + local.y() / n->h * old.height(),
                             local.width() / n->w * old.width(),
                             local.height() / n->h * old.height());
        // Move the frame to what is left, and put the transform's translation
        // where the kept pixels already were — which is what stops a crop from
        // looking like a move.
        n->t = Geom::mul(n->t, Geom::translate(local.x(), local.y()));
        n->w = local.width();
        n->h = local.height();
        done = true;
    });
    return done;
}

bool Editor::clipSelection(const QRectF &docRect)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty() || !docRect.isValid())
        return false;

    bool done = false;
    apply(tr("Clip to Shape"), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            bool ok = false;
            const QTransform inv = worldTransform(d, id).inverted(&ok);
            if (!ok)
                continue;
            const QRectF local = inv.mapRect(docRect);
            QPainterPath p;
            p.addRect(local);
            n->clip = Curve::fromPainterPath(p);
            done = true;
        }
    });
    return done;
}

void Editor::releaseCrop()
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(tr("Release Crop"), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            n->clip.clear();
            if (n->type != NodeType::Picture)
                continue;
            // Give the frame back the pixels the crop had taken off, measured
            // in the frame's own units so the kept part does not move.
            const QRectF crop = n->pic.crop;
            if (crop == QRectF(0, 0, 1, 1) || crop.width() <= 0 || crop.height() <= 0)
                continue;
            const qreal fullW = n->w / crop.width();
            const qreal fullH = n->h / crop.height();
            n->t = Geom::mul(n->t,
                             Geom::translate(-crop.x() * fullW, -crop.y() * fullH));
            n->w = fullW;
            n->h = fullH;
            n->pic.crop = QRectF(0, 0, 1, 1);
        }
    });
}

bool Editor::applyCutout(int id, const QImage &mask, bool vectorCropped)
{
    const Node *node = find(m_state.doc, id);
    if (!node || node->type != NodeType::Picture || mask.isNull())
        return false;

    QVector<PathCmd> clip;
    QString asset;
    Document probe = m_state.doc;
    if (vectorCropped) {
        // The mask's own edge, traced. Two colours and no smoothing to speak
        // of: this is a cut line, not a drawing, and a smoothed one would let
        // background back in along the curve.
        Trace::Options opt;
        opt.profile = Trace::Profile::BlackWhite;
        opt.threshold = 128;
        opt.minArea = 3;
        opt.smoothness = 30;
        const QVector<Trace::Region> traced =
                Trace::regions(mask.convertToFormat(QImage::Format_ARGB32), opt);
        // The kept region is the white one; the discarded background is black.
        const Trace::Region *keep = nullptr;
        for (const Trace::Region &r : traced) {
            if (r.colour.lightness() > 128 && (!keep || r.area > keep->area))
                keep = &r;
        }
        if (!keep)
            return false;
        // Mask pixels into the node's frame, so the clip lands on the picture.
        const qreal sx = node->w / qMax(1, mask.width());
        const qreal sy = node->h / qMax(1, mask.height());
        for (PathCmd c : keep->cmds) {
            c.c1 = QPointF(c.c1.x() * sx, c.c1.y() * sy);
            c.c2 = QPointF(c.c2.x() * sx, c.c2.y() * sy);
            c.p = QPointF(c.p.x() * sx, c.p.y() * sy);
            clip.push_back(c);
        }
    } else {
        asset = Raster::storeImage(&probe, mask);
        if (asset.isEmpty())
            return false;
    }

    const QMap<QString, QByteArray> assets = probe.assets;
    bool done = false;
    apply(tr("Cutout"), QString(), [&](Document &d, QVector<int> &) {
        Node *n = find(d, id);
        if (!n || n->locked)
            return;
        d.assets = assets;
        if (vectorCropped) {
            n->clip = clip;
            n->pic.mask.clear();
        } else {
            n->pic.mask = asset;
            n->clip.clear();
        }
        done = true;
    });
    return done;
}

int Editor::addTracedGroup(int pictureId, const Node &group)
{
    if (group.children.isEmpty())
        return 0;
    const NodeRef ref = locate(m_state.doc, pictureId);
    if (!ref.isValid())
        return 0;

    int newId = 0;
    apply(tr("AutoTrace"), QString(), [&](Document &d, QVector<int> &sel) {
        const NodeRef at = locate(d, pictureId);
        if (!at.isValid())
            return;
        QVector<Page> &list = at.master ? d.masters : d.pages;
        if (at.page >= list.size())
            return;
        Layer &layer = list[at.page].layers[at.layer];
        if (layer.locked)
            return;
        Node copy = group;
        // Fresh ids for the group and everything in it, allocated inside the
        // command so undo rolls the counter back with them.
        copy.id = d.takeId();
        const auto reid = [&d](Node &n, const auto &self) -> void {
            for (Node &c : n.children) {
                c.id = d.takeId();
                self(c, self);
            }
        };
        reid(copy, reid);
        // Immediately above the picture, which is where a trace belongs: the
        // photograph stays underneath to compare against.
        layer.children.insert(qMin(at.path.first() + 1, layer.children.size()), copy);
        newId = copy.id;
        sel = {copy.id};
    });
    return newId;
}

int Editor::firstSelectedPicture() const
{
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (!n)
            continue;
        if (n->type == NodeType::Picture)
            return id;
        if (const int inner = findPicture(n->children))
            return inner;
    }
    return 0;
}

void Editor::setSelectionLocked(bool locked)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(locked ? QStringLiteral("Lock") : QStringLiteral("Unlock"), QString(),
          [&](Document &d, QVector<int> &) {
              for (int id : ids) {
                  if (Node *n = find(d, id))
                      n->locked = locked;
              }
          });
}

void Editor::unlockAll()
{
    apply(QStringLiteral("Unlock All"), QString(), [](Document &d, QVector<int> &) {
        for (int id : allIds(d)) {
            if (Node *n = find(d, id))
                n->locked = false;
        }
    });
}

void Editor::styleSelection(const QString &what, const QString &mergeKey,
                            const std::function<void(Node &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    // A group carries no paint of its own, so styling one has to reach its
    // leaves or the click appears to do nothing.
    std::function<void(Node &)> walk = [&](Node &n) {
        if (n.type == NodeType::Group) {
            for (Node &c : n.children)
                walk(c);
            return;
        }
        fn(n);
    };
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            if (Node *n = find(d, id))
                walk(*n);
        }
    });
}

void Editor::setFill(const Paint &p)
{
    styleSelection(QStringLiteral("Fill"), QString(), [&p](Node &n) { n.fill = p; });
}

void Editor::setStrokePaint(const Paint &p)
{
    styleSelection(QStringLiteral("Line colour"), QString(),
                   [&p](Node &n) { n.stroke.paint = p; });
}

void Editor::setStrokeWidth(qreal w)
{
    const qreal v = qMax(0.0, w);
    styleSelection(QStringLiteral("Line width"), QString(), [v](Node &n) {
        n.stroke.width = v;
        n.stroke.hairline = false; // a width typed in is not a hairline
    });
}

void Editor::setOpacity(qreal opacity)
{
    const qreal v = qBound(0.0, opacity, 1.0);
    // Opacity is the one appearance property a group does own: fading a group
    // as a unit is not the same as fading each child.
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(QStringLiteral("Opacity"), QStringLiteral("opacity"), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            if (Node *n = find(d, id))
                n->opacity = v;
        }
    });
}

void Editor::setBlendMode(Doc::BlendMode mode)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    // Named after the mode, so the undo entry reads "Multiply" rather than
    // "Blend Mode" sixteen times over.
    //
    // And **no merge key**, unlike `setOpacity` next door. A merge key exists
    // so that a drag firing sixty commits is one undo; a drop-down fires one
    // commit per deliberate choice, and collapsing a run of them would mean
    // that comparing Multiply against Luminosity and then changing your mind
    // undid past both of them at once.
    apply(Doc::blendModeName(mode), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            if (Node *n = find(d, id))
                n->blendMode = mode;
        }
    });
}

Doc::BlendMode Editor::selectionBlendMode() const
{
    Doc::BlendMode mode = Doc::BlendMode::Normal;
    bool first = true;
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (!n)
            continue;
        if (first) {
            mode = n->blendMode;
            first = false;
        } else if (n->blendMode != mode) {
            return Doc::BlendMode::Normal;
        }
    }
    return mode;
}

void Editor::mutateStroke(const QString &what, const QString &mergeKey,
                          const std::function<void(Stroke &)> &fn)
{
    styleSelection(what, mergeKey, [&fn](Node &n) { fn(n.stroke); });
}

void Editor::mutateFill(const QString &what, const QString &mergeKey,
                        const std::function<void(Paint &)> &fn)
{
    styleSelection(what, mergeKey, [&fn](Node &n) { fn(n.fill); });
}

void Editor::mutateNodes(const QString &what, const QString &mergeKey,
                         const std::function<void(Node &)> &fn)
{
    styleSelection(what, mergeKey, fn);
}

void Editor::setFillGradientKind(Paint::Kind kind)
{
    styleSelection(QStringLiteral("Fill type"), QString(), [kind](Node &n) {
        if (kind == Paint::None) {
            n.fill = Paint::none();
        } else if (kind == Paint::Solid) {
            // Collapsing a ramp keeps the colour the object is showing at its
            // start, which is the one the swatch was displaying.
            n.fill = Paint::solid(n.fill.isGradient() ? n.fill.rampStops().first().colour
                                                      : n.fill.colour,
                                  n.fill.alpha);
        } else {
            n.fill = n.fill.asGradient(kind);
        }
    });
}

void Editor::setFillGradientAxis(QPointF from, QPointF to)
{
    styleSelection(QStringLiteral("Gradient axis"), QStringLiteral("gradient-axis"),
                   [from, to](Node &n) {
                       if (!n.fill.isGradient())
                           return;
                       n.fill.from = from;
                       n.fill.to = to;
                   });
}

void Editor::setFillPatchCorner(int index, QPointF at)
{
    if (index < 0)
        return;
    styleSelection(QStringLiteral("Fill path"), QStringLiteral("fill-corner"),
                   [index, at](Node &n) {
                       // Only a paint that *has* that corner: the Fill tool
                       // edits one node's path and the selection may hold a
                       // three-colour fill and a mesh at once.
                       if (!n.fill.isPatch() || index >= n.fill.corners.size())
                           return;
                       n.fill.corners[index] = at;
                   });
}

void Editor::setFillPattern(const Doc::Pattern &tile)
{
    if (tile.elements.isEmpty())
        return;
    styleSelection(tr("Pattern fill"), QString(),
                   [&tile](Node &n) { n.fill = n.fill.asPattern(tile); });
}

namespace {
/** The pattern-only knobs share this: only a paint that is already a pattern
 *  has one to turn, and the merge key gives a spin box's whole drag one undo
 *  entry. */
void tweakPattern(Node &n, const std::function<void(Doc::Pattern &)> &fn)
{
    if (!n.fill.isPattern())
        return;
    fn(n.fill.pat);
    n.fill.colour = n.fill.pat.ink;
}
} // namespace

void Editor::setFillScale(qreal scale)
{
    const qreal v = qBound(0.01, scale, 10.0);
    styleSelection(tr("Fill scale"), QStringLiteral("fill-scale"), [v](Node &n) {
        // One control, three kinds. Written out rather than pushed behind a
        // pointer-to-member, because the three fields are on three different
        // structs and a shared accessor would be a fourth thing to keep in step.
        switch (n.fill.kind) {
        case Paint::Pattern:
            n.fill.pat.scale = v;
            break;
        case Paint::Bitmap:
            n.fill.bmp.scale = v;
            break;
        case Paint::Plasma:
            n.fill.plas.scale = v;
            break;
        default:
            break;
        }
    });
}

void Editor::setFillRotation(qreal degrees)
{
    const qreal v = qBound(-180.0, degrees, 180.0);
    styleSelection(tr("Fill rotation"), QStringLiteral("fill-rotation"), [v](Node &n) {
        // Not a plasma: §7.14 #10's Notes cell says bitmap and vector only,
        // and a field with no preferred direction has nothing to turn.
        if (n.fill.isPattern())
            n.fill.pat.rotation = v;
        else if (n.fill.isBitmap())
            n.fill.bmp.rotation = v;
    });
}

/** The shared half of the two bitmap setters: store the pixels if they are not
 *  in the document already, then write the paint @a assign makes.
 *
 *  Both halves are in **one** `apply()` and so in one undo entry, because they
 *  are not separable: a paint naming an asset the document has not got draws
 *  grey, and an asset nothing references is dropped by `collectAssets()` on the
 *  next save (FORMATS §13.13). */
void Editor::applyBitmap(const QString &what, const Doc::Bitmap &image, const QImage &pixels,
                         const std::function<void(Node &, const Doc::Bitmap &)> &assign,
                         bool intoGroups)
{
    Doc::Bitmap bmp = image;
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    std::function<void(Node &)> walk = [&](Node &n) {
        // A group carries no paint of its own, the same as every other styling
        // edit (`styleSelection`). Not written through that one because the
        // pixels have to be stored inside the *same* entry as the paint, and it
        // hands out a node and not the document.
        if (intoGroups && n.type == NodeType::Group) {
            for (Node &c : n.children)
                walk(c);
            return;
        }
        assign(n, bmp);
    };
    apply(what, QString(), [&](Document &d, QVector<int> &) {
        if (bmp.asset.isEmpty() || !d.assets.contains(bmp.asset)) {
            if (pixels.isNull())
                return; // nothing to store and nothing to point at
            // Content-addressed, so the same texture on twenty objects is one
            // asset and reapplying it is free (§16.2).
            bmp.asset = Raster::storeImage(&d, pixels);
            bmp.pixelSize = pixels.size();
            bmp.dpi = 96;
        }
        for (int id : ids) {
            if (Node *n = find(d, id))
                walk(*n);
        }
    });
}

void Editor::setFillBitmap(const Doc::Bitmap &image, const QImage &pixels)
{
    applyBitmap(tr("Bitmap fill"), image, pixels,
                [](Node &n, const Doc::Bitmap &bmp) { n.fill = n.fill.asBitmap(bmp); });
}

void Editor::setStrokeBitmap(const Doc::Bitmap &image, const QImage &pixels)
{
    applyBitmap(tr("Bitmap line"), image, pixels, [](Node &n, const Doc::Bitmap &bmp) {
        n.stroke.paint = n.stroke.paint.asBitmap(bmp);
    });
}

void Editor::setFillPlasma(const Doc::Paint &plasma)
{
    if (!plasma.isPlasma())
        return;
    styleSelection(tr("Plasma fill"), QString(), [&plasma](Node &n) {
        Paint out = n.fill.asPlasma(plasma.plas);
        // The preset's ramp wins over the object's: picking "Ember" out of the
        // gallery and getting the object's old blue would make the gallery a
        // list of twelve identical cells.
        out.stops = plasma.stops;
        out.colour = plasma.colour;
        n.fill = out;
    });
}

void Editor::setFillPatternSpacing(qreal spacing)
{
    const qreal v = qBound(0.01, spacing, 10.0);
    styleSelection(tr("Pattern spacing"), QStringLiteral("pattern-spacing"), [v](Node &n) {
        tweakPattern(n, [v](Doc::Pattern &p) { p.spacing = v; });
    });
}

void Editor::setFillPatternInk(const QColor &c)
{
    if (!c.isValid())
        return;
    styleSelection(tr("Pattern ink"), QString(), [c](Node &n) {
        tweakPattern(n, [c](Doc::Pattern &p) { p.ink = c; });
    });
}

void Editor::setFillPatternPaper(const QColor &c)
{
    if (!c.isValid())
        return;
    styleSelection(tr("Pattern paper"), QString(), [c](Node &n) {
        tweakPattern(n, [c](Doc::Pattern &p) { p.paper = c; });
    });
}

bool Editor::addPatternFromSelection(const QString &name)
{
    if (name.isEmpty())
        return false;
    QVector<Node> chosen;
    for (int id : m_state.selection) {
        if (const Node *n = find(m_state.doc, id)) {
            // World space, like a design's: a pattern made from objects inside
            // a scaled group has to tile at the proportions it looked.
            Node copy = *n;
            copy.t = worldTransform(m_state.doc, id);
            chosen.push_back(copy);
        }
    }
    const Doc::Pattern def = Patterns::fromNodes(chosen, name);
    if (def.name != name || def.elements.isEmpty())
        return false;
    addPattern(def);
    return true;
}

void Editor::addPattern(const Doc::Pattern &def)
{
    if (def.name.isEmpty())
        return;
    apply(tr("Add Pattern"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.patterns.size(); ++i) {
            if (d.patterns.at(i).name == def.name) {
                d.patterns[i] = def;
                return;
            }
        }
        d.patterns.push_back(def);
    });
}

void Editor::deletePattern(const QString &name)
{
    apply(tr("Delete Pattern"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.patterns.size(); ++i) {
            if (d.patterns.at(i).name == name) {
                d.patterns.remove(i);
                return;
            }
        }
    });
}

void Editor::addPalette(const Doc::Palette &def, const QString &label)
{
    if (def.name.isEmpty())
        return;
    apply(label.isEmpty() ? tr("New Palette") : label, QString(),
          [&](Document &d, QVector<int> &) {
              for (int i = 0; i < d.palettes.size(); ++i) {
                  if (d.palettes.at(i).name == def.name) {
                      d.palettes[i] = def;
                      return;
                  }
              }
              d.palettes.push_back(def);
          });
}

void Editor::deletePalette(const QString &name)
{
    apply(tr("Delete Palette"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.palettes.size(); ++i) {
            if (d.palettes.at(i).name == name) {
                d.palettes.remove(i);
                return;
            }
        }
    });
}

void Editor::applyPaletteLibrary(const QVector<Doc::Palette> &palettes, const QString &label)
{
    // Nothing to record when the dialog changed nothing: OK on an untouched
    // Palette Manager is not an edit, and an undo entry that undoes nothing is
    // one press of Ctrl+Z that appears to do nothing.
    if (palettes == doc().palettes)
        return;
    apply(label.isEmpty() ? tr("Palette Manager") : label, QString(),
          [&](Document &d, QVector<int> &) { d.palettes = palettes; });
}

void Editor::applyTransparencyRamp(Paint::Kind kind, qreal fromAlpha, qreal toAlpha)
{
    const qreal a0 = qBound(0.0, fromAlpha, 1.0);
    const qreal a1 = qBound(0.0, toAlpha, 1.0);
    styleSelection(QStringLiteral("Transparency"), QString(), [kind, a0, a1](Node &n) {
        if (n.fill.kind == Paint::None)
            return;
        // Transparency is a ramp of the colour the object already has, not a
        // second colour: both stops keep the fill's own colour.
        const QColor c = n.fill.isGradient() ? n.fill.rampStops().first().colour : n.fill.colour;
        Paint p = Paint::gradient(kind < Paint::Linear ? Paint::Linear : kind, c, c);
        if (n.fill.isGradient()) {
            p.from = n.fill.from;
            p.to = n.fill.to;
        }
        p.stops = {Doc::Stop{0.0, c, a0}, Doc::Stop{1.0, c, a1}};
        p.alpha = n.fill.alpha;
        n.fill = p;
    });
}

void Editor::setTransparencyLevel(bool atEnd, qreal level)
{
    const qreal a = 1.0 - qBound(0.0, level, 100.0) / 100.0;
    styleSelection(atEnd ? tr("Transparency end level") : tr("Transparency start level"),
                   atEnd ? QStringLiteral("transparency-end") : QStringLiteral("transparency-start"),
                   [atEnd, a](Node &n) {
                       if (n.fill.kind == Paint::None)
                           return;
                       if (!n.fill.isGradient()) {
                           const QColor c = n.fill.colour;
                           Paint p = Paint::gradient(Paint::Linear, c, c);
                           p.stops = {Doc::Stop{0.0, c, 1.0}, Doc::Stop{1.0, c, 1.0}};
                           p.alpha = n.fill.alpha;
                           n.fill = p;
                       }
                       QVector<Doc::Stop> stops = n.fill.rampStops();
                       (atEnd ? stops.last() : stops.first()).alpha = a;
                       n.fill.stops = stops;
                   });
}

void Editor::reverseTransparency()
{
    styleSelection(tr("Reverse transparency"), QString(), [](Node &n) {
        if (!n.fill.isGradient())
            return;
        // Sampled from the paint as it was, so a stop that has already taken
        // its new alpha is not read back by the next one.
        const Paint was = n.fill;
        QVector<Doc::Stop> stops = was.rampStops();
        for (Doc::Stop &s : stops)
            s.alpha = was.rampAt(1.0 - s.at).alpha;
        n.fill.stops = stops;
    });
}

void Editor::setTransparencyBitmap(const Doc::Bitmap &mask, const QImage &pixels)
{
    applyBitmap(tr("Bitmap transparency"), mask, pixels,
                [](Node &n, const Doc::Bitmap &m) { n.transparency = m; }, false);
}

void Editor::setTransparencyScale(qreal scale)
{
    const qreal v = qBound(0.01, scale, 10.0);
    mutateMasked(tr("Transparency scale"), QStringLiteral("transparency-scale"),
                 [v](Doc::Bitmap &m) { m.scale = v; });
}

void Editor::setTransparencyRotation(qreal degrees)
{
    const qreal v = qBound(-180.0, degrees, 180.0);
    mutateMasked(tr("Transparency rotation"), QStringLiteral("transparency-rotation"),
                 [v](Doc::Bitmap &m) { m.rotation = v; });
}

void Editor::mutateMasked(const QString &what, const QString &mergeKey,
                          const std::function<void(Doc::Bitmap &)> &fn)
{
    // Only objects that already have a mask. Scale and Rotation are knobs on
    // one, not a way to acquire one: turning the dial with nothing masked would
    // otherwise write a mask with no pixels onto the selection and leave the
    // gallery looking as if it had been used.
    mutateSelectedTop(what, mergeKey, [&fn](Node &n) {
        if (n.masked())
            fn(n.transparency);
    });
}

Doc::Bitmap Editor::selectionTransparency() const
{
    const Node *n = firstSelected();
    return n ? n->transparency : Doc::Bitmap();
}

void Editor::clearTransparency()
{
    // Both halves, because the panel's Remove is one button and §7.15 #10 is
    // one control: "clears the transparency" has to mean whichever kind the
    // object is wearing, and an object can wear a ramp and a mask at once
    // (FORMATS §13.18).
    //
    // Not `styleSelection`, which would reach only the leaves. The ramp *is* a
    // leaf's paint and belongs down there; the mask is the selected object's,
    // group included, so the two are cleared at different depths — and in one
    // undo entry, because one button press is one undo.
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    std::function<void(Node &)> ramp = [&](Node &n) {
        if (n.type == NodeType::Group) {
            for (Node &c : n.children)
                ramp(c);
            return;
        }
        n.fill.alpha = 1.0;
        for (Doc::Stop &s : n.fill.stops)
            s.alpha = 1.0;
    };
    apply(QStringLiteral("Remove transparency"), QString(), [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            if (Node *n = find(d, id)) {
                n->transparency = Doc::Bitmap();
                ramp(*n);
            }
        }
    });
}

const Node *Editor::firstSelected() const
{
    if (m_state.selection.isEmpty())
        return nullptr;
    return find(m_state.doc, m_state.selection.first());
}

// ----------------------------------------------------------- effects (§H) ---

QVector<Fx::Effect> Editor::selectionEffects() const
{
    const Node *n = firstSelected();
    return n ? n->effects : QVector<Fx::Effect>();
}

/** Every selected node itself — not its leaves. The one place the "styling a
 *  group reaches its children" rule is deliberately not applied, because an
 *  effect on a group is one effect over the composited group. */
void Editor::mutateSelectedTop(const QString &what, const QString &mergeKey,
                               const std::function<void(Node &)> &fn)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    apply(what, mergeKey, [&](Document &d, QVector<int> &) {
        for (int id : ids) {
            if (Node *n = find(d, id))
                fn(*n);
        }
    });
}

void Editor::setSelectionEffects(const QVector<Fx::Effect> &stack, const QString &what)
{
    mutateSelectedTop(what, QString(), [&stack](Node &n) { n.effects = stack; });
}

int Editor::addEffect(Fx::Kind k)
{
    if (m_state.selection.isEmpty())
        return -1;
    mutateSelectedTop(QStringLiteral("Add %1").arg(Fx::kindLabel(k)), QString(), [k](Node &n) {
        for (const Fx::Effect &e : n.effects) {
            // One of each kind. Two drop shadows on one object is a thing
            // somebody might want one day; it is also the most likely way to
            // add one by accident, and the stack list cannot tell them apart.
            if (e.kind == k)
                return;
        }
        n.effects.push_back(Fx::Effect::make(k));
    });
    const QVector<Fx::Effect> now = selectionEffects();
    for (int i = now.size() - 1; i >= 0; --i) {
        if (now.at(i).kind == k)
            return i;
    }
    return -1;
}

void Editor::removeEffect(int index)
{
    if (index < 0)
        return;
    mutateSelectedTop(QStringLiteral("Remove effect"), QString(), [index](Node &n) {
        if (index < n.effects.size())
            n.effects.remove(index);
    });
}

void Editor::moveEffect(int index, int delta)
{
    if (index < 0 || delta == 0)
        return;
    mutateSelectedTop(QStringLiteral("Reorder effects"), QString(), [index, delta](Node &n) {
        const int to = index + delta;
        if (index >= n.effects.size() || to < 0 || to >= n.effects.size())
            return;
        n.effects.move(index, to);
    });
}

void Editor::setEffectEnabled(int index, bool on)
{
    if (index < 0)
        return;
    mutateSelectedTop(on ? QStringLiteral("Enable effect") : QStringLiteral("Disable effect"),
                      QString(), [index, on](Node &n) {
                          if (index < n.effects.size())
                              n.effects[index].enabled = on;
                      });
}

void Editor::clearEffects()
{
    mutateSelectedTop(QStringLiteral("Clear effects"), QString(),
                      [](Node &n) { n.effects.clear(); });
}

void Editor::setEffectParam(int index, const QString &key, qreal value, const QString &mergeKey)
{
    if (index < 0)
        return;
    mutateSelectedTop(QStringLiteral("Effect parameter"), mergeKey,
                      [index, &key, value](Node &n) {
                          if (index < n.effects.size())
                              n.effects[index].set(key, value);
                      });
}

void Editor::setEffectColour(int index, const QColor &c)
{
    if (index < 0 || !c.isValid())
        return;
    mutateSelectedTop(QStringLiteral("Effect colour"), QString(), [index, &c](Node &n) {
        if (index < n.effects.size())
            n.effects[index].colour = c;
    });
}

// ------------------------------------------------------------ styles (§H) ---

void Editor::applyStyle(const Style &s)
{
    mutateSelectedTop(QStringLiteral("Apply %1").arg(s.name), QString(),
                      [&s](Node &n) { Styles::applyTo(n, s); });
}

void Editor::detachStyle()
{
    mutateSelectedTop(QStringLiteral("Detach Style"), QString(),
                      [](Node &n) { n.style.clear(); });
}

bool Editor::addStyleFromSelection(const QString &name)
{
    const Node *n = firstSelected();
    if (!n || name.isEmpty())
        return false;
    const Style s = Styles::fromNode(*n, name);
    const int id = n->id;
    apply(QStringLiteral("Add Style"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.styles.size(); ++i) {
            if (d.styles.at(i).name == name) {
                d.styles[i] = s;
                if (Node *node = find(d, id))
                    node->style = name;
                return;
            }
        }
        d.styles.push_back(s);
        if (Node *node = find(d, id))
            node->style = name;
    });
    return true;
}

void Editor::applyStyleLibrary(const QVector<Style> &styles,
                               const QHash<QString, QString> &renames,
                               const QStringList &reapply)
{
    apply(QStringLiteral("Style Manager"), QString(), [&](Document &d, QVector<int> &) {
        d.styles = styles;
        // A document cannot invent a ninth category (FORMATS §20.1), and the
        // Manager has no control for one, so the category is set here rather
        // than trusted from a row or from an imported file.
        for (Style &s : d.styles)
            s.category = QStringLiteral("My Styles");

        // One walk for both halves. The rename pass has to come before the
        // re-apply pass — re-apply is named by the *new* name, and an object
        // whose label has just been rewritten is one of the objects wearing it.
        const std::function<void(QVector<Node> &)> relabel = [&](QVector<Node> &nodes) {
            for (Node &n : nodes) {
                const auto it = renames.constFind(n.style);
                if (it != renames.constEnd())
                    n.style = *it;
                relabel(n.children);
            }
        };
        const std::function<void(QVector<Node> &, const Style &)> rewrite =
                [&](QVector<Node> &nodes, const Style &s) {
                    for (Node &n : nodes) {
                        if (n.style == s.name)
                            Styles::applyTo(n, s);
                        rewrite(n.children, s);
                    }
                };
        const auto everyLevel = [&d](const std::function<void(QVector<Node> &)> &fn) {
            for (QVector<Page> *list : {&d.pages, &d.masters}) {
                for (Page &p : *list) {
                    for (Layer &l : p.layers)
                        fn(l.children);
                }
            }
        };

        if (!renames.isEmpty())
            everyLevel(relabel);
        for (const QString &name : reapply) {
            const Style *s = Styles::byName(d.styles, name);
            if (!s)
                continue; // a row that was deleted in the same pass
            everyLevel([&](QVector<Node> &nodes) { rewrite(nodes, *s); });
        }
    });
}

void Editor::setBevelAmount(qreal amount)
{
    mutateSelectedTop(QStringLiteral("Bevel & Emboss"), QStringLiteral("style-bevel"),
                      [amount](Node &n) { Styles::setBevelAmount(n, amount); });
}

void Editor::setFeatherEdge(qreal pixels)
{
    mutateSelectedTop(QStringLiteral("Feather Edge"), QStringLiteral("style-feather"),
                      [pixels](Node &n) { Styles::setFeatherEdge(n, pixels); });
}

void Editor::reorderSelection(Order o)
{
    const QVector<int> ids = m_state.selection;
    if (ids.isEmpty())
        return;
    const char *names[] = {"Bring to Front", "Bring Forward", "Send Backward", "Send to Back"};
    apply(QLatin1String(names[int(o)]), QString(), [&](Document &d, QVector<int> &) {
        // Front-most first when moving up, back-most first when moving down, so
        // a multi-object move keeps the group's internal order.
        QVector<int> order = ids;
        if (o == Order::Front || o == Order::Forward) {
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                int ia = -1, ib = -1;
                parentList(d, a, &ia);
                parentList(d, b, &ib);
                return ia < ib;
            });
        } else {
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                int ia = -1, ib = -1;
                parentList(d, a, &ia);
                parentList(d, b, &ib);
                return ia > ib;
            });
        }
        for (int id : order) {
            int idx = -1;
            QVector<Node> *list = parentList(d, id, &idx);
            if (!list)
                continue;
            int to = idx;
            switch (o) {
            case Order::Front:
                to = list->size() - 1;
                break;
            case Order::Forward:
                to = qMin(idx + 1, list->size() - 1);
                break;
            case Order::Backward:
                to = qMax(idx - 1, 0);
                break;
            case Order::Back:
                to = 0;
                break;
            }
            if (to != idx)
                list->move(idx, to);
        }
    });
}

void Editor::groupSelection()
{
    if (m_state.selection.size() < 2)
        return;
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Group"), QString(), [&](Document &d, QVector<int> &sel) {
        // The group takes the identity transform and the members keep their own
        // world transforms, so grouping never moves anything.
        Node g;
        g.type = NodeType::Group;
        g.name = QStringLiteral("Group");

        // Collect in stacking order and from the same parent list as the
        // top-most member, which is where the group lands.
        QVector<int> order = ids;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int ia = -1, ib = -1;
            parentList(d, a, &ia);
            parentList(d, b, &ib);
            return ia < ib;
        });
        for (int id : order) {
            const Node *src = find(d, id);
            if (!src)
                continue;
            Node member = *src;
            member.t = Geom::mul(parentTransform(d, id), member.t);
            g.children.push_back(member);
        }
        for (int id : order) {
            int idx = -1;
            if (QVector<Node> *list = parentList(d, id, &idx))
                list->removeAt(idx);
        }
        Layer *l = d.layer();
        if (!l)
            return;
        g.id = d.takeId();
        l->children.push_back(g);
        sel = {g.id};
    });
}

void Editor::ungroupSelection()
{
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Ungroup"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<int> freed;
        for (int id : ids) {
            const Node *src = find(d, id);
            if (!src || src->type != NodeType::Group)
                continue;
            const QTransform groupWorld = worldTransform(d, id);
            const QTransform parent = parentTransform(d, id);
            QVector<Node> members = src->children;

            int idx = -1;
            QVector<Node> *list = parentList(d, id, &idx);
            if (!list)
                continue;
            list->removeAt(idx);
            for (Node &m : members) {
                // Keep each member where it looks: world, then back into the
                // group's former parent space.
                m.t = Geom::mul(parent.inverted(), Geom::mul(groupWorld, m.t));
                list->insert(idx++, m);
                freed.push_back(m.id);
            }
        }
        if (!freed.isEmpty())
            sel = freed;
    });
}

namespace {

/** The box the Align and Distribute panels measure against. Null when the
 *  choice cannot be resolved — an empty selection, or Page with no page. */
QRectF referenceBox(const Document &d, const QVector<int> &ids, Editor::Relative rel)
{
    switch (rel) {
    case Editor::Relative::Selection:
        return worldBounds(d, ids);
    case Editor::Relative::Page: {
        const Page *p = d.page();
        return p ? p->rect() : QRectF();
    }
    case Editor::Relative::Margins: {
        const Page *p = d.page();
        if (!p)
            return QRectF();
        return p->rect().adjusted(p->margins.left, p->margins.top, -p->margins.right,
                                  -p->margins.bottom);
    }
    case Editor::Relative::First:
        return ids.isEmpty() ? QRectF() : worldBounds(d, ids.first());
    case Editor::Relative::Last:
        return ids.isEmpty() ? QRectF() : worldBounds(d, ids.last());
    }
    return QRectF();
}

/** Aligning against the selection's own box needs two objects to mean
 *  anything; against the page or one named object, one is enough. */
int minimumForAlign(Editor::Relative rel)
{
    return rel == Editor::Relative::Selection ? 2 : 1;
}

} // namespace

void Editor::alignSelection(Align a, Relative rel)
{
    if (m_state.selection.size() < minimumForAlign(rel))
        return;
    QVector<int> ids = m_state.selection;
    // Aligning to one of the selected objects must not move that object; it is
    // the ruler, not a subject.
    if (rel == Relative::First && !ids.isEmpty())
        ids.removeFirst();
    else if (rel == Relative::Last && !ids.isEmpty())
        ids.removeLast();
    if (ids.isEmpty())
        return;
    const QVector<int> measured = m_state.selection;
    const char *names[] = {"Align Left",   "Align Centres", "Align Right",
                           "Align Top",    "Align Middles", "Align Bottom"};
    apply(QLatin1String(names[int(a)]), QString(), [&](Document &d, QVector<int> &) {
        const QRectF box = referenceBox(d, measured, rel);
        if (box.isNull())
            return;
        for (int id : ids) {
            const QRectF b = worldBounds(d, id);
            if (b.isNull())
                continue;
            qreal dx = 0, dy = 0;
            switch (a) {
            case Align::Left:
                dx = box.left() - b.left();
                break;
            case Align::HCentre:
                dx = box.center().x() - b.center().x();
                break;
            case Align::Right:
                dx = box.right() - b.right();
                break;
            case Align::Top:
                dy = box.top() - b.top();
                break;
            case Align::VCentre:
                dy = box.center().y() - b.center().y();
                break;
            case Align::Bottom:
                dy = box.bottom() - b.bottom();
                break;
            }
            Node *n = find(d, id);
            if (!n || n->locked)
                continue;
            const QTransform p = parentTransform(d, id);
            n->t = Geom::mul(p.inverted(), Geom::mul(Geom::translate(dx, dy), Geom::mul(p, n->t)));
        }
    });
}

void Editor::distributeSelection(bool horizontal, bool spaced, Relative rel)
{
    if (m_state.selection.size() < 3)
        return;
    const QVector<int> ids = m_state.selection;
    apply(horizontal ? QStringLiteral("Distribute Horizontally")
                     : QStringLiteral("Distribute Vertically"),
          QString(), [&](Document &d, QVector<int> &) {
              struct Item
              {
                  qreal centre;
                  qreal extent;
                  int id;
              };
              QVector<Item> order;
              for (int id : ids) {
                  const QRectF b = worldBounds(d, id);
                  if (b.isNull())
                      continue;
                  order.push_back({horizontal ? b.center().x() : b.center().y(),
                                   horizontal ? b.width() : b.height(), id});
              }
              if (order.size() < 3)
                  return;
              std::sort(order.begin(), order.end(),
                        [](const Item &a, const Item &b) { return a.centre < b.centre; });

              // The span to fill. Relative::Page spreads across the whole page
              // rather than only between the two outermost objects, which is
              // the one case where the first and last objects move too.
              const QRectF ref = referenceBox(d, ids, rel);
              const bool wholeSpan = rel != Relative::Selection && !ref.isNull();
              const qreal lo = wholeSpan ? (horizontal ? ref.left() : ref.top())
                                         : order.first().centre - order.first().extent / 2;
              const qreal hi = wholeSpan ? (horizontal ? ref.right() : ref.bottom())
                                         : order.last().centre + order.last().extent / 2;

              const int first = wholeSpan ? 0 : 1;
              const int last = wholeSpan ? order.size() - 1 : order.size() - 2;

              // Spaced: equal gaps between facing edges, which only coincides
              // with equal centre spacing when every object is the same size.
              qreal total = 0;
              for (const Item &it : order)
                  total += it.extent;
              const qreal gap = (hi - lo - total) / (order.size() - 1);

              qreal cursor = lo;
              for (int i = 0; i < order.size(); ++i) {
                  qreal want;
                  if (spaced) {
                      want = cursor + order.at(i).extent / 2;
                      cursor += order.at(i).extent + gap;
                  } else {
                      const qreal centreLo = wholeSpan ? lo + order.first().extent / 2
                                                       : order.first().centre;
                      const qreal centreHi = wholeSpan ? hi - order.last().extent / 2
                                                       : order.last().centre;
                      const qreal step = (centreHi - centreLo) / (order.size() - 1);
                      want = centreLo + step * i;
                  }
                  if (i < first || i > last)
                      continue;
                  const int id = order.at(i).id;
                  const qreal delta = want - order.at(i).centre;
                  Node *n = find(d, id);
                  if (!n || n->locked)
                      continue;
                  const QTransform p = parentTransform(d, id);
                  const QTransform move =
                          horizontal ? Geom::translate(delta, 0) : Geom::translate(0, delta);
                  n->t = Geom::mul(p.inverted(), Geom::mul(move, Geom::mul(p, n->t)));
              }
          });
}

void Editor::transformAboutCentre(const QTransform &m, const QString &what)
{
    const QRectF box = worldBounds(m_state.doc, m_state.selection);
    if (box.isNull())
        return;
    nudgeSelection(Geom::about(m, box.center()), what);
}

// ------------------------------------------------------ numeric placement ---

namespace {

/** Where on a box an anchor sits, as a fraction: (0,0) top-left … (1,1). */
QPointF anchorFraction(Editor::Anchor a)
{
    const int i = int(a);
    return QPointF((i % 3) / 2.0, (i / 3) / 2.0);
}

QPointF anchorOf(const QRectF &box, Editor::Anchor a)
{
    const QPointF f = anchorFraction(a);
    return QPointF(box.left() + f.x() * box.width(), box.top() + f.y() * box.height());
}

} // namespace

Editor::Spread Editor::spreadFor(Spread wanted) const
{
    return m_state.selection.size() > 1 ? wanted : Spread::Whole;
}

Editor::Placement Editor::placement(Anchor anchor) const
{
    Placement out;
    if (m_state.selection.isEmpty())
        return out;

    if (m_state.selection.size() == 1) {
        const int id = m_state.selection.first();
        const Node *n = find(m_state.doc, id);
        if (!n)
            return out;
        const QTransform world = worldTransform(m_state.doc, id);
        const Geom::Decomposed dec = Geom::decompose(world);
        const QRectF lb = n->localBounds();
        if (lb.isNull())
            return out;
        out.valid = true;
        out.oriented = true;
        out.w = lb.width() * qAbs(dec.scaleX);
        out.h = lb.height() * qAbs(dec.scaleY);
        out.rotation = dec.rotation;
        out.skewX = dec.skewX;
        // The anchor of the *oriented* box: the local anchor point mapped out,
        // so the X/Y of a rotated object is a point on the object rather than a
        // corner of the larger box it happens to cover.
        out.pos = world.map(anchorOf(lb, anchor));
        return out;
    }

    const QRectF box = worldBounds(m_state.doc, m_state.selection);
    if (box.isNull())
        return out;
    out.valid = true;
    out.oriented = false;
    out.pos = anchorOf(box, anchor);
    out.w = box.width();
    out.h = box.height();
    return out;
}

void Editor::setPlacementPos(QPointF pos, Anchor anchor)
{
    const Placement now = placement(anchor);
    if (!now.valid)
        return;
    const QPointF delta = pos - now.pos;
    if (qFuzzyIsNull(delta.x()) && qFuzzyIsNull(delta.y()))
        return;
    nudgeSelection(Geom::translate(delta.x(), delta.y()), tr("Move"));
}

void Editor::setPlacementSize(qreal w, qreal h, Anchor anchor, bool scaleLineWeights,
                              bool scaleEffects, Spread spread)
{
    const Placement now = placement(anchor);
    if (!now.valid || now.w <= 1e-9 || now.h <= 1e-9 || w <= 0 || h <= 0)
        return;
    const qreal sx = w / now.w;
    const qreal sy = h / now.h;
    if (qFuzzyCompare(sx, 1.0) && qFuzzyCompare(sy, 1.0))
        return;

    // The scale happens in the selection's own frame, so resizing a rotated
    // object to 200 wide makes it 200 along its own axis rather than across the
    // screen.
    QTransform frame;
    if (now.oriented)
        frame = Geom::mul(Geom::rotate(now.rotation), Geom::shearX(now.skewX));
    bool ok = false;
    const QTransform inv = frame.inverted(&ok);
    if (!ok)
        return;
    const QTransform m = Geom::mul(frame, Geom::mul(Geom::scale(sx, sy), inv));

    // One key per call, so the two halves of this resize merge with each other
    // and not with the next resize the user asks for.
    const QString key = QStringLiteral("placement-size-%1").arg(++m_gestureSeq);
    if (spreadFor(spread) == Spread::Each) {
        // Smart Sizing: the same scale, but each object takes it about its own
        // copy of the anchor point, so the W field resizes the objects and not
        // the layout. `frame` is identity for a multiple selection — the only
        // selection where the two spreads differ — so the scale needs no
        // re-framing per object.
        nudgeSelectionEach(
                [m, anchor](const QRectF &box) { return Geom::about(m, anchorOf(box, anchor)); },
                tr("Resize"), key);
    } else {
        nudgeSelection(Geom::about(m, now.pos), tr("Resize"), key);
    }

    // The geometric mean, so a non-uniform resize does not pick an axis.
    const qreal factor = std::sqrt(qAbs(sx * sy));
    if (factor <= 1e-9 || qFuzzyCompare(factor, 1.0))
        return;

    if (!scaleLineWeights) {
        // The stroke width is in local units, so it has just been multiplied by
        // the scale. Divide it back out.
        styleSelection(tr("Resize"), key, [factor](Node &n) {
            if (!n.stroke.hairline)
                n.stroke.width /= factor;
        });
    }

    // §E's "scale effects" option, and the opposite problem: an effect
    // parameter is a *document* length that the renderer multiplies by the
    // object's world scale, so a resize scales the shadow whether you asked it
    // to or not. Off therefore means divide it back out, which is why this is
    // the inverse of the line-weight branch above rather than a copy of it.
    if (!scaleEffects) {
        mutateSelectedTop(tr("Resize"), key, [factor](Node &n) {
            for (Fx::Effect &e : n.effects) {
                for (const Fx::Param &p : Fx::schema(e.kind)) {
                    if (p.isLength)
                        e.set(p.key, e.value(p.key) / factor);
                }
            }
        });
    }
}

void Editor::setPlacementRotation(qreal degrees, Anchor anchor, Spread spread)
{
    const Placement now = placement(anchor);
    if (!now.valid)
        return;
    const qreal delta = degrees - now.rotation;
    if (qAbs(delta) < 1e-9)
        return;
    const QTransform m = Geom::rotate(delta);
    // §7.4 #9: "rotates each object about its own centre" — its own centre and
    // not its own anchor, which is why this ignores the anchor where the resize
    // above honours it. The guide draws the distinction the same way: scaling
    // happens in relation to a point, turning happens about the middle.
    if (spreadFor(spread) == Spread::Each) {
        nudgeSelectionEach([m](const QRectF &box) { return Geom::about(m, box.center()); },
                           tr("Rotate"));
        return;
    }
    nudgeSelection(Geom::about(m, now.pos), tr("Rotate"));
}

void Editor::setPlacementSkew(qreal degrees, Anchor anchor, Spread spread)
{
    const Placement now = placement(anchor);
    if (!now.valid)
        return;
    if (qAbs(degrees - now.skewX) < 1e-9)
        return;
    // Shears compose additively in tan, so this is the shear that takes the
    // current one to the wanted one.
    const QTransform delta = Geom::mul(Geom::shearX(degrees), Geom::shearX(-now.skewX));
    // The decomposition is rotate · skewX · scale, so the shear sits *inside*
    // the rotation. Applying the delta in world space instead would land it
    // outside, and the field would stop reading back what was typed into it the
    // moment the object was also rotated.
    const QTransform frame = Geom::rotate(now.rotation);
    bool ok = false;
    const QTransform inv = frame.inverted(&ok);
    if (!ok)
        return;
    const QTransform m = Geom::mul(frame, Geom::mul(delta, inv));
    // Smart shear, for the same reason as smart rotate: a normal shear leans
    // the whole selection, which slides every object sideways by its distance
    // from the anchor — "moves objects relative to the first item". Each leans
    // the objects where they stand.
    if (spreadFor(spread) == Spread::Each) {
        nudgeSelectionEach([m](const QRectF &box) { return Geom::about(m, box.center()); },
                           tr("Shear"));
        return;
    }
    nudgeSelection(Geom::about(m, now.pos), tr("Shear"));
}

// -------------------------------------------------------------- clipboard ---

void Editor::copySelection()
{
    m_clipboard.clear();
    for (int id : m_state.selection) {
        const Node *n = find(m_state.doc, id);
        if (!n)
            continue;
        Node copy = *n;
        copy.t = worldTransform(m_state.doc, id); // paste is world-space
        m_clipboard.push_back(copy);
    }
}

void Editor::cutSelection()
{
    copySelection();
    deleteSelection();
}

void Editor::paste()
{
    if (m_clipboard.isEmpty())
        return;
    const QVector<Node> clip = m_clipboard;
    apply(QStringLiteral("Paste"), QString(), [&](Document &d, QVector<int> &sel) {
        Layer *l = d.layer();
        if (!l)
            return;
        QVector<int> made;
        QHash<int, int> map;
        QVector<Node> copies;
        for (const Node &n : clip) {
            Node copy = n;
            reassignIds(&copy, &d, &map);
            copy.t = Geom::mul(Geom::translate(10, 10), copy.t);
            copies.push_back(copy);
            made.push_back(copy.id);
        }
        for (Node &copy : copies) {
            relinkTextRefs(&copy, map);
            l->children.push_back(copy);
        }
        sel = made;
    });
}

void Editor::pasteInPlace()
{
    if (m_clipboard.isEmpty())
        return;
    const QVector<Node> clip = m_clipboard;
    apply(QStringLiteral("Paste in Place"), QString(), [&](Document &d, QVector<int> &sel) {
        Layer *l = d.layer();
        if (!l)
            return;
        QVector<int> made;
        QHash<int, int> map;
        QVector<Node> copies;
        for (const Node &n : clip) {
            Node copy = n;
            reassignIds(&copy, &d, &map);
            copies.push_back(copy);
            made.push_back(copy.id);
        }
        for (Node &copy : copies) {
            relinkTextRefs(&copy, map);
            l->children.push_back(copy); // no offset: that is the whole point
        }
        sel = made;
    });
}

void Editor::pasteFormat()
{
    if (m_clipboard.isEmpty() || m_state.selection.isEmpty())
        return;
    const Node &src = m_clipboard.first();
    const Paint fill = src.fill;
    const Stroke stroke = src.stroke;
    const qreal opacity = src.opacity;
    styleSelection(QStringLiteral("Paste Format"), QString(), [&](Node &n) {
        n.fill = fill;
        n.stroke = stroke;
        n.opacity = opacity;
    });
}

// ----------------------------------------------------------------- layers ---

namespace {

int layerIndex(const Page &p, int layerId)
{
    for (int i = 0; i < p.layers.size(); ++i) {
        if (p.layers.at(i).id == layerId)
            return i;
    }
    return -1;
}

/** A layer name that is not already taken on the page. */
QString freeLayerName(const Page &p)
{
    for (int n = p.layers.size() + 1;; ++n) {
        const QString name = QStringLiteral("Layer %1").arg(n);
        bool taken = false;
        for (const Layer &l : p.layers)
            taken = taken || l.name == name;
        if (!taken)
            return name;
    }
}

int pageIndexById(const QVector<Page> &list, int id)
{
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).id == id)
            return i;
    }
    return -1;
}

} // namespace

int Editor::addLayer(const QString &name)
{
    int made = 0;
    apply(QStringLiteral("Add Layer"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        Layer l;
        l.id = d.takeId();
        l.name = name.isEmpty() ? freeLayerName(*p) : name;
        // Above the active layer, and active: a new layer you then cannot draw
        // on would be a surprising thing to have added.
        const int at = qBound(0, p->activeLayer + 1, p->layers.size());
        p->layers.insert(at, l);
        p->activeLayer = at;
        made = l.id;
    });
    return made;
}

void Editor::deleteLayer(int layerId)
{
    apply(QStringLiteral("Delete Layer"), QString(), [&](Document &d, QVector<int> &sel) {
        Page *p = d.page();
        if (!p || p->layers.size() < 2) // a page always has one layer
            return;
        const int i = layerIndex(*p, layerId);
        if (i < 0)
            return;
        // Anything selected on the layer is going with it.
        QVector<int> doomed;
        for (const Node &n : p->layers.at(i).children)
            doomed.push_back(n.id);
        p->layers.removeAt(i);
        p->activeLayer = qBound(0, p->activeLayer > i ? p->activeLayer - 1 : p->activeLayer,
                                p->layers.size() - 1);
        QVector<int> keep;
        for (int id : sel) {
            if (!doomed.contains(id))
                keep.push_back(id);
        }
        sel = keep;
    });
}

void Editor::duplicateLayer(int layerId)
{
    apply(QStringLiteral("Duplicate Layer"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        const int i = layerIndex(*p, layerId);
        if (i < 0)
            return;
        Layer copy = p->layers.at(i);
        copy.id = d.takeId();
        copy.name = tr("%1 copy").arg(copy.name);
        QHash<int, int> map;
        for (Node &n : copy.children)
            reassignIds(&n, &d, &map);
        for (Node &n : copy.children)
            relinkTextRefs(&n, map);
        p->layers.insert(i + 1, copy);
        p->activeLayer = i + 1;
    });
}

void Editor::mergeLayerDown(int layerId)
{
    apply(QStringLiteral("Merge Down"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        const int i = layerIndex(*p, layerId);
        if (i <= 0) // nothing below the bottom layer to merge into
            return;
        // The upper layer's objects sit on top of the lower layer's, which is
        // the stacking order they already had on screen.
        p->layers[i - 1].children += p->layers.at(i).children;
        p->layers.removeAt(i);
        p->activeLayer = i - 1;
    });
}

void Editor::renameLayer(int layerId, const QString &name)
{
    if (name.trimmed().isEmpty())
        return;
    apply(QStringLiteral("Rename Layer"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        const int i = layerIndex(*p, layerId);
        if (i >= 0)
            p->layers[i].name = name;
    });
}

void Editor::setLayerVisible(int layerId, bool visible)
{
    apply(visible ? QStringLiteral("Show Layer") : QStringLiteral("Hide Layer"), QString(),
          [&](Document &d, QVector<int> &sel) {
              Page *p = d.page();
              if (!p)
                  return;
              const int i = layerIndex(*p, layerId);
              if (i < 0)
                  return;
              p->layers[i].visible = visible;
              if (visible)
                  return;
              // A selection you cannot see is a trap: hiding a layer drops it.
              QVector<int> keep;
              for (int id : sel) {
                  const NodeRef r = locate(d, id);
                  if (!r.isValid() || r.layer != i)
                      keep.push_back(id);
              }
              sel = keep;
          });
}

void Editor::setLayerLocked(int layerId, bool locked)
{
    apply(locked ? QStringLiteral("Lock Layer") : QStringLiteral("Unlock Layer"), QString(),
          [&](Document &d, QVector<int> &sel) {
              Page *p = d.page();
              if (!p)
                  return;
              const int i = layerIndex(*p, layerId);
              if (i < 0)
                  return;
              p->layers[i].locked = locked;
              if (!locked)
                  return;
              QVector<int> keep;
              for (int id : sel) {
                  const NodeRef r = locate(d, id);
                  if (!r.isValid() || r.layer != i)
                      keep.push_back(id);
              }
              sel = keep;
          });
}

void Editor::moveLayer(int layerId, int delta)
{
    if (delta == 0)
        return;
    apply(delta > 0 ? QStringLiteral("Move Layer Up") : QStringLiteral("Move Layer Down"),
          QString(), [&](Document &d, QVector<int> &) {
              Page *p = d.page();
              if (!p)
                  return;
              const int i = layerIndex(*p, layerId);
              if (i < 0)
                  return;
              const int to = qBound(0, i + delta, p->layers.size() - 1);
              if (to == i)
                  return;
              p->layers.move(i, to);
              if (p->activeLayer == i)
                  p->activeLayer = to;
              else if (p->activeLayer > i && p->activeLayer <= to)
                  --p->activeLayer;
              else if (p->activeLayer < i && p->activeLayer >= to)
                  ++p->activeLayer;
          });
}

void Editor::setActiveLayer(int layerId)
{
    Page *p = m_state.doc.page();
    if (!p)
        return;
    const int i = layerIndex(*p, layerId);
    if (i < 0 || i == p->activeLayer)
        return;
    p->activeLayer = i;
    touch();
    Q_EMIT changed();
}

void Editor::setEditAllLayers(bool on)
{
    if (m_state.doc.editAllLayers == on)
        return;
    // Not touch()ed: editAllLayers is not written to the file (FORMATS §4),
    // so changing it genuinely leaves the document on disk alone.
    m_state.doc.editAllLayers = on;
    Q_EMIT changed();
}

void Editor::moveSelectionToLayer(int layerId)
{
    if (m_state.selection.isEmpty())
        return;
    const QVector<int> ids = m_state.selection;
    apply(QStringLiteral("Move to Layer"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        const int to = layerIndex(*p, layerId);
        if (to < 0)
            return;
        for (int id : ids) {
            const NodeRef r = locate(d, id);
            // Only top-level objects move: pulling one member out of a group
            // onto another layer would take it out of the group as well, which
            // is not what "move to layer" says.
            if (!r.isValid() || r.master || r.path.size() != 1 || r.layer == to)
                continue;
            // The world transform is preserved, since layers have none of their
            // own — but say so, because if layers ever gain one this breaks.
            Node n = p->layers.at(r.layer).children.at(r.path.first());
            if (n.locked)
                continue;
            p->layers[r.layer].children.removeAt(r.path.first());
            p->layers[to].children.push_back(n);
        }
    });
}

// ------------------------------------------------------------------ pages ---

namespace {

/** A new empty page after the active one, matching the one you are on: size,
 *  margins and master. Shared by Add Page and Add Frame, which differ only in
 *  what they call it and whether they set a duration (FORMATS §21.1). */
int insertPageAfterActive(Document &d, const QString &name, int duration)
{
    QVector<Page> &list = d.activeList();
    const Page *from = d.page();
    Page p;
    p.id = d.takeId();
    if (from) {
        p.width = from->width;
        p.height = from->height;
        p.margins = from->margins;
        p.master = from->master;
    }
    p.name = name.isEmpty() ? QStringLiteral("Page %1").arg(list.size() + 1) : name;
    if (duration > 0)
        p.duration = qBound(10, duration, 60000);
    Layer l;
    l.id = d.takeId();
    l.name = QStringLiteral("Layer 1");
    p.layers.push_back(l);
    const int at = qBound(0, d.activePage + 1, list.size());
    list.insert(at, p);
    d.activePage = at;
    return p.id;
}

} // namespace

int Editor::addPage()
{
    int made = 0;
    apply(QStringLiteral("Add Page"), QString(), [&](Document &d, QVector<int> &) {
        made = insertPageAfterActive(d, QString(), 0);
    });
    return made;
}

int Editor::duplicatePage(int pageId)
{
    int made = 0;
    apply(QStringLiteral("Duplicate Page"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<Page> &list = d.activeList();
        const int i = pageIndexById(list, pageId);
        if (i < 0)
            return;
        Page copy = list.at(i);
        copy.id = d.takeId();
        copy.name = tr("%1 copy").arg(copy.name);
        QHash<int, int> map;
        for (Layer &l : copy.layers) {
            l.id = d.takeId();
            for (Node &n : l.children)
                reassignIds(&n, &d, &map);
        }
        // The whole page's ids first, then the links: a chain or a shape-text
        // container that was on the page is on the copy of the page.
        for (Layer &l : copy.layers) {
            for (Node &n : l.children)
                relinkTextRefs(&n, map);
        }
        for (Guide &g : copy.guides)
            g.id = d.takeId();
        list.insert(i + 1, copy);
        d.activePage = i + 1;
        sel.clear();
        made = copy.id;
    });
    return made;
}

void Editor::deletePage(int pageId)
{
    apply(QStringLiteral("Delete Page"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<Page> &list = d.activeList();
        if (list.size() < 2) // a document always has a page
            return;
        const int i = pageIndexById(list, pageId);
        if (i < 0)
            return;
        list.removeAt(i);
        d.activePage = qBound(0, i >= list.size() ? list.size() - 1 : i, list.size() - 1);
        sel.clear();
    });
}

int Editor::insertPages(int atIndex, int count, int copyFrom)
{
    const int want = qBound(1, count, 100);
    int made = 0;
    apply(tr("Insert Pages"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<Page> &list = d.activeList();
        const int at = qBound(0, atIndex, list.size());
        // Taken by value before the first insert: `list` reallocates, and a
        // pointer into it would dangle on the second page of a nine-page run.
        const bool copying = copyFrom >= 0 && copyFrom < list.size();
        const Page from = copying ? list.at(copyFrom) : Page();
        // The page a new one goes *beside* is where its size, margins and
        // master come from — the same rule addPage() follows from the active
        // page, and the reason an A3 drawing does not get an A4 page inserted
        // into the middle of it.
        const Page &beside = list.at(qBound(0, at > 0 ? at - 1 : 0, list.size() - 1));

        for (int i = 0; i < want; ++i) {
            Page p;
            p.id = d.takeId();
            p.width = beside.width;
            p.height = beside.height;
            p.margins = beside.margins;
            p.master = beside.master;
            p.duration = beside.duration;
            p.name = tr("Page %1").arg(at + i + 1);
            if (copying) {
                // Every node and layer id reassigned and the text chains
                // relinked across the copy, which is duplicatePage's own
                // machinery: two pages holding objects with the same ids is a
                // document nothing here can reason about.
                p.layers = from.layers;
                QHash<int, int> map;
                for (Layer &l : p.layers) {
                    l.id = d.takeId();
                    for (Node &n : l.children)
                        reassignIds(&n, &d, &map);
                }
                for (Layer &l : p.layers) {
                    for (Node &n : l.children)
                        relinkTextRefs(&n, map);
                }
            } else {
                Layer l;
                l.id = d.takeId();
                l.name = QStringLiteral("Layer 1");
                p.layers.push_back(l);
            }
            list.insert(at + i, p);
            ++made;
        }
        if (made) {
            // The first of the new pages, which is the one a person expects to
            // be looking at: inserting nine pages and landing on the ninth
            // would hide the eight before it.
            d.activePage = qBound(0, at, list.size() - 1);
            sel.clear();
        }
    });
    return made;
}

int Editor::deletePages(int fromIndex, int count)
{
    int made = 0;
    apply(tr("Delete Pages"), QString(), [&](Document &d, QVector<int> &sel) {
        QVector<Page> &list = d.activeList();
        const int from = qBound(0, fromIndex, qMax(0, list.size() - 1));
        // A drawing keeps at least one page — the rule deletePage holds, here
        // as a *budget* rather than a refusal, so asking for ten out of four
        // takes three. The dialog's readout says that before you press OK.
        const int going = qBound(0, qMin(count, list.size() - from), list.size() - 1);
        for (int i = 0; i < going; ++i)
            list.removeAt(from);
        made = going;
        if (made) {
            d.activePage = qBound(0, from >= list.size() ? list.size() - 1 : from,
                                  list.size() - 1);
            sel.clear();
        }
    });
    return made;
}

void Editor::movePage(int pageId, int delta)
{
    if (delta == 0)
        return;
    apply(QStringLiteral("Move Page"), QString(), [&](Document &d, QVector<int> &) {
        QVector<Page> &list = d.activeList();
        const int i = pageIndexById(list, pageId);
        if (i < 0)
            return;
        const int to = qBound(0, i + delta, list.size() - 1);
        if (to == i)
            return;
        list.move(i, to);
        if (d.activePage == i)
            d.activePage = to;
    });
}

void Editor::renamePage(int pageId, const QString &name)
{
    if (name.trimmed().isEmpty())
        return;
    apply(QStringLiteral("Rename Page"), QString(), [&](Document &d, QVector<int> &) {
        QVector<Page> &list = d.activeList();
        const int i = pageIndexById(list, pageId);
        if (i >= 0)
            list[i].name = name;
    });
}

void Editor::setActivePage(int index)
{
    const QVector<Page> &list = m_state.doc.activeList();
    if (index < 0 || index >= list.size() || index == m_state.doc.activePage)
        return;
    m_state.doc.activePage = index;
    touch();
    const bool had = !m_state.selection.isEmpty();
    m_state.selection.clear();
    m_groupContext.clear();
    Q_EMIT changed();
    if (had)
        Q_EMIT selectionChanged();
}

int Editor::addMaster()
{
    int made = 0;
    apply(QStringLiteral("Add Master Page"), QString(), [&](Document &d, QVector<int> &) {
        const Page *from = d.pages.isEmpty() ? nullptr : &d.pages.first();
        Page p;
        p.id = d.takeId();
        if (from) {
            p.width = from->width;
            p.height = from->height;
            p.margins = from->margins;
        }
        p.name = QStringLiteral("Master %1").arg(d.masters.size() + 1);
        Layer l;
        l.id = d.takeId();
        l.name = QStringLiteral("Layer 1");
        p.layers.push_back(l);
        d.masters.push_back(p);
        made = p.id;
    });
    return made;
}

void Editor::deleteMaster(int masterId)
{
    apply(QStringLiteral("Delete Master Page"), QString(), [&](Document &d, QVector<int> &sel) {
        const int i = pageIndexById(d.masters, masterId);
        if (i < 0)
            return;
        d.masters.removeAt(i);
        // Every page that pointed at it loses the assignment rather than
        // keeping a dangling id that would silently paint nothing.
        for (Page &p : d.pages) {
            if (p.master == masterId)
                p.master = 0;
        }
        if (d.editingMaster) {
            d.editingMaster = false;
            d.activePage = 0;
            sel.clear();
        }
    });
}

void Editor::assignMaster(int masterId)
{
    apply(QStringLiteral("Assign Master"), QString(), [&](Document &d, QVector<int> &) {
        if (d.editingMaster) // a master has no master
            return;
        Page *p = d.page();
        if (!p)
            return;
        if (masterId != 0 && !d.masterById(masterId))
            return;
        p->master = masterId;
    });
}

// ------------------------------------------------------------ animation (§I) ---

void Editor::setMode(Mode m)
{
    if (m_state.doc.mode == m)
        return;
    apply(QStringLiteral("Change Mode"), QString(), [m](Document &d, QVector<int> &) {
        d.mode = m;
        // Entering Presentation mode with no slides gets one framing the page,
        // because a mode whose only panel is empty looks broken rather than new.
        if (m == Mode::Presentation && d.slides.isEmpty()) {
            Slide s;
            s.id = d.takeId();
            s.name = QStringLiteral("Slide 1");
            s.page = d.pages.isEmpty() ? 0 : d.pages.first().id;
            s.camera = Anim::defaultCamera(d);
            s.transition = QStringLiteral("Cut"); // nothing to pan from
            d.slides.push_back(s);
        }
    });
}

int Editor::addFrame()
{
    int made = 0;
    apply(QStringLiteral("Add Frame"), QString(), [&](Document &d, QVector<int> &) {
        made = insertPageAfterActive(d, QStringLiteral("Frame %1").arg(d.pages.size() + 1),
                                     d.anim.defaultDuration);
    });
    return made;
}

int Editor::cloneFrame()
{
    const Page *here = m_state.doc.page();
    return here ? duplicatePage(here->id) : 0;
}

void Editor::deleteFrame()
{
    if (const Page *here = m_state.doc.page())
        deletePage(here->id);
}

void Editor::setFrameDuration(int pageId, int ms)
{
    const int clamped = qBound(10, ms, 60000);
    apply(QStringLiteral("Frame Duration"), QStringLiteral("frame-duration-%1").arg(pageId),
          [pageId, clamped](Document &d, QVector<int> &) {
              for (Page &p : d.pages) {
                  if (p.id == pageId)
                      p.duration = clamped;
              }
          });
}

void Editor::setAnim(const Doc::AnimSettings &a)
{
    if (m_state.doc.anim == a)
        return;
    m_state.doc.anim = a;
    touch();
    Q_EMIT changed();
}

int Editor::runObjects(bool forward)
{
    int copied = 0;
    const int from = m_state.doc.activePage;
    const int to = from + (forward ? 1 : -1);
    if (to < 0 || to >= m_state.doc.pages.size())
        return 0;

    apply(forward ? QStringLiteral("Run Forward") : QStringLiteral("Run Backward"), QString(),
          [&](Document &d, QVector<int> &) {
              const Page source = d.pages.at(from);
              Page &target = d.pages[to];
              QSet<int> present;
              for (const Layer &l : target.layers) {
                  for (const Node &n : l.children)
                      present.insert(n.id);
              }
              for (int li = 0; li < source.layers.size(); ++li) {
                  const Layer &sl = source.layers.at(li);
                  // Match the layer by name, not by index: a keyframe can have
                  // had a layer inserted without the run going to the wrong one.
                  Layer *tl = nullptr;
                  for (Layer &candidate : target.layers) {
                      if (candidate.name == sl.name)
                          tl = &candidate;
                  }
                  if (!tl) {
                      Layer made;
                      made.id = d.takeId();
                      made.name = sl.name;
                      target.layers.push_back(made);
                      tl = &target.layers.last();
                  }
                  for (const Node &n : sl.children) {
                      if (present.contains(n.id))
                          continue;
                      // The id is deliberately kept: that is what makes this
                      // the same object to tween against (FORMATS §21.3).
                      tl->children.push_back(n);
                      ++copied;
                  }
              }
          });
    return copied;
}

void Editor::setSelectionTween(bool on)
{
    mutateSelectedTop(on ? QStringLiteral("Tween On") : QStringLiteral("Tween Off"), QString(),
                      [on](Node &n) { n.tween = on; });
}

bool Editor::selectionTweens() const
{
    const Node *n = firstSelected();
    return n ? n->tween : true;
}

void Editor::setSelectionEasing(const QString &attribute, const Doc::Easing &e)
{
    mutateSelectedTop(QStringLiteral("Easing"), QString(), [&attribute, e](Node &n) {
        if (e.preset.compare(QStringLiteral("Linear"), Qt::CaseInsensitive) == 0)
            n.easing.remove(attribute); // linear is the absence of an entry
        else
            n.easing.insert(attribute, e);
    });
}

Doc::Easing Editor::selectionEasing(const QString &attribute) const
{
    const Node *n = firstSelected();
    if (!n)
        return Doc::Easing();
    return n->easing.value(attribute, Doc::Easing());
}

int Editor::keySelection(int ms)
{
    const Page *page = m_state.doc.page();
    if (!page)
        return 0;
    // 0 is the keyframe and the end of the segment is the next keyframe. A key
    // at either is the keyframe disagreeing with itself, so it is refused here
    // rather than silently clamped onto a pose that already exists.
    const int span = qBound(10, page->duration, 60000);
    if (ms <= 0 || ms >= span)
        return 0;

    int keyed = 0;
    mutateSelectedTop(QStringLiteral("Key Object"), QString(), [ms, &keyed](Node &n) {
        for (int i = 0; i < n.keys.size(); ++i) {
            if (n.keys.at(i).ms != ms)
                continue;
            n.keys[i] = n.keyAt(ms);
            ++keyed;
            return;
        }
        n.keys.push_back(n.keyAt(ms));
        std::sort(n.keys.begin(), n.keys.end(),
                  [](const Doc::ObjectKey &a, const Doc::ObjectKey &b) { return a.ms < b.ms; });
        ++keyed;
    });
    return keyed;
}

int Editor::unkeySelection(int ms)
{
    int gone = 0;
    mutateSelectedTop(QStringLiteral("Remove Key"), QString(), [ms, &gone](Node &n) {
        if (ms < 0) {
            gone += n.keys.size();
            n.keys.clear();
            return;
        }
        for (int i = n.keys.size() - 1; i >= 0; --i) {
            if (n.keys.at(i).ms == ms) {
                n.keys.remove(i);
                ++gone;
            }
        }
    });
    return gone;
}

QVector<int> Editor::selectionKeyTimes() const
{
    QVector<int> out;
    const Node *n = firstSelected();
    if (!n)
        return out;
    for (const Doc::ObjectKey &k : n->keys)
        out.push_back(k.ms);
    std::sort(out.begin(), out.end());
    return out;
}

QVector<Doc::Action> Editor::selectionActions() const
{
    const Node *n = firstSelected();
    return n ? n->actions : QVector<Doc::Action>();
}

void Editor::addAction(const Doc::Action &a)
{
    mutateSelectedTop(QStringLiteral("Add Action"), QString(),
                      [a](Node &n) { n.actions.push_back(a); });
}

void Editor::removeAction(int index)
{
    mutateSelectedTop(QStringLiteral("Delete Action"), QString(), [index](Node &n) {
        if (index >= 0 && index < n.actions.size())
            n.actions.removeAt(index);
    });
}

// ------------------------------------------------------------------ slides ---

namespace {

int slideIndexById(const QVector<Slide> &list, int id)
{
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).id == id)
            return i;
    }
    return -1;
}

} // namespace

int Editor::addSlide(const QRectF &camera)
{
    int made = 0;
    apply(QStringLiteral("Insert Slide"), QString(), [&](Document &d, QVector<int> &) {
        Slide s;
        s.id = d.takeId();
        s.name = QStringLiteral("Slide %1").arg(d.slides.size() + 1);
        s.page = d.page() ? d.page()->id : 0;
        s.camera = camera.isEmpty() ? Anim::defaultCamera(d)
                                    : Anim::snapToRatio(camera, d.slideRatio);
        if (!d.slides.isEmpty()) {
            // A new slide inherits the one before it, which is what a
            // presentation being built up a slide at a time wants.
            const Slide &prev = d.slides.last();
            s.transition = prev.transition;
            s.transitionMs = prev.transitionMs;
            s.holdMs = prev.holdMs;
            s.reveal = prev.reveal;
        }
        const int at = qBound(0, d.activeSlide + 1, d.slides.size());
        d.slides.insert(at, s);
        d.activeSlide = at;
        made = s.id;
    });
    return made;
}

void Editor::deleteSlide(int slideId)
{
    apply(QStringLiteral("Delete Slide"), QString(), [slideId](Document &d, QVector<int> &) {
        const int i = slideIndexById(d.slides, slideId);
        if (i < 0)
            return;
        d.slides.removeAt(i);
        d.activeSlide = qBound(0, i >= d.slides.size() ? d.slides.size() - 1 : i,
                               qMax(0, d.slides.size() - 1));
    });
}

void Editor::moveSlide(int slideId, int delta)
{
    if (delta == 0)
        return;
    apply(QStringLiteral("Move Slide"), QString(), [slideId, delta](Document &d, QVector<int> &) {
        const int i = slideIndexById(d.slides, slideId);
        if (i < 0)
            return;
        const int to = qBound(0, i + delta, d.slides.size() - 1);
        if (to == i)
            return;
        d.slides.move(i, to);
        if (d.activeSlide == i)
            d.activeSlide = to;
    });
}

void Editor::setActiveSlide(int index)
{
    if (index < 0 || index >= m_state.doc.slides.size() || index == m_state.doc.activeSlide)
        return;
    // Not touch()ed: activeSlide is not written to the file either.
    m_state.doc.activeSlide = index;
    Q_EMIT changed();
}

void Editor::mutateSlide(int slideId, const QString &what,
                         const std::function<void(Slide &)> &fn)
{
    apply(what, QString(), [slideId, &fn](Document &d, QVector<int> &) {
        const int i = slideIndexById(d.slides, slideId);
        if (i < 0)
            return;
        fn(d.slides[i]);
        d.slides[i].camera = Anim::snapToRatio(d.slides[i].camera, d.slideRatio);
    });
}

const Slide *Editor::activeSlide() const
{
    const Document &d = m_state.doc;
    if (d.slides.isEmpty())
        return nullptr;
    return &d.slides.at(qBound(0, d.activeSlide, d.slides.size() - 1));
}

void Editor::setSlideRatio(const QString &ratio)
{
    if (m_state.doc.slideRatio == ratio)
        return;
    apply(QStringLiteral("Slide Ratio"), QString(), [ratio](Document &d, QVector<int> &) {
        d.slideRatio = ratio;
        // Every camera follows the ratio, or the strip's thumbnails and the
        // export would disagree about the shape of a slide.
        for (Slide &s : d.slides)
            s.camera = Anim::snapToRatio(s.camera, ratio);
    });
}

void Editor::setEditingMaster(bool on)
{
    if (m_state.doc.editingMaster == on)
        return;
    if (on && m_state.doc.masters.isEmpty())
        return;
    m_state.doc.editingMaster = on;
    // editingMaster itself is not written to the file, but activePage is, so
    // this only dirties the document when it actually moves the page.
    if (m_state.doc.activePage != 0) {
        m_state.doc.activePage = 0;
        touch();
    }
    const bool had = !m_state.selection.isEmpty();
    m_state.selection.clear();
    m_groupContext.clear();
    Q_EMIT changed();
    if (had)
        Q_EMIT selectionChanged();
}

// --------------------------------------------------------- group context ---

bool Editor::enterGroup()
{
    if (m_state.selection.size() != 1)
        return false;
    const int id = m_state.selection.first();
    const Node *n = find(m_state.doc, id);
    if (!n || n->type != NodeType::Group || n->children.isEmpty())
        return false;
    m_groupContext.push_back(id);
    // Selecting the first member is what makes the context visible: something
    // inside the group is now selected, which could not have happened before.
    setSelection({n->children.first().id});
    return true;
}

bool Editor::leaveGroup()
{
    if (m_groupContext.isEmpty())
        return false;
    const int id = m_groupContext.takeLast();
    if (find(m_state.doc, id))
        setSelection({id});
    else
        clearSelection();
    return true;
}

// ------------------------------------------------------------- page, view ---

int Editor::addGuide(bool vertical, qreal at)
{
    int made = 0;
    apply(QStringLiteral("Add Guide"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        Guide g;
        g.id = d.takeId();
        g.vertical = vertical;
        g.at = at;
        p->guides.push_back(g);
        made = g.id;
    });
    // The lambda runs on apply()'s copy, and restore() then installs that copy
    // whole — so the id it took is the id the document now carries, and
    // reading it out here is not reading from a document that was thrown away.
    return made;
}

void Editor::moveGuide(int id, qreal at)
{
    apply(QStringLiteral("Move Guide"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        for (Guide &g : p->guides) {
            if (g.id == id) {
                g.at = at;
                return;
            }
        }
    });
}

void Editor::setGuides(const QVector<Guide> &guides)
{
    apply(QStringLiteral("Guides"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        p->guides = guides;
        for (Guide &g : p->guides) {
            if (g.id == 0)
                g.id = d.takeId();
        }
    });
}

bool Editor::clearGuides()
{
    const Page *p = m_state.doc.page();
    if (!p || p->guides.isEmpty())
        return false;
    apply(QStringLiteral("Clear Guides"), QString(), [](Document &d, QVector<int> &) {
        if (Page *page = d.page())
            page->guides.clear();
    });
    return true;
}

void Editor::removeGuide(int id)
{
    apply(QStringLiteral("Delete Guide"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        for (int i = 0; i < p->guides.size(); ++i) {
            if (p->guides.at(i).id == id) {
                p->guides.removeAt(i);
                return;
            }
        }
    });
}

void Editor::setOverlay(OverlayKind kind, const QRectF &rect)
{
    apply(kind == OverlayKind::Export ? QStringLiteral("Export Overlay")
                                      : QStringLiteral("Print Overlay"),
          QString(), [&](Document &d, QVector<int> &) {
              Overlay &ov = kind == OverlayKind::Export ? d.exportOverlay : d.printOverlay;
              ov.rect = rect.normalized();
          });
}

void Editor::setOverlayVisible(OverlayKind kind, bool on)
{
    Overlay &ov = kind == OverlayKind::Export ? m_state.doc.exportOverlay
                                              : m_state.doc.printOverlay;
    if (ov.visible == on)
        return;
    ov.visible = on;
    touch();
    Q_EMIT changed();
}

void Editor::setOverlayName(OverlayKind kind, const QString &name)
{
    // Merged under one key: a name is typed, and an undo stack with one entry
    // per letter is a stack you cannot get out of (§24.2). The *rect*'s row of
    // §24.1 and not `visible`'s, because this is content somebody wrote rather
    // than an aid they switched on.
    apply(kind == OverlayKind::Export ? QStringLiteral("Export Name")
                                      : QStringLiteral("Print Overlay Name"),
          kind == OverlayKind::Export ? QStringLiteral("overlay-name-export")
                                      : QStringLiteral("overlay-name-print"),
          [&](Document &d, QVector<int> &) {
              Overlay &ov = kind == OverlayKind::Export ? d.exportOverlay : d.printOverlay;
              ov.name = name.trimmed();
          });
}

bool Editor::addBitmapFill(const QString &name, const QImage &pixels)
{
    if (name.isEmpty() || pixels.isNull())
        return false;
    Doc::Bitmap def;
    def.name = name;
    def.category = QStringLiteral("Document");
    def.pixelSize = pixels.size();
    def.dpi = 96;
    apply(tr("Make Bitmap Fill"), QString(), [&](Document &d, QVector<int> &) {
        // Content-addressed, exactly as a bitmap fill applied to an object is
        // (§16.2): making the same fill from the same region twice stores one
        // asset, and the second entry replaces the first by name below.
        def.asset = Raster::storeImage(&d, pixels);
        for (int i = 0; i < d.bitmaps.size(); ++i) {
            if (d.bitmaps.at(i).name == def.name) {
                d.bitmaps[i] = def;
                return;
            }
        }
        d.bitmaps.push_back(def);
    });
    return true;
}

void Editor::addBitmap(const Doc::Bitmap &def)
{
    if (def.name.isEmpty() || def.asset.isEmpty())
        return;
    apply(tr("Add Bitmap Fill"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.bitmaps.size(); ++i) {
            if (d.bitmaps.at(i).name == def.name) {
                d.bitmaps[i] = def;
                return;
            }
        }
        d.bitmaps.push_back(def);
    });
}

void Editor::deleteBitmap(const QString &name)
{
    apply(tr("Delete Bitmap Fill"), QString(), [&](Document &d, QVector<int> &) {
        for (int i = 0; i < d.bitmaps.size(); ++i) {
            if (d.bitmaps.at(i).name == name) {
                d.bitmaps.remove(i);
                return;
            }
        }
    });
}

bool Editor::addPatternFromRegion(const QString &name, const QRectF &region)
{
    const QRectF box = region.normalized();
    if (name.isEmpty() || box.width() <= 0 || box.height() <= 0)
        return false;
    QVector<Node> chosen;
    for (int id : selectableIds()) {
        // Touching is enough, and `hitTestRect`'s containment is not what this
        // wants: an object the region cuts through is part of what is inside
        // it, which is the whole point of aiming a window at a drawing.
        if (!worldBounds(m_state.doc, id).intersects(box))
            continue;
        if (const Node *n = find(m_state.doc, id)) {
            // World space, as `addPatternFromSelection` takes it and for the
            // same reason: the tile has to look like what the region looked.
            Node copy = *n;
            copy.t = worldTransform(m_state.doc, id);
            chosen.push_back(copy);
        }
    }
    if (chosen.isEmpty())
        return false;
    const Doc::Pattern def = Patterns::fromNodes(chosen, name, box);
    if (def.name != name || def.elements.isEmpty())
        return false;
    addPattern(def);
    return true;
}

void Editor::setGridVisible(bool on)
{
    if (m_state.doc.grid.visible == on)
        return;
    m_state.doc.grid.visible = on;
    touch();
    Q_EMIT changed();
}

void Editor::setGuidesVisible(bool on)
{
    if (m_state.doc.guidesVisible == on)
        return;
    m_state.doc.guidesVisible = on;
    touch();
    Q_EMIT changed();
}

void Editor::setSnap(const Snap &s)
{
    if (m_state.doc.snap == s)
        return;
    m_state.doc.snap = s;
    touch();
    Q_EMIT changed();
}

void Editor::setGrid(const Grid &g)
{
    // One entry for a dialog's worth of fields, like setGuides — and an entry
    // at all, unlike setGridVisible beside it, because this is not the aid: the
    // spacing and the divisions are the measurement the drawing is laid out
    // against and the step `Snapping::collect` moves by, so changing them moves
    // the next thing you drag (FORMATS §24.1).
    apply(QStringLiteral("Grid Spacing"), QString(),
          [&](Document &d, QVector<int> &) { d.grid = g; });
}

void Editor::setUnits(Geom::Unit u)
{
    if (m_state.doc.units == u)
        return;
    m_state.doc.units = u;
    touch();
    Q_EMIT changed();
}

void Editor::setDrawingScale(const Doc::DrawingScale &s)
{
    if (m_state.doc.drawingScale == s)
        return;
    m_state.doc.drawingScale = s;
    touch();
    Q_EMIT changed();
}

void Editor::setPageSize(qreal w, qreal h)
{
    apply(QStringLiteral("Page Size"), QString(), [&](Document &d, QVector<int> &) {
        if (Page *p = d.page()) {
            p->width = w;
            p->height = h;
        }
    });
}
