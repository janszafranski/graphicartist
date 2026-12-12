# Files this repository did not write

Everything in this directory is input to a reader, and **none of it was written
by anything in this tree**. That is the whole point of it: a case that read our
own EPS writer's output back through our own EPS reader would be a case about
nothing, because the two would agree about a mistake as readily as about the
format. `docs/FORMATS.md` §39 is a claim about other people's files, so the
evidence for it has to be other people's files.

The drawing is the same in all three, and it is this SVG — three shapes whose
numbers are the ones `app/tests/tst_engine.cpp` asserts:

```svg
<svg xmlns="http://www.w3.org/2000/svg" width="200" height="100" viewBox="0 0 200 100">
  <rect x="10" y="10" width="80" height="40" fill="#ff0000"/>
  <path d="M100 20 C120 20 140 60 180 60 L180 20 Z" fill="#0000ff" stroke="#00ff00" stroke-width="3"/>
  <circle cx="40" cy="75" r="15" fill="#808080" fill-opacity="0.5"/>
</svg>
```

| File | Written by | What it is there for |
| --- | --- | --- |
| `cairo-shapes.pdf` | `rsvg-convert -f pdf -o cairo-shapes.pdf shapes.svg` | cairo's PDF surface: FlateDecode streams, an object stream holding the page tree, `re`/`m`/`c`/`B` paths, and an `/ExtGState` carrying the disc's 50% `/ca` |
| `cairo-shapes.eps` | `inkscape --export-type=eps --export-filename=cairo-shapes.eps shapes.svg` | cairo's PostScript surface: a prolog that **defines PDF's spellings as PostScript procedures** and a page written in them (§39.4), plus the `Tj`/`image` procedures that stand for refusals |
| `ghostscript-text.pdf` | `gs -dBATCH -dNOPAUSE -sDEVICE=pdfwrite -dDEVICEWIDTHPOINTS=200 -dDEVICEHEIGHTPOINTS=150 -dFIXEDMEDIA -sOutputFile=ghostscript-text.pdf text.ps` | a page with a line of Helvetica on it, so the **placed** route of §39.3 is exercised on glyphs that really are indices into an embedded font |

`text.ps`, the source of the third, is:

```postscript
%!PS-Adobe-3.0
/Helvetica findfont 24 scalefont setfont
1 0 0 setrgbcolor
20 100 moveto (Not ours) show
0 0 1 setrgbcolor
20 20 120 50 rectfill
showpage
```

The two cairo files are the same drawing in the two formats on purpose: it is
what lets the two readers be checked against **each other** as well as against
the drawing, and it is where the honest difference between the formats shows up
— the PDF fills and strokes one outline with a single `B`, and the EPS has to
write two paths because PostScript has one current colour and no transparency
at all.

## Clean room

These are generated from *our own* SVG by freely available converters, so
nothing here is anybody else's artwork and `docs/CLEAN-ROOM.md` is satisfied for
the same reason the generated textures and icons satisfy it. They are committed
rather than generated at test time so the cases run on a machine with no
Ghostscript, no Inkscape and no librsvg on it — a case that skips is a case that
is not evidence.
