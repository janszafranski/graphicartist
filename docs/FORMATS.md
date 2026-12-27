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

**Drawing scale** (`{enabled, doc, real}`) is applied only when a length is
shown to the user — the status bar, the ruler numerals, the numeric fields. It
never touches stored geometry.

`Document::toRuler` / `fromRuler` are that conversion, and the pair every
*position or size* readout goes through. Deliberately not every length in the
UI: a stroke width, a text inset and a paragraph's space-before measure the
printed page, not the garden drawn on it, so at 1:50 a 2pt rule is still a 2pt
rule. Those keep calling `Geom::toUnit` directly, and the SVG's `width="210mm"`
stays the page's real printing size.

`enabled` is a field rather than `doc != real`, because g. 20's *Scale
Drawing* box can be unchecked without the ratio under it being forgotten. It
is newer than the ratio, so a file that lacks it is read as scaled when the
ratio is not 1:1 — a file that bothered to say 1:50 meant it, and defaulting
to `false` would silently unscale exactly those drawings.

Setting the scale is `Editor::setDrawingScale`, which sits with `setUnits` and
makes **no undo entry**: it moves nothing, so a Ctrl+Z after it would have to
undo the user's last real edit instead. It is `DirtyOnly` in the §K census.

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
meta.json          format name, schema version, application name and version
selection.json     the selection at save time
assets/index.json  id, name and mime for each embedded binary
assets/<id>        the binaries themselves
```

ZIP rather than one JSON file so an embedded picture does not have to be
base64-inflated into the document, and so a later version can add parts an
older reader simply ignores.

`meta.json`'s `appVersion` is the writing build's version string — decade.year
+month-increment, `docs/VERSIONING.md`. It is a **breadcrumb only**: a reader
must decide what it can read from `schema`, which is an integer, and must never
branch on `appVersion`. Two builds of the same schema are interchangeable.

The same goes for `format`, which the 2026-12-02 rename changed to
`just-a-graphicartist`: it is a provenance stamp and **nothing reads it**, so a
file written by an older build opens unchanged. The **extension stays `.jai`**.
An extension is a compatibility promise rather than branding — every document
already saved is named with it, and the reader is still `app/src/io/Jai.*`,
named after the extension rather than after the product.

**Fix the entry timestamps** (to the ZIP epoch, 1980-01-01) so saving the
same document twice produces the same bytes. Note that ZIP cannot represent
anything before 1980 — a "zero" mtime is not a valid choice and will be
rejected by a conforming writer.

```jsonc
{
  "schema": 1,
  "title": "untitled-1",
  "units": "mm",                       // display unit only
  "drawingScale": { "enabled": false, "doc": 1, "real": 1 },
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
- §H's **warp** has no SVG form: there is neither a projective `transform` nor
  a patch in SVG 1.1. A warped outline therefore goes out as the polyline the
  warp produced, which is already the whole of what it is (§29.5); a warped
  **group** goes out as a `<g>` of children already mapped (§29.10); and a
  warped **picture** goes out as its warped pixels at 2× document resolution,
  with the resolution named in the warnings (§29.11). Degradation in one
  direction only — the file shows what was on screen, and what it cannot carry
  is the re-editable warp behind it.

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
- A root `width`/`height` against a `viewBox` in a different unit is a
  **scale** on everything in the file, applied once at the end — and
  `inkscape:label`, `sodipodi:insensitive` and `sodipodi:namedview` are read
  the way the editors that write them mean them. All of it arrived with §32,
  and all of it applies to every import.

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

### 6.1 The five ways to select, and the one list behind three of them

`Scene::hitTest` answers the front-most node under a point; `hitTestAll`
answers the whole pile under it, front-most first, on the same terms. The
second exists for g. 24's "if objects overlap, use the Alt key while clicking
repeatedly until the desired item is selected": the pointer click steps one
place down the pile and **wraps at the back**, because a click too many should
be another lap rather than a dead end.

`hitTestRect` is the marquee and `hitTestPath` is g. 26's lasso — Alt held and
dragged, "for very precise object selection". They share a walk and differ only
in the shape of the region, and both demand **enclosure rather than contact**:
a region that grabbed everything it brushed past would be unusable in a dense
drawing. A lasso closes itself, because one you had to finish on the point you
started is one nobody can draw. Both start in a gap, since a drag that starts
on an object moves it — the lasso inherits that restriction from the marquee
rather than inventing a way round it.

The three menu commands — Edit ▸ Select All, Invert Selection and Select by
Type ▸ — are three readings of one list, `Editor::selectableIds`: the members
of the group being edited when there is one, and otherwise the top-level
objects of every visible, unlocked layer. One list is what makes g. 24's
"select inside groups" true of all three at once. Inside a group its members
*are* the page as far as selecting goes, so Ctrl+A cannot become a way of
leaving a group by accident, and inverting a by-type selection gives exactly
the rest of what you can reach rather than something adjacent to it.

Select by Type ▸'s rows are generated from `Doc::NodeType` in one table that
both the menu items and their handlers come off (`selectByTypeRows` in
`MainWindow.cpp`), which is why UI-SPEC §3 leaves the submenu's members open:
a list in the spec would be a second place to keep in step with the enum, and
the day a type was added it would be the stale one.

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

A **resize** has the second trap, and it follows from "the document point at
the canvas top-left": left alone, a resize spends every pixel it gives or
takes on the right and the bottom, so the drawing drifts into a corner. Two
rules, both in `CanvasView::resizeEvent`:

- A fit the *application* chose — Fit Page, Fit Width, the fit a new or
  newly-opened document gets — is **re-derived** on every resize, and stays
  the standing fit until the person zooms or pans.
- A view the *person* chose keeps its zoom and keeps the document point in
  the **middle** of the canvas, not the corner.

This is not a nicety. The canvas is not the size it will be shown at when the
window is first laid out: the Studio docks claim their width after the first
layout, and a tiling compositor maps the window at the size Qt asked for and
then resizes it again to fill its tile. A fit computed before either of those
is a fit for a window that never existed — JAN-337, where a new drawing opened
small and 105px off centre at 1024 × 700, and much worse on a 3440 × 1440
monitor under Hyprland.

The **wheel** has the third trap, and it is a hardware one. A notch is 120 in
QWheelEvent's units, but a high-resolution wheel — which is most mice sold now
— does not send one event of 120 per detent; it sends several sub-notch ones.
A smooth-scrolling device may send no angle at all and put the distance in
`pixelDelta` instead. So `wheelEvent` reads the angle where there is one and
the pixels where there is not, and scales the zoom by `1.15^(dy/120)` — by how
far the wheel actually turned, rather than one fixed step per event.

Both halves of that matter, and both were wrong in opposite directions.
Discarding an event with no angle is the one shape of fault that reads as
*nothing at all happens* rather than as a wrong amount, which is what Jan
reported. And a fixed step per event compounds: eight sub-notch events for one
detent came to 1.15⁸, which is 2.8× for a single click of the wheel. There is
deliberately **no accumulated residual** — scaling continuously spends every
event as it arrives, where a residual would hold the first seven back and then
spend them in a jump.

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
- Exclude is the symmetric difference, and it is **not a fold** — see below;
- Divide is defined for a pair and yields three objects — the overlap and
  both differences;
- the result carries **baked** world geometry under the identity transform.
  This is the one place in the application where geometry is baked, and it is
  forced.

`Arrange ▸ Combine` is the cheap relative: it makes one even-odd path out of
the operands' subpaths with no clipping computed, so overlaps punch holes.
`Arrange ▸ Split` is its inverse, one object per subpath.

**Exclude says what it means rather than folding.** Qt has no xor, so the
obvious shape is `acc = acc - p + (p - acc)` down the list — three clips per
operand, each on an accumulator that is getting more fragmented as it goes. On
JAN-129's own acceptance case (fifty overlapping ellipses, budget 200ms) that
took **2,473ms**, twelve times over.

The symmetric difference of *n* regions is the set of points covered an **odd**
number of times, which is exactly what an even-odd fill of all the outlines
together means. So the outlines go into one even-odd path and the clipper is
asked once, through `QPainterPath::simplified()`, for real outlines. The same
case now runs in **46ms**, and the two-square areas the engine test pins have
not moved — it is the same region computed the direct way rather than an
approximation of it.

`EngineTest::fiftyOverlappingShapesCombineInsideTheBudget` measures all five
operations and prints every number whether it passes or not, so the next one to
drift says so with a figure. Add is ~26ms, Subtract, Intersect and Divide are
single-digit, and Exclude is the expensive one even now.

**Soft spot (§10).** Qt's path clipper flattens curves to line segments, so a
boolean between two curved shapes returns a polygonal approximation of the
true result, with many more nodes than it needs. Good enough to use and
honest to say: a proper curve-curve clipper is the fix, and nothing above the
`Curve` namespace would have to change for it.

## 13. Fills, lines, colour and transparency

`FEATURE-PARITY.md` §D, implemented in `Doc::Paint`, `Doc::Stroke`,
`render/Arrows` and the four Studio panels. The rules below are the ones that
cost something to get wrong.

### 13.1 A gradient's axis is in bounding-box units

A `Paint` carries `from` and `to` as fractions of the object's own local
bounds: `(0,0)` is the top-left of `Node::localBounds()` and `(1,1)` the
bottom-right. Nothing stores a document-space axis.

That one decision is what makes a gradient survive a move, a scale, a rotation
and a file round-trip with nothing to recompute, and it maps 1:1 onto SVG's
`gradientUnits="objectBoundingBox"`. The alternative — document-space
endpoints — has to be transformed on every edit and gets out of step the first
time it is missed.

Five kinds read it, and this is what it means for each:

| Kind | `from` | `to` |
| --- | --- | --- |
| `Linear` | start of the ramp | end of it |
| `Radial` | the centre | sets the radius; circular |
| `Elliptical` | the centre | the corner of the bounding ellipse |
| `Conical` | the centre | sets the start angle |
| `Square` | the centre | sets the half-side **and** turns the square |

`Elliptical` is a circular gradient left in bounding-box space and squashed by
Qt's `QGradient::ObjectMode`, which is also exactly what SVG's
`objectBoundingBox` radial gradient does on a box that is not square.

`ThreeColour`, `FourColour` and `Mesh` read **neither**: their fill path is
`Paint::corners`, in the same units. §13.16 is where that lives.

**Consequence worth stating:** a degenerate box — a flat line, a zero-height
shape — has no bounding box to be relative to, so `Paint::brush()` falls back
to the paint's first stop rather than drawing nothing.

### 13.2 Transparency is the same object as colour

A `Stop` carries `colour` **and** `alpha`. The Transparency panel edits the
alphas, the Colour panel edits the colours, and both save, render and export
through one code path. There is no second transparency mechanism, no parallel
"transparency gradient" type, and nothing to keep in step.

`Paint::alpha` multiplies the whole paint on top of the per-stop alphas, which
is what the Transparency panel's Level slider drives.

**Not implemented:** §10.3 says Level applies to the *selected stop*. There is
no stop selection yet, so it applies to the paint. Bitmap transparency is not
implemented at all and the panel's Bitmap category says so.

### 13.3 A stroke is in the node's own local units

Which means it **scales with the node's transform** — the right behaviour, and
the source of a bug worth recording. `Shapes::make` used to put a smart
shape's whole size in its transform and keep its geometry in a unit box, so a
star drawn 170px across carried a scale of ~180 and painted its nominal 2px
outline **360px wide**: a black blob the size of the page. Nothing caught it
because no test and no screenshot had ever rendered a smart shape.

Smart shapes now fit their geometry to the box and keep a plain translation in
the transform, the way a rectangle always has. `everySmartShapePaintsInsideIts
Box` renders all fourteen and holds the ink to the box the tool was dragged.

### 13.4 Hairlines

`Stroke::hairline` is one device pixel at any zoom — a cosmetic pen, not a very
thin scaled width, and it cannot be expressed as a number in `width`. It goes
out to SVG as `vector-effect="non-scaling-stroke"`, which is the same idea and
round-trips.

### 13.5 Dashes are ratios, SVG's are lengths

`Stroke::dash` is in multiples of the line width, as Qt's `QPen` wants it. The
SVG writer multiplies by the width and the reader divides by it. Keeping ratios
is what makes a dashed hairline and a dashed 12pt rule look like the same
pattern. `Doc::Dashes::presets()` is the closed set behind the Line panel's
Style variations drop-down.

### 13.6 Arrowheads

Thirteen line ends (none plus the twelve of §10.3), each a **filled** path with
its tip at the origin running back along −X, so placing one is a rotate and a
translate. Hollow is a triangle with a triangle taken out of it rather than a
stroked outline, so there is one paint path for all of them.

`Arrows::tips()` answers the open ends of a node: nothing for a rectangle, an
ellipse or a closed path; one pair per open subpath otherwise. The direction is
the **tangent**, taken from the nearest control point, so a head on a curve
follows the curve and not the chord.

They go out to SVG as `<marker markerUnits="strokeWidth">`. A start marker's
geometry is written rotated 180°, because `orient="auto"` points a start marker
*along* the path — relying on SVG 2's `auto-start-reverse` instead would break
in older renderers. Coming back in, only our own markers are recognised, by the
`data-arrow` note the writer leaves: a marker from another editor is arbitrary
artwork and there is no sound way to guess which of our thirteen it meant.

**Soft spot.** The shaft is not trimmed back to the head, so a hollow head on a
thick line shows the line through it.

### 13.7 Stroke alignment

Centre, Inside and Outside, drawn by **clipping** the stroke rather than
offsetting any geometry: the stroke goes down at double width and half of it is
clipped away, which puts the whole weight on one side of the outline. One clip
and no path arithmetic. There is no SVG equivalent, so it goes out as
`data-stroke-align` — ignored by other renderers, lossless for us.

### 13.8 `.jai` additions

All of §13 is additive to schema v1 and everything is written only when it
differs from the default, so an unchanged document's bytes are unchanged.

```jsonc
"fill": {
  // none | solid | pattern | bitmap | plasma
  // linear | radial | elliptical | conical | square | three-colour | four-colour | mesh
  "kind": "linear",
  "colour": "#3f8ef0",         // a gradient still writes one: see below
  "alpha": 0.9,
  "stops": [{ "at": 0, "colour": "#3f8ef0" },
            { "at": 1, "colour": "#f09e3f", "alpha": 0.25 }],
  "from": [0.2, 0.3],
  "to":   [0.85, 0.65],
  // kinds "three-colour", "four-colour" and "mesh" only — §13.16. The fill
  // path, in the same bounding-box units as `from` and `to` above, which those
  // three do not read. Written only when there is one, so nothing else in the
  // format gains a field; corner *i* wears stop *i*'s colour.
  "corners": [[0, 0], [0.5, 0], [1, 0], [1, 0.5],
              [1, 1], [0.5, 1], [0, 1], [0, 0.5]],
  // kind "pattern" only — §7.14's Vector fill, §13.11. The tile travels with
  // the paint, so this is the whole definition and not a reference.
  "pattern": {
    "name": "Running Bond", "category": "Brick",
    "tile": [32, 16],
    "scale": 1.75, "spacing": 1.25, "rotation": 30,
    "ink": "#ff204080", "paper": "#fff0e8d0",
    "elements": [{ "commands": [ ... ], "stroked": true, "width": 1 },
                 { "commands": [ ... ], "paper": true, "evenOdd": true }]
  },
  // kind "bitmap" only — §13.13. A *reference*: the pixels are their own zip
  // entry in the asset store, exactly as an embedded picture's are. `pixels`
  // and `dpi` are written as well so the tile's extent is readable without
  // decoding anything.
  "bitmap": {
    "name": "Granite", "category": "Stone",
    "asset": "a1b2c3d4e5f6.png",
    "pixels": [128, 128], "dpi": 96,
    "scale": 1.5, "rotation": -30
  },
  // kind "plasma" only — §13.14. The whole field, because a seed and five
  // numbers *is* the whole field. The colours are not here: they are the
  // paint's own `stops` above, which is the one decision this type rests on.
  "plasma": {
    "name": "Ember", "category": "Fire",
    "seed": 15814656, "tile": [180, 180],
    "scale": 1.25, "octaves": 5, "roughness": 0.6, "ridged": true
  }
},
"stroke": {
  "paint": { ... }, "width": 2,
  "hairline": true, "mitre": 11.5,
  "startArrow": "diamond", "endArrow": "hollow",
  "align": "outside"
}
```

Two §4 rules carry through:

- A gradient still writes `colour`. It is the swatch a reader that does not
  understand gradients falls back to — an older reader degrades rather than
  fails.
- An unknown `kind`, arrowhead or alignment reads as the default rather than
  refusing the file. A gradient that arrives with fewer than two stops is not a
  gradient and degrades to the solid it already carries; a pattern with no
  elements is not a pattern; a bitmap with no asset key is not a bitmap; a
  plasma with fewer than two stops has nothing to colour its field; a patch with
  fewer than three corners has no fill path. All five fall back to `colour`,
  which is why every one of them writes one.

### 13.9 SVG, coming in

Two passes over the bytes before the main walk, because a reference can point
forwards and a gradient can inherit from another one:

- **Gradients.** `href` and `xlink:href` inheritance of stops and geometry,
  bounded so a file that points two gradients at each other cannot spin. Before
  SVG 2 the reference is spelled `xlink:href`, which a namespace-aware reader
  only answers to by its namespace URI and not by the prefix — getting that
  wrong silently ignores every gradient Inkscape and Illustrator write.
- **Markers**, for the arrowheads above.

`gradientUnits="userSpaceOnUse"` **cannot** be converted: our axis is relative
to the object's bounds and a user-space axis would need to be resolved per
object. It is read as the gradient's first colour and a warning says so, rather
than placed wrongly.

### 13.10 What §D still does not do

Vector pattern fills, the brush engine behind Calligraphic, Brush Stroke and
Edge Effect, graphic styles and pressure profiles have all since landed, and so
now have **bitmap** and **plasma** fills, **blend modes** (§13.17) and **bitmap
transparency** (§13.18) — §13.11 and §13.12 describe the pattern half, §13.13
and §13.14 the two pixel ones. **Photo brushes**, which were the third name on
this list and the last of §D's brush box, are in as well: they stamp a bitmap,
and §30.10 is where that exception lives and why. Line Style's **Double** has
gone from this list too: it was the last of §10.3's seven still open, and §30.11
is the geometry it came to and why it was never the brush engine's to do. The
**Flood tool** has landed too — §13.15, the one thing in this section that works
on pixels because a crossing of two curves gives it nothing else to work on.
§7.14's fill-type list is now **complete**: Square, Three Colour, Four Colour
and Mesh were the last four, and they were last because they are the four Qt has
no gradient for — §13.16 is what they came to.

The **Transparency tool**'s row is in — §7.15 #1's type, #7's mask gallery,
#8's Scale, #9's Rotation and #10's Remove all reach the document (§13.18) —
and what is still missing is two things rather than one. There is no **on-canvas
gesture** that aims a ramp, the way the Fill tool's drag aims a gradient; a
transparency gradient is applied from the row and the panel and is the same
object as a colour one (§13.2). And two of §7.15's **controls 2–6** — Mid stops
and Spread — are out of scope, with §7.14's own Mid stops and Spread and for the
same reasons: there is no stop *editor* in this build and no `spread` on
`Doc::Paint`. Each says so in its own tooltip. Start Level, End Level and
Reverse are wired (§13.18, "Levels"), and the spec's rule that all five disable
when the type is Bitmap is implemented and tested.

### 13.11 A pattern fill carries its tile, a brush stroke carries a name

§7.14's Vector fill type is `Paint::Kind::Pattern`, and the tile it paints is
**in the paint** (`Doc::Pattern`): a tile extent in tile units, a list of
`Doc::PatternElement` paths, and §7.14 #8–#11's `scale`, `spacing`, `rotation`,
`ink` and `paper`.

That is the opposite arrangement from §30's brushes, where `Stroke::brush` is a
name the library resolves — and the reason is the four knobs. A brush
definition is shared by every stroke drawn with it and wanted one home; a
pattern is recoloured, scaled, spaced and rotated *per object*, so a shared
definition would have been copied on the first edit anyway. Carrying it has
three consequences worth stating:

- `Paint::brush()` can render a pattern with **nothing else in hand**. The
  canvas, the swatch grid, the PNG export, the printer and the page thumbnails
  needed no pattern-specific code at all; `Patterns` is where a tile is copied
  *from*, and nothing in the renderer asks it anything.
- A drawing opened by a build whose library has moved on still paints exactly
  as it was saved. There is no unresolved-name fallback because there is no
  name to resolve — `Pattern::name` is a label for the panel, like
  `Node::style`.
- `Document::patterns` (the Swatch panel's My Patterns) is therefore a
  *convenience* rather than load-bearing, which is the one place it differs
  from My Brushes: a file that arrived without it would still be correct, you
  just could not reach for the tile again from the panel.

Four more rules the implementation rests on:

**Two colours, never more.** A pattern element is painted with the fill's `ink`
or its `paper` and carries no colour of its own. That is what makes #11's
Recolour a two-swatch control instead of a palette editor, and it is why
`Patterns::fromNodes` — g. 106's "patterns from drawn shapes" — is a stated
*reduction*: the shapes' own colours are dropped and their outlines kept.

**The pitch is `scale` then `spacing`.** `scale` grows the ink and the tile
together; `spacing` grows only the gap, so a dot screen at 400% spacing is the
same dot further apart. The content is drawn at its scaled size and centred in
whatever room the pitch leaves it. Both are clamped to 0.01–10 on the way in,
so no file can ask for a tile the size of the page.

**The tile is drawn with its eight neighbours.** Geometry that crosses an edge
has to arrive back on the other side or a 45° hatch exports as a row of dashes.
Both the raster tile (`Pattern::image`) and the SVG `<pattern>` do this, and
for the same reason — `<pattern>` clips its content to the tile exactly as an
image tile does.

**The anchor is the object's local origin, not its bounding box.** A
box-anchored pattern would slide under the artwork every time a node was
reshaped, and it would have forced one `<pattern>` element per object in the
SVG. Anchored at the origin, the node's own transform carries the pattern with
it for free. `Paint::brush`'s `bounds` argument is unused for a pattern for
that reason.

### 13.12 A texture at any zoom, and in every export

`Paint::brush()` takes a second argument, `pixelsPerUnit`, and **two of the
three textured fills read it**: a pattern's tile and a plasma's field are
rendered at the resolution they are about to be drawn at, a gradient is
resolution-free, and a *bitmap* has a resolution of its own that the painter's
matrix scales rather than one this application picks. The renderer takes the
number off the painter's own matrix rather than being told what it is drawing
for, so the canvas at 800%, the PNG export at 300dpi, the printer and a 60px
page thumbnail each get the right tile without the scene walk knowing the
difference. Both rendered tiles are clamped to 4096px a side — past that they
stop getting crisper and start costing megabytes.

A third argument, `const Document *`, is **only** read by a bitmap fill, whose
pixels are in the asset store (§13.13). It defaults to `nullptr` and a bitmap
degrades to its fallback colour without one, which is what every caller holding
a paint and no drawing gets: an 18px swatch cell, a gallery thumbnail, the
Line/Fill swatch pair. Those three are handed a *preview image* instead, which
is why `PaintGrid::setPaints` takes one per cell.

What each format does with each of the three:

| Format | Vector pattern | Bitmap | Plasma |
| --- | --- | --- | --- |
| `.jai` | the whole tile and all four knobs — **no loss** | the asset key, the pixel size, the dpi and both knobs; the pixels are their own zip entry — **no loss** | the seed, the tile, the octaves, the roughness, the ridge flag and the ramp — **no loss** |
| PNG / TIFF / print / PDF | re-rendered at the output resolution — **no loss** | the pixels, scaled by the output matrix — **no loss beyond the source's own** | re-evaluated at the output resolution — **no loss** |
| SVG | one `<pattern>` of **vector** paths at the origin, rotation as `patternTransform` — **no loss** | one `<pattern>` holding one `<image>` of the pixels as a PNG data URI, plus `data-bitmap-*` — **no loss** | one `<pattern>` holding one `<image>` of the field at **2× document resolution**, plus `data-plasma-*` — **no loss reopening here; a raster to anyone else, and the writer warns** |
| EPS | the ink colour, with a warning — **the tile** | the fallback colour, with a warning — **the pixels** | the first colour of the ramp, with a warning — **the field** |

The SVG column is the one worth spelling out, because "exports faithfully to
SVG" was the acceptance test, and the three answers are not the same answer.

A **pattern** is geometry and not a rasterised tile, so it is as crisp as the
canvas at any size. One def serves every object wearing the same pattern at the
same settings, which is what the pattern key in `Svg.cpp` collapses, and our
own `data-pattern-*` note is what lets the reader rebuild the tile exactly,
inverting the same `placed()` matrix the writer applied. A `<pattern>`
**another editor wrote** has no tile, scale or two colours to recover, so the
objects using it are left unfilled and a warning names the element — the same
answer `gradientUnits="userSpaceOnUse"` gets in §13.9, and for the same reason:
a wrong-looking fill is worse than a stated gap.

A **bitmap** is pixels in both places, so `<pattern>` + `<image>` loses nothing
at all. The data URI is a PNG, as it is for a picture node (§16.7), and
`preserveAspectRatio="none"` is honest rather than a stretch: the tile's extent
*is* the pixels at their own dpi, so the frame and the image agree by
construction.

A **plasma** is the one export in this file that is pixels **by nature rather
than by compromise**, and that distinction is the whole reason it is allowed to
be a raster at all. A conical gradient written as a linear one is an
approximation of something SVG could nearly express; a plasma has *no* vector
form — it is a noise field and not an outline — so there is nothing SVG could
be handed that would be more faithful than its own pixels. It therefore goes
out as an `<image>` and **not** as a gradient that would look wrong, and the
writer says so in the warnings, because a reader of this table should not have
to infer that "SVG: no loss" means something weaker here than it does one row
up. For *us* it is lossless: `data-plasma-*` carries the seed and the five
numbers, so our own reader rebuilds the field and re-renders it at any zoom and
never looks at the image we wrote for everyone else. The ramp rides in one
`data-plasma-stops` attribute rather than as `<stop>` children, because a
`<stop>` is only legal inside a gradient element and a file that fails
validation to carry something only this reader reads is a bad trade.

EPS is a gap in all three columns rather than a decision in principle:
PostScript Level 2 has tiling patterns (`PatternType 1`) and image operators
that could carry the first two, and this writer emits neither. Each kind says
which of the three it is, because "a pattern fill was written as a colour" and
"a plasma field was written as a colour" are two different pieces of news.

### 13.13 A bitmap fill references its pixels, and a pattern carries its tile

§7.14's Bitmap fill type is `Paint::Kind::Bitmap`, and it is the **opposite**
arrangement from §13.11's pattern: `Doc::Bitmap` is a key into
`Document::assets` plus §7.14 #8's Scale and #10's Rotation, where a pattern
carries its whole tile in the paint.

That looks like an inconsistency and is the same rule applied twice. §13.11's
reason for carrying a tile was *the knobs*: a shared pattern definition would
have been copied on the first edit anyway, because every one of a pattern's
four knobs rewrites the thing being carried — #11's Recolour literally
reinterprets the tile's own geometry, element by element. **A Scale knob does
not rewrite a photograph.** So a bitmap splits where it already wants to:

- The **pixels** are big, shareable and already content-addressed for picture
  nodes (§16.2), so they go where picture pixels go. A photograph used as a
  picture *and* as a fill is one asset and one decode. Placing the same texture
  on twenty objects stores it once.
- The **knobs** are small and per object, so they go in the paint.

This section has since been asked the same question a third time, by §7.16's
photo brushes, and the answer did not change: `BrushDef::photo` is a
`Doc::Bitmap` and a brush references its pixels out of the same store under the
same content addressing. That is deliberately *not* a second answer — see
§30.10, which states what the reuse costs.

Three consequences, stated rather than discovered:

- `Paint::brush()` gained a `const Document *`. That is a real cost and it is
  the one §13.11 was avoiding — but it is the shape `Raster::source(d, pic)`
  and `Scene::paintedBounds(n, d)` already have, it defaults to `nullptr`, and
  without it a bitmap paints its fallback colour rather than nothing. No
  existing caller had to change.
- A widget cannot resolve one. The swatch cells, the gallery and the Line/Fill
  pair take a preview image (§13.12), and the **gallery's cells have no asset
  at all** until one is picked: `Textures::builtIn()` hands out *generators*,
  and the pixels are encoded and stored at the moment a fill is applied.
  `Editor::setFillBitmap` does both halves in one undo entry, because a paint
  naming an asset the document has not got draws grey.
- `Document::collectAssets()` had to learn about fills, and about fills reached
  through a **style**: My Styles can set a bitmap fill, and an asset kept alive
  only by a style nothing is wearing would otherwise be dropped on the next
  save.

Two more rules the implementation rests on:

**The anchor is the object's local origin**, exactly as for a pattern and for
the same three reasons (§13.11): the node's transform carries the fill for
free, reshaping a node does not slide the texture under the artwork, and the
SVG is one `<pattern>` at the origin rather than one per object. `bounds` is
unused by all three textured kinds.

**The extent is readable without decoding.** `pixelSize` and `dpi` are stored
even though the asset holds both, so `Bitmap::pitch()`, the `.jai` writer and
the SVG writer all work from a paint alone. Scale 100% means the pixels at
their own dpi — the same thing "insert at 100%" means for a photograph
(`Raster::naturalSize`), which is the only reading under which a photo used as
a picture and as a fill are the same size.

**The gallery is generators, not artwork.** Twelve procedural textures in four
families (Paper, Fabric, Stone, Metal), written in `Textures.cpp`, every one of
them ours — so `docs/THIRD-PARTY.md` gains nothing, because a generator is code
and not a bitmap somebody else drew (`docs/CLEAN-ROOM.md`). The fifth category,
**Document**, is computed from the drawing: every bitmap fill already in it,
then every embedded picture's pixels. That last one is the design paying for
itself — a photograph on the page is a fill you can reach for, with no second
copy of the bytes.

### 13.14 A plasma is a seed, and its colours are stops

§7.14's Plasma fill type is `Paint::Kind::Plasma`, and `Doc::Plasma` is a seed,
a tile extent, an octave count, a roughness, a ridge flag and §7.14 #8's Scale.
That is the entire field. Two rules carry it.

**Deterministic from `seed`.** The same rule `Doc::BrushDef::seed` follows
(§30.3) and for the same reason: a fill that re-rolled on repaint would be a
flicker and not a texture. `Plasma::at` is value noise summed over octaves on
2, 4, 8… lattices, each one hashed from the seed and the cell — there is no
generator state to carry, so the same cell answers the same value whoever asks
and in whatever order.

**Periodic.** Every lattice wraps, so the field is periodic in both directions
across the tile and one `QBrush` paints it — exactly as a pattern's tile is
painted. The alternative, a per-object render, would have needed its own copy
in the canvas, the printer, the PNG writer and the SVG writer, and would have
had nothing to anchor to when the object was reshaped.

**The colours are `Paint::stops`, not a list of this type's own.** A plasma
*is* a ramp that a noise field indexes, so the file format's `stops` array,
`rampStops()`, the stop machinery and everything that already edits a
gradient's colours all mean the right thing with nothing to keep in step — the
same decision §13.2 made about transparency, and the reason `isGradient()` has
to be "position in the `Kind` list" rather than "has stops". `Paint::Kind` puts
Pattern, Bitmap and Plasma *below* `Linear` for exactly that: a plasma carries
stops and is not a ramp.

#8's Scale applies; **#10's Rotation does not**, because the spec's own Notes
cell says bitmap and vector only — and a field with no preferred direction has
nothing to turn. `Editor::setFillRotation` therefore skips a plasma rather than
wiring a control the spec says that fill has not got.

The library is twelve presets in four families (Cloud, Fire, Ice, Spectrum),
handed out as finished `Doc::Paint`s rather than as fields: a preset is a field
*and* a ramp, and splitting them would leave the gallery holding half of one.
Because the whole field rides in the paint, a plasma cell renders itself with
nothing else in hand — the one place these two pixel fills behave differently
from each other, and the reason the Plasma gallery needs no preview images.

**One noise function, not two.** The twelve bitmap generators above read
`Plasma::at` for their grain, veining and speckle. So every texture in this
application tiles without a seam by construction rather than by being drawn
carefully, determinism-from-a-seed is implemented once, and the two halves of
§7.14's pixel story share the thing they both actually needed.

### 13.15 The flood is a trace of one region, and it goes underneath

§7.13's Flood tool is `render/Flood.{h,cpp}`. It is the one thing in section D
that works on **pixels instead of geometry**, and that is forced rather than
chosen: the tool exists for the area between curves that merely *cross*, and a
crossing has no intersection point in the model. The guide says so itself —
"areas are flooded by pixels and the shapes you create then become editable
like any other object" (g. 39) — and both halves of that sentence are load
bearing here.

Four stages, and only the first is new.

**Look.** The page is rendered through `Scene::paintPage` with a different base
matrix, which is §9's rule: what a flood can find is exactly what the canvas is
showing, because it is the same scene walk that drew it. On the page's own white
paper, because paper is part of what the eye sees. The rectangle is the **page**
and nothing wider — a flood has to be bounded by something, and the page edge is
the one boundary every drawing has; clicking the paper outside a closed shape
then floods the paper, which is the honest answer rather than a region running
to wherever the pasteboard happens to end. §7.13 #4's `Current layer` is the
same document with the other layers switched off and the same walk run again, so
the setting cannot produce an answer the canvas disagrees with.

**Fill.** 4-connected, outwards from the click, while a pixel stays within #1's
Tolerance **of the pixel under the pointer**. Not of its own neighbour: the
guide's wording is "the difference from the starting pixel", and a
neighbour-to-neighbour test creeps along a gradient until it has flooded the
page. The metric is Chebyshev over the three channels, which is the reading
under which "50" means half a channel rather than half of a diagonal nobody can
picture.

**Grow or shrink.** #3's Inflate/Deflate is a threshold on a two-pass chamfer
distance transform of the sample grid — one implementation for both directions,
and within 4% of Euclidean, which is far closer than the one sample the result
is quantised to anyway. An erosion treats everything beyond the grid as outside,
so a flood that reached the page edge can still be pulled away from it.

**Trace.** `Trace::traceRegion` — AutoTrace's own steps 2, 3 and 4 (§17), which
is why a flood arrives as a closed curve with nodes a human would have drawn and
not as a mask. That function is the seam this work cut: the boundary-walking,
simplifying and curve-fitting half of `Trace::regions` now has two callers and
one body. They reach it through `Trace::Fit` rather than `Trace::Options`
because the AutoTrace studio's Simplify is a 0–100 slider whose ends that file
chooses, and a coarse flood asks for a tolerance of twenty pixels.

**Feature Size is a sampling rate, not a smoothing dial.** That is the decision
worth naming. The grid is sampled once per Feature Size document pixels, which
makes the guide's "a smaller value ensures an accurately shaped flood" true in
both of its senses at once: the grid decides how finely the boundary is measured
*and* the smallest gap that can still stop the flood escaping. With the grid
carrying the coarseness, the simplifier downstream can be left near-exact on it
— three quarters of a sample — instead of a second, independent opinion about
how much detail to keep. The grid is capped at 4,096 samples a side, the same
ceiling §13.12 puts on a pattern tile and for the same reason.

**A flood goes in at the bottom of its layer**, where every other create goes on
top. `Editor::addFlood` exists for that one difference, and it is #3's doing
rather than a preference: Inflate is specified as the way to "ensure there are no
gaps", which means growing the shape *under* the ink that bounded it. On top, a
positive Inflate would paint over the very lines that defined the region. For
the same reason the shape has no outline of its own unless #7 asks for one — a
flood sits under the ink, it does not add a second edge beside it.

**Nothing in the file format is new, and that is the point.** A flood *is* a
`Path` node from the moment it exists — identity transform, document
coordinates, `evenOdd` so a flooded ring keeps its hole — so `.jai`, SVG, EPS,
PNG, the printer, hit-testing and the Node tool needed no flood-specific code
at all. #9's **Clean Curves is the Node tool's own command**, `CanvasView::nodeClean`
over `Curve::simplify`, pointed at the shape the click just selected and run at
the Feature Size the flood was measured at: one command on two rows rather than
a second simplifier with its own idea of which node matters.

**What it does not do.** One region per click, so the noughts and the crosses of
g. 39 are a click each. And the row is the one place in the window where **eight
of nine labels belong to another row as well** — Fill, Opacity, Sample, Select
on Create, Clean Curves — each meaning something else over there, which is why
`MainWindow::wireFloodRow` is scoped by row rather than by label. §13.11's Scale
collision is what that costs when it is not.

---

### 13.16 Four gradients Qt has none for: a square contour and three fill paths

g. 102 names seven gradient types — "linear, radial, elliptical, conical,
square, three colour, and four colour" — and g. 92 adds the **mesh** fill,
"like gradient fills but with a more complex fill path". Four of those eight
arrived last, and the reason they were last is the reason they share a section:
`QGradient` has exactly three shapes, and none of them is any of these.

**The distinction that shapes the work.** This is not "a linear ramp with three
stops" — `Paint::stops` always took any number. `Square` is still a 1D ramp but
with a *square* iso-contour; Three Colour, Four Colour and Mesh interpolate
across a **2D fill path**, where every other gradient here runs along a 1D axis.
So the four split two ways, and both halves end up rendered rather than handed
to Qt — `Paint::isSampled()` is that set, and `Paint::brush()` answers it with a
texture over the object's bounding box.

**Square is the Chebyshev twin of Radial.** `from` is the centre and `to` gives
the half-side, both in bounding-box units, and the ramp runs out to
max(|x−cx|, |y−cy|) rather than to the distance. It is a *true* square in the
node's local units — Radial's true circle, under a different metric — and not
Elliptical's circle squashed by the box. The one handle also carries an
**angle**, which a radial handle does not: the square turns with it, so the
single control says both things a square has to be told.

**The three patch kinds are one interpolation over three corner counts.**
`Paint::corners` is the fill path in bounding-box units — three for a triangle,
four for a quad, eight for a mesh (the box's corners and its edge midpoints) —
and the colour at a point is **mean value coordinates** of the corner colours.
One function for all three, which is the whole reason it is one section:

- over a triangle the weights *are* barycentric coordinates, so Three Colour is
  exactly the triangle g. 102 prints;
- over four they are a smooth quad with no diagonal crease, which two triangles
  would have had;
- over any number from three up they are the mesh.

They are also defined **outside** the polygon, which Three Colour needs: a
triangle does not reach the corners of the box, and the honest answer there is
the same ramp carried on rather than a hard edge. Weights can go negative out
there, so the extrapolated colour is clamped per channel rather than
renormalised — the channel that ran out is the one to hold, and scaling all four
would shift the hue of a colour that was only a little over.

tan(α/2) is taken as cross/(r₁r₂ + dot) and not through `atan2`: the identity is
exact and the inner loop is then one square root per corner instead of a square
root and an arc tangent. Two limits are exact rather than approached — a point
*on* a corner is that corner's colour, and a point on an edge is that edge's own
interpolation — because both are where the weights divide by nothing.

**"Mesh" here is an N-corner patch, and that is our reading.** DrawPlus's mesh
tool shows a lattice you drag; the guide's one sentence about it says only "a
more complex fill path". An N-corner path *is* that sentence, and it is what
makes mesh the same code as the other two rather than a second engine with Coons
sub-patches in it. An interior control point is what this does not do, and it is
the thing that would need the other engine.

**The colours are `Paint::stops`, again.** Corner *i* wears the ramp sampled at
*i* / (n−1), which is where `Paint::gradient` puts stop *i* — the §13.14
decision applied once more, and for the third time it is what lets the Colour
panel, the Transparency panel, `rampStops()`, the `.jai` writer and the SVG note
all mean the right thing with nothing to keep in step. Changing to a patch kind
therefore *samples* a ramp already in hand rather than copying it: nine stops on
a three-colour fill would be six nobody can see.

**Where each export lands, and why it is a different answer each time.**

| | what it gets | why |
| --- | --- | --- |
| `.jai` | exact | `corners` is a list of pairs; §13.8 |
| SVG, patch | `<pattern>` of pixels over the box, with a warning | SVG 1.1 has no mesh element and no 2D fill path at all; SVG 2's `<meshgradient>` was never shipped by a renderer worth writing for |
| SVG, `Square` | `radialGradient` about the same centre, plus `data-kind` and `data-axis` | §13.9's bargain: a visible approximation, not a silent one |
| EPS | the first colour, naming the kind | this writer emits ShadingType 2 and 3 and nothing else; a patch would want 4 or 6 |
| PDF / print | the raster, counted with the pixel fills | `Print::nodeUsesPixels` — a CMYK profile cannot reach it, §22.7 |

The SVG `<pattern>` is `patternUnits="objectBoundingBox"` over the whole box
with a `viewBox`, where a bitmap's and a plasma's are `userSpaceOnUse` at the
origin. That difference is the whole difference between a tile and a patch: a
tile repeats from the node's local origin, a patch *is* the bounding box. It is
also what makes the def shareable — the corners are in box units, so twenty
objects wearing the same patch write one `<pattern>`.

`data-patch-corners` and `data-patch-stops` make it lossless for us: the corners
and the ramp are the whole fill, so our own reader rebuilds it from the
attributes and never looks at the `<image>` — exactly what §13.14 does with a
plasma's seed. `data-axis` exists for one kind and one reason: `cx`/`cy`/`r`
carry a square's centre and half-side but not its angle.

**Soft spots, stated.**

- The raster is capped at **1024 pixels** on its longest side, lower than a
  plasma tile's 4096 and for the opposite reason: a plasma tile is small and
  repeated, so detail is cheap and worth buying, where one of these covers a
  whole object and is *smooth* — there is no detail in it that 1024 loses. A
  shape bigger than that is painted from an upsampled raster, and whether that
  is smoothed is the painter's `SmoothPixmapTransform` rather than ours.
- The corner colours are interpolated **non-premultiplied**, so a corner taken
  to clear bleeds its RGB into its neighbours. The plasma's ramp table has had
  the same property since §13.14 and for the same reason; it is visible only
  between a transparent stop and an opaque one.
- §7.14 #14's **Reset Path** would have its most obvious meaning on these four
  and is not implemented for any fill type, patch or otherwise. Neither is #7's
  Spread. Both are still open on the row.

---

### 13.17 A blend mode is a property of the object, applied to the layer

§10.3's Blend Mode is `Node::blendMode`, a `Doc::BlendMode` with sixteen values.
The guide (g. 97) only counts them — "Normal + 15 modes", with the list itself
in DrawPlus Help, which we do not have — so the fifteen are the set the Serif
applications share, which is also the one the PDF and CSS compositing
specifications define. `UI-SPEC.md` §10.3 now names them rather than counting
them, so the spec and the drop-down cannot drift.

**Why it is not `QPainter::setCompositionMode`.** Three reasons, in increasing
order of how much they cost.

1. Qt has a composition mode for **eleven** of the sixteen and none at all for
   **Hue, Saturation, Colour and Luminosity**. Those four are *non-separable*:
   each reads all three channels of both colours at once, so there is no
   per-channel operator for Qt to expose. `Doc::blendModeSeparable` is the line
   between the two halves.
2. A mode set on the painter composites every *draw call* separately, and an
   object is more than one — the fill goes down, then the stroke on top of it.
   An inside-aligned stroke would blend against its own object's fill and call
   that the backdrop.
3. A group has to composite **as a unit**. Otherwise its mode would apply once
   per child and the picture would depend on how the objects happen to be
   nested rather than on what you can see.

So a blended node goes through `Scene::paintEffects` — the same off-screen layer
§H's effect stack already uses, for the same reason: both need the object as
finished pixels, separate from the page, before it meets the page. The layer is
what makes "the object" a thing there is one of. Entering that path on either
condition is a one-line change; the fallbacks for a layer too big to allocate
clear `blendMode` as well as `effects`, because a fallback that cleared only one
of the two reasons it was entered would come straight back in.

**Where the backdrop comes from.** Every mode but Normal is a function of the
pixels already underneath. `Scene::paintPage` asks `blendsAnywhere()` first, and
a page that blends is composed into a `QImage` and blitted in one pass. A
drawing with no blend mode anywhere never allocates it, which is what keeps the
older guarantee that culling on and off render byte-identical images: the plain
path is still the plain path.

Two things make that surface necessary rather than tidy, and the second is the
one worth writing down.

A widget **cannot be read back** — `CanvasView::paintEvent` paints straight onto
the widget, so on the canvas there is no backdrop to sample at all.

And **the artwork is an isolated group**, which is why the surface is used even
when the destination *could* be read. What is behind the artwork is the
caller's: `renderPage` in the test suite fills white, the canvas has already
drawn the page and the furniture, a transparent PNG export has filled nothing.
Sampling whatever that happens to be would make Screen against white paper and
Screen against nothing two different pictures of the same drawing — and the
promise at the top of `Scene.h` is that what you export is what you saw. So the
surface starts **transparent, not paper-coloured**: `paintArtwork` is artwork
only — step 5 of §9's frame, where the page fill is step 3 — the artwork
composites against itself, and the result goes over the paper. It is also what
the reference application does. A blend mode blends with other objects, not with
the page; Multiply happens to be identity against white and hides the
distinction, Screen does not.

**The arithmetic** is in `render/Composite.cpp`, and all sixteen go through it
including Normal — one set of formulas and one set of rounding rather than a
seam between the eleven Qt would do and the five it would not.
`Composite::blendPixel` is a pure function on two premultiplied pixels, which is
the point: sixteen formulas is sixteen chances to transpose a term, and a wrong
one is a subtle wash of colour rather than anything that looks like a bug, so
`tst_engine` checks each against numbers worked by hand. The composite step is
the specifications' own, `Cs' = (1 − αb)·Cs + αb·B(Cb, Cs)` followed by
source-over, so an object over a *half*-transparent one blends with half as much
of it rather than as if it were opaque.

The blit back uses `CompositionMode_Source` and not `SourceOver`: the backdrop
is already folded into the pixels the blend produced, so compositing them over
it again would count it twice. The painter's own clip still applies, which is
what keeps a clipped blend clipped.

**`.jai`.** `blendMode` on the node object, written **by name** and omitted when
Normal, so the drop-down can grow a seventeenth mode without renumbering the
sixteen already in files. An unknown name opens as Normal *and warns* rather
than silently compositing a way nobody chose.

**What it does not do.** The mode reaches the screen, the PNG export and the
page thumbnails, which all go through `Scene`. **PDF and SVG export write the
object source-over** — both formats have blend-mode syntax (`/BM` in an ExtGState,
`mix-blend-mode`) and neither writer emits it yet, so a blended drawing exported
to either is flattened to Normal rather than wrong. That is the one stated gap,
and it is on §D's row.

### 13.18 Bitmap transparency is a field on the object; the ramp is still a paint

§7.15's Transparency panel has two halves and the guide says so on p. 107 —
"gradient and bitmap transparency from the Transparency tab". The gradient half
has been in since §13.2 and the bitmap half is `Node::transparency`.

**Why one of them needed a field and the other did not.** §13.2's arrangement is
that *transparency is the same object as colour*: a transparency ramp is a
gradient whose stops carry alpha, written onto `fill` by
`Editor::applyTransparencyRamp`, which is why one `Paint` serves the canvas, the
printer, four exporters, the thumbnails and the swatch previews with no
transparency-specific code anywhere. That is genuinely elegant and it is
genuinely exhausted by a ramp. A bitmap alpha field does not fold into two
stops; there is no colour it is a ramp of, and it is not even a property of the
fill — it applies to the stroke, the picture and the group as much as to the
fill.

So the question was whether to **migrate the ramp onto the new field** too, for
one mechanism instead of two, and the answer is no. The decision is recorded
because both ways are defensible and the code should only contain one of them:

- The ramp works today, in every writer, with no second alpha source for any of
  them to read. Migrating it would mean teaching `Paint::brush`, the SVG
  gradient writer, the EPS fallback, `Blend.cpp`'s per-stop interpolation and
  §I's `Transparency` easing attribute to look in a second place — a large diff
  that changes nothing you can see.
- And it would make §13.2 *false* while the thing §13.2 describes carried on
  working, which is the worst outcome available: a document model whose stated
  story and actual shape disagree.

A ramp is expressible as a paint and a bitmap field is not. Two shapes, two
places, each said out loud. The one cost is that an object can carry both at
once — so the panel's Remove clears both, because one button is one button.

**The field is a `Doc::Bitmap`.** Not a new type: a mask asks the same three
questions a bitmap fill and a photo brush already ask — which pixels, at what
scale, turned how far — and §7.15 #8 and #9 *are* `scale` and `rotation`. The
pixels live in `Document::assets` by content-addressed key (§13.13), so a
photograph used as a fill and as a mask is one asset and one decode, the gallery
hands out generator entries whose pixels enter the store when one is applied,
and `collectAssets` keeps a mask's asset alive on exactly the terms it keeps a
fill's. The mask gallery is the **bitmap texture library read as luminance** —
one library, not a second one that would have had the same six generators in it.

**It does not need the backdrop, and that is the whole difference from §13.17.**
A blend mode is a function of the pixels underneath the object, which is why it
made `Scene::paintPage` compose the artwork into a readable surface. A mask is a
function of the object *alone*: it multiplies the object's own alpha. So it
needs the per-object layer and nothing page-wide — it is the **third** reason
`Scene::paintOne` takes the `paintEffects` path, after the effect stack and the
blend mode, and the layer-too-big fallback clears all three for the reason it
already cleared two.

**The ordering is after the effect stack.** A mask applied after it fades the
object's shadow along with the object; applied before, the shadow is cast by the
faded object. The first is what `opacity` already does three lines further down
— "a half-transparent object fades with its shadow rather than showing its
shadow through itself" — and a mask is a transparency, so it follows the
transparency that was already here rather than inventing a second rule. The SVG
export gets the same order by nesting, not by coincidence: the mask goes on a
group *outside* the filter group, and SVG applies the inner element's filter
before the outer element's mask.

**The arithmetic** is `Composite::mask`, beside §13.17's. The field is rasterised
with `Paint::brush`'s own brush — the same one a bitmap fill of that texture
would use, so a mask and a fill of one texture tile on one grid by construction
rather than by two implementations agreeing — and read as **luminance × alpha**,
which for a premultiplied pixel is just its grey level. White is opaque, black
is clear, and a cutout's transparent border masks out rather than showing
through as black. Pixels that will not resolve mean **no mask at all**, not the
paint's fallback colour: a grey wash over everything is the one degradation
worse than the feature being absent.

**`.jai`.** `transparency` on the node object, the *same* `bitmapJson` a bitmap
fill and a photo brush write, omitted when there is no mask. A mask with no
asset key is not a mask — the rule a bitmap fill already follows — and it
**warns**, where the fill merely falls back to its colour, because a mask has
nothing to degrade *to*: the object simply opens more opaque than it was saved.

**Each export gets a stated answer.** The canvas, PNG and the page thumbnails go
through `Scene` and are exact. **PDF** flattens: `nodeUsesTransparency` counts a
mask, so a masked page is rendered through the scene walk, and `publishPdf`
already reports every page it flattened — the alternative, Qt's PDF writer
having no soft mask, is publishing the object at full opacity. **SVG carries
it** properly, and is the one export that can: the mask is a `<mask>` holding a
rectangle of the object's painted bounds filled with the texture's own
`<pattern>`, so the ink underneath stays a real SVG paint and only the mask is
pixels — the arrangement §30.10's photo brush tone already uses. **EPS drops it
and says so**: PostScript has no soft mask, so the object is written whole,
which is the answer EPS already gives object opacity.

**The UI.** Two surfaces, because the spec has two. §10.3's **Transparency
panel** has a two-member Category radio, and its Bitmap half switches the one
gallery from §13.2's ramps to the mask library — the cells drawn in *greyscale*,
because a cell that previewed a sepia photograph would be advertising a colour
it does not apply. §7.15's **Transparency row** carries #1's type, #7's gallery
and #8 and #9, which are the mask's only two knobs: there is no mask *editor*,
and the "not editable along a path" the spec notes is the reference
application's limitation as much as ours.

**Levels.** §7.15 #2 and #3, Start Level and End Level, are the ramp's two end
stops, and a *level* there is how much **transparency** there is — 0 opaque, 100
clear. That is the spec's own reading: its defaults, Start 0 and End 100, are
the opaque-to-clear ramp the row's Type already applies. The panel's Level reads
the other way, as opacity, and the two looked as if they had to be reconciled
before either could be wired. They do not, because they are not the same field:
the row's two are the end stops' alphas, and the panel's is `Paint::alpha`, which
multiplies the whole paint on top of them. Neither control can undo the other,
so each keeps the reading its own surface's spec gives it. A level on a fill
that is not a ramp yet makes it a Linear ramp of its own colour, opaque at the
other end, because Linear is the row's default Type. **Reverse** (#5) turns the
transparency round and not the fill: each stop takes the alpha the ramp had at
the mirrored position, `Paint::rampAt(1 − t)`, so the colours stay where they
are. Driven by `ShellTest::theTransparencyRowsLevelsAndReverseEditTheRampsEnds`.

The spec's own rule — "controls 2–6 disable when the type is Bitmap" — is
implemented on both: all five on the row, and the panel's Level, which is the
control that rule lands on there. It is asserted rather than described, in
`ShellTest::theTransparencyRowMasksTheSelectionAndObeysItsOwnDisableRule`.

**What this card leaves behind.** The gap it fixed was not an unwired control
and so was invisible to the census that counts those: *Bitmap* was connected,
and what it did was say "not implemented yet" in the hint bar — after you
clicked it. Two things follow.
`ShellTest::noWiredPanelControlAdmitsItDoesNothing` clicks every radio member of
the four appearance panels and fails if the window admits the click did nothing,
with the exceptions named and carrying their card. And a control that genuinely
cannot work yet now says so in its **tooltip**, where a person looks before
using it, rather than in a hint that only appears afterwards.

---

## 14. Objects, layers and pages

Section E of `FEATURE-PARITY.md`. The model already had `Page` and `Layer` from
the start; this is what was added around them, and the three decisions inside it
that are not obvious.

### 14.1 Layers

A page holds `layers` bottom-first, and `activeLayer` is an **index** into that
list. Every layer operation in the application is addressed by **id**, not by
index, so a panel row built before a reorder cannot operate on the wrong layer.

| Operation | Rule |
| --- | --- |
| Add | above the active layer, and becomes active — a layer you cannot then draw on is a strange thing to have added |
| Delete | refused when it is the last one: a page always has a layer |
| Duplicate | fresh ids for the layer and for every object on it, inserted directly above |
| Merge Down | the upper layer's objects land **on top of** the lower layer's, which is the order they already had on screen; refused on the bottom layer |
| Move | clamped to the ends rather than wrapping; `activeLayer` travels with the layer it pointed at |
| Hide / Lock | drops anything selected on that layer. A selection you cannot see or cannot edit is a trap, not a convenience |
| Move objects to layer | top-level objects only — pulling one member out of a group onto another layer would also take it out of the group, which is not what the command says |

Layers carry **no transform**. `moveSelectionToLayer` therefore preserves a
node's world position by doing nothing to it; if layers ever gain a transform,
that function is the one that breaks.

**Edit All Layers** (`Document::editAllLayers`) is view state, not artwork: with
it off, `Scene::hitTest` and `Scene::hitTestRect` ignore every layer but the
active one. Both, deliberately — a marquee that disagreed with a click about
what is selectable would be worse than either rule alone.

### 14.2 Pages and masters

`Document::masters` is a `QVector<Page>`: **a master page is a Page.** That is
the whole design decision, and it is why the renderer, the thumbnails, the layer
panel and the file format all work on a master with no second code path.

Two consequences:

- Editing a master is "the active list is the other one"
  (`Document::editingMaster`). `Document::page()` and `Document::layer()` are
  the only two functions that know; everything above them is unchanged.
- A node id is unique across both lists, so `Doc::locate` searches pages and
  then masters and reports which it found (`NodeRef::master`). The alternative —
  a separate id space per list — would have made every id in the application
  ambiguous without a qualifier.

`Page::master` holds the id of the master painted underneath, or 0.
`Scene::paintPage` paints that master's layers first and then the page's. A
master never paints a master under itself: `activeMaster()` answers null while
`editingMaster` is set, and `masterById(0)` is null.

Objects on a master are **not selectable from the page** — `hitTest` walks the
active page only. You edit a master by making it the active page, which is what
the Pages panel's View radio and `Insert ▸ Master Page ▸ Edit Masters` do.

Switching page clears the selection, for the same reason hiding a layer does.

### 14.3 Numeric placement — the Transform panel and the Pointer row

`Editor::Placement` is what the fields show, and it is **not** the axis-aligned
bounding box:

- **One object selected**: its *own* box — local bounds times its own decomposed
  scale — plus its rotation and shear. A 120 × 80 rectangle turned 30° still
  reports 120 × 80, not the 148 × 129 box it now covers.
- **Several**: the axis-aligned union, with no rotation or shear to report.

Setting a value is a **delta against the current one**, conjugated into the right
frame. The decomposition is `translate · rotate · skewX · scale`, which decides
where each delta goes:

| Field | Applied as | Frame |
| --- | --- | --- |
| X, Y | translate | world |
| W, H | scale | `rotate · skewX` — so a rotated object resizes along its own axis, not the screen's |
| Rotation | rotate | world: rotations commute with rotations |
| Shear | shear | `rotate` — the shear sits *inside* the rotation, so applying it in world space would land it outside and the field would stop reading back what was typed into it |

All four hold the chosen **anchor** still: `T(a) · M · T(-a)`. The nine anchors
are the Transform panel's pad; the Pointer row has no pad and uses the top-left,
which is also what its X/Y mean.

**Scale line weights** off divides the stroke width back out by the geometric
mean of the two scale factors, so the outline keeps its weight while the shape
changes size. That is a second pass over the nodes, and both passes share one
merge key so the resize is **one** undo entry. The key is unique per call, or
two separate resizes would merge into one as well.

**Shear Y is not offered.** `Geom::Decomposed` carries one shear, and a y-shear
is an x-shear composed with a rotation — there is nothing to store it in and
nothing to read it back out of. The field is built, disabled, and says so.

#### Smart Sizing — one state, one rule, three declarations

UI-SPEC declares the toggle three times (§7.2 #8, §7.4 #9, and §8's Multiple
selection overlay) with a different description each time, and the X8 guide
gives it two pages. It is **one** state, and one rule covers every reading of
it: apply the gesture's change **per object, about that object's own box**,
instead of once about the selection's. "Resize multiple objects simultaneously
while their relative positions remain unchanged" (p. 68) and "rotates each
object about its own centre" (§7.4 #9) are the same sentence measured on two
different gestures.

So the spread is the parameter, not the transform. `Editor::Spread` is `Whole`
or `Each`; `transformSelectionEach(world)` calls `world` once per object with
that object's axis-aligned world box **as it stood at `beginGesture()`**,
baselined for the same reason the transforms are — by the second frame of a drag
the document already carries the first frame's transform, and a box read back
out of it compounds. Handing back one matrix for every box is exactly
`transformSelection`, and that is how it is implemented, so `Whole` and `Each`
cannot drift apart.

Which point each gesture holds still is the gesture's own answer, and the guide
gives all three:

| Gesture | `Whole` holds still | `Each` holds still |
| --- | --- | --- |
| Resize | the anchor on the frame — the handle's opposite corner for a drag, the top-left for the row | that same anchor **on each object's own box** — so those corners do not move at all and the gaps between objects are the gaps they were |
| Rotate | the frame's centre for the grip, the row's anchor for the field | each object's own centre |
| Shear | the row's anchor | each object's own centre |

**One object makes the two identical** — its own box *is* the selection frame —
which is why nothing has to count the selection. The dashed frame is the one
place that does check: it is only drawn for a multiple selection, because
promising a difference where there is none is worse than saying nothing.

**`Alt` is the momentary way in, and it toggles rather than forces.** "Enabled
from the context toolbar, or by holding Alt before a normal resize" — the
guide's own *before*, and the reason `latchSmartDrag()` reads it at the press and
leaves it alone for the rest of the gesture, unlike §12.3's Alt which is re-read
per move event. A resize that changed what it meant halfway through would also
have to decide what to do with the half it had already applied, and the baseline
the drag re-bases from every frame is the press. Alt is free to mean this here:
§12.3's Alt suspends snapping and g. 24's steps down through the stack, and
neither a scale nor a rotate drag consults either.

**`Ctrl` is scoped to resizing.** "Ctrl while smart sizing scales each object
about its own centre, and this modifier applies to resizing only, not to rotating
or shearing" — so it is latched beside the mode and consulted only by
`Drag::Scale`. On the Rotate tool §7.4 #10 has already spent Ctrl on Copy on
transform, which is the same answer from the other direction.

**The numeric fields honour it too.** W/H, Rotation and Shear are the typed way
to do what the handles and the grip do by hand, and §7.2 puts the toggle on the
same row as them, so they take their spread from it (`nudgeSelectionEach`, for
the rows that have no gesture to baseline). A toggle that changed only the drag
would be a toggle that means two things.

**Connectors update on release** because they are re-derived inside the same
`Editor::apply` snapshot that moved the boxes (§B) — derived geometry falls out
of the edit rather than being left behind by it, so one undo takes the whole
smart resize *and* the re-routing back.

**The primary member** (guide p. 69 steps 2–4, JAN-812). "DrawPlus will pick a
particular object for smart sizing, but you can change it … resize, rotate or
shear using the selected object's nodes within your bounding box." Under the
mode one member of the selection is primary, and `CanvasView::selectionFrame()`
puts the frame's box on *its* world box. That one swap is the whole
mechanism: `hitHandle()`, the cursor and `Drag::Scale`'s `sx`/`sy` now all read
the primary, so the factor every member takes is the primary's own proportions.
The frame stays the identity, so the per-object maths above is unchanged.

- **Which one.** The member selected last. The guide does not say which one
  DrawPlus picks, and the last one you added is the one you were looking at.
- **Changing it.** A plain click on a member that is already selected makes it
  primary. That click never did anything to the selection, so the gesture is
  unchanged and only the re-pick is new. Under the mode the re-pick is checked
  before g. 24's Alt+click stepping, because Alt is also the momentary way into
  the mode, and stepping through the pile would collapse the very selection
  being sized.
- **The union box** is still drawn, dashed, to show how far the selection
  reaches. It has no handles. The primary member is outlined at twice the
  weight of the others, and that outline is the marker.

### 14.4 Align and distribute

One arithmetic, five reference boxes (`Editor::Relative`): the selection's own
box, the page, the page inset by its margins, the first selected object, the
last. Only the first needs two objects to mean anything — against the page, a
single object can be aligned, which is why the minimum count depends on the
choice. Aligning *to* one of the selected objects excludes that object from the
move: it is the ruler, not a subject.

**Spaced** distribution equalises the gaps between the objects' facing edges;
the default equalises the spacing between their centres. Those are the same
thing only when every object is the same size, which is why it is a toggle and
not a refinement. With a reference box other than the selection, the outermost
two objects move as well, because the span being filled is the box rather than
the objects.

### 14.5 Group context

`Arrange ▸ Enter Group` pushes the selected group onto a context stack. While
the stack is non-empty, a click resolves **one level in**
(`Scene::hitTestInGroup`) instead of selecting the group as a unit; a click that
misses the group leaves the context, so there is no second command needed to get
out. The status bar says how deep you are, because nothing else on screen would
explain why clicking behaves differently.

The context is view state and is cleared by opening a file and by changing page.

### 14.6 `.jai`, schema 1

Three additions, all backward-compatible — an older reader ignores what it does
not know and a file without them reads exactly as before:

```json
{
  "pages":   [ { "...": "...", "master": "id-7" } ],
  "masters": [ { "id": "id-7", "name": "Master 1", "layers": [ ... ] } ]
}
```

- `masters` is written by the **same** function as `pages`, so a master cannot
  serialise differently from a page.
- `master` is omitted when 0.
- A `master` id that does not resolve is **dropped with a warning**, not kept.
  §4's rule is that a file we half understand still opens; a dangling reference
  would instead paint nothing and say nothing.
- `reseedNextId` walks both lists. Missing that would hand out an id already in
  use on a master.

`editAllLayers` and `editingMaster` are view state and are **not** written: a
file should not decide that the next person to open it is editing masters.

### 14.7 What §E still does not do

- **Paste Special** — only plain Paste, Paste in Place and Paste Format exist.
- **Layer Properties** is a rename. Paper texture has nothing behind it.
- **Reordering by drag** in the Layers and Pages panels. The layer panel's menu
  has Move Up/Down; pages move from `Insert ▸ Page` and the panel menu.
- **Scale effects**, because there are no effects yet.
- A master is assigned per page, and there is no per-layer master.

### 14.8 Page Manager

The Pages panel's `Page Manager…` is the **many-at-once** dialog and nothing
else. Adding, duplicating and deleting one page are the panel's own three
buttons; the guide gives this dialog its own two jobs and names one of the tabs
out loud: "you can also add one or more pages before or after a currently
selected page; you can also copy objects from a chosen page", and "on Page
Manager's Delete Page tab, specify the number of pages to delete and the page
after which pages should be deleted."

So: two tabs of three controls each, and the dialog **answers with a plan rather
than editing the document** — the same arrangement GridSpacingDialog and
DrawingScaleDialog have, so Cancel leaves nothing behind.

`Editor::insertPages` and `Editor::deletePages` are the two operations, and each
is **one undo entry for the whole run**. That is the point of having them at all:
calling `addPage` nine times would put nine entries on the stack, so undoing a
mistyped "insert 9" would be nine presses.

Three rules they hold that the single-page commands also hold, in one place
rather than two:

- **A drawing keeps at least one page.** A delete asking for more pages than
  there are takes what it can and the dialog's readout says how many that is,
  rather than the request being refused.
- **They work on `activeList()`**, so Page Manager manages master pages when the
  panel is showing masters, with no second code path.
- **A new page inherits the size, margins and master of the page it is inserted
  beside**, which is what `addPage` already does from the active page.

`copyFrom` runs the same id reassignment `duplicatePage` does — fresh node and
layer ids, then text chains relinked across the copy — because two pages holding
objects with the same ids is a document no part of this application can reason
about.

The guide's delete control, read literally, cannot reach page 1: it names "the
page after which pages should be deleted" and the first page has nothing before
it. The picker therefore begins with **the start of the drawing**, which is the
same sentence with an empty left-hand side, and is the difference between the
tab being able to delete the first three pages and not.

## 15. Text

UI-SPEC §§7.28–7.29 describe the controls. This is what is behind them.

### 15.1 Three things are derived, not stored

The same argument as node types in §12.1: state that is computed cannot go
stale, so none of these is in the document.

| Not stored | Computed by |
| --- | --- |
| Where a linked frame's text starts | laying out the frames before it in the chain |
| Whether a frame overflows | laying it out |
| The glyph outline | `TextLayout::outline`, on demand |

The cost is real and is stated in §15.6: a text node is laid out several times
per frame rather than once.

### 15.2 The model

```
Node { type: Text, text: TextBody, w, h, cmds }

TextBody {
  flow:   Artistic | Frame | OnPath | InShape
  paras:  [ { fmt: ParaFmt, runs: [ { text, fmt: CharFmt } ] } ]
  fit:    NoFit | ShrinkText | GrowFrame
  columns, gutter, inset, vAlign, wrap      // Frame
  next, prev                                 // Frame and InShape — the chain
  pathStart, pathAbove                       // OnPath
  shape                                      // InShape — the container's id
}
```

- `CharFmt` is family, size in points, bold, italic, underline (none / single /
  double / thick), script (baseline / super / sub), tracking in thousandths
  of an em, and `features` — the OpenType tags this run asks the font for
  (§7.28 #7). A run is a stretch of characters sharing one.
- **`features` starts as the set a font applies unasked** — `liga`, `calt`,
  `clig` — so dropping a tag from it is how "no ligatures here" is said, and
  `OpenType::apply()` turns a default-on tag that is absent *explicitly* off.
  It is written to the file only when it differs from that default, which is
  also what makes a `.jai` from before the feature reopen drawing exactly as it
  did: an absent key is the default and not "no features at all".
- `ParaFmt` is align, leading percent, space before and after, left indent,
  list level and bullet kind.
- **The flow decides what the rest of the node means.** For `Frame`, `w × h` is
  the frame, exactly as for a rect. For `OnPath`, `cmds` is the baseline — so a
  text-on-a-path node *is* a path node that paints glyphs along itself, and
  needs no second object and no link between two. For `InShape` it is the one
  flow that *does* name another object: `shape` is the container's id, and
  §15.8 is the argument for reading its outline rather than taking a copy of
  it.
- **A linked story's text lives in the head** — the frame whose `prev` is 0. A
  continuation frame holds no paragraphs of its own, which is why the text can
  never get out of step between frames. Resolving a continuation therefore
  needs the document, which is why `Scene::paintOne` takes one.

### 15.3 One flat index

Every caret position, selection and range edit is a single integer: the index
into the body's characters with paragraphs joined by `\n`. The alternative — a
(paragraph, run, offset) triple threaded through every call — is three chances
to be inconsistent instead of none.

Every edit converts the body to one format per character (`TextLayout::flatten`),
does the work on plain vectors, and folds the runs back up, merging adjacent
equal formats. `insert`, `erase`, `applyChar` and `applyPara` are then obviously
correct at the cost of being O(n) per keystroke, which is the right trade for
objects this size.

Two rules that are easy to get wrong and are pinned by tests:

- **Typing inherits the format before the caret**, falling back to the one
  after. Typing at the end of a bold word continues bold.
- **Erasing across a paragraph break keeps the first paragraph's formatting.**
  Backspace at the start of a centred paragraph joins it to the one above and
  the result is the one above's alignment, not the one you were standing in.

### 15.4 Layout

`QTextLayout` breaks the lines and answers the cursor positions; everything
else — where the lines go, the alignment offset, the columns, the vertical
alignment, justification — is ours, so the geometry does not depend on a Qt
option we set three calls earlier.

- **Artistic text** does not wrap. It breaks only where a newline was typed, and
  aligns each line against its own widest line, because that is the only width
  it has. Justify therefore reads as left.
- **Frame text** wraps to the column width, `(w − 2·inset − (cols−1)·gutter) /
  cols`, fills a column top to bottom, then moves to the next, then overflows.
  Vertical alignment moves each column's block as a unit.
- **Justification** hands the slack out between words, one segment per word.
  The gaps are the spaces *between* words: counting a line's trailing space —
  which word wrapping leaves there most of the time — leaves every justified
  line one share short of the measure.
- **A frame too short for one line still shows that line**, overhanging, and
  reports overflow. Text that silently vanished would be worse, and in a chain
  a frame that consumed nothing would stall the story for every frame after it.
- **Text on a path** places one segment per character by arc length, each with
  its own angle from `QPainterPath::angleAtPercent`, and is centred on its own
  advance so it sits square on the curve.
- **Fitting.** `ShrinkText` scales every character's size down until it fits —
  a layout decision, so nothing in the document changes and the stored sizes
  are untouched. `GrowFrame` makes the frame taller, which *is* a document
  change, so it happens in `Editor::reflowText` after the edit and lands in
  undo with it. On a path, both fit the path's length instead.

### 15.5 On the page and in the files

- **Painting.** A text node's outline is a `QPainterPath` of its glyphs, so the
  fill, the gradient, the stroke, the alignment-clipped stroke and the opacity
  are the *same code* as for any other shape. Text with a gradient fill is free
  rather than a feature.
- **Convert to Curves** hands over that same outline, so the shape on the page
  does not move by a pixel. The result is wound, not even-odd: an even-odd 'o'
  has no hole.
- **`.jai`** writes the body as `paragraphs` → `runs`, with defaults omitted.
  The chain is written both ways but **rebuilt from `next` on read**, so a file
  whose two directions disagree still loads as one consistent chain.
- **SVG** exports real `<text>`, not outlines: it stays editable and searchable
  elsewhere. One absolutely placed span per format run, so a reader that breaks
  lines differently still puts every glyph where we did. On import, the spans of
  a text group are folded back into **one** object — an SVG we wrote reopens as
  the object it left as. Run-level formatting does not survive that trip: each
  line takes its first span's format.

### 15.6 Known soft spots

- **The em is quantised.** `QFont`'s pixel size is an integer and its point size
  resolves against a device DPI we do not control, so shaping happens at four
  times the size and the result is divided down. That puts the quantisation at a
  quarter of a document pixel — 1/384 inch — at any size, rather than a whole
  pixel.
- **Text is laid out several times per paint**: once for the bounds, once for
  the outline, once for the decorations. A cache keyed on the body would fix it
  and nothing above `TextLayout` would notice.
- **Superscript and subscript are drawn**, by shrinking the glyphs and shifting
  the baseline. The line height does not account for the shift, so a superscript
  at tight leading can reach into the line above.
- **A chain is resolved by laying out its predecessors**, so the Nth frame of a
  story costs N layouts. Chains are short; a long one would want the start index
  cached per edit.

### 15.7 What §F still does not do

- **Wrap around objects** (§7.29 #23). The control is there and says so.
- **Pouring an existing text object into a shape.** The door the guide gives
  for shape text is the tool on the shape (§15.8); converting a frame story
  into a shape story afterwards is not a command here.
- **Vertical alignment inside a shape** (§7.29 #22) and **Grow frame** on one —
  both are frame controls and §15.8 says why neither can mean anything against
  an outline.
- **Numbered lists** draw the bullet kinds but no numeral.
- **Text styles** (Format ▸ Text Style) — there is no named-style mechanism yet;
  it belongs with graphic styles in §H.
- **Pasting formatted text** from another application. Ctrl+V takes plain text,
  which is said out loud rather than dropping formatting silently.
- **Text as a clipping shape**, and effects on text, which wait on §H.

### 15.8 Shape text: the container is read, not taken

The guide's third kind of text (p. 61): the words pour into a shape's outline
instead of a box, "where shape and flow contribute to the overall layout". The
door is the one it gives — select the shape, take the Artistic Text tool, click
it and type — and there is no new control, because there was none to copy.

The one decision worth recording is **who owns the geometry**. Text on a path
*consumes* its curve (§15.4): the curve becomes the text node's own `cmds`, and
the object you drew is gone, which is right there because a baseline is not
artwork. A shape-text container is the opposite — it keeps its fill, its stroke
and its nodes, and it is the thing the reader sees — so consuming it is not
available, and copying its outline into the text node would be two geometries
to keep in step. So `TextBody::shape` is **the container's id**, and
`TextLayout::container()` maps that object's outline into the text's own local
space through both world transforms, every layout, with nothing cached.

Five things fall out of that and none of them is code:

- **Editing the shape reflows the text**, whether it is a node drag, a resize,
  a boolean operation or Convert to Curves — they all change the one outline
  the layout reads.
- **Moving the shape moves the text.** The outline arrives in the text's space
  through `inverse(world(text)) · world(shape)`, so where the container goes,
  its words go. The other direction is the honest cost: moving a shape-text
  object *on its own* moves nothing you can see, which is why a pointer click
  that lands on shape text selects the container instead (Alt+click still picks
  the exact object under the pointer, and the Layers panel still lists both).
- **Deleting the shape does not delete the text.** With no container to read, a
  shape-text node lays out in its own `w × h` — the box the container was
  measured into when the text was poured in — so it degrades to a frame rather
  than vanishing or dangling. `Jai::read` drops a `shape` that does not resolve
  and says so, the same treatment a text chain link gets.
- **Nothing downstream changed.** A text node's outline is still its glyphs
  (§15.5), so the fill, the gradient, the stroke, the effects, Convert to
  Curves, SVG's real `<text>`, EPS, PDF, the printer and hit-testing needed no
  shape-text case at all.
- **A copy of a pair is a pair.** Duplicate, Paste, Paste in Place and
  duplicating a layer or a page give the copies fresh ids and then re-point the
  text references *inside the copied set* at each other (`relinkTextRefs`), so
  a shape duplicated with its text does not leave the duplicate's words inside
  the original's outline. A reference out of the set is left pointing where it
  pointed. The frame chain had the same hole and is fixed by the same pass.

**The line breaking is a scanline.** For each line, `layoutLinear` asks the
outline what it leaves at that height: the crossings of a horizontal line
against the flattened subpaths, paired by the path's own fill rule into spans,
intersected over rows two document pixels apart across the **whole** line's
band, and the widest run of what survives — inset on both sides — is that
line's measure. `QTextLine::setLineWidth` then breaks to it, which is why one
`QTextLayout` can set a paragraph whose every line has a different width.

- The band is measured over a line's full height rather than at its baseline,
  so an ascender or a descender cannot leave the outline.
- Its height is the paragraph's **tallest** font, not the line's own, because
  the measure has to be decided before the line is broken. Conservative in the
  same direction: a mixed-size paragraph gets slightly narrower lines, never
  wider ones.
- **A band too narrow to set a word in is skipped**, and `y` drops by a quarter
  of a line until one fits. That is what pours text into a triangle instead of
  stopping at its apex, and it is the whole of "flow".
- The widest run, not every run: text does not split into two columns either
  side of a hole. A ring reads as a shape with one measure per height.
- Vertical alignment (§7.29 #22) is a frame control. Moving a block down inside
  a shape would move every line into a band of a different width, so the block
  that was measured is not the block you would get; the same argument makes
  **Grow frame** a frame control, since growing a container would be an edit to
  somebody else's object. **Shrink to fit** works, because it is a layout
  decision like anywhere else.

**Overflow and the chain are the frame's.** A shape that cannot hold the whole
story reports it and shows the badge of §12.4 at its outline's bottom-right,
and Link Frames chains a shape to a frame or a frame to a shape — the guide's
own "overflowed shape text" (p. 62). The chain never needed to know which
geometry a link has, so it did not learn.

---

## 16. Pictures and raster

Section G. A placed photograph, the two things that cut it down (crop and
cutout), and the filter stack that colours it. The whole section rests on one
rule, and every decision below is a consequence of it:

> **Nothing ever writes to the source pixels.** A crop, a cutout mask and a
> filter stack are stored as instructions *over* the original bytes. That is
> what makes them reversible after a save and a reopen rather than only inside
> one session's undo stack — and it is why the studios can have a Reset that
> genuinely resets.

The price is paid at paint time: the stack has to be re-run to know what the
picture looks like. §16.6 is how that is made affordable.

### 16.1 The model

A picture is a `Node` of type `Picture`. Its frame on the page is the node's
`w` × `h`, exactly like a rect's, which is the reason every transform,
alignment, distribution, layer and page operation in the application already
works on one — none of them was changed for section G.

`Doc::Picture` holds only what is particular to a raster:

| | |
| --- | --- |
| `linked`, `source` | a linked picture reads `source` at paint time, so editing the file on disk updates the drawing. An embedded one carries its bytes in the document and keeps `source` for the Images strip and for Replace. |
| `asset` | key into `Document::assets` for an embedded picture's encoded bytes. |
| `pixelSize`, `dpi` | the source's own dimensions. `naturalSize()` resolves them into document pixels, which is what "insert at 100%" has to mean for a photograph. |
| `crop` | the part of the source that shows, in **image units**: `(0,0)-(1,1)` is all of it. |
| `feather` | §7.20 #3, in document pixels. The crop edge fades out over this distance. |
| `mask` | the Cutout studio's result: an alpha mask over the **source**, as an asset key. |
| `clone` | the clone brush's dabs, over the **source** and before everything else. §16.5's second half. |
| `filters` | the Photo Filters stack, in application order. |

Two of those are worth their own paragraph.

**`crop` is in image units, and cropping composes.** `Editor::cropSelection`
maps the dragged rectangle into the picture's *own* frame — through the inverse
world transform, so a rotated photograph crops along its own edges rather than
along the screen's — then narrows `crop` as a sub-rectangle of the old one and
moves `w`, `h` and the transform's translation to match. Composing rather than
replacing is what lets a crop be cropped again; moving the translation to where
the kept pixels already were is what stops a crop from looking like a move.
`releaseCrop` inverts it by dividing the frame back out, so the kept part does
not shift.

**`mask` is over the source, not over the crop.** Cropping after a cutout
therefore does not invalidate it, and the two can be applied in either order.

### 16.2 Assets are content-addressed

`Document::assets` is a `QMap<QString, QByteArray>` keyed by a hash of the bytes
themselves. Content-addressed for two reasons, and both of them matter in
practice:

- placing one photograph twice stores it once;
- an undo snapshot of a drawing full of photographs copies a map of **shared**
  `QByteArray`s rather than the pixels. The command stack is snapshot-based
  (§4), so without this a 20-megapixel import would have made every subsequent
  edit cost 80 MB.

`collectAssets()` drops assets nothing references. It runs **on save, not on
every edit** — an undone delete has to be able to bring its pixels back.

### 16.3 Clip is not crop

`Node::clip` is a local-space outline the node is drawn through, empty for none.
It applies to any node, including a group, and it changes no geometry at all.

That is the whole of the Crop tool's two modes (§7.20 #1):

| | Crop to Shape | Clip to Shape |
| --- | --- | --- |
| What it edits | the picture's own `crop`, plus `w`, `h` and the translation | `clip` only |
| What it works on | a picture | anything, picture or not |
| Reversible by | Release Crop | Release Crop |
| Geometry after | smaller | **byte-identical** |

A test asserts that last row exactly rather than approximately, because "live"
is precisely the claim that the object was not touched.

### 16.4 The filter stack

`Doc::Filter` stores a filter's `id`, whether it is `enabled`, and **only the
parameters that differ from the declared default** — `Filter::param()` falls
back to `Raster::defaultParam`, so a stack written by an older build reads
complete. The parameter map is a `QMap`, not a `QHash`: the `.jai` writer
iterates it, and a reproducible file needs a deterministic order.

Filters are **declared**, not coded into the UI: `Raster::filters()` returns a
table of `Decl`s, each with its group, label and `Param` list, and the studio's
control stack is generated from it. Adding a filter adds its controls with no
interface code — the same move as the context toolbar being generated from §7.

Gradient-mask blending (a filter that fades in across the picture instead of
applying flat) stores its axis in the picture's own bounding-box units, exactly
like a gradient's (§13). So it survives a crop, a resize and a rotation with
nothing to recompute.

### 16.5 The cutout

`Raster::cutoutMask` floods out from the keep and discard dabs by colour
similarity. Two decisions in it are not obvious and both were chosen
deliberately:

- **Every dab is seeded before the flood runs**, rather than one stroke being
  grown at a time. Where a keep run and a discard run meet they then stop at
  each other, instead of whichever ran first taking the whole region.
- **Pixels neither run reached stay opaque.** One discard stroke therefore
  removes a background and leaves everything else, which is the way round that
  makes a single stroke useful.

The studio's Output Type picks what is stored, and the two options are not a
quality setting:

- *Alpha-edged* stores the mask as an asset and sets `Picture::mask`.
- *Vector-cropped* traces the mask's edge (§17, with the B/W profile and no
  smoothing to speak of — this is a cut line, not a drawing) and stores it as
  `Node::clip`. The edge is then editable with the Node tool.

**The clone brush is dabs, not pixels.** g. 121 lists it beside red-eye and
spot repair as a *retouch* tool, and retouching is the one thing in section G
that would normally have to break the rule at the top of this chapter: it edits
pixels rather than a description of an edit. It does not break it here.
`Doc::CloneDab` is four numbers — a disc of `radius` lifted from `from` and laid
down at `to`, in the source image's own pixels, at `opacity` — and
`Picture::clone` is a list of them that `Raster::applyClone` replays over the
source before the mask and the crop. The photograph is therefore untouched byte
for byte, Clear Clone genuinely clears, and a clone painted last week is still
editable after a save and a reopen. Three consequences worth stating:

- **Every dab samples the unretouched source**, not the pixels the dabs before
  it left behind. Sampling the running result would make the list
  order-dependent in a way the file cannot express, and cloning over your own
  clone is not what the tool is for.
- **A dab has a soft edge** — hard to half the radius, then a smooth ramp out.
  A hard-edged clone leaves a visible disc outline, which is the one thing a
  retouch tool must not do.
- **The stream is thinned where the dabs are made**, at a third of a radius,
  because the dabs are stored: how often one is laid down is the size of this
  feature in the file, and a slow drag across a photograph would otherwise
  write thousands of them.

A dab whose source disc falls outside the image is skipped pixel by pixel
rather than clamped — clamping would smear the edge row across the dab and look
like a bug. `Picture::digest()` includes the dabs, so two copies of one
photograph that differ only in their retouch do not share a cache entry.

**Red-eye and Spot-repair are the same bargain.** g. 121's retouching is exactly
three tools — "Red-eye tool, to remove red eye from a human subject;
Spot-repair tool, to remove blemishes from human skin and material surfaces;
Clone Selection Tool, to erase objects from a photo or to repair damage like
scratches, marks and tears" — and all three are now in, as `Doc::RetouchDab`
replayed by `Raster::applyRetouch` immediately after the clone dabs. A retouch
dab is a *kind*, a point, a radius and a strength; nothing else about either tool
is stored, because nothing else about either tool is an instruction.

- **Red-eye only touches pixels that are actually red.** Inside the disc it asks
  whether red dominates both other channels by a margin, and only then pulls the
  red channel down to the green/blue average. The test is what makes the tool
  usable at all: a brush that desaturated everything it touched would take the
  eyelashes and the skin with the pupil, so the radius can be sloppy — which is
  how a one-click retouch tool has to behave. A dab that finds no red leaves the
  photograph alone, and says so in the footer rather than looking as if it
  worked.
- **Spot-repair fills from the ring around the dab.** The mean colour of the
  annulus just outside the radius is blended into the interior with the same
  soft edge the clone dab has. That is the honest description of what the tool
  does to a blemish — it *removes* local detail and replaces it with the skin or
  the surface around it — and it is why there is no source to pick: the "from"
  of a spot repair is the neighbourhood, which is the whole difference between
  it and the clone brush.
- **These two sample the running image, where a clone dab samples the
  snapshot**, and the difference is deliberate rather than an inconsistency. A
  clone dab's source can lie inside what earlier dabs already painted, so
  sampling the running result would make the stored list order-dependent in a
  way the file cannot express. A spot repair's source is the ring *outside* the
  disc it is about to fill, so two overlapping dabs chain the way a person
  dragging across a blemish expects, and a red-eye dab reads only the pixel it
  is recolouring.

### 16.6 Caching, and what is derived

Three things are **derived, not stored**, for the same reason node types and
text overflow are (§12.1, §15.1): state that is computed cannot go stale.

- the processed pixels — source, clone dabs, retouch dabs, mask, crop, feather
  and the enabled filters, in that order;
- the natural size, from `pixelSize` and `dpi`;
- a picture's hit-test outline, which is just its frame.

`Raster::processed()` is called once per picture per paint, so it keys a small
LRU cache on `Picture::digest()` — a hash of everything that changes the
pixels. `digest()` deliberately **excludes the frame size**, so scaling a
picture on the page does not re-run its filter stack; the scale is applied by
the painter. The consequence to know about: a parameter drag in the studio
re-runs the stack, which is the point, and panning does not.

### 16.7 In the files

**`.jai`.** Assets are separate zip entries under `assets/<key>`, not base64
inside `document.json` — so unzipping a drawing gets the original photographs
back as files. The reader takes assets from the zip entries themselves rather
than from an index, which means an entry added by hand is picked up and a
stale index cannot disagree with the archive. Picture state is a `picture`
object on the node, and every field is omitted at its default: an uncropped,
unmasked, unfiltered, unretouched picture writes three keys. Clone dabs are
written as **flat arrays of six numbers**, not an object each: a clone stroke is
hundreds of dabs, and an object per dab would be most of the file for a feature
that is a list of points. A dab that does not read as six numbers is dropped
rather than guessed at. Retouch dabs are the same shape with a name in front —
`["red-eye", x, y, radius, strength]` — because which of the two tools laid a
dab down is the one thing about it that is not a number, and a dab whose name is
neither of the two is dropped for the reason a six-number dab that is five
numbers is.

**SVG out.** A picture becomes an `<image>` carrying the **processed** pixels
as a data URI, not the source. SVG has no way to express our filter stack, and
a reader that ignored it would show a different picture from the one on the
page. A linked picture writes its path instead, which is the one case where
SVG's model and ours agree.

**SVG in.** `href` and `xlink:href`, the same two spellings as a gradient's and
for the same reason — SVG 2 says one, everything written before it says the
other, and a namespace-aware reader only answers to the second by its namespace
URI.

### 16.8 Convert to Picture

`Format ▸ Convert to Picture` flattens the selection to an embedded raster in
the same box the shape occupied. It renders at **2×** and stores the pixel size,
which is the one decision worth pinning down: a 1:1 flatten looks soft the
moment you zoom to 200%.

### 16.9 What §G still does not do

- **Per-layer and per-page picture resolution** on export — everything exports
  at the document's own scale.

---

## 17. AutoTrace

Bitmap to editable vectors. One pipeline, and §13's three profiles differ only
in how its first stage reduces the image and how hard the last two smooth:

1. **Reduce** to a small set of flat colours — a luminance threshold for B/W, a
   median-cut palette for Logo and Photo. Photo blurs first, so a noisy
   photograph does not become ten thousand islands.
2. **Trace** each colour's region boundaries by marching squares. Every
   boundary is walked on the lattice *between* pixels rather than through their
   centres, which is what leaves no gaps between neighbouring regions — the
   failure mode that makes a traced logo show the page through its own seams.
3. **Simplify** each polygon with Douglas–Peucker, so a 4,000-point staircase
   becomes a few dozen corners.
4. **Fit** curves through what is left, with the same fitter the Pencil uses.
   That is why a traced edge is editable with the Node tool and looks like
   something that was drawn.

`cornerAngle` is the parameter that earns its place: a vertex turning by more
than it is treated as a **corner** and fitted as one rather than smoothed
through. Without it the right angles of a rectangular region come out rounded
and the traced shape bulges past the pixels it came from.

Regions are emitted **largest first**, so a background sits behind the detail it
surrounds with no z-order pass. `Trace::node()` returns them as one group sized
to the picture's frame and carrying the picture's own transform, so the result
lands over the photograph it came from even when that photograph is rotated.

Nothing is traced until Trace is pressed. Tracing a photograph is seconds of
work, so it does not happen on every slider move; the studio says so in its
footer, and a test asserts the result is empty before the button is used.

---

## 18. Three widget traps this build has already paid for

Not format rules — Qt ones. Each of these cost a debugging session, and each is
the kind of thing that comes back the next time somebody adds a control.

### 18.1 A per-item font in an item view costs a font engine per item

`QListView` asks the delegate for a size hint **per item**, and a distinct
`QFont` per item means a distinct font engine per item. The Font drop sets
`Qt::FontRole` on every family so each name previews in its own face, which is
the one thing that makes a font list usable — and on a machine with 746
families, laying that view out ran `FT_New_Face` 746 times.

That is not a one-off cost at startup. Re-parenting a widget re-resolves its
font, which sends `QEvent::FontChange`, which relayouts the item view — and
`ContextBar::clear()` re-parents every control on every row rebuild. So
*leaving a text tool* re-loaded every font on the machine. Six row swaps took
36 seconds; with `setUniformItemSizes(true)` they take about 40ms, because the
view then asks for one size hint and only the visible rows ever load a face.

The trade is that a family taller than the first one is clipped rather than
growing its row. Every preview is set to the same point size, so the spread is
small, and the alternative is a freeze.

**Rule:** a view whose items carry their own fonts gets uniform item sizes.

### 18.2 Do not delete an item inside its own notification

`QTreeWidgetItem::setCheckState` calls `setData`, which emits `dataChanged` and
therefore `QTreeWidget::itemChanged` — and `setData` is **not finished** when
that emission returns. Acting on `itemChanged` changed the document, which
synced the panel, which called `LayerTree::setPage`, whose `clear()` freed the
very row that was still inside `setData`. The application then died on the way
out of a visibility tick.

It only *faulted* when the allocator reused the block in time, so it presented
as a flake — five runs in eight — and it was invisible to AddressSanitizer,
because both the free and the bad read happen inside the system
`libQt6Widgets.so`, which is not instrumented, and ASAN's quarantine keeps the
block mapped so it does not fault either. What found it was a counter:
`LayerTree::reentrantRebuilds()` increments when `setPage` is entered while one
of its own items is mid-`setData`, and the test asserts it stays 0. That turns
a 5-in-8 crash into a deterministic named failure.

The remedy is the one `ContextBar::clear()` already documents for a button that
changes the selection from its own `clicked()`: **read the row, then emit
queued**, so the stack has unwound before anything can delete it. `LayerTree`,
`ObjectTree` and `PageList` all do this.

**Rule:** if a signal's handler can rebuild the thing that emitted it, the
emission is queued.

### 18.3 A checkable menu item over document state has to be read back

`CanvasView::showGrid()` is backed by `doc().grid.visible` — the grid lives in
the **document**, so it is saved, and undo moves it. The View menu's checkable
items were set once from a hard-coded initial value and never read back, so a
new document, an opened file or an undo past the change left the tick saying one
thing and the document doing another, and the next click appeared to do nothing.
`MainWindow::syncViewToggles()` now reflects the document-backed ones — Grid and
the four Snap items — on every `Editor::changed`, with signals blocked so
reflecting a value cannot write it back or push an undo entry for a tick nobody
clicked. The widget-backed ones (rulers, hint bar, margins, guides) are owned by
the window and need no sync.

**Rule:** a control's state has exactly one home. If that home is the document,
the control is a view of it and has to be refreshed like one.

---

## 19. Effects

FEATURE-PARITY §H, UI-SPEC §7.31. `app/src/doc/Effects.{h,cpp}`.

An object carries `QVector<Fx::Effect> effects`, applied in order, bottom of the
list first. Nothing is ever baked into the geometry or the pixels: the stack is
run on the way to the screen on every repaint. That is what makes "live,
re-editable, reorderable" true rather than aspirational — switching an effect
off restores *exactly* the artwork that was underneath it, byte for byte, and
reordering two effects is `QVector::move`.

### 19.1 Parameters are a schema, not fields

Each kind declares its parameters — key, label, range, default, suffix, and
whether the value is a length — and an `Effect` carries a **sparse map** of
only the ones that differ from their default.

Three things follow, and they are the reason for the design:

- **The UI is generated.** The Filter Effects dialog's parameter pane and
  §7.31's three Parameter sliders are built from `Fx::schema()`. Adding a kind
  in `Effects.cpp` puts it in the dialog, in the row, in the file format and in
  the style library with no widget code to write.
- **A range cannot disagree with its slider**, because there is one statement
  of it. `Effect::set()` is the only way in and it clamps, so a corrupt file, a
  wild drag or an arithmetic slip cannot reach the renderer with a blur radius
  of ten thousand and freeze the window.
- **Forward compatibility is per parameter.** A file written by a later build
  loses only the parameters this one has never heard of, not the whole effect.
  An effect of an unknown *kind* is dropped with a warning that names it.

`isLength` is the load-bearing column. A parameter marked true is a document
length and is multiplied by the render scale; one in degrees or per cent is not.
Get it wrong and a shadow stops scaling with its object — which looks like the
shadow detaching as you zoom, and is invisible to any test that renders at 1:1.

### 19.2 The thirteen kinds

Twelve 2D (g. 128) and one 3D (g. 129).

| Kind | Built from |
| --- | --- |
| Drop Shadow | blurred alpha, offset, tinted — plus Contour and Intensity, which are g. 128's "contoured" and "variable intensity" |
| Inner Shadow | the *inverse* alpha, offset, blurred, clipped back to the object |
| Outer Glow / Inner Glow | the same pair with no offset and a gain |
| Bevel | a height map from the distance field, lit |
| Emboss | the same lighting over a flattened fill — that is the whole difference |
| Blur | the box-blur primitive |
| Feather | the distance field as an alpha ramp, with Cutoff and a directional Gradient |
| Outline | the distance field thresholded at the width |
| Colour Fill | the colour at the object's own alpha |
| Reflection | the layer mirrored about its bottom edge, faded, optionally rippled |
| Trail | N offset copies with falling opacity (g. 128's Trail) |
| 3D | one shaded height map with a bevel profile, lighting, texture and pattern depth — g. 129's four knobs are four knobs on one surface, not four passes |

The 3D effect is deliberately one kind rather than four. Lighting, bevel
profile, texture and pattern depth all perturb or shade the same height field;
splitting them would mean four passes that each rebuild it and then fight over
the result.

### 19.3 Two primitives, and why they are exact

Everything above is built from two:

- **`Fx::blur`** — a separable three-pass box blur with the standard Gaussian
  decomposition, over all four premultiplied channels. O(pixels), not
  O(pixels × radius). It conserves ink and holds its centre; a half-pixel drift
  per pass is what makes a shadow crawl.
- **`Fx::distanceField`** — an exact signed Euclidean distance field
  (Felzenszwalb's separable squared-distance transform), negative inside.

The distance field is exact on purpose. The cheap substitute — blur the alpha
and threshold it — gives Outline a width that depends on the shape's curvature
and gives Bevel a height map that bands. A separable *max* is cheaper still and
gives a square outline on a round shape. Being exact here is what makes
Outline, Feather, Bevel and 3D all one mechanism.

### 19.4 How the renderer applies a stack

`Scene::paintEffects` is one wrapper, not a change to every paint call:

1. the node's painted local bounds — geometry **plus** stroke and arrowheads;
2. `Fx::padding(stack, size)`, in document units, generous by design: a shadow
   clipped by its own layer is a visible defect, an over-wide layer only costs
   memory. Reflection is the one effect whose reach depends on the object's own
   height, which is why padding takes the size;
3. rasterise the node *without* its effects into that padded layer, in device
   pixels;
4. run the stack at a scale of (the object's world scale × the device pixel
   ratio), so a 6px shadow is 6 document pixels at any zoom and crisp on a 2×
   display;
5. composite the result back in base space at the object's own opacity — the
   whole composite, so a half-transparent object fades *with* its shadow rather
   than showing the shadow through itself.

Two decisions worth stating:

- **Hit-testing ignores effects.** You grab the object, never its shadow. A
  30px glow that could be clicked would put a dead zone round every object in
  the drawing.
- **An effect on a group belongs to the group.** This is the one appearance
  edit that deliberately does *not* reach a group's leaves: a drop shadow on a
  group is one shadow cast by the whole group, not one per child. Everything
  else in `Editor` goes through `styleSelection()`, which recurses; effects and
  styles go through `mutateSelectedTop()`, which does not.

### 19.5 Scale effects

The renderer multiplies an effect length by the object's world scale, so a
resize scales the shadow **whether or not you asked**. That makes §E's "scale
effects" option the inverse of the line-weight one: on is free, off is the
branch with work to do, and it divides the stack's length parameters back out
inside the same undo entry as the resize.

### 19.6 Known soft spots

- **SVG export is partial, and says so.** Five kinds map — Blur →
  `feGaussianBlur`, Drop Shadow and Outer Glow → `feDropShadow`, Colour Fill →
  `feFlood`/`feComposite`/`feMerge`, Outline → `feMorphology` with a *square*
  kernel, which is an approximation of our round one. The other eight are left
  out and named in the export's warnings. An effect silently missing from an
  export is the kind of thing nobody notices until the printer has run.
- **A big effect at a deep zoom can ask for a layer the machine will not
  allocate.** Past 64 megapixels the object is drawn without its effects:
  wrong, but the kind of wrong you can see and recover from, which a failed
  allocation is not.
- **One of each kind per object.** Two drop shadows is a thing somebody might
  want one day; it is also the most likely way to add one by accident, and the
  stack list cannot tell them apart.
- **PNG export goes through the same scene walk**, so effects are in it — but
  at the export's scale, which means a 300dpi export runs every stack at ~3×
  and is correspondingly slower.
- The 3D effect's texture is value noise, not a loadable pattern; g. 129's
  texture *library* is not in.

### 19.7 Contours

Tools ▸ Create Contour… (g. 78) is in `Editor::createContour`, and it is *not*
an effect: it makes real objects you can then select, move and colour, which is
what the guide says it is for. Three entry points — the Tools menu, §8's
curve/shape overlay and the Arrange panel — and all three run the one command,
the panel's by triggering the menu action rather than keeping a second copy.

**It is a vector offset, not the §19.3 distance field.** The distance field
works on a raster layer and would give back pixels; a contour has to be an
editable curve. So the offset is `QPainterPathStroker` with a width of twice
the distance, united with the outline (outside) or subtracted from it (inside).
That buys the guide's Join and Mitre settings exactly rather than
approximately, because they are the stroker's own. It inherits Qt's clipper,
so — as with the booleans in §12 — a curved outline comes back flattened.

Three decisions worth stating:

- **Stacking is forced, not a preference.** Outside contours go behind the
  original and inside ones in front, each tier ordered widest-furthest-away. A
  wider shape covers a narrower one, so any other order makes steps the user
  paid for invisible. Both directions are one loop in the source; the ordering
  is pinned by a test, having been wrong the first time.
- **The pen travels, the levels ramp, the effects do not.** Width, dash, caps,
  join, mitre and arrowheads are copied unchanged; the fill and stroke *colours*
  run the greyscale ramp below. An effect is sized for the object it was
  authored on, and a 20px bevel copied onto an outline 48px larger is a worse
  guess than no bevel.
- **Difference is relative by default.** Small/Medium/Large are 2%, 6% and 12%
  of the object's smaller side, so they mean the same thing visually on a 40px
  star and a 400px one. The dialog shows the resulting distance in px, because
  "Medium" is otherwise unguessable.

Text contours come free: a text node's `path()` is its glyph outline (§15.3),
so the contour follows the letters, counters and all, rather than the layout
box — checked by subpath count rather than claimed.

**The greyscale ramp is in, and it is not a setting.** The guide says the
copies "show with decreasing/increasing greyscale levels" (g. 4, g. 78) — that
is behaviour, not a control, which is why none of the dialog's five documented
settings governs colour and why adding a sixth would have been invention. Step
*i* of *n* takes the grey whose level is the inherited paint's own level moved
`i/n` of the way to white (Outside) or to black (Inside), applied to the fill
and the stroke alike:

- **The level comes off the object, not off a fixed ramp.** A contour on a dark
  shape starts dark and one on a pale shape starts pale, so the tier reads as a
  graduation away from *that* object rather than as the same grey wash on
  everything.
- **The outermost step really does reach the extreme** — white outside, black
  inside. There is no fudge factor holding it short, because any such factor
  would be a number the guide does not give; a tier that fades into white paper
  is what "decreasing greyscale levels" describes.
- **A gradient collapses to a solid** at its first stop's level. A tier of
  ramps is not a greyscale *level*, and the guide asks for a level.
- **`None` stays `None`.** A shape with no fill has nothing to grey, and giving
  it one would make a tier appear out of a selection you could see through.

Recolouring afterwards is the guide's own answer for anything else: its step 7
says the resulting objects are individually selectable so you can perform
"standard DrawPlus tasks, such as moving and colouring".

---

## 20. Graphic styles

UI-SPEC §10.3's Styles panel, Format ▸ Graphic Style. `app/src/doc/Styles.{h,cpp}`.

**A style is a recipe, not a link.** Applying one writes its fill, its stroke
and its effects onto the object and records the name in `Node::style`, and that
is all the link ever is.

Three things follow:

- **Detach Style clears one string** and changes nothing you can see. That is
  the honest implementation of a button whose label promises exactly that.
- **A drawing opened in a build with a different style library still looks
  right**, because the appearance is in the object, not in a table the file
  depends on.
- **Editing a styled object does not have to decide whether it is
  "overriding"** anything. There is no override; there is a name and some
  paint.

The three `sets` flags — fill, stroke, effects — are what make a style
composable: a Shadows style leaves the colour alone, a Textures style leaves
the effects alone. In the file the *presence of the key is the flag*, so the
two cannot disagree.

### 20.1 My Styles lives in the document

`Document::styles`, not application settings. Deliberately: a drawing you send
someone arrives with the styles it uses, and there is no hidden per-machine
state for a style to disappear into. A document cannot invent a ninth category
— whatever it says, its styles land in My Styles.

### 20.2 The panel's two sliders are not styles

Bevel & Emboss and Feather Edge are *adjustments*: each owns exactly one effect
in the object's stack, replacing it rather than adding a second, and 0 removes
it. So they compose with a style instead of overwriting one, and they are
reversible by dragging back to zero.

---

## 21. Animation

UI-SPEC §14's four document modes, §10.3's Frames, Storyboard, Easing, Actions
and Slides panels, §7.32's Presentation Camera and File ▸ Export ▸.
`app/src/doc/Anim.{h,cpp}`, `app/src/io/Gif.{h,cpp}`,
`app/src/io/AnimExport.{h,cpp}`.

### 21.1 A frame is a Page

`Document::mode` is one of Drawing, Stopframe, Keyframe and Presentation, and it
is a **lens on one document**, not four document types. In Stopframe mode the
pages *are* the frames; in Keyframe mode they *are* the keyframes.

That is the same move §14 made for master pages and §15 made for text on a
path, and it buys the same things:

- the renderer, the page thumbnails, the Layers panel and the file format all
  work on a frame with no second code path;
- switching mode discards nothing, which is what UI-SPEC §14 promises — it
  changes which panels are in the bottom dock and what the strip calls a page;
- Insert ▸ Frame, Insert ▸ Keyframe and the Frames panel's Insert/Clone/Delete
  are `Editor::addPage`, `duplicatePage` and `deletePage` under different
  labels, so they inherit undo rather than re-implementing it.

The cost, stated: a Stopframe frame carries a page's full furniture — its own
size, margins, guides and master assignment — and nothing stops two frames
being different sizes. Export renders every frame at the **first** frame's size
and says so in the hint when they differ, because a GIF has one canvas.

### 21.2 Time

`Page::duration` is milliseconds, 10–60000, per frame. There is no global frame
rate: a per-frame duration is strictly more general, and the Frames panel's
Duration spin is the only place it is set.

`Anim::totalDuration` sums the active list. `Document::animLoop` is what the
preview and the GIF's loop block carry.

### 21.3 Tweening

Keyframe mode interpolates between consecutive keyframes. Objects are matched
**by id**, which is the whole reason ids are allocated inside the command and
reclaimed by undo (§2): Run Forward copies an object into the next keyframe
*keeping its id*, and that copy is what makes it the same object to tween
against.

What interpolates, per matched pair:

| | |
| --- | --- |
| Position, Scale, Rotation, Skew | the transform, through `Geom::decompose` — never the raw matrix, so a 350° → 10° rotation goes the short way round and a scale never passes through zero |
| Colour | fill and stroke paint, per gradient stop, in sRGB |
| Transparency | `Node::opacity`, and each paint's alpha |
| Morph | path commands, point by point — only when both sides have the **same command structure**; otherwise the shape snaps at the end of the segment |

Everything else — a text body, a picture's pixels, an effect stack, the node
type — snaps. `Node::tween` off makes the object snap wholesale, which is the
Storyboard panel's per-object Tween toggle.

An object in one keyframe and not the next survives to the end of its segment
and then disappears: that is what "it is not in the next keyframe" means.

### 21.4 Easing

`Doc::Easing` is a cubic ramp in the unit square — two control points, like
CSS's `cubic-bezier` — plus the name of the preset that set them. `at(t)`
solves x for the given t by bisection and answers y; 24 iterations is well
inside a pixel and needs no curve inversion.

Easing is stored **per attribute, on the node at the start of the segment**:
`Node::easing` is a map keyed by the Easing panel's own attribute names —
Position, Morph, Scale, Rotation, Skew, Colour, Transparency. Two consequences
worth knowing: easing belongs to the *segment*, so the last keyframe's easing is
never read, and an attribute with no entry is linear rather than inheriting.

Bounce is not a cubic, so it is evaluated as a closed form rather than as
control points, and the panel shows its envelope read-only. A preset that
cannot be dragged is better than a preset that silently is not what it says.

### 21.5 Onion skinning is a view concern

`Document::onionSkin` and `onionPrev`/`onionNext` are document fields because
the Frames panel sets them and a saved animation should reopen the way you left
it — but nothing in the artwork changes. The canvas paints the neighbouring
frames through the same `Scene::paintPage` as the current one, under a reducing
opacity, before the live frame. They are never selectable and never exported:
`Anim::onionPlan` is asked by the canvas and by nothing else.

### 21.6 A slide is not a page

Presentation mode is the one place where the "it is a Page" move is wrong. A
slide is a **camera over the drawing** (g. 171): a rectangle, a hold, a
transition and a reveal. The drawing underneath all of them is one page, which
is the entire point of the mode — the reveal is what the camera does to the
objects already there.

So `Document::slides` is its own list, and `Slide::camera` is a document-space
rectangle snapped to the chosen ratio. Transitions are Cut, Fade, Pan and
Pan + Zoom; a Pan + Zoom between two slides is a `Viewport::fitRect` on each end
and a lerp between them, which is why the preview's motion matches the canvas's
own zoom exactly rather than approximately.

Reveal: All at once, Progressive (one top-level object per step, in stacking
order), Layer by layer. The reveal count is derived from the page, not stored.

### 21.7 Export

`AnimExport` renders frames through `Scene::paintPage`, so an exported frame is
the same walk as the screen (§9). Four writers:

| | |
| --- | --- |
| **Animated GIF** | `io/Gif.cpp` — ours. GIF89a, one global palette of up to 256 colours, LZW, a NETSCAPE loop block |
| **Image sequence** | `name-0001.png` … , one PNG per frame, zero-padded to the frame count |
| **Sprite sheet** | one PNG grid plus a JSON sidecar giving each frame's rect and duration |
| **Video** | MP4 (H.264) and WebM (VP9), through ffmpeg — §21.12 |

Three things the GIF encoder has to get right, all of which cost a test:

- **Delays are centiseconds.** A 10ms frame cannot be expressed. We round to
  the nearest centisecond and **carry the error into the next frame**, so a
  sequence of 25ms frames comes out 2, 3, 2, 3 … and a ten-frame animation is
  the right total length instead of 20% short.
- **Palette.** Up to 256 colours taken exactly when the frames have no more
  than that, and a 6×7×6 even cut with nearest-colour mapping when they do.
  Exact when it can be: a flat-colour drawing is the normal case here and it
  should come out bit-for-bit.
- **One frame is one LZW stream** with its own clear and end codes, the code
  size growing at 2^n and resetting on a clear. A decoder is unforgiving about
  all three.

### 21.8 In the files

`.jai` gains, all optional so an older file opens unchanged:

```
document.mode        "drawing" | "stopframe" | "keyframe" | "presentation"
document.anim        { loop, onionSkin, onionPrev, onionNext, defaultDuration }
document.slides      [ { id, name, page, camera:{x,y,w,h}, transition,
                         transitionMs, holdMs, reveal } ]
document.slideRatio  "16:9" | "4:3"
page.duration        ms, omitted when it is the 100ms default
node.tween           false only
node.easing          { "Position": { preset, c1:[x,y], c2:[x,y] }, … }
node.actions         [ { event, action, parameter } ]
node.keys            [ { ms, transform, opacity, w, h, rx, p1, p2,
                         commands, fill, stroke, easing } ]   (§21.11)
```

SVG carries none of it: one SVG is one frame, and an SVG export of an animation
exports the frame you are on. SMIL would express some of it and no drawing
application reads it back, so it is not worth the ambiguity.

### 21.9 Actions are stored, not played

The Actions panel's event/action/parameter triples live on the node and
round-trip through `.jai`, and **nothing fires them.** They were a Flash-era
export target; our GIF and sprite sheet have no event model to fire them into.
They are kept because dropping them would silently lose work from a drawing
that has them, and the panel says so.

### 21.10 What §I still does not do

- **Flash SWF export.** The format is dead and nothing can play it; the menu
  item says so.
- **Morph between different structures.** Two paths with different command
  counts snap rather than being resampled onto a common structure.
- **Progressive reveal inside a group.** Progressive steps top-level objects.
- **Stopframe onion skinning in colour.** Neighbouring frames are drawn at
  reduced opacity, not tinted red/green.
- **A per-object key in the last keyframe.** Keys belong to the segment that
  *leaves* the keyframe they are stored on, and the last keyframe has no
  segment — the same sentence §21.4 already says about easing, for the same
  reason.
- **Editing a key on the canvas.** A key is taken from the object's current
  pose and removed by the button beside it; there is no mode in which dragging
  the object edits the key instead of the keyframe. §21.11 says what the
  workflow is.

### 21.11 Per-object keyframes

A document keyframe is a Page (§21.1) and that does not change. What was
missing is a key for **one object** at a time no keyframe sits on, and
`Node::keys` is it:

```
ObjectKey { ms, t, opacity, w, h, rx, p1, p2, cmds, fill, stroke, easing }
```

Three decisions carry the whole feature:

- **`ms` is an offset into the segment that starts at the keyframe the node
  lives on**, not an absolute time on the document's clock. Easing is already
  framed that way, and it is what keeps a key under the pose it was set for
  when some *other* keyframe's duration is edited.
- **A key holds only what tweens** — exactly `Doc::mixNode`'s list, plus an
  easing map for the sub-segment leaving it. Not a node snapshot. Everything
  else (the text body, the picture's pixels, the effect stack, the children) is
  read off the live object, so editing an object after keying it does not
  resurrect the body it had when the key was taken. The one exception states
  itself: a key whose `cmds` no longer matches the object's point count is
  ignored for geometry and the outline snaps, which is what a structure
  mismatch already means in §21.3.
- **A key overrides the object's own attributes and nothing else.** The segment
  is still from keyframe to keyframe: `Anim::keyed` computes the whole-segment
  blend first — which is the answer for every unkeyed object, byte for byte —
  and then substitutes the object's own attributes from the sub-segment the time
  falls in. A group's **children** therefore still travel the whole segment,
  and a child with keys of its own recurses on the same clock rather than
  inheriting its parent's sub-segment. Tween off still snaps the object whole;
  the toggle is above the keys, not beside them.

The implicit keys matter: the keyframe at 0 and the next keyframe at the end of
the segment are both poses in the list, which is why **one** key is three poses
and not one, and why `Anim::keyed` with an empty key list is the old `blend`
unchanged.

`Anim::sampleTimes` is the other half, and it is an export concern: a key at
180ms with a 40ms sample grid falls between two frames, so the exporter samples
**the fps grid plus every key in the keyframe**. Without it the pose would be
in the preview and not in the file, which is the one failure mode a keyframe
exporter must not have. It costs one extra frame per key.

The workflow, stated plainly because it is the part that is clunky: Key Object
records the object **as it is now**. To send an object on a detour you move it,
press Key Object, and move it back to its keyframe pose — the key keeps the
pose you captured. There is no mode in which a canvas drag edits a key instead
of the keyframe, and inventing one would mean answering what the Node tool, the
Layers panel and the delete key do at a time no keyframe sits on.

### 21.12 Video

`AnimExport::video`. The frames are ours and the container is **ffmpeg's**:
`encoder()` looks at `GRAPHICARTIST_FFMPEG`, then `ffmpeg` beside our own
binary, then the PATH. No encoder is not an error state to paper over — the
dialog does not open and says why, because the alternative is a `.mp4` that is
not an MP4.

Four presets, two containers at two qualities each: H.264 in MP4 and VP9 in
WebM, both at a CRF rather than a bitrate — the frames here are flat vector
artwork and a bitrate chosen for one drawing is wrong for the next.

Two things it has to get right:

- **The frame grid.** Our frames have *per-frame durations* and a video has one
  rate, so `videoGrid` lays them on an fps grid **carrying the rounding error
  forward**, exactly as the GIF's centisecond delays do (§21.7). A 25ms frame
  at 25fps is 0.625 of an output frame: rounded on its own, every frame is
  either a whole one — 60% long — or nothing at all.
- **Even dimensions.** 4:2:0 wants them and a page is whatever size the drawing
  is, so an odd frame is **padded**, not cropped, and the result says so in a
  warning. Cropping would silently lose a row of artwork.

The frames go to a temporary directory as PNGs with a concat list that holds
each for one output frame; a frame held for two seconds is one file and fifty
list entries rather than fifty copies of the same picture.

---

## 22. Print, publish and share

UI-SPEC §13's fourth modal studio, the File menu's Print/PDF Preview…, Print…
and Publish PDF…, and the standard toolbar's Print and Publish PDF buttons
(g. 156–162). `app/src/io/Print.{h,cpp}`, `app/src/PrintUi.{h,cpp}`.

### 22.1 A sheet is a list of placements

The whole chapter stands on one structure:

```
Sheet     { places[], plate, label, tileRow, tileColumn }
Placement { page, rect, rotation }
```

A placement says "page *p*, drawn into this rect on the sheet, turned by this
much". Imposition, N-up, tiling, scale-to-fit and auto-rotation are then not
five features but five ways of building the same list, and `Print::sheets()` is
a **pure function** of the document and the options.

That is what makes the preview trustworthy. The Print/PDF Preview studio, the
live preview in the Print dialog, the PDF and the paper all call
`Print::sheets()` and then `Print::paintSheet()`; none of them has a layout of
its own to disagree with. The same move as §21.7's exporters sharing one
`Anim::` walk, for the same reason.

### 22.2 Range, then Include, then reverse — in that order

g. 160 stacks three narrowings and the order matters:

1. **Range** chooses pages: the entire drawing, the current page, a written
   list, or the pages the selection sits on.
2. **Include** keeps all, odd or even — counted in the *document's* page
   numbers, not in the range's positions, so "even sheets of 3-8" is 4, 6, 8.
3. **Reverse** flips what is left.

`parsePageList` reads g. 160's "1,3,5 or 2-5, or any combination" in the order
written, de-duplicated: `1,3,5,2-5` is 1, 3, 5, 2, 4. A backwards range is a
range read backwards (`5-2` → 5, 4, 3, 2). A page that is not in the document is
**named in the warnings and dropped**, never clamped — a typo that silently
prints page 1 is worse than one that says so.

Range ▸ Current Selection renders the page with everything but the selection
hidden, matched by id at any depth, so selecting one member of a group prints
that member. It is the same page through the same scene walk, not a second kind
of page.

### 22.3 Scale, fit and the turn

| Setting | What it does |
| --- | --- |
| Scale *n*% | the page's box at *n*%, centred in the printable area |
| Shrink to Fit | scales **down** only — a page that already fits is left at 100% |
| Scale to Fit | scales up or down until one axis touches the printable area |
| Auto Rotate | turns the placement 90° when the page's orientation is not the sheet's |

Auto-rotation asks one question — is the page's orientation the slot's? — and a
square page always answers yes, so it is never turned. The fit is computed
against the footprint *after* the turn, which is the only order that gives
landscape artwork the whole of a portrait sheet.

### 22.4 The imposition modes are ours

g. 158 says a mode is chosen from the Imposition toolbar and names "folded
books, booklets, and more" without listing them. So this set is **our choice**,
written down here rather than approximated from a screenshot:

- **None** — one page per sheet, the Scale field in charge.
- **N-up** — a rows × columns grid, pages in reading order, each page scaled to
  fill its slot.
- **Booklet** — saddle-stitch. The page count is padded to a multiple of four
  with blanks (not with repeats), and sheet *i* carries `(n−2i, 1+2i)` on its
  front and `(2+2i, n−1−2i)` on its back, outermost sheet first. Eight pages
  therefore print 8|1, 2|7, 6|3, 4|5.
- **Quarter fold** — four panels on one side of one sheet. Page 1 is the front,
  bottom right; pages 2 and 3 sit above it rotated 180°; page 4 is bottom left.
  One fold up and one fold left brings 1, 2, 3, 4 out in order.

An imposition slot is **filled**, so the Scale field applies only when there is
one page on the sheet — a booklet with half-size pages on it is not a booklet.

### 22.5 Tiling

When a scaled page is bigger than the printable area, tiling carries it across
sheets instead of clipping it. The step is the printable area **less** the
overlap, so a 10mm overlap appears on both of the two sheets that meet at a
seam and the join can be trimmed or glued. Tiling and an imposition are two
answers to "what goes on one sheet", so the dialog lets only one of them be in
charge.

With tiling off, the part that does not fit is simply not printed, which is what
every other application does too.

### 22.6 Separations are a proof, and the ink rule they share with the PDF

g. 159's "separations basics". A plate is **one ink's coverage, rasterised**:
the composite sheet is rendered once and separated, so a plate cannot disagree
with the proof about what is on the page. Full coverage is drawn as black on
white, the way ink reads on a plate.

The conversion is `Print::inkOf`, and it is **the one place in this build where
RGB becomes ink**: the plates go through it, and so does a CMYK PDF profile
(§22.7). A plate and a published file that converted a colour differently would
be two answers to "how much cyan is there", and only one of them would be on
the paper.

The rule, in full — it is short, and the reason to write it down is that a
conversion nobody wrote down is one nobody can check:

| | |
| --- | --- |
| `K` | `1 − max(r,g,b)` — **maximum black generation** |
| `C`, `M`, `Y` | `(1−r−K)/(1−K)` and so on; all three are 0 when `K` is 1 |
| back again | `r = (1−C)(1−K)`, exact for every colour the rule produced |

Maximum black generation is the one decision in it that a press would notice: a
50% grey is `0/0/0/50` and not `50/50/50/0`, because a colour's black is
everything its three channels have in common. Alpha is not ink and is ignored —
transparency is a separate question, answered by flattening.

Qt's own `QColor::toCmyk` happens to compute the same four numbers, and a CMYK
PDF is written through Qt — so the suite reads the colour operands back out of
the published file and checks them against `inkOf` rather than assuming the two
will go on agreeing (`EngineTest::theCmykRuleIsStatedOnceAndTheSeparationsUseIt`
and `EngineTest::aCmykProfilePublishesCmykAndDoesNotClaimPdfX`, which reads the
file with **qpdf** and skips when there is none).

Said plainly: **there is no colour management anywhere in this.** No ICC
profile, no dot gain, no total-ink limit, no overprint, no spot colours and no
trapping. The rule is a statement about numbers, not a characterisation of a
press: it says which C, M, Y and K this build writes for a colour and nothing
at all about how they will look wet. A pure cyan rectangle lands on the cyan
plate and on none of the other three, which makes the plates a useful proof of
*where the ink goes* and not a file to send to a press.

And the document model is still RGB throughout (`Doc::Paint`): a CMYK **primary**
colour space (g. 161) — CMYK swatches, CMYK fields in the Colour panel, a
document that remembers it was authored in ink — is not implemented. What is
implemented is the conversion, at the one place the ink is laid down.

### 22.7 PDF profiles, and what "PDF/X" honestly means here

A `Print::Profile` is a **named set of options and nothing else** — compatibility
version, raster resolution, marks on, flatten on — so what a profile does is
readable in one struct instead of spread through the publisher.

| Profile | Compatibility | Colour | What else it does |
| --- | --- | --- | --- |
| Screen-ready | 1.6 | RGB | no marks, transparency live |
| Professional | 1.6 | RGB | marks on, transparency live |
| PDF/X-1a, PDF/X-1, PDF/X-3 | 1.4 | **CMYK** (§22.6) | marks on, transparency flattened |

**The three X profiles are PDF/X-shaped, not certified, and they say so** — in
the dialog under the drop-down, and again in the warnings after publishing. The
colour space half of that sentence is now **in**; the output intent is not, and
this section is the difference between the two.

#### What they do

- **Every colour in the file is an ink.** `QPdfWriter`'s colour model is set to
  CMYK, so fills, lines, the shadings a gradient becomes, the text and the page
  marks all go down as `DeviceCMYK` by §22.6's rule. The suite reads the
  operands back out with qpdf and checks them against `inkOf`.
- **A flattened page is CMYK pixels**, because Qt converts the colours it is
  given and leaves an image in the space it arrives in — so `paintSheet`
  converts the baked page to `Format_CMYK8888` itself. Without that line, the
  one page a profile rasterised would be the one page left in RGB.
- Transparency is flattened per page, the marks are on, and the file is PDF 1.4.
  Qt also writes `/TrimBox` on every page and `/Trapped /False` in the document
  information, both of which PDF/X wants and neither of which we had to add.

#### What is missing, and it is one thing with two halves

**No output intent.** PDF/X is identified by an `/OutputIntents` entry whose
`/DestOutputProfile` is an embedded CMYK ICC profile, plus `/GTS_PDFXVersion`
in the document information and the matching XMP packet. None of that is in the
file, and `EngineTest::aCmykProfilePublishesCmykAndDoesNotClaimPdfX` asserts
that it is **not** — because the day half an identification appears in here is
the day the file starts claiming a standard it does not meet. Two things stand
in the way, and only the second one is a coding job:

1. **There is no profile to embed, and the decision was to keep it that way
   for now.** `docs/CLEAN-ROOM.md` allows MIT / BSD / Apache-2.0 / ISC and
   nothing of unknown provenance; `docs/THIRD-PARTY.md` lists what is shipped,
   and no ICC profile is. The CMYK profile on this build machine is
   Ghostscript's `default_cmyk.icc`, which is AGPL and may not go in. Two ways
   out were put: a profile Jan points at and is content to redistribute (ECI's
   ISOcoated_v2, a FOGRA condition), or **one we generate**, the way the
   textures, the photo brushes and the icon set are generated — our own bytes,
   describing §22.6's rule rather than a press. **Deferred, deliberately, and
   this is the reason** (JAN-491): there is no press and no printer asking for
   one of these files, so a generated intent would name a printing condition
   that does not exist, and a printer colour-managing against a condition that
   does not exist manages against a fiction. A file that says "not certified"
   is true; a file carrying an invented intent is not, and the second is the
   worse thing to hand somebody. The deferral is also cheap to reverse: name a
   printer or a condition and the profile becomes a borrowed one, legitimately
   embeddable, and all that is left is point 2.
2. **Qt will not write the intent for these three profiles.** `QPdfWriter`
   writes an `/OutputIntents` dictionary only in `PdfVersion_X4`, which also
   writes a PDF 1.6 header and identifies the file as PDF/X-4 in XMP — and
   X-1, X-1a and X-3 are 1.4-based. So the identification Qt offers is the
   wrong one, and writing the right one means writing the intent dictionary,
   the ICC stream, the information key and the XMP packet into a PDF 1.4 file
   ourselves. That is a PDF *amender* over Qt's output — new objects and an
   updated catalogue appended as an incremental update — and not the whole
   writer this section used to say it needed.

**And pixels are not ink.** `usesPixels()` is the question: a placed picture,
one of §7.14's bitmap, pattern or plasma fills, or a §7.16 photo brush's tone.
Those are drawn through `QPainter` as images, and Qt converts colours and not
images, so they land in the file as RGB whatever the colour model says. A CMYK
profile **names the pages it happened to** in the job's warnings rather than
letting a prepress check find it. Fixing it properly is a conversion at the one
seam that does not exist yet — the renderer has no "paint in ink" mode, and
rasterising a whole page because there is a photograph on it would cost the
vectors around it their edges.

**And nothing here can say "certified" anyway.** A claim of conformance wants a
validator that is not us — the rule the GIF, the video and every picture format
already follow — and veraPDF needs a JRE this machine has not got. Installing
one was asked and declined for as long as this stays deferred (JAN-491): a
validator earns its keep against a claim somebody is making, and nobody here is
making one. qpdf is what there is: it says the file is well formed and it says
what is in it, and neither of those is a conformance statement.

**Flattening** is per page and only where it is needed: `usesTransparency()`
asks whether a page uses object opacity, a paint alpha, a transparency gradient,
an effect stack or a feathered or masked picture, and only such a page goes down
as one image at the profile's raster resolution. Everything else stays vector.
The pages it happened to are listed in `Result::flattened` and named in the hint
— flattening that is invisible is flattening that gets discovered in prepress.

### 22.8 Page marks

g. 157's "page marks when generating professional output", all drawn in the
margin so nothing lands on the artwork: crop marks 2mm clear of each placement's
corners, a ringed registration cross at the middle of each edge of the printable
area, a five-step tint bar, and an info line carrying the document's title and
the sheet's own label ("Sheet 2 of 6 · Cyan"). On a separation the marks are
drawn **in that ink**, because a registration mark that only appears on the
composite registers nothing.

### 22.9 Printing is the same job without a driver

`Print::printTo` takes an already-configured `QPrinter` and walks the same
sheets onto it. Two notes:

- The printer's page size is **set from the options**, not read back from the
  driver, so the sheet the job was laid out for is the sheet it is printed on.
- Uncollated copies are page-by-page (1,1,2,2,3,3) and collated ones are
  job-by-job; a driver only ever sees the order we send, so the order is ours to
  get right.

The printer drop-down always ends with **Print to File (PDF)**, which is the
only printer a build machine has and the reason the paper path is testable at
all: a `QPrinter` in PDF mode is a printer with no driver attached, so copies,
collation and every sheet go through exactly the code a real printer gets.

### 22.10 What §J still does not do

The rest of the chapter is elsewhere: Export as Picture is §23, and importing
PDF and EPS — which this list used to say was missing, and is not — is §39.

- **A CMYK document**, and **certified PDF/X**. The conversion and the CMYK PDF
  are in (§22.6, §22.7); what is not is a colour space the *document* can hold,
  an embedded output intent — deferred on purpose until there is a real
  printing condition to name, §22.7 — the pixels §22.7's last gap names, and a
  validator that is not us.
- **Print profiles (`.ppr`)** — g. 160's saved dialog settings. The window
  carries the last settings used, but nothing writes them to a file.
- **Double-sided printing and manual duplex** (g. 159's More Options). The
  booklet imposition produces the sheets; which way up they go back into the
  printer is left to the printer's own dialog.

---

## 23. Export as picture

File ▸ Export ▸ Picture… and g. 163–166's Export as Picture dialog.
`app/src/io/Picture.{h,cpp}`, `app/src/io/Eps.{h,cpp}`,
`app/src/ExportUi.{h,cpp}`.

### 23.1 One writer, eight formats

`PictureExport::write()` is the only way out. The thing a user is choosing in
that dialog *is* the format, and a dialog whose eight formats are wired to five
different code paths is a dialog where four of them are subtly wrong — a
different area, a different resolution, a different idea of transparency.

So the area, the resolution and the scene walk are decided once, and only the
last step differs: `QImage::save` for PNG, JPEG, TIFF and BMP, our own encoder
for GIF, `Svg::write` for SVG, `Eps::write` for EPS, and `QPdfWriter` for PDF.

### 23.2 The area

| Area | What it is |
| --- | --- |
| Page | the page box |
| All Pages | each page in turn — several files, except for PDF (§23.4) |
| Selected Objects | the selection's world bounds, with everything else on the page hidden |
| Selected Area | a rectangle in document pixels (g. 165's export region) |

Selected Objects with nothing selected is **refused**, not quietly turned into
the page: "export what I selected" and "export everything" are different
requests and one should not become the other.

### 23.3 The dpi and the pixel size are two views of one number

g. 164 step 2 offers both, and they are the same setting seen twice: 96dpi is
1:1 with document pixels, so a 400 × 300 area is 400 × 300 at 96, 800 × 600 at
192. The dialog moves one when you move the other rather than letting the two
disagree, and an explicit pixel size wins over the resolution when both are set.

There is a third view, and it is the only one that leaves the application:
**what the file says it is.** A raster export is stamped with the resolution it
was actually rendered at, worked out from the pixels written rather than from
the dpi field — so the Width and Height fields, where the user names no
resolution at all, come out labelled with the one they implied, each axis its
own.

This was wrong until JAN-207 found it from the other side. Nothing set it, so
every export carried Qt's `QImage` default of 96 dpi whatever had been asked
for, and a 300-dpi A4 page — the obvious thing to ask for when sending artwork
to print — claimed to be twenty-five inches wide. A raster file's resolution is
how every layout and print application decides how big to place it, so the
pixels were right and the file's statement about itself was not: §23.4's rule
about a file that claims one thing and contains another, arrived at from the
metadata side. The suite writes an A4 page at 96, 150 and 300 and reads each
back to check it is still A4.

### 23.4 Transparency, and the suffix that disagrees

The transparency tick applies to the formats that have an alpha channel — PNG,
TIFF, SVG. For JPEG, BMP, GIF, EPS and PDF it is **said rather than ignored**:
the warning names the format and the page colour goes in behind the artwork.

A file named `.bmp` exported with PNG chosen in the drop-down comes out as a
BMP, and the warning says so. A file that claims one format and contains
another is a worse outcome than a drop-down that was overruled.

### 23.5 GIF

Qt's GIF handler reads and does not write, so a still GIF goes through the same
LZW encoder §21.7's animation does, as a single frame with no delay. It is
therefore checked the same way: the suite reads our bytes back with **Qt's own
reader**, which shares no code with the encoder.

### 23.6 EPS is ours, and PostScript is honest about what it lacks

Qt dropped its PostScript paint engine, so `io/Eps` is a writer of our own.
Level 3, and the decisions worth writing down:

- **One `concat` at the top** maps document pixels to points (0.75pt each) and
  flips y, so every coordinate in the body is in document pixels and the file
  reads like the drawing it came from.
- **Curves are curves.** Qt gives a cubic as a `CurveTo` plus two data
  elements; PostScript takes all three points in one `curveto`.
- **Gradients are shadings**, not bands: a linear fill is `ShadingType 2` and a
  radial one `ShadingType 3`, with the stop list stitched into a
  `FunctionType 3` of linear legs. A conical gradient has no PostScript
  equivalent and is written as its first colour, and says so. An elliptical one
  becomes a circular shading, and says so.
- **Text comes out as outlines for free**, because a text node's `path()`
  already *is* its glyph outline (§15) — no font embedding, no missing-font
  problem, and the counters are counters because they are subpaths.
- **Pictures** go in as `/ASCII85Decode` RGB image data in the frame's own
  space, so the crop, the scale and any rotation come out right without a
  second calculation. A **warped** picture is pre-warped into one image at 2×
  document resolution first, because `concat` is affine and there is no way to
  say either kind of warp to PostScript — §29.11, and the warning names the
  resolution.
- **PostScript has no transparency at all.** An object with opacity, a paint
  alpha, a transparency gradient, a feathered picture or an effect stack is
  written opaque, and every one of those is named in the warnings. This is the
  one format where the gap is in the language rather than in our writer.
- **No `%%CreationDate`**, so the same drawing writes the same bytes — the rule
  §4 holds the `.jai` writer to, for the same reason.

### 23.7 The figure in the dialog is the file

g. 163 promises you can see "how much space it will take up" before saving. The
dialog therefore **encodes the picture** — into a `QBuffer` for the raster
formats, into a temporary file for PDF — and shows the byte count that comes
back. Debounced by 250ms so a dpi field is still usable, but never estimated
from a formula: the whole reason to show the number is that the formats differ
in ways a formula does not know.

### 23.8 The command line, and why it is not `--screenshot`

`app/src/io/ExportCommand.{h,cpp}`.

```
graphicartist --export out.png --dpi 300 design.jai
graphicartist --export out.svg design.jai
```

`--screenshot` renders the **window** — chrome, docks and all, at whatever size
the window happens to be. `--export` renders the **document**, through §23's
writer, and opens no window at all: it returns before `MainWindow` is
constructed, after the bundled typefaces are registered (a text object's
outline is laid out with real font metrics, so a face registered later is a
face the export substitutes). Headless under `QT_QPA_PLATFORM=offscreen`, as
`--screenshot` already is.

It exists for a caller that is not this application. `just a...
PAGEdesigner`'s last open parity line is placing a `.jai` as a linked picture,
and the alternative to this was a second copy of this renderer living in that
codebase — both projects' `docs/STACK.md` say one parser, one renderer, called
as a helper process, which is how PAGEdesigner already reads `.ppp` through
`tools/ppp-read.py`.

The decisions that follow from the caller being a *program* rather than a
person looking at a dialog:

- **The output's suffix is the only way a format is named**, so an absent or
  unknown one is refused rather than defaulted. `--export design.jai` writing
  a PNG called `.jai` is §23.4's "a file that claims one format and contains
  another" arrived at from the other direction.
- **Two failure codes, not one.** `2` is the request or the input — no file, a
  file that is not a drawing, a suffix that is not a format, a dpi or a page
  outside the range the dialog's own spin box offers. `3` is the output. A
  caller can act on the difference: "the file you gave me is not a drawing" is
  its user's problem and "I could not write that" is not.
- **Every message on stderr names the file it is about.** `Jai::load` says "No
  such file or directory", which names nothing; a caller reporting on a file it
  chose rather than one it is looking at needs the path, so the path goes in
  front.
- **`--dpi` on a vector format is a warning, not silence.** The file is right
  and the caller's idea of it is not, which is worth a line.
- **Always the page**, never §23.2's Selected Objects: that is a request about
  what is selected *now*, in a window, and there is no window here. `--page N`
  chooses which page; the default is the one the document was saved on.

### 23.9 What §23 does not do

- **The Export Overlay's own context row** (g. 166). The overlay itself is in:
  it is aimed on the page from the standard toolbar's Overlays control, and
  Selected Area reads the rectangle it put there (§34). What is not in is
  UI-SPEC §8's **Export overlay** row, or §9's on-canvas bar for it — Export
  Name, Export, Make Bitmap Fill and Make Vector Fill have nowhere to appear,
  because an overlay is chrome and not a selection. FEATURE-PARITY chapter J
  carries that as a box of its own. It used to be a sentence inside a ticked
  box, which is why nothing on the board moved when the overlay landed
  (JAN-359).
- **Image slices and hotspots** (g. 164 step 5) — there is no web-element model
  to export.
- **Dynamic Preview** (g. 163's "editing during preview").
- **PDF and EPS import.** Both are write-only here; the File ▸ Import ▸ items
  for them say so.
- **CMYK anywhere**, EPS included — see §22.6.
- **JPEG passthrough for placed photographs.** A placed JPEG is re-encoded as
  ASCII85 RGB in an EPS rather than carried as `/DCTDecode`, which makes the
  file larger than it needs to be.

---

## 24. Undo, and what counts as an edit

FEATURE-PARITY §K's first line is "undo/redo across **every** operation,
including panel edits and tool drags". §3 already said how undo works — a
snapshot of the document before and after, pushed as one `QUndoStack` command,
with `Editor::apply()` the only way in. What §K added is the evidence, and the
two things the evidence found.

### 24.1 Three kinds of change

The question "is this undoable" turns out to be the wrong question on its own.
The one that decides everything is **does this change the file**, because that
is what a person loses if the application is wrong about it.

| Kind | Example | Undo entry | Dirty |
| --- | --- | --- | --- |
| **An edit** | anything that changes the artwork, a page, a layer, a style, a slide's timing, the page size, the grid's spacing | one | yes |
| **An aid, or where you were** | whether the grid is *shown*, the snapping flags, the measurement units, the active page, the active layer, onion skinning | none | **yes** |
| **View state** | the zoom, the scroll, the current tool, Edit All Layers, the active slide | none | no |

The middle row is the defect §K found. Those fields are all written by
`Jai::write`, and every one of them was changed by a setter that bypassed
`apply()` — correctly, because Ctrl+Z after turning a page should undo your
last *edit*, not the turn. But the window asked `!undoStack()->isClean()` for
its dirty flag, so changing the units or turning on the grid changed the bytes
on disk while the title bar went on saying the document was clean. Close the
window and the change was gone, with no prompt.

The grid sits across the top two rows and `Editor` has two setters for that
reason. Whether it is **shown** is an aid, like the snapping flags beside it:
Ctrl+Z after turning it on should take back your last edit, not the switch. Its
**spacing and divisions** are not — they are the measurement the drawing is laid
out against and the step `Snapping::collect` moves by, so changing them moves
the next thing you drag, and `View ▸ Grid Spacing…`'s two fields are therefore
one entry called `Grid Spacing` (UI-SPEC §12.3, JAN-605).

`Editor::touch()` is the second source of dirtiness, and `isDirty()` is the
union. The bottom row is not dirtied *because* it is not written — which is
checked, not assumed: `setEditAllLayers` and `setActiveSlide` are in the census
as `Neither` precisely so that saving one of them in a future schema breaks a
test rather than losing someone's work.

### 24.2 One gesture, one entry

The second finding. A `slide` or a `spin` reports a **value**, not a gesture.
Dragging the Line panel's Mitre limit from 1 to 20 fires nineteen value
changes, and each one landed its own undo entry — nineteen whole-document
snapshots for one movement of one finger. With the stack limited to 200
entries, two slider drags evicted every real edit behind them.

`Editor::EditRun` is a scope guard naming the control that is currently being
moved; while it is alive, edits that did not bring their own merge key take the
run's name and collapse. Nothing has to say when a gesture *ends*, because
`QUndoStack` only ever merges with the command immediately before it: the
moment an edit arrives from anywhere else, the run is over. One consequence is
worth knowing — two separate turns of the same dial with *nothing at all* in
between are one entry, not two.

A run outranks a merge key a mutator minted for its own internal use.
`setPlacementSize` numbers each call so that the two halves of one resize merge
with each other; under a run, the run's name wins, which is what a spun W field
needs.

There is a second way to get one entry out of one gesture, and §12.1's guides
use it: **draw the drag yourself and tell the Editor once, at the end.** A
merge key collapses a run of edits into one entry, but the entry keeps the text
of the *first* of them — so a guide dragged live and then dropped off the page
would land one entry labelled `Move Guide` that had in fact deleted something,
and a drag that was abandoned would land an entry whose undo does nothing at
all. `CanvasView::setGuidePreview` holds the guide being dragged on screen
while the document still holds it where it was, and `moveGuide` or
`removeGuide` is called exactly once, on release. Which to prefer is decided by
whether the thing being dragged is already drawn for you: a slider's value has
to go through the model to be seen, so it merges, while a guide is one line the
canvas can draw itself.

The guides also carry the plainest case of the rule this section exists for.
`View ▸ Clear Guides` is **one** command on `Editor` and not a loop over
`removeGuide`, because a loop would be N entries for an action a person asked
for once — the same reasoning that gives §12.1's Guides Manager a single
`setGuides`, with the difference that here there is no dialog to make the point
obvious. And it does nothing at all on a page with no guides, rather than
landing an entry whose undo restores nothing: `apply()` would catch that on its
own, since it refuses a snapshot identical to the one before it, but
`clearGuides` answers `false` for it so the window can say why instead of
appearing to work (UI-SPEC §12.1, JAN-607).

### 24.3 The census

`EngineTest::everyOperationIsEitherUndoableOrSaysWhyNot` runs every mutating
entry point on `Editor` against a fixture with two pages, a master, two layers,
one of every editable node type, two linkable text frames, a slide, a guide and
a style. For each it compares `Jai::write` before and after and requires:

- no operation makes **two** entries;
- an `Undoable` one changes the file, makes exactly one entry, and undo
  restores the bytes **exactly**;
- a `DirtyOnly` one changes the file, makes no entry, and reports dirty;
- a `Neither` one changes no bytes and leaves the document clean.

Two things fall out of comparing the *file* rather than the document. It catches
a `Document::operator==` that has fallen behind its own fields, because
`apply()` uses that comparison to discard no-op edits — a field the comparison
cannot see is a field whose edit lands with no undo entry behind it. And it
needs no knowledge of what each operation means.

`tools/check-undo-coverage.mjs` fails the build when a public, non-const method
on `Editor` is in neither the census nor its own short exemption list, each
exemption carrying a reason. That is what makes "every operation" a claim rather
than a hope: a panel added next month cannot leak coverage by omission.

The granularity half is checked through the window instead, because it is a
property of the wiring and not of the Editor:
`ShellTest::aContinuousControlSweepIsOneUndoEntry` sweeps eight continuous
controls across the context toolbar, four Studio panels and the bottom dock,
eight changes each, and requires one entry that one undo takes all the way
back.

---

## 25. Preferences, autosave and recovery

Everything in this section is **ours**. The guide has nothing to say about a
preferences dialog, an autosave interval, a UI scale or a tablet curve — §K
lists them as "non-negotiables that are easy to forget", not as DrawPlus
behaviour — so there is no parity to measure against and every number below is
a decision. The point of writing them down is that a decision nobody recorded
becomes a mystery constant.

### 25.1 A preference is not document state

The units, the grid, the guides and the snapping flags live in the **document**,
because a drawing you send someone has to arrive measured the way you drew it.
What `Prefs::Settings` holds is the default a *new* document starts from.
Changing a preference therefore never reaches into a document that is already
open, and the Snapping and Units pages say so in as many words.

The split matters in one direction in particular: the View menu and the Pointer
row change the **document**, which is why §24.1 has them marking it dirty. A
build that let the Options dialog write those fields instead would have made
them silently per-machine, and a file would have opened measured differently
depending on who opened it.

### 25.2 The file

`AppConfigLocation/preferences.json`, overridable with
`GRAPHICARTIST_CONFIG_DIR` — which is what lets the suite run against a
temporary directory instead of the settings of whoever is running it. Written
through `QSaveFile`, so an interrupted write leaves yesterday's preferences
rather than half of today's.

`AppConfigLocation` is built by Qt out of the organization and application
names, so the 2026-12-02 rename **moved it** — preferences written before the
rename are still on disk under the old name and are not read. Nothing migrates
them, deliberately: a preferences file is six numbers and four flags with a
documented default for every one of them, and a migration path that runs once
is a code path that is never exercised again. Those two names are the one place
the application uses the ASCII spelling of its own name rather than the
display one, because this is a *directory*.

Reading is forgiving and **loud**: a key that is missing keeps its default, a
value out of range is clamped, and each correction is named in the `fixed` list
that `main()` prints. A 0-minute autosave would spin the timer and a ×9
interface would put the toolbars past the edge of the screen with no way back
to the dialog, so neither is honoured — but a value silently fixed is a value
the user sets again tomorrow, which is why nothing is corrected quietly.
`load(write(s)) == s` is a test, so a preference that gains a field and forgets
its serialisation fails the build instead of resetting itself on the next start.

**One field in here is not only ours.** The colour scheme's mode lives in
`~/.local/share/justapps/theme.json` — one file for all eight applications in
the collection — because Jan sets the scheme once and expects every "just a…"
window to follow (JAN-256). The `theme` key stays in `preferences.json` as that
file's shadow: where the shared file exists it wins, and where it does not — a
machine with no suite installed — the preference is the whole answer. So the
round-trip test is unaffected and nothing had to migrate. `--theme`, and the
suite's own `JUSTA_THEME`, override both for one run and pin the mode for it: an
override that the next write from another application could overturn is not an
override. And "Follow desktop" is read from a file that is not ours at all —
the desktop's own `~/.local/state/caelestia/scheme.json`, by the same table the
suite reads it with (`DESIGN-TOKENS.md` §3.9, JAN-311) — so the mode and the
colours behind it are both the collection's rather than this build's.
`graphicartist --paths` prints both files' locations alongside the config and
data roots, for the same reason it prints those.

### 25.3 What each page does, and what it cannot do

| Page | Settings | Applies |
| --- | --- | --- |
| Units | new-document unit, recent-file count, Startup Assistant | next document |
| Appearance | colour scheme: Follow desktop / Light / Dark | immediately |
| Snapping | the five `Doc::Snap` flags and the radius | next document |
| Autosave | on/off, 1–60 minutes | immediately |
| Tablet | pressure mode, range ×1–8, response curve 0.2–5 | next stroke |
| Performance | undo steps 10–1000, off-screen culling | see below |
| Accessibility | interface size ×0.75–2, high-contrast icons | next start |

Three of those are worth their own line, because each is a case of a setting
that *cannot* take effect where you would expect it to and says so rather than
appearing to work:

- **The interface size** multiplies every numeric design token (§25.7). Every
  widget in a window was sized when it was built, so changing the scale under a
  live window would move the regions and leave their contents behind. It is set
  once by `main()`, before any window exists.
- **High-contrast icons** are the same problem one level down: every button is
  holding a `QIcon` rendered with the tones that were in force when it was
  built.
- **The undo limit** is held by the `Editor` and pushed into `QUndoStack` the
  moment the stack is empty — now if it already is, otherwise at the next New
  or Open. `QUndoStack` accepts a limit only on an empty stack and *warns and
  ignores* otherwise, so dropping the number there would have meant a
  preference that worked on a fresh document and did nothing at all on the one
  you were drawing in.

The **Appearance** page is the one that is also somewhere else, and that is the
point of it: the colour scheme's real home is `View ▸ Appearance ▸` in the menu
bar (UI-SPEC §3), because a theme control reachable only through a dialog —
and, until JAN-253, only through the dialog's *Units* page — is a theme control
nobody finds. Both repaint the open window (`MainWindow::setTheme`); nothing
about the layout depends on the scheme, which is why this one can be taken live
where the interface size cannot (`DESIGN-TOKENS.md` §3.9).

It is also the one page whose setting leaves this application. Both faces write
the suite's shared `theme.json` as well as the `theme` preference, so a scheme
picked here moves the other seven; and `SuiteTheme::Follower` watches that file,
so a scheme picked in `just a... DRAWmaster` repaints this window without a
restart. "Immediately" in the table above therefore means in either direction.

### 25.4 The undo limit is a memory budget

An undo entry is a whole-document snapshot (§10), so the number of entries kept
is a memory decision and not a preference about history. That is why it is on
the Performance page rather than next to the recent-file count.

### 25.5 Pressure varies the width of each stroke, not along one

`Doc::Stroke` carries **one width per path**. A tapering stroke would have to be
a filled outline rather than a stroked curve — a different node, a different
hit test, a different thing to edit — so this build maps pen pressure to the
width of the stroke it is committing and says that in the dialog, rather than
shipping something that looks like a brush engine and is not one.

`CanvasView::tabletEvent` records the pressure of each point and hands the event
on, so Qt synthesises the mouse events the canvas already handles: one drawing
path rather than a second one for pens. The stroke keeps the **mean** pressure
over its own samples.

The map is geometric about half pressure:

    factor = range ^ (2 · pressure^gamma − 1)

so half pressure is exactly the width you set, and the lightest and heaviest
touch are the same factor either side of it. A linear map would have made every
pen stroke heavier than every mouse stroke, which is not what "×3 heaviest
against lightest" means to anyone. A mouse reports no pressure at all and
`penPressure()` answers −1 for that rather than 0 — 0 is the lightest possible
touch and would make every mouse-drawn stroke a hairline.

### 25.6 Autosave never writes over your document

The whole design follows from one requirement: autosave has to be able to hand
back work the application lost **without ever being mistaken for your own
save**.

- An autosave goes to its **own file** in a recovery directory
  (`AppDataLocation/recovery`, overridable with `GRAPHICARTIST_RECOVERY_DIR`),
  never to the document's path. So an autosave of a file you had opened and
  changed your mind about, or had not saved yet, cannot overwrite anything.
- The snapshot is a **whole `.jai`** written by `Jai::write`, not a diff. It
  opens like any other document, which is the property that matters when the
  thing you are recovering from is a crash.
- Recovering is an explicit act. The recovered document is marked **dirty on
  purpose**: the snapshot is not what is on disk at the path it came from —
  that is the entire reason it exists — so a window that called it saved would
  let the next Ctrl+S or the next close throw the recovery away again.
- Saving the document **clears its snapshot**. Otherwise the next start offers
  back work that is already on disk, which teaches people to dismiss the offer.

### 25.6.1 "Did we crash?" is "is there a snapshot nobody owns?"

A `Recovery::Session` holds a `QLockFile` for as long as the process lives and
writes its snapshots beside it. A clean exit — `MainWindow::closeEvent` —
deletes them. So a snapshot left behind means a crash and nothing else: no
timestamps, no heuristics.

Two details that are easy to get wrong:

- **`~Session` deliberately does not call `finish()`.** A destructor runs on the
  way out of a crash handler as readily as on the way out of a close, and a
  snapshot deleted by a crash is the one thing this file exists to prevent.
- **A missing lock counts as a dead session, and that is the ordinary case.**
  `~QLockFile` removes its own file, so only a process killed outright leaves a
  lock behind to be found stale. A snapshot with no lock beside it cannot
  belong to anything that is running.

A snapshot belonging to a session that *is* running is never offered, which is
what stops two instances handing each other's work back and forth. That test is
`QLockFile::tryLock` and nothing homemade, because it already knows about pids
and hostnames on every platform this targets. It is a parameter of
`Recovery::orphans` only because a test cannot credibly kill its own process.

The recovery dialog has **three** outcomes, not two: Recover, Discard, and
closing it. Discard is destructive, so it is not the dialog's reject — a stray
Escape has to leave the work alone.

### 25.7 A scalable interface, and why multiplying tokens is safe

`Tokens::setScale` multiplies every numeric token, so the regions, the control
heights, the field widths, the type sizes *and the stylesheet* all scale
together. A scale that stopped at the C++ metrics would grow the regions and
leave every padding and border inside them where it was.

That is safe by construction rather than by inspection: `tools/build-tokens.mjs`
turns `22px` into the number 22 and leaves everything else — a colour, a shadow,
a bare ratio — as text. A token is therefore only ever *numeric* here when it
was written as a px length, so a future `--opacity-ghost: 0.4` stays a string
and cannot be scaled by accident. That is the one way this could have gone
wrong, and `EngineTest::everyNumericTokenScalesAndNothingElseDoes` states it
where it would break.

### 25.8 High-contrast icons are two claims

The icon set is two-tone (`docs/ICONS.md` §3), and high contrast collapses the
accent onto the base. That is only safe if the **shape**, not the second colour,
is what tells one icon from another — ICONS.md rule 6 — so
`tools/lint-icons.mjs` now fails an icon with no base-toned element at all,
which is the one way the switch could leave a blank button.

The second claim is about the colours themselves. An icon tone that does not
stand off its own surface is unreadable however good the shape is, and those
numbers were in `spec/tokens.json` with nothing checking them. The lint now
measures all four tones against both surfaces in both themes against WCAG
1.4.11's 3:1 floor for non-text contrast. The tightest in the set is
`icon-accent-active` on `surface-raised` in the dark theme, at **3.10:1** —
which passes, and is close enough to the floor to be worth knowing before
anyone adjusts a grey.

### 25.9 Every modal goes through a seam

Not an accessibility point but an adjacent one, and §J got it half-right.
Offscreen there is nobody to close a modal dialog, so `exec()` or a
`QFileDialog` static blocks until ctest's timeout: one unrouted dialog does not
fail one case, it **wedges the whole suite** for twenty-five minutes and reports
nothing about why. §I lost three runs to exactly that.

`MainWindow` therefore asks for paths through `pictureChooser` / `saveChooser` /
`openChooser` and runs dialogs through `studioRunner`. §J converted three
`getSaveFileName` call sites and left five — File ▸ Save, Save As and the three
animation exports — each of them the same trap rearmed. All eight go through a
seam now, and `tools/check-dialog-seams.mjs` fails the build on a blocking call
outside the lambdas that define them. `QMessageBox` and `QInputDialog` have no
seam to replace, so they are counted and left to §I's stray-modal watchdog,
which closes an unexpected one and fails the case that opened it by name.

---

## 26. Off-screen culling, and the 5,000-object document

§K asks for "60fps pan/zoom on a 5,000-object document". That is a budget —
16.7ms a frame — so it is measured and the numbers go in the test output
whether they pass or not. `Scene::paintArtwork` had **no culling at all**:
every object in the document was drawn on every frame, on screen or not.

### 26.1 What it cost, measured

A document of 5,000 small objects spread three pages wide and three deep, so
that most of them are off screen at any moment — which is the case the line is
about; a drawing that fits the window is not. Median of thirty frames, this
machine, release build:

| | before | after |
| --- | --- | --- |
| `Scene::paintArtwork`, pan | 20.5ms | 5.4–8.3ms |
| `Scene::paintArtwork`, zoom | 26.1ms | 8.0–11.1ms |
| the whole canvas paint, pan | 12.7ms | 9.3–11.2ms |
| the whole canvas paint, zoom at a working scale | 18.2ms | 8.6–12.7ms |
| the whole canvas paint, **all 5,000 on screen at once** | — | 17.8–21.3ms |

Four things worth reading off that table rather than glossing over.

The whole-window numbers improve much less than the scene-walk numbers, because
a canvas paint is six steps (§9) and the artwork is only one of them — the grid
and the furniture cost what they cost whatever the object count.

The window's **zoom** case was over budget at 18.2ms before this and is inside
it now, so culling is what makes the parity line true rather than a refinement
on top of it.

**The last row is not 60fps, and saying it is would be a lie.** Zoomed far
enough out that every one of the 5,000 objects is genuinely on screen, there is
nothing for culling to skip: what is left is the raster engine drawing 5,000
antialiased filled-and-stroked shapes, at around 4µs each. That view runs at
roughly 47–56fps. It is bounded in the test at 30fps rather than 60, with the
reason in the failure message, because a budget that passes two runs in three
is worse than no budget at all — a flaky performance case teaches people to
re-run it.

And all of this is a median of twenty frames of an **offscreen raster paint on
one machine**. It is evidence that the scene walk is not the bottleneck any
more; it is not a promise about a 4K display with a 30,000-object drawing on
it.

### 26.2 What is skipped, and why it is safe

A node is skipped when its **painted** bounds — the stroke straddles the
outline, an arrowhead sticks out past the end, and an effect stack adds
`Fx::padding` on top — cannot intersect what is being painted. Four details
decide whether that is correct:

- **The effect padding has to be in the bounds.** A drop shadow thrown 60
  document pixels clear of its object means the object can be off screen while
  its shadow is not. Culling on the object's own bounds loses the shadow, and
  the test says so in pixels.
- **A group is judged, and then so is each of its children.** `localBounds()`
  for a group is the union of its children's, so a group straddling the edge
  survives — and then each member is judged on its own, or the off-screen half
  is drawn for nothing.
- **A clip can only ever shrink what is drawn**, so ignoring clip paths in the
  bounds is conservative in the safe direction.
- **One pixel of slack** around the extent, so a node whose edge lands exactly
  on the boundary is kept rather than argued about in floating point. That
  slack is load-bearing: shrinking the extent by three pixels instead loses
  visible ink on a hairline at 25% zoom.

The rectangle itself comes from the painter, not from the viewport, which is
what lets the same code serve the screen, the 300dpi export and the page
thumbnails. During a widget `paintEvent` Qt sets the clip on the paint *engine*
and `QPainter::hasClipping()` is false, so the device's own extent is what
there is to go on; both are used where both exist, and an **empty** result
means "cull nothing" rather than "cull everything" — a culling rect that came
out wrong must lose the speed, not the artwork.

### 26.3 The switch, and where it is not read

`Scene::setCulling` is on by default and exists as a switch only so that a
drawing bug can be told apart from a culling bug without a rebuild. The
Performance page of the Preferences dialog carries it and says exactly that.

It is deliberately **not** read from `Prefs` inside the renderer. The renderer
draws the screen, the PNG export and the thumbnails, and a renderer that
reached into application settings would be a renderer whose output depended on
which machine it ran on. `main()` sets it from the preference; nothing else
does.

### 26.4 The property, as a test

`EngineTest::cullingChangesWhatIsPaintedAndNotWhatIsDrawn` renders the same
document with culling on and off across six views — the origin, panned onto the
displaced shadow, panned onto the group's edge, zoomed out to 25%, zoomed in to
400%, and a view nowhere near the artwork — and requires the two images to be
**byte-identical**, reporting the count of differing pixels when they are not.
The fixture carries the three awkward cases above on purpose.

It also requires that a view with no artwork in it skips *everything*, which is
the cheap case culling exists for, and that with culling off the renderer
counts no candidates at all — so the switch cannot quietly stop working.

### 26.5 What this does not fix

Culling bounds the cost of a *frame*. It does nothing about the cost of an
*edit*: `Editor::apply` still snapshots the whole document, so the memory and
time of one undo entry still scale with the object count (§10). At 5,000
objects that is a copy of 5,000 nodes per edit, which is fast enough to be
invisible against a 16.7ms frame but is not free, and structural sharing is
still the answer if that ever becomes the complaint.

## 27. Blends

g. 134's Blend Tool makes the shapes between two objects. For identical shapes
with different line and fill properties that is a graduated tier; for different
shapes the guide says the process "morphs" one into the other, and that is the
part with any engineering in it.

### 27.1 One arithmetic, two features

Two things in this build interpolate one node towards another, and they are not
the same feature:

- §I's **keyframe tween** walks an object towards *itself* at the next
  keyframe, easing each of seven attributes on its own envelope out of the
  Easing panel (§21.3);
- §H's **blend** walks one object towards a *different* one, under §7.21's two
  profile drop-downs.

What they share is the arithmetic. `Doc::mixNode` is it, and it takes a `Mix`
— one already-eased weight per attribute group rather than a single `u`, which
is what lets a blend ease its position and keep its colour ramp linear.
`Anim::blend` fills that struct from the easing map and `Doc::blendSteps` fills
it from the two profiles. Before this section there were two copies of the same
twenty lines of lerping, and they had already begun to differ.

Three things in `Mix` are the differences between the callers, and each one is
a decision rather than an accident:

| | keyframe | blend |
| --- | --- | --- |
| colour space | RGB | §7.21 #4's three |
| a group's children | matched by **id** | matched by **list position** |
| two unrelated outlines | not morphed | morphed |

The second two are worth saying out loud. A keyframe matches children by id
because the same objects persist from one keyframe to the next and one with no
counterpart simply does not move; a blend's two groups are unrelated and their
ids have nothing to say to each other. And a keyframe deliberately does *not*
morph two differently-shaped objects into each other — two different shapes at
two keyframes are two objects, and morphing them would be an invention. A blend
says yes, because that is what the guide says a blend between different shapes
*is*.

The keyframe tween also recurses into a group itself rather than letting
`mixNode` do it, because each child brings its own Tween flag and its own
envelopes: a child with Tween off has to stay put while its siblings move.

### 27.2 The profiles are §I's easing type

UI-SPEC §7.21's Position Profile and Attribute Profile list Linear, Ease In,
Ease Out, Ease Both and Custom… — which is `Doc::Easing::presets()`. So a blend
profile *is* an easing envelope: a preset name and two control points, the same
type the Easing panel edits and the same `at()` that drives a keyframe segment.
A second ramp mechanism would have been two sets of curves to keep in step.

Which attributes each profile drives follows the guide's own division of labour
(g. 134, "use for rate or transform and blend, respectively"):

- **Position Profile** — the *rate*: where along the way between the two
  objects a step sits, and how far along a fitted curve (§27.4).
- **Attribute Profile** — everything a step looks like once it is there: scale,
  rotation, skew, the geometry morph, the colour ramp and the transparency.

### 27.3 Morphing two outlines, and what it costs

Two unrelated outlines have **no shared control structure**, so there is
nothing to interpolate *as* curves: a rectangle has four corners and an ellipse
four arcs, and no pairing of their control points means anything. What there is
is arc length. `Doc::matchOutlines` does four things, each of which is a
visible artefact when it is missing:

1. **Pairs the subpaths**, biggest first by absolute area, so an outline pairs
   with an outline and the counter of an "o" pairs with a counter. An outline
   with fewer subpaths than the other grows the difference as degenerate ones
   at its own centre, so a letter's counter appears out of nothing rather than
   the whole morph refusing.
2. **Resamples both to the same point count** — 128 — evenly along each
   perimeter. One number for both outlines is the whole trick.
3. **Reverses one winding when they disagree**, or the interpolation ties
   itself in a knot.
4. **Rotates one sample list onto the other**, scoring every offset on a stride
   through the points. Without this the two shapes are matched from wherever
   each outline happens to start, and a rectangle whose first point is a corner
   morphing into an ellipse whose first point is on the right twists through a
   figure-of-eight on the way.

Pairing does not depend on the weight, so a 200-step blend prepares once and
evaluates 200 times.

**The cost, stated:** a morphed step is a **polyline**, not a curve. At 128
samples a morph of an ellipse is a 128-gon, which is invisible at any working
zoom and is not invisible at 800%. It is the honest shape for the operation
rather than a shortcut — fitting curves through the samples would smooth a
rectangle's corners, which is worse than a dense polyline and harder to argue
about. Two objects of the *same* type take a different path entirely and keep
their curves: a rectangle blended with a rectangle interpolates `w`, `h` and
`rx`, so its corners stay corners.

The morph also bakes both objects' transforms, because a morph between a scaled
shape and an unscaled one has no single matrix to sit under. Two consequences
are handled where they arise: the stroke width is multiplied by the
interpolated scale, or the step's outline would come out visibly thinner than
either end; and any clip is dropped, because a clip is in a local space that no
longer exists.

### 27.4 What is stored, and what is not

A blend is a **group of exactly two objects carrying a `Doc::Blend`**. The
steps between them are generated by `Doc::blendSteps` on the way to the screen
and are **nowhere in the document** — the same decision as the effect stack
(§19), for the same reason: changing the step count is an edit to one integer
rather than a delete-and-rebuild, and the two objects you blended stay the two
objects you can still select, restyle and reshape afterwards.

Four things follow from that and each is a line in the suite:

- A generated step comes back with **id 0** and locked. It is not in the
  document, cannot be selected, and is never written to a file.
- **Hit-testing asks the steps too.** They are most of what you can see between
  the two ends, so a click on one has to pick up the blend; each step is asked
  under the blend's own id, which is what it answers for.
- **A blend group's bounds union its steps**, not just its two children. With
  Fit Blend to Curve the steps leave the box the two ends make, and bounds that
  missed that would cull visible artwork and hand the marquee the wrong box.
- **The SVG and EPS writers walk the steps.** Both have their own scene walk
  rather than going through `Scene`, so `Doc::blendPaintList` is the one
  definition of the paint order — the first object, the steps, the second — and
  a writer that walked `children` alone would put the two ends of a blend in
  the file and nothing in between.

**Release** (§7.21 #8) is the only thing that bakes. The steps become real
objects with real ids inside the group, which stays a group: they were one
object a moment ago and scattering them across the layer would be a surprise.

### 27.5 Fit Blend to Curve

g. 135: select the blend and a line or curve, Tools ▸ Fit Blend to Curve. The
curve is stored in `Blend::path` **in the blend group's own local space** — in
world space it would come adrift the moment the group moved — and the curve node
itself is consumed, which is reversible by undo like any other edit.

Each step's *centre* is placed at the position along the curve its Position
Profile weight asks for, and the two ends move to the curve's two ends. The
centre rather than the origin, because a rectangle's origin is its top-left
corner and a blend strung along a curve by its corners hangs below the curve by
half its own height. Moving the two ends is what stops the first and last steps
jumping away from a curve the blend is supposed to be fitted to.

**The steps do not rotate to the tangent, and that is a choice.** The guide says
only that the objects "conform to" the curve. Rotating would compound with the
blend's own rotation interpolation — a blend from a 0° object to a 90° one would
turn twice — so position alone is what is in.

### 27.6 The file

`blend` is written only on a group that is one, so every ordinary group writes
exactly the bytes it wrote before this section and an older file reads
unchanged. The keys are `steps`, `position`, `attribute` (both easing objects,
the same shape as §21.8's), `colour`, `line`, and `path` when it has one. An
unknown colour type reads as RGB and an unknown easing preset as Linear, for
the same reason throughout: a file from a later build should open.

A `blend` on a group that does not hold exactly two objects opens as an
ordinary group and says so in the warnings. `Node::isBlend()` is that check in
one place, so nothing downstream has to repeat it.

## 28. Stencils

g. 136's Stencils tab: "ready-to-go, fun stencils" you drag onto the page,
paint across, and then lift to reveal what went through. The guide shows a few
and names none of them, so there is nothing to match — what there is to match
is the *shape* of the feature, and the library behind it is ours.

### 28.1 A stencil is its own geometry

A stencil is a **path node with a flag**. The first subpath is the card and the
rest are the openings, filled even-odd, so the node's own geometry is both and
nothing is stored twice:

- `Node::stencilCard()` is subpath 0;
- `Node::stencilOpening()` is that card **minus whatever the node actually
  fills** — derived, never stored.

Two things follow from deriving it. A stencil reshaped with the Node tool is
still a stencil and now masks the shape it has come to look like, with no
second copy of the geometry to fall out of step. And a stencil is an *ordinary
path* to every part of the application that does not know what one is: it
fills, strokes, exports, scales and round-trips like any other path, and
`isStencil()` is the one place that decides it is more than that.

A card with nothing cut out of it is deliberately **not** a stencil, and
`isStencil()` says so: lifting one would take every stroke made across it and
leave the page blank.

### 28.2 Lifting is a clip

g. 138: paint over the stencil, then Lift Stencil under it. What that does
here:

1. everything **above** the stencil in its own layer that overlaps the card has
   its `clip` intersected with the openings;
2. anything whose remaining clip is empty is **removed**, because it went
   entirely onto the card and came away with the card;
3. the card itself goes;
4. everything **below** the stencil is untouched.

Point 4 is the one worth stating: what was underneath was already on the page
when the card went down, and a stencil that masked it would be a stencil that
ate your drawing.

The masking is `Node::clip`, which is live and reversible — the same mechanism
as §7.20's Clip to Shape. So a lift destroys nothing that undo cannot bring
back, and undoing one takes the mask off as well as putting the card back.
A test holds exactly that: the inked area before the lift and after the undo is
the same number.

g. 139's note is the other half: "any brush strokes applied outside of the
white and blue sections will show when you lift the stencil. To avoid this,
hold down the Ctrl key". That is one condition rather than two code paths —
`tidy` decides whether an object clear of the card is masked as well.

### 28.3 What the brush engine would have added

The guide's workflow is *paint* over the stencil with the Brush Tool, and the
brush engine is not in this build (FEATURE-PARITY §D). That changes nothing
about the stencil: to a card, a brush stroke is an object above it, and the
card does not care how the object got there. Drawing a shape across a stencil
and lifting it does what the guide describes, which is what the tests use.

### 28.4 The library, and your own

Four categories of four — Shapes, Nature, Frames and Symbols — each built from
`QPainterPath` rather than from an asset, for the same reason the graphic
styles are a table: a new stencil is a few lines and the library costs nothing
in the binary.

Definitions are in **unit coordinates**, a card one wide and 0.75 tall, and
`Stencils::nodeFor` scales them by **baking the scale into the geometry rather
than into the transform**. That is not a stylistic choice. A stroke scales with
its object, so a unit card placed through `t` at 320× comes out with an edge
320 pixels wide — which swallows the opening, the card, and every thumbnail in
the gallery. It was found by looking at the screenshot and it is a line in the
suite now: every built-in's placed edge must be under 4px.

g. 136's "create your own stencils by dragging objects to the Stencils tab" is
the panel's Add from Selection: the selection's outlines, united and cut out of
a card that fits around them with a margin. Those live in `Document::stencils`
and so travel with the drawing, for the same reason My Styles does (§20) — a
file you send someone arrives with what it was made from, and there is no
hidden per-machine state for a stencil to disappear into. Delete removes one of
your own and **refuses a built-in by name**, because a Delete that silently did
nothing would be worse than one that says why.

### 28.5 Lift Stencil is on the canvas

The guide puts it under the object — "click the stencil, then select Lift
Stencil below it" — so it is a chip drawn under the selected card rather than a
button in a toolbar, and it is clamped into the window so a stencil dragged to
the bottom edge does not take its own button off-screen.

The press that lands on it is handled **ahead of every tool**, because it is
chrome drawn over the canvas and a click on it must not also start a drag on
whatever is underneath.

### 28.6 The file

`stencil` is written only on a node that is one and is a flag and a label —
the card and the openings are already in `commands`. `stencils` at the document
level carries your own. Both are omitted when empty, so every drawing made
before this section writes exactly the bytes it wrote then.

---

## 29. Warps — perspective, envelope and Instant 3D

§H's last box, and the only one in the section the guide says nothing at all
about. There is no figure to match, no dialog to copy and no tool in UI-SPEC
§6 for it — so the entry point is ours as much as the behaviour is, and every
number below is a decision rather than a measurement.

### 29.1 A warp is a field, not a bake

`Node::warp` is a point-mapping laid over the object's own outline, applied by
`Node::path()` on the way out. **The geometry beside it is still what was
drawn.** A 45° turn costs four numbers, and a rectangle turned in space still
reports a clean 200 × 120 in the Transform fields.

This is the same decision as §H's effect stack, §H's blend steps and §H's
stencil openings, for the same reasons: Reset Warp is a one-field edit,
switching a warp off restores *exactly* the artwork that was underneath it, and
reshaping a warped object with the Node tool reshapes what goes **into** the
warp. `Format ▸ Warp ▸ Convert Warp to Curves` is the one command here that
changes the drawing, and it is a command rather than something that happens
quietly because a text object stops being text on the way through it.

One call in `path()` is what makes "a warped object is warped everywhere" true
rather than hopeful: the renderer, both exporters, hit-testing, the marquee,
Create Contour and a blend's morph all ask for the outline there.

### 29.2 One mapping, not three

There are three kinds and they are all the same arithmetic:

| Kind | What is stored | Where the quad comes from |
| --- | --- | --- |
| Perspective | four corners | they *are* the corners |
| Instant 3D | two angles, a spin and an eye distance | projected from the box |
| Envelope | sixteen control points | — it is a patch, not a quad |

Perspective and Instant 3D both end in `QTransform::quadToQuad` from the
warp's box to its four corners, which is why **switching from a rotation to a
free perspective keeps the corners it had** — it is a change of kind, not a
conversion, and the artwork does not move. An envelope is a bicubic Bézier
patch over a 4 × 4 net. Four a side is the patch's own degree plus one: three
control points along an edge is a quadratic, which cannot make an S-bend, and
five would need a second mechanism (knots) for the same job.

The net's identity really is the identity. A bicubic Bernstein patch reproduces
an affine map **exactly** when its control net is evenly spaced, so switching
Envelope on changes nothing at all until a point moves — there is a case that
checks the top edge has not shifted by so much as 10⁻⁶.

### 29.3 The conventions Instant 3D fixes

Nothing in the guide fixes these, so they are written down here as ours:

- **A positive X angle tips the top away from you**, and a positive Y angle
  swings the left edge away. Dragging the grip *up* therefore tips the top
  away, which is the direction that matches the object following your hand.
- **Z spins in the plane**, through `Geom::rotate`, so it agrees with every
  other rotation in the application.
- The order is **Z, then X, then Y.** The in-plane spin happens to the object
  and the two tips then happen to the view of it; turning them round the other
  way makes the two angle fields interact, so dragging the tip handle would
  move the spin.
- **The eye distance is in box widths of the larger side**, never closer than
  one. Measured against the width alone, a tall thin object would be flung
  through the eye by a perfectly ordinary setting; and since the furthest
  corner is only half a diagonal deep — at most 0.71 boxes — one box is what
  keeps the divisor positive and the projection finite at every angle.
- Both angles stop at **±89°**. At 90° you are looking at the edge of a sheet
  of paper, and past it at the back of it.

### 29.4 The box is stored

`Warp::box` is the object's bounds **with no warp on it**, taken when the warp
was put there, and it is stored rather than recomputed. Two defects are avoided
by that, and each would have been subtle:

- Recomputing it would mean asking for the object's bounds, which under a warp
  are the *warped* bounds, which are computed from the warp — a recursion.
- A box that tracked the live geometry would silently redefine the warp every
  time the Node tool moved a point: the artwork would stay still while the warp
  slid off it.

It is also what makes Convert to Curves on a warped text object a no-op
visually: the glyph outline goes into `cmds`, the box is unchanged, and the
same mapping lands it in exactly the same place.

### 29.5 A warped outline is a polyline

The same answer, for the same reason, as a morphed blend step (§27.3). A
projective map takes a cubic Bézier to a *rational* cubic and a patch takes it
somewhere with no closed form at all, so there is no curve to map the control
points to; mapping them anyway is exactly what makes a cheap perspective warp
bulge away from its own corners.

So the path is flattened and sampled. A **perspective is not subdivided** —
a projective map takes a straight line to a straight line, so the corners and
the edges between them are enough, and subdividing would be forty times the
points for an identical result on every repaint. A **mesh is** subdivided, to
segments of a sixty-fourth of the box, because a patch bends an edge that a
quad leaves straight.

Two costs, stated rather than discovered:

- the outline is a polyline, invisible at any working zoom and not invisible at
  800%;
- the **stroke width does not vary.** A strongly receding edge keeps its
  weight, because the stroke is applied to the warped outline rather than
  warped itself.

### 29.6 What can be warped, and what the two hard cases cost

A warp goes on **every object type**. For anything whose appearance *is* one
outline — a rectangle, an ellipse, a line, a path, a text object — that is the
whole story and `warpPath` is the whole mechanism.

Two types are not that, and until JAN-133 they were **refused**: a group, whose
appearance is many outlines, and a picture, whose appearance is pixels. The
refusal was not arbitrary and the reasoning it was based on still holds —
warping a picture's frame while the photograph inside it stayed rectangular
would be worse than not warping it at all, and a group whose outline moved
while its children stayed where they were would be worse still. What changed is
that each now has the mechanism the refusal said it would need: §29.10 threads a
group's warp down to its children, and §29.11 mesh-draws a picture's pixels.

So `Doc::warpSupported` is **gone** rather than relaxed to `true` — a predicate
every caller answers the same way is a predicate that is not deciding anything,
and leaving it would have left the next reader looking for the type it excludes.
`Editor::setWarpKind` now refuses only what every other mutator refuses: a
locked object, and one with no area to map.

One command still distinguishes the two cases, and §29.12 is it.

### 29.7 Safety: a warp that cannot be solved maps nothing

Four corners dragged onto each other have no projective map from a box to
them. `QTransform::quadToQuad` says so, and the answer is that the warp maps
*nothing* — the artwork comes through unchanged. The same for a box with no
area and for a point list of the wrong length, which is what an edited file can
carry. Drawing the garbage an unsolvable matrix produces would lose the drawing
to a drag that went one pixel too far.

### 29.8 On the canvas

Under the Pointer tool, a warped object carries its own handles, and they are
read from **one** function (`CanvasView::warpHandles`) by both the paint and
the press — so a handle drawn where it cannot be grabbed is not expressible.

- A **perspective** shows its four corners and the quad between them.
- An **envelope** shows its 4 × 4 net, corners filled and the rest hollow: the
  corner is what most people reach for, and sixteen identical dots give no clue
  which four frame the object. The net is drawn, not the patch — the patch
  bends between the points, and drawing it would suggest you can drag the curve
  rather than the point.
- **Instant 3D** shows one grip at the centre instead, because its corners are
  *computed*: a handle on one would be claiming the object is somewhere the
  projection says it is not. Dragging the grip sideways swings the object and
  up or down tips it, at half a degree per pixel.

The handles are hit **ahead of the resize frame**, or the corners could not be
reached at all — a perspective corner sits on the box corner a resize handle is
drawn on. Resizing a warped object still works: the four mid-edge handles are
untouched, and no control point of either kind ever lands on an edge *midpoint*
(a 4 × 4 net sits at 0, ⅓, ⅔ and 1).

A whole drag is one undo entry, merge-keyed on the object **and the point**:
letting go of one corner and picking up another is two edits, and merging them
would undo both.

### 29.9 The file

`warp` is written only on a node that has one, and each kind writes only the
fields it uses — a perspective has no angles and a rotation has no point list.
So every drawing made before this section writes exactly the bytes it wrote
then, and there is a case that checks an ordinary drawing's JSON contains no
`"warp"` at all. An unknown kind reads as no warp rather than as an error, the
same way an unknown easing preset reads as Linear: a file from a later build
should open and show the artwork it has.

The reader has **no type check** on it. It used to drop a warp on a group or a
picture and say so in the warnings; since §29.10 and §29.11 there is no type
whose warp it has to protect anyone from, and a warning there would now be a
warning about a feature that works. Nothing about the old files changes: the
field the old reader refused is a field the old writer never wrote.

### 29.10 A group's warp is conjugated, not copied

A group has no outline, so there is nothing to lay the mapping over. Its warp
has to reach every child — and a child sits in its own coordinate space, with
its own transform, and often with a warp of its own already on it.

`Doc::WarpChain` is how. It is a list of levels, innermost first, each holding
a warp and the transform `up` that takes the descendant's local space into the
space that warp is measured in. Mapping one point runs

```
p ← down·W(up·p)
```

for each level in turn. The conjugation is the whole decision: **what comes out
is still in the child's own space.** So the pen width, the gradient's bounding
box, the clip, the hit test and the arrowheads all carry on working in the units
they already worked in, and the only thing that moves is the outline. Had the
warp been applied by flattening each child into the group's space instead, every
one of those would have needed its own correction, and a child scaled to a tenth
would have been stroked ten times too thick.

Nesting is **one more level, not a special case**, which is the property worth
testing rather than asserting: descending from a group `G` to a child `C` pushes
`{up = C.t, w = G.warp}` on the front and re-measures every level already there
through `C.t`. A group inside a warped group inside another therefore composes
to the same mapping the three applied in order would have, and there is a case
that puts an identity envelope above a warped group and checks the answer does
not move by 10⁻⁶.

Three consequences are worth naming:

- **A chain of quad kinds is one matrix.** A composition of projective maps and
  affine conjugations is projective, so `warpChainTransform` solves the whole
  chain into a single `QTransform` — exact, and the reason a perspective-warped
  photograph is one `drawImage` rather than 576 (§29.11). An envelope anywhere
  in the chain has no closed form and falls back to sampling.
- **Bounds are measured where the children are, by the group.** A child's own
  `localBounds()` is in the child's own space and knows nothing about the chain;
  the group is where the box they make goes through the warp, and
  `Doc::worldBounds` puts a *child's* box through `warpChainFor` so a selection
  frame on an object inside a warped group lands on the artwork. The group's
  box is the image of its children's union **outline** — a transformed
  rectangle is not where a warped one lands.
- **The drag has an inverse.** The canvas draws a control point through the
  chain, so it has to drag it back through one. For a quad chain that is the
  matrix inverse. An envelope has no closed-form inverse, and `WarpChain::unmap`
  answers with a twelve-pass fixed-point iteration instead of a pretence: on a
  net that has not folded over itself it lands inside a hundredth of a pixel in
  three or four passes, and on one that has, the handle stops keeping up with
  the pointer rather than jumping somewhere arbitrary — the same choice §29.7
  makes for an unsolvable quad.

### 29.11 A picture's pixels go through the mapping, not just its frame

A picture already warped its *frame* for nothing, because a picture's `path()`
is its frame and §29.1's one call covers it. That was exactly the failure the
old refusal named, and `Doc::warpImage` is the other half:

- **A quad chain is one textured quad.** A projective map is what
  texture-mapping is, `QPainter` takes a projective transform, and so a
  perspective or an Instant 3D turn is one `drawImage` with no approximation
  anywhere in it.
- **An envelope is drawn cell by cell** — 24 × 24 of them, each a quad through
  its four mapped corners. That is the same bargain §29.5 makes for an outline,
  at the scale where the straight-edged cell stops being distinguishable from
  the patch over it at 100%.
- **The seams are closed by overlap, not by luck.** Each cell's source
  rectangle is grown by a pixel each way so neighbours overlap instead of
  meeting, and each cell is clipped to its own quad so the overlap cannot spill
  past it. Without the first the grid shows as a lattice of hairlines; without
  the second the bleed shows at the frame's edge.
- A **missing linked picture's** red cross goes through the mapping too. It
  would otherwise have been the one thing on the page that ignored the warp.

Neither exporter can say "warp" at all — SVG 1.1 has no projective transform
and no patch, and PostScript's `concat` is affine — so both write the **result**
and say so: `Doc::warpedImage` pre-warps the pixels into one image at 2×
document resolution, and the warning names the resolution. The same answer, for
the same reason, as §30.10's photo-brush tone: when a thing genuinely is pixels,
write the pixels and state what you wrote. A warped *outline* needs no such
note — SVG gets the polyline it always got, which is already the warp's own
result.

### 29.12 Convert Warp to Curves still skips a group and a picture

The one place the type matters, and it is about **curves** rather than about
warps: what the command produces is one `cmds` list, and a group's appearance is
many outlines while a picture's is pixels. There is nothing for either of them
to become, so `Editor::bakeWarp` skips both and the hint says which. Baking a
group by rewriting every child would be a different command with a different
name; flattening a photograph into curves is not a thing.

Nothing is lost by it. Their warps stay **live**, which is what every warp in
this section is until this one command is used.

---

## 30. The brush engine

§D's Brush tool (UI-SPEC §7.16), its Brushes panel (§10.3) and three of the
Line panel's seven line styles are one mechanism. This section is what that
mechanism is and, more usefully, what it deliberately is not.

### 30.1 A brush is a nib and a rhythm, not a bitmap

`Doc::BrushDef` is a nib shape, a stamp pitch, and the amount each stamp may
differ from the last: thirteen numbers and one of five nib shapes. For
twenty-six of the thirty-two built-ins there is no image anywhere in it, and
that is the decision the rest of the section follows from. The six in `Photo`
are the stated exception and §30.10 is where it lives — read this first, because
that section is only legible as an exception to this one. A brush *you* made has
eight more numbers on top of the thirteen and §30.12 is where those live; every
built-in leaves all eight at their default, so none of the twenty-six is changed
by them.

A stamped bitmap is what most brush engines are, and it would have had to be
resampled for the screen at every zoom, resampled again for a 1200dpi print,
and written into an EPS as a pile of pixels. Geometry is one definition that
the canvas, both vector exporters, the printer, hit-testing, the painted bounds
and the gallery thumbnail all read, and it is resolution-independent by
construction. It also keeps the library free: a brush is a row in a table
rather than an asset, exactly like a graphic style or a stencil, and the
twenty-six built-ins cost nothing in the binary.

Every number in a brush is a **multiple of the stroke width**, so one brush
looks like itself at 2pt and at 60pt.

What the choice costs is named rather than hidden, and it is worth saying what
it cost *before* §30.10: the `Photo` category was empty and said why, and
§7.16 #8's `Repeat` — which maps a brush bitmap along a stroke — had nothing to
map and said so too. Both are now in, and the twenty-six brushes above are
unchanged by it. Geometry stayed the default; pixels became the exception.

### 30.2 The ink is one path, not a stack of stamps

`Brushes::outline()` returns a single `QPainterPath` with a winding fill rule.
Stamps overlap, and the winding rule is what makes the overlap read as one body
of ink rather than as holes where two of them cross.

One path is the whole architecture. It is something an EPS, a PDF and an SVG
can each say in one object; something hit-testing can measure; and something a
gradient or a transparency ramp applies *across*, as a whole, because the ink
takes the same `Stroke::paint` the pen would have taken.

The alternative — a list of stamps each with its own opacity — would have
bought a wetter, more convincing wash and cost all four. A brush's character is
carried by its *rhythm* instead: spacing, scatter, size and angle jitter,
dropout, taper and a sine wave, none of which costs anything in any of those
places. Bristle brushes get their dry, streaky look from each bristle rolling
its own dropout rather than from a soft edge.

### 30.3 The stamps are hashed, not sequential, and there is a cap

Each jitter draws from `rnd(seed, stampIndex, channel)` — SplitMix64's
finaliser over the three. Hashed rather than sequential because a stamp's
scatter has to be identical whether the stroke is being painted whole, clipped
to a repaint rectangle, or written to a file; none of those visit the stamps in
the same order, and only one of them visits all of them. The seed is *stored* on
the brush, so a stroke looks the same on every repaint, in every export and on
every machine. Scatter that changed under a redraw would not be a brush, it
would be a flicker.

One stroke is built from at most **1200 stamps**, of at most **5 bristles**. A
cap rather than a budget: past it the pitch grows and the rhythm stretches, so
a very long stroke reads slightly coarser than a short one of the same brush.
The alternative was a stroke across a 10,000px page costing 80,000 subpaths on
every repaint.

### 30.4 Bounds and hit-testing

A brush reaches further from the spine than a pen does. `Brushes::reach()` is
an upper bound in multiples of the width — half the longest the nib can get
(a stamp is rotated, so its length along the stroke can end up across it),
grown by the size jitter, plus the scatter and the wave. The painted bounds use
it, which means the culling test and the effect layer do too; bounds that said
otherwise would clip the artwork, and with culling on would make a stroke
vanish at the edge of a repaint.

**Hit-testing widens the grab region to the whole reach rather than testing the
ink.** The spray brushes are the argument: their ink *is* a scatter of specks
with gaps between them, and a test that demanded a hit on one would leave most
of a stroke you can plainly see unclickable. The spine is what you drew, so the
region around it is what you reach for.

### 30.5 `Stroke::brush` is a name

A name, not a definition. The built-in library is a table in `Brushes.cpp`; a
brush you make yourself rides in the document's `brushes` array beside My
Styles and My Stencils. Here that is load-bearing rather than tidy — a drawing
that travelled without the brushes it was drawn with would arrive drawn with
the plain pen.

Resolution is built-ins first, so a document cannot shadow one by reusing its
name. A name nothing resolves **falls back to the pen the stroke already
describes** rather than to nothing at all: `outlineFor()` answers an empty path,
the renderer sees no ink, and the `QPen` beside it draws. That is also what
`deleteBrush` relies on — the strokes drawn with a deleted brush keep the name,
so undoing the delete restores every one of them.

A `BrushDef` writes all fifteen of its core fields, including the seed, because
the seed is what the artwork looks like and not a detail of how it was made. A
photo brush writes a sixteenth, `photo`, and it is the same `bitmapJson` a bitmap
fill writes — §30.10 is why. A brush that came out of §30.12's editor writes as
many of eight more as it is actually using, and each only when it is not the
default: a duplicate of a built-in writes the sixteen and no more, so a document
made before the editor existed still writes the bytes it wrote then.

### 30.6 Arrowheads became geometry

A brush stroke's ink is a *fill*, so it cannot be an attribute on the shape the
way a pen is: in the SVG it is a path of its own beside the fill. SVG draws a
`marker-start` only on an element that *has* a stroke, so a brushed arrow would
have lost its heads.

`Arrows::outline()` is the fix and it is a simplification: every head a node
carries, placed, as one filled path in local space. The renderer draws
arrowheads that way, the SVG writer appends them to the ink, and the EPS writer
paints them — which it did not do at all before. One geometric answer keeps a
brushed arrow on the screen, in the SVG, in the EPS and in the PDF.

The PDF and the printer needed nothing: both go through `Scene`.

One soft spot, stated rather than discovered. A **gradient-filled** brush
stroke exports to SVG with its ramp measured across the *ink's* bounding box
rather than the object's, because SVG anchors an `objectBoundingBox` gradient
to the element it is on and the ink is its own element. The difference is the
brush's reach — a few percent at ordinary widths. The canvas and the PDF are
exact.

### 30.7 Three line styles, one engine

§10.3's Line Style radio offers seven. Three of the four that were open are
brush strokes and are now the same mechanism with a name attached:

| Style | What it sets |
| --- | --- |
| Calligraphic | the `Calligraphy Flat` brush — a flat nib held at a fixed angle, which *is* calligraphy |
| Edge Effect | the `Rough Edge` brush — a deckle rather than a rule |
| Brush Stroke | whatever brush the Brush tool is holding |

The three pen styles — None, Solid, Dash — clear the brush. A line style is a
choice between seven alternatives, so picking Solid after Brush Stroke has to
put the pen back; a brush that quietly outlived the style that set it would be
a stroke nothing in the panel could explain.

**Double** was the fourth and is not this engine's: two parallel strokes is not
one brushed one, and no nib makes two of anything. It has its own geometry now —
§30.11 — and that section is the argument for why it was right to leave it out
of this one rather than bend a nib into it.

**One mapping, six controls.** The five base styles of g. 98 — None, Solid,
Dash, Double, Calligraphic — are reachable from the Line panel's radio
(UI-SPEC §10.3), the connector row's drop (§7.26 #8) and the Pencil, Pen,
B-Spline and Straight Line rows (§§7.7–7.10). Which fields of `Doc::Stroke` each
style sets is `Doc::LineStyles::apply` and nothing else, and the reason is the
fault it fixes rather than tidiness: the sentence *"Double is the stroke's own
`doubleGap` and not a dash pattern that looks like one"* used to be written in
two places and was wrong in one of them, which is how a control labelled Double
drew a dotted line (JAN-613). `apply` also owns the exclusivity the panel
states — each style clears the other two mechanisms, since a line style is a
choice between alternatives and not a pile of them — and `LineStyles::of` reads
a style back off the field that sets it rather than guessing from the dash
array, which was the half of that bug that made it invisible. Calligraphic is
still this engine's: `apply` sets the brush, which is the same thing the panel's
three-brush path does.

### 30.8 What the Brushes panel's Add means, beside an editor

Add copies the brush in hand into My Brushes **with a fresh seed**. Two strokes
of the same scatter brush that scattered identically would look like a copy
rather than like the same brush used twice, so the fresh seed is the point of it.

This section used to begin "there is no brush editor, so Add cannot mean 'make a
brush'". There is one now — §30.12 — and Add **kept this meaning anyway**, which
is worth saying because the obvious move was to repoint the button at the dialog.
"Duplicate the one in hand" is the thing you want most often and the thing a
*button* can say; "make a brush" needs an image, two dividers and five numbers,
and belongs in a dialog. So the panel has both, by two different gestures:

| Gesture | What it does |
| --- | --- |
| Add | duplicates the brush in hand into My Brushes, fresh seed |
| double-click a cell | opens §30.12's editor on that brush |
| right-click the gallery | Add Stroke Brush… / Add Spray… / Edit… / Delete |

Delete removes one of your own and refuses a built-in by name. The library is
not the document's to delete from, and a Delete that silently did nothing would
be worse than one that says why. The right-click's Delete is the same call with
the same refusal, greyed rather than said because a menu item can be greyed.

### 30.9 Pressure, and what §25.5 still says

§25.5 is unchanged and still true: `Doc::Stroke` carries **one width per path**,
and pen pressure maps to the width of the stroke it is committing rather than
along it. A brush's `taper` narrows both ends of a stroke, which is a property
of the brush and the same on every stroke drawn with it — it is not pressure.

§7.16 #6's Pressure Profile drop-down therefore stays inert, and the Pressure
panel it would read from is still §G's work. Said in the tooltip rather than
wired to the taper: a profile that silently meant "taper" would be a control
that looked like it did something else.

### 30.10 Photo brushes: the exception is a paint, not a second pipeline

§7.16's `Photo` category stamps an image along the spine (g. 56–59). That is the
one thing §30.1 said this engine does not do and §30.2 said it could not do, so
the only question worth answering carefully is **where the exception lives**.

The answer is: **in the paint, and in one compositing step.** It is not in the
ink. `Brushes::outline()` is byte-for-byte the function it was; a photo brush is
a tight square-nib ribbon like any other brush, so all four of the things §30.2
bought are still bought:

| §30.2 bought | Still true under a photo brush |
| --- | --- |
| one object in an EPS, a PDF and an SVG | the ink is one `QPainterPath` with a winding rule |
| something hit-testing can measure | §30.4 is unchanged; the grab region is the spine's reach |
| a gradient that applies *across* the stroke | the paint goes over the whole path before the tone touches it |
| one definition every consumer reads | `Brushes::paintInk` is the one, and the plain fill is its null case |

What a photo brush adds is this and nothing else: the stroke's own paint is laid
over that one path, and then **kept only where the photo has tone** — one
`CompositionMode_DestinationIn` against a mask, in `Brushes::paintInk`, which
the canvas, the printer, the PNG export and the gallery cell all go through.

#### The bitmap is the ink's tone, not a picture

This is what makes the shape above available rather than a dodge, and the spec
is what forces it. §7.16 #3's Notes cell reads **"photo brushes recolour too
(g. 57)"**. The line colour is the colour. So the pixels cannot *be* the
picture — the one thing left for them to carry is **how much ink there is**, and
`Brushes::Tone` is therefore white with an alpha channel and nothing else.

Three things fall out of that, and each of them would have been separate work
under any other reading:

- **Recolour is free.** There is no Recolour toggle, because the paint was never
  the photo's.
- **A gradient still ramps.** It is painted over the whole ink before the mask
  is applied, so a gradient-filled photo brush stroke is a ramp across the
  stroke and not a ramp per stamp.
- **The SVG needs no second encoding.** An SVG `<mask>` is luminance × alpha,
  and white × alpha *is* alpha, so the image the canvas composites is the image
  the file carries.

What it means for a *photograph* used as a brush is said plainly rather than
discovered: a photo brush lays the photograph's **light** down in the line
colour, so the dark half of a picture is where the stroke has no ink.

#### The pixels are referenced, not carried — and that was answered once

`BrushDef::photo` is a `Doc::Bitmap`: the same type, the same asset store, the
same content addressing §13.13 settled for bitmap fills. A photograph used as a
picture, as a fill and as a brush is one asset and one decode. Answering "by id
or inline" a second time was the mistake available here and it was not taken.

Two of a `Bitmap`'s seven fields mean nothing to a brush, and that is the
reuse's whole cost, stated: **a brush stroke's `scale` is its width and its
`rotation` is its tangent**, so the stroke supplies both.

The six built-ins carry no asset at all. Their `name` keys a **generator** in
`Brushes.cpp` — `Textures`' arrangement for `Textures`' reason, so the library
stays free of artwork, the binary pays nothing, and `docs/THIRD-PARTY.md` gains
nothing because a generator is code (`docs/CLEAN-ROOM.md`). One noise function
again: the generators read `Doc::Plasma::at`, the same periodic, seed-determined
field the bitmap fills read, which is why each of them tiles along a stroke with
no seam *by construction*. Two rules make a tile usable as a brush and both are
asserted: periodic in u, so §7.16 #8's copies meet at the join; soft at v = 0
and v = 1, so the ribbon beneath never shows a straight cut edge.

A photo brush whose pixels will not resolve — a deleted asset, a generator from
a later build — paints as a **plain ribbon of the stroke's own paint**. The same
degradation §13.13 gives a bitmap fill whose asset has gone, for the same
reason: a stroke that vanished would be worse than one that is flat.

#### §7.16 #8's Repeat is a statement about the stroke

`Stretch`, `Repeat` and `Repeat to fit` map the photo **along the spine**, cut
into chords — so the photo follows the arc of the stroke instead of being a
texture pasted across its bounding box. The photo's *height* is the stroke's
width exactly, so its aspect decides how far one copy spans: one copy of a 4:1
tile is four stroke widths. Every number in a photo brush is still a multiple of
the width (§30.1), so one looks like itself at 2pt and at 60pt.

A chord ends at whichever comes first: the point where the spine has turned
three more degrees, or the next join between copies. Stopping at a join is what
makes `Repeat` exact rather than smeared, because a chord that straddled one
would sample across the seam. The turning is what decides the rest, and
**deliberately not `outline()`'s stamp pitch**: a stamp has to be laid every
`spacing` because the rhythm *is* the brush, where a chord of the photo only has
to be short enough that its straight edge still follows the curve. A straight
stroke is one chord however long it is.

| Mapping | One copy spans |
| --- | --- |
| `Stretch` | the whole stroke, however long it is |
| `Repeat` | the photo's own aspect × the width; the last copy is cut short |
| `Repeat to fit` | the stroke ÷ a whole number of copies, so no join lands mid-photo |

It rides on **`Doc::Stroke`**, beside `profile`, and not on `BrushDef` beside
`taper`. That is §35.3's distinction applied a second time, and it decides
cleanly: how long the stroke is decides how the photo falls along it, so the
mapping is the stroke's; the photo is the same on every stroke drawn with that
brush, so the photo is the brush's. §7.16 #8 therefore sets the style the next
stroke takes, as #4's Width and #6's Profile beside it do, and is **enabled only
while the tool holds a brush that has a bitmap to map** — with the other case
said in the tooltip rather than left looking broken.

The mask is capped at four megapixels, for §30.3's reason about the other axis:
without it, a photo brush stroke across a 10,000px page at 800% would ask for a
600-megapixel mask on every repaint. Past the cap the tone is built coarser and
scaled up, which is a photo brush that reads a little softer on a very long
stroke — the same trade `kMaxStamps` makes about the rhythm.

#### What it costs, measured

A photo brush stroke costs **about what an ordinary brush stroke costs** —
0.8× a `Chalk` stroke at 100% and 0.6× at 400%, for forty strokes a frame.
`EngineTest::aPhotoBrushStrokeCostsMoreThanAPlainOneAndTheMarginIsPinned` is
that measurement, as a ratio rather than a budget so it measures the design and
not the machine.

That it comes out *cheaper* at 400% is worth a line, because it is the opposite
of what the offscreen looks like it should do: the rasterizer fills the ink path
into a buffer the size of the stroke instead of the size of the page, and at a
high zoom that is a large cache-locality win against the cost of one extra blit.

Two things had to be true for it, and both were got wrong first:

- **The chords are curvature-driven, not stamp-driven.** A slice per stamp cost
  249ms a frame for forty strokes and 1.5s at 400%.
- **The spine is flattened once.** `QPainterPath::pointAtPercent` and
  `angleAtPercent` each flatten the whole path to answer one question, so asking
  them per chord is quadratic in the path.

And one measurement was wrong rather than one decision: taken with antialiasing
**off**, which is not how `CanvasView` paints artwork, the offscreen looked four
times dearer than it is. The lesson is in the test, which turns antialiasing on
and says why.

#### What each export does, stated

Every one of the four gets an answer rather than a silent approximation.

| Writer | What it does |
| --- | --- |
| **PNG** (and the printer, and the canvas) | exact. All three go through `Scene`, so the mask is built at the resolution it is about to be drawn at — §13.12's rule, for the one thing in a brush that is pixels. A 1200dpi print renders the tone at 1200dpi. |
| **PDF** | exact, and needed nothing, for §30.6's reason: it goes through `Scene` too. It warns about nothing. |
| **SVG** | the tone is a `<mask>` holding one `<image>` at 2× document resolution, and the ink path **keeps its real `fill`** — so a gradient-filled photo brush stroke is still a vector gradient in the file and only the tone is pixels. 2× is the number `writePlasmaPattern` picks and it is stated for the same reason: a generated image has no source resolution to be faithful to, so the file has to choose one. One mask per stroke and never shared, because a tone is the photo mapped along *this* spine. It is in the warnings. |
| **EPS** | the flat ribbon in the stroke's own colour, **named in the warnings**. PostScript fills a path with a colour; an image mask would be Level 3, and a writer that emitted one for a brush while writing a photograph as opaque RGB (§23) would be two writers. This is the same answer EPS already gives a bitmap and a plasma fill. |

#### What a photo brush still does not do

- There is no **brush editor**, so you cannot point a built-in at your own
  photograph from the UI. §30.8 is unchanged: Add copies the brush in hand into
  My Brushes with a fresh seed. The *format* carries an arbitrary asset key, and
  `Document::collectAssets` keeps a My Brushes photo's pixels on the terms a
  style's bitmap fill is kept on — so the mechanism is complete and only the
  door into it is missing.
- A photo brush's **tone is not re-read from a `.dpp`** and never will be:
  §30's rule about not importing Serif's format is `docs/CLEAN-ROOM.md`'s, not
  this section's.

### 30.11 Double, the one line style that is not a brush

§30.7 closed three of the four line styles that were open by noticing they were
one mechanism. **Double** was the fourth, and it stayed open through that pass
for a stated reason: two parallel strokes is not one brushed one, and no nib
makes two of anything. It is in now, as its own geometry in `Doubles.cpp`.

The guide gives it as one of the five base styles — "No line, Solid, Dash,
**Double**, and Calligraphic styles can be applied to freeform lines, and
outlines of shapes, images and artistic text alike" (g. 98) — and as one of the
two with variations of its own: "for a Dash or **Double** line style, additional
dash patterns and **double line options** can be selected" (g. 99).

**The model is a gap and nothing else.** `Stroke::doubleGap` is the clear space
between the pair, in multiples of the width, and 0 is a single stroke. In
multiples of the width for the reason `dash` is: a double hairline and a double
12pt rule then read as the same style rather than as one pair touching and one
pair far apart. A length and not a preset index, so a build whose options table
has changed still draws the gap the drawing was made with — the rule §35.1 took
for a profile's samples and §13.13 for a bitmap's pixels, one more time.

**The options are ours.** The guide says there are double line options and does
not say what they are, so `Doubles::presets()` is four gaps of our choosing, on
exactly the footing the brush library (§30.2) and the pressure profiles (§35)
are on. What the guide gives is the shape of the feature: one drop-down beside
the style that has variations, which is why §10.3's single `Style variations`
control switches lists rather than a second drop-down appearing.

**The geometry is two stroker passes.** The pair is the set of points whose
distance from the spine falls between half the gap and half the gap plus the
width — which is one pass at `gap + 2·width` with another at `gap` taken back
out of it, both flat-capped. The alternative was offsetting the curve by ±gap/2
and stroking each result; it was not taken because offsetting a **closed**
outline — a rectangle, an ellipse, a glyph — folds on itself at every concave
corner, and an offsetter that survives those is a boolean operation with extra
steps. Qt's stroker already survives them.

**The inner pass is added reversed, not subtracted**, and that is a correctness
choice rather than a micro-optimisation. `QPainterPath::subtracted` returns an
**even-odd** path; `Svg.cpp` writes `fill-rule: nonzero` for stroke ink outright,
because a scatter brush's stamps overlap and the overlap has to read as ink
(§30.1). A pair built by subtraction therefore draws correctly on the canvas and
**exports as one filled slab with the gap closed up** — right in the window and
wrong in the file, which is the connector row's fault in a different costume and
no easier to spot. Adding the inner band reversed under a winding rule makes the
winding number 1 between the strokes and 0 in the gap, so the ink is correct
under the rule every consumer here already assumes. It also does no boolean
clipping at all, which on a glyph or a long freeform spine is the expensive and
the fragile half of the work. The two forms were measured equal on a straight
line, a closed rectangle and a hairpin before the choice was made.

Two consequences of that, both deliberate and both visible:

- **The ends are butted**, square to the spine, whatever the Cap radio says. A
  double line's ends are the ends of a *pair*; a round cap applied to the region
  rather than to each stroke turns the two ends into one U-turn.
  `Measure::ribbon` has always taken the same position about derived geometry,
  for the same reason. Join and mitre limit *are* honoured — a corner is a
  corner on both strokes at once.
- **Double and Dash are exclusive.** Two parallel dashed strokes whose dashes do
  not line up is not a style anything in the panel could explain, and the Line
  Style radio is a choice between seven in any case. Every style setter clears
  the other two mechanisms; a file carrying both is drawn as a double line and
  the dash is ignored.

**One ink, one chokepoint.** The pair comes out as a filled path, like a brush's
and a profile's and for §30.1's reasons, and it comes out of `Scene::strokeInk`
— so the canvas, the SVG, the EPS, the PDF, the printer, `paintedBounds` and the
hit test all got it from the same place and none of them was edited. A stroke
carrying a brush *and* a gap draws the brush: a brush is the more specific
claim, and it can only have arrived from a file.

**The connector row got it from the other end.** §7.26 #8's Solid / Dash /
Double are *derived* geometry — a connector has no pen for Qt to dash or to
double — so all three are built in `Measure::ribbon` and ride in
`Node::path()` (§37.3). That row's Double used to write `dash = {1, 1}`: one on,
one off, a **dotted** line under a control labelled Double, and
`syncConnectorRow` read the style back by guessing from the dash array
(`dash.value(0) > 2`), so the round trip was self-consistent and still wrong.
Both halves are gone: the row sets the gap, and the row reads the gap.

### 30.12 The brush editor: eight fields, and where each of them lives

§30.8 admitted for a long time that there was no brush editor. This is it.

Serif shot 1,046 words on this one feature — *Create your own brushes in Serif
DrawPlus*, the longest DrawPlus tutorial in the index after the X8 Quick Start —
and the order it demonstrates things in is the order the dialog is laid out in.
What it shows: export your artwork as a PNG; right-click the Brushes tab ▸ Add
Stroke Brush or Add Spray; name it and browse to the file; trim the transparent
margin off each end with two sliders; pick how the body repeats; move two
dividing lines so the source splits into **head, body and tail** and only the
body repeats; raise the **minimum pressure sensitivity** so a very light stroke
is visible instead of nothing; and, for a spray, set spacing, horizontal jitter,
size jitter, opacity and rotation. `doc/Brushes.h` already noted that the guide
names almost none of the built-in brushes, so there is no library to copy — but
an *editor* is behaviour, and `docs/CLEAN-ROOM.md` permits implementing described
behaviour.

**The brush is still `Doc::BrushDef`, with eight more numbers.** There is no
second type and no "made brush" flag. A brush you made is a brush: the renderer,
both vector exporters, the printer, hit-testing and the gallery cell all read it
through `Brushes::outline()` and `Brushes::tone()` exactly as they read a
built-in, and none of them was edited to know an editor exists.

| Field | What it is |
| --- | --- |
| `trimLeft`, `trimRight` | fractions of the source width cropped off each end, ≤ 0.45 each |
| `headSplit`, `tailSplit` | the two dividers, as fractions of what the trims left |
| `minPressure` | a floor under §C's pressure profile, 0–1 |
| `jitterAlong` | `scatter`'s displacement taken *along* the stroke |
| `opacity` | one opacity over the whole ink |
| `repeat` | the §7.16 #8 mapping a stroke is **given** when the brush is applied |

Each of those is a decision, and these are the five worth reading.

**The trim is a crop, not a resized copy.** The pixels stay in `assets` exactly
as they were exported and `tone()` samples a narrower source rectangle, so the
trim is re-editable and there is never a second encoding of the same artwork in
the document. §13.13's content-addressed store is what makes that free.

**Three parts are the brush's; stretch-versus-tile is the stroke's.** §30.10 put
`BrushRepeat` on `Stroke` and argued it there: how long the stroke is decides how
the photo falls along it. That argument is unchanged, so the dividers — which cut
the *source image* and have nothing to do with the stroke's length — went on the
brush, and the mapping stayed on the stroke. `tone()` builds an explicit list of
**runs**, each a stretch of the stroke and the source columns it shows: the head
once, the body per `Stroke::brushRepeat`, the tail once. One list, because "where
is the next join" now has three answers and one list is easier to be right about
than three cases in a condition.

`BrushDef::repeat` is the one place that looks like a duplicate and is not. It is
a **default**: the Brushes panel writes it into `Stroke::brushRepeat` when the
brush is applied, the same way the Brush tool opens on `Brushes::defaultName()`.
Nothing renders from it. Without it a brush you made as a tiling one arrives
stretched until you find the context bar's drop-down, which is a worse answer
than one extra field.

**Minimum pressure is a floor, not a remap.** `outline()` already multiplied the
stamp width by `profile(t)`; it now multiplies by `max(minPressure, profile(t))`.
A floor is literally what the control says, and the rest of the curve is
untouched — the far end of a Taper Both stroke is the same width it was. It is
inert on a stroke with no profile, which has no pressure to be insensitive to.

**Opacity is one number over the one path.** §30.2 rejected per-stamp alpha and
still does: the ink is a single filled outline and that is what buys one object
in an EPS, an SVG and a PDF, a `contains()` for hit-testing, and a gradient that
ramps across the whole stroke. A whole-brush opacity costs none of those.
`Brushes::inkOpacity()` is the one reader, and there are three call sites —
`Scene` (so the canvas, the printer and the PDF), the SVG writer (which multiplies
it into `fill-opacity`, so the file still says it in one attribute) and the EPS
writer (which **says it was dropped**, because PostScript has no alpha at all —
the same note a transparent fill already gets). This is not §7.16 #5's Opacity:
that is the *tool's*, written once into `Stroke::paint.alpha` at the moment a
stroke is committed, where this is the brush's and applies to every stroke drawn
with it.

**`jitterAlong` is in `reach()`.** A stamp slid forward off the last point of the
spine is ink outside the spine's bounding box; bounds that said otherwise would
clip it, and with culling on would drop it at the edge of a repaint — §30.4's
argument, one more field. It draws from hash channel 5, so every other jitter's
stream, and therefore every brush drawn before this section, is bit-identical
(§30.3).

**The file writes a field only when it is not the default.** A duplicate of a
built-in — which is still what the panel's Add makes — therefore writes exactly
the bytes it wrote before this section existed, and a reader bounds every one of
the eight on the way in rather than trusting it. An unknown `repeat` reads as
Stretch, the same answer §4 gives an unknown nib: the file opens.

**Two things are deliberately not in.** There is **no category control**: a brush
the document carries *is* in My Brushes — `Brushes::available()` says so by
overwriting the field, and §10.3's eight categories are the spec's eight — so a
free-text category would be a box the gallery has nowhere to show. g. 56's
right-click also makes a new category; that needs a category list in the document
and is a card of its own. And there is **one dialog, not Serif's two**: Add
Stroke Brush… and Add Spray… open the same `BrushDialog` with different starting
sliders, because both of them edit the same `BrushDef` and a second dialog would
have been a second place for the same eleven controls to drift.

---

## 31. Workspaces, and the panel that is not in the dock

UI-SPEC §11's docking rules need two things written down: the file a saved
layout lives in, and what happens to a panel's *widget* when the panel leaves
the dock. The second is the one that bites.

### 31.1 A floating panel is moved, not rebuilt

A panel body is built once, lazily, and `Panels::wire` gives it its behaviour
at that moment — the Colour wheel is connected to the selection, the Layers
tree to the document. So floating a panel must **move that widget** into the
floating window and move it back again, never build a second one:

| What the panel is doing | Where its body widget lives |
| --- | --- |
| a tab in a group | that group's `QStackedWidget` page |
| floating (§11.1) | the `FloatingPanel` window |
| open as a rail overlay (§11.3) | the overlay widget over the canvas |
| closed (§11.1) | parked back in its group's page, no tab |

A closed panel keeps its body for the same reason: it is reopened from View ▸
Studio, and a panel that came back inert would be worse than one that never
came back. Nothing in the dock destroys a panel body.

Two consequences worth stating, because both were bugs first:

- **A panel that comes back goes back where §10.1 put it**, not on the end of
  the tab strip. The group keeps the spec's membership list and the current tab
  order separately, and a re-dock inserts at the spec position among the tabs
  that happen to be there.
- **Closing a floating window has to hand activation back.** Hiding the active
  window leaves the application with no active window at all, and a keyboard
  shortcut with no active window to belong to never fires — so F4 silently
  stopped folding the dock after a floating panel had been docked again.

### 31.2 The rail opens a panel *over* the canvas

§11.3's collapsed dock is a 26px rail, and a rail icon opens its panel as a
temporary overlay rather than giving the dock's 272px back. That is the whole
point of the state: at 1024px the dock costs a quarter of the window, and a
rail that had to expand to be used would be a slower way of not collapsing.

The overlay closes on a click anywhere outside itself, which needs an
application-wide event filter — installed when the overlay opens and removed
when it closes, never left in place. A permanent one costs a call on every
event the application delivers, and §26's 5,000-object pan measures it: the
pan went from 12.7ms a frame to 17.5ms, straight through the 16.7ms budget,
for a filter that was watching for a click that could not happen.

### 31.2.1 The drag, and why it collapses on the release

§11.2's drag is a tab carried onto another group's strip, out of the dock to
float, or — from a floating panel's title bar — back over a strip to dock
again. The drop indicator is drawn in the chrome, as the spec asks: a wash and
a 2px outline over the group that would take the panel, and a caret where in
the strip it would land. A ghost window would be a picture of the panel
somewhere the layout is *not* changing.

Two of §11.2's targets are **not** in: dropping on a group's top or bottom
edge to split it into a new group, and on the dock's left edge to make a second
column. Both need a dock whose group count is not §10.1's three, which is a
bigger change than the gesture that reaches it.

The trap, and it is a general one: §11.3 collapses a group when you click the
tab that is already up, and Qt's `tabBarClicked` fires on the **press**. So a
drag that starts on the current tab folded the group under the pointer before
it had moved anywhere, and then the drop landed on a 24px strip that was no
longer where the body had been. A gesture that can turn into a drag has to
decide on the release.

### 31.3 The workspace file

`AppConfigLocation/workspaces.json`, overridable with
`GRAPHICARTIST_CONFIG_DIR` like the preferences and the recent list. Kept apart
from `preferences.json` for the reason §25.2 gives: a layout changes as a side
effect of working, and a corrupt write must not take the preferences with it.

```json
{
  "schema": 1,
  "currentName": "Default",
  "current": { "dock": {...}, "bottom": {...}, "toolbars": {...} },
  "saved":   { "Colour and pages": { ... } }
}
```

`current` is §11.5's "the layout in effect at exit is restored at launch" —
which is **not** Restore Last Session (g. 16). That one is about documents;
this one is about the window, and a workspace never travels inside a `.jai`,
because opening somebody else's drawing must not rearrange your window.

The `dock` object is `StudioDock::saveLayout()`: per group, its membership, its
tab order, the active tab, whether it is collapsed and how tall it is; then the
floating panels with their geometry, the closed panels, and the dock's own
width and collapsed state. The `bottom` object is the bottom dock's height,
collapsed state and active tab — *not* which tabs it has, because that is the
document's mode (§21.1) and not the workspace's business.

**Restoring is partial on purpose.** `restoreLayout` applies the keys it is
given and leaves the rest alone, so a layout written by an older build is an
instruction rather than a reset — a panel it has never heard of keeps its
place instead of vanishing. Which is why a built-in layout that means "put
everything back" has to say so explicitly, with an empty `closed` list: an
*absent* key means "change nothing".

### 31.4 The four built-ins are read-only

Default, Drawing, Animation and Presentation are code, not file entries, so
they cannot be edited away. Saving over one makes a copy — `Animation` becomes
`Animation 2` — rather than refusing, because the layout is already on screen
and the person asked to keep it. Manage… can delete the user's own and never a
built-in, for the simple reason that a built-in is not in the file to delete.

---

## 32. DrawPlus — `.dpp`, read through a converter

`just a DRAWcreator` has been the only thing on this machine that opens a
Serif DrawPlus drawing, which is why `graphicartist.desktop` spent JAN-263
claiming two types and not three: there is no DrawPlus reader in this
repository, and claiming a type you cannot open puts a named handler in front
of a file it can only fail on. JAN-272 closes that, but not by writing a
reader.

### 32.1 Why this is a converter and not a reader

CLEAN-ROOM's open question 1 already named the route: export the drawing to
SVG from something that reads it, and import that. `drawcreator` — a few
hundred lines of Python in the serif-linux repository, `serif/drawplus.py` and
`serif/drawplusole2.py` — is that something, and it reads **both** tiers of
`.dpp`, which matters because they share nothing but the extension:

| Tier | Container | What reads it |
| --- | --- | --- |
| DrawPlus X3 and later | ZIP of SerifXML | `serif/drawplus.py` |
| DrawPlus 4/5 (Jan's, November 2001) | MS-CFB compound file | `serif/drawplusole2.py` |

So `io/DrawPlus.cpp` is a converter driver. What `just a... GRAPHICartist`
knows about
DrawPlus is three extensions and one command line, and the format knowledge
stays in the one repository that is allowed to have it (JAN-100, JAN-105).

### 32.2 Three extensions, by name and not by content

`isDrawPlus` is `.dpp`, `.dpa`, `.dpx`, case-insensitively — the three globs
serif-linux's `drawcreator.xml` declares for `application/x-serif-drawplus`,
and case-insensitively because Jan's own two drawings are named `.Dpp`.

By extension, which is the same answer the MIME database gives and for the
same reason: the one signature an X3 `.dpp` carries for certain is ZIP's own
`PK\003\004`, and a `.jai` is a ZIP too. Sniffing would be *worse* than the
glob here, not better — `xdg-mime query filetype` on a pre-X3 `.Dpp` answers
`application/vnd.ms-office`, because the OLE2 magic is real and beats the
glob. A file whose content says "compound file" is still a DrawPlus drawing.

`.dpa` and `.dpx` are in the type's globs and are not in DRAWcreator's
readable set, so one of those reaches the converter and is refused by name.
That is the right way round: the question `isDrawPlus` answers is "is this a
DrawPlus file", and a template this build cannot convert is still one.

### 32.3 The command line

```
drawcreator FILE --export DIR --embed-images
```

with `NO_COLOR=1`, because the summary it prints is parsed and serif-linux's
theme module puts escapes in it for a terminal that can take them. Not
`--quiet`: that summary is the only honest account of what the conversion
lost, and §32.5 relays it.

One SVG per page, `page-001.svg` upwards, sorted by name because the number is
zero-padded for exactly that reason — a multi-page drawing does not map onto
one SVG, and stacking the pages into one document would be a lossy answer
dressed as a complete one.

The converter is looked for in three places in order: `$GRAPHICARTIST_DRAWCREATOR`,
`PATH`, then `~/.local/bin/drawcreator`. The last because a process the desktop
started does not necessarily have the session's PATH — a `.desktop` `Exec` runs
under whatever environment the launcher hands over — and looking in the one
place DRAWcreator's own installer writes to is what makes a double-click behave
the same as a terminal run. The first is the whole answer when it is set: named
and not executable means "there is no converter", rather than falling through
to one nobody asked for, which is what the tests point at a stub with.

Ten seconds to start, sixty to convert. A pre-X3 drawing is an MFC object graph
walked in Python and the poster takes about a second; a minute is "something is
wrong", not "this is a big drawing".

### 32.4 What the SVG reader had to learn

The drawing arrives as an SVG written by another program, and three things
every editor that is not this one writes were being dropped on the way in.
All three are §5 changes, not DrawPlus ones, and they fix every import:

- **The root's unit.** `width`/`height` state what the page is physically and
  the `viewBox` states how many user units span it; the ratio is what one user
  unit is worth. A Serif application's unit is the point, so a converted
  drawing came in at 72/96 — three-quarter size, with no warning. The scale is
  applied to the outermost nodes once at the end, never during the walk: a
  group's children are relative to the group, and a scale folded in twice is a
  scale squared. Only when the two ratios agree to 0.1%, since a file whose
  `width`/`height` stretch its own `viewBox` is better read as the `viewBox`
  than as an aspect change nobody asked for. Our own writer emits millimetres
  against a pixel viewBox, where the ratio is 1 but for rounding — hence the
  band, and a real unit mismatch is 4/3 or 25.4/96 and nowhere near it.
- **`inkscape:label` and `sodipodi:insensitive`**, a layer's name and its lock.
  Without them an imported drawing's layers all came back called "Layer N".
- **`sodipodi:namedview` is skipped**, beside `defs`, `style` and `metadata`.
  It is the editor's own view state — page colour, grid, current layer — not
  artwork, and not skipping it attached "skipped unsupported element
  &lt;namedview&gt;" to every SVG any editor had ever touched.

### 32.5 Stapling the pages, and never writing the `.dpp`

Each `page-NNN.svg` goes through `Svg::load` on its own and contributes its
first page. Two things have to be fixed up as they are joined:

- **Ids are per document.** Each page came out of its own read with its own
  counter, so without renumbering page 2's "node 3" is page 1's — and
  selection, hit-testing and undo are all by id.
- **Assets are content-addressed**, so two pages that place the same
  photograph contribute one asset and there is nothing to rename.

The converter's own summary is relayed into the hint bar rather than swallowed:
the object counts, the count it could not place, and each `note:` line after
them. A page that arrives three objects short has to say so. `Written to DIR`
is dropped — that is the converter telling a terminal where the files went, and
the directory is a temporary one nobody can look in.

**The `.dpp` is never written to.** `MainWindow::importDrawPlus` calls
`Editor::reset` with **no path**, so the first Save asks where to put it.
Giving the editor the `.dpp` path would make Ctrl+S write a `.jai` over Jan's
archive copy of a drawing from 2001, which is the one outcome this must not
have. It is an import, like §5's SVG, and sits beside it for that reason.

`--export` on the command line reads a `.dpp` too, through the same three-way
branch in the same order (§23.8). That interface reports for the window, and a
file that opens in one and not the other would make them two applications.

### 32.6 What it comes to on the real drawings

The three files this was built against, converted and rendered through
`--export`:

| Drawing | Page | Objects | Not placed |
| --- | --- | --- | --- |
| `corpus/synthetic/sample-drawplus.dpp` (X3 tier) | 2 × A4 | 9 in 4 layers | — |
| `child labour poster.Dpp` (DrawPlus 4/5) | A3 | 13 in 2 layers | 3 |
| `Drawing.Dpp` (DrawPlus 4/5) | A4 | 1 in 2 layers | 1 |

A3 for the poster is the converter's reading and not a guess: DrawPlus counts
in twips, `CPage` says 11905 × 16837, and no other unit divides. It renders at
1123 × 1587 px, which is A3 at 96dpi, and the rulers in the window agree.

The objects that are not placed are artistic text, whose outlines are not in
the spread at all — DRAWcreator recovers the poster's words as text but has no
geometry to export, so `just a... GRAPHICartist` shows the figure and says in
the hint bar
that three objects are missing from it. That is the honest answer and it is
the reason §32.5 relays the summary rather than dropping it.

### 32.7 The type is claimed and the default is not taken

`install.sh` puts `application/x-serif-drawplus` on the `MimeType=` line, which
is what gets `just a... GRAPHICartist` into "Open With" for a `.dpp`. It
deliberately does
**not** take the default: the converter's answer is lossy, and `just a
DRAWcreator` holds the reader and opens the drawing in Inkscape with its layers
and its text. That is the better place for a double-click to go.

The claim is made even on a machine with no `drawcreator`, because the failure
is then a dialog naming the format and what reads it — which is the whole of
JAN-272 — rather than JAN-263's "Could not open" over an empty window. The
installer warns at install time rather than leaving that to be discovered.

Not taking a default is not the same as leaving one alone, which is the trap
JAN-263's record-and-restore was written for: with nothing recorded the desktop
picks by cache order, so claiming a type is enough to take it. The `.dpp` needed
one more guard than the SVG did. `xdg-mime query default` walks `<sub-class-of>`
when nothing is recorded, and an X3 `.dpp` is declared a subclass of
`application/zip`, so on this machine "what opens a DrawPlus drawing" answers
`firefox.desktop` — an entry whose own `MimeType=` has never heard of the type.
Writing that back would not restore a preference, it would invent one, and it
would take the type from `drawcreator.desktop`, the only entry that does claim
it. So `type_default` checks the answer against that entry's own `MimeType=`
before treating it as a default: SVG still records Firefox, which genuinely
claims it, and the `.dpp` records nothing.

`application/pdf` and `image/x-eps` joined the same list when §39 landed, and
they are the clearest case of the rule rather than an exception to it: a
double-click on a PDF means "show me this", and what this application does to
one is **convert** it. That is a thing to ask for from a menu. Both are
recorded and restored the same way, because claiming a type with nothing
recorded is enough to take it.


---

## 33. The session, the templates, and the file that is not the recent list

`AppConfigLocation` holds five files, and the whole reason this section exists
is that two of them are easy to confuse with each other. They answer different
questions, and what tells them apart is not what they keep but what **removes**
something from them:

| File | Question it answers | Removed by |
| --- | --- | --- |
| `recents.json` | what have I opened? | the list falling off the end, and nothing else |
| `session.json` | what was open when I stopped? | File ▸ Close |
| `workspaces.json` | what did the window look like? | View ▸ Workspace ▸ Manage… |
| `preferences.json` | what did I decide? | nothing; every key has a default |
| `shortcuts.json` | which keys did I move? (§38) | Reset, and Reset All |

All five take the `GRAPHICARTIST_CONFIG_DIR` override, so the test suite and a
side-by-side build never write the real ones. So does the sixth thing in here,
which is not a file at all: the `templates` directory of §33.3.

### 33.1 Restore Last Session is about documents, and is written as you work

g. 16: "Instead of launching the Startup Assistant, DrawPlus can restore your
last session. This option opens the file you most recently saved." Three
properties, each of which is a line in `Session.h`:

- **Most recently touched first.** `Session::note` is called when a document is
  opened and when one is saved — the two moments at which a path becomes the
  thing you were last working on, and the same two that feed `Recent::note` —
  so "the file you most recently saved" is `documents.first()`. Noting a path
  twice does not list it twice, or the head of the list would stop meaning
  anything.
- **Written as you work, not at exit.** A session written only on the way out is
  a session lost to the one thing nobody controls. Crash recovery (§25.6) is a
  different mechanism for a different thing: a snapshot left behind means a
  crash and offers back work that was *never saved*, where this holds paths to
  files that were, and restoring one is an ordinary open.
- **File ▸ Close removes a document; exiting does not.** That is the guide's own
  note — "remember to close the DrawPlus program at the end of your session (as
  opposed to closing individual drawings)" — and it is the one rule that tells
  this file apart from `recents.json`, which never forgets anything because you
  closed it.

That last one is wired to the **menu item** and not to `MainWindow::newDocument`,
which is what `File ▸ Close` happens to call. `File ▸ New` goes through the same
function and must *not* empty the session, so a forget placed in the shared
function would have been wrong in a way nothing on screen would show. The item
reads the path before closing and forgets it only if the close actually
happened, because `confirmDiscard()` can refuse.

A path that no longer exists is dropped when the file is **read** and never when
it is written. A document on a share that is not mounted today is not gone, and
pruning it on write would lose it for good the first time the application ran
without the share — the same rule, for the same reason, as `Recent::load`.
`EngineTest::theSessionKeepsWhatWasOpenAndPrunesOnlyOnTheWayOut` asserts the
file still names the absent document after an unrelated write, which is the
half a prune-on-write would quietly break.

### 33.2 Two settings, not one three-way, because the pair has no dead state

The guide offers restoring two ways — "on an ad hoc basis when you open
DrawPlus, or choose to always restore the last session by default" — so there
are two separate things to say, and `Prefs` says them with two booleans:

| | `showStartScreen` | `restoreLastSession` |
| --- | --- | --- |
| default | `true` | `false` |
| question | do I want the Assistant? | do I want my work back? |

`restoreLastSession` **wins**, because g. 16's wording is "*instead of*
launching the Startup Assistant". The obvious alternative is one `onStartup`
enum of `Assistant` / `LastSession` / `Blank`, and it was written that way
first. It is worse, for one reason: with two flags the combination *both on* is
not a dead state, it is the most useful behaviour in the feature —

> restore my last session, and if there isn't one, show me the Assistant.

An enum cannot express that at all; it forces someone who wants it to pick
which half to lose. So `offerStartScreen` tries the session first and falls
through to the Assistant when there is nothing to restore, rather than leaving
a blank window with nothing offered — which on a first run with the box ticked
would read as a failed launch. The shell case counts calls to the dialog runner
rather than inspecting the result, because which path ran is the thing being
asserted.

Nothing migrates. `showStartScreen` keeps the meaning and the default it has
always had, which is the point of adding a key beside it instead of replacing
it: the one preference a person deliberately turned *off* is not one to
reinterpret, and a `preferences.json` written before this reads back as the
same window it described.

`File ▸ Restore Last Session` does **not** consult either flag — asking for the
session is asking for it — and it is disabled, with the reason in its status
tip, when there is no session. A greyed item that does not say why is
indistinguishable from one that is broken.

### 33.3 A template is a document, and the directory is the only thing that says so

`AppDataLocation/templates` — a directory beside the four files above, taking
the same `GRAPHICARTIST_CONFIG_DIR` override, holding ordinary `.jai` documents
(`app/src/Templates.*`). There is no template format, no `.dpx` as X8 has, and
no flag inside the file. A template is a document that happens to live there.

That makes **one rule** carry the whole feature:

> Using a template produces a new, *untitled* document. The window never adopts
> the template's path.

X8 gets that guarantee from a separate extension. We get it from
`MainWindow::newFromTemplate` calling `Editor::reset(d)` with no path, so the
first `Ctrl+S` on a drawing made from a template asks where to put it. Get this
wrong and `Ctrl+S` out of habit writes the drawing over the sample it came from
— which is the one mistake in a template system that costs somebody the
template, and it is invisible: the window looks identical either way. It is
also not noted as a recent or a session document, because nobody opened a
drawing; they started one.

`File ▸ Save As Template…` is the other direction, and it is a **copy out**:
the document in the window is not renamed, not marked saved and not given the
template's path. A drawing that came to look saved because a template was
written from it is a drawing somebody closes without saving.

The name is the label and the file name both, so everything a file name cannot
hold becomes a space — `Half/term: sheet` is written as `Half term sheet.jai`
and still reads as what it was called. An apostrophe is **kept**: `Jan's sheet`
is legal on every platform this ships on and is what people type. The name is
never rejected at the prompt; a label with the file system's rules leaking into
it is a label nobody can predict.

The four built-ins are built in **code**, the way `Workspace::builtIns()` is,
and not shipped as `.jai` assets: a sample that has to round-trip through the
reader to be shown is a sample that breaks when the schema moves. Each is a
page in the unit it is specified in — 85 × 55 mm, A4, 1080 × 1080 px, A4
landscape — with **guides where the thing you align to is**, because a margin
is drawn and does not snap where a guide snaps, and a sample that tells you
where the safe area is and then leaves you to eyeball it is half a sample. For
three of them that is the margin box; for the storyboard it is the two gutters
between the columns and the one between the rows, since its frames already sit
on the margins.

A directory that does not exist is a first run and not an error; the built-ins
are all there is until somebody saves one. Evidence is
`EngineTest::everyBuiltInTemplateBuildsAPageAndYourOwnRoundTrips` for the store
— all four built-ins, because the shell suite only ever picks the first — and
`ShellTest::aTemplateStartsAnUntitledDrawingAndSaveAsTemplateDoesNotTakeTheDocument`
for the two paths through the window.

---

## 34. The overlays, and why they are not layers

§4 item 18 and g. 165: "the region, shown as a bounding box, is actually a
layer overlay which can be resized, repositioned over the export area and
shown/hidden". Ours is a rectangle on the document and deliberately **not** a
layer. A layer would turn up in the Layers panel, in the layer menus and in
the drawing itself, and an overlay is none of those — it is a thing you aim,
not a thing you draw on.

There are two, one per item on the control's arrow menu, and nothing
distinguishes them except who reads them:

| Overlay | Read by | As |
| --- | --- | --- |
| Export Overlay | `File ▸ Export ▸ Picture…` | `PictureExport::Area::SelectedArea`'s region |
| Print Overlay | `Print…` and `Publish PDF…` | `Print::Range::Overlay` |

### 34.1 `visible` and `rect` are two fields on purpose

```json
"exportOverlay": { "visible": true, "rect": [120, 80, 400, 300] }
```

The rectangle outlives the switch. Turning an overlay off and on again has to
bring back the region you set, not the page — otherwise every trip through the
menu throws away the aiming, which is the only work the feature asks of
anybody. So `rect` is written whether or not `visible` is set, and a null rect
means "never placed", for which the page is the first answer. An overlay that
first appeared as a dot in the corner would be a control nobody could find.

The two fields also sit in different rows of §24.1's table. Moving the
rectangle is an **edit** — one undo entry, told once on release, by the same
preview mechanism as a guide (§24.2) — while showing or hiding it is an
**aid**: no undo entry, because Ctrl+Z after turning an overlay on should undo
your last edit and not the turn, but dirty, because it is in the file.

### 34.2 What `Range::Overlay` does to a sheet

`Print::Placement` gained a `source` rectangle: the part of the page that goes
into the placement's slot, null for the whole page. Every other range leaves it
null, so nothing else changed shape.

It is on the placement rather than read out of the document inside the painter
because `sheets()` is the one answer to "what is printed where" — the preview,
the PDF writer and the paper all ask it, and a painter that consulted the
document directly would be a second place for that answer to come from. The
auto-rotate question, the fit and the scale are then all asked about the
*source* rather than the page, because the source is what will be on the sheet.

`Range::Overlay` prints **one** page, the active one, for the same reason
`Range::CurrentSelection` prints only the pages the selection is on: the same
rectangle on page four is not the thing anybody aimed at. With no overlay
placed it prints the whole page and says so in the job's warnings rather than
printing nothing.

`Overlay` is appended to the `Range` enum and to the dialog's drop-down in the
same order, because `PrintOptionsForm` indexes one straight into the other —
`setHasSelection` disables `Current Selection` by its enum value. A value
inserted in the middle would renumber every range in every saved job.

### 34.3 A region has a name, and the name is also a file name and a fill

g. 166 puts four controls on a selected Export Overlay — Export Name, Export,
Make Bitmap Fill, Make Vector Fill — and the first of them is a third field on
the record:

```json
"exportOverlay": { "visible": true, "rect": [120, 80, 400, 300], "name": "front cover" }
```

Absent when nobody has typed one, so a file written before the field existed
and a file whose field is empty are the same file. It is a **label**, with no
directory and no suffix: the format is chosen in the export dialog, and a name
carrying `.png` would be fighting it. The Print Overlay carries the field for
the same reason it carries `rect` — they are one record — and nothing reads it.

The name is in `rect`'s row of §24.1's table and not `visible`'s: it is
content somebody wrote, so Ctrl+Z has to take it back. It is **merged** under
one key (§24.2), because a name is typed and a stack with one entry per letter
is a stack nobody can get out of.

Two places read it. `Export ▸ Picture…` opens its file chooser on it, through
`Templates::stemFor` — the same rule a template's name becomes a file name by,
so `front/back` is offered as `front back.png` rather than refused at the
prompt — and only when the area being exported **is** the region, since a name
aimed at one rectangle has nothing to say about the whole page. And the two
Make … Fill commands name what they make after it.

Those two are the same command in two media, and they land in two different
places for the reason §§13.11–13.13 already give:

| Command | Makes | Lands in |
| --- | --- | --- |
| Make Vector Fill | a `Doc::Pattern` of every object the region touches | `Document::patterns` — My Patterns |
| Make Bitmap Fill | the region rendered at 96 dpi, transparent | `Document::bitmaps` — and `assets` |

`Document::bitmaps` is new and is the one load-bearing part of this. A bitmap
fill holds a *key* into `assets` (§13.13) and `collectAssets()` drops a key
nothing points at, so a fill made from the page and not yet painted on anything
is a fill the next Ctrl+S throws away — invisibly, because the Fill swatch goes
on showing it until the file is reopened. An entry in My Bitmaps is the
reference that keeps the pixels, on exactly the terms a bitmap fill in My
Styles and a photo brush in My Brushes are kept on (§30.10). There is no new
gallery category for it: `Textures::inDocument` already answers "the images
this drawing can fill with", and a fill made from the page belongs in that
answer beside the photographs on it.

Three decisions inside the pair:

- The **region is the tile**, not the ink inside it. Two shapes in the corner
  of a wide rectangle tile wide, with the paper they were given, because the
  rectangle is the thing somebody aimed and the empty paper in it is part of
  the rhythm they aimed at. Geometry that leaves the region is kept rather than
  clipped — `Doc::Pattern::image` draws the eight neighbouring tiles anyway, so
  what goes out of one edge arrives back through the other.
- The bitmap is rendered **transparent**. The page is the one thing a region
  always covers, so a fill carrying the paper would put a white block behind
  every shape it was painted on.
- Both land on the **active Fill swatch** as well as in the library, so the
  next object drawn wears what you just made. Neither touches the drawing: the
  overlay selection is exclusive, so there is nothing selected to apply a fill
  to, and a command that silently repainted the artwork it was made from would
  be unforgivable.

### 34.4 Selecting a region, and what Delete does to it

An overlay is painted as chrome and was deliberately not selectable, which is
what §8's **Export overlay** row and §9's bar for the same selection had to
answer first: a row swaps on a selection type, and there was no selection to
swap on.

It is held on the canvas (`CanvasView::overlaySelected`) and **not** in
`Editor::selection()`. An overlay is not a node: it has no id to put in that
list, and everything that reads it — align, group, delete, every styling edit —
would have to learn about a member that is not an object. What the two have in
common is only that one of them is what the context toolbar is about.

So they are **exclusive**. Selecting a region lets the objects go and selecting
an object lets the region go, which is what makes the delete key answerable at
all:

| Key | With a region selected |
| --- | --- |
| `Delete` | the overlay comes **off the page**; the rectangle is kept |
| `Esc` | the region is deselected and stays on the page |

Delete cannot mean "delete the artwork inside it" — nothing was selected, and a
key that threw away a drawing because a chrome rectangle was over it is the
worst bug this feature could have. It cannot mean "forget the region" either:
that is the aiming, and the aiming is the only work the feature asks of
anybody. What is left is the same thing the menu item's tick does, and
`visible` and `rect` being two fields (§34.1) is what makes it expressible.

Two states are closed off rather than left to be discovered. Selecting an
overlay turns it **on**, because a selection nobody can see is the one state
this must not reach; and an overlay turned off from anywhere — the toolbar, the
Pointer row, the arrow menu, an undo — stops being selected, so the row cannot
stay up over a region that is not on the page. Only the Export Overlay has a
row: §8 and §9 name one and not two, and the Print Overlay's commands are the
Print dialog's. It is still selectable, and Delete and Esc still mean what they
mean; it just has no bar.

---

## 35. Pressure profiles

§C's "pressure-profiled strokes", and the Pressure Profile `drop` UI-SPEC gives
the Pencil (§7.7 #2), the Brush (§7.16 #6) and the Line panel (§10.3).

What the guide asks for is narrow and clear. A pen tablet reports pressure; for
everyone else "DrawPlus can simulate pressure sensitivity when using your
mouse", and what that buys is "realistic lines of varying width" (g. 27,
g. 59). The simulation is a **profile**: a curve picked from a list, which the
stroke then adopts.

### 35.1 A profile is a curve, and a stroke carries its name

`Pressure::Def` is a list of width multipliers evenly spaced along the stroke,
read by linear interpolation, plus the `min` and `max` of the range they run
between — the panel's Min / Max width. Samples rather than a formula, because
UI-SPEC's chart is draggable and a curve you can pull a point out of has to be
stored as points.

`Doc::Stroke::profile` is a **name**, exactly as `Doc::Stroke::brush` is and
for the same reason (§30.1): editing a profile has to change every stroke
pointing at it, and a stroke holding its own copy of the curve could not be
told about the edit. The built-in library is a table in `Pressure.cpp`.

**The library is ours.** The guide names no profiles — it shows a drop-down and
says you can make your own — so there is no list to match, which is the same
situation the brushes (§30) and the stencils (§28) are in. Seven shapes, each a
different answer to what a hand does to a pen rather than seven settings of one
answer: `Taper In` and `Taper Out` for a stroke begun or finished in the air,
`Taper Both` for the calligrapher's stroke that anybody reaching for this
feature is reaching for, `Swell` and `Pinch` for the same symmetry without the
ends vanishing, `Flick` for the asymmetric press-hold-release, and `Ripple`,
which is the only one whose look depends on how long the stroke is.

**There is a document half, and §G's Pressure panel is what put it there.**
`Document::profiles` is My Profiles, beside My Brushes (§30.1) and for the same
load-bearing reason rather than for tidiness: `Stroke::profile` is a name, so a
drawing that travelled without the profiles it was drawn with would arrive
drawn with an even pen. The field is omitted when the list is empty, so a
drawing that uses only presets writes nothing for it. `PressureDef` therefore
lives in `Doc.h` with `BrushDef`, and `Pressure::Def` is an alias for it, so the
library's own vocabulary did not have to change.

`Pressure::resolve(name, d)` looks in the **document first**, and that ordering
is the whole mechanism behind the panel's draggable chart. A built-in cannot be
edited — it is a row in a static table — so dragging a preset's chart saves a
profile of the preset's own name into the document, which overrides it: every
stroke naming it follows the drag immediately, the Profile drop still shows one
row of that name, and Delete profile takes the override away and puts the preset
back. `Pressure::available(d)` is that merge, and is the list the drop-downs
show. One undo entry per drag, through `Editor::EditRun`, rather than one per
pixel of it.

### 35.2 The ink is one filled path

A profiled stroke is not a pen — a pen has one width — so it is ink, in exactly
the slot §30 puts a brush stroke's ink in and for the same reasons: one filled
outline is something an SVG, an EPS and a PDF can each say in one object, that
hit-testing can ask `contains()` of, and that a gradient or a transparency ramp
applies across as a whole.

`Pressure::outline` builds it from **a quad per flattened segment plus a disc at
each joint**, unioned by the winding rule, rather than by offsetting the spine
analytically. An offset curve crosses itself at a hairpin and a tight loop; a
winding union of overlapping convex pieces cannot. Two consequences, both
stated rather than discovered:

- **A profiled stroke's joins are round**, whatever `Doc::Stroke::join` says.
  That is what a nib does, so it is the right answer rather than a tolerated
  one — but it is an answer, and the Line panel's Join buttons do not reach it.
- **A closed spine has a width step at its seam.** A profile is a thing with a
  start and an end; a loop is not. The curve runs once round and the two ends
  meet, which on `Taper Both` is a visible notch. Smoothing it would mean
  deciding the profile means something else on a closed path, and a rectangle
  whose Taper Both looked like Swell would be worse than one with a seam.

Caps are honoured — round, square and flat — because they are the ends of the
ribbon and the ribbon has ends. A single-point subpath is a dot with a round cap
and nothing with the other two, which is what a zero-length line already looks
like.

The half-width never quite reaches zero (0.01px). A quad of width 0 is not a
point, it is an empty subpath, so a stroke tapering to nothing would stop a
visible distance short of where it was drawn.

`kMaxSegments` caps the piece count at 4,000 the way §30.3's `kMaxStamps` caps
the stamps, and for the same reason: a Pencil trace across a 10,000px page must
not cost tens of thousands of subpaths on every repaint. Past the cap vertices
are skipped, so the stroke reads very slightly straighter — a sub-pixel claim on
a path that long.

### 35.3 A brush stroke is profiled, not replaced

A brush already lays ink down. So a profile on a brush stroke scales the
**brush's own stamps** — `Brushes::outline` takes the profile as a function of
position along the stroke and multiplies it in beside the brush's own `taper` —
rather than drawing a second ribbon over the top. There is one ink per stroke,
always, which is what `Scene::strokeInk` exists to guarantee: the canvas, the
SVG, the EPS and the printer ask it rather than each composing the two engines
and one of them getting it wrong.

The brush's `taper` and the stroke's profile are deliberately **not** the same
control. A taper is a property of the brush and the same on every stroke drawn
with it; a profile belongs to the stroke. Asking for both gives a stroke
narrower at the ends than either, which is what asking for both means.

### 35.4 The file, and an unknown name

`profile` is written only when the stroke has one, so every drawing made before
this section writes exactly the bytes it wrote then. A name this build cannot
resolve draws as **the plain pen the rest of the stroke already describes** —
the same fallback an unknown brush name takes (§30.5), and for the same reason:
a file from a later build should open and show its artwork, not refuse.

### 35.5 What is not in

- **Opacity does not vary along the stroke.** The guide's p. 27 mentions
  varying width *and* opacity. Width is here; alpha along a path is not
  something any stroke in this application has, pressure or not — §13.2's paint
  model puts opacity on the paint and the Transparency panel's Level applies to
  the whole of it. Doing it for one kind of stroke would mean per-piece alpha,
  which is the thing §30.1 turned down for the brush engine after weighing it:
  it would cost the single filled outline that the SVG, the EPS, the PDF and
  `contains()` all depend on.
- **A profile's samples cannot be moved sideways.** The chart drags a sample's
  height and only its height: where a sample sits *along* the stroke is its
  index, so dragging one sideways would mean resampling the curve. That is a
  different operation and not one g. 59's chart offers.
- **Pressure, tilt and a profile all compose**, which is not a gap but is the
  thing to know. §25's Tablet preference scales the whole stroke's width by the
  mean pressure of the drag; the Tilt toggle widens it by the mean lean, up to
  half again at full tilt; a profile shapes the width *along* it. Three
  different things a hand does, so they multiply rather than compete, and the
  panel's two toggles are how you ask for fewer of them. Tilt is **off by
  default**: several styluses report a constant tilt, and an always-on input
  would then scale every stroke by a factor nobody asked for.

---

## 36. The Gallery

§C's "gallery of ready-made objects, drag onto page, add your own" (g. 52) and
UI-SPEC §10.3's Gallery panel: a Folder over a Category over a grid of named
thumbnails, with Add, Delete and Rename on the designs that are yours.

### 36.1 A design is artwork in a unit box

`Doc::DesignDef` is a name, a folder, a category and a **`Node`** — not a path.
That is the difference between this and the `StencilDef` next door (§28), and
it is the point: a stencil is an outline cut out of a card, where a design is a
whole object with fills, strokes and, when it has more than one shape, a group.
A drop has to give you the coloured thing the thumbnail showed.

The artwork is held in a **unit box** — it fits (0,0)–(1,1) — so
`Gallery::nodeFor` is the one place a design becomes a size on the page. Three
things fall out of that and none of them needs a second mechanism: dropping a
design at 25% zoom gives the same object as dropping it at 400%; every design
in the grid is the same size as its neighbours; and a design made from
something you had scaled up on the page comes back at the gallery's own size,
because `Gallery::fromNodes` normalises on the way in. The fit is uniform, so
nothing gets squashed by being stored.

**The library is ours.** The guide names the six folders — Clipart, Home,
Office, School, ShapeArt, Web — and exactly one category inside one of them
("Clipart (like Animals)"). It names no design and shows none large enough to
copy. So the folders and that one category are the guide's; the other fourteen
categories and all the artwork are not. Each design is built from a small
vocabulary of shapes in `Gallery.cpp` against one shared nine-colour palette,
for the reasons §30 gives for the brushes and §28 for the stencils: one
definition that the canvas, both vector exporters, the printer and the
thumbnail all read, resolution-independent, and a library that costs nothing in
the binary. A page with four designs from four folders on it should not look
like four clip-art packs.

### 36.2 Two drags, and neither carries artwork

The Gallery is the only grid in the window you can drag out of *and* drop onto.
Both mime types are **identifiers**:

- **Gallery → page** (`application/x-graphicartist-design`) carries the
  design's *name*. The canvas resolves it against the library and the document,
  which is the same lookup a stroke's brush name takes — so a drag cannot place
  artwork that disagrees with what the gallery is showing, and a name nothing
  resolves says so rather than dropping nothing, which is what a drop that
  missed looks like.
- **Page → Gallery** (`application/x-graphicartist-selection`) carries
  *nothing at all*, because the selection it came from is still the selection.
  An in-process drag of a document's own objects does not need a wire format,
  and inventing one would be a second thing to keep in step with the file.

A Move drag that leaves the canvas becomes the second of those
(`CanvasView::handOffToDrag`). A drop into the gallery is a **copy**, so the
partial move has to be put back — and one `undo()` does it exactly, because a
whole gesture is one undo entry (§24.2). Only when something actually moved: a
press at the very edge that leaves on its first frame has pushed no entry, and
undoing then would undo whatever the user did before.

Both ends have a second, aimless path, which is UI-SPEC §9's standing rule that
a gesture is a shortcut and never the only way in: a **click** on a thumbnail
places the design in the middle of the view, and the panel's **Add** button
stores the selection. The guide's own gesture is the drag; the click and the
button are for the times a drag is awkward, and they run the same commands.

**Two Qt traps, both paid for here** (the fourth and fifth of §18's kind):

- `QAbstractScrollArea` copies `acceptDrops()` onto its viewport when the
  viewport is *created*, which is before a subclass constructor body runs. A
  view that turns drops on afterwards therefore has a viewport that still
  refuses them — and the viewport is the widget a drag lands on. `DesignGrid`
  calls `viewport()->setAcceptDrops(true)` explicitly; without it the grid is a
  drop target that never hears a drop.
- `QAbstractItemView::dragMoveEvent` decides whether the drop is on an *item*,
  and refuses one that lands in the empty space below the last thumbnail —
  which, in a gallery you are adding to, is most of the panel. It is overridden
  as well as `dragEnterEvent` for that reason alone.

`QDrag::exec` enters the platform's own drag loop and only a real pointer can
end it, so `CanvasView::dragRunner` is a replaceable seam, like the window's
file choosers and `Panels::textChooser`. Every case in the GUI suite installs
one, so a case that happens to drag past the canvas edge cannot wedge the run;
the case that drives the gesture on purpose uses it to deliver the drop.

### 36.3 A design is addressed by name

Built-ins resolve before the document's own, so a drawing cannot shadow one by
reusing its name: two thumbnails in the same drawing saying "Oak" and placing
different artwork is a worse outcome than a design of yours that has to be
renamed. Rename therefore refuses any name anything already answers to, the
built-ins included, and Delete refuses a built-in by name rather than appearing
to work.

A design read out of a file is forced into **My Designs** whatever its `folder`
field says, for the same reason: one claiming to be in Clipart would sit beside
the built-ins answering to a name they own.

### 36.4 The file, and where My Designs lives

`designs` is written only when the document has some, so every drawing made
before this section writes exactly the bytes it wrote then. A design's artwork
goes through the same `nodeJson` every object on a page does — which is what
lets a design hold anything a drawing can, effects and groups included, without
a second serialiser to keep in step.

Here the guide and this application **disagree, deliberately**. g. 53 says a
design of yours is "made available in any DrawPlus drawing": per-machine state.
These ride in the *document*, like My Styles (§20), My Stencils (§28.4) and My
Brushes (§30.5), for the reason that line gives every time — a drawing you send
someone arrives with what it was made from, and there is no hidden per-machine
store for a design to vanish into. The cost is stated rather than hidden: a
design you make in one drawing is not in the next one you start. The Gallery's
built-in library is in every drawing, which is what the guide's sentence is
mostly about.

### 36.5 What is not in

- **No sub-categories inside My Designs** beyond the one a design is filed
  under when it is stored. g. 53 mentions "My Designs (or sub-category of
  that)"; a design here takes the category the panel was browsing, and there is
  no way to make an empty one.
- **No drag onto an existing category to re-file a design.** Rename is the only
  way to change a stored design, and moving one between categories means
  storing it again.

## 37. Dimension lines and connectors

§B's two technical-drawing tools. The guide's tool table (p. 49, g. 50–52) asks
for scale drawings with live labels and for flowchart connectors that stay
attached, and both of those are statements about what happens *after* you draw
the thing — which is why neither of these types stores the geometry you see.

### 37.1 Derived, and what that means here

A `Doc::Dimension` is two pins and a format. A `Doc::Connector` is two pins and
a routing. Neither holds a line. `Measure::refresh` turns the record into a
`QPainterPath`, `Curve::fromPainterPath` turns that into the node's `cmds`, and
everything downstream reads those commands as the filled path they are.

A pin (`Doc::Pin`) is an object id and a **port**, not a coordinate. That
indirection is the whole of "stays attached": the connector does not remember
where the box was, it asks where the box is. A port of −1 means *whichever face
is nearest*, re-chosen on every refresh.

The name is `Pin` and not `Anchor` because `Editor::Anchor` already means a
corner of a selection's bounding box. Two unrelated things both called an anchor
is how a reader comes to believe one is the other.

### 37.2 Why the refresh lives in `Editor::apply`

```cpp
State before = m_state;
State after = before;
fn(after.doc, after.selection);
Measure::refresh(&after.doc);          // <- here
if (after.doc == before.doc && after.selection == before.selection)
    return;
```

Two properties come from that position and from no other.

**Every edit, not the ones somebody remembered.** `apply` is the only mutation
path in the application (§3), so a move, a resize, a rotate, a group, an
ungroup, a delete, a paste, a style application, a boolean, a layer change and a
page change all refresh. The mutators themselves contain no mention of these
types. A dimension that updated on `nudgeSelection` and not on
`setPlacementSize` is the defect this placement makes unreachable.

**One gesture, one undo entry, and undo restores the label.** The rebuild is
inside the snapshot the command pushes, so the `before` state holds the old
geometry *and* the old label. Refreshing after `apply` instead would leave undo
restoring an object to where it was with a dimension line still reading the
number from where it had been.

It also keeps `apply`'s "a no-op edit lands no undo entry" rule intact, which is
why `refresh` returns a bool and why `Node::operator==` compares `cmds` for
these types as well as the record: a dimension whose *measured object* moved has
an unchanged record and a changed outline, and only the outline can see it.

### 37.3 One filled path, not a pen stroke

A dimension line draws three different things at once — thin lines, solid
arrowheads, and a text label — and a node has one `Stroke` and one `Paint`. With
a pen, the renderer and all four exporters would each have needed to learn that.

So the geometry carries the width: `Measure::outline` strokes the spines into
ribbons with `QPainterPathStroker`, places the arrowheads as filled paths, adds
the label as glyph outlines, and unions the three. This is the argument §30
already makes for a brush — ink rather than a pen — applied to a second case.

What it bought, measured in
`EngineTest::aDimensionAndAConnectorRoundTripAsTheirRecordAndNotTheirOutline`:
`Scene`, hit-testing, the marquee, the PDF, the printer and the EPS writer all
took both new types with **no case of their own**, because each of them asks
`Node::path()` what the object looks like. In the model the only change is one
`case` in `Node::path` itself, and it is there to ask for **non-zero winding**
rather than even-odd — a path made of ribbons, heads and glyphs that overlap
would otherwise have holes punched in it wherever two of them did.

**The SVG writer is the exception, and writing that case is what found it.** It
picks an *element* per node type, and there is no SVG element for "whatever
`path()` says" — so a type it has never heard of falls off the end of its switch
having written no element at all, and then writes attributes onto nothing. Two
`case` labels beside `NodeType::Path` fix it. The lesson is cheap and worth
writing down: "it needed no change downstream" is true exactly of the consumers
that go through one accessor, and a consumer that switches on the type instead
will fail *silently*, which is why the round-trip case asserts the SVG has
paths in it rather than trusting the claim.

The cost, stated: `Stroke::hairline` cannot be honoured. One device pixel at any
zoom is not a length, so there is nothing for geometry to be. A hairline
dimension line is drawn half a document pixel wide, which is the thinnest fixed
answer that still prints.

A derived node's own `t` is always the identity, and its commands are in the
space of whatever holds it — the page-space outline mapped back out of
`parentTransform`. That is what lets a connector be grouped with the boxes it
joins and still land on them.

### 37.4 The file carries the record and not the outline

`.jai` writes `dimension` / `connector` and no `commands`. `Jai::read` runs
`refresh` as its last step, so a document that has come out of a file is
complete and renderable without anything else having to remember to finish it.
`Editor::reset` refreshes too, and that is not redundant: a document built in
code — a template, `Document::blank`, a drop out of the gallery — never passes
through the reader at all.

A file that carried both could disagree with itself, and there would be no way
to tell which half was right. Worse, a drawing opened by a build whose router had
changed would show the old route under the new rules for ever — the stored path
would win, silently, and the only symptom would be a flowchart that looked
subtly wrong and could not be made right by moving anything.

A pin writes its fallback point `x`/`y` **even when it is on an object**, which
is deliberate: a drawing whose flowchart box was deleted still has somewhere for
its connectors to be, and one whose ids cannot be resolved for any other reason
degrades to lines in roughly the right place rather than to a star at the origin.

For that to be worth anything the fallback has to be *live*, so
`Measure::rememberWhere` puts each pin's point back on the port it currently
resolves to on every refresh. The first version did not, and the symptom was
exact: a connector built from two object pins has no coordinates of its own, so
deleting one of its boxes snapped it to the origin. Caught by
`aTwentyNodeFlowchartStaysJoinedWhileItIsDragged`, which deletes a box and then
asks where the connectors went.

### 37.5 What `Route around objects` does and does not promise

An orthogonal three-leg route has exactly one degree of freedom: the coordinate
of its middle leg. So §7.26 #2 is a one-dimensional search, not a planner — the
candidates are the default midpoint plus each obstacle's two cleared faces, and
the first that clears everything wins.

There is a second shape, and the first version of this did not have it. Two
ports **facing each other** across an obstacle are usually collinear, so the
three-leg route degenerates to the straight line between them — and then no
choice of corridor does anything at all, because the leg being moved has zero
length. `Measure::bypass` is the five-leg route that goes over or under the
obstacle instead, and its middle leg sits a whole pixel *outside* the already
cleared box, because `segmentHitsRect` counts a graze as a hit (which is the
right answer to "does this pass through") and a candidate laid exactly on a face
would score as badly as the route it was replacing.

Candidates are tried cheapest shape first and only replace the incumbent on
**strictly** fewer collisions, so a tie keeps the simpler route and the same
drawing routes the same way twice.

**It can still fail, and the failure is known.** A target walled in on every
side it could be approached from has no candidate that clears, and the route
comes back as the best of a bad set. A full planner (A\* over a visibility grid)
is the alternative; it was not taken, because a flowchart's connectors are short
and the search above handles every case one actually draws.
`EngineTest::aConnectorGoesRoundAShapeRatherThanThroughIt` measures the toggle
in **both** directions for that reason — off is *expected* to cross, so the case
cannot pass against a router that always detours.

Two ports facing different axes get a single-corner L, which has no free
parameter at all, so `routeAround` has nothing to vary there and says so.

A connector is **not** an obstacle. Crossing one is §7.26 #3's jump, and only the
**newer** of any two crossing connectors jumps — two bumps at one crossing reads
as a mistake, and "the line you just drew goes over" is what a person expects.
Jumps go into the route's own polyline rather than being drawn over it, so they
round with #4's corner radius, dash with #8's line style, and export with no
special case anywhere.

### 37.6 Cost

`refresh` is O(derived nodes × top-level objects on the page) with `routeAround`
on, because each connector tests candidate routes against the page's boxes.
Obstacles are the page's **top-level** objects rather than every descendant: a
group is one thing on a flowchart, and routing between the members of a group
would be routing through the thing the group draws.

`EngineTest::aTwentyNodeFlowchartStaysJoinedWhileItIsDragged` drags twenty boxes
of a twenty-node, twenty-four-connector chart and prints the figure whether it
passes or not.

### 37.7 Two stages, because the gesture has three points

A mouse drag has two ends and g. 50's gesture has three points, so the dimension
tool is not one drag. The drag fixes **what is being measured**; then the tool is
*armed* — no button down, `mouseMoveEvent` setting `lineOffset` from the signed
perpendicular distance to the pointer, the next click placing it.

A stage rather than a second drag because the offset is the one part of a
dimension line a person judges **by eye against the artwork**, and they cannot do
that while holding the button that fixed the span. The armed state is also the
only gesture in the application that is in progress with nothing held, which has
two consequences worth writing down: `Esc` is the only way out of it, and
`setTool` has to clear it, because a dimension line left waiting would be
committed by the next click under whatever tool came after.

Snapping to a connection point **is** the attachment, and one function does both
halves: `CanvasView::pinAt` answers "which port is the highlight under the
pointer on" and "which object will this press attach to", so those two cannot
disagree about what you are about to catch. Its reach is in screen pixels like
every other snap in the application.

The readout (`CanvasView::measureReadout`) is built from the node the gesture
*would* make rather than formatted independently, so the number in the hint bar
and the label that lands on the page are one string computed one way. A readout
with its own formatting is a readout that eventually disagrees with the drawing.

### 37.8 What is not in

An **angular dimension measures a bearing** — the angle the span makes with the
page's +X axis — and not the angle between three points, because the record holds
two pins. A three-pin angular dimension is the fuller reading of g. 51 and is not
here.

A connector from an object **to itself** is refused rather than drawn: there is
no route the search can improve, and the thing it looks like you meant is a
dimension line.

A **curved** connector carries no jumps. Jumps are legs of the route's polyline
(§37.5) and a curve is one cubic laid over the same two ends, so there is no leg
to put one in.

There is no way to **re-pin** an existing dimension or connector by dragging its
end: the geometry is derived, so there is nothing on it to grab, and the Node
tool is refused on both types for the same reason. Changing what one measures
means drawing another.

The way **out** is `Convert to Curves`, which is the only command either type
answers: it hands back the drawing of a measurement instead of the measurement,
exactly as Release does to a blend. Nothing is converted — the commands already
are the outline — what changes is that nothing will rebuild them again. Both
records are cleared on the way, which is not housekeeping: a stale `Dimension`
left on a path is a measurement that would come back to life if the type were
ever set back.

---

## 38. The shortcut map

`shortcuts.json` is the fifth file in `AppConfigLocation` and takes the
`GRAPHICARTIST_CONFIG_DIR` override like the other four (§33), so the suite and
a side-by-side build never write the real one. It is the keyboard, and it is
**not a `QSettings`** for the same reason none of the others is: nothing in this
tree persists through one, and a key somebody rebound is exactly the kind of
decision that has to survive a restart in a file a person can read.

The defaults are UI-SPEC §3.1's table and §5.1's `Key` column, written out in
`Shortcuts::defaults()` — in **code**, the way `Workspace::builtIns()` is. A
default that had to be read back out of a file is a default that breaks when
the schema moves, and these are what the window falls back to when the file is
missing, unreadable or refused.

### 38.1 A command id, and three kinds of them

| Kind | Id | What it addresses |
| --- | --- | --- |
| menu | `File ▸ Open…` | the `QAction` of that path — the same id `MainWindow::m_actions` holds |
| tool | `Tool: Pointer` | a §5.1 Drawing-toolbar slot, by its label |
| window | `Window: Collapse Studio` | a key with no menu item behind it; §11.3's F4 is the only one |

The id is the menu path and not an opaque slug because the path is already the
window's own name for the command — one lookup table, not two — and because a
path that stops existing is then reported by name instead of binding nothing.
`node tools/check-shortcut-parity.mjs` resolves every menu id against §3's own
tables and fails on one that is not there.

### 38.2 The file holds the difference, not the keyboard

```json
{ "schema": 1, "bindings": { "Arrange ▸ Group": "Ctrl+Shift+J", "Tool: Brush": "" } }
```

Only the commands whose key is **not** the default are written. A full copy of
the keyboard would freeze it: a default corrected in a later version — and two
of them were corrected the week this file was added — would never reach anybody
who had opened the dialog once, because their file would go on asserting the old
answer for all fifty-three.

An empty string is a command deliberately bound to **nothing**, which is a
different statement from absent: absent means "whatever the default is", empty
means "I took this key away". `Clear` in the dialog writes the second.

A sequence is stored as `QKeySequence::PortableText` — `Ctrl+Shift+J`, not a
keycode — because the file is meant to be read, and because a keycode is a
promise about a keyboard layout that the file cannot keep.

### 38.3 A conflict is refused at the point of binding

`Shortcuts::Map::bind` returns `Refusal::Taken` and names the holder, and
changes nothing. It does not accept the binding and sort it out later, and it
does not quietly drop the other command's key.

That is not tidiness. Two `QAction`s on one sequence is Qt's
`Qt::AmbiguousShortcut`: **neither** of them fires, the key appears to be dead,
and nothing on screen says why — so a map that allowed a conflict would let
somebody take away a working key by assigning it, and the only symptom would be
two commands that stopped answering. The dialog therefore shows the holder's
name in the refusal, because "that key is taken" without saying by what leaves
the person to find it by pressing things.

The universe a conflict is checked against is the **whole** map — menu
accelerators, tool keys and the window keys together — because one keyboard is
one namespace. `V` is the Pointer tool, so `V` is not available to a menu item,
and the dialog says the Pointer tool is why.

### 38.4 What a hand-edited file may not do

The file is readable, so it is editable, so it can say things the dialog would
have refused. Read order:

1. Start from `defaults()`.
2. Apply every binding whose command exists and whose key parses. An id that is
   no longer a command is **dropped** rather than kept — the same rule as a
   session's missing document, for the opposite reason: there is nothing it
   could ever bind to again.
3. Then look for a sequence held twice. The first holder in `defaults()` order
   keeps it and the rest are **cleared**, not reset to their defaults — a reset
   could collide a second time, and a cleared command is visible in the dialog
   as a row with no key, where a silently shadowed one is visible nowhere.

Applying all the overrides before resolving collisions is what makes the result
independent of the order the file happens to list them in. A reader that applied
them one at a time and refused as it went would give two different keyboards for
two orderings of the same file.

### 38.5 Qt's standard keys are a list, and `setShortcut` takes the first

`QKeySequence::StandardKey` is not a key. It is a per-platform *list*, and
`QAction::setShortcut` binds `list.first()` and discards the rest — so a window
built out of standard keys has a keyboard that is nowhere written down and that
nobody has read. Measuring it on Qt 6.12/Linux found two shipped defects:
`QKeySequence::Close` is `Ctrl+F4, Ctrl+W`, so `File ▸ Close` answered to
`Ctrl+F4` and not to the key everybody presses; and `QKeySequence::Quit` is
**empty**, because Qt leaves Quit to the platform theme and the X11 theme offers
none, so `File ▸ Exit` had no shortcut at all while the source said it had the
standard one.

So the map holds text. §3.1's third column still names the standard key where
there is one, and `ShellTest::everyShortcutIsBoundWhereTheSpecSaysAndFires`
compares our text against `QKeySequence(standardKey)`'s own first answer for
each of those rows — so a platform that disagrees fails a case rather than
moving a key quietly. The two rows above are named there as deliberate
departures, with the measurement as the reason.

### 38.6 What is not in

**Alternates.** One command holds one sequence. A row that could hold a list has
no answer to "which of these am I taking" when a conflict is refused, and the
dialog's key field is one field. `Ctrl+Y` for Redo is Qt's own first answer here
and the only one bound; `Ctrl+Shift+Z` is not a second way in.

**A context.** Every binding is a window shortcut. A per-tool or per-panel
keyboard — the same key meaning two things depending on focus — is how a
shortcut becomes untestable, and nothing in §3.1 asks for one. The text caret
is the exception that already exists and is not in this map: `CanvasView`
answers `QEvent::ShortcutOverride` while text is being edited, so typing `v`
into a text object types a `v` instead of selecting the Pointer tool.

**Importing a keyboard from somewhere else.** There is no shortcut-scheme
format to import and no second scheme to switch to.

---

## 39. PDF and EPS, coming in

The two formats §J's import line asked for, and they are **one feature with two
answers** rather than two importers. `File ▸ Import ▸ PDF` and
`File ▸ Import ▸ EPS` were items in the spec with nothing behind them until
this landed; both are now wired, and `File ▸ Open` routes a `.pdf`, `.eps`,
`.epsf` or `.epsi` to the same place, by extension and in the same pass as the
SVG and the `.dpp` (§32).

Both are **imports and not opens**: `reset()` is called with no path, so the
first Save asks where to put the document. Ctrl+S must not write a `.jai` over
somebody's PDF, which is the same rule and the same reason as §32's.

`--export` reads them too, and that is not a bonus — it is §32.3's promise kept.
`ExportCommand::readDocument` holds the same readers in the same order as
`openFile`, because a file that opens in the window and cannot be rendered by
the command line would make that interface a different application from the one
it reports for. There is one acceptable difference: a PDF's per-page route goes
in the hint bar, and there is no hint bar in a pipe, so the command line gets
the warnings and not the summary.

Nothing here writes either format. The PDF *writer* is Qt's, through `Print`
(§22.7); the EPS writer is ours (§23.6). A reader and a writer of the same
format in this tree share no code on purpose — see §39.5.

### 39.1 One imaging model, two spellings

A PDF content stream and the page body of an EPS describe the same thing in the
same way: a postfix stream of numbers and operators over a graphics state,
building paths and painting them. They differ in **spelling** and in almost
nothing else.

| | PDF | PostScript |
| --- | --- | --- |
| move, line, curve | `m` `l` `c` | `moveto` `lineto` `curveto` |
| close, rectangle | `h` `re` | `closepath` — (none) |
| fill, stroke | `f` `f*` `S` `B` | `fill` `eofill` `stroke` — (none) |
| save, restore | `q` `Q` | `gsave` `grestore` |
| matrix | `cm` | `concat` `translate` `scale` `rotate` |
| colour | `g` `rg` `k` (and `G` `RG` `K`) | `setgray` `setrgbcolor` `setcmykcolor` |

So `app/src/io/PageStream.*` is **one** interpreter with two operator tables,
and `Pdf` and `Eps` are the two front ends that find the bytes and say what
space they are in. Writing it twice would have produced two readers that drifted
apart, and the drift would have been invisible: both would still have opened
their own format's files.

Cairo makes the argument for us. The EPS it writes — which is the EPS Inkscape,
GTK and most of Linux produce — defines **PDF's** spellings as PostScript
procedures in its prolog and then writes the whole page in them (§39.4). A
reader that knew only PostScript's names would find nothing it recognised in a
file full of `m`, `c`, `re` and `f`.

Three differences between the two spellings are real and are honoured:

- **PostScript has one current colour and PDF has two.** The lower-case/upper-
  case pair *is* PDF's distinction, so `setrgbcolor` sets the fill and the
  stroke and `rg` sets only the fill.
- **PostScript's `clip` takes effect at once; PDF's `W` waits** for the
  painting operator after it. That is what makes `W n` a clip that draws
  nothing, and it is modelled as a pending flag rather than two code paths.
- **PDF has `B`, a fill and a stroke of one path, and PostScript has not.** One
  `B` is one node here wearing both paints; the same drawing in an EPS arrives
  as two nodes, because cairo had to write the outline twice.

What comes out either way is `Doc::Node`s with geometry in **document pixels**
and an identity transform — a painted path is a path, not a transform over a
unit shape — so everything that lands is editable with the Node tool on
arrival. The graphics state's clip becomes §7.20's `clip` on the nodes it
cuts, and on the ones it does not it becomes **nothing**: cairo opens almost
every page with a `rectclip` of the whole page, and taking that literally
would give every object on every imported page a clip the reader cannot see,
cannot have wanted, and would have to Release one at a time. `0 w`, which both formats define as "the thinnest line the device can
draw", becomes §10.3's **hairline** and not a width of zero, which would
vanish. Dash lengths are divided by the width once, because ours are multiples
of it and theirs are lengths (§13.5).

### 39.2 PDF: the objects are found by scanning, not by the xref

A PDF's objects are located by **scanning the whole file** for `N G obj`, not by
reading the cross-reference table. That is deliberate, and it is the shorter
and the stronger of the two:

- there is nothing here that needs random access. Every object is read once on
  the way to the page tree, so an index into the file buys nothing;
- an xref is three formats — the classic table, the 1.5 xref stream, and a
  `/Prev` chain of either over an incrementally updated file — and a reader
  that got any of them wrong would fail on a file that opens everywhere else;
- a scan reads a file whose xref is **wrong**, which is the commonest defect in
  PDFs in the wild and is what every other reader's repair path does.

What a scan cannot see is which of two definitions of one object number an
incremental update meant. Later wins, which is what an update is. The scan also
resumes past each object's own body rather than past its header, so a
compressed stream containing the bytes `obj` is never read as a definition.

The one case it can still get wrong is a stream whose `/Length` is an indirect
reference **and** whose compressed bytes contain `endstream`: the stream is cut
at that point on the first pass, so the scan resumes inside it. The stated
length is preferred over the cut once every object is in hand — the second pass
exists for exactly that — but an object the scan invented in the meantime is
still in the map. It is named here rather than defended against, because the
failure is loud: the page tree is not found, and §39.3's error says so and says
what to do about it.

Three things on top of that are not optional, because without any of them an
ordinary modern file has **no pages at all** rather than a named shortfall:

- **`/FlateDecode`**, through `qUncompress` — Qt's own zlib, so no new
  dependency (`docs/THIRD-PARTY.md`). It wants a four-byte big-endian size in
  front of the stream and a PDF carries no such header, so the size is supplied
  and grown. The RFC 1950 header is checked first: Qt prints
  "Input data is corrupted" for a stream that is not one, and a reader that
  handed it everything would fill a terminal with warnings about streams it was
  right to refuse.
- **`/Type /ObjStm`**, object streams. A 1.5-or-later file keeps its catalogue,
  page tree and page dictionaries inside one.
- **PNG predictors**, `/Predictor` 10–15, because an object stream is allowed
  to carry one.

`/ASCIIHexDecode`, `/ASCII85Decode` and `/RunLengthDecode` are in as well.
`/LZWDecode`, `/DCTDecode`, `/JPXDecode`, `/JBIG2Decode` and `/CCITTFaxDecode`
are **named and refused**; three of the five only ever carry pixels, which have
no vector form here anyway.

The page tree is walked from the `/Catalog`, with `/Resources`, `/MediaBox`,
`/CropBox` and `/Rotate` pushed down to each page as the spec requires, so a
page dictionary is complete on its own. A file with no catalogue, or one whose
page tree leads nowhere, falls back to every `/Type /Page` in object-number
order — the right answer, because object numbers ascend with the pages in every
writer's output and a file with a broken catalogue is exactly the file somebody
is trying to rescue.

`/MediaBox` in points becomes the page size in document pixels, the y-axis is
turned over, and `/Rotate` is folded into the same matrix — a page that says it
is turned is turned for everything on it, and doing it per object would turn
each one about its own centre.

Two more PDF-only things are read rather than refused. A `/Form` XObject's
content stream is **interpreted in place** under its own `/Matrix`, because a
form is a content stream and that is the whole of what it is (eight levels
deep, then it stops, for a form that names itself). And an `/ExtGState`'s `/ca`
and `/CA` land on the fill's and the stroke's `alpha`, because §13.2 made
transparency a property of the paint and there is nothing else to model.

A colour in an `sc`/`scn` is read by its **operand count** — one number is
grey, three are RGB, four are CMYK — which is right for the three device spaces
and right for an `ICCBased` space of that many components without having to
resolve the dictionary it was declared in. A `/Pattern` space is named and
refused.

### 39.3 PDF: placed, and who chooses

A page with anything on it that is not a path — text, an image, a shading, a
pattern, a soft mask, an operator this reader has not got — is **placed**
instead: rendered once by Qt's own PDF module (`QPdfDocument`) and inserted as
one embedded picture covering the page it came from, at 150 dpi.

That is a decision and not a fallback, and the reason is worth stating: **a logo
imported without its wordmark is a worse answer than a picture of the logo.**
The first looks finished and is wrong; the second is honestly incomplete.
Embedded and not linked, because the pixels were rendered a moment ago and
there is no file on disk for a link to point at.

150 and not 96 because a placed page is read on screen and zoomed into, and
one-to-one pixels look like a mistake the moment they are.

The choice is **per page**, and it is reported per page: `Pdf::Outcome` carries
a route for each, the hint bar leads with the summary — "3 pages — 2 as shapes,
1 placed as pictures" — and the warnings name which pages went which way and
why. A placed page and a vector page are indistinguishable in the page list,
so if the import does not say, nothing does.

`placeWhatCannotBeRead` turns it off, and that is the option somebody who wants
geometry and not a photograph of geometry asks for: the same page then comes in
as the paths it **did** have, with everything else named. Not a second code
path — the same read, with the last step declined.

A 200-page PDF stops at 64 pages and says so. It is a legitimate thing to point
at this; an import that takes a minute is not.

### 39.4 EPS: the prolog is read, not assumed

An EPS is a **program**, and that is the whole difference between reading one
and writing one. There is no PostScript interpreter here and there is not going
to be: `def`, `exch`, `roll`, `ifelse`, `forall` and the rest are named and
refused where they are reached, and a file that computes its artwork rather than
describing it comes in as the part of it that was description.

But the declarative subset is most of what tools actually write, and cairo's
prolog is the reason it is reachable at all. So a prolog's `/name { … } def`
definitions are **read**, and each one resolves one of four ways:

1. **a single operator we know** — `/q { gsave } bind def`, `/f { fill }`,
   `/rg { setrgbcolor }`. The alias is taken.
2. **an empty body** — `/BT { } bind def`. A name the file says has no effect,
   which is a statement and not an operator we lack.
3. **a body in a short table of recognised idioms** — cairo's
   `/cm { 6 array astore concat }` and its `/re { exch dup neg 3 1 roll 5 3
   roll moveto 0 rlineto 0 exch rlineto 0 rlineto closepath }`. Matched on the
   normalised token text of the body, so it is the definition that is
   recognised and not the name.
4. **anything else** — the name is **refused where it is used**, and named
   there. Not where it was defined: a procedure a page never calls has cost
   that page nothing, and warning about it would be a false alarm on every
   cairo EPS ever written.

Case 4 has one refinement. A body this reader cannot *run* it can still *read*,
and what the procedure would have done is written in it — so a definition whose
body mentions a text, image or shading operator resolves to **that** operator's
refusal. Cairo's `/Tj { show currentpoint cairo_store_point }` therefore makes a
page that draws text say it lost text, rather than say it met a procedure.

The definitions are checked **before** the spelling's own table, because a file
that redefines `m` means its own definition and not ours.

Around the definitions: a DOS EPS's binary wrapper (the `C5 D0 D3 C6` header) is
unwrapped to get at the PostScript, an `%%BeginPreview` section is cut out
before a token is read, and the page runs from the last of `%%EndComments`,
`%%EndProlog`, `%%EndSetup` and `%%EndPageSetup` to `%%Trailer` or `%%EOF`.
Everything before the page is read for definitions, because a definition is
allowed to be in the document or page setup and not only in the prolog.

The page is the file's own `%%BoundingBox`, preferring `%%HiResBoundingBox`
where there is one — a box rounded out to whole points puts the artwork half a
point off ours. The **last** one in the file wins, which answers a header that
says `(atend)`.

A file with no `%%BoundingBox` is the one hard failure: it is what makes an EPS
a thing that can be placed on a page, and without it there is no page to make
and no size to make it. A multi-page PostScript document is not an EPS and is
refused by the same rule.

An EPS whose every mark is something this reader refuses is a **successful read
of an empty page**, and it says so — "nothing in this EPS came in as shapes" —
rather than leaving an empty window to be interpreted. That is JAN-272's rule
and it is the same one §32 is built around.

### 39.5 Where the evidence comes from

`app/tests/data/` holds three files **this repository did not write**, and
that is the whole point of them: a case that read our own EPS writer's output
back through our own EPS reader would be a case about nothing, because the two
would agree about a mistake as readily as about the format.

| File | Written by | Reaches |
| --- | --- | --- |
| `cairo-shapes.pdf` | cairo's PDF surface, via `rsvg-convert` | Flate streams, an object stream holding the page tree, `re`/`m`/`c`/`B`, an `/ExtGState` with a `/ca` in it |
| `cairo-shapes.eps` | cairo's PostScript surface, via Inkscape | the prolog of §39.4, and the `Tj`/`image` procedures that stand for refusals |
| `ghostscript-text.pdf` | Ghostscript's `pdfwrite` | the placed route of §39.3, on glyphs that really are indices into an embedded font |

The two cairo files are the same drawing in the two formats on purpose: it lets
the two readers be checked against **each other** as well as against the
drawing, and it is where the honest difference between the formats shows up.

The drawing is three shapes whose numbers are in the assertions, and both
factors between the file and the page have to be undone to recover them —
points to document pixels, and the `1 0 0 -1 0 75 cm` cairo writes to turn the
y-axis over. §2 says getting a matrix composition backwards is silent and
ruinous; `EngineTest::aPdfFromSomewhereElseComesInAsTheShapesItDraws` is where
it would be caught, because it asserts the rectangle comes back at exactly
(10, 10) 80 × 40.

The fixtures are **committed** rather than generated at test time, so the cases
run on a machine with no Ghostscript, no Inkscape and no librsvg. A case that
skips is a case that is not evidence. `app/tests/data/README.md` has the command
that made each one.

### 39.6 What is not in

**Text, in either format.** A glyph in a PDF is an index into the file's own
embedded font, and turning one into an outline means parsing an embedded CFF or
TrueType and running its charstrings. That is a font engine, and it is not in
scope here. A PDF page with text on it is **placed** (§39.3), which is the
honest answer; an EPS page with text on it loses the text and says which
procedure did it.

**Images, as pictures.** An image XObject, an inline image and PostScript's
`image` are all counted and named, and on a PDF they send the page down the
placed route — so the pixels do arrive, as part of the page. What is not in is
lifting one *out* as its own `Doc::Picture` node, which would want its colour
space, its `/Decode` array and its `/SMask` honoured one at a time.

**Shadings and patterns.** §D has a gradient paint and a pattern paint, so
these could land one day. They do not now: `sh` fills the clip rather than an
object, so there is no node to put the gradient on, and a tiling pattern is a
content stream to be turned into a `Doc::Pattern` tile. Both are named; on a
PDF both place the page.

**Soft masks.** `/SMask` has no field on an object here. Named, and the page is
placed.

**Rasterising an EPS.** There is no placed route for an EPS, and this is the
deliberate asymmetry in the feature. Rendering one means running PostScript,
and the only thing on a typical Linux machine that does is Ghostscript, which
is **AGPL** — the same licence wall `docs/THIRD-PARTY.md` describes for a CMYK
ICC profile, and `docs/CLEAN-ROOM.md` allows MIT/BSD/Apache/ISC. Shelling out
to it the way §32 shells out to DRAWcreator would not create that exposure, but
it would make the feature depend on a tool most installs have not got and give
the format a second import path that disagrees with the first. An EPS's own
embedded preview is the one dependency-free raster there could be, and almost no
modern EPS carries one — cairo's does not. So: named, and not taken.

**Writing either format from here.** The EPS writer is §23.6's and the PDF
writer is Qt's. Neither has anything to do with this section.

---

## 40. Palettes

UI-SPEC §10.3's Swatch panel — its `Palette` drop-down, its Add / Delete /
Rename buttons and its Palette menu's five commands.
`Doc::Palette` in `app/src/doc/Doc.h`, the read side in
`app/src/ColourWidgets.cpp` (`namespace Palettes`), the commands in
`app/src/Panels.cpp` and `MainWindow::openPaletteManager`.

There are **two kinds of palette in this application**, and keeping them apart
is what the rest of this section is about:

| | Where it comes from | Who owns it |
| --- | --- | --- |
| Document Palette | computed from the drawing, every time it is shown | nobody — it is a view of the artwork |
| Standard RGB, Standard CMYK, Greys, Themed — Warm, Themed — Cool | generated by `Palettes::paints` | this application |
| yours | `Document::palettes` | the drawing |

`Palettes::names()` is the middle two rows; the Swatch panel shows that list
and then the document's own, under their categories.

### 40.1 A palette of yours rides in the document

`Document::palettes`, not `Prefs`. This was a real decision with a precedent on
each side — the guide's "you can even create your own palettes and palette
categories" (g. 93–94) reads as per-machine state — and it went the way every
other "mine" list in this tree has gone: `styles` (§20.1), `stencils`,
`brushes`, `profiles` (§35), `patterns` (§13.11) and `designs` (§36.4) are all
carried by the drawing.

The deciding precedent is **§36.4**, because it is the closest analogue and it
took this side *against* the guide's own wording: g. 53 says a design of yours
is "made available in any DrawPlus drawing", and My Designs rides in the
document anyway, for the reason that keeps coming up — a drawing you send
someone arrives with what it was made from, and there is no hidden per-machine
store for it to vanish into. A palette mixed for a drawing is that same kind of
thing.

What carries the other half of the guide's sentence — a palette of yours
reaching *another* drawing — is **Export… and Import…** (§40.5), which is an
explicit move you can see rather than invisible state. That is the whole trade,
and it is the same one §20 makes for styles.

**What this replaced.** My Palette used to be a `QVector<QColor>` on the panel
object. It was not in the document, not in preferences, and it **died with the
window**: the Add button's swatches were gone on the next launch and were never
in an undo entry. Moving the list here is what makes Add, Delete and Rename
ordinary edits.

### 40.2 A swatch is a reference, and `collectAssets` knows it

A palette holds `Doc::Paint`, not `QColor`, because Add adds whatever the Fill
swatch is holding — a gradient, a pattern or a §7.14 bitmap fill as readily as
a colour, which is also what the guide's figure means by a gradient palette.

A bitmap fill names an asset rather than carrying pixels (§13.13), so a palette
entry is a reference into `Document::assets` and `collectAssets()` counts it as
one — on exactly the terms a style's bitmap fill (§20) and a photo brush
(§30.10) are counted. Without that, adding a bitmap swatch to a palette and
saving would hand back a grey cell.

### 40.3 The name is a label and nothing resolves it

Unlike `Node::style`, **no object records which palette a colour came from**.
So a rename is just a new name — it cannot leave a wearer behind, which is why
`Editor::applyPaletteLibrary` needs no rename map where `applyStyleLibrary`
does. The one thing a name has to be is **unique across both lists**: a palette
of yours called "Standard RGB" would shadow one of ours in the drop-down, and
two of yours under one name would be one palette nothing could reach. Both the
panel and the Manager make names unique on the way in.

`Palette::category` is the guide's "palette categories", carried per palette
like `Style::category` rather than as a second list, and it is a heading in the
drop-down rather than a second axis of state.

### 40.4 Duplicate works on a built-in, deliberately

Duplicating "Standard RGB" resolves it and stores the result as a palette of
yours. That is the cheapest way the guide's "create your own palettes" is ever
used — you start from a palette that exists and edit it — and it is the reason
`Panels::currentPalette()` hands back a `Doc::Palette` for a built-in as well as
for one of yours. The copy's category is always `Mine`: a copy of ours is not
ours.

### 40.5 Import and Export are a `.jai`, and there is no new format

A palette library is a drawing that happens to carry only palettes, exactly as
a style library is (§20). So Export… writes a blank-page `Document` whose
`palettes` is the one you were looking at, and Import… reads the `palettes` out
of any drawing at all — including one somebody sent you.

Nothing of anybody else's is read or written. A documented third-party swatch
format would have been *legal* to read (`docs/CLEAN-ROOM.md` allows published
formats), but it would have been a second format to keep in step for no gain,
and shipping somebody's palette **data** is forbidden either way.

**One difference from Import Styles**, and it is the only place these two part
company: a drawing that carries no palettes of its own is not a failure here.
Its colours *are* a palette — that is the whole of what the Document Palette
means — so they come in under the file's own name. A drawing that carries no
styles has nothing equivalent to fall back on.

### 40.6 One undo entry per command

New Palette, Duplicate, Add swatch, Delete swatch and Rename are one entry
each, named for the command. A pass through the Palette Manager is **one**
entry however many rows it moved, like the Style Manager's, and OK on an
untouched dialog is no entry at all — an undo that undoes nothing is a press of
Ctrl+Z that appears to do nothing.

---

## 41. Replications

UI-SPEC §7.23's Replicate tool (g. 71–72), which the guide lists among X8's own
new features: "the new **Replicate Tool** creates copies of selected objects
directly on the page in repeating columns and rows, with controllable
inter-object spacing. At any time, return to the replicated objects to add or
remove copies."

That last sentence is the whole specification. A feature that stamped out copies
and forgot would satisfy the first sentence and none of the second, so this is
**§27's shape with different arithmetic** rather than a third pattern: a group
carrying a record, copies generated on the way to the screen, and one command
that bakes. Everything §27.4 says about a blend's steps is true word for word of
a replication's copies, and the places that had to learn about them are the same
five places — the renderer, hit-testing, bounds, the two vector writers.

### 41.1 The lattice

A replication is a **group holding exactly the one object being repeated**,
carrying a `Doc::Replicate`. One child and not several because the guide asks for
it twice: "remember to size the object to be replicated", and, for the spacing
mode, "ensure that the replicated objects are selected and grouped". Several
objects are grouped first and the group is what repeats — one rule instead of
two, and it makes the *cell* a box a person can see.

The cell is the original's own box inside the group, and the **pitch** is the
cell plus the spacing:

```
pitchX = cell.width()  + hSpacing
pitchY = cell.height() + vSpacing
offset(c, r) = rotate(angle) · (c · pitchX, r · pitchY)
```

Three decisions are in those three lines.

- **The spacing is the gap between neighbours, not the pitch.** "Controllable
  inter-object spacing" is the guide's own phrase, and it is why §7.23's default
  of 0 abuts the copies edge to edge instead of stacking every copy on the
  original. The pitch has to carry the cell for that to be true.
- **The angle turns the lattice and not the copies.** The tool has one direction
  control — "rotate the boundary box to set the direction in which duplicates of
  your selection will be made" — and g. 71's flag is a grid of *upright* stars.
  Turning each copy as well would be §7.24's Clone Selection tool, which has its
  own Rotate per copy and is a different feature on the same flyout.
- **Cell (0,0) is the original.** It is a real child with a real id, so
  `replicateCopies` generates `columns × rows − 1` nodes and `columns = rows = 1`
  generates none. A replication of one object is still a replication — that is
  what makes the first drag of the boundary box an edit rather than a creation.

### 41.2 Bounds are computed, not generated

This is the one place a replication cannot copy §27. `Node::localBounds()` is
asked on every hit-test, every marquee and every paint, a blend has at most 200
steps, and §7.23 allows **200 columns by 200 rows**. Generating 40 000 nodes to
measure a rectangle would make bounds the most expensive call in the
application.

It does not have to. Every copy is one box translated by a lattice offset, and
every offset is a convex combination of the four *corner* cells' offsets — so
the union of the cell box over the four corners contains the union over all of
them, **exactly** and not approximately. `Doc::replicateBox` is four rectangles
whatever the counts are, and it is declared in `Doc.h` beside `blendSteps` so
the scene graph can ask for it without knowing how a lattice is laid out.

The generated copies themselves are still `columns × rows − 1` nodes per paint,
and a 200×200 replication is genuinely slow to draw. That is the instruction the
person typed; the limit is the spec's and is not quietly tightened here.

### 41.3 The two modes are one gesture

g. 72 is explicit that one replication is dragged in both modes — "on the object
toolbar of the replicated objects, select Spacing", then "drag one of the
group's bounding box corner handles". So the mode is **tool state and not
document state**: it lives on the canvas, it starts in Replicate ("when you
select the Replicate tool, it is always started in Replicate mode"), and it is
not written to the file.

Both modes read the same dragged box, measured from the original's own top-left
corner and turned back by −angle into the lattice's frame. The two readings are
one equation solved for different unknowns, which is what stops a drag in one
mode disagreeing with a drag in the other about where the last copy's far edge
is:

```
boundary = count · cell + (count − 1) · spacing
  Replicate mode:  count   = floor((boundary − cell) / pitch) + 1
  Spacing mode:    spacing = (boundary − count · cell) / (count − 1)
```

`floor` and not `round`, because the guide's handle drag is "making the boundary
area smaller to reduce the amount of replicated objects" — a copy appears when
there is room for the whole of it and not before, and a boundary dragged back
onto the original leaves exactly the original.

The `floor` is taken with a tolerance of **a hundredth of the pitch**, so that a
boundary of exactly *n* pitches answers *n* and not *n−1*. Without it that case
turns on whether `(boundary − cell) / pitch` lands a hair above or below an
integer, which for a lattice laid out by repeated addition is not something a
caller can predict. A hundredth of the pitch is well under anything a hand can
aim at, so it settles the exact-multiple case without moving where a copy
appears.

What the tolerance does **not** do is make a dragged boundary exact. The
boundary comes from a pointer, so it goes out to an integer screen pixel and
comes back through the zoom a fraction off — and so does the cell, when the
original was itself drawn with a tool. Aiming at a cell edge can still land
either side of it. That is a property of the drag and not of this arithmetic,
which is why the shell's own case for the tool drags to the middle of the band
it means rather than to its edge.

### 41.4 Release, and what Group result means

`Release` (§7.23 #8) is the only command that makes artwork. The copies take
real ids, stop being locked, and **§7.23 #7's Group result decides where they
land**: on, they stay in the group the replication was, which is what Release
does to a blend and for the same reason; off, they are scattered into the layer
carrying the group's own transform, exactly as Ungroup scatters children.

That toggle is read by Release and by nothing else, and the reason is worth
stating: until Release there is nothing to group or not group, because the
original is already inside a group and the copies do not exist. A reading in
which it governed the live replication would have had to mean "ungroup the
thing that is holding the artwork together", which is not a state this can be
in.

`Ungroup` on §9's bar is the guide's other way out — "to delete individual
replicated objects: select the replicated group, on the object toolbar select
Ungroup" — and it is the ordinary Ungroup, which drops the replication with the
group and leaves the original loose.

### 41.5 The file

`replicate` is written only on a group that is one, so every ordinary group and
every blend writes exactly the bytes it wrote before this section and an older
file reads unchanged. The keys are `columns`, `rows`, `hSpacing`, `vSpacing`,
`angle` and `group`. Each is clamped on the way in to the range §7.23 states, so
a file claiming 5 000 columns opens as 200 rather than as a hang.

A `replicate` on a group that does not hold exactly one object opens as an
ordinary group and says so in the warnings. `Node::isReplicate()` is that check
in one place, so nothing downstream repeats it.
