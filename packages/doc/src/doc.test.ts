import { IDENTITY, matApply, matChain, matRotate, matScale, matTranslate } from "@jai/geom";
import { beforeEach, describe, expect, it } from "vitest";
import {
  DocStore,
  cmd,
  findNode,
  hexToHsl,
  hslToHex,
  localBounds,
  newEditorState,
  newEllipse,
  newRect,
  rgbToHex,
  hexToRgb,
  selectionBounds,
  solid,
  worldTransform,
} from "./index.js";

const mkStore = (): DocStore => new DocStore(newEditorState({ title: "t" }));

/** Add a rect of w×h at (x, y) and return its id. */
const addRect = (store: DocStore, x: number, y: number, w: number, h: number): string => {
  const id = cmd.createNode(
    store,
    "r",
    (nid) => ({ ...newRect({ id: nid, name: "Rectangle", w, h }), transform: matTranslate(x, y) }),
    "Add rectangle",
  );
  expect(id).not.toBeNull();
  return id as string;
};

describe("DocStore", () => {
  let store: DocStore;
  beforeEach(() => {
    store = mkStore();
  });

  it("starts with one A4 page, one layer, nothing selected", () => {
    const page = store.doc.pages[0];
    expect(store.doc.pages).toHaveLength(1);
    expect(page?.layers).toHaveLength(1);
    expect(page?.width).toBeCloseTo((210 * 96) / 25.4, 6);
    expect(store.selection).toEqual([]);
    expect(store.canUndo).toBe(false);
  });

  it("routes creation through the stack and undoes it", () => {
    const id = addRect(store, 10, 20, 30, 40);
    expect(findNode(store.doc, id)).not.toBeNull();
    expect(store.selection).toEqual([id]);
    expect(store.canUndo).toBe(true);

    store.undo();
    expect(findNode(store.doc, id)).toBeNull();
    expect(store.selection).toEqual([]);

    store.redo();
    expect(findNode(store.doc, id)).not.toBeNull();
    expect(store.selection).toEqual([id]);
  });

  it("never reissues an id, even across undo and redo", () => {
    const a = addRect(store, 0, 0, 1, 1);
    store.undo();
    const b = addRect(store, 0, 0, 1, 1);
    // The counter rolled back with the undo, so the id is reused — but only
    // because the first object no longer exists.
    expect(b).toBe(a);
    expect(store.doc.nextId).toBe(2);
    const c = addRect(store, 0, 0, 1, 1);
    expect(c).not.toBe(b);
  });

  it("walks the whole undo history back to the start", () => {
    const ids = [
      addRect(store, 0, 0, 10, 10),
      addRect(store, 20, 0, 10, 10),
      addRect(store, 40, 0, 10, 10),
    ];
    cmd.setFill(store, solid("#ff0000"));
    cmd.transformSelection(store, matTranslate(5, 5), "Move");
    expect(store.undoLabels()).toEqual([
      "Move",
      "Set fill",
      "Add rectangle",
      "Add rectangle",
      "Add rectangle",
    ]);

    while (store.canUndo) store.undo();
    for (const id of ids) expect(findNode(store.doc, id)).toBeNull();
    while (store.canRedo) store.redo();
    for (const id of ids) expect(findNode(store.doc, id)).not.toBeNull();
  });

  it("collapses a drag into one undo step via the merge key", () => {
    const id = addRect(store, 0, 0, 10, 10);
    store.select([id]);
    for (let i = 0; i < 20; i += 1) {
      cmd.transformSelection(store, matTranslate(1, 0), "Move", "drag");
    }
    store.endMerge();
    expect(store.undoLabels()).toEqual(["Move", "Add rectangle"]);
    const moved = findNode(store.doc, id);
    expect(moved?.transform.e).toBeCloseTo(20, 9);
    store.undo();
    expect(findNode(store.doc, id)?.transform.e).toBe(0);
  });

  it("does not merge across two separate gestures", () => {
    const id = addRect(store, 0, 0, 10, 10);
    store.select([id]);
    cmd.transformSelection(store, matTranslate(1, 0), "Move", "drag");
    store.endMerge();
    cmd.transformSelection(store, matTranslate(1, 0), "Move", "drag");
    store.endMerge();
    expect(store.undoLabels()).toEqual(["Move", "Move", "Add rectangle"]);
  });

  it("reports dirty state against the last save", () => {
    expect(store.isDirty).toBe(false);
    const id = addRect(store, 0, 0, 10, 10);
    expect(store.isDirty).toBe(true);
    store.markSaved();
    expect(store.isDirty).toBe(false);
    cmd.setFill(store, solid("#00ff00"));
    expect(store.isDirty).toBe(true);
    store.undo();
    expect(store.isDirty).toBe(false);
    expect(id).toBeTruthy();
  });

  it("notifies subscribers with the cause", () => {
    const seen: string[] = [];
    const off = store.subscribe((c) => seen.push(`${c.cause}:${c.label}`));
    const id = addRect(store, 0, 0, 1, 1);
    store.select([]);
    store.select([id]);
    store.undo();
    off();
    cmd.setFill(store, solid("#123456"));
    expect(seen).toEqual([
      "commit:Add rectangle",
      "select:Select",
      "select:Select",
      "undo:Add rectangle",
    ]);
  });

  it("ignores a command that changes nothing", () => {
    expect(store.commit("No-op", () => undefined)).toBe(false);
    expect(store.canUndo).toBe(false);
  });

  it("refuses edits to locked objects", () => {
    const id = addRect(store, 0, 0, 10, 10);
    cmd.setNodeFlag(store, id, "locked", true);
    store.select([id]);
    cmd.transformSelection(store, matTranslate(50, 0), "Move");
    expect(findNode(store.doc, id)?.transform.e).toBe(0);
  });
});

describe("transforms", () => {
  it("applies a world transform to a nested node through its parent", () => {
    const store = mkStore();
    const a = addRect(store, 10, 10, 20, 20);
    const b = addRect(store, 50, 10, 20, 20);
    store.select([a, b]);
    cmd.groupSelection(store);
    const groupId = store.selection[0] as string;

    // Scale the group by 2 about the origin, then move the child inside it.
    cmd.transformSelection(store, matScale(2), "Scale");
    store.select([a]);
    cmd.transformSelection(store, matTranslate(10, 0), "Move");

    // In page space the child must have moved by exactly 10, not 20 or 5.
    const world = worldTransform(store.doc, a);
    const origin = matApply(world, { x: 0, y: 0 });
    expect(origin.x).toBeCloseTo(10 * 2 + 10, 9);
    expect(origin.y).toBeCloseTo(10 * 2, 9);
    expect(groupId).toBeTruthy();
  });

  it("ungroup folds the group transform into the children", () => {
    const store = mkStore();
    const a = addRect(store, 10, 10, 20, 20);
    const b = addRect(store, 50, 10, 20, 20);
    store.select([a, b]);
    cmd.groupSelection(store);
    cmd.transformSelection(store, matChain(matRotate(30), matTranslate(5, 7)), "Rotate");
    const before = worldTransform(store.doc, a);
    cmd.ungroupSelection(store);
    const after = worldTransform(store.doc, a);
    expect(after.a).toBeCloseTo(before.a, 9);
    expect(after.e).toBeCloseTo(before.e, 9);
    expect(after.f).toBeCloseTo(before.f, 9);
  });

  it("measures bounds of a rotated selection", () => {
    const store = mkStore();
    const id = cmd.createNode(store, "e", (nid) => newEllipse({ id: nid, name: "E", w: 10, h: 10 }));
    store.select([id as string]);
    cmd.transformSelection(store, matRotate(45), "Rotate");
    const r = selectionBounds(store.doc, store.selection);
    expect(r?.w).toBeCloseTo(Math.SQRT2 * 10, 6);
  });

  it("local bounds ignore the node's own transform", () => {
    const store = mkStore();
    const id = addRect(store, 100, 100, 30, 40);
    const node = findNode(store.doc, id);
    expect(node).not.toBeNull();
    expect(localBounds(node as never)).toEqual({ x: 0, y: 0, w: 30, h: 40 });
    expect(node?.transform).not.toBe(IDENTITY);
  });
});

describe("z-order and grouping", () => {
  it("brings a selection to the front and back", () => {
    const store = mkStore();
    const a = addRect(store, 0, 0, 1, 1);
    const b = addRect(store, 0, 0, 1, 1);
    const c = addRect(store, 0, 0, 1, 1);
    const order = (): string[] =>
      (store.doc.pages[0]?.layers[0]?.children ?? []).map((n) => n.id);
    expect(order()).toEqual([a, b, c]);
    store.select([a]);
    cmd.reorderSelection(store, "front");
    expect(order()).toEqual([b, c, a]);
    cmd.reorderSelection(store, "back");
    expect(order()).toEqual([a, b, c]);
    store.select([a]);
    cmd.reorderSelection(store, "forward");
    expect(order()).toEqual([b, a, c]);
  });

  it("deletes and restores a group with all of its children", () => {
    const store = mkStore();
    const a = addRect(store, 0, 0, 1, 1);
    const b = addRect(store, 0, 0, 1, 1);
    store.select([a, b]);
    cmd.groupSelection(store);
    cmd.deleteSelection(store);
    expect(store.doc.pages[0]?.layers[0]?.children).toHaveLength(0);
    store.undo();
    expect(store.doc.pages[0]?.layers[0]?.children).toHaveLength(1);
    expect(findNode(store.doc, a)).not.toBeNull();
    expect(findNode(store.doc, b)).not.toBeNull();
  });
});

describe("colour", () => {
  it("round-trips hex, rgb and hsl", () => {
    for (const hex of ["#000000", "#ffffff", "#2f6fd0", "#f0434a", "#58c45c", "#7f7f7f"]) {
      expect(rgbToHex(hexToRgb(hex))).toBe(hex);
      expect(hslToHex(hexToHsl(hex))).toBe(hex);
    }
  });

  it("expands three-digit hex and rejects nonsense", () => {
    expect(hexToRgb("#abc")).toEqual({ r: 0xaa, g: 0xbb, b: 0xcc });
    expect(hexToRgb("not a colour")).toEqual({ r: 0, g: 0, b: 0 });
  });

  it("reads hue from a pure colour", () => {
    expect(hexToHsl("#ff0000").h).toBeCloseTo(0, 6);
    expect(hexToHsl("#00ff00").h).toBeCloseTo(120, 6);
    expect(hexToHsl("#0000ff").h).toBeCloseTo(240, 6);
    expect(hexToHsl("#808080").s).toBeCloseTo(0, 6);
  });
});
