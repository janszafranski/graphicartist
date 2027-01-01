# User Guide

**just a… GRAPHICartist** is a vector drawing and illustration application:
shapes and curves you can go back and edit, on pages you can print, with the
panels and the per-tool toolbars of the working style it was built to match.

This guide covers what the application does **today**. Where something is
specified but not finished, it says so — the last section lists every one of
them in one place, so you never have to find out by trying.

---

## 1. The window

Six regions. Nothing in this list moves, and the only one that changes as you
work is the context toolbar.

| Region | Where | What it is |
| --- | --- | --- |
| Menu bar | top | File, Edit, View, Insert, Format, Tools, Arrange, Window, Help |
| Standard toolbar | under the menus | document and clipboard commands and the zoom box. It never changes |
| Context toolbar | under that | the controls for the active tool and for what is selected. It changes completely |
| Drawing toolbar | left edge | the tools. A corner arrow means a flyout group |
| Studio | right edge | three groups of panels: colour, assets and document |
| Status and hint bars | bottom | pointer position, selection size, page and zoom; one line of help, and the solo eye |

The **bottom dock** appears only in the animation and presentation modes,
where it carries the timeline-shaped panels. In Drawing mode there is nothing
timeline-shaped to show, so it stays collapsed.

### Making room

When the window gets too narrow the regions give way in a fixed order:
the bottom dock collapses to its grip, the Studio collapses to a 26px rail,
the Drawing toolbar scrolls, the context toolbar overflows into a chevron at
its right-hand end, and finally the rulers hide. The canvas is never allowed
below 320 × 240; past that the window itself stops shrinking.

### The hint bar

One line, at the bottom, about whatever you are pointing at or whatever tool
you are holding. It is the quickest answer in the application and it costs
nothing to glance at. Operations that report a result — an autosave, a saved
file, a refused warp — report it there rather than in a dialog.

**The eye at its left-hand end is solo mode.** Select something and click it,
and that object is on its own on an empty page — everything else, the master
page included, is out of the way. You can carry on drawing: the new strokes
appear beside the one you are working on. Click the eye again and the whole
drawing is back, with everything you have just drawn in it.

Nothing is changed by solo and nothing needs putting back. It hides things from
*you*, not from the file: nothing goes on the undo history, nothing is saved
differently, and a print or an export taken while it is on contains the whole
drawing. While it is on you cannot pick up an object you cannot see, which is
the point of using it. Hiding the hint bar from **View ▸ Hint Bar** turns solo
off on the way out, so the eye is never hidden with the drawing still gone.

### The How-To panel

The last tab in the Studio's third group, and the shortest route into the rest
of this guide. It is a list of jobs — *trace a photograph*, *make a
frame-by-frame animation*, *print it* — each in three or four steps, grouped,
and searchable by what you are trying to do rather than by what the feature is
called. Type `gif` into its Search box and the two recipes that mention one are
what is left.

Two buttons under the steps. **Do It** runs the menu command the recipe is
about, so a recipe is a thing you can follow *and* a thing you can set going; it
greys out on the handful of recipes that are about a tool rather than a command,
and says so if you hover it. **Open User Guide** opens this document, which is
where to go when three steps are not enough.

The panel is a tab like any other: `View ▸ Studio ▸ How-To` brings it back if
you close it, and where you leave it is where it is next time.

## 2. Documents and pages

### Creating one

`Ctrl+N`, or **File ▸ New ▸ Drawing**, opens a blank A4 portrait page. To start
at another size, use the **Startup Assistant** (`File ▸ Start Screen…`, and by
default the first thing you see when the application opens) and pick a preset:
A6, A5, A4 and A3 in both orientations, US Letter, a square, a web banner, or
1920 × 1080.

**File ▸ New ▸** also opens a document directly into one of the three animation
and presentation modes — see section 13.

### Saving

`Ctrl+S` writes a **`.jai`** file: a zip holding the document as JSON plus any
pictures embedded in it. It is the only format that round-trips everything —
layers, pages, master pages, live smart shapes, effect stacks, warps, blends
and text as text. Keep your work in `.jai` and export copies from it; do not
work in SVG and expect the rest to survive.

A `.jai` written by an older build opens unchanged: the schema is versioned and
forward-compatible, and the version that wrote the file is recorded inside it.

### Pages and master pages

The **Pages** panel adds, deletes, duplicates and reorders pages, and
**Insert ▸ Page ▸** does the same from the menu. Each page carries its own
size, margins, guides and layers.

A **master page** is an ordinary page that is painted underneath others —
anything you want on every page goes on it once. **Insert ▸ Master Page ▸** makes
and edits them, and the Pages panel assigns one to a page. A master never has a
master of its own.

### Units and measurement

Each document is measured in its own unit — millimetres, centimetres, inches,
points, picas or pixels — and that unit travels in the file, so a drawing you
send someone arrives measured the way you drew it. **Tools ▸ Measurement
Units ▸** changes the open document. **Tools ▸ Options…** sets what a *new*
document starts in, and deliberately does not reach into one you already have
open.

## 3. The drawing tools

Every tool has a one-letter key. Press and hold a Drawing toolbar button with a
corner arrow to open its flyout and choose another member of the group.

| Key | Tool | |
| --- | --- | --- |
| `V` | Pointer | select, move, scale |
| `N` | Node | edit nodes and their handles |
| `R` | Rotate | rotate and shear, around a centre you can move |
| `H` `Z` | Pan, Zoom | |
| `P` | Line tools | Pencil, Pen, B-Spline, Straight Line |
| `Q` | Smart Shapes | fourteen parametric shapes |
| `U` | Shape Builder | combine and subtract regions by painting over them |
| `E` | Vector edit | Freeform Paint, Flood, Erase, Knife, Crop |
| `G` | Fill | drag gradient handles on the canvas; also Transparency |
| `I` | Colour Picker | sample a colour from anywhere on screen |
| `B` | Brush | |
| `T` | Text | Artistic Text, Frame Text |
| `M` | Object tools | Replicate, Clone Selection, Blend |
| `S` | Shadow | drag a drop shadow directly on the object |
| `C` | Connector | Connector, Dimension |
| `Shift+I` | Insert Picture | |
| `F` | Filter Effects | |
| `K` | Presentation Camera | |

### Lines and curves

**Pencil** draws freehand and fits a curve to the stroke as you go; the
Smoothness slider on its context toolbar decides how hard it fits.
**Pen** places Bézier anchors — click for a corner, drag to pull the handles
out. **B-Spline** draws a curve through a polygon framework, which is the
easier way to get a long sweeping line right. **Straight Line** is what it
says; hold `Shift` to constrain the angle.

With the Pen: `Enter` or a double-click finishes an open path, clicking the
first anchor again closes it, and `Esc` abandons a path you have not finished
yet.

### Smart shapes

Fourteen of them — square, rounded square, ellipse, triangle, pentagon, star,
arrow, heart, spiral, arc, cross, speech bubble, lightning, crescent. Hold
`Shift` while drawing to keep the shape square or circular.

A smart shape stays parametric after you draw it. Select one and drag the small
handles on it to change the number of points on a star, the radius of a rounded
corner, the sweep of an arc. **Format ▸ Convert to Curves** (`Ctrl+Shift+Q`)
turns it into an ordinary editable path when you want to break the parameters
and edit the outline itself; there is no way back from that except undo.

### Node editing

`N`, then click a node. The context toolbar switches it between **sharp**,
**smooth** and **symmetric**, and adds, deletes, joins, breaks, reverses,
averages and aligns nodes, closes a curve with or without a new segment, and
cleans redundant nodes off a freehand curve. `Delete` with nodes selected
deletes the nodes, not the object.

## 4. Selecting, arranging and transforming

Click to select; `Shift`-click or `Ctrl`-click to add, and to drop one that is
already in. Drag on empty canvas for a rubber band.

- **Move** — drag, or nudge with the arrow keys (`Shift` for ten times the
  step).
- **Scale** — drag a corner handle; `Shift` keeps the proportions. The Pointer
  row's option decides whether line weights and effects scale with the object.
- **Rotate and shear** — `R`, then drag outside the selection. Drag the centre
  marker first to turn the object around somewhere else. Shear is horizontal
  only.
- **Flip** — **Arrange ▸ Flip ▸ Horizontal / Vertical**.
- **Exact numbers** — the **Transform** panel and the Pointer context toolbar
  both carry X, Y, W, H, rotation and shear as fields.

**Arrange** holds the z-order (`Ctrl+Shift+↑` to the front, `Ctrl+↑` forward
one, and the two downs), grouping (`Ctrl+G`, `Ctrl+Shift+G`), **Enter Group**
for editing one object inside a group, and the boolean operations under
**Join ▸** — Add, Subtract, Intersect, Exclude and Divide — plus Combine
(`Ctrl+K`) and Split. The **Align** panel aligns and distributes a selection.

One thing to know about the booleans: curved operands come back **flattened**
into many short segments rather than as curves. The result is correct and it
is editable, but it is not two Béziers where it used to be two Béziers.

## 5. Colour, fill and transparency

### The Colour panel

Pick a colour as an HSL wheel, an HSL box, HSL sliders, RGB sliders, an RGB hex
code, or CMYK sliders, and tint it. The colour lands on whichever half of the
**fill / line swatch pair** is in front; click the other half to aim at the
other one, or turn the link on to set both at once. With nothing selected, what
you pick becomes the default the next object is drawn with.

### The Swatch panel

The document palette — computed from the drawing in front of you, so it is the
colours actually in use — plus the standard and themed palettes and your own
custom swatches.

### Gradients

Solid, linear, radial, elliptical and conical fills, with as many stops as you
like. Pick the Fill tool (`G`) and **drag on the object**: the gradient's
start, end and stops are handles on the canvas, not numbers in a dialog. Click
a stop and give it a colour from the Colour panel.

### Transparency

There is one mechanism, not two: a transparency gradient is a gradient whose
stops carry alpha. The **Transparency** panel sets a level for the whole
object, and the Transparency tool (in the Fill flyout) drags the same gradient
handles against opacity instead of colour.

### Line properties

The **Line** panel: weight in points, hairline (always one device pixel, at any
zoom), eight dash patterns, cap and join styles with a mitre limit, twelve
arrowheads, and stroke alignment against the path.

## 6. Text

Three kinds. **Artistic text** (`T`) is a line of type you place and scale like
any other object. **Frame text** flows inside a frame; frames can be **linked**,
so text that overflows one continues in the next, and a frame with more text
than it can show carries an overflow badge. **Shape text** flows inside a shape
you have drawn: take the Artistic Text tool, click the shape and type.

The shape stays an ordinary object — its own fill, its own outline, its own
nodes — and the words are measured against it line by line, so editing,
resizing or moving the shape reflows the text inside it, and a line that will
not fit across a narrow part drops until it does. Delete the shape and the text
stays, flowing in the box the shape occupied. A shape with more text than it
can hold carries the same overflow badge a frame does, and **Link Frames**
chains it to a frame the way it chains two frames.

Type straight onto the canvas. While the caret is up the canvas owns the
keyboard, so the one-letter tool keys do not fire — but `Ctrl+S` and `Ctrl+Z`
still work. `Esc` ends the edit.

**Format ▸ Character…** and **Format ▸ Paragraph…** hold the full controls;
the two text context-toolbar rows hold the ones you reach for — family, size,
weight, alignment, leading, tracking, case.

**OpenType features** is the arrow next to them. It offers what the face under
the caret actually has — ligatures, small capitals, oldstyle or tabular
figures, fractions, swashes — and nothing it does not, because the list is
found by asking the font rather than printed from a table of names. A face with
none of them says so by name instead of opening an empty menu. Ligatures and
contextual alternates start on, which is what most faces do unasked, so
unticking one is a real instruction and not a no-op.

**Fit text to a path** puts a line of type along a selected curve, or along one
of four preset arcs. The text stays text: you can keep editing it.

**Format ▸ Detach Text from Path** is the way back out, and it is also the last
item on the same arrow the presets are on. The type goes back to being ordinary
text — a frame goes back to being a frame, with the box it had — and it stays
exactly where it was sitting on the curve, so nothing appears to move. It is
one undo entry, and it is greyed unless what you have selected is text on a
path.

A text object's outline *is* a path, which is why gradients, aligned strokes,
the whole effect stack and **Tools ▸ Create Contour…** all work on type exactly
as they work on a shape, rather than being four text-shaped special cases.
**Format ▸ Convert to Curves** turns type into paths when you need to edit the
letterforms themselves.

### The bundled fonts

Sixty-four display, poster, script and slab faces ship inside the application
and are registered at start-up, so they are in every font picker whether or not
the machine has them installed. They are all open-licence faces; the
attribution travels with them in `assets/fonts/README.txt`.

## 7. Pictures and the photo tools

**Insert ▸ Picture…** (`Ctrl+Shift+I`) places a picture, either **embedded** in
the document or **linked** to the file on disk. Embedded is the portable
choice; linked keeps the `.jai` small and follows edits made elsewhere.

- **Cutout** (`Tools ▸ Cutout…`) removes a background. Paint with the keep and
  remove brushes until the mask is right; the result is a vector-cropped
  picture, and undo takes it back.
- **Photo Filters** (`Tools ▸ Photo Filters…`) is a non-destructive filter
  stack — brightness and contrast, vibrance, split tone, tilt shift, clarity, a
  vignette with position and size, and gradient-mask blending. Nothing is baked
  into the pixels; reopen the studio and the stack is still there to re-edit.
- **AutoTrace** (`Tools ▸ AutoTrace ▸ B/W · Logo · Photo`) turns a bitmap into
  editable vectors with a preset per kind of source.

## 8. Effects

**Format ▸ Filter Effects…** (`Ctrl+Shift+F`), the Filter Effects tool (`F`) or
its context-toolbar row all open the same thing: a **live, re-editable,
reorderable stack** of effects on one object.

Drop shadow (including contoured and variable intensity), inner shadow, glow,
bevel, emboss, blur, feather (with a cutoff, and directional or gradient
feather), outline, colour fill, reflection with ripple, and Trail. Plus one
**3D** effect that carries lighting, a bevel profile, texture and pattern depth
together, because they are four knobs on one shaded height map rather than four
separate effects.

The Shadow tool (`S`) is the same drop shadow with its offset, blur and
intensity as handles you drag on the object.

**Graphic styles** — the **Styles** panel — save a whole appearance and apply it
to something else. Add Style from Selection, Detach Style, and
**Format ▸ Graphic Style ▸**.

## 9. Blends, warps, contours and stencils

- **Blend** (`M` flyout, or drag the Blend tool from one object to another)
  generates steps between two objects. The steps are *generated, not stored*:
  the step count is one number you can change at any time, the ramp is live,
  and **Release** is the only thing that turns the steps into real objects.
  Fit Blend to Curve runs a blend along a path. Two differently-shaped objects
  morph by resampling, which makes each in-between a polyline rather than a
  curve.
- **Warps** — **Format ▸ Warp ▸** — in three kinds: a free four-corner
  **perspective**, a 4 × 4 Bézier **envelope** with seven presets, and
  **Instant 3D**, a centre grip you drag to turn the object in space. Nothing
  is baked: a warp is one field applied when the path is drawn, so **Reset
  Warp** restores exactly the artwork underneath. Shapes and text can take a
  warp; a **group or a picture cannot**, and says so, because a group's warp
  would have to be threaded down to every child and a picture whose frame
  warped while its photograph stayed rectangular would be worse than one that
  did not warp at all.
- **Contours** — **Tools ▸ Create Contour…** — builds concentric inner or outer
  copies: a difference (named size, percentage or exact measure), a number of
  steps, inside or outside alignment, and a join with a mitre limit.
- **Stencils** — the **Stencils** panel — are cards with openings you draw
  through. Sixteen in four categories, plus Add from Selection. Lift Stencil
  turns what you drew through one into a clipped object, which destroys nothing
  undo cannot restore.

## 10. Layers

The **Layers** panel adds, locks, hides, renames and reorders layers, and moves
objects between them (**Arrange ▸ Move to Layer…**). Reordering is from the
panel menu rather than by dragging. Each page has its own layers; a master
page's layers are painted under the page's own.

## 11. The canvas

- **Zoom** — the wheel, the Zoom tool (`Z`), the zoom box in the Standard
  toolbar, **View ▸ Zoom ▸** from 25% to 4000%, `Ctrl+Shift+P` to fit the page
  and `Ctrl+1` for actual size. `Ctrl`-wheel zooms as well, the way it does
  everywhere else. `Shift`-wheel pans sideways.
- **Moving the page** — four ways, in every tool: the Pan tool (`H`), holding
  `Space`, dragging with the **middle** button, and dragging with the **right**
  button. A right-drag only becomes a pan once the pointer has travelled past
  the desktop's drag threshold; a right-click that does not travel still does
  whatever the right button does in the tool you are in, so the Zoom tool still
  zooms out on a right-click.
- **Rulers, guides and the grid** — all under **View ▸**. Drag a guide off a
  ruler; drag it on the canvas to move it, or off the page to delete it.
  **Guides Manager…** on either ruler's context menu is the numeric way in, and
  **View ▸ Clear Guides** takes every guide off the page in one step — one
  `Ctrl+Z` brings them all back, which is why it does not ask first. The grid
  has a spacing and a number of divisions, and
  **View ▸ Grid Spacing…** is where you set them, in the document's own unit —
  also on either ruler's context menu, beside Guides Manager…. Divisions is the
  one worth knowing about: objects snap every spacing ÷ divisions, so a drawing
  can be laid out on 5mm squares and still snap every millimetre. Like snapping,
  the grid lives in the *document*, so a drawing you send someone arrives
  measured the way you drew it.
- **Snapping** — to the grid, to guides, to objects and to page edges and
  centres, each switchable under **View ▸**, with a radius set in
  **Tools ▸ Options…**. Snapping lives in the *document*, so a drawing arrives
  snapped the way it was drawn.
- **The pasteboard** is the area around the page. Objects can sit on it; they
  are saved with the document and do not print.

## 12. Printing, publishing and export

**File ▸ Print/PDF Preview…** is a full studio: the printer, the margins, and
an imposition — None, N-up, Booklet or Quarter fold — relaid live, with sheet
navigation. Whatever you set there is carried into the Print or Publish PDF
dialog it hands you.

**File ▸ Print…** (`Ctrl+P`) adds scale, shrink-to-fit, scale-to-fit, automatic
rotation, tiling with a shared overlap, copies and collation, and C/M/Y/K
plates. A machine with no printer can still print to a file. The separations
are a rasterised **proof**: no ICC profile, no dot gain, no overprint and no
spot colours.

**File ▸ Publish PDF…** writes a PDF with profiles, page ranges, imposition,
printer marks and per-page transparency flattening.

**File ▸ Export ▸ Picture…** writes PNG, JPG, TIFF, GIF, BMP, SVG or EPS. Choose
the selection, the page, the whole drawing or a numeric custom area; set the
resolution or the pixel size — they are two views of one number — and the
dialog shows the real encoded byte count rather than an estimate. Transparency
is written where the format has it and *said* where it has not.

## 13. Animation and presentation

Three modes beyond Drawing, each opened from **File ▸ New ▸** or switched into
with **File ▸ Mode ▸** without discarding anything.

- **Stopframe** — pages are frames. The **Frames** panel inserts, duplicates
  and reorders them and sets each one's duration, with onion skinning drawing
  the neighbouring frames at a reducing opacity. Onion skin is chrome: it never
  reaches an export.
- **Keyframe** — the **Storyboard** panel's keyframe strip, tweening with a
  per-object toggle, and the **Easing** panel's draggable envelope.
- **Presentation** — the Presentation Camera (`K`) gives each slide its own pan
  and zoom, with four transitions and both progressive and layer-by-layer
  reveals. The **Slides** panel holds the running order.

**File ▸ Export ▸** writes an **animated GIF**, a zero-padded **image sequence**
or a **sprite sheet** with its timings as JSON.

## 14. Preferences, autosave and recovery

**Tools ▸ Options…** — seven pages: units, appearance, snapping, autosave,
tablet, performance and accessibility.

**The colour scheme is on the menu bar, not buried in that dialog.**
**View ▸ Appearance ▸** offers **Follow desktop**, **Light** and **Dark**;
following the desktop is the default and means the window takes its colours
from your desktop's own scheme and keeps following it when that changes. The
window you are looking at repaints as you pick, and the choice is remembered.
It is the same three modes, in the same place, as every other "just a…"
application.

### Light, dark and glass

Beside the three modes, **View ▸ Appearance** and **Tools ▸ Options ▸
Appearance** have **Glass**, a switch of its own. With it on, the window is
see-through and the desktop frosts what is behind it, in light or dark,
whichever is in force. The drawing page stays solid paper, and so do dialogs,
flyouts and floating panels. Menus, right-click menus, drop-down lists and
tooltips are glass too wherever the desktop frosts pop-ups as well as windows,
and solid where it does not. The glass is made as solid as the wallpaper needs
for the text on it to stay readable.

- Glass is **off** until you switch it on, and the choice is remembered.
- The window opens already glass: the application remembers what the desktop
  said last time, and still asks it every time it opens. If the desktop has
  stopped frosting the window, it goes solid and remembers that instead.
- Switching it off takes effect at once. Switching it on in a window that
  opened without glass takes effect the next time the application opens, and
  the line under the switch says so.
- Glass needs a desktop that frosts the window: on Linux, Hyprland with frost
  on for this application's windows; on Windows, Windows 11 version 22H2 or later
  with **Transparency effects** on. Pop-ups are glass only on Linux, where
  Hyprland frosts them (`decoration:blur:popups`); on Windows they stay solid.
  Anywhere else the switch is greyed out with a line saying why, and the
  window keeps its solid look.
- From a terminal, `graphicartist --glass on` stores the same setting without
  opening a window; `graphicartist --glass off` puts it back.

The pictures in this guide and in the How-To panel are always taken without
glass.

A preference is **the default a new document starts from**, never a reach into
the document you have open. Three settings a running window cannot take — the
interface size, the icon contrast, and the undo limit while there is history
pending — say so rather than appearing to work.

**The tablet page can be calibrated.** A stylus does not always report the
whole range it is asked for: a worn nib may register nothing until you lean on
it, and a light spring may never read more than about seven tenths however hard
you press. Press on the **test pad** on that page with the pen, as lightly and
then as hard as you ever draw, and click **Use this range** — the lightest and
heaviest it heard become the two ends, and from then on your hardest press
draws the heaviest line and your lightest touch the lightest. This is not what
the **response curve** above it is for: that bends the response between the two
ends, and no amount of bending makes a pen that stops at seven tenths reach the
top. The two percentages can also just be typed, so the page works with no pen
plugged in.

**Autosave** is on, every five minutes. It writes to a recovery file of its own
and never over your document; the snapshot is itself a readable `.jai`, and
saving clears it. If the application stops without closing, the next start
offers that work back, with three outcomes rather than two — Discard is
destructive, so closing the dialog leaves the snapshot exactly where it is.

**Accessibility.** The interface size multiplies every metric and font size, so
the whole window scales instead of the type growing inside boxes that stay the
size they were. High contrast drops the accent tone from the icon set and
leaves every icon legible in its base tone alone. Every control in every panel
and every Preferences page can be reached from the keyboard.

## 15. Undo

`Ctrl+Z` and `Ctrl+Y`, across **everything** — tool drags, panel edits, dialogs,
the lot. A continuous control's whole sweep is one undo entry rather than one
per value, so dragging a slider does not fill the history. A change that is
saved but is not an edit — the units, whether the grid is *shown*, which page
you are on — marks the document as changed rather than being thrown away
silently. What the grid is *measured in* is an edit, so **Grid Spacing…** is one
undo entry like any other.

How many entries are kept is in **Tools ▸ Options…**; each one is a whole
document snapshot, so it is a memory budget rather than a preference about
history.

## 16. Keyboard shortcuts

Every key the application starts with. **Help ▸ Keyboard Shortcuts…** shows the
ones you have now and changes them; this table is the defaults, and it is
generated from the same list the window binds from, so it cannot name a key
that does nothing.

@shortcuts

`Space`, held, pans with any tool.

In this guide's own window: `Esc` or `Ctrl+W` closes it, `Ctrl+P` prints it,
`F11` fills the screen with it, `Ctrl+-` and `Ctrl++` make the text smaller and
bigger, and `Ctrl+0` puts it back to 100%.

## 17. What is not built yet

Named here rather than left to be discovered. Everything in this list is
specified and some of it is partly built; none of it is finished.

- **Fills** — bitmap, plasma and vector pattern fills, and the vector pattern
  library. The Swatch panel's categories say so where they would appear.
- **Lines** — calligraphic strokes and line brushes.
- **Brushes** — the brush engine itself. The Brush tool and the Brushes panel
  are built around an engine that is not in, so a brush stroke is currently an
  ordinary object.
- **Tablets** — pressure and tilt from a graphics tablet are recorded, but a
  stroke takes the *mean* pressure and varies its width between strokes rather
  than along one, because a path carries a single width. Simulated pressure
  profiles are not in.
- **Pressure Studio** — there is no window of that name and no toolbar icon for
  one. What it would hold is here, in three places that already existed or now
  do: the profile curves are the **Pressure** panel's, the tablet and tilt
  switches are that panel's too, and the calibration is on **Tools ▸ Options…
  ▸ Tablet** (§14). If you are following Serif's own tutorials, that is where
  to look instead.
- **Contours** — the greyscale ramp. Every step takes the original's style, so a
  contour is concentric rather than graduated.
- **Text** — Wrap around objects. Shape text is in;
  what it does not do is pour an *existing* text object into a shape, split
  round a hole in one, or take Grow frame or vertical alignment, which are
  frame controls.
- **Cutout** — the edge feather is built and applied but nothing drives it.
- **Photo Filters** — the clone brush.
- **Gallery** — the ready-made object gallery, and adding your own to it.
- **Keyframe animation** — per-object keyframes. Keyframes are still
  whole-document.
- **Presentation** — preset slide layouts.
- **Export** — video, because it needs an encoder this build does not link. It
  says so rather than writing a file that is not what it claims. The draggable
  export overlay on the page is not in either; a custom area is set
  numerically.
- **Import** — PDF and EPS. SVG and the raster formats are in.
- **PDF/X** — the three X profiles are PDF/X-*shaped* and not certified: this
  build has no CMYK colour space and embeds no output intent. The dialog and
  the published file both say so rather than claiming the standard.
- **Workspace** — floating and re-docking panels, and saved workspace layouts.
- **Session** — Restore Last Session.
- **Accessibility** — screen-reader names beyond Qt's defaults, and a
  reduced-motion setting.

---

*`Help ▸ Quick Start Guide` is the ten-minute version of sections 1 to 5.*
