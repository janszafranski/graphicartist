/** The application's command table, keyed by the ids the menu spec generates.
 *
 * `spec.menus` gives every menu item a stable id, so the menu bar is built
 * from the spec and looks each item up here. An item with no entry renders
 * greyed out rather than missing — UI spec §6.3's "disabled, not removed",
 * applied to the menus as well.
 */
import { cmd, newEditorState, selectionBounds } from "@jai/doc";
import type { Unit } from "@jai/geom";
import { ALL_UNITS, matRotate, matScale, matTranslate, matChain, toPx } from "@jai/geom";
import { centreOn, fitRect, fitWidth, pageRect, zoomStep } from "@jai/render";
import type { App } from "./app.js";
import {
  exportPngFile,
  exportSvgFile,
  importSvgFile,
  openDocument,
  saveDocument,
} from "./files.js";
import { spec } from "./spec.js";

export interface Action {
  readonly id: string;
  readonly label: string;
  /** Accelerator text shown right-aligned in the menu. */
  readonly shortcut?: string;
  run(app: App): void;
  enabled?(app: App): boolean;
  checked?(app: App): boolean;
}

const actions = new Map<string, Action>();

const define = (a: Action): void => {
  actions.set(a.id, a);
};

export const actionById = (id: string): Action | undefined => actions.get(id);

/** Rotate the selection about its own centre, which is what the Arrange
 * commands mean by "rotate" (as opposed to the Rotate tool's free pivot). */
const rotateSelection = (app: App, degrees: number): void => {
  const bounds = selectionBoundsOf(app);
  if (bounds === null) return;
  const cx = bounds.x + bounds.w / 2;
  const cy = bounds.y + bounds.h / 2;
  cmd.transformSelection(
    app.store,
    matChain(matTranslate(-cx, -cy), matRotate(degrees), matTranslate(cx, cy)),
    `Rotate ${degrees}°`,
  );
};

const flipSelection = (app: App, axis: "h" | "v"): void => {
  const bounds = selectionBoundsOf(app);
  if (bounds === null) return;
  const cx = bounds.x + bounds.w / 2;
  const cy = bounds.y + bounds.h / 2;
  cmd.transformSelection(
    app.store,
    matChain(
      matTranslate(-cx, -cy),
      axis === "h" ? matScale(-1, 1) : matScale(1, -1),
      matTranslate(cx, cy),
    ),
    axis === "h" ? "Flip Horizontal" : "Flip Vertical",
  );
};

const selectionBoundsOf = (app: App) => selectionBounds(app.store.doc, app.store.selection);

const hasSelection = (app: App): boolean => app.store.selection.length > 0;

/* -------------------------------------------------------------------- File */

define({
  id: "file/new/drawing",
  label: "Drawing",
  shortcut: "Ctrl+N",
  run: (app) => {
    app.store.load(newEditorState());
    app.filePath = null;
    app.fitPage();
    app.flash("New drawing");
  },
});

for (const id of ["stopframe-animation", "keyframe-animation", "presentation"] as const) {
  define({
    id: `file/new/${id}`,
    label: id,
    run: (app) => app.flash("Document modes arrive in a later phase"),
    enabled: () => false,
  });
}

define({
  id: "file/open",
  label: "Open…",
  shortcut: "Ctrl+O",
  run: (app) => void openDocument(app),
});

define({
  id: "file/save",
  label: "Save",
  shortcut: "Ctrl+S",
  run: (app) => void saveDocument(app, false),
});

define({
  id: "file/save-as",
  label: "Save As…",
  shortcut: "Ctrl+Shift+S",
  run: (app) => void saveDocument(app, true),
});

define({
  id: "file/import/svg",
  label: "SVG",
  run: (app) => void importSvgFile(app),
});

define({
  id: "file/export/picture",
  label: "Picture…",
  run: (app) => void exportPngFile(app, { dpi: 300, transparent: false }),
});

define({
  id: "file/export/svg",
  label: "SVG…",
  run: (app) => void exportSvgFile(app, "page"),
});

define({
  id: "file/export/selection",
  label: "Selection…",
  run: (app) => void exportSvgFile(app, "selection"),
  enabled: hasSelection,
});

define({
  id: "file/close",
  label: "Close",
  run: (app) => {
    app.store.load(newEditorState());
    app.filePath = null;
    app.fitPage();
  },
});

/* -------------------------------------------------------------------- Edit */

define({
  id: "edit/undo",
  label: "Undo",
  shortcut: "Ctrl+Z",
  run: (app) => {
    app.store.undo();
  },
  enabled: (app) => app.store.canUndo,
});

define({
  id: "edit/redo",
  label: "Redo",
  shortcut: "Ctrl+Y",
  run: (app) => {
    app.store.redo();
  },
  enabled: (app) => app.store.canRedo,
});

define({
  id: "edit/delete",
  label: "Delete",
  shortcut: "Del",
  run: (app) => cmd.deleteSelection(app.store),
  enabled: hasSelection,
});

define({
  id: "edit/select-all",
  label: "Select All",
  shortcut: "Ctrl+A",
  run: (app) => cmd.selectAll(app.store),
});

define({
  id: "edit/deselect",
  label: "Deselect",
  shortcut: "Ctrl+Shift+A",
  run: (app) => cmd.selectNone(app.store),
  enabled: hasSelection,
});

define({
  id: "edit/invert-selection",
  label: "Invert Selection",
  run: (app) => cmd.invertSelection(app.store),
});

/* -------------------------------------------------------------------- View */

define({
  id: "view/zoom-in",
  label: "Zoom In",
  shortcut: "Ctrl++",
  run: (app) => app.setViewport(zoomStep(app.viewport, 1)),
});

define({
  id: "view/zoom-out",
  label: "Zoom Out",
  shortcut: "Ctrl+-",
  run: (app) => app.setViewport(zoomStep(app.viewport, -1)),
});

define({
  id: "view/fit-page",
  label: "Fit Page",
  shortcut: "Ctrl+0",
  run: (app) => app.fitPage(),
});

define({
  id: "view/fit-width",
  label: "Fit Width",
  run: (app) => {
    const page = app.store.doc.pages[app.store.doc.activePage];
    if (page !== undefined) app.setViewport(fitWidth(app.viewport, pageRect(page)));
  },
});

define({
  id: "view/actual-size",
  label: "Actual Size",
  shortcut: "Ctrl+1",
  run: (app) => {
    const page = app.store.doc.pages[app.store.doc.activePage];
    if (page !== undefined) app.setViewport(centreOn(app.viewport, pageRect(page), 1));
  },
});

define({
  id: "view/zoom-to-selection",
  label: "Zoom to Selection",
  run: (app) => {
    const b = selectionBoundsOf(app);
    if (b !== null) app.setViewport(fitRect(app.viewport, b, 40));
  },
  enabled: hasSelection,
});

define({
  id: "view/rulers",
  label: "Rulers",
  run: (app) => {
    app.prefs.rulers = !app.prefs.rulers;
    app.emit("layout");
  },
  checked: (app) => app.prefs.rulers,
});

define({
  id: "view/grid",
  label: "Grid",
  run: (app) => cmd.setGrid(app.store, { visible: !app.store.doc.grid.visible }),
  checked: (app) => app.store.doc.grid.visible,
});

define({
  id: "view/guides",
  label: "Guides",
  run: (app) => cmd.setGuidesVisible(app.store, !app.store.doc.guidesVisible),
  checked: (app) => app.store.doc.guidesVisible,
});

define({
  id: "view/margins",
  label: "Margins",
  run: (app) => {
    app.prefs.margins = !app.prefs.margins;
    app.emit("layout");
  },
  checked: (app) => app.prefs.margins,
});

define({
  id: "view/snap-to-grid",
  label: "Snap to Grid",
  run: (app) => cmd.setSnap(app.store, { toGrid: !app.store.doc.snap.toGrid }),
  checked: (app) => app.store.doc.snap.toGrid,
});

define({
  id: "view/snap-to-guides",
  label: "Snap to Guides",
  run: (app) => cmd.setSnap(app.store, { toGuides: !app.store.doc.snap.toGuides }),
  checked: (app) => app.store.doc.snap.toGuides,
});

define({
  id: "view/snap-to-objects",
  label: "Snap to Objects",
  run: (app) => cmd.setSnap(app.store, { toObjects: !app.store.doc.snap.toObjects }),
  checked: (app) => app.store.doc.snap.toObjects,
});

define({
  id: "view/hint-bar",
  label: "Hint Bar",
  run: (app) => {
    app.prefs.hintBar = !app.prefs.hintBar;
    app.emit("layout");
  },
  checked: (app) => app.prefs.hintBar,
});

/* ----------------------------------------------------------------- Arrange */

const ORDER = [
  ["bring-to-front", "front", "Bring to Front", "Ctrl+Shift+]"],
  ["forward-one", "forward", "Forward One", "Ctrl+]"],
  ["back-one", "backward", "Back One", "Ctrl+["],
  ["send-to-back", "back", "Send to Back", "Ctrl+Shift+["],
] as const;

for (const [id, where, label, shortcut] of ORDER) {
  define({
    id: `arrange/${id}`,
    label,
    shortcut,
    run: (app) => cmd.reorderSelection(app.store, where),
    enabled: hasSelection,
  });
}

define({
  id: "arrange/group",
  label: "Group",
  shortcut: "Ctrl+G",
  run: (app) => cmd.groupSelection(app.store),
  enabled: (app) => app.store.selection.length > 1,
});

define({
  id: "arrange/ungroup",
  label: "Ungroup",
  shortcut: "Ctrl+Shift+G",
  run: (app) => cmd.ungroupSelection(app.store),
  enabled: hasSelection,
});

for (const [id, deg] of [
  ["90-left", -90],
  ["90-right", 90],
  ["180", 180],
  ["30", 30],
  ["45", 45],
  ["60", 60],
] as const) {
  define({
    id: `arrange/rotate/${id}`,
    label: `${deg}°`,
    run: (app) => rotateSelection(app, deg),
    enabled: hasSelection,
  });
}

define({
  id: "arrange/flip/horizontal",
  label: "Horizontal",
  run: (app) => flipSelection(app, "h"),
  enabled: hasSelection,
});

define({
  id: "arrange/flip/vertical",
  label: "Vertical",
  run: (app) => flipSelection(app, "v"),
  enabled: hasSelection,
});

define({
  id: "arrange/lock",
  label: "Lock",
  run: (app) => {
    for (const id of app.store.selection) cmd.setNodeFlag(app.store, id, "locked", true);
  },
  enabled: hasSelection,
});

/* ------------------------------------------------------------------- Tools */

for (const unit of ALL_UNITS) {
  define({
    id: `tools/measurement-units/${unit}`,
    label: unit,
    run: (app) => cmd.setUnits(app.store, unit),
    checked: (app) => app.store.doc.units === unit,
  });
}

define({
  id: "tools/options",
  label: "Options…",
  run: (app) => app.emit("status"),
});

define({
  id: "tools/drawing-scale",
  label: "Drawing Scale…",
  run: (app) => app.emit("status"),
});

/* ------------------------------------------------------------------ Insert */

define({
  id: "insert/layer",
  label: "Layer",
  run: (app) => cmd.addLayer(app.store),
});

/* -------------------------------------------------------------------- Help */

define({
  id: "help/keyboard-shortcuts",
  label: "Keyboard Shortcuts…",
  run: (app) => app.flash("Keyboard shortcuts: see the tooltips for now"),
});

/* ------------------------------------------------------------- the toolbar */

/** Standard-toolbar label → action id (UI spec §4). The toolbar is fixed, so
 * this is a lookup rather than anything cleverer. */
export const STANDARD_TOOLBAR_ACTIONS: Readonly<Record<string, string>> = {
  New: "file/new/drawing",
  Open: "file/open",
  Save: "file/save",
  Print: "file/print",
  "Publish PDF": "file/publish-pdf",
  Export: "file/export/picture",
  Cut: "edit/cut",
  Copy: "edit/copy",
  Paste: "edit/paste",
  Undo: "edit/undo",
  Redo: "edit/redo",
  "Bring to Front": "arrange/bring-to-front",
  "Send to Back": "arrange/send-to-back",
  "Rotate Left 90°": "arrange/rotate/90-left",
  "Rotate Right 90°": "arrange/rotate/90-right",
  Group: "arrange/group",
  Ungroup: "arrange/ungroup",
  Overlays: "view/overlays",
  Options: "tools/options",
};

/** Keyboard accelerators, derived from the actions that declare one plus the
 * tool shortcuts from the Drawing toolbar spec. */
export interface Accelerator {
  readonly key: string;
  readonly ctrl: boolean;
  readonly shift: boolean;
  readonly alt: boolean;
  readonly actionId?: string;
  readonly toolId?: string;
}

const parseShortcut = (s: string): Omit<Accelerator, "actionId" | "toolId"> | null => {
  const parts = s.split("+").map((p) => p.trim());
  const key = parts[parts.length - 1];
  if (key === undefined || key === "") return null;
  return {
    key: key.toLowerCase(),
    ctrl: parts.includes("Ctrl"),
    shift: parts.includes("Shift"),
    alt: parts.includes("Alt"),
  };
};

export const accelerators = (): Accelerator[] => {
  const out: Accelerator[] = [];
  for (const a of actions.values()) {
    if (a.shortcut === undefined) continue;
    const parsed = parseShortcut(a.shortcut);
    if (parsed !== null) out.push({ ...parsed, actionId: a.id });
  }
  for (const t of spec.drawingToolbar) {
    if (t.kind !== "tool" || t.id === undefined || t.key === undefined || t.key === null) continue;
    const parsed = parseShortcut(t.key);
    if (parsed === null) continue;
    // Tool keys are bare letters; a document-level accelerator wins over them.
    const chosen = t.flyout === true ? (t.members?.[0]?.id ?? t.id) : t.id;
    out.push({ ...parsed, toolId: chosen });
  }
  return out;
};

/** Grid spacing presets for the Grid submenu, in the document's unit. */
export const gridPresets = (unit: Unit): { label: string; px: number }[] =>
  [1, 2, 5, 10, 20].map((v) => ({ label: `${v} ${unit}`, px: toPx(v, unit) }));
