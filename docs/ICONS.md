# Icon set

266 icons, 16×16 SVG, two-tone, drawn by us. Source of truth is the geometry
table in `tools/build-icons.mjs`; the SVG files in `assets/icons/` are generated
from it.

```
node tools/build-icons.mjs    # table -> assets/icons/
node tools/lint-icons.mjs     # the §6 checks, over the emitted set
node tools/icon-sheet.mjs     # contact sheet, both themes
```

Commit the table change and the regenerated SVGs together.

> **Clean-room.** Every path in this set was written from scratch as geometry in
> the builder. Nothing is traced, auto-vectorised or sampled from a Serif asset,
> and nothing here imitates Serif's icon artwork. We match the *register*
> (16px, flat, two-tone, dense toolbar) because that is what a toolbar this
> dense needs — not the drawings. See `docs/CLEAN-ROOM.md`.

---

## 1. Why generated

266 icons have to agree on a 16px grid, a 1px stroke, half-pixel alignment and a
two-tone class contract. A table enforces that; 266 separately hand-edited files
drift within a week. It also means a restyle — different stroke weight, a
three-tone variant for a high-contrast theme, a 20px grid for the Comfortable
density mode — is one change to the emitter rather than 266 edits.

The builder emits three things into `assets/icons/`:

| File | Use |
| --- | --- |
| `<name>.svg` | one standalone file per icon, self-contained, usable in `<img>` |
| `sprite.svg` | all icons as `<symbol id="ic-<name>">`, for `<use href="sprite.svg#ic-pointer">` |
| `index.json` | `{ name, category, label, hint }` — drives tooltips, the hint bar, and tests |

The renderer uses the sprite. The standalone files exist for documentation,
design review, and anywhere a plain `<img>` is simpler.

---

## 2. Drawing rules

Non-negotiable, and enforced by the lint step in §6.

1. **16×16 viewBox. Live area 1.5 → 14.5.** The outer 1.5px is bleed; nothing
   load-bearing goes there. A 16px icon centred in a 26px button then has a
   comfortable 5px of air.
2. **Strokes sit on half-integers, fills on integers.** `stroke-width: 1`
   centred on `x.5` covers exactly one device pixel **when the icon is drawn at
   16px, or at a whole multiple of it**. A stroke on `x.0` straddles two pixels
   and goes grey at any size. The rule is about the grid, not about the raster
   the renderer happens to ask for — see **Sizes** in §5, because since JAN-480
   the raster at 100% is 20 and not 16.
3. **One stroke weight: 1.** Three exceptions, all deliberate, all for letterform
   abstractions where 1px reads as hairline: `text-bold`, `text-italic`,
   `text-underline`.
4. **Exactly two tones.** See §3.
5. **Round caps and joins.** Set once in the emitted `<style>`, never per-path.
6. **Silhouette identifies the icon.** Drop the accent tone and the icon must
   still be unambiguous — that is what high-contrast mode does. No two icons may
   differ *only* in where the accent sits.
7. **`shape-rendering="geometricPrecision"`.** Browsers otherwise snap curves
   inconsistently between zoom levels.
8. **No text in icons.** `text-numbering` draws 1/2/3 as paths; it is the only
   icon that depicts glyphs, and they are geometric abstractions, not a font.

---

## 3. The two-tone contract

Every icon is drawn in two tones and nothing else:

| Tone | Means | Class |
| --- | --- | --- |
| **base** | the structure — the thing you recognise the icon by | `b` stroke, `bf` fill |
| **accent** | the one part that says *what this does* | `a` stroke, `af` fill |

The accent is a single idea per icon, not decoration:

| Icon | Base | Accent |
| --- | --- | --- |
| `tool-pencil` | pencil body | the nib — where the ink comes out |
| `tool-crop` | the two crop brackets | the region you keep |
| `tool-shadow` | the object | its shadow |
| `tool-replicate` | the original | the copies |
| `node-symmetric` | the curve and its node | the two equal control handles |
| `align-left` | the alignment edge | the objects being aligned |
| `act-hidden` | the eye | the slash |

Colour comes from CSS custom properties, so icons restyle with the theme:

```css
.b, .a { fill: none; stroke-linecap: round; stroke-linejoin: round; stroke-width: 1 }
.b  { stroke: var(--icon-base,   #5a646f) }
.a  { stroke: var(--icon-accent, #3d7ad6) }
.bf { fill:   var(--icon-base,   #5a646f); stroke: none }
.af { fill:   var(--icon-accent, #3d7ad6); stroke: none }
```

The literal fallbacks are the light-theme values, so a standalone `.svg` opened
on its own still looks right. Inside the app the tokens from
`docs/DESIGN-TOKENS.md` §3.7 take over, including the `-active` and `-disabled`
variants driven by button state.

**High-contrast mode** sets `--icon-accent: var(--icon-base)`. Rule 6 above is
what makes that safe — and since §K it is a switch rather than a note:
Options ▸ Accessibility ▸ High contrast icons, `Icons::setHighContrast`.

`tools/lint-icons.mjs` holds both halves of "high-contrast-safe". An icon with
no base-toned element at all would come out blank under that switch, so it
fails. And all four tones are measured against `surface-chrome` and
`surface-raised` in both themes against WCAG 1.4.11's 3:1 floor for non-text
contrast; the lint prints the tightest margin in the set, which is
`icon-accent-active` on `surface-raised` in the dark theme at 3.10:1. Worth
knowing before anyone adjusts a grey.

---

## 4. Categories

| Prefix | Count | Covers |
| --- | --- | --- |
| `tool-` | 36 | every entry in `docs/FEATURE-PARITY.md` §B, plus the dimension sub-tools |
| `shape-` | 14 | Smart Shapes flyout members |
| `std-` | 29 | standard toolbar: file, clipboard, undo, zoom, order, transform, options |
| `node-` | 14 | node and curve editing on the Node tool context toolbar |
| `bool-` | 7 | boolean joins, contour, smart sizing |
| `align-` | 8 | align and distribute |
| `text-` | 14 | character, paragraph, list and text-flow controls |
| `panel-` | 20 | one per Studio panel, used on the dock tab strip |
| `act-` | 64 | panel actions, page/frame navigation, view toggles, studio launchers |
| `mode-` | 46 | members of `radio` runs, on the context toolbar and in the Studio panels: pen creation modes, brush and eraser nibs, connector types, vertical alignment, linked/embedded pictures, line styles, caps, joins, stroke alignment, paint categories, page view modes |
| `fx-` | 13 | one per `Fx::Kind` — the Filter Effects dialog's Add menu and its stack list |

An `fx-` icon's id is **derived** from the effect's file-format name rather
than listed anywhere — `Fx::kindIcon()` turns `dropShadow` into
`fx-drop-shadow` — so a kind cannot exist without an icon id, and a kind whose
icon file is missing shows up as the dialog falling back to a text-only entry.
Each one has to say *the shape of the change* at 16px with the accent tone
dropped — ink outside the object, ink inside it, a softened edge — because a
set of thirteen generic sparkles is a set of one icon.

A `mode-` icon exists because a `radio` run is a *choice between siblings*: its
members have to be distinguishable from each other at 16px, which a generic
icon borrowed from elsewhere in the set is not. They were added after
`mockups/context-toolbars.html` rendered every row and showed which runs had
nothing to draw.

`index.json` carries the full list with each icon's label and its hint-bar
string. `docs/UI-SPEC.md` references icons by name in the context-toolbar
tables, so every control in the spec resolves to a file in `assets/icons/`.

### 4.1 Tool coverage against the parity list

Every tool in `docs/FEATURE-PARITY.md` §B maps to an icon:

| Parity-list tool | Icon |
| --- | --- |
| Pointer | `tool-pointer` |
| Node | `tool-node` |
| Rotate | `tool-rotate` |
| Pan / Zoom | `tool-pan`, `tool-zoom` |
| Pencil | `tool-pencil` |
| Pen | `tool-pen` |
| B-Spline | `tool-bspline` |
| Straight Line | `tool-straight-line` |
| Smart Shapes flyout | `tool-smart-shape` + 14 `shape-*` |
| Shape Builder | `tool-shape-builder` |
| Flood | `tool-flood` |
| Fill | `tool-fill` |
| Transparency | `tool-transparency` |
| Brush | `tool-brush` |
| Paint / Freeform Paint | `tool-paint` |
| Erase | `tool-erase` |
| Knife | `tool-knife` |
| Crop | `tool-crop` |
| Blend | `tool-blend` |
| Shadow | `tool-shadow` |
| Replicate | `tool-replicate` |
| Clone Selection | `tool-clone` |
| Dimension + sub-tools | `tool-dimension`, `dim-auto`, `dim-horizontal`, `dim-vertical`, `dim-slanted`, `dim-angular` |
| Connector | `tool-connector` |
| Colour Picker | `tool-colour-picker` |
| Artistic Text / Frame Text | `tool-artistic-text`, `tool-frame-text` |

Plus three Drawing-toolbar buttons that are not in the §B table but are on the
toolbar in the spec: `tool-insert-picture`, `tool-filter-effects`,
`tool-presentation-camera`.

---

## 5. Using them

**In the renderer** — sprite plus a thin component:

```tsx
<svg className="ic" width={16} height={16} aria-hidden>
  <use href="/icons/sprite.svg#ic-tool-pencil" />
</svg>
```

Decorative icons (a button that already has an accessible name) get
`aria-hidden`. A bare icon button takes its name from `index.json`'s `label`.

**Hint bar.** `index.json`'s `hint` is the one-line string the hint bar shows on
hover. Icons with an empty hint (the `shape-*` family) inherit the parent
control's hint, because "Star" needs no further explanation.

**Sizes.** The artwork is one geometry on a 16px grid and every size is that
geometry scaled: `--icon` (20 since JAN-480) in toolbars and tab strips,
`--icon-sm` (16) inside panels and for tree chevrons, each multiplied by the
interface scale.

Only a raster that is a **whole multiple of 16** keeps the strokes on pixel
edges. A 1px stroke on `x.5` drawn at size S is `S/16` wide and spans
`[x·S/16, (x+1)·S/16]`, so both its edges are whole pixels exactly when `S/16`
is a whole number. A raster that is an odd multiple of 8 lands one edge of the
two; anything else lands neither. `--icon` at 20 is in that last group, which
is measured and written down in `docs/DESIGN-TOKENS.md` §2 along with why
rounding the raster to a multiple of 4 — the obvious-looking fix — is not one.

Nothing in the drawing rules changes because of that. If the decision is ever
to put the default scale back on its grid, the lever is this builder: §1's "a
20px grid for the Comfortable density mode" is the same one change to the
emitter, and the whole set moves together.

---

## 6. Lint

The check that runs over the emitted set:

- every drawn element carries exactly one of `b` / `a` / `bf` / `af`
- no `bf` / `af` on an open subpath — a fill class with `stroke: none` on an
  unclosed path renders *nothing*, which is a silent failure and was the most
  common mistake while drawing this set
- no `NaN` or `undefined` in any coordinate
- no duplicate icon names

These run as `node tools/lint-icons.mjs`, which exits non-zero on a failure.
It also checks that the index and the files on disk agree, that every icon has
a title, and that absolute coordinates stay inside the box. Path data is
exempt from the bounds check because relative commands legitimately carry
negative deltas.

Current status: **205/205 pass.**

What lint cannot catch, and so needs a human: two icons with the same
silhouette. Render the contact sheet and look at it at 16px and 32px before
adding to the set.

---

## 7. Adding an icon

1. Add an entry to `ICONS` in `tools/build-icons.mjs`:
   `name: [category, label, hint, [elements]]`.
2. Use the `p` / `r` / `c` / `l` / `pg` helpers — they take the class as the
   first argument, which keeps the tone contract visible at the call site.
3. Run `node tools/build-icons.mjs`.
4. Render the contact sheet and check it at 16px against its neighbours. The
   question to answer is "could I confuse this with anything already in the
   set?", not "is this pretty".
5. Commit the table, the SVGs, `sprite.svg` and `index.json` together.

If an icon needs more than about eight elements to read, the idea is wrong, not
the execution. Simplify the idea.
