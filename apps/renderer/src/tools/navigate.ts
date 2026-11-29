/** Pan, Zoom and Rotate.
 *
 * Pan and Zoom only touch the viewport, never the document, so neither puts
 * anything on the undo stack. Rotate is the only tool with a movable pivot.
 */
import { cmd, selectionBounds } from "@jai/doc";
import type { Vec2 } from "@jai/geom";
import { angleOf, matChain, matRotate, matShear, matTranslate, rectFromPoints, snapTo } from "@jai/geom";
import type { Theme, Viewport } from "@jai/render";
import type { Ctx2D } from "@jai/render";
import { drawMarquee, drawRotationCentre, fitRect, handleAt, panBy, zoomStep } from "@jai/render";
import type { App } from "../app.js";
import type { Tool } from "./types.js";

export const makePanTool = (): Tool => {
  let from: { screen: Vec2; viewport: Viewport } | null = null;
  return {
    id: "pan",
    hint: () => "Drag to scroll the page. The middle mouse button pans with any tool.",
    cursor: () => (from === null ? "grab" : "grabbing"),
    onPointerDown: (ev) => {
      from = { screen: ev.screen, viewport: ev.viewport };
    },
    onPointerMove: (ev) => {
      if (from === null) return;
      ev.app.setViewport(
        panBy(from.viewport, ev.screen.x - from.screen.x, ev.screen.y - from.screen.y),
      );
    },
    onPointerUp: () => {
      from = null;
    },
    isDragging: () => from !== null,
    cancel: () => {
      from = null;
    },
  };
};

export const makeZoomTool = (): Tool => {
  let marquee: { from: Vec2; to: Vec2 } | null = null;
  return {
    id: "zoom",
    hint: (app) =>
      app.opt("zoom", "Direction", "Zoom In") === "Zoom In"
        ? "Click to zoom in, or drag a box to zoom to it. Hold Alt to zoom out."
        : "Click to zoom out. Hold Alt to zoom in.",
    cursor: () => "zoom-in",
    onPointerDown: (ev) => {
      marquee = { from: ev.doc, to: ev.doc };
    },
    onPointerMove: (ev) => {
      if (marquee === null) return;
      marquee = { ...marquee, to: ev.doc };
      ev.requestRender();
    },
    onPointerUp: (ev) => {
      if (marquee === null) return;
      const box = rectFromPoints(marquee.from, marquee.to);
      const dragged = box.w * ev.viewport.zoom > 8 && box.h * ev.viewport.zoom > 8;
      marquee = null;
      if (dragged) {
        ev.app.setViewport(fitRect(ev.viewport, box, 8));
        return;
      }
      const out = ev.app.opt("zoom", "Direction", "Zoom In") === "Zoom Out" ? ev.alt : !ev.alt;
      ev.app.setViewport(zoomStep(ev.viewport, out ? 1 : -1, ev.screen));
    },
    isDragging: () => marquee !== null,
    draw: (ctx: Ctx2D, _app: App, vp: Viewport, theme: Theme, dpr: number) => {
      if (marquee !== null) drawMarquee(ctx, rectFromPoints(marquee.from, marquee.to), vp, theme, dpr);
    },
    cancel: () => {
      marquee = null;
    },
  };
};

/** Rotate tool: rotate or shear about a pivot the user can move (spec §7.4). */
export const makeRotateTool = (): Tool => {
  type Mode =
    | { kind: "idle" }
    | { kind: "pivot" }
    | { kind: "turn"; centre: Vec2; startAngle: number; baseline: cmd.TransformBaseline }
    | { kind: "shear"; centre: Vec2; from: Vec2; baseline: cmd.TransformBaseline };
  let mode: Mode = { kind: "idle" };

  const centreOf = (app: App): Vec2 | null => {
    if (app.rotationCentre !== null) return app.rotationCentre;
    const b = selectionBounds(app.store.doc, app.store.selection);
    return b === null ? null : { x: b.x + b.w / 2, y: b.y + b.h / 2 };
  };

  return {
    id: "rotate",
    hint: (app, dragging) => {
      if (app.store.selection.length === 0) return "Select an object, then drag to rotate it.";
      if (dragging && mode.kind === "pivot") return "Drop the centre of rotation anywhere, even off the object.";
      if (dragging) return "Drag to rotate. Hold Shift to snap to the constraint angle.";
      return app.opt("rotate", "Mode", "Rotate") === "Shear"
        ? "Drag to shear the selection. Drag the crosshair to move the centre."
        : "Drag to rotate the selection. Drag the crosshair to move the centre of rotation.";
    },
    cursor: () => "crosshair",

    onPointerDown: (ev) => {
      const { app } = ev;
      if (app.store.selection.length === 0) return;
      const centre = centreOf(app);
      if (centre === null) return;

      // The crosshair itself is grabbable, which is how the pivot moves.
      const grabbed = handleAt([{ id: "centre", at: centre }], ev.doc, ev.viewport.zoom, 8);
      if (grabbed !== null) {
        mode = { kind: "pivot" };
        return;
      }

      const baseline = cmd.captureBaseline(app.store);
      if (app.opt("rotate", "Mode", "Rotate") === "Shear") {
        mode = { kind: "shear", centre, from: ev.doc, baseline };
      } else {
        mode = {
          kind: "turn",
          centre,
          startAngle: angleOf({ x: ev.doc.x - centre.x, y: ev.doc.y - centre.y }),
          baseline,
        };
      }
    },

    onPointerMove: (ev) => {
      const { app } = ev;
      if (mode.kind === "pivot") {
        app.setRotationCentre(ev.snap(ev.doc).at);
        return;
      }
      if (mode.kind === "turn") {
        let delta = angleOf({ x: ev.doc.x - mode.centre.x, y: ev.doc.y - mode.centre.y }) - mode.startAngle;
        if (ev.shift) delta = snapTo(delta, app.opt("rotate", "Constrain", 15));
        cmd.transformSelectionFrom(
          app.store,
          mode.baseline,
          matChain(
            matTranslate(-mode.centre.x, -mode.centre.y),
            matRotate(delta),
            matTranslate(mode.centre.x, mode.centre.y),
          ),
          "Rotate",
          "rotate-tool",
        );
        return;
      }
      if (mode.kind === "shear") {
        // Horizontal drag shears x along y; vertical drag shears y along x.
        const b = selectionBounds(app.store.doc, app.store.selection);
        const span = b === null || b.h === 0 ? 100 : b.h;
        const kx = Math.max(-89, Math.min(89, ((ev.doc.x - mode.from.x) / span) * 45));
        cmd.transformSelectionFrom(
          app.store,
          mode.baseline,
          matChain(
            matTranslate(-mode.centre.x, -mode.centre.y),
            matShear(kx, 0),
            matTranslate(mode.centre.x, mode.centre.y),
          ),
          "Shear",
          "rotate-tool",
        );
      }
    },

    onPointerUp: (ev) => {
      ev.app.store.endMerge();
      mode = { kind: "idle" };
      ev.requestRender();
    },

    isDragging: () => mode.kind !== "idle",

    draw: (ctx: Ctx2D, app: App, vp: Viewport, theme: Theme, dpr: number) => {
      const centre = centreOf(app);
      if (centre !== null && app.store.selection.length > 0) {
        drawRotationCentre(ctx, centre, vp, theme, dpr);
      }
    },

    cancel: (app) => {
      app.store.endMerge();
      mode = { kind: "idle" };
    },
  };
};
