#!/usr/bin/env node
// Development launcher: start Vite, wait for it to answer, then open Electron
// pointed at the dev server so the renderer hot-reloads.

import { spawn } from "node:child_process";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, "..", "..");
const URL_ = "http://localhost:5273";

const run = (cmd, args, opts = {}) =>
  spawn(cmd, args, { stdio: "inherit", shell: process.platform === "win32", ...opts });

const vite = run("npx", ["vite", "--port", "5273", "--strictPort"], {
  cwd: join(repo, "apps", "renderer"),
});

const waitForServer = async (url, timeoutMs = 30_000) => {
  const deadline = Date.now() + timeoutMs;
  for (;;) {
    try {
      const res = await fetch(url);
      if (res.ok) return;
    } catch {
      // not up yet
    }
    if (Date.now() > deadline) throw new Error(`${url} did not come up in ${timeoutMs}ms`);
    await new Promise((r) => setTimeout(r, 250));
  }
};

// The main bundle still has to exist, even in dev.
await new Promise((resolve, reject) => {
  const b = run("node", [join(here, "build.mjs")]);
  b.on("exit", (code) => (code === 0 ? resolve() : reject(new Error(`build failed (${code})`))));
});

await waitForServer(URL_);

const electron = run("npx", ["electron", "."], {
  cwd: here,
  env: { ...process.env, JAI_DEV: "1", JAI_DEV_URL: URL_ },
});

const stop = () => {
  vite.kill();
  electron.kill();
};
electron.on("exit", () => {
  vite.kill();
  process.exit(0);
});
process.on("SIGINT", stop);
process.on("SIGTERM", stop);
