/** The Studio dock (UI spec §10, §11).
 *
 * Three stacked groups of tabbed panels down the right edge. Tabs can be
 * dragged between groups or out to a floating palette, groups resize against
 * each other, the whole dock collapses to a 26px rail, and the arrangement is
 * saved so it comes back on the next launch (§11.5).
 */
import type { App } from "../app.js";
import type { SpecPanel } from "../spec.js";
import { panelById, spec } from "../spec.js";
import type { PanelBody } from "./panel-bodies.js";
import { makePanelBody } from "./panel-bodies.js";
import { popMenu } from "./controls.js";
import { h, on, svgUse } from "./dom.js";
import { panelIcon } from "./icons.js";
import type { Region } from "./titlebar.js";

const LAYOUT_KEY = "jai.studio.layout.v1";

interface GroupLayout {
  /** Panel ids in tab order. */
  tabs: string[];
  active: string;
  /** Height in pixels; the last group takes the remaining space. */
  height: number;
}

interface Layout {
  groups: GroupLayout[];
  floating: { id: string; x: number; y: number }[];
  collapsed: boolean;
  width: number;
}

const defaultLayout = (): Layout => ({
  groups: spec.dock.groups.map((g, i) => {
    const tabs = g.tabs.map((name) => idForName(name)).filter((id): id is string => id !== null);
    return {
      tabs,
      active: tabs[0] ?? "",
      height: i === spec.dock.groups.length - 1 ? 0 : Number(/^\d+/.exec(g.defaultHeight)?.[0] ?? 200),
    };
  }),
  floating: [],
  collapsed: false,
  width: 272,
});

const idForName = (name: string): string | null =>
  spec.dock.panels.find((p) => p.name === name)?.id ?? null;

const loadLayout = (): Layout => {
  try {
    const raw = localStorage.getItem(LAYOUT_KEY);
    if (raw === null) return defaultLayout();
    const parsed = JSON.parse(raw) as Layout;
    if (!Array.isArray(parsed.groups) || parsed.groups.length === 0) return defaultLayout();
    // Drop ids that no longer exist, so a spec change cannot wedge the dock.
    for (const g of parsed.groups) g.tabs = g.tabs.filter((id) => panelById(id) !== null);
    return parsed;
  } catch {
    return defaultLayout();
  }
};

const saveLayout = (layout: Layout): void => {
  try {
    localStorage.setItem(LAYOUT_KEY, JSON.stringify(layout));
  } catch {
    // A full or disabled storage must not break the application.
  }
};

interface PanelInstance {
  readonly panel: SpecPanel;
  readonly body: PanelBody;
}

export interface Studio extends Region {
  /** Bring a panel to the front of whichever group holds it. */
  reveal(panelId: string): void;
  toggleCollapsed(): void;
}

export const makeStudio = (app: App): Studio => {
  const layout = loadLayout();
  const instances = new Map<string, PanelInstance>();

  const instanceFor = (id: string): PanelInstance | null => {
    const existing = instances.get(id);
    if (existing !== undefined) return existing;
    const panel = panelById(id);
    if (panel === null) return null;
    const made: PanelInstance = { panel, body: makePanelBody(app, panel) };
    instances.set(id, made);
    return made;
  };

  const rail = h("div", { class: "dock-rail" });
  const groupsHost = h("div", { class: "dock-groups" });
  const el = h("div", { class: "dock" }, groupsHost, rail);
  const floatHost = h("div", { class: "float-host" });
  document.body.append(floatHost);

  /* ------------------------------------------------------------ dragging -- */

  let dragging: { id: string; from: number } | null = null;

  const beginTabDrag = (id: string, fromGroup: number, ev: PointerEvent): void => {
    dragging = { id, from: fromGroup };
    const ghost = h("div", { class: "tab-ghost", text: panelById(id)?.name ?? id });
    document.body.append(ghost);
    const move = (e: PointerEvent): void => {
      ghost.style.left = `${e.clientX + 8}px`;
      ghost.style.top = `${e.clientY + 8}px`;
    };
    move(ev);
    const offMove = on(window, "pointermove", move);
    const offUp = on(window, "pointerup", (e) => {
      offMove();
      offUp();
      ghost.remove();
      dropTab(e);
      dragging = null;
    });
  };

  const dropTab = (ev: PointerEvent): void => {
    if (dragging === null) return;
    const { id, from } = dragging;
    const strips = [...groupsHost.querySelectorAll(".tabs")];
    const target = strips.findIndex((strip) => {
      const r = strip.getBoundingClientRect();
      return (
        ev.clientX >= r.left && ev.clientX <= r.right && ev.clientY >= r.top - 8 && ev.clientY <= r.bottom + 8
      );
    });

    const dockRect = el.getBoundingClientRect();
    const insideDock = ev.clientX >= dockRect.left - 20;

    if (target >= 0 && target !== from) {
      moveTab(id, from, target);
    } else if (!insideDock) {
      // Dragged clear of the dock: float it (§11.1).
      floatPanel(id, from, ev.clientX, ev.clientY);
    }
  };

  const moveTab = (id: string, from: number, to: number): void => {
    const source = layout.groups[from];
    const dest = layout.groups[to];
    if (source === undefined || dest === undefined) return;
    source.tabs = source.tabs.filter((t) => t !== id);
    if (source.active === id) source.active = source.tabs[0] ?? "";
    dest.tabs.push(id);
    dest.active = id;
    persistAndRender();
  };

  const floatPanel = (id: string, from: number, x: number, y: number): void => {
    const source = layout.groups[from];
    if (source === undefined) return;
    source.tabs = source.tabs.filter((t) => t !== id);
    if (source.active === id) source.active = source.tabs[0] ?? "";
    layout.floating.push({ id, x: Math.max(8, x - 120), y: Math.max(40, y - 12) });
    persistAndRender();
  };

  const closeTab = (id: string, from: number): void => {
    const source = layout.groups[from];
    if (source === undefined) return;
    source.tabs = source.tabs.filter((t) => t !== id);
    if (source.active === id) source.active = source.tabs[0] ?? "";
    persistAndRender();
  };

  /** Put every panel back where the spec says it belongs (§11.5). */
  const resetToDefault = (): void => {
    const fresh = defaultLayout();
    layout.groups = fresh.groups;
    layout.floating = fresh.floating;
    layout.collapsed = fresh.collapsed;
    layout.width = fresh.width;
    persistAndRender();
    app.emit("layout");
  };

  const redockPanel = (id: string): void => {
    layout.floating = layout.floating.filter((f) => f.id !== id);
    const group = layout.groups[0];
    if (group !== undefined) {
      group.tabs.push(id);
      group.active = id;
    }
    persistAndRender();
  };

  /* ------------------------------------------------------------ rendering - */

  const bodies: PanelBody[] = [];

  const render = (): void => {
    groupsHost.replaceChildren();
    floatHost.replaceChildren();
    rail.replaceChildren();
    bodies.length = 0;

    el.classList.toggle("collapsed", layout.collapsed);
    el.style.setProperty("--dock-w", `${layout.collapsed ? 26 : layout.width}px`);

    if (layout.collapsed) {
      // The rail shows one icon per panel; clicking expands onto that panel.
      for (const group of layout.groups) {
        for (const id of group.tabs) {
          const panel = panelById(id);
          if (panel === null) continue;
          const b = h(
            "button",
            { class: "btn", type: "button", title: panel.name, "aria-label": panel.name },
            svgUse(panelIcon(id)),
          );
          on(b, "click", () => {
            layout.collapsed = false;
            group.active = id;
            persistAndRender();
          });
          rail.append(b);
        }
      }
    } else {
      layout.groups.forEach((group, gi) => {
        if (group.tabs.length === 0) return;
        const strip = h("div", { class: "tabs" });
        for (const id of group.tabs) {
          const panel = panelById(id);
          if (panel === null) continue;
          const tab = h(
            "div",
            { class: `tab${group.active === id ? " on" : ""}`, "data-panel": id },
            svgUse(panelIcon(id), "ic sm"),
            h("span", { text: panel.name }),
          );
          on(tab, "pointerdown", (ev) => {
            // Re-rendering here would detach this element mid-gesture and
            // strand the listeners below, so the tab is activated on release
            // instead. A press that moves first becomes a drag.
            const start = { x: ev.clientX, y: ev.clientY };
            let dragged = false;
            const finish = (): void => {
              offMove();
              offUp();
              offCancel();
            };
            const offMove = on(window, "pointermove", (e) => {
              if (dragged) return;
              if (Math.hypot(e.clientX - start.x, e.clientY - start.y) > 5) {
                dragged = true;
                finish();
                beginTabDrag(id, gi, e);
              }
            });
            const offUp = on(window, "pointerup", () => {
              finish();
              if (dragged) return;
              group.active = id;
              persistAndRender();
            });
            const offCancel = on(window, "pointercancel", finish);
          });
          on(tab, "pointerenter", () => app.setHoverHint(`${panel.name} panel`));
          on(tab, "pointerleave", () => app.setHoverHint(null));
          strip.append(tab);
        }

        const menuBtn = h(
          "button",
          { class: "btn", type: "button", title: "Panel menu" },
          svgUse("act-menu"),
        );
        on(menuBtn, "click", () => {
          const active = group.active;
          const panel = panelById(active);
          popMenu(
            menuBtn,
            [
              {
                label: `Float ${panel?.name ?? "panel"}`,
                run: () => floatPanel(active, gi, window.innerWidth - 360, 120),
              },
              {
                label: `Close ${panel?.name ?? "panel"}`,
                run: () => closeTab(active, gi),
              },
              { label: "", separator: true },
              {
                label: "Collapse Studio",
                run: () => {
                  layout.collapsed = true;
                  persistAndRender();
                  app.emit("layout");
                },
              },
              { label: "Reset Layout", run: resetToDefault },
            ],
            "right",
          );
        });
        strip.append(h("span", { class: "spacer" }), menuBtn);

        const instance = instanceFor(group.active);
        const body = instance === null ? h("div", { class: "pbody" }) : instance.body.el;
        if (instance !== null) bodies.push(instance.body);

        const pgroup = h("div", { class: "pgroup" }, strip, body);
        const isLast = gi === layout.groups.length - 1 || layout.groups.slice(gi + 1).every((g) => g.tabs.length === 0);
        pgroup.style.flex = isLast ? "1 1 auto" : `0 0 ${group.height}px`;
        groupsHost.append(pgroup);

        if (!isLast) {
          const split = h("div", { class: "vsplit" });
          on(split, "pointerdown", (ev) => {
            split.setPointerCapture(ev.pointerId);
            const startY = ev.clientY;
            const startH = group.height;
            const move = (e: PointerEvent): void => {
              group.height = Math.max(80, startH + (e.clientY - startY));
              pgroup.style.flex = `0 0 ${group.height}px`;
            };
            const offMove = on(split, "pointermove", move);
            const offUp = on(split, "pointerup", () => {
              offMove();
              offUp();
              persistAndRender();
            });
          });
          groupsHost.append(split);
        }
      });

      for (const f of layout.floating) {
        const panel = panelById(f.id);
        const instance = instanceFor(f.id);
        if (panel === null || instance === null) continue;
        bodies.push(instance.body);
        const dockBtn = h("button", { class: "btn", type: "button", title: "Dock" }, svgUse("act-dock"));
        on(dockBtn, "click", () => redockPanel(f.id));
        const closeBtn = h("button", { class: "btn", type: "button", title: "Close" }, svgUse("act-close"));
        on(closeBtn, "click", () => {
          layout.floating = layout.floating.filter((x) => x.id !== f.id);
          persistAndRender();
        });
        const bar = h(
          "div",
          { class: "float-bar" },
          h("span", { class: "nm", text: panel.name }),
          dockBtn,
          closeBtn,
        );
        const win = h("div", { class: "float-panel" }, bar, instance.body.el);
        win.style.left = `${f.x}px`;
        win.style.top = `${f.y}px`;
        on(bar, "pointerdown", (ev) => {
          if (ev.target !== bar && !(ev.target as HTMLElement).classList.contains("nm")) return;
          bar.setPointerCapture(ev.pointerId);
          const off = { x: ev.clientX - f.x, y: ev.clientY - f.y };
          const move = (e: PointerEvent): void => {
            f.x = e.clientX - off.x;
            f.y = e.clientY - off.y;
            win.style.left = `${f.x}px`;
            win.style.top = `${f.y}px`;
          };
          const offMove = on(bar, "pointermove", move);
          const offUp = on(bar, "pointerup", () => {
            offMove();
            offUp();
            saveLayout(layout);
          });
        });
        floatHost.append(win);
      }
    }

    for (const b of bodies) b.update();
  };

  const persistAndRender = (): void => {
    saveLayout(layout);
    render();
  };

  /* --------------------------------------------------------- dock resize -- */

  const resizer = h("div", { class: "dock-resizer" });
  el.append(resizer);
  on(resizer, "pointerdown", (ev) => {
    resizer.setPointerCapture(ev.pointerId);
    const startX = ev.clientX;
    const startW = layout.width;
    const move = (e: PointerEvent): void => {
      layout.width = Math.max(220, Math.min(480, startW - (e.clientX - startX)));
      el.style.setProperty("--dock-w", `${layout.width}px`);
      app.emit("layout");
    };
    const offMove = on(resizer, "pointermove", move);
    const offUp = on(resizer, "pointerup", () => {
      offMove();
      offUp();
      saveLayout(layout);
      app.emit("layout");
    });
  });

  render();

  return {
    el,
    update: () => {
      for (const b of bodies) b.update();
    },
    reveal: (panelId) => {
      for (const group of layout.groups) {
        if (group.tabs.includes(panelId)) {
          group.active = panelId;
          layout.collapsed = false;
          persistAndRender();
          return;
        }
      }
    },
    toggleCollapsed: () => {
      layout.collapsed = !layout.collapsed;
      persistAndRender();
      app.emit("layout");
    },
  };
};

export const resetStudioLayout = (): void => {
  try {
    localStorage.removeItem(LAYOUT_KEY);
  } catch {
    // ignore
  }
};

export type { Layout as StudioLayout };
