import type { Rect, Vec2 } from "@jai/geom";
import type { Theme } from "./furniture.js";
import type { Handle, SelectionFrame } from "./handles.js";
import type { Ctx2D } from "./paint.js";
import type { Viewport } from "./viewport.js";

/** Sizes from UI spec §12.4, in screen pixels. */
export const HANDLE_SIZE = 7;
export const ROTATE_SIZE = 9;
export const CENTRE_SIZE = 9;

const toScreen = (vp: Viewport, p: Vec2): Vec2 => ({
  x: (p.x - vp.originX) * vp.zoom,
  y: (p.y - vp.originY) * vp.zoom,
});

/** All overlay drawing happens in screen space: handles are a fixed pixel size
 * whatever the zoom, and a 1px line stays 1px. */
const inScreenSpace = (ctx: Ctx2D, dpr: number, draw: () => void): void => {
  ctx.save();
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.setLineDash([]);
  draw();
  ctx.restore();
};

export const drawSelectionFrame = (
  ctx: Ctx2D,
  frame: SelectionFrame,
  vp: Viewport,
  theme: Theme,
  dpr: number,
): void => {
  inScreenSpace(ctx, dpr, () => {
    const pts = frame.quad.map((p) => toScreen(vp, p));
    ctx.strokeStyle = theme.selection;
    ctx.lineWidth = 1;
    ctx.beginPath();
    pts.forEach((p, i) => {
      const x = Math.round(p.x) + 0.5;
      const y = Math.round(p.y) + 0.5;
      if (i === 0) ctx.moveTo(x, y);
      else ctx.lineTo(x, y);
    });
    ctx.closePath();
    ctx.stroke();
  });
};

/** A thin dashed outline, drawn for each member of a multiple selection so it
 * is clear what the union box contains. */
export const drawMemberOutline = (
  ctx: Ctx2D,
  quad: readonly Vec2[],
  vp: Viewport,
  theme: Theme,
  dpr: number,
): void => {
  inScreenSpace(ctx, dpr, () => {
    ctx.strokeStyle = theme.selection;
    ctx.globalAlpha = 0.5;
    ctx.lineWidth = 1;
    ctx.setLineDash([3, 3]);
    ctx.beginPath();
    quad.forEach((p, i) => {
      const s = toScreen(vp, p);
      if (i === 0) ctx.moveTo(s.x, s.y);
      else ctx.lineTo(s.x, s.y);
    });
    ctx.closePath();
    ctx.stroke();
  });
};

export const drawHandles = (
  ctx: Ctx2D,
  handles: readonly Handle[],
  vp: Viewport,
  theme: Theme,
  dpr: number,
  opts: { rotate: boolean },
): void => {
  inScreenSpace(ctx, dpr, () => {
    ctx.lineWidth = 1;
    for (const h of handles) {
      if (h.id === "rotate" && !opts.rotate) continue;
      const s = toScreen(vp, h.at);
      ctx.fillStyle = theme.handleFill;
      ctx.strokeStyle = theme.handleStroke;
      if (h.id === "rotate") {
        // A line back to the frame, then the grip circle.
        ctx.beginPath();
        ctx.arc(Math.round(s.x), Math.round(s.y), ROTATE_SIZE / 2, 0, Math.PI * 2);
        ctx.fill();
        ctx.stroke();
      } else {
        const x = Math.round(s.x - HANDLE_SIZE / 2) + 0.5;
        const y = Math.round(s.y - HANDLE_SIZE / 2) + 0.5;
        ctx.fillRect(x, y, HANDLE_SIZE, HANDLE_SIZE);
        ctx.strokeRect(x, y, HANDLE_SIZE, HANDLE_SIZE);
      }
    }
  });
};

/** The movable centre of rotation: a 9px crosshair (UI spec §12.4). */
export const drawRotationCentre = (
  ctx: Ctx2D,
  at: Vec2,
  vp: Viewport,
  theme: Theme,
  dpr: number,
): void => {
  inScreenSpace(ctx, dpr, () => {
    const s = toScreen(vp, at);
    const x = Math.round(s.x) + 0.5;
    const y = Math.round(s.y) + 0.5;
    const r = CENTRE_SIZE / 2;
    ctx.strokeStyle = theme.handleStroke;
    ctx.fillStyle = theme.handleFill;
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.arc(x, y, r, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(x - r - 2, y);
    ctx.lineTo(x + r + 2, y);
    ctx.moveTo(x, y - r - 2);
    ctx.lineTo(x, y + r + 2);
    ctx.stroke();
  });
};

/** The marquee a Pointer drag draws. */
export const drawMarquee = (
  ctx: Ctx2D,
  rectDoc: Rect,
  vp: Viewport,
  theme: Theme,
  dpr: number,
): void => {
  inScreenSpace(ctx, dpr, () => {
    const a = toScreen(vp, { x: rectDoc.x, y: rectDoc.y });
    const w = rectDoc.w * vp.zoom;
    const h = rectDoc.h * vp.zoom;
    ctx.strokeStyle = theme.selection;
    ctx.fillStyle = theme.selection;
    ctx.globalAlpha = 0.08;
    ctx.fillRect(a.x, a.y, w, h);
    ctx.globalAlpha = 1;
    ctx.lineWidth = 1;
    ctx.setLineDash([4, 3]);
    ctx.strokeRect(Math.round(a.x) + 0.5, Math.round(a.y) + 0.5, Math.round(w), Math.round(h));
  });
};

/** Dynamic guides: the alignment hints shown only while dragging. */
export const drawDynamicGuides = (
  ctx: Ctx2D,
  lines: readonly { readonly axis: "x" | "y"; readonly at: number }[],
  vp: Viewport,
  theme: Theme,
  dpr: number,
): void => {
  if (lines.length === 0) return;
  inScreenSpace(ctx, dpr, () => {
    ctx.strokeStyle = theme.guideDynamic;
    ctx.lineWidth = 1;
    ctx.setLineDash([5, 4]);
    for (const l of lines) {
      ctx.beginPath();
      if (l.axis === "x") {
        const sx = Math.round((l.at - vp.originX) * vp.zoom) + 0.5;
        ctx.moveTo(sx, 0);
        ctx.lineTo(sx, vp.height);
      } else {
        const sy = Math.round((l.at - vp.originY) * vp.zoom) + 0.5;
        ctx.moveTo(0, sy);
        ctx.lineTo(vp.width, sy);
      }
      ctx.stroke();
    }
  });
};
