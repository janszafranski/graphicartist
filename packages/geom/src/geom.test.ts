import { describe, expect, it } from "vitest";
import {
  IDENTITY,
  distToSegment,
  ellipseContains,
  formatLength,
  fromPx,
  matApply,
  matApproxEq,
  matChain,
  matCompose,
  matDecompose,
  matInvert,
  matMeanScale,
  matMul,
  matRotate,
  matScale,
  matShear,
  matToSvg,
  matTranslate,
  normaliseDeg,
  polygonContains,
  rect,
  rectBounding,
  rectContains,
  rectFromPoints,
  rectIntersects,
  rectNormalise,
  rectTransform,
  rectUnionAll,
  snapTo,
  toPx,
} from "./index.js";

const P = (x: number, y: number) => ({ x, y });

describe("mat", () => {
  it("applies translate, scale and rotate", () => {
    expect(matApply(matTranslate(3, -4), P(1, 1))).toEqual(P(4, -3));
    expect(matApply(matScale(2, 3), P(2, 2))).toEqual(P(4, 6));
    const r = matApply(matRotate(90), P(1, 0));
    expect(r.x).toBeCloseTo(0, 12);
    expect(r.y).toBeCloseTo(1, 12);
  });

  it("matMul applies the right-hand matrix first", () => {
    // Scale then translate: the translation must not be scaled.
    const m = matMul(matTranslate(10, 0), matScale(2));
    expect(matApply(m, P(1, 0))).toEqual(P(12, 0));
    // Translate then scale: the translation is scaled.
    const n = matMul(matScale(2), matTranslate(10, 0));
    expect(matApply(n, P(1, 0))).toEqual(P(22, 0));
  });

  it("matChain reads left to right", () => {
    const m = matChain(matScale(2), matTranslate(10, 0));
    expect(matApply(m, P(1, 0))).toEqual(P(12, 0));
  });

  it("inverts and round-trips arbitrary transforms", () => {
    const m = matChain(matScale(1.7, -0.4), matShear(12, -5), matRotate(37), matTranslate(9, -3));
    const inv = matInvert(m);
    expect(inv).not.toBeNull();
    expect(matApproxEq(matMul(m, inv as never), IDENTITY, 1e-9)).toBe(true);
    const p = P(13, 7);
    const back = matApply(inv as never, matApply(m, p));
    expect(back.x).toBeCloseTo(p.x, 9);
    expect(back.y).toBeCloseTo(p.y, 9);
  });

  it("returns null for a singular matrix", () => {
    expect(matInvert(matScale(0, 5))).toBeNull();
  });

  it("decomposes and recomposes losslessly", () => {
    const cases = [
      matChain(matScale(2, 3), matRotate(25), matTranslate(4, 5)),
      matChain(matScale(1, -1), matRotate(0), matTranslate(0, 0)),
      matChain(matScale(0.5, 0.5), matShear(20, 0), matRotate(-70), matTranslate(-8, 2)),
      matChain(matScale(3, 1), matShear(-35, 0), matRotate(180), matTranslate(100, 100)),
    ];
    for (const m of cases) {
      expect(matApproxEq(matCompose(matDecompose(m)), m, 1e-9)).toBe(true);
    }
  });

  it("reads back the parts that were put in", () => {
    const d = matDecompose(matChain(matScale(2, 4), matRotate(30), matTranslate(7, 8)));
    expect(d.scaleX).toBeCloseTo(2, 9);
    expect(d.scaleY).toBeCloseTo(4, 9);
    expect(d.rotation).toBeCloseTo(30, 9);
    expect(d.skewX).toBeCloseTo(0, 9);
    expect(d.x).toBe(7);
    expect(d.y).toBe(8);
  });

  it("mean scale is the stroke-width multiplier", () => {
    expect(matMeanScale(matScale(3))).toBeCloseTo(3, 12);
    expect(matMeanScale(matChain(matScale(2, 8), matRotate(44)))).toBeCloseTo(4, 12);
  });

  it("serialises to an SVG matrix", () => {
    expect(matToSvg(matTranslate(1, 2))).toBe("matrix(1,0,0,1,1,2)");
  });
});

describe("rect", () => {
  it("normalises negative extents", () => {
    expect(rectNormalise(rect(10, 10, -4, -6))).toEqual(rect(6, 4, 4, 6));
    expect(rectFromPoints(P(8, 9), P(2, 3))).toEqual(rect(2, 3, 6, 6));
  });

  it("tests containment and intersection", () => {
    const r = rect(0, 0, 10, 10);
    expect(rectContains(r, P(5, 5))).toBe(true);
    expect(rectContains(r, P(11, 5))).toBe(false);
    expect(rectIntersects(r, rect(9, 9, 5, 5))).toBe(true);
    expect(rectIntersects(r, rect(11, 0, 5, 5))).toBe(false);
  });

  it("unions a list and bounds a point cloud", () => {
    expect(rectUnionAll([])).toBeNull();
    expect(rectUnionAll([rect(0, 0, 2, 2), rect(5, -1, 1, 1)])).toEqual(rect(0, -1, 6, 3));
    expect(rectBounding([P(2, 2), P(-1, 7)])).toEqual(rect(-1, 2, 3, 5));
  });

  it("bounds a rotated rect", () => {
    const r = rectTransform(rect(-1, -1, 2, 2), matRotate(45));
    const half = Math.SQRT2;
    expect(r.x).toBeCloseTo(-half, 9);
    expect(r.w).toBeCloseTo(half * 2, 9);
  });
});

describe("units", () => {
  it("converts through CSS pixels at 96 dpi", () => {
    expect(toPx(25.4, "mm")).toBeCloseTo(96, 9);
    expect(toPx(1, "in")).toBe(96);
    expect(toPx(72, "pt")).toBeCloseTo(96, 9);
    expect(fromPx(96, "cm")).toBeCloseTo(2.54, 9);
  });

  it("formats to the unit's precision", () => {
    expect(formatLength(96, "mm")).toBe("25.4");
    expect(formatLength(96, "px")).toBe("96");
  });
});

describe("hit", () => {
  it("measures distance to a segment, clamped to its ends", () => {
    expect(distToSegment(P(5, 3), P(0, 0), P(10, 0))).toBeCloseTo(3, 12);
    expect(distToSegment(P(-4, 0), P(0, 0), P(10, 0))).toBeCloseTo(4, 12);
    expect(distToSegment(P(1, 1), P(2, 2), P(2, 2))).toBeCloseTo(Math.SQRT2, 12);
  });

  it("tests ellipse and polygon containment", () => {
    expect(ellipseContains(P(50, 10), 100, 20)).toBe(true);
    expect(ellipseContains(P(2, 2), 100, 20)).toBe(false);
    const tri = [P(0, 0), P(10, 0), P(0, 10)];
    expect(polygonContains(P(1, 1), tri)).toBe(true);
    expect(polygonContains(P(9, 9), tri)).toBe(false);
  });
});

describe("scalars", () => {
  it("snaps and normalises", () => {
    expect(snapTo(7.4, 5)).toBe(5);
    expect(snapTo(7.6, 5)).toBe(10);
    expect(snapTo(7.6, 0)).toBe(7.6);
    expect(normaliseDeg(-90)).toBe(270);
    expect(normaliseDeg(450)).toBe(90);
  });
});
