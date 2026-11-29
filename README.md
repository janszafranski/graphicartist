# just a... ILLUSTRATION

A vector drawing and illustration application, rebuilt from the ground up as a
clean-room reimplementation of the feature set and working style of Serif
DrawPlus X8 (discontinued 2015, Windows-only).

Goal: the same tools, the same panel/toolbar layout, the same workflow — on
Linux, macOS and Windows, with a codebase we own.

## Status

Phase 0 (reference capture and UI spec). See the umbrella task JAN-126 and the
`docs/` folder.

## Stack decision

| Area | Choice | Why |
| --- | --- | --- |
| Shell | Electron + TypeScript (Vite) | Native file dialogs, printing, tablet input, multi-window floating panels; builds for Linux/Win/macOS from one codebase. |
| UI | React + CSS modules, custom dense-desktop widget set | DrawPlus chrome is dense and non-standard; we need our own dockable panel/toolbar system anyway. |
| Canvas | Own scene graph rendered to HTML `<canvas>` (2D, with an OffscreenCanvas worker for effects) | SVG DOM does not survive thousands of nodes, live gradients, brush strokes or effect stacks. |
| Geometry | Own `packages/geom` core (paths, Béziers, B-splines, booleans, offsets, hit-testing) | This is the heart of the app; permissively licensed helpers may be vendored where the licence is recorded in `docs/THIRD-PARTY.md`. |
| Document format | `.jai` — zipped JSON document + embedded assets, versioned schema | Human-diffable, forward-compatible. |
| Interchange | Import/export SVG, PNG, JPG, PDF, EPS; export GIF/video for animation | Matches DrawPlus X8's published import/export list. |
| Packaging | AppImage + `.deb` first (Jan runs CachyOS), then Windows/macOS | Primary user is on Linux. |

## Layout

```
apps/desktop      Electron main + preload
apps/renderer     UI shell, panels, toolbars, canvas host
packages/geom     path/Bézier/B-spline/boolean geometry core
packages/doc      document model, scene graph, undo/redo, .jai read/write
packages/render   rasteriser, fills, strokes, effect pipeline
packages/io       SVG / PDF / EPS / raster import+export
assets/icons      our 16px two-tone SVG icon set (generated)
spec/             the UI spec as data (generated from docs/UI-SPEC.md)
mockups/          static HTML mockups of the chrome
tools/            build scripts
docs/             clean-room rules, parity checklist, UI spec, reference
```

## Documents

- `docs/CLEAN-ROOM.md` — the rules every contributor follows. Read first.
- `docs/FEATURE-PARITY.md` — the full parity checklist we are building against.
- `docs/UI-SPEC.md` — what the app looks like, region by region and control by
  control, including the context-toolbar contents for every tool.
- `docs/DESIGN-TOKENS.md` — colour, type, spacing and metric tokens, light and
  dark. Machine-readable copy in `mockups/tokens.css`.
- `docs/ICONS.md` — the icon set and its rules.
- `spec/ui-spec.json` — the UI spec as data: every region, toolbar, context
  toolbar, overlay and panel. Generated from `docs/UI-SPEC.md`; this is what
  the app should read, not the prose.
- `docs/reference/` — the published DrawPlus X8 user guide, our behavioural spec.

## Build steps that exist today

```
node tools/build-icons.mjs            # geometry table -> assets/icons/ + sprite into the mockups
node tools/lint-icons.mjs             # the docs/ICONS.md §6 checks
node tools/icon-sheet.mjs             # assets/icons/contact-sheet.html
node tools/build-ui-spec.mjs          # docs/UI-SPEC.md -> spec/ui-spec.json, and lint it
node tools/build-context-toolbars.mjs # spec -> mockups/context-toolbars.html, measure every row
node tools/build-standalone.mjs       # mockups -> mockups/standalone/, one self-contained file each
```

Run them in that order; each later step reads what the earlier one wrote, and
all of them exit non-zero on a problem.

Open in a browser (append `#dark` for the dark theme):

- `mockups/shell.html` — the whole window at 1440×900.
- `mockups/context-toolbars.html` — all 32 context toolbars at real metrics.
- `assets/icons/contact-sheet.html` — the icon set at 16px and 32px.

These link `mockups/tokens.css`, so a single one of them copied elsewhere
renders unstyled. `mockups/standalone/` holds self-contained copies with every
stylesheet inlined and a theme button instead of the `#dark` hash — start at
`mockups/standalone/index.html`. Nothing in the mockups draws; they are
pictures of the chrome, not the application.
