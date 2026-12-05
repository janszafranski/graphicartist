#!/usr/bin/env node
/* just a... GRAPHICartist — one name, spelled one way.
 *
 * The product name is in thirty-odd places: the title bar, About, the file
 * filter, the EPS/PDF/PNG creator stamps, the splash the sample document
 * draws, `meta.json` inside every saved document, the CMake target, the
 * environment variables the suite sets, every document and every mockup. The
 * 2026-12-02 rename had to touch all of them, and a sweep like that is exactly
 * the kind of thing that leaves one behind — a dialog nobody opened in the two
 * minutes after, or a generator whose output is rebuilt a week later.
 *
 * So the rename is held as a check rather than as a memory. It fails on the
 * old name, on the old binary and environment names, and on the new name
 * spelled any way but ours.
 *
 * That has now been tested the hard way, twice in one day and in opposite
 * directions. The sweep of 2026-12-02 landed on GRAPHICartist; a correction
 * that afternoon spelled an S into it on the strength of a plan file and a
 * sibling repository, and this check — rewritten to match — then enforced the
 * extra letter across a hundred places until Jan said the S was a typo. A
 * check is only ever as right as the spelling at the top of it, and the
 * spelling at the top of it is only ever as right as its source: the product
 * name comes from Jan, not from a sweep's own paperwork. Both superseded
 * spellings are banned here, which is what makes a correction a one-pass job
 * rather than another sweep.
 *
 * Two spellings of the ellipsis are both correct and deliberate: source
 * comments, shell scripts and Markdown use three dots, and a string the user
 * actually reads uses U+2026, because the title bar is typography.
 */
import { readFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { resolve, dirname } from 'node:path';

const ROOT = resolve(dirname(new URL(import.meta.url).pathname), '..');
const NAME = 'GRAPHICartist';
const ONE_PLACE = 'app/src/Version.h'; // where the application holds its name
const OLD = ['ILLUST', 'RATION'].join(''); // spelled in halves so this file is not its own violation
const DROPPED = ['GRAPHICS', 'app'].join('');

/* The spelling of 2026-12-02 that added an S, matched without regard to case
 * so that the binary (`graphicsartist`), the environment prefix
 * (`GRAPHICSARTIST_*`) and the format id (`just-a-graphicsartist`) are caught
 * along with the product name. It cannot match the right spelling, which has
 * no S between the two words to match. */
const SUPERSEDED = /graphicsartist/i;

/* …and it is allowed in exactly one place in the application: Migrate.cpp has
 * to name the configuration directory it carries forward, because a directory
 * already on disk is the one thing that still answers to the old name. A file
 * *and* a line on that file, not a file on its own — otherwise the file that
 * holds the old spelling would be the one place free to put it back into a
 * name the user reads. README §Naming is the other, through HISTORY below. */
const SUPERSEDED_OK = [['app/src/Migrate.cpp', /kLegacyNameAscii/]];

/* Nothing in here is checked at all, and each exemption says why. */
const UNCHECKED = new Map([
  ['docs/reference/', 'the published DrawPlus guide, quoted verbatim and never edited'],
  ['tools/check-app-name.mjs', 'this file has to be able to name what it forbids'],
]);

/* The old name is allowed in README §Naming and nowhere else: that section is
 * the project's record of what it used to be called and what it nearly was. */
const HISTORY = 'README.md';

/* "illustration" is also an ordinary English word, and six places use it as
 * one — "a vector drawing and illustration application", in the README, in
 * STACK.md and in the User Guide's own opening line (which is why the built
 * copy of it is here too), and two test comments about a figure in the guide.
 * They are listed rather than pattern-matched: a rule loose enough to pass "a
 * dense, tool-driven illustration application" is loose enough to pass a
 * rename that was missed. */
const WORD_NOT_NAME = new Set([
  'README.md',
  'docs/STACK.md',
  'docs/guide/user-guide.md',
  'assets/help/user-guide.html',
  'app/tests/tst_engine.cpp',
  'app/tests/tst_shell.cpp',
]);

/* One CamelCase spelling is not the product name at all: an XDG desktop-entry
 * vendor key, which the specification spells `X-Vendor-Key`. install.sh writes
 * it into the stale Python DRAWmaster's `.desktop` file as the marker that
 * says who hid that entry, and reads it back to un-hide it again. The spelling
 * is not ours to choose — entries carrying this exact key are on disk already,
 * so renaming it would leave the installer unable to recognise its own markers
 * and the Python entry hidden with nothing able to restore it.
 *
 * Exempted by the whole key and by its one file, not by the word inside it: a
 * mis-spelling anywhere else on the same line is still a separate match and
 * still fails. */
const VENDOR_KEY = 'X-GraphicArtist-Hidden-By';
const VENDOR_KEY_IN = 'install.sh';

/* True when the match at `index` is the name inside that key rather than a
 * spelling of the name. */
const isVendorKey = (file, line, match, index) => {
  if (file !== VENDOR_KEY_IN) return false;
  const within = VENDOR_KEY.indexOf(match);
  return within > 0 && line.startsWith(VENDOR_KEY, index - within);
};

/* A MIME type's `<comment>` is the sentence a file manager prints under a
 * file's icon, and the `just a...` collection has already settled how that
 * sentence names an application. The three sibling packages installed on this
 * machine say `MOVIEeditor project`, `WEBcreator site` and `PAGEcreator
 * document` — the product word and the noun, with no prefix. The whole point
 * of the line is to sit in a list beside those three, so it keeps the bare
 * name (JAN-272). data/graphicartist-mime.xml already cites the same siblings
 * for the *type* name; this is that precedent applied to the label.
 *
 * The element and its one file, not the file: the prose comments around it in
 * the same document are ordinary writing about the application and still have
 * to spell the name in full. */
const MIME_COMMENT_IN = 'data/graphicartist-mime.xml';
const isMimeComment = (file, line) =>
  file === MIME_COMMENT_IN && /^\s*<comment>[^<]*<\/comment>\s*$/.test(line);

const BANNED = [
  [new RegExp(OLD), 'the old app name'],
  [new RegExp(DROPPED), 'the name the rename was once going to use'],
  [SUPERSEDED, 'the spelling with the extra S — it is GRAPHICartist'],
  [/build\/illustration\b/, 'the old binary name'],
  [/\billustration_add_resources\b/, 'the old CMake function'],
  [/(?:project|qt_add_executable|target_link_libraries)\(illustration\b/, 'the old CMake target'],
  [/just-a-illustration/, "the old format id in a saved document's meta.json"],
];

const files = execFileSync('git', ['ls-files'], { cwd: ROOT, encoding: 'utf8' })
  .split('\n')
  .filter(Boolean);

const problems = [];
let named = 0;

for (const file of files) {
  if ([...UNCHECKED.keys()].some((a) => file.startsWith(a))) continue;
  let text;
  try {
    text = readFileSync(resolve(ROOT, file), 'utf8');
  } catch {
    continue; // unreadable or binary; neither carries the name
  }

  let inHistory = false;
  text.split('\n').forEach((line, i) => {
    const at = `${file}:${i + 1}`;
    if (file === HISTORY && line.startsWith('## ')) inHistory = line.trim() === '## Naming';
    const history = file === HISTORY && inHistory;

    if (!history)
      for (const [re, why] of BANNED) {
        if (!re.test(line)) continue;
        if (re === SUPERSEDED && SUPERSEDED_OK.some(([f, t]) => file === f && t.test(line)))
          continue;
        problems.push(`${at}: ${why} — ${line.trim()}`);
      }

    if (/\billustration\b/.test(line) && !WORD_NOT_NAME.has(file))
      problems.push(`${at}: "illustration" where the app is meant — ${line.trim()}`);

    for (const m of line.matchAll(/graphicartist/gi)) {
      if (m[0] === NAME) {
        named++;
        const before = line.slice(0, m.index);
        if (!/just a(?:\.\.\.|…)/.test(before) && !isMimeComment(file, line))
          problems.push(`${at}: "${NAME}" with no "just a..." before it — ${line.trim()}`);
        // In the application itself the name is a constant, not a literal.
        // Comments may say it; a string may not. An odd number of quotes
        // before the match is the string it would be the second copy of.
        const inString = (before.match(/"/g) || []).length % 2 === 1;
        if (inString && file.startsWith('app/src/') && file !== ONE_PLACE)
          problems.push(`${at}: the name as a literal — it is App::kName, from ${ONE_PLACE}`);
      } else if (m[0] !== 'graphicartist' && m[0] !== 'GRAPHICARTIST') {
        // lowercase is the binary and the desktop file, uppercase the env prefix
        if (isVendorKey(file, line, m[0], m.index)) continue;
        problems.push(`${at}: the name spelled "${m[0]}" — ${line.trim()}`);
      }
    }
  });
}

if (problems.length) {
  console.error(`app name: ${problems.length} problem(s)`);
  for (const p of problems) console.error(`  ${p}`);
  process.exit(1);
}
console.log(`app name: OK — "just a... ${NAME}" in ${named} places, nothing left of the old one`);
