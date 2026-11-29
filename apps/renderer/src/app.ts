import type { EditorState, Paint } from "@jai/doc";
import type { Unit } from "@jai/geom";
import { DEFAULT_PALETTE, DocStore, cmd, newEditorState, solid } from "@jai/doc";
import type { Viewport } from "@jai/render";
import { fitRect, newViewport, pageRect } from "@jai/render";
import type { Theme } from "@jai/render";
import { cssVar } from "./ui/dom.js";

/** Things the chrome listens to that are not part of the document.
 * Document changes come through `store.subscribe` instead. */
export type UiEvent =
  | "tool"
  | "viewport"
  | "layout"
  | "paint"
  | "hint"
  | "theme"
  | "title"
  | "status";

export type UiListener = (ev: UiEvent) => void;

export interface Prefs {
  /** Show the hint bar (UI spec §2.2: collapsible from Preferences). */
  hintBar: boolean;
  rulers: boolean;
  standardToolbar: boolean;
  margins: boolean;
  theme: "light" | "dark";
  /** Pointer tolerance in screen pixels. */
  pickTolerance: number;
  /** Marquee behaviour: enclose fully, or take anything touched. */
  marqueeTouch: boolean;
  /** Click inside an unfilled shape selects it. */
  selectUnfilledInterior: boolean;
}

export const DEFAULT_PREFS: Prefs = {
  hintBar: true,
  rulers: true,
  standardToolbar: true,
  margins: true,
  theme: "light",
  pickTolerance: 4,
  marqueeTouch: false,
  selectUnfilledInterior: false,
};

/** Which of the line/fill pair the Colour panel is editing. */
export type PaintTarget = "fill" | "line";

export class App {
  readonly store: DocStore;
  viewport: Viewport = newViewport();
  prefs: Prefs = { ...DEFAULT_PREFS };

  /** The tool the canvas is currently driven by. */
  activeTool = "pointer";
  /** Last member chosen in each flyout group, so the group button remembers. */
  readonly flyoutChoice = new Map<string, string>();

  /** The default appearance new objects get, and what the Colour panel edits
   * when nothing is selected. */
  fill: Paint = solid("#9db7e0");
  line: Paint = solid("#1b2026");
  lineWidth = 1;
  paintTarget: PaintTarget = "fill";
  palette: string[] = [...DEFAULT_PALETTE];
  recent: string[] = [];

  /** Ruler origin offset in document pixels; "Set Origin Here" moves it. */
  originX = 0;
  originY = 0;

  /** The Rotate tool's pivot, in document space. `null` means "the selection's
   * own centre", which is the default the Reset Centre button returns to. */
  rotationCentre: { x: number; y: number } | null = null;

  /** Per-tool option values, persisted for the session (UI spec §6.4).
   * Keyed by tool id, then control label. */
  readonly #toolOpts = new Map<string, Map<string, string | number | boolean>>();

  /** Transient hint-bar state. */
  hoverHint: string | null = null;
  toolHint = "";
  statusMessage = "";

  /** Path of the file the document came from, once saving exists. */
  filePath: string | null = null;

  #listeners = new Set<UiListener>();
  #statusTimer: number | null = null;

  constructor(initial: EditorState = newEditorState()) {
    this.store = new DocStore(initial);
  }

  on(fn: UiListener): () => void {
    this.#listeners.add(fn);
    return () => this.#listeners.delete(fn);
  }

  emit(ev: UiEvent): void {
    for (const fn of [...this.#listeners]) fn(ev);
  }

  /* -------------------------------------------------------------- tools -- */

  setTool(id: string): void {
    if (this.activeTool === id) return;
    this.activeTool = id;
    this.emit("tool");
  }

  /** Record a flyout member choice and activate it. */
  chooseFlyoutMember(groupId: string, memberId: string): void {
    this.flyoutChoice.set(groupId, memberId);
    this.setTool(memberId);
  }

  /* ------------------------------------------------------- tool options -- */

  /** Overloaded rather than generic so a string fallback widens to `string`;
   * a generic would pin the type to the literal and make every comparison
   * against another value look impossible to the compiler. */
  opt(tool: string, key: string, fallback: string): string;
  opt(tool: string, key: string, fallback: number): number;
  opt(tool: string, key: string, fallback: boolean): boolean;
  opt(
    tool: string,
    key: string,
    fallback: string | number | boolean,
  ): string | number | boolean {
    const v = this.#toolOpts.get(tool)?.get(key);
    return v === undefined ? fallback : v;
  }

  setOpt(tool: string, key: string, value: string | number | boolean): void {
    let bag = this.#toolOpts.get(tool);
    if (bag === undefined) {
      bag = new Map();
      this.#toolOpts.set(tool, bag);
    }
    bag.set(key, value);
    this.emit("tool");
  }

  /* ----------------------------------------------------------- viewport -- */

  /** True once the user has chosen a zoom of their own. Until then the page
   * stays fitted, so a window that the desktop maximises after launch still
   * opens showing the whole page. */
  #userChoseZoom = false;
  #fitting = false;

  get followsWindowSize(): boolean {
    return !this.#userChoseZoom;
  }

  setViewport(vp: Viewport): void {
    if (vp === this.viewport) return;
    if (!this.#fitting && vp.zoom !== this.viewport.zoom) this.#userChoseZoom = true;
    this.viewport = vp;
    this.emit("viewport");
  }

  fitPage(marginPx = 24): void {
    const page = this.store.doc.pages[this.store.doc.activePage];
    if (page === undefined) return;
    this.#fitting = true;
    this.setViewport(fitRect(this.viewport, pageRect(page), marginPx));
    this.#fitting = false;
  }

  setRotationCentre(at: { x: number; y: number } | null): void {
    this.rotationCentre = at;
    this.emit("tool");
  }

  /* -------------------------------------------------------------- paint -- */

  /** Set one half of the line/fill pair, applying it to the selection if there
   * is one. Everything goes through the command stack. */
  setPaint(target: PaintTarget, paint: Paint): void {
    if (target === "fill") this.fill = paint;
    else this.line = paint;
    if (paint.kind === "solid") this.noteRecent(paint.colour);
    if (this.store.selection.length > 0) {
      if (target === "fill") cmd.setFill(this.store, paint);
      else cmd.setStrokePaint(this.store, paint);
    }
    this.emit("paint");
  }

  setLineWidth(width: number): void {
    this.lineWidth = Math.max(0, width);
    if (this.store.selection.length > 0) cmd.setStrokeWidth(this.store, this.lineWidth);
    this.emit("paint");
  }

  swapPaints(): void {
    const f = this.fill;
    this.fill = this.line;
    this.line = f;
    if (this.store.selection.length > 0) {
      cmd.setFill(this.store, this.fill, "Swap line and fill");
      cmd.setStrokePaint(this.store, this.line, "Swap line and fill");
    }
    this.emit("paint");
  }

  noteRecent(colour: string): void {
    this.recent = [colour, ...this.recent.filter((c) => c !== colour)].slice(0, 12);
  }

  /* --------------------------------------------------------------- hint -- */

  setHoverHint(text: string | null): void {
    if (this.hoverHint === text) return;
    this.hoverHint = text;
    this.emit("hint");
  }

  setToolHint(text: string): void {
    if (this.toolHint === text) return;
    this.toolHint = text;
    this.emit("hint");
  }

  /** A transient note in the right-hand status slot, cleared after 4s
   * (UI spec §12.6). */
  flash(message: string): void {
    this.statusMessage = message;
    this.emit("hint");
    if (this.#statusTimer !== null) window.clearTimeout(this.#statusTimer);
    this.#statusTimer = window.setTimeout(() => {
      this.statusMessage = "";
      this.emit("hint");
    }, 4000);
  }

  /* -------------------------------------------------------------- units -- */

  get units(): Unit {
    return this.store.doc.units;
  }

  /* -------------------------------------------------------------- theme -- */

  setTheme(theme: Prefs["theme"]): void {
    this.prefs.theme = theme;
    document.documentElement.dataset.theme = theme;
    this.emit("theme");
  }

  /** Read the canvas colours out of CSS so the renderer needs no palette of
   * its own and dark mode is a single attribute flip. */
  readTheme(): Theme {
    return {
      pasteboard: cssVar("--pasteboard", "#8d959e"),
      page: cssVar("--page", "#ffffff"),
      pageShadow: cssVar("--page-shadow", "rgba(0,0,0,.28)"),
      marginLine: cssVar("--margin-line", "#9db7e0"),
      grid: cssVar("--grid", "#dfe4e9"),
      gridMajor: cssVar("--grid-major", "#ced4da"),
      guide: cssVar("--guide", "#d8453c"),
      guideDynamic: cssVar("--guide-dynamic", "#1f9e8a"),
      selection: cssVar("--selection", "#2f6fd0"),
      handleFill: cssVar("--handle-fill", "#ffffff"),
      handleStroke: cssVar("--handle-stroke", "#2f6fd0"),
      accent: cssVar("--accent", "#2f6fd0"),
      text: cssVar("--text", "#1b2026"),
      textFaint: cssVar("--text-faint", "#929ca8"),
      surfaceSunken: cssVar("--surface-sunken", "#e8ebee"),
      border: cssVar("--border", "#ced4da"),
    };
  }

  /* ---------------------------------------------------------- shortcuts -- */

  get documentTitle(): string {
    return `${this.store.doc.title}${this.store.isDirty ? " •" : ""}`;
  }
}
