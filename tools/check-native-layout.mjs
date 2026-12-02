#!/usr/bin/env node
// Checks the native shell's real layout against the UI spec's §6.2 A+B rule.
//
//   node tools/check-native-layout.mjs
//
// tools/build-context-toolbars.mjs measures the HTML mockup with an estimated
// 5.7px average character advance. That estimate is what the spec's published
// widths are based on, and it is not the truth: the application lays its rows
// out with the platform's real font metrics, control padding and border boxes.
// This runs the binary's own --measure mode and holds the spec to what the
// application actually does.
//
// The native numbers are authoritative. When this disagrees with
// spec/context-toolbar-widths.json, fix the zoning in docs/UI-SPEC.md.

import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const BINARY = resolve(ROOT, 'app/build/graphicsartist');
const ESTIMATES = resolve(ROOT, 'spec/context-toolbar-widths.json');

if (!existsSync(BINARY)) {
  console.log(`FAIL  ${BINARY} is not built. Run:`);
  console.log('  cmake -S app -B app/build -G Ninja && cmake --build app/build');
  process.exit(1);
}

const measured = JSON.parse(
  execFileSync(BINARY, ['--measure'], {
    encoding: 'utf8',
    env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' },
  }),
);
const estimated = JSON.parse(readFileSync(ESTIMATES, 'utf8')).rows;

const problems = [];
const deltas = [];

for (const [id, row] of Object.entries(measured.rows)) {
  if (!row.fitsAt1024) {
    problems.push(
      `${id}: zones A+B lay out at ${row['A+B']}px, over the ${measured.availableAt1024}px ` +
        'floor — move a cluster to B2 in docs/UI-SPEC.md',
    );
  }
  const guess = estimated[id];
  if (guess) deltas.push({ id, native: row.total, estimate: guess.width });
}

const missing = Object.keys(estimated).filter((id) => !(id in measured.rows));
for (const id of missing) problems.push(`${id} is in the spec's widths but the app has no row for it`);

deltas.sort((a, b) => Math.abs(b.native - b.estimate) - Math.abs(a.native - a.estimate));
const spread = deltas.map((d) => (d.native - d.estimate) / d.estimate);
const mean = spread.reduce((a, b) => a + b, 0) / (spread.length || 1);

console.log(`${deltas.length} rows measured natively; mean width ${(mean * 100).toFixed(1)}% ` +
  'vs the mockup estimate');
console.log('largest disagreements (native vs estimate):');
for (const d of deltas.slice(0, 5))
  console.log(`  ${d.id.padEnd(26)} ${String(d.native).padStart(5)}  vs ${String(d.estimate).padStart(5)}`);
console.log(`worst A+B: ${measured.worstTool} at ${measured.worstAB} of ${measured.availableAt1024}px`);

for (const p of problems) console.log(`FAIL  ${p}`);
console.log(problems.length === 0 ? 'native A+B rule: OK' : `native A+B rule: ${problems.length} problem(s)`);
process.exit(problems.length === 0 ? 0 : 1);
