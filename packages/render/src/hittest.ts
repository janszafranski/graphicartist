import type { Doc, NodeId, SceneNode } from "@jai/doc";
import { localBounds, pathPoints, topLevelNodes } from "@jai/doc";
import type { Mat, Rect, Vec2 } from "@jai/geom";
import {
  distToEllipse,
  distToPolyline,
  distToSegment,
  ellipseContains,
  matApply,
  matInvert,
  matMeanScale,
  polygonContains,
  rectContains,
  rectContainsRect,
  rectInflate,
  rectIntersects,
  rectTransform,
} from "@jai/geom";

export interface HitOptions {
  /** Grab tolerance in **screen** pixels, so it feels constant at any zoom. */
  readonly tolerance: number;
  /** Current zoom, to convert that tolerance into local units. */
  readonly zoom: number;
  /** When true, an unfilled shape is still hit by a click in its interior.
   * DrawPlus calls the opposite behaviour "select on outline only". */
  readonly selectUnfilledInterior?: boolean;
}

/** Hit test one node's geometry. `world` maps the node's local space to the
 * document; `pDoc` is the pointer in document space. */
export const hitNode = (node: SceneNode, world: Mat, pDoc: Vec2, opts: HitOptions): boolean => {
  if (!node.visible) return false;
  const inv = matInvert(world);
  if (inv === null) return false;
  const p = matApply(inv, pDoc);

  // The tolerance is in screen pixels; undo the zoom and the node's own scale
  // to express it in the node's local units.
  const localScale = matMeanScale(world) * opts.zoom;
  const tol = localScale > 0 ? opts.tolerance / localScale : opts.tolerance;

  switch (node.type) {
    case "group": {
      // A group is hit if any descendant is.
      for (const child of node.children) {
        if (hitNode(child, child.transform, p, { ...opts, zoom: opts.zoom * localScale })) {
          return true;
        }
      }
      return false;
    }
    case "line": {
      const half = node.stroke.width / 2;
      return (
        distToSegment(p, { x: node.x1, y: node.y1 }, { x: node.x2, y: node.y2 }) <= tol + half
      );
    }
    case "rect": {
      const half = node.stroke.paint.kind === "none" ? 0 : node.stroke.width / 2;
      const box: Rect = { x: 0, y: 0, w: node.w, h: node.h };
      const filled = node.fill.kind !== "none" || opts.selectUnfilledInterior === true;
      if (filled) return rectContains(rectInflate(box, tol + half), p);
      // Outline only: inside the outer edge but not inside the inner edge.
      if (!rectContains(rectInflate(box, tol + half), p)) return false;
      const inner = rectInflate(box, -(tol + half));
      return inner.w <= 0 || inner.h <= 0 || !rectContains(inner, p);
    }
    case "ellipse": {
      const half = node.stroke.paint.kind === "none" ? 0 : node.stroke.width / 2;
      const filled = node.fill.kind !== "none" || opts.selectUnfilledInterior === true;
      if (filled && ellipseContains(p, node.w, node.h)) return true;
      return distToEllipse(p, node.w, node.h) <= tol + half;
    }
    case "path": {
      const pts = pathPoints(node);
      if (pts.length === 0) return false;
      const closed = node.commands.some((c) => c.k === "Z");
      const half = node.stroke.paint.kind === "none" ? 0 : node.stroke.width / 2;
      const filled = node.fill.kind !== "none" || opts.selectUnfilledInterior === true;
      if (filled && closed && polygonContains(p, pts)) return true;
      return distToPolyline(p, pts, closed) <= tol + half;
    }
  }
};

/** The front-most top-level object under the pointer, or `null`.
 * Locked objects and locked layers are skipped. */
export const hitTest = (doc: Doc, pDoc: Vec2, opts: HitOptions): NodeId | null => {
  const flat = topLevelNodes(doc);
  for (let i = flat.length - 1; i >= 0; i -= 1) {
    const entry = flat[i];
    if (entry === undefined || entry.locked) continue;
    if (hitNode(entry.node, entry.world, pDoc, opts)) return entry.node.id;
  }
  return null;
};

/** Every top-level object the marquee catches.
 *
 * `mode: "enclose"` requires the object's bounds to be fully inside, which is
 * the behaviour of a plain drag; `"touch"` takes anything overlapping. */
export const nodesInRect = (
  doc: Doc,
  rectDoc: Rect,
  mode: "enclose" | "touch" = "enclose",
): NodeId[] => {
  const out: NodeId[] = [];
  for (const entry of topLevelNodes(doc)) {
    if (entry.locked) continue;
    const b = rectTransform(localBounds(entry.node), entry.world);
    const caught = mode === "enclose" ? rectContainsRect(rectDoc, b) : rectIntersects(rectDoc, b);
    if (caught) out.push(entry.node.id);
  }
  return out;
};

/** Cycle through overlapping objects at a point — repeated Alt-clicks walk
 * down the stack instead of re-picking the top object. */
export const hitTestStack = (doc: Doc, pDoc: Vec2, opts: HitOptions): NodeId[] => {
  const out: NodeId[] = [];
  const flat = topLevelNodes(doc);
  for (let i = flat.length - 1; i >= 0; i -= 1) {
    const entry = flat[i];
    if (entry === undefined || entry.locked) continue;
    if (hitNode(entry.node, entry.world, pDoc, opts)) out.push(entry.node.id);
  }
  return out;
};
