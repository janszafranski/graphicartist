# File formats and the document model

The native `.jai` format, the SVG mapping, and the model decisions those
depend on. Nothing here is tied to a UI toolkit — it is the shape of the data
and the rules the reader and writer follow.

> This was worked out and tested during a Phase 1 implementation that was
> later dropped for stack reasons (see `docs/STACK.md`). The schema, the
> mapping and the rules survive; the code does not. Where a rule below reads
> like it was learned the hard way, it was.

---

## 1. Units: one document pixel is 1/96 inch

All geometry is stored in **CSS pixels** — 96 to the inch. Millimetres,
points, inches and the rest are a *display* concern; the document never
stores them.

That choice buys two things. SVG becomes a 1:1 mapping in both directions,
because an SVG user unit is the same 1/96 inch. And PNG export at a given DPI
becomes a single multiply, `scale = dpi / 96`.

| Unit | Document px |
| --- | --- |
| mm | 96 / 25.4 ≈ 3.7795 |
| cm | 96 / 2.54 ≈ 37.795 |
| in | 96 |
| pt | 96 / 72 ≈ 1.3333 |
| pc | 16 |
| px | 1 |

A4 portrait is therefore 793.701 × 1122.52 document pixels.

**Drawing scale** (`{doc, real}`) is applied only when a length is shown to
the user — the status bar, the ruler numerals, the numeric fields. It never
touches stored geometry.

---

## 2. Scene graph

```
Doc
└── Page[]            width, height, margins, guides
    └── Layer[]       visible, locked
        └── Node[]    back to front: children[0] is the bottom of the stack
```

Node types: `rect`, `ellipse`, `line`, `path`, `group`.

Every node carries a `transform` (a 2×3 affine, **local to its parent**),
`visible`, `locked`, `opacity`, and an `id` unique for the life of the
document.

**Geometry lives in local space and nothing is ever baked into it.** Moving,
scaling, rotating and shearing all edit the transform. A rotated rectangle
still reports a clean 120 × 80 in the Transform fields; local bounds stay
trivial; and hit-testing can push the pointer through the inverse transform
rather than transform the geometry.

### Matrix convention

The same six numbers as SVG's `matrix(…)`, `QTransform`'s `(m11 m12 m21 m22
dx dy)` and `CanvasRenderingContext2D.setTransform`:

```
x' = a·x + c·y + e
y' = b·x + d·y + f
```

Define multiplication once and test it: `mul(m, n)` should mean "apply n
first, then m". Getting this backwards is silent and ruinous.

A decompose/recompose pair into translate · rotate · skewX · scale is what
the Rotation and Shear fields read and write. It must round-trip losslessly
over reflections (negative scale) and shears, not just the easy cases.

### Ids

Ids come from a `nextId` counter that is **part of the document**, not a
global. Three consequences, all wanted:

- allocating inside a command means **undo rolls the counter back** with the
  object;
- a file reloaded from disk continues past every id already in it — the
  reader raises `nextId` above the highest id it finds, whatever the file
  claimed;
- an id can therefore never be issued twice for two live objects.

---

## 3. Undo

Worth writing down because the phase brief is emphatic about it and the
approach is not the obvious one.

**Snapshot the whole editor state, and rely on structural sharing.** Each
undo entry keeps the state before and after; undo assigns the "before" back.
With persistent/shared data structures a snapshot costs only the nodes the
edit actually touched, not a copy of the document.

The alternative — an inverse operation per command — is where this kind of
application usually starts leaking undo coverage, one forgotten panel at a
time. Snapshots make "every mutation is undoable" a property of the single
entry point rather than a rule people have to remember.

Three details make it usable:

- **Merge keys.** Consecutive commits sharing a key collapse into one undo
  entry, so a drag that fires sixty commits is one undo. An explicit "end
  merge" on pointer-up stops the next gesture joining the last.
- **Drags recompute from a baseline.** Snapshot the selection's transforms at
  pointer-down and apply the gesture's *total* transform to that, every
  frame. The result then depends only on where the pointer is now: no
  accumulated drift, and returning the pointer to a position returns the
  object to where it was.
- **Selection rides along.** Selecting is not an edit and should not create
  an undo entry — but selection belongs in the snapshot, so undoing a delete
  brings the objects back *and* reselects them.

A dirty flag is exact if states are immutable: compare the current state
against the last saved state by identity. "Undone back to how it was saved"
then correctly reads as clean.

**Opening a file must clear the dirty flag and the history.** Easy to miss.

### World-space edits

A node's transform is local to its parent, so a world-space nudge has to be
conjugated by the parent chain:

```
local' = P⁻¹ · M · P · local
```

Without this, dragging a child of a scaled group moves it by the wrong
amount. It is easy to ship and hard to notice, so it wants a test: group two
objects, scale the group, move one child, assert the child moved by exactly
the distance asked for in page space.

---

## 4. `.jai`, schema v1

A ZIP container:

```
document.json      the document (below)
meta.json          format version, schema version, application, timestamps
selection.json     the selection at save time
assets/index.json  id, name and mime for each embedded binary
assets/<id>        the binaries themselves
```

ZIP rather than one JSON file so an embedded picture does not have to be
base64-inflated into the document, and so a later version can add parts an
older reader simply ignores.

**Fix the entry timestamps** (to the ZIP epoch, 1980-01-01) so saving the
same document twice produces the same bytes. Note that ZIP cannot represent
anything before 1980 — a "zero" mtime is not a valid choice and will be
rejected by a conforming writer.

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

Node shapes by `type`:

| `type` | Adds |
| --- | --- |
| `rect` | `w`, `h`, `rx`, `fill`, `stroke` |
| `ellipse` | `w`, `h`, `fill`, `stroke` |
| `line` | `x1`, `y1`, `x2`, `y2`, `stroke` |
| `path` | `commands`, `fill`, `stroke`, `fillRule` |
| `group` | `children` |

A path command is `{k:"M"|"L", x, y}`, `{k:"C", x1, y1, x2, y2, x, y}` or
`{k:"Z"}` — the SVG subset, so import and export are both direct.

A paint is `{kind:"none"}` or `{kind:"solid", colour:"#rrggbb", alpha}`.
"None" is distinct from a transparent colour: it also means *do not hit-test
the interior*.

### Rules the reader follows

- **Matrices are six-element arrays** (`t`), not objects. Roughly halves the
  file on a drawing with many objects.
- **Defaults are omitted on write and restored on read** — `visible: true`,
  `locked: false`, `opacity: 1` never appear.
- **A newer `schema` is refused**, with a message naming both versions,
  rather than read partially.
- **An unknown node type is dropped**, not fatal: the user keeps the rest of
  their drawing.
- **`nextId` is raised** above the highest id found, whatever the file said.

### Round-trip test

Build a document with one of every node type, each transformed differently,
plus guides, a non-default grid, a drawing scale and a non-default unit.
Write it, read it, and assert the result **equals the original** — not field
by field, which drifts out of date, but the whole structure at once. Then do
it again through a group with a transform on it, asserting the child's world
transform is unchanged.

---

## 5. SVG

### Export

- `width`/`height` in a real unit, `viewBox` in document pixels. The file
  then opens at the right physical size in a browser *and* re-imports with no
  scale factor.
- One `<g>` per layer, carrying the layer's id and name.
- Ids round-trip, so export → import keeps object identity.
- `x`/`y` fold into the element's `transform`, keeping local geometry at the
  origin — the same convention the scene graph uses.

### Import

Handle `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`, `path`,
`g`. Read `style` ahead of presentation attributes; inherit fill and stroke
down the tree.

- **Transform lists apply left to right**, outermost first:
  `translate(10 0) scale(2)` scales, then translates by an unscaled 10.
- `rotate(a cx cy)` is translate · rotate · translate back.
- Quadratics convert to cubics exactly: the control points are
  `p0 + ⅔(q − p0)` and `p1 + ⅔(q − p1)`.
- `S`/`T` reflect the previous control point — and only when the previous
  command was of the matching kind.
- A bare moveto followed by more coordinate pairs means **implicit linetos**.
- Elliptical arcs: approximate, and **say so** in the result rather than
  silently straightening them.
- Anything unsupported is **skipped and named** in a warnings list, not
  guessed at.

Colours: `#rgb`, `#rrggbb`, `rgb()`/`rgba()` with number or percentage
channels, the common named colours, and `none`. A `url(#…)` paint is `none`
until gradients land — honest rather than wrong.

### Verifying it

Export, then render the file in a browser and compare against the
application's own PNG export of the same page. They should be
indistinguishable. This catches unit errors, transform-order errors and
y-axis errors in one shot, and it is quick.

---

## 6. Hit-testing

Analytic, not pixel-based. Push the pointer through the node's inverse
transform and test the geometry in local space:

| Node | Test |
| --- | --- |
| rect | inside the box, inflated by the tolerance and half the stroke |
| ellipse | normalised radius ≤ 1, plus distance to the outline |
| line | distance to the segment |
| path | even-odd containment of the flattened outline, plus distance to it |
| group | any descendant hits |

The grab tolerance is specified in **screen** pixels, then divided by the
zoom *and* the node's own scale before use. A hairline is then as easy to
grab at 25% as at 400%, and correspondingly precise when you zoom in. An
unfilled shape is hit on its outline only, unless a preference says
otherwise.

Pixel hit-testing was the alternative: it needs a second surface, a read-back
per click, and it has no answer at all for an object parked off-screen.

---

## 7. Selection frame and handles

- **One object selected** → the frame is that object's own box, mapped
  through its transform, so it follows rotation and shear as a quad.
- **Several selected** → the frame is the axis-aligned union box, with each
  member additionally outlined.

Handles are drawn in **screen space**: 7px squares whatever the zoom, a 9px
rotation grip a fixed 22px beyond the top edge along the frame's own "up"
direction, and a 9px crosshair for a movable rotation centre.

A scale drag pivots about the **opposite** handle. Compute the scale factors
in the frame's local space from the pointer's distance to that fixed point,
and apply the whole thing as one world transform against the drag baseline.

---

## 8. Coordinate spaces

Exactly three, and confusing them is the classic way a drawing application
goes wrong, so name them consistently everywhere:

| Space | Unit | Origin | Where it is used |
| --- | --- | --- | --- |
| **Local** | document px | the node's own origin | shape geometry: `rect.w/h`, `line.x1/y1` |
| **Document** (page) | document px | the page's top-left | guides, snapping, the scene graph after transforms |
| **Screen** | logical px | the canvas widget's top-left | pointer events, handle sizes, the rulers |

Device pixels are a fourth space, but they must never escape the renderer:
the surface is sized by the device-pixel ratio and the ratio is applied once,
at the point of drawing. No application code above the canvas thinks about
DPR.

The **viewport** is the document↔screen mapping, and it is only two numbers:
a zoom, and the document point shown at the canvas top-left. Everything else
derives from it — the view matrix, `screenToDoc`, `zoomAt`, `fitRect`.

`zoomAt` is the one with a trap in it: **it must hold a chosen screen point
still while the zoom changes.** That is what makes scroll-wheel zoom feel
right, and the TypeScript build had a test pinning exactly that. Whatever
replaces it should have one too.

---

## 9. Order of a frame

The canvas is redrawn from scratch each frame. No retained display list and
no dirty-rect bookkeeping: at the object counts Phase 1 targets, a full
redraw is cheaper than the machinery to avoid one, and the canvas then cannot
drift out of step with the document.

1. clip to the viewport;
2. pasteboard fill;
3. page rectangle, its 2px shadow, the margin guides;
4. grid, if visible, with minor lines promoted to major as the zoom falls;
5. **artwork** — walk layers and nodes, concatenating transforms;
6. ruler guides;
7. selection frame, member outlines, handles;
8. dynamic guides from the current snap;
9. whatever the active tool wants to draw (marquee, rotation pivot);
10. the rulers.

Steps 1–6 run under the document→device transform. **Steps 7–9 run in screen
space** — that is why a handle is 7px at every zoom and a hairline is one
pixel.

Redraws are coalesced: a render request sets a flag and one frame does the
work, so a burst of pointer events costs a single repaint.

The scene walk takes a **base matrix** rather than reading the viewport, so
the same code draws the screen, the PNG export at 300 dpi and the page
thumbnails. What you export is what you saw.

---

## 10. Known soft spots

Carried forward from the implementation these rules came out of. None of them
bit yet; all of them will.

- **Full redraw every frame** is fine now. A 5,000-object document (parity
  §K) will want layer caching — keep the frame order above split so a cache
  slots in at step 5 without touching anything else.
- **Snapshot undo** costs memory proportional to edits × what each touched.
  A 200-step limit bounds it. If a later phase edits large embedded bitmaps,
  those want to live outside the snapshot.
- **Groups hit-test by descendant.** Correct, but O(n) in the group's size on
  every pointer move. A cached bounds check in front of it is the obvious fix
  when it starts to matter.

---

## 11. "Porting the four packages" — what that means

The dropped implementation was four libraries under `packages/`, none of
which touched Electron, the DOM or a browser API. They are the engine; the
deleted `apps/` tree was only a shell around them. Porting them means
**writing the same algorithms in C++17 against Qt types, inside `app/`** —
not translating TypeScript line by line, and not bringing any TypeScript
back into the tree.

The source is recoverable for reading only:
`git show 5b443a3:packages/geom/src/mat.ts`, or
`git checkout 5b443a3 -- packages` in a scratch clone. **It must not be
restored into this tree** (`docs/STACK.md`).

| Package | Src | Tests | What it holds | Where it lands |
| --- | --- | --- | --- | --- |
| `geom` | 497 | 173 | Vec2, 2×3 matrices, decompose/recompose, rects, unit conversion, point-to-segment and point-in-polygon distances | Mostly **already in Qt** — `QPointF`, `QRectF`, `QTransform`. Only decompose/recompose, the unit table and the hit distances are ours: `app/src/geom/`, ~250 lines |
| `doc` | 1,640 | 275 | Node types, the scene graph, id allocation, world bounds, the store, and 50-odd commands (create, delete, z-order, group, transform, fill, align, layers, guides, page setup) | New `app/src/doc/` — the largest piece, and the one with no Qt equivalent. Commands become a `Command` base plus `QUndoStack`, which replaces the hand-rolled snapshot stack |
| `render` | 1,195 | 357 | Viewport and `zoomAt`, the scene walk, hit-testing, selection frame and handles, grid/guide furniture, snapping, ruler ticks | Folds into `app/src/CanvasView.cpp` and a `app/src/render/` scene painter, drawing with `QPainter`. The frame order in §9 ports as-is |
| `io` | 1,245 | 354 | `.jai` reader/writer (schema v1, zip), SVG export and import, PNG export | New `app/src/io/`. Qt gives us the PNG encoder (`QImage::save`) and XML (`QXmlStreamReader/Writer`); the zip container needs `QuaZip` or ~150 lines over zlib |

Order: `geom` → `doc` → `render` → `io`. Each is usable by the one below it,
and the first tool that draws needs `geom` + `doc` + `render` only.

Three things to port carefully, because the old tests were what caught them:

- **Multiplication order.** Our `mul(m, n)` means "n first, then m" (§2).
  Qt's `t1 * t2` means **t1 first, then t2** — the opposite. Wrap it once and
  test it; §2 already says getting this backwards is silent and ruinous.
- **`zoomAt` holds a screen point still** across a zoom change (§8). It had a
  test pinning it, and it is what makes wheel-zoom feel right.
- **Zip entry mtimes must be the 1980-01-01 epoch**, not 0 (§4). ZIP cannot
  represent anything earlier, and a 0 produces a file some readers reject.

What does *not* carry over: the 89 Vitest cases. The rules they pinned are
written down in §§1–10; they get rewritten as `QTest` cases alongside the
code they test, so the ported engine is held to the same behaviour by the
test suite that already runs in `tools/run-app.sh --check`.

---

## 12. Curves, nodes and the boolean operations

`Node::cmds` is the **storage** format — the SVG subset of §4, flat and
direct to write. It is the wrong shape to **edit**: a node of a curve is one
anchor with two handles, while the commands either side of it each own half
of that. So node editing converts to an anchor list, works there, and
converts back (`app/src/doc/Curve.*`).

```
Sub { anchors: Anchor[], closed }
Anchor { p, in, out, hasIn, hasOut }
```

Handles are **absolute local-space points**, as `PathCmd::c1`/`c2` are. An
absent handle means the segment on that side is a straight line, not a cubic
with a degenerate handle — that distinction is what keeps a polyline a
polyline through an edit. `fromCmds`/`toCmds` round-trip losslessly, which is
load-bearing, because every node operation goes through both. The engine test
runs an open path, a closed path and a polygon through five round trips and
compares the commands.

**A closed subpath keeps one anchor at the join, not two.** A path written as
`M … C … C(back to the start) Z` reads back as two anchors; writing it out
produces the same commands again. Without that fold, every edit of a closed
curve would add an anchor.

### Node types are derived, not stored

Sharp, Smooth and Symmetric are read back out of the geometry — are the two
handles collinear, and are they the same length? Nothing in the file records
them. Two consequences, both wanted:

- an SVG someone else drew reports node types as readily as one of ours;
- the schema does not grow a field that only the node tool would ever read.

The cost, stated so nobody is surprised: **Smooth → Sharp → Smooth does not
restore the original handle lengths**, because nothing remembered them. Sharp
retracts both handles, so the segments either side become straight; Smooth
makes them collinear keeping each one's length; Symmetric makes them
collinear and equal. A handle that has to be synthesised is placed a third of
the way to the neighbouring anchor — the length that leaves a straight
segment looking straight. The spec's fourth type, **Smart**, has nothing
stored to be smart about and behaves as Smooth.

### What each node operation guarantees

| Operation | Guarantee |
| --- | --- |
| Add Node | de Casteljau split — the curve does not move, at any `t` |
| Delete Node | the neighbours keep their outer handles; refuses to go below two anchors |
| Break | a ring becomes one open subpath with the break node at both ends, so the drawing is unchanged; an open path becomes two |
| Join | nearest two endpoints of **different** subpaths; within 2 units they weld into one anchor, further apart a straight segment bridges them. With one open subpath it closes it |
| Reverse | its own inverse, handles swapped with it |
| Average | the selected anchors take the mean x, y or both, carrying their handles |
| Clean Curves | Ramer–Douglas–Peucker over the anchors, tolerance from the 0–100 slider |

### Freehand fitting

The Pencil fits rather than recording: samples are thinned by distance, then
by RDP, then run through a Catmull-Rom spline expressed as cubics. The
Smoothness slider scales both the thinning tolerance and the spline tension,
so 0 yields a corner at every sample and 100 the loosest fit. The engine test
holds the fitted curve within 2 document pixels of every original sample.

### Booleans

`Arrange ▸ Join ▸ Add/Subtract/Intersect/Exclude/Divide` run on the operands'
**world-space** outlines through `QPainterPath`, because two differently
transformed outlines have no shared local space. Conventions:

- operands are taken **bottom to top**; the result takes the bottom-most
  one's fill, stroke and opacity, and its place in the stack;
- Subtract keeps the bottom object and removes everything above it;
- Exclude is the symmetric difference, composed from two subtractions
  because Qt has no xor;
- Divide is defined for a pair and yields three objects — the overlap and
  both differences;
- the result carries **baked** world geometry under the identity transform.
  This is the one place in the application where geometry is baked, and it is
  forced.

`Arrange ▸ Combine` is the cheap relative: it makes one even-odd path out of
the operands' subpaths with no clipping computed, so overlaps punch holes.
`Arrange ▸ Split` is its inverse, one object per subpath.

**Soft spot (§10).** Qt's path clipper flattens curves to line segments, so a
boolean between two curved shapes returns a polygonal approximation of the
true result, with many more nodes than it needs. Good enough to use and
honest to say: a proper curve-curve clipper is the fix, and nothing above the
`Curve` namespace would have to change for it.
