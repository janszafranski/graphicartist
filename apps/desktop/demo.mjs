#!/usr/bin/env node
// Drives the running application through the phase's acceptance walk and
// screenshots the result:
//
//   draw three shapes -> recolour -> move / rotate / scale -> undo -> redo
//
// It clicks the real toolbar buttons and dispatches real pointer events at the
// canvas, so it exercises the same path a person does rather than reaching
// into the application's internals.
//
//   node demo.mjs <output.png> [--keep]

import { spawn } from "node:child_process";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const out = resolve(process.argv[2] ?? join(here, "demo.png"));

const SCRIPT = String.raw`
(async () => {
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const frame = () => new Promise((r) => requestAnimationFrame(() => r()));

  const canvas = document.querySelector(".canvas-surface");
  if (!canvas) throw new Error("no canvas");
  // Synthetic pointer ids are not real captures, so stub the capture calls.
  canvas.setPointerCapture = () => {};
  canvas.releasePointerCapture = () => {};

  const box = () => canvas.getBoundingClientRect();
  const at = (x, y) => {
    const b = box();
    return { clientX: b.left + x, clientY: b.top + y };
  };

  // Work in page-relative coordinates so the walk lands on the page whatever
  // size the window opened at. Fit Page centres an A4 portrait with a 24px
  // margin, which is enough to place it without reading app internals.
  const page = () => {
    const b = box();
    const zoom = Math.min((b.width - 48) / 210, (b.height - 48) / 297);
    const w = 210 * zoom;
    const h = 297 * zoom;
    return { x: (b.width - w) / 2, y: (b.height - h) / 2, w, h };
  };
  /** A point given as a fraction of the page box. */
  const P = (fx, fy) => {
    const p = page();
    return [p.x + p.w * fx, p.y + p.h * fy];
  };
  const dragP = (a, b2, opts) => {
    const [x1, y1] = P(a[0], a[1]);
    const [x2, y2] = P(b2[0], b2[1]);
    return drag(x1, y1, x2, y2, opts);
  };
  const send = (type, x, y, opts = {}) => {
    canvas.dispatchEvent(
      new PointerEvent(type, {
        pointerId: 1,
        pointerType: "mouse",
        isPrimary: true,
        bubbles: true,
        cancelable: true,
        button: 0,
        buttons: type === "pointerup" ? 0 : 1,
        ...at(x, y),
        ...opts,
      }),
    );
  };

  /** A drag from (x1,y1) to (x2,y2), in steps, so the tools see motion. */
  const drag = async (x1, y1, x2, y2, opts = {}) => {
    send("pointerdown", x1, y1, opts);
    const steps = 8;
    for (let i = 1; i <= steps; i += 1) {
      send("pointermove", x1 + ((x2 - x1) * i) / steps, y1 + ((y2 - y1) * i) / steps, opts);
      await frame();
    }
    send("pointerup", x2, y2, opts);
    await frame();
  };

  const click = async (el, what = "element") => {
    if (!el) throw new Error("missing " + what);
    el.dispatchEvent(new PointerEvent("pointerdown", { pointerId: 2, bubbles: true, cancelable: true }));
    el.dispatchEvent(new PointerEvent("pointerup", { pointerId: 2, bubbles: true, cancelable: true }));
    el.dispatchEvent(new MouseEvent("click", { bubbles: true, cancelable: true }));
    await frame();
    await sleep(40);
  };

  const toolButton = (group) => document.querySelector('.toolcol .tool[data-group="' + group + '"]');

  /** Open a flyout and pick a member by its accessible name. */
  const pickFromFlyout = async (group, member) => {
    const btn = toolButton(group);
    btn.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    await frame();
    await sleep(60);
    const strip = document.querySelector(".flyout");
    if (!strip) throw new Error("flyout for " + group + " did not open");
    const choice = [...strip.querySelectorAll(".tool")].find(
      (b) => b.getAttribute("aria-label") === member,
    );
    await click(choice, "flyout member " + member);
  };

  const log = [];
  const note = (s) => log.push(s);
  const p0w = () => page().w;
  const p0h = () => page().h;

  // Make sure the page really is fitted, so the page-relative coordinates
  // below land where they are meant to.
  window.dispatchEvent(new KeyboardEvent("keydown", { key: "0", ctrlKey: true, bubbles: true }));
  await frame();
  await sleep(80);

  // --- 1. three shapes -------------------------------------------------
  await click(toolButton("smart-shapes"), "Smart Shapes tool");            // remembered member: Square
  await dragP([0.10, 0.10], [0.45, 0.33]);
  note("rectangle");

  await pickFromFlyout("smart-shapes", "Ellipse");
  await dragP([0.55, 0.10], [0.90, 0.33]);
  note("ellipse");

  await pickFromFlyout("line-tools", "Straight Line");
  await dragP([0.10, 0.52], [0.90, 0.52], { shiftKey: true });
  note("line");

  // --- 2. recolour -----------------------------------------------------
  await click(toolButton("pointer"), "Pointer tool");
  await dragP([0.25, 0.20], [0.25, 0.20]);             // select the rectangle
  const swatchTab = [...document.querySelectorAll(".tab")].find(
    (t) => t.dataset.panel === "swatch",
  );
  await click(swatchTab, "Swatch tab");
  const cells = document.querySelectorAll(".pbody .swgrid i");
  await click(cells[10], "palette swatch (" + cells.length + " cells)");                              // the red in our palette
  note("recoloured");

  // --- 3. move, scale, rotate -----------------------------------------
  // Read the selection's real box out of the context toolbar's X/Y/W/H
  // fields rather than predicting it: snapping moves things, so the fields
  // are the only honest source of where the object actually is.
  const selBox = () => {
    const fields = [...document.querySelectorAll(".context .fld input")].slice(0, 4);
    const [x, y, w, h] = fields.map((f) => Number(f.value));
    const p = page();
    const mm = (v) => (v / 210) * p.w;          // 210mm is the page width
    return { x: p.x + mm(x), y: p.y + mm(y), w: mm(w), h: mm(h) };
  };

  await dragP([0.25, 0.20], [0.29, 0.25]);             // move it
  note("moved");

  let b = selBox();
  await drag(b.x + b.w, b.y + b.h, b.x + b.w + p0w() * 0.07, b.y + b.h + p0h() * 0.05);
  note("scaled");

  b = selBox();
  // The rotation grip is a fixed 22 screen pixels above the top edge.
  await drag(b.x + b.w / 2, b.y - 22, b.x + b.w / 2 + b.w * 0.5, b.y + b.h * 0.35);
  note("rotated");

  // --- 4. undo and redo the whole lot ----------------------------------
  const undoDepth = 3;
  for (let i = 0; i < undoDepth; i += 1) {
    window.dispatchEvent(new KeyboardEvent("keydown", { key: "z", ctrlKey: true, bubbles: true }));
    await frame();
  }
  note("undone x" + undoDepth);
  for (let i = 0; i < undoDepth; i += 1) {
    window.dispatchEvent(new KeyboardEvent("keydown", { key: "y", ctrlKey: true, bubbles: true }));
    await frame();
  }
  note("redone x" + undoDepth);

  // --- 5. save and export, through the real menus ----------------------
  const menu = async (top, item) => {
    const bar = [...document.querySelectorAll(".menu-top")].find((m) => m.textContent === top);
    await click(bar, top + " menu");
    await sleep(80);
    const rows = [...document.querySelectorAll(".menu .menu-row")];
    const row = rows.find((r) => r.querySelector(".menu-label")?.textContent === item);
    if (!row) throw new Error("menu item " + top + " > " + item + " not found");
    await click(row, item);
    await sleep(500);
  };

  /** Pick an item from the Export split button's arrow menu. */
  const exportAs = async (item) => {
    const main = document.querySelector('.toolbar .split button[aria-label="Export"]');
    const arrow = main.parentElement.querySelector(".arw");
    await click(arrow, "Export arrow");
    await sleep(80);
    const row = [...document.querySelectorAll(".menu .menu-row")].find(
      (r) => r.querySelector(".menu-label")?.textContent === item,
    );
    if (!row) throw new Error("export item " + item + " not found");
    await click(row, item);
    await sleep(600);
  };

  if (window.jai && window.jai.file) {
    await menu("File", "Save");
    note("saved");
    await exportAs("SVG…");
    note("svg");
    await exportAs("Picture…");
    note("png");
  }

  // Leave the Colour panel showing, and the line selected, for the shot.
  const colourTab = [...document.querySelectorAll(".tab")].find(
    (t) => t.dataset.panel === "colour",
  );
  await click(colourTab, "Colour tab");
  await dragP([0.5, 0.52], [0.5, 0.52]);
  await sleep(120);

  return log.join(" | ");
})()
`;

const electron = join(here, "node_modules", ".bin", "electron");
const child = spawn(electron, [".", "--no-sandbox"], {
  cwd: here,
  stdio: ["ignore", "pipe", "pipe"],
  env: {
    ...process.env,
    DISPLAY: process.env.DISPLAY ?? ":0",
    JAI_SCREENSHOT: out,
    JAI_SCREENSHOT_SCRIPT: SCRIPT,
    JAI_SCREENSHOT_DELAY: "400",
  },
});

let stderr = "";
child.stdout.on("data", (d) => process.stdout.write(d));
child.stderr.on("data", (d) => {
  stderr += d.toString();
});

child.on("exit", (code) => {
  if (code !== 0) {
    process.stderr.write(stderr);
    process.exit(code ?? 1);
  }
});
