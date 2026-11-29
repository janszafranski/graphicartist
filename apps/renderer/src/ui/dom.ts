/** The smallest DOM helper that makes the chrome readable.
 *
 * The application chrome is static in structure and dynamic only in state, so
 * a framework would buy nothing a class list and a few `update()` calls do not.
 */

type Child = Node | string | null | undefined | false;

export interface Attrs {
  class?: string;
  title?: string;
  id?: string;
  type?: string;
  role?: string;
  tabIndex?: number;
  value?: string;
  text?: string;
  html?: string;
  style?: string;
  /** Anything else lands as an attribute, including `data-*` and `aria-*`. */
  [key: string]: string | number | boolean | undefined;
}

export const h = <K extends keyof HTMLElementTagNameMap>(
  tag: K,
  attrs: Attrs = {},
  ...children: Child[]
): HTMLElementTagNameMap[K] => {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === undefined || v === false) continue;
    if (k === "text") el.textContent = String(v);
    else if (k === "html") el.innerHTML = String(v);
    else if (k === "class") el.className = String(v);
    else if (k === "tabIndex") el.tabIndex = Number(v);
    else if (k === "value" && el instanceof HTMLInputElement) el.value = String(v);
    else el.setAttribute(k, v === true ? "" : String(v));
  }
  for (const c of children) {
    if (c === null || c === undefined || c === false) continue;
    el.append(typeof c === "string" ? document.createTextNode(c) : c);
  }
  return el;
};

export const svgUse = (iconName: string, cls = "ic"): SVGSVGElement => {
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  svg.setAttribute("class", cls);
  svg.setAttribute("viewBox", "0 0 16 16");
  svg.setAttribute("aria-hidden", "true");
  const use = document.createElementNS("http://www.w3.org/2000/svg", "use");
  use.setAttribute("href", `#ic-${iconName}`);
  svg.append(use);
  return svg;
};

/** Replace an `svg > use` target in place, for buttons whose icon changes. */
export const setIcon = (svg: SVGSVGElement, iconName: string): void => {
  svg.querySelector("use")?.setAttribute("href", `#ic-${iconName}`);
};

export const clear = (el: Element): void => {
  while (el.firstChild !== null) el.firstChild.remove();
};

export const toggleClass = (el: Element, cls: string, on: boolean): void => {
  el.classList.toggle(cls, on);
};

export const caret = (): HTMLElement => h("i", { class: "caret" });

/** Install the generated icon sprite once, so `<use href="#ic-…">` resolves.
 * Electron over `file://` will not fetch an external sprite, so it is inlined. */
export const installSprite = (markup: string): void => {
  const host = h("div", { style: "display:none", "aria-hidden": "true" });
  host.innerHTML = markup;
  document.body.prepend(host);
};

export type Cleanup = () => void;

export const on = <K extends keyof HTMLElementEventMap>(
  el: EventTarget,
  type: K,
  fn: (ev: HTMLElementEventMap[K]) => void,
  opts?: AddEventListenerOptions,
): Cleanup => {
  const handler = fn as EventListener;
  el.addEventListener(type, handler, opts);
  return () => el.removeEventListener(type, handler, opts);
};

/** Close a popup when the next pointerdown lands outside it or Escape is hit. */
export const dismissOnOutside = (el: HTMLElement, close: () => void): Cleanup => {
  const onDown = (ev: Event): void => {
    if (!el.contains(ev.target as Node)) close();
  };
  const onKey = (ev: KeyboardEvent): void => {
    if (ev.key === "Escape") {
      ev.stopPropagation();
      close();
    }
  };
  // Defer, or the click that opened the popup closes it again.
  const id = window.setTimeout(() => {
    window.addEventListener("pointerdown", onDown, true);
    window.addEventListener("keydown", onKey, true);
  }, 0);
  return () => {
    window.clearTimeout(id);
    window.removeEventListener("pointerdown", onDown, true);
    window.removeEventListener("keydown", onKey, true);
  };
};

/** Read a theme colour from the document's custom properties. */
export const cssVar = (name: string, fallback = "#000"): string => {
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  return v === "" ? fallback : v;
};
