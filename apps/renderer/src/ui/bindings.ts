/** What each context-toolbar control is actually wired to.
 *
 * The spec says *what* controls exist and in what order; this says what they
 * do. Anything without an entry renders disabled in place, so the row keeps
 * its specified shape while the behaviour behind it lands phase by phase
 * (UI spec §6.3).
 */
import type { Paint } from "@jai/doc";
import { cmd, findNode, selectionBounds, worldTransform } from "@jai/doc";
import type { Unit } from "@jai/geom";
import {
  ALL_UNITS,
  UNIT_DP,
  formatLength,
  fromPx,
  matChain,
  matDecompose,
  matRotate,
  matScale,
  matShear,
  matTranslate,
  toPx,
} from "@jai/geom";
import { fitRect, fitWidth, pageRect, zoomStep } from "@jai/render";
import { actionById } from "../actions.js";
import type { App } from "../app.js";
import type { SpecControl } from "../spec.js";
import type { Binding, MenuItem } from "./controls.js";
import { openColourPopup } from "./colour-popup.js";

type Maybe = Binding | undefined;

const hasSel = (app: App): boolean => app.store.selection.length > 0;

/** Single selected node, or `null` for none or many. */
const soleId = (app: App): string | null =>
  app.store.selection.length === 1 ? (app.store.selection[0] ?? null) : null;

const selBounds = (app: App) => selectionBounds(app.store.doc, app.store.selection);

/** A length field: reads and writes in the document's ruler unit. */
const lengthField = (
  app: App,
  read: () => number | null,
  write: (px: number) => void,
  extra: Partial<Binding> = {},
): Binding => ({
  get: () => {
    const px = read();
    return px === null ? null : Number(formatLength(px, app.units));
  },
  set: (v) => {
    write(toPx(Number(v), app.units));
  },
  range: { min: -1e6, max: 1e6, step: 10 ** -UNIT_DP[app.units], unit: app.units },
  enabled: () => hasSel(app),
  ...extra,
});

/** Move the selection so its bounding box's top-left lands at (x, y). */
const moveSelectionTo = (app: App, x: number | null, y: number | null): void => {
  const b = selBounds(app);
  if (b === null) return;
  cmd.transformSelection(
    app.store,
    matTranslate(x === null ? 0 : x - b.x, y === null ? 0 : y - b.y),
    "Move",
  );
};

/** Scale the selection about its top-left so the box becomes w × h. */
const resizeSelectionTo = (app: App, w: number | null, h: number | null): void => {
  const b = selBounds(app);
  if (b === null || b.w === 0 || b.h === 0) return;
  const lock = app.opt("pointer", "Lock aspect", true);
  let sx = w === null ? 1 : w / b.w;
  let sy = h === null ? 1 : h / b.h;
  if (lock) {
    if (w !== null && h === null) sy = sx;
    else if (h !== null && w === null) sx = sy;
  }
  cmd.transformSelection(
    app.store,
    matChain(matTranslate(-b.x, -b.y), matScale(sx, sy), matTranslate(b.x, b.y)),
    "Resize",
  );
};

/** Rotation and shear read back from the sole selected node's transform.
 * A multiple selection has no single angle, so the fields show mixed. */
const soleDecomposed = (app: App) => {
  const id = soleId(app);
  if (id === null) return null;
  return matDecompose(worldTransform(app.store.doc, id));
};

const setRotationAbsolute = (app: App, degrees: number): void => {
  const d = soleDecomposed(app);
  const b = selBounds(app);
  if (d === null || b === null) return;
  const delta = degrees - d.rotation;
  const cx = b.x + b.w / 2;
  const cy = b.y + b.h / 2;
  cmd.transformSelection(
    app.store,
    matChain(matTranslate(-cx, -cy), matRotate(delta), matTranslate(cx, cy)),
    "Rotate",
  );
};

const setShearAbsolute = (app: App, degrees: number): void => {
  const d = soleDecomposed(app);
  const b = selBounds(app);
  if (d === null || b === null) return;
  const delta = degrees - d.skewX;
  const cx = b.x + b.w / 2;
  const cy = b.y + b.h / 2;
  cmd.transformSelection(
    app.store,
    matChain(matTranslate(-cx, -cy), matShear(delta, 0), matTranslate(cx, cy)),
    "Shear",
  );
};

/* -------------------------------------------------------- shared bindings */

const unitsBinding = (app: App): Binding => ({
  get: () => app.units,
  set: (v) => cmd.setUnits(app.store, String(v) as Unit),
  options: () => [...ALL_UNITS],
  hint: "Unit the rulers, fields and status bar read in",
});

const snapBinding = (app: App): Binding => ({
  get: () => app.store.doc.snap.enabled,
  set: (v) => cmd.setSnap(app.store, { enabled: v === true }),
  menu: (): MenuItem[] => {
    const s = app.store.doc.snap;
    return [
      { label: "Snap to Grid", checked: s.toGrid, run: () => cmd.setSnap(app.store, { toGrid: !s.toGrid }) },
      {
        label: "Snap to Guides",
        checked: s.toGuides,
        run: () => cmd.setSnap(app.store, { toGuides: !s.toGuides }),
      },
      {
        label: "Snap to Objects",
        checked: s.toObjects,
        run: () => cmd.setSnap(app.store, { toObjects: !s.toObjects }),
      },
      {
        label: "Snap to Page Edges",
        checked: s.toPage,
        run: () => cmd.setSnap(app.store, { toPage: !s.toPage }),
      },
    ];
  },
  hint: "Pull objects to the grid, guides, other objects and the page edges",
});

/** Line / fill colour swatch that opens the colour popup. */
const paintSwatch = (app: App, target: "fill" | "line"): Binding => ({
  colour: () => {
    const paint: Paint = target === "fill" ? app.fill : app.line;
    return paint.kind === "solid" ? paint.colour : "transparent";
  },
  action: () => {
    const current = target === "fill" ? app.fill : app.line;
    openColourPopup(app, current, (next) => app.setPaint(target, next));
  },
  enabled: () => true,
  hint: target === "fill" ? "Fill colour of new and selected objects" : "Line colour",
});

const lineWidthBinding = (app: App): Binding => ({
  get: () => Number(fromPx(app.lineWidth, "pt").toFixed(2)),
  set: (v) => app.setLineWidth(toPx(Number(v), "pt")),
  live: (v) => app.setLineWidth(toPx(v, "pt")),
  commit: () => app.store.endMerge(),
  range: { min: 0, max: 200, step: 0.25, unit: "pt" },
  enabled: () => true,
});

const opacityBinding = (app: App): Binding => ({
  get: () => {
    const id = soleId(app);
    if (id === null) return hasSel(app) ? null : 100;
    return Math.round((findNode(app.store.doc, id)?.opacity ?? 1) * 100);
  },
  set: (v) => cmd.setOpacity(app.store, Number(v) / 100),
  live: (v) => cmd.setOpacity(app.store, v / 100),
  commit: () => app.store.endMerge(),
  range: { min: 0, max: 100, step: 1, unit: "%" },
  enabled: () => hasSel(app),
});

const zoomCombo = (app: App): Binding => ({
  get: () => `${Math.round(app.viewport.zoom * 100)}%`,
  set: (v) => {
    const raw = String(v).trim();
    if (/fit page/i.test(raw)) {
      app.fitPage();
      return;
    }
    if (/fit width/i.test(raw)) {
      const page = app.store.doc.pages[app.store.doc.activePage];
      if (page !== undefined) app.setViewport(fitWidth(app.viewport, pageRect(page)));
      return;
    }
    if (/selection/i.test(raw)) {
      const b = selBounds(app);
      if (b !== null) app.setViewport(fitRect(app.viewport, b, 40));
      return;
    }
    const n = Number(raw.replace("%", ""));
    if (Number.isFinite(n) && n > 0) {
      app.setViewport({
        ...app.viewport,
        zoom: n / 100,
        originX:
          app.viewport.originX + app.viewport.width / 2 / app.viewport.zoom - app.viewport.width / 2 / (n / 100),
        originY:
          app.viewport.originY + app.viewport.height / 2 / app.viewport.zoom - app.viewport.height / 2 / (n / 100),
      });
    }
  },
  options: () => ["25%", "50%", "75%", "100%", "150%", "200%", "400%", "Fit Page", "Fit Width", "Selection"],
  enabled: () => true,
});

const actionBinding = (app: App, id: string): Maybe => {
  const a = actionById(id);
  if (a === undefined) return undefined;
  return {
    action: () => a.run(app),
    enabled: () => a.enabled?.(app) ?? true,
    get: () => a.checked?.(app) ?? false,
  };
};

const optToggle = (app: App, tool: string, key: string, fallback: boolean): Binding => ({
  get: () => app.opt(tool, key, fallback),
  set: (v) => app.setOpt(tool, key, v === true),
  enabled: () => true,
});

const optNumber = (
  app: App,
  tool: string,
  key: string,
  fallback: number,
  range: { min: number; max: number; step?: number; unit?: string },
): Binding => ({
  get: () => app.opt(tool, key, fallback),
  set: (v) => app.setOpt(tool, key, Number(v)),
  range,
  enabled: () => true,
});

/* ---------------------------------------------------------------- per tool */

const pointerEmpty = (app: App, label: string): Maybe => {
  switch (label) {
    case "Ruler Units":
      return unitsBinding(app);
    case "Grid":
      return actionBinding(app, "view/grid");
    case "Guides":
      return actionBinding(app, "view/guides");
    case "Snapping":
      return snapBinding(app);
    case "Page Setup":
    case "Drawing Scale":
    case "Options":
      return {
        action: () => app.flash(`${label} dialog arrives with Preferences`),
        enabled: () => true,
      };
    default:
      return undefined;
  }
};

const pointerSelection = (app: App, label: string): Maybe => {
  switch (label) {
    case "X":
      return lengthField(app, () => selBounds(app)?.x ?? null, (px) => moveSelectionTo(app, px, null));
    case "Y":
      return lengthField(app, () => selBounds(app)?.y ?? null, (px) => moveSelectionTo(app, null, px));
    case "W":
      return lengthField(app, () => selBounds(app)?.w ?? null, (px) => resizeSelectionTo(app, px, null));
    case "H":
      return lengthField(app, () => selBounds(app)?.h ?? null, (px) => resizeSelectionTo(app, null, px));
    case "Lock aspect":
      return optToggle(app, "pointer", "Lock aspect", true);
    case "Rotation":
      return {
        get: () => {
          const d = soleDecomposed(app);
          return d === null ? null : Number(d.rotation.toFixed(1));
        },
        set: (v) => setRotationAbsolute(app, Number(v)),
        range: { min: -180, max: 180, step: 1, unit: "°" },
        enabled: () => soleId(app) !== null,
      };
    case "Shear":
      return {
        get: () => {
          const d = soleDecomposed(app);
          return d === null ? null : Number(d.skewX.toFixed(1));
        },
        set: (v) => setShearAbsolute(app, Number(v)),
        range: { min: -89, max: 89, step: 1, unit: "°" },
        enabled: () => soleId(app) !== null,
      };
    case "Align":
      return alignBinding(app);
    case "Flip":
      return {
        action: () => actionById("arrange/flip/horizontal")?.run(app),
        enabled: () => hasSel(app),
      };
    case "Group":
      return actionBinding(app, "arrange/group");
    case "Ungroup":
      return actionBinding(app, "arrange/ungroup");
    case "Order":
      return {
        action: () => actionById("arrange/bring-to-front")?.run(app),
        menu: () =>
          [
            ["Bring to Front", "arrange/bring-to-front"],
            ["Forward One", "arrange/forward-one"],
            ["Back One", "arrange/back-one"],
            ["Send to Back", "arrange/send-to-back"],
          ].map(([l, id]) => ({
            label: l as string,
            run: () => actionById(id as string)?.run(app),
          })),
        enabled: () => hasSel(app),
      };
    case "Lock":
      return {
        get: () => {
          const id = soleId(app);
          return id === null ? false : (findNode(app.store.doc, id)?.locked ?? false);
        },
        set: (v) => {
          for (const id of app.store.selection) cmd.setNodeFlag(app.store, id, "locked", v === true);
        },
        enabled: () => hasSel(app),
      };
    default:
      return undefined;
  }
};

/** The six align buttons act on the selection's own bounding box, or on the
 * page when only one object is selected — the behaviour the Align panel
 * describes as "relative to". */
const alignBinding = (app: App): Binding => ({
  get: () => "",
  set: (v) => {
    const ids = app.store.selection;
    if (ids.length === 0) return;
    const page = app.store.doc.pages[app.store.doc.activePage];
    // One object aligns to the page; several align to their own union box.
    const frame = ids.length > 1 ? selBounds(app) : page === undefined ? null : pageRect(page);
    if (frame === null) return;
    cmd.alignSelection(app.store, String(v) as cmd.AlignHow, frame);
  },
  options: () => ["left", "centre-h", "right", "top", "centre-v", "bottom"],
  enabled: () => hasSel(app),
});

const rotateTool = (app: App, label: string): Maybe => {
  switch (label) {
    case "Mode":
      return {
        get: () => app.opt("rotate", "Mode", "Rotate"),
        set: (v) => app.setOpt("rotate", "Mode", String(v)),
        options: () => ["Rotate", "Shear"],
        enabled: () => true,
      };
    case "Angle":
      return {
        get: () => {
          const d = soleDecomposed(app);
          return d === null ? null : Number(d.rotation.toFixed(1));
        },
        set: (v) => setRotationAbsolute(app, Number(v)),
        range: { min: -180, max: 180, step: 1, unit: "°" },
        enabled: () => soleId(app) !== null,
      };
    case "Shear X":
      return {
        get: () => {
          const d = soleDecomposed(app);
          return d === null ? null : Number(d.skewX.toFixed(1));
        },
        set: (v) => setShearAbsolute(app, Number(v)),
        range: { min: -89, max: 89, step: 1, unit: "°" },
        enabled: () => soleId(app) !== null,
      };
    case "Constrain":
      return optNumber(app, "rotate", "Constrain", 15, { min: 1, max: 90, step: 1, unit: "°" });
    case "Centre X":
      return lengthField(
        app,
        () => app.rotationCentre?.x ?? selBounds(app)?.x ?? null,
        (px) => app.setRotationCentre({ x: px, y: app.rotationCentre?.y ?? 0 }),
      );
    case "Centre Y":
      return lengthField(
        app,
        () => app.rotationCentre?.y ?? selBounds(app)?.y ?? null,
        (px) => app.setRotationCentre({ x: app.rotationCentre?.x ?? 0, y: px }),
      );
    case "Reset Centre":
      return {
        action: () => app.setRotationCentre(null),
        enabled: () => app.rotationCentre !== null,
      };
    case "Preset angles":
      return {
        action: () => {
          const deg = app.opt("rotate", "Preset", 90);
          actionById(`arrange/rotate/${deg === 90 ? "90-right" : String(deg)}`)?.run(app);
        },
        menu: () =>
          [30, 45, 60, 90, 180].map((d) => ({
            label: `${d}°`,
            run: () => {
              app.setOpt("rotate", "Preset", d);
              actionById(`arrange/rotate/${d === 90 ? "90-right" : String(d)}`)?.run(app);
            },
          })),
        enabled: () => hasSel(app),
      };
    default:
      return undefined;
  }
};

const viewTools = (app: App, label: string): Maybe => {
  switch (label) {
    case "Zoom":
      return zoomCombo(app);
    case "Zoom Out / In":
      return {
        action: () => app.setViewport(zoomStep(app.viewport, 1)),
        enabled: () => true,
      };
    case "Fit Page":
      return actionBinding(app, "view/fit-page");
    case "Fit Width":
      return actionBinding(app, "view/fit-width");
    case "Actual Size":
      return actionBinding(app, "view/actual-size");
    case "Zoom to Selection":
      return actionBinding(app, "view/zoom-to-selection");
    case "Direction":
      return {
        get: () => app.opt("zoom", "Direction", "Zoom In"),
        set: (v) => app.setOpt("zoom", "Direction", String(v)),
        options: () => ["Zoom In", "Zoom Out"],
        enabled: () => true,
      };
    case "Scroll with wheel":
      return {
        get: () => app.opt("pan", "Wheel", "Vertical"),
        set: (v) => app.setOpt("pan", "Wheel", String(v)),
        options: () => ["Vertical", "Zoom", "Horizontal"],
        enabled: () => true,
      };
    default:
      return undefined;
  }
};

const appearance = (app: App, tool: string, label: string): Maybe => {
  switch (label) {
    case "Line Colour":
      return paintSwatch(app, "line");
    case "Fill":
      return paintSwatch(app, "fill");
    case "Line Width":
      return lineWidthBinding(app);
    case "Opacity":
      return opacityBinding(app);
    case "Cap style":
      return {
        get: () => capLabel(app),
        set: (v) => cmd.setStrokeStyle(app.store, { cap: String(v).toLowerCase() as "butt" }),
        options: () => ["Butt", "Round", "Square"],
        enabled: () => hasSel(app),
      };
    case "Join":
      return {
        get: () => joinLabel(app),
        set: (v) => {
          const map: Record<string, "miter" | "round" | "bevel"> = {
            Mitre: "miter",
            Round: "round",
            Bevel: "bevel",
          };
          const j = map[String(v)];
          if (j !== undefined) cmd.setStrokeStyle(app.store, { join: j });
        },
        options: () => ["Mitre", "Round", "Bevel"],
        enabled: () => hasSel(app),
      };
    case "Constrain angle":
      return optNumber(app, tool, "Constrain angle", 15, { min: 1, max: 90, step: 1, unit: "°" });
    case "Lock aspect":
      return optToggle(app, tool, "Lock aspect", false);
    case "Draw from centre":
      return optToggle(app, tool, "Draw from centre", false);
    case "Fill on Create":
      return optToggle(app, tool, "Fill on Create", false);
    default:
      return undefined;
  }
};

const capLabel = (app: App): string | null => {
  const id = soleId(app);
  if (id === null) return null;
  const n = findNode(app.store.doc, id);
  if (n === null || n.type === "group") return null;
  return n.stroke.cap === "butt" ? "Butt" : n.stroke.cap === "round" ? "Round" : "Square";
};

const joinLabel = (app: App): string | null => {
  const id = soleId(app);
  if (id === null) return null;
  const n = findNode(app.store.doc, id);
  if (n === null || n.type === "group") return null;
  return n.stroke.join === "miter" ? "Mitre" : n.stroke.join === "round" ? "Round" : "Bevel";
};

/* ------------------------------------------------------------------ public */

export const contextBinding = (app: App, toolbarId: string, c: SpecControl): Maybe => {
  const label = c.label;
  if (label === undefined) return undefined;

  const shared = appearance(app, toolbarId, label);
  if (shared !== undefined) return shared;

  switch (toolbarId) {
    case "pointer-nothing-selected":
      return pointerEmpty(app, label);
    case "pointer-object-s-selected":
      return pointerSelection(app, label);
    case "rotate":
      return rotateTool(app, label);
    case "pan":
    case "zoom":
      return viewTools(app, label);
    default:
      // Every tool's row offers the document-level controls the Pointer does,
      // where the label matches.
      return pointerEmpty(app, label) ?? pointerSelection(app, label);
  }
};
