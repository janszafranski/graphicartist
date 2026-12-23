#!/usr/bin/env node
/* docs/guide/*.md -> assets/help/*.html — the guides Help ▸ opens.
 *
 *   node tools/build-guide.mjs
 *
 * The application has no web runtime (docs/STACK.md), so the guide is not
 * shown in a browser engine: it is shown in a QTextBrowser, which renders a
 * *subset* of HTML 4 and CSS 2.1 and silently ignores the rest. A guide built
 * with a general Markdown library would come out looking almost right and
 * wrong in ways nobody would catch — no flexbox, no `rem`, no `<section>`, no
 * CSS variables, and `<table>` only with explicit border attributes.
 *
 * So the conversion is written here against what Qt actually supports, and the
 * Markdown it accepts is deliberately narrow:
 *
 *   # ## ###        headings
 *   paragraphs      blank-line separated
 *   - item          bullet list (one level)
 *   1. item         numbered list (one level)
 *   | a | b |       table, with a |---|---| rule under the header row
 *   ```             fenced code block
 *   ---             horizontal rule
 *   **b** *i* `c`   inline bold, italic, code
 *   [text](url)     link
 *   @shortcuts      the keyboard register, as a table — see shortcutTable()
 *
 * Anything else is a build error rather than something that renders oddly in
 * the one place nobody looks.
 */
import { readFileSync, writeFileSync, mkdirSync, readdirSync } from 'node:fs';
import { resolve, dirname, join, basename } from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const SRC = resolve(ROOT, 'docs/guide');
const OUT = resolve(ROOT, 'assets/help');

const NAME = 'just a… GRAPHICartist';

/* ---------------------------------------------------------------- inline --- */

const escape = (s) =>
  s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');

/** Inline spans.
 *
 *  Code spans are lifted out to a placeholder before anything else runs and
 *  put back at the end, rather than splitting the line into code and non-code
 *  runs and converting each. Both protect `*` inside a code span from being
 *  read as emphasis, but only this one keeps emphasis that *wraps* a code
 *  span working — `**\`.jai\`**` is one bold span, and a per-run converter
 *  sees two halves with an unpaired `**` in each. */
function inline(text, where) {
  // NUL delimits the placeholder, because it has to be something the source
  // cannot contain: a bracketed number or a sentinel word is only safe by
  // habit, and both are things a guide might legitimately write.
  const NUL = '\u0000';
  if (text.includes(NUL)) throw new Error(`${where}: a NUL in the source`);
  const spans = [];
  let s = text.replace(/`([^`]+)`/g, (_, code) => {
    spans.push(code);
    return `${NUL}${spans.length - 1}${NUL}`;
  });

  s = escape(s);
  s = s.replace(/\[([^\]]+)\]\(([^)]+)\)/g, '<a href="$2">$1</a>');
  s = s.replace(/\*\*([^*]+)\*\*/g, '<b>$1</b>');
  s = s.replace(/(^|[^*])\*([^*]+)\*/g, '$1<i>$2</i>');
  if (s.includes('*'))
    throw new Error(`${where}: a stray * — emphasis must be *paired*, and a literal one goes in \`code\``);

  return s.replace(/\u0000(\d+)\u0000/g, (_, i) => `<code>${escape(spans[Number(i)])}</code>`);
}

/* ----------------------------------------------------------------- blocks --- */

const slug = (s) =>
  s
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-|-$/g, '');

/** @returns {{title: string, html: string, contents: {level: number, text: string, id: string}[]}} */
function convert(md, file) {
  const lines = md.split('\n');
  const html = [];
  const contents = [];
  let title = '';
  let i = 0;
  const at = () => `${file}:${i + 1}`;

  const flushParagraph = (buf) => {
    if (buf.length) html.push(`<p>${inline(buf.join(' '), at())}</p>`);
    buf.length = 0;
  };

  const paragraph = [];
  while (i < lines.length) {
    const line = lines[i];

    if (!line.trim()) {
      flushParagraph(paragraph);
      ++i;
      continue;
    }

    // ``` fenced code
    if (line.startsWith('```')) {
      flushParagraph(paragraph);
      const body = [];
      for (++i; i < lines.length && !lines[i].startsWith('```'); ++i) body.push(lines[i]);
      if (i >= lines.length) throw new Error(`${at()}: unclosed code fence`);
      ++i;
      html.push(`<pre>${escape(body.join('\n'))}</pre>`);
      continue;
    }

    // --- rule
    if (/^-{3,}$/.test(line.trim())) {
      flushParagraph(paragraph);
      html.push('<hr />');
      ++i;
      continue;
    }

    // # heading
    const heading = /^(#{1,3})\s+(.*)$/.exec(line);
    if (heading) {
      flushParagraph(paragraph);
      const level = heading[1].length;
      const text = heading[2].trim();
      if (level === 1) {
        if (title) throw new Error(`${at()}: a second # heading — one title per guide`);
        title = text;
        html.push(`<h1>${inline(text, at())}</h1>`);
      } else {
        const id = slug(text);
        contents.push({ level, text, id });
        html.push(`<h${level}><a name="${id}" />${inline(text, at())}</h${level}>`);
      }
      ++i;
      continue;
    }

    // | table |
    if (line.trimStart().startsWith('|')) {
      flushParagraph(paragraph);
      const rows = [];
      for (; i < lines.length && lines[i].trimStart().startsWith('|'); ++i) {
        rows.push(
          lines[i]
            .trim()
            .replace(/^\||\|$/g, '')
            .split('|')
            .map((c) => c.trim()),
        );
      }
      if (rows.length < 3 || !rows[1].every((c) => /^:?-{3,}:?$/.test(c)))
        throw new Error(`${at()}: a table needs a header row, a |---| rule and at least one body row`);
      const head = rows[0];
      const body = rows.slice(2);
      // Qt's rich text engine takes the border from the attribute, not from
      // CSS: `border-collapse` and `border` on a <table> rule do nothing.
      const cells = (r, tag) =>
        r.map((c) => `<${tag}>${inline(c, at())}</${tag}>`).join('');
      html.push(
        '<table width="100%" border="1" cellpadding="5" cellspacing="0">' +
          `<tr>${cells(head, 'th')}</tr>` +
          body.map((r) => `<tr>${cells(r, 'td')}</tr>`).join('') +
          '</table>',
      );
      continue;
    }

    // - bullets / 1. numbers
    const bullet = /^([-*]|\d+\.)\s+/.exec(line);
    if (bullet) {
      flushParagraph(paragraph);
      const ordered = /\d/.test(bullet[1]);
      const items = [];
      for (; i < lines.length; ++i) {
        const m = /^([-*]|\d+\.)\s+(.*)$/.exec(lines[i]);
        if (m) {
          if (/\d/.test(m[1]) !== ordered) break;
          items.push(m[2]);
        } else if (/^\s{2,}\S/.test(lines[i]) && items.length) {
          items[items.length - 1] += ` ${lines[i].trim()}`; // a wrapped item
        } else {
          break;
        }
      }
      const tag = ordered ? 'ol' : 'ul';
      html.push(
        `<${tag}>${items.map((t) => `<li>${inline(t, at())}</li>`).join('')}</${tag}>`,
      );
      continue;
    }

    if (/^\s/.test(line))
      throw new Error(`${at()}: an indented line outside a list or a code fence`);

    paragraph.push(line.trim());
    ++i;
  }
  flushParagraph(paragraph);

  if (!title) throw new Error(`${file}: no # title`);
  return { title, html: html.join('\n'), contents };
}

/* ------------------------------------------------------------------ page --- */

/** The stylesheet. Only properties QTextBrowser implements — no variables, no
 *  flex, no `rem`, and every size in `pt` because that is what Qt's rich text
 *  engine measures type in. The page is light in both application themes: a
 *  manual reads as a document, and a document is a white page. */
const STYLE = `
    body { font-family: sans-serif; font-size: 10.5pt; color: #1a1a1a; }
    h1 { font-size: 20pt; color: #1d4e73; margin-bottom: 2pt; }
    h2 { font-size: 14pt; color: #1d4e73; margin-top: 18pt; margin-bottom: 2pt; }
    h3 { font-size: 11.5pt; margin-top: 12pt; margin-bottom: 2pt; }
    p { margin-top: 4pt; margin-bottom: 4pt; line-height: 135%; }
    li { margin-top: 2pt; margin-bottom: 2pt; }
    code { font-family: monospace; font-size: 10pt; color: #7a3b14; }
    pre { font-family: monospace; font-size: 9.5pt; background-color: #f2f4f6; padding: 6pt; }
    th { background-color: #e8edf1; text-align: left; }
    a { color: #1d4e73; }
    .contents { background-color: #f2f4f6; padding: 6pt; }
`;

function page({ title, html, contents }) {
  const toc = contents.filter((c) => c.level === 2);
  const list = toc.length
    ? '<p class="contents"><b>Contents</b><br />' +
      toc.map((c) => `<a href="#${c.id}">${escape(c.text)}</a>`).join(' &#183; ') +
      '</p>'
    : '';
  // The <h1> the converter emitted is kept, and the contents go after it.
  const [first, ...rest] = html.split('\n');
  return (
    '<!DOCTYPE html>\n<html><head>\n' +
    '<meta charset="utf-8" />\n' +
    `<title>${escape(title)} — ${escape(NAME)}</title>\n` +
    `<style type="text/css">${STYLE}</style>\n` +
    '</head><body>\n' +
    [first, list, ...rest].filter(Boolean).join('\n') +
    '\n</body></html>\n'
  );
}

/* ------------------------------------------------------------- shortcuts --- */

/** `@shortcuts`, on a line of its own: every default key, read out of
 *  `Shortcuts::defaults()` in app/src/Shortcuts.cpp — the register the window
 *  binds from and `tools/check-shortcut-parity.mjs` holds to the spec. Both
 *  guides use it, so the manual and the Quick Start list one keyboard and a key
 *  that changes changes in both the next time this runs (JAN-980). The row
 *  pattern is the parity check's, so the two cannot read the table
 *  differently. */
function shortcutTable() {
  const text = readFileSync(resolve(ROOT, 'app/src/Shortcuts.cpp'), 'utf8');
  const from = text.indexOf('const QVector<Binding> &table()');
  if (from < 0) throw new Error('app/src/Shortcuts.cpp has no table() to read');
  const region = text.slice(from, text.indexOf('\n}', from));
  const ROW = /\b(menu|tool|window)\(\s*"([^"]*)"\s*,\s*"([^"]*)"\s*(?:,\s*QKeySequence::(\w+)\s*)?\)/g;
  const arrows = { Up: '↑', Down: '↓', Left: '←', Right: '→' };
  const keys = (k) => k.replace(/\b(Up|Down|Left|Right)\b/g, (m) => arrows[m]);
  const rows = { menu: [], tool: [], window: [] };
  for (const [, kind, name, key] of region.matchAll(ROW)) {
    const what = kind === 'tool' ? `the **${name}** tool` : kind === 'window' ? name : `**${name}**`;
    rows[kind].push(`| \`${keys(key)}\` | ${what} |`);
  }
  if (!rows.menu.length || !rows.tool.length)
    throw new Error('app/src/Shortcuts.cpp: table() parsed to nothing');
  return ['| Key | |', '| --- | --- |', ...rows.menu, ...rows.window, ...rows.tool];
}

const expand = (md) =>
  md
    .split('\n')
    .flatMap((line) => (line.trim() === '@shortcuts' ? shortcutTable() : [line]))
    .join('\n');

/* ------------------------------------------------------------------ main --- */

mkdirSync(OUT, { recursive: true });
const sources = readdirSync(SRC).filter((f) => f.endsWith('.md')).sort();
if (!sources.length) {
  console.error(`build-guide: ${SRC} has no .md sources`);
  process.exit(1);
}

const written = [];
for (const file of sources) {
  let out;
  try {
    const md = expand(readFileSync(join(SRC, file), 'utf8'));
    out = page(convert(md, `docs/guide/${file}`));
  } catch (e) {
    console.error(`build-guide: ${e.message}`);
    process.exit(1);
  }
  const target = join(OUT, `${basename(file, '.md')}.html`);
  writeFileSync(target, out);
  written.push(`${basename(target)} (${Math.round(out.length / 1024)}KB)`);
}

console.log(`build-guide: ${written.join(', ')}`);
