/** Panel bodies.
 *
 * A panel either has a hand-built body (because it has a two-dimensional
 * control the vocabulary cannot express generically — the Colour wheel, the
 * Layers tree) or is laid out straight from its spec control list. The second
 * case gives every one of the twenty panels a real, correctly-ordered body
 * from day one, with the controls that have no behaviour yet greyed out.
 */
import { cmd, selectionBounds, worldTransform } from "@jai/doc";
import { matDecompose } from "@jai/geom";
import type { App } from "../app.js";
import type { SpecPanel } from "../spec.js";
import { contextBinding } from "./bindings.js";
import { makeColourEditor } from "./colour-popup.js";
import type { Control } from "./controls.js";
import { makeControl } from "./controls.js";
import { clear, h, on, svgUse } from "./dom.js";

export interface PanelBody {
  readonly el: HTMLElement;
  update(): void;
}

/** Generic body: the panel's spec controls, one per row, with their labels. */
const genericBody = (app: App, panel: SpecPanel): PanelBody => {
  const el = h("div", { class: "pbody" });
  const controls: Control[] = [];
  for (const c of panel.controls) {
    const binding = contextBinding(app, panel.id, c);
    const control = makeControl(app, c, binding);
    const row = h(
      "div",
      { class: "prow" },
      h("span", { class: "lbl", text: c.label ?? "" }),
      control.el,
    );
    el.append(row);
    controls.push(control);
  }
  return {
    el,
    update: () => {
      for (const c of controls) c.update();
    },
  };
};

/* ---------------------------------------------------------------- Colour -- */

const colourPanel = (app: App): PanelBody => {
  const el = h("div", { class: "pbody" });

  const lineSw = h("button", { class: "sw l", type: "button", title: "Line colour" });
  const fillSw = h("button", { class: "sw f", type: "button", title: "Fill colour" });
  const pair = h("div", { class: "swpair" }, lineSw, fillSw);
  const swap = h("button", { class: "btn", type: "button", title: "Swap line and fill" }, svgUse("act-swap"));
  const none = h("button", { class: "btn", type: "button", title: "No paint" }, svgUse("act-none"));
  on(swap, "click", () => app.swapPaints());
  on(none, "click", () => app.setPaint(app.paintTarget, { kind: "none" }));
  on(lineSw, "click", () => {
    app.paintTarget = "line";
    app.emit("paint");
  });
  on(fillSw, "click", () => {
    app.paintTarget = "fill";
    app.emit("paint");
  });

  const editor = makeColourEditor(app, app.fill, (paint) => app.setPaint(app.paintTarget, paint));

  el.append(h("div", { class: "prow" }, pair, swap, none), editor.el);

  return {
    el,
    update: () => {
      const f = app.fill;
      const l = app.line;
      fillSw.style.background = f.kind === "solid" ? f.colour : "transparent";
      lineSw.style.background = l.kind === "solid" ? l.colour : "transparent";
      fillSw.classList.toggle("none", f.kind === "none");
      lineSw.classList.toggle("none", l.kind === "none");
      pair.classList.toggle("line-front", app.paintTarget === "line");
      editor.sync(app.paintTarget === "fill" ? f : l);
    },
  };
};

/* ---------------------------------------------------------------- Swatch -- */

const swatchPanel = (app: App): PanelBody => {
  const grid = h("div", { class: "swgrid" });
  const el = h("div", { class: "pbody" }, h("div", { class: "phdr", text: "Document Palette" }), grid);
  const build = (): void => {
    clear(grid);
    for (const colour of app.palette) {
      const cell = h("i", { style: `background:${colour}`, title: colour });
      on(cell, "click", (ev) => {
        // Shift-click sets the line colour, plain click the fill — the shortcut
        // the Swatch panel offers for its line/fill pair.
        app.setPaint(ev.shiftKey ? "line" : "fill", { kind: "solid", colour, alpha: 1 });
      });
      grid.append(cell);
    }
  };
  build();
  return { el, update: () => undefined };
};

/* ---------------------------------------------------------------- Layers -- */

const layersPanel = (app: App): PanelBody => {
  const tree = h("div", { class: "tree" });
  const add = h("button", { class: "btn", type: "button", title: "New layer" }, svgUse("act-add"));
  on(add, "click", () => cmd.addLayer(app.store));
  const el = h(
    "div",
    { class: "pbody" },
    tree,
    h("div", { class: "prow footer" }, h("span", { class: "spacer" }), add),
  );

  return {
    el,
    update: () => {
      clear(tree);
      const doc = app.store.doc;
      const page = doc.pages[doc.activePage];
      if (page === undefined) return;
      page.layers.forEach((layer, li) => {
        const vis = h(
          "button",
          { class: "btn sm", type: "button", title: layer.visible ? "Hide" : "Show" },
          svgUse(layer.visible ? "act-visible" : "act-hidden", "ic sm"),
        );
        on(vis, "click", (ev) => {
          ev.stopPropagation();
          cmd.setLayerFlag(app.store, li, "visible", !layer.visible);
        });
        const lock = h(
          "button",
          { class: "btn sm", type: "button", title: layer.locked ? "Unlock" : "Lock" },
          svgUse(layer.locked ? "act-locked" : "act-unlocked", "ic sm"),
        );
        on(lock, "click", (ev) => {
          ev.stopPropagation();
          cmd.setLayerFlag(app.store, li, "locked", !layer.locked);
        });
        const row = h(
          "div",
          { class: `tr${li === page.activeLayer ? " on" : ""}` },
          vis,
          lock,
          h("span", { class: "chip", style: `background:var(--accent)` }),
          h("span", { class: "nm", text: layer.name }),
          h("span", { class: "ct", text: String(layer.children.length) }),
        );
        on(row, "click", () => cmd.setActiveLayer(app.store, li));
        tree.append(row);

        // The objects on the layer, newest first so the top of the stack reads
        // at the top of the list.
        [...layer.children].reverse().forEach((node) => {
          const objRow = h(
            "div",
            {
              class: `tr child${app.store.selection.includes(node.id) ? " on" : ""}`,
            },
            h("span", { class: "nm", text: node.name }),
            h("span", { class: "ct", text: node.type }),
          );
          on(objRow, "click", (ev) => {
            if (ev.shiftKey) app.store.select([...app.store.selection, node.id]);
            else app.store.select([node.id]);
          });
          tree.append(objRow);
        });
      });
    },
  };
};

/* ------------------------------------------------------------- Transform -- */

const transformPanel = (app: App, panel: SpecPanel): PanelBody => {
  const el = h("div", { class: "pbody" });
  const readout = h("div", { class: "phdr", text: "" });
  const generic = genericBody(app, panel);
  el.append(readout, generic.el);
  return {
    el,
    update: () => {
      generic.update();
      const ids = app.store.selection;
      if (ids.length === 0) {
        readout.textContent = "Nothing selected";
        return;
      }
      const b = selectionBounds(app.store.doc, ids);
      const sole = ids.length === 1 ? (ids[0] as string) : null;
      const d = sole === null ? null : matDecompose(worldTransform(app.store.doc, sole));
      const parts: string[] = [];
      if (b !== null) parts.push(`${b.w.toFixed(1)} × ${b.h.toFixed(1)} px`);
      if (d !== null) parts.push(`${d.rotation.toFixed(1)}°`);
      readout.textContent = parts.join("  ·  ");
    },
  };
};

/* ----------------------------------------------------------------- Pages -- */

const pagesPanel = (app: App): PanelBody => {
  const list = h("div", { class: "thumbs" });
  const el = h("div", { class: "pbody" }, list);
  return {
    el,
    update: () => {
      clear(list);
      app.store.doc.pages.forEach((page, i) => {
        const t = h(
          "div",
          { class: `t${i === app.store.doc.activePage ? " on" : ""}`, title: page.name },
          h("span", { class: "ct", text: String(i + 1) }),
        );
        list.append(t);
      });
    },
  };
};

/* ---------------------------------------------------------------- public -- */

const SPECIAL: Readonly<Record<string, (app: App, panel: SpecPanel) => PanelBody>> = {
  colour: colourPanel,
  swatch: swatchPanel,
  layers: layersPanel,
  transform: transformPanel,
  pages: pagesPanel,
};

export const makePanelBody = (app: App, panel: SpecPanel): PanelBody => {
  const special = SPECIAL[panel.id];
  return special === undefined ? genericBody(app, panel) : special(app, panel);
};
