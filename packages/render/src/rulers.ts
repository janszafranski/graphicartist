import type { Unit } from "@jai/geom";
import { PX_PER_UNIT, UNIT_DP } from "@jai/geom";
import type { Viewport } from "./viewport.js";

export interface Tick {
  /** Position in document pixels. */
  readonly at: number;
  readonly kind: "major" | "minor" | "fine";
  /** Present on major ticks only. */
  readonly label?: string;
}

/** Nice step sizes, in whole units, for ruler tick spacing. */
const NICE_STEPS: readonly number[] = [
  0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000,
];

/** Pick the major step so numerals sit at least `minPx` apart.
 * Density adapts with zoom, as UI spec §12.1 requires. */
export const majorStep = (unit: Unit, zoom: number, minPx = 56): number => {
  const pxPerUnit = PX_PER_UNIT[unit] * zoom;
  for (const step of NICE_STEPS) {
    if (step * pxPerUnit >= minPx) return step;
  }
  return NICE_STEPS[NICE_STEPS.length - 1] as number;
};

/** Ticks across a ruler span, in document pixels.
 *
 * `from`/`to` are document coordinates; `origin` shifts the zero point, which
 * is what "Set Origin Here" moves.
 */
export const rulerTicks = (
  unit: Unit,
  vp: Viewport,
  from: number,
  to: number,
  origin = 0,
): Tick[] => {
  const perUnit = PX_PER_UNIT[unit];
  const major = majorStep(unit, vp.zoom);
  const minor = major / 2;
  // Fine ticks only once there is room for them (spec: above 200% zoom).
  const fineStep = major / 10;
  const showFine = fineStep * perUnit * vp.zoom >= 5;
  const step = showFine ? fineStep : minor;

  const startUnit = Math.floor((from - origin) / perUnit / step) * step;
  const endUnit = (to - origin) / perUnit;
  const out: Tick[] = [];
  const dp = UNIT_DP[unit];

  for (let u = startUnit; u <= endUnit + step / 2; u += step) {
    const at = origin + u * perUnit;
    // Floating point: decide the kind from a rounded multiple count.
    const nMajor = u / major;
    const nMinor = u / minor;
    if (Math.abs(nMajor - Math.round(nMajor)) < 1e-6) {
      const value = Math.round(u / major) * major;
      out.push({ at, kind: "major", label: trimNumber(value, dp) });
    } else if (Math.abs(nMinor - Math.round(nMinor)) < 1e-6) {
      out.push({ at, kind: "minor" });
    } else if (showFine) {
      out.push({ at, kind: "fine" });
    }
  }
  return out;
};

/** `25.4` not `25.400`, but `0.5` not `1` — drop only trailing zeroes. */
const trimNumber = (v: number, dp: number): string => {
  const s = v.toFixed(Math.min(dp, 4));
  return s.includes(".") ? s.replace(/\.?0+$/, "") : s;
};

export const formatRulerValue = trimNumber;
