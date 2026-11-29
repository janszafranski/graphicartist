import type { Mat } from "@jai/geom";
import { IDENTITY, matMul } from "@jai/geom";
import type { Doc, Layer, NodeId, Page, SceneNode } from "./types.js";
import { isGroup } from "./types.js";

export const activePage = (doc: Doc): Page => {
  const p = doc.pages[doc.activePage] ?? doc.pages[0];
  if (p === undefined) throw new Error("document has no pages");
  return p;
};

export const activeLayer = (doc: Doc): Layer => {
  const page = activePage(doc);
  const l = page.layers[page.activeLayer] ?? page.layers[0];
  if (l === undefined) throw new Error("page has no layers");
  return l;
};

/** Where a node sits: which page, which layer, and the chain of group indices
 * down to it. The path is what the mutation helpers walk. */
export interface NodePath {
  readonly page: number;
  readonly layer: number;
  /** Indices from the layer's children down to the node itself. */
  readonly indices: readonly number[];
}

const findInChildren = (
  children: readonly SceneNode[],
  id: NodeId,
  prefix: number[],
): number[] | null => {
  for (let i = 0; i < children.length; i += 1) {
    const child = children[i] as SceneNode;
    if (child.id === id) return [...prefix, i];
    if (isGroup(child)) {
      const deeper = findInChildren(child.children, id, [...prefix, i]);
      if (deeper !== null) return deeper;
    }
  }
  return null;
};

export const findPath = (doc: Doc, id: NodeId): NodePath | null => {
  for (let p = 0; p < doc.pages.length; p += 1) {
    const page = doc.pages[p] as Page;
    for (let l = 0; l < page.layers.length; l += 1) {
      const layer = page.layers[l] as Layer;
      const indices = findInChildren(layer.children, id, []);
      if (indices !== null) return { page: p, layer: l, indices };
    }
  }
  return null;
};

/** Resolve a path to the node it points at, or `null` if it dangles. */
export const nodeAt = (doc: Doc, path: NodePath): SceneNode | null => {
  const page = doc.pages[path.page];
  const layer = page?.layers[path.layer];
  if (layer === undefined) return null;
  let list: readonly SceneNode[] = layer.children;
  let node: SceneNode | undefined;
  for (const i of path.indices) {
    node = list[i];
    if (node === undefined) return null;
    list = isGroup(node) ? node.children : [];
  }
  return node ?? null;
};

export const findNode = (doc: Doc, id: NodeId): SceneNode | null => {
  const path = findPath(doc, id);
  return path === null ? null : nodeAt(doc, path);
};

/** Accumulated transform from the node's local space to page space. */
export const worldTransform = (doc: Doc, id: NodeId): Mat => {
  const path = findPath(doc, id);
  if (path === null) return IDENTITY;
  const layer = doc.pages[path.page]?.layers[path.layer];
  if (layer === undefined) return IDENTITY;
  let list: readonly SceneNode[] = layer.children;
  let m: Mat = IDENTITY;
  for (const i of path.indices) {
    const node = list[i];
    if (node === undefined) break;
    m = matMul(m, node.transform);
    list = isGroup(node) ? node.children : [];
  }
  return m;
};

/** Every node in the active page, front-most last, with its world transform.
 * Hidden and empty layers are skipped. */
export interface FlatNode {
  readonly node: SceneNode;
  readonly world: Mat;
  readonly layer: number;
  /** True when an ancestor group, or the layer, is locked. */
  readonly locked: boolean;
}

export const flattenPage = (doc: Doc, pageIndex = doc.activePage): FlatNode[] => {
  const page = doc.pages[pageIndex];
  if (page === undefined) return [];
  const out: FlatNode[] = [];
  page.layers.forEach((layer, li) => {
    if (!layer.visible) return;
    const walk = (nodes: readonly SceneNode[], parent: Mat, locked: boolean): void => {
      for (const node of nodes) {
        if (!node.visible) continue;
        const world = matMul(parent, node.transform);
        const isLocked = locked || node.locked;
        out.push({ node, world, layer: li, locked: isLocked });
        if (isGroup(node)) walk(node.children, world, isLocked);
      }
    };
    walk(layer.children, IDENTITY, layer.locked);
  });
  return out;
};

/** Top-level selectable nodes of the active page, back to front. A group is
 * one entry; its children are not listed. */
export const topLevelNodes = (doc: Doc): FlatNode[] => {
  const page = activePage(doc);
  const out: FlatNode[] = [];
  page.layers.forEach((layer, li) => {
    if (!layer.visible) return;
    for (const node of layer.children) {
      if (!node.visible) continue;
      out.push({ node, world: node.transform, layer: li, locked: layer.locked || node.locked });
    }
  });
  return out;
};

/** Depth-first walk of a subtree, including the root. */
export const walkNode = (node: SceneNode, visit: (n: SceneNode) => void): void => {
  visit(node);
  if (isGroup(node)) for (const c of node.children) walkNode(c, visit);
};

export const collectIds = (node: SceneNode): NodeId[] => {
  const ids: NodeId[] = [];
  walkNode(node, (n) => ids.push(n.id));
  return ids;
};

export const countNodes = (doc: Doc): number => {
  let n = 0;
  for (const page of doc.pages)
    for (const layer of page.layers) for (const c of layer.children) walkNode(c, () => (n += 1));
  return n;
};
