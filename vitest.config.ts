import { fileURLToPath } from "node:url";
import { defineConfig } from "vitest/config";

const pkg = (name: string): string =>
  fileURLToPath(new URL(`./packages/${name}/src/index.ts`, import.meta.url));

export default defineConfig({
  resolve: {
    alias: {
      "@jai/geom": pkg("geom"),
      "@jai/doc": pkg("doc"),
      "@jai/render": pkg("render"),
      "@jai/io": pkg("io"),
      "@spec": fileURLToPath(new URL("./spec", import.meta.url)),
    },
  },
  test: {
    include: ["packages/*/src/**/*.test.ts", "apps/*/src/**/*.test.ts"],
    environment: "node",
  },
});
