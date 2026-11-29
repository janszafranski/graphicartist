import { fileURLToPath } from "node:url";
import { defineConfig } from "vite";

const repoRoot = fileURLToPath(new URL("../..", import.meta.url));

export default defineConfig({
  // Electron loads the bundle over file://, so every asset URL must be relative.
  base: "./",
  resolve: {
    alias: {
      "@jai/geom": `${repoRoot}packages/geom/src/index.ts`,
      "@jai/doc": `${repoRoot}packages/doc/src/index.ts`,
      "@jai/render": `${repoRoot}packages/render/src/index.ts`,
      "@jai/io": `${repoRoot}packages/io/src/index.ts`,
      "@spec": `${repoRoot}spec`,
      "@assets": `${repoRoot}assets`,
      "@mockups": `${repoRoot}mockups`,
    },
  },
  server: {
    port: 5273,
    strictPort: true,
    fs: { allow: [repoRoot] },
  },
  build: {
    outDir: "dist",
    emptyOutDir: true,
    target: "chrome130",
    sourcemap: true,
  },
});
