import type { Doc, Layer, SceneNode } from "@jai/doc";
import { hasFill, hasStroke, isGroup } from "@jai/doc";
import type { Mat } from "@jai/geom";
import { matMul } from "@jai/geom";
import type { Ctx2D } from "./paint.js";
import { applyStroke, paintToCss, setMat, tracePath } from "./paint.js";

export interface SceneOptions {
  /** Document → device transform the whole scene is drawn under. */
  readonly base: Mat;
  /** Draw only this page's artwork. */
  readonly page: number;
  /** Nodes to skip, by id — used to hide an object while a tool previews it. */
  readonly hide?: ReadonlySet<string>;
}

/** Draw one node and, for groups, its subtree. `parent` is the accumulated
 * document→device transform. */
export const drawNode = (
  ctx: Ctx2D,
  node: SceneNode,
  parent: Mat,
  opts: SceneOptions,
): void => {
  if (!node.visible || node.opacity <= 0) return;
  if (opts.hide?.has(node.id) === true) return;

  const world = matMul(parent, node.transform);

  if (isGroup(node)) {
    const needsGroupAlpha = node.opacity < 1;
    if (needsGroupAlpha) {
      ctx.save();
      ctx.globalAlpha *= node.opacity;
    }
    for (const child of node.children) drawNode(ctx, child, world, opts);
    if (needsGroupAlpha) ctx.restore();
    return;
  }

  ctx.save();
  if (node.opacity < 1) ctx.globalAlpha *= node.opacity;
  setMat(ctx, world);
  tracePath(ctx, node);

  if (hasFill(node)) {
    const fill = paintToCss(node.fill);
    if (fill !== null) {
      ctx.fillStyle = fill;
      ctx.fill(node.type === "path" ? node.fillRule : "nonzero");
    }
  }
  if (hasStroke(node) && applyStroke(ctx, node.stroke)) ctx.stroke();
  ctx.restore();
};

export const drawLayer = (ctx: Ctx2D, layer: Layer, opts: SceneOptions): void => {
  if (!layer.visible) return;
  for (const node of layer.children) drawNode(ctx, node, opts.base, opts);
};

/** Draw the artwork of one page — no page furniture, no selection. The same
 * function serves the screen, the PNG exporter and the page thumbnails. */
export const drawScene = (ctx: Ctx2D, doc: Doc, opts: SceneOptions): void => {
  const page = doc.pages[opts.page];
  if (page === undefined) return;
  for (const layer of page.layers) drawLayer(ctx, layer, opts);
};
