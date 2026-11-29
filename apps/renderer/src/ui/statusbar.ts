/** Status bar (UI spec §12.5): cursor position, selection size, page
 * navigation, the three view toggles, and the zoom cluster. */
import { cmd, selectionBounds } from "@jai/doc";
import { applyScale, formatLength } from "@jai/geom";
import { clamp } from "@jai/geom";
import { MAX_ZOOM, MIN_ZOOM, zoomStep } from "@jai/render";
import { actionById } from "../actions.js";
import type { App } from "../app.js";
import { popMenu } from "./controls.js";
import { h, on, svgUse } from "./dom.js";
import type { Region } from "./titlebar.js";

export interface StatusBar extends Region {
  /** Called on every pointer move over the canvas. */
  setCursor(at: { x: number; y: number } | null): void;
}

export const makeStatusBar = (app: App): StatusBar => {
  const cursor = h("span", { class: "sb-cursor", text: "" });
  const size = h("span", { class: "sb-size", text: "" });

  const iconBtn = (icon: string, title: string, run: () => void): HTMLButtonElement => {
    const b = h("button", { class: "btn", type: "button", title, "aria-label": title }, svgUse(icon));
    on(b, "click", run);
    on(b, "pointerenter", () => app.setHoverHint(title));
    on(b, "pointerleave", () => app.setHoverHint(null));
    return b;
  };

  const pageField = h("input", { class: "fld-input", type: "text", "aria-label": "Page" });
  const pageBox = h("div", { class: "fld pagefld w-count" }, pageField);
  const first = iconBtn("act-first-page", "First page", () => undefined);
  const prev = iconBtn("act-prev-page", "Previous page", () => undefined);
  const next = iconBtn("act-next-page", "Next page", () => undefined);
  const last = iconBtn("act-last-page", "Last page", () => undefined);
  const addPage = iconBtn("act-add-page", "Add page", () => undefined);

  const gridTgl = iconBtn("act-grid", "Grid", () => actionById("view/grid")?.run(app));
  const guidesTgl = iconBtn("act-guides", "Guides", () => actionById("view/guides")?.run(app));
  const snapTgl = iconBtn("act-snap", "Snapping", () =>
    cmd.setSnap(app.store, { enabled: !app.store.doc.snap.enabled }),
  );

  const zoomOut = iconBtn("std-zoom-out", "Zoom out", () =>
    app.setViewport(zoomStep(app.viewport, -1)),
  );
  const zoomIn = iconBtn("std-zoom-in", "Zoom in", () => app.setViewport(zoomStep(app.viewport, 1)));
  const fitPage = iconBtn("std-fit-page", "Fit page", () => app.fitPage());

  const track = h("div", { class: "trk" });
  const thumb = h("div", { class: "thm" });
  const zoomSlider = h("div", { class: "slider zoomslider" }, track, thumb);

  // The slider is logarithmic, or the useful 25–400% band would be a sliver.
  const zoomToT = (z: number): number =>
    (Math.log(z) - Math.log(MIN_ZOOM)) / (Math.log(MAX_ZOOM) - Math.log(MIN_ZOOM));
  const tToZoom = (t: number): number =>
    Math.exp(Math.log(MIN_ZOOM) + t * (Math.log(MAX_ZOOM) - Math.log(MIN_ZOOM)));

  on(zoomSlider, "pointerdown", (ev) => {
    zoomSlider.setPointerCapture(ev.pointerId);
    const drive = (e: PointerEvent): void => {
      const box = zoomSlider.getBoundingClientRect();
      const t = clamp((e.clientX - box.left) / box.width, 0, 1);
      app.setViewport({ ...app.viewport, zoom: tToZoom(t) });
    };
    drive(ev);
    const offMove = on(zoomSlider, "pointermove", drive);
    const offUp = on(zoomSlider, "pointerup", () => {
      offMove();
      offUp();
    });
  });

  const zoomValue = h("div", { class: "fld drop w-pct", tabIndex: 0 }, h("span", { text: "100%" }));
  on(zoomValue, "click", () => {
    popMenu(
      zoomValue,
      [25, 50, 75, 100, 150, 200, 400, 800].map((p) => ({
        label: `${p}%`,
        run: () => app.setViewport({ ...app.viewport, zoom: p / 100 }),
      })),
      "right",
    );
  });

  const el = h(
    "div",
    { class: "statusbar row" },
    cursor,
    h("span", { class: "sep" }),
    size,
    h("span", { class: "spacer" }),
    first,
    prev,
    pageBox,
    next,
    last,
    addPage,
    h("span", { class: "sep" }),
    gridTgl,
    guidesTgl,
    snapTgl,
    h("span", { class: "sep" }),
    zoomOut,
    zoomSlider,
    zoomIn,
    zoomValue,
    fitPage,
  );

  let at: { x: number; y: number } | null = null;

  return {
    el,
    setCursor: (p) => {
      at = p;
      const unit = app.units;
      const scale = app.store.doc.drawingScale;
      if (p === null) {
        cursor.textContent = "";
        return;
      }
      const x = formatLength(applyScale(p.x - app.originX, scale), unit);
      const y = formatLength(applyScale(p.y - app.originY, scale), unit);
      cursor.textContent = `⌖ ${x}, ${y} ${unit}`;
    },
    update: () => {
      const doc = app.store.doc;
      const unit = doc.units;
      const b = selectionBounds(doc, app.store.selection);
      size.textContent =
        b === null
          ? ""
          : `W ${formatLength(applyScale(b.w, doc.drawingScale), unit)} × H ${formatLength(
              applyScale(b.h, doc.drawingScale),
              unit,
            )} ${unit}`;

      pageField.value = `${doc.activePage + 1} / ${doc.pages.length}`;
      gridTgl.classList.toggle("on", doc.grid.visible);
      guidesTgl.classList.toggle("on", doc.guidesVisible);
      snapTgl.classList.toggle("on", doc.snap.enabled);

      const pct = Math.round(app.viewport.zoom * 100);
      zoomValue.firstElementChild?.replaceChildren(document.createTextNode(`${pct}%`));
      thumb.style.left = `${clamp(zoomToT(app.viewport.zoom), 0, 1) * 100}%`;

      // Keep the readout in step when the pointer has not moved but the unit or
      // the drawing scale has.
      if (at !== null) {
        const x = formatLength(applyScale(at.x - app.originX, doc.drawingScale), unit);
        const y = formatLength(applyScale(at.y - app.originY, doc.drawingScale), unit);
        cursor.textContent = `⌖ ${x}, ${y} ${unit}`;
      }
    },
  };
};

export const makeHintBar = (app: App): Region => {
  const text = h("span", { class: "hint-text", text: "" });
  const slot = h("span", { class: "slot", text: "" });
  const el = h("div", { class: "hintbar" }, text, slot);
  return {
    el,
    update: () => {
      // Priority order from UI spec §12.6.
      const hover = app.hoverHint;
      const selectionLine = describeSelection(app);
      text.textContent = hover ?? (app.toolHint !== "" ? app.toolHint : selectionLine);
      slot.textContent = app.statusMessage;
    },
  };
};

const describeSelection = (app: App): string => {
  const ids = app.store.selection;
  if (ids.length === 0) return "";
  const doc = app.store.doc;
  const unit = doc.units;
  const b = selectionBounds(doc, ids);
  if (ids.length > 1) {
    return b === null
      ? `${ids.length} objects selected`
      : `${ids.length} objects — ${formatLength(b.w, unit)} × ${formatLength(b.h, unit)} ${unit}`;
  }
  const node = ids[0] === undefined ? null : findNodeSafe(app, ids[0]);
  if (node === null) return "";
  const page = doc.pages[doc.activePage];
  const layer = page?.layers.find((l) => l.children.some((c) => c.id === node.id));
  const where = layer === undefined ? "" : `, layer "${layer.name}"`;
  const dims =
    b === null ? "" : ` — ${formatLength(b.w, unit)} × ${formatLength(b.h, unit)} ${unit}`;
  return `${node.name}${dims}${where}`;
};

const findNodeSafe = (app: App, id: string): { id: string; name: string } | null => {
  const doc = app.store.doc;
  for (const page of doc.pages) {
    for (const layer of page.layers) {
      const found = layer.children.find((c) => c.id === id);
      if (found !== undefined) return found;
    }
  }
  return null;
};
