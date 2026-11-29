import { IDENTITY, PAGE_SIZES, SCALE_1_1, toPx } from "@jai/geom";
import type {
  Doc,
  EditorState,
  EllipseNode,
  GroupNode,
  Layer,
  LineNode,
  Page,
  PathNode,
  RectNode,
  SceneNode,
} from "./types.js";
import { DEFAULT_STROKE, NO_PAINT, SCHEMA_VERSION, solid } from "./types.js";

/** Ids are `{prefix}{n}` with `n` drawn from `Doc.nextId`, so a document that
 * is saved and reloaded keeps producing fresh ids. */
export const makeId = (prefix: string, n: number): string => `${prefix}${n}`;

const mm = (v: number): number => toPx(v, "mm");

export interface NewDocOptions {
  title?: string;
  /** A key of `PAGE_SIZES`, or explicit millimetres. */
  size?: keyof typeof PAGE_SIZES;
  widthMm?: number;
  heightMm?: number;
  landscape?: boolean;
}

export const emptyLayer = (id: string, name: string): Layer => ({
  id,
  name,
  visible: true,
  locked: false,
  children: [],
});

export const newPage = (id: string, name: string, w: number, h: number): Page => ({
  id,
  name,
  width: w,
  height: h,
  margins: { left: mm(10), top: mm(10), right: mm(10), bottom: mm(10) },
  guides: [],
  layers: [emptyLayer(`${id}-l1`, "Layer 1")],
  activeLayer: 0,
});

export const newDoc = (opts: NewDocOptions = {}): Doc => {
  const named = PAGE_SIZES[opts.size ?? "A4"] ?? PAGE_SIZES.A4;
  const [pw, ph] = named as readonly [number, number];
  const wMm = opts.widthMm ?? pw;
  const hMm = opts.heightMm ?? ph;
  const w = mm(opts.landscape === true ? Math.max(wMm, hMm) : Math.min(wMm, hMm));
  const h = mm(opts.landscape === true ? Math.min(wMm, hMm) : Math.max(wMm, hMm));
  return {
    schema: SCHEMA_VERSION,
    title: opts.title ?? "untitled-1",
    units: "mm",
    drawingScale: SCALE_1_1,
    pages: [newPage("p1", "Page 1", w, h)],
    activePage: 0,
    grid: { spacing: mm(5), divisions: 5, visible: false },
    snap: {
      enabled: true,
      toGrid: true,
      toGuides: true,
      toObjects: true,
      toPage: true,
      radius: 7,
    },
    guidesVisible: true,
    nextId: 1,
  };
};

export const newEditorState = (opts?: NewDocOptions): EditorState => ({
  doc: newDoc(opts),
  selection: [],
});

/* ---------------------------------------------------------- node factories */

interface ShapeDefaults {
  id: string;
  name: string;
}

const base = ({ id, name }: ShapeDefaults) => ({
  id,
  name,
  transform: IDENTITY,
  visible: true,
  locked: false,
  opacity: 1,
});

export const newRect = (
  d: ShapeDefaults & { w: number; h: number; rx?: number; fill?: RectNode["fill"]; stroke?: RectNode["stroke"] },
): RectNode => ({
  ...base(d),
  type: "rect",
  w: d.w,
  h: d.h,
  rx: d.rx ?? 0,
  fill: d.fill ?? solid("#9db7e0"),
  stroke: d.stroke ?? DEFAULT_STROKE,
});

export const newEllipse = (
  d: ShapeDefaults & { w: number; h: number; fill?: EllipseNode["fill"]; stroke?: EllipseNode["stroke"] },
): EllipseNode => ({
  ...base(d),
  type: "ellipse",
  w: d.w,
  h: d.h,
  fill: d.fill ?? solid("#9db7e0"),
  stroke: d.stroke ?? DEFAULT_STROKE,
});

export const newLine = (
  d: ShapeDefaults & { x1: number; y1: number; x2: number; y2: number; stroke?: LineNode["stroke"] },
): LineNode => ({
  ...base(d),
  type: "line",
  x1: d.x1,
  y1: d.y1,
  x2: d.x2,
  y2: d.y2,
  stroke: d.stroke ?? DEFAULT_STROKE,
});

export const newPath = (
  d: ShapeDefaults & {
    commands: PathNode["commands"];
    fill?: PathNode["fill"];
    stroke?: PathNode["stroke"];
    fillRule?: PathNode["fillRule"];
  },
): PathNode => ({
  ...base(d),
  type: "path",
  commands: d.commands,
  fill: d.fill ?? NO_PAINT,
  stroke: d.stroke ?? DEFAULT_STROKE,
  fillRule: d.fillRule ?? "nonzero",
});

export const newGroup = (
  d: ShapeDefaults & { children: readonly SceneNode[] },
): GroupNode => ({
  ...base(d),
  type: "group",
  children: d.children,
});
