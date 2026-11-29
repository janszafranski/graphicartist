#!/usr/bin/env node
// Flattens mockups/tokens.css into spec/tokens.json for consumers that cannot
// resolve CSS custom properties — i.e. the native app.
//
//   node tools/build-tokens.mjs          build
//   node tools/build-tokens.mjs --check  verify only, no write
//
// Every `var(--x, fallback)` chain is resolved to a literal, per theme, so the
// app never has to understand CSS. docs/DESIGN-TOKENS.md stays the source of
// truth and mockups/tokens.css its machine-readable copy; this is a third
// projection of the same numbers, never a place to change them.

import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SRC = resolve(ROOT, 'mockups/tokens.css');
const OUT = resolve(ROOT, 'spec/tokens.json');

const checkOnly = process.argv.includes('--check');
const problems = [];

// ------------------------------------------------------------------ parse ---

// Strip comments, then take every top-level `selector { decls }` rule. @media
// blocks are High-DPI and reduced-motion overrides; the app handles both itself.
const css = readFileSync(SRC, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');

const blocks = { base: {}, light: {}, dark: {} };
for (const m of css.matchAll(/([^{}@]+)\{([^{}]*)\}/g)) {
  const selector = m[1].trim();
  const target = /data-theme="dark"/.test(selector)
    ? 'dark'
    : /data-theme="light"/.test(selector)
      ? 'light'
      : 'base';
  for (const d of m[2].matchAll(/--([\w-]+)\s*:\s*([^;]+);/g)) {
    blocks[target][d[1]] = d[2].trim().replace(/\s+/g, ' ');
  }
}

// ---------------------------------------------------------------- resolve ---

/** Resolve `var(--x, fb)` against the theme scope, then the base scope. */
function resolveValue(value, theme, trail = []) {
  return value.replace(/var\(\s*--([\w-]+)\s*(?:,\s*([^()]*?)\s*)?\)/g, (_, name, fallback) => {
    if (trail.includes(name)) {
      problems.push(`cyclic token --${name} (${trail.join(' -> ')})`);
      return fallback ?? 'transparent';
    }
    const raw = blocks[theme][name] ?? blocks.base[name];
    if (raw !== undefined) return resolveValue(raw, theme, [...trail, name]);
    if (fallback !== undefined) return resolveValue(fallback, theme, trail);
    problems.push(`--${name} is referenced but never defined`);
    return 'transparent';
  });
}

/** "22px" -> 22. Anything else stays a string. */
const asNumber = (v) => (/^-?\d+(\.\d+)?px$/.test(v) ? Number(v.slice(0, -2)) : v);

function flatten(theme) {
  const out = {};
  for (const name of Object.keys({ ...blocks.base, ...blocks[theme] })) {
    const raw = blocks[theme][name] ?? blocks.base[name];
    out[name] = asNumber(resolveValue(raw, theme));
  }
  return out;
}

// A token declared in one theme block and not the other resolves to nothing in
// the theme that lacks it. The CSS mockups hide that — they fall back to the
// `:root` value — but a consumer reading the JSON gets an undefined colour, so
// it is an error here.
for (const [theme, other] of [
  ['light', 'dark'],
  ['dark', 'light'],
]) {
  for (const name of Object.keys(blocks[theme])) {
    if (!(name in blocks[other]) && !(name in blocks.base))
      problems.push(`--${name} is defined for ${theme} but not for ${other}`);
  }
}

const light = flatten('light');
const dark = flatten('dark');

// Metrics and type are theme-independent by construction. Anything that differs
// between the two themes is a colour or a shadow and belongs in `themes`.
const shared = {};
const themed = { light: {}, dark: {} };
for (const name of Object.keys(light)) {
  if (light[name] === dark[name]) shared[name] = light[name];
  else {
    themed.light[name] = light[name];
    themed.dark[name] = dark[name];
  }
}

for (const [name, v] of Object.entries(shared)) {
  if (typeof v === 'string' && v.includes('var(')) problems.push(`--${name} left unresolved: ${v}`);
}

const spec = {
  $generatedBy: 'tools/build-tokens.mjs',
  $source: 'mockups/tokens.css (canonical prose: docs/DESIGN-TOKENS.md)',
  $note: 'Generated. Edit the CSS and re-run the build; never hand-edit this file.',
  scale: '100%',
  shared,
  themes: themed,
};

// ----------------------------------------------------------------- report ---

for (const p of problems) console.log(`FAIL  ${p}`);
console.log(
  `${Object.keys(shared).length} shared tokens · ` +
    `${Object.keys(themed.light).length} per-theme tokens · light + dark`,
);

if (problems.length === 0 && !checkOnly) {
  mkdirSync(dirname(OUT), { recursive: true });
  writeFileSync(OUT, JSON.stringify(spec, null, 2) + '\n');
  console.log('wrote spec/tokens.json');
}
console.log(problems.length === 0 ? 'tokens: OK' : `tokens: ${problems.length} problem(s)`);
process.exit(problems.length === 0 ? 0 : 1);
