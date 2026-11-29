#!/usr/bin/env node
// Bundles the Electron main and preload scripts.
//
// esbuild rather than a third Vite config: these are two small CommonJS files
// with one external (`electron`), and that is all this needs to be.

import { build } from "esbuild";
import { cpSync, existsSync, mkdirSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const out = join(here, "dist");
mkdirSync(out, { recursive: true });

const common = {
  bundle: true,
  platform: "node",
  target: "node22",
  format: "cjs",
  external: ["electron"],
  sourcemap: true,
  logLevel: "info",
};

// The packaged application has no workspace around it, so the renderer bundle
// is copied in beside the main script. `main.ts` looks for it at dist/renderer.
const rendererDist = join(here, "..", "renderer", "dist");
if (existsSync(rendererDist)) {
  const target = join(out, "renderer");
  rmSync(target, { recursive: true, force: true });
  cpSync(rendererDist, target, { recursive: true });
  console.log("copied renderer bundle into dist/renderer");
} else {
  console.warn("renderer bundle missing - run `pnpm --filter @jai/renderer run build` first");
}

await Promise.all([
  build({ ...common, entryPoints: [join(here, "src/main.ts")], outfile: join(out, "main.cjs") }),
  build({
    ...common,
    entryPoints: [join(here, "src/preload.ts")],
    outfile: join(out, "preload.cjs"),
  }),
]);
