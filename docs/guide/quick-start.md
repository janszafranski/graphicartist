# Quick Start

Ten minutes in **just a… GRAPHICartist**, from an empty page to a drawing you
have saved and exported. If you have used a vector drawing application before,
the shape of this will be familiar; the one thing worth reading anyway is
**The context toolbar**, which is where most of the controls in this
application live.

---

## The window

Five regions, in the order you will use them.

| Region | Where | What it is |
| --- | --- | --- |
| Standard toolbar | across the top | New, Open, Save, Print, Export, Cut/Copy/Paste, Undo/Redo, zoom |
| Context toolbar | the row below it | the controls for whatever tool you have picked — it changes completely as you change tools |
| Drawing toolbar | left edge, vertical | the tools themselves. A button with a small corner arrow is a flyout: press and hold to see the rest of the group |
| Studio | right edge | Colour, Swatch, Line, Transparency, then Brushes, Styles, Gallery, Stencils, then Layers, Pages, Arrange, Align, Transform, Pressure |
| Hint bar | across the bottom | one line about whatever you are pointing at, or about the tool you are holding |

The hint bar is worth a glance whenever something is not doing what you
expected. It is the fastest answer in the application.

## Draw something

1. **Pick a shape.** Press `Q` for Smart Shapes, or press and hold the Smart
   Shapes button on the Drawing toolbar and pick one of the fourteen — square,
   ellipse, star, arrow, heart, spiral, speech bubble and the rest.
2. **Drag on the page.** Hold `Shift` while you drag to keep it square or
   circular. Smart shapes keep their parameters after you draw them: select one
   and drag the small handles on it to change the number of star points or the
   corner radius, without turning it into a dead outline first.
3. **Colour it.** With the shape still selected, click a swatch in the
   **Colour** panel at the top right. It lands on whichever half of the
   fill/line swatch pair is in front — click the other half to aim at the
   other one, or turn the link on to set both at once. With nothing selected
   at all, a colour sets the default the next shape will be drawn with.
4. **Draw a line.** Press `P` for the line tools. Pencil draws freehand and
   fits a curve to it as you go; Pen places Bézier segments click by click;
   B-Spline draws through a polygon framework. With the Pen, finish an open
   path by pressing `Enter` or double-clicking, and close a shape by clicking
   its first node again. `Esc` abandons a path you have not finished.
5. **Fix the curve.** Press `N` for the Node tool and drag a node or one of its
   handles. The context toolbar switches the selected node between sharp,
   smooth and symmetric, and adds, deletes, joins and breaks nodes.

## Move, scale, rotate

Press `V` for the Pointer. Drag an object to move it; drag a corner handle to
scale it; hold `Shift` to keep the proportions. Press `R` for Rotate and drag
outside the selection to turn it, or drag the centre marker first to turn it
around somewhere else.

Select several objects with a rubber band, or by holding `Shift` and clicking
each one. `Ctrl+G` groups them, `Ctrl+Shift+G` ungroups.

## The context toolbar

The row under the Standard toolbar is **the** control surface of this
application. Pick the Pencil and it offers smoothing and the stroke width; pick
the Node tool and it offers node types; select a text object and it offers the
font, the size and the alignment. There are thirty-two of these rows and they
are the reason there are so few dialogs.

Two things follow from that:

- If a control you want is not on screen, you are probably holding the wrong
  tool. Pick the tool that owns the thing you want to change.
- When the window is too narrow for a whole row, the end of it collapses into a
  chevron at the right-hand end rather than wrapping onto a second line. The
  controls are still there.

## Save and export

`Ctrl+S` saves a **`.jai`** document — the application's own format, a zipped
bundle of JSON and embedded pictures. That is the one to keep: it is the only
format that round-trips everything, including layers, pages, effects and live
smart shapes.

To give the drawing to somebody else, use **File ▸ Export ▸ Picture…** for PNG
or JPEG, or **File ▸ Export ▸ SVG** for a vector file other applications can
read. **File ▸ Publish PDF…** writes a PDF, and **File ▸ Print…** will print to
a file if the machine has no printer attached.

Autosave is on by default and writes a recovery snapshot every five minutes. If
the application stops without closing, the next start offers that work back
before you draw anything. Change the interval, or switch it off, in
**Tools ▸ Options…**.

## Where to go next

The **User Guide** — `Help ▸ User Guide` — covers the same ground in order and
then keeps going: fills and gradients, transparency, line styles, text on a
curve, pictures and the photo tools, filter effects, blends and warps, layers
and master pages, the three animation modes, and printing.

---

## The shortcuts worth learning first

| Key | |
| --- | --- |
| `V` `N` `R` `H` `Z` | Pointer, Node, Rotate, Pan, Zoom |
| `P` `Q` `T` | line tools, Smart Shapes, Text |
| `G` `B` `E` | Fill, Brush, vector-edit tools |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo |
| `Ctrl+Shift+P` | Fit the page in the window |
| `Ctrl+1` | Actual size |
| `Ctrl+G` / `Ctrl+Shift+G` | Group / Ungroup |
| `Ctrl+Shift+Q` | Convert to curves |

## Every keyboard shortcut

The whole keyboard, from the same list the User Guide's and the window's come
from. **Help ▸ Keyboard Shortcuts…** changes any of them.

@shortcuts

In this guide's own window: `Esc` or `Ctrl+W` closes it, `Ctrl+P` prints it,
`F11` fills the screen with it, `Ctrl+-` and `Ctrl++` make the text smaller and
bigger, and `Ctrl+0` puts it back to 100%.
