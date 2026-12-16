# What the Python build does and this one does not

`./install.sh --replace-draw` takes the plain applications-menu name —
`just a... GRAPHICartist` — over from the Python build in
`just-a-collection-of-apps/apps/draw/` and hides that build's entry. From that
moment the app Jan opens from his menu is this one, and anything the Python
build could do that this one cannot is a thing that **disappeared from his
machine without him choosing it**. That is the only thing this document is for.

It is not a parity checklist. `docs/FEATURE-PARITY.md` answers "how much of
DrawPlus X8 is built", counting forwards from the X8 user guide; this answers
"what did the swap cost", counting backwards from the Python build's own menu
tree. The two are different questions and the second one has no entry in the
first: a feature the Python build grew that X8 never had (the Buy Me a Coffee
item, the hand-off to PAINTcanvas) is not a parity line, and would be lost with
nothing red anywhere.

It is also what the site's feature page reads. `NATIVE_FEATURES["draw"]
["not_carried"]` in `just-a-collection-of-apps/tools/site_features.py` is
sourced from this file, under a comment block that says in as many words that
an entry written without one is a list of what somebody remembered.

## Method, so it can be re-run rather than re-remembered

```sh
# every menu item in the Python build, from the menubar construction onwards
sed -n "/m\.addMenu('&File')/,/buy_coffee/p" apps/draw/draw.py
# each one, literally, against this tree
git grep -iF '<label>' -- app/src spec data assets
```

The menubar block is `apps/draw/draw.py:9700-9808`: seven menus (File, Edit,
Text, Picture, Arrange, View, Help) and six submenus (Node, Combine, Distort,
Align, Distribute, Measurement Units), plus the shared `theme_menu()`
Appearance submenu. Before matching, strip the accelerator `&`, the ellipsis,
and any parenthesised gloss.

**Counting rule, because the total depends on it.** The block builds **86 leaf
menu actions**. Four labels appear on two menus each — `Edit Text…` and `Edit
Frame Text…` on both Edit and Text, `Insert Picture…` and `Edit in
PAINTcanvas…` on both File and Picture — so there are **82 distinct labels**.
That is the denominator. Six of the 82 are not draw's own (the three
Measurement Units and the three Appearance modes come from shared
`collectionofapps` helpers) but they are counted anyway, because they are still
items on Jan's menu.

Of the 82: **50 matched literally, 32 did not.** Five of the 32 are artefacts
of the match rather than gaps:

- `Buy Me a Coffee ☕` — present here (`MainWindow.cpp:1140`,
  `spec/ui-spec.json:1357`), and missed only because `draw.py` writes **two**
  spaces before the `☕` and this build writes one.
- `Envelope: Arch`, `Envelope: Bulge`, `Envelope: Pinch`, `Envelope: Wave` —
  the four preset rows that fold into the single `Add Envelope` row below,
  where their counterparts are listed.

That leaves **27 items to account for**: 23 are vocabulary, and 4 were real —
all four of which have since been carried across, leaving **none**.

This build is written against X8's menu tree and the Python build against its
own shorthand, so the same behaviour has two names. Each of the 23 is
discounted by hand below with the thing it is in this build — a count on its
own would be the measurement equivalent of remembering.

Two things about the grep that bit on the re-run and will bite again:

- **`assets` belongs in the grep targets.** Three of the 23 — `Sharp corner`,
  `Smooth corner`, `Symmetric corner` — are icon labels in
  `assets/icons/index.json:479-491`, not strings in `app/src`. A sweep over
  `app/src spec data` alone reports them absent.
- **A hit in `spec/` alone is not a built feature.** `spec/ui-spec.json` is the
  X8 specification this build is written *against*, so a specified-but-unbuilt
  control answers the grep and hides a gap. Every one of the 23 below was
  re-checked for an implementation in `app/src` or `assets`, and all 23 have
  one; no row here rests on a spec line.

Last run **2026-12-13 against `origin/main` (`2e484d0`)**. On 2026-12-02 the
same sweep read 34 of 78; the difference is P5–P9 landing, not the method
changing.

## The four that were real, and are not any more

All four have been carried across since this audit was taken, and they are
moved rather than deleted: a row that vanishes is a row nobody can check
against what it used to say.

| Python `draw.py` | carried by | what landed |
| --- | --- | --- |
| `View ▸ Grid Spacing…` | **JAN-605**, commit `9608d29` | `View ▸ Grid Spacing…`, and the same item on either ruler's context menu beside `Guides Manager…`. Spacing and divisions in the document's own unit, applied through `Editor::setGrid` as **one** undo entry, `Grid Spacing`. That setter had exactly two callers in the tree and both were tests, which is what this row reported; it has a menu item now, and `setGridVisible` beside it is still an aid and still makes no entry (UI-SPEC §12.3, FORMATS §24.1). The grid is still **document** state and not a preference — `Tools ▸ Options…` gained no grid row, for `Prefs.h:16-24`'s reason, "because a drawing you send someone has to arrive measured the way you drew it". Held up by `ShellTest::gridSpacingChangesTheGridTheSnapStepFollowsItAndItSurvivesASave`, which drives the running window: Cancel changes nothing, OK repaints the canvas on the new spacing, **a node dragged with Snap to Grid on lands on the new division** — the half of this that a dialog alone would not have delivered — and the value comes back off a `.jai`. |
| `Arrange/Text ▸ Detach Text from Path` | **JAN-606** | `Format ▸ Detach Text from Path`, and the same command as the last item on §7.28 #15's own arrow, so the fit and the way back out are found in the same two places. This row reported a **one-way door**: `Fit Text to Path` was the only write of `TextBody::OnPath` that was a change of mind rather than node creation, nothing wrote `flow` back, and the only way off a curve was an undo that goes with the session. `Editor::detachTextFromPath` is the inverse — one undo entry, enabled only on unlocked text whose flow is `OnPath` and greyed with a reason otherwise. It puts the text back to the kind it had before the curve (`TextBody::pathFrom`, in the `.jai`, so a frame comes back a frame with the box the fit kept for it), leaves the glyphs **where they are laid out** rather than where they sat before the fit, clears the fields that only mean something on a path — a `pathStart` left behind is what starts the *next* fit in the wrong place — and leaves the curve on the node, as the Python build leaves its path behind. Held up by `EngineTest::detachingTextFromAPathIsTheInverseOfFittingIt`, two more engine cases for the `.jai` round trip and for a frame, and `ShellTest::textComesBackOffItsPathAndStaysOff`, which drives the running window and reopens the saved file. Two older faults fell out of asking for the round trip: a text node's `commands` were written on its *flow* rather than on whether it had any, and the fit mapped `c1`/`c2` on `'M'` and `'L'` commands into fields the file does not carry — so **no drawing anybody had fitted text in reopened byte for byte**. (`Format ▸ Graphic Style ▸ Detach Style` is a different Detach and not this one.) |
| `View ▸ Clear Guides` | **JAN-607** | `View ▸ Clear Guides`, beside `View ▸ Guides`' tick, and the same item on either ruler's context menu beside `Guides Manager…` — the *same* `QAction` in both places, like `Grid Spacing…`, so one copy cannot stay live while the other greys out. This row reported that guides and the managing of them were here in full and that **emptying a page was one row of the Guides Manager at a time**; `Editor::clearGuides` is the one action that does the lot. The substance of it is the **entry count** and not the clearing: a loop over `Editor::removeGuide` empties the page just as well and leaves one entry per guide behind, so Ctrl+Z after it would be one press per guide instead of the one press that takes back the one thing that was asked for. It is **greyed on a page with no guides** so it cannot commit an entry that undoes nothing, and the engine refuses that case independently, because greying is a convenience and the guarantee has to sit below it. No confirmation: it is one Ctrl+Z away and nothing else undoable in this window asks first, so the hint bar is where the way back is named. Held up by `ShellTest::clearGuidesEmptiesThePageInOneEntryAndGreysWithNoneToClear`, which drives the running window — three guides, one trigger, **`undoStack()->count()` up by exactly one**, one undo brings all three back, and the cleared page comes back cleared off a `.jai` — and by the `clearGuides` row of `EngineTest::everyOperationIsEitherUndoableOrSaysWhyNot` (UI-SPEC §12.1, FORMATS §24.1). |
| `File ▸ Edit in PAINTcanvas…`, and the same item on `Picture` | **JAN-712** (carrying JAN-608) | `File ▸ Edit in PAINTcanvas…`, last before `Exit` behind its own separator, and the same command on `Tools ▸` after `AutoTrace ▸` — which is where that menu's picture commands are here, the Python build keeping its copy last on `Picture`. Both go through `MainWindow::editInPaintCanvas`. The row said this was "the one item of the seventy-six that is a capability rather than a rename" and the deferral said the hand-off design was undecided; **reading `draw.py` is what settled it, by finding there was no round trip to design.** Its own docstring: "a vector drawing can't re-absorb an edited bitmap". So the whole feature is resolve `paint`, rasterise the page into the shared `~/Pictures/just a...`, start it detached, say so — **no courier file, no watch on the PNG, no write-back, no embedded-vs-linked branch and no undo entry**, because nothing re-enters the document. PAGEdesigner's `Edit in PAINTcanvas` is the round trip and this deliberately is not it; the two are not one feature under one name. Not installed is one named message saying which launcher installs it, said **before** anything is written, and an export that fails warns and does not launch. `paint` resolves the way `DrawPlus::converter()` resolves `drawcreator` (`app/src/PaintCanvas.*`), the launch goes through `MainWindow::appLauncher` for `urlOpener`'s reason, and `exportPng` — which until now had no caller outside a test — is what rasterises. Held up by `ShellTest::editInPaintcanvasHandsThePageOverFromEitherMenuAndSaysWhenThereIsNothingToHandItTo`, which drives the running window: both items, the A4-sized PNG with the drawing in it, **`undoStack()->count()` unchanged**, the saved drawing's own name on the file, and the not-installed path exporting nothing at all. The shared-recents writer `draw.py` calls on the way past (`_justapps_recent('paint', path)`) is **not** carried — see the commit message and `Recent.h:14-17` (UI-SPEC §3). |

## One difference that is not a loss but changes what a reader should do

The Python build's **working format is SVG** — it saves `.svg` and re-opens its
own. This build's working format is **`.jai`**. The drawings are not stranded:
`File ▸ Import ▸ SVG` (`MainWindow.cpp:679`) reads them and `Export as Picture ▸
SVG` writes SVG out again, round-tripping through its own `data-text-flow`
attributes (`io/Svg.cpp:702, 2654`). But `File ▸ Open…` on a `.svg` is not the
door, and a reader with a folder of them needs to be told which door is. The
site's `note` for this app says so for that reason, where PAGEdesigner's can say
"the same extension, nothing to convert".

## The 23 discounted, each with what it is here

| Python `draw.py` | here |
| --- | --- |
| `Open SVG…` | `File ▸ Import ▸ SVG` — see above |
| `Save as SVG…` | `Export as Picture ▸ SVG`; `File ▸ Save As…` (`MainWindow.cpp:646`) writes `.jai` |
| `Export PNG (quick)…` | `Export as Picture` with Format `PNG` (`ExportUi.cpp:90`), and `Export ▸` |
| `Export PDF…` | `File ▸ Publish PDF…` and `File ▸ Print/PDF Preview…` |
| `Edit Frame Text…` | frame text is edited in place on the canvas; `Insert ▸ Frame Text` creates it |
| `Texture / Pattern Fill…` | the vector pattern library — `My Patterns`, `Pattern fill`, `Pattern spacing`, `Texture Scale` |
| `Pressure Studio (brush profile)…` | the **Pressure** Studio panel — `Pressure Profile`, the response curve, My profiles |
| `Make Cusp` | the Node tool's `Node type` radio, option **Sharp** (`Sharp, Smooth, Symmetric, Smart`); the icon is labelled `Sharp corner` |
| `Make Smooth` | the same radio, option **Smooth**; icon `Smooth corner` |
| `Make Symmetric` | the same radio, option **Symmetric**; icon `Symmetric corner` |
| `Cycle Node Type (press C)` | the same `Node type` control on the context toolbar — four radio options rather than a cycling key |
| `AutoTrace / Vectorise…` | `Tools ▸ AutoTrace ▸ B/W \| Logo \| Photo` (`MainWindow.cpp:1084-1088`) |
| `Lock / Unlock` | `Arrange ▸ Lock`, `Lock Layer`, `setSelectionLocked` |
| `Add Perspective (drag corners)` | `Format ▸ Warp ▸ Perspective` (`MainWindow.cpp:1054`) |
| `Reset Perspective` | `Format ▸ Warp ▸ Reset Warp` (`MainWindow.cpp:1065`) — it applies `Warp::None`, but `None` is a value of the context toolbar's `Warp` drop, not a menu item; the menu item is called `Reset Warp` |
| `Add Envelope (mesh warp)` | `Format ▸ Warp ▸ Envelope` (`MainWindow.cpp:1055`), with the Arch / Arch Down / Bulge / Pinch / Flag / Fisheye presets on the context toolbar's `Envelope` drop — built in `doc/Warp.cpp:243-300`, all six, and each one a starting net you can go on dragging rather than a mode. Covers the Python build's four `Envelope: Arch/Bulge/Pinch/Wave` rows. |
| `Reset Envelope` | `Format ▸ Warp ▸ Reset Warp`, as above |
| `Show Layers Panel` | the **Layers** panel is a Studio tab; `View ▸ Studio` reopens a closed one |
| `Show Grid` | `View ▸ Grid`, and the status bar's Grid toggle |
| `Snap to Grid && Guides` | split into `View ▸ Snap to Grid`, `Snap to Guides`, `Snap to Objects`, `Snap to page edges and centre`, with `Snap` the master flag on the status bar (`MainWindow.cpp:1302-1304`) |
| `Add Horizontal Guide…` | `Guides Manager… ▸ Add Horizontal`, from either ruler's context menu |
| `Add Vertical Guide…` | `Guides Manager… ▸ Add Vertical` |
| `PhotoLab…` | the **Photo Filters** studio (`Tools ▸ Photo Filters…`) — 20 filters in `doc/Raster.cpp` against PhotoLab's 6 sliders (`draw.py:6998-7000`: Brightness, Contrast, Saturation, Sharpness, Warmth, Hue), `docs/CLEAN-ROOM.md:42` |

## Where this came from

Measured by Staff Manager on 2026-12-13 for **JAN-523** (the site's
just a... GRAPHICartist page flipping to the rebuild), because that card's own
prerequisite was this document and it did not exist. The sweep is above so the
next person re-runs it rather than trusting it. The seeded rows — Startup
Assistant, the guides, the 64 typefaces, Roughen, PhotoLab, Edit in PAINTcanvas
— came measured on 2026-12-02 and were re-measured on 2026-12-12 against
`origin/jan136-export-overlay`. The PAINTcanvas row's own deferral, which this
document carried from 2026-12-02 to 2026-12-16 as "deferred on JAN-160, reason
in that thread", was **lifted on JAN-712** and the row is in the carried table
above. The deferral was for a hand-off design that was undecided; the reason it
could be lifted is that reading `draw.py` settled the design by finding there
was almost none to decide — it is one-way, twenty lines, and every piece it
needs was already in this tree.

Re-run and corrected on JAN-556 before committing, against `origin/main`
(`2e484d0`), which is four commits past the `5e286d4` the sweep was taken on.
What moved:

| | |
| --- | --- |
| the totals | read `76 items, 49 matched, 27 did not`. Re-running the block gives **86 leaf actions, 82 distinct labels, 50 matched, 32 did not** — and 27 once the `Buy Me a Coffee` whitespace artefact and the four `Envelope:` preset rows come out. The 27, the 23 and the 4 are unchanged; only the denominator was not re-derivable, so the counting rule is now written down above. |
| `tst_engine.cpp:14276` | now `14311-14316`. The file grew; the finding did not — `setGrid` still has no caller outside the two tests. |
| `io/Svg.cpp:2653` | now `2654`. |
| `Format ▸ Warp ▸ None` ×2 | **wrong as written.** There is no such menu item. `Reset Perspective` and `Reset Envelope` both land on `Format ▸ Warp ▸ Reset Warp`; `None` is a value of the `Warp` drop. A reader looking for `Warp ▸ None` in the menu would not find it and could have read the row as a gap. |
| `Make Smooth` / `Make Symmetric` → "same row" | the rows were right but unlocatable: `Smooth corner` and `Symmetric corner` are icon labels in `assets/`, which the stated grep did not search. `assets` is now in the method, and the three rows name the `Node type` radio they belong to. |
| `Grid Spacing…` | unchanged as a finding, with `render/Snapping.cpp:37-39` added as the third reader and the `Tools ▸ Options…` half of the claim actually checked: `Prefs::Settings` has no grid field, and `Prefs.h:16-24` gives the reason. |

Everything else was re-verified and stands, including the two that looked wrong
on a first pass and were not: the six envelope presets are fully built
(`doc/Warp.cpp:243-300`), and `Buy Me a Coffee ☕` is present and goes out
through `xdg-open` before Qt (`Help.cpp:120-128`), because
`QDesktopServices::openUrl` returns false and does nothing on some Wayland
desktops.

Keep this current the way `docs/FEATURE-PARITY.md` is kept current. An item
leaving this document means one of two things happened, and which one it was
belongs in the commit message: it got built, or somebody decided Jan would not
miss it.
