/** Colour conversions for the Colour and Swatch panels.
 *
 * Paints store `#rrggbb`; everything the panels show (wheel angle, HSL
 * sliders, RGB sliders, hex field) is derived from that one string so the
 * controls can never disagree with each other.
 */

export interface Rgb {
  /** 0–255 */
  r: number;
  g: number;
  b: number;
}

export interface Hsl {
  /** 0–360 */
  h: number;
  /** 0–100 */
  s: number;
  /** 0–100 */
  l: number;
}

const clamp255 = (v: number): number => (v < 0 ? 0 : v > 255 ? 255 : Math.round(v));

const hex2 = (v: number): string => clamp255(v).toString(16).padStart(2, "0");

export const rgbToHex = ({ r, g, b }: Rgb): string => `#${hex2(r)}${hex2(g)}${hex2(b)}`;

/** Accepts `#rgb`, `#rrggbb`, with or without the hash. Falls back to black. */
export const hexToRgb = (hex: string): Rgb => {
  const s = hex.trim().replace(/^#/, "");
  if (/^[0-9a-f]{3}$/i.test(s)) {
    const r = s[0] as string;
    const g = s[1] as string;
    const b = s[2] as string;
    return {
      r: parseInt(r + r, 16),
      g: parseInt(g + g, 16),
      b: parseInt(b + b, 16),
    };
  }
  if (/^[0-9a-f]{6}$/i.test(s)) {
    return {
      r: parseInt(s.slice(0, 2), 16),
      g: parseInt(s.slice(2, 4), 16),
      b: parseInt(s.slice(4, 6), 16),
    };
  }
  return { r: 0, g: 0, b: 0 };
};

export const isValidHex = (hex: string): boolean =>
  /^#?([0-9a-f]{3}|[0-9a-f]{6})$/i.test(hex.trim());

export const rgbToHsl = ({ r, g, b }: Rgb): Hsl => {
  const rn = r / 255;
  const gn = g / 255;
  const bn = b / 255;
  const max = Math.max(rn, gn, bn);
  const min = Math.min(rn, gn, bn);
  const l = (max + min) / 2;
  const d = max - min;
  if (d === 0) return { h: 0, s: 0, l: l * 100 };
  const s = d / (1 - Math.abs(2 * l - 1));
  let h: number;
  if (max === rn) h = ((gn - bn) / d) % 6;
  else if (max === gn) h = (bn - rn) / d + 2;
  else h = (rn - gn) / d + 4;
  h *= 60;
  if (h < 0) h += 360;
  return { h, s: s * 100, l: l * 100 };
};

export const hslToRgb = ({ h, s, l }: Hsl): Rgb => {
  const hn = ((h % 360) + 360) % 360;
  const sn = Math.max(0, Math.min(100, s)) / 100;
  const ln = Math.max(0, Math.min(100, l)) / 100;
  const c = (1 - Math.abs(2 * ln - 1)) * sn;
  const x = c * (1 - Math.abs(((hn / 60) % 2) - 1));
  const m = ln - c / 2;
  const seg = Math.floor(hn / 60) % 6;
  const table: readonly [number, number, number][] = [
    [c, x, 0],
    [x, c, 0],
    [0, c, x],
    [0, x, c],
    [x, 0, c],
    [c, 0, x],
  ];
  const [r1, g1, b1] = table[seg] as [number, number, number];
  return { r: (r1 + m) * 255, g: (g1 + m) * 255, b: (b1 + m) * 255 };
};

export const hexToHsl = (hex: string): Hsl => rgbToHsl(hexToRgb(hex));
export const hslToHex = (hsl: Hsl): string => rgbToHex(hslToRgb(hsl));

/** Relative luminance, for choosing readable text over a swatch. */
export const luminance = ({ r, g, b }: Rgb): number => {
  const lin = (v: number): number => {
    const n = v / 255;
    return n <= 0.04045 ? n / 12.92 : Math.pow((n + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
};

export const isDark = (hex: string): boolean => luminance(hexToRgb(hex)) < 0.35;

export const rgbaCss = (hex: string, alpha: number): string => {
  const { r, g, b } = hexToRgb(hex);
  return alpha >= 1 ? rgbToHex({ r, g, b }) : `rgba(${r},${g},${b},${alpha})`;
};

/** The document palette offered on a new drawing: a neutral ramp and a
 * spectrum, drawn from our own design tokens rather than any other product's
 * default palette. */
export const DEFAULT_PALETTE: readonly string[] = [
  "#ffffff",
  "#f2f4f6",
  "#dde1e6",
  "#b4bcc5",
  "#929ca8",
  "#5a646f",
  "#434c55",
  "#2f363d",
  "#1f242a",
  "#000000",
  "#f0434a",
  "#f0702f",
  "#f0a93c",
  "#efe048",
  "#9ccc54",
  "#58c45c",
  "#3fc6c0",
  "#3f8ef0",
  "#7a5ff0",
  "#d94fd0",
  "#8d2f33",
  "#8d4a1f",
  "#8d6b26",
  "#8c8530",
  "#5d7a33",
  "#357538",
  "#287874",
  "#27548d",
  "#48388d",
  "#822f7d",
];
