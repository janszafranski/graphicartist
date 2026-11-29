import type { App } from "../app.js";
import { STANDARD_TOOLBAR_ACTIONS, actionById } from "../actions.js";
import { spec } from "../spec.js";
import type { Binding, Control, MenuItem } from "./controls.js";
import { buildControls } from "./controls.js";
import { h } from "./dom.js";
import type { Region } from "./titlebar.js";

/** The standard toolbar is fixed (UI spec §4) — it does not change with the
 * tool. Each entry resolves its label to an action, and the two history
 * split-buttons get their arrow menus from the undo stack. */
export const makeStandardToolbar = (app: App): Region => {
  const el = h("div", { class: "toolbar row" });

  const historyMenu = (which: "undo" | "redo"): MenuItem[] => {
    const labels = which === "undo" ? app.store.undoLabels() : app.store.redoLabels();
    if (labels.length === 0) return [{ label: "Nothing to show", disabled: true }];
    return labels.slice(0, 20).map((label, i) => ({
      label: label,
      run: () => {
        // Walk the stack to the chosen point.
        for (let k = 0; k <= i; k += 1) {
          if (which === "undo") app.store.undo();
          else app.store.redo();
        }
      },
    }));
  };

  const bindingFor = (c: { label?: string; type?: string }): Binding | undefined => {
    const label = c.label;
    if (label === undefined) return undefined;
    const actionId = STANDARD_TOOLBAR_ACTIONS[label];
    const action = actionId === undefined ? undefined : actionById(actionId);
    const base: Binding = {
      enabled: () => action !== undefined && (action.enabled?.(app) ?? true),
    };
    if (action !== undefined) base.action = () => action.run(app);
    if (label === "Undo") return { ...base, menu: () => historyMenu("undo") };
    if (label === "Redo") return { ...base, menu: () => historyMenu("redo") };
    if (label === "Export") {
      return {
        ...base,
        menu: () =>
          [
            ["Picture…", "file/export/picture"],
            ["SVG…", "file/export/svg"],
            ["Selection…", "file/export/selection"],
          ].map(([n, id]) => {
            const a = actionById(id as string);
            return {
              label: n as string,
              disabled: a === undefined || !(a.enabled?.(app) ?? true),
              run: () => a?.run(app),
            };
          }),
      };
    }
    if (label === "New") {
      return {
        ...base,
        menu: () =>
          ["Drawing", "Stopframe Animation", "Keyframe Animation", "Presentation"].map((n) => {
            const a = actionById(`file/new/${n.toLowerCase().replace(/\s+/g, "-")}`);
            return {
              label: n,
              disabled: a === undefined || !(a.enabled?.(app) ?? true),
              run: () => a?.run(app),
            };
          }),
      };
    }
    return base;
  };

  let controls: Control[] = [];
  const rebuild = (): void => {
    controls = buildControls(app, el, spec.standardToolbar, bindingFor);
  };
  rebuild();

  return {
    el,
    update: () => {
      for (const c of controls) c.update();
    },
  };
};
