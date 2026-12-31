#!/usr/bin/env node
/* just a... GRAPHICartist — "Follow desktop" says what it does.
 *
 * The default theme takes the chrome's colours from the desktop's own
 * QPalette (docs/DESIGN-TOKENS.md §3.9). That mapping lives in two places
 * that have to agree: the table in the document, which is what anyone reads,
 * and `kDesktop[]` in app/src/Tokens.cpp, which is what the window is painted
 * from. Neither is visible in the other's diff — and the colours of a C++
 * application are not visible in *any* diff; a mapping that quietly resolved
 * `--border` from the wrong role would look exactly like a build that worked
 * until someone put the two windows side by side.
 *
 * So this is the same kind of check as tools/check-app-name.mjs: the thing is
 * held rather than remembered. It fails when
 *
 *   1. the document and the code map a token to different roles, or one of
 *      them has an entry the other does not;
 *   2. a code entry names a role it does not actually read;
 *   3. a colour token exists that is in neither table — new tokens have to be
 *      classified, as following the desktop or as keeping their own ink, and
 *      "nobody said" is not one of the two;
 *   4. a table names a token that does not exist;
 *   5. a chrome colour is written as a literal where it should be a token.
 *
 * The literal scan (5) is deliberately two files and not the whole tree. The
 * rest of app/src/ draws *documents* — a sample drawing's blue ball, a style
 * preset's drop shadow, the ink a new stroke starts life in — and those are
 * the artwork's colours, not the chrome's. app.qss and ModernStyle.cpp are
 * where the chrome's colours are, and between them they are the whole of it.
 */
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const DOC = 'docs/DESIGN-TOKENS.md';
const CODE = 'app/src/Tokens.cpp';
const TOKENS = 'spec/tokens.json';
const read = (f) => readFileSync(resolve(ROOT, f), 'utf8');

const problems = [];

/* Every role a QPalette has, and the "Disabled X" form for the disabled group.
 * A role spelled wrongly in the document would otherwise be a role nobody
 * notices is not there: QPalette has no `Border` and no `Accent`. */
const ROLES = new Set([
  'Window', 'WindowText', 'Base', 'AlternateBase', 'ToolTipBase', 'ToolTipText',
  'PlaceholderText', 'Text', 'Button', 'ButtonText', 'BrightText', 'Light',
  'Midlight', 'Dark', 'Mid', 'Shadow', 'Highlight', 'HighlightedText',
  'Link', 'LinkVisited', 'Accent',
]);

/** The QPalette identifiers a resolver for `role` has to read. */
function identifiers(role) {
  const parts = role.split(/\s+/);
  return parts.map((p) => `QPalette::${p}`);
}

function roleIsReal(role) {
  const parts = role.split(/\s+/);
  if (parts.length === 2 && parts[0] === 'Disabled') return ROLES.has(parts[1]);
  return parts.length === 1 && ROLES.has(parts[0]);
}

// ------------------------------------------------------------- the tables ---

/** The §3.9 mapping as the document states it: token -> role, in order. */
function docMapping(md) {
  const section = md.match(/### 3\.9 [^\n]*\n([\s\S]*?)\n### /);
  if (!section) {
    problems.push(`${DOC}: §3.9 "Following the desktop" is gone`);
    return [];
  }
  const out = [];
  for (const line of section[1].split('\n')) {
    const m = line.match(/^\|\s*`--([\w-]+)`\s*\|\s*`([^`]+)`\s*\|/);
    if (m) out.push({ token: m[1], role: m[2] });
  }
  return out;
}

/** The §3.10 list of tokens that keep their baked value. */
function docKept(md) {
  // Up to §3.11, which is the glass table: a layer only the glass window wears,
  // never a token the palette or the baked sets resolve (JAN-1137).
  const section = md.match(/### 3\.10 [^\n]*\n([\s\S]*?)\n(?:---|## |### 3\.11 )/);
  if (!section) {
    problems.push(`${DOC}: §3.10 "What keeps its own ink" is gone`);
    return [];
  }
  const out = [];
  for (const line of section[1].split('\n')) {
    if (!line.startsWith('|')) continue;
    const first = line.split('|')[1] ?? '';
    for (const m of first.matchAll(/`--([\w-]+)`/g)) out.push(m[1]);
  }
  return out;
}

/** The same mapping as the code holds it, with the body of each entry so that
 *  the role it claims can be checked against the role it reads. */
function codeMapping(cpp) {
  const block = cpp.match(/const DesktopColour kDesktop\[\] = \{([\s\S]*?)\n\};/);
  if (!block) {
    problems.push(`${CODE}: kDesktop[] is gone — that is the table §3.9 describes`);
    return [];
  }
  const entries = [...block[1].matchAll(/\{"([\w-]+)",\s*"([^"]+)",/g)];
  return entries.map((m, i) => ({
    token: m[1],
    role: m[2],
    body: block[1].slice(m.index, i + 1 < entries.length ? entries[i + 1].index : undefined),
  }));
}

const md = read(DOC);
const cpp = read(CODE);
const doc = docMapping(md);
const kept = docKept(md);
const code = codeMapping(cpp);

// 1. the document and the code, entry by entry and in the same order.
const docNames = doc.map((d) => d.token);
const codeNames = code.map((c) => c.token);
for (const token of codeNames)
  if (!docNames.includes(token))
    problems.push(`--${token} is mapped in ${CODE} and absent from ${DOC} §3.9`);
for (const token of docNames)
  if (!codeNames.includes(token))
    problems.push(`--${token} is in ${DOC} §3.9 and not mapped in ${CODE}`);
for (const entry of code) {
  const stated = doc.find((d) => d.token === entry.token);
  if (stated && stated.role !== entry.role) {
    problems.push(
      `--${entry.token}: ${DOC} says ${stated.role}, ${CODE} says ${entry.role}`,
    );
  }
}
if (
  docNames.length === codeNames.length &&
  docNames.some((name, i) => name !== codeNames[i]) &&
  !problems.length
) {
  problems.push(
    `${DOC} §3.9 lists the tokens in a different order than ${CODE} — the table is ` +
      'read against the code, so the two orders have to be one order',
  );
}

// 2. a resolver has to read the role its row claims.
for (const entry of code) {
  if (!roleIsReal(entry.role)) {
    problems.push(`--${entry.token}: "${entry.role}" is not a QPalette role`);
    continue;
  }
  for (const id of identifiers(entry.role)) {
    if (!entry.body.includes(id))
      problems.push(`--${entry.token} claims ${entry.role} and never reads ${id}`);
  }
}

// 3 and 4. every colour token is classified, once, and every classified token
//          exists. A colour is a token whose value is one — `--theme-name` is
//          a word and `--elev-1` is a shadow, and neither is painted with.
const tokens = JSON.parse(read(TOKENS));
const theme = tokens.themes.light;
const known = new Set([...Object.keys(theme), ...Object.keys(tokens.shared)]);
const isColour = (v) => typeof v === 'string' && /^(#|rgba?\()/.test(v);

for (const [name, value] of Object.entries(theme)) {
  if (!isColour(value)) continue;
  const followed = codeNames.includes(name);
  const baked = kept.includes(name);
  if (followed && baked)
    problems.push(`--${name} is in both §3.9 and §3.10 — it cannot be both`);
  if (!followed && !baked) {
    problems.push(
      `--${name} is a colour and neither §3.9 nor §3.10 says what happens to it ` +
        'when the application follows the desktop',
    );
  }
}
for (const name of [...docNames, ...kept])
  if (!known.has(name)) problems.push(`--${name} is in ${DOC} §3.9/§3.10 and in no token file`);

// --------------------------------------------------- 5. chrome literals ---

/* app.qss: every colour is a %{token} reference. The exception is the help
 * window, and it is an exception on purpose — the guide is a white page in
 * both themes because a manual reads as a document, and a document is not
 * re-skinned by the application it came from. Named here so that it stays the
 * only one. */
const QSS_EXEMPT = /QTextBrowser#help/;
const qss = read('app/resources/app.qss');
let rule = '';
qss.split('\n').forEach((line, i) => {
  if (/^[^\s/*].*[,{]\s*$/.test(line)) rule = line;
  const m = line.match(/#[0-9a-fA-F]{3,8}\b|rgba?\([^)]*\)/);
  if (!m || /^\s*\/?\*/.test(line) || /url\(/.test(line)) return;
  if (QSS_EXEMPT.test(rule)) return;
  problems.push(
    `app/resources/app.qss:${i + 1}: the colour ${m[0]} written out — ` +
      'every colour in the stylesheet is a %{token}, which is what lets the ' +
      'whole window follow the desktop',
  );
});

/* ModernStyle paints the glyphs a stylesheet cannot — a tick, a chevron, a
 * branch marker — and it paints them from tokens. One literal here is one
 * glyph that stays its old colour on every desktop and in the dark theme. */
read('app/src/ModernStyle.cpp')
  .split('\n')
  .forEach((line, i) => {
    const m = line.match(/QColor\(\s*(?:0x|[0-9])|"#[0-9a-fA-F]{3,8}"/);
    if (m && !/^\s*(\/\/|\*)/.test(line)) {
      problems.push(
        `app/src/ModernStyle.cpp:${i + 1}: a colour built by hand — ` +
          'the style paints from tokens, like the stylesheet it shares a window with',
      );
    }
  });

// ------------------------------------------------------------------ done ---

if (problems.length) {
  console.error(`theme: ${problems.length} problem(s)`);
  for (const p of problems) console.error(`  ${p}`);
  process.exit(1);
}
console.log(
  `theme: OK — ${code.length} tokens follow the desktop, ${kept.length} keep their own ink, ` +
    'and the document and the code say the same thing about every one of them',
);
