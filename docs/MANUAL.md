# The manual

**The manual is `docs/guide/user-guide.md`, and the fastest way to read it is
inside the application: `Help ▸ User Guide`.**

This file is a front door and not a second copy. The guide is built into the
executable by `tools/build-guide.mjs`, so the text that ships is the text in
`docs/guide/`, and a manual maintained here as well would be a manual that
disagrees with the one on the Help menu within a release or two. One copy, and
a pointer to it, is the only arrangement that cannot drift.

## Where to start

| | |
| --- | --- |
| **New to it** | `docs/guide/quick-start.md` — 112 lines, `Help ▸ Quick Start Guide`. Enough to draw something and save it. |
| **The manual** | `docs/guide/user-guide.md` — 17 chapters, `Help ▸ User Guide`. |
| **What it cannot do yet** | §17, *What is not built yet* — kept current, and the honest half of the manual. |
| **Keyboard** | §16, and `Tools ▸ Keyboard Shortcuts` in the application, which lists the live map rather than a printed copy of it. |

## The chapters

1. The window · 2. Documents and pages · 3. The drawing tools ·
4. Selecting, arranging and transforming · 5. Colour, fill and transparency ·
6. Text · 7. Pictures and the photo tools · 8. Effects ·
9. Blends, warps, contours and stencils · 10. Layers · 11. The canvas ·
12. Printing, publishing and export · 13. Animation and presentation ·
14. Preferences, autosave and recovery · 15. Undo · 16. Keyboard shortcuts ·
17. What is not built yet

## Installing

`CHANGELOG.md` carries the install instructions for each release, because they
are a property of the release and not of the source tree. In short, for
`2.612-01`:

| | |
| --- | --- |
| **`.deb`** | `sudo apt install ./graphicartist_2.612-01_amd64.deb`. Qt 6 comes from your distribution, so `apt` resolves it — or refuses the install outright rather than leaving you a command that exits without opening a window. |
| **AppImage** | `chmod +x just-a-graphicartist-2.612-01-x86_64.AppImage` and run it. Qt is inside. Needs glibc 2.41 or newer. |
| **From source** | `tools/run-app.sh` to build and run, `install.sh` to put your own build into `~/.local`. |

Linux x86-64 only, and deliberately — `tools/package.sh` says why, and
`CHANGELOG.md` records Windows and macOS as deferred rather than missing.

## For contributors

This is the user-facing door. The ones behind it are `README.md` for the
repository, `docs/FEATURE-PARITY.md` for what is built and what is not,
`docs/CLEAN-ROOM.md` for the rules every change here is written under, and
`docs/FORMATS.md` for what is in a `.jai`.
