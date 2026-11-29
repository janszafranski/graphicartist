/** Open, save and export, as seen from the renderer.
 *
 * The renderer never touches the filesystem. It builds the bytes and hands
 * them to the preload bridge, which is the only thing with file access —
 * which is what makes `contextIsolation` worth having.
 */
import { cmd } from "@jai/doc";
import {
  JaiFormatError,
  exportSvg,
  exportPngBytes,
  importSvgDocument,
  readJai,
  writeJai,
} from "@jai/io";
import type { App } from "./app.js";

interface OpenedFile {
  path: string;
  name: string;
  bytes: Uint8Array;
}

interface SaveRequest {
  path: string | null;
  suggested: string;
  kind: "jai" | "svg" | "png";
  data: Uint8Array | string;
}

interface FileBridge {
  open: (kind: "jai" | "svg") => Promise<OpenedFile | null>;
  save: (req: SaveRequest) => Promise<string | null>;
  reveal: (path: string) => Promise<void>;
}

const bridge = (): FileBridge | null =>
  (window.jai?.file as FileBridge | undefined) ?? null;

export const canUseFiles = (): boolean => bridge() !== null;

const baseName = (title: string): string => title.replace(/[/\\?%*:|"<>]/g, "-");

/* -------------------------------------------------------------------- jai */

export const openDocument = async (app: App): Promise<void> => {
  const files = bridge();
  if (files === null) {
    app.flash("Opening files needs the desktop shell");
    return;
  }
  const picked = await files.open("jai");
  if (picked === null) return;
  try {
    const bundle = readJai(picked.bytes);
    app.store.load({ doc: bundle.doc, selection: [...bundle.selection] });
    app.filePath = picked.path;
    app.fitPage();
    app.flash(`Opened ${picked.name}`);
  } catch (err) {
    app.flash(err instanceof JaiFormatError ? err.message : "Could not open that file");
  }
};

export const saveDocument = async (app: App, saveAs: boolean): Promise<boolean> => {
  const files = bridge();
  if (files === null) {
    app.flash("Saving needs the desktop shell");
    return false;
  }
  const bytes = writeJai(app.store.state);
  const path = await files.save({
    path: saveAs ? null : app.filePath,
    suggested: `${baseName(app.store.doc.title)}.jai`,
    kind: "jai",
    data: bytes,
  });
  if (path === null) return false;
  app.filePath = path;
  app.store.markSaved();
  app.emit("title");
  app.flash(`Saved ${path.split("/").pop() ?? path}`);
  return true;
};

/* -------------------------------------------------------------------- svg */

export type ExportScope = "page" | "selection";

export const exportSvgFile = async (app: App, scope: ExportScope = "page"): Promise<void> => {
  const files = bridge();
  if (files === null) {
    app.flash("Exporting needs the desktop shell");
    return;
  }
  if (scope === "selection" && app.store.selection.length === 0) {
    app.flash("Nothing is selected");
    return;
  }
  const svg = exportSvg(
    app.store.doc,
    scope === "selection" ? { only: new Set(app.store.selection) } : {},
  );
  const suffix = scope === "selection" ? "-selection" : "";
  const path = await files.save({
    path: null,
    suggested: `${baseName(app.store.doc.title)}${suffix}.svg`,
    kind: "svg",
    data: svg,
  });
  if (path !== null) app.flash(`Exported ${path.split("/").pop() ?? path}`);
};

export const importSvgFile = async (app: App): Promise<void> => {
  const files = bridge();
  if (files === null) {
    app.flash("Importing needs the desktop shell");
    return;
  }
  const picked = await files.open("svg");
  if (picked === null) return;
  const text = new TextDecoder().decode(picked.bytes);
  const parsed = new DOMParser().parseFromString(text, "image/svg+xml");
  if (parsed.getElementsByTagName("parsererror").length > 0) {
    app.flash("That file is not valid SVG");
    return;
  }

  // Ids are allocated from the document, so an import can never collide with
  // what is already there.
  const allocated: string[] = [];
  const result = importSvgDocument(parsed.documentElement, (prefix) => {
    const id = `${prefix}i${app.store.doc.nextId + allocated.length}`;
    allocated.push(id);
    return id;
  });

  if (result.nodes.length === 0) {
    app.flash("Nothing in that SVG could be imported");
    return;
  }
  for (const node of result.nodes) cmd.insertNode(app.store, node, `Import ${picked.name}`);
  app.store.select(result.nodes.map((n) => n.id));
  const note = result.warnings.length > 0 ? ` (${result.warnings.length} notes)` : "";
  app.flash(`Imported ${result.nodes.length} objects${note}`);
};

/* -------------------------------------------------------------------- png */

export interface PngOptions {
  dpi: number;
  transparent: boolean;
}

export const exportPngFile = async (app: App, opts: PngOptions): Promise<void> => {
  const files = bridge();
  if (files === null) {
    app.flash("Exporting needs the desktop shell");
    return;
  }
  const bytes = await exportPngBytes(app.store.doc, {
    dpi: opts.dpi,
    transparent: opts.transparent,
  });
  const path = await files.save({
    path: null,
    suggested: `${baseName(app.store.doc.title)}.png`,
    kind: "png",
    data: bytes,
  });
  if (path !== null) app.flash(`Exported ${path.split("/").pop() ?? path} at ${opts.dpi} dpi`);
};
