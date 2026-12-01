#!/usr/bin/env node
// Every modal the window opens has to go through a replaceable seam.
//
//   node tools/check-dialog-seams.mjs
//
// Why this is a build step rather than a convention. Under the offscreen
// platform there is nobody to close a modal dialog, so `exec()` or a
// `QFileDialog` static blocks until ctest's timeout — which means one
// unrouted dialog does not fail one case, it *wedges the whole suite* for
// twenty-five minutes and reports nothing about why. §I lost three runs to
// that before the cause was found, and §J converted three `getSaveFileName`
// call sites and left five more behind, each of them the same trap rearmed.
//
// So: `MainWindow` asks for paths through pictureChooser / saveChooser /
// openChooser and runs dialogs through studioRunner. The only places allowed
// to name a QFileDialog static or call exec() are the lambdas that define
// those seams, which are marked below by the member they assign.

import { readFileSync } from 'node:fs';
import { dirname, resolve, relative } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');

/** The files that own the seams, and the one line each is allowed per seam. */
const SEAMS = {
  'app/src/MainWindow.cpp': [
    'pictureChooser = ',
    'saveChooser = ',
    'openChooser = ',
    'studioRunner = ',
  ],
};

/** Calls that block with nobody to answer them. `exec()` on a QMenu or a
 *  QEventLoop is not one of these, so the pattern is deliberately narrow. */
const BANNED = [
  { re: /QFileDialog::get\w+\s*\(/, what: 'a QFileDialog static' },
  { re: /\bQMessageBox::(information|warning|critical|question)\s*\(/, what: 'a QMessageBox static' },
  { re: /\bQInputDialog::get\w+\s*\(/, what: 'a QInputDialog static' },
  { re: /->exec\s*\(\s*\)|\.exec\s*\(\s*\)/, what: 'exec()' },
];

/** QMessageBox and QInputDialog have no seam to replace — they are static
 *  functions — so §I's watchdog closes an unexpected one and fails the case
 *  that opened it by name instead. They are listed above so that the count is
 *  visible and cannot grow unnoticed, and allowed here with that reason. */
const WATCHDOG_ONLY = new Set(['a QMessageBox static', 'a QInputDialog static']);

const problems = [];
let seamed = 0;
let watched = 0;

for (const [file, allowedMarkers] of Object.entries(SEAMS)) {
  const text = readFileSync(resolve(ROOT, file), 'utf8');
  const lines = text.split('\n');

  // A seam's own lambda is the line that assigns it plus the few lines of its
  // body, up to the closing `};` at that indent. Narrow on purpose: a seam
  // whose body grows past a handful of lines is doing more than handing the
  // call on, and should be looked at.
  const allowed = new Set();
  lines.forEach((line, i) => {
    if (!allowedMarkers.some((m) => line.includes(m))) return;
    for (let j = i; j < Math.min(i + 6, lines.length); ++j) {
      allowed.add(j);
      if (/^\s{0,8}\};?\s*$/.test(lines[j])) break;
    }
  });

  lines.forEach((line, i) => {
    if (line.trimStart().startsWith('//') || line.trimStart().startsWith('*')) return;
    for (const { re, what } of BANNED) {
      if (!re.test(line)) continue;
      if (allowed.has(i)) {
        seamed++;
        return;
      }
      if (WATCHDOG_ONLY.has(what)) {
        watched++;
        return;
      }
      problems.push(
        `${relative(ROOT, resolve(ROOT, file))}:${i + 1}: ${what} outside a seam\n` +
          `    ${line.trim()}`,
      );
    }
  });
}

for (const p of problems) console.error(`check-dialog-seams: ${p}`);
if (problems.length) {
  console.error(
    '\nRoute it through saveChooser / openChooser / pictureChooser, or run the dialog\n' +
      'through studioRunner. Offscreen, an unrouted modal wedges the whole suite.',
  );
  process.exit(1);
}
console.log(
  `dialog seams: OK — ${seamed} inside a seam, ` +
    `${watched} left to the test's modal watchdog, 0 unrouted`,
);
