#include "Editor.h"

#include <QUndoCommand>

#include <algorithm>
#include <functional>

using namespace Doc;

namespace {

/** Where a node's own index sits in its parent's child list. */
QVector<Node> *parentList(Document &d, int id, int *indexOut)
{
    const NodeRef r = locate(d, id);
    if (!r.isValid())
        return nullptr;
    QVector<Node> *level = &d.pages[r.page].layers[r.layer].children;
    for (int i = 0; i < r.path.size() - 1; ++i)
        level = &(*level)[r.path.at(i)].children;
    *indexOut = r.path.last();
    return level;
}

bool sameParent(const NodeRef &a, const NodeRef &b)
{
    return a.page == b.page && a.layer == b.layer
            && a.path.mid(0, a.path.size() - 1) == b.path.mid(0, b.path.size() - 1);
}

/** The same list, resolved from a reference taken earlier. Removing nodes can
 *  move the elements a `QVector<Node> *` pointed at, so an operation that
 *  deletes its operands and then inserts a result re-resolves in between. */
QVector<Node> *parentListAt(Document &d, const NodeRef &r)
{
    if (!r.isValid() || r.page >= d.pages.size())
        return nullptr;
    Page &page = d.pages[r.page];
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

void reassignIds(Node *n, Document *d)
{
    n->id = d->takeId();
    for (Node &c : n->children)
        reassignIds(&c, d);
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
    m_undo.setUndoLimit(200); // bounds what snapshot undo can cost (FORMATS §10)
    m_state.doc = Document::blank();
}

void Editor::reset(const Document &d, const QString &path)
{
    m_state.doc = d;
    m_state.selection.clear();
    m_baseline.clear();
    m_path = path;
    m_undo.clear(); // clears the history *and* the dirty flag (FORMATS §3)
    Q_EMIT changed();
    Q_EMIT selectionChanged();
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
    State before = m_state;
    fn(m_state.doc, m_state.selection);
    if (m_state.doc == before.doc && m_state.selection == before.selection)
        return; // a no-op edit should not land an undo entry
    State after = m_state;
    m_undo.push(new SnapshotCommand(this, std::move(before), std::move(after), what, mergeKey));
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

void Editor::selectAll()
{
    QVector<int> ids;
    const Page *p = m_state.doc.page();
    if (p) {
        for (const Layer &l : p->layers) {
            if (!l.visible || l.locked)
                continue;
            for (const Node &n : l.children)
                ids.push_back(n.id);
        }
    }
    setSelection(ids);
}

void Editor::clearSelection()
{
    setSelection({});
}

// -------------------------------------------------------------- mutations ---

int Editor::addNode(const Node &n, const QString &what)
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
        sel = {copy.id};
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
        for (int id : ids) {
            const Node *src = find(d, id);
            int idx = -1;
            QVector<Node> *list = parentList(d, id, &idx);
            if (!src || !list)
                continue;
            Node copy = *src;
            reassignIds(&copy, &d);
            copy.t = Geom::mul(Geom::translate(10, 10), copy.t);
            list->push_back(copy);
            made.push_back(copy.id);
        }
        sel = made;
    });
}

void Editor::beginGesture(const QString &what)
{
    m_baseline.clear();
    for (int id : m_state.selection) {
        if (const Node *n = find(m_state.doc, id))
            m_baseline.insert(id, n->t);
    }
    m_gestureName = what;
    m_gestureKey = QStringLiteral("gesture-%1").arg(++m_gestureSeq);
}

void Editor::transformSelection(const QTransform &world)
{
    if (m_baseline.isEmpty())
        return;
    const QHash<int, QTransform> baseline = m_baseline;
    apply(m_gestureName, m_gestureKey, [&](Document &d, QVector<int> &) {
        for (auto it = baseline.cbegin(); it != baseline.cend(); ++it) {
            Node *n = find(d, it.key());
            if (!n || n->locked)
                continue;
            // A node's transform is local to its parent, so a world-space edit
            // has to be conjugated by the parent chain: local' = P⁻¹·M·P·local.
            const QTransform p = parentTransform(d, it.key());
            n->t = Geom::mul(p.inverted(), Geom::mul(world, Geom::mul(p, it.value())));
        }
    });
}

void Editor::endGesture()
{
    m_baseline.clear();
    m_gestureKey.clear();
}

void Editor::nudgeSelection(const QTransform &world, const QString &what)
{
    beginGesture(what);
    m_gestureKey.clear(); // a one-shot edit should not merge with the next one
    transformSelection(world);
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
                    acc = acc.subtracted(p).united(p.subtracted(acc));
                    break;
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

void Editor::clearTransparency()
{
    styleSelection(QStringLiteral("Remove transparency"), QString(), [](Node &n) {
        n.fill.alpha = 1.0;
        for (Doc::Stop &s : n.fill.stops)
            s.alpha = 1.0;
    });
}

const Node *Editor::firstSelected() const
{
    if (m_state.selection.isEmpty())
        return nullptr;
    return find(m_state.doc, m_state.selection.first());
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

void Editor::alignSelection(Align a)
{
    if (m_state.selection.size() < 2)
        return;
    const QVector<int> ids = m_state.selection;
    const char *names[] = {"Align Left",   "Align Centres", "Align Right",
                           "Align Top",    "Align Middles", "Align Bottom"};
    apply(QLatin1String(names[int(a)]), QString(), [&](Document &d, QVector<int> &) {
        const QRectF box = worldBounds(d, ids);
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

void Editor::distributeSelection(bool horizontal)
{
    if (m_state.selection.size() < 3)
        return;
    const QVector<int> ids = m_state.selection;
    apply(horizontal ? QStringLiteral("Distribute Horizontally")
                     : QStringLiteral("Distribute Vertically"),
          QString(), [&](Document &d, QVector<int> &) {
              QVector<QPair<qreal, int>> order;
              for (int id : ids) {
                  const QRectF b = worldBounds(d, id);
                  if (!b.isNull())
                      order.push_back({horizontal ? b.center().x() : b.center().y(), id});
              }
              if (order.size() < 3)
                  return;
              std::sort(order.begin(), order.end(),
                        [](const auto &a, const auto &b) { return a.first < b.first; });

              const qreal first = order.first().first;
              const qreal last = order.last().first;
              const qreal step = (last - first) / (order.size() - 1);
              for (int i = 1; i < order.size() - 1; ++i) {
                  const int id = order.at(i).second;
                  const qreal want = first + step * i;
                  const qreal delta = want - order.at(i).first;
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
        for (const Node &n : clip) {
            Node copy = n;
            reassignIds(&copy, &d);
            copy.t = Geom::mul(Geom::translate(10, 10), copy.t);
            l->children.push_back(copy);
            made.push_back(copy.id);
        }
        sel = made;
    });
}

// ------------------------------------------------------------- page, view ---

void Editor::addGuide(bool vertical, qreal at)
{
    apply(QStringLiteral("Add Guide"), QString(), [&](Document &d, QVector<int> &) {
        Page *p = d.page();
        if (!p)
            return;
        Guide g;
        g.id = d.takeId();
        g.vertical = vertical;
        g.at = at;
        p->guides.push_back(g);
    });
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

void Editor::setGridVisible(bool on)
{
    if (m_state.doc.grid.visible == on)
        return;
    m_state.doc.grid.visible = on;
    Q_EMIT changed();
}

void Editor::setGuidesVisible(bool on)
{
    if (m_state.doc.guidesVisible == on)
        return;
    m_state.doc.guidesVisible = on;
    Q_EMIT changed();
}

void Editor::setSnap(const Snap &s)
{
    m_state.doc.snap = s;
    Q_EMIT changed();
}

void Editor::setUnits(Geom::Unit u)
{
    if (m_state.doc.units == u)
        return;
    m_state.doc.units = u;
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
