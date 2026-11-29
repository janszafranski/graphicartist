/** Typed access to `spec/ui-spec.json`.
 *
 * The spec file is generated from `docs/UI-SPEC.md` by `tools/build-ui-spec.mjs`
 * and is the single source of truth for what controls exist, in what order, in
 * every toolbar and panel. The chrome is *built from it* rather than
 * hand-written, so the UI and the specification cannot drift apart.
 */
import rawSpec from "@spec/ui-spec.json";
import rawIcons from "@assets/icons/index.json";

export type ControlType =
  | "btn"
  | "tgl"
  | "radio"
  | "split"
  | "drop"
  | "combo"
  | "spin"
  | "slide"
  | "swatch"
  | "gallery"
  | "text"
  | "label"
  | "sep"
  | "grid"
  | "tree"
  | "strip"
  | "curve"
  | "anchor"
  | "compound";

export interface SpecControl {
  kind: "control" | "sep";
  n?: number;
  label?: string;
  type?: ControlType;
  count?: number;
  zone?: string;
  values?: string | null;
  default?: string | null;
  notes?: string | null;
  selectionOnly?: boolean;
  icon?: string;
  shortcut?: string | null;
}

export interface SpecToolbarItem extends SpecControl {
  icon?: string;
}

export interface SpecTool {
  kind: "tool" | "sep";
  n?: number;
  label?: string;
  id?: string;
  flyout?: boolean;
  members?: { label: string; id: string }[];
  key?: string | null;
}

export interface SpecContextToolbar {
  section: string;
  title: string;
  id: string;
  tool: string | null;
  state: string | null;
  coversMembers: boolean;
  extendsPrevious: string | null;
  intro: string | null;
  controls: SpecControl[];
}

export interface SpecPanel {
  name: string;
  id: string;
  placement: string;
  group: string | null;
  defaultHeight: string | null;
  controls: SpecControl[];
}

export interface SpecDockGroup {
  group: string;
  defaultHeight: string;
  tabs: string[];
}

export interface SpecOverlay {
  selection: string;
  id: string;
  kind: "append" | "substitution";
  raw: string;
  controls: SpecControl[];
}

export interface SpecMenuItem {
  kind: "item" | "submenu" | "sep";
  label?: string;
  id?: string;
  items?: SpecMenuItem[];
  ref?: string | null;
}

export interface SpecMenu {
  label: string;
  id: string;
  items: SpecMenuItem[];
}

export interface SpecRegion {
  region: string;
  size: string;
  resizable: string | null;
  collapsible: string | null;
  notes: string | null;
}

export interface UiSpec {
  regions: SpecRegion[];
  menus: SpecMenu[];
  standardToolbar: SpecToolbarItem[];
  drawingToolbar: SpecTool[];
  contextToolbars: SpecContextToolbar[];
  selectionOverlays: SpecOverlay[];
  objectBar: { selection: string; buttons: string[] }[];
  dock: {
    groups: SpecDockGroup[];
    bottom: { mode: string; tabs: string[]; default: string }[];
    panels: SpecPanel[];
  };
  counts: Record<string, number>;
}

export const spec = rawSpec as unknown as UiSpec;

export interface IconMeta {
  name: string;
  category: string;
  label: string;
  hint: string;
}

export const icons = rawIcons as unknown as IconMeta[];

const iconByName = new Map(icons.map((i) => [i.name, i]));

export const iconHint = (name: string): string | null => iconByName.get(name)?.hint ?? null;

export const hasIcon = (name: string): boolean => iconByName.has(name);

/** Context toolbar for a tool id, honouring the two Pointer states. */
export const contextToolbarFor = (
  toolId: string,
  hasSelection: boolean,
): SpecContextToolbar | null => {
  const matches = spec.contextToolbars.filter((t) => t.tool === toolId);
  if (matches.length === 0) return null;
  if (matches.length === 1) return matches[0] ?? null;
  const wanted = hasSelection ? "selection" : "empty";
  return matches.find((t) => t.state === wanted) ?? matches[0] ?? null;
};

export const panelById = (id: string): SpecPanel | null =>
  spec.dock.panels.find((p) => p.id === id) ?? null;

export const toolById = (id: string): SpecTool | null =>
  spec.drawingToolbar.find((t) => t.id === id) ?? null;

/** Every tool id the Drawing toolbar can reach, including flyout members. */
export const allToolIds = (): string[] => {
  const out: string[] = [];
  for (const t of spec.drawingToolbar) {
    if (t.kind !== "tool" || t.id === undefined) continue;
    if (t.flyout === true && t.members !== undefined && t.members.length > 0) {
      for (const m of t.members) out.push(m.id);
    } else {
      out.push(t.id);
    }
  }
  return out;
};

/** Numeric size from a region spec string such as `"32 h"` or `"272 w"`. */
export const regionSize = (name: string): number | null => {
  const r = spec.regions.find((x) => x.region === name);
  if (r === undefined) return null;
  const m = /^(\d+)/.exec(r.size);
  return m?.[1] === undefined ? null : Number(m[1]);
};
