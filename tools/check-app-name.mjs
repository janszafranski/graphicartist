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

const BANNED = [
  [new RegExp(OLD), 'the old app name'],
  [new RegExp(DROPPED), 'the name the rename was once going to use'],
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
      for (const [re, why] of BANNED)
        if (re.test(line)) problems.push(`${at}: ${why} — ${line.trim()}`);

    if (/\billustration\b/.test(line) && !WORD_NOT_NAME.has(file))
      problems.push(`${at}: "illustration" where the app is meant — ${line.trim()}`);

    for (const m of line.matchAll(/graphicartist/gi)) {
      if (m[0] === NAME) {
        named++;
        const before = line.slice(0, m.index);
        if (!/just a(?:\.\.\.|…)/.test(before))
          problems.push(`${at}: "${NAME}" with no "just a..." before it — ${line.trim()}`);
        // In the application itself the name is a constant, not a literal.
        // Comments may say it; a string may not. An odd number of quotes
        // before the match is the string it would be the second copy of.
        const inString = (before.match(/"/g) || []).length % 2 === 1;
        if (inString && file.startsWith('app/src/') && file !== ONE_PLACE)
          problems.push(`${at}: the name as a literal — it is App::kName, from ${ONE_PLACE}`);
      } else if (m[0] !== 'graphicartist' && m[0] !== 'GRAPHICARTIST') {
        // lowercase is the binary and the desktop file, uppercase the env prefix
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
