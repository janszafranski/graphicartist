/** The context toolbar — the backbone of the UI (spec §6).
 *
 * Contents are a function of (active tool, selection type). The row never
 * changes height and never wraps; when it runs out of width, whole zones move
 * into an overflow popup, D first, then C, then B2 (§6.2).
 */
import { findNode, isGroup } from "@jai/doc";
import type { App } from "../app.js";
import type { SpecContextToolbar, SpecControl, SpecOverlay } from "../spec.js";
import { contextToolbarFor, spec } from "../spec.js";
import { contextBinding } from "./bindings.js";
import type { Control } from "./controls.js";
import { makeControl, popMenu } from "./controls.js";
import { caret, clear, h, on } from "./dom.js";
import type { Region } from "./titlebar.js";

/** Zones collapse in this order when the row is too narrow. */
const COLLAPSE_ORDER = ["D", "C", "B2"] as const;

interface Built {
  readonly control: Control;
  readonly zone: string;
  readonly spec: SpecControl;
}

/** The selection's type, for picking the overlay in §8. */
const selectionKind = (app: App): string | null => {
  const ids = app.store.selection;
  if (ids.length === 0) return null;
  if (ids.length > 1) return "multiple-selection";
  const node = findNode(app.store.doc, ids[0] as string);
  if (node === null) return null;
  if (isGroup(node)) return "group";
  if (node.type === "path" || node.type === "line") return "curve-shape";
  return null;
};

export const makeContextToolbar = (app: App): Region => {
  const row = h("div", { class: "context row" });
  const chevron = h("button", {
    class: "btn chev",
    type: "button",
    "aria-label": "More controls",
  });
  chevron.append(caret());

  const el = h("div", { class: "context-wrap" }, row, chevron);

  let built: Built[] = [];
  let overflowed: string[] = [];
  let currentKey = "";

  const rebuild = (): void => {
    const toolbar = contextToolbarFor(app.activeTool, app.store.selection.length > 0);
    clear(row);
    built = [];
    overflowed = [];
    if (toolbar === null) {
      row.append(h("span", { class: "lbl", text: "No controls for this tool yet" }));
      return;
    }

    const controls = withOverlay(toolbar, selectionKind(app));
    for (const c of controls) {
      const binding = c.kind === "sep" ? undefined : contextBinding(app, toolbar.id, c);
      const control = makeControl(app, c, binding);
      row.append(control.el);
      built.push({ control, zone: c.zone ?? "B", spec: c });
    }
    for (const b of built) b.control.update();
    layout();
  };

  /** Hide whole zones until the row fits, then offer them in the popup. */
  const layout = (): void => {
    overflowed = [];
    for (const b of built) b.control.el.classList.remove("hidden");
    chevron.classList.add("hidden");

    const fits = (): boolean => row.scrollWidth <= row.clientWidth + 1;
    if (fits()) return;

    chevron.classList.remove("hidden");
    for (const zone of COLLAPSE_ORDER) {
      const inZone = built.filter((b) => b.zone === zone);
      if (inZone.length === 0) continue;
      for (const b of inZone) b.control.el.classList.add("hidden");
      overflowed.push(zone);
      if (fits()) return;
    }
  };

  on(chevron, "click", () => {
    if (overflowed.length === 0) return;
    popMenu(
      chevron,
      overflowed.flatMap((zone) => [
        { label: ZONE_NAMES[zone] ?? zone, disabled: true },
        ...built
          .filter((b) => b.zone === zone && b.spec.kind === "control")
          .map((b) => ({
            label: b.spec.label ?? "",
            disabled: true,
          })),
      ]),
      "right",
    );
  });

  // Re-measure when the window changes width.
  const ro = new ResizeObserver(() => layout());
  ro.observe(row);

  return {
    el,
    update: () => {
      // Swapping contents is driven by (tool, has-selection, selection kind);
      // anything else is a value refresh, which must not rebuild the DOM or
      // focus would jump out of a field mid-edit.
      const key = `${app.activeTool}|${app.store.selection.length > 0 ? 1 : 0}|${
        selectionKind(app) ?? ""
      }`;
      if (key !== currentKey) {
        currentKey = key;
        rebuild();
        return;
      }
      for (const b of built) b.control.update();
      layout();
    },
  };
};

const ZONE_NAMES: Readonly<Record<string, string>> = {
  A: "Mode",
  B: "Parameters",
  B2: "More parameters",
  C: "Appearance",
  D: "Actions",
};

/** Append the selection-type overlay's controls after a separator (§8), or
 * substitute them entirely when the overlay says so. */
const withOverlay = (
  toolbar: SpecContextToolbar,
  kind: string | null,
): SpecControl[] => {
  if (kind === null) return toolbar.controls;
  const overlay: SpecOverlay | undefined = spec.selectionOverlays.find((o) => o.id === kind);
  if (overlay === undefined || overlay.controls.length === 0) return toolbar.controls;
  if (overlay.kind === "substitution") return overlay.controls;
  return [...toolbar.controls, { kind: "sep" }, ...overlay.controls];
};
