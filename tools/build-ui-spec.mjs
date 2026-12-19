#!/usr/bin/env node
// Parses docs/UI-SPEC.md into spec/ui-spec.json and lints the result.
//
//   node tools/build-ui-spec.mjs          build + lint
//   node tools/build-ui-spec.mjs --check  lint only, no write
//
// The markdown is the single source of truth. This script never edits it; if a
// check fails, fix the prose. Phase 1 consumes spec/ui-spec.json, not the prose,
// so the two can never drift apart silently.

import { readFileSync, writeFileSync, readdirSync, mkdirSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SRC = resolve(ROOT, 'docs/UI-SPEC.md');
const OUT = resolve(ROOT, 'spec/ui-spec.json');
const PARITY = resolve(ROOT, 'docs/FEATURE-PARITY.md');
const ICON_DIR = resolve(ROOT, 'assets/icons');

const checkOnly = process.argv.includes('--check');
const problems = [];
const fail = (where, msg) => problems.push({ level: 'error', where, msg });
const warn = (where, msg) => problems.push({ level: 'warn', where, msg });

// ---------------------------------------------------------------- markdown ---

const text = readFileSync(SRC, 'utf8');
const lines = text.split('\n');

const headings = [];
lines.forEach((line, i) => {
  const m = /^(#{2,4})\s+(.+?)\s*$/.exec(line);
  if (m) headings.push({ level: m[1].length, title: m[2], line: i });
});
headings.forEach((h, i) => {
  const next = headings.slice(i + 1).find((x) => x.level <= h.level);
  h.end = next ? next.line : lines.length;
});

/** Heading whose title starts with `prefix` (e.g. "7.7", "10.1"). */
function section(prefix) {
  const h = headings.find(
    (x) => x.title.startsWith(prefix + ' ') || x.title.startsWith(prefix + '. ') || x.title === prefix,
  );
  if (!h) throw new Error(`UI-SPEC.md: no section "${prefix}"`);
  return h;
}

function splitRow(line) {
  return line
    .replace(/^\s*\|/, '')
    .replace(/\|\s*$/, '')
    .split('|')
    .map((c) => c.trim());
}

/** Every pipe table between two line numbers, in order. */
function tablesIn(from, to) {
  const out = [];
  for (let i = from; i < to; i++) {
    if (!/^\s*\|/.test(lines[i])) continue;
    if (!/^\s*\|[\s:|-]+\|\s*$/.test(lines[i + 1] ?? '')) continue;
    const header = splitRow(lines[i]);
    const rows = [];
    let j = i + 2;
    for (; j < to && /^\s*\|/.test(lines[j]); j++) rows.push(splitRow(lines[j]));
    out.push({ header, rows, line: i + 1 });
    i = j - 1;
  }
  return out;
}

function tableOf(prefix, index = 0) {
  const h = section(prefix);
  const t = tablesIn(h.line + 1, h.end)[index];
  if (!t) throw new Error(`UI-SPEC.md: section "${h.title}" has no table #${index}`);
  return { ...t, heading: h.title };
}

/** Prose (non-table, non-heading) lines of a section, joined. */
function proseOf(prefix) {
  const h = section(prefix);
  return lines
    .slice(h.line + 1, h.end)
    .filter((l) => !/^\s*\|/.test(l) && !/^\s*$/.test(l) && !/^>/.test(l))
    .join(' ')
    .replace(/\s+/g, ' ')
    .trim();
}

const code = (s) => [...s.matchAll(/`([^`]+)`/g)].map((m) => m[1]);
const firstCode = (s) => code(s)[0] ?? null;
const dash = (s) => (s === '—' || s === '' ? null : s);
const slug = (s) =>
  s
    .toLowerCase()
    .replace(/[—–]/g, '-')
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-|-$/g, '');

/** "`radio` ×4" -> { type: 'radio', count: 4 } */
function parseType(cell) {
  const codes = code(cell);
  const mult = /×\s*(\d+)/.exec(cell);
  return {
    type: codes[0] ?? (slug(cell.replace(/×\s*\d+/, '')) || null),
    extra: codes.slice(1),
    count: mult ? Number(mult[1]) : 1,
    raw: cell,
  };
}

const col = (header, ...names) => {
  for (const n of names) {
    const i = header.findIndex((h) => h.toLowerCase() === n.toLowerCase());
    if (i >= 0) return i;
  }
  return -1;
};

// ------------------------------------------------------------- vocabulary ---

function readVocabulary() {
  const out = {};
  for (const idx of [0, 1]) {
    let t;
    try {
      t = tableOf('1.1', idx);
    } catch {
      break;
    }
    for (const r of t.rows) {
      const c = firstCode(r[0]);
      if (c) out[c] = { control: r[1], metrics: r[2] ?? null };
    }
  }
  return out;
}

// ---------------------------------------------------------------- regions ---

function readRegions() {
  const t = tableOf('2.2');
  return t.rows
    .filter((r) => r[0])
    .map((r) => ({
      region: r[0].replace(/\*\*/g, ''),
      size: r[1],
      resizable: r[2],
      collapsible: r[3],
      notes: dash(r[4] ?? '') || null,
    }));
}

// --------------------------------------------------------------- menu bar ---

// "Open Recent ▸"                  -> submenu, members unstated
// "New ▸ (Drawing, Presentation)"  -> submenu with two members
// "Restore Last Session (g. 16)"   -> item carrying a guide reference
// "—"                              -> separator
function parseMenuItem(raw) {
  let s = raw.trim();
  let ref = null;
  s = s
    .replace(/\(g\.\s*([^)]+)\)\s*$/, (_, r) => {
      ref = `g. ${r.trim()}`;
      return '';
    })
    .trim();
  if (s === '—' || s === '') return { kind: 'sep' };

  const sub = /^(.*?)\s*▸\s*(?:\((.*)\))?$/.exec(s);
  if (sub) {
    const members = (sub[2] ?? '')
      .split(',')
      .map((m) => m.trim())
      .filter(Boolean);
    return {
      kind: 'submenu',
      label: sub[1].trim(),
      id: slug(sub[1]),
      items: members.map((label) => ({ kind: 'item', label, id: slug(label) })),
      ref,
    };
  }
  return { kind: 'item', label: s, id: slug(s), ref };
}

function readMenus() {
  const t = tableOf('3');
  return t.rows
    .filter((r) => r[0])
    .map((r) => {
      const label = r[0].replace(/\*\*/g, '').trim();
      return {
        label,
        id: slug(label),
        items: r[1].split('·').map(parseMenuItem),
      };
    });
}

// ------------------------------------------------------------- shortcuts ---

/** §3.1's table. The tool column's own keys are §5.1's `Key` column and are
 *  **not** read here: one key, one place it is written down.
 *
 *  A command whose cell starts `Window: ` has no menu item behind it — §11.3's
 *  F4 is the only one — and is marked so that the parity check does not try to
 *  resolve it against the menus and then report a path that was never one. */
function readShortcuts() {
  const t = tableOf('3.1');
  const out = [];
  for (const r of t.rows) {
    const command = firstCode(r[0] ?? '');
    if (!command) continue;
    const window = command.startsWith('Window: ');
    out.push({
      command,
      kind: window ? 'window' : 'menu',
      key: firstCode(r[1] ?? ''),
      source: stripCode(r[2] ?? '') || null,
    });
  }
  return out;
}

// ------------------------------------------------------- standard toolbar ---

function readStandardToolbar() {
  const t = tableOf('4');
  const out = [];
  for (const r of t.rows) {
    if (firstCode(r[1]) === 'sep') {
      out.push({ kind: 'sep' });
      continue;
    }
    if (!r[0]) continue;
    out.push({
      kind: 'control',
      n: Number(r[0]),
      label: r[1],
      ...parseTypeFields(r[2]),
      icon: firstCode(r[3] ?? ''),
      shortcut: dash(stripCode(r[4] ?? '')) || null,
    });
  }
  return out;
}

const stripCode = (s) => s.replace(/`/g, '');

function parseTypeFields(cell) {
  const p = parseType(cell);
  return p.count > 1 ? { type: p.type, count: p.count } : { type: p.type };
}

// -------------------------------------------------------- drawing toolbar ---

function readDrawingToolbar() {
  const t = tableOf('5.1');
  const slots = [];
  for (const r of t.rows) {
    if (firstCode(r[1]) === 'sep') {
      slots.push({ kind: 'sep' });
      continue;
    }
    if (!r[0]) continue;
    const label = r[1].replace(/\*\*/g, '').replace(/\s*▸\s*$/, '').trim();
    const members = dash(r[2])
      ? r[2].split('·').map((m) => m.trim()).filter(Boolean)
      : [];
    slots.push({
      kind: 'tool',
      n: Number(r[0]),
      label,
      id: slug(label),
      flyout: members.length > 0,
      members: members.map((m) => ({ label: m, id: slug(m) })),
      key: firstCode(r[3] ?? '') ?? null,
    });
  }
  return slots;
}

// -------------------------------------------------- context toolbar (§7) ---

// Section title -> the Drawing-toolbar tool the row belongs to, where slugging
// the title is not enough.
const TOOL_ALIASES = {
  'pointer-nothing-selected': { tool: 'pointer', state: 'empty' },
  'pointer-object-s-selected': { tool: 'pointer', state: 'selection' },
  'smart-shapes': { tool: 'smart-shapes', coversMembers: true },
};

function readContextToolbars() {
  const tools = [];
  for (const h of headings.filter((x) => /^7\.\d+ /.test(x.title))) {
    const [num, ...rest] = h.title.split(' ');
    const title = rest.join(' ');
    const id = slug(title);
    const alias = TOOL_ALIASES[id] ?? {};
    const tbl = tablesIn(h.line + 1, h.end)[0];
    if (!tbl) {
      fail(`§${num}`, `"${title}" has no control table`);
      continue;
    }
    const H = tbl.header;
    const ci = {
      n: col(H, '#'),
      label: col(H, 'Control'),
      type: col(H, 'Type'),
      zone: col(H, 'Zone'),
      values: col(H, 'Values'),
      def: col(H, 'Default'),
      notes: col(H, 'Notes'),
    };
    const controls = [];
    for (const r of tbl.rows) {
      if (firstCode(r[ci.label]) === 'sep') {
        controls.push({ kind: 'sep' });
        continue;
      }
      if (!r[ci.n]) continue;
      const p = parseType(r[ci.type]);
      const notes = ci.notes >= 0 ? dash(r[ci.notes] ?? '') : null;
      controls.push({
        kind: 'control',
        n: Number(r[ci.n].replace(/[^\d]/g, '')),
        label: r[ci.label].replace(/\*\*/g, ''),
        type: p.type,
        count: p.count,
        zone: dash(r[ci.zone] ?? '') || null,
        values: dash(r[ci.values] ?? ''),
        default: dash(r[ci.def] ?? ''),
        defaultStated: (r[ci.def] ?? '').trim() !== '',
        notes,
        selectionOnly: /\bsel\b/.test(notes ?? ''),
      });
    }
    const firstN = controls.find((c) => c.kind === 'control')?.n ?? 1;
    tools.push({
      section: num,
      title,
      id,
      tool: alias.tool ?? id,
      state: alias.state ?? null,
      coversMembers: alias.coversMembers ?? false,
      extendsPrevious: firstN !== 1 ? tools[tools.length - 1]?.id ?? null : null,
      intro: proseOf(num) || null,
      controls,
    });
  }
  return tools;
}

// ------------------------------------------------- overlays and object bar ---

// A §8 segment carries two kinds of parenthetical: a guide reference —
// "(g. 115)" — and the control's own value list — "(B/W, Logo, Photo)". The
// §7 tables have a Values column to put the second in; §8 has only prose, so
// it has to be read out of the cell. Dropping it was silent: a `split` with
// no values builds an arrow menu holding one disabled entry, and a `drop`
// with no values builds a combo holding one placeholder, so everything
// looked present and nothing could be wired to it.
function overlayValues(seg, type, count) {
  // The types that have members, and the two numeric ones. "Objects `label`
  // (count)" describes its own content, it does not list values — and a §8
  // `spin` with no range stated builds as a whole-number field, which is why
  // the two that need decimals say so.
  //
  // A `btn` or `tgl` carries no values when there is one of it — "Cutout…
  // `btn` (g. 115)" is a guide reference and nothing else — but a *run* of them
  // needs its members named, or Controls builds n buttons that share one label
  // and differ by nothing a lookup can ask for. §8's "Distribute `btn`×2" was
  // the one such run in the table, and both its buttons were unreachable
  // (JAN-806).
  if (['btn', 'tgl'].includes(type)) return count > 1 ? parenthetical(seg) : null;
  if (!['split', 'drop', 'combo', 'radio', 'spin', 'slide'].includes(type)) return null;
  return parenthetical(seg);
}

/** The first parenthetical after the type code that is not a guide reference. */
function parenthetical(seg) {
  const after = seg.slice(seg.lastIndexOf('`') + 1);
  for (const m of after.matchAll(/\(([^)]*)\)/g)) {
    const inner = m[1].trim();
    if (/^g\.\s*\d/.test(inner)) continue; // a guide reference
    if (!inner) continue;
    return inner;
  }
  return null;
}

function readOverlays() {
  const t = tableOf('8');
  return t.rows
    .filter((r) => r[0])
    .map((r) => {
      const selection = r[0].replace(/\*\*/g, '');
      const cell = r[1];
      // Two rows are substitution rules in prose ("the full §7.28 row replaces
      // ...") rather than lists of appended controls. They have no control
      // types, which is how we tell them apart.
      if (code(cell).length === 0) {
        return { selection, id: slug(selection), kind: 'substitution', rule: cell, controls: [] };
      }
      return {
        selection,
        id: slug(selection),
        kind: 'append',
        raw: cell,
        controls: cell.split('·').map((c) => {
          const seg = c.trim();
          const p = parseType(seg);
          return {
            label: seg
              .replace(/`[^`]+`/g, '')
              .replace(/×\s*\d+/, '')
              .replace(/\([^)]*\)/g, '')
              .replace(/\s+/g, ' ')
              .trim(),
            type: code(seg)[0] ?? null,
            count: p.count,
            values: overlayValues(seg, code(seg)[0] ?? null, p.count),
            raw: seg,
          };
        }),
      };
    });
}

function readObjectBar() {
  const t = tableOf('9');
  return t.rows
    .filter((r) => r[0])
    .map((r) => ({
      selection: r[0],
      buttons: r[1].split('·').map((b) => b.trim()),
    }));
}

// -------------------------------------------------------------- the dock ---

function readDock() {
  const groups = tableOf('10.1', 0).rows
    .filter((r) => r[0])
    .map((r) => ({
      group: r[0].replace(/\*\*/g, ''),
      defaultHeight: r[1],
      tabs: r[2].split('·').map((s) => s.trim()),
    }));
  const bottom = tableOf('10.1', 1).rows
    .filter((r) => r[0])
    .map((r) => ({
      mode: r[0].replace(/\*\*/g, ''),
      // A dash means the mode carries nothing — Drawing, which has nothing
      // timeline-shaped to show.
      tabs: dash(r[1]) ? r[1].split('·').map((s) => s.trim()) : [],
      default: r[2],
    }));

  const panels = [];
  const h103 = section('10.3');
  for (const h of headings.filter((x) => x.level === 4 && x.line > h103.line && x.line < h103.end)) {
    const [name, ...place] = h.title.split('—').map((s) => s.trim());
    const tbl = tablesIn(h.line + 1, h.end)[0];
    if (!tbl) {
      fail('§10.3', `panel "${name}" has no control table`);
      continue;
    }
    const placement = place.join(' — ');
    const height = /(\d+)px/.exec(placement);
    panels.push({
      name,
      id: slug(name),
      placement,
      group: /group (\d)/.exec(placement)?.[1] ?? null,
      defaultHeight: height ? Number(height[1]) : null,
      controls: tbl.rows
        .filter((r) => r[0])
        .map((r) => {
          const p = parseType(r[1]);
          return {
            label: r[0],
            type: p.type,
            count: p.count,
            extra: p.extra,
            values: dash(r[2] ?? ''),
          };
        }),
    });
  }
  return { groups, bottom, panels };
}

// ------------------------------------------------------------------ build ---

const spec = {
  $generatedBy: 'tools/build-ui-spec.mjs',
  $source: 'docs/UI-SPEC.md',
  $note: 'Generated. Edit docs/UI-SPEC.md and re-run the build; never hand-edit this file.',
  scale: '100%',
  controlVocabulary: readVocabulary(),
  regions: readRegions(),
  menus: readMenus(),
  shortcuts: readShortcuts(),
  standardToolbar: readStandardToolbar(),
  drawingToolbar: readDrawingToolbar(),
  contextToolbars: readContextToolbars(),
  selectionOverlays: readOverlays(),
  objectBar: readObjectBar(),
  dock: readDock(),
};

// ------------------------------------------------------------------ lints ---

// sprite.svg is the set as one <symbol> sheet and not an icon, so it is not in
// here — otherwise the spec could name `sprite` and the existence lint below
// would wave it through, and the reported count would be one more than the
// number of icons. tools/lint-icons.mjs skips it the same way.
const icons = new Set(
  readdirSync(ICON_DIR)
    .filter((f) => f.endsWith('.svg') && f !== 'sprite.svg')
    .map((f) => f.replace(/\.svg$/, '')),
);

// 1. every control type is in the vocabulary
const vocab = new Set(Object.keys(spec.controlVocabulary));
const typeUses = [
  ...spec.standardToolbar.map((c) => ['§4 ' + (c.label ?? 'sep'), c.type]),
  ...spec.contextToolbars.flatMap((t) =>
    t.controls.filter((c) => c.kind === 'control').map((c) => [`§${t.section} ${c.label}`, c.type]),
  ),
  ...spec.selectionOverlays.flatMap((o) => o.controls.map((c) => [`§8 ${o.selection}/${c.label}`, c.type])),
  ...spec.dock.panels.flatMap((p) => p.controls.map((c) => [`§10.3 ${p.name}/${c.label}`, c.type])),
];
for (const [where, type] of typeUses) {
  if (type === null || type === undefined) continue;
  if (!vocab.has(type)) fail(where, `control type "${type}" is not in the §1.1 vocabulary`);
}

// 2. zones are A-D
for (const t of spec.contextToolbars) {
  for (const c of t.controls) {
    if (c.kind !== 'control') continue;
    if (!['A', 'B', 'B2', 'C', 'D'].includes(c.zone)) fail(`§${t.section} ${c.label}`, `zone "${c.zone}" is not A/B/B2/C/D`);
  }
}

// 3. control numbering is contiguous within a tool
for (const t of spec.contextToolbars) {
  const ns = t.controls.filter((c) => c.kind === 'control').map((c) => c.n);
  const start = t.extendsPrevious ? ns[0] : 1;
  ns.forEach((n, i) => {
    if (n !== start + i) fail(`§${t.section} ${t.title}`, `control numbering jumps at #${n} (expected ${start + i})`);
  });
}

// 4. every §7 tool has a home on the Drawing toolbar, and every toolbar tool
//    (slot or flyout member) has a §7 row.
const toolbarTools = new Map();
for (const s of spec.drawingToolbar) {
  if (s.kind !== 'tool') continue;
  if (!s.flyout) toolbarTools.set(s.id, s.label);
  for (const m of s.members) toolbarTools.set(m.id, m.label);
  if (s.flyout) toolbarTools.set(s.id, s.label); // the group itself (Smart Shapes)
}
const specced = new Set(spec.contextToolbars.map((t) => t.tool));
for (const t of spec.contextToolbars) {
  if (!toolbarTools.has(t.tool)) fail(`§${t.section} ${t.title}`, 'no Drawing-toolbar slot or flyout member');
}
const memberCovered = new Set(
  spec.drawingToolbar
    .filter((s) => s.kind === 'tool' && s.flyout && spec.contextToolbars.some((t) => t.tool === s.id && t.coversMembers))
    .flatMap((s) => s.members.map((m) => m.id)),
);
for (const [id, label] of toolbarTools) {
  if (specced.has(id) || memberCovered.has(id)) continue;
  // flyout groups are containers; they need a §7 row only if they are a tool
  const slot = spec.drawingToolbar.find((s) => s.kind === 'tool' && s.id === id);
  if (slot?.flyout) continue;
  fail('§7', `"${label}" is on the Drawing toolbar but has no context-toolbar table`);
}

// 5. shortcut keys are unique — across both tables, because one keyboard is
//    one namespace. A §3.1 accelerator that is also a §5.1 tool key is Qt's
//    AmbiguousShortcut: neither fires, and nothing on screen says why.
const keys = new Map();
for (const s of spec.drawingToolbar) {
  if (s.kind !== 'tool' || !s.key) continue;
  if (keys.has(s.key)) fail('§5.1', `key "${s.key}" is used by both ${keys.get(s.key)} and ${s.label}`);
  keys.set(s.key, s.label);
}
for (const s of spec.shortcuts) {
  if (!s.key) {
    fail('§3.1', `"${s.command}" is in the shortcut table with no key`);
    continue;
  }
  if (keys.has(s.key)) fail('§3.1', `key "${s.key}" is used by both ${keys.get(s.key)} and ${s.command}`);
  keys.set(s.key, s.command);
}

// 5a. every §3.1 menu command resolves to a menu item, so a path that moved
//     in §3 is reported here rather than binding nothing at run time.
{
  const paths = new Set();
  const walk = (items, prefix) => {
    for (const i of items) {
      if (i.kind === 'sep') continue;
      const path = `${prefix} ▸ ${i.label}`;
      paths.add(path);
      walk(i.items ?? [], path);
    }
  };
  for (const m of spec.menus) walk(m.items, m.label);
  for (const s of spec.shortcuts) {
    if (s.kind !== 'menu') continue;
    if (!paths.has(s.command)) fail('§3.1', `"${s.command}" is not a menu item in §3`);
  }
}

// 6. the stated Drawing-toolbar height is the sum of its parts
{
  const buttons = spec.drawingToolbar.filter((s) => s.kind === 'tool').length;
  const seps = spec.drawingToolbar.filter((s) => s.kind === 'sep').length;
  const computed = buttons * 26 + seps * 7 + 2 * 4; // 4px pad top and bottom
  const stated = Number(/= \*\*(\d+)px\*\* tall/.exec(text)?.[1] ?? NaN);
  if (stated !== computed) {
    fail('§5.1', `stated column height ${stated}px != ${buttons}×26 + ${seps}×7 + 8 = ${computed}px`);
  }
  const statedCounts = /(\d+) buttons \+ (\d+) separators/.exec(text);
  if (Number(statedCounts?.[1]) !== buttons || Number(statedCounts?.[2]) !== seps) {
    fail('§5.1', `prose says ${statedCounts?.[1]} buttons + ${statedCounts?.[2]} separators; the table has ${buttons} + ${seps}`);
  }
}

// 7. the panel set is consistent between §10.1 and §10.3
{
  const tabbed = new Set([
    ...spec.dock.groups.flatMap((g) => g.tabs),
    ...spec.dock.bottom.flatMap((b) => b.tabs),
  ]);
  const documented = new Set(spec.dock.panels.map((p) => p.name));
  for (const t of tabbed) if (!documented.has(t)) fail('§10.3', `panel "${t}" has a tab but no control table`);
  for (const p of documented) {
    if (tabbed.has(p)) continue;
    if (/studio/i.test(spec.dock.panels.find((x) => x.name === p).placement)) continue; // Images
    fail('§10.1', `panel "${p}" is documented but has no tab`);
  }
}

// 8. every icon the spec names exists
{
  const named = new Set(
    [...text.matchAll(/`((?:tool|shape|std|act|dim|node|bool|align|text|panel)-[a-z0-9-]+)`/g)].map((m) => m[1]),
  );
  for (const n of named) if (!icons.has(n)) fail('assets/icons', `the spec names \`${n}\` but ${n}.svg does not exist`);
}

// 9. every parity §B tool reaches the Drawing toolbar
{
  const parity = readFileSync(PARITY, 'utf8');
  const bSection = parity.slice(parity.indexOf('## B.'), parity.indexOf('## C.'));
  const rows = bSection
    .split('\n')
    .filter((l) => /^\|/.test(l) && !/^\|\s*-/.test(l))
    .map((l) => splitRow(l)[0])
    .filter((t) => t && t !== 'Tool');
  // A parity row may name several tools ("Pan / Zoom") or add a parenthetical.
  const names = (row) =>
    row
      .replace(/\([^)]*\)/g, '')
      .replace(/\bflyout\b/gi, '')
      .replace(/\bTool\b/g, '')
      .replace(/ \+ /g, ' / ')
      .replace(/\bDimension Line\b/g, 'Dimension')
      .split('/')
      .map((s) => s.trim())
      .filter(Boolean);
  for (const row of rows) {
    const hit = names(row).some((n) => toolbarTools.has(slug(n)));
    if (!hit) fail('§5.1', `FEATURE-PARITY §B row "${row}" has no Drawing-toolbar slot`);
  }
}

// 10. every section cross-reference resolves to a real heading, here or in the
//     document the reference names ("tokens §3.8", "FORMATS §21.1")
{
  const numbersOf = (md) =>
    new Set(
      [...md.matchAll(/^#{2,4}\s+(\d+(?:\.\d+)?)/gm)].map((m) => m[1]),
    );
  const docs = {
    'UI-SPEC.md': numbersOf(text),
    'DESIGN-TOKENS.md': numbersOf(readFileSync(resolve(ROOT, 'docs/DESIGN-TOKENS.md'), 'utf8')),
    'FORMATS.md': numbersOf(readFileSync(resolve(ROOT, 'docs/FORMATS.md'), 'utf8')),
  };
  for (const m of text.matchAll(/(\w+\s+)?§(\d+(?:\.\d+)?)/g)) {
    const prefix = (m[1] ?? '').trim().toLowerCase();
    const file = prefix === 'tokens' ? 'DESIGN-TOKENS.md'
      : prefix === 'formats' ? 'FORMATS.md'
      : 'UI-SPEC.md';
    if (!docs[file].has(m[2]))
      fail('cross-reference', `§${m[2]} does not exist in ${file}`);
  }
}

// 11. defaults are stated for every value-bearing control
for (const t of spec.contextToolbars) {
  for (const c of t.controls) {
    if (c.kind !== 'control') continue;
    if (['btn', 'label', 'sep'].includes(c.type)) continue;
    // "—" means "no default, it reflects the selection"; an empty cell is an omission.
    if (!c.defaultStated) warn(`§${t.section} ${c.label}`, `${c.type} has an empty Default cell`);
  }
}

// ----------------------------------------------------------------- report ---

const countMenuItems = (items) =>
  items.reduce((n, i) => n + (i.kind === 'sep' ? 0 : 1) + countMenuItems(i.items ?? []), 0);

const counts = {
  menus: spec.menus.length,
  menuItems: countMenuItems(spec.menus.flatMap((m) => m.items)),
  shortcuts:
    spec.shortcuts.length + spec.drawingToolbar.filter((s) => s.kind === 'tool' && s.key).length,
  tools: spec.contextToolbars.length,
  controls: spec.contextToolbars.reduce(
    (n, t) => n + t.controls.filter((c) => c.kind === 'control').length,
    0,
  ),
  drawingToolbarSlots: spec.drawingToolbar.filter((s) => s.kind === 'tool').length,
  flyoutMembers: spec.drawingToolbar.reduce((n, s) => n + (s.members?.length ?? 0), 0),
  panels: spec.dock.panels.length,
  panelControls: spec.dock.panels.reduce((n, p) => n + p.controls.length, 0),
  overlays: spec.selectionOverlays.length,
  icons: icons.size,
};
spec.counts = counts;

const errors = problems.filter((p) => p.level === 'error');
for (const p of problems) {
  console.log(`${p.level === 'error' ? 'FAIL' : 'warn'}  ${p.where}: ${p.msg}`);
}
console.log(
  `\n${counts.menus} menus (${counts.menuItems} items) · ` +
    `${counts.shortcuts} shortcuts · ` +
    `${counts.tools} context toolbars · ${counts.controls} controls · ` +
    `${counts.drawingToolbarSlots} toolbar slots (${counts.flyoutMembers} flyout members) · ` +
    `${counts.panels} panels · ${counts.panelControls} panel controls · ${counts.overlays} overlays`,
);

if (!checkOnly && errors.length === 0) {
  mkdirSync(dirname(OUT), { recursive: true });
  writeFileSync(OUT, JSON.stringify(spec, null, 2) + '\n');
  console.log(`wrote spec/ui-spec.json`);
}
console.log(
  errors.length === 0
    ? `lint: OK${problems.length ? ` (${problems.length} warnings)` : ''}`
    : `lint: ${errors.length} error(s)`,
);
process.exit(errors.length === 0 ? 0 : 1);
