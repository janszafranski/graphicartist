import type { Vec2 } from "./vec.js";

/** Shortest distance from `p` to the segment `a`–`b`. */
export const distToSegment = (p: Vec2, a: Vec2, b: Vec2): number => {
  const vx = b.x - a.x;
  const vy = b.y - a.y;
  const lenSq = vx * vx + vy * vy;
  if (lenSq === 0) return Math.hypot(p.x - a.x, p.y - a.y);
  let t = ((p.x - a.x) * vx + (p.y - a.y) * vy) / lenSq;
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  return Math.hypot(p.x - (a.x + vx * t), p.y - (a.y + vy * t));
};

/** Shortest distance from `p` to the closed polyline through `pts`. */
export const distToPolyline = (p: Vec2, pts: readonly Vec2[], closed: boolean): number => {
  if (pts.length === 0) return Infinity;
  if (pts.length === 1) {
    const only = pts[0] as Vec2;
    return Math.hypot(p.x - only.x, p.y - only.y);
  }
  let best = Infinity;
  for (let i = 0; i < pts.length - 1; i += 1) {
    const d = distToSegment(p, pts[i] as Vec2, pts[i + 1] as Vec2);
    if (d < best) best = d;
  }
  if (closed) {
    const d = distToSegment(p, pts[pts.length - 1] as Vec2, pts[0] as Vec2);
    if (d < best) best = d;
  }
  return best;
};

/** Even-odd containment test against a polygon. */
export const polygonContains = (p: Vec2, pts: readonly Vec2[]): boolean => {
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i, i += 1) {
    const pi = pts[i] as Vec2;
    const pj = pts[j] as Vec2;
    if (pi.y > p.y !== pj.y > p.y) {
      const t = (p.y - pi.y) / (pj.y - pi.y);
      if (p.x < pi.x + t * (pj.x - pi.x)) inside = !inside;
    }
  }
  return inside;
};

/** Flatten a cubic Bézier into `steps` line segments, excluding `p0`. */
export const flattenCubic = (
  p0: Vec2,
  c1: Vec2,
  c2: Vec2,
  p1: Vec2,
  steps = 16,
): Vec2[] => {
  const out: Vec2[] = [];
  for (let i = 1; i <= steps; i += 1) {
    const t = i / steps;
    const u = 1 - t;
    const w0 = u * u * u;
    const w1 = 3 * u * u * t;
    const w2 = 3 * u * t * t;
    const w3 = t * t * t;
    out.push({
      x: w0 * p0.x + w1 * c1.x + w2 * c2.x + w3 * p1.x,
      y: w0 * p0.y + w1 * c1.y + w2 * c2.y + w3 * p1.y,
    });
  }
  return out;
};

/** Is `p` inside the axis-aligned ellipse inscribed in `0,0,w,h`? */
export const ellipseContains = (p: Vec2, w: number, h: number): boolean => {
  if (w === 0 || h === 0) return false;
  const nx = (p.x - w / 2) / (w / 2);
  const ny = (p.y - h / 2) / (h / 2);
  return nx * nx + ny * ny <= 1;
};

/** Approximate distance from `p` to the outline of that same ellipse.
 * Good enough for a pointer tolerance test; exact for circles. */
export const distToEllipse = (p: Vec2, w: number, h: number): number => {
  const rx = w / 2;
  const ry = h / 2;
  if (rx === 0 || ry === 0) return Infinity;
  const dx = p.x - rx;
  const dy = p.y - ry;
  const r = Math.hypot(dx / rx, dy / ry);
  if (r === 0) return Math.min(rx, ry);
  // Scale the point onto the ellipse along its own radial direction.
  return Math.hypot(dx - dx / r, dy - dy / r);
};
