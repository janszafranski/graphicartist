#!/usr/bin/env node
/* Writes assets/icons/contact-sheet.html — every icon at 16px and 32px,
 * grouped by category, in both themes. Open it and look at it before adding
 * to the set; the lint in build-icons.mjs cannot tell you that two icons have
 * the same silhouette.
 */

import { readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const DIR = join(ROOT, "assets", "icons");

const index = JSON.parse(readFileSync(join(DIR, "index.json"), "utf8"));
const sprite = readFileSync(join(DIR, "sprite.svg"), "utf8")
  .replace(/^<svg[^>]*>/, "")
  .replace(/<\/svg>\s*$/, "");

const cats = {};
for (const i of index) (cats[i.category] ??= []).push(i);

const section = (theme) => `
<section data-theme="${theme}">
${Object.entries(cats)
  .map(
    ([k, v]) => `<h2>${k} <span>${v.length}</span></h2><div class="g">${v
      .map(
        (i) => `<figure title="${i.hint || i.label}">
  <svg class="a"><use href="#ic-${i.name}"/></svg>
  <svg class="b"><use href="#ic-${i.name}"/></svg>
  <figcaption>${i.name}</figcaption></figure>`,
      )
      .join("")}</div>`,
  )
  .join("\n")}
</section>`;

writeFileSync(
  join(DIR, "contact-sheet.html"),
  `<!doctype html><html lang="en"><meta charset="utf-8">
<title>just a… GRAPHICSartist — icon contact sheet</title>
<link rel="stylesheet" href="../../mockups/tokens.css">
<style>
  body{margin:0;font:11px/1.4 var(--font-ui);display:grid;grid-template-columns:1fr 1fr}
  section{padding:16px 18px;background:var(--surface-chrome);color:var(--text)}
  h2{font:600 11px/1 var(--font-ui);margin:18px 0 8px;text-transform:uppercase;
     letter-spacing:.07em;color:var(--text-muted)}
  h2 span{color:var(--text-faint);font-weight:400}
  h2:first-child{margin-top:0}
  .g{display:grid;grid-template-columns:repeat(auto-fill,minmax(78px,1fr));gap:4px}
  figure{margin:0;padding:6px 2px;background:var(--surface-panel);
         border:1px solid var(--border);border-radius:2px;text-align:center}
  figure svg{display:block;margin:0 auto}
  svg.a{width:16px;height:16px}
  svg.b{width:32px;height:32px;margin-top:4px}
  figcaption{margin-top:5px;font-size:8px;line-height:1.15;color:var(--text-faint);
             word-break:break-all}
</style>
<svg xmlns="http://www.w3.org/2000/svg" style="display:none" aria-hidden="true">${sprite}</svg>
${section("light")}
${section("dark")}
</html>
`,
);
console.log(`wrote assets/icons/contact-sheet.html (${index.length} icons, both themes)`);
