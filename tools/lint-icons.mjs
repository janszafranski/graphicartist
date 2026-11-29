#!/usr/bin/env node
/* just a... ILLUSTRATION — icon lint. The checks in docs/ICONS.md §6, as code:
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
    ? `icon lint: ${files.length}/${files.length} pass`
    : `icon lint: ${fails.length} failure(s) over ${files.length} icons`,
);
process.exit(fails.length ? 1 : 0);
