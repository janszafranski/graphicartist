/** Measurement units.
 *
 * All document geometry is stored in **CSS pixels (1/96 inch)**. That keeps the
 * SVG import/export path a 1:1 mapping and makes PNG export at a given DPI a
 * single multiply. Rulers, fields and the status bar convert on display only.
 */
export type Unit = "mm" | "cm" | "m" | "in" | "ft" | "pt" | "pc" | "px";

export const PX_PER_INCH = 96;

/** How many document pixels there are in one of each unit. */
export const PX_PER_UNIT: Record<Unit, number> = {
  mm: PX_PER_INCH / 25.4,
  cm: PX_PER_INCH / 2.54,
  m: (PX_PER_INCH / 2.54) * 100,
  in: PX_PER_INCH,
  ft: PX_PER_INCH * 12,
  pt: PX_PER_INCH / 72,
  pc: PX_PER_INCH / 6,
  px: 1,
};

/** Decimal places to show for each unit in fields and on the rulers. */
export const UNIT_DP: Record<Unit, number> = {
  mm: 1,
  cm: 2,
  m: 3,
  in: 3,
  ft: 3,
  pt: 1,
  pc: 2,
  px: 0,
};

export const ALL_UNITS: readonly Unit[] = ["mm", "cm", "m", "in", "ft", "pt", "pc", "px"];

export const isUnit = (v: string): v is Unit => (ALL_UNITS as readonly string[]).includes(v);

export const toPx = (value: number, unit: Unit): number => value * PX_PER_UNIT[unit];
export const fromPx = (px: number, unit: Unit): number => px / PX_PER_UNIT[unit];

/** Format a pixel length for display in `unit`, without the unit suffix. */
export const formatLength = (px: number, unit: Unit): string =>
  fromPx(px, unit).toFixed(UNIT_DP[unit]);

/** A drawing scale of 1:`real` over `doc` — "1 drawn mm is 50 real mm". */
export interface DrawingScale {
  readonly doc: number;
  readonly real: number;
}

export const SCALE_1_1: DrawingScale = { doc: 1, real: 1 };

/** Convert a stored length into the scaled real-world value the user reads. */
export const applyScale = (px: number, s: DrawingScale): number =>
  s.doc === 0 ? px : (px * s.real) / s.doc;

export const unapplyScale = (px: number, s: DrawingScale): number =>
  s.real === 0 ? px : (px * s.doc) / s.real;

/** Named page sizes, in millimetres, portrait. */
export const PAGE_SIZES: Readonly<Record<string, readonly [number, number]>> = {
  A3: [297, 420],
  A4: [210, 297],
  A5: [148, 210],
  Letter: [215.9, 279.4],
  Legal: [215.9, 355.6],
  Tabloid: [279.4, 431.8],
};
