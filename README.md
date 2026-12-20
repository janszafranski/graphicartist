# just a... GRAPHICartist

A vector drawing and illustration application, rebuilt from the ground up as a
clean-room reimplementation of the feature set and working style of Serif
DrawPlus X8 (discontinued 2015, Windows-only).

Goal: the same tools, the same panel/toolbar layout, the same workflow — on
Linux, macOS and Windows, with a codebase we own.

## Status

Phase 0 is done: reference capture, the UI spec, design tokens and the icon
set. The native application builds and runs from that spec, **and it draws** —
shapes, lines, freehand strokes and Bézier curves; node editing with handles;
the boolean operations; gradients, dashes, arrowheads and hairlines driven by
live Colour, Swatch, Line and Transparency panels; layers, pages and master
pages; artistic and frame text typed on the canvas, in linked frames, poured
into a shape or riding a curve; select, move, scale and rotate; undo/redo; save
and reopen `.jai`; export PNG and SVG. See the umbrella task JAN-126 and the
`docs/` folder.

**Chapters C, D, E and F of the parity list are complete** — lines, curves and
shapes; fills, lines, colour and transparency; objects, layers and pages; and
text. The last of it was **shape text**: words that flow inside a shape you
drew, where the shape stays an ordinary object and editing it reflows them.
`node tools/phase-status.mjs` prints where every other chapter stands, counted
out of `docs/FEATURE-PARITY.md` rather than remembered.

**Chapter B is counted now too**, which it was not: its tool table has no
checkboxes, so P7 — dimension lines and connectors — printed "not measured"
rather than a number. Its two rows are a five-box `P7` checklist under the
table, four of them ticked. The **engine** is in: dimension lines whose labels
follow the object they measure and the drawing scale they are drawn at, and
connectors that stay attached to their objects' connection points, route round
what is in the way, and jump where they cross. Both are *derived* — the record
is two pins and a format, and the geometry is rebuilt after every edit — which
is why moving a flowchart box moves every connector on it. The two **tools**
are the unticked box: the engine is reachable from `Measure::dimensionNode` and
`Measure::connectorNode` and from nothing a person can click yet.

## Naming

The app is **just a... GRAPHICartist**, which is how Jan writes it: in JAN-145,
and again on JAN-147 on 2026-12-02 — "there should be no S in the name". It
renames **just a... DRAWmaster**, superseding both the working name
"just a... ILLUSTRATION" and the "just a... GRAPHICSapp" recorded on 2026-11-29
as the name to rename *to*. The sweep was done in one commit rather than held
to the end of the project, so there is no second name in flight: the product
string, every document, the mockups, the binary (`graphicartist`) and the
`GRAPHICARTIST_*` environment variables all read the same name.

For part of 2026-12-02 they read it with an S in it. JAN-147 argued from a
rename plan and from the sibling Python suite that the S belonged there, the
sweep was done, and `tools/check-app-name.mjs` was rewritten to enforce it —
at which point the typo was the thing being held in place by a check. Jan
settled it the same evening, and both spellings before this one are now banned
by name, so the next correction is a one-pass job. One directory still answers
to the spelling with the S, and `app/src/Migrate.cpp` carries it forward: see
**Settings on disk** below.

Two things deliberately keep the old initials, because they are surfaces on
disk rather than names on a screen:

- the document extension **`.jai`**, which every file already saved is named
  with — renaming it strands them, and an extension is a compatibility promise
  rather than branding;
- `app/src/io/Jai.*`, which is named after the extension it reads and writes.

`meta.json`'s `format` field inside a `.jai` *does* change, to
`just-a-graphicartist`. Nothing reads it — it is a provenance stamp, written
by `Jai::write` and never looked at by `Jai::read`, which is checked rather
than assumed — so a file written by an older build opens unchanged.

### Settings on disk

`App::kNameAscii` is also a directory name: `QStandardPaths` builds the
configuration and data directories out of it, and `preferences.json`,
`recents.json` and the recovery snapshots live there. A rename therefore moves
a person's settings out from under them, and the application comes up looking
factory-fresh — nothing lost, nothing found.

So the directory follows the name, and `Migrate::legacyDirectories()`
(`app/src/Migrate.cpp`) renames the old directory onto the new one on the first
run of a build carrying the new name. It moves only into an absence: a
directory already under the new name means settings have been written there,
and a half-merge of two sets of preferences is worse than leaving the old copy
to be looked at by hand. That is the one place in `app/` allowed to spell the
superseded name, and `tools/check-app-name.mjs` allows it only on a line naming
the constant it is held in.

The suite's Python `DRAWmaster` took the other option for the same problem —
`QSettings(ORG, 'DRAWmaster')` kept its old key, with a comment saying why —
because there a *key* is invisible, while here it is a path the user can see.

One setting is deliberately **not** under that directory: the colour scheme's
mode is `~/.local/share/justapps/theme.json`, the one file the whole collection
shares, so a scheme set in any "just a…" window moves all of them (JAN-256).
What "Follow desktop" then *means* is shared through a second file —
`~/.local/state/caelestia/scheme.json`, the scheme the desktop writes and the
seven Python applications build their palette from, so all eight follow the
same desktop and not two different readings of it (JAN-311).
`graphicartist --paths` prints where it resolved both of those as well as the
config and data roots; `docs/DESIGN-TOKENS.md` §3.9 has the rest.

## Versioning

**`2.612-01`** — decade, year and month, then the release count within that
month — the scheme recorded on 2026-11-30 while JAN-127 was in flight. So this
is the first December 2026 build; `2.612-02` would be the second, and
`2.701-01` the first of January. It is also the first version that exists as a
package and not only as a source tree (`CHANGELOG.md`).

`VERSION` at the repo root is the single source of truth: CMake reads it, the
binary reports it with `--version`, and every saved `.jai` records it. Use
`node tools/version.mjs --bump` rather than editing the file. The full rules —
and why this is a date stamp and not a compatibility promise — are in
`docs/VERSIONING.md`.

## Stack decision

**A native program: C++17 + Qt 6 Widgets.** One compiled binary, no web
runtime. The reasoning, and why the original Electron plan was dropped, is in
`docs/STACK.md`.

| Area | Choice | Why |
| --- | --- | --- |
| Shell | C++17 + Qt 6 Widgets | Native widgets at exact metrics, real docking, tablet pressure via `QTabletEvent`, native dialogs and printing; one codebase for Linux/Windows/macOS. |
| UI | Widgets styled from our design tokens | The tokens generate the stylesheet, so the app and the mockups cannot drift. |
| Canvas | Own scene graph painted with `QPainter` | No DOM between us and the pixels; thousands of nodes, live gradients, brush strokes and effect stacks. |
| Geometry | Own `geom` core (paths, Béziers, B-splines, booleans, offsets, hit-testing) | This is the heart of the app; permissively licensed helpers may be vendored where the licence is recorded in `docs/THIRD-PARTY.md`. |
| Document format | `.jai` — zipped JSON document + embedded assets, versioned schema | Human-diffable, forward-compatible. |
| Interchange | Import/export SVG, PNG, JPG, PDF, EPS; export GIF/video for animation | Matches DrawPlus X8's published import/export list. |
| Packaging | AppImage + `.deb`, both built in a Debian 13 container (`tools/package.sh`); Windows/macOS deferred for want of a CI runner per platform | Primary user is on Linux. |

## Layout

```
app/              the application: CMake + Qt 6 Widgets, C++17
  src/              Tokens, IconLoader, UiSpec, Controls, ContextBar,
                    CanvasView, StudioDock, MainWindow
    geom/           matrices, decompose/recompose, units, distances
    doc/            the document model, shapes and the undoable commands
    render/         viewport, scene painting, handles, snapping
    io/             zip, the .jai format, SVG in and out
  resources/        app.qss, the token-driven stylesheet
assets/icons      our 16px two-tone SVG icon set (generated)
assets/fonts      the 64 bundled typefaces, open-licence; see its README.txt
assets/help       the two guides Help ▸ opens (generated from docs/guide/)
assets/brand      the product banner the Startup Assistant wears as its header
data/             hand-authored build data (control -> icon map)
spec/             the UI spec as data (generated from docs/)
mockups/          static HTML mockups of the chrome — pictures, not the app
tools/            build scripts and checks
docs/             clean-room rules, parity checklist, UI spec, stack, reference
```

Still to come, as Phase 1 continues: B-splines, pattern and bitmap fills, the
brush engine, blends and stencils, animation, and PDF/EPS
interchange.

## Documents

- `docs/CLEAN-ROOM.md` — the rules every contributor follows. Read first.
- `docs/STACK.md` — why the app is native Qt and not a web application.
- `docs/FEATURE-PARITY.md` — the full parity checklist we are building against.
- `docs/PYTHON-GAP-AUDIT.md` — the other direction: what the Python `apps/draw`
  build could do that this one cannot, measured from its menu tree. Parity
  counts forwards from X8; this counts backwards from what Jan had before
  `install.sh --replace-draw` took the menu name.
- `docs/UI-SPEC.md` — what the app looks like, region by region and control by
  control, including the context-toolbar contents for every tool.
- `docs/DESIGN-TOKENS.md` — colour, type, spacing and metric tokens, light and
  dark. Machine-readable copy in `mockups/tokens.css`.
- `docs/ICONS.md` — the icon set and its rules.
- `spec/ui-spec.json` — the UI spec as data: every region, toolbar, context
  toolbar, overlay and panel. Generated from `docs/UI-SPEC.md`; this is what
  the app should read, not the prose.
- `docs/guide/` — our own User Guide and Quick Start, written for this
  application. `tools/build-guide.mjs` turns them into the `assets/help/` HTML
  that `Help ▸ User Guide` and `Help ▸ Quick Start Guide` show in-app.
- `docs/reference/` — the published DrawPlus X8 user guide, our behavioural spec.

## Build steps that exist today

```
node tools/build-icons.mjs            # geometry table -> assets/icons/ + sprite into the mockups
node tools/lint-icons.mjs             # the docs/ICONS.md §6 checks
node tools/icon-sheet.mjs             # assets/icons/contact-sheet.html
node tools/build-ui-spec.mjs          # docs/UI-SPEC.md -> spec/ui-spec.json, and lint it
node tools/build-context-toolbars.mjs # spec -> mockups/context-toolbars.html, measure every row
node tools/build-standalone.mjs       # mockups -> mockups/standalone/, one self-contained file each
node tools/build-tokens.mjs           # mockups/tokens.css -> spec/tokens.json, flattened per theme
node tools/build-guide.mjs            # docs/guide/*.md -> assets/help/*.html, what Help ▸ opens
node tools/check-fonts.mjs            # every bundled typeface carries a licence we may ship under
node tools/check-native-layout.mjs    # hold the spec to the app's real layout (needs the app built)
node tools/check-app-name.mjs         # one name, spelled one way, with no old one left
node tools/version.mjs --check        # VERSION is D.YMM-NN and not dated in the future
```

Run them in that order; each later step reads what the earlier one wrote, and
all of them exit non-zero on a problem.

Open in a browser (append `#dark` for the dark theme):

- `mockups/shell.html` — the whole window at 1440×900.
- `mockups/context-toolbars.html` — all 32 context toolbars at real metrics.
- `assets/icons/contact-sheet.html` — the icon set at 16px and 32px.

These link `mockups/tokens.css`, so a single one of them copied elsewhere
renders unstyled. `mockups/standalone/` holds self-contained copies with every
stylesheet inlined and a theme button instead of the `#dark` hash — start at
`mockups/standalone/index.html`. Nothing in the mockups draws; they are
pictures of the chrome, not the application.

## Building and running the application

Needs CMake, Ninja and Qt 6.8 or newer (Widgets, Svg, Pdf, PrintSupport and
Test). 6.8 is the floor because the CMYK PDF profiles are written through
`QPdfWriter`'s colour model, which arrived in it (FORMATS §22.7). `Qt6::Pdf` is
what renders a PDF page that has to be *placed* on import (FORMATS §39.3); on a
distribution that packages Qt in pieces it is usually `qt6-pdf`.

```
tools/run-app.sh                    # build the spec, build the app, open the window
tools/run-app.sh --theme dark       # arguments after the first are passed to the binary
tools/run-app.sh --check            # build, then run the GUI smoke test; no window needed
tools/run-app.sh --shots out/       # drive the app headless and photograph each state
```

Or by hand:

```
node tools/build-ui-spec.mjs && node tools/build-tokens.mjs   # the app embeds these
cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
flock /var/tmp/paperclip-build.lock cmake --build app/build -j2
./app/build/graphicartist
```

The `flock` is not decoration: it is the same lock `tools/run-app.sh` takes, and
a bare `cmake --build app/build` or `ninja -C app/build` takes nothing, so it
will happily interleave with somebody else's build. See below for what that
costs, and why the path is `/var/tmp` rather than anywhere in the checkout.

`-DCMAKE_BUILD_TYPE=RelWithDebInfo` is spelled out above, but leaving it off is
no longer a trap: CMake's own default for an unset build type is **no optimizer
flag at all** — not `Debug`, which would at least say so — so `app/CMakeLists.txt`
fills in `RelWithDebInfo` and prints that it did. Say `-DCMAKE_BUILD_TYPE=Debug`
and you get `-O0`, which is honoured and silent, but remember that every
wall-clock budget in `tst_engine` and `tst_shell` was measured on an optimized
build. One of them was filed as an 8.7x regression in connector re-routing when
it was an unset build type (JAN-836), so the tightest of them now reports its
figure and withholds the verdict when `__OPTIMIZE__` is not defined.

The spec and the whole icon set are compiled into the binary, so it runs from
anywhere once built. Re-run the two spec builds and rebuild whenever
`docs/UI-SPEC.md` or `docs/DESIGN-TOKENS.md` changes.

### Building is not installing, and the build now says so

Every `tools/run-app.sh` ends by running `install.sh --check` and printing what
it finds. Nothing is installed and nothing fails — a build with no intention of
touching Jan's menu is the normal case — but a `~/.local/bin/graphicartist`
that is no longer this build stops being invisible.

That it was invisible is JAN-243. `install.sh --check` has answered the
question correctly since it was written and **had no caller anywhere in the
tree**: no workflow, no hook, no script, no line of documentation. So the
installed command went 19 hours and 22 commits behind `main`, through the
radius vocabulary this build shares with PAGEdesigner (JAN-871), with every
guard in `tools/` green — a button 6px round in eight of the suite's
applications and 4px in the ninth on Jan's own desktop, and the pill the whole
of JAN-204 came from unable to be drawn at all.

Two things `--check` could not see then, and now does:

- **Whether `app/build/graphicartist` was compiled from this checkout.**
  `install.sh` copies that file; it does not compile it, and `--check` builds
  its reference install by copying *the same file* — so a stale binary was
  compared against itself and matched, while the commit stamped beside it was
  the checkout's. It is now compared against the mtime of every tracked file
  under `app/`, `spec/`, `assets/`, `data/` and `VERSION`, which is everything
  the binary embeds; git rewrites the mtime of each file a pull or a merge
  changes, so landed work the binary predates is exactly what this sees. The
  install path **refuses** rather than stamping a commit onto bytes older than
  it.

  Asking ninja would be the obvious way and does not work here, which is
  recorded in `install.sh` beside the code: `ninja -n graphicartist` reports
  the CMake regeneration steps and nothing else — `CONFIGURE_DEPENDS` globs
  make `VerifyGlobs` dirty by construction and a dry run cannot restat what it
  did not do — so filtering those two lines leaves an answer that is empty
  whether or not the build is current. `ninja -t inputs graphicartist` does
  list the graph, and lists 559 files with 0 headers among them.
- **Whether this checkout is worth matching.** Six worktrees of this
  repository are routinely live, so "matches this checkout" from a tree `main`
  has moved past is a true sentence about a stale application. `--check` now
  says how far behind `main` the tree is, using `install_source_guard`'s own
  list of references so the two cannot disagree about what `main` means. As a
  **note** and not a problem, and that asymmetry with the point above is the
  deliberate half: almost every branch is behind `main` for most of its life,
  so counting it would put a finding on almost every build, and the answer to
  it is a rebase rather than an install. The note is there so that nobody
  reads a clean `--check` as a claim about the application.

A build by hand skips all of this, which is one more reason to go through
`tools/run-app.sh`.

### One build at a time, and a bounded one

`tools/run-app.sh` holds an exclusive `flock` on
`/var/tmp/paperclip-build.lock` across the generators and the compile, and
releases it before the window, the test suite or the screenshot run starts. Two
builds in one `app/build` do not fail honestly: on 2026-12-03 they left
`graphicartist_autogen/include/` empty behind an AUTOMOC stamp that said it was
current, and the next build stopped at `fatal error: moc_DocWidgets.cpp: No such
file or directory` — which reads like a broken Qt install, not a collision.
Builds here are often started detached and outlive the shell that started them,
so looking first does not work. A second caller is told who holds the lock and
since when, and queues.

**The lock path is outside the checkout on purpose.** It was `app/build.lock`,
which is relative to the tree it runs in: give every run its own worktree and
four worktrees are four inodes, so all four take "the" lock at once and nothing
contends — measured on JAN-381, and that is how four `cmake --build` ran
together. Moving it to `$(git rev-parse --git-common-dir)` fixed that for this
repository, but the thing being rationed is the machine's memory, not this build
tree: a compile here and a PAGEdesigner compile cost the same RAM and have to
queue behind each other. So it is one lock for the box, `/var/tmp`, and
it is the same path the capacity skill's `guarded-build.sh` takes — a build
started by hand queues behind one started by an agent, and the other way round.
`PAPERCLIP_BUILD_LOCK` overrides it if you need a private one.

```
GRAPHICARTIST_BUILD_LOCK_WAIT=0 tools/run-app.sh --check   # don't queue, exit 75 instead
CMAKE_BUILD_PARALLEL_LEVEL=1 tools/run-app.sh --check      # one compiler, not the default 2
```

Two compilers, not one per core. Eight `cc1plus` on these translation units at
`-O2 -g` peaked at 2.2G and `systemd-oomd` SIGTERMed the whole build on a 15G
machine whose zram swap was already half full; one translation unit on its own
was later measured at 998 MB, against a budget of about 7.4G shared by
everything else running here, which is what `-j2` is for rather than `nproc`.
Ninja prints `interrupted by user` and exits 130 for SIGTERM exactly as it does
for Ctrl-C, so the script reports the signal and checks the journal for an
`oomd` kill instead of leaving that message as the explanation. For a full
build on a loaded machine, a cgroup oomd will not pick first:

```
systemd-run --user --scope -p MemoryHigh=6G -p ManagedOOMPreference=avoid \
    tools/run-app.sh --check
```

Useful flags:

```
./app/build/graphicartist --theme dark
./app/build/graphicartist --tool pencil
./app/build/graphicartist --sample                 # open with a drawing in it
./app/build/graphicartist --panel Colour           # raise a Studio panel
./app/build/graphicartist --list-tools
./app/build/graphicartist --report                 # spec and icon coverage
./app/build/graphicartist --measure                # context-toolbar widths, as JSON
QT_QPA_PLATFORM=offscreen ./app/build/graphicartist --screenshot shot.png
QT_QPA_PLATFORM=offscreen ./app/build/graphicartist \
    --export out.png --dpi 300 design.jai     # render the document, not the window
```

`--screenshot` works with no display, which is how the chrome is checked
without a human looking at it.

`--export` also works with no display, and it is a different thing:
`--screenshot` photographs the **window**, `--export` renders the **document**
through the same writer File ▸ Export ▸ Picture… uses and opens no window at
all. The output's suffix picks the format — `png`, `jpg`, `tif`, `gif`, `bmp`,
`svg`, `eps` or `pdf` — and an absent or unknown one is refused rather than
guessed at. `--page N` picks a page, `--transparent` leaves the page colour
out where the format has an alpha channel. Failures go to stderr naming the
file, and the exit code says which end went wrong: `2` the input or the
request, `3` the output. It exists so another application can render a `.jai`
without carrying a copy of this renderer — see `docs/FORMATS.md` §23.8.

## More than one worker in one checkout

Say which files you are writing, before you write them:

```
tools/install-githooks.sh                               once per clone
tools/claim-paths.sh app/src/CanvasView.cpp app/tests/tst_shell.cpp
tools/claim-paths.sh --add docs/UI-SPEC.md
tools/claim-paths.sh --list                             who holds what
tools/claim-paths.sh --release                          when you are done
```

The build lock stops two builds sharing one `app/build`. It does nothing about
two people editing and staging one file, and that is the worse of the two.

On 2026-12-05 one worker was part way through adding two test slots to
`app/tests/tst_shell.cpp` when another ran `git add app/tests/tst_shell.cpp`
for an unrelated change. `git add` takes the whole file, so the unfinished slots
would have gone into a commit about something else, under the wrong task, and
**neither side would have been told**. It was caught because a diffstat
disagreed with itself between two readings of the same file — 108 changed
lines, then 217. Seven minutes later the same thing happened with nine files.
A build collision fails loudly and gets fixed; a mis-staged hunk is silent,
permanent, and wrong in two histories at once.

No lock fixes this. A build is an interval — take, build, release — but an edit
is held across a whole session, and what goes wrong is not two writers at one
instant, it is one writer staging another's unfinished work. Saying so out loud
does fix it. A claim is a note in the shared `.git` directory naming the paths
a worker owns, which makes two things possible: a second claim on the same path
is refused *at claim time*, before either side has done any damage, and
`pre-commit` can refuse a commit that stages a path somebody else still holds.

Claiming is voluntary; honouring a claim is not. Claim nothing and you are left
alone, but you still cannot commit over somebody else's claim — so this is
worth something from the first worker who uses it and does not need everyone to
adopt it at once. Claim something and `pre-commit` also holds you to your own
list, which is what catches `git add -A` and `git commit -a` sweeping up
whatever else is lying in the tree. A directory claim covers what is under it.

```
GRAPHICARTIST_CLAIM_TTL_HOURS=8      how long before a claim is assumed abandoned
GRAPHICARTIST_SKIP_CLAIM_CHECK=1     commit anyway, and say why in the message
```

The hooks are copied into `.git/hooks` rather than reached with
`core.hooksPath`, because a relative `hooksPath` resolves against the top of
the *working tree*: it would mean a different file in every worktree and no
file at all in one whose branch predates the hook. `--git-common-dir` is one
directory per repository and does not move when a branch does. The cost is that
editing a hook in the tree does not change the installed copy, so
`tools/install-githooks.sh --status` says whether what is installed is current.
Merges, rebases, cherry-picks and reverts are skipped: they stage what the
operation replays, which is nobody's `git add`.

None of this is as good as a checkout per worker. It is what is available
without one — see JAN-340.

## Packaging a release

`install.sh` puts the build in `app/build/` into `~/.local` for the person who
compiled it. It is not redistributable: it installs *from a source tree*, on
the machine that built it. The two files you can hand to a machine that has
never seen this repository come from somewhere else:

```
tools/package.sh                # the .deb and the AppImage, then smoke-test both
tools/package.sh --deb          # one of them
tools/package.sh --smoke        # re-test what is already in release/
```

```
release/graphicartist_2.612-01_amd64.deb
release/just-a-graphicartist-2.612-01-x86_64.AppImage
release/build-info.txt          # commit, image, glibc, Qt, SHA-256 of each
```

**Needs Docker, and that is the point.** Both artifacts are built in a Debian
13 container (`tools/packaging/Dockerfile`), never on this machine:

- The `.deb` takes Qt **from the distribution** rather than vendoring it, so
  `dpkg-shlibdeps` has to read this binary's dependencies off an ELF linked
  against the Qt that Debian ships. Built on CachyOS it would name sonames no
  apt archive provides, and the package would install nowhere.
- The AppImage **does** vendor Qt, and an AppImage's floor is whatever glibc it
  was built against — it runs on a newer one and not an older one. trixie is
  2.41, and it is also the oldest Debian whose Qt clears the 6.8 floor above.

The checkout is mounted **read-only**, so "builds from a clean tree" is a
property of the mount: `app/build/` is never read or written, and the build
lock is not involved.

The smoke test is the part worth having. It installs each artifact into a
**bare** `debian:trixie` — not the build image, which has Qt and would pass a
broken package for the wrong reason — and then asserts the program reports the
version on the tin and renders its own window to a PNG with pixels in it. It
also asserts that `dpkg -i` **fails** on a machine with no Qt, because a
package that unpacks happily and leaves a binary which dies on a linker error
is the failure this whole thing exists to prevent.

Linux x86-64 only, deliberately. `CHANGELOG.md` carries the Windows/macOS
deferral with the CI cost scoped, and JAN-136 tracks it.

## The GUI smoke test

`app/tests/tst_shell.cpp` builds the real window and drives it through real
input — mouse clicks on tool buttons, key presses for shortcuts, press-and-hold
on flyouts, menus popped open — then asks the window what happened. It links
the same sources the application does, so it cannot drift onto a different copy
of the code.

```
ctest --test-dir app/build --output-on-failure   # or tools/run-app.sh --check
```

Set `GRAPHICARTIST_SHOT_DIR` and it photographs each state it drives the window
through, popups composited in, so the assertions can be looked at as well as
read. Without the variable it writes nothing. `GRAPHICARTIST_SHOT_THEME=dark`
(or `light`) picks the scheme those frames are taken in, which matters when they
are going somewhere — the website publishes one of them. Unset, the suite starts
on §3.9's Desktop default exactly as it always has, and offscreen that is Qt's
own light palette.

It runs under `QT_QPA_PLATFORM=offscreen` and takes about two seconds, so there
is no reason not to run it on every change.

There is a second suite, `app/tests/tst_engine.cpp`, for the parts with no
window in them — the matrix convention, decompose over reflections, the undo
rules, hit-testing, snapping and the file formats. `ctest` runs both.

**What the application does today:** the chrome is real and driven by the spec
— menus, both toolbars, the Drawing toolbar with working flyouts and
shortcuts, a context toolbar that rebuilds itself per tool and collapses its
zones behind an overflow chevron when the window is narrow, the Studio dock,
rulers that track the pointer, and the status and hint bars. The standard
toolbar's buttons run their menu items, and the Node and Pen rows of the
context toolbar are live rather than decorative.

**And it draws:** rectangles, ellipses, lines and freehand strokes fitted to
curves; Bézier curves with the Pen, in smooth, smart and line modes; node
editing with handles, node types, add/delete/join/break/reverse/average and
Clean Curves; Convert to Curves; the boolean operations — add, subtract,
intersect, exclude, divide — plus combine and split; select, move, scale,
rotate, delete, marquee select, group and ungroup, align and distribute,
z-order, undo/redo, `.jai` save and reopen, and PNG and SVG export.

**And it has appearance:** linear, radial, elliptical and conical gradients
with any number of stops, aimed on the canvas by dragging with the Fill tool;
transparency as alpha on those same stops; line weight in points, hairlines,
eight dash patterns, caps, joins, mitre limit, twelve arrowheads and stroke
alignment. Four of the Studio panels are live and drive all of it — Colour
(seven colour models including an HSL wheel), Swatch (palettes, including one
computed from the drawing itself), Line and Transparency. `docs/FORMATS.md`
§13 is the written-down version.

**And it has structure:** layers — add, duplicate, reorder, merge down, rename,
lock, hide, move objects between them, and Edit All Layers; multi-page
documents with thumbnails rendered by the same code that draws the canvas, and
master pages that paint underneath the page they are assigned to; enter-group
editing; cut/copy/paste, paste in place and paste format; numeric X/Y/W/H,
rotation and shear against any of nine anchors, with lock aspect and the option
not to scale line weights; align and distribute against the selection, the
page, the margins or one chosen object, with spaced distribution. Five more
Studio panels are live — Layers, Pages, Arrange, Align and Transform.
`docs/FORMATS.md` §14 is the written-down version.

**And it has text:** artistic text typed straight onto the canvas and frame
text poured into a box you drag out, with wrapping, columns, a gutter and an
inset, vertical alignment, and a red badge on a frame holding more than it can
show — Link Frames pours the rest into the next frame along. Character
formatting by run, so one word can be bold: family from the installed font
list previewed in its own face, size, bold, italic, four underlines,
superscript and subscript, and tracking. Paragraph alignment including real
justification, leading, indents and bullets. Text rides a curve you drew or one
of four presets, and converts to curves with the glyphs landing exactly where
they were drawn. Text takes gradients and strokes through the same code as any
other shape, and exports to SVG as real `<text>` rather than outlines.
`docs/FORMATS.md` §15 is the written-down version.

**And it handles pictures:** import linked or embedded, placed at the image's
own size for its DPI or dragged out to a frame; crop and a live clip that
leaves every pixel where it was; the Cutout studio's keep and discard brushes;
a non-destructive Photo Filters stack you can reorder and switch off; and
AutoTrace, which turns a bitmap into editable curves through three profiles.
`docs/FORMATS.md` §§16–17 are the written-down version.

**And it has effects:** a live, re-editable, reorderable stack per object —
drop shadow (contoured and variable-intensity), inner shadow, outer and inner
glow, bevel, emboss, blur, feather with cutoff and a directional gradient,
outline, colour fill, reflection with ripple, Trail, and a 3D effect carrying
lighting, five bevel profiles, texture and pattern depth. Nothing is baked:
switching an effect off restores exactly the artwork that was underneath it.
Driven from the Filter Effects dialog, from §7.31's context row, or from
Format ▸ Filter Effects…. Plus **graphic styles** — 40-odd of them across the
eight categories, with a gallery whose thumbnails are rendered by the same
scene walk that draws the canvas, Add Style from Selection, and Detach Style.
And **Create Contour**, which is the opposite of an effect: it makes real
tiered copies of an object, inside or outside, that you can then select and
colour — on text too, following the letters rather than the box.
`docs/FORMATS.md` §§19–20 are the written-down version.

What is not there yet is the rest of `docs/FEATURE-PARITY.md` — pattern and
bitmap fills, the brush engine, blends, stencils, Instant 3D, animation, and
print/PDF.
