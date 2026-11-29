import type { DrawingScale, Mat, Unit } from "@jai/geom";

/** Schema version of the in-memory document and of `.jai` on disk.
 * Bump this and add a migration in `@jai/io` for any breaking change. */
export const SCHEMA_VERSION = 1;

export type NodeId = string;

/* ------------------------------------------------------------------ paint -- */

/** No paint at all — distinct from a transparent colour, because "no fill"
 * also means "do not hit-test the interior". */
export interface NoPaint {
  readonly kind: "none";
}

/** A flat colour. `colour` is `#rrggbb`; `alpha` is 0–1 and separate so the
 * Transparency panel can move it without touching the hue. */
export interface SolidPaint {
  readonly kind: "solid";
  readonly colour: string;
  readonly alpha: number;
}

export type Paint = NoPaint | SolidPaint;

export const NO_PAINT: NoPaint = { kind: "none" };

export const solid = (colour: string, alpha = 1): SolidPaint => ({
  kind: "solid",
  colour,
  alpha,
});

export type LineCap = "butt" | "round" | "square";
export type LineJoin = "miter" | "round" | "bevel";

export interface Stroke {
  readonly paint: Paint;
  /** Width in document pixels, before the node's own transform. */
  readonly width: number;
  readonly cap: LineCap;
  readonly join: LineJoin;
  /** Dash pattern in document pixels; empty means solid. */
  readonly dash: readonly number[];
}

export const DEFAULT_STROKE: Stroke = {
  paint: { kind: "solid", colour: "#1b2026", alpha: 1 },
  width: 1,
  cap: "butt",
  join: "miter",
  dash: [],
};

/* ------------------------------------------------------------- scene nodes */

export interface NodeBase {
  readonly id: NodeId;
  readonly name: string;
  /** Local to parent. Shape geometry lives in local space; every move, scale,
   * rotate and shear is recorded here, so nothing is baked into the geometry. */
  readonly transform: Mat;
  readonly visible: boolean;
  readonly locked: boolean;
  readonly opacity: number;
}

export interface RectNode extends NodeBase {
  readonly type: "rect";
  /** Local extents, origin at (0, 0). Always positive. */
  readonly w: number;
  readonly h: number;
  /** Corner radius in local units; 0 is a plain rectangle. */
  readonly rx: number;
  readonly fill: Paint;
  readonly stroke: Stroke;
}

export interface EllipseNode extends NodeBase {
  readonly type: "ellipse";
  readonly w: number;
  readonly h: number;
  readonly fill: Paint;
  readonly stroke: Stroke;
}

export interface LineNode extends NodeBase {
  readonly type: "line";
  readonly x1: number;
  readonly y1: number;
  readonly x2: number;
  readonly y2: number;
  readonly stroke: Stroke;
}

export type PathCommand =
  | { readonly k: "M"; readonly x: number; readonly y: number }
  | { readonly k: "L"; readonly x: number; readonly y: number }
  | {
      readonly k: "C";
      readonly x1: number;
      readonly y1: number;
      readonly x2: number;
      readonly y2: number;
      readonly x: number;
      readonly y: number;
    }
  | { readonly k: "Z" };

export interface PathNode extends NodeBase {
  readonly type: "path";
  readonly commands: readonly PathCommand[];
  readonly fill: Paint;
  readonly stroke: Stroke;
  readonly fillRule: "nonzero" | "evenodd";
}

export interface GroupNode extends NodeBase {
  readonly type: "group";
  readonly children: readonly SceneNode[];
}

export type ShapeNode = RectNode | EllipseNode | LineNode | PathNode;
export type SceneNode = ShapeNode | GroupNode;
export type NodeType = SceneNode["type"];

export const isGroup = (n: SceneNode): n is GroupNode => n.type === "group";

/** Does this node type carry a fill? Lines do not. */
export const hasFill = (n: SceneNode): n is RectNode | EllipseNode | PathNode =>
  n.type === "rect" || n.type === "ellipse" || n.type === "path";

export const hasStroke = (n: SceneNode): n is ShapeNode => n.type !== "group";

/* ------------------------------------------------------- pages and layers -- */

export interface Guide {
  readonly id: string;
  readonly axis: "x" | "y";
  /** Position in document pixels, relative to the page origin. */
  readonly at: number;
}

export interface Layer {
  readonly id: string;
  readonly name: string;
  readonly visible: boolean;
  readonly locked: boolean;
  /** Back to front: `children[0]` is the bottom of the stack. */
  readonly children: readonly SceneNode[];
}

export interface Margins {
  readonly left: number;
  readonly top: number;
  readonly right: number;
  readonly bottom: number;
}

export interface Page {
  readonly id: string;
  readonly name: string;
  /** In document pixels. */
  readonly width: number;
  readonly height: number;
  readonly margins: Margins;
  readonly guides: readonly Guide[];
  readonly layers: readonly Layer[];
  readonly activeLayer: number;
}

export interface GridSettings {
  /** Spacing in document pixels. */
  readonly spacing: number;
  /** Minor divisions between major lines. */
  readonly divisions: number;
  readonly visible: boolean;
}

export interface SnapSettings {
  readonly enabled: boolean;
  readonly toGrid: boolean;
  readonly toGuides: boolean;
  readonly toObjects: boolean;
  readonly toPage: boolean;
  /** Snap radius in *screen* pixels, so it feels the same at every zoom. */
  readonly radius: number;
}

export interface Doc {
  readonly schema: number;
  readonly title: string;
  readonly units: Unit;
  readonly drawingScale: DrawingScale;
  readonly pages: readonly Page[];
  readonly activePage: number;
  readonly grid: GridSettings;
  readonly snap: SnapSettings;
  readonly guidesVisible: boolean;
  /** Monotonic id counter. Part of the document so undo/redo and reload can
   * never hand out an id that is already in use. */
  readonly nextId: number;
}

/** The full editor state the undo stack snapshots. Selection is included so
 * that undoing a delete brings the selection back with the objects. */
export interface EditorState {
  readonly doc: Doc;
  readonly selection: readonly NodeId[];
}
