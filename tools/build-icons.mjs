#!/usr/bin/env node
/* just a... GRAPHICartist — icon set builder.
 *
 * Every icon in assets/icons/ is generated from the geometry table below.
 * The table IS the source of truth: edit it, re-run `node tools/build-icons.mjs`,
 * commit both the table and the emitted SVGs.
 *
 * Why generated rather than hand-authored files: 130 icons have to agree on a
 * 16px grid, a 1px stroke, half-pixel alignment and a two-tone class contract.
 * A table enforces that; 130 separate hand-edited files do not.
 *
 * Authoring rules (see docs/ICONS.md):
 *   - 16x16 viewBox, live area 1.5 .. 14.5
 *   - strokes on half-integer coordinates, stroke-width 1
 *   - fills on integer coordinates
 *   - exactly two tones: base (structure) and accent (what the tool *does*)
 *   - class `b` base stroke, `a` accent stroke, `bf` base fill, `af` accent fill
 *   - silhouette alone must identify the icon (high-contrast mode drops accent)
 *
 * Clean-room: all geometry here is written by us. Nothing is traced, sampled or
 * copied from any Serif asset. See docs/CLEAN-ROOM.md.
 */

import { mkdirSync, writeFileSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");
const OUT = join(ROOT, "assets", "icons");

/* ------------------------------------------------------------------ helpers */
const p = (cls, d, extra = "") => `<path class="${cls}" d="${d}"${sp(extra)}/>`;
const r = (cls, x, y, w, h, rx = 0, extra = "") =>
  `<rect class="${cls}" x="${x}" y="${y}" width="${w}" height="${h}"${
    rx ? ` rx="${rx}"` : ""
  }${sp(extra)}/>`;
const c = (cls, cx, cy, rad, extra = "") =>
  `<circle class="${cls}" cx="${cx}" cy="${cy}" r="${rad}"${sp(extra)}/>`;
const l = (cls, x1, y1, x2, y2, extra = "") =>
  `<path class="${cls}" d="M${x1} ${y1}L${x2} ${y2}"${sp(extra)}/>`;
const pg = (cls, pts, extra = "") =>
  `<polygon class="${cls}" points="${pts}"${sp(extra)}/>`;
const sp = (e) => (e ? ` ${e}` : "");
const DASH = 'stroke-dasharray="2 1.6"';

/* Reusable fragments, so families stay identical where they should be. */
const frame = (cls = "b") => r(cls, 2.5, 2.5, 11, 11, 1);
const arrowUp = (cls, x, y) => p(cls, `M${x} ${y}l2.2 3h-4.4z`);
const arrowDown = (cls, x, y) => p(cls, `M${x} ${y}l2.2 -3h-4.4z`);
const arrowRight = (cls, x, y) => p(cls, `M${x} ${y}l-3 2.2v-4.4z`);
const arrowLeft = (cls, x, y) => p(cls, `M${x} ${y}l3 2.2v-4.4z`);
const textLines = (cls, x, y, widths, gap = 2.5) =>
  widths.map((w, i) => l(cls, x, y + i * gap, x + w, y + i * gap)).join("");

/* ------------------------------------------------------------------- icons */
/* name: [category, label, hint, [elements]] */
const ICONS = {
  /* ===================== DRAWING TOOLBAR — selection ==================== */
  "tool-pointer": [
    "tool",
    "Pointer",
    "Select, move, resize and rotate objects",
    [
      p("bf", "M3.6 1.6 3.6 12.5 6.5 9.8 8.4 13.9 10.3 13 8.4 9 12.2 8.7z"),
      r("af", 11.5, 11.5, 3, 3),
    ],
  ],
  "tool-node": [
    "tool",
    "Node",
    "Edit nodes, segments and control handles",
    [
      p("b", "M2.5 12.5C4.5 4.5 11.5 12.5 13.5 4.5"),
      r("af", 1, 11, 3, 3),
      r("af", 12, 3, 3, 3),
    ],
  ],
  "tool-rotate": [
    "tool",
    "Rotate",
    "Rotate and shear around a movable centre",
    [
      p("b", "M12.4 4.8A5.5 5.5 0 1 0 13.3 10.6"),
      p("bf", "M11.6 1.9 14 5.6l-4.3.4z"),
      c("af", 8, 8, 1.6),
    ],
  ],
  "tool-pan": [
    "tool",
    "Pan",
    "Drag to scroll the page",
    [
      p(
        "b",
        "M5.6 9.6V4.9a1.15 1.15 0 0 1 2.3 0V3.7a1.15 1.15 0 0 1 2.3 0v1.2a1.15 1.15 0 0 1 2.3 0v5.3a4.2 4.2 0 0 1-4.2 4.2H8.5a4.2 4.2 0 0 1-3.6-2.1L3.3 9.6a1.15 1.15 0 0 1 2-1.15z",
      ),
      p("a", "M7.9 5.5v3.6M10.2 5.5v3.6M12.5 6.6v2.5"),
    ],
  ],
  "tool-zoom": [
    "tool",
    "Zoom",
    "Click to zoom in, drag a region to zoom to it",
    [
      c("b", 6.5, 6.5, 4.5),
      l("b", 9.9, 9.9, 14, 14),
      p("a", "M6.5 4.5v4M4.5 6.5h4"),
    ],
  ],

  /* ===================== DRAWING TOOLBAR — line tools =================== */
  "tool-pencil": [
    "tool",
    "Pencil",
    "Draw a freehand line; set Smoothness on the context toolbar",
    [
      p("b", "M2.6 13.4 4 9.6 11.1 2.5l2.4 2.4L6.4 12z"),
      p("af", "M2.6 13.4 4 9.6 6.4 12z"),
    ],
  ],
  "tool-pen": [
    "tool",
    "Pen",
    "Draw Bézier segments in Smooth, Smart or Line mode",
    [
      p("b", "M8 1.5 10.9 8.1 8 10.6 5.1 8.1z"),
      l("b", 8, 5, 8, 8.8),
      p("a", "M2.5 14C4.5 14 4.5 11 8 11s3.5 3 5.5 3"),
    ],
  ],
  "tool-bspline": [
    "tool",
    "B-Spline",
    "Draw a curve from a control polygon; Alt clamps a point",
    [
      p("b", "M2.5 12.5 5.5 3.5 10.5 12.5 13.5 4.5", DASH),
      p("a", "M2.5 12.5C4.5 8 6.5 8.5 8 10c1.5 1.5 3.5-3 5.5-5.5"),
      r("bf", 1.6, 11.6, 1.8, 1.8),
      r("bf", 12.6, 3.6, 1.8, 1.8),
    ],
  ],
  "tool-straight-line": [
    "tool",
    "Straight line",
    "Drag to draw a straight line",
    [l("b", 3, 13, 13, 3), r("af", 1.5, 11.5, 3, 3), r("af", 11.5, 1.5, 3, 3)],
  ],

  /* ===================== DRAWING TOOLBAR — smart shapes ================= */
  "tool-smart-shape": [
    "tool",
    "Smart Shapes",
    "Parametric shapes with on-canvas slider handles",
    [r("b", 2.5, 3.5, 11, 10, 1), p("af", "M11.5 2 13 3.5 11.5 5 10 3.5z")],
  ],
  "shape-square": ["shape", "Square", "", [r("b", 2.5, 2.5, 11, 11)]],
  "shape-rounded": ["shape", "Rounded square", "", [r("b", 2.5, 2.5, 11, 11, 3)]],
  "shape-ellipse": ["shape", "Ellipse", "", [c("b", 8, 8, 5.5)]],
  "shape-triangle": ["shape", "Triangle", "", [pg("b", "8,2.5 13.8,13 2.2,13")]],
  "shape-pentagon": [
    "shape",
    "Pentagon",
    "",
    [pg("b", "8,2.2 13.5,6.2 11.4,12.8 4.6,12.8 2.5,6.2")],
  ],
  "shape-star": [
    "shape",
    "Star",
    "",
    [pg("b", "8,1.8 9.8,6.4 14.6,6.6 10.8,9.6 12.2,14.2 8,11.5 3.8,14.2 5.2,9.6 1.4,6.6 6.2,6.4")],
  ],
  "shape-arrow": [
    "shape",
    "Arrow",
    "",
    [pg("b", "1.5,6 8.5,6 8.5,2.5 14.5,8 8.5,13.5 8.5,10 1.5,10")],
  ],
  "shape-heart": [
    "shape",
    "Heart",
    "",
    [
      p(
        "b",
        "M8 13.5C4 10.5 2 8.5 2 6.2A3.2 3.2 0 0 1 8 4.6a3.2 3.2 0 0 1 6 1.6c0 2.3-2 4.3-6 7.3z",
      ),
    ],
  ],
  "shape-spiral": [
    "shape",
    "Spiral",
    "",
    [p("b", "M8 8a1.5 1.5 0 0 1 1.5 1.5 3 3 0 0 1-3 3 4.5 4.5 0 0 1-4.5-4.5 6 6 0 0 1 6-6")],
  ],
  "shape-arc": [
    "shape",
    "Arc",
    "",
    [p("b", "M2.5 12.5A10 10 0 0 1 12.5 2.5"), l("a", 2.5, 12.5, 12.5, 2.5, DASH)],
  ],
  "shape-cross": [
    "shape",
    "Cross",
    "",
    [pg("b", "6,1.5 10,1.5 10,6 14.5,6 14.5,10 10,10 10,14.5 6,14.5 6,10 1.5,10 1.5,6 6,6")],
  ],
  "shape-bubble": [
    "shape",
    "Speech bubble",
    "",
    [p("b", "M2.5 3.5h11v7h-6l-3.5 3.5V10.5h-1.5z")],
  ],
  "shape-lightning": [
    "shape",
    "Lightning",
    "",
    [pg("b", "9.6,1.5 4,8.6 7.6,8.6 6.1,14.5 12,7.1 8.4,7.1")],
  ],
  "shape-crescent": [
    "shape",
    "Crescent",
    "",
    [p("b", "M10.5 2.2a6 6 0 1 0 0 11.6 6.6 6.6 0 0 1 0-11.6z")],
  ],

  /* ===================== DRAWING TOOLBAR — vector edit ================== */
  "tool-shape-builder": [
    "tool",
    "Shape Builder",
    "Drag across shapes to add them; Alt-click an area to subtract",
    [
      r("b", 2.5, 3.5, 7.5, 7.5),
      c("b", 10.5, 10.5, 3.5),
      p("a", "M3.5 12.5C7 9.5 9 6 13 3.5", DASH),
    ],
  ],
  "tool-flood": [
    "tool",
    "Flood",
    "Click an enclosed area to flood it as a new closed shape",
    [
      p("b", "M3.5 7.5 7.5 3.5 12 8 8 12z"),
      p("af", "M12.9 9.2c1.4 1.9 1.4 3.3 0 3.3s-1.4-1.4 0-3.3z"),
    ],
  ],
  "tool-erase": [
    "tool",
    "Erase",
    "Drag to erase part of the selected object",
    [p("b", "M5.5 12 2.5 9 9.5 2 13.5 6 9.5 12z"), l("a", 1.5, 14.5, 14.5, 14.5)],
  ],
  "tool-paint": [
    "tool",
    "Freeform Paint",
    "Drag to grow the selected object's boundary",
    [pg("b", "7,2.5 11.5,7 7,11.5 2.5,7"), p("a", "M12 10.5v4M10 12.5h4")],
  ],
  "tool-knife": [
    "tool",
    "Knife",
    "Drag across objects to cut them; Shift for a straight cut",
    [
      p("b", "M9 2.5 13 6.5 6.5 10z"),
      l("b", 6.5, 10, 3, 13.5),
      p("a", "M1.5 14.5h13", DASH),
    ],
  ],
  "tool-crop": [
    "tool",
    "Crop",
    "Crop or clip the selection to a shape",
    [p("b", "M5.5 1.5V10.5H14.5M1.5 5.5H10.5V14.5"), r("af", 6.5, 6.5, 3, 3)],
  ],

  /* ===================== DRAWING TOOLBAR — fill & colour ================ */
  "tool-fill": [
    "tool",
    "Fill",
    "Drag on the object to set the gradient fill path",
    [frame("b"), p("af", "M3.5 13.5 13.5 3.5V13.5z"), l("b", 3.5, 13.5, 13.5, 3.5)],
  ],
  "tool-transparency": [
    "tool",
    "Transparency",
    "Drag on the object to set the transparency path",
    [
      frame("b"),
      r("af", 8, 3, 2.75, 2.75),
      r("af", 10.75, 5.75, 2.75, 2.75),
      r("af", 5.25, 5.75, 2.75, 2.75),
      r("af", 8, 8.5, 2.75, 2.75),
      r("af", 10.75, 11.25, 2.25, 2.25),
      r("af", 5.25, 11.25, 2.25, 2.25),
      r("af", 2.75, 8.5, 2.5, 2.75),
      l("b", 2.5, 13.5, 13.5, 2.5),
    ],
  ],
  "tool-colour-picker": [
    "tool",
    "Colour Picker",
    "Sample a colour from the page or the screen",
    [
      c("b", 8, 8, 5.5),
      p("b", "M8 1.2v3.3M8 11.5v3.3M1.2 8h3.3M11.5 8h3.3"),
      c("af", 8, 8, 2.1),
    ],
  ],

  /* ===================== DRAWING TOOLBAR — brushes & text =============== */
  "tool-brush": [
    "tool",
    "Brush",
    "Drag to paint a brush stroke",
    [
      p("b", "M6.5 9.5 12.3 3.7a1.4 1.4 0 0 1 2 2L8.5 11.5z"),
      p("af", "M6.5 9.5 8.5 11.5 6.2 13.8c-1 1-3 .5-2.4-1.1z"),
    ],
  ],
  "tool-artistic-text": [
    "tool",
    "Artistic text",
    "Click to type, or drag to size the text",
    [
      p("b", "M3.5 11.5 8 2.5 12.5 11.5"),
      l("b", 5.3, 8.5, 10.7, 8.5),
      p("a", "M1.5 14C5 12.5 11 12.5 14.5 14"),
    ],
  ],
  "tool-frame-text": [
    "tool",
    "Frame text",
    "Drag to create a text frame",
    [r("b", 2.5, 2.5, 11, 11), textLines("a", 4.5, 6, [7, 7, 4.5])],
  ],

  /* ===================== DRAWING TOOLBAR — objects ====================== */
  "tool-blend": [
    "tool",
    "Blend",
    "Drag from one object to another to blend between them",
    [c("b", 3.5, 8, 2), c("b", 12.5, 8, 3), c("af", 7, 8, 1), c("af", 9.6, 8, 1.4)],
  ],
  "tool-shadow": [
    "tool",
    "Shadow",
    "Drag from the object to place a drop shadow",
    [r("af", 5.5, 5.5, 8, 8, 1), r("b", 2.5, 2.5, 8, 8, 1)],
  ],
  "tool-replicate": [
    "tool",
    "Replicate",
    "Drag a corner handle to lay out rows and columns of copies",
    [
      r("bf", 1.5, 1.5, 6, 6),
      r("a", 8.5, 2, 5, 5),
      r("a", 2, 8.5, 5, 5),
      r("a", 8.5, 8.5, 5, 5),
    ],
  ],
  "tool-clone": [
    "tool",
    "Clone selection",
    "Drop numbered copies of the selection",
    [r("bf", 1.5, 4.5, 6, 6), r("b", 8.5, 4.5, 6, 6, 0, DASH), p("a", "M6.5 7.5h3M8 6l1.5 1.5L8 9")],
  ],

  /* ===================== DRAWING TOOLBAR — dimension & connector ======== */
  "tool-dimension": [
    "tool",
    "Dimension",
    "Draw a dimension line with a live measurement label",
    [
      l("b", 2.5, 10.5, 13.5, 10.5),
      l("b", 2.5, 7.5, 2.5, 13.5),
      l("b", 13.5, 7.5, 13.5, 13.5),
      p("bf", "M3 10.5 5.6 9.3v2.4z"),
      p("bf", "M13 10.5 10.4 9.3v2.4z"),
      r("af", 5, 2.5, 6, 4, 1),
    ],
  ],
  "dim-auto": [
    "tool",
    "Auto dimension line",
    "Dimension line in any direction, label placed automatically",
    [
      l("b", 2.5, 12.5, 12.5, 4.5),
      p("bf", "M2.6 12.4 6 11.6l-.9 2.7z"),
      p("bf", "M12.4 4.6 9 5.4l.9-2.7z"),
      r("af", 10, 9.5, 5, 4, 1),
    ],
  ],
  "dim-horizontal": [
    "tool",
    "Horizontal dimension line",
    "Horizontal dimension line with extension lines",
    [
      l("b", 2.5, 9.5, 13.5, 9.5),
      l("b", 2.5, 5.5, 2.5, 13.5),
      l("b", 13.5, 5.5, 13.5, 13.5),
      p("bf", "M3 9.5 5.6 8.3v2.4z"),
      p("bf", "M13 9.5 10.4 8.3v2.4z"),
      r("af", 5.5, 1.5, 5, 3.5, 1),
    ],
  ],
  "dim-vertical": [
    "tool",
    "Vertical dimension line",
    "Vertical dimension line with extension lines",
    [
      l("b", 9.5, 2.5, 9.5, 13.5),
      l("b", 5.5, 2.5, 13.5, 2.5),
      l("b", 5.5, 13.5, 13.5, 13.5),
      p("bf", "M9.5 3 8.3 5.6h2.4z"),
      p("bf", "M9.5 13 8.3 10.4h2.4z"),
      r("af", 1.5, 6, 3.5, 5, 1),
    ],
  ],
  "dim-slanted": [
    "tool",
    "Slanted dimension line",
    "Diagonal dimension line",
    [
      l("b", 3.5, 12.5, 12.5, 3.5),
      l("b", 1.5, 10.5, 5.5, 14.5),
      l("b", 10.5, 1.5, 14.5, 5.5),
      p("bf", "M3.6 12.4 7 11.6l-.9 2.7z"),
      p("bf", "M12.4 3.6 9 4.4l.9-2.7z"),
    ],
  ],
  "dim-angular": [
    "tool",
    "Angular dimension line",
    "Measure the angle formed by three points",
    [
      p("b", "M2.5 13.5H13.5M2.5 13.5 11 3.5"),
      p("a", "M9.5 13.5A7 7 0 0 0 7.4 8.6"),
      r("af", 10.5, 9.5, 4.5, 3.5, 1),
    ],
  ],
  "tool-connector": [
    "tool",
    "Connector",
    "Draw a connector that stays attached to both objects",
    [
      r("b", 1.5, 2.5, 5, 4),
      r("b", 9.5, 9.5, 5, 4),
      p("a", "M6.5 4.5H12V9.5"),
      c("af", 6.5, 4.5, 1.1),
      c("af", 12, 9.5, 1.1),
    ],
  ],

  /* ===================== DRAWING TOOLBAR — pictures & effects =========== */
  "tool-insert-picture": [
    "tool",
    "Insert picture",
    "Place a picture, linked or embedded",
    [
      r("b", 1.5, 3.5, 13, 9),
      p("af", "M3 11.5 6.5 7 9 10l1.8-2L13 11.5z"),
      c("af", 5, 6, 1.2),
    ],
  ],
  "tool-filter-effects": [
    "tool",
    "Filter effects",
    "Open the live 2D and 3D filter effect stack",
    [
      r("b", 2.5, 4.5, 8, 8, 1),
      p("af", "M12.3 1.5 13.2 4l2.5.9-2.5.9-.9 2.5-.9-2.5L8.9 4.9 11.4 4z"),
    ],
  ],
  "tool-presentation-camera": [
    "tool",
    "Presentation Camera",
    "Place slides as camera positions and pan between them",
    [
      r("b", 1.5, 2.5, 8, 6),
      r("a", 6.5, 7.5, 8, 6),
      p("bf", "M9.8 6.2 13.3 8.6 9.3 9.2z"),
    ],
  ],

  /* ============================ STANDARD TOOLBAR ======================== */
  "std-new": [
    "std",
    "New drawing",
    "Start a new drawing",
    [p("b", "M3.5 1.5h6l3 3v10h-9z"), p("b", "M9.5 1.5v3h3"), p("a", "M8 7.5v5M5.5 10h5")],
  ],
  "std-open": [
    "std",
    "Open",
    "Open an existing drawing",
    [
      p("b", "M1.5 12.5V3.5h4l1.5 2h7.5v7z"),
      p("a", "M8 11.5V6.5M5.8 8.7 8 6.5l2.2 2.2"),
    ],
  ],
  "std-save": [
    "std",
    "Save",
    "Save the current drawing",
    [p("b", "M2.5 2.5h11v11h-11z"), r("a", 5.5, 2.5, 5, 4), p("a", "M5 13.5v-4h6v4")],
  ],
  "std-print": [
    "std",
    "Print",
    "Print, or open interactive Print/PDF Preview",
    [
      p("b", "M4.5 6.5v-4h7v4M4.5 11.5h-3v-5h13v5h-3"),
      r("af", 4.5, 9.5, 7, 5),
    ],
  ],
  "std-publish-pdf": [
    "std",
    "Publish PDF",
    "Publish as PDF, including the PDF/X profiles",
    [
      p("b", "M3.5 1.5h6l3 3v10h-9z"),
      p("b", "M9.5 1.5v3h3"),
      p("a", "M8 6.5v5M5.8 9.3 8 11.5l2.2-2.2"),
    ],
  ],
  "std-export": [
    "std",
    "Export",
    "Export the page, selection or a custom area",
    [p("b", "M2.5 9.5v4h11v-4"), p("a", "M8 11V2.5M5.3 5.2 8 2.5l2.7 2.7")],
  ],
  "std-cut": [
    "std",
    "Cut",
    "Cut the selection to the clipboard",
    [
      c("b", 4.5, 12, 2),
      c("b", 11.5, 12, 2),
      p("a", "M5.8 10.4 11 1.5M10.2 10.4 5 1.5"),
    ],
  ],
  "std-copy": [
    "std",
    "Copy",
    "Copy the selection to the clipboard",
    [r("b", 2.5, 2.5, 8, 8), r("a", 5.5, 5.5, 8, 8)],
  ],
  "std-paste": [
    "std",
    "Paste",
    "Paste from the clipboard",
    [
      p("b", "M4.5 2.5h-2v12h11v-12h-2"),
      r("b", 5.5, 1.5, 5, 2.5, 0.5),
      p("a", "M5.5 8h5M5.5 10.5h5"),
    ],
  ],
  "std-undo": [
    "std",
    "Undo",
    "Undo the last operation",
    [p("b", "M3.5 7.5h6a3.5 3.5 0 0 1 0 7H6"), p("af", "M6.5 4 3 7.5l3.5 3.5z")],
  ],
  "std-redo": [
    "std",
    "Redo",
    "Redo the last undone operation",
    [p("b", "M12.5 7.5h-6a3.5 3.5 0 0 0 0 7H10"), p("af", "M9.5 4 13 7.5l-3.5 3.5z")],
  ],
  "std-zoom-in": [
    "std",
    "Zoom in",
    "Zoom in",
    [c("b", 6.5, 6.5, 4.5), l("b", 9.9, 9.9, 14, 14), p("a", "M6.5 4.5v4M4.5 6.5h4")],
  ],
  "std-zoom-out": [
    "std",
    "Zoom out",
    "Zoom out",
    [c("b", 6.5, 6.5, 4.5), l("b", 9.9, 9.9, 14, 14), l("a", 4.5, 6.5, 8.5, 6.5)],
  ],
  "std-fit-page": [
    "std",
    "Fit page",
    "Fit the whole page in the window",
    [r("b", 2.5, 1.5, 11, 13), p("a", "M5.5 5.5h5v5h-5zM5.5 5.5 3.5 3.5M10.5 10.5 12.5 12.5")],
  ],
  "std-bring-front": [
    "std",
    "Bring to front",
    "Move the selection to the front of its layer",
    [r("b", 5.5, 5.5, 8, 8, 1, DASH), r("af", 2, 2, 8, 8, 1)],
  ],
  "std-send-back": [
    "std",
    "Send to back",
    "Move the selection to the back of its layer",
    [r("af", 6, 6, 8, 8, 1), r("b", 2.5, 2.5, 8, 8, 1, DASH)],
  ],
  "std-forward-one": [
    "std",
    "Forward one",
    "Move the selection one step toward the front",
    [r("b", 5.5, 5.5, 8, 8, 1), r("af", 2, 2, 6, 6, 1)],
  ],
  "std-back-one": [
    "std",
    "Back one",
    "Move the selection one step toward the back",
    [r("af", 8, 8, 6, 6, 1), r("b", 2.5, 2.5, 8, 8, 1)],
  ],
  "std-rotate-left": [
    "std",
    "Rotate left 90°",
    "Rotate the selection 90° anticlockwise",
    [p("b", "M8 3.5a5.5 5.5 0 1 1-5.4 6.5"), p("af", "M10.5 1 7 3.5l3.5 2.5z")],
  ],
  "std-rotate-right": [
    "std",
    "Rotate right 90°",
    "Rotate the selection 90° clockwise",
    [p("b", "M8 3.5a5.5 5.5 0 1 0 5.4 6.5"), p("af", "M5.5 1 9 3.5 5.5 6z")],
  ],
  "std-flip-h": [
    "std",
    "Flip horizontally",
    "Mirror the selection left to right",
    [p("bf", "M7 3 7 13 1.5 13z"), p("a", "M9 3 9 13 14.5 13z"), l("b", 8, 1.5, 8, 14.5, DASH)],
  ],
  "std-flip-v": [
    "std",
    "Flip vertically",
    "Mirror the selection top to bottom",
    [p("bf", "M3 7 13 7 13 1.5z"), p("a", "M3 9 13 9 13 14.5z"), l("b", 1.5, 8, 14.5, 8, DASH)],
  ],
  "std-group": [
    "std",
    "Group",
    "Group the selected objects",
    [r("b", 1.5, 1.5, 13, 13, 1, DASH), r("af", 4, 4, 4, 4), r("af", 8.5, 8.5, 4, 4)],
  ],
  "std-ungroup": [
    "std",
    "Ungroup",
    "Turn the group back into a multiple selection",
    [r("b", 1.5, 1.5, 6, 6, 1, DASH), r("b", 8.5, 8.5, 6, 6, 1, DASH), r("af", 3, 3, 3, 3), r("af", 10, 10, 3, 3)],
  ],
  "std-overlays": [
    "std",
    "Overlays",
    "Show the export or print overlay",
    [
      r("b", 2.5, 1.5, 11, 13),
      r("a", 4.5, 5, 7, 6, 0, DASH),
      r("af", 3.5, 4, 2, 2),
      r("af", 10.5, 10, 2, 2),
    ],
  ],
  "std-options": [
    "std",
    "Options",
    "Open application preferences",
    [
      c("b", 8, 8, 2.6),
      p(
        "b",
        "M8 1.4v2.2M8 12.4v2.2M1.4 8h2.2M12.4 8h2.2M3.3 3.3 4.9 4.9M11.1 11.1l1.6 1.6M12.7 3.3 11.1 4.9M4.9 11.1 3.3 12.7",
      ),
    ],
  ],
  "std-startup": [
    "std",
    "Startup Assistant",
    "New, open recent, templates and learning",
    [r("b", 1.5, 2.5, 13, 11, 1), l("b", 1.5, 5.5, 14.5, 5.5), r("af", 3.5, 7.5, 4, 4), r("af", 8.5, 7.5, 4, 4)],
  ],
  "std-page-setup": [
    "std",
    "Page setup",
    "Page size, orientation and margins",
    [r("b", 3.5, 1.5, 9, 13), r("a", 5.5, 3.5, 5, 9, 0, DASH)],
  ],
  "std-drawing-scale": [
    "std",
    "Drawing scale options",
    "Set the ratio between page units and ruler units",
    [
      p("b", "M1.5 10.5 10.5 1.5l4 4-9 9z"),
      p("a", "M4.5 7.5 6 9M6.5 5.5 8 7M8.5 3.5 10 5"),
    ],
  ],

  /* ============================== NODE EDITING ========================== */
  "node-sharp": [
    "node",
    "Sharp corner",
    "Segments either side of the node are independent",
    [p("b", "M2.5 12.5 8 4.5 13.5 12.5"), r("af", 6.5, 3, 3, 3)],
  ],
  "node-smooth": [
    "node",
    "Smooth corner",
    "Same slope either side, independent depth",
    [p("b", "M2.5 12.5C5 5.5 11 5.5 13.5 12.5"), r("af", 6.5, 5, 3, 3), l("a", 4, 6.5, 12, 6.5)],
  ],
  "node-symmetric": [
    "node",
    "Symmetric corner",
    "Same slope and depth either side",
    [
      p("b", "M2.5 12.5C5 5.5 11 5.5 13.5 12.5"),
      r("af", 6.5, 5, 3, 3),
      l("a", 3, 6.5, 13, 6.5),
      c("af", 3, 6.5, 1),
      c("af", 13, 6.5, 1),
    ],
  ],
  "node-smart": [
    "node",
    "Smart corner",
    "Slope and depth fitted automatically",
    [
      p("b", "M2.5 12.5C5 5.5 11 5.5 13.5 12.5"),
      r("af", 6.5, 5, 3, 3),
      p("a", "M12 2 12.6 3.6 14.2 4.2 12.6 4.8 12 6.4 11.4 4.8 9.8 4.2 11.4 3.6z"),
    ],
  ],
  "node-add": [
    "node",
    "Add node",
    "Click a segment to add a node",
    [p("b", "M2.5 11.5C5 5 11 5 13.5 11.5"), p("a", "M8 3.5v6M5 6.5h6")],
  ],
  "node-delete": [
    "node",
    "Delete node",
    "Remove the selected node",
    [p("b", "M2.5 11.5C5 5 11 5 13.5 11.5"), l("a", 5, 6.5, 11, 6.5, 'stroke-width="2"')],
  ],
  "curve-join": [
    "node",
    "Join curves",
    "Join two open curves at their end nodes",
    [p("b", "M1.5 11.5C3.5 6 5.5 5.5 7 5.5M9 5.5c1.5 0 3.5.5 5.5 6"), c("af", 8, 5.5, 2)],
  ],
  "curve-break": [
    "node",
    "Break curve",
    "Split the curve at the selected node",
    [
      p("b", "M1.5 11.5C3.5 6 5 5 6.5 4.5M9.5 4.5C11 5 12.5 6 14.5 11.5"),
      l("a", 8, 1.5, 8, 7.5, DASH),
    ],
  ],
  "curve-close": [
    "node",
    "Close curve",
    "Close the curve with a straight segment",
    [p("b", "M3.5 12.5C2 6 6 2.5 12.5 3.5"), l("a", 3.5, 12.5, 12.5, 3.5), r("af", 2, 11, 3, 3), r("af", 11, 2, 3, 3)],
  ],
  "curve-reverse": [
    "node",
    "Reverse curve",
    "Reverse the curve's direction",
    [p("b", "M2.5 11.5C5 5 11 5 13.5 11.5"), p("af", "M11.5 8.2 14.5 11.5 11 12.6z")],
  ],
  "curve-convert": [
    "node",
    "Convert to curves",
    "Convert the shape or text to editable curves",
    [
      r("b", 2.5, 2.5, 11, 11, 1, DASH),
      p("a", "M3.5 11.5C6 5.5 10 5.5 12.5 11.5"),
      r("af", 2, 10, 3, 3),
      r("af", 11, 10, 3, 3),
    ],
  ],
  "curve-clean": [
    "node",
    "Clean curves",
    "Remove unnecessary nodes and smooth the outline",
    [
      p("b", "M2.5 11.5C5 5 11 5 13.5 11.5"),
      p("a", "M11.5 2 12.1 3.6 13.7 4.2 12.1 4.8 11.5 6.4 10.9 4.8 9.3 4.2 10.9 3.6z"),
    ],
  ],
  "curve-clamp": [
    "node",
    "Clamp curve",
    "Clamp control points for sharp corners and straight runs",
    [p("b", "M2.5 12.5 8 4.5 13.5 12.5", DASH), r("af", 6.5, 3, 3, 3), l("a", 2.5, 12.5, 13.5, 12.5)],
  ],
  "curve-unclamp": [
    "node",
    "Unclamp curve",
    "Release clamped control points",
    [p("b", "M2.5 12.5C5 5 11 5 13.5 12.5"), r("a", 6.5, 3.5, 3, 3)],
  ],

  /* ============================== BOOLEAN OPS =========================== */
  "bool-add": [
    "bool",
    "Add",
    "Union of the selected shapes",
    [p("af", "M2.5 2.5h7v4h4v7h-7v-4h-4z"), p("b", "M2.5 2.5h7v4h4v7h-7v-4h-4z")],
  ],
  "bool-subtract": [
    "bool",
    "Subtract",
    "Subtract the front shape from the back shape",
    [p("af", "M2.5 2.5h7v4h-3v3h-4z"), p("b", "M2.5 2.5h7v7h-7z"), r("b", 6.5, 6.5, 7, 7, 0, DASH)],
  ],
  "bool-intersect": [
    "bool",
    "Intersect",
    "Keep only the overlapping area",
    [r("af", 6.5, 6.5, 3, 3), r("b", 2.5, 2.5, 7, 7), r("b", 6.5, 6.5, 7, 7)],
  ],
  "bool-exclude": [
    "bool",
    "Exclude",
    "Keep everything except the overlap",
    [
      p("af", "M2.5 2.5h7v4h-3v3h-4zM9.5 6.5h4v7h-7v-4h3z"),
      r("b", 2.5, 2.5, 7, 7),
      r("b", 6.5, 6.5, 7, 7),
    ],
  ],
  "bool-divide": [
    "bool",
    "Divide",
    "Split the shapes into their separate regions",
    [r("b", 2.5, 2.5, 7, 7), r("b", 6.5, 6.5, 7, 7), l("a", 6.5, 6.5, 9.5, 6.5), l("a", 6.5, 6.5, 6.5, 9.5)],
  ],
  "obj-contour": [
    "bool",
    "Create contour",
    "Tiered inner or outer copies with a greyscale ramp",
    [r("b", 5.5, 5.5, 5, 5), r("a", 3.5, 3.5, 9, 9), r("a", 1.5, 1.5, 13, 13)],
  ],
  // §H's warp. The silhouette is the trapezoid — a box seen in perspective —
  // and the accent is the four node handles the bake leaves behind, so with
  // the accent dropped it still reads as "warped" rather than as nothing.
  "obj-warp-bake": [
    "bool",
    "Convert warp to curves",
    "Bake the warped outline into the object's own geometry",
    [
      pg("b", "2.5,4.5 13.5,2.5 13.5,13.5 2.5,11.5"),
      r("af", 1, 3, 3, 3),
      r("af", 12, 1, 3, 3),
      r("af", 12, 12, 3, 3),
      r("af", 1, 10, 3, 3),
    ],
  ],
  "obj-smart-sizing": [
    "bool",
    "Smart sizing",
    "Scale, rotate or shear a selection proportionally",
    [
      r("b", 1.5, 1.5, 13, 13, 1, DASH),
      r("af", 3, 3, 4, 4),
      r("a", 9, 9, 4, 4),
      p("a", "M7.5 7.5 12 12"),
    ],
  ],

  /* ================================ ALIGN =============================== */
  "align-left": [
    "align",
    "Align left",
    "Align the selection to its left edge",
    [l("b", 2.5, 1.5, 2.5, 14.5), r("af", 4, 3.5, 10, 3.5), r("af", 4, 9, 6, 3.5)],
  ],
  "align-centre-h": [
    "align",
    "Centre horizontally",
    "Centre the selection horizontally",
    [l("b", 8, 1.5, 8, 14.5), r("af", 3, 3.5, 10, 3.5), r("af", 5, 9, 6, 3.5)],
  ],
  "align-right": [
    "align",
    "Align right",
    "Align the selection to its right edge",
    [l("b", 13.5, 1.5, 13.5, 14.5), r("af", 2, 3.5, 10, 3.5), r("af", 6, 9, 6, 3.5)],
  ],
  "align-top": [
    "align",
    "Align top",
    "Align the selection to its top edge",
    [l("b", 1.5, 2.5, 14.5, 2.5), r("af", 3.5, 4, 3.5, 10), r("af", 9, 4, 3.5, 6)],
  ],
  "align-centre-v": [
    "align",
    "Centre vertically",
    "Centre the selection vertically",
    [l("b", 1.5, 8, 14.5, 8), r("af", 3.5, 3, 3.5, 10), r("af", 9, 5, 3.5, 6)],
  ],
  "align-bottom": [
    "align",
    "Align bottom",
    "Align the selection to its bottom edge",
    [l("b", 1.5, 13.5, 14.5, 13.5), r("af", 3.5, 2, 3.5, 10), r("af", 9, 6, 3.5, 6)],
  ],
  "distribute-h": [
    "align",
    "Distribute horizontally",
    "Space the selection evenly left to right",
    [r("af", 1.5, 4, 3, 8), r("af", 6.5, 4, 3, 8), r("af", 11.5, 4, 3, 8), l("b", 5.5, 1.5, 5.5, 14.5, DASH), l("b", 10.5, 1.5, 10.5, 14.5, DASH)],
  ],
  "distribute-v": [
    "align",
    "Distribute vertically",
    "Space the selection evenly top to bottom",
    [r("af", 4, 1.5, 8, 3), r("af", 4, 6.5, 8, 3), r("af", 4, 11.5, 8, 3), l("b", 1.5, 5.5, 14.5, 5.5, DASH), l("b", 1.5, 10.5, 14.5, 10.5, DASH)],
  ],

  /* ================================ TEXT ================================ */
  "text-bold": [
    "text",
    "Bold",
    "Bold",
    [
      p("bf", "M4 2.5h4.6a2.9 2.9 0 0 1 0 5.4H4zM4 7.9h5.2a3.1 3.1 0 0 1 0 5.6H4z"),
      l("a", 4, 2.5, 4, 13.5, 'stroke-width="1.5"'),
    ],
  ],
  "text-italic": [
    "text",
    "Italic",
    "Italic",
    [p("b", "M6.5 2.5h5M4.5 13.5h5M9.5 2.5 6.5 13.5", 'stroke-width="1.4"')],
  ],
  "text-underline": [
    "text",
    "Underline",
    "Underline",
    [p("b", "M4.5 2.5v5.5a3.5 3.5 0 0 0 7 0V2.5"), l("a", 3.5, 13.5, 12.5, 13.5, 'stroke-width="1.5"')],
  ],
  "text-superscript": [
    "text",
    "Superscript",
    "Superscript",
    [p("b", "M2.5 4.5h6M5.5 4.5v9"), r("af", 10.5, 2, 4, 4)],
  ],
  "text-subscript": [
    "text",
    "Subscript",
    "Subscript",
    [p("b", "M2.5 3.5h6M5.5 3.5v9"), r("af", 10.5, 10, 4, 4)],
  ],
  "text-align-left": [
    "text",
    "Align left",
    "Left-align the paragraph",
    [textLines("b", 2.5, 3.5, [11, 7, 11, 7], 3)],
  ],
  "text-align-centre": [
    "text",
    "Centre",
    "Centre the paragraph",
    [
      l("b", 2.5, 3.5, 13.5, 3.5),
      l("b", 4.5, 6.5, 11.5, 6.5),
      l("b", 2.5, 9.5, 13.5, 9.5),
      l("b", 4.5, 12.5, 11.5, 12.5),
    ],
  ],
  "text-align-right": [
    "text",
    "Align right",
    "Right-align the paragraph",
    [
      l("b", 2.5, 3.5, 13.5, 3.5),
      l("b", 6.5, 6.5, 13.5, 6.5),
      l("b", 2.5, 9.5, 13.5, 9.5),
      l("b", 6.5, 12.5, 13.5, 12.5),
    ],
  ],
  "text-align-justify": [
    "text",
    "Justify",
    "Justify the paragraph",
    [textLines("b", 2.5, 3.5, [11, 11, 11, 11], 3)],
  ],
  "text-bullets": [
    "text",
    "Bullets",
    "Bulleted list",
    [
      c("bf", 3, 4.5, 1.3),
      c("bf", 3, 8, 1.3),
      c("bf", 3, 11.5, 1.3),
      l("a", 6, 4.5, 13.5, 4.5),
      l("a", 6, 8, 13.5, 8),
      l("a", 6, 11.5, 13.5, 11.5),
    ],
  ],
  "text-numbering": [
    "text",
    "Numbering",
    "Numbered list",
    [
      p("b", "M2 3h1.5v3M2 6h3M2 7.5h3l-3 3h3M2 11.5h3v3h-3"),
      l("a", 7, 4.5, 13.5, 4.5),
      l("a", 7, 9, 13.5, 9),
      l("a", 7, 13, 13.5, 13),
    ],
  ],
  "text-path": [
    "text",
    "Preset text paths",
    "Flow the text along a preset curve",
    [p("b", "M1.5 11.5C4 4.5 12 4.5 14.5 11.5", DASH), p("a", "M4 8.6 5.4 6M7 7h.1M9 7.1l.1 0M12 8.6 10.6 6")],
  ],
  "text-edit-window": [
    "text",
    "Edit text window",
    "Edit the story in a separate window",
    [r("b", 1.5, 2.5, 13, 11), textLines("a", 3.5, 6, [9, 9, 5.5]), l("b", 1.5, 5, 14.5, 5)],
  ],
  "text-fit": [
    "text",
    "Text fitting",
    "Autofit the text to its frame",
    [
      r("b", 2.5, 2.5, 11, 11),
      p("a", "M5 5.5h6M5 8h6M5 10.5h3.5"),
      p("bf", "M12.5 9.5 14.5 12 10.5 12z"),
    ],
  ],

  /* ============================ STUDIO PANELS =========================== */
  "panel-colour": [
    "panel",
    "Colour",
    "HSL wheel and sliders, opacity and blend mode",
    [c("b", 8, 8, 6), c("af", 8, 8, 2.6), p("a", "M8 2v3.4M8 10.6V14M2 8h3.4M10.6 8H14")],
  ],
  "panel-swatch": [
    "panel",
    "Swatch",
    "Document, standard, themed and custom palettes",
    [
      r("b", 1.5, 1.5, 13, 13, 1),
      r("af", 3, 3, 4, 4),
      r("af", 9, 3, 4, 4),
      r("af", 3, 9, 4, 4),
      r("a", 9, 9, 4, 4),
    ],
  ],
  "panel-line": [
    "panel",
    "Line",
    "Weight, dash, caps, joins, arrowheads, brush stroke",
    [
      l("b", 1.5, 3.5, 14.5, 3.5, 'stroke-width="1"'),
      l("b", 1.5, 7, 14.5, 7, 'stroke-width="2"'),
      l("a", 1.5, 11, 14.5, 11, 'stroke-width="3"'),
    ],
  ],
  "panel-transparency": [
    "panel",
    "Transparency",
    "Gradient and bitmap transparency galleries",
    [
      r("b", 1.5, 1.5, 13, 13, 1),
      r("af", 1.5, 1.5, 3.25, 3.25),
      r("af", 8, 1.5, 3.25, 3.25),
      r("af", 4.75, 4.75, 3.25, 3.25),
      r("af", 11.25, 4.75, 3.25, 3.25),
      r("af", 1.5, 8, 3.25, 3.25),
      r("af", 8, 8, 3.25, 3.25),
      r("af", 4.75, 11.25, 3.25, 3.25),
      r("af", 11.25, 11.25, 3.25, 3.25),
    ],
  ],
  "panel-brushes": [
    "panel",
    "Brushes",
    "Natural media, spray, photo and edge brushes",
    [
      p("b", "M7 8.5 12.3 3.2a1.4 1.4 0 0 1 2 2L9 10.5z"),
      p("af", "M7 8.5 9 10.5 6.5 13c-1 1-3.2.6-2.5-1.1z"),
      c("a", 3, 4, 1.2),
      c("a", 5.5, 2.5, 1),
    ],
  ],
  "panel-styles": [
    "panel",
    "Styles",
    "Graphic style galleries, Bevel & Emboss, Feather Edge",
    [
      c("b", 8, 8, 5.5),
      p("af", "M8 4.2a3.8 3.8 0 0 1 0 7.6z"),
      p("a", "M12.6 1.5 13.2 3.1 14.8 3.7 13.2 4.3 12.6 5.9 12 4.3 10.4 3.7 12 3.1z"),
    ],
  ],
  "panel-gallery": [
    "panel",
    "Gallery",
    "Ready-made design objects and My Designs",
    [
      r("b", 1.5, 1.5, 13, 13, 1),
      l("b", 1.5, 8, 14.5, 8),
      l("b", 8, 1.5, 8, 14.5),
      c("af", 4.75, 4.75, 1.8),
      pg("af", "11.25,2.9 13.2,6.4 9.3,6.4"),
      r("af", 3, 9.5, 3.5, 3.5),
      pg("af", "11.25,9.4 13.5,11.5 11.25,13.6 9,11.5"),
    ],
  ],
  "panel-stencils": [
    "panel",
    "Stencils",
    "Stencil sheets to paint through, then lift",
    [
      r("b", 1.5, 2.5, 13, 11, 1),
      c("af", 5, 6.5, 2),
      pg("af", "10.5,4.5 13,9 8,9"),
      r("af", 4, 10.5, 8, 2),
    ],
  ],
  "panel-layers": [
    "panel",
    "Layers",
    "Add, reorder, lock, hide and rename layers",
    [
      p("b", "M8 1.5 14.5 5 8 8.5 1.5 5z"),
      p("a", "M2.5 7.5 8 10.5 13.5 7.5"),
      p("a", "M2.5 10.5 8 13.5 13.5 10.5"),
    ],
  ],
  "panel-pages": [
    "panel",
    "Pages",
    "Page thumbnails, add, delete, reorder, master pages",
    [r("b", 1.5, 2.5, 5.5, 11), r("b", 9, 2.5, 5.5, 11), l("a", 2.5, 12, 6, 12), l("a", 10, 12, 13.5, 12)],
  ],
  "panel-align": [
    "panel",
    "Align",
    "Align and distribute, with spacing and page options",
    [l("b", 2.5, 1.5, 2.5, 14.5), r("af", 4, 2.5, 10, 4), r("af", 4, 8.5, 6, 4), l("b", 13.5, 1.5, 13.5, 14.5, DASH)],
  ],
  "panel-arrange": [
    "panel",
    "Arrange",
    "Z-order depth slider, join tools, rotate presets",
    [
      r("b", 2.5, 2.5, 7, 7),
      r("af", 7, 7, 7, 7),
      p("a", "M1.5 14.5h4"),
    ],
  ],
  "panel-transform": [
    "panel",
    "Transform",
    "Numeric X, Y, W, H, rotation and shear",
    [
      r("b", 3.5, 3.5, 9, 9, 0, DASH),
      r("af", 2, 2, 3, 3),
      r("af", 11, 2, 3, 3),
      r("af", 2, 11, 3, 3),
      r("af", 11, 11, 3, 3),
    ],
  ],
  "panel-pressure": [
    "panel",
    "Pressure",
    "Pressure profile curve for tablet and simulated input",
    [
      p("b", "M1.5 13.5V2.5M1.5 13.5h13"),
      p("a", "M2 12C5 4 9 3.5 14 10.5"),
    ],
  ],
  /* A question mark and nothing round it, because the silhouette has to carry
   * this one on its own (rule 6) and "a card with lines in it" is already
   * act-properties. The accent is the three steps the answer comes in. */
  "panel-how-to": [
    "panel",
    "How-To",
    "Short step-by-step recipes for the job in hand, searchable",
    [
      p("b", "M5.3 6.1C5.3 3.9 10.7 3.9 10.7 6.4C10.7 8.4 8 8.3 8 10.2"),
      c("bf", 8, 12.6, 0.95),
      l("a", 1.8, 4.5, 3.9, 4.5),
      l("a", 1.8, 7.5, 3.2, 7.5),
      l("a", 1.8, 10.5, 3.9, 10.5),
    ],
  ],
  "panel-frames": [
    "panel",
    "Frames",
    "Stopframe animation frames, onion skinning, preview",
    [
      r("b", 1.5, 3.5, 4, 9),
      r("b", 6, 3.5, 4, 9),
      r("b", 10.5, 3.5, 4, 9),
      l("a", 2.5, 11, 4.5, 11),
      l("a", 7, 11, 9, 11),
      l("a", 11.5, 11, 13.5, 11),
    ],
  ],
  "panel-storyboard": [
    "panel",
    "Storyboard",
    "Keyframe timeline, tweening, per-object keyframes",
    [
      l("b", 1.5, 5.5, 14.5, 5.5),
      l("b", 1.5, 10.5, 14.5, 10.5),
      pg("af", "4,3.5 6,5.5 4,7.5 2,5.5"),
      pg("af", "11,3.5 13,5.5 11,7.5 9,5.5"),
      pg("af", "7.5,8.5 9.5,10.5 7.5,12.5 5.5,10.5"),
    ],
  ],
  "panel-slides": [
    "panel",
    "Slides",
    "Presentation slides, transitions, hold times, reveals",
    [r("b", 1.5, 2.5, 9, 7), r("a", 5.5, 6.5, 9, 7), p("bf", "M11.2 1.5h3.3v3.3z")],
  ],
  "panel-easing": [
    "panel",
    "Easing",
    "Editable easing envelopes between key objects",
    [
      p("b", "M1.5 13.5V2.5M1.5 13.5h13"),
      p("a", "M2 13C7 13 8 3 14 3"),
      c("af", 2, 13, 1.2),
      c("af", 14, 3, 1.2),
    ],
  ],
  "panel-images": [
    "panel",
    "Images",
    "Photos in the drawing, for the Photo Filters stack",
    [
      r("b", 1.5, 3.5, 9, 7),
      r("a", 5.5, 6.5, 9, 7),
      c("bf", 4, 6, 1.1),
      p("bf", "M2.2 10 4.6 7.4 6.6 10z"),
    ],
  ],
  "panel-actions": [
    "panel",
    "Actions",
    "Event actions on objects and keyframes",
    [
      p("bf", "M4.6 2.6 4.6 11.4 6.9 9.2 8.6 12.9 10.3 12.1 8.6 8.5 11.7 8.2z"),
      p("a", "M12.2 3.4a4.4 4.4 0 0 1 0 5.4M14.1 1.6a7 7 0 0 1 0 9"),
    ],
  ],

  /* =========================== PANEL ACTIONS ============================ */
  "act-add": ["act", "Add", "Add a new item", [c("b", 8, 8, 6), p("a", "M8 4.5v7M4.5 8h7")]],
  "act-remove": ["act", "Delete", "Delete the selected item", [c("b", 8, 8, 6), l("a", 4.5, 8, 11.5, 8)]],
  "act-duplicate": [
    "act",
    "Duplicate",
    "Duplicate the selected item",
    [r("b", 1.5, 1.5, 8, 8, 1), r("b", 6.5, 6.5, 8, 8, 1), p("a", "M10.5 8.5v4M8.5 10.5h4")],
  ],
  "act-visible": [
    "act",
    "Visible",
    "Hide or show this item",
    [p("b", "M1.5 8C4 4 12 4 14.5 8 12 12 4 12 1.5 8z"), c("af", 8, 8, 2)],
  ],
  "act-hidden": [
    "act",
    "Hidden",
    "This item is hidden",
    [p("b", "M1.5 8C4 4 12 4 14.5 8 12 12 4 12 1.5 8z"), l("a", 2.5, 13.5, 13.5, 2.5)],
  ],
  "act-locked": [
    "act",
    "Locked",
    "This item is locked",
    [r("b", 3.5, 7.5, 9, 6, 1), p("a", "M5.5 7.5V5.2a2.5 2.5 0 0 1 5 0V7.5"), c("af", 8, 10.5, 1.2)],
  ],
  "act-unlocked": [
    "act",
    "Unlocked",
    "Lock this item",
    [r("b", 3.5, 7.5, 9, 6, 1), p("a", "M5.5 7.5V5.2a2.5 2.5 0 0 1 5 0"), c("af", 8, 10.5, 1.2)],
  ],
  "act-link": [
    "act",
    "Link",
    "Link line and fill, or link two frames",
    [
      p("b", "M6.5 9.5 9.5 6.5"),
      p("a", "M9 4.5 10.5 3a2.8 2.8 0 0 1 4 4L13 8.5M7 11.5 5.5 13a2.8 2.8 0 0 1-4-4L3 7.5"),
    ],
  ],
  "act-unlink": [
    "act",
    "Unlink",
    "Break the link",
    [
      p("a", "M9 4.5 10.5 3a2.8 2.8 0 0 1 4 4L13 8.5M7 11.5 5.5 13a2.8 2.8 0 0 1-4-4L3 7.5"),
      l("b", 7, 9, 9, 7, DASH),
    ],
  ],
  "act-none": [
    "act",
    "None",
    "No line or no fill",
    [r("b", 2.5, 2.5, 11, 11, 1), l("a", 3.5, 12.5, 12.5, 3.5)],
  ],
  "act-swap": [
    "act",
    "Swap line and fill",
    "Exchange the line and fill colours",
    [p("b", "M4 3.5h7M11 3.5 9 1.5M11 3.5 9 5.5"), p("a", "M12 12.5H5M5 12.5l2-2M5 12.5l2 2")],
  ],
  "act-menu": [
    "act",
    "Panel menu",
    "Panel options",
    [c("bf", 8, 3.2, 1.3), c("bf", 8, 8, 1.3), c("af", 8, 12.8, 1.3)],
  ],
  "act-close": ["act", "Close", "Close", [p("b", "M4 4 12 12M12 4 4 12")]],
  "act-float": [
    "act",
    "Float",
    "Undock this panel into a floating window",
    [r("b", 1.5, 4.5, 9, 9), l("b", 1.5, 7, 10.5, 7), p("a", "M9 7.5 14.5 2M10.5 1.5h4v4")],
  ],
  "act-dock": [
    "act",
    "Re-dock",
    "Dock this panel back into the Studio",
    [r("b", 1.5, 1.5, 13, 13, 1), r("af", 9.5, 1.5, 5, 13)],
  ],
  "act-collapse": [
    "act",
    "Collapse",
    "Collapse this panel",
    [p("b", "M3.5 10 8 5.5 12.5 10")],
  ],
  "act-expand": ["act", "Expand", "Expand this panel", [p("b", "M3.5 6 8 10.5 12.5 6")]],
  "act-chev-right": ["act", "More", "Reveal", [p("b", "M6 3.5 10.5 8 6 12.5")]],
  "act-chev-left": ["act", "Back", "Previous", [p("b", "M10 3.5 5.5 8 10 12.5")]],
  "act-dropdown": ["act", "Dropdown", "Open the list", [p("bf", "M4.5 6.5h7L8 11z")]],
  "act-slider-flyout": [
    "act",
    "Slider",
    "Click the arrow for a slider",
    [l("b", 2.5, 8, 10.5, 8), c("af", 6.5, 8, 2), p("bf", "M12 6h3l-1.5 4z")],
  ],
  "act-grip": [
    "act",
    "Drag",
    "Drag to move or resize",
    [
      c("bf", 6, 4, 1),
      c("bf", 10, 4, 1),
      c("bf", 6, 8, 1),
      c("bf", 10, 8, 1),
      c("bf", 6, 12, 1),
      c("bf", 10, 12, 1),
    ],
  ],
  "act-search": [
    "act",
    "Search",
    "Filter this list",
    [c("b", 6.8, 6.8, 4.3), l("b", 10, 10, 14, 14)],
  ],
  "act-reset": [
    "act",
    "Reset",
    "Reset to the default value",
    [p("b", "M13 8A5 5 0 1 1 8 3"), p("af", "M8 0.5 5 3.2 8 5.9z")],
  ],
  "act-folder": [
    "act",
    "Category",
    "Choose a category",
    [p("b", "M1.5 12.5V3.5h4l1.5 2h7.5v7z"), l("a", 3.5, 8, 12.5, 8)],
  ],
  "act-play": ["act", "Preview", "Play the preview", [c("b", 8, 8, 6), p("af", "M6.5 4.8 11.5 8 6.5 11.2z")]],
  "act-stop": ["act", "Stop", "Stop the preview", [c("b", 8, 8, 6), r("af", 5.5, 5.5, 5, 5)]],
  "act-onion-skin": [
    "act",
    "Onion skinning",
    "Show preceding frames behind the current one",
    [c("af", 5, 8, 3.5), c("a", 7.5, 8, 4.5), c("b", 10.5, 8, 4)],
  ],
  "act-first-page": [
    "act",
    "First page",
    "Go to the first page",
    [l("b", 3.5, 3, 3.5, 13), p("bf", "M13 3.5 6 8l7 4.5z")],
  ],
  "act-prev-page": ["act", "Previous page", "Go to the previous page", [p("bf", "M11 3.5 4 8l7 4.5z")]],
  "act-next-page": ["act", "Next page", "Go to the next page", [p("bf", "M5 3.5 12 8l-7 4.5z")]],
  "act-last-page": [
    "act",
    "Last page",
    "Go to the last page",
    [l("b", 12.5, 3, 12.5, 13), p("bf", "M3 3.5 10 8l-7 4.5z")],
  ],
  "act-add-page": [
    "act",
    "Add page",
    "Add a page after the current one",
    [r("b", 3.5, 1.5, 9, 13), p("a", "M8 5v6M5 8h6")],
  ],
  "act-insert-frame": [
    "act",
    "Insert frame",
    "Insert a blank frame",
    [r("b", 1.5, 3.5, 6, 9), r("b", 9.5, 3.5, 5, 9, 0, DASH), p("a", "M12 6v4M10 8h4")],
  ],
  "act-tween": [
    "act",
    "Tween",
    "Interpolate this object between keyframes",
    [c("b", 3, 8, 2), c("b", 13, 8, 2), p("a", "M5.5 8q2.5-4 5 0t0 0", "stroke-dasharray=\"2 1.5\"")],
  ],
  /* §I's per-object keys. The diamond on the timeline is the animation
   * convention for "there is a key here"; the accent is what the button does
   * to it, which is why one adds a stroke across the line and the other takes
   * the diamond off it. */
  "act-key-object": [
    "act",
    "Key Object",
    "Give this object its own key at the chosen time",
    [l("b", 1.5, 11.5, 14.5, 11.5), pg("af", "8,2 12,6 8,10 4,6"), l("a", 8, 10.5, 8, 13)],
  ],
  "act-key-remove": [
    "act",
    "Remove Key",
    "Take this object's own key off the timeline",
    [l("b", 1.5, 11.5, 14.5, 11.5), pg("b", "8,2 12,6 8,10 4,6"), l("a", 5.5, 6, 10.5, 6)],
  ],
  "act-properties": [
    "act",
    "Properties",
    "Open the properties of the selected item",
    [r("b", 2.5, 2.5, 11, 11, 1), l("a", 5, 6, 11, 6), l("a", 5, 8.5, 11, 8.5), l("a", 5, 11, 8.5, 11)],
  ],
  "act-clone-frame": [
    "act",
    "Clone frame",
    "Duplicate the selected frame",
    [r("b", 1.5, 2.5, 7, 10), r("a", 7.5, 4.5, 7, 10)],
  ],
  "act-snap": [
    "act",
    "Snapping",
    "Snap to grid, guides and objects",
    [p("b", "M3.5 2.5v5a4.5 4.5 0 0 0 9 0v-5"), l("a", 8, 9.5, 8, 14.5), l("a", 1.5, 2.5, 5.5, 2.5), l("a", 10.5, 2.5, 14.5, 2.5)],
  ],
  "act-grid": [
    "act",
    "Grid",
    "Show the grid",
    [
      l("b", 5.5, 1.5, 5.5, 14.5),
      l("b", 10.5, 1.5, 10.5, 14.5),
      l("b", 1.5, 5.5, 14.5, 5.5),
      l("b", 1.5, 10.5, 14.5, 10.5),
      r("a", 1.5, 1.5, 13, 13),
    ],
  ],
  "act-guides": [
    "act",
    "Guides",
    "Show guides and dynamic guides",
    [r("b", 1.5, 1.5, 13, 13), l("a", 4.5, 1.5, 4.5, 14.5, DASH), l("a", 1.5, 10.5, 14.5, 10.5, DASH)],
  ],
  "act-ruler-units": [
    "act",
    "Ruler units",
    "Choose the measurement unit",
    [
      r("b", 1.5, 5.5, 13, 5),
      p("a", "M4 5.5v2.5M6.5 5.5v1.5M9 5.5v2.5M11.5 5.5v1.5"),
    ],
  ],
  "act-cutout": [
    "act",
    "Cutout",
    "Remove the background with keep and discard brushes",
    [
      p("b", "M2.5 2.5h11v11h-11z", DASH),
      p("af", "M5 11.5c0-3 1.5-5 3-5s3 2 3 5z"),
      c("af", 8, 5, 1.8),
    ],
  ],
  "act-photo-filters": [
    "act",
    "Photo Filters",
    "Non-destructive adjustment and effect filter stack",
    [
      c("b", 6, 6, 4),
      c("a", 10, 10, 4),
      l("b", 1.5, 14.5, 4.5, 11.5),
    ],
  ],
  "act-autotrace": [
    "act",
    "AutoTrace",
    "Convert the bitmap to editable vectors",
    [
      r("b", 1.5, 1.5, 8, 8, 0, DASH),
      p("a", "M5 13.5C5 9 9 7 13.5 7"),
      r("af", 3.5, 12, 3, 3),
      r("af", 12, 5.5, 3, 3),
    ],
  ],
  "act-lift-stencil": [
    "act",
    "Lift stencil",
    "Remove the stencil and reveal the paint beneath",
    [r("b", 2.5, 6.5, 11, 7, 1), p("a", "M8 5.5V1.5M5.6 3.9 8 1.5l2.4 2.4")],
  ],
  "act-spacing": [
    "act",
    "Spacing",
    "Adjust spacing between replicated objects",
    [r("af", 1.5, 5, 4, 6), r("af", 10.5, 5, 4, 6), p("b", "M6.5 8h3M6.5 8 8 6.5M6.5 8 8 9.5M9.5 8 8 6.5M9.5 8 8 9.5")],
  ],
  "act-fill-on-create": [
    "act",
    "Fill on create",
    "Fill the curve as it is drawn, without closing it",
    [p("b", "M3 13.5C1 7 6 2 12.5 3.5"), p("af", "M4.2 12.3C3 7.7 6.5 4.2 11.3 4.9 7 6 5 8.5 4.2 12.3z")],
  ],
  "act-select-on-create": [
    "act",
    "Select on create",
    "Select the object as soon as it is created",
    [
      p("b", "M3 12.5C2 7 6 3.5 11 4.5"),
      r("af", 1.5, 11, 3, 3),
      r("af", 10, 3, 3, 3),
      r("a", 1.5, 3, 11.5, 11, 0, DASH),
    ],
  ],
  "act-advanced": [
    "act",
    "Advanced",
    "Show the advanced on-canvas controls",
    [
      l("b", 4, 2.5, 4, 13.5),
      l("b", 8, 2.5, 8, 13.5),
      l("b", 12, 2.5, 12, 13.5),
      c("af", 4, 5.5, 1.8),
      c("af", 8, 9.5, 1.8),
      c("af", 12, 6.5, 1.8),
    ],
  ],

  /* ====================== CONTEXT TOOLBAR — MODE RUNS ==================== */
  /* Members of `radio` runs on the context toolbar (UI-SPEC §7). A run is a
   * mutually exclusive set, so its members have to be legible side by side at
   * 16px: same silhouette weight, one accent mark carrying the difference. */

  "mode-pen-smooth": [
    "mode",
    "Smooth segments",
    "Pen draws curved segments through every node",
    [p("b", "M2.5 11.5C5 4.5 11 4.5 13.5 11.5"), r("af", 1.5, 10, 3, 3), r("af", 11.5, 10, 3, 3)],
  ],
  "mode-pen-smart": [
    "mode",
    "Smart segments",
    "Pen fits the curve to the drag automatically",
    [
      p("b", "M2.5 11.5C5 4.5 11 4.5 13.5 11.5"),
      r("af", 1.5, 10, 3, 3),
      p("a", "M11.5 2 12.1 3.6 13.7 4.2 12.1 4.8 11.5 6.4 10.9 4.8 9.3 4.2 10.9 3.6z"),
    ],
  ],
  "mode-pen-line": [
    "mode",
    "Line segments",
    "Pen draws straight segments between nodes",
    [p("b", "M2.5 12.5 8 4.5 13.5 12.5"), r("af", 1.5, 11, 3, 3), r("af", 11.5, 11, 3, 3)],
  ],

  "nib-circle": ["mode", "Circular nib", "Round brush or eraser nib", [c("b", 8, 8, 5), c("af", 8, 8, 1.6)]],
  "nib-square": [
    "mode",
    "Square nib",
    "Square brush or eraser nib",
    [r("b", 3.5, 3.5, 9, 9), r("af", 6.5, 6.5, 3, 3)],
  ],
  "nib-diamond": [
    "mode",
    "Diamond nib",
    "Diamond brush or eraser nib",
    [p("b", "M8 2.5 13.5 8 8 13.5 2.5 8z"), p("af", "M8 6 10 8 8 10 6 8z")],
  ],

  "conn-straight": [
    "mode",
    "Straight connector",
    "Connects two points with one straight run",
    [l("b", 3.5, 12.5, 12.5, 3.5), c("af", 3.5, 12.5, 1.6), c("af", 12.5, 3.5, 1.6)],
  ],
  "conn-right-angle": [
    "mode",
    "Right-angle connector",
    "Connects with horizontal and vertical runs only",
    [p("b", "M3.5 12.5H8.5V3.5h4"), c("af", 3.5, 12.5, 1.6), c("af", 12.5, 3.5, 1.6)],
  ],
  "conn-curved": [
    "mode",
    "Curved connector",
    "Connects with a single smooth curve",
    [p("b", "M3.5 12.5C3.5 6.5 12.5 9.5 12.5 3.5"), c("af", 3.5, 12.5, 1.6), c("af", 12.5, 3.5, 1.6)],
  ],

  "valign-top": [
    "mode",
    "Align text to the top",
    "Text sits against the top of the frame",
    [frame("b"), textLines("a", 5, 5.5, [6, 6, 4])],
  ],
  "valign-middle": [
    "mode",
    "Align text to the middle",
    "Text is centred vertically in the frame",
    [frame("b"), textLines("a", 5, 6.5, [6, 6, 4])],
  ],
  "valign-bottom": [
    "mode",
    "Align text to the bottom",
    "Text sits against the bottom of the frame",
    [frame("b"), textLines("a", 5, 7.5, [6, 6, 4])],
  ],

  "pic-linked": [
    "mode",
    "Linked picture",
    "The drawing references the file on disk",
    [
      r("b", 2.5, 3.5, 11, 9, 1),
      p("bf", "M3.5 11.5 6.5 7.5 9 10.5 10.5 9 12.5 11.5z"),
      p("a", "M9.5 2.5h4v4"),
      l("a", 13.5, 2.5, 9.5, 6.5),
    ],
  ],
  "pic-embedded": [
    "mode",
    "Embedded picture",
    "The picture is stored inside the drawing",
    [
      r("b", 2.5, 3.5, 11, 9, 1),
      p("bf", "M3.5 11.5 6.5 7.5 9 10.5 10.5 9 12.5 11.5z"),
      r("af", 10, 2, 4, 4),
    ],
  ],

  /* The `Mode` runs. Four different rows declare a control called "Mode" —
   * Crop, Shape Builder, Rotate and Replicate — so these are keyed by member
   * rather than by the run's label, and each pair has to be legible against
   * the other members of its own run rather than against all six. */
  "mode-crop-shape": [
    "mode",
    "Crop to shape",
    "Trims the frame to the shape; what is outside is gone until Release Crop",
    [
      p("b", "M4.5 1.5v10h10"),
      p("b", "M1.5 4.5h10v10"),
      l("a", 1.5, 14.5, 14.5, 1.5),
    ],
  ],
  "mode-clip-shape": [
    "mode",
    "Clip to shape",
    "Hides what is outside the shape; the object stays whole underneath",
    [
      r("a", 2, 2, 12, 12, 0, DASH),
      r("b", 5.5, 5.5, 8, 8, 1),
      p("af", "M6.5 6.5h6v6h-6z"),
    ],
  ],
  "mode-add": [
    "mode",
    "Add",
    "Unites the operands into one shape",
    [c("b", 6, 8, 4), c("b", 10, 8, 4), p("af", "M6 4.2A4 4 0 0 1 6 11.8 4 4 0 0 1 6 4.2z")],
  ],
  "mode-subtract": [
    "mode",
    "Subtract",
    "Takes the upper operand out of the lower one",
    [c("b", 6, 8, 4), c("a", 10, 8, 4, DASH), p("af", "M4.4 4.9A4 4 0 0 0 4.4 11.1z")],
  ],
  "mode-rotate": [
    "mode",
    "Rotate",
    "Drag rotates the object about its centre",
    [p("b", "M3 8a5 5 0 1 1 2 4"), p("af", "M1.2 6.4 4.8 6.4 3 9.5z"), c("af", 8, 8, 1.4)],
  ],
  "mode-shear": [
    "mode",
    "Shear",
    "Drag slants the object",
    [p("b", "M5.5 3.5h8l-3 9h-8z"), l("a", 2.5, 12.5, 5.5, 3.5, DASH)],
  ],

  "mode-replicate-count": [
    "mode",
    "Replicate by count",
    "The grid is given as a number of rows and columns",
    [
      r("b", 2.5, 2.5, 4, 4),
      r("b", 9.5, 2.5, 4, 4),
      r("b", 2.5, 9.5, 4, 4),
      r("af", 9.5, 9.5, 4, 4),
    ],
  ],
  "mode-replicate-spacing": [
    "mode",
    "Replicate by spacing",
    "The grid is given as the gap between copies",
    [
      r("b", 1.5, 5.5, 4, 5),
      r("b", 10.5, 5.5, 4, 5),
      l("a", 6.5, 8, 9.5, 8),
      p("af", "M6.5 6.5 6.5 9.5 5 8z"),
      p("af", "M9.5 6.5 9.5 9.5 11 8z"),
    ],
  ],

  /* The three raster studios of §13, reached from §8's Picture overlay. */
  "pic-cutout": [
    "act",
    "Cutout",
    "Opens the Cutout studio to remove a background",
    [
      p("b", "M3 3 8 8.5"),
      p("b", "M13 3 8 8.5"),
      c("b", 5, 12, 2.2),
      c("b", 11, 12, 2.2),
      c("af", 8, 8.5, 1.2),
    ],
  ],
  "pic-filters": [
    "act",
    "Photo Filters",
    "Opens the Photo Filters studio",
    [r("b", 2.5, 3.5, 11, 9, 1), c("af", 5.8, 7, 1.8), c("a", 9.2, 9.5, 2.6)],
  ],
  "pic-autotrace": [
    "act",
    "AutoTrace",
    "Traces the picture into editable curves",
    [
      p("b", "M2.5 12.5C2.5 5 13.5 11 13.5 3.5"),
      r("af", 1, 11, 3, 3),
      r("af", 12, 2, 3, 3),
      c("a", 8, 8.4, 1.4),
    ],
  ],
  "pic-replace": [
    "act",
    "Replace picture",
    "Shows a different file in the same frame",
    [
      r("b", 2.5, 3.5, 11, 9, 1),
      p("bf", "M3.5 11.5 6.5 7.5 9 10.5 10.5 9 12.5 11.5z"),
      p("a", "M9.5 1.5h4.5v4.5"),
      l("a", 14, 1.5, 9.5, 6),
    ],
  ],
  "pic-reset-crop": [
    "act",
    "Reset crop",
    "Gives the whole picture back",
    [
      r("a", 2, 2, 12, 12, 0, DASH),
      r("b", 5.5, 5.5, 5, 5),
      l("a", 5.5, 5.5, 2, 2),
      l("a", 10.5, 10.5, 14, 14),
    ],
  ],


  /* ============================== EFFECTS =============================== */
  /* One per Fx::Kind. The silhouette has to say which effect it is at 16px
   * with the accent tone dropped, so each one shows the *shape of the
   * change* — ink outside the object, ink inside it, a softened edge — rather
   * than a generic sparkle. */
  "fx-drop-shadow": [
    "fx",
    "Drop Shadow",
    "A blurred copy offset behind the object",
    [r("af", 5, 5, 9, 9, 1), r("b", 2.5, 2.5, 9, 9, 1)],
  ],
  "fx-inner-shadow": [
    "fx",
    "Inner Shadow",
    "A shadow inside the object's own edge",
    [r("b", 2.5, 2.5, 11, 11, 1), p("af", "M3.5 3.5h9v2h-7v7h-2z")],
  ],
  "fx-outer-glow": [
    "fx",
    "Outer Glow",
    "A soft halo outside the object",
    [
      c("b", 8, 8, 3.5),
      p("a", "M8 1v1.5M8 13.5V15M1 8h1.5M13.5 8H15M3 3l1.1 1.1M11.9 11.9 13 13M13 3l-1.1 1.1M4.1 11.9 3 13"),
    ],
  ],
  "fx-inner-glow": [
    "fx",
    "Inner Glow",
    "A soft halo inside the object's edge",
    [c("b", 8, 8, 6), c("af", 8, 8, 2.4), c("a", 8, 8, 4.2, DASH)],
  ],
  "fx-bevel": [
    "fx",
    "Bevel",
    "A lit edge that makes the object look raised",
    [r("b", 2.5, 2.5, 11, 11, 1), p("af", "M3.5 3.5h9L10 6H6z"), p("a", "M6 10h4l2.5 2.5h-9z")],
  ],
  "fx-emboss": [
    "fx",
    "Emboss",
    "A relief ridge along the object's edge",
    [
      l("b", 2.5, 10.5, 13.5, 10.5),
      p("af", "M4 10 8 4l4 6z"),
      l("a", 2.5, 13, 13.5, 13),
    ],
  ],
  "fx-blur": [
    "fx",
    "Blur",
    "Softens the whole object",
    [c("bf", 8, 8, 3), c("a", 8, 8, 5, DASH), c("a", 8, 8, 6.9, DASH)],
  ],
  "fx-feather": [
    "fx",
    "Feather",
    "Fades the object's edge away",
    [
      r("b", 2.5, 2.5, 11, 11, 1),
      p("af", "M4 4h5v5H4z"),
      p("a", "M10.5 4.5h2M10.5 7h2M4.5 10.5v2M7 10.5v2"),
    ],
  ],
  "fx-outline": [
    "fx",
    "Outline",
    "A band of colour round the object",
    [r("a", 1.5, 1.5, 13, 13, 1), r("bf", 5, 5, 6, 6)],
  ],
  "fx-colour-fill": [
    "fx",
    "Colour Fill",
    "Replaces the object's colour, keeping its shape",
    [p("b", "M8 1.5 13 8l-5 6.5L3 8z"), p("af", "M8 3.4 11.6 8 8 12.6z")],
  ],
  "fx-reflection": [
    "fx",
    "Reflection",
    "A fading mirror image below the object",
    [p("bf", "M4 2h8v5H4z"), l("a", 2.5, 8.5, 13.5, 8.5), p("af", "M4.6 10h6.8v2.6H4.6z")],
  ],
  "fx-trail": [
    "fx",
    "Trail",
    "Offset copies fading away behind the object",
    [r("b", 9.5, 4.5, 5, 7, 1), r("a", 6, 5.5, 5, 5, 1), r("a", 2.5, 6.5, 5, 3, 1)],
  ],
  "fx-3d": [
    "fx",
    "3D",
    "Lighting, bevel profile, texture and pattern depth",
    [
      p("b", "M8 1.5 14.5 5v6L8 14.5 1.5 11V5z"),
      p("a", "M8 1.5 14.5 5 8 8.5 1.5 5z"),
      l("a", 8, 8.5, 8, 14.5),
    ],
  ],

  "apply-both": [
    "mode",
    "Apply to line and fill",
    "The picked colour goes to both properties",
    [c("b", 8, 8, 5), c("af", 8, 8, 3), l("a", 8, 1.5, 8, 4), l("a", 8, 12, 8, 14.5)],
  ],
  "line-style": [
    "mode",
    "Line style",
    "Solid, dashed, double or calligraphic",
    [l("b", 2.5, 4.5, 13.5, 4.5), l("b", 2.5, 8.5, 13.5, 8.5, DASH), l("a", 2.5, 12, 13.5, 12), l("a", 2.5, 13.5, 13.5, 13.5)],
  ],

  /* =============== STUDIO PANEL RADIO RUNS — Line panel ================= */
  /* `line-style` above is the *control's* icon. These seven are its members,
   * and a run is a choice between siblings: they have to be told apart from
   * each other at 16px, not merely recognised one at a time. Each one draws
   * the sample the setting produces. */
  "mode-line-solid": [
    "mode",
    "Solid",
    "An unbroken line",
    [r("bf", 2, 7.2, 7, 1.6, 0.8), r("af", 9, 7.2, 5, 1.6, 0.8)],
  ],
  "mode-line-dash": [
    "mode",
    "Dash",
    "A dashed line",
    [r("bf", 2, 7.2, 3.2, 1.6, 0.8), r("bf", 6.4, 7.2, 3.2, 1.6, 0.8), r("af", 10.8, 7.2, 3.2, 1.6, 0.8)],
  ],
  "mode-line-double": [
    "mode",
    "Double",
    "Two parallel lines",
    [r("bf", 2, 5.2, 12, 1.4, 0.7), r("af", 2, 9.4, 12, 1.4, 0.7)],
  ],
  "mode-line-calligraphic": [
    "mode",
    "Calligraphic",
    "A nib held at a fixed angle, so the width varies with direction",
    [pg("bf", "2,11 4.4,5 8.2,5 5.8,11"), pg("af", "8,11 10.4,5 14,5 11.6,11")],
  ],
  "mode-line-brush": [
    "mode",
    "Brush Stroke",
    "A brush along the line",
    [pg("bf", "2.6,9.4 14,6.2 14,9.8 2.6,10.6"), c("af", 2.6, 10, 1.4)],
  ],
  "mode-line-edge": [
    "mode",
    "Edge Effect",
    "A worked edge along the line",
    [p("b", "M2 11l2.4-3.4L6.8 11l2.4-3.4L11.6 11 14 7.6"), l("a", 2, 13.4, 14, 13.4)],
  ],

  /* The cap family shares a base guide at the line's nominal end, so the
   * accent is exactly what the cap adds beyond it — nothing, a half-round, or
   * a square. Three icons that differ only in length would be unreadable
   * without the guide to measure against. */
  "mode-cap-butt": [
    "mode",
    "Butt",
    "The line stops square at its end point",
    [l("b", 9, 3.5, 9, 12.5), r("bf", 2.5, 6, 6.5, 4), r("af", 7.5, 6, 1.5, 4)],
  ],
  "mode-cap-round": [
    "mode",
    "Round",
    "A half-round cap past the end point",
    [l("b", 9, 3.5, 9, 12.5), r("bf", 2.5, 6, 6.5, 4), p("af", "M9 6a2 2 0 0 1 0 4z")],
  ],
  "mode-cap-square": [
    "mode",
    "Square",
    "A square cap past the end point",
    [l("b", 9, 3.5, 9, 12.5), r("bf", 2.5, 6, 6.5, 4), r("af", 9, 6, 2, 4)],
  ],

  /* The join family is one L with its corner cell left to the accent: the
   * corner *is* what the setting changes. Drop the accent and all three
   * collapse to the same L, which is correct — they are the same corner. */
  "mode-join-mitre": [
    "mode",
    "Mitre",
    "The outer edges meet at a point",
    [r("bf", 7.5, 6.5, 6, 4), r("bf", 3.5, 10.5, 4, 3), r("af", 3.5, 6.5, 4, 4)],
  ],
  "mode-join-round": [
    "mode",
    "Round",
    "The corner is rounded off",
    [r("bf", 7.5, 6.5, 6, 4), r("bf", 3.5, 10.5, 4, 3), p("af", "M7.5 6.5v4h-4a4 4 0 0 1 4-4z")],
  ],
  "mode-join-bevel": [
    "mode",
    "Bevel",
    "The corner is cut flat",
    [r("bf", 7.5, 6.5, 6, 4), r("bf", 3.5, 10.5, 4, 3), p("af", "M7.5 6.5v4h-4z")],
  ],

  /* Stroke alignment: the base is the object, its right edge is the path, and
   * the accent band is the stroke sitting on, inside or outside that edge. */
  "mode-stroke-centre": [
    "mode",
    "Centre",
    "The stroke straddles the path",
    [r("b", 2.5, 2.5, 5.5, 11), r("af", 6.5, 3.5, 3, 9)],
  ],
  "mode-stroke-inside": [
    "mode",
    "Inside",
    "The stroke falls inside the path",
    [r("b", 2.5, 2.5, 5.5, 11), r("af", 5, 3.5, 3, 9)],
  ],
  "mode-stroke-outside": [
    "mode",
    "Outside",
    "The stroke falls outside the path",
    [r("b", 2.5, 2.5, 5.5, 11), r("af", 8, 3.5, 3, 9)],
  ],

  /* ============ STUDIO PANEL RADIO RUNS — Swatch, Transparency ========== */
  /* One swatch frame in base, the kind of paint in accent. The Transparency
   * panel's two-member run reuses the gradient and bitmap members. */
  "mode-paint-solid": ["mode", "Solid", "A flat colour", [frame(), r("af", 4.5, 4.5, 7, 7)]],
  "mode-paint-gradient": [
    "mode",
    "Gradient",
    "A colour ramp",
    [frame(), p("af", "M4.5 11.5V4.5h7z")],
  ],
  "mode-paint-bitmap": [
    "mode",
    "Bitmap",
    "A bitmap fill",
    [frame(), r("af", 4.5, 4.5, 3.5, 3.5), r("af", 8, 8, 3.5, 3.5)],
  ],
  "mode-paint-plasma": [
    "mode",
    "Plasma",
    "A generated cloud fill",
    [frame(), p("a", "M4.5 6.5c2-2.5 3.6 2 7-.5"), p("a", "M4.5 10.5c2-2.5 3.6 2 7-.5")],
  ],
  "mode-paint-vector": [
    "mode",
    "Vector",
    "A vector fill",
    [frame(), p("a", "M4.5 11.5C4.5 6 11.5 10 11.5 4.5"), r("af", 3.5, 10.5, 2, 2), r("af", 10.5, 3.5, 2, 2)],
  ],

  /* ================= STUDIO PANEL RADIO RUNS — Pages =================== */
  "mode-view-pages": [
    "mode",
    "Pages",
    "Show the document's pages",
    [r("b", 2.5, 3.5, 5, 9), r("b", 8.5, 3.5, 5, 9), l("a", 4, 6.5, 6, 6.5), l("a", 10, 6.5, 12, 6.5)],
  ],
  "mode-view-master-pages": [
    "mode",
    "Master Pages",
    "Show the masters the pages are built on",
    [r("b", 2.5, 2.5, 9, 9), r("b", 4.5, 4.5, 9, 9), r("af", 4, 4, 6, 1.4), r("af", 6, 6, 6, 1.4)],
  ],

  /* ===================== STUDIO PANEL ACTIONS ========================== */
  /* An open book, which no other icon in the set is: the two leaves are the
   * silhouette and the fold is the accent. act-properties is the card-with-
   * lines and std-new the single page, so neither shape was free. */
  "act-user-guide": [
    "act",
    "Open User Guide",
    "Open the full written guide in a window of its own",
    [
      p("b", "M8 4.5 2 3v9l6 1.5z"),
      p("b", "M8 4.5 14 3v9l-6 1.5z"),
      l("a", 8, 4.5, 8, 13.5),
    ],
  ],
  "act-rename": [
    "act",
    "Rename",
    "Rename the selected item",
    [
      l("b", 2.5, 13.5, 13.5, 13.5),
      p("bf", "M3.6 10.6 10.4 3.8l1.8 1.8-6.8 6.8H3.6z"),
      p("af", "M10.4 3.8 11.9 2.3l1.8 1.8-1.5 1.5z"),
    ],
  ],
  "act-merge-down": [
    "act",
    "Merge Down",
    "Merge this layer into the one below it",
    [r("b", 2.5, 2.5, 11, 3.5), r("b", 2.5, 10, 11, 3.5), p("af", "M8 9.4 10.2 6.4H5.8z")],
  ],
  "act-add-from-selection": [
    "act",
    "Add from Selection",
    "Add the selected objects to the panel",
    [r("b", 2.5, 2.5, 8, 8, 0, DASH), p("a", "M11.5 8.5v5M9 11h5")],
  ],
  "act-combine": [
    "act",
    "Combine",
    "Combine the selected objects, keeping the overlaps as holes",
    [r("b", 2.5, 2.5, 8, 8), r("b", 5.5, 5.5, 8, 8), r("af", 5.5, 5.5, 5, 5)],
  ],
  "act-split": [
    "act",
    "Split",
    "Split a combined object back into its parts",
    [
      r("bf", 2, 3.5, 4.4, 9),
      r("bf", 9.6, 3.5, 4.4, 9),
      p("af", "M6.9 8 4.9 6.4v3.2z"),
      p("af", "M9.1 8l2-1.6v3.2z"),
    ],
  ],
  "act-apply": [
    "act",
    "Apply",
    "Apply the values in this panel",
    [c("b", 8, 8, 6), p("a", "M4.8 8.2 7 10.4l4.2-4.4")],
  ],
  "act-edit-all-layers": [
    "act",
    "Edit All Layers",
    "Let selections cross layers",
    [r("b", 2.5, 3.5, 11, 2.5), r("b", 2.5, 7.5, 11, 2.5), r("b", 2.5, 11.5, 11, 2.5), l("a", 8, 1.6, 8, 15)],
  ],
  "act-include-page": [
    "act",
    "Include Page",
    "Distribute against the page edges rather than the endmost objects",
    [frame(), r("af", 3.5, 6.5, 3, 3), r("af", 9.5, 6.5, 3, 3)],
  ],
  "act-page-manager": [
    "act",
    "Page Manager",
    "Insert and delete pages in bulk",
    [r("b", 2.5, 2.5, 5, 5), r("b", 8.5, 2.5, 5, 5), r("b", 2.5, 8.5, 5, 5), r("af", 8.5, 8.5, 5, 5)],
  ],
  "act-tilt": [
    "act",
    "Tilt",
    "Use the tablet pen's tilt",
    [
      l("b", 8, 1.8, 8, 13, DASH),
      p("bf", "M11.4 2.4 13.6 4 7.5 12.4 5.3 10.8z"),
      p("af", "M5.3 10.8 7.5 12.4 4.2 13.6z"),
    ],
  ],
};

/* ------------------------------------------------------------------- emit */
const STYLE = `.b,.a{fill:none;stroke-linecap:round;stroke-linejoin:round;stroke-width:1}
.b{stroke:var(--icon-base,#5a646f)}
.a{stroke:var(--icon-accent,#3d7ad6)}
.bf{fill:var(--icon-base,#5a646f);stroke:none}
.af{fill:var(--icon-accent,#3d7ad6);stroke:none}`;

const svg = (name, els, label) =>
  `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16" role="img" aria-label="${label}" shape-rendering="geometricPrecision"><title>${label}</title><style>${STYLE}</style>${els.join(
    "",
  )}</svg>\n`;

mkdirSync(OUT, { recursive: true });
for (const f of readdirSync(OUT)) {
  if (f.endsWith(".svg") || f === "index.json") rmSync(join(OUT, f));
}

const index = [];
const symbols = [];
for (const [name, [category, label, hint, els]] of Object.entries(ICONS)) {
  writeFileSync(join(OUT, `${name}.svg`), svg(name, els, label));
  index.push({ name, category, label, hint });
  symbols.push(
    `<symbol id="ic-${name}" viewBox="0 0 16 16"><title>${label}</title>${els.join("")}</symbol>`,
  );
}

const spriteBody = `<style>${STYLE}</style>${symbols.join("\n")}`;
writeFileSync(
  join(OUT, "sprite.svg"),
  `<svg xmlns="http://www.w3.org/2000/svg" style="display:none">${spriteBody}</svg>\n`,
);
writeFileSync(join(OUT, "index.json"), JSON.stringify(index, null, 2) + "\n");

/* The mockup is a single standalone file openable from disk, and browsers block
 * cross-file <use href="sprite.svg#id"> over file://. So the sprite is inlined
 * into it here rather than linked. */
const MOCKUP = join(ROOT, "mockups", "shell.html");
try {
  const html = readFileSync(MOCKUP, "utf8");
  const re = /(<!-- sprite:start -->)[\s\S]*?(<!-- sprite:end -->)/;
  if (re.test(html)) {
    writeFileSync(
      MOCKUP,
      html.replace(
        re,
        `$1\n<svg xmlns="http://www.w3.org/2000/svg" style="display:none" aria-hidden="true">${spriteBody}</svg>\n$2`,
      ),
    );
    console.log("injected sprite into mockups/shell.html");
  }
} catch (e) {
  if (e.code !== "ENOENT") throw e;
}

const byCat = index.reduce((m, i) => ((m[i.category] = (m[i.category] || 0) + 1), m), {});
console.log(`wrote ${index.length} icons to assets/icons/`);
console.log(
  Object.entries(byCat)
    .map(([k, v]) => `  ${k}: ${v}`)
    .join("\n"),
);
