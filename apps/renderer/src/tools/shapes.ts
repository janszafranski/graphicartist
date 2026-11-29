/** Rectangle, ellipse and straight line, as drag-to-draw tools.
 *
 * Creation and the drag that sizes the shape share one merge key, so drawing
 * an object is a single undo step rather than one per mouse move.
 */
import type { Stroke } from "@jai/doc";
import { DEFAULT_STROKE, cmd, newEllipse, newLine, newRect } from "@jai/doc";
import type { Vec2 } from "@jai/geom";
import { matTranslate, rectFromPoints, snapTo, toDeg, toRad } from "@jai/geom";
import type { App } from "../app.js";
import type { Tool, ToolEvent } from "./types.js";

const strokeOf = (app: App): Stroke => ({
  ...DEFAULT_STROKE,
  paint: app.line,
  width: app.lineWidth,
});

type Draw = { id: string; from: Vec2 } | null;

/** The shape tools all share this gesture: press, drag, release. */
const makeDragTool = (
  id: string,
  label: string,
  hints: { idle: string; dragging: string },
  begin: (app: App, at: Vec2) => string | null,
  size: (app: App, id: string, from: Vec2, to: Vec2, ev: ToolEvent) => void,
): Tool => {
  let drawing: Draw = null;

  return {
    id,
    hint: (_app, dragging) => (dragging ? hints.dragging : hints.idle),
    cursor: () => "crosshair",

    onPointerDown: (ev) => {
      const start = ev.snap(ev.doc).at;
      const newId = begin(ev.app, start);
      if (newId === null) {
        ev.app.flash("The active layer is locked");
        return;
      }
      drawing = { id: newId, from: start };
      ev.setDynamicGuides([]);
    },

    onPointerMove: (ev) => {
      if (drawing === null) return;
      const snapped = ev.snap(ev.doc, new Set([drawing.id]));
      size(ev.app, drawing.id, drawing.from, snapped.at, ev);
      ev.setDynamicGuides(snapped.lines);
    },

    onPointerUp: (ev) => {
      if (drawing === null) return;
      const made = drawing;
      drawing = null;
      ev.app.store.endMerge();
      ev.setDynamicGuides([]);
      // A click with no drag leaves a zero-size shape behind; drop it.
      if (isDegenerate(ev.app, made.id)) {
        ev.app.store.undo();
        return;
      }
      ev.app.flash(`${label} drawn`);
      // Drawing one shape returns to the Pointer only if the user asked for it;
      // DrawPlus keeps the tool active, which is what we do.
    },

    isDragging: () => drawing !== null,
    cancel: (app) => {
      if (drawing !== null) {
        app.store.undo();
        app.store.endMerge();
        drawing = null;
      }
    },
  };
};

const isDegenerate = (app: App, id: string): boolean => {
  const page = app.store.doc.pages[app.store.doc.activePage];
  if (page === undefined) return false;
  for (const layer of page.layers) {
    const node = layer.children.find((c) => c.id === id);
    if (node === undefined) continue;
    if (node.type === "rect" || node.type === "ellipse") return node.w < 0.5 || node.h < 0.5;
    if (node.type === "line") {
      return Math.hypot(node.x2 - node.x1, node.y2 - node.y1) < 0.5;
    }
  }
  return false;
};

/** Rect and ellipse size identically: the drag is the bounding box, unless
 * "Draw from centre" is on, in which case the press point is the centre. */
const boxFrom = (app: App, tool: string, from: Vec2, to: Vec2, ev: ToolEvent) => {
  const square = ev.shift;
  const fromCentre = ev.ctrl || app.opt(tool, "Draw from centre", false);
  let box = rectFromPoints(from, to);
  if (square) {
    const side = Math.max(box.w, box.h);
    box = {
      x: to.x < from.x ? from.x - side : from.x,
      y: to.y < from.y ? from.y - side : from.y,
      w: side,
      h: side,
    };
  }
  if (fromCentre) {
    const w = Math.abs(to.x - from.x) * 2;
    const h = square ? w : Math.abs(to.y - from.y) * 2;
    box = { x: from.x - w / 2, y: from.y - h / 2, w, h };
  }
  return box;
};

export const makeRectTool = (shapeId: string, rounded: boolean): Tool =>
  makeDragTool(
    shapeId,
    rounded ? "Rounded square" : "Square",
    {
      idle: "Drag to draw a rectangle. Hold Shift for a square, Ctrl to draw from the centre.",
      dragging: "Release to finish. Shift keeps it square.",
    },
    (app, at) =>
      cmd.createNode(
        app.store,
        "r",
        (id) => ({
          ...newRect({
            id,
            name: rounded ? "Rounded square" : "Rectangle",
            w: 0,
            h: 0,
            rx: rounded ? 8 : 0,
            fill: app.fill,
            stroke: strokeOf(app),
          }),
          transform: matTranslate(at.x, at.y),
        }),
        rounded ? "Draw rounded square" : "Draw rectangle",
        "draw-shape",
      ),
    (app, id, from, to, ev) => {
      const box = boxFrom(app, "smart-shapes", from, to, ev);
      cmd.setNodeExtents(app.store, id, box.w, box.h, matTranslate(box.x, box.y), "draw-shape");
    },
  );

export const makeEllipseTool = (): Tool =>
  makeDragTool(
    "ellipse",
    "Ellipse",
    {
      idle: "Drag to draw an ellipse. Hold Shift for a circle, Ctrl to draw from the centre.",
      dragging: "Release to finish. Shift keeps it circular.",
    },
    (app, at) =>
      cmd.createNode(
        app.store,
        "e",
        (id) => ({
          ...newEllipse({
            id,
            name: "Ellipse",
            w: 0,
            h: 0,
            fill: app.fill,
            stroke: strokeOf(app),
          }),
          transform: matTranslate(at.x, at.y),
        }),
        "Draw ellipse",
        "draw-shape",
      ),
    (app, id, from, to, ev) => {
      const box = boxFrom(app, "smart-shapes", from, to, ev);
      cmd.setNodeExtents(app.store, id, box.w, box.h, matTranslate(box.x, box.y), "draw-shape");
    },
  );

export const makeLineTool = (): Tool =>
  makeDragTool(
    "straight-line",
    "Line",
    {
      idle: "Drag to draw a straight line. Hold Shift to constrain the angle.",
      dragging: "Release to finish. Shift snaps to the constraint angle.",
    },
    (app, at) =>
      cmd.createNode(
        app.store,
        "l",
        (id) => ({
          ...newLine({ id, name: "Line", x1: 0, y1: 0, x2: 0, y2: 0, stroke: strokeOf(app) }),
          transform: matTranslate(at.x, at.y),
        }),
        "Draw line",
        "draw-shape",
      ),
    (app, id, from, to, ev) => {
      let dx = to.x - from.x;
      let dy = to.y - from.y;
      if (ev.shift) {
        // Snap the direction to the tool's constraint angle, keeping the length.
        const step = app.opt("straight-line", "Constrain angle", 15);
        const len = Math.hypot(dx, dy);
        const angle = toRad(snapTo(toDeg(Math.atan2(dy, dx)), step));
        dx = Math.cos(angle) * len;
        dy = Math.sin(angle) * len;
      }
      cmd.setLineEnds(app.store, id, dx, dy, "draw-shape");
    },
  );
