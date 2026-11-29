// @vitest-environment jsdom
import {
  DocStore,
  cmd,
  newEditorState,
  newEllipse,
  newLine,
  newPath,
  newRect,
  findNode,
  solid,
  worldTransform,
} from "@jai/doc";
import type { SceneNode } from "@jai/doc";
import { matChain, matRotate, matScale, matTranslate, toPx } from "@jai/geom";
import { hitTest } from "@jai/render";
import { describe, expect, it } from "vitest";
import {
  JaiFormatError,
  exportSvg,
  importSvgDocument,
  looksLikeJai,
  parsePaint,
  parsePathData,
  parseTransform,
  readJai,
  writeJai,
} from "./index.js";

/** A document with one of everything, placed and transformed. */
const makeSample = (): DocStore => {
  const store = new DocStore(newEditorState({ title: "round-trip" }));
  cmd.createNode(store, "r", (id) => ({
    ...newRect({
      id,
      name: "Rectangle",
      w: 120,
      h: 80,
      rx: 6,
      fill: solid("#3f8ef0", 0.8),
      stroke: { paint: solid("#1b2026"), width: 2, cap: "round", join: "bevel", dash: [4, 2] },
    }),
    transform: matChain(matRotate(12), matTranslate(40, 50)),
  }));
  cmd.createNode(store, "e", (id) => ({
    ...newEllipse({ id, name: "Ellipse", w: 60, h: 90, fill: solid("#f0434a") }),
    transform: matTranslate(220, 60),
  }));
  cmd.createNode(store, "l", (id) => ({
    ...newLine({ id, name: "Line", x1: 0, y1: 0, x2: 150, y2: 70 }),
    transform: matTranslate(30, 220),
  }));
  cmd.createNode(store, "p", (id) =>
    newPath({
      id,
      name: "Curve",
      commands: [
        { k: "M", x: 10, y: 300 },
        { k: "C", x1: 60, y1: 240, x2: 140, y2: 360, x: 200, y: 300 },
        { k: "L", x: 200, y: 360 },
        { k: "Z" },
      ],
      fill: solid("#58c45c"),
    }),
  );
  cmd.setGrid(store, { spacing: toPx(5, "mm"), visible: true });
  cmd.addGuide(store, "x", 100);
  cmd.addGuide(store, "y", 200);
  cmd.setUnits(store, "cm");
  cmd.setDrawingScale(store, 1, 50);
  return store;
};

const allNodes = (store: DocStore): SceneNode[] => {
  const out: SceneNode[] = [];
  const walk = (ns: readonly SceneNode[]): void => {
    for (const n of ns) {
      out.push(n);
      if (n.type === "group") walk(n.children);
    }
  };
  for (const page of store.doc.pages) for (const layer of page.layers) walk(layer.children);
  return out;
};

describe(".jai round trip", () => {
  it("reproduces the document exactly", () => {
    const store = makeSample();
    const bytes = writeJai(store.state);
    expect(looksLikeJai(bytes)).toBe(true);

    const loaded = readJai(bytes);
    // The serialiser is lossless for everything the schema covers, so the
    // simplest possible assertion is also the strongest one.
    expect(loaded.doc).toEqual(store.doc);
    expect(loaded.selection).toEqual(store.selection);
    expect(loaded.meta.formatVersion).toBe(1);
    expect(loaded.meta.schema).toBe(1);
  });

  it("survives a save, quit and reopen through the store", () => {
    const store = makeSample();
    const before = allNodes(store).map((n) => ({
      id: n.id,
      type: n.type,
      world: worldTransform(store.doc, n.id),
    }));
    const bytes = writeJai(store.state);
    store.markSaved();

    // "Quit and reopen" is a fresh store loading the bytes.
    const reopened = new DocStore(newEditorState());
    const loaded = readJai(bytes);
    reopened.load({ doc: loaded.doc, selection: [...loaded.selection] });

    const after = allNodes(reopened).map((n) => ({
      id: n.id,
      type: n.type,
      world: worldTransform(reopened.doc, n.id),
    }));
    expect(after).toEqual(before);
    expect(reopened.isDirty).toBe(false);
    expect(reopened.canUndo).toBe(false);
  });

  it("keeps nested groups and their transforms", () => {
    const store = makeSample();
    const ids = allNodes(store).slice(0, 2).map((n) => n.id);
    store.select(ids);
    cmd.groupSelection(store);
    cmd.transformSelection(store, matChain(matScale(1.5), matTranslate(10, 10)), "Scale");

    const child = ids[0] as string;
    const worldBefore = worldTransform(store.doc, child);
    const loaded = readJai(writeJai(store.state));
    const worldAfter = worldTransform(loaded.doc, child);
    expect(worldAfter).toEqual(worldBefore);
  });

  it("never reissues an id after a reload", () => {
    const store = makeSample();
    const loaded = readJai(writeJai(store.state));
    const reopened = new DocStore({ doc: loaded.doc, selection: [] });
    const fresh = cmd.createNode(reopened, "r", (id) => newRect({ id, name: "New", w: 10, h: 10 }));
    expect(fresh).not.toBeNull();
    expect(allNodes(reopened).filter((n) => n.id === fresh)).toHaveLength(1);
  });

  it("round-trips an embedded asset", () => {
    const store = makeSample();
    const bytes = writeJai(store.state, [
      { id: "a1.bin", name: "photo.png", mime: "image/png", bytes: new Uint8Array([1, 2, 3, 4]) },
    ]);
    const loaded = readJai(bytes);
    expect(loaded.assets).toHaveLength(1);
    expect(loaded.assets[0]?.name).toBe("photo.png");
    expect(Array.from(loaded.assets[0]?.bytes ?? [])).toEqual([1, 2, 3, 4]);
  });

  it("rejects a file that is not a container", () => {
    expect(() => readJai(new Uint8Array([1, 2, 3]))).toThrow(JaiFormatError);
  });

  it("refuses a document from a newer schema rather than mangling it", () => {
    const store = makeSample();
    const bytes = writeJai({ ...store.state, doc: { ...store.doc, schema: 99 } });
    expect(() => readJai(bytes)).toThrow(/newer version/);
  });
});

/* -------------------------------------------------------------------- SVG */

const parseSvg = (markup: string): Element => {
  const parsed = new DOMParser().parseFromString(markup, "image/svg+xml");
  const error = parsed.getElementsByTagName("parsererror")[0];
  if (error !== undefined) throw new Error(`could not parse the SVG: ${error.textContent}`);
  return parsed.documentElement;
};

let counter = 0;
const allocId = (prefix: string): string => `${prefix}${(counter += 1)}`;

describe("SVG export", () => {
  it("writes a page sized in real units with a pixel viewBox", () => {
    const store = makeSample();
    const svg = exportSvg(store.doc, { unit: "mm" });
    expect(svg).toContain('width="210mm"');
    expect(svg).toContain('height="297mm"');
    expect(svg).toMatch(/viewBox="0 0 793\.701 1122\.52"/);
    expect(svg).toContain("<rect ");
    expect(svg).toContain("<ellipse ");
    expect(svg).toContain("<line ");
    expect(svg).toContain("<path ");
  });

  it("carries fill, stroke and transform onto each element", () => {
    const store = makeSample();
    const svg = exportSvg(store.doc);
    expect(svg).toContain('fill="#3f8ef0"');
    expect(svg).toContain('fill-opacity="0.8"');
    expect(svg).toContain('stroke-width="2"');
    expect(svg).toContain('stroke-linecap="round"');
    expect(svg).toContain('stroke-dasharray="4 2"');
    expect(svg).toMatch(/transform="matrix\(/);
  });

  it("is well-formed XML a browser will accept", () => {
    const store = makeSample();
    const root = parseSvg(exportSvg(store.doc));
    expect(root.getElementsByTagName("parsererror")).toHaveLength(0);
    expect(root.tagName.toLowerCase()).toBe("svg");
  });

  it("can export just the selection", () => {
    const store = makeSample();
    const first = allNodes(store)[0] as SceneNode;
    const svg = exportSvg(store.doc, { only: new Set([first.id]) });
    expect(svg).toContain("<rect ");
    expect(svg).not.toContain("<ellipse ");
  });
});

describe("SVG import", () => {
  it("reopens our own export with the same geometry", () => {
    const store = makeSample();
    const svg = exportSvg(store.doc);
    const result = importSvgDocument(parseSvg(svg), allocId);

    // Each layer becomes a group; our sample has one layer with four objects.
    expect(result.nodes).toHaveLength(1);
    const group = result.nodes[0] as SceneNode;
    expect(group.type).toBe("group");
    const kinds = group.type === "group" ? group.children.map((c) => c.type) : [];
    expect(kinds).toEqual(["rect", "ellipse", "line", "path"]);
    expect(result.size).toEqual({ width: 793.701, height: 1122.52 });
    expect(result.warnings).toEqual([]);
  });

  it("places an imported rect where the original was", () => {
    const store = makeSample();
    const original = allNodes(store).find((n) => n.type === "rect");
    expect(original).toBeDefined();
    const originalWorld = worldTransform(store.doc, (original as SceneNode).id);

    const result = importSvgDocument(parseSvg(exportSvg(store.doc)), allocId);
    const group = result.nodes[0] as SceneNode;
    const imported = group.type === "group" ? group.children[0] : null;
    expect(imported?.type).toBe("rect");
    // The layer group carries no transform, so the child's own transform is
    // the world transform the original had.
    expect(imported?.transform.a).toBeCloseTo(originalWorld.a, 3);
    expect(imported?.transform.e).toBeCloseTo(originalWorld.e, 3);
    expect(imported?.transform.f).toBeCloseTo(originalWorld.f, 3);
  });

  it("imports the basic shapes a third-party file uses", () => {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
        <rect x="10" y="20" width="30" height="40" fill="red"/>
        <circle cx="50" cy="50" r="10" fill="#0f0"/>
        <polygon points="0,0 10,0 10,10" fill="rgb(0,0,255)"/>
        <polyline points="0,0 5,5 10,0" stroke="black"/>
        <g transform="translate(5 5)"><line x1="0" y1="0" x2="9" y2="9" stroke="blue"/></g>
      </svg>`;
    const result = importSvgDocument(parseSvg(svg), allocId);
    expect(result.nodes.map((n) => n.type)).toEqual([
      "rect",
      "ellipse",
      "path",
      "path",
      "group",
    ]);
    const rect = result.nodes[0];
    expect(rect?.type).toBe("rect");
    expect(rect?.transform.e).toBe(10);
    expect(rect?.transform.f).toBe(20);
    if (rect?.type === "rect") {
      expect(rect.fill).toEqual({ kind: "solid", colour: "#ff0000", alpha: 1 });
    }
  });

  it("skips what it cannot do and says so", () => {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10">
        <text x="0" y="5">hello</text>
      </svg>`;
    const result = importSvgDocument(parseSvg(svg), allocId);
    expect(result.nodes).toHaveLength(0);
    expect(result.warnings.join(" ")).toContain("<text>");
  });

  it("imported shapes hit-test where they look", () => {
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 200">
        <rect x="100" y="100" width="50" height="50" fill="#123456"/>
      </svg>`;
    const result = importSvgDocument(parseSvg(svg), allocId);
    const store = new DocStore(newEditorState());
    for (const node of result.nodes) cmd.insertNode(store, node);
    expect(hitTest(store.doc, { x: 125, y: 125 }, { tolerance: 2, zoom: 1 })).not.toBeNull();
    expect(hitTest(store.doc, { x: 20, y: 20 }, { tolerance: 2, zoom: 1 })).toBeNull();
    expect(findNode(store.doc, result.nodes[0]?.id ?? "")).not.toBeNull();
  });
});

describe("SVG parsing helpers", () => {
  it("composes a transform list left to right", () => {
    const m = parseTransform("translate(10 0) scale(2)");
    // Scale applies first, then the translate — the SVG rule.
    expect(m.a).toBeCloseTo(2, 9);
    expect(m.e).toBeCloseTo(10, 9);
  });

  it("rotates about a given centre", () => {
    const m = parseTransform("rotate(90 10 10)");
    expect(m.a).toBeCloseTo(0, 9);
    expect(m.e).toBeCloseTo(20, 9);
    expect(m.f).toBeCloseTo(0, 9);
  });

  it("reads the colour forms a real file uses", () => {
    expect(parsePaint("#abc", 1)).toEqual({ kind: "solid", colour: "#aabbcc", alpha: 1 });
    expect(parsePaint("rgb(255, 128, 0)", 1)).toEqual({
      kind: "solid",
      colour: "#ff8000",
      alpha: 1,
    });
    expect(parsePaint("none", 1).kind).toBe("none");
    expect(parsePaint("url(#grad)", 1).kind).toBe("none");
  });

  it("parses absolute and relative path data", () => {
    const abs = parsePathData("M10 10 L20 20 Z");
    expect(abs.commands).toEqual([
      { k: "M", x: 10, y: 10 },
      { k: "L", x: 20, y: 20 },
      { k: "Z" },
    ]);
    const rel = parsePathData("m10 10 l10 10 z");
    expect(rel.commands).toEqual(abs.commands);
  });

  it("converts quadratics to cubics exactly", () => {
    const { commands } = parsePathData("M0 0 Q 30 0 30 30");
    expect(commands[1]).toEqual({ k: "C", x1: 20, y1: 0, x2: 30, y2: 10, x: 30, y: 30 });
  });

  it("repeats an implicit lineto after a moveto", () => {
    const { commands } = parsePathData("M0 0 10 0 20 0");
    expect(commands.map((c) => c.k)).toEqual(["M", "L", "L"]);
  });

  it("flags an arc it had to straighten", () => {
    const { approximated } = parsePathData("M0 0 A 5 5 0 0 1 10 0");
    expect(approximated).toBe(true);
  });
});
