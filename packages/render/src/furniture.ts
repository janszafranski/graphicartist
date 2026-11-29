import type { Doc, Page } from "@jai/doc";
import type { Rect } from "@jai/geom";
import type { Ctx2D } from "./paint.js";
import { setMat } from "./paint.js";
import type { Viewport } from "./viewport.js";
import { viewMatrix, visibleRect } from "./viewport.js";

/** The colours the canvas furniture uses, read once per frame from the theme's
 * CSS custom properties so light and dark need no code of their own. */
export interface Theme {
  pasteboard: string;
  page: string;
  pageShadow: string;
  marginLine: string;
  grid: string;
  gridMajor: string;
  guide: string;
  guideDynamic: string;
  selection: string;
  handleFill: string;
  handleStroke: string;
  accent: string;
  text: string;
  textFaint: string;
  surfaceSunken: string;
  border: string;
}

/** The pasteboard extends half a page in every direction (UI spec §12.2). */
export const pasteboardRect = (page: Page): Rect => ({
  x: -page.width / 2,
  y: -page.height / 2,
  w: page.width * 2,
  h: page.height * 2,
});

export const pageRect = (page: Page): Rect => ({ x: 0, y: 0, w: page.width, h: page.height });

export const marginRect = (page: Page): Rect => ({
  x: page.margins.left,
  y: page.margins.top,
  w: page.width - page.margins.left - page.margins.right,
  h: page.height - page.margins.top - page.margins.bottom,
});

/** Device-pixel-aligned 1px line width at the current transform. */
const hairline = (zoom: number, dpr: number): number => 1 / (zoom * dpr);

export const drawPasteboard = (ctx: Ctx2D, vp: Viewport, theme: Theme, dpr: number): void => {
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.fillStyle = theme.pasteboard;
  ctx.fillRect(0, 0, vp.width, vp.height);
};

export const drawPage = (
  ctx: Ctx2D,
  page: Page,
  vp: Viewport,
  theme: Theme,
  dpr: number,
  opts: { margins: boolean },
): void => {
  const m = viewMatrix(vp);
  ctx.save();
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  const tl = { x: (0 - vp.originX) * vp.zoom, y: (0 - vp.originY) * vp.zoom };
  const w = page.width * vp.zoom;
  const h = page.height * vp.zoom;

  // The shadow is a fixed 2px offset in screen space, as specified.
  ctx.fillStyle = theme.pageShadow;
  ctx.fillRect(tl.x + 2, tl.y + 2, w, h);
  ctx.fillStyle = theme.page;
  ctx.fillRect(tl.x, tl.y, w, h);
  ctx.restore();

  if (opts.margins) {
    const r = marginRect(page);
    ctx.save();
    ctx.setTransform(m.a * dpr, m.b * dpr, m.c * dpr, m.d * dpr, m.e * dpr, m.f * dpr);
    ctx.strokeStyle = theme.marginLine;
    ctx.lineWidth = hairline(vp.zoom, dpr);
    ctx.setLineDash([4 / (vp.zoom * dpr), 3 / (vp.zoom * dpr)]);
    ctx.strokeRect(r.x, r.y, r.w, r.h);
    ctx.setLineDash([]);
    ctx.restore();
  }
};

export const drawGrid = (ctx: Ctx2D, doc: Doc, vp: Viewport, theme: Theme, dpr: number): void => {
  const { spacing, divisions, visible } = doc.grid;
  if (!visible || spacing <= 0) return;

  // Below ~4 screen pixels a minor line is noise; promote to major-only.
  const screenStep = spacing * vp.zoom;
  const step = screenStep < 4 ? spacing * divisions : spacing;
  if (step * vp.zoom < 4) return;

  const view = visibleRect(vp);
  const first = Math.floor(view.x / step) * step;
  const last = view.x + view.w;
  const firstY = Math.floor(view.y / step) * step;
  const lastY = view.y + view.h;
  const majorEvery = step === spacing ? divisions : 1;

  ctx.save();
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.lineWidth = 1;
  for (let x = first, i = Math.round(first / step); x <= last; x += step, i += 1) {
    ctx.strokeStyle = i % majorEvery === 0 ? theme.gridMajor : theme.grid;
    const sx = Math.round((x - vp.originX) * vp.zoom) + 0.5;
    ctx.beginPath();
    ctx.moveTo(sx, 0);
    ctx.lineTo(sx, vp.height);
    ctx.stroke();
  }
  for (let y = firstY, i = Math.round(firstY / step); y <= lastY; y += step, i += 1) {
    ctx.strokeStyle = i % majorEvery === 0 ? theme.gridMajor : theme.grid;
    const sy = Math.round((y - vp.originY) * vp.zoom) + 0.5;
    ctx.beginPath();
    ctx.moveTo(0, sy);
    ctx.lineTo(vp.width, sy);
    ctx.stroke();
  }
  ctx.restore();
};

export const drawGuides = (ctx: Ctx2D, doc: Doc, vp: Viewport, theme: Theme, dpr: number): void => {
  if (!doc.guidesVisible) return;
  const page = doc.pages[doc.activePage];
  if (page === undefined) return;
  ctx.save();
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.strokeStyle = theme.guide;
  ctx.lineWidth = 1;
  for (const g of page.guides) {
    ctx.beginPath();
    if (g.axis === "x") {
      const sx = Math.round((g.at - vp.originX) * vp.zoom) + 0.5;
      ctx.moveTo(sx, 0);
      ctx.lineTo(sx, vp.height);
    } else {
      const sy = Math.round((g.at - vp.originY) * vp.zoom) + 0.5;
      ctx.moveTo(0, sy);
      ctx.lineTo(vp.width, sy);
    }
    ctx.stroke();
  }
  ctx.restore();
};

/** Clip subsequent drawing to the visible pasteboard. Used so artwork parked
 * far outside the page does not paint over the rulers. */
export const clipToViewport = (ctx: Ctx2D, vp: Viewport, dpr: number): void => {
  setMat(ctx, { a: dpr, b: 0, c: 0, d: dpr, e: 0, f: 0 });
  ctx.beginPath();
  ctx.rect(0, 0, vp.width, vp.height);
  ctx.clip();
};
