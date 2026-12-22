# Building just a... GRAPHICartist on this machine

This tree is built on **one desktop that a person also uses**: 8 cores, 15.9 GB
RAM, shared with the browser, the Paperclip server and an embedded Postgres.
It is **memory-bound, not CPU-bound** — one `cc1plus` translation unit here was
measured at **998 MB**, and eight of them at `-O2 -g` peaked at 2.2 G each until
`systemd-oomd` SIGTERMed the whole build. The box does not refuse that; it goes
to swap, and then it *fabricates evidence* (a 2.7 s test case has timed out at
312 s and read as a regression in the code under test).

So: **one compile at a time, machine-wide, at `-j2`.** README.md §"One build at
a time, and a bounded one" has the full account; this file is the short version
an agent needs before it types the first command.

## Use an entry point that takes the lock

```bash
tools/run-app.sh                       # spec + app + window
tools/run-app.sh --check               # spec + app + the GUI smoke test
tools/package.sh                       # the release containers
```

All three hold an exclusive `flock` on `/var/tmp/paperclip-build.lock` across
the compile, and that is the same path the capacity skill's `guarded-build.sh`
takes — a build started here queues behind a PAGEdesigner build and the other
way round. `tools/run-app.sh` releases it before the window, the test suite or
the screenshot run starts, so waiting is the design and not a hang.

For anything those do not cover — a bare `cmake --build`, a `ctest` run, a
one-off target — go through the guard rather than running it naked:

```bash
SKILLDIR=/home/jan/.paperclip/instances/default/skills/e09016e9-2b96-4f9b-896a-4228c50f893c/machine-capacity-and-measurement-trust

cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo   # configure: no compiling, fine bare
bash "$SKILLDIR/guarded-build.sh" app/build
bash "$SKILLDIR/guarded-build.sh" --cmd ctest --test-dir app/build --output-on-failure
bash "$SKILLDIR/guarded-build.sh" --docker <docker run args...>
```

`bash <path>`, not the path alone: the skill files are mode `0644`, so executing
them directly is exit **126**. And put **only the path** in the variable — the
common agent shell is zsh, which does not word-split an unquoted expansion, so
`GUARD="bash $SKILLDIR/guarded-build.sh"; $GUARD …` is parsed as a single
command *name* and dies at exit **127 before the guard is ever reached**.

## Landing a PR is not finished until it is installed

Merging is half of landing. The other half is that the thing you merged reaches
`~/.local`, and **eleven cards exist because it did not** — JAN-186, JAN-243,
JAN-312, JAN-361, JAN-522, JAN-596, JAN-610, JAN-704, JAN-759, JAN-883 and
JAN-932, every one of them "the installed build is N commits behind `main`".
On 22 December 2026 that gap was 11 commits and two of them were the dock fixes
Jan had reported by looking at his own window (JAN-908, JAN-910). Both cards were
`done` on the board. Neither was on his disk, so from where he sits neither had
happened.

So merge with this, from the canonical clone, on `main`, clean:

```bash
/home/jan/src/just-a-collection-of-apps/tools/land.sh 68     # merge, build, install, prove it
/home/jan/src/just-a-collection-of-apps/tools/land.sh --dry-run 68   # what it would do
```

**The absolute path, not `~/src/…`.** An agent run rewrites `$HOME` into a
sandbox under `/tmp` that is deleted when the run ends, so `~/src/…` there is
`no such file or directory` — measured on JAN-932, in the run that wrote this
section, against the path this section first gave. Same substitution as JAN-78,
and the reason both scripts resolve Jan's data root through the session
resolver and never through `$HOME`.

It merges, fast-forwards `main`, and then — **only** if the merge touched
something in `app/packaging/installed-paths`, so a README or a test does not
cost anyone four minutes of the build lock — builds through `tools/run-app.sh
--check`, installs, and checks the result. A build or install that fails exits
non-zero and says `main` has moved and the machine has not.

And the question on its own, which needs no build and takes a second:

```bash
/home/jan/src/just-a-collection-of-apps/tools/installed-vs-landed.sh
```

Every application installed on this machine, its stamped commit against its
repository's `origin/main`, non-zero if any of them differ. Run it before you
call one of these cards done. `install.sh --check` does **not** answer this —
it asks whether the install matches *this checkout*, which is a true sentence
about a stale application when `main` has moved past the worktree you are
standing in, and it says so as a note rather than a failure, deliberately.

## Do not hand-roll the cap

The guard exports `CMAKE_BUILD_PARALLEL_LEVEL=2` and `MAKEFLAGS=-j2` itself, and
hands `ninja` a one-token GNU make jobserver, because `ninja` reads neither
variable and otherwise runs `nproc + 2` = 10 jobs here. Setting them by hand is
redundant. Forbidden parallelism is **refused, not just documented**: `-j8`,
bare `-j`, bare `--parallel` and `-j$(nproc)` exit **64** without running.
`-j2` and `--parallel 2` pass.

## Three things that look like compliance and are not

- **`flock app/build.lock …` is not a lock.** The path is inside the worktree,
  so every worktree gets its own inode and every run takes its own — measured at
  four concurrent `cmake --build` and eight `cc1plus` (JAN-381). The lock has to
  live outside every worktree, hence `/var/tmp`.
- **A bare `docker run` does not take it either**, for the same reason: the lock
  is a host path and the container has its own filesystem. That is how
  `tools/package.sh` once ran eight `cc1plus` with nothing holding the lock
  (JAN-545); it locks on the host now. Anything else that containerises a build
  goes through `guarded-build.sh --docker`, which locks on the host and injects
  `--cpuset-cpus=0,1`.
- **`pgrep -c cc1plus` is a check, not a reservation.** Two runs checking in the
  same second both see 0 and both start. Take the lock.

## If the guard appears to be missing

An exit **127** naming `guarded-build.sh` or `box-fit.sh` is almost always the
command-in-a-variable trap above, not an absent guard. Re-run as
`bash "$SKILLDIR/<file>"`; `ls "$SKILLDIR"` settles it in one call.
**Never answer a 127 by falling back to a bare `cmake --build`** — that is the
precise bypass this file exists to prevent, and because it never enters the
guard it leaves no trace for the next measurement to find. If the guard is
genuinely gone, stop and say so rather than building around it.

## Before believing a timeout

`bash "$SKILLDIR/box-fit.sh"` — exit 0 means the box is fit and timings can be
trusted, exit 10 means degraded and a slow result tells you nothing about the
code. `--builders` names who is compiling and who holds the lock.
