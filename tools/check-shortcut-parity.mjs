#!/usr/bin/env node
// just a... GRAPHICartist — the keyboard is specified and bound in two places,
// and this is what stops them being two keyboards.
//
//   node tools/check-shortcut-parity.mjs
//
// docs/FEATURE-PARITY.md chapter A's last box is "full keyboard shortcut
// parity". The suite's census proves the keys the window binds actually fire;
// this proves the set it binds is the set that was specified. A menu item or a
// tool that gains a key in `docs/UI-SPEC.md` and nothing binds it fails the
// build, and so does the reverse — a key bound in `app/src/Shortcuts.cpp` that
// no table in the spec asks for.
//
// Three comparisons, and the third is the one that had already drifted:
//
//  1. §3.1's table and §5.1's `Key` column against `Shortcuts::defaults()`,
//     both directions, by command id and by sequence.
//  2. the defaults table against itself: one sequence, one command. Two
//     QActions on one sequence is Qt's AmbiguousShortcut, where *neither*
//     fires and nothing on screen says why (FORMATS §38.3).
//  3. §4's `Shortcut` column against the key the menu item behind each button
//     is specified to have. A standard-toolbar tip is a claim about a key, and
//     items 12 and 13 claimed `Ctrl+Shift+]` and `Ctrl+Shift+[` while the menu
//     bound `Ctrl+Shift+Up` and `Ctrl+Shift+Down` — a tip naming a key that
//     did nothing, which no amount of looking at either file on its own would
//     have found. Which item a button stands for is only written down in
//     `MainWindow::standardToolbarMenuPaths`, so that is read too.
//
// "Measured, not remembered" has a limit here and it is worth naming: this
// compares two *texts*. Whether the window answers to any of them is a
// question for `ShellTest::everyShortcutIsBoundWhereTheSpecSaysAndFires`,
// which presses the keys.

import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SPEC = resolve(ROOT, 'spec/ui-spec.json');
const TABLE = resolve(ROOT, 'app/src/Shortcuts.cpp');
const WINDOW = resolve(ROOT, 'app/src/MainWindow.cpp');

const problems = [];

const spec = JSON.parse(readFileSync(SPEC, 'utf8'));

/* ------------------------------------------------- what the spec asks for --- */

/** command id -> { key, where } */
const specced = new Map();
for (const s of spec.shortcuts) specced.set(s.command, { key: s.key, where: '§3.1' });
for (const slot of spec.drawingToolbar) {
  if (slot.kind !== 'tool' || !slot.key) continue;
  specced.set(`Tool: ${slot.label}`, { key: slot.key, where: '§5.1' });
}

/* ------------------------------------------------- what the build binds --- */

/** The region of Shortcuts.cpp that is the table, so a `menu(...)` in a
 *  comment or in a test fixture elsewhere in the file cannot be read as a
 *  binding. */
function tableRegion() {
  const text = readFileSync(TABLE, 'utf8');
  const from = text.indexOf('const QVector<Binding> &table()');
  if (from < 0) {
    console.error('check-shortcut-parity: Shortcuts::defaults() has no table() behind it.');
    process.exit(1);
  }
  const to = text.indexOf('\n}', from);
  return text.slice(from, to);
}

const ROW = /\b(menu|tool|window)\(\s*"([^"]*)"\s*,\s*"([^"]*)"\s*(?:,\s*QKeySequence::(\w+)\s*)?\)/g;

/** command id -> { key, standard } */
const bound = new Map();
for (const m of tableRegion().matchAll(ROW)) {
  const [, kind, name, key, standard] = m;
  const command =
    kind === 'menu' ? name : kind === 'tool' ? `Tool: ${name}` : `Window: ${name}`;
  if (bound.has(command))
    problems.push(`${command} is in Shortcuts::defaults() twice`);
  bound.set(command, { key, standard: standard ?? null });
}
if (!bound.size) {
  console.error('check-shortcut-parity: Shortcuts::defaults() parsed to nothing.');
  process.exit(1);
}

/* ------------------------------------------------------- 1. both directions --- */

for (const [command, { key, where }] of [...specced].sort()) {
  const have = bound.get(command);
  if (!have) {
    problems.push(
      `${where} specifies "${key}" for ${command} and nothing binds it.\n` +
        `    Add a row to Shortcuts::defaults() in app/src/Shortcuts.cpp.`,
    );
    continue;
  }
  if (have.key !== key)
    problems.push(
      `${command}: ${where} says "${key}", Shortcuts::defaults() binds "${have.key}".`,
    );
}

for (const [command, { key }] of [...bound].sort()) {
  if (specced.has(command)) continue;
  problems.push(
    `Shortcuts::defaults() binds "${key}" to ${command}, which no table in\n` +
      `    docs/UI-SPEC.md asks for. Put it in §3.1 (or §5.1, for a tool), or take\n` +
      `    the row out — an undocumented key is a key nobody can find.`,
  );
}

/* -------------------------------------------------------- 2. one key, once --- */

const holder = new Map();
for (const [command, { key }] of bound) {
  if (!key) continue;
  if (holder.has(key))
    problems.push(
      `"${key}" is bound to both ${holder.get(key)} and ${command}. Qt answers a\n` +
        `    sequence held twice with AmbiguousShortcut: neither of them fires.`,
    );
  else holder.set(key, command);
}

/* ----------------------------------------- 3. §4's tips name the right key --- */

/** `MainWindow::standardToolbarMenuPaths`'s table: which menu item each §4
 *  button is a second way to reach. */
function toolbarToMenu() {
  const text = readFileSync(WINDOW, 'utf8');
  const from = text.indexOf('MainWindow::standardToolbarMenuPaths()');
  if (from < 0) {
    console.error(
      'check-shortcut-parity: MainWindow::standardToolbarMenuPaths() is gone, so\n' +
        'nothing says which menu item a §4 button stands for.',
    );
    process.exit(1);
  }
  const to = text.indexOf('return toMenu;', from);
  const out = new Map();
  for (const m of text.slice(from, to).matchAll(/\{"([^"]*)",\s*"([^"]*)"\}/g))
    out.set(m[1], m[2]);
  return out;
}

/** The §4 cell's primary key. The column is a key, or an arrow's menu, or both
 *  — item 9 is "Ctrl+V · arrow: In Place, Format, Special…" — so the first
 *  clause is taken and only when it looks like a sequence rather than prose. */
function primaryKey(cell) {
  if (!cell) return null;
  const first = cell.split('·')[0].trim();
  if (!first) return null;
  return /^(Ctrl|Alt|Shift|Meta|F\d|Del|Ins|Esc|Tab)\b/.test(first) ? first : null;
}

const toMenu = toolbarToMenu();
const menuPaths = new Set();
{
  const walk = (items, prefix) => {
    for (const i of items) {
      if (i.kind === 'sep') continue;
      const path = `${prefix} ▸ ${i.label}`;
      menuPaths.add(path);
      walk(i.items ?? [], path);
    }
  };
  for (const m of spec.menus) walk(m.items, m.label);
}

let tips = 0;
for (const control of spec.standardToolbar) {
  if (control.kind !== 'control') continue;
  const path = toMenu.get(control.label);
  if (!path) continue; // Overlays, item 18: the one button that is not a menu item
  if (!menuPaths.has(path))
    problems.push(
      `MainWindow::standardToolbarMenuPaths maps §4's "${control.label}" to\n` +
        `    "${path}", which is not a menu item in §3.`,
    );
  const claimed = primaryKey(control.shortcut);
  if (!claimed) continue;
  ++tips;
  const key = specced.get(path)?.key ?? null;
  if (key === null)
    problems.push(
      `§4 item "${control.label}" claims "${claimed}", but §3.1 gives ${path} no key\n` +
        `    at all — so the tip names a key that does nothing.`,
    );
  else if (key !== claimed)
    problems.push(
      `§4 item "${control.label}" claims "${claimed}"; §3.1 binds ${path} to "${key}".\n` +
        `    The tip is read off the binding at run time, so the column is the one\n` +
        `    that is wrong. Fix §4's Shortcut cell.`,
    );
}

/* ----------------------------------------------------------------- report --- */

if (problems.length) {
  for (const p of problems) console.error(`check-shortcut-parity: ${p}`);
  console.error(
    `\n${problems.length} problem(s). docs/UI-SPEC.md §3.1 and §5.1 are the keyboard;\n` +
      `app/src/Shortcuts.cpp is what binds it. They have to be the same list.`,
  );
  process.exit(1);
}

const tools = [...bound.keys()].filter((c) => c.startsWith('Tool: ')).length;
const windowKeys = [...bound.keys()].filter((c) => c.startsWith('Window: ')).length;
const standards = [...bound.values()].filter((b) => b.standard).length;
console.log(
  `shortcut parity: ${bound.size} keys bound — ${bound.size - tools - windowKeys} menu, ` +
    `${tools} tool, ${windowKeys} window (${standards} are Qt standard keys, ` +
    `${tips} §4 tips checked): OK`,
);
