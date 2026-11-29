/** Geometry primitives shared by the document model, the renderer and the tools.
 *
 * Everything here is pure and side-effect free, so the hard parts — matrix
 * inversion, decomposition, hit-test distances — can be tested without a DOM.
 */

export * from "./vec.js";
export * from "./mat.js";
export * from "./rect.js";
export * from "./units.js";
export * from "./hit.js";

export const TAU = Math.PI * 2;

export const clamp = (v: number, lo: number, hi: number): number =>
  v < lo ? lo : v > hi ? hi : v;

export const lerp = (a: number, b: number, t: number): number => a + (b - a) * t;

export const toRad = (deg: number): number => (deg * Math.PI) / 180;
export const toDeg = (rad: number): number => (rad * 180) / Math.PI;

/** Round to the nearest multiple of `step`. `step <= 0` is a no-op. */
export const snapTo = (v: number, step: number): number =>
  step > 0 ? Math.round(v / step) * step : v;

/** Compare with a tolerance; the default suits coordinates in CSS pixels. */
export const approx = (a: number, b: number, eps = 1e-9): boolean =>
  Math.abs(a - b) <= eps;

/** Normalise an angle in degrees into [0, 360). */
export const normaliseDeg = (deg: number): number => ((deg % 360) + 360) % 360;
