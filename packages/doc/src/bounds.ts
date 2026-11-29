import type { Mat, Rect, Vec2 } from "@jai/geom";
import {
  EMPTY_RECT,
  flattenCubic,
  matApply,
  matMul,
  rectBounding,
  rectTransform,
  rectUnion,
} from "@jai/geom";
import type { Doc, NodeId, PathNode, SceneNode } from "./types.js";
import { findNode, worldTransform } from "./query.js";

/** Points a path visits, flattened — enough for bounds and hit-testing. */
export const pathPoints = (node: PathNode, steps = 16): Vec2[] => {
  const pts: Vec2[] = [];
  let cur: Vec2 = { x: 0, y: 0 };
  let start: Vec2 = cur;
  for (const c of node.commands) {
    switch (c.k) {
      case "M":
        cur = { x: c.x, y: c.y };
        start = cur;
        pts.push(cur);
        break;
      case "L":
        cur = { x: c.x, y: c.y };
        pts.push(cur);
        break;
      case "C": {
        const end = { x: c.x, y: c.y };
        pts.push(...flattenCubic(cur, { x: c.x1, y: c.y1 }, { x: c.x2, y: c.y2 }, end, steps));
        cur = end;
        break;
      }
      case "Z":
        cur = start;
        pts.push(cur);
        break;
    }
  }
  return pts;
};

/** Bounds of a node in its **own** local space, ignoring its transform.
 * Strokes are not included; `localBounds` is the geometric box the handles
 * and the Transform panel work with. */
export const localBounds = (node: SceneNode): Rect => {
  switch (node.type) {
    case "rect":
    case "ellipse":
      return { x: 0, y: 0, w: node.w, h: node.h };
    case "line":
      return rectBounding([
        { x: node.x1, y: node.y1 },
        { x: node.x2, y: node.y2 },
      ]);
    case "path":
      return rectBounding(pathPoints(node));
    case "group": {
      let acc: Rect | null = null;
      for (const child of node.children) {
        const r = rectTransform(localBounds(child), child.transform);
        acc = acc === null ? r : rectUnion(acc, r);
      }
      return acc ?? EMPTY_RECT;
    }
  }
};

/** Axis-aligned bounds after applying `world` — what gets drawn as a marquee. */
export const boundsIn = (node: SceneNode, world: Mat): Rect =>
  rectTransform(localBounds(node), world);

/** The four corners of a node's local box mapped through `world`. Rotated and
 * sheared objects need the quad, not the box. */
export const boundsQuad = (node: SceneNode, world: Mat): [Vec2, Vec2, Vec2, Vec2] => {
  const b = localBounds(node);
  return [
    matApply(world, { x: b.x, y: b.y }),
    matApply(world, { x: b.x + b.w, y: b.y }),
    matApply(world, { x: b.x + b.w, y: b.y + b.h }),
    matApply(world, { x: b.x, y: b.y + b.h }),
  ];
};

export const worldBounds = (doc: Doc, id: NodeId): Rect | null => {
  const node = findNode(doc, id);
  if (node === null) return null;
  return boundsIn(node, worldTransform(doc, id));
};

/** Combined axis-aligned bounds of several nodes, in page space. */
export const selectionBounds = (doc: Doc, ids: readonly NodeId[]): Rect | null => {
  let acc: Rect | null = null;
  for (const id of ids) {
    const r = worldBounds(doc, id);
    if (r === null) continue;
    acc = acc === null ? r : rectUnion(acc, r);
  }
  return acc;
};

/** World transform of a node combined with an extra parent transform —
 * handy while a drag is previewing a transform that is not committed yet. */
export const previewWorld = (doc: Doc, id: NodeId, extra: Mat): Mat =>
  matMul(extra, worldTransform(doc, id));
