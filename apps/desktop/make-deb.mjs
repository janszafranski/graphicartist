#!/usr/bin/env node
// Builds the Debian package from `release/linux-unpacked`.
//
// Why not electron-builder's own deb target: it shells out to a bundled `fpm`,
// which carries its own Ruby built against `libcrypt.so.1`. Arch dropped that
// soname, so fpm cannot start on this machine at all — and the ABI-compatible
// shim trick fails on symbol versioning. A .deb is an `ar` archive of three
// members, and `ar` and `tar` are both here, so we build it directly.
//
// The AppImage still comes from electron-builder; only the deb is ours.
//
//   node make-deb.mjs            build release/<name>_<version>_amd64.deb

import { execFileSync } from "node:child_process";
import {
  chmodSync,
  cpSync,
  existsSync,
  mkdirSync,
  readFileSync,
  rmSync,
  statSync,
  symlinkSync,
  writeFileSync,
  readdirSync,
} from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const pkg = JSON.parse(readFileSync(join(here, "package.json"), "utf8"));
const cfg = pkg.build;
const linux = cfg.linux ?? {};
const deb = cfg.deb ?? {};

const unpacked = join(here, "release", "linux-unpacked");
if (!existsSync(unpacked)) {
  console.error("release/linux-unpacked is missing — run electron-builder first.");
  process.exit(1);
}

const name = cfg.executableName;
const version = pkg.version;
const arch = "amd64";
const installDir = `/opt/${cfg.productName}`;
const stage = join(here, "release", ".deb-stage");

rmSync(stage, { recursive: true, force: true });

/* ------------------------------------------------------------------ data -- */

const dataRoot = join(stage, "data");
mkdirSync(join(dataRoot, "opt"), { recursive: true });
cpSync(unpacked, join(dataRoot, installDir.slice(1)), { recursive: true });

// `chrome-sandbox` must be setuid root; the postinst below sets that.
mkdirSync(join(dataRoot, "usr/bin"), { recursive: true });
symlinkSync(`${installDir}/${name}`, join(dataRoot, "usr/bin", name));

mkdirSync(join(dataRoot, "usr/share/applications"), { recursive: true });
const entry = linux.desktop?.entry ?? {};
const desktop = [
  "[Desktop Entry]",
  `Name=${cfg.productName}`,
  `Comment=${linux.synopsis ?? pkg.description ?? ""}`,
  `Exec=${name} %U`,
  `Icon=${name}`,
  "Terminal=false",
  "Type=Application",
  `Categories=${linux.category ?? "Graphics"};`,
  `StartupWMClass=${name}`,
  ...Object.entries(entry).map(([k, v]) => `${k}=${v}`),
  "",
].join("\n");
writeFileSync(join(dataRoot, "usr/share/applications", `${name}.desktop`), desktop);

const iconDir = join(dataRoot, "usr/share/icons/hicolor/512x512/apps");
mkdirSync(iconDir, { recursive: true });
cpSync(join(here, linux.icon ?? "build/icon.png"), join(iconDir, `${name}.png`));

/* --------------------------------------------------------------- control -- */

const du = (dir) => {
  let total = 0;
  for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = join(dir, e.name);
    if (e.isSymbolicLink()) continue;
    if (e.isDirectory()) total += du(p);
    else total += statSync(p).size;
  }
  return total;
};
const installedKb = Math.ceil(du(dataRoot) / 1024);

const description = (linux.description ?? pkg.description ?? "")
  .split("\n")
  .map((l) => (l.trim() === "" ? " ." : ` ${l.trim()}`))
  .join("\n");

const controlRoot = join(stage, "control");
mkdirSync(controlRoot, { recursive: true });
writeFileSync(
  join(controlRoot, "control"),
  [
    `Package: ${name}`,
    `Version: ${version}`,
    `Architecture: ${arch}`,
    `Maintainer: ${deb.maintainer}`,
    `Installed-Size: ${installedKb}`,
    `Depends: ${(deb.depends ?? []).join(", ")}`,
    `Section: ${deb.section ?? "graphics"}`,
    "Priority: optional",
    `Homepage: ${pkg.homepage}`,
    `Description: ${linux.synopsis ?? pkg.description}`,
    description,
    "",
  ].join("\n"),
);

// Electron's sandbox helper needs the setuid bit, which tar cannot carry
// portably — set it on install, as electron-builder's own deb does.
const postinst = `#!/bin/sh
set -e
chmod 4755 '${installDir}/chrome-sandbox' || true
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -q /usr/share/icons/hicolor || true
fi
`;
writeFileSync(join(controlRoot, "postinst"), postinst, { mode: 0o755 });
chmodSync(join(controlRoot, "postinst"), 0o755);

/* ----------------------------------------------------------------- build -- */

const out = join(here, "release", `${name}_${version}_${arch}.deb`);
rmSync(out, { force: true });

const tar = (cwd, outFile) =>
  execFileSync(
    "tar",
    ["--numeric-owner", "--owner=0", "--group=0", "--sort=name", "-czf", outFile, "."],
    { cwd, stdio: "inherit" },
  );

writeFileSync(join(stage, "debian-binary"), "2.0\n");
tar(controlRoot, join(stage, "control.tar.gz"));
tar(dataRoot, join(stage, "data.tar.gz"));

// Members must be in this order, and `ar` must not write a symbol index.
execFileSync("ar", ["rcD", out, "debian-binary", "control.tar.gz", "data.tar.gz"], {
  cwd: stage,
  stdio: "inherit",
});

rmSync(stage, { recursive: true, force: true });
console.log(`deb: ${out} (${(statSync(out).size / 1024 / 1024).toFixed(1)} MB)`);
