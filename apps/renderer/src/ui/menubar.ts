import type { App } from "../app.js";
import { actionById } from "../actions.js";
import { spec } from "../spec.js";
import type { SpecMenu, SpecMenuItem } from "../spec.js";
import type { MenuItem } from "./controls.js";
import { closeAnyMenu, popMenu } from "./controls.js";
import { h, on } from "./dom.js";
import type { Region } from "./titlebar.js";

/** Turn the spec's menu tree into live items, resolving each id against the
 * action table. Unimplemented items come back disabled. */
const toMenuItems = (app: App, menuId: string, items: SpecMenuItem[], prefix = ""): MenuItem[] =>
  items.map((item): MenuItem => {
    if (item.kind === "sep") return { label: "", separator: true };
    const path = `${menuId}/${prefix}${item.id ?? ""}`;
    if (item.kind === "submenu") {
      const children = item.items ?? [];
      if (children.length === 0) {
        // "Open Recent ▸" with nothing in it yet.
        return { label: `${item.label ?? ""} ▸`, disabled: true };
      }
      return {
        label: item.label ?? "",
        submenu: toMenuItems(app, menuId, children, `${item.id ?? ""}/`),
      };
    }
    const action = actionById(path);
    if (action === undefined) return { label: item.label ?? "", disabled: true };
    const made: MenuItem = {
      label: item.label ?? "",
      checked: action.checked?.(app) ?? false,
      disabled: !(action.enabled?.(app) ?? true),
      run: () => action.run(app),
    };
    if (action.shortcut !== undefined) made.shortcut = action.shortcut;
    return made;
  });

export const makeMenuBar = (app: App): Region => {
  const el = h("div", { class: "menubar row", role: "menubar" });
  const list: SpecMenu[] = spec.menus;

  let openId: string | null = null;

  for (const menu of list) {
    const item = h("span", {
      class: "menu-top",
      role: "menuitem",
      tabIndex: 0,
      text: menu.label,
      "data-menu": menu.id,
    });
    const open = (): void => {
      openId = menu.id;
      el.querySelectorAll(".menu-top").forEach((n) => n.classList.remove("on"));
      item.classList.add("on");
      popMenu(item, toMenuItems(app, menu.id, menu.items));
    };
    on(item, "click", (ev) => {
      ev.stopPropagation();
      if (openId === menu.id) {
        closeAnyMenu();
        openId = null;
        item.classList.remove("on");
      } else {
        open();
      }
    });
    // Once a menu is open, hovering the bar walks between them.
    on(item, "pointerenter", () => {
      if (openId !== null && openId !== menu.id) open();
    });
    on(item, "keydown", (ev) => {
      if (ev.key === "Enter" || ev.key === " " || ev.key === "ArrowDown") {
        ev.preventDefault();
        open();
      }
    });
    el.append(item);
  }

  // Any outside click closes the bar's open state as well as the popup.
  on(window, "pointerdown", () => {
    if (openId !== null) {
      openId = null;
      el.querySelectorAll(".menu-top").forEach((n) => n.classList.remove("on"));
    }
  });

  return { el, update: () => undefined };
};
