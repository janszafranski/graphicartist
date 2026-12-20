# Feature parity checklist

The target is Serif DrawPlus X8. Sections below follow the chapters of the
published X8 user guide (`docs/reference/drawplus-x8-user-guide.pdf`, 193pp),
so every line can be checked back against the source spec. Page numbers refer
to that guide.

`P0`–`P8` tags are the delivery phase that owns the line. Tick a box only when
the behaviour works in the app, not when the code exists.

Those tags are **this document's** numbering and are not the board's card
numbers past P6: chapter I is tagged `P7` here and is the board's **P8** card,
and the `P8` lines — chapter J's "full" half, chapter K, chapter A's keyboard
line — are its **P9**. `node tools/phase-status.mjs` holds the mapping, rolls
each card's tick count up out of this file and prints the header block the card
should carry; `--check` runs in every build and fails when a tick lands here
without the card moving. That is JAN-255: the cards sat at "one phase of ten
done" for as long as it took someone to count the boxes by hand, which was
twice, in front of Jan.

---

## A. Application frame and chrome `P1`

> Sections A and B are fully specified in `docs/UI-SPEC.md` — region metrics,
> toolbar contents, the context toolbar for every tool, Studio panels and
> docking rules. A box is ticked only when `app/tests/tst_shell.cpp` drives the
> running window through the behaviour; the spec is the thing you build
> against, not evidence that it is built.
>
> **And the suite runs under `QT_QPA_PLATFORM=offscreen`, which cannot refuse
> anything.** A claim about where a *window* goes is not testable there: with
> no compositor, `move()` and `setGeometry()` on a top-level always appear to
> work, so an assertion about one passes whatever the desktop would really do.
> JAN-269 is what that costs — "the floating windows' geometry" was ticked on
> a case that could not fail, while on Jan's Wayland session a torn-off panel
> landed wherever the compositor put it and its title bar moved nothing at
> all. A box about placement needs an assertion `offscreen` *can* make: that
> the thing being placed is inside the window, where the arithmetic is Qt's
> own. See `verifyFloatsAreInTheWindow` in the suite.
>
> **And it needs a run on a session that could refuse.** The detach/float box
> below is gated on the three placement cases —
> `aPanelFloatsIntoItsOwnWindowAndComesBackWired`,
> `theDrawingToolbarFloatsOffItsEdgeAndGoesBackToIt`,
> `threeFloatsAndTheToolbarSurviveARestartWhereTheyWereLeft` — passing under
> `QT_QPA_PLATFORM=wayland`, not under `offscreen`. `tools/run-app.sh --check`
> runs them twice for that reason: once with the rest of the suite offscreen,
> then again on the real session, and it says on stderr when there is no
> display and the box therefore has no evidence from that run. The session run
> happens whatever the offscreen run returned — an unrelated red case must not
> be able to skip the stage this box rests on — and `--check` fails if either
> stage does. Last verified on Hyprland 0.56.2, 5 Dec 2026.

- [x] Title bar, menu bar: File, Edit, View, Insert, Format, Tools, Arrange, Window, Help — the Help row is not X8's (§3): two guides of our own that open in a window, and, last and behind its own separator, **Buy Me a Coffee ☕**, which is where it sits in every other app in the collection and what Jan asked for here on JAN-128. It is the one item that leaves the application, so it goes out through `xdg-open` before Qt — `QDesktopServices::openUrl` returns false and does nothing on some Wayland desktops, which is how the sibling app's links became dead buttons
- [x] Standard toolbar (new/open/save, print, cut/copy/paste, undo/redo, zoom) — new/open/save, export, **print, publish PDF**, cut/copy/paste, undo/redo, order, rotate and group are all wired to their menu items and driven by the test, and so is **Options**: §K.4's case *counts* the ways into the Preferences dialog rather than asserting one at a time, which is what caught this button inert in the first place. **Overlays** (item 18) is now in, and it is the one control on this bar that is not a second way to reach a menu item — there is no Overlays menu to point at, because an overlay is a thing on the page and not a command. g. 165's "bounding box ... resized, repositioned over the export area and shown/hidden" is a rectangle on the document and deliberately **not** the layer the guide calls it: a layer would appear in the Layers panel, in the layer menus and in the drawing, and an overlay is none of those. Two of them, one per arrow item, told apart only by who reads them — the **Export Overlay** is `Export ▸ Picture…`'s Selected area, and the **Print Overlay** is `Print…`'s new `Range ▸ Overlay Area`. Shipping the second one with nothing reading it would have been the very bug this box is about, so `Print::Placement` gained a `source` rectangle — the part of the page that goes into the slot — and the auto-rotate question, the fit and the scale are now all asked about the source rather than the page, because the source is what will be on the sheet. It is on the placement and not read from the document inside the painter because `sheets()` is the one answer to "what is printed where", which the preview, the PDF writer and the paper all ask. Each overlay is dragged by its middle and resized by any of its eight §12.4 handles, snapped like any other box, `Alt` included, and **one gesture is one undo entry** by the same preview mechanism §12.1's guides use (FORMATS §24.2). `visible` and `rect` are two fields on purpose: turning an overlay off must bring back the region you set rather than the page, or every trip through the menu throws away the only work the feature asks of anybody — so the rect is written either way, and a null one means never placed, for which the page is the first answer. They sit in different rows of §24.1's table too: moving the rectangle is an edit, showing it is an aid. Drawn in `--accent`, dashed, with a 10% wash, which is deliberately not what a selection looks like — an export region is a thing you *aim*, and a box that looked selected would invite the delete key — and painted as **chrome**, so it can never end up inside the picture it is aiming. The button toggles the Export Overlay and the arrow chooses; §7.1 #8's Pointer-row drop is the *same* state and not a second copy of it. Evidence is `EngineTest::anOverlayIsAimedAndKeptAndCropsWhatIsPrinted` and `ShellTest::theOverlaysControlPutsARegionOnThePageAndTheExportReadsIt`
- [x] Context toolbar below the standard toolbar that fully swaps contents per active tool and per selection type — this is the backbone of the whole UI
- [x] Vertical Drawing toolbar, left edge, with flyout groups — and it **floats and re-docks**, like X8's: the grip at the top of the column drags it out over the drawing area as a narrow palette, its title bar drags it back to the left edge, and §11.5 remembers which. Jan asked for the "right/**left** tabs" to tear off (JAN-269) and the left side was the half that had nothing at all — `m_toolbarRegions` gave the three toolbars show/hide and no more
- [x] Right-hand Studio dock: tabbed, collapsible, detachable, re-dockable, remembered per workspace layout — all of §11: a panel is a tab, **floating over the drawing area**, in a collapsed group, or closed and reachable again from View ▸ Studio; the canvas and the dock share §11.4's 4px splitter clamped to 220–480; the whole dock folds to §11.3's 26px rail, where a rail icon opens its panel **over** the canvas rather than giving the dock's width back; §10.2's tab menu floats, closes, moves a panel to another group and resets the group to §10.1's table; and §11.5's workspaces remember all of it — group composition, tab order, the active tab, collapsed state, group heights, the floats' geometry, the bottom dock and the toolbars — with four read-only built-ins, Save Current…, Manage… and the layout at exit restored at launch (FORMATS §31). §11.2's drag is in too — a tab carried onto another group's strip, out of the dock to float, or a floating panel's title bar dragged back over a strip, with the indicator drawn in the chrome and `Ctrl`/`Esc` doing what the spec says. Each section is **shrunk and expanded from a chevron on its own tab strip** — `^` open, `v` shrunk, the same button in the same place — because the one in the panel header hid itself along with the header it lived in, and clicking the active tab is a shortcut nothing on screen advertises (JAN-270). The height a shrunk section gives up goes to the sections still open. Each section is also **drawn inside a 1px `--border-subtle` edge**, with a `--surface-sunken` trough in the splitter between two of them, measured in both schemes: Jan asked twice for a border he could see, and that is a deliberate exception to the flat look's "no panel outline". A float is a frameless **child of the drawing area**, not a window: a Wayland client cannot position its own toplevels, so the `Qt::Tool` window this used to be was put wherever the compositor liked and could not be dragged a pixel — measured on Jan's Hyprland on 5 Dec 2026, which answered `setGeometry(400,300)` with its own placement and ignored the subsequent `move()` outright while Qt reported both as done. The gate above is re-stated for that: this box is the one in the chapter that does **not** rest on the `offscreen` run alone, and the case asserts no float is a top-level window — the one thing `offscreen` can usefully say here. What is **not** in are §11.2's two structural targets, dropping on a group's edge to **split** it and on the dock's left edge for a **second column**: both need a dock whose group count is not §10.1's three
- [x] Status bar with cursor position, page/zoom controls, snapping toggles — all of §12.5: the active tool, a live cursor readout in ruler units, the selection, the active layer, First/Previous/Next/Last/Add Page around an editable `1 / 4` field that greys out at the ends, Grid/Guides/Snap toggles, and Zoom Out/slider/Zoom In/combo/Fit Page. The zoom slider is logarithmic over the viewport's own range, so equal travel is an equal ratio and both ends of the zoom are reachable by dragging. **Snap** is the master snapping flag and is read back from the document; View ▸ Dynamic Guides is now only whether the line a snap caught is drawn, which is what the item has always said and not what it did
- [x] Hint bar: one-line contextual help for the hovered control or active tool — with §12.6's right-hand transient slot, which is where the autosave receipt goes now; a hint reading `Autosaved 10:32` was wrong the moment the pointer moved. **And its eye: solo mode** (JAN-802), which the guide does not list and `lIV0SQs_mWg` *Painting* demonstrates — "click the eye icon on the hint bar" — and which had zero hits for `solo` or `isolat` in the whole tree. With something selected it shows that object alone on an otherwise empty canvas, master page included, and you carry on painting on it; clicking it again brings the drawing back with everything drawn in the meantime in it. Three decisions carry the feature. It is **view state and not an edit**: hiding the others by writing `Node::visible` would be undoable, would travel in the file, and would leave a drawing saved mid-solo with most of itself switched off — so the ids live on the view and the renderer is *asked* for them. The renderer therefore takes a **`Scene::SoloSet` argument and not a `setCulling`-style switch**, which is the opposite of the choice the neighbouring flag made and deliberately so: culling cannot change the picture and solo is nothing but a change to the picture, so a switch would put it in force for the PNG export, the printer and the Pages panel's thumbnails as well and "what you export is what you saw" would stop being true the moment somebody left it on. The canvas passes it; the eight other callers pass nothing, and that is the whole guarantee, stated where it can be read. And "everything drawn since" is a **watermark on `Document::nextId`** rather than a set each create path has to remember to insert into — undo rolls the id counter back with the object, so the id a redrawn stroke gets is the id it had, and a set would have had holes in it wherever a create path was added later and nobody noticed. What rides on top: the pick is filtered too, in one function rather than at each of the seventeen presses that needed it, so an object you cannot see is an object you cannot select by accident; the onion skin is off in solo, because a neighbouring frame is not an empty canvas; and hiding the hint bar from the View menu drops solo on the way out, so the one control that brings the drawing back is never hidden with the drawing still gone. Specified in UI-SPEC §12.6 and driven by `ShellTest::theHintBarsEyeShowsOneStrokeOnItsOwnAndPaintingCarriesOn`, which asserts the refusal on an empty selection, the canvas changing, both objects still present and still visible, no undo entry, the export still holding the whole drawing, a stroke painted in solo appearing, and the hint-bar rule
- [x] Startup screen: new / open recent / templates / learning links (p. 10) — new, open, the recent list and the two Learn buttons were already in; **templates** (g. 12) are now, as the Assistant's middle column and `File ▸ Save As Template…` (`app/src/Templates.*`, FORMATS §33.3). A template is **a document, not a document type**: there is no template format and no `.dpx` as X8 has, only a `templates` directory beside `preferences.json` and the other two, taking the same `GRAPHICARTIST_CONFIG_DIR` override. One rule carries the whole feature — using a template produces a **new, untitled** document, because the window never adopts the template's path, so the first `Ctrl+S` asks where to put the drawing instead of writing it over the sample it came from. That is the one mistake a template system can make that costs somebody the template, and it is invisible: the window looks identical either way, which is why it is asserted and not photographed. Nor is it a recent or a session document — nobody opened a drawing, they started one. `Save As Template…` is the other direction and is a **copy out**: the document in the window is not renamed, not marked saved and not given the template's path, since a drawing that came to look saved because a template was written from it is a drawing somebody closes without saving. The name is the label and the file name both, so `Half/term: sheet` is written as `Half term sheet.jai` and is never refused at the prompt — but an apostrophe is kept, because `Jan's sheet` is legal everywhere this ships and is what people type. The four built-ins are built in **code**, the way `Workspace::builtIns()` is: a sample that has to round-trip through the reader to be shown is a sample that breaks when the schema moves. Each carries **guides where the thing you align to is** — the margin box for three of them, the gutters for the storyboard, whose frames already sit on the margins — because a margin is drawn and does not snap, where a guide snaps. `--start-w` went 560 → 840 with the third column, since taking a column out of a fixed width shrinks the two that already worked to 165px, narrower than the shortest preset's label. Evidence is `EngineTest::everyBuiltInTemplateBuildsAPageAndYourOwnRoundTrips` — all four built-ins, because the shell suite only ever picks the first — and `ShellTest::aTemplateStartsAnUntitledDrawingAndSaveAsTemplateDoesNotTakeTheDocument`
- [x] Restore last session on launch (p. 16) — `File ▸ Restore Last Session` and `Tools ▸ Options… ▸ Restore the last session at startup`, over `session.json` (`app/src/Session.*`, FORMATS §33). **Not a `QSettings`**: nothing in this tree persists through one — preferences are `preferences.json`, layouts are `workspaces.json`, and the session is the third file beside them, all three taking the `GRAPHICARTIST_CONFIG_DIR` override so the test suite never writes the real ones. The list is written **as you work** rather than at exit, because a session written only on the way out is a session lost to the one thing nobody controls; `Session::note` runs at the two moments a path becomes the thing you were last working on, which are the same two that feed the recent list. What tells this file apart from `recents.json` is not what it keeps but what removes something from it: **`File ▸ Close` takes a document out and exiting does not**, which is the guide's own "close the program at the end of your session (as opposed to closing individual drawings)". That forget is wired to the *menu item* and not to `newDocument()` — `File ▸ New` calls the same function and must not empty the session, so a forget in the shared function would have been wrong in a way nothing on screen would show — and it reads the path before closing and forgets it only if the close happened, since `confirmDiscard()` can refuse. A path that no longer exists is dropped when the file is **read**, never when it is written: a drawing on a share that is not mounted today is not gone, and pruning on write loses it for good the first time the application runs without the share. The startup setting is **two tick boxes and not one three-way drop-down** — it was written as an `onStartup` enum first and the enum is worse, because with two flags *both on* is not a dead state but the most useful behaviour in the feature: restore my session, and show the Assistant when there is nothing to restore. Nothing migrates; `showStartScreen` keeps the meaning and default it always had. Evidence is `EngineTest::theSessionKeepsWhatWasOpenAndPrunesOnlyOnTheWayOut` for the store and `ShellTest::theLastSessionComesBackOnDemandAndOnLaunchButClosingLeavesIt` for the window, which counts calls to the dialog runner rather than inferring which startup path ran
- [x] Measurement units + drawing scale, per document (p. 18) — Tools ▸ Measurement Units ▸ was already in; **Drawing Scale…** (g. 20) is now, from the Tools menu and from §7.1 #2's button on the document-level Pointer row, with `Scale Drawing` and the Page/Ruler Distance pair. It changes what a measurement *says* and moves nothing: `Document::toRuler`/`fromRuler` are the one conversion, and the ruler numerals, the cursor and selection readouts and every X/Y/W/H field go through it, two-way — type 50 m into W at 1:50 and the object becomes one page metre wide. A stroke width stays a stroke width, because that measures the page and not the thing drawn on it (FORMATS §1). No undo entry, for the same reason as a unit change, and `DirtyOnly` in §K's census
- [x] Rulers, guides, dynamic guides, grid, snapping, pasteboard around the page — the rulers, the grid, snapping and §12.3's dynamic guides were all drawn and all wired; what was missing was that **nothing in the window could make a guide**. `Editor::addGuide` had exactly one caller in the tree, §K's undo census, so a guide was a feature of the file format and of nothing a person could reach. Now: **drag off a ruler** to place one (g. 19), drag it on the canvas to move it, drag it off the page past either ruler to delete it, and **Guides Manager…** for the numeric way in — the page's guides in ruler units, editable in place, with Add and Delete, applied through `Editor::setGuides` as **one** undo entry, because a dialog that applied row by row is a dialog whose Cancel is the only way back. A guide being dragged is drawn as a **preview** and is not in the document until it is let go: that is what makes one gesture one undo entry whose text says what the gesture actually did, where a live edit followed by a delete would be two entries or one labelled `Move Guide` that deleted something. The ruler context menu is the rest of §12.1 — g. 18's unit list (the *same* five `QAction`s `Tools ▸ Measurement Units` owns, not copies that would be five more ticks to keep in step), Guides Manager…, Set Origin Here, Reset Origin and Hide Rulers, which is also the same action as `View ▸ Rulers` — and the **corner box** drags the origin and double-clicks back to it. The origin is **view** state: it changes what a number says and moves nothing, so putting it in the undo snapshot would make sliding the origin undoable and putting it in the `.jai` would mean a drawing arrived measured from somewhere the person who opened it did not choose (the same reasoning as the text caret, FORMATS §18.3). The ruler numerals and the cursor readout follow it together, because a cursor saying 40mm beside a ruler whose 40 is elsewhere is worse than either on its own; an object's own X/Y stay page-relative, which is what a stored coordinate is. §12.3's **`Alt`** suspends snapping and did not exist: it is read per move event rather than at the press, so it suspends and resumes *within* one drag — the only reading that is any use, since you reach for it after the thing you are dragging has already caught on something — and it takes the dynamic-guide lines with it, a line claiming a catch that did not happen being worse than no line. And the **pasteboard** had no edge: `--pasteboard` was flooded over the whole viewport, so the area you can park an object on looked exactly like the empty space beyond it. It is now §12.2's band, half the page size in every direction, on `--surface-sunken` past it, and `View ▸ Pasteboard` — a spec item at `spec/ui-spec.json:587` that had no handler behind it, which is the one kind of menu bug the census cannot see, since it counts the items and not what they do — takes the board away and leaves the page standing on the sunken tone. Evidence is `EngineTest::aGuideIsOneUndoEntryToMakeAndTheManagerAppliesTheWholeListAtOnce` for the entry counts, `ShellTest::aGuideComesOffARulerOntoThePageAndOffThePageAgainToGo` for the gesture — real `QMouseEvent`s at the ruler, because the question is whether the gesture exists and not whether the engine can hold a guide — and `ShellTest::theRulerMenuManagesGuidesAndMovesTheOriginAndThePasteboardHasAnEdge`, which reads the pasteboard's edge out of the painted pixels, since what was wrong with it was only ever visible. The **grid** then turned out to have the guides' own defect one layer down, and JAN-605 closed it: it was drawn, written to the file and snapped to, and `Editor::setGrid` had exactly two callers in the tree — `tst_engine.cpp` and `tst_shell.cpp`, this suite and nothing else — so a drawing opened on the spacing it was saved with and no control in the window could change it. **`View ▸ Grid Spacing…`** is that control (§12.3), on the View menu and on either ruler's context menu beside Guides Manager…, with spacing and divisions in the document's own unit and **one** undo entry for the pair. The two fields parted company from `View ▸ Grid`'s tick on the way: whether the grid is shown is an aid and makes no entry, where the spacing is the step the snap moves by, so it is an edit like the page size (§24.1). `ShellTest::gridSpacingChangesTheGridTheSnapStepFollowsItAndItSurvivesASave` is the evidence and the node drag in it is the point — a dialog that changed the painted grid and left the snap stepping by the old one would have passed every other assertion in the case. JAN-607 closed the last of §12.1's own gaps, and that one was not a missing guide either: **`View ▸ Clear Guides`** empties the page in *one* action where the Guides Manager empties it a row at a time, in **one** undo entry through `Editor::clearGuides`, greyed on a page with no guides so it cannot commit an entry that undoes nothing — and the engine refuses that case independently, because greying is a convenience and the guarantee has to sit below it. The *same* `QAction` on either ruler's context menu beside Guides Manager…, as Grid Spacing… is. `ShellTest::clearGuidesEmptiesThePageInOneEntryAndGreysWithNoneToClear` is the evidence and the **entry count** in it is the point, exactly as the node drag is above — a loop over `removeGuide` empties the page just as well and leaves one press per guide to climb back out of
- [x] Saved workspace layouts; High-DPI crispness at 100/125/150/200% — the layouts are in (§11.5, above); **High-DPI** is now measured, at all five of DESIGN-TOKENS §2's scales, and measuring it found two defects that had shipped. `--hairline` came out of `tools/build-tokens.mjs` as **2 at every scale**: the `@media (min-resolution: 1.5dppx)` block's inner `:root` was read as a base rule, so the override overwrote the value it is an override of, and `--dur-1`/`--dur-2` went the same way and shipped as `0ms`. And nothing in `app.qss` read the token anyway — twenty-three literal `1px solid` declarations, which hold a border at one pixel while the region around it grows by half again, "the single most common source of blurry desktop chrome" in the words of the rule they break. Both fixed, both now refused by a build check: the generator keeps an `@media` scope out of the base and `tools/check-qss-coverage.mjs` fails a literal border. §2.2's nineteen region metrics go through §15's `scalePx()` and are **even** at every scale — 34 at 150% is 52, not the 51 a continuous round gives — while the minimum window is *not* in that set, because §15 says 1024 × 700 becomes 1280 × 875 and 875 is odd on purpose. Icons were already right: SVG re-rendered at `size × devicePixelRatio`, 16/20/24/28/32 down §2's column
- [x] Full keyboard shortcut parity `P8` — the single keys and the menu accelerators were both in and both driven by the suite; what was missing was that the keyboard was written down **nowhere**. Half of it was `QKeySequence::StandardKey` literals beside the handlers in `wireMenus`, and a StandardKey is not a key: it is a per-platform *list* that `QAction::setShortcut` binds the first entry of and discards the rest, so the keys the window had could not be read off the source and nobody had read them. Measuring that found two shipped defects. `QKeySequence::Quit` resolves to **nothing at all** on this platform — Qt leaves Quit to the platform theme and the X11 theme offers none — so `File ▸ Exit` had no shortcut whatsoever while the source said it had the standard one; and `QKeySequence::Close` is `Ctrl+F4, Ctrl+W`, so `File ▸ Close` answered to `Ctrl+F4` and `Ctrl+W`, which is the key everybody presses, did nothing. A third was two claims about one key: §4's toolbar tips for items 12 and 13 said `Ctrl+Shift+]` and `Ctrl+Shift+[` while the menu bound `Ctrl+Shift+Up` and `Ctrl+Shift+Down`, so the tip named a key that was not there. All fifty-three keys are now one table in **`docs/UI-SPEC.md` §3.1** — the menu accelerators and §11.3's `F4` — plus §5.1's `Key` column for the nineteen tools, against `Shortcuts::defaults()` as the one thing that binds any of them: `MainWindow::applyShortcuts` is the only place in the window that calls `setShortcut`, and §4's tips and the tool column's are **read back off the binding** rather than copied from the spec, because a tooltip naming a key is a claim and a copied claim goes stale the moment somebody moves the key. `node tools/check-shortcut-parity.mjs` is the gate and it refuses both directions — a command specified in either table and bound by nothing, and a key bound in `Shortcuts.cpp` that no table asks for — plus one sequence held twice, which Qt answers with `AmbiguousShortcut` by firing *neither*, and §4's `Shortcut` column against the key the menu item behind each button carries. The **user-editable map** is `Help ▸ Keyboard Shortcuts…` over `shortcuts.json`, the fifth file beside `preferences.json`, `workspaces.json` and `session.json` under `GRAPHICARTIST_CONFIG_DIR` and **not a `QSettings`**, for the reason the other four give (FORMATS §38). The file holds only the rows that **differ** from the table, so a default corrected later still reaches somebody who opened the dialog once — which is not hypothetical, two of them were corrected the week it was written — and an empty string is a key deliberately taken away, which is a different statement from an absent one. A conflict is refused **at the point of binding** and the refusal names the holder, across the whole keyboard rather than per table: `V` is the Pointer tool, so a menu item cannot have it, and the dialog says which tool is why. Evidence is `ShellTest::everyShortcutIsBoundWhereTheSpecSaysAndFires` — every row of the map pressed for real against the `QAction` or `QShortcut` that would fire it, with one named exception (`File ▸ Exit`, which closes the window the rest of the suite is driving) and with each Qt standard key compared against Qt's own first answer, so a platform that disagrees fails a case instead of moving a key quietly — `ShellTest::aRebindSurvivesARestartAndAConflictIsRefused` for the dialog, the file, a second window reading it back and `Reset All`, and `EngineTest::theShortcutMapWritesTheDifferenceAndRefusesAKeyTwice` for the store, including the three things a hand-edited file may not do. What is **not** in is alternates — one command holds one sequence, because a row that could hold a list has no answer to "which of these am I taking" when a conflict is refused — and per-context bindings, the text caret being the exception that already exists and is deliberately outside the map (`CanvasView` declines `QEvent::ShortcutOverride` while typing, so `v` in a text object is a `v`)

> **This chapter is the rename gate.** The `(Qt preview)` label comes off the
> menu entry when every `P1` box above is ticked — JAN-164's condition, made
> checkable rather than judged: `node tools/check-rename-gate.mjs` names what
> is left and exits 0 only when nothing is. The keyboard line is excluded
> because it carries its own `P8` tag, and so was never chapter A's to hold.
>
> A tick counts when it is **committed on `main`**, which is the branch an
> install is built from, and not merely written down: the check exits 3 for a
> ticked-but-dirty chapter and 4 for one ticked on a branch `main` has not
> got. Both of those happened, hours apart, on 5–6 Dec 2026 — the second with
> all seven of P1's commits behind an open PR, so this chapter read 12 of 12
> on the branch and 7 of 12 on `main` while the build in Jan's menu was three
> parity commits old.
>
> It is this chapter and **not a whole-document percentage**, because Jan's
> complaint on JAN-156 was about *opening* the thing: the test is whether the
> window feels finished, not how many features sit behind it. Until the gate
> opens the Qt build installs *beside* the Python one as
> `just a... GRAPHICartist (Qt preview)`, because two menu entries with the
> same name is worse than one entry too many. When it opens,
> `./install.sh --replace-draw` takes the plain name.

## B. Drawing toolbar — complete tool list

Taken from the guide's tool references. Each needs its own context toolbar.

| Tool | Phase | Notes |
| --- | --- | --- |
| Pointer | P1 | select, move, scale, smart proportional multi-object sizing (p. 68) |
| Node | P2 | node edit: sharp/smooth/symmetric, add/delete, join, break, close curve (p. 42) |
| Rotate | P1 | rotate + shear, custom centre of rotation (p. 73) |
| Pan / Zoom | P1 | |
| Pencil | P2 | freehand with curve fitting (p. 27) |
| Pen | P2 | Bézier, click/drag segments (p. 27) |
| B-Spline | P2 | polygon-framework curves, convert to Bézier (p. 32) |
| Straight Line | P1 | |
| Smart Shapes flyout (QuickShapes) | P4 | parametric shapes with slider handles, incl. Arc and Triangle (p. 37) |
| Shape Builder | P2 | combine/subtract regions by painting over them |
| Flood | P3 | colour the area enclosed by intersecting curves; result is a real closed shape (p. 38) |
| Fill | P3 | drag on-canvas gradient handles |
| Transparency | P3 | same gradient types applied to opacity (p. 110) |
| Brush | P5 | natural-media + photo-quality spray brushes (p. 56) |
| Paint / Freeform Paint | P5 | |
| Erase | P2 | |
| Knife | P2 | cut objects (p. 87) |
| Crop | P2 | crop to shape / clip |
| Blend | P6 | object-to-object blends (p. 133) |
| Shadow | P6 | on-canvas drop-shadow handles (p. 131) |
| Replicate | P4 | rows/columns of copies with live spacing, re-editable (p. 70) |
| Clone Selection | P4 | |
| Dimension Tool + Auto / Horizontal / Vertical / Slanted Dimension Line | P7 | scale drawings, live labels (p. 49) |
| Connector | P7 | flowchart connectors that stay attached |
| Colour Picker | P3 | sample colour from anywhere (p. 101) |
| Artistic Text / Frame Text | P4 | (p. 60) |

### The two tools in that table that had no checklist `P7`

The table above is a tool census and has no boxes, which left **P7 unmeasured**
— its own card printed "not measured" rather than a count, because the
Dimension and Connector rows are rows and not checkboxes (JAN-255, JAN-134).
These are those two rows opened out into the behaviour they stand for. Drawing
Scale is deliberately **not** here: it is chapter A's box and already ticked.

- [x] Connection points on every object, and dimensions and connectors that
      **stay attached to them** `P7` — nine points per object, the four edge
      midpoints and four corners and the centre, measured off the box the object
      occupies **on the page** rather than off its own untransformed geometry, so
      a shape inside a rotated group has its points where it looks like it has
      them. A dimension or a connector holds a `Doc::Pin` — an object id and a
      port — and not a pair of coordinates, which is the whole of "stays
      attached": the geometry is **derived**, rebuilt from whatever the pins now
      resolve to by `Measure::refresh`, which `Editor::apply` runs after every
      edit **inside the same undo snapshot**. That placement is load-bearing
      rather than tidy. In `apply` it is true of every edit there is and not of
      the handful somebody remembered — a move, a resize, a rotate, a group, a
      paste, a style change, an undo — and the mutators themselves do not know
      these types exist; inside the snapshot it keeps one gesture at one undo
      entry, so undoing a move restores the number that was on the drawing
      before it rather than leaving a stale label behind. A port of −1 means
      *whichever face is nearest*, re-chosen every refresh against the other
      object's **centre** — its centre and not its resolved point, because
      resolving each end against the other's resolved point is a fixed point two
      boxes side by side do not always have, and an oscillation in geometry
      rebuilt after every edit is a connector that flickers. An object that has
      gone falls back to the point the pin was last at, so cutting a flowchart
      box leaves its connectors readable while the cut is still undoable instead
      of collapsing them onto the origin. For that fallback to be worth anything
      it has to be **live**, so every refresh puts each pin's point back on the
      port it currently resolves to — the first version did not, and the symptom
      was exact: a connector built from two object pins has no coordinates of
      its own, so deleting one of its boxes snapped it to the origin
- [x] Dimension lines: Auto, Horizontal, Vertical, Slanted and Angular, with
      live labels that go through the drawing scale `P7` — §7.25's whole row.
      **Auto is read every refresh and not resolved at creation**, which is what
      makes it automatic: it follows the axis the span mostly runs along, so
      rotating the object a dimension measures carries the line from horizontal
      to vertical (g. 50). Angular is a bearing in degrees and is the one
      measurement a scale drawing does not change. Everything else goes through
      `Document::toRuler`'s pair, so at 1:50 a 20mm span reads 1000mm — while
      the line drawn across it is still half a point wide, because a stroke
      width measures the paper and not the garden on it (g. 20, FORMATS §1).
      §7.25 #2–#6 are format and not measurement: precision 0–4, Show units,
      prefix, suffix, and a unit of the dimension's own that overrides the
      document's — held as a flag beside the unit rather than as a sentinel in
      it, so switching the document's units carries an ordinary dimension line
      along without forgetting a unit that was chosen on purpose. #7's Centre
      **breaks the line** for its label, by the label's own measured extent
      rather than by a guessed gap; #9's extension offset is clamped to the line
      offset, since a gap bigger than the offset would run the extension line
      backwards away from the line it exists to meet
- [x] Connectors: straight, right-angled and curved routing, round objects,
      with jumps, caps and labels `P7` — §7.26's whole row. The elbow leaves and
      arrives along its ports' own outward normals; **Route around objects**
      searches two route shapes. The three-leg elbow has exactly one degree of
      freedom — the corridor its middle leg runs down — so its candidates are
      the midpoint plus each obstacle's two cleared faces. That is not enough on
      its own, and the test is what said so: two ports **facing each other**
      across a wall are usually collinear, the three-leg route degenerates to
      the straight line between them, and then no choice of corridor does
      anything at all because the leg being moved has zero length. So there is a
      five-leg **bypass** over and under each obstacle as well, with its middle
      leg a whole pixel outside the already-cleared box, because a graze counts
      as a hit — which is the right answer to "does this pass through", and means
      a candidate laid exactly on a face would score as badly as the route it
      replaced. Candidates are tried cheapest shape first and only win on
      **strictly** fewer collisions, so a tie keeps the simpler route and the
      same drawing routes the same way twice. What this still does **not**
      promise is stated rather than discovered: a target walled in on every side
      it could be approached from comes back as the best of a bad set, because a
      full planner is the alternative and it is not what a flowchart needs
      (FORMATS §37.5). A connector is **not** an obstacle — crossing one is
      §7.26 #3's jump, Arc, Gap or Square, and only the **newer** of any two
      crossing connectors jumps, since two bumps at one crossing reads as a
      mistake. Jumps are put into the route's own polyline rather than drawn
      over it, so they round with #4's corner radius, dash with #8's line style
      and export with no case of their own anywhere
- [x] Both types draw, hit-test, print and export through almost exactly the
      code that was already there `P7` — the decision that got this phase its
      reuse. A
      dimension line and a connector are **one filled path**: the lines as
      ribbons, the arrowheads, and the label's glyphs, unioned. A pen would have
      needed the renderer and all four exporters to learn that these two types
      draw three different things at once with one `Stroke` between them; ink is
      the argument §D's brush already makes (FORMATS §30), and once the geometry
      carries the width there is nothing left downstream to decide. So `Scene`,
      hit-testing, the marquee, the PDF, the printer and the EPS writer took both
      types with **no case of their own**, because each of them asks
      `Node::path()` what an object looks like; in the model the only change is
      one `case` in `path()` itself, reading the derived commands with non-zero
      winding, because a path made of ribbons, heads and glyphs that overlap
      would have holes punched in it by even-odd. **The SVG writer is the one
      exception**, and it is the honest half of this claim: it picks an
      *element* per node type, there is no SVG element for "whatever `path()`
      says", and a type it has not heard of falls off the end of its switch
      having written no element and then writes attributes onto nothing. Two
      `case` labels fix it, and the round-trip case asserts the SVG has paths in
      it rather than trusting that nothing downstream needed changing — a
      consumer that switches on the type instead of asking one accessor fails
      *silently*, which is the only reason this was found. The cost is stated:
      `Stroke::hairline` cannot be honoured, one device pixel at any zoom not
      being a length, and a hairline dimension line is drawn half a document
      pixel wide. The `.jai` carries the **record and not the outline** — a file
      holding both could disagree with itself, and one opened by a build whose
      router had changed would show the old route under the new rules for ever
      (FORMATS §37.4). Evidence is
      `EngineTest::aDimensionLabelFollowsTheObjectItMeasuresAndTheScaleItIsDrawnAt`,
      `::everyDimensionSubToolMeasuresTheThingItsNameSays`,
      `::aTwentyNodeFlowchartStaysJoinedWhileItIsDragged` (twenty drags, every
      connector's attachment re-checked after each one, with the cost printed),
      `::aConnectorGoesRoundAShapeRatherThanThroughIt` (both directions of
      §7.26 #2, so the toggle is measured and not just the good case) and
      `::aDimensionAndAConnectorRoundTripAsTheirRecordAndNotTheirOutline`
- [x] The two tools on the Drawing toolbar, their context rows, snapping to a
      connection point, and the measure readout `P7` — the Connector flyout's
      two members are live, and §7.25's fourteen controls and §7.26's ten are
      all connected, which is **measured** rather than asserted:
      `ShellTest::everyControlOnTheDimensionAndConnectorRowsIsWired` subtracts
      the labels the wiring actually looked up from the labels the rows actually
      built and requires nothing left over, the same way the two text rows are
      held (JAN-131). A hand-kept list of wired controls cannot tell a control
      nobody connected from one whose lookup failed on a character, which is how
      a UTF-8 label asked for as Latin-1 once hid.
      **g. 50's gesture has three points and a mouse drag has two**, so the
      dimension tool is two stages: the drag fixes what is being measured, and
      then the tool is *armed* — no button down, the pointer setting the offset
      against the artwork, the next click placing it, `Esc` giving up. A stage
      rather than a second drag because the offset is the one part of a
      dimension line a person judges by eye, which they cannot do while holding
      the button that fixed the span. That armed state is also the only gesture
      in the application that is in progress with nothing held, so `Esc` is the
      only way out and changing tool abandons it — a dimension line left waiting
      would be committed by the next click under another tool.
      **Snapping to a connection point is the attachment**: one function,
      `CanvasView::pinAt`, answers both "what does the highlight under the
      pointer say" and "what will the press attach to", so those two cannot
      disagree. Its radius is in screen pixels like every other snap, so a port
      is as easy to catch at 25% as at 400%, and the pin it returns carries the
      *object* — which is why the shell cases start and finish their drags a few
      pixels **off** the edge midpoints rather than on them. The cursor is the
      only thing on screen that distinguishes attaching from landing on bare
      paper before you press, so it changes, as §7.21's does.
      The **measure readout** is `CanvasView::measureReadout`, and it is built
      from the node the gesture would make rather than formatted on its own: the
      readout in the hint bar and the label that lands on the page are the same
      string computed the same way, because a readout with its own formatting is
      a readout that eventually disagrees with the drawing. It is live through
      both stages. §7.25 #14's Drawing Scale needed no wiring at all — it is the
      same action §7.1 #2 already carries, and one lookup serves both rows.
      Evidence is
      `ShellTest::theDimensionToolPlacesALineInThreeStepsAndItsLabelStaysRight`
      (all three steps through real `QMouseEvent`s, the ports the snap caught,
      `Esc`, and then the acceptance criterion *through the window* — the box
      dragged with the Pointer and the label following it) and
      `::theConnectorToolJoinsTwoObjectsAndTheyStayJoined` (a box dragged past
      its neighbour, with the route required to have **changed**, since the
      faces that now point at each other are not the ones that did)

### The third row in that table that a tick count could not find `P2`

Found by JAN-772's caption-grain audit of Serif's 113 tutorials, and the same
missing-box fault as the two above: **Shape Builder** had `U` bound at
`Shortcuts.cpp:133`, eight controls specified at UI-SPEC §7.12, an icon at
`ICONS.md:171` and the `P2` row in the table above — and no entry in
`CanvasView`'s `Mode` at all. Four records agreed the tool existed and the
application did not have it. A tick count was never going to find that, because
section B has no ticks; this is the row opened out into the behaviour it stands
for (JAN-799).

Worth saying why the video mattered. JAN-596 declined *Serif DrawPlus X6/X8
Tutorial - QuickShape Cartoon* (`H2CvFsQwdZs`) at title grain, on the
QuickShapes→Smart Shapes rename in `CLEAN-ROOM.md:38`. That reasoning is sound
as far as it goes — and a third of that video is Shape Builder, so a correct
refusal hid a real gap.

- [x] Shape Builder: combine and subtract regions by painting over them `P2` —
      §7.12's whole row, and **one idea used twice**. Two outlines that cross
      divide the page into regions; the drag welds two of them together, the
      click cuts one apart. Both ends come back through `ShapeBuild::regions`,
      which is the only part that is not a one-line call to Qt's clipper: a
      boolean result is a path of several subpaths, and splitting it on subpaths
      alone would turn a ring's hole into a filled disc — so an outline that
      another encloses stays with it, and each region is filled even-odd, which
      is what gets an island inside a hole right with no second rule for it.
      The operands are ordered **bottom-most first** rather than
      press-then-release, so which end of the drag the press was decides
      nothing — which is what lets #1's `Alt` invert Add and Subtract *mid-drag*
      (g. 76), read at the moment the gesture commits rather than when it
      started. #2 Result separates the regions or keeps them in one node, #3
      takes the style from the top, the bottom or the row's own two swatches,
      #4 keeps the operands and puts the result above them, #5 drops the
      clipper's collinear runs within half a document pixel — invisible on the
      page, and the difference between a shape a person can node-edit and one
      they cannot — and #8 Release takes a built shape back into one object per
      region long after the undo entry that built it has gone. Not
      `booleanSelection` with a new name on it: the booleans are an Arrange
      command over a selection the user made first, and none of those four
      options may ever reach them. Evidence is
      `ShellTest::theShapeBuilderJoinsTwoShapesAndSplitsOne` — the tutorial's own
      gesture through real `QMouseEvent`s, two shapes in and one out, then one
      click over the part of a fin that sticks out past the body and the fin is
      two objects — and `::everyControlOnTheShapeBuilderRowIsWired`

## C. Lines, curves and shapes `P2`

- [x] Select one / several / inside groups / by type (p. 24) — click, Shift to
      add or drop one, the marquee, Select All, Enter Group, and now the three
      the page was short of: **Alt+click steps down through whatever overlaps**
      under the pointer and wraps at the back (g. 24), **Alt+drag is g. 26's
      lasso**, and **Edit ▸ Select by Type ▸** has one row per node type where
      it used to say `(none)`. Select All, Invert Selection and Select by Type
      are three readings of one list, `Editor::selectableIds` — which is also
      what makes "inside groups" true of all three: inside a group its members
      *are* the page, so Ctrl+A cannot be a way of leaving one by accident
- [x] Draw lines, curves, closed shapes; close curve with and without a new segment (p. 31) — and **Fill on Create and Select on Create are live** (JAN-802), which until this pass they were not. They are the worst shape a gap can take and the reason they survived four phases: `docs/UI-SPEC.md` declares `Fill on Create` on five rows (§7.7 #7 Pencil, §7.8 #2 Pen, §7.9 #8 B-Spline, §7.10 #11 Straight Line, §7.16 #9 Paintbrush) and `Select on Create` on two (§7.7 #8, §7.16 #10), `spec/ui-spec.json` built every one of them, `data/control-hints.json` had an authored sentence for both, and nothing in `MainWindow` was connected to any of them — so all seven were on screen, hinted, clickable and inert. A control that takes a click and does nothing is a bug report where an absent control is a missing feature, and the census that would have caught it (`claimedLabels()`) had never been pointed at the curve rows. **Fill on Create fills the curve without closing it**, which is the whole of g. 32 and the reason it is not "close it and fill it": an open path with a fill paints the region its own two ends close, which is exactly the tutorial's "fill the curve the brush stroke produced". A closed pen curve is filled whatever the flag says, because closing it *is* asking for a region. One cost is stated rather than discovered: a **single straight segment encloses no area**, so §7.10 is the one of the five rows where the flag writes a fill without changing what is on screen — it is still the right thing to write, because Close Curve, Arrange ▸ Join and Convert to Curves all give it an area later, and the row says so in the hint instead of looking broken. **Select on Create** needed `Editor::addNode` to stop selecting unconditionally; it takes the flag now, defaulted to the behaviour every other caller relied on, and off it clears the selection rather than leaving the previous object's handles up — the object that *was* selected is not the one under the pointer any more. Both flags are the **tool's and not the row's** (§6.4), so they survive a tool change and the row opens showing them. Driven by `ShellTest::fillOnCreateFillsTheOpenCurveAndSelectOnCreateLetsGoOfIt`, which checks the control exists on all five rows and then that each one changes exactly the thing it is named after
- [x] Convert shape to editable curves (p. 48)
- [x] Join, break, reverse, average, align nodes — plus add/delete node, the three node types, and Clean Curves (FORMATS §12)
- [x] Boolean operations: add, subtract, intersect, exclude (p. 75) — and
      Divide, Combine, Split. Curved operands come back flattened; see the soft
      spot in FORMATS §12. All five are now **measured** against this phase's
      own acceptance budget — fifty overlapping shapes under 200ms — by
      `fiftyOverlappingShapesCombineInsideTheBudget`, which prints every figure
      whether it passes or not. Writing that case found **Exclude at 2,473ms**,
      twelve times over, because it was folded down the list as two
      subtractions per operand; the symmetric difference of *n* regions is an
      even-odd fill of their outlines, so it is one clip now and runs in 46ms
- [x] Contours — tiered inner/outer copies with step count and greyscale ramp (p. 78) —
      Tools ▸ Create Contour… from all three of its entry points, with the
      guide's own five settings: Difference (three named sizes, a percentage or
      an exact measure), Number of steps, Alignment inside/outside, and Join
      with a Mitre limit. The **greyscale ramp is in and is not a sixth
      setting**: g. 4 and g. 78 describe the copies as showing "with
      decreasing/increasing greyscale levels", which is behaviour, so step *i*
      of *n* takes the grey whose level is the inherited paint's own level moved
      `i/n` of the way to white (Outside) or black (Inside). Off the object's
      own level rather than a fixed ramp, fill and stroke alike, and the
      outermost step really does reach the extreme — a fudge factor holding it
      short would be a number the guide does not give (FORMATS §19.7)
- [x] Hairlines and pressure-profiled strokes — hairlines (one device pixel at
      any zoom, FORMATS §13.4) and freehand curve fitting with the Smoothness
      slider were already in; **the profile is now too** (FORMATS §35). A
      profile is a width *along* the stroke — seven of them, ours because the
      guide names none — so a profiled stroke stops being a pen and becomes
      ink, one filled path in the slot §30's brush engine put a brush stroke's
      ink in. On a brush stroke the curve scales the brush's **own stamps**
      rather than laying a second ribbon over them, so there is one ink per
      stroke everywhere: canvas, SVG, EPS, PDF, print and hit-testing all ask
      `Scene::strokeInk`. Reachable from all three places UI-SPEC puts it — the
      Pencil row, the Brush row and the Line panel, where the drop had been
      inert since the panel was built.
      Two things are stated rather than implied: a profiled stroke's joins are
      **round** whatever the Join buttons say, because the ribbon is a winding
      union of convex pieces and that is what survives a hairpin; and opacity
      does **not** vary along the stroke, which is not a shortfall of this box
      but of §D's paint model — no stroke in this application varies alpha
      along its length, and per-piece alpha is the thing §30.1 turned down for
      the brush engine because it costs the single filled outline every
      exporter depends on. The **Pressure panel** — its chart, Save/Delete, My
      Profiles and the Tablet input and Tilt toggles — is §G's box and landed
      there; all three drop-downs list what it saves
- [x] Gallery of ready-made objects, drag onto page, add your own (p. 52) —
      UI-SPEC §10.3's panel, live: the guide's six folders over fifteen
      categories, a Search that crosses the whole library, and 64px thumbnails
      **with names**, which is what makes this grid different from the three
      beside it. **Both drags are real** (FORMATS §36.2) — a thumbnail onto the
      page, and an object off the page into My Designs, which is a Move drag
      that leaves the canvas and hands itself over. Each also has the aimless
      path UI-SPEC §9 asks for: a click places, and Add stores. Delete and
      Rename are yours-only and say so by name rather than appearing to work.
      A design is a whole **object** in a unit box, so the drop gives you the
      coloured thing the thumbnail showed and every design is the size of its
      neighbours. The forty-four designs in fifteen categories are **ours** — the guide names the
      folders and one category ("Clipart, like Animals") and no design at all —
      built from one nine-colour palette so a page with four of them on it does
      not look like four clip-art packs. My Designs rides in the **document**,
      like My Styles, My Stencils and My Brushes; g. 53 says a design of yours
      is available in any drawing, and FORMATS §36.4 states the disagreement
      and its cost rather than hiding it

## D. Fills, lines, colour, transparency `P3`

- [x] Fill types: solid, linear/radial/conical/three- and four-colour gradient, bitmap, plasma, vector pattern (p. 92, 102, 105, 106) — solid, **linear/radial/elliptical/conical** gradients with any number of stops aimed on the canvas with the Fill tool (FORMATS §13.1), **vector pattern** (the box below), and now **bitmap** and **plasma**, which were the last two named here and were one gap for one reason: both are *pixels*, where every other fill in this application is geometry. They are in as two answers and not one, because that reason splits. A **bitmap** fill *references* an image in `Document::assets` by key — the same store a picture node's pixels live in, content-addressed, so a photograph used as a picture and as a fill is one asset and one decode (FORMATS §13.13). That is the opposite arrangement from a pattern's carried tile and it is §13.11's own rule applied twice: a pattern carries its tile because every one of its four knobs *rewrites* the thing carried, and a Scale knob does not rewrite a photograph. The cost is stated — `Paint::brush()` took a `const Document *`, the shape `Raster::source(d, pic)` already has, and degrades to a fallback colour without one. A **plasma** goes the other way and carries its whole field in the paint, because a seed and five numbers *is* the field: deterministic from the seed, the rule `BrushDef::seed` follows and for the same reason, and *periodic*, so one `QBrush` paints it and nothing needed a per-object render (§13.14). Its colours are `Paint::stops` rather than a second colour list, so the file format, `rampStops()` and the stop machinery all already meant the right thing. §7.14 #8's Scale and #10's Rotation became **one pair of controls over three fill types** instead of three pairs, Rotation skipping plasma because the spec's own Notes cell says bitmap and vector only. The Swatch panel's Bitmap and Plasma categories, which used to show nothing and say why, are twelve procedural textures in four families and twelve plasma presets in four more, each over a category drop-down, plus a computed **Document** category where a picture already on the page turns up as something you can fill a shape with. **One noise function, not two**: `Plasma::at` is what the bitmap generators read for their grain, veining and speckle, which is why every texture here tiles without a seam by construction and why determinism-from-a-seed is implemented once. Nothing was added to `docs/THIRD-PARTY.md` and nothing needed to be — a generator is code, not artwork (`docs/CLEAN-ROOM.md`). **SVG carries both**, and not in the same sense: a bitmap as a `<pattern>` holding an `<image>` with no loss at all, a plasma as a `<pattern>` holding an `<image>` of the field at 2× document resolution **with the writer saying so**, because a plasma has no vector form and an `<image>` is more faithful than a gradient that would look wrong. **EPS writes a colour and warns** for all three, naming which kind it was. And §7.14 #1's list is now **complete**: Square, Three Colour, Four Colour and Mesh were the four still open here, and they were open for one reason that is theirs alone — they are the four `QGradient` has no shape for (FORMATS §13.16). They split two ways and both halves end up rendered rather than handed to Qt. **Square** is still a 1D ramp, but with a *square* iso-contour: the Chebyshev twin of Radial's true circle rather than Elliptical's circle squashed by the box, and its one handle carries an angle as well as a half-side, so the square turns with it. **Three Colour, Four Colour and Mesh** interpolate across a 2D fill *path* where every other gradient here runs along a 1D axis, which is why they are `Paint::corners` and not "a linear ramp with three stops" — `Paint::stops` always took any number. All three are **one interpolation over three corner counts**: mean value coordinates, which over a triangle *are* barycentric coordinates (so Three Colour is exactly the triangle g. 102 prints), over four are a smooth quad with no diagonal crease, and over any number from three up are the mesh. "Mesh" as an N-corner patch is our reading of the guide's one sentence about it — "a more complex fill path" — and it is what made mesh the same code as the other two rather than a second engine; an interior control point is what it does not do. The colours are `Paint::stops` for the third time, corner *i* wearing the ramp at *i*/(n−1), so the Colour panel, the Transparency panel, `rampStops()` and the file format all already meant the right thing. On the canvas the Fill tool shows a handle per corner, each filled with that corner's own colour, in place of the axis a ramp gets. **Each export lands somewhere different and says which**: `.jai` exact; SVG a `<pattern>` of pixels over the object's own bounding box with the writer saying so, because SVG 1.1 has no mesh element and SVG 2's was never shipped — the answer the plasma already gives, in `objectBoundingBox` units rather than a tile's; Square a radial approximation plus `data-kind` and `data-axis`, §13.9's bargain; EPS the first colour naming the kind, since this writer emits ShadingType 2 and 3 and a patch would want 4 or 6. What §7.14 still does not do is #7's Spread and #14's Reset Path, which were never in for any fill type
- [x] Vector pattern library (brick, tile, dot, screen, line, hatch) with scale, spacing, rotation, recolour; custom patterns from drawn shapes (p. 106) — eighteen patterns in the guide's six families, the §7.14 row's Scale, Spacing, Rotation and the two Recolour swatches, the Swatch panel's Vector gallery over a category drop-down, and Add making a pattern out of whatever is selected. A pattern is **geometry**, like a brush, which is what gets it a crisp edge at 800% and a real `<pattern>` of paths in the SVG rather than a stretched bitmap. The one thing it does differently from a brush is carry its definition **in the paint** instead of naming one in a library (FORMATS §13.11): the four knobs are per object, so a shared tile would have been copied on the first edit — and a paint that carries its tile is a paint the canvas, the exports, the printer and the thumbnails all render with no pattern-specific code at all. The tile is drawn with its eight neighbours so a hatch is a continuous line and not a row of dashes, and it is anchored to the object's local origin so reshaping a node does not slide the pattern under it. **EPS writes the ink colour and warns**, because this writer emits no PostScript tiling pattern (FORMATS §13.12)
- [x] Line properties: weight, dash pattern, caps, joins, mitre, arrowheads, calligraphic, line brush (p. 97) — weight (in points), hairline, 8 dash patterns, caps, joins, mitre, 12 arrowheads and stroke alignment are in and driven by the Line panel, and so now are **calligraphic and the line brush**: Line Style ▸ Calligraphic is a flat nib held at a fixed angle and ▸ Edge Effect a deckle, both of them §D's brush engine with a name attached, and ▸ Brush Stroke takes whatever the Brush tool is holding (FORMATS §30.7). The three pen styles clear the brush again, because a line style is a choice between seven and not a pile of them. **Double** was the last one still open and is in now, with the guide's double line options behind §10.3's one `Style variations` drop-down (g. 99). It was never the brush engine's to do — two parallel strokes is not one brushed one, and no nib makes two of anything — so it is its own geometry: the pair is the band between half the gap and half the gap plus the width, which is one stroker pass with another taken back out of it, exact on a closed outline where offsetting the curve would fold on itself at every concave corner (FORMATS §30.11). The inner pass comes out **reversed under a winding rule** rather than by `subtracted()`, which is the one subtlety worth naming here: `subtracted()` returns an even-odd path and `Svg.cpp` writes `fill-rule: nonzero` for stroke ink, so the subtracting version drew two strokes on the canvas and exported one filled slab — caught by the fill-rule assertion in the engine case below, which is why that case asserts both the rule and the gap. The gap rides on `Doc::Stroke` as a **multiple of the width**, like a dash pattern and for the same reason, so a double hairline and a double 12pt rule are the same style; and the ink comes out of `Scene::strokeInk`, so the canvas, the SVG, the EPS, the PDF, the printer, the painted bounds and the hit test needed no edit between them. Its ends are butted whatever the Cap radio says, and Dash and Double clear each other — both stated rather than discovered. **The same style on §7.26 #8's connector row was a defect and not a gap**: it wrote `dash = {1, 1}`, one on and one off, which is a *dotted* line under a control labelled Double, and the row read the style back by guessing from the dash array so the round trip agreed with itself and was wrong. A connector is derived geometry, so its Double is built where its Dash already was (`Measure::ribbon`) and the row now sets and reads the gap. Evidence is `EngineTest::doubleIsTwoParallelStrokesWithAnEmptyGapBetweenThem`, `EngineTest::aDoubleLineIsOneInkAndItSurvivesTheFileAndAClosedOutline` and `ShellTest::theDoubleLineStyleDrawsTwoStrokesOnTheRowAndThePanelAlike`
- [x] Opacity per object and per fill stop; transparency gradients (p. 107, 110) — one mechanism, not two: a transparency gradient is a gradient whose stops carry alpha (FORMATS §13.2). Per-*stop selection* is not in; Level applies to the paint
- [x] **Bitmap** transparency (p. 107, 110) — the other half of p. 107's sentence, and the half that was a **live control doing nothing**: the Transparency panel's Category radio had a Bitmap member, it was connected, and what it did was say "not implemented yet" in the hint bar once you had clicked it. That is why it was invisible to `ShellTest::theInertPanelControlsAreTheOnesWeSaidTheyAre`, whose Transparency list was `{}` and still is — the census counts controls nobody wired, and this one was wired. The first thing this box buys is therefore a second census, `noWiredPanelControlAdmitsItDoesNothing`, which clicks every radio member of the four appearance panels and fails if the window admits the click did nothing; and a rule that an honestly-missing control says so in its **tooltip**, where a person looks before using it, not in a hint that appears afterwards. The feature itself needed **a new field on `Doc::Node`**, and the decision worth recording is why the ramp did not move onto it (FORMATS §13.18). §13.2's "transparency is the same object as colour" is genuinely elegant and genuinely exhausted by a *ramp*: a bitmap alpha field does not fold into two stops, there is no colour it is a ramp of, and it applies to the stroke, the picture and the group as much as to the fill. Migrating the ramp too would have meant a second alpha source for `Paint::brush`, the SVG gradient writer, the EPS fallback, `Blend.cpp`'s per-stop interpolation and §I's `Transparency` easing attribute — a large diff that changes nothing you can see — *and* would have made §13.2 false while the thing it describes carried on working. So two shapes, two places, each said out loud; the one cost is that an object can wear both, which is why Remove clears both. The field is a **`Doc::Bitmap`**, the same type a bitmap fill and a photo brush carry, because a mask asks their three questions — which pixels, at what scale, turned how far — and §7.15 #8 and #9 *are* `scale` and `rotation`; the pixels go into `Document::assets` by content-addressed key, so a photograph used as a fill and as a mask is one asset and one decode, and the mask gallery is the bitmap texture library **read as luminance** rather than a second library with the same six generators in it. What separates this from the blend mode next door is that it **does not need the backdrop**: a mask is a function of the object alone, so it wants the per-object layer and nothing page-wide — the third reason `Scene::paintOne` takes the `paintEffects` path, and the layer-too-big fallback clears all three. The ordering is a real choice and it is `opacity`'s, which was already written down three lines away: **after** the effect stack, so the object fades with its shadow rather than casting a shadow of the faded object — and the SVG export gets the same order by nesting the mask group outside the filter group rather than by coincidence. The field rasterises through `Paint::brush`'s own brush, so a mask and a fill of one texture tile on one grid by construction; pixels that will not resolve mean **no mask**, not the paint's fallback grey. `.jai` writes `transparency` with the same `bitmapJson` a fill does, omits it when absent, and **warns** on a mask with no asset key — where a fill merely falls back to its colour, because a mask has nothing to fall back to. Each export has a stated answer: canvas, PNG and thumbnails are exact; **PDF flattens**, because Qt's writer has no soft mask and publishing at full opacity is worse; **SVG carries it** as a `<mask>` over the object filled with the texture's own `<pattern>`, so the ink underneath stays a real SVG paint and only the mask is pixels; **EPS drops it and says so**. §7.15's row is wired for #1, #7, #8, #9 and #10, and its controls **2–6 are the gradient half and are not** — no stop selection, no `spread` on `Doc::Paint`, and the row and the panel disagree about whether a "level" is transparency or opacity, which is a decision and not an oversight. The spec's own rule that those five disable when the type is Bitmap is implemented and asserted. Driven by `EngineTest::aBitmapTransparencyMaskMultipliesTheObjectsOwnAlpha`, `EngineTest::aBitmapTransparencyMaskIsAppliedAfterTheEffectStack`, `EngineTest::aBitmapTransparencyMaskSurvivesASaveAndEachExportSaysWhatItDid`, `ShellTest::theTransparencyPanelsBitmapCategoryMasksTheSelection`, `ShellTest::theTransparencyRowMasksTheSelectionAndObeysItsOwnDisableRule` and `ShellTest::noWiredPanelControlAdmitsItDoesNothing`
- [x] Blend modes: the Colour tab's drop-down, blending overlapping object colours (p. 97) — **this line is new, and it is new because the feature was missing from a chapter that had no box for it.** The guide names a Blend Mode drop-down on the Colour tab and sends the reader to DrawPlus Help for the list, so the control was built from the spec, left unwired, and told to say "not implemented yet" — which is honest and is also how a whole feature stayed invisible to a checklist that counts boxes. All sixteen are in and driven (FORMATS §13.17). The decision worth recording is **why none of them is `QPainter::setCompositionMode`**, which is the obvious implementation and is wrong three times over. Qt has a composition mode for **eleven** of the sixteen and none for **Hue, Saturation, Colour and Luminosity** — those four are *non-separable*, reading all three channels of both colours at once, so there is no per-channel operator to expose; a drop-down listing four modes that silently did nothing is the defect this card exists to fix, not a smaller version of it. A mode set on the *painter* composites every draw call separately, and an object is at least two of them, so an inside-aligned stroke would blend against its own fill and call that the backdrop. And a group has to composite **as a unit**, or its mode applies once per child and the picture depends on how things happen to be nested rather than on what you can see. So a blended object goes through the **same off-screen layer §H's effect stack already uses**, because both need the same thing — the object as finished pixels, separate from the page, before it meets the page — and the layer is what makes "the object" a thing there is one of. The backdrop is the part with a cost: `CanvasView::paintEvent` paints straight onto the widget and a widget cannot be read back, so `Scene::paintPage` asks `blendsAnywhere()` and composes the artwork into a readable surface **only when the drawing actually blends**, which is what keeps the plain path plain and the old byte-identical-with-culling-off guarantee intact. That surface starts **transparent rather than paper-coloured**, stated with its reason: `paintArtwork` is artwork only, the page fill is a different step of the frame, and a PNG exported on a transparent background has no paper to blend with either — Screen against white and Screen against nothing are not the same picture, and the two must not disagree. All sixteen formulas live in one pure function on two premultiplied pixels, including Normal, so there is no seam between the eleven Qt would have done and the five it would not, and `tst_engine` checks each against numbers worked by hand — sixteen formulas is sixteen chances to transpose a term and a wrong one is a wash of colour rather than anything that looks like a bug. `.jai` writes the mode **by name** and omits Normal, so a seventeenth mode cannot renumber the sixteen already in files, and an unknown name opens as Normal *and warns*. **The stated gap is export:** PDF and SVG both have blend-mode syntax and neither writer emits it yet, so a blended drawing published to either is flattened to Normal — which is why this box describes it rather than leaving it to be found. Driven by `EngineTest::everyBlendModeCompositesTheWayTheSpecificationSays`, `EngineTest::aBlendModeSurvivesASaveAndReopen` and `ShellTest::theBlendModeDropDownCompositesTheSelection`
- [x] Colour panel models: HSL wheel, HSL box, HSL sliders, RGB sliders, RGB hex, CMYK sliders, tinting
- [x] Swatch panel: document palette, standard palettes, themed palettes, custom swatches — the document palette is computed from the drawing, and **palettes of your own are now a thing that exists**: the panel menu's five commands (New Palette, Duplicate, Import…, Export…, Palette Manager…) all run. That row was inert for one load-bearing reason rather than five — "My Palette", the list the Add/Delete buttons manage, was a `QVector<QColor>` on the panel object, so it was in neither the document nor the preferences and **died with the window**. So the work was deciding *where a palette lives* before wiring anything: it rides in the **document** (FORMATS §40.1), which is where `styles`, `stencils`, `brushes`, `profiles`, `patterns` and `designs` already ride — and §36.4 is the deciding precedent, because My Designs took that side *against* g. 53's own "made available in any DrawPlus drawing". The other half of g. 93–94's sentence is then carried by **Export…/Import…**, an explicit move you can see instead of hidden per-machine state. A palette holds `Doc::Paint` and not `QColor`, so a gradient or a §7.14 bitmap fill is as much a swatch as a colour — and `collectAssets` counts a bitmap swatch as the reference it is (§40.2), on the terms a style's fill and a photo brush are already counted. Import and Export are a `.jai` either way, a palette library being a drawing that carries only palettes, so there is **no new format and nothing of anybody else's** read or written (`docs/CLEAN-ROOM.md`); the one asymmetry with Import Styles is stated — a drawing carrying no palettes still has *colours*, which are a palette, so they come in under the file's name. `Palette Manager…` is the window's, beside `Style Manager…`, because a panel does not open a window of its own, and **Rename** — the dead third of the Add/Delete/Rename row — finally means something now that a palette has a name worth renaming. Evidence is `ShellTest::thePaletteMenuMakesPalettesThatOutliveTheWindow` (all five commands, Add through undo, the drop-down's category headings, the `.jai` round trip) and `EngineTest::aPaletteOfYourOwnRidesInTheDocumentAndKeepsItsPixels`
- [x] Brush tool and Brushes panel: natural-media and photo-quality spray brushes, categories, My Brushes (p. 56) — the engine, **thirty-two** built-in brushes in six categories, the §7.16 row (category, gallery, line colour, width, opacity, smoothness, and now #8's Repeat), the panel's category/search/gallery/Add/Delete, and My Brushes carried in the document are all in and driven. A brush is a **nib and a rhythm**, not a bitmap (FORMATS §30.1), and the ink is one filled path — so the canvas, the SVG, the EPS, the PDF, hit-testing and the gallery thumbnail all read one definition. **Photo brushes** were the one name left on this line and were the last of §D: a photo brush stamps a bitmap, which is the thing this engine was built not to do, so the work was deciding **where that exception lives** rather than bolting a second ink pipeline on beside the first (FORMATS §30.10). It lives in the **paint**, and it is one compositing step. `Brushes::outline()` did not change: a photo brush's ink is the same single filled path, so all four of the things that bought — one object in every writer, a `contains()` for hit-testing, a gradient that applies across the whole stroke, one definition every consumer reads — are still bought. What is added is that the stroke's own paint is laid over that one path and then **kept only where the photo has tone**. §7.16 #3's own Notes cell is what forces that shape: *"photo brushes recolour too"* means the line colour is still the colour, so the bitmap cannot be the picture — it is the ink's **tone**, white with an alpha channel. Recolour then costs nothing instead of being a toggle, a gradient-filled photo brush stroke still ramps across the whole stroke, and the image the canvas composites is a legal SVG luminance mask with no second encoding. **The "asset by id or inline" question was answered once, not twice**: `BrushDef::photo` is the same `Doc::Bitmap` a bitmap fill carries, so a photograph used as a picture, as a fill and as a brush is one asset and one decode (§13.13). The reuse's cost is stated — a brush stroke's `scale` is its width and its `rotation` is its tangent, so two of the seven fields are the stroke's to supply. The six built-ins carry no asset at all: their pixels are **generators** keyed by name, reading the same `Plasma::at` field the bitmap textures read, so every one tiles along a stroke without a seam by construction, nothing is shipped, and `docs/THIRD-PARTY.md` gains nothing because a generator is code (`docs/CLEAN-ROOM.md`). §7.16 #8's `Repeat` has its bitmap: Stretch, Repeat and Repeat to fit map the photo **along the spine**, cut into chords that end wherever the curve has turned three more degrees or a copy of the photo does, so the photo follows the arc instead of being a texture pasted over a bounding box — and a photo brush stroke ends up costing about what an ordinary brush stroke costs, measured and pinned as a ratio rather than left to be discovered. It rides on `Doc::Stroke` beside `profile` rather than on `BrushDef` beside `taper`, which is §35.3's distinction applied again — how long the stroke is decides how the photo falls along it, where the photo is the same on every stroke drawn with that brush — and the row's drop-down is live only while the tool holds a brush that has a bitmap to map, saying why when it does not. **Each export gets a stated answer and not a silent approximation**: the canvas, the printer and PNG are exact and build the tone at the resolution it is about to be drawn at; the PDF needed nothing, because it goes through `Scene`; **SVG** writes the tone as a `<mask>` of pixels at 2× document resolution *and keeps the ink path's real `fill`*, so only the tone is pixels and a gradient stays a vector gradient; **EPS** writes the flat ribbon in the stroke's colour and names what it lost, which is the answer it already gives a bitmap and a plasma fill, because PostScript fills a path with a colour. A photo brush whose pixels will not resolve paints as a plain ribbon, the same degradation §13.13 gives a bitmap fill whose asset has gone. **The brush editor was the one thing still named here as missing, and it is in now.** Serif shot 1,046 words on it — *Create your own brushes in Serif DrawPlus*, the longest DrawPlus tutorial in the index after the X8 Quick Start — and until this pass the shortfall was exactly stated: pointing a brush at your own photograph was a format and `collectAssets` capability with **no door into it from the UI**, which is the worst shape a gap can take, because nothing on screen says the capability is there at all. The door is a dialog on the gallery's double-click and on its right-click ▸ Add Stroke Brush… / Add Spray… (g. 56's own gesture), and what it writes is a `Doc::BrushDef` like any other — the renderer, both vector exporters, the printer, hit-testing and the gallery cell were **not edited** to know an editor exists (FORMATS §30.12). Eight fields are new and each is placed rather than piled on. The **margin trim** is a crop of the source rectangle `tone()` samples, so the pixels stay in `assets` exactly as they were exported and the trim stays re-editable with no second encoding of the same artwork. The **three parts** are the brush's, because the dividers cut the *source image*, while stretch-versus-tile stayed on the stroke exactly where §30.10 argued it belongs: `tone()` now builds an explicit list of runs — the head once, the body per `Stroke::brushRepeat`, the tail once — because "where is the next join" has three answers now and one list is easier to be right about than three cases in a condition. **Minimum pressure sensitivity** is a floor under §C's profile and not a remap of it, so a very light stroke becomes visible and the far end of a Taper Both stroke is the width it always was. **Horizontal jitter** is `scatter`'s displacement taken along the stroke instead of across it, drawing from a new hash channel so every brush drawn before it is bit-identical, and it is in `reach()` because a stamp slid off the last point of the spine is ink outside the spine's own bounding box. And **opacity** is one number over the one path and emphatically **not** per-stamp alpha — §30.2 rejected that and still does, so all four of its purchases survive; `Brushes::inkOpacity()` is read by `Scene`, multiplied into the SVG's `fill-opacity`, and **declared dropped** by the EPS writer, because PostScript has no alpha. `BrushDef::repeat` is the one field that looks like a duplicate and is not: it is the mapping a stroke is *given* when the brush is applied, a default in the sense `Brushes::defaultName()` is one, and nothing renders from it. The file writes each of the eight only when it is not the default, so **a duplicate of a built-in writes the bytes it wrote before this pass** — and §30.8's Add deliberately keeps its old meaning beside the editor, because "duplicate the one in hand" is what a button can say and "make a brush" is not. Two costs are stated rather than hidden: there is **no category control**, because `Brushes::available()` overwrites that field and §10.3's categories are the spec's eight, so g. 56's new-category command needs a category list in the document and is a card of its own; and there is **one dialog where Serif has two**, because both of them edit the same `BrushDef` and a second would be a second place for the same controls to drift. Evidence is `EngineTest::aBrushYouMadeRoundTripsEveryFieldTheEditorWrites` (the eight through `.jai` both ways, the pixels entering the asset store in the same undo entry as the brush, and a built-in's duplicate writing none of the eight), `EngineTest::theEditorsControlsEachChangeExactlyOneThing` (the trim closing the gaps between copies, a three-part brush laying exactly one head and one tail where a one-piece Repeat lays several of each, the pressure floor being a floor, the along-stroke jitter moving stamps along and not across, the opacity) and `ShellTest::theBrushEditorMakesABrushFromArtworkAndTheGalleryOpensIt` (right-click ▸ Add Stroke Brush…, Browse… through the window's own chooser, the double-click re-opening the brush with the dividers it was made with, one undo entry for brush and artwork together, and a built-in's name refused rather than silently taken). Evidence for the photo-brush half above is `EngineTest::everyPhotoBrushCarriesItsOwnPixelsAndTheInkIsStillOnePath` (the library, determinism, the periodic-along-the-stroke rule, the three mappings, the no-pixels fallback), `EngineTest::aPhotoBrushRendersAtAnyZoomHitTestsAndEachExportSaysWhatItDid` (100% and 400%, recolour, a gradient across the stroke, hit-testing, PNG/SVG/EPS/PDF, `.jai` both ways, and a My Brushes photo surviving `collectAssets`) and `ShellTest::aPhotoBrushPaintsPixelsAndTheRowsRepeatIsLiveOnlyForOne`
- [x] Flood tool: colour the area enclosed by intersecting curves, and the result is a real closed shape (p. 38, §7.13) — the one tool in §D that works on **pixels** rather than on geometry, because it has to: two curves that merely cross have no intersection point in the model, and the area between four overhanging bars is not a path anybody drew. So a flood looks at the page through the *same scene walk* as the screen and the PNG export (FORMATS §9), floods outwards from the click while the pixels stay within #1's Tolerance **of the one under the pointer** — not of their own neighbour, which creeps across a gradient until the whole page is flooded — grows or shrinks the result by #3's Inflate/Deflate on a chamfer distance transform, and then traces its boundary with **AutoTrace's own steps 2 to 4** (`Trace::traceRegion`, FORMATS §17), which is why what lands on the page is a closed curve with nodes a human would have drawn rather than a mask. #2's **Feature Size is a sampling rate, not a smoothing dial**, which is what makes the guide's "a smaller value ensures an accurately shaped flood" true in both of its senses at once: the grid decides how finely the boundary is measured *and* the smallest gap that can still stop the flood escaping. The flood goes in at the **bottom** of the layer where every other create goes on top, and that is Inflate's doing rather than a preference — #3 is specified as the way to "ensure there are no gaps", which means growing the shape *under* the ink that bounded it (FORMATS §13.15). #9's **Clean Curves is the Node tool's own command**, not a second simplifier, run at the Feature Size the flood was measured at; #4's Sample is the same document with the other layers switched off, so it cannot disagree with the canvas about what is visible; and #5 and #6 are the current Fill swatch and its alpha, which is where a gradient's own opacity already lives (FORMATS §13.2). Nothing in the file format is new: a flood **is** a path node from the moment it exists, so `.jai`, SVG, EPS, PNG, the printer and the Node tool all needed no flood-specific code at all. What is not in: the result is one region per click, so flooding the noughts and the crosses of g. 39 is a click each rather than one gesture
- [x] Graphic styles panel, applied and detached, with Bevel & Emboss control (p. 126) — the panel, the eight §10.3 categories over a subcategory, the gallery on a neutral preview shape, both sliders, Detach Style and Format ▸ Graphic Style ▸ are all in and driven, which is what §H's own box for this records. **Style Manager…** (§10.3's panel menu) is in as well: My Styles in a table with the name and subcategory edited in place, Duplicate, Delete, Move Up/Down, and Import…/Export…, all applied in one go on OK so a dialogful of edits is one undo entry and Cancel leaves nothing behind. A style is still a *recipe, not a link* (FORMATS §20): applying one writes its fill, stroke and effects onto the object and records only a label, so there is nothing for an edited style to **update live** through. That trade is deliberate — it is what makes Detach Style a one-field edit, and what makes a drawing from a build with a different style library still open right — and the Manager pays for it in the open rather than by growing a link: **Re-apply** is a tick per row that writes the style back over every object wearing its name, an explicit and undoable command standing exactly where "update live" would have been. A rename reaches the objects, because that label is the whole of what the link ever is; a delete leaves every pixel and drops the name, which is what Detach Style already promises. Import and Export are a `.jai` either way — a style library is a drawing that happens to carry only styles, so there is no second format to keep in step

## E. Objects, layers, pages `P4`

- [x] Copy/paste/cut/delete, paste in place, paste format (p. 66) — Paste Special is not in
- [x] Resize with/without proportion, scale line weights and effects option (p. 67) — the effects half landed with §H; Scale effects divides the stack's length parameters back out (FORMATS §19.5)
- [x] Rotate, shear, flip; proportional multi-object transform (p. 68, 73) — shear is x-shear only; see `docs/FORMATS.md` §14.3. **The "proportional multi-object transform" half is Smart Sizing, and this box was ticked for two phases with nothing behind it** (JAN-800/JAN-621): the control was in UI-SPEC three times, in the icon map, and in the hint map — with a hint that described Smart *Shapes* — while `grep -rin 'smart.\?siz' app/src` found nothing. It is in now: the gesture's change applied per object about that object's own box rather than once about the selection's, so a flow chart gets bigger without being re-laid out, with `Alt` as the momentary way in and `Ctrl` moving the fixed point to each object's own centre for resizing only (FORMATS §14.3). What is still out is g. 68's **key object** — the proportions come off the selection frame, and picking a nested object to drag by instead needs a second handle frame. Evidence is `ShellTest::smartSizingResizesTheObjectsAndLeavesTheLayoutAlone` and `smartSizingRotatesAndShearsEachObjectAboutItsOwnCentre`
- [x] Group / ungroup / enter group
- [x] Align and distribute panel (p. 81)
- [x] Z-order: front/back/forward/backward (p. 82)
- [x] Layers panel: add, reorder, lock, hide, rename, move objects between layers (p. 83) — reorder is from the panel menu, not by drag
- [x] Multi-page documents, add/delete/reorder pages, master pages (p. 22) —
      **Page Manager is in** (FORMATS §14.8), which is the one thing this line
      used to say was missing: the panel's `Page Manager…` opens the two tabs the
      guide names, Insert Page and Delete Page, and each is three controls and no
      more because those two sentences in the guide ask for three. What makes the
      dialog worth having rather than a loop over the panel's own Add button is
      that `Editor::insertPages` and `Editor::deletePages` are **one undo entry
      for the whole run** — nine `addPage` calls would be nine presses to undo a
      mistyped "insert 9". It answers with a plan and edits nothing itself, the
      arrangement GridSpacingDialog and DrawingScaleDialog already have, so
      Cancel leaves nothing behind; it works on `activeList()`, so it manages
      master pages when the panel is showing masters with no second code path;
      and the guide's delete control, read literally, cannot reach page 1 — it
      names "the page after which pages should be deleted" — so the picker begins
      with the start of the drawing, which is the same sentence with an empty
      left-hand side. Driven by
      `ShellTest::pageManagerInsertsAndDeletesPagesInOneUndoEntry`. P4's own
      acceptance line is a case rather than a claim as well:
      `EngineTest::aTenPageSixLayerDrawingRoundTripsAndExportsPageByPage` takes
      ten pages of six layers each — one hidden and one locked per page —
      through `.jai` and back identical, then exports each page on its own and
      checks every layer's ink landed, and that the hidden layer's did not
- [x] Arrange panel, Transform panel with numeric X/Y/W/H/rotation/shear

## F. Text `P4`

- [x] Artistic text and frame text; on-canvas editing (p. 60)
- [x] Character and paragraph controls; font list with previews, and
      **OpenType features (§7.28 #7)** — the menu lists the features the font
      under the caret actually offers, found by asking the face rather than
      from a fixed list, and says which face came up empty rather than opening
      empty (JAN-780, ported from PAGEdesigner's §E). The two rows' only
      remaining inert control is Wrap around objects, which the DrawPlus X8
      guide does not mention at all
- [x] Fit text to a path (p. 63) — a selected curve, or one of four presets
- [x] Flow text in a shape, linked frames, overflow indicator — linked frames
      and the badge were already in and driven; **shape text** was the name
      left on this line and is the guide's own third kind of text (p. 61),
      where "shape and flow contribute to the overall layout". Its door is the
      one the guide gives and not a new control, because there is none to
      copy: take an existing shape, pick the Artistic Text tool, click it and
      type. The decision behind it was **who owns the geometry**. Fit Text to a
      Path *consumes* its curve — a baseline is not artwork — and doing that
      here would delete the shape the reader is supposed to see, while copying
      its outline into the text node would be two geometries to keep in step.
      So `TextBody::shape` is **the container's id**, and the outline is mapped
      into the text's own space through both world transforms on every layout
      with nothing cached (FORMATS §15.8). Four behaviours then cost nothing
      and cannot go stale: **editing the shape reflows the text** — a node
      drag, a resize, a boolean, Convert to Curves, all of them, because they
      all change the one outline the layout reads; **moving the shape moves the
      text**; **deleting the shape does not delete the text**, which degrades
      to a frame of the `w × h` the container was measured into, and `.jai`
      drops a container that does not resolve and says so, the same treatment a
      chain link gets; and **nothing downstream needed a shape-text case** — a
      text node's outline is still its glyphs, so the fill, the gradient, the
      stroke, the effects, Convert to Curves, SVG's real `<text>`, EPS, PDF,
      the printer and hit-testing are the code they already were. The line
      breaking is a **scanline**: the crossings of a horizontal line against
      the flattened outline, paired by the path's own fill rule, intersected
      over rows two pixels apart across the *whole* line's band — so an
      ascender cannot leave the shape — and the widest run of what survives is
      that line's measure, which `QTextLine::setLineWidth` then breaks to. **A
      band too narrow to set a word in is skipped and the text drops a quarter
      line**, which is the whole of "flow": it is what pours a paragraph into a
      triangle instead of stopping at its apex. Overflow and the chain are the
      frame's, unchanged — a shape says so with §12.4's badge at its outline's
      bottom-right, and Link Frames chains a shape to a frame either way,
      which is p. 62's own "overflowed shape text". The costs are stated
      rather than discovered: the band's height is the paragraph's **tallest**
      font (the measure has to be decided before the line is broken, so it errs
      narrow), it is the **widest** run and not every run (text does not split
      round a hole), and vertical alignment and Grow frame stay frame controls
      because moving a block inside an outline moves every line into a band of
      a different width and growing a container would be an edit to somebody
      else's object — Shrink to fit works. A pointer click that lands on the
      words picks up the **container**, since moving the satellite alone would
      move nothing; Alt+click still picks the exact object. Evidence is
      `EngineTest::textFlowedInAShapeStaysInsideItAndReflowsWithIt` (every
      line's ink inside the outline, the apex skipped, each line further left
      than the last, reflow on a node edit and on a move, the container intact,
      a duplicated pair staying a pair, Shrink to fit),
      `EngineTest::shapeTextOverflowsIntoALinkedFrameAndSurvivesItsShape`
      (the badge's condition, the chain with nothing lost or repeated, and the
      deleted container) and
      `ShellTest::theTextToolPoursTextIntoTheShapeItIsClickedOn` (the guide's
      door, re-entering the same text, the pointer redirect, and the words
      travelling with the shape)
- [x] Text as curves; text with fills, strokes, effects, contours — all four,
      and for one reason: a text object's outline *is* a path (FORMATS §15.3),
      so the effect stack, the gradient fill, the aligned stroke and
      Tools ▸ Create Contour… are the same code they are for any other shape
      rather than four text-shaped special cases

## G. Pictures and raster `P5`

- [x] Import pictures, linked or embedded (p. 114)
- [x] Cutout — background removal with keep/remove brushes and edge feather (p. 115) — keep/remove brushes, the mask, undo and the vector-cropped output, and now the **Feather** slider as well: a hard mask is two values with nothing between them and a feathered one is a ramp across the boundary, which is what `EngineTest::theCutoutFeatherTurnsTheMaskEdgeIntoARamp` counts and what the studio's own slider is driven to produce in `ShellTest::theCutoutStudioRemovesTheBackground`. Below one pixel the slider's bottom end is the hard mask exactly rather than a blur of half a pixel
- [x] Photo Filters: non-destructive filter stack incl. Vibrance, Split Tone, Tilt Shift, Clarity, vignette with position/size, gradient-mask blending, clone brush (p. 118) — the whole stack, and the **clone brush** is in with it. It is the one surprise in the chapter: g. 121 lists it as a *retouch* tool and retouching normally edits pixels, but here it is a list of dabs stored over the original bytes exactly as the crop, the cutout and the filters are (FORMATS §16.5) — so the photograph is untouched byte for byte, the dabs are undoable, and a clone painted last week is still editable and still removable after a reopen. Every dab samples the unretouched source, which is stated with its reason rather than left to be discovered. **Red-eye and Spot-repair are in too**, which makes g. 121's retouching complete at exactly the three tools it names, and both are the same bargain: a `Doc::RetouchDab` is a kind, a point, a radius and a strength, replayed by `Raster::applyRetouch` straight after the clone dabs, so the photograph stays untouched byte for byte and a retouch from last week is still removable. Red-eye **only touches pixels that are actually red** — it asks whether red dominates both other channels by a margin before pulling it down to their average — and that test is what makes a one-click tool usable, because a brush that desaturated everything it covered would take the eyelashes with the pupil; a dab that finds no red says so rather than looking as if it worked. Spot-repair **fills from the ring around the dab**, which is the honest description of removing a blemish and is why there is no source to pick: the "from" of a spot repair is the neighbourhood, and that is the whole difference between it and the clone brush. These two sample the *running* image where a clone dab samples the snapshot, and §16.5 states why that is a decision and not an inconsistency. Driven by `EngineTest::theCloneBrushCopiesPixelsAndIsStoredAsDabs`, `EngineTest::redEyeAndSpotRepairAreStoredAsDabsAndTouchOnlyWhatTheyShould` and `ShellTest::theCloneBrushRetouchesAndStaysEditableAfterAReopen`
- [x] AutoTrace: bitmap to editable vectors, with tracing presets (p. 121)
- [x] Pressure panel + graphics-tablet pressure and tilt; simulated pressure
      profiles (p. 58) — all three. The simulated profiles came in with §C and
      so did the tablet's pressure; what this box owed was its own name, and
      the **Pressure panel** is now wired end to end: the Profile drop with a
      preview of each curve's ink, a chart whose every sample is draggable,
      Min / Max width, Save and Delete profile, and the Tablet input and Tilt
      toggles (UI-SPEC §10.3) — nothing in it is inert, which
      `ShellTest::thePressurePanelReshapesAProfileAndSavesItIntoTheDocument`
      asserts as a number rather than a vibe.
      Two decisions are worth reading the paragraph for. **A built-in cannot be
      edited**, because it is a row in a table in `Pressure.cpp` — so dragging a
      preset's chart saves a profile of the same name into the document, and
      `Pressure::resolve` prefers the document's, which is what makes the drag
      live and makes Delete profile put the preset back (FORMATS §35.1). And
      **My Profiles rides in the document** beside My Brushes, for the same
      load-bearing reason: `Stroke::profile` is a name, so a drawing that
      travelled without its profiles would arrive drawn with an even pen.
      **Tilt**, which had nothing behind it at all, is now read off
      `QTabletEvent`'s two tilt axes as one lean and widens the stroke on top of
      what pressure does — off by default, because several styluses report a
      constant tilt and would otherwise scale every stroke by a factor nobody
      asked for
      **And the calibration pass is in now** (JAN-802). It was the one thing in
      this chapter with no code at all behind it — `grep -rilE 'calibrat'
      app/src` answered with a comment about colour — and its absence had a
      shape: a tablet does not hand out the whole 0..1 range, so a stylus whose
      hardest press reads 0.70 drew a middling line and the only knob within
      reach was the response curve, which cannot fix it, because bending a
      curve that never reaches 1 still never reaches 1. The Tablet page of the
      Preferences dialog now carries **Lightest / Heaviest the pen reports** as
      whole percentages, a **test pad** that says what it heard, and **Use this
      range** / **Start again**. Three decisions are worth the paragraph. The
      two numbers are the setting and the **pad only fills them in**, so the
      page is fully operable with no stylus plugged in — which matters here
      more than on most pages, because the machine a drawing is set up on is
      not always the machine it is drawn on. `Prefs::calibrate` is applied at
      the **single point a raw reading enters the build**
      (`CanvasView::tabletEvent`), so the stroke's mean, its width and the hint
      that says what pressure it was drawn at are all in calibrated terms and
      exactly one line in the application knows what a raw reading is — a test
      or a panel that supplies its own 0..1 figure therefore cannot be
      calibrated twice. And the default is the **identity**, so a device that
      does report the whole range is calibrated correctly by having never been
      calibrated and no drawing made before this changes by a pixel. Evidence
      is `EngineTest::pressureMapsLightAndHeavyEitherSideOfTheWidthYouSet`
      (the mapping, both ends, the clamp, and a degenerate range that cannot
      turn the pen off) and
      `ShellTest::theTabletPageCalibratesTheRangeThePenActuallyReports`, which
      drives the page and then draws with **synthesised `QTabletEvent`s** —
      the only way to exercise the half that matters, since
      `setPenPressure()` takes an already-calibrated figure.
      What is **not** in is Serif's separate **Pressure Studio window** and its
      toolbar icon, declined with its reason in UI-SPEC §16.5: a fifth §13
      studio would hold no controls of its own — the curve editor is the
      Pressure panel's, the hardware toggles are the Pressure panel's, the
      calibration is the Tablet page's — so it would be a third home for
      settings that already have two. The cost is stated rather than hidden:
      there is no door labelled "Pressure Studio", and someone following
      `3eW5D3oq1xs` will not find one

## H. Effects `P6`

- [x] 2D filter effects: drop shadow (incl. contoured/variable intensity), inner shadow, glow, bevel, emboss, blur, feather (with cutoff and directional/gradient feather), outline, colour fill, reflection with ripple, Trail (p. 128)
- [x] 3D filter effects: lighting, bevel profiles, texture, pattern depth (p. 129) — one `3D` effect carries all four, because they are four knobs on one shaded height map (FORMATS §19.2). The texture is procedural noise; g. 129's texture *library* is not in
- [x] Effects are a live, re-editable, reorderable stack per object — the Filter Effects dialog, §7.31's row and Format ▸ Filter Effects…, all driven end to end
- [x] Graphic styles: the eight §10.3 categories, the gallery, Add Style from Selection, Detach Style, Format ▸ Graphic Style ▸, and the Style Manager with its Re-apply — see §D's box for why Re-apply is what stands where "update live" would have been
- [x] Blends between two objects, step count and ramp (p. 133) — the Blend tool's drag, §7.21's eight controls, Fit Blend to Curve and Release. The steps are **generated, not stored**: a blend is the two objects plus a settings field, so the step count is an edit to one integer and Release is the only thing that bakes (FORMATS §27). Two different shapes morph by arc-length resampling, which makes an in-between a **polyline** rather than a curve — stated in §27.3 with the reason. Fitted steps follow the curve's position and do not rotate to its tangent
- [x] The **Replicate tool**: rows and columns of copies with live spacing, re-editable (p. 70) — one of X8's own listed new features, and the row that carries it on §9's object bar could not be reached at all until now, because nothing in the build could *be* a replicate group. It is `Doc::Blend`'s shape with different arithmetic and deliberately not a third pattern (FORMATS §41): a group holding the one object being repeated plus a settings field, the copies **generated on the way to the screen and never stored**, and Release the only thing that bakes. That is what the guide's own claim for the tool asks for — "at any time, return to the replicated objects to add or remove copies" — which a one-off duplicate satisfies in no reading. Four decisions are stated with their reasons rather than left in the arithmetic. The spacing is the gap **between** neighbours and not the pitch, which is what makes §7.23's default of 0 abut the copies instead of stacking every one of them on the original ("controllable inter-object spacing" is the guide's phrase). The angle turns the **lattice** and not the copies, because the tool has one direction control and g. 71's flag is a grid of upright stars — turning each copy as well is §7.24's Clone Selection, a different feature on the same flyout. Cell (0,0) **is** the original, a real child with a real id, so a replication of one object is still a replication and the first boundary drag is an edit rather than a creation. And bounds are **computed, not generated**: `localBounds()` is asked on every hit-test and every paint and §7.23 allows 200 × 200, so generating 40 000 nodes to measure a rectangle would make bounds the most expensive call in the application — every offset is a convex combination of the four corner cells', so four rectangles bound the lattice *exactly* (FORMATS §41.2). g. 72's two modes are one gesture on one replication, so Mode is tool state and is not written to the file, and the two readings of the dragged boundary are **one equation solved for different unknowns**, which is what stops a drag in Replicate mode disagreeing with a drag in Spacing mode about where the last copy's far edge is. Release reads §7.23 #7's Group result and nothing else does, because until Release there is nothing to group or not group. Evidence is `EngineTest::aReplicationGeneratesItsCopiesAndReleaseBakesThem` and `ShellTest::theReplicateToolDragsOutCopiesAndTheRowAndBarEditThem`
- [x] Stencils panel (p. 136) — the Category drop-down, a gallery of sixteen stencils in four categories, Add from Selection and Delete, and Lift Stencil as a chip under the card on the canvas (g. 138) with g. 139's Ctrl. A stencil is **its own geometry**: the first subpath is the card and the rest are the openings, so the opening region is derived and never stored (FORMATS §28.1). Lifting is a `clip`, so it destroys nothing undo cannot restore. The library is ours — the guide names no stencils. The guide paints over a stencil with the Brush Tool, and §D's brush engine is now in, so that is literally what you do; to a card a brush stroke is an object above it like any other, which is why nothing in the stencil had to change for it
- [x] Instant 3D-style on-canvas manipulation; perspective and envelope/mesh warp — all three are in for **every object type**: a free four-corner perspective, a 4 × 4 Bézier envelope with seven presets, and Instant 3D as a centre grip you drag to turn the object in space, with Format ▸ Warp ▸ and §8's Warped object row. Nothing is baked — a warp is one field applied by `path()`, so Reset Warp restores exactly the artwork underneath it and a 45° turn costs four numbers (FORMATS §29). What this box stayed open for was the two types whose appearance is *not* one outline, and each has the mechanism its refusal said it would need. A **group**'s warp is threaded down to every child **conjugated** into that child's own space (FORMATS §29.10), which is what keeps the pen width, the gradient box, the clip and the hit test working in the units they already worked in — and makes a warped group inside a warped group one more level rather than a special case. A **picture**'s *pixels* go through the same mapping its frame does (§29.11): a quad warp is one textured quad, because a projective map is what texture-mapping is; an envelope is 24 × 24 cells with their seams closed by overlap. `Doc::warpSupported` is **gone** rather than relaxed, and the reader's drop-with-a-warning with it. One command still names the two, and it is about curves rather than warps: Convert Warp to Curves produces one `cmds` list, and there is nothing for a group's many outlines or a photograph's pixels to become, so it skips them and says so (§29.12). Found on the way: a warped **line** was ink-ed on its unwarped row, because the renderer's two-point shortcut went round the mapping every other type's outline went through

## I. Animation `P7`

- [x] Stopframe mode: Frames panel, onion skinning, frame duration, duplicate/insert frames (p. 143) — onion skinning draws the neighbours at a reducing opacity rather than tinting them red and green (FORMATS §21.10); it is chrome, so it never reaches the export
- [x] Keyframe mode: Storyboard panel, timeline, per-object keyframes, tweening, Easing panel with editable curves (p. 147) — the Storyboard and its keyframe strip, tweening with the per-object Tween toggle, and the Easing panel with a draggable envelope were already in and driven. What this box stayed open for was **per-object keyframes**, and `Node::keys` is them (FORMATS §21.11). Three decisions carry the whole feature. A key's `ms` is an **offset into the segment that leaves the keyframe it is stored on**, not a time on the document's clock — the framing easing already uses, and what keeps a key under the pose it was set for when some *other* keyframe's duration is edited. A key holds **only what tweens**, exactly `Doc::mixNode`'s list plus an easing map, and is not a node snapshot, so editing an object after keying it does not resurrect the body it had when the key was taken. And a key overrides the object's **own** attributes and nothing else: `Anim::keyed` computes the whole-segment blend first — which is the old code byte for byte for every unkeyed object — so a group's children still travel the full segment and a child with keys of its own recurses on the same clock rather than inheriting its parent's sub-segment. The keyframe at 0 and the next one at the segment's end are both implicit poses, which is why **one key is three poses**. `Anim::sampleTimes` is the export half and is not optional: the exporter samples the fps grid **plus every key**, because a key at 180ms on a 40ms grid otherwise lands between two frames and the pose is in the preview and not in the file. Two limits are stated rather than left to be discovered — a key in the **last** keyframe has no segment to leave, the same sentence §21.4 already says about easing, and there is no mode in which a canvas drag edits a key instead of the keyframe, so a detour is captured by moving the object, pressing Key Object, and moving it back (§21.10)
- [x] Presentation Camera: slide-by-slide pan/zoom, transitions, progressive and layer-by-layer reveals, preset slide layouts (p. 168) — the camera, the four transitions, and both progressive and layer-by-layer reveals were already in and driven; g. 169's **preset slide layouts** are what this box stayed open for and there are six of them, as `Templates::slideArray`. A slide is a camera over the drawing (FORMATS §21.6), so a layout is **a page big enough and a list of cameras** — there is no slide artwork to ship, and the greyed-out rectangles the guide tells you to design inside are the camera chrome the canvas already draws. Three array shapes at each of the two aspect ratios the guide names, **generated from one table** rather than written out six times, because the only difference between a 16:9 layout and its 4:3 twin is the camera's shape and two hand-written lists is how they come to disagree about everything else. They are filed under `Entry::category` so the Assistant groups them by ratio as one list with headings rather than growing a second list beside the first. The gutters between slides are left behind as guides: a slide's own edge is drawn for you, and where the *next* one begins is the thing you cannot see without one
- [x] Export animation: GIF, video, image sequence, sprite sheet (p. 151) — GIF (our own LZW encoder, checked by decoding our bytes with Qt's reader), the zero-padded image sequence and the sprite sheet with its JSON timings were already in; **video** is what this box stayed open for and it is in — MP4 (H.264) and WebM (VP9) through ffmpeg, four presets at two qualities each, at a CRF rather than a bitrate because these frames are flat vector artwork and a bitrate chosen for one drawing is wrong for the next (FORMATS §21.12). The frames are ours and only the container is the encoder's. Two things it had to get right. The **frame grid**, because our frames carry per-frame durations and a video has one rate: `videoGrid` lays them on an fps grid **carrying the rounding error forward**, exactly as the GIF's centisecond delays do, since a 25ms frame at 25fps is 0.625 of an output frame and rounding each one on its own makes every frame either whole or nothing. And **even dimensions**, which 4:2:0 wants and a page — whatever size the drawing is — does not have, so an odd frame is **padded, and says so in a warning**, rather than cropped, because cropping silently loses a row of artwork. `encoder()` looks at `GRAPHICARTIST_FFMPEG`, then at `ffmpeg` beside our own binary, then at the PATH; **no encoder is still not a file** — the dialog does not open and the error names the three ways to fix it, because the alternative is a `.mp4` that is not an MP4

## J. Print, publish, share `P1` core / `P8` full

- [x] Interactive print/PDF preview with imposition (p. 156) — UI-SPEC §13's fourth studio, with the Printer, Margins and Imposition toolbars and sheet navigation; the imposition relays live and whatever is set there is carried into the Print or Publish PDF dialog it hands back to. g. 158 does not list the modes, so None, N-up, Booklet and Quarter fold are our set and FORMATS §22.4 says exactly what each does
- [x] Print: scale, tile, fit, separations basics (p. 159) — Scale/Shrink to Fit/Scale to Fit, auto-rotation, tiling with a shared overlap, copies and collation, and C/M/Y/K plates. The separations are a **rasterised proof**: no ICC profile, no dot gain, no overprint, no spot colours (FORMATS §22.6)
- [ ] PDF publish incl. PDF/X-1, PDF/X-1a, PDF/X-3 (p. 161) — publishing works, with profiles, ranges, imposition, marks and per-page transparency flattening, and the three X profiles now write **CMYK**. `Print::inkOf` is the one place in this build where RGB becomes ink, so the separation plates of the line above and the published file are the same conversion and cannot disagree about how much cyan is in a colour (FORMATS §22.6). The rule is **written down** — maximum black generation, so a grey is K alone; no under-colour removal, no ink limit, no dot gain, no profile — because a conversion nobody wrote down is one nobody can check, and it is checked **against the file** and not merely asserted: `EngineTest::aCmykProfilePublishesCmykAndDoesNotClaimPdfX` publishes each X profile and reads the colour operands back with **qpdf**, which shares no code with us, since Qt's own `QColor::toCmyk` happens to compute the same four numbers today and a case that trusted that would be a case about nothing. A flattened page is converted to CMYK pixels as well, because Qt converts the colours it is given and leaves an image in the space it arrives in — without that the one page a profile rasterised would be the one page left in RGB. **The box stays open on the other half, and this is the deferral.** A PDF/X file is *identified* by an output intent: an `/OutputIntents` entry whose `/DestOutputProfile` is an **embedded CMYK ICC profile**, plus the `/GTS_PDFXVersion` key and the XMP packet that matches it. None of that is in the file, and the case above asserts that it is **not** there, because the day half an identification appears is the day the file starts claiming a standard it does not meet. Three things are in the way and only one of them is a coding job. **There is no profile to embed**: `docs/CLEAN-ROOM.md` allows MIT/BSD/Apache/ISC and nothing of unknown provenance, `docs/THIRD-PARTY.md` ships no ICC profile, and the CMYK profile on the build machine is Ghostscript's and is AGPL — so it is either one **Jan points at** and is content to redistribute, or **one we generate** from the rule above, the way the textures, the photo brushes and the icon set are generated. That is a decision about what the file should promise, so it was asked rather than assumed, and **the answer is to leave it deferred**: there is no press and no printer asking for one of these files, so an intent we generated would name a printing condition that does not exist, and a printer colour-managing against a condition that does not exist is managing against a fiction — which is a worse thing to hand somebody than a deferral that is merely true. It is also one line from reversing: the day a printer or a condition is named — ISOcoated_v2, a FOGRA number — the first way out applies, the profile is one somebody else's press stands behind, and all that is left of this box is the amender below. **Qt will not write the intent for these three**: it writes `/OutputIntents` only in its PDF/X-4 mode, which also writes a 1.6 header and says PDF/X-4 in the XMP, and X-1, X-1a and X-3 are 1.4-based — so the identification is ours to write into a 1.4 file, which is an **amender** over Qt's output (the intent dictionary, the ICC stream, the information key and the XMP, appended as an incremental update) and not the whole writer this line used to ask for. And **pixels are not ink**: a placed picture, a bitmap, pattern or plasma fill, a photo brush's tone are drawn as images, Qt converts colours and not images, and they land as RGB whatever the colour model says — `usesPixels()` is that question and the job's warnings name the pages rather than leaving it to a prepress check. A tick would also want a validator that is **not us** saying the word, the rule every other line in this chapter keeps, and veraPDF needs a JRE this machine has not got — which it will not get while this box is deferred, because a validator earns its keep against a claim somebody is making and nobody here is making one: qpdf says the file is well formed and says what is in it, and neither is a statement of conformance. So the dialog and the published file's warnings say "PDF/X-shaped, not certified" rather than claiming the standard (FORMATS §22.7, JAN-491)
- [x] Export: PNG, JPG, TIFF, GIF, BMP, SVG, native EPS, PDF (p. 163) — all eight through one writer, each read back by something that is not us (Qt's own readers, including for the GIF our encoder wrote). The EPS is ours: Level 3, gradients as real shadings, text as outlines, and every PostScript cannot-do named rather than approximated (FORMATS §23.6)
- [x] Export selection / page / drawing / custom area, with DPI and transparency options — all four areas, the dpi and the pixel size as two views of one number, and transparency written where the format has it and **said** where it has not. The dialog shows the real encoded byte count, not an estimate. The custom area is set **either numerically or by aiming it on the page**: g. 165's draggable **Export Overlay** is in, the standard toolbar's Overlays control is live, and `Export ▸ Picture…`'s Selected area reads the rectangle it put there (§A's toolbar line, FORMATS §34). The rest of g. 165–166 — the overlay's **own** row — is the box below rather than a sentence in this one, and it is ticked now too. That split is the point and is kept: this box was `[x]` for months while its own prose admitted the overlay was missing and the button inert, so **nothing on the board moved when both landed**, and no tick anywhere would have moved. A shortfall described inside a ticked box is a shortfall nobody can count, which is the defect this line was corrected for and not just the two stale clauses (JAN-359). The one thing it gained with the row: the dialog now opens **on** the region while the overlay is on the page, rather than on whatever area was last used — an overlay both visible and aimed is somebody saying which part they want, and the way to say "the page" again is the Overlays control's None
- [x] The Export Overlay's own context row and object bar (g. 166) `P8` — UI-SPEC §8's **Export overlay** row and §9's on-canvas bar for the same selection, all four controls live. What was missing was never a wire but a **selection**, and the thing that had to be decided before any of it could be built was what the delete key does to a region you aimed. The answer is that it takes the overlay **off the page and keeps the rectangle** — the same thing the menu item's tick does, which `visible` and `rect` being two fields (FORMATS §34.1) is what makes expressible. It cannot be "delete the artwork inside it", because nothing was selected and a key that threw away a drawing because a chrome rectangle was over it is the worst bug this feature could have; and it cannot be "forget the region", because that is the aiming, and the aiming is the only work the feature asks of anybody. What makes that answer possible is that the overlay selection and the object selection are **exclusive** — selecting a region lets the objects go and selecting an object lets the region go — and the selection lives on the canvas rather than in `Editor::selection()`, because an overlay has no id to put in that list and align, group, delete and every styling edit would otherwise have to learn about a member that is not an object (§34.4). Two states are closed off rather than discovered later: selecting an overlay turns it on, since a selection nobody can see is the one state this must not reach, and an overlay turned off from *anywhere* stops being selected, so the row cannot stay up over a region that is not on the page. **Export Name** is a third field on the record, absent when empty so an older file and an unnamed one are the same file, merged into one undo entry because a name is typed, and read in two places: the export's file chooser opens on it through `Templates::stemFor` — the same rule a template's name becomes a file name by, so `front/back` is offered as `front back.png` rather than refused — and the two Make … Fill commands name what they make after it. Those two are one command in two media (§34.3): Vector makes a `Doc::Pattern` of every object the region *touches*, with the **region as the tile** rather than the ink in it, because the empty paper somebody left inside the rectangle is part of the rhythm they aimed at; Bitmap renders the region at 96 dpi and **transparent**, since the page is the one thing a region always covers and a fill carrying the paper would put a white block behind every shape it was painted on. The bitmap half needed `Document::bitmaps` — My Bitmaps — and that is the one load-bearing part: a bitmap fill holds a *key* into `assets`, `collectAssets()` drops a key nothing points at, so a fill made from the page and not yet painted on anything is a fill the next Ctrl+S throws away, invisibly, because the Fill swatch goes on showing it until the file is reopened. A library entry is the reference that keeps the pixels, on exactly the terms a style's bitmap fill and a photo brush are kept on, and it needs no new gallery category because `Textures::inDocument` already answers "the images this drawing can fill with". Both land on the active Fill swatch as well as in the library and neither touches the drawing. `Make Bitmap Fill` and `Make Vector Fill` were also two of the three commands UI-SPEC §9 named as living on the object bar and nowhere else; the row is the second path they owed, wired to one implementation and not two, and **Replicate** was all that was left of that list until §7.23's own row landed, whose Mode radio is the second path for it and for Spacing both. Evidence is `EngineTest::aRegionIsNamedAndBecomesAFillThatSurvivesTheSave` — which asserts the *keeping* rather than the JSON, because the collect-on-save is the failure nothing on screen would show — and `ShellTest::theExportOverlayIsSelectableAndCarriesItsRowAndBar`, which clicks the region, types the name, runs each command from the row and from the bar, and presses Delete with artwork underneath to watch it survive
- [x] Import: SVG, PDF, EPS, common raster formats — all four. SVG was in, raster is in through `Insert ▸ Picture…` and the asset store (FORMATS §16.2), and **PDF and EPS are now one feature with two answers** rather than two importers: a PDF content stream and the page body of an EPS are the same postfix imaging model in two spellings, so there is one interpreter with two operator tables and the drift between two readers that would both still have opened their own format's files cannot happen (FORMATS §39.1). **PDF does both routes and says which each page took.** A page whose marks are all paths comes in as editable `Doc::Node`s — paths, the rectangle operator, `B`'s fill-and-stroke as one object, the clip, the matrix, grey/RGB/CMYK, a form XObject interpreted in place, and an `/ExtGState`'s `/ca` landing on the paint's own alpha because §13.2 made transparency a property of the paint. A page with **anything else** on it is *placed*: rendered once by Qt's own PDF module and embedded as one picture covering its page, at 150 dpi. That is a decision and not a fallback — a logo imported without its wordmark looks finished and is wrong, where a picture of the logo is honestly incomplete — and because a placed page and a vector page are indistinguishable in the page list, the route is reported **per page** in the hint bar and in the warnings. `placeWhatCannotBeRead` declines the last step for somebody who wants geometry and not a photograph of geometry; 64 pages is the cap and it says so. The objects are found by **scanning the file** for `N G obj` rather than by reading the xref, which is shorter, needs no random access and reads the files whose xref is wrong; Flate (through `qUncompress`, so no new dependency), object streams and PNG predictors are all in, because without any one of them an ordinary modern file would have **no pages** rather than a named shortfall. **EPS is the declarative subset, and the prolog is read rather than assumed.** An EPS is a program, there is no PostScript interpreter here, and `def`/`exch`/`roll`/`ifelse` are refused where they are reached — but cairo's EPS, which is Inkscape's and GTK's and most of Linux's, defines **PDF's** spellings as PostScript procedures and writes the page in them, so a reader that knew only PostScript's names would find nothing it recognised in a file full of `m`, `c`, `re` and `f`. The definitions are therefore resolved four ways — a single known operator, an empty body, a short table of recognised idiom bodies matched on their token text, and otherwise **refused by name where it is used** — and a body this reader cannot run it can still read, so cairo's `/Tj { show … }` makes a page that drew text say it lost text instead of saying it met a procedure. A definition a page never calls costs that page nothing and warns about nothing (FORMATS §39.4). **What neither can carry is said out loud**, which is the rule every other importer here follows: text in both (a glyph is an index into the file's own embedded font and outlining one is a font engine), images as their own picture nodes, shadings, patterns and soft masks — each named once, and on a PDF each sending its page down the placed route. **The one deferral is rasterising an EPS**, and it is a licence wall and not a shortcut: rendering PostScript means running it, the only thing on a typical Linux machine that does is Ghostscript, and Ghostscript is AGPL where `docs/CLEAN-ROOM.md` allows MIT/BSD/Apache/ISC — the same wall JAN-491 hit over a CMYK profile. Shelling out to it would not create that exposure but would make the feature depend on a tool most installs have not got and give the format a second import path disagreeing with the first, and an EPS's own embedded preview, the one dependency-free raster there could be, is absent from almost every modern EPS including cairo's. So an EPS whose every mark is refused is a **successful read of an empty page that says so**, rather than an empty window to be interpreted (JAN-272's rule). The evidence is three files in `app/tests/data/` that **this repository did not write** — cairo's PDF, cairo's EPS and a Ghostscript PDF with a line of Helvetica on it — because a case that round-tripped our own writer through our own reader would be a case about nothing: the two would agree about a mistake as readily as about the format. The two cairo files are the same drawing in both formats, which checks the two readers against each other as well as against the drawing, and the assertions are the drawing's own numbers: the rectangle comes back at exactly (10, 10) 80 × 40, which is where both factors between the file and the page — points to document pixels, and cairo's own y-flip — have to have been undone in the right order (FORMATS §2, §39.5). The fixtures are committed and not generated, so the cases run on a machine with none of those three tools on it: a case that skips is a case that is not evidence (FORMATS §39, JAN-492)
- [x] Native `.jai` document format, forward-compatible schema

## K. Non-negotiables that are easy to forget

- [x] Undo/redo across **every** operation, including panel edits and tool drags `P1`
      — all 129 mutating entry points on `Editor` are in a census that compares the
      saved file before and after each one (FORMATS §24.3), and
      `tools/check-undo-coverage.mjs` fails the build if a new one is missing from it.
      A continuous control's whole sweep is one entry, not one per value (§24.2), and a
      change that is saved but is not an edit — the units, whether the grid is *shown*,
      the page you are on — marks the document dirty rather than being thrown away
      silently (§24.1). What the grid is **measured in** is on the other side of that
      line and always was: `View ▸ Grid Spacing…`'s spacing and divisions are the step
      the snap moves by, so they are one undo entry like the page size (JAN-605).
- [x] Autosave + crash recovery `P8`
      — an autosave goes to a recovery file of its own and **never** over your
      document, the snapshot is a whole readable `.jai`, and saving clears it.
      "Did we crash?" is "is there a snapshot belonging to a session that is no
      longer running?", decided by a lock file rather than a timestamp, so a
      second instance never offers back the first one's work (FORMATS §25.6).
      A recovered document is marked dirty on purpose. The recovery dialog has
      three outcomes, because Discard must not be a stray Escape.
- [x] 60fps pan/zoom on a 5,000-object document `P8`
      — measured, not asserted. The whole canvas paint over 5,000 objects
      spread three pages wide was 12.7ms panning and **18.2ms zooming**, over
      the 16.7ms budget, because `Scene::paintArtwork` had no culling at all.
      Panning and zooming at a working scale are 9–13ms now, and the scene
      walk on its own went from 20.5/26.1ms to 5–11ms (FORMATS §26.1). Culling
      on and off renders **byte-identical** images across six views, including
      a drop shadow thrown clear of an off-screen object and a group
      straddling the edge.
      Two limits, stated rather than discovered later: a view zoomed far enough
      out that **all 5,000 are genuinely on screen** has nothing for culling to
      skip and runs at about 47–56fps, not 60 — that is the raster engine's own
      cost (§26.1) — and none of this touches the cost of an **edit**, which
      still snapshots the whole document (§26.5)
- [x] Preferences dialog: units, snapping, autosave, tablet, performance `P8`
      — seven pages, reachable from Tools ▸ Options…, the standard toolbar's
      Options (§4 #19) and the Pointer row's (§7.1 #9), all three driven by the
      suite. A preference is the default a *new* document starts from, never a
      reach into the document you have open (FORMATS §25.1); the three settings
      a live window cannot take — interface size, icon contrast, and the undo
      limit while history is pending — say so instead of appearing to work.
      The Tablet page is wired: `tabletEvent` records pressure and the stroke
      takes its mean, varying the width **between** strokes rather than along
      one, because a path carries a single width (§25.5).
- [x] Accessibility: scalable UI, full keyboard operation of panels, high-contrast-safe icons `P8`
      — the interface size multiplies every numeric design token, stylesheet
      included, which is safe because the token build makes a token numeric
      only when it was a px length (§25.7). Keyboard operation is *measured*
      over every interactive control in every Studio panel and every
      Preferences page rather than asserted about a sample. High contrast
      collapses the icon set's accent tone onto its base, and the icon lint now
      fails an icon that would vanish under that, as well as any tone that
      falls below WCAG 1.4.11's 3:1 against its own surface in either theme
      (§25.8). What is **not** in: no screen-reader names beyond Qt's defaults,
      and no reduced-motion setting.
