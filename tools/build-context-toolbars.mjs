#!/usr/bin/env node
// Renders every context toolbar in spec/ui-spec.json as real chrome, at real
// metrics, into mockups/context-toolbars.html.
//
//   node tools/build-ui-spec.mjs && node tools/build-context-toolbars.mjs
//
// Why generate it: the context toolbar is the UI. 32 hand-drawn rows would rot
// the first time a control moved. This renders from the spec, so the picture is
// always what the spec says, and it measures each row so we know which tools
// overflow at 1024px and 1280px instead of guessing.

import { readFileSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const spec = JSON.parse(readFileSync(resolve(ROOT, 'spec/ui-spec.json'), 'utf8'));
const sprite = readFileSync(resolve(ROOT, 'assets/icons/sprite.svg'), 'utf8')
  .replace(/^<svg[^>]*>/, '<svg xmlns="http://www.w3.org/2000/svg" style="display:none" aria-hidden="true">');

// Window widths we care about: the minimum (§2.2) and the common laptop size.
// Available row width = window, less 12px of row padding, less the 38px the
// overflow chevron reserves on the right.
const CHEVRON = 38;
const WIDTHS = { 1024: 1024 - 12 - CHEVRON, 1280: 1280 - 12 - CHEVRON };

// --------------------------------------------------------------- measuring ---

const CHAR = 5.7; // 11px Inter, average advance for UI labels
const textW = (s) => Math.round(s.length * CHAR);
const GAP = 4; // --sp-2, the context row's gap

// ------------------------------------------------------------------- icons ---

// Label -> icon. Only exact-ish matches; anything unmapped renders as initials,
// which keeps the page honest about where the icon set still has gaps.
const ICONS = {
  'page setup': 'std-page-setup', 'drawing scale': 'std-drawing-scale',
  grid: 'act-grid', guides: 'act-guides', 'dynamic guides': 'act-guides',
  snapping: 'act-snap', options: 'std-options', overlays: 'std-overlays',
  'lock aspect': 'act-locked', lock: 'act-locked', 'smart sizing': 'obj-smart-sizing',
  group: 'std-group', ungroup: 'std-ungroup', 'enter group': 'act-expand',
  'convert to curves': 'curve-convert', 'create contour': 'obj-contour',
  'add node': 'node-add', 'delete node': 'node-delete', 'join curves': 'curve-join',
  'break curve': 'curve-break', 'close curve': 'curve-close', 'close shape': 'curve-close',
  'reverse curve': 'curve-reverse', 'clean curves': 'curve-clean', clamp: 'curve-clamp',
  unclamp: 'curve-unclamp', 'convert to bézier': 'curve-convert',
  'select all nodes': 'act-select-on-create', 'average nodes': 'align-centre-h',
  'node type': 'node-smooth', 'fill on create': 'act-fill-on-create',
  'select on create': 'act-select-on-create', 'fit page': 'std-fit-page',
  'fit width': 'std-fit-page', 'actual size': 'std-zoom-in',
  'zoom to selection': 'std-zoom-in', 'zoom out / in': 'std-zoom-out',
  flip: 'std-flip-h', distribute: 'distribute-h', align: 'align-left',
  order: 'std-bring-front', 'preset angles': 'std-rotate-right',
  'reset transform': 'act-reset', 'reset centre': 'act-reset', 'reset path': 'act-reset',
  'copy on transform': 'std-copy', 'copy fill': 'std-copy', 'paste fill': 'std-paste',
  release: 'act-remove', 'release crop': 'act-remove', 'remove': 'act-remove',
  'remove shadow': 'act-remove', 'clear all': 'act-remove', reverse: 'curve-reverse',
  'fit to curve': 'text-path', 'preset text paths': 'text-path',
  'edit text window': 'text-edit-window', 'text fitting': 'text-fit',
  bold: 'text-bold', italic: 'text-italic', underline: 'text-underline',
  script: 'text-superscript', 'bullets / numbering': 'text-bullets',
  level: 'act-expand', 'opentype features': 'text-fit',
  'link frames': 'act-link', unlink: 'act-unlink', apply: 'act-add',
  'add to document palette': 'act-add', 'browse…': 'act-folder',
  'edit…': 'act-menu', 'mid stops': 'act-slider-flyout', 'move up / down': 'act-expand',
  enable: 'act-visible', advanced: 'act-advanced', 'lock point': 'act-locked',
  'select cropped object': 'tool-pointer', preview: 'act-play', 'export…': 'std-export',
  'insert slide': 'act-insert-frame', 'delete slide': 'act-remove',
  'show connection points': 'act-visible', 'route around objects': 'tool-connector',
  'show control polygon': 'act-visible', 'apply line style': 'panel-line',
  'blend line': 'panel-line', 'group result': 'std-group', 'keep originals': 'act-duplicate',
  'clean result': 'curve-clean', 'close result': 'curve-close',
  'close fragments': 'curve-close', 'keep both sides': 'act-duplicate',
  'scale line weights': 'panel-line', 'scale effects': 'panel-styles',
  'draw from centre': 'obj-smart-sizing', 'wrap around objects': 'tool-frame-text',
  loop: 'act-onion-skin', 'show units': 'act-ruler-units', 'tablet input': 'panel-pressure',
  mode: 'bool-add', 'sub-tool': 'dim-auto', shape: 'tool-smart-shape',
  'picked colour': 'tool-colour-picker', fill: 'tool-fill', 'cutout…': 'act-cutout',
  'line style': 'line-style',
  'photo filters…': 'act-photo-filters', autotrace: 'act-autotrace',
  'lift stencil': 'act-lift-stencil', export: 'std-export', join: 'bool-add',
  'make bitmap fill': 'tool-fill', 'make vector fill': 'tool-fill',
  'replace…': 'act-duplicate', 'reset crop': 'act-reset', replicate: 'tool-replicate',
  spacing: 'act-spacing', objects: 'panel-layers',
};
// Radio runs whose members map onto icons. An array is positional; an object
// is keyed by the member's own label, for runs that share a label with a
// differently ordered run elsewhere ("Apply to" on Fill vs. Colour Picker).
const RADIO_ICONS = {
  direction: ['std-zoom-in', 'std-zoom-out'],
  'creation mode': { smooth: 'mode-pen-smooth', smart: 'mode-pen-smart', line: 'mode-pen-line' },
  nib: ['nib-circle', 'nib-square', 'nib-diamond'],
  'connector type': ['conn-straight', 'conn-right-angle', 'conn-curved'],
  'vertical align': ['valign-top', 'valign-middle', 'valign-bottom'],
  'link / embed': ['pic-linked', 'pic-embedded'],
  'apply to': { fill: 'tool-fill', line: 'panel-line', both: 'apply-both' },
  'node type': ['node-sharp', 'node-smooth', 'node-symmetric', 'node-smart'],
  align: ['align-left', 'align-centre-h', 'align-right', 'align-top', 'align-centre-v', 'align-bottom'],
  'sub-tool': ['dim-auto', 'dim-horizontal', 'dim-vertical', 'dim-slanted', 'dim-angular'],
  order: ['std-bring-front', 'std-forward-one', 'std-back-one', 'std-send-back'],
  flip: ['std-flip-h', 'std-flip-v'],
  distribute: ['distribute-h', 'distribute-v'],
  'move up / down': ['act-expand', 'act-collapse'],
  'zoom out / in': ['std-zoom-out', 'std-zoom-in'],
  level: ['act-chev-right', 'act-chev-left'],
  'bullets / numbering': ['text-bullets', 'text-numbering'],
  script: ['text-superscript', 'text-subscript'],
};
const TEXT_ALIGN = ['text-align-left', 'text-align-centre', 'text-align-right', 'text-align-justify'];

const esc = (s) =>
  String(s ?? '').replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

const icon = (name, active = false) =>
  `<svg class="ic"${active ? ' style="--icon-base:var(--icon-base-active);--icon-accent:var(--icon-accent-active)"' : ''}><use href="#ic-${name}"/></svg>`;

const initials = (label) =>
  label
    .replace(/[^A-Za-z0-9 ]/g, '')
    .split(/\s+/)
    .filter(Boolean)
    .slice(0, 2)
    .map((w) => w[0].toUpperCase())
    .join('');

const unmapped = new Set();

function glyph(label, iconName) {
  if (iconName) return icon(iconName);
  unmapped.add(label);
  return `<span class="init">${esc(initials(label))}</span>`;
}

// ---------------------------------------------------------------- controls ---

/** Width of a numeric field, picked from what the Values column says. */
function fieldWidth(values = '', type) {
  const v = values ?? '';
  if (/%/.test(v)) return 56;
  if (/°/.test(v)) return 62;
  if (/\bpt\b/.test(v)) return 66;
  if (/\bms\b/.test(v)) return 68;
  if (/\bpx\b/.test(v)) return 62;
  if (/\blength\b/.test(v)) return 76;
  if (/decimal|em\b/.test(v)) return 56;
  return type === 'slide' ? 62 : 52;
}

function unitOf(values = '') {
  if (/%/.test(values)) return '%';
  if (/°/.test(values)) return '°';
  if (/\bpt\b/.test(values)) return 'pt';
  if (/\bms\b/.test(values)) return 'ms';
  if (/\bpx\b/.test(values)) return 'px';
  if (/\blength\b/.test(values)) return 'mm';
  return '';
}

/** A short, display-ready sample value for a field, and whether it is a real
 *  value or one of the spec's meta-defaults ("last used", "per shape"). */
const META = /^(last used|per [a-z]+|current|first|topmost|object [a-z]+|none, all|document)$/i;

function sample(c) {
  const d = (c.default ?? '').replace(/\(g\.[^)]*\)/g, '').trim();
  if (c.type === 'spin' || c.type === 'slide') {
    const m = /-?\d+(\.\d+)?/.exec(d);
    return { text: m ? m[0] : '0', meta: false };
  }
  if (d && !META.test(d)) return { text: d.replace(/(\d)\s*(pt|%|°|mm|ms|px)$/, '$1'), meta: false };
  if (d) return { text: d[0].toUpperCase() + d.slice(1), meta: true };
  const first = (c.values ?? '').split(',')[0].trim();
  if (first && first.length <= 16 && !/^\d+[–-]/.test(first) && !/^(length|colour|fill|profile|the |per |bitmap)/i.test(first)) {
    return { text: first, meta: false };
  }
  return { text: '—', meta: true };
}

/** Returns { html, width } for one spec control. */
function renderControl(c, tool) {
  const title = esc(
    [c.label, c.values && `— ${c.values}`, c.default && `· default ${c.default}`, c.notes && `· ${c.notes}`]
      .filter(Boolean)
      .join(' '),
  );
  const t = c.type;
  const n = c.count ?? 1;
  const dis = c.selectionOnly ? ' dis' : '';

  if (t === 'sep') return { html: '<div class="sep"></div>', width: 7 + GAP };

  if (t === 'label') {
    const w = textW(c.label);
    return { html: `<span class="lbl" title="${title}">${esc(c.label)}</span>`, width: w + GAP };
  }

  if (t === 'btn' || t === 'tgl') {
    const key = c.label.toLowerCase();
    const run = RADIO_ICONS[key];
    const on = t === 'tgl' && /^on\b/i.test(c.default ?? '');
    const boxes = Array.from({ length: n }, (_, i) =>
      `<div class="${t === 'tgl' ? 'tgl' : 'btn'}${on ? ' on' : ''}${dis}" title="${title}">` +
      `${glyph(c.label, run ? run[i] : ICONS[key])}</div>`,
    ).join('');
    return { html: boxes, width: 26 * n + GAP };
  }

  if (t === 'radio') {
    const key = c.label.toLowerCase();
    const run =
      key === 'align' && /text/.test(tool.id) ? TEXT_ALIGN : RADIO_ICONS[key];
    const pick = (label, i) =>
      Array.isArray(run) ? run[i] : run ? run[label.toLowerCase()] : ICONS[label.toLowerCase()] ?? ICONS[key];
    const members = (c.values ?? '')
      .split(',')
      .map((s) => s.trim())
      .filter(Boolean);
    const def = (c.default ?? '').toLowerCase();
    const boxes = Array.from({ length: n }, (_, i) => {
      const label = members[i] ?? `${c.label} ${i + 1}`;
      const on = def && label.toLowerCase().startsWith(def.split(',')[0].trim());
      return (
        `<div class="tgl${on ? ' on' : ''}${dis}" title="${esc(c.label + ' — ' + label)}">` +
        `${glyph(label, pick(label, i))}</div>`
      );
    }).join('');
    return { html: `<div class="run" title="${title}">${boxes}</div>`, width: 26 * n + GAP };
  }

  if (t === 'split') {
    const one =
      `<div class="split${dis}" title="${title}"><div class="btn">` +
      `${glyph(c.label, ICONS[c.label.toLowerCase()])}</div>` +
      `<div class="arw"><i class="caret"></i></div></div>`;
    return { html: one.repeat(n), width: (26 + 11) * n + GAP };
  }

  if (t === 'swatch') {
    const colours = ['#2f4858', '#d8453c', '#2f7d4f', '#e8c33a'];
    const boxes = Array.from({ length: n }, (_, i) =>
      `<div class="sw${dis}" style="background:${colours[i % 4]}" title="${title}"></div>`,
    ).join('');
    return { html: boxes, width: 22 * n + 2 * (n - 1) + GAP };
  }

  if (t === 'drop' || t === 'combo') {
    const { text, meta } = sample(c);
    const w = Math.min(160, Math.max(64, textW(text) + 30));
    const lbl = needsLabel(c) ? `<span class="lbl">${esc(c.label)}</span>` : '';
    const body = meta ? `<span class="ph">${esc(text)}</span>` : esc(text);
    return {
      html: `${lbl}<div class="fld drop${dis}" style="width:${w}px" title="${title}">${body}<i class="caret"></i></div>`,
      width: w + (lbl ? textW(c.label) + GAP : 0) + GAP,
    };
  }

  if (t === 'spin' || t === 'slide') {
    const w = fieldWidth(c.values, t);
    const unit = unitOf(c.values);
    const lbl = needsLabel(c) ? `<span class="lbl">${esc(c.label)}</span>` : '';
    const arw = t === 'slide'
      ? '<div class="slidearw"><i class="caret" style="margin:0"></i></div>'
      : '<div class="stepper"><i></i><i></i></div>';
    return {
      html:
        `${lbl}<div class="fld${dis}" style="width:${w}px" title="${title}">${esc(sample(c).text)}` +
        `${unit ? `<span class="u">${unit}</span>` : ''}${arw}</div>`,
      width: w + (lbl ? textW(c.label) + GAP : 0) + GAP,
    };
  }

  if (t === 'text') {
    const lbl = `<span class="lbl">${esc(c.label)}</span>`;
    return {
      html: `${lbl}<div class="fld${dis}" style="width:84px" title="${title}"><span class="ph">text</span></div>`,
      width: 84 + textW(c.label) + 2 * GAP,
    };
  }

  if (t === 'gallery') {
    return {
      html:
        `<div class="gal${dis}" title="${title}"><span class="cell"></span><span class="cell"></span>` +
        `<span class="cell"></span><i class="caret"></i></div>`,
      width: 74 + GAP,
    };
  }

  throw new Error(`no renderer for control type "${t}" (${tool.id}/${c.label})`);
}

// Fields get a text label unless the control is self-describing.
function needsLabel(c) {
  if (['Fill Type', 'Transparency Type', 'Mode', 'Shape', 'Sub-tool'].includes(c.label)) return false;
  if (/colour|fill$/i.test(c.label)) return false;
  return true;
}

// ------------------------------------------------------------------- rows ---

function renderRow(tool) {
  const parts = [];
  let width = 0;
  let spacerAt = -1;
  // §7.29 Frame Text is "all of §7.28, then after a sep ..." — render and
  // measure the whole row it actually gets, not just its own additions.
  const inherited = tool.extendsPrevious
    ? [...(spec.contextToolbars.find((t) => t.id === tool.extendsPrevious)?.controls ?? []), { kind: 'sep' }]
    : [];
  const controls = [...inherited, ...tool.controls].filter((c) => c.kind === 'control' || c.kind === 'sep');
  const byZone = { A: 0, B: 0, C: 0, D: 0, sep: 0 };
  controls.forEach((c, i) => {
    const ctl = c.kind === 'sep' ? { type: 'sep', label: 'sep' } : c;
    // Zone D is right-aligned (§6.2): drop a spacer before the first D control.
    if (spacerAt < 0 && ctl.zone === 'D') {
      spacerAt = i;
      // a sep immediately before the gap would hang in mid-air
      const sep = parts[parts.length - 1]?.includes('class="sep"') ? parts.pop() : null;
      parts.push('<div class="spacer"></div>');
      if (sep) parts.push(sep);
    }
    const { html, width: w } = renderControl(ctl, tool);
    parts.push(html);
    width += w;
    byZone[ctl.zone ?? 'sep'] += w;
  });
  return {
    html: parts.join('\n      '),
    width: Math.round(width),
    controls: controls.filter((c) => c.kind === 'control').length,
    byZone: Object.fromEntries(Object.entries(byZone).map(([k, v]) => [k, Math.round(v)])),
  };
}

const toolIcon = (tool) => {
  const slot = spec.drawingToolbar.find(
    (s) => s.kind === 'tool' && (s.id === tool.tool || s.members?.some((m) => m.id === tool.tool)),
  );
  const direct = `tool-${tool.tool}`;
  const candidates = [direct, `tool-${tool.tool.replace(/s$/, '')}`, `tool-${slot?.id ?? ''}`];
  for (const c of candidates) if (sprite.includes(`id="ic-${c}"`)) return c;
  return 'tool-pointer';
};

const rows = spec.contextToolbars.map((tool) => {
  const { html, width, controls, byZone } = renderRow(tool);
  const over = Object.entries(WIDTHS)
    .filter(([, avail]) => width > avail)
    .map(([w]) => w);
  return { tool, html, width, over, controls, byZone };
});

const overlayRows = spec.selectionOverlays.map((o) => {
  if (o.kind === 'substitution') {
    return { ...o, html: `<span class="rule">${esc(o.rule)}</span>` };
  }
  const parts = o.controls.map((c) => {
    const fake = {
      kind: 'control',
      label: c.label || c.raw,
      type: c.type ?? 'btn',
      count: c.count,
      values: null,
      default: null,
      notes: null,
      zone: 'B',
    };
    if (!['btn', 'tgl', 'radio', 'split', 'drop', 'spin', 'slide', 'swatch', 'text', 'label', 'gallery', 'combo'].includes(fake.type)) {
      fake.type = 'btn';
    }
    return renderControl(fake, { id: o.id }).html;
  });
  return { ...o, html: parts.join('\n      ') };
});

// ------------------------------------------------------------------- page ---

const badge = (r) =>
  r.over.length === 0
    ? `<span class="ok">${r.width}px</span>`
    : `<span class="warnb" title="needs the overflow chevron at ${r.over.join('px and ')}px">${r.width}px ▸ ${r.over.join(', ')}</span>`;

const html = `<!doctype html>
<html lang="en" data-theme="light">
<head>
<meta charset="utf-8">
<title>just a… ILLUSTRATION — every context toolbar</title>
<!--
  GENERATED by tools/build-context-toolbars.mjs from spec/ui-spec.json.
  Do not hand-edit: change docs/UI-SPEC.md, re-run tools/build-ui-spec.mjs,
  then re-run this. Append #dark for the dark theme.
-->
<link rel="stylesheet" href="tokens.css">
<link rel="stylesheet" href="controls.css">
<style>
  html, body { margin: 0; background: var(--surface-sunken); }
  body { font: 400 var(--type-body-size)/var(--type-body-line) var(--font-ui);
         color: var(--text); -webkit-font-smoothing: antialiased; }
  .page { width: 1420px; margin: 0 auto; padding: 24px 0 40px; }
  h1 { font: 600 18px/1.3 var(--font-ui); margin: 0 0 4px; }
  h2 { font: 600 13px/1.4 var(--font-ui); margin: 28px 0 8px;
       text-transform: uppercase; letter-spacing: .08em; color: var(--text-muted); }
  .sub { color: var(--text-muted); margin: 0 0 4px; max-width: 900px; }
  .legend { display: flex; gap: 16px; color: var(--text-muted);
            font-size: var(--type-small-size); margin: 10px 0 0; }

  .tb { display: grid; grid-template-columns: 200px 1fr 38px; align-items: stretch;
        background: var(--surface-chrome); border: var(--hairline) solid var(--border);
        border-radius: var(--radius-lg); margin-bottom: 6px; overflow: hidden; }
  .tb > .who { padding: 5px var(--sp-4); background: var(--surface-panel);
               border-right: var(--hairline) solid var(--border); min-width: 0; }
  .who .nm { display: flex; align-items: center; gap: var(--sp-2);
             font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .who .meta { color: var(--text-faint); font-size: var(--type-micro-size);
               line-height: var(--type-micro-line); white-space: nowrap; }
  .ok { color: var(--ok); }
  .warnb { color: var(--warn); }
  .ctx { height: var(--region-context); display: flex; align-items: center;
         gap: var(--sp-2); padding: 0 var(--sp-3); overflow: hidden; }
  .run { display: flex; }
  .run .tgl { border-radius: 0; }
  .run .tgl:first-child { border-radius: var(--radius) 0 0 var(--radius); }
  .run .tgl:last-child { border-radius: 0 var(--radius) var(--radius) 0; }
  .init { font: 600 9px/1 var(--font-ui); color: var(--text-muted); letter-spacing: .02em; }
  .dis { opacity: .45; }
  .ph { color: var(--text-faint); }
  .gal { height: var(--ctl-h); display: flex; align-items: center; gap: 2px;
         padding: 0 var(--sp-1); background: var(--surface-field); flex: none;
         border: var(--hairline) solid var(--border); border-radius: var(--radius); }
  .gal .cell { width: 16px; height: 16px; border: var(--hairline) solid var(--border-subtle);
               background: linear-gradient(135deg, var(--accent-wash), var(--surface-sunken)); }
  .chevcell { display: flex; align-items: center; justify-content: center;
              border-left: var(--hairline) solid var(--border); background: var(--surface-chrome); }
  .tb.clipped .chevcell { background: var(--accent-wash); }
  .overlay .ctx { background: var(--accent-wash); }
  .rule { color: var(--text-muted); font-style: italic; }
</style>
</head>
<body>
${sprite}
<div class="page">
  <h1>Every context toolbar</h1>
  <p class="sub">Generated from <code>spec/ui-spec.json</code>, itself generated from
  <code>docs/UI-SPEC.md</code> §7–§8. ${spec.counts.tools} tool rows,
  ${spec.counts.controls} controls, rendered at 100% scale with the real control
  metrics from <code>docs/DESIGN-TOKENS.md</code>. Hover any control for its type,
  range, default and notes.</p>
  <div class="legend">
    <span><span class="ok">000px</span> fits the 1024px minimum window</span>
    <span><span class="warnb">000px ▸ 1024</span> needs the overflow chevron at that width</span>
    <span>faded = enables only with a selection</span>
    <span>two letters = icon not yet in the set</span>
  </div>

  <h2>Tools</h2>
${rows
  .map(
    (r) => `  <div class="tb${r.over.length ? ' clipped' : ''}">
    <div class="who">
      <div class="nm">${icon(toolIcon(r.tool), true)} ${esc(r.tool.title)}</div>
      <div class="meta">§${r.tool.section}${r.tool.extendsPrevious ? ' + inherited' : ''} · ${r.controls} controls · ${badge(r)}</div>
    </div>
    <div class="ctx">
      ${r.html}
    </div>
    <div class="chevcell">
      <div class="btn" title="Overflow — the zones that did not fit"><i class="caret"></i></div>
    </div>
  </div>`,
  )
  .join('\n')}

  <h2>Selection-type overlays</h2>
  <p class="sub">Appended after a <code>sep</code> to whatever row is active when the
  selection matches (§8). Shown here on their own, tinted, because they never
  appear alone.</p>
${overlayRows
  .map(
    (o) => `  <div class="tb overlay">
    <div class="who">
      <div class="nm">${esc(o.selection)}</div>
      <div class="meta">§8 · ${o.kind === 'substitution' ? 'substitution rule' : `${o.controls.length} controls`}</div>
    </div>
    <div class="ctx">
      <div class="sep"></div>
      ${o.html}
    </div>
    <div class="chevcell"></div>
  </div>`,
  )
  .join('\n')}
</div>
<script>
  if (location.hash === '#dark') document.documentElement.dataset.theme = 'dark';
</script>
</body>
</html>
`;

writeFileSync(resolve(ROOT, 'mockups/context-toolbars.html'), html);

// The measured widths back UI-SPEC §16's collapse decisions. Emitting them
// means the spec quotes numbers anyone can regenerate.
writeFileSync(
  resolve(ROOT, 'spec/context-toolbar-widths.json'),
  JSON.stringify(
    {
      $generatedBy: 'tools/build-context-toolbars.mjs',
      $note: 'Laid-out width of each context-toolbar row at 100% scale, including labels, gaps and separators. Available width is the window width less 12px of row padding, less the 38px overflow chevron.',
      available: Object.fromEntries(Object.entries(WIDTHS)),
      rows: Object.fromEntries(
        rows.map((r) => [
          r.tool.id,
          {
            section: r.tool.section,
            title: r.tool.title,
            controls: r.controls,
            width: r.width,
            byZone: r.byZone,
            overflowsAt: r.over.map(Number),
          },
        ]),
      ),
    },
    null,
    2,
  ) + '\n',
);

// UI-SPEC §6.2, the A + B rule: the zones that never collapse have to fit the
// minimum window, or the tool has mis-assigned its zones.
const floor = WIDTHS[1024];
const tooWide = rows.filter((r) => r.byZone.A + r.byZone.B + r.byZone.sep > floor);
for (const r of tooWide) {
  console.log(
    `FAIL  §${r.tool.section} ${r.tool.title}: zones A+B are ` +
      `${r.byZone.A + r.byZone.B + r.byZone.sep}px, over the ${floor}px floor — move a cluster to B2`,
  );
}

const overflowing = rows.filter((r) => r.over.length);
console.log(`wrote mockups/context-toolbars.html — ${rows.length} tool rows, ${overlayRows.length} overlays`);
console.log(
  `rows needing the overflow chevron at 1024px: ${overflowing.filter((r) => r.over.includes('1024')).length}` +
    `, at 1280px: ${overflowing.filter((r) => r.over.includes('1280')).length}`,
);
for (const r of overflowing) console.log(`  ${r.tool.title}: ${r.width}px (${r.over.join(', ')})`);
if (unmapped.size) console.log(`icon gaps (${unmapped.size}): ${[...unmapped].join(', ')}`);
console.log(tooWide.length === 0 ? 'A+B rule: OK' : `A+B rule: ${tooWide.length} tool(s) over the floor`);
process.exit(tooWide.length ? 1 : 0);
