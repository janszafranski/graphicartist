Bundled fonts — just a... GRAPHICSartist
======================================

64 display, poster, serif, script and slab faces that ship inside the binary as
Qt resources and are registered with QFontDatabase at start-up (app/src/Fonts.h).
They appear in every font picker whether or not the machine they are running on
has them installed, which is the point: a drawing made with Bebas Neue on one
machine should not silently fall back to the UI sans on another.

The same set is bundled by the rest of the just a... suite; these files are
byte-identical copies of the ones in just-a-collection-of-apps/apps/draw/fonts.

LICENCES
--------

Every file here is a freely redistributable open-licence face, and each font
remains under its own licence — which travels with the font file, in its own
`name` table. `node tools/check-fonts.mjs` reads that table back and fails the
build on a face that does not carry one, so this list cannot quietly drift away
from what is actually in the directory.

SIL Open Font License 1.1 — 57 files, 55 families:

  Abril Fatface, Alegreya Sans SC, Alex Brush, Alfa Slab One, Amatic SC
  (Regular and Bold), Anton, Archivo Black, Arvo, Bangers, Bebas Neue,
  Berkshire Swash, Bitter, Bowlby One SC, Bungee, Carrois Gothic SC, Caveat,
  Cinzel, Cinzel Decorative, Comfortaa, Cormorant, Courgette, Dancing Script,
  DM Serif Display, Finger Paint, Fjalla One, Flamenco, Fredericka the Great,
  Fredoka, Glegoo, Great Vibes, Henny Penny, Julius Sans One, Kaushan Script,
  Lato, Lobster, Lobster Two, Montserrat, Nixie One, Nunito, Oswald, Pacifico,
  Passion One, Patrick Hand SC, Playfair Display, Poppins (Regular and Bold),
  Racing Sans One, Raleway, Righteous, Sacramento, Staatliches,
  Sue Ellen Francisco, Teko, Work Sans, Yeseva One, Zilla Slab.

Apache License 2.0 — 6 files:

  Chewy, Just Another Hand, Permanent Marker, Roboto Slab, Rock Salt,
  Special Elite.

Monoton — 1 file. This copy carries no licence string in its `name` table at
all, which is why `check-fonts.mjs` lists it by name as its one exemption
rather than passing it. Monoton is published under the SIL Open Font License
1.1 by the Google Fonts project; the omission is in this build of the file, not
in the licence.

No commercial or otherwise non-redistributable face is included, and none may
be added. See docs/CLEAN-ROOM.md.

TWO THINGS TO KNOW ABOUT THE FILES
----------------------------------

1. Fourteen of them are *variable* fonts — Bitter, Caveat, Comfortaa,
   Cormorant, Dancing Script, Fredoka, Montserrat, Nunito, Oswald, Playfair
   Display, Raleway, Roboto Slab, Teko and Work Sans. Qt registers the default
   instance, which for several of them is the lightest weight in the family, so
   Montserrat arrives as Thin and Cormorant as Light rather than as Regular.
   That is how the Python suite has always shipped them and the files are kept
   byte-identical to it, so it is recorded here rather than fixed by editing
   somebody else's font.

2. Lobster's `name` table calls the family "Lobster 1.4", so that is the name
   the font picker shows. Again: the file's own metadata, left alone.
