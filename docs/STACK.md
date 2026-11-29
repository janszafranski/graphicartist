# Stack decision: a native program, not a web application

**Decided 2026-11-29. Supersedes the Electron row in the original README.**

> "You do realise that I want a stand-alone program... and not a webapp" — Jan,
> JAN-127

## The decision

**C++17 and Qt 6 Widgets.** One compiled binary, native widgets, no web
runtime, no JavaScript, no HTML in the shipped product.

The first plan was Electron. Electron does produce something you install and
double-click, so it is a "desktop app" by the usual loose definition — but it
is a web application in a window: a Chromium renderer drawing a DOM, with the
start-up cost, the memory floor, the font rendering and the input latency that
come with it. That is not what was asked for, and for this application it is
also the weaker engineering choice.

## Current repository state: both trees are present, on purpose

Asked on 2026-11-29 what should happen to the Electron work, Jan answered
**"leave both for now, decide later."** So the repository holds two front-ends
over the same `spec/ui-spec.json`, and **neither is to be deleted** until that
decision is made:

| | `app/` | `apps/` + `packages/` |
| --- | --- | --- |
| Stack | C++17, Qt 6 Widgets, CMake | TypeScript, Electron, Vite |
| Ships as | one 8.9 MB binary, 46 shared libs | Chromium runtime + bundle |
| Source | ~3.2k lines | ~13.4k lines |
| Chrome | complete | complete |
| Draws | no | yes — 4 shape tools, select/move/scale/rotate |
| Document model, undo | no | yes |
| File I/O | no | `.jai`, SVG in/out, PNG out |
| Packaging | not yet | AppImage + `.deb` built |
| Tests | 15 GUI cases, `tools/run-app.sh --check` | 89 unit tests, `vitest run` |

**Provenance, since the thread history misstates it:** both trees were written
by the same agent (Coding Colin), in two concurrent runs — the Qt tree on
JAN-127 (`c78f1ee`, `0686767`), the Electron tree on JAN-128 (`2fc77f9`,
`5b443a3`). Neither run could see the other's task thread, so each reported the
other as "another agent working in this workspace". They are not two teams with
a stack preference between them; they are one implementer who started twice.

The deletion/restore churn in commits `5b443a3`…`385749c` is that decision
being made and unmade; do not repeat it. `docs/ARCHITECTURE.md` describes the
Electron tree only. `docs/FEATURE-PARITY.md` ticks stay off while two
implementations exist — a tick has to mean *the* application does it.

## Why Qt specifically

This program is a dense, tool-driven illustration application. What it needs is
exactly the list Qt Widgets is built from:

| Need | Qt gives us |
| --- | --- |
| Dense chrome at exact pixel metrics | Widgets with real layout; the spec's 22px fields and 26px buttons are the actual sizes, not CSS approximations |
| Dockable, floatable, tabbed panels | The dock/splitter machinery exists; §11 is an implementation, not an invention |
| Tablet and stylus pressure | `QTabletEvent` — pressure, tilt and the eraser end, from the OS |
| A fast canvas over thousands of nodes | `QPainter` on a raster or RHI backend; no DOM between us and the pixels |
| Native file dialogs, printing, clipboard | Built in and native per platform |
| High-DPI | Device-pixel-ratio aware; the tokens' half-pixel rules are expressible |
| One codebase on Linux, Windows, macOS | First-class on all three |
| Our own icons and tokens | `QSvgRenderer` reads the icon set directly; the tokens drive a generated stylesheet |

Qt is LGPL-3.0 for dynamic linking, which is what we do. No licence is bought
and nothing in `docs/CLEAN-ROOM.md` changes.

## What this costs

Being honest about the trade:

- **C++ is slower to write than TypeScript**, and there is no hot reload.
- **No `.jai` document viewer in a browser** for free. If that is wanted later
  it is a separate exporter, not a reason to host the editor in a browser.
- **The mockups stay HTML.** They are pictures, built from the same tokens and
  the same icon set; they are a fast way to look at a layout before building
  it. They are not the product and never ship.

## What the tokens and spec now feed

The pipeline is unchanged; the native app is simply another consumer, and the
most demanding one:

```
docs/UI-SPEC.md      ──▶ spec/ui-spec.json      ──┬─▶ app/        (the program)
docs/DESIGN-TOKENS.md ──▶ spec/tokens.json      ──┤
mockups/tokens.css                                ├─▶ mockups/    (pictures)
data/control-icons.json ─────────────────────────┤
assets/icons/*.svg   ────────────────────────────┘
```

The application reads the generated JSON at build time and embeds it in the
binary, so there is no spec file to lose and no copy to drift. Building the
real thing immediately paid for itself: see "What the native build found" in
the JAN-127 thread — a token with no dark value, a grid colour that assumed a
dark page, a zone accumulator publishing `null`, and a context-toolbar row that
broke the spec's own width rule once measured with real font metrics rather
than an estimated character advance.

## Packaging

AppImage and `.deb` first (the primary user is on CachyOS), then Windows and
macOS. Qt deployment is well-trodden: `linuxdeploy` with the Qt plugin for the
AppImage, `windeployqt` and `macdeployqt` for the other two.

## Not chosen

- **Electron / Tauri** — both are a webview. Tauri is lighter than Electron but
  it is still HTML and CSS drawing the UI.
- **GTK4** — good toolkit, but weaker docking, weaker tablet support on
  Windows, and effectively Linux-first.
- **Dear ImGui** — immediate-mode, wrong for a persistent dense desktop UI with
  text fields and dockable panels.
- **Rust + native toolkit** — the mature Rust GUI options are either immature
  or are themselves webviews; Qt bindings are second-class. Not worth the risk
  on the load-bearing part of the project.
