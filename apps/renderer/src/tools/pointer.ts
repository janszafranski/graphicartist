/** Pointer tool: select, marquee, move, scale with handles.
 *
 * Every gesture recomputes from the transforms captured at pointer-down, so
 * the result is a pure function of where the pointer is now (see
 * `cmd.transformSelectionFrom`), and the whole drag is one undo step.
 */
import { cmd, findNode, selectionBounds } from "@jai/doc";
import type { Rect, Vec2 } from "@jai/geom";
import {
  angleOf,
  matChain,
  matInvert,
  matApply,
  matRotate,
  matScale,
  matTranslate,
  rectFromPoints,
  snapTo,
} from "@jai/geom";
import type { SelectionFrame, Theme, Viewport } from "@jai/render";
import {
  OPPOSITE,
  drawMarquee,
  frameHandles,
  handleAt,
  handleCursor,
  handleLocalPoint,
  hitTest,
  hitTestStack,
  nodesInRect,
  selectionFrame,
} from "@jai/render";
import type { Ctx2D } from "@jai/render";
import type { App } from "../app.js";
import type { Tool, ToolEvent } from "./types.js";

type Mode =
  | { kind: "idle" }
  | { kind: "marquee"; from: Vec2; to: Vec2 }
  | {
      kind: "move";
      from: Vec2;
      baseline: cmd.TransformBaseline;
      startBounds: Rect;
    }
  | {
      kind: "scale";
      handle: string;
      from: Vec2;
      frame: SelectionFrame;
      baseline: cmd.TransformBaseline;
      /** Fixed point of the scale, in frame-local coordinates. */
      anchor: Vec2;
      /** Pointer at gesture start, in frame-local coordinates. */
      startLocal: Vec2;
    }
  | {
      kind: "rotate";
      centre: Vec2;
      startAngle: number;
      baseline: cmd.TransformBaseline;
    };

export const makePointerTool = (): Tool => {
  let mode: Mode = { kind: "idle" };
  /** Repeated clicks at the same spot walk down the overlapping stack. */
  let lastClickAt: Vec2 | null = null;
  let stackIndex = 0;

  const frameOf = (app: App): SelectionFrame | null =>
    selectionFrame(app.store.doc, app.store.selection, (id) => findNode(app.store.doc, id));

  const hitOpts = (app: App) => ({
    tolerance: app.prefs.pickTolerance,
    zoom: app.viewport.zoom,
    selectUnfilledInterior: app.prefs.selectUnfilledInterior,
  });

  return {
    id: "pointer",

    hint: (app, dragging) => {
      if (dragging) {
        if (mode.kind === "move") return "Drag to move. Hold Shift to constrain to one axis, Alt to ignore snapping.";
        if (mode.kind === "scale") return "Drag to resize. Hold Shift to keep the proportions.";
        if (mode.kind === "rotate") return "Drag to rotate. Hold Shift to snap to the constraint angle.";
        return "Drag to select everything inside the marquee.";
      }
      return app.store.selection.length === 0
        ? "Click an object to select it, or drag a marquee. Shift-click adds to the selection."
        : "Drag to move, the handles to resize, the top grip to rotate. Del removes the selection.";
    },

    cursor: (ev) => {
      if (mode.kind === "move") return "move";
      const frame = frameOf(ev.app);
      if (frame !== null) {
        const handles = frameHandles(frame, ev.viewport.zoom);
        const h = handleAt(handles, ev.doc, ev.viewport.zoom);
        if (h !== null) return handleCursor(h.id, angleOfFrame(frame));
      }
      return hitTest(ev.app.store.doc, ev.doc, hitOpts(ev.app)) !== null ? "move" : "default";
    },

    onPointerDown: (ev) => {
      const { app } = ev;
      const frame = frameOf(app);

      // 1. A handle on the current selection wins over anything underneath.
      if (frame !== null) {
        const handles = frameHandles(frame, ev.viewport.zoom);
        const grabbed = handleAt(handles, ev.doc, ev.viewport.zoom);
        if (grabbed !== null) {
          const baseline = cmd.captureBaseline(app.store);
          if (grabbed.id === "rotate") {
            const centre = app.rotationCentre ?? {
              x: frame.bounds.x + frame.bounds.w / 2,
              y: frame.bounds.y + frame.bounds.h / 2,
            };
            mode = {
              kind: "rotate",
              centre,
              startAngle: angleOf({ x: ev.doc.x - centre.x, y: ev.doc.y - centre.y }),
              baseline,
            };
          } else {
            const inv = matInvert(frame.world);
            if (inv === null) return;
            mode = {
              kind: "scale",
              handle: grabbed.id,
              from: ev.doc,
              frame,
              baseline,
              anchor: handleLocalPoint(frame, OPPOSITE[grabbed.id] ?? "nw"),
              startLocal: matApply(inv, ev.doc),
            };
          }
          return;
        }
      }

      // 2. An object under the pointer.
      const sameSpot =
        lastClickAt !== null && Math.hypot(ev.doc.x - lastClickAt.x, ev.doc.y - lastClickAt.y) < 2;
      const stack = hitTestStack(app.store.doc, ev.doc, hitOpts(app));
      if (stack.length > 0) {
        stackIndex = sameSpot && ev.alt ? (stackIndex + 1) % stack.length : 0;
        lastClickAt = ev.doc;
        const id = stack[stackIndex] as string;
        if (ev.shift) {
          const next = app.store.selection.includes(id)
            ? app.store.selection.filter((s) => s !== id)
            : [...app.store.selection, id];
          app.store.select(next);
        } else if (!app.store.selection.includes(id)) {
          app.store.select([id]);
        }
        const bounds = selectionBounds(app.store.doc, app.store.selection);
        if (bounds === null) return;
        mode = {
          kind: "move",
          from: ev.doc,
          baseline: cmd.captureBaseline(app.store),
          startBounds: bounds,
        };
        return;
      }

      // 3. Empty canvas: start a marquee.
      if (!ev.shift) app.store.select([]);
      lastClickAt = null;
      mode = { kind: "marquee", from: ev.doc, to: ev.doc };
    },

    onPointerMove: (ev) => {
      const { app } = ev;
      switch (mode.kind) {
        case "idle":
          return;

        case "marquee":
          mode = { ...mode, to: ev.doc };
          ev.requestRender();
          return;

        case "move": {
          let dx = ev.doc.x - mode.from.x;
          let dy = ev.doc.y - mode.from.y;
          // Shift constrains to the dominant axis.
          if (ev.shift) {
            if (Math.abs(dx) >= Math.abs(dy)) dy = 0;
            else dx = 0;
          }
          // Snap the moving bounding box rather than the pointer, so edges and
          // centres line up with the grid, guides and other objects.
          const moved: Rect = {
            x: mode.startBounds.x + dx,
            y: mode.startBounds.y + dy,
            w: mode.startBounds.w,
            h: mode.startBounds.h,
          };
          const exclude = new Set(app.store.selection);
          const snapped = snapRect(ev, moved, exclude);
          cmd.transformSelectionFrom(
            app.store,
            mode.baseline,
            matTranslate(dx + snapped.dx, dy + snapped.dy),
            "Move",
            "pointer-move",
          );
          ev.setDynamicGuides(snapped.lines);
          return;
        }

        case "scale": {
          const inv = matInvert(mode.frame.world);
          if (inv === null) return;
          const now = matApply(inv, ev.doc);
          const spanX = mode.startLocal.x - mode.anchor.x;
          const spanY = mode.startLocal.y - mode.anchor.y;
          // Edge handles only scale one axis.
          const horizontal = /e|w/.test(mode.handle);
          const vertical = /n|s/.test(mode.handle);
          let sx = horizontal && spanX !== 0 ? (now.x - mode.anchor.x) / spanX : 1;
          let sy = vertical && spanY !== 0 ? (now.y - mode.anchor.y) / spanY : 1;
          // Shift keeps the proportions — the corner handles' usual lock.
          if (ev.shift && horizontal && vertical) {
            const s = Math.abs(sx) > Math.abs(sy) ? sx : sy;
            sx = s;
            sy = s;
          }
          const world = matChain(
            inv,
            matTranslate(-mode.anchor.x, -mode.anchor.y),
            matScale(sx, sy),
            matTranslate(mode.anchor.x, mode.anchor.y),
            mode.frame.world,
          );
          cmd.transformSelectionFrom(app.store, mode.baseline, world, "Resize", "pointer-scale");
          return;
        }

        case "rotate": {
          const now = angleOf({ x: ev.doc.x - mode.centre.x, y: ev.doc.y - mode.centre.y });
          let delta = now - mode.startAngle;
          if (ev.shift) {
            const step = app.opt("rotate", "Constrain", 15);
            delta = snapTo(delta, step);
          }
          cmd.transformSelectionFrom(
            app.store,
            mode.baseline,
            matChain(
              matTranslate(-mode.centre.x, -mode.centre.y),
              matRotate(delta),
              matTranslate(mode.centre.x, mode.centre.y),
            ),
            "Rotate",
            "pointer-rotate",
          );
          return;
        }
      }
    },

    onPointerUp: (ev) => {
      const { app } = ev;
      if (mode.kind === "marquee") {
        const r = rectFromPoints(mode.from, mode.to);
        // A click, not a drag: nothing to catch.
        if (r.w > 1 || r.h > 1) {
          const caught = nodesInRect(
            app.store.doc,
            r,
            app.prefs.marqueeTouch ? "touch" : "enclose",
          );
          app.store.select(ev.shift ? [...new Set([...app.store.selection, ...caught])] : caught);
        }
      }
      app.store.endMerge();
      ev.setDynamicGuides([]);
      mode = { kind: "idle" };
      ev.requestRender();
    },

    onDoubleClick: (ev) => {
      // Double-clicking a group enters it by selecting the child underneath.
      const id = hitTest(ev.app.store.doc, ev.doc, hitOpts(ev.app));
      if (id === null) return;
      const node = findNode(ev.app.store.doc, id);
      if (node === null || node.type !== "group") return;
      for (const child of [...node.children].reverse()) {
        ev.app.store.select([child.id]);
        break;
      }
    },

    onKeyDown: (key, { app, shift }) => {
      const nudge = shift ? 10 : 1;
      const by: Record<string, [number, number]> = {
        ArrowLeft: [-nudge, 0],
        ArrowRight: [nudge, 0],
        ArrowUp: [0, -nudge],
        ArrowDown: [0, nudge],
      };
      const delta = by[key];
      if (delta !== undefined && app.store.selection.length > 0) {
        cmd.transformSelection(app.store, matTranslate(delta[0], delta[1]), "Nudge");
        app.store.endMerge();
        return true;
      }
      return false;
    },

    isDragging: () => mode.kind !== "idle",

    draw: (ctx: Ctx2D, _app: App, vp: Viewport, theme: Theme, dpr: number) => {
      if (mode.kind === "marquee") {
        drawMarquee(ctx, rectFromPoints(mode.from, mode.to), vp, theme, dpr);
      }
    },

    cancel: (app) => {
      app.store.endMerge();
      mode = { kind: "idle" };
    },
  };
};

const angleOfFrame = (frame: SelectionFrame): number => {
  const [tl, tr] = frame.quad;
  return angleOf({ x: tr.x - tl.x, y: tr.y - tl.y });
};

/** Snap a moving rect, returning the extra delta and the guides to show. */
const snapRect = (
  ev: ToolEvent,
  moving: Rect,
  exclude: ReadonlySet<string>,
): { dx: number; dy: number; lines: ReturnType<ToolEvent["snap"]>["lines"] } => {
  // Snap each edge and the centre by probing the three positions per axis.
  const probes: Vec2[] = [
    { x: moving.x, y: moving.y },
    { x: moving.x + moving.w / 2, y: moving.y + moving.h / 2 },
    { x: moving.x + moving.w, y: moving.y + moving.h },
  ];
  let best: { dx: number; dy: number; lines: ReturnType<ToolEvent["snap"]>["lines"] } = {
    dx: 0,
    dy: 0,
    lines: [],
  };
  let bestScore = Infinity;
  for (const p of probes) {
    const r = ev.snap(p, exclude);
    const dx = r.at.x - p.x;
    const dy = r.at.y - p.y;
    const score = Math.abs(dx) + Math.abs(dy);
    if (score > 0 && score < bestScore) {
      bestScore = score;
      best = { dx, dy, lines: r.lines };
    }
  }
  return best;
};
