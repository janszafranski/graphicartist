/** PNG export.
 *
 * The scene is drawn to an offscreen canvas at the requested DPI, which is
 * the only place the renderer runs at a scale other than the screen's. The
 * same `drawScene` the editor uses produces the file, so what is exported is
 * exactly what was on screen.
 */
import type { Doc } from "@jai/doc";
import type { Rect } from "@jai/geom";
import { PX_PER_INCH, matChain, matScale, matTranslate } from "@jai/geom";
import { drawScene, pageRect } from "@jai/render";

export interface PngExportOptions {
  /** Output resolution. 96 gives one image pixel per document pixel. */
  dpi?: number;
  /** Leave the page unpainted, for a PNG with an alpha channel. */
  transparent?: boolean;
  /** Export this region of the page instead of the whole page. */
  area?: Rect;
  page?: number;
  /** Background when not transparent. Defaults to white. */
  background?: string;
}

export interface RenderedBitmap {
  readonly width: number;
  readonly height: number;
  readonly canvas: OffscreenCanvas;
}

/** Render a page to an offscreen bitmap at the requested DPI. */
export const renderPage = (doc: Doc, opts: PngExportOptions = {}): RenderedBitmap => {
  const pageIndex = opts.page ?? doc.activePage;
  const page = doc.pages[pageIndex];
  if (page === undefined) throw new Error(`no page ${pageIndex}`);

  const dpi = opts.dpi ?? PX_PER_INCH;
  const scale = dpi / PX_PER_INCH;
  const area = opts.area ?? pageRect(page);

  const width = Math.max(1, Math.round(area.w * scale));
  const height = Math.max(1, Math.round(area.h * scale));

  const canvas = new OffscreenCanvas(width, height);
  const ctx = canvas.getContext("2d");
  if (ctx === null) throw new Error("could not get a 2D context for the export canvas");

  if (opts.transparent !== true) {
    ctx.fillStyle = opts.background ?? "#ffffff";
    ctx.fillRect(0, 0, width, height);
  }

  drawScene(ctx, doc, {
    base: matChain(matTranslate(-area.x, -area.y), matScale(scale)),
    page: pageIndex,
  });

  return { width, height, canvas };
};

export const exportPng = async (doc: Doc, opts: PngExportOptions = {}): Promise<Blob> => {
  const { canvas } = renderPage(doc, opts);
  return canvas.convertToBlob({ type: "image/png" });
};

export const exportPngBytes = async (
  doc: Doc,
  opts: PngExportOptions = {},
): Promise<Uint8Array> => {
  const blob = await exportPng(doc, opts);
  return new Uint8Array(await blob.arrayBuffer());
};

/** A small PNG thumbnail of a page, for the Pages panel. */
export const renderThumbnail = (doc: Doc, pageIndex: number, maxEdge = 64): RenderedBitmap => {
  const page = doc.pages[pageIndex];
  if (page === undefined) throw new Error(`no page ${pageIndex}`);
  const scale = maxEdge / Math.max(page.width, page.height);
  return renderPage(doc, { dpi: PX_PER_INCH * scale, page: pageIndex });
};
