/** The only bridge between the renderer and the main process.
 *
 * Context isolation is on and node integration is off, so this exposes a
 * named, minimal surface rather than anything resembling `require`.
 */
import { contextBridge, ipcRenderer } from "electron";

export interface OpenedFile {
  path: string;
  name: string;
  bytes: Uint8Array;
}

export interface SaveRequest {
  /** Write straight to this path, or `null` to ask the user where. */
  path: string | null;
  suggested: string;
  kind: "jai" | "svg" | "png";
  data: Uint8Array | string;
}

const api = {
  window: {
    minimise: (): void => ipcRenderer.send("window:minimise"),
    toggleMaximise: (): void => ipcRenderer.send("window:toggle-maximise"),
    close: (): void => ipcRenderer.send("window:close"),
    isMaximised: (): Promise<boolean> => ipcRenderer.invoke("window:is-maximised") as Promise<boolean>,
  },
  file: {
    open: (kind: "jai" | "svg"): Promise<OpenedFile | null> =>
      ipcRenderer.invoke("file:open", kind) as Promise<OpenedFile | null>,
    save: (req: SaveRequest): Promise<string | null> =>
      ipcRenderer.invoke("file:save", req) as Promise<string | null>,
    reveal: (path: string): Promise<void> => ipcRenderer.invoke("file:reveal", path) as Promise<void>,
  },
  platform: process.platform,
};

contextBridge.exposeInMainWorld("jai", api);

export type JaiApi = typeof api;
