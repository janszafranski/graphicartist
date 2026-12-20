#!/usr/bin/env node
/* just a... GRAPHICartist — the radius vocabulary is shared, so hold it.
 *
 *   node tools/check-metrics.mjs
 *
 * `spec/shared-metrics.json` is one table committed **byte-identical** to this
 * repository, `pagedesigner` and `just-a-collection-of-apps` (JAN-871). This
 * holds every place this build states one of its rows against it.
 *
 * Why the numbers left this repository
 * ------------------------------------
 * They had drifted with nothing looking. A control was 6 in the Python suite,
 * 3 in PAGEdesigner and **4 here**; a dialog was 6, 6 and **8**. So the same
 * button and the same dialog were three shapes across three applications Jan
 * runs side by side, while the colour half of JAN-204 had already converged on
 * one 6% ladder and twenty identical `QPalette` roles. Three green guards in
 * three repositories is exactly how that survived — a value this file could
 * have checked against `docs/DESIGN-TOKENS.md` all along and agreed with,
 * because the document was wrong in the same direction as the code.
 *
 * So this file deliberately does **not** know what a radius is. Every number it
 * compares against comes out of the shared table, and `--table` over in
 * `just-a-collection-of-apps` prints it.
 *
 * What it checks
 * --------------
 *   1. `mockups/tokens.css` — the canonical copy — states each shared row at
 *      the shared value.
 *   2. `spec/tokens.json`, generated from that CSS, agrees. A stale
 *      regeneration is the one way the CSS can be right and the window wrong.
 *   3. `docs/DESIGN-TOKENS.md` §5.2 — what a person reads — agrees too.
 *   4. `app.qss` never writes `%{radius-pill}`. Qt drops a radius above half
 *      the box instead of clamping it, so a literal 999 draws a rectangle; a
 *      pill is `%{pill-<metric>}`, which resolves through `Tokens::pill()`.
 *   5. Every `%{pill-<metric>}` in `app.qss` names a box `Tokens.cpp` can
 *      actually resolve, so a typo is a build-time fault and not a square
 *      corner nobody notices.
 *
 * What it cannot check is that the *other two* repositories still carry the
 * same table — nothing in one checkout can see another. That is
 * `just-a-collection-of-apps`' `tools/check-metrics.py --ga DIR --pd DIR`, and
 * it is the half that catches somebody editing the table in one place.
 */
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const TABLE = 'spec/shared-metrics.json';
const CSS = 'mockups/tokens.css';
const DOC = 'docs/DESIGN-TOKENS.md';
const GEN = 'spec/tokens.json';
const QSS = 'app/resources/app.qss';
const CPP = 'app/src/Tokens.cpp';

const read = (f) => readFileSync(resolve(ROOT, f), 'utf8');
const problems = [];

const table = JSON.parse(read(TABLE));
const spelling = table.spellings.graphicartist;
if (!spelling) {
  console.error(`metrics: ${TABLE} has no \`graphicartist\` column`);
  process.exit(1);
}
/** row name -> the px the table says, for the rows this build spells. */
const want = new Map(
  Object.keys(spelling).map((row) => [row, table.metrics[row].px]),
);
/** this build's own token name -> row name. */
const row = new Map(Object.entries(spelling).map(([r, name]) => [name, r]));

const state = (where, name, got) => {
  const r = row.get(name);
  if (got !== want.get(r)) {
    problems.push(
      `${where} states ${name} = ${got}, and ${TABLE} says ${r} is ${want.get(r)}`,
    );
  }
};

// 1. mockups/tokens.css — the base :root only. An @media block states the same
//    name again at a different value on purpose (--hairline is 2 above
//    1.5dppx), so reading the last match would read an override as the value.
const css = read(CSS).split('@media')[0];
for (const name of row.keys()) {
  const m = css.match(new RegExp(`^\\s*${name}\\s*:\\s*(\\d+)px\\s*;`, 'm'));
  if (!m) problems.push(`${CSS} does not state ${name}`);
  else state(CSS, name, Number(m[1]));
}

// 2. spec/tokens.json, generated from that CSS by tools/build-tokens.mjs.
const shared = JSON.parse(read(GEN)).shared ?? {};
for (const name of row.keys()) {
  const got = shared[name.slice(2)];
  if (typeof got !== 'number') {
    problems.push(`${GEN} has no ${name} — re-run node tools/build-tokens.mjs`);
  } else {
    state(GEN, name, got);
  }
}

// 3. docs/DESIGN-TOKENS.md §5.2 — `| `--radius` | 6 | buttons, … |`.
const doc = read(DOC);
for (const name of row.keys()) {
  const m = doc.match(new RegExp(`^\\|\\s*\`${name}\`\\s*\\|\\s*(\\d+)\\s*\\|`, 'm'));
  if (!m) problems.push(`${DOC} does not state ${name} in a token table`);
  else state(DOC, name, Number(m[1]));
}

// 4 and 5. The pill reaches the stylesheet as a clamp or not at all.
const qss = read(QSS);
qss.split('\n').forEach((line, i) => {
  if (/^\s*(\/\*|\*)/.test(line)) return;         // a comment may name it
  if (line.includes('%{radius-pill}')) {
    problems.push(
      `${QSS}:${i + 1}: %{radius-pill} written out — Qt drops a radius above ` +
        'half the box rather than clamping it, so 999 draws a rectangle. ' +
        'A pill is %{pill-<metric>}, which goes through Tokens::pill().',
    );
  }
});

/* Which boxes `Tokens.cpp` can answer for: `scroll-rest` is special-cased in
 * `pillBox()` because the thumb at rest is a derivation and not a token, and
 * anything else has to be a numeric token in the spec. */
const special = [...read(CPP).matchAll(/metric == QLatin1String\("([\w-]+)"\)/g)]
  .map((m) => m[1]);
for (const m of qss.matchAll(/%\{pill-([\w-]+)\}/g)) {
  const box = m[1];
  if (!special.includes(box) && typeof shared[box] !== 'number') {
    problems.push(
      `${QSS}: %{pill-${box}} names a box that is neither a numeric token nor ` +
        `one of ${CPP}'s derived ones (${special.join(', ') || 'none'}) — ` +
        'it would resolve to 0 and draw a square corner',
    );
  }
}

// ------------------------------------------------------------------ done ---

if (problems.length) {
  console.error(`metrics: ${problems.length} problem(s)`);
  for (const p of problems) console.error(`  ${p}`);
  console.error(
    `\nOne radius vocabulary across the three builds (JAN-871). The values are in` +
      `\n${TABLE}, which is the same bytes in this repository, pagedesigner and` +
      `\njust-a-collection-of-apps; that repository's tools/check-metrics.py --table` +
      `\nprints it with each build's own spelling.`,
  );
  process.exit(1);
}
const pills = new Set([...qss.matchAll(/%\{pill-([\w-]+)\}/g)].map((m) => m[1]));
console.log(
  `metrics: OK — ${want.size} shared metric(s) agree across ${CSS}, ${GEN} and ` +
    `${DOC}, and ${pills.size} pill box(es) resolve`,
);
