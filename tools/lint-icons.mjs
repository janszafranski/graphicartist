#!/usr/bin/env node
/* just a... GRAPHICSartist — icon lint. The checks in docs/ICONS.md §6, as code:
 *
 *   - every drawn element carries exactly one of b / a / bf / af
 *   - no fill class on an open subpath (renders nothing — silent failure)
 *   - no NaN / undefined / empty coordinate in any geometry
 *   - no duplicate names, and the index agrees with the files on disk
 *   - everything stays inside the 16x16 viewBox
 *
 * Run it after tools/build-icons.mjs. What it cannot check is whether two
 * icons share a silhouette; that needs the contact sheet and a pair of eyes.
 */

import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = join(dirname(fileURLToPath(import.meta.url)), '..');
const DIR = join(ROOT, 'assets', 'icons');

const TONES = ['b', 'a', 'bf', 'af'];
const FILL_CLASSES = ['bf', 'af'];
const files = readdirSync(DIR).filter((f) => f.endsWith('.svg') && f !== 'sprite.svg');
const index = JSON.parse(readFileSync(join(DIR, 'index.json'), 'utf8'));

const fails = [];
const warns = [];
const bad = (name, msg) => fails.push(`${name}: ${msg}`);
const warn = (name, msg) => warns.push(`${name}: ${msg}`);

for (const file of files) {
  const name = file.replace(/\.svg$/, '');
  const svg = readFileSync(join(DIR, file), 'utf8');
  const body = svg.replace(/<style>[\s\S]*?<\/style>/, '').replace(/<title>[\s\S]*?<\/title>/, '');
  const elements = [...body.matchAll(/<(path|rect|circle|polygon|ellipse|line)\b([^>]*)>/g)];

  if (elements.length === 0) bad(name, 'no drawn elements');
  if (elements.length > 9) warn(name, `${elements.length} elements — ICONS.md §7 says about eight is the limit`);

  for (const [, tag, attrs] of elements) {
    const cls = /class="([^"]*)"/.exec(attrs)?.[1]?.trim().split(/\s+/) ?? [];
    const tones = cls.filter((c) => TONES.includes(c));
    if (tones.length !== 1) bad(name, `<${tag}> has ${tones.length} tone classes (${cls.join(' ') || 'none'})`);

    if (/NaN|undefined|null/.test(attrs)) bad(name, `<${tag}> has a bad coordinate: ${attrs.trim()}`);

    // Bounds are only checkable where every number is an absolute coordinate.
    // Path data mixes relative deltas in, so it gets the NaN check only.
    if (tag !== 'path') {
      const nums = [...attrs.matchAll(/-?\d*\.?\d+/g)].map((m) => Number(m[0]));
      for (const v of nums) {
        if (!Number.isFinite(v)) bad(name, `<${tag}> has a coordinate that is not finite`);
        else if (v < -2 || v > 18) bad(name, `<${tag}> coordinate ${v} is outside the 16px box`);
      }
    }

    // A fill class on a path needs a closed subpath: every subpath must end in
    // z/Z, or the shape is a line with no stroke and draws nothing.
    if (tag === 'path' && tones.some((t) => FILL_CLASSES.includes(t))) {
      const d = /d="([^"]*)"/.exec(attrs)?.[1] ?? '';
      const subpaths = d.split(/(?=[Mm])/).filter((s) => s.trim());
      for (const sub of subpaths) {
        if (!/[zZ]\s*$/.test(sub.trim())) bad(name, `fill-class path has an open subpath: "${sub.trim()}"`);
      }
    }
  }

  if (!/viewBox="0 0 16 16"/.test(svg)) bad(name, 'viewBox is not 0 0 16 16');
  if (!/<title>[^<]+<\/title>/.test(svg)) bad(name, 'no <title>');
  if (!index.some((i) => i.name === name)) bad(name, 'missing from index.json');

  // §K's high-contrast mode collapses the accent tone onto the base one, so an
  // icon drawn *entirely* in the accent comes out as a flat silhouette of
  // itself — or, where the accent is the only thing distinguishing it from a
  // sibling, as a duplicate. ICONS.md rule 6 already says the base tone has to
  // carry the shape; this is that rule as a check rather than as prose.
  const classes = [...body.matchAll(/class="([^"]*)"/g)].flatMap((m) => m[1].trim().split(/\s+/));
  if (!classes.some((c) => c === 'b' || c === 'bf'))
    bad(name, 'every element is accent-toned — nothing is left in high contrast (ICONS.md §6)');
}

// --------------------------------- the tones themselves, in both themes ---
//
// §K's "high-contrast-safe icons" is two claims. The one above is about the
// drawing; this one is about the colours it is drawn in. An icon tone that
// does not stand off its own surface is unreadable however good the shape is,
// and the numbers are in spec/tokens.json where nothing was checking them.
//
// WCAG 2.1 SC 1.4.11 (non-text contrast) asks for 3:1. A 16px two-tone glyph
// is exactly what that criterion is about, so 3:1 is the floor here.
const tokens = JSON.parse(readFileSync(join(ROOT, 'spec', 'tokens.json'), 'utf8'));

const channel = (hex) => {
  const n = parseInt(hex.slice(1), 16);
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255].map((v) => {
    const c = v / 255;
    return c <= 0.03928 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4;
  });
};
const luminance = (hex) => {
  const [r, g, b] = channel(hex);
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
};
const contrast = (a, b) => {
  const [hi, lo] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (hi + 0.05) / (lo + 0.05);
};

const MIN_CONTRAST = 3;
let worstContrast = { ratio: Infinity, what: '' };
for (const theme of ['light', 'dark']) {
  const t = { ...tokens.shared, ...tokens.themes[theme] };
  // The surfaces an icon is actually drawn on: the toolbars and the tool
  // column are chrome, the panels are raised.
  for (const surface of ['surface-chrome', 'surface-raised']) {
    for (const tone of ['icon-base', 'icon-accent', 'icon-base-active', 'icon-accent-active']) {
      const fg = t[tone];
      const bg = t[surface];
      if (typeof fg !== 'string' || !fg.startsWith('#')) {
        bad(tone, `is not a hex colour in the ${theme} theme: ${fg}`);
        continue;
      }
      if (typeof bg !== 'string' || !bg.startsWith('#')) {
        bad(surface, `is not a hex colour in the ${theme} theme: ${bg}`);
        continue;
      }
      const ratio = contrast(fg, bg);
      if (ratio < worstContrast.ratio)
        worstContrast = { ratio, what: `${tone} on ${surface}, ${theme}` };
      if (ratio < MIN_CONTRAST) {
        bad(
          `${tone} on ${surface}`,
          `${ratio.toFixed(2)}:1 in the ${theme} theme — WCAG 1.4.11 asks for ${MIN_CONTRAST}:1`,
        );
      }
    }
  }
}

const seen = new Set();
for (const i of index) {
  if (seen.has(i.name)) bad(i.name, 'duplicate name in index.json');
  seen.add(i.name);
  if (!files.includes(`${i.name}.svg`)) bad(i.name, 'in index.json but has no SVG');
  if (!i.label) bad(i.name, 'no label');
}

for (const f of fails) console.log(`FAIL  ${f}`);
for (const w of warns) console.log(`warn  ${w}`);
console.log(
  fails.length === 0
    ? `icon lint: ${files.length}/${files.length} pass — tightest tone contrast ` +
        `${worstContrast.ratio.toFixed(2)}:1 (${worstContrast.what})`
    : `icon lint: ${fails.length} failure(s) over ${files.length} icons`,
);
process.exit(fails.length ? 1 : 0);
