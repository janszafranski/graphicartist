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

// Strip comments, then take every `selector { decls }` rule. The two @media
// blocks are the High-DPI and reduced-motion overrides, and they are kept
// *apart* from the base scope rather than folded into it: the app decides when
// each applies, which it cannot do if the override has already overwritten the
// value it is an override of.
//
// They used to be folded in, silently. The regex below only refuses an `@` in
// a *selector*, and `@media (…) { :root { --hairline: 2px; } }` puts its inner
// `:root` where that test cannot see the wrapper — so `--hairline` shipped as 2
// at every scale, which is two-pixel borders on a 100% display, and `--dur-1`
// and `--dur-2` shipped as `0ms` for everybody. That is the whole of what
// DESIGN-TOKENS §2 means by "never scale a border", inverted.
const css = readFileSync(SRC, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');

/** Each @media block's own declarations, with the block removed from the text
 *  the base/theme pass then reads. Keyed by the override name the app knows it
 *  by, which is matched on the condition rather than on block order. */
const overrideFor = (condition) =>
  /min-resolution/.test(condition)
    ? 'hidpi'
    : /prefers-reduced-motion/.test(condition)
      ? 'reducedMotion'
      : null;

const overrides = {};
const flat = css.replace(/@media([^{]*)\{((?:[^{}]*\{[^{}]*\})*)[^{}]*\}/g, (_, cond, body) => {
  const key = overrideFor(cond);
  if (!key) {
    problems.push(`@media(${cond.trim()}) is not an override this build knows about`);
    return '';
  }
  overrides[key] ??= {};
  for (const d of body.matchAll(/--([\w-]+)\s*:\s*([^;]+);/g))
    overrides[key][d[1]] = d[2].trim().replace(/\s+/g, ' ');
  return '';
});

const blocks = { base: {}, light: {}, dark: {} };
for (const m of flat.matchAll(/([^{}@]+)\{([^{}]*)\}/g)) {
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

// An override of a token that does not exist is a typo, and one that is
// identical to the base value is dead weight pretending to be a rule.
for (const [key, decls] of Object.entries(overrides)) {
  for (const [name, raw] of Object.entries(decls)) {
    if (!(name in blocks.base)) problems.push(`${key} overrides --${name}, which is not defined`);
    else if (blocks.base[name] === raw)
      problems.push(`${key}'s --${name} is the same as the base value (${raw})`);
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
  // DESIGN-TOKENS §2's two conditional scopes, as data rather than as a value
  // already applied. `hidpi` is applied by Tokens::px() at and above 150%;
  // `reducedMotion` has no consumer in the app yet and is here so that the
  // next one reads it instead of re-deriving it.
  overrides: Object.fromEntries(
    Object.entries(overrides).map(([key, decls]) => [
      key,
      Object.fromEntries(
        Object.entries(decls).map(([name, raw]) => [name, asNumber(resolveValue(raw, 'light'))]),
      ),
    ]),
  ),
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
