import type { Paint, PathCommand, SceneNode, Stroke } from "@jai/doc";
import { rgbaCss } from "@jai/doc";
import type { Mat } from "@jai/geom";
import { matMeanScale } from "@jai/geom";

/** A 2D context, narrowed to what the renderer uses. Both the browser canvas
 * and an offscreen canvas satisfy it. */
export type Ctx2D = CanvasRenderingContext2D | OffscreenCanvasRenderingContext2D;

export const paintToCss = (p: Paint): string | null =>
  p.kind === "solid" ? rgbaCss(p.colour, p.alpha) : null;

export const setMat = (ctx: Ctx2D, m: Mat): void => ctx.setTransform(m.a, m.b, m.c, m.d, m.e, m.f);

/** Build the node's own path in its local coordinate space. The caller has
 * already put the node's world transform on the context. */
export const tracePath = (ctx: Ctx2D, node: SceneNode): void => {
  ctx.beginPath();
  switch (node.type) {
    case "rect":
      if (node.rx > 0) {
        const r = Math.min(node.rx, node.w / 2, node.h / 2);
        ctx.roundRect(0, 0, node.w, node.h, r);
      } else {
        ctx.rect(0, 0, node.w, node.h);
      }
      break;
    case "ellipse":
      ctx.ellipse(node.w / 2, node.h / 2, node.w / 2, node.h / 2, 0, 0, Math.PI * 2);
      break;
    case "line":
      ctx.moveTo(node.x1, node.y1);
      ctx.lineTo(node.x2, node.y2);
      break;
    case "path":
      traceCommands(ctx, node.commands);
      break;
    case "group":
      break;
  }
};

export const traceCommands = (ctx: Ctx2D, commands: readonly PathCommand[]): void => {
  for (const c of commands) {
    switch (c.k) {
      case "M":
        ctx.moveTo(c.x, c.y);
        break;
      case "L":
        ctx.lineTo(c.x, c.y);
        break;
      case "C":
        ctx.bezierCurveTo(c.x1, c.y1, c.x2, c.y2, c.x, c.y);
        break;
      case "Z":
        ctx.closePath();
        break;
    }
  }
};

export const applyStroke = (ctx: Ctx2D, stroke: Stroke): boolean => {
  const css = paintToCss(stroke.paint);
  if (css === null || stroke.width <= 0) return false;
  ctx.strokeStyle = css;
  ctx.lineWidth = stroke.width;
  ctx.lineCap = stroke.cap;
  ctx.lineJoin = stroke.join;
  ctx.setLineDash(stroke.dash as number[]);
  return true;
};

/** Stroke width as it appears on screen, after the node's transform and zoom.
 * Hit-testing needs this to give a thin line a usable grab area. */
export const screenStrokeWidth = (stroke: Stroke, world: Mat, zoom: number): number =>
  stroke.width * matMeanScale(world) * zoom;
