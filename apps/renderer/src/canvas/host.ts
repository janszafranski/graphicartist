/** The canvas area: rulers, the drawing surface, and the event plumbing that
 * turns pointer input into tool gestures (UI spec §12).
 *
 * The renderer owns no document state. Every frame redraws from
 * `app.store.doc` and `app.viewport`, which makes undo, panel edits and tool
 * drags all take the same path to the screen.
 */
import { boundsQuad, cmd, findNode, worldTransform } from "@jai/doc";
import type { Vec2 } from "@jai/geom";
import { clamp } from "@jai/geom";
import type { SnapResult, Theme } from "@jai/render";
import {
  clipToViewport,
  drawDynamicGuides,
  drawGrid,
  drawGuides,
  drawHandles,
  drawMemberOutline,
  drawPage,
  drawPasteboard,
  drawScene,
  drawSelectionFrame,
  frameHandles,
  pasteboardRect,
  panBy,
  resizeViewport,
  rulerTicks,
  screenToDoc,
  selectionFrame,
  snapPoint,
  viewMatrix,
  visibleRect,
  zoomAt,
} from "@jai/render";
import type { App } from "../app.js";
import { buildToolRegistry, toolOrFallback } from "../tools/registry.js";
import type { Tool, ToolEvent } from "../tools/types.js";
import { h, on } from "../ui/dom.js";
import { spec } from "../spec.js";

export interface CanvasHost {
  readonly el: HTMLElement;
  /** Schedule a redraw; several calls in one frame coalesce. */
  requestRender(): void;
  /** Re-measure after a layout change. */
  resize(): void;
  readonly activeTool: () => Tool;
  onCursorMove(fn: (at: Vec2 | null) => void): void;
}

const toolLabels = (): Map<string, string> => {
  const out = new Map<string, string>();
  for (const t of spec.drawingToolbar) {
    if (t.kind !== "tool" || t.id === undefined) continue;
    out.set(t.id, t.label ?? t.id);
    for (const m of t.members ?? []) out.set(m.id, m.label);
  }
  return out;
};

export const makeCanvasHost = (app: App): CanvasHost => {
  const tools = buildToolRegistry(toolLabels());

  const canvas = h("canvas", { class: "canvas-surface" });
  const hRuler = h("canvas", { class: "ruler h" });
  const vRuler = h("canvas", { class: "ruler v" });
  const corner = h("div", { class: "rulercorner", title: "Double-click to reset the origin" });
  const surface = h("div", { class: "canvas" }, canvas);
  const el = h("div", { class: "canvaswrap" }, corner, hRuler, vRuler, surface);

  let dynamicGuides: SnapResult["lines"] = [];
  let theme: Theme = app.readTheme();
  let cursorAt: Vec2 | null = null;
  let cursorListener: (at: Vec2 | null) => void = () => undefined;
  let frameQueued = false;

  /** Middle-button and space-bar panning work with every tool. */
  let spacePan: { screen: Vec2; originX: number; originY: number } | null = null;
  let spaceHeld = false;

  const ctxOf = (c: HTMLCanvasElement): CanvasRenderingContext2D | null =>
    c.getContext("2d", { alpha: false });

  const dpr = (): number => Math.max(1, window.devicePixelRatio || 1);

  const resizeCanvas = (c: HTMLCanvasElement, w: number, hgt: number): void => {
    const ratio = dpr();
    const pw = Math.max(1, Math.round(w * ratio));
    const ph = Math.max(1, Math.round(hgt * ratio));
    if (c.width !== pw || c.height !== ph) {
      c.width = pw;
      c.height = ph;
    }
  };

  const resize = (): void => {
    const box = surface.getBoundingClientRect();
    resizeCanvas(canvas, box.width, box.height);
    const hBox = hRuler.getBoundingClientRect();
    const vBox = vRuler.getBoundingClientRect();
    resizeCanvas(hRuler, hBox.width, hBox.height);
    resizeCanvas(vRuler, vBox.width, vBox.height);
    app.setViewport(resizeViewport(app.viewport, box.width, box.height));
    // Until the user picks a zoom, the page follows the window — otherwise a
    // desktop that maximises the window after launch leaves it half shown.
    if (app.followsWindowSize && box.width > 0 && box.height > 0) app.fitPage();
    requestRender();
  };

  const requestRender = (): void => {
    if (frameQueued) return;
    frameQueued = true;
    requestAnimationFrame(() => {
      frameQueued = false;
      draw();
    });
  };

  /* ------------------------------------------------------------- drawing -- */

  const draw = (): void => {
    const ctx = ctxOf(canvas);
    if (ctx === null) return;
    const vp = app.viewport;
    const doc = app.store.doc;
    const page = doc.pages[doc.activePage];
    const ratio = dpr();

    ctx.save();
    clipToViewport(ctx, vp, ratio);
    drawPasteboard(ctx, vp, theme, ratio);
    if (page !== undefined) {
      drawPage(ctx, page, vp, theme, ratio, { margins: app.prefs.margins });
      drawGrid(ctx, doc, vp, theme, ratio);
      // Artwork is clipped to the pasteboard, not the page: objects may be
      // parked outside the page and must still be visible (spec §12.2).
      const m = viewMatrix(vp);
      ctx.setTransform(ratio, 0, 0, ratio, 0, 0);
      drawScene(ctx, doc, {
        base: { a: m.a, b: m.b, c: m.c, d: m.d, e: m.e, f: m.f },
        page: doc.activePage,
      });
      drawGuides(ctx, doc, vp, theme, ratio);
    }

    drawSelection(ctx, ratio);
    drawDynamicGuides(ctx, dynamicGuides, vp, theme, ratio);
    activeTool().draw?.(ctx, app, vp, theme, ratio);
    ctx.restore();

    drawRulers();
  };

  const drawSelection = (ctx: CanvasRenderingContext2D, ratio: number): void => {
    const ids = app.store.selection;
    if (ids.length === 0) return;
    const frame = selectionFrame(app.store.doc, ids, (id) => findNode(app.store.doc, id));
    if (frame === null) return;

    if (frame.aggregate) {
      for (const id of ids) {
        const node = findNode(app.store.doc, id);
        if (node === null) continue;
        drawMemberOutline(
          ctx,
          boundsQuad(node, worldTransform(app.store.doc, id)),
          app.viewport,
          theme,
          ratio,
        );
      }
    }
    drawSelectionFrame(ctx, frame, app.viewport, theme, ratio);
    // The rotation grip belongs to the Pointer; the Rotate tool draws its own
    // pivot crosshair instead.
    drawHandles(ctx, frameHandles(frame, app.viewport.zoom), app.viewport, theme, ratio, {
      rotate: app.activeTool === "pointer",
    });
  };


  /* -------------------------------------------------------------- rulers -- */

  const drawRulers = (): void => {
    if (!app.prefs.rulers) return;
    const vp = app.viewport;
    const unit = app.store.doc.units;
    const ratio = dpr();

    const hCtx = ctxOf(hRuler);
    if (hCtx !== null) {
      const w = hRuler.width / ratio;
      const hgt = hRuler.height / ratio;
      hCtx.setTransform(ratio, 0, 0, ratio, 0, 0);
      hCtx.fillStyle = theme.surfaceSunken;
      hCtx.fillRect(0, 0, w, hgt);
      hCtx.font = "500 9px Inter, system-ui, sans-serif";
      hCtx.textBaseline = "alphabetic";
      hCtx.fillStyle = theme.textFaint;
      hCtx.strokeStyle = theme.textFaint;
      hCtx.lineWidth = 1;
      for (const tick of rulerTicks(unit, vp, vp.originX, vp.originX + w / vp.zoom, app.originX)) {
        const x = Math.round((tick.at - vp.originX) * vp.zoom) + 0.5;
        const len = tick.kind === "major" ? 8 : tick.kind === "minor" ? 5 : 3;
        hCtx.beginPath();
        hCtx.moveTo(x, hgt - len);
        hCtx.lineTo(x, hgt);
        hCtx.stroke();
        if (tick.label !== undefined) hCtx.fillText(tick.label, x + 2, hgt - 10);
      }
      if (cursorAt !== null) {
        hCtx.strokeStyle = theme.accent;
        const x = Math.round((cursorAt.x - vp.originX) * vp.zoom) + 0.5;
        hCtx.beginPath();
        hCtx.moveTo(x, 0);
        hCtx.lineTo(x, hgt);
        hCtx.stroke();
      }
    }

    const vCtx = ctxOf(vRuler);
    if (vCtx !== null) {
      const w = vRuler.width / ratio;
      const hgt = vRuler.height / ratio;
      vCtx.setTransform(ratio, 0, 0, ratio, 0, 0);
      vCtx.fillStyle = theme.surfaceSunken;
      vCtx.fillRect(0, 0, w, hgt);
      vCtx.font = "500 9px Inter, system-ui, sans-serif";
      vCtx.fillStyle = theme.textFaint;
      vCtx.strokeStyle = theme.textFaint;
      vCtx.lineWidth = 1;
      for (const tick of rulerTicks(unit, vp, vp.originY, vp.originY + hgt / vp.zoom, app.originY)) {
        const y = Math.round((tick.at - vp.originY) * vp.zoom) + 0.5;
        const len = tick.kind === "major" ? 8 : tick.kind === "minor" ? 5 : 3;
        vCtx.beginPath();
        vCtx.moveTo(w - len, y);
        vCtx.lineTo(w, y);
        vCtx.stroke();
        if (tick.label !== undefined) {
          vCtx.save();
          vCtx.translate(w - 10, y - 2);
          vCtx.rotate(-Math.PI / 2);
          vCtx.fillText(tick.label, 0, 0);
          vCtx.restore();
        }
      }
      if (cursorAt !== null) {
        vCtx.strokeStyle = theme.accent;
        const y = Math.round((cursorAt.y - vp.originY) * vp.zoom) + 0.5;
        vCtx.beginPath();
        vCtx.moveTo(0, y);
        vCtx.lineTo(w, y);
        vCtx.stroke();
      }
    }
  };

  /* --------------------------------------------------------------- input -- */

  const activeTool = (): Tool => toolOrFallback(tools, app);

  const screenOf = (ev: PointerEvent | WheelEvent): Vec2 => {
    const box = canvas.getBoundingClientRect();
    return { x: ev.clientX - box.left, y: ev.clientY - box.top };
  };

  const makeToolEvent = (ev: PointerEvent): ToolEvent => {
    const screen = screenOf(ev);
    const docPoint = screenToDoc(app.viewport, screen);
    return {
      app,
      doc: docPoint,
      screen,
      shift: ev.shiftKey,
      alt: ev.altKey,
      ctrl: ev.ctrlKey || ev.metaKey,
      button: ev.button,
      viewport: app.viewport,
      snap: (p, exclude) =>
        snapPoint(p, {
          doc: app.store.doc,
          zoom: app.viewport.zoom,
          suspended: ev.altKey,
          ...(exclude === undefined ? {} : { exclude }),
        }),
      requestRender,
      setDynamicGuides: (lines) => {
        dynamicGuides = lines;
        requestRender();
      },
    };
  };

  on(canvas, "pointerdown", (ev) => {
    canvas.focus();
    // Middle button, or space held: pan with any tool.
    if (ev.button === 1 || spaceHeld) {
      canvas.setPointerCapture(ev.pointerId);
      spacePan = {
        screen: screenOf(ev),
        originX: app.viewport.originX,
        originY: app.viewport.originY,
      };
      ev.preventDefault();
      return;
    }
    if (ev.button !== 0) return;
    canvas.setPointerCapture(ev.pointerId);
    activeTool().onPointerDown?.(makeToolEvent(ev));
    requestRender();
  });

  on(canvas, "pointermove", (ev) => {
    const screen = screenOf(ev);
    cursorAt = screenToDoc(app.viewport, screen);
    cursorListener(cursorAt);

    if (spacePan !== null) {
      app.setViewport(
        panBy(
          { ...app.viewport, originX: spacePan.originX, originY: spacePan.originY },
          screen.x - spacePan.screen.x,
          screen.y - spacePan.screen.y,
        ),
      );
      return;
    }

    const tool = activeTool();
    const toolEvent = makeToolEvent(ev);
    tool.onPointerMove?.(toolEvent);
    canvas.style.cursor = spaceHeld ? "grab" : (tool.cursor?.(toolEvent) ?? "default");
    requestRender();
  });

  on(canvas, "pointerup", (ev) => {
    if (spacePan !== null) {
      spacePan = null;
      return;
    }
    activeTool().onPointerUp?.(makeToolEvent(ev));
    requestRender();
  });

  on(canvas, "pointerleave", () => {
    cursorAt = null;
    cursorListener(null);
    requestRender();
  });

  on(canvas, "dblclick", (ev) => {
    const screen = { x: ev.offsetX, y: ev.offsetY };
    const tool = activeTool();
    tool.onDoubleClick?.({
      app,
      doc: screenToDoc(app.viewport, screen),
      screen,
      shift: ev.shiftKey,
      alt: ev.altKey,
      ctrl: ev.ctrlKey,
      button: 0,
      viewport: app.viewport,
      snap: (p) => snapPoint(p, { doc: app.store.doc, zoom: app.viewport.zoom, suspended: false }),
      requestRender,
      setDynamicGuides: () => undefined,
    });
    requestRender();
  });

  on(canvas, "wheel", (ev) => {
    ev.preventDefault();
    const screen = screenOf(ev);
    const mode = app.opt("pan", "Wheel", "Vertical");
    // Ctrl always zooms, whatever the preference — the universal convention.
    if (ev.ctrlKey || mode === "Zoom") {
      const factor = Math.pow(0.999, ev.deltaY);
      app.setViewport(zoomAt(app.viewport, app.viewport.zoom * factor, screen));
      return;
    }
    const horizontal = mode === "Horizontal" || ev.shiftKey;
    app.setViewport(
      panBy(app.viewport, horizontal ? -ev.deltaY : -ev.deltaX, horizontal ? 0 : -ev.deltaY),
    );
  });

  /* ------------------------------------------------- guides from a ruler -- */

  const dragGuideFrom = (axis: "x" | "y", startEvent: PointerEvent): void => {
    const ruler = axis === "x" ? hRuler : vRuler;
    ruler.setPointerCapture(startEvent.pointerId);
    const box = canvas.getBoundingClientRect();
    const posOf = (e: PointerEvent): number =>
      axis === "x"
        ? screenToDoc(app.viewport, { x: e.clientX - box.left, y: 0 }).x
        : screenToDoc(app.viewport, { x: 0, y: e.clientY - box.top }).y;

    let created: string | null = null;
    const move = (e: PointerEvent): void => {
      const at = snapPoint(
        axis === "x" ? { x: posOf(e), y: 0 } : { x: 0, y: posOf(e) },
        { doc: app.store.doc, zoom: app.viewport.zoom, suspended: e.altKey },
      ).at;
      const value = axis === "x" ? at.x : at.y;
      if (created === null) {
        const before = new Set((app.store.doc.pages[app.store.doc.activePage]?.guides ?? []).map((g) => g.id));
        cmd.addGuide(app.store, axis, value);
        const after = app.store.doc.pages[app.store.doc.activePage]?.guides ?? [];
        created = after.find((g) => !before.has(g.id))?.id ?? null;
      } else {
        cmd.moveGuide(app.store, created, value);
      }
      requestRender();
    };
    const offMove = on(ruler, "pointermove", move);
    const offUp = on(ruler, "pointerup", () => {
      offMove();
      offUp();
      app.store.endMerge();
    });
    move(startEvent);
  };

  on(hRuler, "pointerdown", (ev) => dragGuideFrom("x", ev));
  on(vRuler, "pointerdown", (ev) => dragGuideFrom("y", ev));

  on(hRuler, "contextmenu", (ev) => ev.preventDefault());

  // The corner box resets the ruler origin.
  on(corner, "dblclick", () => {
    app.originX = 0;
    app.originY = 0;
    requestRender();
  });

  /* -------------------------------------------------------------- keys ---- */

  on(window, "keydown", (ev) => {
    if (ev.key === " " && !spaceHeld) {
      const target = ev.target;
      if (target instanceof HTMLInputElement) return;
      spaceHeld = true;
      canvas.style.cursor = "grab";
      ev.preventDefault();
    }
  });
  on(window, "keyup", (ev) => {
    if (ev.key === " ") {
      spaceHeld = false;
      canvas.style.cursor = "default";
    }
  });

  /* -------------------------------------------------------------- wiring - */

  const ro = new ResizeObserver(() => resize());
  ro.observe(surface);
  ro.observe(el);

  app.on((kind) => {
    if (kind === "theme") theme = app.readTheme();
    if (kind === "layout") resize();
    requestRender();
  });
  app.store.subscribe(() => requestRender());

  // Keep at least part of the pasteboard on screen, so a stray pan cannot
  // leave the user staring at nothing.
  //
  // The rule is "the viewport must still overlap the pasteboard", not "the
  // origin must lie in a fixed range". Those differ the moment the viewport
  // is wider than the pasteboard: a fixed range then pulls a correctly
  // centred page off centre, which is exactly what Fit Page had to fight.
  const clampPan = (): void => {
    const page = app.store.doc.pages[app.store.doc.activePage];
    if (page === undefined) return;
    const board = pasteboardRect(page);
    const vp = app.viewport;
    const view = visibleRect(vp);
    const next = {
      ...vp,
      originX: clamp(vp.originX, board.x - view.w + 1, board.x + board.w - 1),
      originY: clamp(vp.originY, board.y - view.h + 1, board.y + board.h - 1),
    };
    if (next.originX !== vp.originX || next.originY !== vp.originY) app.setViewport(next);
  };
  app.on((kind) => {
    if (kind === "viewport") clampPan();
  });

  return {
    el,
    requestRender,
    resize,
    activeTool,
    onCursorMove: (fn) => {
      cursorListener = fn;
    },
  };
};
