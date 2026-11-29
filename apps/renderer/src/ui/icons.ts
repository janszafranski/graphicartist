/** Tool and control ids → icon names from `assets/icons/index.json`.
 *
 * Most ids match their icon by convention (`pointer` → `tool-pointer`); the
 * table holds only the exceptions, which are documented in `docs/ICONS.md §4.1`.
 */
import { hasIcon } from "../spec.js";

const SHAPE_IDS = new Set([
  "square",
  "rounded-square",
  "ellipse",
  "triangle",
  "pentagon",
  "star",
  "arrow",
  "heart",
  "spiral",
  "arc",
  "cross",
  "speech-bubble",
  "lightning",
  "crescent",
]);

const EXCEPTIONS: Readonly<Record<string, string>> = {
  "b-spline": "tool-bspline",
  "freeform-paint": "tool-paint",
  "clone-selection": "tool-clone",
  "rounded-square": "shape-rounded",
  "speech-bubble": "shape-bubble",
  // Flyout group buttons show a representative member until one is chosen.
  "line-tools": "tool-pencil",
  "smart-shapes": "tool-smart-shape",
  "vector-edit": "tool-paint",
  "object-tools": "tool-replicate",
  text: "tool-artistic-text",
};

export const toolIcon = (id: string): string => {
  const exact = EXCEPTIONS[id];
  if (exact !== undefined) return exact;
  if (SHAPE_IDS.has(id)) return `shape-${id}`;
  return `tool-${id}`;
};

/** Icon for a panel tab, from its panel id. */
export const panelIcon = (id: string): string => `panel-${id}`;

/** Best-effort icon for a context-toolbar or panel control, matched on its
 * label. Controls with no sensible icon get `null` and render as text. */
const LABEL_ICONS: Readonly<Record<string, string>> = {
  // Values that appear as the options of a `radio` or the members of a
  // `btn` run, rather than as a control's own label.
  left: "align-left",
  "centre-h": "align-centre-h",
  right: "align-right",
  top: "align-top",
  "centre-v": "align-centre-v",
  bottom: "align-bottom",
  horizontal: "distribute-h",
  vertical: "distribute-v",
  front: "std-bring-front",
  forward: "std-forward-one",
  back: "std-send-back",
  backward: "std-back-one",
  align: "align-left",
  distribute: "distribute-h",
  order: "std-bring-front",
  flip: "std-flip-h",
  join: "bool-add",
  subtract: "bool-subtract",
  intersect: "bool-intersect",
  exclude: "bool-exclude",
  divide: "bool-divide",
  lock: "act-locked",
  rotate: "tool-rotate",
  butt: "line-style",
  mitre: "line-style",
  bevel: "line-style",
  round: "nib-circle",
  square: "nib-square",
  "page setup": "std-page-setup",
  "drawing scale": "std-drawing-scale",
  "ruler units": "act-ruler-units",
  grid: "act-grid",
  guides: "act-guides",
  "dynamic guides": "act-guides",
  snapping: "act-snap",
  overlays: "std-overlays",
  options: "std-options",
  group: "std-group",
  ungroup: "std-ungroup",
  "bring to front": "std-bring-front",
  "send to back": "std-send-back",
  "forward one": "std-forward-one",
  "back one": "std-back-one",
  "rotate left 90°": "std-rotate-left",
  "rotate right 90°": "std-rotate-right",
  "flip horizontal": "std-flip-h",
  "flip vertical": "std-flip-v",
  "zoom in": "std-zoom-in",
  "zoom out": "std-zoom-out",
  "fit page": "std-fit-page",
  "colour picker": "tool-colour-picker",
  "convert to curves": "curve-convert",
  "smart sizing": "obj-smart-sizing",
  "create contour…": "obj-contour",
  reset: "act-reset",
  apply: "act-link",
  add: "act-add",
  delete: "act-remove",
  duplicate: "act-duplicate",
  "lock aspect": "act-link",
  spacing: "act-spacing",
  advanced: "act-advanced",
  search: "act-search",
  "panel menu": "act-menu",
  close: "act-close",
  float: "act-float",
  dock: "act-dock",
};

export const controlIcon = (label: string): string | null => {
  const key = label.trim().toLowerCase();
  const direct = LABEL_ICONS[key];
  if (direct !== undefined && hasIcon(direct)) return direct;
  const guess = `act-${key.replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "")}`;
  return hasIcon(guess) ? guess : null;
};
