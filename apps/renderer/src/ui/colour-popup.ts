/** The colour popup behind every `swatch` control, and the Colour panel's
 * body — the same widget in two hosts.
 *
 * UI spec §10.3 Colour panel: an HSL wheel with a saturation/lightness
 * triangle, a hex field that is always present whatever the model, an opacity
 * slider, and a row of recent colours.
 */
import type { Paint } from "@jai/doc";
import { NO_PAINT, hexToHsl, hslToHex, isValidHex, rgbToHex, hexToRgb, solid } from "@jai/doc";
import { clamp } from "@jai/geom";
import type { App } from "../app.js";
import { dismissOnOutside, h, on } from "./dom.js";

export interface ColourEditor {
  readonly el: HTMLElement;
  /** Re-read the value from outside, e.g. after undo. */
  sync(paint: Paint): void;
}

const WHEEL = 92;
const RING = 13;

/** Build the wheel + triangle + sliders + hex + recents cluster. */
export const makeColourEditor = (
  app: App,
  initial: Paint,
  onChange: (paint: Paint) => void,
): ColourEditor => {
  let hsl = hexToHsl(initial.kind === "solid" ? initial.colour : "#000000");
  let alpha = initial.kind === "solid" ? initial.alpha : 1;

  const wheel = h("div", { class: "wheel" });
  const tri = h("div", { class: "tri" });
  const hueDot = h("div", { class: "pin hue" });
  const slDot = h("div", { class: "pin sl" });
  wheel.append(tri, hueDot, slDot);

  const hexInput = h("input", {
    class: "fld-input hex",
    type: "text",
    spellcheck: "false",
    "aria-label": "Hex colour",
  });
  const hexField = h("div", { class: "fld w-len" }, hexInput);

  const mkSlider = (
    label: string,
    min: number,
    max: number,
    read: () => number,
    write: (v: number) => void,
  ): HTMLElement => {
    const track = h("div", { class: "trk" });
    const thumb = h("div", { class: "thm" });
    const slider = h("div", { class: "slider" }, track, thumb);
    const value = h("span", { class: "sl-val", text: "" });
    const row = h("div", { class: "prow" }, h("span", { class: "lbl", text: label }), slider, value);
    const place = (): void => {
      const t = (read() - min) / (max - min || 1);
      thumb.style.left = `${clamp(t, 0, 1) * 100}%`;
      value.textContent = String(Math.round(read()));
    };
    on(slider, "pointerdown", (ev) => {
      slider.setPointerCapture(ev.pointerId);
      const drive = (e: PointerEvent): void => {
        const box = slider.getBoundingClientRect();
        write(min + clamp((e.clientX - box.left) / box.width, 0, 1) * (max - min));
        place();
        push();
      };
      drive(ev);
      const move = on(slider, "pointermove", drive);
      const up = on(slider, "pointerup", () => {
        move();
        up();
      });
    });
    sliders.push(place);
    return row;
  };

  const sliders: (() => void)[] = [];

  const rgbRow = (): HTMLElement => {
    const wrap = h("div", { class: "rgbrow" });
    const channels: ("r" | "g" | "b")[] = ["r", "g", "b"];
    for (const ch of channels) {
      const input = h("input", {
        class: "fld-input tiny",
        type: "text",
        "aria-label": ch.toUpperCase(),
      });
      const fld = h(
        "div",
        { class: "fld w-count" },
        h("span", { class: "u", text: ch.toUpperCase() }),
        input,
      );
      const read = (): number => hexToRgb(hslToHex(hsl))[ch];
      const place = (): void => {
        if (document.activeElement !== input) input.value = String(Math.round(read()));
      };
      on(input, "change", () => {
        const rgb = hexToRgb(hslToHex(hsl));
        const n = Number(input.value);
        if (Number.isFinite(n)) {
          rgb[ch] = clamp(n, 0, 255);
          hsl = hexToHsl(rgbToHex(rgb));
          push();
          refresh();
        }
      });
      sliders.push(place);
      wrap.append(fld);
    }
    return wrap;
  };

  const recents = h("div", { class: "swgrid recents" });
  const buildRecents = (): void => {
    recents.replaceChildren();
    const list = app.recent.length > 0 ? app.recent : app.palette.slice(0, 12);
    for (const c of list.slice(0, 12)) {
      const cell = h("i", { style: `background:${c}`, title: c });
      on(cell, "click", () => {
        hsl = hexToHsl(c);
        push();
        refresh();
      });
      recents.append(cell);
    }
  };

  const noneBtn = h("button", { class: "btn wide", type: "button", text: "None" });
  on(noneBtn, "click", () => onChange(NO_PAINT));

  const el = h(
    "div",
    { class: "colour-editor" },
    h("div", { class: "prow" }, wheel, h("div", { class: "col" }, hexField, rgbRow())),
    mkSlider(
      "S",
      0,
      100,
      () => hsl.s,
      (v) => (hsl = { ...hsl, s: v }),
    ),
    mkSlider(
      "L",
      0,
      100,
      () => hsl.l,
      (v) => (hsl = { ...hsl, l: v }),
    ),
    mkSlider(
      "A",
      0,
      100,
      () => alpha * 100,
      (v) => (alpha = v / 100),
    ),
    h("div", { class: "phdr", text: "Recent" }),
    recents,
    noneBtn,
  );

  /* --- wheel interaction: outer ring sets hue, inner area sets S/L ------- */

  const wheelPointer = (ev: PointerEvent): void => {
    const box = wheel.getBoundingClientRect();
    const cx = box.left + box.width / 2;
    const cy = box.top + box.height / 2;
    const dx = ev.clientX - cx;
    const dy = ev.clientY - cy;
    const r = Math.hypot(dx, dy);
    const inner = WHEEL / 2 - RING;
    if (r > inner) {
      // Hue ring. 0° is at the top, matching the mockup's conic gradient.
      const deg = (Math.atan2(dy, dx) * 180) / Math.PI;
      hsl = { ...hsl, h: (deg + 90 + 360) % 360 };
    } else {
      // Saturation/lightness triangle, mapped on its bounding square.
      const t = clamp((dx / inner + 1) / 2, 0, 1);
      const u = clamp((dy / inner + 1) / 2, 0, 1);
      hsl = { ...hsl, s: t * 100, l: (1 - u) * 100 };
    }
    push();
    refresh();
  };

  on(wheel, "pointerdown", (ev) => {
    wheel.setPointerCapture(ev.pointerId);
    wheelPointer(ev);
    const move = on(wheel, "pointermove", wheelPointer);
    const up = on(wheel, "pointerup", () => {
      move();
      up();
    });
  });

  on(hexInput, "change", () => {
    if (isValidHex(hexInput.value)) {
      hsl = hexToHsl(hexInput.value);
      push();
      refresh();
    } else {
      refresh();
    }
  });

  function push(): void {
    onChange(solid(hslToHex(hsl), alpha));
  }

  function refresh(): void {
    const hex = hslToHex(hsl);
    if (document.activeElement !== hexInput) hexInput.value = hex;
    const inner = WHEEL / 2 - RING;
    const rad = ((hsl.h - 90) * Math.PI) / 180;
    const ringR = WHEEL / 2 - RING / 2;
    hueDot.style.left = `${WHEEL / 2 + Math.cos(rad) * ringR - 4}px`;
    hueDot.style.top = `${WHEEL / 2 + Math.sin(rad) * ringR - 4}px`;
    slDot.style.left = `${WHEEL / 2 + ((hsl.s / 100) * 2 - 1) * inner - 4}px`;
    slDot.style.top = `${WHEEL / 2 + ((1 - hsl.l / 100) * 2 - 1) * inner - 4}px`;
    tri.style.background = `linear-gradient(170deg, #ffffff 0%, ${hslToHex({
      h: hsl.h,
      s: 100,
      l: 50,
    })} 55%, #121417 100%)`;
    for (const place of sliders) place();
    buildRecents();
  }

  refresh();

  return {
    el,
    sync: (paint) => {
      if (paint.kind === "solid") {
        hsl = hexToHsl(paint.colour);
        alpha = paint.alpha;
      }
      refresh();
    },
  };
};

/** Open the editor as a popup under a swatch button. */
export const openColourPopup = (
  app: App,
  current: Paint,
  onChange: (paint: Paint) => void,
): void => {
  document.querySelector(".colour-pop")?.remove();
  const editor = makeColourEditor(app, current, onChange);
  const pop = h("div", { class: "menu colour-pop" }, editor.el);
  document.body.append(pop);

  // Anchor to whatever currently has focus, which is the swatch just clicked.
  const anchor = document.activeElement;
  const r =
    anchor instanceof HTMLElement
      ? anchor.getBoundingClientRect()
      : new DOMRect(40, 80, 0, 0);
  pop.style.left = `${Math.max(2, Math.min(r.left, window.innerWidth - pop.offsetWidth - 2))}px`;
  pop.style.top = `${Math.min(r.bottom + 2, window.innerHeight - pop.offsetHeight - 2)}px`;

  const stop = dismissOnOutside(pop, () => {
    stop();
    pop.remove();
  });
};
