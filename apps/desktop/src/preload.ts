/** The only bridge between the renderer and the main process.
 *
 * Context isolation is on and node integration is off, so this exposes a
 * named, minimal surface rather than anything resembling `require`.
 */
import { contextBridge, ipcRenderer } from "electron";

const api = {
  window: {
    minimise: (): void => ipcRenderer.send("window:minimise"),
    toggleMaximise: (): void => ipcRenderer.send("window:toggle-maximise"),
    close: (): void => ipcRenderer.send("window:close"),
    isMaximised: (): Promise<boolean> => ipcRenderer.invoke("window:is-maximised") as Promise<boolean>,
  },
  platform: process.platform,
};

contextBridge.exposeInMainWorld("jai", api);

export type JaiApi = typeof api;
