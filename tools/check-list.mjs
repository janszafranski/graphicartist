#!/usr/bin/env node
/* just a... GRAPHICartist — CI and run-app.sh still agree on what a gate is.
 *
 *   node tools/check-list.mjs
 *
 * `.github/workflows/gates.yml` runs the guards that `tools/run-app.sh` runs
 * ahead of the compile, and it runs them from a list of its own. Two lists of
 * the same thing drift; that is what JAN-905's list of five test cases did,
 * silently, until `main` sat red for seventeen hours under a green check. This
 * file is the cheap thing that stops the same story happening to this list.
 *
 * It fails when a gate is in one list and not the other, and when the two are
 * in different orders — the order matters only so that a red CI run reads like
 * a red local run, which is what somebody comparing the two needs.
 *
 * Why there is a list at all
 * --------------------------
 * There is no manifest. The gates are `node tools/...` lines in a shell script,
 * interleaved with generators that *write* tracked files, so a read-only check
 * cannot simply run everything the script runs. Telling the two apart is this
 * file's whole job, and it does it structurally rather than by naming the ten:
 *
 *   * Only the region of `run-app.sh` **above** the `cmake -S app -B` line
 *     counts. A guard that runs after the compile is a different thing in a
 *     different place, and this card (JAN-940) was about the ones in front of
 *     it, which is why a trip wire there stops every checkout dead.
 *   * `build-*.mjs` is a generator, not a gate. It writes `spec/`, the
 *     stylesheet glyphs or `docs/guide/`, so running it in CI would either
 *     change the tree under the checks or need a diff afterwards to mean
 *     anything. Whether a generated file is stale against its source is a real
 *     question and not this one.
 *   * `EXCLUDED` below is the explicit list of everything else that is in
 *     `run-app.sh` and deliberately not in CI. It is named rather than
 *     pattern-matched so that adding to it is a visible decision.
 *
 * So: add a gate to `run-app.sh` and this goes red until it is added to
 * `gates.yml` too. That is the only thing it is for.
 *
 * It is not itself in `run-app.sh`. A local run does not have a CI workflow to
 * disagree with, and putting it there would make it the eleventh gate it is
 * supposed to be counting.
 */
import { readFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SCRIPT = 'tools/run-app.sh';
const WORKFLOW = '.github/workflows/gates.yml';

/* In run-app.sh ahead of the compile, and deliberately not run in CI. Each one
 * wants a reason, because a silent exclusion is the fault this file exists to
 * catch. */
const EXCLUDED = new Map([
  [
    'tools/version.mjs --check',
    'JAN-940 named the ten gates it was moving and put changing what is ' +
      'enforced out of scope',
  ],
]);

const read = (f) => readFileSync(resolve(ROOT, f), 'utf8');

// --------------------------------------------------- what run-app.sh runs ---

const script = read(SCRIPT).split('\n');
const compile = script.findIndex((l) => /^cmake -S app -B/.test(l));
if (compile < 0) {
  console.error(
    `check-list: ${SCRIPT} has no \`cmake -S app -B\` line, so there is no ` +
      'point to measure "before the compile" against. If the configure step ' +
      'moved or was rewritten, this file has to learn the new shape.',
  );
  process.exit(1);
}

/** `tools/check-theme.mjs`, or `tools/phase-status.mjs --check`. */
const invocation = (line) => {
  const m = line.match(/^node (tools\/[\w.-]+\.mjs)(.*)$/);
  if (!m) return null;
  // Drop the redirection run-app.sh puts on every one of them.
  const args = m[2].replace(/[12]?>\s*\S+/g, '').replace(/2>&1/g, '').trim();
  return args ? `${m[1]} ${args}` : m[1];
};

const wanted = [];
for (const line of script.slice(0, compile)) {
  const inv = invocation(line);
  if (!inv) continue;
  if (inv.startsWith('tools/build-')) continue; // a generator, not a gate
  if (EXCLUDED.has(inv)) continue;
  wanted.push(inv);
}

// ----------------------------------------------------- what gates.yml runs ---

const got = read(WORKFLOW)
  .split('\n')
  .map((l) => l.match(/^\s*run_gate (tools\/[\w.-]+\.mjs.*?)\s*$/))
  .filter(Boolean)
  .map((m) => m[1]);

// ------------------------------------------------------------------ done ---

const problems = [];

for (const inv of wanted) {
  if (!got.includes(inv)) {
    problems.push(
      `${SCRIPT} runs \`node ${inv}\` before the compile and ${WORKFLOW} does ` +
        `not — add \`run_gate ${inv}\`, or give it a reason in EXCLUDED here`,
    );
  }
}

for (const inv of got) {
  if (!wanted.includes(inv)) {
    problems.push(
      `${WORKFLOW} runs \`run_gate ${inv}\` and ${SCRIPT} does not run it ` +
        'before the compile — CI is asserting something no local run does',
    );
  }
}

if (!problems.length && wanted.join('\n') !== got.join('\n')) {
  problems.push(
    `the same ${wanted.length} gates are in both, in different orders — a red ` +
      'CI run should read like a red local run. ' +
      `${SCRIPT}: ${wanted.join(', ')}`,
  );
}

if (problems.length) {
  console.error(`check-list: ${problems.length} problem(s)`);
  for (const p of problems) console.error(`  ${p}`);
  process.exit(1);
}

const excused = [...EXCLUDED.keys()];
console.log(
  `check-list: OK — ${WORKFLOW} runs the same ${wanted.length} gate(s) ` +
    `${SCRIPT} runs before the compile, in the same order` +
    (excused.length ? ` (${excused.join(', ')} excused)` : ''),
);
