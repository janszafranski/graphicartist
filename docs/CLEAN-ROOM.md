# Clean-room rules

Jan asked for this app to be built "from the ground up / in a cold room". That
is a working method, and it is not optional. Every contributor follows it.

## Allowed inputs

- The **published DrawPlus X8 user guide** (`docs/reference/`) — Serif's own
  description of what each tool does. This is our behavioural specification.
- Published marketing pages, manuals, tutorials, and help text describing
  behaviour.
- Screenshots **used to measure layout** (panel widths, control order, row
  heights) and to understand workflow.
- Open file-format and graphics standards: SVG, PDF, EPS, PNG, TIFF, OpenType.

## Forbidden inputs

- Disassembling, decompiling or reverse-engineering any Serif binary.
- Copying any Serif source code, if it ever surfaced.
- Shipping any Serif asset: icons, cursors, brush/texture bitmaps, stencil and
  gallery artwork, sample documents, help text, or UI strings copied verbatim.
- Reading or writing Serif's proprietary `.dpp` / `.dpx` formats by
  reverse-engineering them. (If `.dpp` import is ever wanted, it needs its own
  decision — see "Open questions" below.)

## What "looks the same" means here

We reproduce **layout, information architecture and interaction** — tool order,
panel docking, context-toolbar behaviour, what each slider does, keyboard
shortcuts, the hintline at the bottom. We draw **our own** icon set in the same
visual register (16px, flat, two-tone) and write **our own** labels and tooltips.
Where DrawPlus wording is the clearest possible name for a thing ("QuickShape",
"Studio tab", "hintline"), we rename it in the UI and keep the DrawPlus term
only in internal notes and in `docs/FEATURE-PARITY.md`:

| DrawPlus term | Our UI term |
| --- | --- |
| QuickShapes | Smart Shapes |
| Studio tabs | Panels (the right-hand dock is the "Studio") |
| Hintline | Hint bar |
| Rostrum Camera | Presentation Camera |
| PhotoLab | Photo Filters |
| Cutout Studio | Cutout |

Functional imitation of a discontinued product is ordinarily fine; copied
artwork, copied text and copied code are what create exposure. Keep the line
exactly there. If a task seems to require crossing it, stop and raise it on the
umbrella task instead of improvising.

## Open questions for Jan

1. **Importing existing `.dpp` files.** *Answered, and the answer held.* The
   safe route was always "export it to SVG from something that reads it, and
   import that", and `just a DRAWcreator` turned out to be that something.
   `just a... GRAPHICartist` opens a `.dpp` by running `drawcreator --export`
   and reading the SVGs back (FORMATS §32), so nothing in **this** repository
   parses a Serif format. Direct `.dpp` parsing stays out of scope.
2. **Distribution.** Personal/internal use is assumed. Public release under this
   name and with this look would want a second opinion first.

## Third-party code

Every vendored dependency goes in `docs/THIRD-PARTY.md` with its licence. MIT /
BSD / Apache-2.0 / ISC only. No GPL in shipped code; no code of unknown
provenance, including anything that looks like it was lifted from a commercial
product.
