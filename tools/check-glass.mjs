#!/usr/bin/env node
/* just a... GRAPHICartist — the glass table is PAGEdesigner's, so hold it.
 *
 *   node tools/check-glass.mjs                 this checkout on its own
 *   node tools/check-glass.mjs --pd DIR        and against PAGEdesigner at DIR
 *
 * Jan chose the glass look by eye on PAGEdesigner (JAN-1134) and asked for the
 * same glass in this application (30 December 2026, JAN-1137). So the table is
 * not ours to tune: `spec/glass-tokens.json` carries PAGEdesigner's `glass`
 * object from its `spec/tokens.json`, value for value.
 *
 * What it checks
 * --------------
 *   1. `spec/glass-tokens.json` has both themes, the same tokens in each, and
 *      every row a tint (`#rrggbb` or a colour token this build defines) and a
 *      solidity from 0 to 1.
 *   2. `docs/DESIGN-TOKENS.md` §3.11 — what a person reads — states every row
 *      at the same tints and solidities.
 *   3. Every `%{glass-…}` in `app/resources/glass.qss` names a row, and no row
 *      names `--page`: the drawing page is solid paper in both modes.
 *   4. With `--pd DIR`: PAGEdesigner's `spec/tokens.json` `glass` object is
 *      the same as ours, row for row and field for field.
 *
 * (4) is the half that catches one application's glass being changed and not
 * the other's. Nothing in one checkout can see the other, so it needs the path.
 */
import { readFileSync, existsSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { isDeepStrictEqual } from 'node:util';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const TABLE = 'spec/glass-tokens.json';
const DOC = 'docs/DESIGN-TOKENS.md';
const QSS = 'app/resources/glass.qss';
const POPUPS_QSS = 'app/resources/glass-popups.qss'; // JAN-1156
const TOKENS = 'spec/tokens.json';

const problems = [];
const fail = (where, what) => problems.push(`${where}: ${what}`);
const read = (rel) => readFileSync(resolve(ROOT, rel), 'utf8');

const glass = JSON.parse(read(TABLE)).glass ?? {};
const tokens = JSON.parse(read(TOKENS));

// ---------------------------------------------------------------- 1. table ---
const themes = ['light', 'dark'];
for (const t of themes)
    if (!glass[t] || !Object.keys(glass[t]).length) fail(TABLE, `no ${t} glass`);
const names = Object.keys(glass.light ?? {});
if (!isDeepStrictEqual(names.slice().sort(), Object.keys(glass.dark ?? {}).sort()))
    fail(TABLE, 'light and dark name different tokens');
for (const t of themes) {
    for (const [name, row] of Object.entries(glass[t] ?? {})) {
        if (!name.startsWith('--glass-')) fail(TABLE, `${name}: a glass token is named --glass-<layer>`);
        const tint = String(row.tint ?? '');
        if (tint.startsWith('--')) {
            const known = (tokens.themes?.[t] ?? {})[tint.slice(2)] ?? tokens.shared?.[tint.slice(2)];
            if (known === undefined) fail(TABLE, `${t} ${name}: tint ${tint} is not a token here`);
            if (tint === '--page') fail(TABLE, `${t} ${name}: the page is never glass`);
        } else if (!/^#[0-9a-f]{6}$/i.test(tint)) {
            fail(TABLE, `${t} ${name}: tint ${JSON.stringify(tint)} is neither #rrggbb nor a token`);
        }
        if (!(typeof row.solidity === 'number' && row.solidity >= 0 && row.solidity <= 1))
            fail(TABLE, `${t} ${name}: solidity ${row.solidity} is not from 0 to 1`);
    }
}

// ------------------------------------------------------------ 2. the doc ---
// | `--glass-sheet` | `#f6f0fa` | `0.45` | `#181320` | `0.25` | region |
const doc = read(DOC);
const section = doc.split(/^### 3\.11 /m)[1]?.split(/^### /m)[0] ?? '';
if (!section) fail(DOC, 'no §3.11 Glass section');
const rows = new Map();
for (const m of section.matchAll(/^\|\s*`(--glass-[a-z-]+)`\s*\|\s*`([^`]+)`\s*\|\s*`([^`]+)`\s*\|\s*`([^`]+)`\s*\|\s*`([^`]+)`\s*\|/gm))
    rows.set(m[1], { light: [m[2], Number(m[3])], dark: [m[4], Number(m[5])] });
for (const name of names) {
    const row = rows.get(name);
    if (!row) { fail(DOC, `§3.11 has no row for ${name}`); continue; }
    for (const t of themes) {
        const want = glass[t][name];
        const [tint, solidity] = row[t];
        if (tint.toLowerCase() !== String(want.tint).toLowerCase() || solidity !== want.solidity)
            fail(DOC, `§3.11 says ${name} is ${tint} at ${solidity} in ${t}; ${TABLE} says ${want.tint} at ${want.solidity}`);
    }
}
for (const name of rows.keys())
    if (!names.includes(name)) fail(DOC, `§3.11 has a row for ${name}, which ${TABLE} does not`);

// ------------------------------------------------------------ 3. the qss ---
for (const file of [QSS, POPUPS_QSS]) {
    if (existsSync(resolve(ROOT, file))) {
        const qss = read(file).replace(/\/\*[\s\S]*?\*\//g, '');
        for (const m of qss.matchAll(/%\{(glass-[a-z-]+)\}/g))
            if (!names.includes(`--${m[1]}`)) fail(file, `%{${m[1]}} is not in ${TABLE}`);
    } else {
        fail(file, 'missing');
    }
}

// ------------------------------------------------------ 4. PAGEdesigner ---
const at = process.argv.indexOf('--pd');
if (at > 0) {
    const dir = process.argv[at + 1];
    const theirs = JSON.parse(readFileSync(resolve(dir ?? '', 'spec/tokens.json'), 'utf8')).glass;
    if (!theirs) {
        fail(`${dir}/spec/tokens.json`, 'has no glass object');
    } else {
        for (const t of themes) {
            const all = new Set([...Object.keys(glass[t] ?? {}), ...Object.keys(theirs[t] ?? {})]);
            for (const name of all) {
                const ours = glass[t]?.[name];
                const pd = theirs[t]?.[name];
                if (!isDeepStrictEqual(ours, pd))
                    fail('PAGEdesigner', `${t} ${name}: ours ${JSON.stringify(ours)}, PAGEdesigner's ${JSON.stringify(pd)}`);
            }
        }
    }
}

if (problems.length) {
    console.error(`check-glass: ${problems.length} problem(s)`);
    for (const p of problems) console.error(`  ${p}`);
    process.exit(1);
}
console.log(`check-glass: ${names.length} glass tokens in two themes agree across ${TABLE}, ${DOC} §3.11, ${QSS}, ${POPUPS_QSS}`
    + (at > 0 ? ` and PAGEdesigner (${process.argv[at + 1]})` : ''));
