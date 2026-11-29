/** Every document mutation in the application is one of these functions.
 *
 * Nothing else is allowed to touch `DocStore.state`: panels, tools, menus and
 * the file importers all come through here, which is what makes undo total
 * rather than best-effort.
 */
import type { Mat, Unit } from "@jai/geom";
import { IDENTITY, matInvert, matMul, matTranslate } from "@jai/geom";
import { selectionBounds } from "./bounds.js";
import { makeId, newGroup } from "./create.js";
import type { Draft } from "./store.js";
import type { DocStore } from "./store.js";
import { activePage, findPath, flattenPage, nodeAt } from "./query.js";
import type {
  Doc,
  EditorState,
  Guide,
  Layer,
  NodeId,
  Paint,
  SceneNode,
  Stroke,
} from "./types.js";
import { hasFill, hasStroke, isGroup } from "./types.js";

type D = Draft<EditorState>;
type DNode = Draft<SceneNode>;

/** Take the next id, bumping the document's counter. */
const takeId = (doc: Draft<Doc>, prefix: string): string => {
  const id = makeId(prefix, doc.nextId);
  doc.nextId += 1;
  return id;
};

const draftLayer = (d: D, page: number, layer: number): Draft<Layer> | null =>
  d.doc.pages[page]?.layers[layer] ?? null;

/** Walk a found path inside a draft and hand back the mutable node. */
const draftNode = (d: D, id: NodeId): DNode | null => {
  const path = findPath(d.doc, id);
  if (path === null) return null;
  const layer = draftLayer(d, path.page, path.layer);
  if (layer === null) return null;
  let list: DNode[] = layer.children;
  let node: DNode | undefined;
  for (const i of path.indices) {
    node = list[i];
    if (node === undefined) return null;
    list = node.type === "group" ? node.children : [];
  }
  return node ?? null;
};

/** Apply `fn` to each selected node that is editable. */
const forEachSelected = (d: D, fn: (n: DNode) => void): void => {
  for (const id of d.selection) {
    const n = draftNode(d, id);
    if (n !== null && !n.locked) fn(n);
  }
};

/* ------------------------------------------------------------ structure --- */

/** Create a node on the active layer. The id is allocated inside the commit,
 * so undo hands it back and a reloaded document never reissues it.
 *
 * Returns the new id, or `null` if the active layer refused the insert.
 * `mergeKey` lets a draw gesture put creation and the drag that sizes it into
 * a single undo step.
 */
export const createNode = (
  store: DocStore,
  prefix: string,
  build: (id: NodeId) => SceneNode,
  label = "Add object",
  mergeKey?: string,
): NodeId | null => {
  let created: NodeId | null = null;
  store.commit(
    label,
    (d) => {
      const page = d.doc.pages[d.doc.activePage];
      const layer = page?.layers[page.activeLayer];
      if (layer === undefined || layer.locked) return;
      const id = takeId(d.doc, prefix);
      layer.children.push(build(id) as DNode);
      created = id;
      d.selection = [id];
    },
    mergeKey === undefined ? {} : { mergeKey },
  );
  return created;
};

/** Insert an already-built node, e.g. one produced by the SVG importer. */
export const insertNode = (
  store: DocStore,
  node: SceneNode,
  label = "Add object",
  opts: { select?: boolean } = {},
): void => {
  store.commit(label, (d) => {
    const page = d.doc.pages[d.doc.activePage];
    const layer = page?.layers[page.activeLayer];
    if (layer === undefined || layer.locked) return;
    layer.children.push(node as DNode);
    if (opts.select !== false) d.selection = [node.id];
  });
};

export const deleteSelection = (store: DocStore): void => {
  store.commit("Delete", (d) => {
    const doomed = new Set(d.selection);
    if (doomed.size === 0) return;
    const prune = (list: DNode[]): void => {
      for (let i = list.length - 1; i >= 0; i -= 1) {
        const n = list[i] as DNode;
        if (doomed.has(n.id) && !n.locked) list.splice(i, 1);
        else if (n.type === "group") prune(n.children);
      }
    };
    for (const page of d.doc.pages) for (const layer of page.layers) prune(layer.children);
    d.selection = [];
  });
};

export type ZOrder = "front" | "back" | "forward" | "backward";

export const reorderSelection = (store: DocStore, where: ZOrder): void => {
  const labels: Record<ZOrder, string> = {
    front: "Bring to Front",
    back: "Send to Back",
    forward: "Forward One",
    backward: "Back One",
  };
  store.commit(labels[where], (d) => {
    const chosen = new Set(d.selection);
    if (chosen.size === 0) return;
    const move = (list: DNode[]): void => {
      const picked: DNode[] = [];
      const indices: number[] = [];
      list.forEach((n, i) => {
        if (chosen.has(n.id)) {
          picked.push(n);
          indices.push(i);
        }
      });
      if (picked.length > 0) {
        for (let i = indices.length - 1; i >= 0; i -= 1) list.splice(indices[i] as number, 1);
        if (where === "front") list.push(...picked);
        else if (where === "back") list.unshift(...picked);
        else {
          const first = indices[0] as number;
          const delta = where === "forward" ? 1 : -1;
          const at = Math.max(0, Math.min(list.length, first + delta));
          list.splice(at, 0, ...picked);
        }
      }
      for (const n of list) if (n.type === "group") move(n.children);
    };
    for (const layer of d.doc.pages[d.doc.activePage]?.layers ?? []) move(layer.children);
  });
};

export const groupSelection = (store: DocStore): void => {
  store.commit("Group", (d) => {
    const chosen = new Set(d.selection);
    if (chosen.size < 2) return;
    const page = d.doc.pages[d.doc.activePage];
    const layer = page?.layers[page.activeLayer];
    if (layer === undefined) return;
    // Only group siblings at the top of a layer; nested picks are left alone.
    const members: DNode[] = [];
    for (const l of page?.layers ?? []) {
      for (let i = l.children.length - 1; i >= 0; i -= 1) {
        const n = l.children[i] as DNode;
        if (chosen.has(n.id)) {
          members.unshift(n);
          l.children.splice(i, 1);
        }
      }
    }
    if (members.length < 2) {
      layer.children.push(...members);
      return;
    }
    const id = takeId(d.doc, "g");
    const group = newGroup({ id, name: "Group", children: members });
    layer.children.push(group as DNode);
    d.selection = [id];
  });
};

export const ungroupSelection = (store: DocStore): void => {
  store.commit("Ungroup", (d) => {
    const chosen = new Set(d.selection);
    const freed: string[] = [];
    const walk = (list: DNode[]): void => {
      for (let i = list.length - 1; i >= 0; i -= 1) {
        const n = list[i] as DNode;
        if (n.type === "group" && chosen.has(n.id) && !n.locked) {
          // Fold the group's transform into each child so nothing moves.
          const kids = n.children.map((c) => {
            c.transform = matMul(n.transform, c.transform);
            freed.push(c.id);
            return c;
          });
          list.splice(i, 1, ...kids);
        } else if (n.type === "group") walk(n.children);
      }
    };
    for (const layer of d.doc.pages[d.doc.activePage]?.layers ?? []) walk(layer.children);
    if (freed.length > 0) d.selection = freed;
  });
};

/* ------------------------------------------------------------ transforms -- */

/** World transform of a node's parent chain, excluding the node itself. */
const parentWorld = (doc: Doc, id: NodeId): Mat => {
  const path = findPath(doc, id);
  if (path === null) return IDENTITY;
  const layer = doc.pages[path.page]?.layers[path.layer];
  if (layer === undefined) return IDENTITY;
  let list: readonly SceneNode[] = layer.children;
  let parent: Mat = IDENTITY;
  for (let k = 0; k < path.indices.length - 1; k += 1) {
    const n = list[path.indices[k] as number];
    if (n === undefined) break;
    parent = matMul(parent, n.transform);
    list = isGroup(n) ? n.children : [];
  }
  return parent;
};

/** Pre-multiply a world-space transform onto every selected node.
 *
 * A node's own transform is local to its parent, so a world-space nudge has to
 * be conjugated by the parent transform: `local' = P⁻¹ · M · P · local`.
 */
export const transformSelection = (
  store: DocStore,
  world: Mat,
  label: string,
  mergeKey?: string,
): void => {
  store.commit(
    label,
    (d) => {
      const doc = d.doc as unknown as Doc;
      for (const id of d.selection) {
        const node = draftNode(d, id);
        if (node === null || node.locked) continue;
        const parent = parentWorld(doc, id);
        const inv = matInvert(parent);
        if (inv === null) continue;
        const local = matMul(matMul(inv, world), parent);
        node.transform = matMul(local, node.transform);
      }
    },
    mergeKey === undefined ? {} : { mergeKey },
  );
};

/** Baseline local transforms captured at the start of a drag. */
export type TransformBaseline = ReadonlyMap<NodeId, Mat>;

/** Snapshot the selection's local transforms, to drive a drag from. */
export const captureBaseline = (store: DocStore): TransformBaseline => {
  const out = new Map<NodeId, Mat>();
  for (const id of store.selection) {
    const node = findNodeIn(store.doc, id);
    if (node !== null) out.set(id, node.transform);
  }
  return out;
};

const findNodeIn = (doc: Doc, id: NodeId): SceneNode | null => {
  const path = findPath(doc, id);
  return path === null ? null : nodeAt(doc, path);
};

/** Apply a world-space transform to the **baseline**, not to the current
 * state. A drag recomputes from its starting point every frame, so the result
 * depends only on where the pointer is now — no accumulated drift, and
 * re-entering the same pointer position gives the same answer. */
export const transformSelectionFrom = (
  store: DocStore,
  baseline: TransformBaseline,
  world: Mat,
  label: string,
  mergeKey: string,
): void => {
  store.commit(
    label,
    (d) => {
      const doc = d.doc as unknown as Doc;
      for (const [id, original] of baseline) {
        const node = draftNode(d, id);
        if (node === null || node.locked) continue;
        const parent = parentWorld(doc, id);
        const inv = matInvert(parent);
        if (inv === null) continue;
        const local = matMul(matMul(inv, world), parent);
        node.transform = matMul(local, original);
      }
    },
    { mergeKey },
  );
};

/** Replace one node's transform outright — what the Transform panel does. */
export const setNodeTransform = (
  store: DocStore,
  id: NodeId,
  transform: Mat,
  label = "Transform",
  mergeKey?: string,
): void => {
  store.commit(
    label,
    (d) => {
      const node = draftNode(d, id);
      if (node === null || node.locked) return;
      node.transform = transform;
    },
    mergeKey === undefined ? {} : { mergeKey },
  );
};

/** Resize a rect/ellipse's intrinsic extents, keeping its transform.
 * Used while drawing, where the geometry is what grows. */
export const setNodeExtents = (
  store: DocStore,
  id: NodeId,
  w: number,
  h: number,
  transform?: Mat,
  mergeKey = `extents:${id}`,
): void => {
  store.commit(
    "Resize",
    (d) => {
      const node = draftNode(d, id);
      if (node === null) return;
      if (node.type === "rect" || node.type === "ellipse") {
        node.w = Math.abs(w);
        node.h = Math.abs(h);
      }
      if (transform !== undefined) node.transform = transform;
    },
    { mergeKey },
  );
};

export const setLineEnds = (
  store: DocStore,
  id: NodeId,
  x2: number,
  y2: number,
  mergeKey = `line:${id}`,
): void => {
  store.commit(
    "Draw line",
    (d) => {
      const node = draftNode(d, id);
      if (node?.type !== "line") return;
      node.x2 = x2;
      node.y2 = y2;
    },
    { mergeKey },
  );
};

/* ----------------------------------------------------------- appearance --- */

export const setFill = (store: DocStore, paint: Paint, label = "Set fill"): void => {
  store.commit(label, (d) => {
    forEachSelected(d, (n) => {
      if (hasFill(n)) (n as Draft<{ fill: Paint }>).fill = paint;
    });
  });
};

export const setStrokePaint = (store: DocStore, paint: Paint, label = "Set line colour"): void => {
  store.commit(label, (d) => {
    forEachSelected(d, (n) => {
      if (hasStroke(n))
        (n as Draft<{ stroke: Stroke }>).stroke.paint = paint;
    });
  });
};

export const setStrokeWidth = (store: DocStore, width: number, label = "Set line weight"): void => {
  store.commit(label, (d) => {
    forEachSelected(d, (n) => {
      if (hasStroke(n))
        (n as Draft<{ stroke: Stroke }>).stroke.width = Math.max(0, width);
    });
  });
};

export const setStrokeStyle = (
  store: DocStore,
  patch: Partial<Pick<Stroke, "cap" | "join" | "dash">>,
  label = "Set line style",
): void => {
  store.commit(label, (d) => {
    forEachSelected(d, (n) => {
      if (!hasStroke(n)) return;
      const s = (n as Draft<{ stroke: Stroke }>).stroke;
      if (patch.cap !== undefined) s.cap = patch.cap;
      if (patch.join !== undefined) s.join = patch.join;
      if (patch.dash !== undefined) s.dash = [...patch.dash];
    });
  });
};

export const setOpacity = (store: DocStore, opacity: number, label = "Set transparency"): void => {
  store.commit(label, (d) => {
    forEachSelected(d, (n) => {
      n.opacity = Math.max(0, Math.min(1, opacity));
    });
  });
};

export const setCornerRadius = (store: DocStore, rx: number): void => {
  store.commit("Set corner radius", (d) => {
    forEachSelected(d, (n) => {
      if (n.type === "rect") n.rx = Math.max(0, rx);
    });
  });
};

export const renameNode = (store: DocStore, id: NodeId, name: string): void => {
  store.commit("Rename", (d) => {
    const n = draftNode(d, id);
    if (n !== null) n.name = name;
  });
};

export const setNodeFlag = (
  store: DocStore,
  id: NodeId,
  flag: "visible" | "locked",
  value: boolean,
): void => {
  store.commit(value ? `Set ${flag}` : `Clear ${flag}`, (d) => {
    const n = draftNode(d, id);
    if (n !== null) n[flag] = value;
  });
};

export type AlignHow = "left" | "centre-h" | "right" | "top" | "centre-v" | "bottom";

/** Align every selected object against `frame`, in one undo step.
 *
 * `frame` is the caller's choice of reference: the selection's own union box
 * when several objects are selected, or the page when only one is — which is
 * what the Align panel's "relative to" setting selects between.
 */
export const alignSelection = (
  store: DocStore,
  how: AlignHow,
  frame: { x: number; y: number; w: number; h: number },
): void => {
  const doc = store.doc;
  const deltas = new Map<NodeId, { dx: number; dy: number }>();
  for (const id of store.selection) {
    const b = selectionBounds(doc, [id]);
    if (b === null) continue;
    let dx = 0;
    let dy = 0;
    switch (how) {
      case "left":
        dx = frame.x - b.x;
        break;
      case "centre-h":
        dx = frame.x + frame.w / 2 - (b.x + b.w / 2);
        break;
      case "right":
        dx = frame.x + frame.w - (b.x + b.w);
        break;
      case "top":
        dy = frame.y - b.y;
        break;
      case "centre-v":
        dy = frame.y + frame.h / 2 - (b.y + b.h / 2);
        break;
      case "bottom":
        dy = frame.y + frame.h - (b.y + b.h);
        break;
    }
    if (dx !== 0 || dy !== 0) deltas.set(id, { dx, dy });
  }
  if (deltas.size === 0) return;

  store.commit(`Align ${how}`, (d) => {
    for (const [id, delta] of deltas) {
      const node = draftNode(d, id);
      if (node === null || node.locked) continue;
      // The delta is in page space; a node inside a transformed group needs it
      // conjugated the same way `transformSelection` does.
      const parent = parentWorld(d.doc, id);
      const inv = matInvert(parent);
      if (inv === null) continue;
      const local = matMul(matMul(inv, matTranslate(delta.dx, delta.dy)), parent);
      node.transform = matMul(local, node.transform);
    }
  });
};

/* ------------------------------------------------- document level settings */

export const setUnits = (store: DocStore, units: Unit): void => {
  store.commit("Set ruler units", (d) => {
    d.doc.units = units;
  });
};

export const setDrawingScale = (store: DocStore, doc: number, real: number): void => {
  store.commit("Set drawing scale", (d) => {
    d.doc.drawingScale = { doc, real };
  });
};

export const setGrid = (
  store: DocStore,
  patch: Partial<Doc["grid"]>,
  label = "Grid settings",
): void => {
  store.commit(label, (d) => {
    Object.assign(d.doc.grid, patch);
  });
};

export const setSnap = (
  store: DocStore,
  patch: Partial<Doc["snap"]>,
  label = "Snapping settings",
): void => {
  store.commit(label, (d) => {
    Object.assign(d.doc.snap, patch);
  });
};

export const setGuidesVisible = (store: DocStore, visible: boolean): void => {
  store.commit(visible ? "Show guides" : "Hide guides", (d) => {
    d.doc.guidesVisible = visible;
  });
};

export const addGuide = (store: DocStore, axis: Guide["axis"], at: number): void => {
  store.commit("Add guide", (d) => {
    const page = d.doc.pages[d.doc.activePage];
    if (page === undefined) return;
    page.guides.push({ id: takeId(d.doc, "gd"), axis, at });
  });
};

export const moveGuide = (store: DocStore, id: string, at: number): void => {
  store.commit(
    "Move guide",
    (d) => {
      const g = d.doc.pages[d.doc.activePage]?.guides.find((x) => x.id === id);
      if (g !== undefined) g.at = at;
    },
    { mergeKey: `guide:${id}` },
  );
};

export const removeGuide = (store: DocStore, id: string): void => {
  store.commit("Delete guide", (d) => {
    const page = d.doc.pages[d.doc.activePage];
    if (page === undefined) return;
    const i = page.guides.findIndex((g) => g.id === id);
    if (i >= 0) page.guides.splice(i, 1);
  });
};

export const setPageSize = (store: DocStore, width: number, height: number): void => {
  store.commit("Page setup", (d) => {
    const page = d.doc.pages[d.doc.activePage];
    if (page === undefined) return;
    page.width = width;
    page.height = height;
  });
};

export const setTitle = (store: DocStore, title: string): void => {
  store.commit("Rename document", (d) => {
    d.doc.title = title;
  });
};

export const addLayer = (store: DocStore, name?: string): void => {
  store.commit("New layer", (d) => {
    const page = d.doc.pages[d.doc.activePage];
    if (page === undefined) return;
    const id = takeId(d.doc, "l");
    page.layers.push({
      id,
      name: name ?? `Layer ${page.layers.length + 1}`,
      visible: true,
      locked: false,
      children: [],
    });
    page.activeLayer = page.layers.length - 1;
  });
};

export const setActiveLayer = (store: DocStore, index: number): void => {
  store.commit("Select layer", (d) => {
    const page = d.doc.pages[d.doc.activePage];
    if (page === undefined) return;
    page.activeLayer = Math.max(0, Math.min(page.layers.length - 1, index));
  });
};

export const setLayerFlag = (
  store: DocStore,
  index: number,
  flag: "visible" | "locked",
  value: boolean,
): void => {
  store.commit(`Layer ${flag}`, (d) => {
    const layer = d.doc.pages[d.doc.activePage]?.layers[index];
    if (layer !== undefined) layer[flag] = value;
  });
};

/* ------------------------------------------------------------- selection -- */

export const selectAll = (store: DocStore): void => {
  const page = activePage(store.doc);
  const ids: NodeId[] = [];
  for (const layer of page.layers) {
    if (!layer.visible || layer.locked) continue;
    for (const n of layer.children) if (n.visible && !n.locked) ids.push(n.id);
  }
  store.select(ids);
};

export const selectNone = (store: DocStore): void => store.select([]);

export const invertSelection = (store: DocStore): void => {
  const current = new Set(store.selection);
  const ids = flattenPage(store.doc)
    .filter((f) => !f.locked)
    .map((f) => f.node.id)
    .filter((id) => !current.has(id));
  store.select(ids);
};

/** The selected nodes, in selection order, skipping ids that no longer exist. */
export const resolveSelection = (store: DocStore): SceneNode[] => {
  const doc = store.doc;
  const out: SceneNode[] = [];
  for (const id of store.selection) {
    const path = findPath(doc, id);
    if (path === null) continue;
    const n = nodeAt(doc, path);
    if (n !== null) out.push(n);
  }
  return out;
};
