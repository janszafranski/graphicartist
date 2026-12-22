#!/usr/bin/env node
/* just a... GRAPHICartist — what each phase card on the board should say.
 *
 *   node tools/phase-status.mjs            the summary table, then every
 *                                          card's header block ready to paste
 *   node tools/phase-status.mjs P6         one card's block
 *   node tools/phase-status.mjs --check    fails when the board has drifted
 *                                          from the doc (runs in the build)
 *
 * JAN-255: the ten phase cards read `done`, `todo` and eight × `backlog`,
 * which says one phase of ten is finished. `docs/FEATURE-PARITY.md` counted
 * 47 of 71 boxes on the same day. Jan read the board twice and was told the
 * project was a tenth done when it was two thirds done, and a card reading
 * `backlog` on "P6 — filter effects, 3D, blends, warp, stencils" does not warn
 * whoever picks it up that the whole effect stack is already built and driven
 * by the suite. That is the expensive half: JAN-128's stale scope text cost an
 * hour the same way.
 *
 * The work landed chapter by chapter against the parity doc, which is the
 * right unit — so the doc is the measurement and the board is the copy. This
 * generates the copy.
 *
 * `tools/check-rename-gate.mjs` does exactly this for chapter A and nothing
 * else, on purpose: it answers one question with one exit code (does the
 * `(Qt preview)` label come off) and the gate must not start depending on
 * nine other chapters' arithmetic. This is its sibling, not its replacement —
 * the two agree about chapter A because they count the same boxes the same
 * way, and P1's 7 of 12 below is the number the gate prints.
 *
 * ## The numbering trap
 *
 * The doc's inline tags run `P0`–`P8`. The board's cards run P0–P9. **They
 * agree through P6 and diverge after it**: chapter I (Animation) is tagged
 * `P7` in the doc and is the board's **P8** card, and the doc's `P8` lines —
 * chapter J's "full", chapter K, and chapter A's keyboard line — are the
 * board's **P9** card. The board's P7 (dimensions and connectors) is not the
 * doc's `P7` either — it owns the `P7` boxes under chapter B's tool table,
 * which JAN-134 opened out of two of that table's rows. (This said P7 owned no
 * checkbox at all and chapter B had none, which was true until JAN-134.)
 *
 * Chapter B is also the one chapter whose boxes split across two cards by
 * their own tags — its `P7` boxes are the board's P7, and its `P2` box, Shape
 * Builder, is the board's P2 — because the chapter is a tool census with no
 * tag of its own, so each row carries the phase it was always listed under.
 *
 * So this file does not trust the doc's numbers to name a card. `CARDS` below
 * maps each card to the (chapter, tag) pairs it owns, and every pair is taken
 * from the card's own "Parity target" line rather than guessed — P9 says
 * "sections J and K, plus the remaining `P8`-tagged lines in section A", and
 * that is literally its three entries. Retagging the doc to match the board
 * would be the other fix, and it was not taken: chapter A's tags are the
 * rename gate's input and JAN-255 said to leave the gate alone.
 *
 * ## Why it fails the build
 *
 * `ON_THE_BOARD` pins what each card's header currently claims. A tick landing
 * in the doc without the card moving is then a build failure that names the
 * card, not a drift nobody sees — because a board that has to be reconciled by
 * hand has already been shown to drift. Updating the pin is one line, in the
 * same commit as the tick, next to the card edit it describes.
 */
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const DOC = 'docs/FEATURE-PARITY.md';

/** The board's phase cards, each with the (chapter, doc tag) pairs it owns.
 *
 *  `owns` is ownership, not interest: every box in the doc belongs to exactly
 *  one card here, and a box that belongs to none — a new chapter, a box
 *  retagged to a phase nobody claims — is an error rather than a silent
 *  omission from the arithmetic. That is the only reason the totals here can
 *  be trusted to add up to the doc's own. */
const CARDS = [
  {
    phase: 'P1',
    card: 'JAN-128',
    title: 'app shell, document model, canvas, first tools',
    owns: [{ chapter: 'A', tag: 'P1' }],
  },
  {
    phase: 'P2',
    card: 'JAN-129',
    title: 'curve engine and path editing',
    /** Chapter B is the tool census and carries `P7` boxes (see JAN-134 below),
     *  but JAN-799's Shape Builder box tagged itself `P2` there — the tool is
     *  this card's boolean-path work, sitting in the chapter that lists tools.
     *  Without this pair that box belongs to no card and `--check` fails before
     *  it can compare a single pin.
     *
     *  Three records agree the box is this card's rather than P7's, which is
     *  why the fix was to add the pair and not to retag the box: the `P2` on
     *  the box matches the `| Shape Builder | P2 |` row it was opened out of
     *  (docs/FEATURE-PARITY.md:106), JAN-799 copied that tag across the way
     *  JAN-134 copied `P7` across, and JAN-129's own scope already names Shape
     *  Builder among its tools. Retagging it `P7` instead would have put a
     *  region-boolean tool on the technical-drawing card. JAN-832. */
    owns: [
      { chapter: 'C', tag: 'P2' },
      { chapter: 'B', tag: 'P2' },
    ],
  },
  {
    phase: 'P3',
    card: 'JAN-130',
    title: 'fills, lines, colour, transparency, flood',
    owns: [{ chapter: 'D', tag: 'P3' }],
  },
  {
    phase: 'P4',
    card: 'JAN-131',
    title: 'smart shapes, text, objects, layers, pages',
    owns: [
      { chapter: 'E', tag: 'P4' },
      { chapter: 'F', tag: 'P4' },
    ],
  },
  {
    phase: 'P5',
    card: 'JAN-132',
    title: 'brushes, pressure, pictures, cutout, photo filters, autotrace',
    owns: [{ chapter: 'G', tag: 'P5' }],
  },
  {
    phase: 'P6',
    card: 'JAN-133',
    title: 'filter effects, 3D, blends, warp, stencils',
    owns: [{ chapter: 'H', tag: 'P6' }],
  },
  {
    phase: 'P7',
    card: 'JAN-134',
    title: 'technical drawing: dimensions and connectors',
    /** Chapter B used to be a tool census with no boxes in it, so this card
     *  printed `not measured` — a phase whose progress nothing could count.
     *  JAN-134 opened its two rows out into a `P7` checklist under the table
     *  (chapter B has no tag of its own, so every one of those boxes carries
     *  `P7` itself, the way chapter K's do). Drawing Scale is deliberately not
     *  among them: it is chapter A's box and was already ticked, and counting
     *  it here would be counting one tick on two cards. */
    owns: [{ chapter: 'B', tag: 'P7' }],
  },
  {
    phase: 'P8',
    card: 'JAN-135',
    title: 'stopframe and keyframe animation, presentation camera',
    owns: [{ chapter: 'I', tag: 'P7' }],
  },
  {
    phase: 'P9',
    card: 'JAN-136',
    title: 'print, publish, export parity, performance, release',
    owns: [
      { chapter: 'J', tag: 'P1' },
      // Chapter J is tagged "`P1` core / `P8` full" and both halves are this
      // card's; no box has taken the `P8` half for itself yet, and one that
      // does must still land here rather than becoming unowned.
      { chapter: 'J', tag: 'P8', mayBeEmpty: true },
      { chapter: 'K', tag: 'P1' },
      { chapter: 'K', tag: 'P8' },
      { chapter: 'A', tag: 'P8' },
    ],
  },
];

/** What each card's header block on the board says today, as ticked/total.
 *
 *  Raise these in the same commit as the tick that moved them, with the card
 *  edited to match. `--check` prints the new block when they disagree. */
const ON_THE_BOARD = {
  P1: [13, 13],
  P2: [9, 9],
  P3: [11, 11],
  P4: [14, 14],
  P5: [5, 5],
  P6: [8, 8],
  P7: [5, 5],
  P8: [4, 4],
  P9: [13, 14],
};

// --- read the doc ----------------------------------------------------------

const lines = readFileSync(resolve(ROOT, DOC), 'utf8').split('\n');

/** The doc's chapters: `## A. Application frame and chrome \`P1\`` */
const chapters = [];
for (let i = 0; i < lines.length; i++) {
  const m = lines[i].match(/^## ([A-Z])\. (.+)$/);
  if (!m) continue;
  const [, letter, rest] = m;
  chapters.push({
    letter,
    // Chapter J's tag is "`P1` core / `P8` full"; the first is its default and
    // the second only ever reaches a box that tags itself.
    tag: rest.match(/`(P\d)`/)?.[1] ?? null,
    name: rest.replace(/\s*`P\d`.*$/, '').trim(),
    start: i,
    boxes: [],
  });
}

if (!chapters.length) {
  console.error(`${DOC} has no "## X." chapters. There is nothing to roll up.`);
  process.exit(2);
}

for (const [n, chapter] of chapters.entries()) {
  const end = n + 1 < chapters.length ? chapters[n + 1].start : lines.length;
  /** A box is one `- [ ]`/`- [x]` item and every continuation line indented
   *  under it, because these items run to paragraphs and the phase tag that
   *  moves a box to another card can sit in any of them. */
  for (let i = chapter.start; i < end; i++) {
    const m = lines[i].match(/^- \[( |x)\] (.*)$/);
    if (m) {
      chapter.boxes.push({ ticked: m[1] === 'x', text: m[2], line: i + 1 });
    } else if (chapter.boxes.length && /^ {2,}\S/.test(lines[i])) {
      chapter.boxes[chapter.boxes.length - 1].text += ' ' + lines[i].trim();
    }
  }
}

const problems = [];

/** The phase tag a box answers to: its own if it carries one, else its
 *  chapter's. A box in a chapter with no tag — chapter K — has to carry its
 *  own, or no card owns it. */
for (const chapter of chapters) {
  for (const box of chapter.boxes) {
    box.tag = box.text.match(/`(P\d)`/)?.[1] ?? chapter.tag;
    if (!box.tag) {
      problems.push(
        `${DOC}:${box.line} carries no \`P\` tag and chapter ${chapter.letter} has none\n` +
          `    either, so no phase card owns it. Tag the box or the chapter heading.`
      );
    }
  }
}

// --- hand the boxes to the cards -------------------------------------------

const byPair = new Map(); // "A/P1" -> boxes
for (const chapter of chapters) {
  for (const box of chapter.boxes) {
    if (!box.tag) continue;
    const key = `${chapter.letter}/${box.tag}`;
    if (!byPair.has(key)) byPair.set(key, []);
    byPair.get(key).push(box);
  }
}

const claimed = new Map(); // "A/P1" -> card
for (const card of CARDS) {
  card.boxes = [];
  for (const { chapter, tag, mayBeEmpty } of card.owns) {
    const key = `${chapter}/${tag}`;
    const other = claimed.get(key);
    if (other) {
      problems.push(
        `chapter ${chapter}'s \`${tag}\` boxes are claimed by both ${other.phase} and ` +
          `${card.phase} in CARDS.\n    A box belongs to one card or the totals here are fiction.`
      );
      continue;
    }
    claimed.set(key, card);
    if (!byPair.has(key)) {
      if (mayBeEmpty) continue;
      problems.push(
        `${card.phase} (${card.card}) claims chapter ${chapter}'s \`${tag}\` boxes and ${DOC}\n` +
          `    has none. Either the chapter was retagged or the card's parity target moved —\n` +
          `    fix CARDS in this file and say which it was.`
      );
      continue;
    }
    card.boxes.push(...byPair.get(key));
  }
  card.boxes.sort((a, b) => a.line - b.line);
  card.ticked = card.boxes.filter((b) => b.ticked).length;
  card.open = card.boxes.filter((b) => !b.ticked);
}

for (const [key, boxes] of byPair) {
  if (claimed.has(key)) continue;
  const [chapter, tag] = key.split('/');
  problems.push(
    `chapter ${chapter} has ${boxes.length} \`${tag}\` box(es) that no phase card owns\n` +
      `    (first at ${DOC}:${boxes[0].line}). They are in the doc's total and on nobody's\n` +
      `    card. Add the pair to a card's \`owns\` in this file.`
  );
}

if (problems.length) {
  console.error(`${DOC} and tools/phase-status.mjs disagree about who owns what:\n`);
  for (const p of problems) console.error(`  - ${p}`);
  console.error(
    `\nThe per-phase rollup is the board's copy of this doc, so it cannot be\n` +
      `generated until every box has exactly one owner.`
  );
  process.exit(2);
}

// --- report ----------------------------------------------------------------

/** These items are essays. Take the claim and leave the commentary: up to the
 *  first em-dash, which is where every one of them turns into its reasons.
 *  The trailing phase tag goes too — it is the doc's bookkeeping, and on a
 *  card whose own number disagrees with it (every card after P6) it is a
 *  second number arguing with the heading. */
const label = (box) => {
  let s = box.text.split(' — ')[0].replace(/\*\*/g, '').replace(/\s*`P\d`\s*$/, '').trim();
  if (s.length > 96) s = s.slice(0, 95).replace(/\s+\S*$/, '') + '…';
  return s;
};

/** Prose in these blocks is read on the board, but it is also read in a diff
 *  and in this terminal, so it wraps where the rest of the repository does. */
const wrap = (s, width = 74) => {
  const out = [];
  let line = '';
  for (const word of s.split(/\s+/)) {
    if (line && line.length + 1 + word.length > width) {
      out.push(line);
      line = word;
    } else {
      line = line ? `${line} ${word}` : word;
    }
  }
  if (line) out.push(line);
  return out;
};

/** "chapter **H. Effects**", "chapters **E. …** and **F. Text**" — naming the
 *  tags when a card owns only part of a chapter, which is chapter A twice
 *  over: P1 owns it except the `P8` keyboard line, and P9 owns that line and
 *  nothing else of it. */
const ownsPhrase = (card) => {
  const parts = [...new Set(card.owns.map((o) => o.chapter))].map((letter) => {
    const chapter = chapters.find((c) => c.letter === letter);
    const tags = [
      ...new Set(card.owns.filter((o) => o.chapter === letter).map((o) => o.tag)),
    ];
    const mine = chapter.boxes.filter((b) => tags.includes(b.tag)).length;
    const share =
      mine === chapter.boxes.length
        ? ''
        : ` (its \`${tags.join('`/`')}\` boxes — ${mine} of the chapter's ${chapter.boxes.length})`;
    return `**${letter}. ${chapter.name}**${share}`;
  });
  const noun = parts.length === 1 ? 'chapter' : 'chapters';
  const list =
    parts.length <= 1
      ? parts.join('')
      : parts.slice(0, -1).join(', ') + ' and ' + parts[parts.length - 1];
  return `${noun} ${list}`;
};

/** The block to paste at the top of the card's description. */
const block = (card) => {
  const out = [];
  const q = (s) => out.push(s ? `> ${s}` : '>');
  const p = (s) => wrap(s).forEach(q);
  q(`## Measured, not remembered — \`node tools/phase-status.mjs ${card.phase}\``);
  q('');
  if (!card.boxes.length) {
    p(`**This phase has no boxes in \`${DOC}\`.** It is measured by ${card.unmeasured}.`);
    q('');
    p(
      `So read this card for scope and the rest of the board for progress: a ` +
        `\`0\` here would be a count, and there is nothing counted. If the phase ` +
        `gets a checklist, give it one in \`${DOC}\` and an \`owns\` entry in ` +
        `\`tools/phase-status.mjs\` in the same commit.`
    );
  } else {
    p(
      `**${card.ticked} of ${card.boxes.length} boxes ticked** in \`${DOC}\` — ` +
        `this phase owns ${ownsPhrase(card)}.`
    );
    q('');
    const done = card.boxes.filter((b) => b.ticked);
    if (done.length) {
      q(`**Already in and driven by the test suite — do not rebuild:**`);
      for (const b of done) q(`- ${label(b)} (\`${DOC}:${b.line}\`)`);
      q('');
    }
    if (card.open.length) {
      q(`**Still open — this is what is left of the phase:**`);
      for (const b of card.open) q(`- ${label(b)} (\`${DOC}:${b.line}\`)`);
      q('');
      p(
        `Each line's own paragraph in the doc says what is already built behind ` +
          `it and what the missing part is; a box here is usually one named gap, ` +
          `not a feature with nothing behind it.`
      );
    } else {
      p(`**Nothing open.** Every box this phase owns is ticked.`);
    }
  }
  q('');
  p(
    `Generated from \`${DOC}\`; \`node tools/phase-status.mjs --check\` runs in` +
      ` every \`tools/run-app.sh\` build and fails when a tick lands in the doc` +
      ` without this card moving (JAN-255).`
  );
  return out.join('\n');
};

const args = process.argv.slice(2);
const wanted = args.filter((a) => /^P\d$/.test(a));
const check = args.includes('--check');

if (check) {
  const drift = [];
  for (const card of CARDS) {
    const pinned = ON_THE_BOARD[card.phase];
    if (!pinned) {
      drift.push(
        `${card.phase} (${card.card}) is in CARDS with no entry in ON_THE_BOARD, so\n` +
          `    nothing is watching it. Add one.`
      );
      continue;
    }
    const [ticked, total] = pinned;
    if (ticked === card.ticked && total === card.boxes.length) continue;
    drift.push(
      `${card.phase} — ${card.card} "${card.title}"\n` +
        `    the card's header says ${ticked} of ${total}; ${DOC} now counts ` +
        `${card.ticked} of ${card.boxes.length}.`
    );
  }
  for (const phase of Object.keys(ON_THE_BOARD)) {
    if (!CARDS.some((c) => c.phase === phase)) {
      drift.push(`ON_THE_BOARD pins ${phase}, which is not a card in CARDS. Remove one.`);
    }
  }
  if (!drift.length) process.exit(0);

  console.error(`The phase cards on the board no longer match ${DOC}:\n`);
  for (const d of drift) console.error(`  - ${d}`);
  console.error(
    `\nA tick is the easy half. Carry it to the card as well:\n` +
      `  1. node tools/phase-status.mjs ${
        CARDS.find((c) => {
          const p = ON_THE_BOARD[c.phase];
          return p && (p[0] !== c.ticked || p[1] !== c.boxes.length);
        })?.phase ?? 'P1'
      }\n` +
      `     and paste the block over the one at the top of that card's description.\n` +
      `  2. Move the card's status if the phase has started or finished.\n` +
      `  3. Update ON_THE_BOARD in tools/phase-status.mjs, in this same commit.\n` +
      `\nJAN-255 is why this fails the build: the board had drifted to "1 of 10\n` +
      `phases done" against a doc counting two thirds, and Jan was told that twice.`
  );
  process.exit(1);
}

const shown = wanted.length ? CARDS.filter((c) => wanted.includes(c.phase)) : CARDS;
if (!shown.length) {
  console.error(`No such phase: ${wanted.join(', ')}. Cards are ${CARDS.map((c) => c.phase).join(', ')}.`);
  process.exit(2);
}

if (!wanted.length) {
  const total = CARDS.reduce((n, c) => n + c.boxes.length, 0);
  const done = CARDS.reduce((n, c) => n + c.ticked, 0);
  console.log(`${DOC} — ${done} of ${total} boxes ticked\n`);
  console.log(`| Phase | Card | Chapters | Ticked |`);
  console.log(`| --- | --- | --- | --- |`);
  for (const card of CARDS) {
    const chs = card.owns.length
      ? [...new Set(card.owns.map((o) => o.chapter))].join(' + ')
      : '—';
    const count = card.boxes.length ? `${card.ticked}/${card.boxes.length}` : 'not measured';
    console.log(`| ${card.phase} | ${card.card} | ${chs} | ${count} |`);
  }
  console.log('');
}

for (const card of shown) {
  console.log(`${'='.repeat(78)}\n${card.phase} — ${card.card} — ${card.title}\n`);
  console.log(block(card));
  console.log('');
}
