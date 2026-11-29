import type { App } from "../app.js";
import { h, on } from "./dom.js";

/** The window is frameless (UI spec §2.2), so the title bar draws its own
 * caption buttons and provides the drag region. */
export interface Region {
  readonly el: HTMLElement;
  update(): void;
}

interface WindowBridge {
  minimise: () => void;
  toggleMaximise: () => void;
  close: () => void;
  isMaximised: () => Promise<boolean>;
}

declare global {
  interface Window {
    jai?: {
      window?: WindowBridge;
      [key: string]: unknown;
    };
  }
}

export const makeTitleBar = (app: App): Region => {
  const title = h("span", { class: "doctitle", text: "" });
  const brand = h(
    "span",
    { class: "brand" },
    document.createTextNode("just a"),
    h("em", { text: "… " }),
    document.createTextNode("ILLUSTRATION"),
  );

  const btn = (cls: string, glyph: string, label: string, run: () => void): HTMLElement => {
    const b = h("button", { class: `wbtn ${cls}`, type: "button", "aria-label": label, text: glyph });
    on(b, "click", run);
    return b;
  };

  const bridge = window.jai?.window;
  const buttons = h(
    "div",
    { class: "wbtns" },
    btn("min", "─", "Minimise", () => bridge?.minimise()),
    btn("max", "□", "Maximise", () => bridge?.toggleMaximise()),
    btn("x", "✕", "Close", () => bridge?.close()),
  );

  const el = h("div", { class: "titlebar row" }, brand, title, buttons);
  // Double-clicking the drag area maximises, as every desktop expects.
  on(el, "dblclick", (ev) => {
    if (ev.target === el || ev.target === brand || ev.target === title) bridge?.toggleMaximise();
  });

  return {
    el,
    update: () => {
      const name = app.documentTitle;
      title.textContent = `— ${name}`;
      document.title = `${name} — just a… ILLUSTRATION`;
    },
  };
};
