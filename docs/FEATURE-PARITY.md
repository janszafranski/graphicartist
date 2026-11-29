# Feature parity checklist

The target is Serif DrawPlus X8. Sections below follow the chapters of the
published X8 user guide (`docs/reference/drawplus-x8-user-guide.pdf`, 193pp),
so every line can be checked back against the source spec. Page numbers refer
to that guide.

`P0`–`P8` tags are the delivery phase that owns the line. Tick a box only when
the behaviour works in the app, not when the code exists.

---

## A. Application frame and chrome `P1`

> Sections A and B are fully specified in `docs/UI-SPEC.md` — region metrics,
> toolbar contents, the context toolbar for every tool, Studio panels and
> docking rules. The boxes below stay unticked until the behaviour works in the
> app; the spec is the thing you build against, not evidence that it is built.

- [x] Title bar, menu bar: File, Edit, View, Insert, Format, Tools, Arrange, Window, Help `P1` — all nine menus, built from `spec/ui-spec.json`; items with no behaviour yet are greyed, not missing
- [ ] Standard toolbar (new/open/save, print, cut/copy/paste, undo/redo, zoom) — the full 19-control row is built and new/open/save/export/undo/redo/order/group work; print, PDF and the clipboard do not yet
- [x] Context toolbar below the standard toolbar that fully swaps contents per active tool and per selection type — this is the backbone of the whole UI `P1` — all 32 rows and the 10 selection overlays come from the spec, with the A/B/B2/C/D zone collapse order
- [x] Vertical Drawing toolbar, left edge, with flyout groups `P1` — 19 slots, 6 flyouts, press-and-hold or right-click to open, the group button adopts the chosen member
- [x] Right-hand Studio dock: tabbed, collapsible, detachable, re-dockable, remembered per workspace layout `P1` — all 20 panels, drag a tab between groups or out to float it, collapses to the 26px rail, layout persists across launches
- [ ] Status bar with cursor position, page/zoom controls, snapping toggles — cursor, zoom and the three toggles work; page navigation waits for multi-page documents `P4`
- [x] Hint bar: one-line contextual help for the hovered control or active tool `P1` — hovered control, then the tool's current step, then the selection, with a transient right-hand slot
- [ ] Startup screen: new / open recent / templates / learning links (p. 10)
- [ ] Restore last session on launch (p. 16)
- [ ] Measurement units + drawing scale, per document (p. 18) — units are live everywhere (rulers, fields, status bar) and the scale is stored and applied; the Drawing Scale dialog is still to come
- [x] Rulers, guides, dynamic guides, grid, snapping, pasteboard around the page `P1` — ruler ticks adapt to zoom, drag from a ruler to make a guide, snapping to grid/guides/objects/page with Alt to suspend
- [ ] Saved workspace layouts; High-DPI crispness at 100/125/150/200% — the Studio layout is saved and restored and the canvas is device-pixel correct; *named* workspaces are not built yet
- [ ] Full keyboard shortcut parity `P8`

## B. Drawing toolbar — complete tool list

Taken from the guide's tool references. Each needs its own context toolbar.

| Tool | Phase | Built | Notes |
| --- | --- | --- | --- |
| Pointer | P1 | yes | select, move, scale, smart proportional multi-object sizing (p. 68) |
| Node | P2 |  | node edit: sharp/smooth/symmetric, add/delete, join, break, close curve (p. 42) |
| Rotate | P1 | yes | rotate + shear, custom centre of rotation (p. 73) |
| Pan / Zoom | P1 | yes |  |
| Pencil | P2 |  | freehand with curve fitting (p. 27) |
| Pen | P2 |  | Bézier, click/drag segments (p. 27) |
| B-Spline | P2 |  | polygon-framework curves, convert to Bézier (p. 32) |
| Straight Line | P1 | yes |  |
| Smart Shapes flyout (QuickShapes) | P4 |  | parametric shapes with slider handles, incl. Arc and Triangle (p. 37) |
| Shape Builder | P2 |  | combine/subtract regions by painting over them |
| Flood | P3 |  | colour the area enclosed by intersecting curves; result is a real closed shape (p. 38) |
| Fill | P3 |  | drag on-canvas gradient handles |
| Transparency | P3 |  | same gradient types applied to opacity (p. 110) |
| Brush | P5 |  | natural-media + photo-quality spray brushes (p. 56) |
| Paint / Freeform Paint | P5 |  |  |
| Erase | P2 |  |  |
| Knife | P2 |  | cut objects (p. 87) |
| Crop | P2 |  | crop to shape / clip |
| Blend | P6 |  | object-to-object blends (p. 133) |
| Shadow | P6 |  | on-canvas drop-shadow handles (p. 131) |
| Replicate | P4 |  | rows/columns of copies with live spacing, re-editable (p. 70) |
| Clone Selection | P4 |  |  |
| Dimension Tool + Auto / Horizontal / Vertical / Slanted Dimension Line | P7 |  | scale drawings, live labels (p. 49) |
| Connector | P7 |  | flowchart connectors that stay attached |
| Colour Picker | P3 |  | sample colour from anywhere (p. 101) |
| Artistic Text / Frame Text | P4 |  | (p. 60) |

## C. Lines, curves and shapes `P2`

- [ ] Select one / several / inside groups / by type (p. 24)
- [ ] Draw lines, curves, closed shapes; close curve with and without a new segment (p. 31)
- [ ] Convert shape to editable curves (p. 48)
- [ ] Join, break, reverse, average, align nodes
- [ ] Boolean operations: add, subtract, intersect, exclude (p. 75)
- [ ] Contours — tiered inner/outer copies with step count and greyscale ramp (p. 78)
- [ ] Hairlines and pressure-profiled strokes
- [ ] Gallery of ready-made objects, drag onto page, add your own (p. 52)

## D. Fills, lines, colour, transparency `P3`

- [ ] Fill types: solid, linear/radial/conical/three- and four-colour gradient, bitmap, plasma, vector pattern (p. 92, 102, 105, 106)
- [ ] Vector pattern library (brick, tile, dot, screen, line, hatch) with scale, spacing, rotation, recolour; custom patterns from drawn shapes (p. 106)
- [ ] Line properties: weight, dash pattern, caps, joins, mitre, arrowheads, calligraphic, line brush (p. 97)
- [ ] Opacity per object and per fill stop; transparency gradients (p. 107, 110)
- [ ] Colour panel models: HSL wheel, HSL box, HSL sliders, RGB sliders, RGB hex, CMYK sliders, tinting — the HSL wheel, the S/L/A sliders, the RGB fields and the hex field are live `P1`; the other models are P3
- [ ] Swatch panel: document palette, standard palettes, themed palettes, custom swatches — the document palette applies to the selection (shift-click for the line colour) `P1`; the rest is P3
- [ ] Graphic styles panel, applied and detached, with Bevel & Emboss control (p. 126)

## E. Objects, layers, pages `P4`

- [ ] Copy/paste/cut/delete, paste in place, paste format (p. 66)
- [ ] Resize with/without proportion, scale line weights and effects option (p. 67) — handle and numeric resize with a proportional lock work `P1`; the line-weight and effects options are P4
- [x] Rotate, shear, flip; proportional multi-object transform (p. 68, 73) `P1` — the Rotate tool rotates and shears about a pivot you can drag anywhere, and Arrange has the fixed angles and both flips
- [ ] Group / ungroup / enter group — group and ungroup work, and ungroup folds the group's transform into its children so nothing moves `P1`; double-click to enter a group selects the child, full group entry is P4
- [ ] Align and distribute panel (p. 81) — the six aligns work from the context toolbar, one object against the page and several against their own box `P1`; distribute is P4
- [x] Z-order: front/back/forward/backward (p. 82) `P1`
- [ ] Layers panel: add, reorder, lock, hide, rename, move objects between layers (p. 83) — add, lock, hide and object selection work `P1`; reorder, rename and moving between layers are P4
- [ ] Multi-page documents, add/delete/reorder pages, master pages (p. 22)
- [ ] Arrange panel, Transform panel with numeric X/Y/W/H/rotation/shear

## F. Text `P4`

- [ ] Artistic text and frame text; on-canvas editing (p. 60)
- [ ] Character and paragraph controls; font list with previews
- [ ] Fit text to a path (p. 63)
- [ ] Flow text in a shape, linked frames, overflow indicator
- [ ] Text as curves; text with fills, strokes, effects, contours

## G. Pictures and raster `P5`

- [ ] Import pictures, linked or embedded (p. 114)
- [ ] Cutout — background removal with keep/remove brushes and edge feather (p. 115)
- [ ] Photo Filters: non-destructive filter stack incl. Vibrance, Split Tone, Tilt Shift, Clarity, vignette with position/size, gradient-mask blending, clone brush (p. 118)
- [ ] AutoTrace: bitmap to editable vectors, with tracing presets (p. 121)
- [ ] Pressure panel + graphics-tablet pressure and tilt; simulated pressure profiles (p. 58)

## H. Effects `P6`

- [ ] 2D filter effects: drop shadow (incl. contoured/variable intensity), inner shadow, glow, bevel, emboss, blur, feather (with cutoff and directional/gradient feather), outline, colour fill, reflection with ripple, Trail (p. 128)
- [ ] 3D filter effects: lighting, bevel profiles, texture, pattern depth (p. 129)
- [ ] Effects are a live, re-editable, reorderable stack per object
- [ ] Blends between two objects, step count and ramp (p. 133)
- [ ] Stencils panel (p. 136)
- [ ] Instant 3D-style on-canvas manipulation; perspective and envelope/mesh warp

## I. Animation `P7`

- [ ] Stopframe mode: Frames panel, onion skinning, frame duration, duplicate/insert frames (p. 143)
- [ ] Keyframe mode: Storyboard panel, timeline, per-object keyframes, tweening, Easing panel with editable curves (p. 147)
- [ ] Presentation Camera: slide-by-slide pan/zoom, transitions, progressive and layer-by-layer reveals, preset slide layouts (p. 168)
- [ ] Export animation: GIF, video, image sequence, sprite sheet (p. 151)

## J. Print, publish, share `P1` core / `P8` full

- [ ] Interactive print/PDF preview with imposition (p. 156)
- [ ] Print: scale, tile, fit, separations basics (p. 159)
- [ ] PDF publish incl. PDF/X-1, PDF/X-1a, PDF/X-3 (p. 161)
- [ ] Export: PNG, JPG, TIFF, GIF, BMP, SVG, native EPS, PDF (p. 163) — PNG and SVG `P1`; the rest is P8
- [ ] Export selection / page / drawing / custom area, with DPI and transparency options — page and selection, with DPI and transparency on the PNG path `P1`; custom area is P8
- [ ] Import: SVG, PDF, EPS, common raster formats — SVG (shapes, paths, groups, fills, strokes, transforms) `P1`; the rest is P5/P8
- [x] Native `.jai` document format, forward-compatible schema `P1` — zip + versioned JSON + embedded assets, round-trip tested, and a file from a newer schema is refused rather than mangled

## K. Non-negotiables that are easy to forget

- [x] Undo/redo across **every** operation, including panel edits and tool drags `P1` — every mutation goes through `DocStore.commit`; a drag is one undo step via its merge key
- [ ] Autosave + crash recovery `P8`
- [ ] 60fps pan/zoom on a 5,000-object document `P8`
- [ ] Preferences dialog: units, snapping, autosave, tablet, performance `P8`
- [ ] Accessibility: scalable UI, full keyboard operation of panels, high-contrast-safe icons `P8`
