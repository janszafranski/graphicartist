#!/usr/bin/env node
// Every widget class the application builds has to be styled, and the two
// stylesheet traps that cost this project a visible defect each have to stay
// caught.
//
//   node tools/check-qss-coverage.mjs
//
// 1. COVERAGE. A Qt widget with no rule in app/resources/app.qss is drawn by
//    the platform style — which is how the application came to have bevelled
//    QDoubleSpinBoxes next to flat QSpinBoxes for as long as it did. A type
//    selector covers subclasses but not siblings, and QDoubleSpinBox is
//    QSpinBox's sibling, so the inheritance below is written out rather than
//    guessed at.
//
// 2. THE EMPTY GLYPH. A rule for an arrow or an indicator pseudo-element
//    takes that glyph away from the style — Qt stops asking for it — so one
//    with no `image:` draws *nothing*. Every combo box in this application
//    had an invisible drop-down chevron for exactly that reason.
//
// 3. THE ORDER. `QComboBox:disabled::down-arrow` parses, and then draws the
//    glyph a second time at the size of the whole field, in the middle of the
//    text. The pseudo-element comes first: `::down-arrow:disabled`.

import { readFileSync, readdirSync, statSync } from 'node:fs';
import { dirname, join, resolve, relative } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const QSS = resolve(ROOT, 'app/resources/app.qss');
const SRC = resolve(ROOT, 'app/src');

/** child -> parent, for the classes this application builds. Only what is
 *  needed to decide coverage; this is not a copy of Qt's class tree. */
const PARENT = {
  QCheckBox: 'QAbstractButton',
  QPushButton: 'QAbstractButton',
  QToolButton: 'QAbstractButton',
  QRadioButton: 'QAbstractButton',
  QSpinBox: 'QAbstractSpinBox',
  QDoubleSpinBox: 'QAbstractSpinBox',
  QListWidget: 'QListView',
  QListView: 'QAbstractItemView',
  QTreeWidget: 'QTreeView',
  QTreeView: 'QAbstractItemView',
  QTableWidget: 'QTableView',
  QTableView: 'QAbstractItemView',
  QSlider: 'QAbstractSlider',
  QScrollBar: 'QAbstractSlider',
  QPlainTextEdit: 'QAbstractScrollArea',
  QTextEdit: 'QAbstractScrollArea',
  QTextBrowser: 'QTextEdit',
  QPrintDialog: 'QDialog',
};

/** Widgets with nothing of their own to paint, and why. A class here is still
 *  styled through its children. */
const EXEMPT = {
  QWidget: 'the window chrome is styled by object name, region by region',
  QMainWindow: 'the window itself; its regions are styled by object name',
  QDialogButtonBox: 'a layout for push buttons; it paints nothing itself',
  QStackedWidget: 'a container; its pages are the panels',
  QFrame: 'used as a separator and styled as QFrame#sep',
  QScrollArea: 'a viewport around a styled widget',
  QAbstractButton: 'PaintSwatch — a swatch draws its own paint in paintEvent()',
  QKeySequenceEdit: 'a QLineEdit in a wrapper; the line edit inside it takes the QLineEdit rule',
};

/** Not widgets. Named rather than pattern-matched where a pattern would be a
 *  guess; a class that is neither here nor a widget is a widget. */
const NOT_A_WIDGET = new Set([
  'QObject',
  'QTimer',
  'QFileSystemWatcher',
  'QShortcut',
  'QButtonGroup',
  'QActionGroup',
  'QUndoCommand',
  'QProxyStyle',
  'QPainter',
  // §C's Gallery drags a design onto the page and an object into the gallery
  // (FORMATS §36.2). A drag is a gesture and its payload is a bag of bytes;
  // neither draws anything, and the *pixmap* that follows the pointer is
  // painted by the scene walk like everything else.
  'QDrag',
  'QMimeData',
  // Glass (JAN-1137) asks Hyprland over its socket whether it frosts the
  // window, and reads the wallpaper off the main thread. Neither draws.
  'QLocalSocket',
  'QThread',
]);
const notAWidget = (cls) => NOT_A_WIDGET.has(cls) || /(Layout|Item|Gradient|Action|Effect)$/.test(cls);

/* ------------------------------------------------------- read the sources --- */

function sources(dir) {
  const out = [];
  for (const entry of readdirSync(dir)) {
    const full = join(dir, entry);
    if (statSync(full).isDirectory()) out.push(...sources(full));
    else if (/\.(cpp|h)$/.test(entry)) out.push(full);
  }
  return out;
}

const used = new Map(); // class -> first file that builds one
for (const file of sources(SRC)) {
  const text = readFileSync(file, 'utf8');
  for (const m of text.matchAll(/\bnew (Q[A-Za-z]+)\b/g)) {
    if (!used.has(m[1])) used.set(m[1], relative(ROOT, file));
  }
  // A subclass of a Qt widget is that widget as far as the stylesheet cares.
  for (const m of text.matchAll(/\bclass\s+\w+\s*:\s*public\s+(Q[A-Za-z]+)\b/g)) {
    if (!used.has(m[1])) used.set(m[1], relative(ROOT, file));
  }
}

/* ----------------------------------------------------------- read the QSS --- */

// Comments out, and `%{token}` references flattened to a word — they carry
// braces of their own, and a block parser that does not know that finds no
// blocks at all and then reports that everything is fine.
const qss = readFileSync(QSS, 'utf8')
  .replace(/\/\*[\s\S]*?\*\//g, '')
  .replace(/%\{[\w-]+\}/g, 'token');
const styled = new Set();
for (const m of qss.matchAll(/(^|[\s,>])(Q[A-Za-z]+)/g)) styled.add(m[2]);

const problems = [];

let widgets = 0;
for (const [cls, where] of [...used].sort()) {
  if (notAWidget(cls)) continue;
  ++widgets;
  if (EXEMPT[cls]) continue;
  let c = cls;
  let covered = false;
  while (c) {
    if (styled.has(c)) {
      covered = true;
      break;
    }
    c = PARENT[c];
  }
  if (!covered)
    problems.push(
      `${cls} is built in ${where} and has no rule in app.qss — the platform style draws it.` +
        (PARENT[cls] ? `\n    Its parent is ${PARENT[cls]}; a rule on either covers it.` : ''),
    );
}

/* ------------------------------------------------------------- the traps --- */

// Every rule block, as selector + body.
for (const m of qss.matchAll(/([^{}]+)\{([^{}]*)\}/g)) {
  const selector = m[1].trim().replace(/\s+/g, ' ');
  const body = m[2];

  for (const part of selector.split(',')) {
    const one = part.trim();
    if (/:[a-z-]+::/.test(one))
      problems.push(
        `${one}: the state comes after the pseudo-element — write ` +
          `${one.replace(/(:[a-z-]+)(::[a-z-]+)/, '$2$1')}.\n` +
          '    Qt accepts this order and then draws the glyph twice, the second time\n' +
          '    at the size of the whole control.',
      );
    if (/::(down|up|left|right)-arrow|::indicator|::branch/.test(one) && !/image\s*:/.test(body))
      problems.push(
        `${one}: a rule for a glyph with no image. Qt stops asking the style to draw\n` +
          '    it, so this draws nothing at all. Give it an image, or delete the rule\n' +
          '    and let ModernStyle draw the glyph.',
      );
  }
}

/* ------------------------------------------------------- 4. THE HAIRLINE --- */

// DESIGN-TOKENS §2: "Never scale a border. Borders are drawn with the
// `--hairline` token, which resolves to 1px below 150% and 2px at and above
// it. A 1.5× scaled 1px border is the single most common source of blurry
// desktop chrome." A literal `1px solid` keeps a border at one pixel while the
// region around it grows by half again, which is the same defect from the
// other side — every border in this file was a literal until JAN-321.
//
// 2px is left alone: the accent underline on a tab, the ring on a slider
// handle and §11.2's drop indicator are emphasis strokes, and a hairline is
// not what any of them is.
for (const m of qss.matchAll(/\b1px\s+(solid|dashed|dotted)\b/g))
  problems.push(
    `a literal "${m[0]}" border. Borders go through %{hairline}px, which is 1 below\n` +
      '    150% and 2 at and above it — see docs/DESIGN-TOKENS.md §2.',
  );

for (const p of problems) console.error(`check-qss-coverage: ${p}`);
if (problems.length) {
  console.error(`\n${problems.length} problem(s) in app/resources/app.qss.`);
  process.exit(1);
}
console.log(
  `qss coverage: OK — ${widgets} widget classes built, ` +
    `${Object.keys(EXEMPT).length} exempt, 0 left to the platform style`,
);
