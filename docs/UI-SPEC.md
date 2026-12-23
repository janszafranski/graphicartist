# UI specification

What the application looks like, region by region and control by control, so
Phase 1 is assembly rather than guesswork.

- Metrics are from `docs/DESIGN-TOKENS.md` §5 and are stated at **100% scale**.
- Behaviour is derived from the published X8 user guide
  (`docs/reference/drawplus-x8-user-guide.pdf`); page references are given as
  `(g. NN)`.
- Labels here are **our** wording. Where the guide's term is the clearest name
  for a thing, the rename is in `docs/CLEAN-ROOM.md`'s table and we use our
  term throughout. Internal notes may still say "QuickShape" when referring to
  the thing we are matching.
- Icon names refer to `assets/icons/` (see `docs/ICONS.md`).

> **Clean-room.** Nothing in this document is copied from a Serif binary,
> resource file or source. It is a description of layout and interaction
> derived from published documentation, written by us, using our own labels.

---

## 1. Conventions

### 1.1 Control vocabulary

Every control in this spec is one of these. There are no others; if a new
interaction is needed, it gets added here first. `tools/build-ui-spec.mjs`
rejects any control whose type is not in one of the two tables below, so this
really is closed.

**Toolbar controls.** These are the only things that may appear on the standard
toolbar, the context toolbar or the on-canvas object bar.

| Code | Control | Metrics |
| --- | --- | --- |
| `btn` | momentary icon button | 26×26, 16px icon |
| `tgl` | sticky toggle button | 26×26 |
| `radio` | mutually exclusive run of `tgl` | 26×26 each, no gap within the run |
| `split` | split button: one 26px button whose click opens its menu — what the icon does (re-apply the current value) is the first entry, the choices follow; a corner wedge marks it, with no separate arrow (JAN-979) | 26 |
| `drop` | dropdown list | 22 tall, width per content |
| `combo` | editable dropdown (type a value or pick one) | 22 tall |
| `spin` | numeric field with up/down steppers | 22 tall, widths in tokens §5.2 |
| `slide` | numeric field with an 11px arrow that reveals a horizontal slider popup (g. 46, g. 88) | 22 tall |
| `swatch` | colour button, opens the colour popup | 22×22 |
| `gallery` | dropdown grid of thumbnails | 44px cells |
| `text` | single-line text field | 22 tall |
| `label` | static text, `--text-muted` | — |
| `sep` | vertical 1px rule with 3px either side | 7 wide |

`slide` is used wherever the guide describes a value that is dragged rather than
typed — Smoothness, Width, Opacity, Blur, Tolerance. It accepts typed input too;
the slider is an affordance, not the only path.

**Panel controls.** Panels get five more, because a 272px-wide body can hold
two-dimensional controls that a 32px row cannot. They are panel-only: none of
them may appear on a toolbar.

| Code | Control | Metrics |
| --- | --- | --- |
| `grid` | scrollable grid of cells — swatches, thumbnails, page or stencil previews | cell size stated per panel; 2px gutter; 1px cell border |
| `tree` | indented list with expanders and per-row toggle columns | 20px rows, 12px indent per level, 16px toggle columns |
| `strip` | horizontal scrolling list of numbered thumbnails; the bottom dock's shape | 64px cells, 8px gutter, scrolls horizontally only |
| `curve` | editable 2-D curve: draggable points over a grid, with a numeric readout | ≥96 tall, full panel width, 8px margin |
| `anchor` | 3×3 radio grid picking a bounding-box reference point | 48×48, 16px cells |
| `compound` | a named cluster of the above whose internal layout is specified where it is used | per use |

`compound` is deliberately the escape hatch, and it is spelled out in the panel
table that uses it — the Colour panel's line/fill swatch pair and its
model-dependent body are the only two in the whole spec.

### 1.2 Units

Length fields take the document's ruler unit (g. 18) and accept any unit
suffix on input (`12mm`, `0.5in`, `3pc`), converting on commit. Line widths are
always in points, with the literal value `Hairline` accepted (g. 100).
Angles are degrees, one decimal. Percentages are integers unless noted.

### 1.3 Reading the context-toolbar tables

Controls are listed **in left-to-right order**. The `Zone` column is the
collapse group (§6.2). "sel" in Notes means the control only enables when
something is selected.

---

## 2. Window regions

### 2.1 Layout

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ ▣ just a… GRAPHICartist — untitled-1                          ─  □  ✕       │ 30  title bar
├──────────────────────────────────────────────────────────────────────────────┤
│ File  Edit  View  Insert  Format  Tools  Arrange  Window  Help               │ 24  menu bar
├──────────────────────────────────────────────────────────────────────────────┤
│ [new][open][save] │ [print][pdf][export] │ [cut][copy][paste] │ [undo][redo] │ 32  standard toolbar
├──────────────────────────────────────────────────────────────────────────────┤
│ CONTEXT TOOLBAR — contents swap completely per active tool / selection type  │ 32  context toolbar
├────┬────────────────────────────────────────────────────────┬────────────────┤
│    │ ░░░░░░░░░░░░░░░░ horizontal ruler ░░░░░░░░░░░░░░░░░░░░ │ ╔════════════╗ │ 20  ruler
│ ▣  ├──┬─────────────────────────────────────────────────────┤ ║ Colour │Sw…║ │ 24  tab strip
│ ▣  │▓▓│                                                     │ ╟────────────╢ │
│ ▣  │▓▓│                                                     │ ║            ║ │
│ ── │▓▓│            ┌─────────────────────────┐              │ ║  panel     ║ │
│ ▣  │▓▓│            │                         │              │ ║  group 1   ║ │
│ ▣  │▓▓│            │          PAGE           │              │ ╚════════════╝ │
│ ── │▓▓│            │                         │              │ ╔════════════╗ │
│ ▣▸ │▓▓│            │                         │              │ ║ Brushes │…║ │
│ ▣▸ │▓▓│            └─────────────────────────┘              │ ╟────────────╢ │
│ ▣  │▓▓│                                                     │ ║  panel     ║ │
│ ▣▸ │▓▓│                pasteboard                           │ ║  group 2   ║ │
│ ── │▓▓│                                                     │ ╚════════════╝ │
│ ▣▸ │▓▓│                                                     │ ╔════════════╗ │
│ ▣  │▓▓│                                                     │ ║ Layers │ …║ │
│ ▣  │▓▓│                                                     │ ╟────────────╢ │
│ ── │▓▓│                                                     │ ║  panel     ║ │
│ ▣▸ │▓▓│                                                     │ ║  group 3   ║ │
│ …  │▓▓│                                                     │ ╚════════════╝ │
├────┴──┴─────────────────────────────────────────────────────┴────────────────┤
│ ═══════════════════ bottom dock grip (collapsed) ════════════════════════════│ 12
├──────────────────────────────────────────────────────────────────────────────┤
│ Pencil │ ⌖ 142.0, 88.5 mm │ Background │ ◀◀ ◀ 1/4 ▶ ▶▶ + │ ⊞ ⌶ ⌁ │ ⊖─●─⊕ 100%▾ ⛶│ 24  status bar
├──────────────────────────────────────────────────────────────────────────────┤
│ ◉ Drag to draw a freehand line. Hold Shift to constrain.                     │ 22  hint bar
└──────────────────────────────────────────────────────────────────────────────┘
  34      20                                                        272
tool col  v.ruler                                                 studio dock
```

### 2.2 Region metrics

| Region | Size | Resizable | Collapsible | Notes |
| --- | --- | --- | --- | --- |
| Title bar | 30 h | — | — | custom (frameless); hosts the document tab strip when >1 drawing is open, growing the region to 56 |
| Menu bar | 24 h | — | — | |
| Standard toolbar | 32 h | — | yes (View ▸ Toolbars) | |
| Context toolbar | 32 h | — | no | never hidden; it is the primary control surface |
| Drawing toolbar | 34 w | no | yes | left edge, full height between context toolbar and status bar |
| Horizontal ruler | 20 h | — | yes | |
| Vertical ruler | 20 w | — | yes | |
| Canvas | flex | — | — | min 320×240 before the dock is forced to collapse |
| Studio dock | 272 w | 220–480 | yes → 26 rail | right edge |
| Bottom dock | 140 h | 96–50% of canvas | yes → 12 grip | |
| Status bar | 24 h | — | no | |
| Hint bar | 22 h | — | yes (Preferences) | §12.6's Solo eye at the left end, then the text |

Minimum window **1024 × 700**. At 1280×800 the canvas viewport is
**974 × 604** with the bottom dock collapsed.

### 2.3 Region priority when space runs out

1. Bottom dock collapses to its grip.
2. Studio dock collapses to its 26px rail.
3. Drawing toolbar scrolls (§5.4) — it never wraps to two columns automatically;
   two-column is a user preference.
4. Context toolbar overflows into a chevron popup (§6.2).
5. Rulers hide.

The canvas is never allowed below 320×240; past that the window itself stops
shrinking.

---

## 3. Menu bar

24px tall, 11px text, 8px horizontal padding per item. Alt-accelerators on the
underlined letter. Menus are 22px rows, 20px left gutter for the check/icon
column, right-aligned shortcut text in `--text-muted`.

| Menu | Contents |
| --- | --- |
| **File** | New ▸ (Drawing, Stopframe Animation, Keyframe Animation, Presentation) · Open… · Open Recent ▸ · Restore Last Session (g. 16) · Close · Save · Save As… · Save As Template… · — · Start Screen… (g. 10) · — · Import ▸ (SVG, PDF, EPS, Picture…) · Export ▸ (Picture…, Animated GIF…, Video…, Image Sequence…, Sprite Sheet…, Flash SWF…) · Publish PDF… · — · Print/PDF Preview… · Print… · Page Setup… · Mode ▸ (Drawing, Stopframe Animation, Keyframe Animation, Presentation) · — · Preview in Browser · — · Edit in PAINTcanvas… · — · Exit |
| **Edit** | Undo · Redo · — · Cut · Copy · Paste · Paste in Place · Paste Format · Paste Special… · Delete · — · Select All · Deselect · Invert Selection (g. 26) · Select by Type ▸ · — · Find Object… (g. 87) |
| **View** | Zoom In · Zoom Out · Zoom to Selection · Fit Page · Fit Width · Actual Size · Zoom ▸ (25–4000%) · — · Rulers · Guides · Clear Guides · Dynamic Guides · Grid · Grid Spacing… · Margins · Pasteboard · — · Snap to Grid · Snap to Guides · Snap to Objects · — · Toolbars ▸ · Studio ▸ (one item per panel) · Bottom Dock · Hint Bar · — · Workspace ▸ (Default, Drawing, Animation, Presentation, Save Current…, Manage…) · Full Screen · — · Appearance ▸ (Follow desktop, Light, Dark) |
| **Insert** | Picture… (g. 114) · Picture from Scanner… · — · Artistic Text · Frame Text · — · Page ▸ (Insert Before, Insert After, Duplicate, Delete) · Master Page ▸ (New, Delete, Edit Masters) · — · Layer · — · Frame (Stopframe) · Keyframe (Keyframe) · Slide (Presentation) |
| **Format** | Character… · Paragraph… · Bullets and Numbering… · Text Style ▸ · Detach Text from Path · — · Fill… · Line… · Transparency… · Graphic Style ▸ · Filter Effects… · Warp ▸ (Instant 3D, Perspective, Envelope, Convert Warp to Curves, Reset Warp) · — · Convert to Curves (g. 48) · Convert to Picture · — · Default Properties ▸ (Update from Selection, Reset) |
| **Tools** | Create Contour… (g. 78) · Roughen… · Transform… (g. 73) · Fit Blend to Curve (g. 135) · — · Cutout… (g. 115) · Photo Filters… (g. 118) · AutoTrace ▸ (B/W, Logo, Photo) (g. 121) · Edit in PAINTcanvas… · — · Drawing Scale… (g. 20) · Measurement Units ▸ · — · Options… |
| **Arrange** | Bring to Front · Forward One · Back One · Send to Back · — · Align Objects ▸ · Distribute ▸ · — · Group · Ungroup · Enter Group · — · Join ▸ (Add, Subtract, Intersect, Exclude, Divide) (g. 75) · Combine · Split · — · Rotate ▸ (90° left, 90° right, 180°, 30°, 45°, 60°, Custom…) · Flip ▸ (Horizontal, Vertical) · — · Move to Layer… (g. 87) · Lock · Unlock All |
| **Window** | New Window · Cascade · Tile Horizontally · Tile Vertically · — · (list of open drawings) |
| **Help** | User Guide · Quick Start Guide · Keyboard Shortcuts… · — · Tutorials · Release Notes · — · About · — · Buy Me a Coffee ☕ |

**Help is the one row that is not DrawPlus's.** X8 opens a single `Help…` into a
compiled help file; we ship two guides written for this application —
`docs/guide/user-guide.md` and `docs/guide/quick-start.md`, built into
`assets/help/` by `tools/build-guide.mjs` and shown in a `QTextBrowser` window
(`app/src/Help.*`), because there is no web runtime to hand them to. Both items
open something real, and so does `Keyboard Shortcuts…` — §3.1's dialog, which
is the keyboard and therefore belongs in this row rather than under
`Tools ▸ Options…`. `Tutorials` raises the Studio's How-To tab, which is where
the tutorials are. `Release Notes` is still inert and says so in the hint bar.

The guide window has Back, Contents, a zoom (−, the percentage, +), `Print…`,
`Full Screen` and `Close`, and a key for each: `Esc` or `Ctrl+W` closes (`Esc`
leaves full screen first), `Ctrl+P` prints, `F11` fills the screen, `Ctrl+-` /
`Ctrl++` zoom and `Ctrl+0` goes back to 100%. They are the Python suite's guide
window's keys (JAN-740), so a guide reads the same in every app.

`About` names this application's page on the collection's site and the coffee
page, and both links go through the same `xdg-open`-first opener as the menu
item below; a link that does not open says so, with the address written out.

**`Buy Me a Coffee ☕` is last, after `About`, behind its own separator**, which
is where it sits in every other app in the collection — Jan asked for it here
on JAN-128 and `just a... PAGEdesigner`'s `docs/CARRY-OVER.md` §1 holds the
whole Help menu to that order. It opens `https://buymeacoffee.com/IryQXWM5Id`
— the same page `pagecreator.py` opens, and the one place in this tree that
holds it is `Help::kCoffeeUrl`.

It leaves the application to do it, which nothing else in this window does, so
how matters: `xdg-open` first and `QDesktopServices::openUrl` only as the
fallback (`Help::openExternal`). Qt's call returns false and does nothing on
some Wayland desktops, which is how the sibling app's links came to be dead
buttons; `xdg-open` honours the user's own default browser and works there.
The window reaches it through `MainWindow::urlOpener`, a replaceable seam for
the same reason the file choosers are: a test that drove this item for real
would launch a browser on the build machine.

**`Tools ▸ Roughen…` is not DrawPlus's either**, which is why it is the only
entry in its row with no guide reference. It comes
from the Python DRAWmaster this application replaces (JAN-160): the selected
object's outline is flattened, each point pushed off it by a seeded random
amount, and the result rebuilt as a curve — `Curve::roughen`,
`Editor::roughenSelection`, `app/src/RoughenDialog.*`. Deterministic for a
given seed, and the dialog shows the seed for that reason. Everything else in
the row is X8's, under X8's own names.

**`View ▸ Appearance ▸` is the third thing in this table that is not
DrawPlus's**, after Help's row and `Tools ▸ Roughen…`, and the reason it exists
is a question rather than a feature. Jan opened the
application, asked "where is the toggle to switch it to dark/light/system?"
(JAN-252), and the only answer this build had was `Tools ▸ Options… ▸ Units ▸
Theme` — a colour scheme filed under *Units*, which nobody finds who has not
read the source (JAN-253). The seven Python applications in the collection all
put it at `View ▸ Appearance`, so that is where it is here too: the same three
modes, under the same three labels, in the same place. It is **last in the row,
behind its own separator**, for the same reason `Buy Me a Coffee ☕` is last in
Help — X8's View menu ends at `Full Screen` and ours is X8's row with one thing
appended, not a row reordered around a new item.

The three modes are `Follow desktop`, `Light` and `Dark`, checkable and
exclusive, ticked to show the scheme the window is *actually* being painted in
— which `--theme` can set without the preference agreeing. Picking one repaints
the open window (`ModernStyle::reapply`, tokens §3.9) and remembers it, so the
choice survives a restart. `Tools ▸ Options…` keeps the same control on its own
**Appearance** page (FORMATS §25.3); it is no longer on `Units`.

And it is the same setting as the other seven applications', not a copy of it:
the mode is kept in `~/.local/share/justapps/theme.json`, one file for the whole
collection, so picking a scheme here moves every "just a…" window and a scheme
picked in one of theirs repaints this one without a restart (JAN-256, tokens
§3.9). The menu's tick and the hint bar say which — the hint names the
application the change came from when it came from another one, because a window
that appears to have changed its own colours is a window nobody trusts.

**`Edit in PAINTcanvas…` is the fourth**, and it is in the row twice for the
same reason it is twice in the Python DRAWmaster this application replaces
(JAN-160, JAN-712): `draw.py` puts it last on `File` and last on its `Picture`
menu, and the picture commands of that menu are `Tools ▸ Cutout…`,
`Photo Filters…` and `AutoTrace ▸` here. Both items answer to the one handler,
`MainWindow::editInPaintCanvas`; unlike `Grid Spacing…` and `Clear Guides`,
which are literally the same `QAction` on a menu and a ruler because one of
them greys out, this command has no state to disagree about and never greys.
There is no canvas context menu in this build to put a third copy on, and
`docs/PYTHON-GAP-AUDIT.md` reports the Python item on `File` and `Picture`
rather than on a canvas menu.

It is **one-way, and that is the feature rather than a shortfall of it**:
`draw.py`'s own docstring says "a vector drawing can't re-absorb an edited
bitmap". The drawing is rasterised to a PNG in `~/Pictures/just a...` — the
shared folder the collection's applications write pictures to, and
`$GRAPHICARTIST_PICTURES_DIR` overrides it so a test and a side-by-side build
get their own — and PAINTcanvas is started on that file, detached. Nothing
watches the PNG, nothing writes it back, and there is **no undo entry**, because
nothing re-enters the document. PAGEdesigner's `Edit in PAINTcanvas` is a
round trip with a courier file and a write-back watch; this one deliberately is
not, and the two are not the same feature under one name.

In File it is last before `Exit`, behind its own separator, for the reason
`Buy Me a Coffee ☕` is last in Help: X8's row with one thing appended, not a
row reordered around a new item. `paint` is resolved the way
`DrawPlus::converter()` resolves `drawcreator` — `$GRAPHICARTIST_PAINTCANVAS`
first and absolutely, then the PATH, then `~/.local/bin/paint`
(`app/src/PaintCanvas.*`) — and not installed is one named message saying which
launcher installs it, before anything is exported, rather than a dialog that
fails on OK. The launch goes through `MainWindow::appLauncher`, a replaceable
seam for `urlOpener`'s reason: nothing blocks here, but a test that drove the
item for real would start PAINTcanvas on the build machine.

`File ▸ Start Screen…` is the **Startup Assistant** (`app/src/StartScreen.*`),
which is also what the application opens with unless the preference says
otherwise. Three columns under the product banner: start a new drawing at one of
eleven page presets, start one from a template, or open an existing one, from a
chooser or from the recent list. The two `Learn` buttons under the recent list
each close the Assistant and leave a guide open behind it — this dialog is
application-modal, and a help window opened from under one cannot be scrolled or
closed until the dialog it came from is gone.

The Assistant is `--start-w` wide, which went from 560 to **840** when the
template column arrived: taking a third column out of a fixed width shrinks the
two that already worked, to 165px each, which is narrower than the shortest
preset's own label. 840 keeps a column the 258px it was and still opens inside
§15's 1024 × 700 minimum window with the banner above it.

`File ▸ Open Recent ▸` is built from `recents.json` (`app/src/Recent.*`) and
carries a disabled `(none)` until there is something in it.

**`File ▸ Restore Last Session` (g. 16)** reopens the document you were last
working on, from `session.json` (`app/src/Session.*`, FORMATS §33). It is the
one item in the File row whose state depends on a *list* rather than on the
document in the window: it is disabled, with the reason in its status tip, when
there is no session, because a greyed item that does not say why is
indistinguishable from one that is broken. It opens the head of the list and
not all of it — this window holds one drawing at a time, and the rest of the
list is what `File ▸ Open Recent ▸` is for.

It does not consult the preference. Asking for the session is asking for it,
whatever the default says.

`Tools ▸ Options…` carries the other way the guide asks for — **`Restore the
last session at startup`**, beside `Show the Startup Assistant at startup`.
Two tick boxes rather than one `On start up` drop-down, because the pair has no
dead combination and the enum loses the useful one: *both* on means restore my
session, and show me the Assistant when there is nothing to restore. FORMATS
§33.2 is the argument in full.

**Templates** are the Assistant's middle column and `File ▸ Save As Template…`
(`app/src/Templates.*`, FORMATS §33.3) — g. 12's "instant drawing from a
pre-designed sample". Four built-ins, then whatever is in the `templates`
directory, each row reading `name — what it is for`; `Use Template`, or a
double-click, starts the drawing. The column offers no page-size list of its
own, because a template *is* a page size among other things and offering to
resize one here would be offering to undo the thing that was chosen.

A drawing started from a template is **new and untitled** — the window never
adopts the template's path, so the first `Ctrl+S` asks where to put the drawing
rather than writing it over the sample. `Save As Template…` is the other
direction and is a copy out: it asks for a name through the same prompt
`View ▸ Workspace ▸ Save Current…` uses, and leaves the document in the window
renamed by nothing and still unsaved. FORMATS §33.3 is why both of those
sentences are the feature rather than details of it.

`Restore Last Session` is deliberately only in the File menu, not also on the
Assistant.

### 3.1 Keyboard shortcuts

Every key this application binds, written down once. The tool column's own
single keys are §5.1's `Key` column and are not repeated here; together the two
tables are the whole keyboard, and `node tools/check-shortcut-parity.mjs` fails
the build when a command in either of them is not bound in
`app/src/Shortcuts.cpp`, or is bound there and in neither of them.

The `Command` cell is the **menu path** the key fires, which is the same id
`MainWindow::m_actions` holds, so a path that stops existing is reported rather
than silently unbound. Two keys have no menu item behind them and are written
`Window: …` for that reason.

| Command | Key | Where it comes from |
| --- | --- | --- |
| `File ▸ New ▸ Drawing` | `Ctrl+N` | `QKeySequence::New` |
| `File ▸ Open…` | `Ctrl+O` | `QKeySequence::Open` |
| `File ▸ Save` | `Ctrl+S` | `QKeySequence::Save` |
| `File ▸ Save As…` | `Ctrl+Shift+S` | `QKeySequence::SaveAs` |
| `File ▸ Close` | `Ctrl+W` | written out — see below |
| `File ▸ Print…` | `Ctrl+P` | `QKeySequence::Print` |
| `File ▸ Exit` | `Ctrl+Q` | written out — see below |
| `Edit ▸ Undo` | `Ctrl+Z` | `QKeySequence::Undo` |
| `Edit ▸ Redo` | `Ctrl+Y` | `QKeySequence::Redo` |
| `Edit ▸ Cut` | `Ctrl+X` | `QKeySequence::Cut` |
| `Edit ▸ Copy` | `Ctrl+C` | `QKeySequence::Copy` |
| `Edit ▸ Paste` | `Ctrl+V` | `QKeySequence::Paste` |
| `Edit ▸ Paste in Place` | `Ctrl+Shift+V` | ours — Paste with the modifier the menu row already uses |
| `Edit ▸ Paste Format` | `Ctrl+Shift+E` | ours |
| `Edit ▸ Delete` | `Del` | `QKeySequence::Delete` |
| `Edit ▸ Select All` | `Ctrl+A` | `QKeySequence::SelectAll` |
| `Edit ▸ Deselect` | `Ctrl+Shift+A` | ours — Select All inverted |
| `View ▸ Zoom In` | `Ctrl++` | `QKeySequence::ZoomIn` |
| `View ▸ Zoom Out` | `Ctrl+-` | `QKeySequence::ZoomOut` |
| `View ▸ Fit Page` | `Ctrl+Shift+P` | ours |
| `View ▸ Actual Size` | `Ctrl+1` | ours — the zoom combo's 100% |
| `View ▸ Full Screen` | `F11` | the desktop convention every other window here follows |
| `Insert ▸ Picture…` | `Ctrl+Shift+I` | ours |
| `Format ▸ Filter Effects…` | `Ctrl+Shift+F` | ours |
| `Format ▸ Convert to Curves` | `Ctrl+Shift+Q` | ours |
| `Arrange ▸ Bring to Front` | `Ctrl+Shift+Up` | ours — the order row, as a column |
| `Arrange ▸ Forward One` | `Ctrl+Up` | ours |
| `Arrange ▸ Back One` | `Ctrl+Down` | ours |
| `Arrange ▸ Send to Back` | `Ctrl+Shift+Down` | ours |
| `Arrange ▸ Group` | `Ctrl+G` | ours |
| `Arrange ▸ Ungroup` | `Ctrl+Shift+G` | ours |
| `Arrange ▸ Combine` | `Ctrl+K` | ours |
| `Arrange ▸ Split` | `Ctrl+Shift+K` | ours |
| `Window: Collapse Studio` | `F4` | §11.3's rail, which the splitter chevron also folds |

**Two of these were written out because the standard key bound something else,
or nothing.** `QKeySequence::StandardKey` is not a key, it is a *list* of keys
that Qt resolves per platform, and `QAction::setShortcut` takes the first one
and discards the rest — so what the window actually bound was never visible in
the source. Measured here on Qt 6.12/Linux: `QKeySequence::Close` resolves to
`Ctrl+F4, Ctrl+W`, so `File ▸ Close` answered to `Ctrl+F4` and the key everyone
presses did nothing; and `QKeySequence::Quit` resolves to **nothing at all**,
because Qt leaves Quit to the platform theme and the X11 theme offers none — so
`File ▸ Exit` had no shortcut whatsoever while the source said it had the
standard one. Both now carry text. The third column above still names the
standard key where there is one, and the suite's census asserts our text and
Qt's own first answer agree for each of them, so a platform that disagrees says
so in a failing case rather than in a key that quietly moved.

**`Ctrl+Y` and not `Ctrl+Shift+Z` for Redo**, which is Qt's own first answer
here and also the key X8's toolbar tip claims (§4 item 11). The second and
third entries in Qt's list for Redo are not bound: one command holds one
sequence, because the shortcut map below has to be able to refuse a conflict,
and a map whose rows could each hold a list has no answer to "which of these
is the one you are taking".

**Every one of these is user-editable** and the map is `shortcuts.json` beside
`preferences.json`, `workspaces.json` and `session.json` under
`GRAPHICARTIST_CONFIG_DIR` (FORMATS §38). `Help ▸ Keyboard Shortcuts…` is the
dialog: a row per command, a key field, `Assign`, `Clear`, `Reset` and `Reset
All`. A sequence another command already holds is **refused at the point of
binding**, naming the holder, rather than accepted and left to shadow — two
`QAction`s on one sequence is Qt's `AmbiguousShortcut`, where neither fires and
nothing on screen says why. The file holds only the rows that differ from this
table, so a default corrected in a later version reaches somebody who never
rebound it.

The §4 toolbar tips and the tool column's tips are **read back off the binding**
rather than off this document, so a rebound key is on the tooltip the moment it
is rebound. The `Shortcut` column in §4 is what the key is *specified* to be,
and `check-shortcut-parity.mjs` compares it against this table through the
button-to-menu-item map in `MainWindow::standardToolbarMenuPaths` — which is
where two claims about one key had already drifted: items 12 and 13 said
`Ctrl+Shift+]` and `Ctrl+Shift+[` while the menu bound `Ctrl+Shift+Up` and
`Ctrl+Shift+Down`, so the tip named a key that did nothing.

---

## 4. Standard toolbar

32px tall, 3px vertical padding, 26px buttons, `sep` between groups. Fixed
contents — it does **not** change with the tool; that is the context toolbar's
job.

| # | Control | Type | Icon | Shortcut |
| --- | --- | --- | --- | --- |
| 1 | New | `split` | `std-new` | `Ctrl+N` · arrow: drawing type list |
| 2 | Open | `btn` | `std-open` | `Ctrl+O` |
| 3 | Save | `btn` | `std-save` | `Ctrl+S` |
| | `sep` | | | |
| 4 | Print | `btn` | `std-print` | `Ctrl+P` |
| 5 | Publish PDF | `btn` | `std-publish-pdf` | |
| 6 | Export | `split` | `std-export` | arrow: Picture / Animation / Video / Selection |
| | `sep` | | | |
| 7 | Cut | `btn` | `std-cut` | `Ctrl+X` |
| 8 | Copy | `btn` | `std-copy` | `Ctrl+C` |
| 9 | Paste | `split` | `std-paste` | `Ctrl+V` · arrow: In Place, Format, Special… |
| | `sep` | | | |
| 10 | Undo | `split` | `std-undo` | `Ctrl+Z` · arrow: undo history list |
| 11 | Redo | `split` | `std-redo` | `Ctrl+Y` · arrow: redo history list |
| | `sep` | | | |
| 12 | Bring to Front | `btn` | `std-bring-front` | `Ctrl+Shift+Up` |
| 13 | Send to Back | `btn` | `std-send-back` | `Ctrl+Shift+Down` |
| 14 | Rotate Left 90° | `btn` | `std-rotate-left` | |
| 15 | Rotate Right 90° | `btn` | `std-rotate-right` | |
| | `sep` | | | |
| 16 | Group | `btn` | `std-group` | `Ctrl+G` |
| 17 | Ungroup | `btn` | `std-ungroup` | `Ctrl+Shift+G` |
| | `sep` | | | |
| 18 | Overlays | `split` | `std-overlays` | arrow: Export Overlay, Print Overlay (g. 165) |
| 19 | Options | `btn` | `std-options` | |

Items 12–17 duplicate commands available on the Arrange panel and the Arrange
menu. That duplication is intentional: these are the operations people reach for
dozens of times an hour.

**Overlays** (item 18) is the one control here that puts something *on the
page*. g. 165: "the region, shown as a bounding box, is actually a layer
overlay which can be resized, repositioned over the export area and
shown/hidden". Ours is a rectangle on the document — not a layer, because a
layer would appear in the Layers panel and in the drawing, and an overlay is
neither — and there are two of them, one per menu item:

| Item | What the box means | Who reads it |
| --- | --- | --- |
| Export Overlay | the region `Export ▸ Picture…` offers as **Selected area** | `PictureExport::Options::region` |
| Print Overlay | the region `Print…` and `Publish PDF…` offer as **Overlay area** | `PrintJob::Range::Overlay` |

The button toggles the Export Overlay, which is the one people use; the arrow
chooses. Either overlay, once on, is dragged by its middle and resized by any
of its eight handles — §12.4's 7px squares, so it is grabbed the way everything
else on the canvas is — snapped like any other box, and each drag is one undo
entry. Turning one off does not forget where it was: the rectangle stays on the
document, so the next `Overlays ▸ Export Overlay` brings back the region you
set rather than the page.

It is drawn in `--accent` with a dashed edge and a 10% wash, which is
deliberately not what a selection looks like: an export region is a thing you
*aim*, and a box that looked selected would invite the delete key.

---

## 5. Drawing toolbar

34px wide, left edge. One 26px button per row with 4px padding either side,
`sep` of 7px between functional groups. A button with a flyout shows a 4px
corner triangle at its bottom-right.

### 5.1 Order and grouping

| # | Slot | Flyout members (in flyout order) | Key |
| --- | --- | --- | --- |
| 1 | Pointer | — | `V` |
| 2 | Node | — | `N` |
| 3 | Rotate | — | `R` |
| | `sep` | | |
| 4 | Pan | — | `H` |
| 5 | Zoom | — | `Z` |
| | `sep` | | |
| 6 | **Line Tools** ▸ | Pencil · Pen · B-Spline · Straight Line | `P` |
| 7 | **Smart Shapes** ▸ | Square · Rounded square · Ellipse · Triangle · Pentagon · Star · Arrow · Heart · Spiral · Arc · Cross · Speech bubble · Lightning · Crescent | `Q` |
| 8 | Shape Builder | — | `U` |
| 9 | **Vector Edit** ▸ | Freeform Paint · Flood · Erase · Knife · Crop | `E` |
| | `sep` | | |
| 10 | **Fill** ▸ | Fill · Transparency | `G` |
| 11 | Colour Picker | — | `I` |
| 12 | Brush | — | `B` |
| | `sep` | | |
| 13 | **Text** ▸ | Artistic Text · Frame Text | `T` |
| | `sep` | | |
| 14 | **Object Tools** ▸ | Replicate · Clone Selection · Blend | `M` |
| 15 | Shadow | — | `S` |
| | `sep` | | |
| 16 | **Connector** ▸ | Connector · Dimension | `C` |
| | `sep` | | |
| 17 | Insert Picture | — | `Shift+I` |
| 18 | Filter Effects | — | `F` |
| 19 | Presentation Camera | — | `K` |

19 buttons + 7 separators = **551px** tall. That fits the 604px canvas at
1280×800 with the bottom dock collapsed; below that the column scrolls (§5.4).

Grouping follows the user guide's own flyout structure: the Line Tools flyout
(g. 28, 33), the Smart Shapes flyout (g. 37), the Vector Edit flyout
(g. 39, 88, 90), the Fill flyout (g. 109), the Text flyout (g. 60), the
Replicate/Blend flyout (g. 134) and the Connector flyout (g. 50).

### 5.2 Flyout behaviour

- Click the button → activates the **currently shown** member.
- Click-and-hold (300ms), or click the corner triangle, or press `Alt+`*key* →
  opens the flyout as a horizontal strip to the right of the button, `--elev-1`,
  26px cells, one row.
- Choosing a member activates it **and** makes it the button's face
  (g. 37: "The button takes on the icon of the shape you selected").
- Pressing the group's key repeatedly cycles forward through the members; add
  `Shift` to cycle backwards.
- `Esc` closes the flyout without changing the tool.
- The flyout is keyboard-navigable with ←/→ and `Enter`.

### 5.3 Active tool indication

The active tool's button takes the `checked` state from `docs/DESIGN-TOKENS.md`
§6 (accent wash + 1px accent border + active icon tones). Exactly one tool is
active at all times; there is no "no tool" state.

### 5.4 Tool column overflow

When the column is taller than the available height, 12px chevron buttons
appear at the top and bottom of the column and it scrolls by one group per
click. Mouse wheel over the column scrolls it. Separators never sit at a
scroll boundary — the column snaps to group starts.

---

## 6. Context toolbar — mechanics

> This is the backbone of the UI. DrawPlus's working style is: pick a tool, the
> row under the standard toolbar becomes that tool's full control set. Getting
> this right matters more than anything else in the shell.

### 6.1 What drives it

The contents are a function of **(active tool, selection type, document mode)**,
resolved in that order:

1. The active tool supplies the base control set (§7).
2. If the selection has a type-specific overlay (picture, text, group, blend,
   replicate group, stencil), those controls are **appended** after a `sep`
   (§8).
3. Document mode (Stopframe / Keyframe / Presentation) can add a trailing group.

Changing tool swaps the contents with **no animation** (`--dur-0`). The row
never changes height and never wraps.

### 6.2 Zones and collapse order

Every control belongs to one of four zones. **Zones are collapse groups, not
contiguous runs** — the physical left-to-right order is the order of the table
in §7, which puts each tool's controls where that tool wants them. Zone D is the
one exception: it is always right-aligned against the overflow chevron.

| Zone | Holds | Collapses |
| --- | --- | --- |
| **A** | tool mode / sub-tool selection — what *kind* of thing this tool is doing right now | never |
| **B** | the tool's primary parameters | never |
| **B2** | secondary parameters: the cluster a tool can work without for a whole session | third |
| **C** | appearance: line, fill, colour, opacity | second |
| **D** | actions: apply, release, reset, launch a studio. Right-aligned. | first |

When the row is too narrow, controls move into an overflow popup opened by a
chevron pinned to the right edge, taking Zone D first, then C, then B2 — each
zone whole, never partially. The popup is a two-column grid with the zone name
as a heading over each group, not a vertical menu: a collapsed Dimension row
has 700px of controls in it, and a single column of those is unusable.

**The A + B rule.** Zone A and Zone B together must fit the 1024px minimum
window — 974px of row, after 12px of padding and the 38px the chevron
reserves. A tool whose primary set does not fit has mis-assigned its zones, not
discovered a layout problem. `tools/build-context-toolbars.mjs` measures every
row and fails the build if A + B exceeds 974px, so this cannot rot. Two tools
needed a B2 split to satisfy it (§16.1).

### 6.3 Shared behaviours

- **Empty selection, tool-level defaults.** With nothing selected, the controls
  set the tool's defaults for the next object drawn. With a selection, they edit
  the selection live. This is the single most important behaviour in the whole
  toolbar and it applies to every tool unless a row below says otherwise.
- **Mixed selection.** A field whose value differs across the selection shows
  empty with a `—` placeholder. Typing a value applies it to all.
- **Live drag.** `slide` and `spin` drags update the canvas on every frame and
  commit **one** undo entry on release.
- **Disabled, not removed.** Unavailable controls grey out in place (tokens §6);
  the row never reflows because something became unavailable.
- **Hint bar.** Hovering any control writes its hint string to the hint bar.

### 6.4 Persistence

Per-tool values persist for the session and are saved to preferences on exit.
"Update defaults from selection" (Format ▸ Default Properties) copies the
selection's properties into the relevant tools' defaults.

---

## 7. Context toolbar — per tool

### 7.1 Pointer — nothing selected

Document-level controls, as the guide describes for reaching Drawing Scale and
Options (g. 17, g. 20).

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Page Setup | `btn` | A | opens Page Setup | — |
| 2 | Drawing Scale | `btn` | A | opens Drawing Scale (g. 20) | 1:1 |
| 3 | Ruler Units | `drop` | B | mm, cm, m, in, ft, pt, pc, px | mm |
| 4 | Grid | `tgl` | B | on/off | off |
| 5 | Guides | `tgl` | B | on/off | on |
| 6 | Dynamic Guides | `tgl` | B | on/off | on |
| 7 | Snapping | `split` | B | on/off; arrow: Grid, Guides, Objects, Page edges | on, all |
| 8 | Overlays | `drop` | C | None, Export Overlay, Print Overlay | None |
| 9 | Options | `btn` | D | opens preferences | — |

### 7.2 Pointer — object(s) selected

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | X | `spin` | B | length, ±1e6 | — | bounding-box left |
| 2 | Y | `spin` | B | length | — | bounding-box top |
| 3 | W | `spin` | B | length, >0 | — | |
| 4 | H | `spin` | B | length, >0 | — | |
| 5 | Lock aspect | `tgl` | B | on/off | on | off for Smart Shapes (g. 68) |
| 6 | Rotation | `spin` | B | −180.0…180.0° | 0 | |
| 7 | Shear | `spin` | B | −89.0…89.0° | 0 | |
| 8 | Smart Sizing | `tgl` | A | on/off | off | scale/rotate/shear a multiple selection proportionally; Alt also toggles it (g. 68) |
| 9 | Scale line weights | `tgl` | B | on/off | on | |
| 10 | Scale effects | `tgl` | B | on/off | on | |
| | `sep` | | | | | |
| 11 | Align | `radio` ×6 | C | left, centre-h, right, top, centre-v, bottom | — | ≥2 objects (g. 81) |
| 12 | Distribute | `btn` ×2 | C | horizontal, vertical | — | ≥3 objects |
| 13 | Flip | `btn` ×2 | C | horizontal, vertical | — | |
| | `sep` | | | | | |
| 14 | Group | `btn` | D | — | — | ≥2 objects |
| 15 | Ungroup | `btn` | D | — | — | group only |
| 16 | Order | `btn` ×4 | D | front, forward, back, backward | — | |
| 17 | Convert to Curves | `btn` | D | — | — | shapes and text (g. 48) |
| 18 | Lock | `tgl` | D | on/off | off | |

### 7.3 Node

The node-edit set (g. 42–47).

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Node type | `radio` ×4 | A | Sharp, Smooth, Symmetric, Smart | — | reflects the selected node's type (g. 47) |
| | `sep` | | | | | |
| 2 | Add Node | `btn` | B | — | — | |
| 3 | Delete Node | `btn` | B | — | — | `Del` also |
| 4 | Join Curves | `btn` | B | — | — | two open ends selected |
| 5 | Break Curve | `btn` | B | — | — | |
| 6 | Close Curve | `btn` | B | — | — | adds a straight closing segment (g. 31) |
| 7 | Reverse Curve | `btn` | B | — | — | |
| 8 | Average Nodes | `split` | B | arrow: horizontally, vertically, both | both | |
| 9 | Clean Curves | `slide` | B | 0–100 | 20 | node-reduction strength (g. 41) |
| | `sep` | | | | | |
| 10 | Clamp | `btn` | B | — | — | B-spline control points only (g. 36) |
| 11 | Unclamp | `btn` | B | — | — | |
| 12 | Convert to Bézier | `btn` | B | — | — | B-spline only (g. 33) |
| | `sep` | | | | | |
| 13 | Line Colour | `swatch` | C | colour | current | |
| 14 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| | `sep` | | | | | |
| 15 | Convert to Curves | `btn` | D | — | — | |
| 16 | Select All Nodes | `btn` | D | — | — | `Ctrl+A` while the tool is active |

### 7.4 Rotate

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Mode | `radio` ×2 | A | Rotate, Shear | Rotate | |
| 2 | Angle | `spin` | B | −180.0…180.0° | 0 | |
| 3 | Shear X | `spin` | B | −89.0…89.0° | 0 | |
| 4 | Shear Y | `spin` | B | −89.0…89.0° | 0 | |
| 5 | Constrain | `spin` | B | 1–90°, off | 15° | `Shift` snaps to this step (g. 73) |
| 6 | Centre X | `spin` | B | length | object centre | movable centre of rotation (g. 74) |
| 7 | Centre Y | `spin` | B | length | object centre | |
| 8 | Reset Centre | `btn` | B | — | — | |
| 9 | Smart Sizing | `tgl` | A | on/off | off | rotates each object about its own centre (g. 69) |
| 10 | Copy on transform | `tgl` | C | on/off | off | `Ctrl` also (g. 74) |
| 11 | Preset angles | `split` | D | 30, 45, 60, 90, 180, left/right | 90 | re-applies on click (g. 74) |
| 12 | Reset Transform | `btn` | D | — | — | double-clicking with the shear cursor does the same (g. 75) |

### 7.5 Pan

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Zoom | `combo` | B | 25–4000%, Fit Page, Fit Width, Selection | 100% |
| 2 | Zoom Out / In | `btn` ×2 | B | ×0.8 / ×1.25 steps | — |
| 3 | Fit Page | `btn` | B | — | — |
| 4 | Actual Size | `btn` | B | 100% | — |
| 5 | Scroll with wheel | `drop` | C | Vertical, Zoom, Horizontal | Vertical |

### 7.6 Zoom

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Direction | `radio` ×2 | A | Zoom In, Zoom Out | In | `Alt` inverts |
| 2 | Zoom | `combo` | B | 25–4000% | 100% | |
| 3 | Fit Page | `btn` | B | — | — | |
| 4 | Fit Width | `btn` | B | — | — | |
| 5 | Zoom to Selection | `btn` | B | — | — | sel |
| 6 | Actual Size | `btn` | B | — | — | |

### 7.7 Pencil

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Smoothness | `slide` | B | 0–100 | 40 | fewer nodes as it rises; re-applies to the most recent line (g. 46) |
| 2 | Pressure Profile | `drop` | B | profile list from the Pressure panel | None | (g. 58) |
| | `sep` | | | | | |
| 3 | Line Colour | `swatch` | C | colour | current | |
| 4 | Line Style | `drop` | C | None, Solid, Dash, Double, Calligraphic | Solid | (g. 98) |
| 5 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| 6 | Opacity | `slide` | C | 0–100% | 100 | |
| | `sep` | | | | | |
| 7 | Fill on Create | `tgl` | A | on/off | off | fills the curve without closing it (g. 32) |
| 8 | Select on Create | `tgl` | A | on/off | on | (g. 32) |
| | `sep` | | | | | |
| 9 | Close Curve | `btn` | D | — | — | sel (g. 31) |
| 10 | Clean Curves | `btn` | D | — | — | sel |

### 7.8 Pen

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Creation Mode | `radio` ×3 | A | Smooth, Smart, Line | Smart | (g. 29–30) |
| 2 | Fill on Create | `tgl` | A | on/off | off | |
| | `sep` | | | | | |
| 3 | Line Colour | `swatch` | C | colour | current | |
| 4 | Line Style | `drop` | C | None, Solid, Dash, Double, Calligraphic | Solid | |
| 5 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| 6 | Opacity | `slide` | C | 0–100% | 100 | |
| | `sep` | | | | | |
| 7 | Node type | `radio` ×4 | B | Sharp, Smooth, Symmetric, Smart | Smart | applies to the next/selected node |
| 8 | Delete Node | `btn` | B | — | — | clicking a node also deletes it (g. 46) |
| | `sep` | | | | | |
| 9 | Close Curve | `btn` | D | — | — | |
| 10 | Convert to Curves | `btn` | D | — | — | |

### 7.9 B-Spline

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Clamp | `btn` | A | — | — | sharp corner / straight run (g. 36); `Alt` while drawing |
| 2 | Unclamp | `btn` | A | — | — | |
| 3 | Show control polygon | `tgl` | A | on/off | on | |
| | `sep` | | | | | |
| 4 | Line Colour | `swatch` | C | colour | current | |
| 5 | Line Style | `drop` | C | None, Solid, Dash, Double, Calligraphic | Solid | |
| 6 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| 7 | Opacity | `slide` | C | 0–100% | 100 | |
| 8 | Fill on Create | `tgl` | A | on/off | off | |
| | `sep` | | | | | |
| 9 | Close Shape | `btn` | D | — | — | |
| 10 | Convert to Bézier | `btn` | D | — | — | one-way (g. 33) |

### 7.10 Straight Line

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Constrain angle | `spin` | A | 1–90°, off | 15° | `Shift` snaps |
| | `sep` | | | | | |
| 2 | Line Colour | `swatch` | C | colour | current | |
| 3 | Line Style | `split` | C | None, Solid, Dash, Double, Calligraphic; arrow: dash patterns (g. 99) | Solid | |
| 4 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| 5 | Opacity | `slide` | C | 0–100% | 100 | |
| 6 | Start cap | `drop` | C | none + 12 arrowheads | none | (g. 99) |
| 7 | End cap | `drop` | C | none + 12 arrowheads | none | |
| 8 | Cap style | `drop` | C | Butt, Round, Square | Butt | |
| 9 | Join | `drop` | C | Mitre, Round, Bevel | Mitre | |
| 10 | Mitre limit | `spin` | C | 1–20 | 4 | (g. 79) |
| | `sep` | | | | | |
| 11 | Fill on Create | `tgl` | A | on/off | off | |
| 12 | Close Curve | `btn` | D | — | — | |

### 7.11 Smart Shapes

Parameters 1–3 are **shape-dependent**: the shape declares which of its slider
handles are exposed numerically, and the labels change with the shape
(g. 37–38). Unused parameter slots are hidden, not greyed — this is the one
exception to §6.3's "disabled, not removed", because an empty "Parameter 3"
box is meaningless.

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Shape | `gallery` | A | the 14 flyout shapes | last used | changing it morphs the selection (g. 37) |
| | `sep` | | | | | |
| 2 | Parameter 1 | `slide` | B | 0–100% | per shape | e.g. Corner radius (rounded square), Points (star), Head width (arrow) |
| 3 | Parameter 2 | `slide` | B | 0–100% | per shape | e.g. Inner radius (star), Tail length (arrow) |
| 4 | Parameter 3 | `slide` | B | 0–100% | per shape | e.g. Start angle (arc) |
| 5 | Sweep start | `spin` | B | 0–360° | 0 | arc / pie shapes only |
| 6 | Sweep end | `spin` | B | 0–360° | 360 | |
| | `sep` | | | | | |
| 7 | Line Colour | `swatch` | C | colour | current | |
| 8 | Fill | `swatch` | C | colour / gradient / bitmap / vector | current | |
| 9 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt | |
| 10 | Opacity | `slide` | C | 0–100% | 100 | |
| | `sep` | | | | | |
| 11 | Lock aspect | `tgl` | A | on/off | off | `Shift` also (g. 37) |
| 12 | Draw from centre | `tgl` | A | on/off | off | `Ctrl` also |
| 13 | Convert to Curves | `btn` | D | — | — | irreversible (g. 48) |

### 7.12 Shape Builder

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Mode | `radio` ×2 | A | Add, Subtract | Add | `Alt` inverts (g. 76) |
| 2 | Result | `drop` | B | Single shape, Separate shapes | Single shape | |
| 3 | Take style from | `drop` | B | Topmost, Bottom-most, Current defaults | Topmost | |
| 4 | Keep originals | `tgl` | B | on/off | off | |
| 5 | Clean result | `tgl` | B | on/off | on | removes redundant nodes |
| | `sep` | | | | | |
| 6 | Line Colour | `swatch` | C | colour | current | only with "Current defaults" |
| 7 | Fill | `swatch` | C | fill | current | |
| | `sep` | | | | | |
| 8 | Release | `btn` | D | — | — | sel |

### 7.13 Flood

Settings named by the guide at g. 40.

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Tolerance | `slide` | B | 0–100 | 20 | difference from the start pixel at which a boundary is found |
| 2 | Feature Size | `spin` | B | 1–40 px | 4 | smaller = more accurately shaped flood |
| 3 | Inflate / Deflate | `spin` | B | −20…+20 px | 0 | positive closes gaps, negative for effect |
| 4 | Sample | `drop` | B | Current layer, All layers | All layers | |
| | `sep` | | | | | |
| 5 | Fill | `swatch` | C | colour / gradient / bitmap / vector | current | the flood takes the current Fill swatch (g. 40) |
| 6 | Opacity | `slide` | C | 0–100% | 100 | |
| 7 | Apply Line Style | `tgl` | C | on/off | off | uses the Line panel's current style |
| | `sep` | | | | | |
| 8 | Select on Create | `tgl` | A | on/off | on | |
| 9 | Clean Curves | `btn` | D | — | — | tidies the new flood shape (g. 41) |

### 7.14 Fill

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Fill Type | `drop` | A | None, Solid, Linear, Radial, Elliptical, Conical, Square, Three Colour, Four Colour, Mesh, Bitmap, Plasma, Vector | Linear | (g. 92, 102) |
| 2 | Apply to | `radio` ×2 | A | Fill, Line | Fill | gradients apply to either |
| | `sep` | | | | | |
| 3 | Start Colour | `swatch` | C | colour + opacity | object colour | (g. 103) |
| 4 | End Colour | `swatch` | C | colour + opacity | white | |
| 5 | Mid stops | `btn` | B | opens the stop editor | — | add/delete/recolour stops (g. 104) |
| 6 | Reverse | `btn` | B | — | — | |
| 7 | Spread | `drop` | B | Pad, Repeat, Reflect | Pad | |
| | `sep` | | | | | |
| 8 | Scale | `spin` | B | 1–1000% | 100 | bitmap / plasma / vector only (g. 106) |
| 9 | Spacing | `spin` | B | 1–1000% | 100 | vector only |
| 10 | Rotation | `spin` | B | −180.0…180.0° | 0 | bitmap / vector only |
| 11 | Recolour | `swatch` ×2 | C | ink, paper | — | vector only |
| | `sep` | | | | | |
| 12 | Copy Fill | `btn` | D | — | — | |
| 13 | Paste Fill | `btn` | D | — | — | |
| 14 | Reset Path | `btn` | D | — | — | back to the default fill path |

### 7.15 Transparency

Opacity is a property of colour; *transparency* is the object-level gradient or
bitmap effect (g. 107, 110).

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Transparency Type | `drop` | A | None, Linear, Radial, Elliptical, Conical, Square, Three Colour, Four Colour, Bitmap | Linear |
| 2 | Start Level | `slide` | B | 0–100% | 0 |
| 3 | End Level | `slide` | B | 0–100% | 100 |
| 4 | Mid stops | `btn` | B | opens the stop editor | — |
| 5 | Reverse | `btn` | B | — | — |
| 6 | Spread | `drop` | B | Pad, Repeat, Reflect | Pad |
| 7 | Bitmap | `gallery` | B | bitmap transparency gallery | — |
| 8 | Scale | `spin` | B | 1–1000% | 100 |
| 9 | Rotation | `spin` | B | −180.0…180.0° | 0 |
| 10 | Remove | `btn` | D | — | — |

Bitmap transparency values are not editable along a path (g. 112): controls 2–6
disable when the type is Bitmap.

### 7.16 Brush

Line Colour, Width and Opacity are the three the guide names explicitly
(g. 57).

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Brush Category | `drop` | A | Document, Natural Media, Paint, Spray, Effects, Photo, Edge, My Brushes | Natural Media | mirrors the Brushes panel (g. 56) |
| 2 | Brush | `gallery` | A | brushes in the category | first | |
| | `sep` | | | | | |
| 3 | Line Colour | `swatch` | C | colour | current | photo brushes recolour too (g. 57) |
| 4 | Width | `slide` | C | 0.1–200 pt | 8 pt | |
| 5 | Opacity | `slide` | C | 0–100% | 100 | |
| | `sep` | | | | | |
| 6 | Pressure Profile | `drop` | B | profiles from the Pressure panel | None | (g. 59) |
| 7 | Smoothness | `slide` | B | 0–100 | 40 | |
| 8 | Repeat | `drop` | B | Stretch, Repeat, Repeat to fit | Stretch | how the brush bitmap maps along the stroke |
| | `sep` | | | | | |
| 9 | Fill on Create | `tgl` | A | on/off | off | (g. 32) |
| 10 | Select on Create | `tgl` | A | on/off | on | |
| 11 | Clean Curves | `btn` | D | — | — | sel |

### 7.17 Freeform Paint

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Mode | `radio` ×2 | A | Add, Subtract | Add | "add to"/augment (g. 89) |
| 2 | Nib | `radio` ×3 | B | Circle, Square, Diamond | Circle | (g. 90) |
| 3 | Width | `slide` | B | 1–200 px | 16 | |
| 4 | Smoothness | `slide` | B | 0–100 | 40 | |
| 5 | Fill | `swatch` | C | fill | current | new-object case only |
| 6 | Line Colour | `swatch` | C | colour | current | |

### 7.18 Erase

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Nib | `radio` ×3 | A | Circle, Square, Diamond | Circle | (g. 90) |
| 2 | Width | `slide` | B | 1–200 px | 16 | |
| 3 | Smoothness | `slide` | B | 0–100 | 40 | |
| 4 | Scope | `drop` | B | Selected objects, Current layer, All layers | Selected objects | (g. 89) |
| 5 | Close result | `tgl` | B | on/off | on | keeps erased shapes closed |

### 7.19 Knife

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Cutting Profile | `drop` | A | Straight, Bump, Zigzag, Wave, Torn, Saw | Straight | (g. 88) |
| 2 | Profile Scale | `spin` | B | 10–400% | 100 | non-straight profiles |
| 3 | Smoothness | `slide` | B | 0–100 | 40 | how regular the freeform cut is (g. 88) |
| 4 | Scope | `drop` | B | Selected objects, All objects | Selected objects | unselected objects are not split (g. 89) |
| 5 | Close fragments | `tgl` | B | on/off | on | |
| 6 | Keep both sides | `tgl` | B | on/off | on | off = click a fragment to discard it |

### 7.20 Crop

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Mode | `radio` ×2 | A | Crop to Shape, Clip to Shape | Crop | crop is destructive to the frame, clip is live |
| 2 | Fit | `drop` | B | None, Fit, Fill, Stretch | None | how content sits in the new frame |
| 3 | Feather | `slide` | B | 0–100 px | 0 | |
| 4 | Offset X | `spin` | B | length | 0 | content position inside the crop |
| 5 | Offset Y | `spin` | B | length | 0 | |
| 6 | Scale | `spin` | B | 1–1000% | 100 | |
| 7 | Select Cropped Object | `btn` | D | — | — | reach the content inside the frame (g. 119) |
| 8 | Release Crop | `btn` | D | — | — | |

### 7.21 Blend

The three options the guide names (g. 134) plus the surrounding set.

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Blend Steps | `spin` | B | 1–200 | 5 | smoothness of the morph |
| 2 | Position Profile | `drop` | B | Linear, Ease In, Ease Out, Ease Both, Custom… | Linear | rate of transform |
| 3 | Attribute Profile | `drop` | B | Linear, Ease In, Ease Out, Ease Both, Custom… | Linear | rate of the attribute blend |
| 4 | Colour Blend Type | `drop` | B | RGB, HSL short, HSL long | RGB | colour distribution between the two objects |
| 5 | Blend line | `tgl` | C | on/off | on | blend the line properties too |
| 6 | Reverse | `btn` | D | — | — | |
| 7 | Fit to Curve | `btn` | D | — | — | (g. 135) |
| 8 | Release | `btn` | D | — | — | |

### 7.22 Shadow

The on-canvas node set is Shear X/Scale Y, Shear Y/Scale X, Reposition,
Opacity, Lock Point and Blur (g. 132); each has a numeric equivalent here.

The shear and scale pair sit in zone B2, the first cluster to collapse: they
are what the Advanced toggle governs, and keeping them in B put the row's
non-collapsing zones over the A+B floor once the native shell measured it with
real font metrics.

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Advanced | `tgl` | A | on/off | on | off = simple draggable shadow only (g. 133) |
| 2 | Colour | `swatch` | C | colour | black | (g. 133) |
| 3 | Opacity | `slide` | B | 0–100% | 60 | |
| 4 | Blur | `slide` | B | 0–100 pt | 4 | |
| 5 | Offset X | `spin` | B | length | 2 mm | |
| 6 | Offset Y | `spin` | B | length | 2 mm | |
| 7 | Shear X | `spin` | B2 | −89.0…89.0° | 0 | |
| 8 | Shear Y | `spin` | B2 | −89.0…89.0° | 0 | |
| 9 | Scale X | `spin` | B2 | 1–400% | 100 | |
| 10 | Scale Y | `spin` | B2 | 1–400% | 100 | |
| 11 | Lock Point | `tgl` | B | on/off | off | pins the shadow's anchor |
| 12 | Remove Shadow | `btn` | D | — | — | double-click the object does the same (g. 133) |

### 7.23 Replicate

Two modes, always starting in Replicate (g. 71).

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Mode | `radio` ×2 | A | Replicate, Spacing | Replicate | |
| 2 | Columns | `spin` | B | 1–200 | 1 | (g. 72) |
| 3 | Rows | `spin` | B | 1–200 | 1 | |
| 4 | H Spacing | `spin` | B | length, ≥0 | 0 | Spacing mode |
| 5 | V Spacing | `spin` | B | length, ≥0 | 0 | |
| 6 | Angle | `spin` | B | −180.0…180.0° | 0 | direction the copies run in |
| 7 | Group result | `tgl` | B | on/off | on | |
| 8 | Release | `btn` | D | — | — | turns the replication into plain objects |

### 7.24 Clone Selection

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Count | `spin` | B | 1–200 | 1 |
| 2 | Offset X | `spin` | B | length | 2 mm |
| 3 | Offset Y | `spin` | B | length | 2 mm |
| 4 | Rotate per copy | `spin` | B | −180.0…180.0° | 0 |
| 5 | Scale per copy | `spin` | B | 1–400% | 100 |
| 6 | Opacity per copy | `spin` | C | 1–100% | 100 |
| 7 | Apply | `btn` | D | — | — |

### 7.25 Dimension

Sub-tool selection lives on this toolbar, exactly as the guide describes
(g. 50): "click the respective tool from the Dimension context toolbar".

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Sub-tool | `radio` ×5 | A | Auto, Horizontal, Vertical, Slanted, Angular | Auto | (g. 50–51) |
| | `sep` | | | | | |
| 2 | Units | `drop` | B | document unit + all units | document | |
| 3 | Precision | `spin` | B | 0–4 decimals | 2 | |
| 4 | Show units | `tgl` | B | on/off | on | |
| 5 | Prefix | `text` | B2 | free text | empty | |
| 6 | Suffix | `text` | B2 | free text | empty | |
| 7 | Label position | `drop` | B2 | Above, Centre (break the line), Below | Above | |
| 8 | Label size | `spin` | B2 | 4–96 pt | 8 pt | |
| 9 | Extension offset | `spin` | B2 | length | 2 mm | gap between object and extension line (g. 51) |
| 10 | Extension overshoot | `spin` | B2 | length | 1 mm | |
| 11 | Arrowheads | `drop` | C | 8 styles + none | solid arrow | |
| | `sep` | | | | | |
| 12 | Line Colour | `swatch` | C | colour | current | |
| 13 | Line Width | `slide` | C | 0–20 pt, `Hairline` | 0.5 pt | |
| | `sep` | | | | | |
| 14 | Drawing Scale | `btn` | D | opens Drawing Scale | — | dimensions track the scale (g. 20) |

### 7.26 Connector

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Connector Type | `radio` ×3 | A | Straight, Right-angle, Curved | Right-angle |
| 2 | Route around objects | `tgl` | B | on/off | on |
| 3 | Jump style | `drop` | B | None, Arc, Gap, Square | Arc |
| 4 | Corner radius | `spin` | B | 0–20 px | 3 |
| 5 | Start cap | `drop` | C | none + 12 arrowheads | none |
| 6 | End cap | `drop` | C | none + 12 arrowheads | solid arrow |
| 7 | Line Colour | `swatch` | C | colour | current |
| 8 | Line Style | `drop` | C | Solid, Dash, Double | Solid |
| 9 | Line Width | `slide` | C | 0–200 pt, `Hairline` | 1 pt |
| 10 | Show connection points | `tgl` | D | on/off | on |

### 7.27 Colour Picker

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Picker Type | `drop` | A | Point Sampler, Square Sampler, Circle Sampler, Gradient Sampler | Point Sampler | (g. 101) |
| 2 | Picker Size | `spin` | B | 1–64 px | 5 | Square and Circle only |
| 3 | Gradient Sensitivity | `slide` | B | 1–100 | 50 | Gradient Sampler only — level of detail sampled |
| 4 | Sample from | `drop` | B | Document, Current layer, Screen | Document | screen sampling is point-only (g. 102) |
| | `sep` | | | | | |
| 5 | Apply to | `radio` ×3 | C | Line, Fill, Both | Fill | |
| 6 | Picked Colour | `swatch` | C | read-only result | — | mirrors the Colour panel's Picked Colour |
| 7 | Add to Document Palette | `btn` | D | — | — | (g. 102) |

### 7.28 Artistic Text

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Font | `combo` | A | installed fonts, previewed in their own face | last used | |
| 2 | Size | `combo` | A | 4–1638 pt | 24 pt | |
| | `sep` | | | | | |
| 3 | Bold | `tgl` | B | on/off | off | |
| 4 | Italic | `tgl` | B | on/off | off | |
| 5 | Underline | `split` | B | on/off; arrow: single, double, thick | off | |
| 6 | Script | `radio` ×2 | B | Superscript, Subscript | none | |
| 7 | OpenType features | `split` | B | ligatures, alternates, figures, fractions | per font | (g. 63) |
| | `sep` | | | | | |
| 8 | Align | `radio` ×4 | B | left, centre, right, justify | left | |
| 9 | Tracking | `slide` | B2 | −200…+800 /1000 em | 0 | |
| 10 | Leading | `slide` | B2 | 50–400% | 120% | |
| 11 | Bullets / Numbering | `split` ×2 | B2 | list presets | none | |
| 12 | Level | `btn` ×2 | B2 | promote, demote | — | |
| | `sep` | | | | | |
| 13 | Line Colour | `swatch` | C | colour | current | colour comes from the Colour or Swatch panel (g. 61) |
| 14 | Fill | `swatch` | C | fill | current | |
| | `sep` | | | | | |
| 15 | Preset Text Paths | `split` | D | arch, arc, circle, wave, detach | none | the button fits the text to a curve selected alongside it; the arrow picks a preset instead (g. 64), and detaches the text from the curve again |
| 16 | Text Fitting | `drop` | D | None, Shrink to fit, Grow to fit | None | |
| 17 | Edit Text window | `btn` | D | — | — | (g. 62) |
| 18 | Convert to Curves | `btn` | D | — | — | (g. 63) |

**Fitting text to a curve has an inverse, and it is `Detach Text from Path`.**
§7.28 #15's button turns the curve selected alongside the text into the text's
own baseline, and that used to be a one-way door: nothing in the window put the
flow back, so a drawing closed with text on a curve had it on that curve for
good — undo is the session's, not the file's. The last item on #15's arrow and
`Format ▸ Detach Text from Path` are the same command, and they sit where the
fit does so the pair are found together.

It gives the text back the kind it had *before* the curve — artistic text to
artistic text, a frame to a frame with the box it brought, which is why the fit
keeps `w × h` rather than zeroing it. The glyphs stay **where they are laid
out**, not where they sat before the fit: an inverse should look like nothing
moved, and a command that also shifted the text would be a second edit wearing
the first one's name. The curve on the node is not thrown away — the text
simply stops riding it, which is what the Python app does too — and the fields
that only mean something on a path are cleared, because a `pathStart` dragged
half way along and left behind is what makes the *next* fit start in the wrong
place. One undo entry, `Detach Text from Path`. The item is **disabled, not
hidden**, when the selection is not a text object on a path.

### 7.29 Frame Text

All of §7.28, then after a `sep`:

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 19 | Columns | `spin` | B | 1–20 | 1 | |
| 20 | Gutter | `spin` | B2 | length, ≥0 | 4 mm | |
| 21 | Inset | `spin` | B2 | length, ≥0 | 1 mm | frame padding |
| 22 | Vertical align | `radio` ×3 | B | top, middle, bottom | top | |
| 23 | Wrap around objects | `tgl` | B2 | on/off | off | |
| 24 | Link Frames | `btn` | D | — | — | flows overflow into the next frame |
| 25 | Unlink | `btn` | D | — | — | |
| 26 | Autofit | `drop` | D | None, Shrink text, Grow frame | None | |

The overflow indicator is drawn on the frame itself (§12.4), not here.

### 7.30 Insert Picture

Tool-active row (before a picture exists):

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Placement | `drop` | A | Click for default size, Drag to size | Drag to size |
| 2 | Link / Embed | `radio` ×2 | A | Linked, Embedded | Embedded |
| 3 | Picture List | `gallery` | B | pending pictures from a multi-select import (g. 115) | — |
| 4 | Browse… | `btn` | D | — | — |

### 7.31 Filter Effects

A button that opens the Filter Effects dialog (g. 129), but it also carries a
live row when an object with effects is selected:

| # | Control | Type | Zone | Values | Default |
| --- | --- | --- | --- | --- | --- |
| 1 | Effect | `drop` | A | the object's effect stack, in order | topmost |
| 2 | Enable | `tgl` | A | on/off | on |
| 3 | Move up / down | `btn` ×2 | B | reorder the stack | — |
| 4 | Parameter 1–3 | `slide` ×3 | B | per effect | per effect |
| 5 | Edit… | `btn` | D | opens the full dialog | — |
| 6 | Remove | `btn` | D | — | — |
| 7 | Clear all | `btn` | D | — | — |

Control 4 is three sliders, not one — a row that promises "Parameter 1–3" and
builds a single field is a row that lies. Each takes the next parameter of the
effect chosen in control 1, and both its label and its range come from that
effect's own parameter schema; a selected effect with fewer than three
parameters hides the spare sliders rather than showing dead ones.

Selecting the tool shows this row rather than opening the dialog on the spot:
the whole reason the row exists is that the common edits — switch an effect
off, nudge its blur, reorder two — should not need a modal window. Control 5
is the way to the dialog, as is Format ▸ Filter Effects….

### 7.32 Presentation Camera

| # | Control | Type | Zone | Values | Default | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Ratio | `drop` | A | 16:9, 4:3 | 16:9 | (g. 171) |
| 2 | Insert Slide | `btn` | A | — | — | |
| 3 | Delete Slide | `btn` | A | — | — | |
| | `sep` | | | | | |
| 4 | Transition | `drop` | B | Cut, Fade, Pan, Pan + Zoom | Pan + Zoom | (g. 172) |
| 5 | Transition Time | `spin` | B | 0–10000 ms | 1000 | |
| 6 | Hold Time | `spin` | B | 0–60000 ms | 2000 | |
| 7 | Reveal | `drop` | B | All at once, Progressive, Layer by layer | All at once | (g. 168) |
| 8 | Loop | `tgl` | B | on/off | off | |
| | `sep` | | | | | |
| 9 | Preview | `btn` | D | — | — | |
| 10 | Export… | `btn` | D | video / Flash presets | — | (g. 151) |

---

## 8. Context toolbar — selection-type overlays

Appended after a `sep` when the selection matches, regardless of the active
tool. Each is at most six controls, because they are additive.

| Selection | Appended controls |
| --- | --- |
| **Picture** | Cutout… `btn` (g. 115) · Photo Filters… `btn` (g. 118) · AutoTrace `split` (B/W, Logo, Photo) (g. 121) · Replace… `btn` · Link/Embed `drop` (Embedded, Linked) · Reset Crop `btn` |
| **Text object** | the full §7.28 row replaces Zone B/C of whatever tool is active |
| **Group** | Enter Group `btn` · Ungroup `btn` · Objects `label` (count) |
| **Multiple selection** | Group `btn` · Align `radio`×6 (left, centre-h, right, top, centre-v, bottom) · Distribute `btn`×2 (horizontal, vertical) · Smart Sizing `tgl` |
| **Blend group** | Blend Steps `spin` · Reverse `btn` · Fit to Curve `btn` · Release `btn` |
| **Replicate group** | Mode `radio`×2 (Replicate, Spacing) · Columns `spin` · Rows `spin` · H Spacing `spin` · V Spacing `spin` · Release `btn` |
| **Stencil** | Lift Stencil `btn` (g. 138) · Opacity `slide` |
| **Warped object** | Warp `drop` (None, Instant 3D, Perspective, Envelope) · Envelope `drop` (Envelope, Arch, Arch Down, Bulge, Pinch, Flag, Fisheye) · Rotate `spin`×2 (X, Y) · Distance `spin` (1.0…50.0 box widths) · Convert Warp to Curves `btn` |
| **Export overlay** | Export Name `text` (g. 166) · Export `btn` · Make Bitmap Fill `btn` · Make Vector Fill `btn` |
| **Dimension line** | the §7.25 row, minus the sub-tool group |
| **Curve / shape** | Close Curve `btn` · Convert to Curves `btn` · Create Contour `btn` · Join `split` (Add, Subtract, Intersect, Exclude, Divide) |

The **Replicate group** row writes its two spacing fields out as `H Spacing`
and `V Spacing` rather than as one `Spacing ×2`, which is the only place this
table spells a pair apart. Two reasons, and both are about the row being
suppressible: an overlay is only appended when its controls are *not* already
on screen — §7.23's own row carries all six under the Replicate tool, exactly
as §7.21's carries the Blend group's four — and a `×2` with no member names in
the parentheses generates two fields that cannot be told apart by label, so the
second would be a control nothing could reach. The names are §7.23's, so the
subset relation the suppression rests on holds by construction.

The second half of that argument is not special to Replicate, and the
**Multiple selection** row was the one place it had not been applied: its
`Align` and `Distribute` were written as a bare `radio`×6 and `btn`×2, so the
six radio buttons were generated as `Align 1`…`Align 6` and the two buttons with
no member name at all, and the wiring, which asks for `Align`/`left`, found
none of them. On the Pointer row that was invisible, because §7.2's own
`Align` is on screen too and is the copy a lookup reaches first; under the
Rotate tool the overlay's copies were the only ones there and eight buttons did
nothing (JAN-806). The names are now §7.2's, for the same reason Replicate's
are §7.23's. **So: every `×n` in this table now names its members in the
parentheses**, which is the shape to check the next overlay against.

---

## 9. On-canvas object bar

A small horizontal bar that appears **below the selection's bounding box** on
the canvas, 24px tall, `--elev-1`, holding at most four buttons. The guide
describes several commands living here rather than on a toolbar
(g. 80 Group/Ungroup, g. 72 Replicate/Spacing, g. 138 Lift Stencil, g. 166
Export).

| Selection | Buttons |
| --- | --- |
| Multiple selection | Group |
| Group | Ungroup · Enter Group |
| Replicate group | Replicate · Spacing · Ungroup |
| Stencil | Lift Stencil |
| Export overlay | Export · Bitmap Fill · Vector Fill |
| Blend group | Release |

Rules: it never overlaps the status bar (it flips above the selection when there
is no room below); it hides during a drag; it hides at zoom levels below 25%;
and every command on it is also reachable from a menu **or from the §8 overlay
for the same selection**, because it is a shortcut, not the only path. Group,
Ungroup and Enter Group are in Arrange; Lift Stencil, Release and Spacing are
in their own §8 overlays.

That rule now holds for every button on the bar, and the last one to owe it was
**Replicate**: it belonged to the Replicate tool, which was not in, so the bar
was the only place it existed. §7.23's row landed with it and its Mode radio is
the second path — for **Spacing** as well, which is the same control's other
member. A radio member is a thing you press, so it counts; the test that keeps
this honest reads the member values as well as the control labels.

**Make Bitmap Fill** and **Make Vector Fill** were on that list until the
Export Overlay became selectable: they are now also on §8's Export overlay row
for the same selection, wired to one implementation and not two (FORMATS §34.3
and FORMATS §34.4). The spelling differs between the two places the spec puts them — the
bar says `Bitmap Fill` where the row says `Make Bitmap Fill`, which is the
spec's own wording kept rather than tidied — and the rule is about there being
a second path, not about the two labels matching letter for letter.

---

## 10. Studio dock

272px wide by default, right edge, full height between the context toolbar and
the status bar.

### 10.1 Structure

Three stacked **panel groups**. Each group is a 24px tab strip plus a body,
drawn inside a 1px `--border-subtle` edge; the splitter between two of them is
a `--surface-sunken` trough at rest and an accent wash under the pointer. The
edge is what says where one section ends and the next begins — Jan asked for it
twice, from his own screenshot, and it is a deliberate exception to the flat
look's "no panel outline" (JAN-270). Groups are separated by a 4px draggable
splitter.

| Group | Default height | Tabs |
| --- | --- | --- |
| 1 — Colour | 196 | Colour · Swatch · Line · Transparency |
| 2 — Assets | 236 | Brushes · Styles · Gallery · Stencils |
| 3 — Document | flex, min 180 | Layers · Pages · Arrange · Align · Transform · Pressure · How-To |

The **bottom dock** carries the wide, timeline-shaped panels, which the guide
places at the bottom of the workspace (g. 144, 148, 172). Drawing mode has
nothing timeline-shaped to show, so it carries nothing and stays collapsed —
the page strip lives in the Studio dock, and one panel cannot be in two docks
at once (FORMATS §21.1):

| Mode | Bottom dock tabs | Default |
| --- | --- | --- |
| Drawing | — | collapsed |
| Stopframe | Frames | open, 140 |
| Keyframe | Storyboard · Easing · Actions | open, 140 |
| Presentation | Slides | open, 140 |

**Images** is not a dock panel: it lives inside the Photo Filters studio and is
hidden there by default (g. 118).

**How-To is in group 3 and not in group 2**, which is the one placement decision
in this table that is not X8's. It is a task list beside the drawing rather
than an asset library, so "Assets" would be the wrong neighbours; and it is the
only panel whose body is *prose*, which wants the height only the flex group
can give it. It is last in that group's strip for the reason `Buy Me a Coffee ☕`
is last in Help: the row with one thing appended, not a row reordered around a
new tab. Why there is a How-To tab at all is §16.6.

Seven tabs is more than seven labels' worth of strip at any width this dock
takes, so **last in the strip is only survivable because of §10.2's icon-only
stage** — the one that drops the labels before it reaches for scroll arrows.
Without it the seventh tab is off the end at every dock width, which is where
JAN-942 found it: the panel the corpus names most often was the one piece of
chrome you had to already know about to find.

### 10.2 Tab strip

- 24px tall, tabs are icon + label, 6px padding, minimum 28px.
- When tabs do not fit, labels drop first (icon-only), then the strip gains
  `‹ ›` scroll chevrons. Tabs never wrap.
- The labels come off **the whole strip at once**, not a character at a time.
  A label elided to `A…` is narrower and no more readable, and it spends on
  five characters the room a seventh *icon* needs: group 3's seven tabs fit at
  260, the narrowest the dock goes, and did not fit as labels at 520 (JAN-942).
  An icon-only tab carries its panel's name as its hint — with the label not
  drawn, that is the only thing left saying which icon is which, so the hint
  arrives with the label's departure and goes again with its return.
- The active tab uses the `checked` state; its body is the only one rendered.
- Right-click a tab: Float, Close, Move to Group ▸, Reset Group.
- Drag a tab: within the strip to reorder; onto another group's strip to move
  it; onto the canvas to float it (§11).

### 10.3 Panels

Each panel is a 22px header (title + `act-menu` panel menu + `act-float` +
`act-close`) then a body. Panel menus always include Reset Panel and Float.
The group's shrink/expand chevron is not in this header — it is on the tab
strip above it, which is the part of a collapsed group that stays on screen
(§11.3).

#### Colour — group 1, 196px

| Control | Type | Values |
| --- | --- | --- |
| Line / Fill swatch pair | `compound` | overlapping swatches; click to bring one to the front; `act-link` links them; `act-swap` exchanges them; `act-none` sets None/Original (g. 95–96) |
| Colour Picker | `btn` | point sampler, anywhere on screen (g. 102) |
| Colour Model | `drop` | HSL Colour Wheel, HSL Colour Box, HSL Sliders, RGB Sliders, RGB Hex, CMYK Sliders, Tinting (g. 93) |
| Model body | `compound` | wheel + saturation/lightness triangle; or box; or 3–4 labelled sliders with numeric fields; Tinting is a single −100…+100% shade/tint slider (g. 96) |
| Hex | `text` | `#RRGGBB`, always present regardless of model |
| Opacity | `slide` | 0–100% (g. 108) |
| Blend Mode | `drop` | Normal, Multiply, Screen, Overlay, Darken, Lighten, Colour Dodge, Colour Burn, Hard Light, Soft Light, Difference, Exclusion, Hue, Saturation, Colour, Luminosity (g. 97) |
| Picked Colour | `swatch` | result of the Colour Picker tool (g. 101) |
| Recent | `grid` | last 12 colours used, 18px cells, one row |

#### Swatch — group 1, 196px

| Control | Type | Values |
| --- | --- | --- |
| Line / Fill swatch pair | `compound` | as Colour |
| Category | `radio` ×5 | Solid, Gradient, Bitmap, Plasma, Vector (g. 94, 104) |
| Palette | `drop` | Document Palette, Standard RGB, Standard CMYK, themed palettes, My Palettes |
| Swatch grid | `grid` | 18px cells, scrollable; drag a swatch onto an object to apply without selecting (g. 96) |
| Add / Delete / Rename | `btn` ×3 | manage the current palette |
| Palette menu | `btn` | New Palette, Duplicate, Import…, Export…, Palette Manager… |

Automatic gradients (Linear, Radial, Elliptical, Conical) track the object's
current colour (g. 103) and are the first four cells of the Gradient category.
The other four of g. 102's list — Square, Three Colour, Four Colour and Mesh —
track it the same way and are the four cells after them.

#### Line — group 1, 196px

| Control | Type | Values |
| --- | --- | --- |
| Line Style | `radio` ×7 | None, Solid, Dash, Double, Calligraphic, Brush Stroke, Edge Effect (g. 98) |
| Style variations | `drop` | dash patterns / double-line options / calligraphic nib, shown only for the relevant style (g. 99) |
| Current brush | `swatch` + `btn` | shows the brush in use; opens the Brushes panel (g. 98) |
| Width | `slide` | 0–200 pt, plus the literal `Hairline` (g. 100) |
| Start cap / End cap | `drop` ×2 | none + 12 arrowheads (g. 99) |
| Cap | `radio` ×3 | Butt, Round, Square |
| Join | `radio` ×3 | Mitre, Round, Bevel |
| Mitre limit | `spin` | 1–20 |
| Align stroke | `radio` ×3 | Centre, Inside, Outside |
| Pressure profile | `drop` | profiles from the Pressure panel |

#### Transparency — group 1, 196px

| Control | Type | Values |
| --- | --- | --- |
| Category | `radio` ×2 | Gradient, Bitmap (g. 110) |
| Gallery | `grid` | 44px thumbnails, category drop-down above |
| Level | `slide` | 0–100%, selected stop |
| Remove | `btn` | clears the transparency |

Dragging a thumbnail straight onto an object applies it without selecting
first (g. 111).

#### Brushes — group 2, 236px

| Control | Type | Values |
| --- | --- | --- |
| Category | `drop` | Document, Natural Media, Paint, Spray, Effects, Photo, Edge, My Brushes (g. 56) |
| Search | `text` | filters the gallery |
| Gallery | `grid` | 44px stroke-preview thumbnails |
| Add / Delete | `btn` ×2 | manage My Brushes |

The Document category lists the brushes actually used in the drawing (g. 57).

#### Styles — group 2, 236px

| Control | Type | Values |
| --- | --- | --- |
| Category | `drop` | 3D, Bevels, Blurs, Edges, Shadows, Instant Effects, Textures, My Styles (g. 126, 130) |
| Subcategory | `drop` | per category |
| Gallery | `grid` | 44px thumbnails on a neutral preview shape |
| Bevel & Emboss | `slide` | 0–100 (g. 128) |
| Feather Edge | `slide` | 0–100 px (g. 128) |
| Detach Style | `btn` | keeps the appearance, drops the style link |
| Panel menu | `btn` | Add Style from Selection, Style Manager… (g. 126) |

#### Gallery — group 2, 236px

| Control | Type | Values |
| --- | --- | --- |
| Folder | `drop` | Clipart, Home, Office, School, ShapeArt, Web, My Designs (g. 52) |
| Category | `drop` | per folder |
| Search | `text` | |
| Grid | `grid` | 64px thumbnails with names |
| Add / Delete / Rename | `btn` ×3 | My Designs only (g. 53) |

Drag a thumbnail onto the page to place it; drag an object onto My Designs to
store it, which prompts for a name (g. 53).

#### Stencils — group 2, 236px

| Control | Type | Values |
| --- | --- | --- |
| Category | `drop` | stencil categories (g. 136) |
| Grid | `grid` | 64px thumbnails |
| Add from Selection / Delete | `btn` ×2 | |

#### Layers — group 3

| Control | Type | Values |
| --- | --- | --- |
| Edit All Layers | `tgl` | lets selections cross layers (g. 25) |
| Layer list | `tree` | 20px rows: expander · visibility · lock · colour chip · name · object count |
| Object tree | `tree` | expanding a layer lists its objects and groups, each selectable (g. 86) |
| Add / Delete / Duplicate / Merge Down | `btn` ×4 | (g. 85) |
| Layer Properties… | `btn` | paper texture, visibility, lock (g. 86) |
| Panel menu | `btn` | Move Objects to Layer…, Select All on Layer, Reset Order |

Drag a layer row to reorder; the bottom row is drawn first (g. 85).

#### Pages — group 3, and the bottom dock

| Control | Type | Values |
| --- | --- | --- |
| View | `radio` ×2 | Pages, Master Pages |
| Thumbnail list | `grid` | 64px page thumbnails, numbered, drag to reorder (g. 21) |
| Add / Duplicate / Delete | `btn` ×3 | (g. 22) |
| Page Manager… | `btn` | bulk insert/delete (g. 22) |
| Assign Master | `drop` | per page |

#### Arrange — group 3

| Control | Type | Values |
| --- | --- | --- |
| Depth | `slide` | live Z-order within the layer; reorders as you drag (g. 83) |
| Order | `btn` ×4 | Bring to Front, Forward One, Back One, Send to Back (g. 83) |
| Join | `btn` ×5 | Add, Subtract, Intersect, Exclude, Divide (g. 77) |
| Combine / Split | `btn` ×2 | |
| Rotate | `split` | 30°, 45°, 60°, 90°, 180°, left/right; the button re-applies the chosen value (g. 74) |
| Flip | `btn` ×2 | horizontal, vertical |
| Convert to Curves | `btn` | (g. 48) |
| Create Contour… | `btn` | (g. 78) |

#### Align — group 3

| Control | Type | Values |
| --- | --- | --- |
| Align | `btn` ×6 | left, centre-h, right, top, centre-v, bottom (g. 81) |
| Distribute | `btn` ×2 | horizontal, vertical |
| Spaced | `tgl` + `spin` | fixed distance between objects (g. 82) |
| Include Page | `tgl` | distribute relative to the page edges rather than the endmost objects (g. 82) |
| Relative to | `drop` | Selection, Page, Margins, Last selected |

#### Transform — group 3

| Control | Type | Values |
| --- | --- | --- |
| X, Y | `spin` ×2 | position of the chosen anchor, length ±1e6 |
| Anchor | `anchor` | which bounding-box point X/Y refer to |
| W, H | `spin` ×2 | size, length > 0 |
| Lock aspect | `tgl` | |
| Rotation | `spin` | −180.0…180.0° |
| Shear X, Shear Y | `spin` ×2 | −89.0…89.0° |
| Scale line weights | `tgl` | |
| Scale effects | `tgl` | |
| Apply / Reset | `btn` ×2 | |

#### Pressure — group 3

| Control | Type | Values |
| --- | --- | --- |
| Profile | `drop` | preset profiles + My Profiles (g. 59) |
| Chart | `curve` | pressure along the stroke; drag points to edit |
| Tablet input | `tgl` | use the tablet's real pressure instead of the profile |
| Tilt | `tgl` | use tablet tilt |
| Min / Max width | `spin` ×2 | 0–100% of the nominal width |
| Save / Delete profile | `btn` ×2 | |

#### How-To — group 3

| Control | Type | Values |
| --- | --- | --- |
| Search | `text` | narrows Topics to the recipes matching every word typed |
| Topics | `tree` | one branch per group, one row per recipe; the first row is chosen so the panel is never showing nothing |
| Steps | `label` | the chosen recipe's title and its numbered steps |
| Do It / Open User Guide | `btn` ×2 | Do It runs the menu command the recipe is about; the second opens `Help ▸ User Guide` |

The recipes are a table in `app/src/HowTo.cpp`, not in this document: the steps
are sentences, and a sentence in a spec table is a sentence that goes stale
where nobody reads it. What this section fixes is the panel, which is why the
Values column above describes behaviour and not content. Each recipe carries
the **menu path** of the command it is about, and `Do It` triggers that item —
so a recipe is a thing you read *and* a thing you can run, which is what makes
it worth having over a page of the guide. A recipe about a *tool* rather than a
command carries no path and greys `Do It` out, saying so on hover.

#### Frames — bottom dock, Stopframe mode

| Control | Type | Values |
| --- | --- | --- |
| Frame strip | `strip` | 64px thumbnails with number and duration, drag to reorder (g. 145) |
| Insert / Clone / Delete | `btn` ×3 | (g. 144) |
| Duration | `spin` | 10–60000 ms, per frame |
| Onion Skinning | `split` | on/off; arrow: 1 frame, 2 frames, 3 frames, 5 frames back (g. 145) |
| Preview | `btn` | opens the preview window (g. 146) |
| Export | `btn` | animated GIF export (g. 153) |
| Properties… | `btn` | frame name, onion-skin count (g. 144) |

#### Storyboard — bottom dock, Keyframe mode

| Control | Type | Values |
| --- | --- | --- |
| Keyframe strip | `strip` | 64px thumbnails, number, editable duration label (g. 150) |
| Insert / Delete | `btn` ×2 | Insert opens a dialog: count, duration, location, blank (g. 149) |
| Total duration | `label` | shown on the last keyframe |
| Run Forward / Backward | `btn` ×2 | propagate objects through keyframes |
| Tween | `tgl` | per object |
| Key time | `spin` | 0–60000 ms into the selected keyframe's own segment |
| Key Object / Remove Key | `btn` ×2 | the selected object's own key at that time |
| Preview | `split` | browser / player |

#### Easing — bottom dock, Keyframe mode

| Control | Type | Values |
| --- | --- | --- |
| Attribute | `drop` | Position, Morph, Scale, Rotation, Skew, Colour, Transparency (g. 148) |
| Envelope | `curve` | drag points to shape the change |
| Preset | `drop` | Linear, Ease In, Ease Out, Ease Both, Bounce, Custom… |
| Save / Delete | `btn` ×2 | |

#### Actions — bottom dock, Keyframe mode

| Control | Type | Values |
| --- | --- | --- |
| Target | `drop` | selected object / keyframe (g. 148) |
| Event | `drop` | MouseOver, MouseOut, Click, Frame Enter |
| Action | `drop` | Go to URL, Go to Marker, Play, Stop |
| Parameter | `text` | URL or marker name |
| Add / Delete | `btn` ×2 | |

#### Slides — bottom dock, Presentation mode

| Control | Type | Values |
| --- | --- | --- |
| Slide strip | `strip` | 64px thumbnails in sequence (g. 171) |
| Edit Slide… | `btn` | hold, transition and layer handling (g. 172) |
| Transition | `drop` | Cut, Fade, Pan, Pan + Zoom |
| Hold | `spin` | 0–60000 ms |
| Reveal | `drop` | All at once, Progressive, Layer by layer |
| Delete | `btn` | `Del` also (g. 172) |

#### Images — inside the Photo Filters studio

| Control | Type | Values |
| --- | --- | --- |
| Image list | `strip` | every photo in the drawing (g. 118) |
| Show/hide | `tgl` | the strip is hidden by default |

---

## 11. Docking rules

### 11.1 States

A panel is in exactly one of four states:

| State | Behaviour |
| --- | --- |
| **Tabbed** | one of several tabs in a group; only the active tab's body renders |
| **Collapsed** | the group's body is hidden, tab strip stays; click a tab to expand |
| **Floating** | its own always-on-top window with a 22px title bar, `--elev-2`, resizable from any edge, minimum 180×140 |
| **Closed** | removed from the dock; re-added from View ▸ Studio |

### 11.2 Dragging

Dragging a panel's **tab** or a floating panel's **title bar** starts a dock
drag. While dragging:

- Drop zones highlight with a 2px `--accent` outline and a 20% accent wash.
- Valid targets: a group's tab strip (join as a tab, with an insertion caret);
  the top/bottom edge of a group (split into a new group); the dock's left edge
  (new column, only if the dock is ≥ 380px wide); the bottom dock's tab strip;
  anywhere else (float).
- `Ctrl` while dragging suppresses docking — always float.
- `Esc` cancels and returns the panel to where it started.

The drop indicator is drawn in the chrome, not as a ghost window, so the layout
change is obvious before the mouse is released.

### 11.3 Collapse

- Each group's tab strip ends in a chevron: `act-collapse` (`^`) while the group
  is open, `act-expand` (`v`) while it is shrunk, in the same place in both
  states. It shrinks the group to its 24px tab strip and opens it again. The
  strip is where it lives because collapsing hides the panel header, and a
  toggle inside the thing it hides is a one-way button (JAN-270).
- Clicking the active tab again is the same collapse, kept as a shortcut.
- The height a shrunk group gives up is shared among the groups still open, in
  proportion to their heights, and taken back from them when it reopens.
- Collapsing the whole dock (the 4px splitter's chevron, or `F4`) leaves a 26px
  **rail** of vertical tab icons on the right edge. Clicking a rail icon opens
  that panel as a temporary overlay panel over the canvas; clicking away closes
  it again. This keeps panels reachable at 1024px width without permanently
  losing 272px of canvas.

### 11.4 Resize

- The dock/canvas splitter is 4px with an 8px hit area, clamped to 220–480.
- Group splitters are 4px; dragging one resizes the two adjacent groups and
  never the others. Groups have a 24px minimum (tab strip only).
- Double-clicking a splitter resets both adjacent groups to their default
  heights.

### 11.5 Saved layouts

A **workspace** stores: dock width, group composition and order, each group's
height, which tab is active per group, collapsed state, bottom-dock height and
tabs, floating panel positions and sizes, and toolbar visibility.

- Built-in workspaces: **Default**, **Drawing**, **Animation**, **Presentation**.
  Built-ins are read-only; saving over one creates a copy.
- View ▸ Workspace ▸ Save Current… / Manage…
- Switching document mode (Drawing → Stopframe → Keyframe → Presentation)
  switches to that mode's workspace **only on first entry**; after that the
  per-mode layout the user left behind is restored.
- The layout in effect at exit is restored at launch, independently of
  Restore Last Session (g. 16), which is about documents, not layout.
- Layouts are stored per user, not per document, so opening someone else's
  drawing never rearranges your workspace.

---

## 12. Canvas area

### 12.1 Rulers

20px, origin at the page's top-left by default. Numerals in `--type-micro`,
`--text-faint`. Tick density adapts to zoom: major every 10 units with a
numeral, minor every 5, fine every 1 above 200% zoom.

- Drag from a ruler to create a guide (g. 19).
- Right-click a ruler: the unit list (g. 18), Guides Manager…, Clear Guides,
  Grid Spacing… (§12.3), Set Origin Here, Reset Origin, Hide Rulers.
- Drag the corner box to move the origin; double-click it to reset.
- A marker on each ruler tracks the pointer position.
- Ruler units and page units diverge when a drawing scale is set (g. 20); the
  ruler always shows ruler units.

**A guide is created by dragging from a ruler**, and that is the only gesture
in the window that starts on one widget and finishes on another: the press
lands on the `Ruler`, the position that matters is over the `CanvasView`, and
the guide goes into the *document*, where FORMATS §24.1 makes it an undoable
edit like any other. The top ruler makes a **horizontal** guide, which is the
part worth saying out loud: you drag *down* off it, so the number that matters
is a y, and it is not along that ruler's length at all. The ruler therefore
reports the pointer in **global** coordinates and the window maps it onto the
canvas — a ruler that converted for itself would have to know what it is next
to, and the position is in neither widget's own space anyway.

A guide being dragged is drawn as a **preview** and is not in the document
until it is let go. That is what makes one gesture one undo entry whose text
says what the gesture actually did: a live edit followed by a delete would be
two entries, or one labelled `Move Guide` that deleted something. It is also
why a drag that goes back onto the ruler and is released there leaves no guide
and nothing to undo — that is somebody changing their mind, not an edit.

Once it exists, a guide is grabbed on the canvas within four pixels of its
line — narrow on purpose, since a guide that could be picked up from anywhere
would make selecting what is behind it impossible — dragged to move it, and
dragged off the page, past either ruler, to delete it. One undo entry either
way. `Guides Manager…` is the numeric way in: the page's guides in ruler units,
with Add, the position editable in place, and Delete, applied through
`Editor::setGuides` as a single entry, because a dialog that applied row by row
is a dialog whose Cancel is the only way back.

**`View ▸ Clear Guides`** empties the page in one action, which the Guides
Manager cannot: deleting the page's guides there is one row at a time. It is
`Editor::clearGuides` and therefore **one** undo entry, `Clear Guides` — a loop
over `removeGuide` would leave one entry per guide, so taking back the one
thing that was asked for would be one press per guide. It is **greyed on a page
with no guides**, so it cannot commit an entry that undoes nothing, and the
engine refuses the same case a second time, because a greyed item is a
convenience and not a guarantee. It does **not** ask first: it is one `Ctrl+Z`
away, and nothing else undoable in this window asks either. It sits on `View`
beside the `Guides` tick for the same reason `Grid Spacing…` sits beside
`Grid`'s, and on either ruler's context menu beside `Guides Manager…` — the
*same* `QAction` in both places, like the unit list and `Grid Spacing…`, so one
copy cannot stay live while the other greys out.

**`Set Origin Here` / `Reset Origin` and the corner box move the rulers, not
the drawing.** The origin is *view* state and is owned by the window, not by
the document — for the same reason the text caret is (FORMATS §18.3): it changes what a
number says and moves nothing, so putting it in the undo snapshot would make
sliding the origin undoable, and putting it in the `.jai` would mean a drawing
arrived measured from somewhere the person who opened it did not choose. What
follows the origin is the ruler numerals and the cursor readout that tracks
them, which are one thing; an object's own X/Y stay page-relative, because
that is what a stored coordinate is.

### 12.2 Page and pasteboard

The page is `--page` with a 2px `--page-shadow` offset, margins drawn in
`--margin-line`. The pasteboard extends 50% of the page size in every direction
and objects may be parked on it. Multi-page documents show one page at a time;
folded documents show the spread (g. 22).

**The pasteboard has an edge**, which is what makes it a pasteboard rather than
a background colour: `--pasteboard` is painted over that 50% band and
`--surface-sunken` beyond it, so the canvas shows where you can park something
and where there is nothing. `View ▸ Pasteboard` turns the band off and leaves
the page on the sunken tone — the same item X8 has, under the same name, and
the thing it toggles is the pasteboard and not the objects on it.

### 12.3 Grid, guides, snapping

| Thing | Colour | Toggle |
| --- | --- | --- |
| Grid | `--grid`, every 5th `--grid-major` | View ▸ Grid |
| Guides | `--guide` | View ▸ Guides (g. 19) |
| Dynamic guides | `--guide-dynamic`, drawn only during a drag | View ▸ Dynamic Guides |

Snapping targets are grid, guides, object edges/centres, page edges and margins,
each independently toggled. Snap radius is 6px in **screen** space, so it does
not change with zoom. Holding `Alt` suspends snapping during a drag.

`Alt` is read at the moment the snap is asked for — per move event — and not at
the moment the drag began, so it suspends and resumes *within* one drag. That
is the only reading that is any use: you reach for it because the thing you are
dragging has caught on something, and that is after you started dragging. It
takes the dashed lines with it, because a dynamic guide drawn while nothing is
snapping is a line claiming a catch that did not happen.

**`View ▸ Grid Spacing…`** is what the table's "every 5th" is set from. Two
fields, in the document's own unit: **Spacing** between the major lines and
**Divisions** each of those is cut into, defaulting to 5mm and 5. The second is
the one that matters most and is the easiest to miss, because the snap step is
`spacing / divisions` — so a drawing can be laid out on 5mm squares and still
snap every millimetre — and the dialog's own sentence says the step rather than
leaving it to be worked out. The same item is on either ruler's context menu,
beside Guides Manager… (§12.1): they are the same kind of thing, and a reader
looking for one will look where the other is.

The grid is **document** state and not a preference, so it is not under
Tools ▸ Options… — a drawing you send someone has to arrive measured the way you
drew it. The two fields are therefore **one undo entry**, `Grid Spacing`, where
View ▸ Grid's tick is not: whether the grid is *shown* is an aid, and what it is
measured in is the step the next drag will move by.

### 12.4 On-canvas furniture

| Thing | Appearance |
| --- | --- |
| Selection box | 1px `--selection` |
| Resize handles | 7px squares, `--handle-fill` with a 1px `--handle-stroke` |
| Rotation handle | 9px circle above the top-centre handle |
| Centre of rotation | 9px crosshair, draggable anywhere, even off the object (g. 74) |
| Nodes | 5px squares coloured by type (tokens §3.8); control handles are 5px circles on 1px lines |
| Smart Shape handles | 7px `--accent` diamonds on the shape edge, distinct from selection handles (g. 38) |
| Fill path | 1px `--fill-path` line with 7px circular stop handles (g. 104) |
| Shadow nodes | the six controls at g. 132, as 7px circles |
| Dimension nodes | blue extension-line end nodes plus a label node (g. 52) |
| Text overflow | a red ⊞ badge at the frame's bottom-right — or, for shape text, at its container outline's |
| Replicate boundary | dashed `--accent` box with corner handles (g. 71) |
| Presentation slide | shaded rectangle, number badge, and a drag-out link icon (g. 170) |

### 12.5 Status bar

24px, left to right:

Its controls are shorter than a toolbar's — `ctl-h-sm` and a 20px button, not
`btn` — because 24px will not seat a 26px control. It is the one region not
generated from the spec for that reason.

| Section | Contents |
| --- | --- |
| Tool | the active tool's name, so the hint bar below is never the only thing saying which it is |
| Cursor | `⌖ 142.0, 88.5 mm` — live position in ruler units, `--type-numeric` |
| Selection | the selection: its name and size, `3 selected`, or how many objects are on an empty page |
| Layer | the active layer's name |
| Pages | First · Previous · `1 / 4` (editable) · Next · Last · Add Page (g. 21), then what the field cannot say: the mode, `Master pages`, and the group depth when you are inside one |
| View toggles | Grid · Guides · Snap — three `tgl`, icon only |
| Zoom | Zoom Out · slider · Zoom In · `100%` `combo` · Fit Page (g. 22) |

Grid and Guides are the View items under another skin, kept in step both ways.
**Snap** is the master snapping flag, which has no View item of its own —
View ▸ Dynamic Guides is whether the line a snap caught is *drawn*, not whether
snapping happens.

The page field takes `3` and `3 / 12` alike, clamps a number past the end, and
puts the current page back for anything it cannot read. First/Previous and
Next/Last grey out at the ends.

The zoom slider is logarithmic over the viewport's 2%–5000%, so equal travel is
an equal ratio and the thumb sits as far from 100% at 50% as it does at 200%.

In Stopframe mode the Pages section navigates frames rather than pages — the
same controls over the same list, because a frame *is* a page (FORMATS §21.1) —
and the label beside the field says which it is, with the frame's duration
(g. 144).

### 12.6 Hint bar

22px, full width, `--text-muted`, 11px, 8px left padding, single line, ellipsised.

**Solo** (`tgl`, `act-visible`) sits at the left-hand end, before the text. With
something selected it shows that object alone on an otherwise empty canvas —
master page included — and you carry on drawing on it; clicking it again brings
the drawing back with everything drawn in the meantime in it. On an empty
selection it refuses and says so in the hint beside it, because a canvas solo'd
down to nothing is a blank page you cannot get out of by looking at it.

It is here rather than beside §12.5's Grid/Guides/Snap for two reasons. It is
where the reference application puts it (*Painting*, `lIV0SQs_mWg`: "click the
eye icon on the hint bar"), and the hint beside it is the only thing on screen
that can say which mode the canvas is in — a canvas showing one stroke looks
exactly like a canvas with one stroke on it.

Solo is **view state, not an edit**: nothing in the document changes, nothing is
undoable, nothing travels in the file, and an export or a print taken while it
is on contains the whole drawing. Hiding the hint bar from the View menu drops
solo on the way out, so the one control that can bring the drawing back is never
hidden with the drawing still gone.

Priority of what it shows:

1. Text for the control under the pointer (from `index.json`'s `hint`).
2. Otherwise, the active tool's current-step hint, which changes **during** an
   operation: Pen shows "Click to place a node. Drag to curve the segment."
   before the first click and "Click the first node to close the shape." once a
   path is open.
3. Otherwise, a one-line description of the selection: `Rounded square —
   64.0 × 32.0 mm, layer "Background"`.
4. Otherwise, empty.

The right-hand 200px is a status slot for transient messages (autosave,
background export) which clear after 4 seconds, right-aligned and dimmer than
the hint. A receipt for something that already happened goes here rather than
in the hint, because a hint reading `Autosaved 10:32` is wrong the moment the
pointer moves. A message that *failed* is the exception: it stays in the hint,
where nothing clears it after four seconds.

---

## 13. Modal studios

Four full-window modal environments, each with the same frame: a 30px title
bar, a left tool column, a central workspace, a right control stack, and an
OK/Cancel footer.

| Studio | Entry | Key controls |
| --- | --- | --- |
| **Cutout** | picture context toolbar (g. 115) | Output Type `drop` (alpha-edged / vector-cropped) · Keep Brush · Discard Brush · Brush Size `slide` · Grow Tolerance `slide` · Feather `slide` · Erase · Restore · Preview · Reset · Undo (g. 117) |
| **Photo Filters** | picture context toolbar (g. 118) | filter tabs (Favourites / Adjustments / Effects) · filter thumbnails · Trial Zone · Commit · the filter stack with per-filter enable/reset/delete · retouch tools: red-eye, spot repair, clone (g. 121) · the retouch group's shared Brush Size `slide`, Opacity `slide`, Undo Dab and Clear Retouch · Images strip (g. 118) |
| **AutoTrace** | picture context toolbar (g. 123) | profile (B/W, Logo, Photo) · per-profile sliders · colour palette (Logo) · preview (Photo) · Trace · Adjust ▸ Merge/Fill/Node · Accept |
| **Print/PDF Preview** | File menu (g. 156) | Printer toolbar (printer `drop`, Print, Publish PDF) · Margins toolbar · Imposition toolbar with Imposition Mode `drop` · page marks toggles · page navigation · Close Preview |

Modal studios do not use the context toolbar; they own the whole window.

### 13.1 The Print and Publish PDF dialogs

Not studios — ordinary modal dialogs, specified here because they are the other
two ways out of Print/PDF Preview and they share its settings (g. 157: "settings
are carried over from Preview mode"). Each is a form on the left and a navigable
live preview of the laid-out sheet on the right.

| Dialog | Controls, in order |
| --- | --- |
| **Print** (g. 159) | Printer `drop` (installed printers, then **Print to File (PDF)**) · Copies `spin` · Collate `chk` · Range `drop` (Entire Drawing / Current Page / Pages / Current Selection / Overlay Area) with a page-list field · Include `drop` (All / Odd / Even Sheets) · Reverse order `chk` · Scale `spin` % with Scale / Shrink to Fit / Scale to Fit `drop` · Auto Rotate `chk` · **More Options**: Layout `drop` (None / N-up / Booklet / Quarter fold) · N-up rows × columns `spin` ×2 · Page marks `chk` · Separations `chk` · Tile across sheets `chk` with Overlap `spin` mm · footer: More Options, Cancel, Print |
| **Publish PDF** (g. 161) | Profile `drop` (Screen-ready / Professional / PDF/X-1a / PDF/X-1 / PDF/X-3) · Compatibility, read-only, set by the profile · the profile's own note, which says what it does **and what it does not promise** · then Range, Include, Scale and More Options exactly as Print has them · footer: More Options, Cancel, OK |

Range ▸ Current Selection is offered only once something is selected (g. 160).
Range ▸ **Overlay Area** is §4 item 18's Print Overlay: the current page
cropped to the rectangle that overlay is aimed at, and one page rather than
all of them, because the same rectangle on page four is not the thing anybody
aimed at. With no overlay placed it prints the whole page and says so in the
job's warnings. The page-list field takes g. 160's "1,3,5" or "2-5" or any
combination. The preview shows what the profile will actually do, marks and
flattening included, rather than what the form says on its own.

---

## 14. Document modes

| Mode | Differences |
| --- | --- |
| **Drawing** | the baseline described above |
| **Stopframe** | bottom dock opens with Frames; status bar shows frame navigation; Insert menu gains Frame; export defaults to animated GIF (g. 143) |
| **Keyframe** | bottom dock opens with Storyboard · Easing · Actions; objects gain keyframe state; Insert menu gains Keyframe (g. 147) |
| **Presentation** | bottom dock opens with Slides; the Presentation Camera tool is pre-selected; page setup is driven by the slide ratio (g. 168) |

Mode is a document property, set at creation by **File ▸ New ▸** or switched on
the open document by **File ▸ Mode ▸** (g. 143) — a checkable radio group of the
four, showing which one the document is in. Switching modes never discards
objects: the pages, the layers and the artwork are the same document seen a
different way, which is why the frames of a Stopframe animation and the
keyframes of a Keyframe one are Pages (FORMATS §21.1).

---

## 15. High-DPI and scaling

Covered by `docs/DESIGN-TOKENS.md` §2. The shell-specific consequences:

- Every region metric in §2.2 goes through `scalePx()`, which multiplies by the
  scale factor and rounds to the nearest even integer. Nothing hard-codes a
  pixel value.
- Icons are SVG and re-render at the target size; they are never bitmap-scaled.
- The canvas renders at `devicePixelRatio` independently of chrome scale, so
  chrome at 150% over a 2× canvas is fine.
- Chrome scale changes (moving the window to a different-DPI monitor) relayout
  immediately; they never require a restart.
- **The minimum window size does not scale.** `--win-min-w` and `--win-min-h`
  stay 1024 × 700 at every interface scale, and they are the only two metrics
  excluded by name in `Tokens::px`. This asked for the opposite until JAN-480
  — "1024×700 at 100% is 1280×875 at 125%" — and that was wrong in a way the
  spec could not see, because it is the only metric here measured against the
  *screen* rather than against the window: at 150% it makes the minimum
  1536 × 1050, and Jan's display is 1440 wide. A window with a minimum size
  larger than the display cannot be moved, resized or put away. Raising the
  interface scale must never be able to cost somebody the window.

---

## 16. Decisions

The four questions this document parked are answered in §§16.1–16.4. Three of
them were answerable once the rows were actually laid out and measured rather
than estimated; `mockups/context-toolbars.html` renders all 32 and
`spec/context-toolbar-widths.json` records what they measure. Decisions taken
since — where a feature named in Serif's own material was answered in part, and
what the remainder is — follow from §16.5.

### 16.1 One row, with a B2 zone — not a second row

Measured at 100% scale, with the real control metrics and labels:

| | |
| --- | --- |
| Median row | 793px |
| Narrowest (Zoom) | 271px |
| Widest (Frame Text, which inherits all of Artistic Text) | 1824px |
| Rows that need the chevron at 1024px (974px available) | 8 of 32 |
| Rows that need it at 1280px (1230px available) | 2 of 32 |

So the chevron handles 30 of 32 tools on its own. Two do not: **Dimension**
(zones A+B measured 1327px) and **Frame Text** (1359px) could not show even
their non-collapsing controls at 1024px. That is a zoning mistake, not a case
for a second row.

**Decided.** The context toolbar stays one fixed 32px row. A toolbar that
changes height moves the rulers and the canvas origin under the user's cursor,
which is worse than a popup. Instead:

1. Zone **B2** is added (§6.2) for secondary parameters, collapsing just before
   Zone C.
2. Dimension moves its label-and-extension styling cluster to B2 (§7.25 #5–10);
   Artistic Text moves its paragraph cluster (§7.28 #9–12); Frame Text moves
   gutter, inset and wrap (§7.29 #20, 21, 23). All 32 rows now satisfy the
   A + B rule, the worst case being Shadow at 949 of 974px.
3. The overflow popup is a two-column grid with zone headings, because at
   1024px the Dimension popup holds 700px of controls.
4. `tools/build-context-toolbars.mjs` fails the build if any tool breaks the
   A + B rule, so a control added to the wrong zone is caught at build time.

No two-row preference. If Phase 1 finds a real tool that cannot be zoned into
974px, that is the moment to revisit — with a measurement, not an opinion.

### 16.2 Rail panels overlay the canvas, and can be pinned

**Decided: overlay**, as §11.3 already specified, with the behaviour completed
so it is implementable:

- The overlay panel is the dock's own width (272px by default), `--elev-2`,
  anchored to the rail icon's row, clamped to the canvas height.
- It closes on: clicking the canvas, pressing `Esc`, or activating another rail
  icon. It does **not** close on a click inside itself, including a colour
  popup that overflows its bounds.
- A pin button in its header promotes it back to a docked tab and expands the
  dock. That is the escape hatch for anyone who wanted push behaviour.
- The canvas never reflows for it. Scroll position, zoom and the ruler origin
  are unchanged when it opens and closes — the whole reason for choosing
  overlay.

### 16.3 Smart Shape parameters are declared by the shape

**Decided.** §7.11's three parameter slots are a rendering contract, not a
guess. Each shape declares its adjustable parameters, and the context toolbar
renders whatever it declares:

```jsonc
{ "name": "cornerRadius", "label": "Corner radius", "control": "slide",
  "min": 0, "max": 100, "step": 1, "unit": "%", "default": 20,
  "handle": 1 }        // which on-canvas slider handle this parameter drives
```

Rules: at most three parameters reach the toolbar, in declaration order;
unused slots are hidden, not greyed (the §6.3 exception); `handle` ties the
numeric field to the on-canvas handle so dragging either updates both; and a
shape with no parameters simply shows none. The 14 shapes' own tables belong
with the shape definitions, which Phase 4 owns, not here.

### 16.4 Pressure: the panel owns profiles, the toolbar selects them

**Decided**, and it needs no new UI. The Pressure panel (§10.3) is the profile
*library* — it edits and saves curves, and its Tablet input and Tilt toggles
are genuinely global because they describe the hardware. The per-tool override
already exists: Pencil, Brush and the Line panel each carry a Pressure Profile
`drop`, which is per-tool and persists per tool (§6.4). Selecting a profile in
a tool never changes the panel's global toggles, and editing a curve in the
panel updates every tool pointing at that profile.

What stays open: whether a tool should be able to hold an *unsaved* curve of
its own. The answer is no until someone asks for it; one more place to lose an
edit is not a feature.

**"From the Pressure panel" means from the library the panel edits**, not from
the panel widget. The built-in library is a table in
`app/src/doc/Pressure.cpp` and My Profiles is `Document::profiles`
(FORMATS §35.1), and all three drop-downs list the merge of the two — so a
curve saved in the panel is pickable from the Pencil, the Brush and the Line
panel. The Line panel's row refills in `Panels::sync()`, so it picks a new one
up immediately; the Pencil's and the Brush's read the document when the
context row is built, which is the same moment and the same mechanism by which
the Brush row reads My Brushes (`Brushes::forCategory` in `syncBrushRow`).
Neither has to be *told* that a profile was saved, which is the point. The
panel's own Profile drop does *both* things picking a profile there can mean:
the chart starts editing it, and the selection is drawn with it. Its two
global toggles, Tablet input and
Tilt, describe the hardware and belong to it alone — they write the
application's own Tablet preferences rather than the document, which is where
the Options dialog keeps them, so there is one setting and not two.

The Pencil's #2 and the Brush's #6 are **one wiring and one value**, exactly as
their Smoothness sliders are (§7.16 #7): both say what the next stroke will
look like, and two that meant the same thing would be two to keep in step. The
Line panel's copy is a different question — the *selection's* profile — so it
is a separate control that follows the selection.

### 16.5 The pressure calibration is on the Tablet page; the Studio is not in

Serif shipped a **Pressure Studio** and put it in two overview reels as a
headline feature — *"an all new pressure Studio"* — and *Discover DrawPlus*
tells you to "click its icon on the toolbar". JAN-802 asked what of it we have.

Two halves, and they got different answers.

**The calibration is in, on the Tablet page of the Preferences dialog.** This is
the half that was genuinely missing: nothing in the build could be told what
range a stylus actually reports, so a pen whose hardest press reads 0.70 drew a
middling line and the only knob within reach was the response curve, which
cannot fix it — bending a curve that never reaches 1 still never reaches 1. The
page now carries **Lightest the pen reports** and **Heaviest the pen reports**
as whole percentages, a **test pad** you press on that says what it heard, and
**Use this range** / **Start again**. The two numbers are the setting and the
pad only fills them in, which is what keeps the page operable with no stylus
plugged in at all. `Prefs::calibrate` applies them at the single point a raw
device reading enters the build (`CanvasView::tabletEvent`), so everything
downstream talks about calibrated pressure and the identity default leaves every
drawing made before this untouched.

**The separate studio window is not in, and that is a decision rather than a
shortfall of time.** §13 has four modal studios and each owns the whole window
because it is an *environment* — a workspace, a tool column, a control stack. A
fifth would hold no controls of its own: the curve editor is §10.3's Pressure
panel, the global hardware toggles are that panel's, and the calibration is the
Tablet page's. That is a third home for settings that already have two, and
FORMATS §35.1's reason for keeping the library in one place applies with more
force to its UI than to its data. What a toolbar icon for it would buy is a
shorter route to the panel, and §4 has no room for an item that opens a panel
View ▸ Studio already opens.

What is therefore **owed and not pretended**: there is no single door labelled
"Pressure Studio", and someone following the Serif tutorial will not find one.

### 16.6 The How-To tab is ours, written from this application's own tools

Serif ends nearly every DrawPlus tutorial by pointing at a tab we did not have.
JAN-622's transcript-grain audit read what Serif's own narration *says* rather
than what its video titles say — 372 auto-captioned videos off
`youtube.com/@SerifSoftware`, 215,228 words, of which **94 map to this
application** — and counted **22 of those 94** closing on some form of *"for
more information see the how-to tab"*. The audit calls it its strongest
finding and "the only one the narration hammers", and the whole of the window
it names was missing.
`just a... PAGEdesigner` shipped the same panel off 5 mentions in 76 PagePlus
videos. The corpus itself is not in this tree; the measurement is the `audit`
document on JAN-622, and this panel is JAN-927.

**What was here instead was documentation, which is a different thing.**
`Help ▸ User Guide` and `Help ▸ Quick Start Guide` open a `QTextBrowser` in a
window of their own (§3). That is a manual: a thing you go and read, in front
of the drawing you then cannot see. The 22 mentions are about something that
sits *beside* the drawing while you work, is searchable by what you are trying
to do rather than by what the feature is called, and is short enough to follow
without losing your place. So the answer is a panel and not a longer guide.

**Decided: a Studio panel, with recipes of our own.** Each recipe is one job
somebody came to this application to do — trace a photograph, make a stopframe
animation, put a stencil on the page — in the fewest steps that do it, written
against *these* tools. None of it is Serif's help text: `docs/CLEAN-ROOM.md`
forbids shipping their UI strings, and this is a panel whose entire content
would otherwise be exactly that. The clean-room cost is real and is paid in
full — the recipes were written from the tools, not from the tutorials — and
what the corpus supplied is the evidence that the tab is wanted, not a word of
its contents.

**What is owed and not pretended**: the recipes cover what this build actually
has. A command that is still specified-and-not-implemented gets no recipe at
all, rather than a recipe whose `Do It` lands in the hint bar; and a recipe
about a *tool* — there is no menu item for the Presentation Camera — greys
`Do It` out and says why on hover. No recipe carries a picture or a video of
its own: the corpus is evidence, not an asset we may ship.

---

## 17. Generated artifacts

The prose above is the source of truth. Three things are generated from it, and
all three fail loudly rather than drifting:

| Artifact | Built by | What it is for |
| --- | --- | --- |
| `spec/ui-spec.json` | `tools/build-ui-spec.mjs` | the whole spec as data — regions, toolbars, all 32 context toolbars control by control, overlays, panels. Phase 1 reads this, not the markdown. |
| `spec/context-toolbar-widths.json` | `tools/build-context-toolbars.mjs` | the laid-out width of every row, by zone, at 100% scale. Backs §16.1. |
| `mockups/context-toolbars.html` | `tools/build-context-toolbars.mjs` | every row rendered at real metrics, with its overflow behaviour shown. Review this when changing a tool's controls. |

The build also lints: control types must be in the §1.1 vocabulary, zones must
be A/B/B2/C/D, control numbering must be contiguous, every §7 tool must have a
Drawing-toolbar home and vice versa, every `FEATURE-PARITY.md` §B tool must have
a slot, shortcut keys must be unique, the stated column height must equal the
sum of its parts, the panel set must agree between §10.1 and §10.3, every icon
named here must exist in `assets/icons/`, and every tool must satisfy the
A + B rule.

```sh
node tools/build-icons.mjs && node tools/lint-icons.mjs   # 205 icons
node tools/build-ui-spec.mjs                              # spec -> JSON, lint
node tools/build-context-toolbars.mjs                     # JSON -> mockup, measure
node tools/icon-sheet.mjs                                 # contact sheet
```
