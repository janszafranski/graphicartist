import type { Vec2 } from "@jai/geom";
import type { SnapResult, Theme, Viewport } from "@jai/render";
import type { Ctx2D } from "@jai/render";
import type { App } from "../app.js";

export interface ToolEvent {
  readonly app: App;
  /** Pointer position in document space. */
  readonly doc: Vec2;
  /** Pointer position in CSS pixels inside the canvas. */
  readonly screen: Vec2;
  readonly shift: boolean;
  readonly alt: boolean;
  readonly ctrl: boolean;
  readonly button: number;
  readonly viewport: Viewport;
  /** Snap a point against the document's targets, honouring Alt. */
  snap(p: Vec2, exclude?: ReadonlySet<string>): SnapResult;
  requestRender(): void;
  setDynamicGuides(lines: SnapResult["lines"]): void;
}

export interface Tool {
  readonly id: string;
  /** The hint bar line, which may change during an operation (§12.6). */
  hint(app: App, dragging: boolean): string;
  /** CSS cursor for the current position. */
  cursor?(ev: ToolEvent): string;
  onPointerDown?(ev: ToolEvent): void;
  onPointerMove?(ev: ToolEvent): void;
  onPointerUp?(ev: ToolEvent): void;
  onDoubleClick?(ev: ToolEvent): void;
  onKeyDown?(key: string, ev: { app: App; shift: boolean; alt: boolean; ctrl: boolean }): boolean;
  /** Extra overlay drawing, in device pixels. */
  draw?(ctx: Ctx2D, app: App, vp: Viewport, theme: Theme, dpr: number): void;
  /** True while a gesture is in progress, so the host knows to keep capturing. */
  isDragging?(): boolean;
  /** Called when the tool is deselected mid-gesture. */
  cancel?(app: App): void;
}
