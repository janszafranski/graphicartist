# Changelog

Versions are **decade . year month - increment** — `2.612-01` is the first
December 2026 release. It is a date stamp and not a compatibility promise; see
`docs/VERSIONING.md`. The number that says whether two builds can read each
other's files is `schema` inside a `.jai`, and it is not this one.

Written for somebody installing the application. What changed in the source
tree is in `git log`.

---

## 2.612-01 — 2026-12-12

**The first release you can install without building it.**

Everything below has been in the application for a while; what is new in this
version is that there is now a `.deb` and an AppImage, so getting it onto a
machine no longer means cloning a repository and running a compiler.

### Install

Two ways, and they coexist:

| | |
| --- | --- |
| **`.deb`** | `sudo apt install ./graphicartist_2.612-01_amd64.deb`. Qt 6 comes from your distribution, so `apt` resolves it and refuses the install outright if it cannot — rather than leaving you with a command that exits without opening a window. Debian 13 (trixie), Ubuntu 25.04 and later, and anything else with Qt 6.8 or newer. |
| **AppImage** | `chmod +x just-a-graphicartist-2.612-01-x86_64.AppImage` and run it. Qt is inside, so there is nothing to install and nothing to resolve. Needs glibc 2.41 or newer — that is Debian 13, Ubuntu 25.04, Fedora 42 or later. On an older distribution, use the `.deb` or build from source. It does expect the graphics and font libraries any desktop already has (GL, fontconfig, freetype, harfbuzz, X11); those are deliberately *not* carried, because the GL ones have to match your GPU driver. |

Both put the same menu entry, the same icon and the same `.jai` file type in
place, under the same name (`graphicartist`) as `install.sh` uses — so a
per-user install from a source tree and a packaged one are one entry in your
menu, not two. `install.sh` is still there and still works; it is the way to
run a build you made yourself.

The 64 bundled typefaces, all 205 icons and both help guides are compiled into
the executable. Nothing outside the package is read at run time, and a drawing
made with a bundled face does not reflow on a machine that has not got it.

### What is in it

- **Drawing** — pencil, pen, straight line, freeform and the full shape set;
  nodes you can join, break, reverse, average and align; booleans (add,
  subtract, intersect, exclude); contours; hairlines and pressure-profiled
  strokes; a gallery of ready-made objects you can drag onto the page and add
  your own to.
- **Colour and fill** — solid, linear, radial, elliptical and conical
  gradients with any number of stops aimed on the canvas, three- and
  four-colour and mesh gradient shapes, vector pattern, bitmap and plasma
  fills, transparency with the same gradient tools, line styles, dash
  patterns, arrowheads, and a Style Manager for saving a look and re-applying
  it.
- **Objects, layers and pages** — multi-page documents, layers, groups you can
  select inside, align and distribute, lock, and a Gallery and Styles studio
  for the things you reuse.
- **Text** — artistic and frame text, text on a path, text poured into a shape,
  full typographic controls, and the bundled faces in every picker.
- **Pictures** — place a photo, crop it, trace it to vectors, flood-fill, paint
  dabs with photo brushes, and warp a group with pixels following the frame.
- **Effects** — blur, shadow, glow, bevel, emboss, feather and 3D, live and
  re-editable.
- **Animation** — stop-frame and keyframe modes, onion skinning, a timeline,
  and export to GIF or a frame sequence.
- **Print** — an interactive preview with imposition, scale, tile and fit,
  separations, and printer's marks (crop marks, registration targets, a tint
  bar and an info line).
- **Export** — PNG, JPG, TIFF, GIF, BMP, SVG, EPS and PDF, of the selection,
  the page, the whole drawing or an area you draw, with DPI and transparency
  options. `graphicartist --export out.png drawing.jai` does it without a
  window.
- **The document** — the native `.jai`, a ZIP with a forward-compatible
  `schema`; undo and redo over every operation including panel edits and tool
  drags; autosave and crash recovery; your session restored on launch.
- **The window** — a context toolbar that swaps per tool, a dockable Studio you
  can detach and re-dock, saved workspace layouts, rulers, guides, dynamic
  guides, grid and snapping, per-document units and drawing scale, a hint bar,
  a remappable keyboard (Tools ▸ Customise Shortcuts), light and dark themes
  that follow your desktop, and crisp chrome at 100/125/150/200%.
- Opening a DrawPlus `.dpp` converts it through `drawcreator` if you have
  `serif-linux` installed, and says so plainly in a dialog if you have not.

### Not in this release

- **PDF/X-1, PDF/X-1a and PDF/X-3 are not certified.** The three profiles are
  in the publish dialog and they write the colour conversion themselves, but
  they embed no output intent, because an output intent is an ICC profile and
  there is no CMYK profile in this project that may be redistributed. The
  dialog says this where you choose the profile rather than leaving you to find
  out at a press. Ordinary PDF export is unaffected.
- **Import is SVG only.** PDF, EPS and raster import are not in yet. Export
  covers all of them.
- **The Export Overlay has no context row of its own** — the overlay works, the
  per-overlay toolbar is not there.

### Windows and macOS — deferred, and here is the cost

**This release is Linux x86-64 only, and the next one will be too unless CI
gets built.** This is a written deferral rather than a silent omission.

Nothing in the application is Linux-specific: it is Qt 6 Widgets and C++17, the
Node generators in `tools/` import only `node:` builtins, and the only
platform-shaped code is the XDG path resolution, which Qt's `QStandardPaths`
already answers per platform. What is missing is not code, it is a place to
build and sign:

| | |
| --- | --- |
| **Windows** | A `windows-latest` GitHub Actions runner, Qt 6.8+ from `jurplel/install-qt-action`, `windeployqt`, and either NSIS or WiX for the installer. Roughly 25–35 minutes a build at the current source size. An unsigned `.exe` triggers SmartScreen on every download; an Authenticode certificate is **£200–400 a year** from a CA, and an EV one more. |
| **macOS** | A `macos-14` runner (arm64), `macdeployqt`, and a `.dmg`. Universal binaries mean building twice and `lipo`-ing. Gatekeeper refuses an unsigned app outright, so this one is not optional: an Apple Developer Program membership is **$99 a year**, plus notarisation in the pipeline. |
| **Both** | There is no `.github/workflows` in this repository at all, so a matrix means standing CI up from nothing, including the Linux job that is currently a shell script on Jan's machine. GitHub Actions is free for public repositories; a private one burns minutes, and macOS minutes bill at 10×. |

Cross-compiling either from Linux was considered and rejected: a Qt GUI
application cross-built without ever being run on the target is a package that
installs and does not open, which is precisely the failure the Linux smoke test
exists to catch. **Do not cross-compile blind.** The tracking is on JAN-136.

### Licence

`docs/THIRD-PARTY.md` accounts for everything linked in. Qt 6 is LGPL-3.0, used
dynamically, with no modified Qt source shipped; the `.deb` gets it from the
distribution and the AppImage carries the licence text and keeps the libraries
replaceable. The bundled faces are freely redistributable and each keeps its
own licence, listed in `bundled-fonts.txt` inside the package.

**The application's own source has no licence chosen yet.** The packages are
built for their author to install; `/usr/share/doc/graphicartist/copyright`
says so rather than claiming a licence that has not been picked. That is a
decision for Jan, not for a build script, and it is the one thing standing
between these artifacts and a public download page.

---

## Before this

`2.611-01` was the versioning scheme's first stamp (November 2026) and the last
source-tree-only build; `0.1.0` was the semver placeholder the Qt application
was scaffolded with and never released. Neither was packaged, so neither has a
changelog entry — the history before this release is in `git log`, and
`docs/FEATURE-PARITY.md` is the measured account of what is built.
