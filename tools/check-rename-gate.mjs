#!/usr/bin/env node
/* just a... GRAPHICartist — when does the `(Qt preview)` label come off?
 *
 *   node tools/check-rename-gate.mjs
 *
 * JAN-156 installed this build *beside* the Python one rather than over it,
 * because two menu entries with the same name is worse than one entry too
 * many. The Qt entry is therefore labelled `just a... GRAPHICartist (Qt
 * preview)` and `draw.desktop` keeps the plain name. JAN-164 is the card that
 * takes the label off, and the Staff Manager's instruction was that "parity"
 * be *defined* before it is actioned rather than guessed at.
 *
 * This is that definition, executable:
 *
 *   The gate opens when every box in chapter A of docs/FEATURE-PARITY.md —
 *   the application frame — is ticked, excluding any box that carries its own
 *   phase tag later than the chapter's.
 *
 * Chapter A and not a whole-document percentage, because Jan's complaint was
 * about *opening* the thing: the test is whether the window feels finished,
 * not how many features sit behind it. Excluding the later-tagged boxes
 * because a line explicitly owned by `P8` was never chapter A's to hold — at
 * the time of writing that is the keyboard-shortcut line, and nothing else.
 *
 * Exit 0 means the gate is open and JAN-164 is actionable; the check prints
 * the whole checklist when it gets there, including the one step that is not
 * in this repository — see `RENAME_STEPS` below for why it is listed here
 * rather than left to be remembered.
 *
 * Exit 1 means not yet, and names what is left. This is deliberately **not**
 * part of the build or of `install.sh --check`: an unfinished P1 is the
 * expected state, not a broken checkout, and a gate wired into the build
 * would be a build that fails until the project is finished.
 */
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const DOC = 'docs/FEATURE-PARITY.md';

/** How many boxes the gate held when this check was written (2026-12-03).
 *
 *  Pinned for one failure mode the tick-counting cannot see: a box *deleted*
 *  rather than ticked would open the gate silently. The count may rise — P1
 *  is allowed to find frame work the chapter was missing — but a fall has to
 *  be deliberate, so lower this number in the same commit that removes the
 *  line, and say in that commit why the line was not parity after all. */
const GATE_BOXES_AT_WRITING = 12;

/** The chapter that decides. Its heading tag is the phase it owns. */
const CHAPTER = 'A';

/** What actioning the rename is, in full.
 *
 *  Steps 1 and 3 are this repository's and are a flag, not a rewrite. Step 2
 *  is in `just-a-collection-of-apps` and is the one that gets forgotten,
 *  because the obvious half of it needs nothing: the launcher row reads its
 *  *label* from the desktop entry and falls back to a `(Qt)` suffix if the
 *  two names ever collide, so the label looks after itself.
 *
 *  Its *description* does not. `DRAW_QT['desc']` spells out the open frame
 *  work — "Pre-release: nothing about your last run is restored, and panels
 *  cannot be floated or saved as a layout" — which is honest today and a lie
 *  the moment this gate opens, since the gate opening is exactly that work
 *  landing. A row under the plain name still calling itself pre-release is
 *  the collision JAN-156 avoided wearing different clothes. */
const RENAME_STEPS = [
  {
    do: './install.sh --replace-draw',
    why: 'this build takes the plain name. draw.desktop gets NoDisplay=true\nrather than being deleted, because it belongs to another repository.',
  },
  {
    do: "edit DRAW_QT['desc'] in just-a-collection-of-apps",
    why: 'apps/collectionofapps/collectionofapps.py — drop "Pre-release" and\nthe two absent features it names. Its *label* needs nothing.',
  },
  { do: './install.sh --check', why: 'in both repositories.' },
  { do: './install.sh --restore-draw', why: 'reverses step 1 exactly, if it turns out to have been early.' },
];

const text = readFileSync(resolve(ROOT, DOC), 'utf8');
const lines = text.split('\n');

const problems = [];

// --- find the chapter ------------------------------------------------------

const start = lines.findIndex((l) => l.startsWith(`## ${CHAPTER}. `));
if (start < 0) {
  console.error(`${DOC} has no "## ${CHAPTER}." chapter — the gate reads that chapter and`);
  console.error(`cannot tell an unfinished frame from a renamed heading. Fix one or the other.`);
  process.exit(2);
}
let end = lines.findIndex((l, i) => i > start && l.startsWith('## '));
if (end < 0) end = lines.length;

const heading = lines[start];
const chapterPhase = heading.match(/`(P\d)`/)?.[1];
if (!chapterPhase) {
  console.error(`${DOC}: "${heading.trim()}" carries no \`P\` tag, so the gate cannot tell`);
  console.error(`which of its boxes are the chapter's own. Tag the heading.`);
  process.exit(2);
}

// --- collect its boxes -----------------------------------------------------

/** A box is one `- [ ]`/`- [x]` item and every continuation line indented
 *  under it, because chapter A's items run to paragraphs and the phase tag
 *  that excuses a box can sit in any of them. */
const boxes = [];
for (let i = start; i < end; i++) {
  const m = lines[i].match(/^- \[( |x)\] (.*)$/);
  if (m) {
    boxes.push({ ticked: m[1] === 'x', text: m[2], line: i + 1 });
  } else if (boxes.length && /^ {2,}\S/.test(lines[i])) {
    boxes[boxes.length - 1].text += ' ' + lines[i].trim();
  }
}

if (!boxes.length) {
  console.error(`${DOC} chapter ${CHAPTER} has no checkboxes. The gate has nothing to read.`);
  process.exit(2);
}

/** The phase a box is owned by: its own tag if it carries one, else the
 *  chapter's. Read from the leading prose only — the tail of these items
 *  cites other chapters' phases in passing. */
const ownerOf = (box) => box.text.match(/`(P\d)`/)?.[1] ?? chapterPhase;

const gate = boxes.filter((b) => ownerOf(b) === chapterPhase);
const excused = boxes.filter((b) => ownerOf(b) !== chapterPhase);
const open = gate.filter((b) => !b.ticked);

// --- report ----------------------------------------------------------------

/** These items are essays. Take the claim and leave the commentary: up to the
 *  first em-dash, which is where every one of them turns into its reasons. */
const label = (box) => {
  let s = box.text.split(' — ')[0].replace(/\*\*/g, '').trim();
  if (s.length > 76) s = s.slice(0, 75).replace(/\s+\S*$/, '') + '…';
  return s;
};

if (gate.length < GATE_BOXES_AT_WRITING) {
  problems.push(
    `chapter ${CHAPTER} holds ${gate.length} \`${chapterPhase}\` boxes, down from ` +
      `${GATE_BOXES_AT_WRITING} when this check was written.\n` +
      `    A box removed rather than ticked opens the gate without the work being done.\n` +
      `    If the line really was not parity, lower GATE_BOXES_AT_WRITING in this file\n` +
      `    in the same commit and say why.`
  );
}

console.log(`${DOC} — ${heading.replace(/^##\s*/, '')}`);
console.log(
  `${gate.length - open.length} of ${gate.length} \`${chapterPhase}\` boxes ticked` +
    (excused.length
      ? `, plus ${excused.length} excused by a later tag (${excused
          .map((b) => `\`${ownerOf(b)}\``)
          .join(', ')})`
      : '')
);

if (open.length) {
  console.log(`\nStill open:`);
  for (const b of open) console.log(`  ${DOC}:${b.line}  ${label(b)}`);
}

if (problems.length) {
  console.error(`\nAnd the gate itself is not readable:`);
  for (const p of problems) console.error(`  - ${p}`);
  process.exit(2);
}

if (open.length) {
  console.log(
    `\nGate CLOSED. The menu keeps two entries and this build stays\n` +
      `"just a... GRAPHICartist (Qt preview)" (JAN-156, JAN-164).`
  );
  process.exit(1);
}

console.log(`\nGate OPEN — chapter ${CHAPTER} is ticked through, so JAN-164 is actionable:`);
RENAME_STEPS.forEach((step, i) => {
  console.log(`\n  ${i + 1}. ${step.do}`);
  for (const l of step.why.split('\n')) console.log(`     ${l}`);
});
