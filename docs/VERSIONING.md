# Versioning

**decade . year month - increment**

```
2.611-01
│ │││  └── increment: the first release of that month
│ │└┴───── month: November, two digits
│ └─────── year: 2026 → 6
└───────── decade: 2026 → 2
```

So `2.611-01` is the first November 2026 build, `2.611-02` the second, and
`2.612-01` the first of December. January 2030 would be `3.001-01`.

This replaces the `0.1.0` semver the project started with. It is a **date
stamp, not a compatibility promise**: nothing in the application branches on
it, and it says nothing about whether two builds can read each other's files.
That job belongs to `schema` in `.jai` (`docs/FORMATS.md` §2), which is a plain
integer and the only number a reader is allowed to make a decision on.

## The rules

| | |
| --- | --- |
| **Fixed width** | One decade digit, one year digit, two month digits, two increment digits. `2.611-01`, never `2.611-1`. |
| **Increment** | Starts at `01` each month, counts releases and not days. The second release in a month is `-02` whether it is an hour or three weeks later. |
| **Monotonic** | Because every field is fixed-width, plain string comparison orders releases correctly: `2.611-01 < 2.611-02 < 2.612-01 < 3.001-01`. |
| **Stamped at release** | The version names the month a build was *published*. A version from an earlier month is normal in the tree; one from a later month is a mistake, and `--check` says so. |

**The century is not in the version.** 2126 November would also be `2.611`.
That is a knowing trade for a short version, and it is the only ambiguity in
the scheme.

**CMake cannot hold it.** `project(VERSION)` takes digits and dots, so the
increment becomes a third component there — `2.611-01` → `2.611.1` — and is
used only for packaging metadata. Every string a person sees comes from
`VERSION`.

## Where it lives

`VERSION` at the repo root is the single source of truth. One line, nothing
else in the file. Everything else reads it:

| | |
| --- | --- |
| `app/CMakeLists.txt` | reads the file, refuses to configure if it is malformed, and defines `APP_VERSION` for every target |
| `app/src/Version.h` | `App::kVersion`; `#error`s if the define is missing, so a build cannot silently report an empty version |
| `graphicartist --version` | prints it |
| `graphicartist --report` | first line |
| `.jai` `meta.json` | `appVersion`, as a breadcrumb for whoever opens a file that misbehaves |
| `docs/` | this file; nothing else quotes a version number |

Nothing holds a second copy. `tst_engine` reads `VERSION` off disk and compares
it with the compiled-in `App::kVersion`, so a stale build directory fails the
test rather than shipping the wrong number.

## Changing it

```sh
node tools/version.mjs            # print the current version
node tools/version.mjs --check    # validate the file
node tools/version.mjs --next     # what the next version would be today
node tools/version.mjs --bump     # write that to VERSION
node tools/version.mjs --json     # the decoded parts
```

`--bump` is the only thing that should ever write `VERSION`: it increments
within the current month and starts a new month at `01`, so the two ways to get
it wrong — repeating a version and skipping a month — are not reachable by
hand.

Re-run CMake after a bump. `VERSION` is in `CMAKE_CONFIGURE_DEPENDS`, so an
existing build directory notices on its own.

## History

| Version | What it was |
| --- | --- |
| `0.1.0` | the semver placeholder the Qt application was scaffolded with, never released |
| `2.611-01` | the scheme's first stamp: November 2026. Source tree only — the one way to install it was `install.sh` from a checkout |
| `2.612-01` | the first packaged release: a `.deb` and an AppImage (`tools/package.sh`, `CHANGELOG.md`) |

## It maps onto Debian's scheme without being bent

The `.deb` needs a version dpkg can order, and the hyphen already means in
this scheme what it means there: `2.612-01` is **upstream `2.612`, revision
`01`**. `app/CMakeLists.txt` splits it on exactly that line and hands the two
halves to CPack.

Because every field is fixed width, `dpkg --compare-versions` orders our
releases the same way plain string comparison does — `2.611-01` < `2.612-01` <
`3.001-01`. So an upgrade is an upgrade and `apt` never offers to install an
older build over a newer one. No second version number is invented anywhere in
the packaging.
