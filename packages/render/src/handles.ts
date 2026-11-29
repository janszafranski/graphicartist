import type { Doc, NodeId, SceneNode } from "@jai/doc";
import { boundsQuad, localBounds, worldTransform } from "@jai/doc";
import type { Mat, Rect, Vec2 } from "@jai/geom";
import { dist, lerpVec, matApply, rectTransform } from "@jai/geom";

/** The eight scale handles plus the rotation grip, named by compass point. */
export type HandleId = "nw" | "n" | "ne" | "e" | "se" | "s" | "sw" | "w" | "rotate" | "centre";

export const SCALE_HANDLES: readonly HandleId[] = ["nw", "n", "ne", "e", "se", "s", "sw", "w"];

/** Which corner stays put when a handle is dragged. */
export const OPPOSITE: Readonly<Record<string, HandleId>> = {
  nw: "se",
  n: "s",
  ne: "sw",
  e: "w",
  se: "nw",
  s: "n",
  sw: "ne",
  w: "e",
};

export interface Handle {
  readonly id: HandleId;
  /** Position in document space. */
  readonly at: Vec2;
}

/** The selection frame: the quad of the object's own box when a single object
 * is selected (so it follows rotation and shear), or the axis-aligned union
 * box for a multiple selection. */
export interface SelectionFrame {
  /** Corners in document space, clockwise from top-left of the local box. */
  readonly quad: readonly [Vec2, Vec2, Vec2, Vec2];
  /** Axis-aligned bounds of that quad. */
  readonly bounds: Rect;
  /** Local box and its world transform — what a scale drag actually edits. */
  readonly local: Rect;
  readonly world: Mat;
  /** True when the frame is a union box rather than one object's own box. */
  readonly aggregate: boolean;
}

const quadBounds = (q: readonly Vec2[]): Rect => {
  const xs = q.map((p) => p.x);
  const ys = q.map((p) => p.y);
  const minX = Math.min(...xs);
  const minY = Math.min(...ys);
  return { x: minX, y: minY, w: Math.max(...xs) - minX, h: Math.max(...ys) - minY };
};

export const selectionFrame = (
  doc: Doc,
  ids: readonly NodeId[],
  resolve: (id: NodeId) => SceneNode | null,
): SelectionFrame | null => {
  if (ids.length === 0) return null;

  if (ids.length === 1) {
    const id = ids[0] as NodeId;
    const node = resolve(id);
    if (node === null) return null;
    const world = worldTransform(doc, id);
    const local = localBounds(node);
    const quad = boundsQuad(node, world);
    return { quad, bounds: quadBounds(quad), local, world, aggregate: false };
  }

  let acc: Rect | null = null;
  for (const id of ids) {
    const node = resolve(id);
    if (node === null) continue;
    const b = rectTransform(localBounds(node), worldTransform(doc, id));
    acc =
      acc === null
        ? b
        : {
            x: Math.min(acc.x, b.x),
            y: Math.min(acc.y, b.y),
            w: Math.max(acc.x + acc.w, b.x + b.w) - Math.min(acc.x, b.x),
            h: Math.max(acc.y + acc.h, b.y + b.h) - Math.min(acc.y, b.y),
          };
  }
  if (acc === null) return null;
  const quad: [Vec2, Vec2, Vec2, Vec2] = [
    { x: acc.x, y: acc.y },
    { x: acc.x + acc.w, y: acc.y },
    { x: acc.x + acc.w, y: acc.y + acc.h },
    { x: acc.x, y: acc.y + acc.h },
  ];
  return {
    quad,
    bounds: acc,
    local: { x: 0, y: 0, w: acc.w, h: acc.h },
    world: { a: 1, b: 0, c: 0, d: 1, e: acc.x, f: acc.y },
    aggregate: true,
  };
};

/** Where each handle sits, in document space, for a given frame.
 * `rotateOffsetPx` is measured in screen pixels above the top edge. */
export const frameHandles = (
  frame: SelectionFrame,
  zoom: number,
  rotateOffsetPx = 22,
): Handle[] => {
  const [tl, tr, br, bl] = frame.quad;
  const n = lerpVec(tl, tr, 0.5);
  const s = lerpVec(bl, br, 0.5);
  const e = lerpVec(tr, br, 0.5);
  const w = lerpVec(tl, bl, 0.5);

  // The rotation grip sits along the frame's own "up" direction, so it stays
  // attached to the top edge of a rotated object.
  const upX = n.x - s.x;
  const upY = n.y - s.y;
  const upLen = Math.hypot(upX, upY) || 1;
  const off = rotateOffsetPx / zoom;
  const rotate: Vec2 = { x: n.x + (upX / upLen) * off, y: n.y + (upY / upLen) * off };

  return [
    { id: "nw", at: tl },
    { id: "n", at: n },
    { id: "ne", at: tr },
    { id: "e", at: e },
    { id: "se", at: br },
    { id: "s", at: s },
    { id: "sw", at: bl },
    { id: "w", at: w },
    { id: "rotate", at: rotate },
  ];
};

/** Which handle, if any, the pointer is over. `radiusPx` is in screen pixels. */
export const handleAt = (
  handles: readonly Handle[],
  pDoc: Vec2,
  zoom: number,
  radiusPx = 6,
): Handle | null => {
  const r = radiusPx / zoom;
  let best: Handle | null = null;
  let bestD = Infinity;
  for (const h of handles) {
    const d = dist(h.at, pDoc);
    if (d <= r && d < bestD) {
      best = h;
      bestD = d;
    }
  }
  return best;
};

/** Anchor point of a handle in the frame's **local** space — the fixed point a
 * scale drag pivots about is the opposite handle's local position. */
export const handleLocalPoint = (frame: SelectionFrame, id: HandleId): Vec2 => {
  const { x, y, w, h } = frame.local;
  const mx = x + w / 2;
  const my = y + h / 2;
  switch (id) {
    case "nw":
      return { x, y };
    case "n":
      return { x: mx, y };
    case "ne":
      return { x: x + w, y };
    case "e":
      return { x: x + w, y: my };
    case "se":
      return { x: x + w, y: y + h };
    case "s":
      return { x: mx, y: y + h };
    case "sw":
      return { x, y: y + h };
    case "w":
      return { x, y: my };
    case "rotate":
    case "centre":
      return { x: mx, y: my };
  }
};

export const handleDocPoint = (frame: SelectionFrame, id: HandleId): Vec2 =>
  matApply(frame.world, handleLocalPoint(frame, id));

/** The CSS cursor for a handle, rotated with the frame so the arrows point
 * the way the edge actually runs. */
export const handleCursor = (id: HandleId, frameAngleDeg: number): string => {
  if (id === "rotate") return "grab";
  if (id === "centre") return "move";
  const baseAngle: Record<string, number> = {
    n: 0,
    ne: 45,
    e: 90,
    se: 135,
    s: 180,
    sw: 225,
    w: 270,
    nw: 315,
  };
  const a = ((baseAngle[id] ?? 0) + frameAngleDeg + 360 + 22.5) % 180;
  const octant = Math.floor(a / 45) % 4;
  return ["ns-resize", "nesw-resize", "ew-resize", "nwse-resize"][octant] ?? "move";
};
