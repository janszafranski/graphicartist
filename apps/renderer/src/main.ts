/** Application entry point: assembles the chrome, then keeps it in step with
 * the store and the UI state. */
import "@mockups/tokens.css";
import "@mockups/controls.css";
import "./styles/shell.css";
import sprite from "@assets/icons/sprite.svg?raw";

import { cmd } from "@jai/doc";
import { accelerators, actionById } from "./actions.js";
import { App } from "./app.js";
import { makeCanvasHost } from "./canvas/host.js";
import { makeContextToolbar } from "./ui/context-toolbar.js";
import { closeAnyMenu } from "./ui/controls.js";
import { installSprite, h, on } from "./ui/dom.js";
import { makeDrawingToolbar } from "./ui/drawing-toolbar.js";
import { makeMenuBar } from "./ui/menubar.js";
import { makeStandardToolbar } from "./ui/standard-toolbar.js";
import { makeHintBar, makeStatusBar } from "./ui/statusbar.js";
import { makeStudio } from "./ui/studio.js";
import { makeTitleBar } from "./ui/titlebar.js";

const boot = (): void => {
  installSprite(sprite);

  const root = document.getElementById("app");
  if (root === null) throw new Error("#app is missing from index.html");

  const app = new App();

  const titleBar = makeTitleBar(app);
  const menuBar = makeMenuBar(app);
  const standardToolbar = makeStandardToolbar(app);
  const contextToolbar = makeContextToolbar(app);
  const drawingToolbar = makeDrawingToolbar(app);
  const canvas = makeCanvasHost(app);
  const studio = makeStudio(app);
  const statusBar = makeStatusBar(app);
  const hintBar = makeHintBar(app);

  const bottomGrip = h("div", { class: "botgrip", title: "Bottom dock" });
  const mid = h("div", { class: "mid" }, drawingToolbar.el, canvas.el, studio.el);

  root.append(
    titleBar.el,
    menuBar.el,
    standardToolbar.el,
    contextToolbar.el,
    mid,
    bottomGrip,
    statusBar.el,
    hintBar.el,
  );

  canvas.onCursorMove((at) => statusBar.setCursor(at));

  /* --------------------------------------------------------- refreshing -- */

  const refresh = (): void => {
    root.classList.toggle("no-rulers", !app.prefs.rulers);
    root.classList.toggle("no-toolbar", !app.prefs.standardToolbar);
    root.classList.toggle("no-hintbar", !app.prefs.hintBar);
    titleBar.update();
    menuBar.update();
    standardToolbar.update();
    contextToolbar.update();
    drawingToolbar.update();
    studio.update();
    statusBar.update();
    // The hint bar needs the tool's current step, which only the tool knows.
    app.setToolHint(canvas.activeTool().hint(app, canvas.activeTool().isDragging?.() ?? false));
    hintBar.update();
  };

  // One refresh per frame however many events arrive; the chrome is cheap but
  // a drag fires pointermove far faster than it needs redrawing.
  let queued = false;
  const scheduleRefresh = (): void => {
    if (queued) return;
    queued = true;
    requestAnimationFrame(() => {
      queued = false;
      refresh();
    });
  };

  app.on(scheduleRefresh);
  app.store.subscribe(scheduleRefresh);

  /* -------------------------------------------------------- accelerators -- */

  const accels = accelerators();

  on(window, "keydown", (ev) => {
    const target = ev.target;
    const typing =
      target instanceof HTMLInputElement || target instanceof HTMLTextAreaElement;

    if (ev.key === "Escape") {
      closeAnyMenu();
      canvas.activeTool().cancel?.(app);
      scheduleRefresh();
      return;
    }

    if (typing) return;

    // Delete has no menu accelerator of its own in the spec's table.
    if (ev.key === "Delete" || ev.key === "Backspace") {
      if (app.store.selection.length > 0) {
        cmd.deleteSelection(app.store);
        ev.preventDefault();
        return;
      }
    }

    // Give the tool first refusal on arrow keys and the like.
    if (
      canvas.activeTool().onKeyDown?.(ev.key, {
        app,
        shift: ev.shiftKey,
        alt: ev.altKey,
        ctrl: ev.ctrlKey || ev.metaKey,
      }) === true
    ) {
      ev.preventDefault();
      return;
    }

    const key = ev.key.toLowerCase();
    const ctrl = ev.ctrlKey || ev.metaKey;
    for (const a of accels) {
      if (a.key !== key && !(a.key === "+" && key === "=")) continue;
      if (a.ctrl !== ctrl) continue;
      if (a.shift !== ev.shiftKey) continue;
      if (a.actionId !== undefined) {
        const action = actionById(a.actionId);
        if (action !== undefined && (action.enabled?.(app) ?? true)) {
          action.run(app);
          ev.preventDefault();
          return;
        }
      } else if (a.toolId !== undefined && !ctrl) {
        app.setTool(a.toolId);
        ev.preventDefault();
        return;
      }
    }
  });

  /* ------------------------------------------------------------- startup -- */

  app.setTheme(app.prefs.theme);
  // Fit the page once the grid has settled, so the viewport knows its size.
  requestAnimationFrame(() => {
    canvas.resize();
    app.fitPage();
    refresh();
  });

  refresh();
  app.flash("Ready");
};

boot();
