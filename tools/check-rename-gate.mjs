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
 * Exit 0 means the gate is open; the check prints the whole checklist when it
 * gets there, including the one step that is not in this repository — see
 * `RENAME_STEPS` below for why it is listed here rather than left to be
 * remembered. It prints the *reversal* instead, under the same exit 0, once
 * the installed menu entry says the rename has been done — see
 * `alreadyApplied()`, because "open" and "already actioned" are not the same
 * answer and a standing to-do list cannot tell them apart.
 *
 * Exit 1 means not yet, and names what is left. This is deliberately **not**
 * part of the build or of `install.sh --check`: an unfinished P1 is the
 * expected state, not a broken checkout, and a gate wired into the build
 * would be a build that fails until the project is finished.
 *
 * Exit 3 means every box is ticked in the working tree but the ticks are not
 * committed — see `uncommittedTicks()`.
 *
 * Exit 4 means they are committed, but on a branch `main` has not got — see
 * `ticksOffMain()`.
 */
import { readFileSync } from 'node:fs';
import { spawnSync } from 'node:child_process';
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
 *  the collision JAN-156 avoided wearing different clothes.
 *
 *  Step 4 is **not** `--restore-draw`, which is what this list used to say.
 *  Jan hid the Python entry himself on JAN-252, by hand and before this card
 *  existed (JAN-254), using the same two lines `--replace-draw` appends — so
 *  `--restore-draw` does not reverse step 1, it reverses *Jan's* decision,
 *  and it does not put the label back at all. Plain `./install.sh` is the
 *  reversal: it rewrites the entry with the `(Qt preview)` label and leaves
 *  draw.desktop alone, because the hide is only `--replace-draw`'s to touch.
 *  Verified on the installed files, 5 Dec 2026. */
const RENAME_STEPS = [
  {
    do: './install.sh --replace-draw',
    why: 'this build takes the plain name. The hide half is already a no-op —\ndraw.desktop has carried NoDisplay=true since JAN-252, and the Python\ninstaller preserves that stamp across reinstalls (JAN-254).',
  },
  {
    do: "edit DRAW_QT['desc'] in just-a-collection-of-apps",
    why: 'apps/collectionofapps/collectionofapps.py — drop "Pre-release" and\nthe two absent features it names. Its *label* needs nothing.',
  },
  { do: './install.sh --check', why: 'in both repositories.' },
  {
    do: './install.sh',
    why: 'puts the "(Qt preview)" label back, if step 1 turns out to have been\nearly. NOT --restore-draw: that un-hides the Python entry Jan asked to\nhide on JAN-252, which step 1 never touched.',
  },
];

/** Are the ticks this check just read *committed* ticks?
 *
 *  Reading the file on disk is right for "how is the frame doing" and wrong
 *  for actioning a rename: P1's ticks arrive in a dirty tree hours before
 *  they are a commit, and `--replace-draw` would promote a build whose
 *  evidence can still be edited away. Measured on 5 Dec 2026, in exactly that
 *  window: HEAD said 11 of 12 and the working tree said 12 of 12.
 *
 *  Returns the short HEAD the ticks are missing from, or false when the doc is
 *  clean, or null when git cannot answer — a checkout without git, or a
 *  tarball, is not a dirty tree and must not be reported as one. */
function uncommittedTicks() {
  const dirty = git('status', '--porcelain', '--', DOC);
  if (dirty === null) return null;
  if (!dirty) return false;
  return git('rev-parse', '--short', 'HEAD') || 'HEAD';
}

function git(...args) {
  const r = spawnSync('git', ['-C', ROOT, ...args], { encoding: 'utf8' });
  return r.status === 0 ? r.stdout.trim() : null;
}

/** Are those committed ticks on `main` — the branch an install is built from?
 *
 *  Committed is not enough, which is the third way this gate could be fooled
 *  and the one that actually happened. Measured on 6 Dec 2026: chapter A read
 *  **12 of 12** on `jan256-shared-theme`, where P1's seven commits had piled
 *  up behind an open PR, and **7 of 12** on `main`. The gate said OPEN.
 *
 *  Neither thing it would have authorised is honest. `install.sh` installs
 *  `app/build/graphicartist` *from the checkout you run it in*, so taking the
 *  plain name from the branch drops whatever `main` has and the branch has not
 *  — that morning, Ctrl-wheel zoom and the hairline scroll bars, out of Jan's
 *  installed app — while taking it where the branch is not installed puts the
 *  plain name on a window without the frame work these ticks certify. The
 *  build that was installed at the time was three parity commits old.
 *
 *  So the condition is the ticks being where an install is made from, not
 *  merely being written down somewhere. Returns the branch they are stranded
 *  on, or false when `main` has them, or null when there is no `main` to
 *  compare against — a tarball or a clone of one branch is not a stranded
 *  branch and must not be reported as one. */
/** Has the rename already been done on this machine?
 *
 *  The fourth way this check could mislead, and the only one left once the
 *  gate is genuinely open: it would go on printing `RENAME_STEPS` as a list of
 *  things to do, for ever, with no way to tell a card that has not been
 *  actioned from one that was actioned hours ago. Step 1 is idempotent and
 *  survives that, but step 2 reads "drop Pre-release" from a file that no
 *  longer contains the word, which is an instruction a reader cannot carry out
 *  and so has to spend a run working out is already satisfied.
 *
 *  The installed `Name=` is the authority rather than this repository, because
 *  the rename is a fact about Jan's menu and not about a checkout: a fresh
 *  clone has no way to know, and must not claim either answer.
 *
 *  `install.sh --where` is asked for the path instead of it being built here.
 *  The destinations come from the *session's* environment, never this shell's
 *  (JAN-78, and tools/xdg-session-paths.sh for why that is load-bearing), and
 *  a second copy of that logic would be a second copy to get wrong.
 *
 *  Returns the installed plain name, or false while it still says `(Qt
 *  preview)`, or null when there is nothing installed to read — in which case
 *  the checklist is still the right thing to print. */
function alreadyApplied() {
  const where = spawnSync('bash', [resolve(ROOT, 'install.sh'), '--where'], {
    encoding: 'utf8',
    timeout: 30000,
  });
  if (where.status !== 0) return null;
  const menu = where.stdout.match(/^\s*menu\s+(\S.*?)\s*$/m)?.[1];
  if (!menu) return null;
  let entry;
  try {
    entry = readFileSync(menu, 'utf8');
  } catch {
    return null;
  }
  const name = entry.match(/^Name=(.*?)\s*$/m)?.[1];
  if (!name) return null;
  return name.includes('(Qt preview)') ? false : name;
}

function ticksOffMain() {
  const main = git('rev-parse', '--verify', '--quiet', 'refs/heads/main');
  if (!main) return null;
  const last = git('log', '-1', '--format=%H', '--', DOC);
  if (!last) return null;
  const onMain = spawnSync('git', ['-C', ROOT, 'merge-base', '--is-ancestor', last, main]);
  if (onMain.status === 0) return false;
  return git('rev-parse', '--abbrev-ref', 'HEAD') || 'this branch';
}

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

const pendingAt = uncommittedTicks();
const strandedOn = pendingAt ? false : ticksOffMain();
if (pendingAt) {
  console.log(
    `\nGate OPEN in the working tree — but ${DOC} is not committed, so the\n` +
      `last of these ticks is not in ${pendingAt} and can still be edited away.\n` +
      `Commit the chapter and re-run this before actioning anything: a build\n` +
      `promoted to the plain name on uncommitted evidence is JAN-156's\n` +
      `collision with no record of why it was allowed.\n\n` +
      `When that commit lands, the rename is:`
  );
} else if (strandedOn) {
  console.log(
    `\nGate OPEN on ${strandedOn} — but ${DOC}'s last tick is not on main,\n` +
      `and main is the branch an install is built from. ./install.sh installs\n` +
      `app/build/graphicartist out of the checkout it runs in, so renaming from\n` +
      `here would hand the plain name to a build missing whatever main has and\n` +
      `${strandedOn} has not, and renaming anywhere else would hand it to a\n` +
      `window without the frame work these ticks certify.\n` +
      `Land ${strandedOn} on main and re-run this.\n\n` +
      `When that merge lands, the rename is:`
  );
}

const installedAs = pendingAt || strandedOn ? null : alreadyApplied();
if (installedAs) {
  console.log(
    `\nGate OPEN, and the rename is already done — the installed menu entry\n` +
      `reads "${installedAs}". Nothing on JAN-164 is left to action.\n\n` +
      `  to reverse it:  ./install.sh\n` +
      `                  rewrites the entry with the "(Qt preview)" label and\n` +
      `                  leaves draw.desktop alone. NOT --restore-draw, which\n` +
      `                  un-hides the Python entry Jan asked to hide on JAN-252\n` +
      `                  and does not touch the label at all.`
  );
  process.exit(0);
}

if (!pendingAt && !strandedOn) {
  console.log(`\nGate OPEN — chapter ${CHAPTER} is ticked through, so JAN-164 is actionable:`);
}
RENAME_STEPS.forEach((step, i) => {
  console.log(`\n  ${i + 1}. ${step.do}`);
  for (const l of step.why.split('\n')) console.log(`     ${l}`);
});

if (pendingAt) process.exit(3);
if (strandedOn) process.exit(4);
