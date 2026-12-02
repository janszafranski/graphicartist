#!/usr/bin/env node
/* Every bundled font has to carry a licence that lets us ship it, and the
 * attribution has to name every family we actually ship.
 *
 *   node tools/check-fonts.mjs
 *
 * `assets/fonts/` is the one place in this repository where a binary file of
 * somebody else's making is compiled into the application, so it is the one
 * place where docs/CLEAN-ROOM.md's "nothing of unknown provenance" can be
 * broken by dropping a file into a directory. A README is not a guard against
 * that: a face added next week is shipped by the glob in app/CMakeLists.txt
 * whether or not anyone edits the attribution.
 *
 * So the licence is read from each font's own `name` table — ids 13 (License
 * Description) and 14 (License Info URL), the two fields the foundry fills in
 * — rather than from our notes about it, and README.txt is checked against the
 * families that are really there.
 */
import { readFileSync, readdirSync } from 'node:fs';
import { resolve, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const DIR = resolve(ROOT, 'assets/fonts');
const README = join(DIR, 'README.txt');

/** Licences that permit redistribution inside a binary, as they are spelled in
 *  a `name` table. Matched case-insensitively against ids 13 and 14 together,
 *  because some faces put the licence in the URL and leave the description
 *  empty. */
const ALLOWED = [
  { label: 'OFL-1.1', patterns: ['sil open font license', 'sil openfont license', 'open font license', 'scripts.sil.org/ofl', 'openfontlicense'] },
  { label: 'Apache-2.0', patterns: ['apache license', 'apache.org/licenses'] },
];

/** A face whose file carries no licence string at all, with the evidence for
 *  shipping it anyway. One entry, and a new one needs the same sentence: this
 *  list is the clean-room exception register, not a convenience. */
const NO_STRING_IN_FILE = new Map([
  ['Monoton', 'published under OFL-1.1 by the Google Fonts project; this build of the file omits name ids 13 and 14'],
]);

/* ------------------------------------------------------- the name table --- */

const u16 = (b, o) => b.readUInt16BE(o);
const u32 = (b, o) => b.readUInt32BE(o);

/** @returns {Map<number,string>} name id -> string, first spelling wins. */
function readNames(file) {
  const b = readFileSync(file);
  const tables = new Map();
  for (let i = 0, n = u16(b, 4); i < n; ++i) {
    const at = 12 + i * 16;
    tables.set(b.toString('latin1', at, at + 4), { offset: u32(b, at + 8), length: u32(b, at + 12) });
  }
  const name = tables.get('name');
  if (!name) throw new Error('no name table');
  const base = name.offset;
  const count = u16(b, base + 2);
  const storage = base + u16(b, base + 4);
  const out = new Map();
  for (let i = 0; i < count; ++i) {
    const at = base + 6 + i * 12;
    const platform = u16(b, at);
    const id = u16(b, at + 6);
    const length = u16(b, at + 8);
    const offset = u16(b, at + 10);
    if (out.has(id)) continue;
    const raw = b.subarray(storage + offset, storage + offset + length);
    out.set(id, platform === 3 ? raw.swap16().toString('utf16le') : raw.toString('latin1'));
  }
  return out;
}

/** Typographic family (id 16) if the face has one, else the family Qt would
 *  show (id 1). Trailing space intended or not, it is trimmed: it is not part
 *  of the name anyone reads. */
const familyOf = (names) => (names.get(16) || names.get(1) || '').trim();

/** True when the font has an `fvar` table, i.e. it is a variable font and Qt
 *  will register its default instance rather than one weight per file. */
function isVariable(file) {
  const b = readFileSync(file);
  for (let i = 0, n = u16(b, 4); i < n; ++i) {
    if (b.toString('latin1', 12 + i * 16, 16 + i * 16) === 'fvar') return true;
  }
  return false;
}

/* --------------------------------------------------------------- check --- */

const problems = [];
const files = readdirSync(DIR).filter((f) => /\.(ttf|otf)$/i.test(f)).sort();
if (files.length === 0) problems.push(`${DIR} has no fonts in it.`);

const families = new Map(); // family -> licence label
const variable = [];

for (const file of files) {
  let names;
  try {
    names = readNames(join(DIR, file));
  } catch (e) {
    problems.push(`${file}: ${e.message} — this is not a font Qt can register.`);
    continue;
  }
  const family = familyOf(names);
  if (!family) {
    problems.push(`${file}: no family name, so it cannot be offered in a picker.`);
    continue;
  }
  if (isVariable(join(DIR, file))) variable.push(family);

  const declared = `${names.get(13) ?? ''} ${names.get(14) ?? ''}`.toLowerCase();
  const found = ALLOWED.find((l) => l.patterns.some((p) => declared.includes(p)));
  if (found) {
    families.set(family, found.label);
  } else if (NO_STRING_IN_FILE.has(family)) {
    families.set(family, `exempt (${NO_STRING_IN_FILE.get(family)})`);
  } else {
    problems.push(
      `${file} (${family}) declares no redistributable licence.\n` +
        `    name id 13: ${JSON.stringify(names.get(13) ?? null)}\n` +
        `    name id 14: ${JSON.stringify(names.get(14) ?? null)}\n` +
        '    Ship only OFL-1.1 or Apache-2.0 faces (docs/CLEAN-ROOM.md). If the licence\n' +
        '    is right but the file says nothing, add it to NO_STRING_IN_FILE with the\n' +
        '    evidence.',
    );
  }
}

/* The attribution has to name every family. Checked by substring rather than
 * by parsing the list, because README.txt is prose for a human first. */
const readme = readFileSync(README, 'utf8');
const unnamed = [...families.keys()].filter((f) => !readme.includes(f.replace(/ 1\.4$/, '')));
if (unnamed.length)
  problems.push(
    `assets/fonts/README.txt does not name: ${unnamed.join(', ')}.\n` +
      "    The licence attribution has to travel with the fonts, so a face that is\n" +
      '    shipped but not credited fails here.',
  );

if (problems.length) {
  console.error(`check-fonts: ${problems.length} problem(s)\n`);
  for (const p of problems) console.error(`  ${p}\n`);
  process.exit(1);
}

const counts = new Map();
for (const label of families.values()) {
  const key = label.startsWith('exempt') ? 'exempt' : label;
  counts.set(key, (counts.get(key) ?? 0) + 1);
}
console.log(
  `check-fonts: ${files.length} fonts, ${families.size} families — ` +
    [...counts].map(([l, n]) => `${n} ${l}`).join(', ') +
    ` · ${variable.length} variable`,
);
