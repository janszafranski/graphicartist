import type { Mat } from "./mat.js";
import { matApply } from "./mat.js";
import type { Vec2 } from "./vec.js";

/** An axis-aligned rectangle. `w`/`h` are allowed to be negative only in
 * transient drag state; call `rectNormalise` before storing one. */
export interface Rect {
  readonly x: number;
  readonly y: number;
  readonly w: number;
  readonly h: number;
}

export const rect = (x: number, y: number, w: number, h: number): Rect => ({ x, y, w, h });

export const EMPTY_RECT: Rect = { x: 0, y: 0, w: 0, h: 0 };

export const rectNormalise = (r: Rect): Rect => ({
  x: r.w < 0 ? r.x + r.w : r.x,
  y: r.h < 0 ? r.y + r.h : r.y,
  w: Math.abs(r.w),
  h: Math.abs(r.h),
});

export const rectFromPoints = (a: Vec2, b: Vec2): Rect =>
  rectNormalise({ x: a.x, y: a.y, w: b.x - a.x, h: b.y - a.y });

export const rectRight = (r: Rect): number => r.x + r.w;
export const rectBottom = (r: Rect): number => r.y + r.h;

export const rectCentre = (r: Rect): Vec2 => ({ x: r.x + r.w / 2, y: r.y + r.h / 2 });

export const rectIsEmpty = (r: Rect): boolean => r.w <= 0 || r.h <= 0;

export const rectCorners = (r: Rect): [Vec2, Vec2, Vec2, Vec2] => [
  { x: r.x, y: r.y },
  { x: r.x + r.w, y: r.y },
  { x: r.x + r.w, y: r.y + r.h },
  { x: r.x, y: r.y + r.h },
];

export const rectContains = (r: Rect, p: Vec2): boolean =>
  p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h;

export const rectContainsRect = (outer: Rect, inner: Rect): boolean =>
  inner.x >= outer.x &&
  inner.y >= outer.y &&
  inner.x + inner.w <= outer.x + outer.w &&
  inner.y + inner.h <= outer.y + outer.h;

export const rectIntersects = (a: Rect, b: Rect): boolean =>
  a.x <= b.x + b.w && b.x <= a.x + a.w && a.y <= b.y + b.h && b.y <= a.y + a.h;

export const rectUnion = (a: Rect, b: Rect): Rect => {
  const x = Math.min(a.x, b.x);
  const y = Math.min(a.y, b.y);
  return { x, y, w: Math.max(a.x + a.w, b.x + b.w) - x, h: Math.max(a.y + a.h, b.y + b.h) - y };
};

/** Union of zero or more rects; `null` when the list is empty. */
export const rectUnionAll = (rs: readonly Rect[]): Rect | null => {
  const first = rs[0];
  if (first === undefined) return null;
  let acc = first;
  for (let i = 1; i < rs.length; i += 1) acc = rectUnion(acc, rs[i] as Rect);
  return acc;
};

export const rectInflate = (r: Rect, dx: number, dy = dx): Rect => ({
  x: r.x - dx,
  y: r.y - dy,
  w: r.w + dx * 2,
  h: r.h + dy * 2,
});

export const rectBounding = (ps: readonly Vec2[]): Rect => {
  const first = ps[0];
  if (first === undefined) return EMPTY_RECT;
  let minX = first.x;
  let minY = first.y;
  let maxX = first.x;
  let maxY = first.y;
  for (let i = 1; i < ps.length; i += 1) {
    const p = ps[i] as Vec2;
    if (p.x < minX) minX = p.x;
    if (p.y < minY) minY = p.y;
    if (p.x > maxX) maxX = p.x;
    if (p.y > maxY) maxY = p.y;
  }
  return { x: minX, y: minY, w: maxX - minX, h: maxY - minY };
};

/** Axis-aligned bounding box of a rect after an affine transform. */
export const rectTransform = (r: Rect, m: Mat): Rect =>
  rectBounding(rectCorners(r).map((p) => matApply(m, p)));
