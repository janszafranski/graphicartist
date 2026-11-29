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

## Current repository state: one application, and it is `app/`

**Settled 2026-11-29 16:44.** Asked directly whether the Electron tree was an
HTML application, and told that if so it should go:

> "Better still... is the electron one an html app? if so...please delete it,
> Stick with the QT" — Jan, JAN-127

It was: `apps/renderer/index.html`, a Vite bundle and `src/styles/shell.css`
drawing the whole UI inside Chromium. So it is deleted. `apps/`, `packages/`
and the whole TypeScript/pnpm toolchain are gone from the working tree, and
**the repository now contains exactly one application**: `app/`, C++17 and
Qt 6 Widgets, built with CMake.

There was an earlier, briefly-held answer of "leave both for now" (and a
delete/restore churn in `5b443a3`…`ac5f0d5` while that was being settled).
That is superseded by the instruction above. **Do not restore the Electron
tree.** If some part of it is ever wanted it is in history, not in a branch:

| Want | Where |
| --- | --- |
| The Electron application, complete | `git show 5b443a3` / `git checkout 5b443a3 -- apps packages` |
| The TypeScript model packages (`geom`, `doc`, `render`, `io`) and their 89 tests | same ref, `packages/` |
| What those packages *knew*, stack-independently | **`docs/FORMATS.md`** — kept deliberately |

`docs/FORMATS.md` is the surviving value: the `.jai` schema v1, the SVG
mapping both ways, the unit decision, the undo and world-transform rules, the
coordinate spaces, hit-testing and the handle geometry. Those were worked out
and unit-tested in TypeScript; they are arithmetic, not JavaScript, and the Qt
build needs every one of them. Port from that document, not from the deleted
source.

`docs/FEATURE-PARITY.md` ticks are all off: the application that could draw a
rectangle is the one that was deleted, and a tick has to mean *this*
application does it.

**Provenance, since the thread history misstates it:** both trees were written
by the same agent (Coding Colin), in two concurrent runs — the Qt tree on
JAN-127 (`c78f1ee`, `0686767`), the Electron tree on JAN-128 (`2fc77f9`,
`5b443a3`). Neither run could see the other's task thread, so each reported the
other as "another agent working in this workspace". They were not two teams
with a stack preference between them; they were one implementer who started
twice.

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
