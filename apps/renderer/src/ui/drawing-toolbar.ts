import type { App } from "../app.js";
import { spec } from "../spec.js";
import { dismissOnOutside, h, on, setIcon, svgUse } from "./dom.js";
import { iconHint } from "../spec.js";
import { toolIcon } from "./icons.js";
import type { Region } from "./titlebar.js";

/** Flyout behaviour, UI spec §5.2: press-and-hold or click the corner arrow
 * opens the member strip; choosing a member makes it the group's current tool
 * and the group button adopts its icon. */
const HOLD_MS = 220;

interface Slot {
  readonly el: HTMLElement;
  readonly icon: SVGSVGElement | null;
  readonly groupId: string;
  readonly memberIds: string[];
}

export const makeDrawingToolbar = (app: App): Region => {
  const el = h("div", { class: "toolcol" });
  const slots: Slot[] = [];

  for (const entry of spec.drawingToolbar) {
    if (entry.kind === "sep") {
      el.append(h("span", { class: "sep" }));
      continue;
    }
    const groupId = entry.id;
    if (groupId === undefined) continue;
    const members = entry.flyout === true ? (entry.members ?? []) : [];
    const memberIds = members.length > 0 ? members.map((m) => m.id) : [groupId];
    const initial = memberIds[0] ?? groupId;
    app.flyoutChoice.set(groupId, initial);

    const iconEl = svgUse(toolIcon(entry.flyout === true ? initial : groupId));
    const btn = h(
      "button",
      {
        class: `tool${members.length > 0 ? " fly" : ""}`,
        type: "button",
        title: titleFor(entry.label ?? groupId, entry.key),
        "aria-label": entry.label ?? groupId,
        "data-group": groupId,
      },
      iconEl,
    );

    const hint = iconHint(toolIcon(initial)) ?? entry.label ?? "";
    on(btn, "pointerenter", () => app.setHoverHint(hint));
    on(btn, "pointerleave", () => app.setHoverHint(null));

    let holdTimer: number | null = null;
    const clearHold = (): void => {
      if (holdTimer !== null) window.clearTimeout(holdTimer);
      holdTimer = null;
    };

    if (members.length > 0) {
      on(btn, "pointerdown", () => {
        clearHold();
        holdTimer = window.setTimeout(() => {
          holdTimer = null;
          openFlyout(app, btn, groupId, members);
        }, HOLD_MS);
      });
      on(btn, "pointerup", () => {
        const wasHold = holdTimer === null;
        clearHold();
        if (!wasHold) app.setTool(app.flyoutChoice.get(groupId) ?? initial);
      });
      on(btn, "pointerleave", clearHold);
      // The corner arrow area opens the flyout immediately.
      on(btn, "contextmenu", (ev) => {
        ev.preventDefault();
        openFlyout(app, btn, groupId, members);
      });
    } else {
      on(btn, "click", () => app.setTool(groupId));
    }

    el.append(btn);
    slots.push({ el: btn, icon: iconEl, groupId, memberIds });
  }

  return {
    el,
    update: () => {
      for (const slot of slots) {
        const chosen = app.flyoutChoice.get(slot.groupId);
        const active = slot.memberIds.includes(app.activeTool);
        slot.el.classList.toggle("on", active);
        if (slot.icon !== null && chosen !== undefined && slot.memberIds.length > 1) {
          setIcon(slot.icon, toolIcon(chosen));
        }
      }
    },
  };
};

const titleFor = (label: string, key: string | null | undefined): string =>
  key === null || key === undefined ? label : `${label} (${key})`;

const openFlyout = (
  app: App,
  anchor: HTMLElement,
  groupId: string,
  members: { label: string; id: string }[],
): void => {
  const existing = document.querySelector(".flyout");
  existing?.remove();

  const strip = h("div", { class: "flyout" });
  const tip = h("span", { class: "tip", text: "" });
  for (const m of members) {
    const b = h(
      "button",
      { class: "tool", type: "button", title: m.label, "aria-label": m.label },
      svgUse(toolIcon(m.id)),
    );
    b.classList.toggle("on", app.flyoutChoice.get(groupId) === m.id);
    on(b, "pointerenter", () => {
      tip.textContent = m.label;
      app.setHoverHint(iconHint(toolIcon(m.id)) ?? m.label);
    });
    on(b, "click", () => {
      app.chooseFlyoutMember(groupId, m.id);
      close();
    });
    strip.append(b);
  }
  strip.append(tip);

  const r = anchor.getBoundingClientRect();
  strip.style.top = `${r.top}px`;
  document.body.append(strip);
  // Keep the strip on screen when a 14-member flyout runs past the edge.
  const sw = strip.offsetWidth;
  strip.style.left = `${Math.min(r.right + 2, window.innerWidth - sw - 4)}px`;

  const stop = dismissOnOutside(strip, () => close());
  function close(): void {
    stop();
    strip.remove();
  }
};
