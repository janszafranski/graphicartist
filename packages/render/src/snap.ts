import type { Doc, NodeId } from "@jai/doc";
import { localBounds, topLevelNodes } from "@jai/doc";
import type { Rect, Vec2 } from "@jai/geom";
import { rectTransform, snapTo } from "@jai/geom";
import { marginRect, pageRect } from "./furniture.js";

export interface SnapResult {
  /** The adjusted point. */
  readonly at: Vec2;
  /** Lines to draw as dynamic guides, in document space. */
  readonly lines: readonly { readonly axis: "x" | "y"; readonly at: number }[];
  readonly snappedX: boolean;
  readonly snappedY: boolean;
}

interface Candidates {
  xs: number[];
  ys: number[];
}

/** Collect everything a drag can snap to, honouring the document's toggles.
 * `exclude` keeps the objects being dragged from snapping to themselves. */
export const snapCandidates = (doc: Doc, exclude: ReadonlySet<NodeId> = new Set()): Candidates => {
  const out: Candidates = { xs: [], ys: [] };
  const page = doc.pages[doc.activePage];
  if (page === undefined) return out;
  const snap = doc.snap;

  if (snap.toPage) {
    const p = pageRect(page);
    const m = marginRect(page);
    out.xs.push(p.x, p.x + p.w / 2, p.x + p.w, m.x, m.x + m.w);
    out.ys.push(p.y, p.y + p.h / 2, p.y + p.h, m.y, m.y + m.h);
  }
  if (snap.toGuides && doc.guidesVisible) {
    for (const g of page.guides) (g.axis === "x" ? out.xs : out.ys).push(g.at);
  }
  if (snap.toObjects) {
    for (const entry of topLevelNodes(doc)) {
      if (exclude.has(entry.node.id)) continue;
      const b = rectTransform(localBounds(entry.node), entry.world);
      out.xs.push(b.x, b.x + b.w / 2, b.x + b.w);
      out.ys.push(b.y, b.y + b.h / 2, b.y + b.h);
    }
  }
  return out;
};

const nearest = (
  value: number,
  candidates: readonly number[],
  tol: number,
): { at: number; hit: boolean } => {
  let best = value;
  let bestD = tol;
  let hit = false;
  for (const c of candidates) {
    const d = Math.abs(c - value);
    if (d <= bestD) {
      best = c;
      bestD = d;
      hit = true;
    }
  }
  return { at: best, hit };
};

export interface SnapContext {
  readonly doc: Doc;
  readonly zoom: number;
  /** Set while Alt is held, which suspends snapping (UI spec §12.3). */
  readonly suspended: boolean;
  readonly exclude?: ReadonlySet<NodeId>;
}

/** Snap a single point — what the drawing tools use for a corner. */
export const snapPoint = (p: Vec2, ctx: SnapContext): SnapResult => {
  const { doc } = ctx;
  if (ctx.suspended || !doc.snap.enabled) {
    return { at: p, lines: [], snappedX: false, snappedY: false };
  }
  const tol = doc.snap.radius / ctx.zoom;
  const cands = snapCandidates(doc, ctx.exclude);

  // Grid first, so an explicit guide or object edge can still win over it.
  let x = p.x;
  let y = p.y;
  if (doc.snap.toGrid && doc.grid.spacing > 0) {
    const gx = snapTo(p.x, doc.grid.spacing);
    const gy = snapTo(p.y, doc.grid.spacing);
    if (Math.abs(gx - p.x) <= tol) x = gx;
    if (Math.abs(gy - p.y) <= tol) y = gy;
  }
  const sx = nearest(p.x, cands.xs, tol);
  const sy = nearest(p.y, cands.ys, tol);
  const lines: { axis: "x" | "y"; at: number }[] = [];
  if (sx.hit) {
    x = sx.at;
    lines.push({ axis: "x", at: sx.at });
  }
  if (sy.hit) {
    y = sy.at;
    lines.push({ axis: "y", at: sy.at });
  }
  return { at: { x, y }, lines, snappedX: sx.hit || x !== p.x, snappedY: sy.hit || y !== p.y };
};

/** Snap a moving rectangle by its edges and centre, returning the delta to
 * apply. Each axis is decided independently, as the user expects. */
export const snapRectDelta = (
  moving: Rect,
  ctx: SnapContext,
): { dx: number; dy: number; lines: SnapResult["lines"] } => {
  const { doc } = ctx;
  if (ctx.suspended || !doc.snap.enabled) return { dx: 0, dy: 0, lines: [] };
  const tol = doc.snap.radius / ctx.zoom;
  const cands = snapCandidates(doc, ctx.exclude);
  if (doc.snap.toGrid && doc.grid.spacing > 0) {
    cands.xs.push(snapTo(moving.x, doc.grid.spacing), snapTo(moving.x + moving.w, doc.grid.spacing));
    cands.ys.push(snapTo(moving.y, doc.grid.spacing), snapTo(moving.y + moving.h, doc.grid.spacing));
  }

  const probesX = [moving.x, moving.x + moving.w / 2, moving.x + moving.w];
  const probesY = [moving.y, moving.y + moving.h / 2, moving.y + moving.h];
  // Index 0 is the x guide and index 1 the y guide; either may stay empty.
  const lines: ({ axis: "x" | "y"; at: number } | undefined)[] = [];

  let dx = 0;
  let bestDx = tol;
  for (const probe of probesX) {
    const s = nearest(probe, cands.xs, tol);
    if (s.hit && Math.abs(s.at - probe) <= bestDx) {
      bestDx = Math.abs(s.at - probe);
      dx = s.at - probe;
      lines[0] = { axis: "x", at: s.at };
    }
  }
  let dy = 0;
  let bestDy = tol;
  for (const probe of probesY) {
    const s = nearest(probe, cands.ys, tol);
    if (s.hit && Math.abs(s.at - probe) <= bestDy) {
      bestDy = Math.abs(s.at - probe);
      dy = s.at - probe;
      lines[1] = { axis: "y", at: s.at };
    }
  }
  return { dx, dy, lines: lines.filter((l) => l !== undefined) };
};
