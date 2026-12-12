# Third-party code

Everything the application depends on, with its licence. The rule from
`docs/CLEAN-ROOM.md`: nothing of unknown provenance, and no licence that would
force us to publish or relicense our own source.

## Linked into the application

| Component | Version here | Licence | What it is for |
| --- | --- | --- | --- |
| [Qt 6 Widgets](https://www.qt.io/) (`Qt6::Core`, `Qt6::Gui`, `Qt6::Widgets`) | 6.12.0 (minimum 6.8) | LGPL-3.0 | the entire UI: widgets, layout, docking, painting, input |
| [Qt 6 SVG](https://doc.qt.io/qt-6/qtsvg-index.html) (`Qt6::Svg`) | 6.12.0 | LGPL-3.0 | renders `assets/icons/*.svg` at run time |
| [Qt 6 PDF](https://doc.qt.io/qt-6/qtpdf-index.html) (`Qt6::Pdf`) | 6.12.0 | LGPL-3.0, over a bundled [PDFium](https://pdfium.googlesource.com/pdfium/) under BSD-3-Clause | renders a PDF page the vector reader cannot carry, so it can be **placed** instead (FORMATS §39.3) |

**Qt PDF, and the PDFium inside it.** `Qt6::Pdf` is a Qt module under the same
LGPL-3.0 as the rest, and it is a wrapper: the renderer under it is Google's
**PDFium**, which Qt vendors and which is BSD-3-Clause — a licence
`docs/CLEAN-ROOM.md` allows outright. So the module adds no obligation the two
rows above do not already carry, and it is reached only through Qt's own
`QPdfDocument` API; nothing in this tree touches PDFium directly. It is a
**required** component and not an optional one, for the reason in
`app/CMakeLists.txt`: an importer that is quietly absent on somebody's build is
the "shortfall nobody can count" `docs/FEATURE-PARITY.md` was corrected for.

Note what this is **not** used for. The PDF *reader* in `app/src/io/Pdf.cpp` is
ours — the object scan, the filters, the page tree and the content-stream
interpreter — and Qt PDF is asked for one thing only: a `QImage` of a page.
Reading a PDF *as geometry* is not something `QPdfDocument` offers.

**LGPL-3.0 and dynamic linking.** We link Qt as shared libraries and ship no
modified Qt source, which is exactly the case LGPL-3.0 §4 permits: our own
source stays ours. The obligations we do carry are to state that Qt is used
and under which licence (this file), to ship Qt's licence text alongside the
binary, and to leave the Qt libraries replaceable — all of which a normal
dynamically-linked AppImage or `.deb` satisfies. **No Qt commercial licence is
bought and none is needed.** If a future build ever wants static linking, that
is a licensing decision, not a build flag.

## Build and test only — not shipped

| Tool | Version here | Licence |
| --- | --- | --- |
| CMake | 4.4.4 (minimum 3.21) | BSD-3-Clause |
| Ninja | 1.13.2 | Apache-2.0 |
| GCC / libstdc++ | system | GPL-3.0 **with the Runtime Library Exception** — which is what makes a compiled binary unencumbered |
| `Qt6::Test` | 6.12.0 | LGPL-3.0 — links into `tst_shell` only, never into `graphicartist` |
| Node.js | 26.11.1 (minimum 20) | MIT |
| [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) + its `qt` plugin | continuous | MIT — builds the AppDir, nothing of it ends up in the AppImage |
| [appimagetool](https://github.com/AppImage/appimagetool) | continuous | MIT — wraps the AppDir. The **runtime** it prepends to the image is AppImage's own, MIT |

The Node scripts in `tools/` import **only** `node:` builtins — no npm
packages, no `node_modules`, no lockfile. `node tools/build-ui-spec.mjs` works
on a bare Node install. That is deliberate: the generators are part of the
build, and a build step should not need a package manager.

The last three are not installed on the build machine either: they are pulled
into the container `tools/packaging/Dockerfile` builds, which is also where the
compiler, CMake and Qt come from. Nothing in this table has to be present on
the machine running `tools/package.sh` except Docker and Node.

## What each redistributable build actually ships

Re-read on 2026-12-12 against the two artifacts `tools/package.sh` produces,
because the `.deb` and the AppImage do not carry the same things and the
obligations differ accordingly. This is the licence check for `2.612-01`.

| | `.deb` | AppImage |
| --- | --- | --- |
| **Qt 6** | not shipped — a `Depends`, resolved from the distribution's own packages | **vendored**, as separate `.so` files under `usr/lib` |
| Qt's licence text | travels with the `libqt6*` packages dpkg installs beside ours | **ours to ship**: `usr/share/doc/graphicartist/LGPL-3.0.txt`, copied from the build image's `/usr/share/common-licenses/LGPL-3` |
| Qt replaceable (LGPL-3.0 §4) | they are the system's libraries | separate shared objects in an extractable image, not a static blob |
| The 64 bundled faces | inside the binary, notice at `share/doc/graphicartist/bundled-fonts.txt` | the same, same path |

**The fonts, checked again rather than remembered.** `node
tools/check-fonts.mjs` reads each face's licence out of its own `name` table:
64 files, 62 families — **55 OFL-1.1, 6 Apache-2.0, 1 exempt** (Monoton, whose
*copy here* carries no licence string; the face is OFL-1.1 from Google Fonts
and the omission is in the file). Both are redistributable with attribution and
neither is copyleft over our source. OFL-1.1 §2's requirement that the notice
travel with the faces is why `bundled-fonts.txt` is an installed file in both
artifacts and not only a resource inside the executable — the faces travel
compiled in, so the notice has to be readable without opening the binary. **No
reserved-name conflict arises**: OFL-1.1 §3 forbids shipping a *modified* face
under its original name, and nothing here modifies a face. The files are
byte-identical copies of the Python suite's.

**One thing that is NOT settled, and it is ours and not third-party.** This
repository has no `LICENSE` file, so the application's own source is under no
chosen licence. `share/doc/graphicartist/copyright` in both artifacts says so
in those words rather than claiming one. The packages are therefore built for
their author to install; a public download page needs that decision first. It
is the only outstanding item on this page that is not a third party's.

## Not third-party

- `assets/icons/` — all 205 icons are generated by `tools/build-icons.mjs`
  from a geometry table written for this project.
- `spec/`, `app/resources/` — generated from `docs/UI-SPEC.md` and
  `docs/DESIGN-TOKENS.md`.
- `app/src/` — written for this project.
- The **bitmap fill textures** of §7.14 (paper, fabric, stone, metal) are
  *generators* in `app/src/doc/Textures.cpp`, not images: code that computes
  its pixels from a seed, not a file somebody drew. So there is nothing to list
  here and nothing shipped — which is the point. A gallery of bitmap textures
  is the one §D feature that would otherwise have wanted a pile of artwork of
  unknown provenance, and `docs/CLEAN-ROOM.md`'s rule landed in our favour
  again: the guide shows a gallery (g. 105) and names no list, so there is a
  shape of a feature to match and no artwork to copy. The same is true of the
  plasma presets, which are a seed and a ramp each.
- The **photo brushes** of §7.16 (spatter, wash, bokeh, foliage, smoke, frayed
  tape) are the same answer a second time, and it is the one place in §D where
  a copied bitmap would have been easiest: a photo brush *is* an image, and
  DrawPlus ships a gallery of them. Ours are generators in
  `app/src/doc/Brushes.cpp` reading the same noise function the textures above
  do — white with an alpha channel, computed, nothing on disk. The guide shows
  the gallery (g. 56–59) and names almost none of them, so again there was a
  feature to match and no artwork to copy.

## Not here, and the reason is this file

- **A CMYK ICC profile.** The PDF/X profiles convert colours to CMYK by a rule
  of our own (FORMATS §22.6) and embed **no output intent**, because an output
  intent is an ICC profile inside the file and there is no ICC profile in this
  repository that may be shipped. The CMYK profile on a typical Linux build
  machine is Ghostscript's `default_cmyk.icc`, which is AGPL; Adobe's and most
  press profiles come with licences of their own. The two ways out are a
  profile Jan points at and is content to redistribute, or one **generated**
  from our own conversion — the answer the textures, the photo brushes and the
  icons already gave (above). Generating one was **declined here**, which is
  where this entry differs from the ones above it: a texture we generate is a
  texture, but an output intent we generate is a claim about a press, and there
  is no press. So the three X profiles embed nothing and say in the dialog that
  they are not certified, until a printing condition is named and the first way
  out applies. FORMATS §22.7, JAN-491.

No artwork, string, metric or line of code here comes from Serif or from any
other product. See `docs/CLEAN-ROOM.md`.
