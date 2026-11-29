import { DocStore, cmd, newEditorState, newEllipse, newLine, newRect } from "@jai/doc";
import { NO_PAINT } from "@jai/doc";
import { matRotate, matScale, matTranslate, toPx } from "@jai/geom";
import { describe, expect, it } from "vitest";
import {
  docToScreen,
  fitRect,
  frameHandles,
  handleAt,
  handleCursor,
  handleLocalPoint,
  hitTest,
  majorStep,
  newViewport,
  nodesInRect,
  panBy,
  pasteboardRect,
  resizeViewport,
  rulerTicks,
  screenToDoc,
  selectionFrame,
  snapPoint,
  zoomAt,
  zoomStep,
} from "./index.js";
import { findNode } from "@jai/doc";

const store = (): DocStore => new DocStore(newEditorState());

describe("viewport", () => {
  it("round-trips document and screen coordinates", () => {
    const vp = { ...newViewport(800, 600), zoom: 2.5, originX: 40, originY: -12 };
    const p = { x: 123.5, y: -7.25 };
    const back = screenToDoc(vp, docToScreen(vp, p));
    expect(back.x).toBeCloseTo(p.x, 9);
    expect(back.y).toBeCloseTo(p.y, 9);
  });

  it("holds the anchor point still while zooming", () => {
    const vp = newViewport(800, 600);
    const anchor = { x: 200, y: 150 };
    const before = screenToDoc(vp, anchor);
    const zoomed = zoomAt(vp, 3.7, anchor);
    const after = screenToDoc(zoomed, anchor);
    expect(after.x).toBeCloseTo(before.x, 9);
    expect(after.y).toBeCloseTo(before.y, 9);
  });

  it("walks the zoom steps and clamps at the ends", () => {
    let vp = { ...newViewport(800, 600), zoom: 1 };
    vp = zoomStep(vp, 1);
    expect(vp.zoom).toBe(1.5);
    vp = zoomStep(vp, -1);
    expect(vp.zoom).toBe(1);
    vp = { ...vp, zoom: 40 };
    expect(zoomStep(vp, 1).zoom).toBe(40);
    vp = { ...vp, zoom: 0.02 };
    expect(zoomStep(vp, -1).zoom).toBe(0.02);
  });

  it("pans by screen pixels regardless of zoom", () => {
    const vp = { ...newViewport(800, 600), zoom: 4 };
    const panned = panBy(vp, -40, 0);
    expect(panned.originX).toBeCloseTo(10, 9);
  });

  it("fits a rect centred, with the margin honoured", () => {
    const vp = fitRect(newViewport(800, 600), { x: 0, y: 0, w: 400, h: 200 }, 20);
    expect(vp.zoom).toBeCloseTo((800 - 40) / 400, 9);
    const centre = docToScreen(vp, { x: 200, y: 100 });
    expect(centre.x).toBeCloseTo(400, 6);
    expect(centre.y).toBeCloseTo(300, 6);
  });

  it("keeps the centred document point when the viewport resizes", () => {
    const vp = { ...newViewport(800, 600), zoom: 2 };
    const before = screenToDoc(vp, { x: 400, y: 300 });
    const next = resizeViewport(vp, 1000, 500);
    const after = screenToDoc(next, { x: 500, y: 250 });
    expect(after.x).toBeCloseTo(before.x, 9);
    expect(after.y).toBeCloseTo(before.y, 9);
  });
});

describe("hit test", () => {
  const opts = { tolerance: 4, zoom: 1 };

  it("picks the front-most object", () => {
    const s = store();
    const back = cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "back", w: 100, h: 100 }),
      transform: matTranslate(0, 0),
    }));
    const front = cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "front", w: 100, h: 100 }),
      transform: matTranslate(50, 50),
    }));
    expect(hitTest(s.doc, { x: 75, y: 75 }, opts)).toBe(front);
    expect(hitTest(s.doc, { x: 10, y: 10 }, opts)).toBe(back);
    expect(hitTest(s.doc, { x: 500, y: 500 }, opts)).toBeNull();
  });

  it("respects the node's own transform", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => ({
      ...newRect({ id: nid, name: "r", w: 20, h: 20 }),
      transform: matTranslate(100, 100),
    }));
    expect(hitTest(s.doc, { x: 110, y: 110 }, opts)).toBe(id);
    expect(hitTest(s.doc, { x: 10, y: 10 }, opts)).toBeNull();
  });

  it("hits a rotated rect only where it actually is", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => newRect({ id: nid, name: "r", w: 100, h: 10 }));
    s.select([id as string]);
    // Rotate 90° about the origin: the bar now runs down the y axis.
    cmd.transformSelection(s, matRotate(90), "Rotate");
    expect(hitTest(s.doc, { x: -5, y: 50 }, opts)).toBe(id);
    expect(hitTest(s.doc, { x: 50, y: 5 }, opts)).toBeNull();
  });

  it("treats an unfilled shape as outline-only", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) =>
      newRect({ id: nid, name: "r", w: 200, h: 200, fill: NO_PAINT }),
    );
    expect(hitTest(s.doc, { x: 100, y: 100 }, opts)).toBeNull();
    expect(hitTest(s.doc, { x: 1, y: 100 }, opts)).toBe(id);
    expect(
      hitTest(s.doc, { x: 100, y: 100 }, { ...opts, selectUnfilledInterior: true }),
    ).toBe(id);
  });

  it("gives a thin line a grab tolerance that holds at any zoom", () => {
    const s = store();
    const id = cmd.createNode(s, "l", (nid) =>
      newLine({ id: nid, name: "l", x1: 0, y1: 0, x2: 100, y2: 0 }),
    );
    // 3px off the line, 4px screen tolerance: a hit at 100%...
    expect(hitTest(s.doc, { x: 50, y: 3 }, { tolerance: 4, zoom: 1 })).toBe(id);
    // ...and a miss at 400%, where 3 document px is 12 screen px away.
    expect(hitTest(s.doc, { x: 50, y: 3 }, { tolerance: 4, zoom: 4 })).toBeNull();
  });

  it("hits an ellipse's area, not its bounding box", () => {
    const s = store();
    const id = cmd.createNode(s, "e", (nid) => newEllipse({ id: nid, name: "e", w: 100, h: 100 }));
    expect(hitTest(s.doc, { x: 50, y: 50 }, opts)).toBe(id);
    expect(hitTest(s.doc, { x: 3, y: 3 }, opts)).toBeNull();
  });

  it("finds a group through its children", () => {
    const s = store();
    const a = cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "a", w: 20, h: 20 }),
      transform: matTranslate(0, 0),
    }));
    const b = cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "b", w: 20, h: 20 }),
      transform: matTranslate(200, 0),
    }));
    s.select([a as string, b as string]);
    cmd.groupSelection(s);
    const groupId = s.selection[0] as string;
    expect(hitTest(s.doc, { x: 10, y: 10 }, opts)).toBe(groupId);
    expect(hitTest(s.doc, { x: 210, y: 10 }, opts)).toBe(groupId);
    // The gap between the members is not part of the group.
    expect(hitTest(s.doc, { x: 100, y: 10 }, opts)).toBeNull();
  });

  it("marquee encloses rather than touches by default", () => {
    const s = store();
    cmd.createNode(s, "r", (id) => newRect({ id, name: "a", w: 50, h: 50 }));
    cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "b", w: 50, h: 50 }),
      transform: matTranslate(100, 0),
    }));
    expect(nodesInRect(s.doc, { x: -10, y: -10, w: 80, h: 80 })).toHaveLength(1);
    expect(nodesInRect(s.doc, { x: -10, y: -10, w: 200, h: 80 })).toHaveLength(2);
    expect(nodesInRect(s.doc, { x: 25, y: 25, w: 100, h: 10 }, "touch")).toHaveLength(2);
  });
});

describe("selection frame and handles", () => {
  it("follows rotation for a single object", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => newRect({ id: nid, name: "r", w: 100, h: 50 }));
    s.select([id as string]);
    cmd.transformSelection(s, matRotate(90), "Rotate");
    const frame = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i));
    expect(frame).not.toBeNull();
    expect(frame?.aggregate).toBe(false);
    // Top-left of the local box maps to the origin; top-right to (0, 100).
    expect(frame?.quad[1].x).toBeCloseTo(0, 6);
    expect(frame?.quad[1].y).toBeCloseTo(100, 6);
    // The axis-aligned bounds have swapped width and height.
    expect(frame?.bounds.w).toBeCloseTo(50, 6);
    expect(frame?.bounds.h).toBeCloseTo(100, 6);
  });

  it("uses an axis-aligned union box for a multiple selection", () => {
    const s = store();
    const a = cmd.createNode(s, "r", (id) => newRect({ id, name: "a", w: 10, h: 10 }));
    const b = cmd.createNode(s, "r", (id) => ({
      ...newRect({ id, name: "b", w: 10, h: 10 }),
      transform: matTranslate(90, 40),
    }));
    s.select([a as string, b as string]);
    const frame = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i));
    expect(frame?.aggregate).toBe(true);
    expect(frame?.bounds).toEqual({ x: 0, y: 0, w: 100, h: 50 });
  });

  it("places handles on the frame and finds them back", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => newRect({ id: nid, name: "r", w: 100, h: 50 }));
    s.select([id as string]);
    const frame = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i));
    const handles = frameHandles(frame as never, 1);
    expect(handles).toHaveLength(9);
    const se = handles.find((h) => h.id === "se");
    expect(se?.at).toEqual({ x: 100, y: 50 });
    expect(handleAt(handles, { x: 100, y: 50 }, 1)?.id).toBe("se");
    expect(handleAt(handles, { x: 50, y: 25 }, 1)).toBeNull();
    // The rotation grip sits a fixed screen distance above the top edge.
    expect(handles.find((h) => h.id === "rotate")?.at.y).toBeCloseTo(-22, 6);
  });

  it("the opposite handle is the fixed point of a scale drag", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => newRect({ id: nid, name: "r", w: 100, h: 50 }));
    s.select([id as string]);
    const frame = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i)) as never;
    expect(handleLocalPoint(frame, "nw")).toEqual({ x: 0, y: 0 });
    expect(handleLocalPoint(frame, "se")).toEqual({ x: 100, y: 50 });
    expect(handleLocalPoint(frame, "n")).toEqual({ x: 50, y: 0 });
  });

  it("rotates the resize cursors with the frame", () => {
    expect(handleCursor("e", 0)).toBe("ew-resize");
    expect(handleCursor("e", 90)).toBe("ns-resize");
    expect(handleCursor("nw", 0)).toBe("nwse-resize");
    expect(handleCursor("rotate", 0)).toBe("grab");
  });
});

describe("snapping", () => {
  it("snaps to the grid when it is on", () => {
    const s = store();
    cmd.setGrid(s, { spacing: 10, visible: true });
    const r = snapPoint({ x: 48, y: 103 }, { doc: s.doc, zoom: 1, suspended: false });
    expect(r.at).toEqual({ x: 50, y: 100 });
  });

  it("Alt suspends snapping entirely", () => {
    const s = store();
    cmd.setGrid(s, { spacing: 10, visible: true });
    const r = snapPoint({ x: 48, y: 103 }, { doc: s.doc, zoom: 1, suspended: true });
    expect(r.at).toEqual({ x: 48, y: 103 });
  });

  it("snaps to the page edge and reports a guide line", () => {
    const s = store();
    cmd.setGrid(s, { spacing: 0, visible: false });
    const r = snapPoint({ x: 3, y: 3 }, { doc: s.doc, zoom: 1, suspended: false });
    expect(r.at.x).toBe(0);
    expect(r.lines.some((l) => l.axis === "x" && l.at === 0)).toBe(true);
  });

  it("tightens the snap radius as the zoom rises", () => {
    const s = store();
    cmd.setGrid(s, { spacing: 0, visible: false });
    const far = { x: 6, y: 400 };
    expect(snapPoint(far, { doc: s.doc, zoom: 1, suspended: false }).at.x).toBe(0);
    expect(snapPoint(far, { doc: s.doc, zoom: 8, suspended: false }).at.x).toBe(6);
  });

  it("excludes the dragged object from its own snap targets", () => {
    const s = store();
    cmd.setGrid(s, { spacing: 0, visible: false });
    cmd.setSnap(s, { toPage: false });
    const id = cmd.createNode(s, "r", (nid) => ({
      ...newRect({ id: nid, name: "r", w: 50, h: 50 }),
      transform: matTranslate(300, 300),
    })) as string;
    const ctx = { doc: s.doc, zoom: 1, suspended: false };
    expect(snapPoint({ x: 303, y: 400 }, ctx).at.x).toBe(300);
    expect(snapPoint({ x: 303, y: 400 }, { ...ctx, exclude: new Set([id]) }).at.x).toBe(303);
  });
});

describe("rulers", () => {
  it("coarsens the tick step as the zoom falls", () => {
    expect(majorStep("mm", 1)).toBeGreaterThan(majorStep("mm", 4));
    expect(majorStep("mm", 0.1)).toBeGreaterThan(majorStep("mm", 1));
  });

  it("labels major ticks in the chosen unit", () => {
    const vp = { ...newViewport(800, 600), zoom: 1 };
    const ticks = rulerTicks("mm", vp, 0, toPx(100, "mm"));
    const majors = ticks.filter((t) => t.kind === "major");
    expect(majors.length).toBeGreaterThan(2);
    expect(majors[0]?.label).toBe("0");
    // Every major tick sits on a whole number of the step.
    const step = majorStep("mm", 1);
    for (const t of majors) {
      const u = t.at / toPx(1, "mm");
      expect(Math.abs(u / step - Math.round(u / step))).toBeLessThan(1e-6);
    }
  });

  it("shifts with a moved origin", () => {
    const vp = { ...newViewport(800, 600), zoom: 1 };
    const origin = toPx(10, "mm");
    const ticks = rulerTicks("mm", vp, origin, origin + toPx(50, "mm"), origin);
    expect(ticks.find((t) => t.kind === "major")?.at).toBeCloseTo(origin, 6);
  });
});

describe("page furniture", () => {
  it("extends the pasteboard half a page in each direction", () => {
    const s = store();
    const page = s.doc.pages[0];
    const pb = pasteboardRect(page as never);
    expect(pb.x).toBeCloseTo(-(page as never as { width: number }).width / 2, 9);
    expect(pb.w).toBeCloseTo((page as never as { width: number }).width * 2, 9);
  });
});

describe("scaling a selection", () => {
  it("scale about the opposite handle leaves that corner where it was", () => {
    const s = store();
    const id = cmd.createNode(s, "r", (nid) => newRect({ id: nid, name: "r", w: 100, h: 50 }));
    s.select([id as string]);
    const frame = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i)) as never;
    const fixed = handleLocalPoint(frame, "nw");
    // Double the width about the nw corner.
    cmd.transformSelection(
      s,
      {
        a: 2,
        b: 0,
        c: 0,
        d: 1,
        e: fixed.x - 2 * fixed.x,
        f: 0,
      },
      "Scale",
    );
    const after = selectionFrame(s.doc, s.selection, (i) => findNode(s.doc, i));
    expect(after?.bounds.x).toBeCloseTo(0, 9);
    expect(after?.bounds.w).toBeCloseTo(200, 9);
    expect(after?.bounds.h).toBeCloseTo(50, 9);
    expect(matScale(1).a).toBe(1);
  });
});
