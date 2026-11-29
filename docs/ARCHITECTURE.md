# Architecture

How the application is put together, and why. This describes what is built, not
what is planned; `docs/FEATURE-PARITY.md` tracks the second thing.

---

## 1. Shape of the repository

```
packages/geom     pure geometry: matrices, rects, units, hit-test distances
packages/doc      the document model and the command stack
packages/render   coordinate spaces, the canvas renderer, hit-testing, snapping
packages/io       .jai, SVG, PNG
apps/renderer     the application UI, built from spec/ui-spec.json
apps/desktop      the Electron shell: main process and preload bridge
spec/             generated from docs/UI-SPEC.md — never hand-edited
assets/icons/     generated from tools/build-icons.mjs — never hand-edited
```

The dependency order is strictly downward: `geom → doc → render → io → apps`.
Nothing in `packages/` imports anything from `apps/`, so the whole model is
testable in Node with no DOM.

`pnpm check` runs ESLint, `tsc -b` across the project references, and Vitest.
TypeScript is at `strict` plus `noUncheckedIndexedAccess` and
`exactOptionalPropertyTypes`, which is why array access in this codebase is
written defensively — the compiler insists, and it has already caught real
mistakes.

---

## 2. Coordinate spaces

There are exactly three, and confusing them is the classic way a drawing
application goes wrong, so they are named consistently everywhere.

| Space | Unit | Origin | Where |
| --- | --- | --- | --- |
| **Local** | document px | the node's own origin | shape geometry: `rect.w/h`, `line.x1/y1` |
| **Document** (page) | document px | the page's top-left | guides, snapping, the scene graph after transforms |
| **Screen** | CSS px | the canvas element's top-left | pointer events, handle sizes, the rulers |

Device pixels are a fourth space, but they never escape the renderer: the
canvas backing store is sized by the device-pixel ratio and every draw call
multiplies by it at the point of use. No application code thinks about DPR.

**One document pixel is 1/96 inch — a CSS pixel.** That choice makes SVG a
1:1 mapping in both directions and makes PNG export at a given DPI a single
multiply. Millimetres, points and the rest are a display concern only
(`packages/geom/src/units.ts`); the document never stores them.

`Viewport` (`packages/render/src/viewport.ts`) is the document↔screen mapping:
a zoom plus the document point shown at the top-left. Everything else derives
from it — `viewMatrix`, `screenToDoc`, `zoomAt`, `fitRect`. `zoomAt` holds a
chosen screen point still while the zoom changes, which is what makes
scroll-wheel zoom feel right; there is a test pinning exactly that.

---

## 3. Scene graph

```
Doc
└── Page[]            width, height, margins, guides
    └── Layer[]       visible, locked
        └── SceneNode[]   back to front: children[0] is the bottom of the stack
```

A `SceneNode` is one of `rect`, `ellipse`, `line`, `path` or `group`. Every
node carries:

- `transform` — a 2×3 affine, local to its **parent**;
- `visible`, `locked`, `opacity`;
- an `id` that is unique for the life of the document.

Geometry lives in local space and **nothing is ever baked into it**. Moving,
scaling, rotating and shearing all edit the transform. That is why a rotated
rectangle still reports a clean 120 × 80 in the Transform fields, why
`localBounds` is trivial, and why hit-testing can work by pushing the pointer
through the inverse transform rather than by transforming the geometry.

The matrix convention is the same six numbers as
`CanvasRenderingContext2D.setTransform` and SVG's `matrix(…)`, so neither the
renderer nor the exporter has to convert:

```
x' = a·x + c·y + e
y' = b·x + d·y + f
```

`matMul(m, n)` applies **n first, then m**. `matChain(a, b, c)` reads left to
right: a, then b, then c. Both are tested, because getting this backwards is
silent and ruinous.

`matDecompose`/`matCompose` split a matrix into translate · rotate · skewX ·
scale and put it back together losslessly — that is what the Rotation and
Shear fields read, and the round trip is tested over reflections and shears.

### Ids

Ids come from `Doc.nextId`, which is **part of the document**. Allocating
inside the command means undo rolls the counter back with the object, and a
file reloaded from disk continues the sequence past every id already in it
(`jsonToDoc` raises `nextId` above the highest it finds). An id can therefore
never be issued twice for two live objects.

---

## 4. The command stack

This is the part everything else leans on.

`DocStore` (`packages/doc/src/store.ts`) holds an `EditorState` —
`{ doc, selection }` — and is the only thing that may change it. Every
mutation in the application, including panel edits, menu commands, tool drags
and file imports, goes through:

```ts
store.commit(label, (draft) => { /* mutate the draft */ }, { mergeKey });
```

The recipe runs under `immer`, so the result is a new state that **shares
every untouched subtree** with the old one.

Undo is then the simplest thing that can possibly work: each entry keeps the
`before` and `after` states, and undo assigns `before` back. Because of
structural sharing, a snapshot costs only the nodes the edit actually touched,
not a copy of the document. The alternative — an inverse operation per command
— is where this kind of application usually starts leaking undo coverage, one
forgotten panel at a time.

Three details make it usable:

- **Merge keys.** Consecutive commits sharing a `mergeKey` collapse into one
  undo entry, so a drag that fires sixty commits is one Ctrl+Z. `endMerge()`
  on pointer-up closes the group so the next gesture starts a new one.
- **Drags recompute from a baseline.** `captureBaseline` snapshots the
  selection's transforms at pointer-down and `transformSelectionFrom` applies
  the gesture's total transform to *that*, every frame. The result depends
  only on where the pointer is now — no accumulated drift, and releasing and
  re-entering the same position gives the same answer.
- **Selection rides along.** `store.select()` does not create an undo entry
  (selecting is not an edit), but selection is part of the snapshot, so
  undoing a delete brings the objects back *and* reselects them.

`isDirty` compares the current state against the last saved state by identity.
States are immutable, so that is exact — including "undone back to how it was
saved", which correctly reads as clean.

### World-space edits

A node's transform is local to its parent, so a world-space nudge has to be
conjugated by the parent chain:

```
local' = P⁻¹ · M · P · local
```

`transformSelection` does this for every selected node. Without it, dragging a
child of a scaled group moves it by the wrong amount — a bug that is easy to
ship and hard to notice. There is a test for exactly that case.

---

## 5. Render pipeline

One `<canvas>`, redrawn from scratch each frame. There is no retained display
list and no dirty-rect bookkeeping: at the object counts this phase targets,
a full redraw is cheaper than the machinery to avoid one, and it means the
canvas cannot drift out of step with the document.

A frame, in order (`apps/renderer/src/canvas/host.ts`):

1. clip to the viewport;
2. pasteboard fill;
3. page rectangle, its 2px shadow and the margin guides;
4. grid, if visible, with minor lines promoted to major as the zoom falls;
5. **artwork** — `drawScene` walks layers and nodes, concatenating transforms;
6. ruler guides;
7. selection frame, member outlines and handles;
8. dynamic guides from the current snap;
9. whatever the active tool wants to draw (marquee, rotation pivot);
10. the two ruler canvases.

Steps 1–6 run under the document→device transform. **Steps 7–9 run in screen
space**, which is why a handle is 7px at every zoom and a 1px line is 1px.

Redraws are coalesced: `requestRender()` sets a flag and a single
`requestAnimationFrame` does the work, so a burst of pointer events costs one
frame. The chrome refreshes on the same rhythm through a separate scheduler.

`drawScene` takes a base matrix rather than reading the viewport, so the same
function draws the screen, the PNG export at 300 dpi and the page thumbnails.
What you export is what you saw.

### Hit-testing

Analytic, not pixel-based (`packages/render/src/hittest.ts`). The pointer is
pushed through the node's inverse transform and tested against the geometry in
local space:

- **rect** — inside the box, inflated by the tolerance and half the stroke;
- **ellipse** — the normalised radius, plus a distance-to-outline test;
- **line** — distance to the segment;
- **path** — even-odd containment of the flattened outline, plus distance to it;
- **group** — any descendant hits.

The grab tolerance is specified in **screen** pixels and divided by the zoom
and the node's own scale before use, so a hairline is as easy to grab at 25%
as at 400% — and correspondingly precise when you zoom in. An unfilled shape
is hit on its outline only, unless the preference says otherwise.

Pixel hit-testing was the alternative. It would have meant a second canvas, a
read-back per click, and no answer at all for an object parked off-screen.

---

## 6. The chrome is generated from the spec

`docs/UI-SPEC.md` is the source of truth; `tools/build-ui-spec.mjs` turns it
into `spec/ui-spec.json`; the application reads that JSON and builds itself:

| Region | Built from |
| --- | --- |
| Menu bar | `spec.menus` — 9 menus, 156 items, each with a stable id |
| Standard toolbar | `spec.standardToolbar` — 19 controls |
| Context toolbar | `spec.contextToolbars` — 32 rows, 311 controls |
| Selection overlays | `spec.selectionOverlays` — 10 |
| Drawing toolbar | `spec.drawingToolbar` — 19 slots, 32 flyout members |
| Studio | `spec.dock` — 20 panels, 117 controls |

`apps/renderer/src/ui/controls.ts` renders the control vocabulary of UI spec
§1.1 and nothing else; `bindings.ts` says what each control *does*, keyed by
toolbar id and label; `actions.ts` is the command table the menus resolve
against, keyed by the ids the spec generates.

A control with no binding renders **disabled in place** rather than being left
out, which is UI spec §6.3's rule. The row therefore has its specified shape
from day one and does not reflow as behaviour lands — and what is not built
yet is visible rather than quietly missing.

The context toolbar collapses whole zones into an overflow popup, D then C
then B2, when the row runs out of width (§6.2). It re-measures on resize and
never wraps.

---

## 7. `.jai`, schema v1

A ZIP container:

```
document.json      the document (schema below)
meta.json          format version, schema version, application, timestamps
selection.json     the selection at save time
assets/index.json  id, name and mime for each embedded binary
assets/<id>        the binaries themselves
```

ZIP rather than one JSON file so an embedded picture does not have to be
base64-inflated into the document, and so a later version can add parts that
an older reader simply ignores. Entry timestamps are fixed at the ZIP epoch,
so saving the same document twice produces the same bytes.

`document.json`:

```jsonc
{
  "schema": 1,
  "title": "untitled-1",
  "units": "mm",                       // display unit only
  "drawingScale": { "doc": 1, "real": 1 },
  "activePage": 0,
  "grid":  { "spacing": 18.9, "divisions": 5, "visible": false },
  "snap":  { "enabled": true, "toGrid": true, "toGuides": true,
             "toObjects": true, "toPage": true, "radius": 7 },
  "guidesVisible": true,
  "nextId": 7,
  "pages": [{
    "id": "p1", "name": "Page 1",
    "width": 793.701, "height": 1122.52,              // document px
    "margins": { "left": 37.8, "top": 37.8, "right": 37.8, "bottom": 37.8 },
    "guides": [{ "id": "gd4", "axis": "x", "at": 100 }],
    "activeLayer": 0,
    "layers": [{
      "id": "p1-l1", "name": "Layer 1", "visible": true, "locked": false,
      "children": [{
        "id": "r1", "name": "Rectangle", "type": "rect",
        "t": [1, 0, 0, 1, 40, 50],                     // a,b,c,d,e,f
        "w": 120, "h": 80, "rx": 6,
        "fill":   { "kind": "solid", "colour": "#3f8ef0", "alpha": 0.8 },
        "stroke": { "paint": { "kind": "solid", "colour": "#1b2026", "alpha": 1 },
                    "width": 2, "cap": "round", "join": "bevel", "dash": [4, 2] }
      }]
    }]
  }]
}
```

Rules the reader follows:

- **Matrices are six-element arrays** (`t`), not objects. Roughly halves the
  file on a drawing with many objects.
- **Defaults are omitted on write and restored on read** — `visible: true`,
  `locked: false`, `opacity: 1` never appear.
- **A newer `schema` is refused** with a message naming both versions, rather
  than being read partially.
- **An unknown node type is dropped**, not fatal: the user keeps the rest of
  their drawing.
- **`nextId` is raised** above the highest id in the file, whatever it said.

Node shapes by `type`: `rect` adds `w, h, rx, fill, stroke`; `ellipse` adds
`w, h, fill, stroke`; `line` adds `x1, y1, x2, y2, stroke`; `path` adds
`commands, fill, stroke, fillRule`; `group` adds `children`.

A path command is `{k:"M"|"L", x, y}`, `{k:"C", x1, y1, x2, y2, x, y}` or
`{k:"Z"}` — the SVG subset, so import and export are both direct.

### SVG

Export writes `width`/`height` in a real unit and the `viewBox` in document
pixels, so the file opens at the right physical size in a browser and
re-imports with no scale factor. Ids and layer names round-trip.

Import handles `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`,
`path` and `g`, with solid fills, strokes and transforms, reading `style`
ahead of presentation attributes. Elliptical arcs are straightened to their
end points and **reported** in the result's warnings; anything else
unsupported is skipped and named rather than guessed at.

---

## 8. The desktop shell

`apps/desktop` is deliberately thin. The window is frameless because the title
bar is part of the specified chrome, `contextIsolation` is on and
`nodeIntegration` is off, and the preload exposes one small named surface:
window controls and four file operations. **The renderer never touches the
filesystem** — it produces bytes and hands them over.

Two environment hooks make the application scriptable, which is how the
evidence for this phase was produced and how a future phase can batch-export:

| Variable | Effect |
| --- | --- |
| `JAI_SCREENSHOT=<path>` | render, run `JAI_SCREENSHOT_SCRIPT` if set, write a PNG of the window, exit |
| `JAI_SAVE_DIR=<dir>` | saves and exports go to that folder under their suggested names instead of opening a dialog |
| `JAI_DEV=1` | load the renderer from the Vite dev server |

### Packaging

`electron-builder` produces the AppImage. The `.deb` is built by
`apps/desktop/make-deb.mjs` instead, because electron-builder shells out to a
bundled `fpm` whose Ruby is linked against `libcrypt.so.1` — a soname Arch no
longer ships, and the ABI-compatible shim fails on symbol versioning. A `.deb`
is an `ar` archive of three members, and `ar` and `tar` are both present, so
the script builds it directly: `/opt/<product>`, a `/usr/bin` symlink, a
desktop entry, the icon, and a `postinst` that sets the setuid bit on
`chrome-sandbox`.

---

## 9. Choices worth revisiting

- **Full redraw every frame.** Fine now. A 5,000-object document (parity §K)
  will want layer caching — the render pipeline is already split so that a
  cache slots in at step 5 without touching anything else.
- **Snapshot undo.** Memory is proportional to the number of edits times the
  size of what each touched. A 200-step limit bounds it. If a future phase
  edits large embedded bitmaps, those want to live outside the snapshot.
- **No virtual DOM.** The chrome is static in structure and dynamic only in
  state, so `update()` methods are enough. The Studio dock is the piece
  closest to needing more, because it rebuilds its subtree on every layout
  change.
- **Groups hit-test by descendant.** Correct, but O(n) in the group's size on
  every mouse move. A cached bounds check in front of it is the obvious fix
  when it starts to matter.
