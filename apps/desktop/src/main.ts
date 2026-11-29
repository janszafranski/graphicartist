/** Electron main process.
 *
 * The window is frameless because the title bar is part of the specified
 * chrome (UI spec §2.2), so the renderer draws its own caption buttons and
 * talks back through the preload bridge.
 */
import { BrowserWindow, app, dialog, ipcMain, nativeTheme, shell } from "electron";
import { existsSync, mkdirSync, writeFileSync } from "node:fs";
import { readFile, writeFile } from "node:fs/promises";
import { basename, dirname, join } from "node:path";

// The workspace package is `@jai/desktop`; without this the user-data
// directory would be a literal `@jai/desktop` path.
app.setName("just-a-illustration");

const isDev = process.env.JAI_DEV === "1";
const DEV_URL = process.env.JAI_DEV_URL ?? "http://localhost:5273";

/** Minimum window from UI spec §2.2. */
const MIN_WIDTH = 1024;
const MIN_HEIGHT = 700;

let mainWindow: BrowserWindow | null = null;

const rendererIndex = (): string => {
  // Packaged: resources/app/renderer/index.html. Unpackaged: the sibling
  // workspace's Vite output.
  const packaged = join(__dirname, "renderer", "index.html");
  if (existsSync(packaged)) return packaged;
  return join(__dirname, "..", "..", "renderer", "dist", "index.html");
};

const createWindow = (): void => {
  mainWindow = new BrowserWindow({
    width: 1440,
    height: 900,
    minWidth: MIN_WIDTH,
    minHeight: MIN_HEIGHT,
    frame: false,
    show: false,
    backgroundColor: nativeTheme.shouldUseDarkColors ? "#272d33" : "#f2f4f6",
    title: "just a… ILLUSTRATION",
    webPreferences: {
      preload: join(__dirname, "preload.cjs"),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: false,
      // The renderer is local content only; nothing is fetched from the web.
      webSecurity: true,
    },
  });

  mainWindow.once("ready-to-show", () => {
    mainWindow?.show();
    if (SCREENSHOT_PATH !== null) void captureAndQuit(SCREENSHOT_PATH);
  });

  if (isDev) {
    void mainWindow.loadURL(DEV_URL);
    mainWindow.webContents.openDevTools({ mode: "detach" });
  } else {
    const index = rendererIndex();
    if (!existsSync(index)) {
      // Fail loudly rather than showing an empty window.
      void mainWindow.loadURL(
        `data:text/html,${encodeURIComponent(
          `<body style="font:14px system-ui;padding:24px">` +
            `<h2>Renderer bundle missing</h2><p>Expected it at <code>${index}</code>.</p>` +
            `<p>Run <code>pnpm run build</code> first.</p></body>`,
        )}`,
      );
    } else {
      void mainWindow.loadFile(index);
    }
  }

  // External links open in the user's browser, never in the app window.
  mainWindow.webContents.setWindowOpenHandler(({ url }) => {
    void shell.openExternal(url);
    return { action: "deny" };
  });

  mainWindow.on("closed", () => {
    mainWindow = null;
  });
};

/* ------------------------------------------------------------ screenshot -- */

/** `JAI_SCREENSHOT=<path>` renders the window, writes a PNG of it and exits.
 * Used to attach evidence to a task and to eyeball the chrome without having
 * to drive a desktop by hand. `JAI_SCREENSHOT_SCRIPT` runs first, so a shot
 * can show the application doing something rather than sitting empty. */
const SCREENSHOT_PATH = process.env.JAI_SCREENSHOT ?? null;
const SCREENSHOT_SCRIPT = process.env.JAI_SCREENSHOT_SCRIPT ?? null;
const SCREENSHOT_DELAY = Number(process.env.JAI_SCREENSHOT_DELAY ?? "1200");

const captureAndQuit = async (path: string): Promise<void> => {
  const win = mainWindow;
  if (win === null) return;
  let status = 0;
  try {
    if (SCREENSHOT_SCRIPT !== null) {
      await win.webContents.executeJavaScript(SCREENSHOT_SCRIPT, true);
    }
    await new Promise((r) => setTimeout(r, Number.isFinite(SCREENSHOT_DELAY) ? SCREENSHOT_DELAY : 1200));
    const image = await win.webContents.capturePage();
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(path, image.toPNG());
    process.stdout.write(`screenshot: ${path}\n`);
  } catch (err) {
    process.stderr.write(`screenshot failed: ${err instanceof Error ? err.message : String(err)}\n`);
    status = 1;
  }
  app.exit(status);
};

/* ------------------------------------------------------------------- ipc -- */

const windowOf = (): BrowserWindow | null => mainWindow;

ipcMain.on("window:minimise", () => windowOf()?.minimize());
ipcMain.on("window:close", () => windowOf()?.close());
ipcMain.on("window:toggle-maximise", () => {
  const win = windowOf();
  if (win === null) return;
  if (win.isMaximized()) win.unmaximize();
  else win.maximize();
});
ipcMain.handle("window:is-maximised", () => windowOf()?.isMaximized() ?? false);

/* ------------------------------------------------------------------ files */

/** File filters, keyed by what the renderer is asking for. */
const FILTERS: Record<string, Electron.FileFilter[]> = {
  jai: [{ name: "just a… ILLUSTRATION drawing", extensions: ["jai"] }],
  svg: [{ name: "SVG", extensions: ["svg"] }],
  png: [{ name: "PNG image", extensions: ["png"] }],
};

interface OpenResult {
  path: string;
  name: string;
  bytes: Uint8Array;
}

ipcMain.handle("file:open", async (_e, kind: string): Promise<OpenResult | null> => {
  const win = windowOf();
  if (win === null) return null;
  const result = await dialog.showOpenDialog(win, {
    properties: ["openFile"],
    filters: FILTERS[kind] ?? [],
  });
  const path = result.filePaths[0];
  if (result.canceled || path === undefined) return null;
  return { path, name: basename(path), bytes: await readFile(path) };
});

/** With `JAI_SAVE_DIR` set, saves and exports go straight into that folder
 * under their suggested names instead of opening a dialog. That is what makes
 * the application scriptable — `demo.mjs` uses it to produce real files
 * through the real menu commands. */
const SAVE_DIR = process.env.JAI_SAVE_DIR ?? null;

ipcMain.handle(
  "file:save",
  async (
    _e,
    args: { path: string | null; suggested: string; kind: string; data: Uint8Array | string },
  ): Promise<string | null> => {
    const win = windowOf();
    if (win === null) return null;
    let target = args.path;
    if (target === null && SAVE_DIR !== null) {
      mkdirSync(SAVE_DIR, { recursive: true });
      target = join(SAVE_DIR, args.suggested);
    }
    if (target === null) {
      const result = await dialog.showSaveDialog(win, {
        defaultPath: args.suggested,
        filters: FILTERS[args.kind] ?? [],
      });
      if (result.canceled || result.filePath === "") return null;
      target = result.filePath;
    }
    await writeFile(target, typeof args.data === "string" ? args.data : Buffer.from(args.data));
    return target;
  },
);

ipcMain.handle("file:reveal", (_e, path: string) => {
  shell.showItemInFolder(path);
});

/* ------------------------------------------------------------ lifecycle -- */

// A second instance should focus the first, not open a rival window.
if (!app.requestSingleInstanceLock()) {
  app.quit();
} else {
  app.on("second-instance", () => {
    const win = windowOf();
    if (win === null) return;
    if (win.isMinimized()) win.restore();
    win.focus();
  });

  void app.whenReady().then(() => {
    createWindow();
    app.on("activate", () => {
      if (BrowserWindow.getAllWindows().length === 0) createWindow();
    });
  });

  app.on("window-all-closed", () => {
    if (process.platform !== "darwin") app.quit();
  });
}
