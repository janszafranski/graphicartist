#!/usr/bin/env node
// The version scheme: decade . year month - increment.
//
//   node tools/version.mjs            print the current version
//   node tools/version.mjs --check    validate the VERSION file
//   node tools/version.mjs --next     print what the next version would be today
//   node tools/version.mjs --bump     write that next version to VERSION
//   node tools/version.mjs --json     the decoded parts, as JSON
//
// `VERSION` at the repo root is the single source of truth. CMake reads it,
// the binary reports it, `.jai` records it; nothing else holds a copy.

import { readFileSync, writeFileSync } from 'node:fs';
import { resolve, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const FILE = resolve(ROOT, 'VERSION');

// D.YMM-NN — one decade digit, one year digit, two month digits, two increment
// digits. Every field is fixed-width, which is what makes a plain string
// comparison order releases correctly.
export const PATTERN = /^(\d)\.(\d)(\d{2})-(\d{2})$/;

export function parse(text) {
  const m = PATTERN.exec(String(text).trim());
  if (!m) return null;
  const [, decade, year, month, increment] = m;
  const mm = Number(month);
  if (mm < 1 || mm > 12) return null;
  return {
    version: m[0],
    decade: Number(decade),
    year: Number(year),
    month: mm,
    increment: Number(increment),
  };
}

export function format({ decade, year, month, increment }) {
  return `${decade}.${year}${String(month).padStart(2, '0')}-${String(increment).padStart(2, '0')}`;
}

// A date maps onto the decade and year digits of its year within the century:
// 2026 → decade 2, year 6. The scheme therefore repeats every hundred years,
// which is a trade we are making knowingly for a five-character version.
export function periodOf(date) {
  const y = date.getFullYear() % 100;
  return { decade: Math.floor(y / 10), year: y % 10, month: date.getMonth() + 1 };
}

// Sortable within a century: 2.611 < 2.612 < 3.001.
export function periodKey({ decade, year, month }) {
  return decade * 1200 + year * 120 + month;
}

export function samePeriod(a, b) {
  return periodKey(a) === periodKey(b);
}

// Within a month the increment goes up; a new month starts again at 01.
export function next(current, date) {
  const now = periodOf(date);
  if (current && samePeriod(current, now)) {
    return format({ ...now, increment: current.increment + 1 });
  }
  return format({ ...now, increment: 1 });
}

export function read() {
  return readFileSync(FILE, 'utf8').trim();
}

// ------------------------------------------------------------------- main ---

if (resolve(process.argv[1] ?? '') === resolve(fileURLToPath(import.meta.url))) {
  const raw = read();
  const current = parse(raw);
  const now = new Date();

  if (process.argv.includes('--check')) {
    const problems = [];
    if (!current) {
      problems.push(`VERSION is "${raw}", which is not D.YMM-NN (e.g. 2.611-01)`);
    } else {
      if (current.increment < 1) problems.push('the increment starts at 01, not 00');
      // A version is stamped when a build is released, so one from an earlier
      // month is normal and one from a later month cannot be.
      if (periodKey(current) > periodKey(periodOf(now))) {
        problems.push(
          `VERSION is ${current.version}, which is dated after today ` +
            `(${now.toISOString().slice(0, 10)})`,
        );
      }
    }
    for (const p of problems) console.log(`FAIL  ${p}`);
    console.log(problems.length === 0 ? `version: OK — ${raw}` : `version: ${problems.length} problem(s)`);
    process.exit(problems.length === 0 ? 0 : 1);
  }

  if (!current) {
    console.error(`VERSION is "${raw}", which is not D.YMM-NN (e.g. 2.611-01)`);
    process.exit(1);
  }

  if (process.argv.includes('--json')) {
    console.log(JSON.stringify({ ...current, cmake: cmakeVersion(current) }, null, 2));
  } else if (process.argv.includes('--next')) {
    console.log(next(current, now));
  } else if (process.argv.includes('--bump')) {
    const v = next(current, now);
    writeFileSync(FILE, v + '\n');
    console.log(`VERSION ${raw} → ${v}`);
  } else {
    console.log(raw);
  }
}

// CMake's `project(... VERSION)` takes digits and dots only, so the hyphen
// becomes a third component. This is for packaging metadata; the string the
// user sees is always the one in VERSION.
export function cmakeVersion({ decade, year, month, increment }) {
  return `${decade}.${year}${String(month).padStart(2, '0')}.${increment}`;
}
