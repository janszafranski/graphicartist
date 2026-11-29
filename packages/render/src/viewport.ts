import type { Mat, Rect, Vec2 } from "@jai/geom";
import {
  clamp,
  matApply,
  matChain,
  matInvert,
  matScale,
  matTranslate,
  rectCentre,
} from "@jai/geom";

/** The mapping between document space and the canvas.
 *
 * Document space has its origin at the top-left of the page, y down, one unit
 * = one CSS pixel at 100%. Screen space is CSS pixels inside the canvas
 * element; device pixels are handled separately by the device-pixel ratio, so
 * no coordinate in the application ever has to think about it.
 */
export interface Viewport {
  /** 1 = 100%. */
  readonly zoom: number;
  /** Document point shown at the top-left of the viewport. */
  readonly originX: number;
  readonly originY: number;
  /** Viewport size in CSS pixels. */
  readonly width: number;
  readonly height: number;
}

export const MIN_ZOOM = 0.02;
export const MAX_ZOOM = 40;

/** The zoom steps the Zoom In/Out commands walk, matching the View menu. */
export const ZOOM_STEPS: readonly number[] = [
  0.05, 0.1, 0.25, 0.5, 0.75, 1, 1.5, 2, 3, 4, 6, 8, 12, 16, 24, 32, 40,
];

export const newViewport = (width = 800, height = 600): Viewport => ({
  zoom: 1,
  originX: 0,
  originY: 0,
  width,
  height,
});

/** Document → screen. */
export const viewMatrix = (vp: Viewport): Mat =>
  matChain(matTranslate(-vp.originX, -vp.originY), matScale(vp.zoom));

/** Screen → document. */
export const inverseViewMatrix = (vp: Viewport): Mat => {
  const inv = matInvert(viewMatrix(vp));
  // viewMatrix is a uniform scale plus translation, so it is never singular
  // unless the zoom hit zero, which clampZoom prevents.
  return inv ?? matScale(1);
};

export const docToScreen = (vp: Viewport, p: Vec2): Vec2 => matApply(viewMatrix(vp), p);
export const screenToDoc = (vp: Viewport, p: Vec2): Vec2 => matApply(inverseViewMatrix(vp), p);

/** Screen distance → document distance. */
export const screenToDocLength = (vp: Viewport, px: number): number => px / vp.zoom;

export const clampZoom = (z: number): number => clamp(z, MIN_ZOOM, MAX_ZOOM);

/** The region of document space currently visible. */
export const visibleRect = (vp: Viewport): Rect => ({
  x: vp.originX,
  y: vp.originY,
  w: vp.width / vp.zoom,
  h: vp.height / vp.zoom,
});

export const panBy = (vp: Viewport, dxScreen: number, dyScreen: number): Viewport => ({
  ...vp,
  originX: vp.originX - dxScreen / vp.zoom,
  originY: vp.originY - dyScreen / vp.zoom,
});

/** Zoom while holding `anchor` (a screen point) over the same document point —
 * what scroll-wheel zoom and the Zoom tool both need. */
export const zoomAt = (vp: Viewport, zoom: number, anchor: Vec2): Viewport => {
  const next = clampZoom(zoom);
  const before = screenToDoc(vp, anchor);
  return {
    ...vp,
    zoom: next,
    originX: before.x - anchor.x / next,
    originY: before.y - anchor.y / next,
  };
};

export const zoomStep = (vp: Viewport, direction: 1 | -1, anchor?: Vec2): Viewport => {
  const centre: Vec2 = anchor ?? { x: vp.width / 2, y: vp.height / 2 };
  const target =
    direction > 0
      ? (ZOOM_STEPS.find((z) => z > vp.zoom * 1.001) ?? MAX_ZOOM)
      : ([...ZOOM_STEPS].reverse().find((z) => z < vp.zoom * 0.999) ?? MIN_ZOOM);
  return zoomAt(vp, target, centre);
};

/** Centre `rect` in the viewport at `zoom`. */
export const centreOn = (vp: Viewport, rect: Rect, zoom = vp.zoom): Viewport => {
  const z = clampZoom(zoom);
  const c = rectCentre(rect);
  return { ...vp, zoom: z, originX: c.x - vp.width / (2 * z), originY: c.y - vp.height / (2 * z) };
};

/** Fit a rect inside the viewport with a margin, in screen pixels. */
export const fitRect = (vp: Viewport, rect: Rect, marginPx = 24): Viewport => {
  if (rect.w <= 0 || rect.h <= 0) return vp;
  const zx = (vp.width - marginPx * 2) / rect.w;
  const zy = (vp.height - marginPx * 2) / rect.h;
  return centreOn(vp, rect, clampZoom(Math.min(zx, zy)));
};

/** Fit a rect's width, keeping the vertical position. */
export const fitWidth = (vp: Viewport, rect: Rect, marginPx = 24): Viewport => {
  if (rect.w <= 0) return vp;
  const z = clampZoom((vp.width - marginPx * 2) / rect.w);
  return {
    ...vp,
    zoom: z,
    originX: rect.x + rect.w / 2 - vp.width / (2 * z),
  };
};

export const resizeViewport = (vp: Viewport, width: number, height: number): Viewport => {
  if (width === vp.width && height === vp.height) return vp;
  // Keep the document point at the viewport centre where it was.
  const cx = vp.originX + vp.width / (2 * vp.zoom);
  const cy = vp.originY + vp.height / (2 * vp.zoom);
  return {
    zoom: vp.zoom,
    width,
    height,
    originX: cx - width / (2 * vp.zoom),
    originY: cy - height / (2 * vp.zoom),
  };
};
