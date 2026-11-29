/** The `.jai` document format, version 1.
 *
 * A `.jai` file is a ZIP container:
 *
 *     document.json      the scene graph and document settings (schema below)
 *     meta.json          application and format version, timestamps
 *     assets/<id>.<ext>  embedded binaries, referenced by id from document.json
 *
 * ZIP rather than bare JSON so embedded pictures do not have to be
 * base64-inflated into the document, and so a future version can add parts
 * without older readers choking on unknown keys.
 *
 * The on-disk shape is deliberately the same as the in-memory `Doc`, with one
 * exception: matrices are stored as six-element arrays rather than objects,
 * which roughly halves the file for a drawing with many objects.
 */
import type { Doc, EditorState, Guide, Paint, PathCommand, SceneNode, Stroke } from "@jai/doc";
import { SCHEMA_VERSION } from "@jai/doc";
import type { Mat } from "@jai/geom";
import { unzipSync, zipSync, strToU8, strFromU8 } from "fflate";

export const JAI_EXTENSION = "jai";
export const FORMAT_VERSION = 1;

/** The earliest timestamp a ZIP entry can carry. */
const ZIP_EPOCH = Date.UTC(1980, 0, 1);

export interface JaiMeta {
  readonly format: "just-a-illustration";
  readonly formatVersion: number;
  readonly schema: number;
  readonly application: string;
  readonly created: string;
  readonly modified: string;
}

/** An asset embedded in the container. */
export interface JaiAsset {
  readonly id: string;
  readonly name: string;
  readonly mime: string;
  readonly bytes: Uint8Array;
}

export interface JaiBundle {
  readonly doc: Doc;
  readonly selection: readonly string[];
  readonly meta: JaiMeta;
  readonly assets: readonly JaiAsset[];
}

/* -------------------------------------------------------------- matrices -- */

type MatTuple = [number, number, number, number, number, number];

const matOut = (m: Mat): MatTuple => [m.a, m.b, m.c, m.d, m.e, m.f];

const matIn = (v: unknown): Mat => {
  if (Array.isArray(v) && v.length === 6 && v.every((n) => typeof n === "number")) {
    const t = v as MatTuple;
    return { a: t[0], b: t[1], c: t[2], d: t[3], e: t[4], f: t[5] };
  }
  // Tolerate the in-memory object shape, so a hand-written fixture still loads.
  if (typeof v === "object" && v !== null && "a" in v) {
    const o = v as Mat;
    return { a: o.a, b: o.b, c: o.c, d: o.d, e: o.e, f: o.f };
  }
  return { a: 1, b: 0, c: 0, d: 1, e: 0, f: 0 };
};

/* ------------------------------------------------------------ serialising */

type Json = Record<string, unknown>;

const nodeOut = (node: SceneNode): Json => {
  const base: Json = {
    id: node.id,
    name: node.name,
    t: matOut(node.transform),
    type: node.type,
  };
  // Defaults are omitted; a reader fills them back in. Smaller files, and the
  // document reads as a diff from "a plain object".
  if (!node.visible) base.visible = false;
  if (node.locked) base.locked = true;
  if (node.opacity !== 1) base.opacity = node.opacity;

  switch (node.type) {
    case "rect":
      return { ...base, w: node.w, h: node.h, rx: node.rx, fill: node.fill, stroke: node.stroke };
    case "ellipse":
      return { ...base, w: node.w, h: node.h, fill: node.fill, stroke: node.stroke };
    case "line":
      return {
        ...base,
        x1: node.x1,
        y1: node.y1,
        x2: node.x2,
        y2: node.y2,
        stroke: node.stroke,
      };
    case "path":
      return {
        ...base,
        commands: node.commands,
        fill: node.fill,
        stroke: node.stroke,
        fillRule: node.fillRule,
      };
    case "group":
      return { ...base, children: node.children.map(nodeOut) };
  }
};

export const docToJson = (doc: Doc): Json => ({
  schema: doc.schema,
  title: doc.title,
  units: doc.units,
  drawingScale: doc.drawingScale,
  activePage: doc.activePage,
  grid: doc.grid,
  snap: doc.snap,
  guidesVisible: doc.guidesVisible,
  nextId: doc.nextId,
  pages: doc.pages.map((page) => ({
    id: page.id,
    name: page.name,
    width: page.width,
    height: page.height,
    margins: page.margins,
    guides: page.guides,
    activeLayer: page.activeLayer,
    layers: page.layers.map((layer) => ({
      id: layer.id,
      name: layer.name,
      visible: layer.visible,
      locked: layer.locked,
      children: layer.children.map(nodeOut),
    })),
  })),
});

/* ---------------------------------------------------------- deserialising */

export class JaiFormatError extends Error {
  constructor(message: string) {
    super(message);
    this.name = "JaiFormatError";
  }
}

const num = (v: unknown, fallback: number): number =>
  typeof v === "number" && Number.isFinite(v) ? v : fallback;

const str = (v: unknown, fallback: string): string => (typeof v === "string" ? v : fallback);

const bool = (v: unknown, fallback: boolean): boolean =>
  typeof v === "boolean" ? v : fallback;

const DEFAULT_STROKE_JSON = {
  paint: { kind: "solid", colour: "#1b2026", alpha: 1 },
  width: 1,
  cap: "butt",
  join: "miter",
  dash: [] as number[],
};

const paintIn = (v: unknown): Paint => {
  if (typeof v !== "object" || v === null) return { kind: "none" };
  const o = v as Json;
  if (o.kind === "solid") {
    return {
      kind: "solid",
      colour: str(o.colour, "#000000"),
      alpha: num(o.alpha, 1),
    };
  }
  return { kind: "none" };
};

const strokeIn = (v: unknown): Stroke => {
  const o = (typeof v === "object" && v !== null ? v : DEFAULT_STROKE_JSON) as Json;
  const cap = str(o.cap, "butt");
  const join = str(o.join, "miter");
  return {
    paint: paintIn(o.paint ?? DEFAULT_STROKE_JSON.paint),
    width: num(o.width, 1),
    cap: cap === "round" || cap === "square" ? cap : "butt",
    join: join === "round" || join === "bevel" ? join : "miter",
    dash: Array.isArray(o.dash) ? o.dash.filter((n): n is number => typeof n === "number") : [],
  };
};

const nodeIn = (v: unknown): SceneNode | null => {
  if (typeof v !== "object" || v === null) return null;
  const o = v as Json;
  const base = {
    id: str(o.id, ""),
    name: str(o.name, "Object"),
    transform: matIn(o.t ?? o.transform),
    visible: bool(o.visible, true),
    locked: bool(o.locked, false),
    opacity: num(o.opacity, 1),
  };
  if (base.id === "") return null;

  switch (o.type) {
    case "rect":
      return {
        ...base,
        type: "rect",
        w: num(o.w, 0),
        h: num(o.h, 0),
        rx: num(o.rx, 0),
        fill: paintIn(o.fill),
        stroke: strokeIn(o.stroke),
      };
    case "ellipse":
      return {
        ...base,
        type: "ellipse",
        w: num(o.w, 0),
        h: num(o.h, 0),
        fill: paintIn(o.fill),
        stroke: strokeIn(o.stroke),
      };
    case "line":
      return {
        ...base,
        type: "line",
        x1: num(o.x1, 0),
        y1: num(o.y1, 0),
        x2: num(o.x2, 0),
        y2: num(o.y2, 0),
        stroke: strokeIn(o.stroke),
      };
    case "path":
      return {
        ...base,
        type: "path",
        commands: Array.isArray(o.commands) ? (o.commands as PathCommand[]) : [],
        fill: paintIn(o.fill),
        stroke: strokeIn(o.stroke),
        fillRule: o.fillRule === "evenodd" ? "evenodd" : "nonzero",
      };
    case "group":
      return {
        ...base,
        type: "group",
        children: Array.isArray(o.children)
          ? o.children.map(nodeIn).filter((n): n is SceneNode => n !== null)
          : [],
      };
    default:
      // An object type this version does not know about is dropped rather than
      // crashing the load; the user keeps the rest of their drawing.
      return null;
  }
};

export const jsonToDoc = (v: unknown): Doc => {
  if (typeof v !== "object" || v === null) throw new JaiFormatError("document.json is not an object");
  const o = v as Json;
  const schema = num(o.schema, 0);
  if (schema > SCHEMA_VERSION) {
    throw new JaiFormatError(
      `This file was written by a newer version (schema ${schema}, this build reads ${SCHEMA_VERSION}).`,
    );
  }
  const pagesIn = Array.isArray(o.pages) ? o.pages : [];
  const pages = pagesIn.map((p, i) => {
    const page = (typeof p === "object" && p !== null ? p : {}) as Json;
    const marginsRaw = (typeof page.margins === "object" && page.margins !== null
      ? page.margins
      : {}) as Json;
    const layersIn = Array.isArray(page.layers) ? page.layers : [];
    const layers = layersIn.map((l, li) => {
      const layer = (typeof l === "object" && l !== null ? l : {}) as Json;
      return {
        id: str(layer.id, `l${li + 1}`),
        name: str(layer.name, `Layer ${li + 1}`),
        visible: bool(layer.visible, true),
        locked: bool(layer.locked, false),
        children: (Array.isArray(layer.children) ? layer.children : [])
          .map(nodeIn)
          .filter((n): n is SceneNode => n !== null),
      };
    });
    return {
      id: str(page.id, `p${i + 1}`),
      name: str(page.name, `Page ${i + 1}`),
      width: num(page.width, 794),
      height: num(page.height, 1123),
      margins: {
        left: num(marginsRaw.left, 0),
        top: num(marginsRaw.top, 0),
        right: num(marginsRaw.right, 0),
        bottom: num(marginsRaw.bottom, 0),
      },
      guides: (Array.isArray(page.guides) ? page.guides : [])
        .map((g) => {
          const guide = (typeof g === "object" && g !== null ? g : {}) as Json;
          const axis: Guide["axis"] = guide.axis === "y" ? "y" : "x";
          return { id: str(guide.id, ""), axis, at: num(guide.at, 0) };
        })
        .filter((g) => g.id !== ""),
      activeLayer: num(page.activeLayer, 0),
      layers:
        layers.length > 0
          ? layers
          : [{ id: `${str(page.id, `p${i + 1}`)}-l1`, name: "Layer 1", visible: true, locked: false, children: [] }],
    };
  });

  if (pages.length === 0) throw new JaiFormatError("document.json has no pages");

  const gridRaw = (typeof o.grid === "object" && o.grid !== null ? o.grid : {}) as Json;
  const snapRaw = (typeof o.snap === "object" && o.snap !== null ? o.snap : {}) as Json;
  const scaleRaw = (typeof o.drawingScale === "object" && o.drawingScale !== null
    ? o.drawingScale
    : {}) as Json;

  // `nextId` must clear every id already in the file, or a reopened document
  // could hand out an id that is already taken.
  const highest = highestIdNumber(pages);

  return {
    schema: SCHEMA_VERSION,
    title: str(o.title, "untitled"),
    units: str(o.units, "mm") as Doc["units"],
    drawingScale: { doc: num(scaleRaw.doc, 1), real: num(scaleRaw.real, 1) },
    pages,
    activePage: Math.max(0, Math.min(pages.length - 1, num(o.activePage, 0))),
    grid: {
      spacing: num(gridRaw.spacing, 18.897),
      divisions: num(gridRaw.divisions, 5),
      visible: bool(gridRaw.visible, false),
    },
    snap: {
      enabled: bool(snapRaw.enabled, true),
      toGrid: bool(snapRaw.toGrid, true),
      toGuides: bool(snapRaw.toGuides, true),
      toObjects: bool(snapRaw.toObjects, true),
      toPage: bool(snapRaw.toPage, true),
      radius: num(snapRaw.radius, 7),
    },
    guidesVisible: bool(o.guidesVisible, true),
    nextId: Math.max(num(o.nextId, 1), highest + 1),
  };
};

const highestIdNumber = (pages: Doc["pages"]): number => {
  let max = 0;
  const check = (id: string): void => {
    const m = /(\d+)$/.exec(id);
    if (m?.[1] !== undefined) max = Math.max(max, Number(m[1]));
  };
  const walk = (nodes: readonly SceneNode[]): void => {
    for (const n of nodes) {
      check(n.id);
      if (n.type === "group") walk(n.children);
    }
  };
  for (const page of pages) {
    for (const layer of page.layers) {
      check(layer.id);
      walk(layer.children);
    }
    for (const g of page.guides) check(g.id);
  }
  return max;
};

/* ----------------------------------------------------------- the container */

export const writeJai = (
  state: EditorState,
  assets: readonly JaiAsset[] = [],
  now: () => string = () => new Date().toISOString(),
): Uint8Array => {
  const meta: JaiMeta = {
    format: "just-a-illustration",
    formatVersion: FORMAT_VERSION,
    schema: SCHEMA_VERSION,
    application: "just a... ILLUSTRATION",
    created: now(),
    modified: now(),
  };
  const files: Record<string, Uint8Array> = {
    "meta.json": strToU8(`${JSON.stringify(meta, null, 2)}\n`),
    "document.json": strToU8(`${JSON.stringify(docToJson(state.doc), null, 2)}\n`),
    "selection.json": strToU8(`${JSON.stringify(state.selection)}\n`),
  };
  for (const asset of assets) {
    files[`assets/${asset.id}`] = asset.bytes;
  }
  if (assets.length > 0) {
    files["assets/index.json"] = strToU8(
      `${JSON.stringify(
        assets.map((a) => ({ id: a.id, name: a.name, mime: a.mime })),
        null,
        2,
      )}\n`,
    );
  }
  // A fixed entry timestamp so saving the same document twice gives the same
  // bytes. ZIP cannot represent anything before 1980, so that is the epoch.
  return zipSync(files, { level: 6, mtime: ZIP_EPOCH });
};

export const readJai = (bytes: Uint8Array): JaiBundle => {
  let files: Record<string, Uint8Array>;
  try {
    files = unzipSync(bytes);
  } catch (err) {
    throw new JaiFormatError(
      `Not a .jai file, or the container is damaged (${err instanceof Error ? err.message : "unknown"}).`,
    );
  }

  const docRaw = files["document.json"];
  if (docRaw === undefined) throw new JaiFormatError("document.json is missing from the container");

  let parsed: unknown;
  try {
    parsed = JSON.parse(strFromU8(docRaw));
  } catch (err) {
    throw new JaiFormatError(
      `document.json is not valid JSON (${err instanceof Error ? err.message : "unknown"}).`,
    );
  }

  const doc = jsonToDoc(parsed);

  const metaRaw = files["meta.json"];
  const meta: JaiMeta =
    metaRaw === undefined
      ? {
          format: "just-a-illustration",
          formatVersion: FORMAT_VERSION,
          schema: doc.schema,
          application: "unknown",
          created: "",
          modified: "",
        }
      : (JSON.parse(strFromU8(metaRaw)) as JaiMeta);

  const selRaw = files["selection.json"];
  let selection: string[] = [];
  if (selRaw !== undefined) {
    try {
      const v: unknown = JSON.parse(strFromU8(selRaw));
      if (Array.isArray(v)) selection = v.filter((s): s is string => typeof s === "string");
    } catch {
      selection = [];
    }
  }

  const assetIndexRaw = files["assets/index.json"];
  const assets: JaiAsset[] = [];
  if (assetIndexRaw !== undefined) {
    const list: unknown = JSON.parse(strFromU8(assetIndexRaw));
    if (Array.isArray(list)) {
      for (const entry of list) {
        const e = entry as { id?: string; name?: string; mime?: string };
        const bytesFor = e.id === undefined ? undefined : files[`assets/${e.id}`];
        if (e.id === undefined || bytesFor === undefined) continue;
        assets.push({
          id: e.id,
          name: e.name ?? e.id,
          mime: e.mime ?? "application/octet-stream",
          bytes: bytesFor,
        });
      }
    }
  }

  return { doc, selection, meta, assets };
};

/** Does this look like a `.jai` container? Checks the ZIP magic. */
export const looksLikeJai = (bytes: Uint8Array): boolean =>
  bytes.length > 4 && bytes[0] === 0x50 && bytes[1] === 0x4b;
