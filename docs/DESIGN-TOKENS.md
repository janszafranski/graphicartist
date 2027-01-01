# Design tokens

Our own token set for a **dense desktop application shell**. Nothing here is
sampled from a Serif product; the palette is built from scratch around a neutral
cool grey ramp and a single blue accent. See `docs/CLEAN-ROOM.md`.

The canonical machine-readable copy is `mockups/tokens.css`. That file and this
document must agree — if you change one, change the other in the same commit.

---

## 1. Principles

1. **Dense first.** This is a drawing application. Chrome steals pixels from the
   canvas, so every row is as short as it can be while staying clickable:
   22px compact panel rows, 28px toolbar buttons, 26px input controls. We are
   explicitly not following touch-target guidance here; `P8` adds a
   "Comfortable" density mode that scales every metric token by 1.15 for
   accessibility.

   "As short as it can be" is measured against the text in the row, and JAN-480
   moved that text up (§4). A row shorter than its own lettering needs is not
   dense, it is cramped, and the numbers above are four points higher than they
   were for exactly that reason. The *air* between two rows (§5.1) did not
   move, so the density did not either.
2. **Tone, not line — flat in solid mode, glass in glass mode; the page is
   paper in both.** The interface has two modes (JAN-1137, from PAGEdesigner's
   JAN-1128), and this rule is different in each.

   - **Solid mode** is the default, and it is the look every picture of the
     window is taken in. Chrome is flat, and one chrome surface is told from
     the next by **tone alone** — the 6%-per-step ladder in §3, whose rungs are
     what the icon bars, the panels and the window's own field take. No
     gradients, no bevels, no inner glows, nothing see-through.
   - **Glass mode** makes the chrome see-through so the desktop frosts what is
     behind the window (§3.11). It is the look Jan chose by eye from real
     photographs of PAGEdesigner on 30 December 2026 (JAN-1134), and asked for
     here the same evening: the whole window is **one tinted sheet**, the bars
     sit on it with nothing of their own, the Studio panels are rounded
     **cards** on it with a light rim, and the window has a light **rim** of
     its own that fades down its height. That rim is the one highlight along an
     edge and the one gradient glass mode has; the cards' rims are the one
     outline at rest. **The application never paints frost of its own** — no
     blurred copy of the wallpaper and no grain. The desktop does the frosting
     or there is no glass.
   - **The drawing page is solid paper in both modes**, and so is everything
     drawn on it.

   The **seam under the menu bar is the same hairline in both modes.** There is
   **no line under the horizontal icon bars** in glass mode: they meet what is
   below them by tone only (§3.11).

   This sentence used to say the opposite — *"Depth comes from 1px borders and
   one elevation shadow for floating things"* — and it had been wrong since
   JAN-536 put the ladder in. §3's own chrome-tone-ladder section already said
   so a hundred lines further down (*"Those hairlines are gone; the rungs
   replace them"*), the code has followed the ladder throughout, and only this
   line still read the old way. It is corrected rather than reconciled, because
   this is the paragraph the guards and the next reader start from (JAN-871).

   Two things survive the correction and are not the rule being softened:

   * **A surface that floats keeps one hairline** in `--border` — a menu, a
     flyout, a floating panel. It is the one boundary that is not between two
     chrome surfaces: it is between the chrome and whatever the float happens
     to be over, which the ladder cannot speak for because it is not on it.
   * **`--elev-1` and `--elev-2` (§5.4) are the mockups' and not the window's.**
     A Qt stylesheet has no `box-shadow`, so nothing in `app.qss` can draw one
     and nothing does. They stay in the token set because the HTML mockups read
     them; read §5.4 as describing those, and the hairline above as being what
     elevation looks like in the built application.
3. **The canvas is the only colourful thing.** Chrome is desaturated so the
   artwork is never competing with the UI. The accent blue is reserved for
   selection, focus and active state — never decoration.
4. **One accent, one danger, one guide colour.** Anything else in the chrome is
   from the grey ramp.
5. **Integer metrics only.** Every spacing and size token is a whole number of
   CSS pixels at 100%, and every metric token is divisible by 2 so that 150%
   scaling lands on a half-pixel at worst, never a third.

---

## 2. Scale and High-DPI

All metric tokens are authored at **100% scale (1 CSS px = 1 device px)**.

| Scale | Multiplier | Icon raster | raster ÷ 16 | Strokes on pixel edges | Hairline border | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 100% | 1.00 | 20px | 1.25 | neither edge | 1px | reference |
| 125% | 1.25 | 25px | 1.5625 | neither edge | 1px | metrics rounded to nearest even px |
| 150% | 1.50 | 30px | 1.875 | neither edge | 2px | |
| 175% | 1.75 | 35px | 2.1875 | neither edge | 2px | |
| 200% | 2.00 | 40px | 2.5 | one edge of two | 2px | |

Rules:

- **Icons are SVG on a 16px grid** (`assets/icons/`), authored so every stroke
  sits on a half-integer coordinate with `stroke-width: 1`. The strokes land on
  pixel boundaries only at a raster that is a **whole multiple of 16** — see
  the arithmetic below the table, which is not what this bullet claimed until
  JAN-500. `docs/ICONS.md`.
- **Never scale a border.** Borders are drawn with the `--hairline` token, which
  resolves to `1px` below 150% and `2px` at and above it. A 1.5× scaled 1px
  border is the single most common source of blurry desktop chrome.
- **Round region metrics, don't scale them continuously.** Multiply the token by
  the scale factor, then round to the nearest even integer. The renderer exposes
  this as `scalePx(token)` so no component does it by hand.
- Text is scaled by the platform; we set sizes in `px` and let the shell apply a
  root `zoom`/`font-size` multiplier rather than mixing `rem` and `px`.
- Canvas rendering uses `devicePixelRatio` directly and is independent of chrome
  scaling.
- **Never scale the minimum window.** `--win-min-w` and `--win-min-h` are the
  only two metrics in this file measured against the *screen* instead of
  against the window, and `Tokens::px` excludes them by name. 1024 × 700 at
  150% is 1536 × 1050 and Jan's display is 1440 wide — a window whose minimum
  size is larger than the display is a window there is no way to put down, so
  asking for larger text must not be able to cost somebody the window. JAN-480;
  PAGEdesigner's JAN-456 found this on the same display and excluded its own
  window and canvas minimums for the same reason. `docs/UI-SPEC.md` §15 asked
  for the opposite until JAN-480 and no longer does.

The raster column is **what `px("icon")` produces**, not a set of blessed
sizes. Which of those rasters is crisp follows from one piece of arithmetic,
and it is worth writing out because two earlier versions of this section got it
wrong in a way that looked right.

A `stroke-width: 1` path centred on `x.5` in a 16px viewBox, drawn at size S,
is scaled by `k = S / 16`. Its centre lands at `k·(x + 0.5)` and it is `k`
wide, so it covers `[k·x, k·(x+1)]` device pixels. Both of those edges are
whole pixels only when **`k` is an integer** — that is, only when the raster is
a whole multiple of 16. At a half-integer `k` (a raster that is an odd multiple
of 8) one edge lands and the other does not. Anywhere else neither does, and
the stroke is spread over two or three translucent pixels instead of covering
one.

So the grid is kept at 16, 32 and 48 and nowhere else, which the table above
now says. Measured as the share of an icon's ink that comes out fully opaque,
`std-save` is 97% solid at a 32px raster against 37% at 30 and 40% at 35 — and
**6% at 20**, against 74% at 16. The default scale is the worst row in the
table: JAN-480 moving `--icon` from 16 to 20 did not cost three scales Jan
might never pick, it cost the one he runs. `--icon-sm` kept its 16 and so still
starts on the grid — it rasters 16 / 20 / 24 / 28 / 32, on the grid at 100% and
200% and off it in between, which is as well as continuous scaling off a fixed
grid can do.

Two fixes do **not** work, and are written down here because both are
plausible:

- **Rounding the raster to the nearest multiple of 4** (20 / 24 / 28 / 32 / 40)
  was the fix this section prescribed until JAN-500. Multiples of 4 are not
  multiples of 16: of those five only 32 is on the grid, 24 and 40 land one
  edge of two, and 20 is the softest raster in the whole range. It buys one
  scale out of five and costs a 1–3px smaller glyph at the other four.
- **Rounding region-metric style, to the nearest even integer**, is the same
  mistake with a smaller step.

What would work, at a cost worth deciding rather than assuming: drawing the art
at a whole multiple of 16 inside the box, which shrinks the 100% glyph back to
16px; or re-authoring the set on a grid that matches the box, which is one
change to `tools/build-icons.mjs` (`docs/ICONS.md` §1).

Jan's answer on JAN-500 was to **leave it**. On JAN-991 (23 Dec 2026) he asked
for the opposite in so many words — PAGEdesigner's left icon bar, which uses
this same loader and the same 16px grid at the same 20px box, was *"too dark...
like they are 'bold'. They should be clearer"*. So `Icons::pixmap` now draws
the art at the **largest whole multiple of 16 device pixels that fits the box,
centred**: 16 inside 20 at 100%, 16 inside 24 and 30, 32 inside 35 and 40. The
box, the button and every region metric are unchanged; only the glyph inside
is smaller at the scales between grid multiples, and every 1px line is one
solid pixel again. A box smaller than 16 still stretches. Re-authoring on a
20px grid remains the way to get a larger glyph that is also crisp.
`aStrokeOnTheIconGridIsOnlyCrispAtAWholeMultipleOfIt` in `tst_engine` keeps the
arithmetic measured through the bare renderer and holds `Icons::pixmap` to the
grid's crispness at every box above 16.

---

## 3. Colour

### 3.1 Grey ramp

One cool-grey ramp drives all chrome in both themes. Light theme walks it
upwards from `grey-050`; dark theme walks it downwards from `grey-900`.

| Token | Hex | |
| --- | --- | --- |
| `--grey-000` | `#ffffff` | |
| `--grey-025` | `#fafbfc` | |
| `--grey-050` | `#f2f4f6` | |
| `--grey-100` | `#e8ebee` | |
| `--grey-150` | `#dde1e6` | |
| `--grey-200` | `#ced4da` | |
| `--grey-300` | `#b4bcc5` | |
| `--grey-400` | `#929ca8` | |
| `--grey-500` | `#737e8a` | |
| `--grey-600` | `#5a646f` | |
| `--grey-700` | `#434c55` | |
| `--grey-800` | `#2f363d` | |
| `--grey-850` | `#272d33` | |
| `--grey-900` | `#1f242a` | |
| `--grey-950` | `#14181c` | |

### 3.2 Accent and status

| Token | Light | Dark | Use |
| --- | --- | --- | --- |
| `--accent` | `#2f6fd0` | `#5a9bf6` | selection, active tool, focus ring, checked toggle |
| `--accent-strong` | `#255ab0` | `#7cb2ff` | pressed accent surfaces |
| `--accent-hover` | `#2a66c2` | `#6ea7f8` | a filled control under the pointer |
| `--accent-press` | `#255ab0` | `#7cb2ff` | a filled control under the finger |
| `--accent-wash` | `#e4edfb` | `#1e3350` | accent-tinted backgrounds (selected rows) |
| `--danger` | `#c43b32` | `#f0736a` | destructive buttons, error text |
| `--warn` | `#b4751a` | `#e3a447` | validation warnings |
| `--ok` | `#2f7d4f` | `#56b97c` | confirmation state |

### 3.3 Semantic surfaces — light theme

| Token | Value | Use |
| --- | --- | --- |
| `--surface-chrome` | `--grey-050` | the icon bars, the ruler, a block heading, the status bar, dock background, and every border drawn inside a dock or a tab strip |
| `--surface-panel` | `--grey-025` | Studio panel and dock bodies, and a dock collapsed to a strip |
| `--surface-field` | `--grey-000` | text inputs, spin boxes, galleries |
| `--surface-raised` | `--grey-000` | flyouts, popups, floating panels, menus |
| `--surface-sunken` | `--grey-100` | the menu bar, the hint bar, slider grooves, pressed and disabled fills |
| `--surface-hover` | `#e9eef6` | hover on any chrome button |
| `--surface-active` | `--accent-wash` | checked / current state |
| `--pasteboard` | `#8d959e` | area around the page |
| `--page` | `--grey-000` | document page |

`--surface-sunken`'s row said "ruler troughs, tab strip background, slider
tracks" until JAN-910, and two thirds of that had been wrong since JAN-536.
Checked against every use in the build: the tab strip is `--surface-chrome`
(§3.9's L2, with the dock borders), `#rulerCorner` is `--surface-chrome` too,
and nothing anywhere reads `--surface-sunken` for either. What does read it is
the list above. The "Use" column is prose and no check covers it, which is how
it drifted for a month — so treat it as a description to verify and not as the
specification, which is the `Value` column beside it.

The two rows above it had drifted the same way and are reconciled here for the
same reason. `--surface-chrome`'s row still read *"menu bar … status/hint bar"*,
which JAN-536 made wrong in both halves at once: the menu bar and the hint bar
are the two places that went to **L0** — they are the row corrected above, and
the two lines contradicted each other two apart in the same table. What
`--surface-chrome` wears is §3.9's L2 list, which is what it now says.
`--surface-panel`'s row was not wrong, only short: dock bodies took it along
with the panels, and since JAN-910 so does a dock collapsed to a strip.

### 3.4 Semantic surfaces — dark theme

| Token | Value |
| --- | --- |
| `--surface-chrome` | `--grey-850` |
| `--surface-panel` | `--grey-800` |
| `--surface-field` | `--grey-900` |
| `--surface-raised` | `--grey-700` |
| `--surface-sunken` | `--grey-900` |
| `--surface-hover` | `#363e46` |
| `--surface-active` | `#24374f` |
| `--pasteboard` | `#101316` |
| `--page` | `--grey-000` (the page is always paper) |

### 3.5 Borders

| Token | Light | Dark | Use |
| --- | --- | --- | --- |
| `--border-strong` | `--grey-300` | `--grey-950` | region separators (toolbar/canvas, dock/canvas) |
| `--border` | `--grey-200` | `#1a1e23` | control outlines, panel edges |
| `--border-subtle` | `--grey-150` | `--grey-700` | internal dividers, table rules |
| `--border-focus` | `--accent` | `--accent` | 1px focus outline + 2px offset halo |

### 3.6 Text

| Token | Light | Dark | Use |
| --- | --- | --- | --- |
| `--text` | `#1b2026` | `#e6eaee` | primary labels, menu items |
| `--text-muted` | `--grey-600` | `--grey-300` | secondary labels, units, hint bar |
| `--text-faint` | `--grey-400` | `--grey-500` | disabled, placeholders, ruler numerals |
| `--text-on-accent` | `#ffffff` | `#0d1217` | text on an accent fill |

### 3.7 Icon tones (two-tone)

Every icon has exactly two tones. Chrome icons inherit these:

| Token | Light | Dark | Role |
| --- | --- | --- | --- |
| `--icon-base` | `--grey-600` | `--grey-200` | the structural outline — the shape you read |
| `--icon-accent` | `#3d7ad6` | `#79aef8` | the one part that says *what this tool does* |
| `--icon-base-active` | `--accent-strong` | `#cfe2ff` | on a checked/active button |
| `--icon-accent-active` | `--accent` | `--accent` | |
| `--icon-disabled` | `--grey-300` | `--grey-600` | both tones collapse to this |

High-contrast safety: `--icon-base` is ≥ 4.5:1 against `--surface-chrome` in
both themes, so an icon is fully legible even if the accent tone is dropped.
`P8` ships a high-contrast mode that sets `--icon-accent: var(--icon-base)` and
relies on silhouette alone — which is why no two icons in the set may differ
*only* by accent placement.

### 3.8 Canvas furniture

| Token | Light | Dark | Use |
| --- | --- | --- | --- |
| `--guide` | `#d8453c` | `#ff6a60` | user guides |
| `--guide-dynamic` | `#1f9e8a` | `#3fd0b5` | dynamic guides / snap indicators |
| `--grid` | `#dfe4e9` | `#dfe4e9` | grid lines |
| `--grid-major` | `--grey-200` | `--grey-200` | every 5th grid line |
| `--selection` | `--accent` | `--accent` | selection bounding box |
| `--handle-fill` | `--grey-000` | `--grey-000` | resize handles |
| `--handle-stroke` | `--accent` | `--accent` | |
| `--node-sharp` | `#d8453c` | `#ff6a60` | node-edit node types |
| `--node-smooth` | `#2f6fd0` | `#5a9bf6` | |
| `--node-symmetric` | `#2f7d4f` | `#56b97c` | |
| `--node-smart` | `#8a52c4` | `#b58ae8` | |
| `--fill-path` | `#1b2026` | `#ffffff` | gradient fill-path line |
| `--page-shadow` | `rgba(0,0,0,.28)` | `rgba(0,0,0,.55)` | |
| `--margin-line` | `#9db7e0` | `#4b6d9c` | page margin indicator |

The grid is the one piece of furniture that does **not** darken: it is drawn on
the page, and `--page` is white in both themes because paper is white. A dark
grid value reads as near-black ruled lines on white — the native shell made
this obvious the first time it was run in the dark theme. Furniture drawn on
the *pasteboard* rather than the page does follow the theme.

### 3.9 Following the desktop

There is a third theme, and it is the **default**: View ▸ Appearance ▸
"Follow desktop" (`--theme desktop`). It is not a third token file. Every
metric, font and ratio token is the one it always was — nothing in the layout
moves — and the *colours* of the chrome are read from the desktop's own
`QPalette` instead of from §§3.2–3.7.

That `QPalette` is built from the file the desktop writes its scheme into, not
from whatever filled Qt's palette on the session — which is the other half of
the sharing and is "Where the roles come from" below.

The mapping below is the whole of it. `app/src/Tokens.cpp` holds the same table
in code, naming the same role for each token, and `tools/check-theme.mjs` fails
the build when the two stop agreeing or when a colour token appears that is in
neither this table nor §3.10 — the colours of a C++ application do not show up
in a diff, so they are held as a check rather than as a memory.

| Token | QPalette role | How |
| --- | --- | --- |
| `--surface-chrome` | `Window` | **L2** on the tone ladder below — the icon bars, the ruler, a block heading, and every border drawn inside a dock or a tab strip |
| `--surface-panel` | `Window` | **L1** — panels and dock bodies, one rung under the bars |
| `--surface-field` | `Base` | as it comes **while it is a tone of its own against every rung of the ladder below** — the nearest rung that is, when it is not (JAN-548) |
| `--surface-raised` | `Base` | a popup is not a field, but `Base` is the one surface the desktop puts *on top of* `Window`; through the same lift as `--surface-field`, because a menu opens *over* the chrome |
| `--surface-sunken` | `Window` | **L0** — the window's own field, exactly |
| `--surface-hover` | `Window` | 12% of `Highlight` mixed in |
| `--surface-active` | `Window` | 22% of `Highlight` mixed in — a *wash*, never the role as it comes; see the drop rule below |
| `--accent-wash` | `Window` | 22% of `Highlight` mixed in |
| `--accent` | `Highlight` | as it comes |
| `--accent-strong` | `Highlight` | one step away from the surface (×1.12) |
| `--accent-hover` | `Highlight` | ×1.08 |
| `--accent-press` | `Highlight` | ×1.12 |
| `--border-focus` | `Highlight` | as it comes |
| `--selection` | `Highlight` | on the canvas but not *of* it: a selection box is the interface reaching on to the page |
| `--handle-stroke` | `Highlight` | as `--selection` |
| `--icon-accent` | `Highlight` | as it comes |
| `--icon-accent-active` | `Highlight` | as it comes |
| `--icon-base-active` | `Highlight` | ×1.12, as `--accent-strong` |
| `--border` | `Mid` | as it comes |
| `--border-strong` | `Dark` | as it comes |
| `--border-subtle` | `Mid` | mixed halfway into `Window` |
| `--text` | `WindowText` | one token for two jobs — see below |
| `--text-muted` | `PlaceholderText` | as it comes |
| `--icon-base` | `PlaceholderText` | the same ink as a secondary label, which it already was: both are `--grey-600` in §3.3 |
| `--text-faint` | `Disabled WindowText` | the desktop's own disabled ink |
| `--icon-disabled` | `Disabled WindowText` | both icon tones collapse to it, as in §3.7 |
| `--text-on-accent` | `HighlightedText` | as it comes |

**One step away from the surface** means darker on a light scheme and lighter
on a dark one. The baked sets already work that way — light's `--accent-press`
is darker than its `--accent` and dark's is lighter — so this is that rule with
the desktop's colours in it rather than two hand-picked hexes.

#### A checked plate may not drop past the chrome's own joinery (JAN-889)

`--surface-active` is the one surface here that is not a rung of the ladder, and
the rule on it is one-sided:

> **A checked plate may sit no further below the bar it is cut into than the
> strongest line that bar draws does** — measured at 24.0 L\*, which is
> `kPlateMaxDrop` in `tst_shell.cpp`.

A plate darker than the window's own joinery has left the chrome's vocabulary: it
is no longer a *lift* of the bar but a hole cut through it, and at a 16px glyph a
hole reads as a solid block whatever is knocked out of it. Jan said so twice on
20 December — *"the black boxes in the white tabs is still a problem"* — about
PAGEdesigner, where `--surface-active` **was** `Highlight` as it comes, and his
light mode put that 67 L\* under a near-white toolbar (JAN-886).

This build has never had the fault, and the 22% in the table above is why: the
plate is a wash of the window in both the follow-desktop path and the two baked
sets, so it comes out 2.6 L\* *above* the bar at worst. The rule is written down
here and asserted in `aCheckedPlateIsNotAHoleInTheBarItIsCutInto` so that a
fraction raised, or the token put back on the role, fails rather than ships.

The figure comes off this build's own chrome rather than from PAGEdesigner's:
`--border-strong` sits 20.2 L\* under `--surface-chrome` in §3.3 and 10.1 in
§3.4, and 24.0 is the first round figure past that. One-sided on purpose — the
baked dark set's plate is 4.4 L\* *below* its bar and reads correctly. A light
chip in a dark field is lit; a dark block in a light field is a hole.

#### The chrome tone ladder (JAN-536, applying JAN-509)

`Ln` is **n steps of 6% from `Window` toward `WindowText`**. Three of the
surfaces above are rungs on that one ladder:

| rung | what wears it |
| --- | --- |
| L0 | the window's own field (`--surface-sunken`) — the **menu bar**, and the **second** of the two rows under the canvas |
| L1 | panels and dock bodies (`--surface-panel`) |
| L2 | **the icon bars** (`--surface-chrome`) — and the ruler, a block heading, the status bar, and every border drawn inside a dock or a tab strip |

Three things about it, each of which is the reason it is a ladder and not three
colours.

- **Toward the ink, not "darker".** The two are the same direction only on a
  light scheme. On Jan's — dark, matugen off the wallpaper — a step toward the
  ink is a step *lighter*, and one ladder then answers for both polarities. It
  is the same function and the same 6% as PAGEdesigner's `Flat::step`, on
  purpose: JAN-509's decisions transfer between the two builds as rungs, so a
  rung has to mean one thing in both.
- **It is what tells one chrome surface from the next**, because spec R1 says
  surfaces are told apart by tone and not by a drawn line. Before JAN-536 there
  was no ladder at all: `--surface-chrome` and `--surface-panel` both took
  `Window` verbatim, so an icon bar, the dock under it, a block heading, the
  status bar and the window itself painted one value — measured `#727272` for
  all five on the installed build, with hairlines in `--border`/`--border-subtle`
  doing the separating instead. Those hairlines are gone; the rungs replace them.
- **L2 and not L3.** JAN-509 put PAGEdesigner's bars at L3, Jan looked at the
  result and asked for them a rung back, and L2 is where it settled.

A border drawn *inside* a dock or a tab strip takes `--surface-chrome` itself
rather than a `--border*` token — it is the same token as the bars, so the two
cannot drift apart. That is JAN-509's items 1 and 2 being one edit and not two.

##### A band in the bars' own grey needs the rung below it to be there (JAN-910)

That border reads *because of what it is seen against*, and the thing it is seen
against is the L1 body inside the widget it encloses. **So a collapsed widget,
which has no body, has nothing to show its own edge against** — and the rule
above turns into the one item 3 forbids: an edge in the one colour the surface
beside it is.

Measured on `graphicartist` before this card (JAN-908's in-situ grab): a dock
section shrunk to its tab strip gave **eleven consecutive rows of `#f2f4f6`,
`distinct=1`, across the full 272px of the dock** — section, band and the dock
behind it all one value, with nothing marking where the section stopped. The
collapsed bottom dock was the same fault: its 12px grip and the status bar under
it were both L2.

**A collapsed chrome widget therefore drops to L1 for as long as it is
collapsed, and its band stays L2.** Not a line — the ladder, which is this
section's whole argument. That restores exactly the relation the paragraph above
describes rather than working around it, and it satisfies JAN-270's "where one
section ends is painted" and item 3's "never a drawn line" at the same time.

Two consequences worth stating, because both are easy to get wrong:

- **Anything carrying L2 of its own comes down with it.** `QTabBar#panelTabs`
  has its own `--surface-chrome`, so a shrunk section that moved only its wrap
  would change tone as far as the tabs reach and leave a vertical seam partway
  along the strip.
- **A selected tab inverts, in that state only.** It takes L1 normally so that
  it joins the body beneath it; with no body, on an L1 strip, that fill *is* the
  strip and the tab disappears. Shrunk, it takes L2 — the same pair of tones in
  the same place, so the fill step, the accent underline and `--text` against
  `--text-muted` all survive, and the tab reads as standing proud of a rolled-up
  body, which is what it is.

Measured after, in all three Appearance arms, by
`aShrunkSectionDropsARungSoItsEndIsPaintedInToneNotALine`:

| arm | field | band | boundary `distinct` | ΔL\* (L1, L2) |
| --- | --- | --- | --- | --- |
| light | `#fafbfc` | `#f2f4f6` | 2 | 2.48 |
| dark | `#2f363d` | `#272d33` | 2 | 4.10 |
| `--theme desktop` | `#e1e1e1` | `#d2d2d2` | 2 | 5.33 |

The case asserts the **rung assignment and the token**, never a ΔL\* threshold:
under `--theme desktop` the step is whatever the desktop's own `Window` makes
it, so a threshold would be an assertion that passes on the box it was written
on. The band grab stands beside it asserting only that the boundary is no longer
one flat colour, which is the property itself. See JAN-908 for why that
distinction is written down this emphatically.

#### A field is not on the ladder, so it has to clear it (JAN-548)

`--surface-field` and `--surface-raised` are the two tokens in the table that
read `Base`, and `Base` is the one surface the desktop puts *on top of*
`Window` — which is why they take it rather than a rung. But a `QPalette` does
not promise that `Base` is anywhere in particular. A colour scheme is free to
hand back a `Base` equal to its own `Window`, or a level or two off it, and some
do; and since JAN-509 **no control is outlined at rest**, so a field's fill is
now the whole of what tells a text box from the panel it sits in. When the two
coincide, every line edit, combo, spin box, menu, tooltip and flyout in the
window paints within a whisker of the surface behind it — and until the outlines
came off, the outline was what hid it.

So `Base` is taken **when it separates** and a rung is computed when it does not:

1. `Base`, if it is at least `2.0` in CIE L* from **all three** of L0, L1 and L2.
2. Otherwise the nearest rung that is, trying **away from the ink** first — L(-1),
   L(-2) … — which is the direction both baked sets already take, since
   `--surface-field` is `--grey-000` in §3.3 and `--grey-900` in §3.4, lighter
   and darker than their own panels respectively.
3. Otherwise toward the ink — L3, L4. L1 and L2 are skipped because they *are*
   chrome rungs and fail by construction, so this branch starts at L3, which is
   where PAGEdesigner puts a popup outright.
4. Otherwise `Base` after all. A scheme with no room in either direction inside
   four steps is a scheme whose ink is the colour of its window, and there is no
   fourth surface to be had off it; the role the desktop nominated is a better
   answer than an arbitrary rung, and `tst_shell` names the palette.

Three things about it worth keeping straight.

- **`2.0` in L*, not in sRGB levels.** It is PAGEdesigner's `Flat::ToneMinDL`,
  and it is the same number because a rung is the same thing in both builds.
  Stating it in channels would not work: 13/255 off black is dL\* 3.6 and the
  same 13/255 off white is dL\* 0.5, so "`Base` is seven levels off `Window`"
  is a sentence with no fixed meaning. Jan's own scheme is exactly that case —
  `#0d0d0d` against `#141414`, seven levels, and **dL\* 2.68**, which clears the
  floor. It is the margin that is thin, not the separation; the point of the
  check is that a wallpaper change cannot take it away.
- **All three rungs, where PAGEdesigner checks two.** Its chrome is L0 and its
  panels L1, so two rungs are the whole of what a field can sit on there. Here
  the bars are L2, and a spin box sits in a bar as readily as a line edit sits
  on a panel. A popup is the same test from the other side: it opens over
  whichever of the three is under it.
- **The role does not change.** Both rows still read `QPalette::Base` and the
  table above still says `Base`; `tools/check-theme.mjs` holds the two tables
  against each other and would fail if one moved without the other.

**The menu bar is L0 and not L2**, and that is load-bearing rather than a
detail. A menu bar that moves a rung with the icon bars leaves nothing told
apart from anything and the top of the window is one field with three rows of
icons floating in it — which is the state PAGEdesigner's JAN-361 was raised to
correct, and Jan's instruction there was two surfaces and not one: *"make the
icon bars darker grey"*, *"the menu left black"*. It is also what lets the menu
bar keep its hairline underside while every other chrome seam loses one: the
seam JAN-509 leaves standing is the one between chrome and what is **not** the
same chrome, and that is only what this edge is while the two sides are
different rungs.

**`--text` is one token doing two jobs.** The set has a single text colour, used
both for a label on the chrome and for what you type into a field; the palette
has `WindowText` for the first and `Text` for the second. Chrome is most of the
window, so `WindowText` wins. On a scheme where the two differ — Jan's
MaterialYouLight has `#424753` and `#191c22` — field text is the chrome's ink
rather than the desktop's field ink. Splitting the token is the honest fix and
has not been done.

**`--theme-name` resolves to `light` or `dark`**, whichever the desktop's
`Window` colour is nearer, and that choice does two things: it picks the baked
set that answers for everything §3.10 keeps, and it picks the chevron images
(§9 rule 2) — an image cannot inherit a colour, so a drop-down's arrow is the
nearer baked pair's rather than the desktop's.

**A scheme change is followed without a restart.** matugen regenerates Jan's
scheme whenever his wallpaper changes. It arrives by one of two routes and
leaves by one: either the scheme file changes and `SuiteTheme::SchemeFollower`
puts the new colours on the application, or the platform tells Qt and Qt
announces it — and both end as `QEvent::ApplicationPaletteChange`, on which
`ModernStyle` re-applies the font, the stylesheet and the icon cache. It hears
the event on a top-level window that is never shown rather than through an
event filter on the application: the filter would be called for every event
delivered to anything, which is the 5ms a frame `docs/FORMATS.md` §31.2
measured and gave back. Two things that
change do *not* reach: a modal dialog that is **already open** keeps the colours
it was built with (`Studio` and the export preview set a stylesheet of their
own), and an icon on a **menu item or a tab** keeps its tones until it is next
built, because a `QIcon` is a set of rendered pixmaps and only a toolbar button
carries the icon id needed to re-render it.

**Where the choice is kept: the suite's file, not ours.** The control is
`View ▸ Appearance ▸ (Follow desktop, Light, Dark)` (UI-SPEC §3), with the same
three modes on the Preferences dialog's **Appearance** page. Both write
`~/.local/share/justapps/theme.json` — `{"mode": "auto"|"light"|"dark"}`, one
file for all eight applications in the collection — because Jan sets the scheme
once and expects every "just a…" window to follow, and a build that kept its
own copy was the one window that did not (JAN-252, JAN-253, decided on
JAN-256). `app/src/SuiteTheme.*` is all of it.

Four things about that are worth knowing before changing any of them.

- **`auto` is our empty string.** The suite spells "follow the desktop"
  `auto`; the `theme` preference and `--theme` spell it as the empty string,
  which is the preference's default. The mapping is the one part that could go
  wrong silently — their reader falls back to `auto` for anything it does not
  recognise, so a bad spelling from us would quietly set the whole suite back
  to following the desktop rather than failing. The bytes are therefore
  checked, not just the round trip.
- **It is their file, so it is resolved their way.** They expand
  `~/.local/share/justapps/theme.json` literally and do not consult
  `XDG_DATA_HOME`; resolving it through `QStandardPaths` would be more correct
  in the abstract and would stop sharing the file on a machine that moves its
  data root, which is the whole point of the change.
  `GRAPHICARTIST_SUITE_THEME_FILE` points it elsewhere, which is what lets the
  test drive this without setting the scheme of every window on the machine
  running it.
- **`preferences.json` keeps `theme` as the shared file's shadow.** Where the
  shared file exists it wins; where it does not — a machine with no suite
  installed — the preference is still the whole answer, so `load(write(s)) == s`
  is still a test (`FORMATS.md` §25.2) and no migration was needed. Every
  change that passes through the window writes both.
- **Following a change made elsewhere is a file watch, not a palette event.**
  `SuiteTheme::Follower` watches the path *and* its directory and re-watches on
  every wake, for the same reason the suite's own `_ThemeFollower` does: the
  file is replaced by write-to-temp-and-rename, so the inode being watched is
  gone after the first change and a path watch alone follows exactly one and
  then goes deaf. `ApplicationPaletteChange` cannot stand in for this — it says
  nothing about a *fixed* Light or Dark chosen in another application, because
  the desktop has not changed.

**What sharing the mode does not fix.** One thing, measured rather than
assumed: **the write reaches them at their next launch, not live.** JAN-256's
card said the seven applications watch this file; they do not. Each one's
`QFileSystemWatcher` is on the desktop *scheme* file —
`_ThemeFollower._rewatch` watches `theme_scheme_path()` and its directory, and
the only other watcher in the suite is `collectionofapps`' on Documents and
Pictures. So this build follows them within a frame, and they follow this build
when they next open. Making that symmetrical is a change in their tree, not
ours (JAN-310).

**Where the roles come from: the desktop's scheme file.** The table above says
which role answers for each token. This says where the roles themselves come
from, and until JAN-311 it was the one part of "Follow desktop" that was still
two settings: the suite builds its palette from
`~/.local/state/caelestia/scheme.json` and this build took
`QGuiApplication::palette()`, which in Jan's session comes from
`~/.config-ii/kdeglobals`. Measured on 2026-12-04, `Window` was `#0d0d0d`
there and `#1d2027` here — both matugen's output from the same wallpaper, both
dark, neither wrong, and not the same dark. With the shared mode saying `auto`,
DRAWmaster and a just a... GRAPHICartist window side by side were visibly in
two schemes.

So the scheme file is read here as well, by the same table, and the palette
built from it is put on the application (`SuiteTheme::schemePath`,
`schemePalette`, `applyScheme`). Four things about that:

- **It is their file and their table.** The path is `$JUSTA_SCHEME_FILE`, else
  `$XDG_STATE_HOME/caelestia/scheme.json`, else
  `~/.local/state/caelestia/scheme.json` — `theme_scheme_path()` in
  `apps/draw/draw.py`, line for line, environment variable included, because
  the override is how a light scheme is tried on without touching Jan's
  desktop settings. `kScheme[]` in `app/src/SuiteTheme.cpp` is their
  `THEME_ROLES`: the two copies being the same table is the entire point, so it
  is quoted rather than re-derived.
- **`surfaceContainer` is `Window`, and `background` is not.** Measured on
  JAN-208 in their tree: Material You's `background` is the backdrop *behind*
  everything and is `#000000` on Jan's scheme, so mapping it onto `Window` left
  no headroom under it: the step below the surface clamped and handed the base
  back, and the canvas stage and the dock beside it became one unbroken black
  field exactly where the screenshot has a clear edge. A step away from the
  surface is how half this table's derivations are defined, so that is a
  collapse this build would have had as well. The chain never falls through
  to `background` while any container role exists. `Base` is
  `surfaceContainerHigh`, the rung `surfaceContainer` vacated, for the reason
  recorded there: it is the only candidate that steps *toward* the text colour
  in both polarities.
- **No scheme file is Qt's palette, as before.** That is every machine that is
  not Jan's, and it is not a fault: a GNOME or a KDE session fills Qt's palette
  properly and the portal announces a change of it, which arrives as
  `QEvent::ApplicationPaletteChange` and is handled below. Nothing is
  half-built either — a scheme with no window colour in it is no palette at
  all, because half a palette would be worse than the platform's whole one.
- **A new wallpaper arrives through the file as well.**
  `SuiteTheme::SchemeFollower` watches the scheme file the way
  `SuiteTheme::Follower` watches the mode file — path plus directory,
  re-watched on every wake, 120ms settle — because matugen replaces it by
  write-to-temp-and-rename, which is exactly what that pattern is for. It sets
  the palette and nothing else: Qt raises the palette-change event itself, and
  that is the path that already repainted the chrome.

There is deliberately no counterpart to the suite's `theme_mirror`. A fixed
Light or Dark is answered here by the baked sets above, so this build never has
to invent a light palette out of a dark one; the scheme file only ever says
what the desktop is wearing.

### 3.10 What keeps its own ink

The canvas is not chrome. These resolve from the baked set — the light one or
the dark one, per `--theme-name` above — on every desktop, and each one is a
decision rather than an omission:

| Token | Why |
| --- | --- |
| `--page` | paper is white |
| `--grid`, `--grid-major` | drawn on the page, not on the chrome (§3.8) |
| `--handle-fill` | the white a handle is filled with, against the artwork |
| `--pasteboard` | the desk the paper sits on: a letterbox, not a surface |
| `--page-shadow` | the page's shadow on that desk |
| `--margin-line` | drawn on the page |
| `--guide`, `--guide-dynamic` | a guide must stay distinct from the selection, which *is* the desktop's highlight |
| `--node-sharp`, `--node-smooth`, `--node-symmetric`, `--node-smart` | four node types that have to stay apart from **each other**; they are a set, not an accent |
| `--fill-path` | drawn over the artwork and needs contrast with the page, not with the chrome |
| `--danger`, `--warn`, `--ok` | a signal colour is a state. Red means stop on every desktop |
| `--elev-1`, `--elev-2` | shadow strings for the HTML mockups; QSS has no `box-shadow` and the Qt build does not read them |

The grey ramp (§3.1) is not re-resolved either: it is the source the baked sets
are built from and nothing paints with it directly.

### 3.11 Glass

Glass mode (§1 rule 2) makes the window see-through and lets the desktop frost
what is behind it. That is PAGEdesigner's Route A (JAN-1124), and it decides what
a glass token can mean: the application does not paint frost and cannot ask for
more of it in one place than another. All it can choose, layer by layer, is **a
tint and how solid that tint is painted**.

**The table is PAGEdesigner's.** Jan chose the look by eye on PAGEdesigner —
strong glass in both themes, no grain (JAN-1134) — and asked for the same glass
in this application (30 December 2026, JAN-1137), so the two match side by side.
`spec/glass-tokens.json` is PAGEdesigner's `glass` object, value for value, and
`tools/check-glass.mjs --pd <pagedesigner>` fails on any difference between the
two, and between that file and this table. Change it in PAGEdesigner first.

**How the window is built.** The window is one **sheet**, painted once in one
tint (`--glass-sheet`). The menu bar, the Standard and context bars, the Drawing
tool column, the rulers and their corner, the status bar and the hint bar paint
nothing of their own over it, so all of them are one tint at one solidity and
cannot drift apart. Each group of Studio panels, and the bottom dock, is a
**card** painted *over* the sheet (`--glass-panel`), with a rim and a gap round
it. A field or a list in a panel is one more layer over the card
(`--glass-field`). The area round the page *replaces* the sheet with its own tint
and solidity (`--glass-desk`), and the pasteboard band (§12.2) is the desk
painted twice, so it stays a band you can see the edge of.

| Token | Light tint | Light | Dark tint | Dark | Region |
| --- | --- | --- | --- | --- | --- |
| `--glass-sheet` | `#f6f0fa` | `0.45` | `#181320` | `0.25` | the one sheet under the whole window: the menu bar, the icon bars, the tool column, the rulers, the status bar and the hint bar wear it and paint nothing of their own |
| `--glass-desk` | `#9690a0` | `0.72` | `#0f0c14` | `0.56` | the area around the page, painted in place of the sheet |
| `--glass-panel` | `#ffffff` | `0.28` | `#ffffff` | `0.06` | a Studio panel group's card, painted over the sheet |
| `--glass-panel-rim` | `#ffffff` | `0.71` | `#ffffff` | `0.24` | the card's 1px rim |
| `--glass-tab` | `#ffffff` | `0.16` | `#ffffff` | `0.05` | a panel tab at rest, over the card |
| `--glass-tab-selected` | `#ffffff` | `0.43` | `#ffffff` | `0.13` | the open panel tab |
| `--glass-tab-border` | `#000000` | `0.16` | `#ffffff` | `0.11` | a panel tab's 1px border |
| `--glass-field` | `#ffffff` | `0.35` | `#000000` | `0.2` | input boxes and lists inside a panel, over the card |
| `--glass-edge` | `#ffffff` | `0.71` | `#ffffff` | `0.35` | the window's rim, at the top of the window |
| `--glass-text` | `#000000` | `1` | `--text` | `1` | text anywhere in the glass window |
| `--glass-text-muted` | `#000000` | `1` | `--text` | `1` | secondary text in the glass window — the hint bar, the status bar, the ruler's numerals, units, tabs — the same colour as ordinary text |
| `--glass-text-faint` | `#565656` | `1` | `#6e6e6e` | `1` | dimmed text in the glass window |

**The shapes that go with the table** are PAGEdesigner's too: a card has corner
radius `10` and a gap of `5`px round it; the window rim is `1.5`px wide with
corner radius `18`, full strength at the top, 55% of it a quarter of the way down
and 35% at the bottom (`Glass` in `app/src/Glass.h`).

**Readable on any wallpaper.** The solidities above are a *starting point*: the
sheet is painted at that solidity or at the least solidity where text reads,
whichever is more solid, and never less. The desk is never less solid than the
sheet. The rule is §8's 4.5 to 1 for ordinary and secondary text on every layer
text sits on — the sheet, a card, a card with a tab at rest or open, and a card
with a field — against every colour the frost can put behind the window, aiming
at 4.6. The app reads which wallpaper the desktop shell shows
(`background.wallpaperPath` in `$XDG_CONFIG_HOME/illogical-impulse/config.json`),
averages it into 32px cells, and applies how Hyprland finishes its frost
(`decoration:blur:contrast`, `brightness`, `vibrancy`). When it cannot find out,
the backdrop is the worst there is, pure white and pure black. This is
PAGEdesigner's calculation, carried over unchanged (`Glass::sheetColour()`).

**What is never glass.** The page and everything drawn on it. Flyouts,
dialogs, floating panels (and the floating tool column), torn-off panels and
the Startup Assistant stay solid: they float over the drawing and are windows
the desktop is not asked about.

**The pop-ups (JAN-1156, PAGEdesigner's JAN-1152).** Menus (the menu bar's,
right-click menus, a button's pull-down), a combo box's list and tooltips wear
glass only while the window does *and* the desktop frosts pop-ups too.
Hyprland has one switch for every application's pop-ups,
`decoration:blur:popups`, which ignores a window's `no_blur` rule; with it off a
see-through pop-up would be clear glass, so with it off they are app.qss's
solid `--surface-raised`, as before. Each is made see-through before its native
window exists (`Glass::installPopupGlass`, Hyprland only), paints the window's
sheet under itself, never less solid than `decoration:blur:popups_ignorealpha`
(Hyprland drops a pop-up's pixels below it, `Glass::popupSheetColour`), and
carries glass text through `app/resources/glass-popups.qss`, appended after
glass.qss only then. The edge and the highlighted row stay as they are. On
Windows pop-ups stay solid: only the main window asks Windows for Mica.

**The seams.** The menu bar's hairline underside stays in glass mode exactly as
in solid mode. **There is no line under the horizontal icon bars**: the
`QFrame#sep` rules under the Standard and context bars, and the others between
chrome surfaces, are see-through in glass mode, and the bars, the rulers and
their corner are all the one sheet (`tst_shell` fails if a line comes back).

### 3.12 The see-through window

- **One stored setting, off by default:** `glass` in `preferences.json`
  (`Prefs::Settings::glass`). `GRAPHICARTIST_GLASS=1` forces it on for one run
  and `=0` forces it off, without touching the file. `graphicartist --glass
  on|off` stores it and opens no window.
- **The window is made see-through only before it exists**, so only when glass
  is wanted, the platform is a Wayland or a Windows desktop, and the run is not
  photographing (`--screenshot`, `--measure`, `--howto-shots`). The offscreen
  platform — the tests and every picture the window takes of itself — is solid.
- **See-through is not glass.** Until the desktop says it is frosting this
  window, every surface is painted solid and the window is the solid look. On
  Hyprland the app asks over its socket (`getoption decoration:blur:enabled`,
  `getprop <window> no_blur`, `getprop <window> opaque`); on Windows it asks
  Windows for Mica behind the window, which needs Windows 11 22H2 (build 22621)
  or later with Transparency effects on. No answer is solid.
- **Glass from the first frame (JAN-1156).** The desktop can only answer for a
  window that is on the screen, so a window that waited opened solid and turned
  to glass once the answer came, restyling every built widget. The last answer
  is kept in `preferences.json` (`glassDesktop`: `frosts`, `frostsPopups`,
  `popupFloor`), and the next start puts glass into the stylesheet and onto the
  window's `glass` property before any widget exists
  (`Glass::FrostWatch::presume`). The desktop is still asked every start; a
  different answer wins, restyles once, and is kept for the start after.
- **What wears glass:** the docked chrome only, through `app/resources/glass.qss`,
  appended to `app.qss` while glass is on. Its selectors start at
  `QMainWindow#MainWindow[glass="true"]` — a property only the window wearing
  glass carries, so a solid window open beside it keeps its surfaces — and
  reach the Studio through `#studioDock` and
  `#bottomDock`, so floats, menus and dialogs keep their solid surfaces. The
  desk and the rulers paint themselves, and *replace* what is under them
  (`CompositionMode_Source`) so a scroll cannot smear.
- **Changing the setting** takes effect at once in a window opened with glass on
  (off, and on again). Turning it on in a window opened with it off takes effect
  at the next start.

---

## 4. Typography

Dense desktop UI, so one family and four sizes. No webfont — we use the
platform UI face so the chrome matches the host OS.

```
--font-ui:   "Inter", "Segoe UI Variable Text", "Segoe UI", -apple-system,
             "SF Pro Text", "Noto Sans", "DejaVu Sans", sans-serif;
--font-mono: "JetBrains Mono", "Cascadia Mono", "SF Mono", "DejaVu Sans Mono",
             ui-monospace, monospace;
```

| Token | Size / line-height | Weight | Use |
| --- | --- | --- | --- |
| Token | Size / line-height | Weight | Use | PAGEdesigner |
| --- | --- | --- | --- | --- |
| `--type-micro` | 12px / 14px | 500 | ruler numerals, badge counts | `--type-xs` |
| `--type-small` | 13px / 16px | 400 | panel sub-labels, units suffixes, status bar | `--type-sm` |
| `--type-body` | 14px / 18px | 400 | **the default** — menus, toolbars, inputs, panel labels, hint bar | `--type-md` |
| `--type-strong` | 14px / 18px | 600 | panel tab labels, active menu, section headers | — |
| `--type-title` | 16px / 20px | 600 | dialog titles, floating panel title bars | `--type-lg` |
| `--type-numeric` | 14px / 18px | 400, `tabular-nums` | every numeric field, X/Y/W/H readouts, zoom % | — |

The whole scale moved up in **JAN-480**, and the right-hand column is the
reason it moved to *these* numbers rather than to a judgement of my own. Jan,
JAN-456, of the suite and in the plural: *"the menu bar of the apps is way too
small"*. PAGEdesigner answered that in its own JAN-461 and settled a five-step
scale; this application is the same chrome on the same desktop, and two sibling
applications cannot disagree about how big a menu is by a point. So every size
here is one PAGEdesigner already ships, matched by **role** and not by delta —
which is why `--type-micro` gained three points and `--type-title` four, rather
than the flat two the card that opened this asked for. A ruler numeral and a
dialog title are not the same distance from the eye and did not need the same
step.

"Dense first" (§1 rule 1) is about **rows**, not about type: a 22px row set in
14px is not dense, it is cramped. So §5.2's row metrics moved up with the
sizes and §5.1's *spacing* did not — the rows grew, the air between two of them
is the air it always was, and the density is unchanged.

Rules:

- **The line-height half of that first column is a mockup number.** Qt Style
  Sheets parse `line-height` and then ignore it, so it is honoured in
  `mockups/` and nowhere in the app. Air between lines of chrome comes from
  `--sp-panel-row` and `--sp-row-pad` instead — see §5.1.
- `font-variant-numeric: tabular-nums` on **every** numeric field and readout,
  so values stop jittering during a drag.
- Letter-spacing: `0` everywhere except `--type-micro`, which gets `0.02em`.
- No italics in chrome. No all-caps labels.
- Panel tab labels and section headers are sentence case, not Title Case.
- **The chrome text size is `--type-body-size`, and it reaches the window
  through `app.qss`** — `QWidget { font-size: %{type-body-size}px; }` — as well
  as through `QApplication::setFont(Tokens::uiFont())` in `ModernStyle`. The
  stylesheet is the half that matters, and that is worth stating because
  PAGEdesigner's JAN-456 was bitten by its absence: Qt keeps a second,
  per-class font table which a platform theme fills from the desktop's own
  settings and which **beats `QApplication::setFont`**, so under Jan's
  `QT_QPA_PLATFORMTHEME=kde` that application's menu bar wore his desktop's
  10pt and did not move when its token did. A stylesheet `font-size` outranks
  that table, so this application is not exposed the same way. The cost of
  doing it in the sheet is the one PAGEdesigner avoided deliberately: a
  `font-size` on `QWidget` also outranks a `setFont` on a font picker's own
  preview, so anything here that is *showing* you a typeface has to set its
  size through a rule of its own rather than by calling `setFont`.

---

## 5. Metrics

### 5.1 Spacing

A 2px base with a 4px working rhythm — 4px is too coarse for 22px controls.

| Token | px |
| --- | --- |
| `--sp-0` | 0 |
| `--sp-1` | 2 |
| `--sp-2` | 4 |
| `--sp-3` | 6 |
| `--sp-4` | 8 |
| `--sp-5` | 12 |
| `--sp-6` | 16 |
| `--sp-7` | 24 |
| `--sp-panel-row` | 8 (`--sp-4`) |
| `--sp-row-pad` | 4 (`--sp-2`) |

`--sp-panel-row` is the vertical gap between rows **inside a panel**, and it is
a token of its own rather than a use of `--sp-4` because the two numbers answer
different questions. Within one row — a label and the field it names — 4px is
right: the parts belong together and the gap says so. Down a column of twenty
rows of 11px text it is not, and the Studio dock at 3440 × 1440 reads as a
block of prose rather than a list of controls (JAN-337). Anything stacking rows
in a panel uses this; anything spacing a row's own parts does not.

`--sp-row-pad` is the same rhythm for a **list**. A layer list and a labelled
column of fields sit side by side in the Studio dock and should be read at one
pitch, but an item view has no spacing between its rows — the gap is padding on
each of the two, so the token is half `--sp-panel-row`. Move the two together.
Note that this is the *only* place the air can come from: Qt Style Sheets parse
`line-height` and then ignore it, so a type-scale line value is a mockup
number, and on screen the spacing of a list is its item padding and its row
height.

### 5.2 Controls

| Token | px | Notes |
| --- | --- | --- |
| `--ctl-h` | 26 | input, dropdown, combo, spin box height — one 14px line, two hairlines and 4px of padding either side |
| `--ctl-h-sm` | 22 | in-panel compact rows (layer rows, swatch rows) — the same four points below `--ctl-h` it always was |
| `--btn` | 28 | square icon button in a toolbar — a 20px icon with 4px air |
| `--btn-sm` | 24 | square icon button inside a panel — a 16px icon with 4px air |
| `--btn-split` | 11 | width of a `slide` field's dropdown arrow (a `split` has no arrow half since JAN-979) |
| `--icon` | 20 | icon box; JAN-480, and PAGEdesigner's `--icon` exactly |
| `--icon-sm` | 16 | icon box for `--btn-sm` and tree chevrons |
| `--radius-sm` | 3 | a box too small for 6: tick boxes, item rows, spin buttons |
| `--radius` | 6 | controls: buttons, fields, menu items, tabs |
| `--radius-lg` | 6 | surfaces that float: dialogs, menus, popups, group boxes |
| `--radius-pill` | 999 | as round as the box goes — never written out; see below |
| `--hairline` | 1 | see §2 |
| `--focus-ring` | 2 | plus 1px offset |
| `--indicator` | 16 | the box a tick is drawn in |
| `--glyph` | 10 | the box a stylesheet chevron is drawn in — **not** moved by JAN-480: `assets/chrome` is authored on a 10×10 grid with the arrow filling it, and a glyph is not lettering |
| `--swatch` | 20 | palette swatch cell |
| `--thumb-sm` | 44 | gallery / stencil / style thumbnail — a picture, not a row of text, so JAN-480 left it |
| `--thumb-lg` | 64 | page / frame / slide thumbnail |
| `--slider-track` | 4 | |
| `--slider-thumb` | 12 | |
| `--scrollbar` | 8 | overlay scrollbars: the room reserved, at rest and hovered alike |
| `--scrollbar-inset` | 2 | the strip either side of the thumb at rest, so the thumb is 4px |

A scroll bar is a line until it is pointed at. `--scrollbar` is the room it
takes and never changes — a bar that grew under the pointer would reflow the
view it is scrolling — and `--scrollbar-inset` is how much of that room is left
empty either side of the thumb at rest, which leaves a 4px line. Hovering the
bar drops the inset and the thumb fills the 8px. Jan, 5 December, across all
three code bases: *"The scroll bars throughout the new apps seems too wide. Make
them narrower (possibly practically just lines that grow when hovered over)."*

The inset is **the bar's own padding**, not a margin on the thumb, and that is
forced rather than chosen. Qt will not carry a widget-level `:hover` into a
sub-control — `QScrollBar:hover::handle` is not a selector it honours, measured
on Qt 6.12 — and `QScrollBar::handle:hover` only fires with the pointer inside
the thumb's own rect, which at 4px wide is a target nobody hits on purpose.
Padding on the `QScrollBar` rule shrinks the groove the thumb is laid out in,
and `QScrollBar:…:hover` on the same rule fires anywhere over the bar's full
width, which is the behaviour the sentence above describes.

#### These six are not ours alone (JAN-871)

`--radius-sm`, `--radius`, `--radius-lg`, `--radius-pill`, `--scrollbar` and
`--scrollbar-inset` are **`spec/shared-metrics.json`**, which is one table
committed byte-identical to this repository, `pagedesigner` and
`just-a-collection-of-apps`. `tools/check-metrics.mjs` fails a value here, in
`mockups/tokens.css` or in `spec/tokens.json` that disagrees with it, and
`just-a-collection-of-apps`' `tools/check-metrics.py --ga DIR --pd DIR` fails
when the three copies of the table are not the same bytes.

It exists because the three had drifted apart with nothing looking: a control
was 6 in the Python suite, 3 in PAGEdesigner and **4 here**, and a dialog was 6,
6 and **8**, so the same button and the same dialog were three shapes across
three applications Jan runs side by side. The colour half of JAN-204 had already
converged — 20 `QPalette` roles through an identical chain, one 6% ladder — and
the metrics did not come with it. Three green guards in three repositories is
precisely how that survived.

The scale adopted is the Python suite's: it is the build Jan has had installed
since 4 December without objecting to it, and the only one of the three that had
a pill at all. What moved here is `--radius` 4 → 6, `--radius-lg` 8 → 6,
`--scrollbar` 10 → 8, `--scrollbar-inset` 3 → 2, and `--radius-pill` is new.
`--radius-sm` did not move, and is in the shared table rather than left here as
a local detail because it is what makes 6 safe. A tick box is 16px and a spin
button 11px; 6 on either is not a rounder corner but most of a circle, and in a
stylesheet it is a *square* one, because Qt drops a radius above half the box
instead of clamping it. PAGEdesigner gained the token in the same change and
moved its own tick box and focus ring onto it — `ModernStyle.cpp` there drew
both at `--radius`, which was 3 and is now 6, so without this they would have
converged by turning into squircles. The Python suite needs no such token: it
styles no tick box at all and leaves the corner to the platform style.

`--radius-lg` being the same 6 as `--radius` is the suite's reading and not two
tokens quietly merged: a menu is a card that happens to be above the window.
What tells a float from a control is the hairline on it (§1 principle 2), not a
rounder corner. Both names stay, because they are two different questions and a
future answer may differ again.

#### `--radius-pill`, and why it is never written out

999 is the CSS idiom: a browser clamps an over-large radius to half the box and
hands back a pill. **Qt does not clamp — it drops the rounding entirely.**
Measured on a 24px button, 12 rounds and 13 is already a square corner, so a
literal `999px` in a stylesheet draws a rectangle. That cost the Python suite
four sites before JAN-216 found them.

So `app.qss` never references `%{radius-pill}`. It references
**`%{pill-<metric>}`**, which `Tokens::value()` resolves to `Tokens::pill()` of
`px(<metric>)` — the clamp, applied to the box the pill is actually being drawn
on. There are three in the window, and they are the same three sub-controls the
Python suite makes pills of:

| reference | box | drawn |
| --- | --- | --- |
| `%{pill-scroll-rest}` | `--scrollbar` − 2 × `--scrollbar-inset` = 4 | 2 |
| `%{pill-slider-track}` | `--slider-track` = 4 | 2 |
| `%{pill-slider-thumb}` | `--slider-thumb` = 12 | 6 |

`scroll-rest` is the one box that is not itself a token, because the thumb at
rest is a derivation and the shared table checks it as one. It is computed from
the two scroll-bar tokens in `Tokens.cpp` rather than read from the shared file,
so that moving `--scrollbar` moves the pill with it.

The suite's segmented tab strip is **not** a pill and this build's tab bar is
not one either, which is worth saying because it is easy to assume from JAN-204's
screenshot: `QTabBar::tab` there is `FLAT_R_CARD`, a 6px card. This build's
panel tab strip draws no corner at all — it is an underline tab, selected by a
2px bottom border — and that is a difference in *what a tab is*, not in the
radius vocabulary, so JAN-871 left it alone.


Dialogs are the one place that is deliberately not dense. The chrome is packed
because §§4–9 put thirty controls in a 32px row; a dialog has six controls and
no such constraint, and borrowing the toolbar's 2px gaps for them is most of
what reads as dated.

| Token | px | Notes |
| --- | --- | --- |
| `--btn-dialog` | 32 | push-button height in a dialog |
| `--btn-min-w` | 96 | push-button minimum width, so OK and Cancel match |
| `--dialog-pad` | 16 | margin round a dialog's outermost layout |
| `--dialog-gap` | 10 | spacing between its rows |

Two windows are *sized* rather than laid out from the region metrics, because
neither sits in the chrome: the Startup Assistant, which is the first thing the
application shows (§3's File ▸ Start Screen…), and the help window Help ▸ opens.
The Assistant's height is the height of its **body**; its banner adds whatever
the artwork's own aspect ratio makes of the width, so there is no second number
here to keep in step with a PNG.

| Token | px | Notes |
| --- | --- | --- |
| `--start-w` | 840 | Startup Assistant width — three columns at 258px, which is the width a column had when there were two of them in 560 |
| `--start-h` | 420 | Startup Assistant body height, below the banner |
| `--help-w` | 920 | help window width |
| `--help-h` | 840 | help window height |

Minimum widths for numeric fields, so a toolbar never reflows mid-drag:

| Field | px |
| --- | --- |
| percentage (`100%`) | 66 |
| angle (`-180.0°`) | 76 |
| length with unit (`1234.56 mm`) | 96 |
| count (`200`) | 56 |
| point size (`0.25 pt`) | 76 |

### 5.3 Regions

Authoritative region metrics at 100%. `docs/UI-SPEC.md` §2 is the diagram that
goes with this table; these are the numbers it refers to.

| Token | px | Region |
| --- | --- | --- |
| `--region-titlebar` | 34 | custom title bar (frameless window) |
| `--region-menubar` | 48 | menu bar — **double**, JAN-480, and the one region here that is not the size of what it holds |
| `--region-toolbar` | 34 | standard toolbar (one 28px button + 3px padding) |
| `--region-context` | 34 | context toolbar |
| `--region-toolcol` | 36 | left Drawing toolbar (one 28px button + 4px padding) |
| `--region-ruler` | 22 | horizontal and vertical rulers — 12px numerals now |
| `--region-dock` | 320 | right Studio dock, default |
| `--region-dock-min` | 260 | |
| `--region-dock-max` | 480 | |
| `--region-dock-collapsed` | 30 | collapsed-to-rail width — a rail holding a 20px icon |
| `--region-botdock` | 144 | bottom dock (Pages / Frames / Storyboard / Slides) — a 64px thumbnail and a 14px label |
| `--region-botdock-min` | 100 | |
| `--region-botdock-grip` | 12 | collapsed bottom-dock grip — no text in it, so JAN-480 left it |
| `--region-objectbar` | 28 | on-canvas object bar (§9) |
| `--region-statusbar` | 28 | status bar |
| `--region-hintbar` | 26 | hint bar |
| `--region-tabstrip` | 28 | Studio panel tab strip |
| `--region-panelhdr` | 26 | panel section header inside a panel |
| `--region-doctab` | 30 | document tab strip (multiple open drawings) |
| `--win-min-w` | 1024 | minimum window width — **never scaled**, see §2 |
| `--win-min-h` | 700 | minimum window height — **never scaled**, see §2 |

Derived: total top chrome (no document tabs) = 34 + 48 + 34 + 34 = **150px**.
Total bottom chrome (bottom dock collapsed) = 12 + 28 + 26 = **66px**.
Canvas viewport at 1280×800 = 1280 − 36 − 320 = **924px** wide,
800 − 150 − 66 − 22 (ruler) = **562px** tall.

The canvas is 50px narrower and 42px shorter than it was before JAN-480, and
**24 of those 42 are the menu bar on its own** — the rest is four points each
on the title bar, the two toolbars and the ruler. Of the 50 across, 48 are the
Studio dock going to 320. That is the trade §1 rule 1 is about: chrome does
steal pixels from the canvas, and a menu bar nobody can read steals the whole
window. The bar is the one region in this table sized by what it has to be
rather than by what it holds, and the only one JAN-480 moved by more than four
points.

`--region-dock` went 272 → 320 with the type, which is PAGEdesigner's own
JAN-461 arithmetic for the same strip. Measured on the real window either side
of the change: **three Studio tabs are fully visible before and after**, and the
fourth went from a half-readable `Trans…` to a sliver of its icon. Both states
reach the rest through the strip's own `‹ ›` overflow, and three visible tabs is
exactly where PAGEdesigner landed. 320 is where this stops rather than a width
that fits everything: each further tab costs the canvas about 40px across, and
§1 rule 1 spends that the other way.

A 48px bar does not centre its own items — Qt lays them out flush and the 4px
padding `app.qss` used to carry left the menu titles pinned to the top with
half a bar of nothing underneath. The padding is computed instead, from
`(--region-menubar − the lettering's own height − --hairline) / 2`, because
what the lettering costs depends on which of `--font-ui`'s families is
installed on the machine. `Tokens.cpp`'s `derivedMetric` is where that happens
and `%{menubar-item-pad-v}` is how `app.qss` asks for it; it is the one length
in that file not looked up in this one.

### 5.4 Elevation

Three levels only.

| Token | Value | Use |
| --- | --- | --- |
| `--elev-0` | none | docked chrome |
| `--elev-1` | `0 1px 3px rgba(0,0,0,.14), 0 0 0 1px var(--border)` | toolbar flyouts, dropdowns, colour popups |
| `--elev-2` | `0 4px 16px rgba(0,0,0,.22), 0 0 0 1px var(--border)` | floating panels, modal studios, dialogs |

Dark theme doubles the alpha on both (`.28` / `.44`) because shadows on dark
surfaces otherwise disappear.

### 5.5 Motion

Desktop tools must feel instant. Nothing on the interaction path is animated.

| Token | Value | Use |
| --- | --- | --- |
| `--dur-0` | `0ms` | hover, press, checked state, tool switch, panel switch |
| `--dur-1` | `90ms` | flyout and dropdown open/close fade |
| `--dur-2` | `150ms` | panel collapse/expand height, dock resize snap |
| `--ease` | `cubic-bezier(.2,0,.3,1)` | |

`prefers-reduced-motion: reduce` sets `--dur-1` and `--dur-2` to `0ms`.
Canvas pan/zoom is never tweened by CSS — it is driven by the renderer.

---

## 6. State matrix

Every chrome control resolves its appearance from this table. There are no
per-component exceptions.

| State | Background | Border | Icon tone | Text |
| --- | --- | --- | --- | --- |
| rest | transparent | none | `--icon-base` / `--icon-accent` | `--text` |
| hover | `--surface-hover` | none | unchanged | `--text` |
| pressed | `--surface-sunken` | none | unchanged | `--text` |
| checked (active tool / toggle on) | `--surface-active` | `--hairline` `--accent` | `--icon-*-active` | `--text` |
| checked + hover | `--surface-active` blended 8% with `--surface-hover` | `--hairline` `--accent` | `--icon-*-active` | `--text` |
| disabled | transparent | none | `--icon-disabled` | `--text-faint` |
| focus (keyboard only) | per above | `--focus-ring` `--border-focus`, 1px offset | unchanged | unchanged |

Notes:

- Focus ring is `:focus-visible` only — never on pointer interaction.
- A **split button** shows hover on the half under the cursor, not the whole
  control, so it is obvious whether you are about to re-apply the current value
  or open the gallery.
- Disabled controls keep their layout box. Context toolbars never reflow because
  something became unavailable; they grey out in place.

---

## 7. Density modes

| Mode | Multiplier applied to §5.2 and §5.3 | Type scale |
| --- | --- | --- |
| Compact | 1.00 | as §4 |
| Comfortable (`P8`) | 1.15, rounded to even | +1px on body/strong/title |

Only the two multipliers exist. Components never hard-code a pixel value that
isn't a token, which is what makes a single multiplier sufficient.

---

## 8. Contrast audit

Checked with WCAG 2.1 contrast ratio against the surface each token actually
sits on.

| Pair | Light | Dark |
| --- | --- | --- |
| `--text` on `--surface-chrome` | 13.6:1 | 12.1:1 |
| `--text-muted` on `--surface-chrome` | 5.9:1 | 7.2:1 |
| `--text-faint` on `--surface-field` | 2.9:1 ⚠ disabled/placeholder only | 3.4:1 ⚠ |
| `--icon-base` on `--surface-chrome` | 5.9:1 | 7.2:1 |
| `--icon-accent` on `--surface-chrome` | 4.6:1 | 4.9:1 |
| `--accent` on `--surface-chrome` | 4.8:1 | 5.1:1 |
| `--text-on-accent` on `--accent` | 4.9:1 | 8.8:1 |
| `--danger` on `--surface-chrome` | 4.7:1 | 5.3:1 |

`--text-faint` deliberately fails AA; it is only ever used for disabled text and
placeholders, which WCAG exempts. Nothing a user needs to read uses it.

---

## 9. How the tokens reach a widget

Two mechanisms, and the line between them is not a matter of taste.

**`app/resources/app.qss` — the stylesheet.** Surfaces, borders, radii, colour,
padding and spacing, for every widget class the application builds. Token
references (`%{accent}`) are substituted at load time from `spec/tokens.json`,
so no colour or metric is ever written in it literally.

**`app/src/ModernStyle.cpp` — the style.** The *glyphs*: the tick in a check
box, a tree's branch marker, a menu's submenu chevron, a header's sort arrow. A
stylesheet cannot draw a shape — it can only point a rule at an image — so
these are painted with QPainter from the same tokens, antialiased and at
whatever `--ui-scale` is in force. It also gives a dialog `--dialog-pad` of
room in `polish()`.

Three rules keep the two from fighting, each of which has already cost this
project a visible defect, and `tools/check-qss-coverage.mjs` enforces all three
as a build step:

1. **A widget class with no rule is drawn by the platform style.** A type
   selector covers subclasses but not siblings — `QDoubleSpinBox` is
   `QSpinBox`'s sibling under `QAbstractSpinBox`, and naming the wrong one left
   every fractional field in the application bevelled next to a flat one.
2. **A rule for a glyph pseudo-element takes that glyph away from the style.**
   Qt stops asking for it, so `QComboBox::down-arrow { width: 7px }` with no
   `image:` draws *nothing*: that is why every drop-down in the application was
   empty. Either give the rule an image — `tools/build-chrome-glyphs.mjs` emits
   the chevrons, one file per theme, because an image cannot inherit a colour —
   or delete the rule and let the style draw it.
3. **The pseudo-element comes before the state.**
   `QComboBox:disabled::down-arrow` parses, and then draws the glyph a second
   time at the size of the whole field, across the text.

Both themes' glyph files are generated from the tokens, so a colour still has
exactly one home. Re-run `node tools/build-chrome-glyphs.mjs` after changing
`--text-muted` or `--text-faint`; `tools/run-app.sh` does it for you.
