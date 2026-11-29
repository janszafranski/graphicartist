/** The control vocabulary of UI spec §1.1, as live DOM.
 *
 * Every toolbar and panel is built by handing control descriptions from
 * `spec/ui-spec.json` to this factory, so a control looks and behaves the same
 * wherever it appears. Controls with no behaviour wired up yet render
 * **disabled in place**, which is what §6.3 asks for — the row must not reflow
 * as features land.
 */
import { fromPx, isUnit, toPx } from "@jai/geom";
import type { App } from "../app.js";
import type { SpecControl } from "../spec.js";
import { iconHint } from "../spec.js";
import { caret, clear, dismissOnOutside, h, on, svgUse } from "./dom.js";
import { controlIcon } from "./icons.js";

export interface MenuItem {
  label: string;
  shortcut?: string;
  checked?: boolean;
  separator?: boolean;
  disabled?: boolean;
  submenu?: MenuItem[];
  run?: () => void;
}

/** What a control is attached to. Every field is optional: a binding supplies
 * only the parts its control type needs. */
export interface Binding {
  /** Current value, for value-bearing controls. `null` means "mixed". */
  get?: () => string | number | boolean | null;
  set?: (value: string | number | boolean) => void;
  /** Called while a slider or spinner is being dragged. */
  live?: (value: number) => void;
  /** Called when a drag ends, to close the undo step. */
  commit?: () => void;
  enabled?: () => boolean;
  /** Choices for `drop`, `combo` and `radio`. */
  options?: () => string[];
  /** For `btn` and the icon half of `split`. */
  action?: () => void;
  /** For the arrow half of `split`, and for `drop` when it opens a menu. */
  menu?: () => MenuItem[];
  /** Numeric range for `spin` and `slide`. */
  range?: { min: number; max: number; step?: number; unit?: string };
  /** Colour for `swatch`, as `#rrggbb`. */
  colour?: () => string;
  /** Override the hint-bar string. */
  hint?: string;
}

export interface Control {
  readonly el: HTMLElement;
  update(): void;
}

const noop: Control["update"] = () => undefined;

const hintFor = (c: SpecControl, b: Binding | undefined): string => {
  if (b?.hint !== undefined) return b.hint;
  if (c.icon !== undefined) {
    const h0 = iconHint(c.icon);
    if (h0 !== null && h0 !== "") return h0;
  }
  const label = c.label ?? "";
  const icon = controlIcon(label);
  const fromIcon = icon === null ? null : iconHint(icon);
  if (fromIcon !== null && fromIcon !== "") return fromIcon;
  const values = c.values ?? "";
  return values === "" ? label : `${label} — ${values}`;
};

/** Wire hover so any control writes to the hint bar (§6.3). */
const wireHint = (app: App, el: HTMLElement, text: string): void => {
  on(el, "pointerenter", () => app.setHoverHint(text));
  on(el, "pointerleave", () => app.setHoverHint(null));
};

/* ------------------------------------------------------------------ menus -- */

let openMenu: (() => void) | null = null;

export const closeAnyMenu = (): void => {
  openMenu?.();
  openMenu = null;
};

/** Pop a menu anchored under `anchor`. Returns a closer. */
export const popMenu = (anchor: HTMLElement, items: MenuItem[], align: "left" | "right" = "left"): void => {
  closeAnyMenu();
  const menu = h("div", { class: "menu", role: "menu" });
  const build = (list: MenuItem[], into: HTMLElement): void => {
    for (const item of list) {
      if (item.separator === true) {
        into.append(h("div", { class: "menu-sep" }));
        continue;
      }
      const row = h(
        "div",
        {
          class: `menu-row${item.disabled === true ? " disabled" : ""}${
            item.submenu !== undefined ? " has-sub" : ""
          }`,
          role: "menuitem",
        },
        h("span", { class: "menu-check", text: item.checked === true ? "✓" : "" }),
        h("span", { class: "menu-label", text: item.label }),
        h("span", {
          class: "menu-shortcut",
          text: item.submenu !== undefined ? "▸" : (item.shortcut ?? ""),
        }),
      );
      if (item.disabled !== true) {
        if (item.submenu !== undefined) {
          const sub = h("div", { class: "menu submenu" });
          build(item.submenu, sub);
          row.append(sub);
        } else if (item.run !== undefined) {
          const run = item.run;
          on(row, "click", () => {
            closeAnyMenu();
            run();
          });
        }
      }
      into.append(row);
    }
  };
  build(items, menu);

  document.body.append(menu);
  const r = anchor.getBoundingClientRect();
  const mw = menu.offsetWidth;
  const left = align === "right" ? r.right - mw : r.left;
  menu.style.left = `${Math.max(2, Math.min(left, window.innerWidth - mw - 2))}px`;
  menu.style.top = `${r.bottom}px`;
  // Flip above the anchor if there is no room below.
  if (r.bottom + menu.offsetHeight > window.innerHeight - 2) {
    menu.style.top = `${Math.max(2, r.top - menu.offsetHeight)}px`;
  }

  const stop = dismissOnOutside(menu, () => closeAnyMenu());
  openMenu = () => {
    stop();
    menu.remove();
  };
};

/* --------------------------------------------------------------- factories */

const makeBtn = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const iconName = c.icon ?? controlIcon(c.label ?? "");
  const el = h(
    "button",
    { class: "btn", type: "button", title: titleOf(c, b), "aria-label": c.label ?? "" },
    iconName === null ? h("span", { class: "btn-text", text: shortLabel(c.label ?? "") }) : svgUse(iconName),
  );
  wireHint(app, el, hintFor(c, b));
  if (b?.action !== undefined) {
    const act = b.action;
    on(el, "click", () => act());
  }
  return {
    el,
    update: () => {
      el.toggleAttribute("disabled", !(b?.enabled?.() ?? b?.action !== undefined));
    },
  };
};

const makeToggle = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const iconName = c.icon ?? controlIcon(c.label ?? "");
  const el = h(
    "button",
    { class: "tgl", type: "button", title: titleOf(c, b), "aria-label": c.label ?? "" },
    iconName === null ? h("span", { class: "btn-text", text: shortLabel(c.label ?? "") }) : svgUse(iconName),
  );
  wireHint(app, el, hintFor(c, b));
  if (b?.set !== undefined) {
    const set = b.set;
    on(el, "click", () => set(!(b.get?.() === true)));
  }
  return {
    el,
    update: () => {
      el.classList.toggle("on", b?.get?.() === true);
      el.toggleAttribute("disabled", !(b?.enabled?.() ?? b?.set !== undefined));
    },
  };
};

const makeRadio = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const el = h("div", { class: "radio", role: "radiogroup", "aria-label": c.label ?? "" });
  const options = b?.options?.() ?? parseValues(c.values);
  const buttons = options.map((opt) => {
    const iconName = controlIcon(opt);
    const btn = h(
      "button",
      { class: "tgl", type: "button", title: opt, "data-value": opt },
      iconName === null ? h("span", { class: "btn-text", text: shortLabel(opt) }) : svgUse(iconName),
    );
    wireHint(app, btn, `${c.label ?? ""} — ${opt}`);
    if (b?.set !== undefined) {
      const set = b.set;
      on(btn, "click", () => set(opt));
    }
    el.append(btn);
    return btn;
  });
  return {
    el,
    update: () => {
      const current = b?.get?.();
      const enabled = b?.enabled?.() ?? b?.set !== undefined;
      buttons.forEach((btn) => {
        btn.classList.toggle("on", btn.dataset.value === String(current));
        btn.toggleAttribute("disabled", !enabled);
      });
    },
  };
};

const makeSplit = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const iconName = c.icon ?? controlIcon(c.label ?? "");
  const main = h(
    "button",
    { class: "btn", type: "button", title: titleOf(c, b), "aria-label": c.label ?? "" },
    iconName === null ? h("span", { class: "btn-text", text: shortLabel(c.label ?? "") }) : svgUse(iconName),
  );
  const arrow = h("button", { class: "arw", type: "button", "aria-label": `${c.label ?? ""} options` }, caret());
  const el = h("div", { class: "split" }, main, arrow);
  wireHint(app, el, hintFor(c, b));
  if (b?.action !== undefined) {
    const act = b.action;
    on(main, "click", () => act());
  } else if (b?.set !== undefined) {
    const set = b.set;
    on(main, "click", () => set(!(b.get?.() === true)));
  }
  if (b?.menu !== undefined) {
    const menu = b.menu;
    on(arrow, "click", (ev) => {
      ev.stopPropagation();
      popMenu(el, menu());
    });
  }
  return {
    el,
    update: () => {
      const enabled = b?.enabled?.() ?? (b?.action !== undefined || b?.set !== undefined);
      main.toggleAttribute("disabled", !enabled);
      main.classList.toggle("on", b?.get?.() === true);
      arrow.toggleAttribute("disabled", b?.menu === undefined);
    },
  };
};

const makeDrop = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const text = h("span", { class: "fld-text", text: "" });
  const el = h("div", { class: "fld drop", tabIndex: 0, role: "button", title: titleOf(c, b) }, text, caret());
  wireHint(app, el, hintFor(c, b));
  const openIt = (): void => {
    if (b?.menu !== undefined) {
      popMenu(el, b.menu());
      return;
    }
    const opts = b?.options?.() ?? parseValues(c.values);
    if (opts.length === 0 || b?.set === undefined) return;
    const set = b.set;
    const current = String(b.get?.() ?? "");
    popMenu(
      el,
      opts.map((o) => ({ label: o, checked: o === current, run: () => set(o) })),
    );
  };
  on(el, "click", openIt);
  on(el, "keydown", (ev) => {
    if (ev.key === "Enter" || ev.key === " ") {
      ev.preventDefault();
      openIt();
    }
  });
  return {
    el,
    update: () => {
      const v = b?.get?.();
      text.textContent = v === null ? "—" : String(v ?? firstValue(c));
      const enabled = b?.enabled?.() ?? (b?.set !== undefined || b?.menu !== undefined);
      el.classList.toggle("disabled", !enabled);
    },
  };
};

/** Parse a typed value, honouring a unit suffix (UI spec §1.2: a length field
 * accepts `12mm`, `0.5in`, `3pc` and converts on commit). The result is
 * expressed in `unitHint`, which is what the binding reads and writes. */
const parseNumber = (raw: string, unitHint: string | undefined): number | null => {
  const m = /^\s*(-?[\d.]+)\s*([a-z%]*)\s*$/i.exec(raw);
  if (m?.[1] === undefined) return null;
  const n = Number(m[1]);
  if (!Number.isFinite(n)) return null;
  const typed = (m[2] ?? "").toLowerCase();
  if (typed === "" || unitHint === undefined || typed === unitHint) return n;
  if (!isUnit(typed) || !isUnit(unitHint)) return n;
  return fromPx(toPx(n, typed), unitHint);
};

const makeNumeric = (
  app: App,
  c: SpecControl,
  b: Binding | undefined,
  variant: "spin" | "slide" | "text" | "combo",
): Control => {
  const input = h("input", {
    class: "fld-input",
    type: "text",
    spellcheck: "false",
    "aria-label": c.label ?? "",
  });
  const unit = b?.range?.unit;
  const extras: HTMLElement[] = [];
  if (variant === "spin") {
    extras.push(h("span", { class: "stepper" }, h("i", {}), h("i", {})));
  } else if (variant === "slide") {
    extras.push(h("span", { class: "slidearw" }, caret()));
  } else if (variant === "combo") {
    extras.push(caret());
  }
  const el = h(
    "div",
    { class: `fld ${variant} w-${widthClass(c, variant)}`, title: titleOf(c, b) },
    input,
    unit === undefined ? null : h("span", { class: "u", text: unit }),
    ...extras,
  );
  wireHint(app, el, hintFor(c, b));

  const commitValue = (): void => {
    if (b?.set === undefined) return;
    if (variant === "text") {
      b.set(input.value);
      return;
    }
    const n = parseNumber(input.value, unit);
    if (n !== null) b.set(n);
    else render();
  };
  on(input, "change", commitValue);
  on(input, "keydown", (ev) => {
    if (ev.key === "Enter") {
      commitValue();
      input.blur();
    } else if (ev.key === "Escape") {
      render();
      input.blur();
    } else if ((ev.key === "ArrowUp" || ev.key === "ArrowDown") && variant !== "text") {
      const step = (b?.range?.step ?? 1) * (ev.shiftKey ? 10 : 1);
      const n = parseNumber(input.value, unit) ?? 0;
      input.value = String(round(n + (ev.key === "ArrowUp" ? step : -step)));
      commitValue();
      ev.preventDefault();
    }
  });

  if (variant === "spin") {
    const [up, down] = extras[0]?.children ?? [];
    const bump = (dir: 1 | -1) => (): void => {
      const step = b?.range?.step ?? 1;
      const n = parseNumber(input.value, unit) ?? 0;
      b?.set?.(round(n + dir * step));
    };
    if (up instanceof HTMLElement) on(up, "click", bump(1));
    if (down instanceof HTMLElement) on(down, "click", bump(-1));
  }

  if (variant === "slide") {
    const arrow = extras[0];
    if (arrow instanceof HTMLElement) {
      on(arrow, "click", (ev) => {
        ev.stopPropagation();
        openSliderPopup(el, b, () => render());
      });
    }
  }

  if (variant === "combo") {
    const arrow = extras[0];
    if (arrow instanceof HTMLElement) {
      on(arrow, "click", (ev) => {
        ev.stopPropagation();
        const opts = b?.options?.() ?? parseValues(c.values);
        if (b?.set === undefined) return;
        const set = b.set;
        popMenu(
          el,
          opts.map((o) => ({ label: o, run: () => set(o) })),
        );
      });
    }
  }

  function render(): void {
    const v = b?.get?.();
    if (document.activeElement !== input) {
      input.value = v === null ? "" : String(v ?? "");
      input.placeholder = v === null ? "—" : "";
    }
    const enabled = b?.enabled?.() ?? b?.set !== undefined;
    input.toggleAttribute("disabled", !enabled);
    el.classList.toggle("disabled", !enabled);
  }

  return { el, update: render };
};

const round = (v: number): number => Math.round(v * 1000) / 1000;

/** The popup slider behind a `slide` control's arrow (§1.1). */
const openSliderPopup = (anchor: HTMLElement, b: Binding | undefined, done: () => void): void => {
  if (b?.set === undefined) return;
  closeAnyMenu();
  const range = b.range ?? { min: 0, max: 100, step: 1 };
  const track = h("div", { class: "trk" });
  const thumb = h("div", { class: "thm" });
  const slider = h("div", { class: "slider popup-slider" }, track, thumb);
  const pop = h("div", { class: "menu slider-pop" }, slider);
  document.body.append(pop);
  const r = anchor.getBoundingClientRect();
  pop.style.left = `${Math.min(r.left, window.innerWidth - pop.offsetWidth - 2)}px`;
  pop.style.top = `${r.bottom}px`;

  const place = (): void => {
    const v = Number(b.get?.() ?? range.min);
    const t = (v - range.min) / (range.max - range.min || 1);
    thumb.style.left = `${Math.max(0, Math.min(1, t)) * 100}%`;
  };
  const fromEvent = (ev: PointerEvent): number => {
    const box = slider.getBoundingClientRect();
    const t = Math.max(0, Math.min(1, (ev.clientX - box.left) / box.width));
    const step = range.step ?? 1;
    return Math.round((range.min + t * (range.max - range.min)) / step) * step;
  };
  on(slider, "pointerdown", (ev) => {
    slider.setPointerCapture(ev.pointerId);
    const drive = (e: PointerEvent): void => {
      const v = fromEvent(e);
      if (b.live !== undefined) b.live(v);
      else b.set?.(v);
      place();
      done();
    };
    drive(ev);
    const move = on(slider, "pointermove", drive);
    const up = on(slider, "pointerup", () => {
      move();
      up();
      b.commit?.();
      done();
    });
  });
  place();
  const stop = dismissOnOutside(pop, () => {
    stop();
    pop.remove();
  });
};

const makeSwatch = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const el = h("button", {
    class: "sw",
    type: "button",
    title: titleOf(c, b),
    "aria-label": c.label ?? "",
  });
  wireHint(app, el, hintFor(c, b));
  if (b?.action !== undefined) {
    const act = b.action;
    on(el, "click", () => act());
  }
  return {
    el,
    update: () => {
      const colour = b?.colour?.() ?? null;
      el.classList.toggle("none", colour === null);
      el.style.background = colour ?? "transparent";
      el.toggleAttribute("disabled", !(b?.enabled?.() ?? b?.action !== undefined));
    },
  };
};

const makeLabel = (c: SpecControl): Control => ({
  el: h("span", { class: "lbl", text: c.label ?? "" }),
  update: noop,
});

const makeSep = (): Control => ({ el: h("span", { class: "sep" }), update: noop });

/** Controls whose two-dimensional body belongs to the panel that owns them —
 * the panel supplies its own renderer and this is the placeholder for the rest. */
const makePlaceholder = (app: App, c: SpecControl, b: Binding | undefined): Control => {
  const el = h(
    "div",
    { class: `ctl-stub ${c.type ?? "unknown"}`, title: titleOf(c, b) },
    h("span", { class: "lbl", text: c.label ?? "" }),
  );
  wireHint(app, el, hintFor(c, b));
  return { el, update: noop };
};

/* ---------------------------------------------------------------- helpers -- */

const titleOf = (c: SpecControl, b: Binding | undefined): string => {
  const parts = [c.label ?? ""];
  if (c.shortcut !== undefined && c.shortcut !== null) parts.push(`(${c.shortcut})`);
  const hint = b?.hint;
  if (hint !== undefined) parts.push(`— ${hint}`);
  return parts.join(" ");
};

/** `"mm, cm, m, in"` → `["mm","cm","m","in"]`. Values that are prose rather
 * than a list come back empty, and the binding supplies options instead. */
export const parseValues = (values: string | null | undefined): string[] => {
  if (values === null || values === undefined) return [];
  // A `values` cell is either a comma-separated list of choices or prose
  // describing a range or an action. Only the former becomes options.
  const head = values.split(";")[0] ?? "";
  const parts = head.split(",").map((s) => s.trim());
  if (parts.length < 2) return [];
  const plausible = parts.every((s) => s !== "" && s.length <= 30 && !/[()–…]/.test(s));
  return plausible ? parts : [];
};

const firstValue = (c: SpecControl): string => {
  if (c.default !== null && c.default !== undefined) return c.default;
  const opts = parseValues(c.values);
  return opts[0] ?? "";
};

/** Field widths from tokens §5.2, chosen from what the control holds. */
const widthClass = (c: SpecControl, variant: string): string => {
  const label = (c.label ?? "").toLowerCase();
  if (variant === "text") return "len";
  if (/opacity|%|smooth|toleran|strength|zoom/.test(label)) return "pct";
  if (/angle|rotat|shear/.test(label)) return "angle";
  if (/count|steps|sides|points|copies/.test(label)) return "count";
  if (/width|weight|size|blur/.test(label)) return "pt";
  return "len";
};

const shortLabel = (label: string): string => {
  const words = label.replace(/…$/, "").split(/\s+/);
  if (words.length === 1) return (words[0] ?? "").slice(0, 3);
  return words
    .slice(0, 2)
    .map((w) => w[0] ?? "")
    .join("");
};

/* ----------------------------------------------------------------- public -- */

export const makeControl = (app: App, c: SpecControl, b?: Binding): Control => {
  if (c.kind === "sep") return makeSep();
  switch (c.type) {
    case "btn":
      return makeBtn(app, c, b);
    case "tgl":
      return makeToggle(app, c, b);
    case "radio":
      return makeRadio(app, c, b);
    case "split":
      return makeSplit(app, c, b);
    case "drop":
      return makeDrop(app, c, b);
    case "combo":
      return makeNumeric(app, c, b, "combo");
    case "spin":
      return makeNumeric(app, c, b, "spin");
    case "slide":
      return makeNumeric(app, c, b, "slide");
    case "text":
      return makeNumeric(app, c, b, "text");
    case "swatch":
      return makeSwatch(app, c, b);
    case "label":
      return makeLabel(c);
    case "sep":
      return makeSep();
    default:
      return makePlaceholder(app, c, b);
  }
};

/** Build a run of controls into `host`, returning their updaters. */
export const buildControls = (
  app: App,
  host: HTMLElement,
  controls: readonly SpecControl[],
  bindingFor: (c: SpecControl) => Binding | undefined,
): Control[] => {
  clear(host);
  const made: Control[] = [];
  for (const c of controls) {
    const ctl = makeControl(app, c, bindingFor(c));
    host.append(ctl.el);
    made.push(ctl);
  }
  for (const c of made) c.update();
  return made;
};
