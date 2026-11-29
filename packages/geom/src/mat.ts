import type { Vec2 } from "./vec.js";

/** A 2D affine transform, stored in the same order as
 * `CanvasRenderingContext2D.setTransform(a, b, c, d, e, f)` and as the six
 * numbers of an SVG `matrix(...)`:
 *
 *     x' = a·x + c·y + e
 *     y' = b·x + d·y + f
 */
export interface Mat {
  readonly a: number;
  readonly b: number;
  readonly c: number;
  readonly d: number;
  readonly e: number;
  readonly f: number;
}

export const IDENTITY: Mat = { a: 1, b: 0, c: 0, d: 1, e: 0, f: 0 };

export const matOf = (a: number, b: number, c: number, d: number, e: number, f: number): Mat => ({
  a,
  b,
  c,
  d,
  e,
  f,
});

export const matTranslate = (tx: number, ty: number): Mat => ({
  a: 1,
  b: 0,
  c: 0,
  d: 1,
  e: tx,
  f: ty,
});

export const matScale = (sx: number, sy = sx): Mat => ({
  a: sx,
  b: 0,
  c: 0,
  d: sy,
  e: 0,
  f: 0,
});

export const matRotate = (deg: number): Mat => {
  const r = (deg * Math.PI) / 180;
  const cos = Math.cos(r);
  const sin = Math.sin(r);
  return { a: cos, b: sin, c: -sin, d: cos, e: 0, f: 0 };
};

/** Shear by the given angles in degrees; `kx` slants x along y, `ky` y along x. */
export const matShear = (kxDeg: number, kyDeg: number): Mat => ({
  a: 1,
  b: Math.tan((kyDeg * Math.PI) / 180),
  c: Math.tan((kxDeg * Math.PI) / 180),
  d: 1,
  e: 0,
  f: 0,
});

/** `matMul(m, n)` applies **n first, then m** — the usual matrix product m·n. */
export const matMul = (m: Mat, n: Mat): Mat => ({
  a: m.a * n.a + m.c * n.b,
  b: m.b * n.a + m.d * n.b,
  c: m.a * n.c + m.c * n.d,
  d: m.b * n.c + m.d * n.d,
  e: m.a * n.e + m.c * n.f + m.e,
  f: m.b * n.e + m.d * n.f + m.f,
});

/** Compose left to right: `matChain(a, b, c)` applies a, then b, then c. */
export const matChain = (...ms: Mat[]): Mat =>
  ms.reduce<Mat>((acc, m) => matMul(m, acc), IDENTITY);

export const matDet = (m: Mat): number => m.a * m.d - m.b * m.c;

/** Inverse, or `null` for a singular (zero-area) matrix. */
export const matInvert = (m: Mat): Mat | null => {
  const det = matDet(m);
  if (det === 0 || !Number.isFinite(det)) return null;
  return {
    a: m.d / det,
    b: -m.b / det,
    c: -m.c / det,
    d: m.a / det,
    e: (m.c * m.f - m.d * m.e) / det,
    f: (m.b * m.e - m.a * m.f) / det,
  };
};

/** Transform a point (translation applies). */
export const matApply = (m: Mat, p: Vec2): Vec2 => ({
  x: m.a * p.x + m.c * p.y + m.e,
  y: m.b * p.x + m.d * p.y + m.f,
});

/** Transform a direction (translation ignored). */
export const matApplyVec = (m: Mat, p: Vec2): Vec2 => ({
  x: m.a * p.x + m.c * p.y,
  y: m.b * p.x + m.d * p.y,
});

export const matIsIdentity = (m: Mat, eps = 1e-12): boolean =>
  Math.abs(m.a - 1) <= eps &&
  Math.abs(m.b) <= eps &&
  Math.abs(m.c) <= eps &&
  Math.abs(m.d - 1) <= eps &&
  Math.abs(m.e) <= eps &&
  Math.abs(m.f) <= eps;

export const matApproxEq = (m: Mat, n: Mat, eps = 1e-9): boolean =>
  Math.abs(m.a - n.a) <= eps &&
  Math.abs(m.b - n.b) <= eps &&
  Math.abs(m.c - n.c) <= eps &&
  Math.abs(m.d - n.d) <= eps &&
  Math.abs(m.e - n.e) <= eps &&
  Math.abs(m.f - n.f) <= eps;

/** The average linear scale factor — what a 1px stroke becomes. */
export const matMeanScale = (m: Mat): number => Math.sqrt(Math.abs(matDet(m))) || 0;

export interface Decomposed {
  /** Translation. */
  x: number;
  y: number;
  /** Rotation in degrees, clockwise, in [-180, 180]. */
  rotation: number;
  scaleX: number;
  scaleY: number;
  /** Shear of x along y, in degrees. */
  skewX: number;
}

/** QR-style decomposition into translate · rotate · skewX · scale.
 * `matCompose(matDecompose(m))` reproduces `m` for every non-singular `m`. */
export const matDecompose = (m: Mat): Decomposed => {
  const { a, b, c, d, e, f } = m;
  const scaleX = Math.hypot(a, b);
  const rotation = scaleX === 0 ? 0 : (Math.atan2(b, a) * 180) / Math.PI;
  // Remove the rotation from the second column to read skew and scaleY.
  const cos = scaleX === 0 ? 1 : a / scaleX;
  const sin = scaleX === 0 ? 0 : b / scaleX;
  const cp = c * cos + d * sin;
  const dp = d * cos - c * sin;
  return {
    x: e,
    y: f,
    rotation,
    scaleX,
    scaleY: dp,
    skewX: dp === 0 ? 0 : (Math.atan2(cp, dp) * 180) / Math.PI,
  };
};

export const matCompose = (t: Decomposed): Mat =>
  matChain(
    matScale(t.scaleX, t.scaleY),
    matShear(t.skewX, 0),
    matRotate(t.rotation),
    matTranslate(t.x, t.y),
  );

/** `matrix(a,b,c,d,e,f)` for SVG output. Integer-friendly and compact. */
export const matToSvg = (m: Mat, dp = 6): string => {
  const n = (v: number): string => String(Number(v.toFixed(dp)));
  return `matrix(${n(m.a)},${n(m.b)},${n(m.c)},${n(m.d)},${n(m.e)},${n(m.f)})`;
};
