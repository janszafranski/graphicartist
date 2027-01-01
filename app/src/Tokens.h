#pragma once

#include <QColor>
#include <QFont>
#include <QPalette>
#include <QString>

// The design tokens, loaded from the compiled-in spec/tokens.json.
//
// docs/DESIGN-TOKENS.md is the source of truth; mockups/tokens.css is its
// machine-readable copy and spec/tokens.json is that flattened per theme by
// tools/build-tokens.mjs. Nothing here invents a value: an unknown token name
// is a programming error and is reported, not guessed.
namespace Tokens {

/** Light and Dark are the two baked sets in spec/tokens.json. Desktop is
 *  View ▸ Appearance ▸ "Follow desktop", and it is the default: the
 *  chrome colours come from the desktop's own QPalette instead, mapped token
 *  by token in docs/DESIGN-TOKENS.md §3.9. Only *colours* move — every px,
 *  font and ratio token is the one it always was, so nothing in the layout
 *  depends on which theme is in force. */
enum class Theme { Light, Dark, Desktop };

bool load(QString *error);

Theme theme();
void setTheme(Theme t);

/** The spelling used by the `theme` preference and by `--theme`. The empty
 *  string is the preference's default and means Desktop, as does "desktop";
 *  anything unrecognised reports through @a unknown and also means Desktop,
 *  because a preferences file nobody can parse must not stop the application
 *  starting. */
Theme themeFromName(const QString &name, bool *unknown = nullptr);

/** True when "Follow desktop" has landed on a dark scheme. The baked dark
 *  set then supplies the colours §3.10 deliberately keeps — a signal colour, a
 *  guide, the ink on a node — and the chevron images for the drop-downs. */
bool desktopIsDark();

/** The palette Desktop resolves colours from.
 *
 *  Unset — the normal case — means QGuiApplication::palette(), read live. That
 *  is the half of this that matters on Jan's machine: matugen regenerates his
 *  scheme from the wallpaper, and a colour read once at start-up is right
 *  until the next wallpaper. Reading the palette on each lookup means the
 *  re-apply after QEvent::ApplicationPaletteChange has nothing to push, and
 *  the order widgets are notified in cannot matter.
 *
 *  The setter is for the tests, which have to be able to hand it a scheme with
 *  known colours in it. */
void setDesktopPalette(const QPalette &palette);
void clearDesktopPalette();
QPalette desktopPalette();

/** The desktop's accent for the polarity it is *not* wearing: Material You's
 *  `inversePrimary`, and the ink that reads on it. `SuiteTheme::applyScheme`
 *  sets it from the scheme file; invalid (the default) when there is none.
 *
 *  Under an explicit Light or Dark the accent tokens — every §3.9 token read
 *  off Highlight or HighlightedText — are still the desktop's (JAN-982,
 *  Sites-1: "the light highlight is not the system colour"). The surfaces stay
 *  baked. When the desktop is already the polarity picked its own Highlight is
 *  used; when it is the other one this is, and with neither the baked accent
 *  stays. */
void setOppositeAccent(const QColor &fill, const QColor &ink);

/** The colour tokens Desktop takes from the palette, in the order
 *  docs/DESIGN-TOKENS.md §3.9 lists them. Everything else keeps the baked
 *  value, which §3.10 says is deliberate for each one. */
QStringList desktopTokens();

/** §K's scalable UI (FORMATS §25.7). Multiplying every numeric token scales
 *  the whole window, including the stylesheet, rather than growing the type
 *  inside boxes that stay the size they were.
 *
 *  That is safe because a token is only ever a *number* here when it was
 *  written as a px length: tools/build-tokens.mjs turns `22px` into 22 and
 *  leaves everything else — a colour, a shadow, a bare ratio — as text. So a
 *  future `--opacity-ghost: 0.4` stays a string and cannot be scaled by
 *  accident, which is the one way this could have gone wrong.
 *
 *  Set once at start-up from the preference. Changing it while the window is
 *  up would leave every already-built widget at the old size, so the
 *  Preferences dialog says "next start" rather than pretending. */
void setScale(qreal factor);
qreal scale();

/** @a authored multiplied by scale() and rounded the way
 *  docs/DESIGN-TOKENS.md §2 rounds a region metric: to the nearest **even**
 *  integer, and never to nothing. Identity at 100%, where the authored value
 *  already *is* the answer. UI-SPEC §15's `scalePx()`. */
int scalePx(qreal authored);

/** Numeric token, e.g. px("region-toolcol") -> 36, scaled by scale().
 *
 *  Four behaviours, all of them §2's:
 *
 *   · `region-*` — §2.2's region metrics — go through scalePx(), so the
 *     lengths the layout is measured off are even at every scale.
 *   · `hairline` is **not scaled at all**. It is 1 below 150% and 2 at and
 *     above it, which is the whole of "never scale a border": a 1px border
 *     multiplied by 1.5 is the single most common source of blurry chrome,
 *     and every border in `app.qss` reads `%{hairline}px` for that reason.
 *   · `win-min-w` and `win-min-h` are **not scaled either**, and for a
 *     different reason: they are the only two metrics measured against the
 *     *screen* rather than against the window. 1024 × 700 at 150% is
 *     1536 × 1050 and Jan's display is 1440 wide, so a scaled minimum is a
 *     window that cannot be put down (JAN-480).
 *   · everything else scales continuously. A 7px handle is 7px because it
 *     centres on a pixel, not because 7 approximates something.
 *
 *  `menubar-item-pad-v` is answered here too and is not in the token file at
 *  all: it is derived from the resolved platform face. See the comment on
 *  `derivedMetric` in Tokens.cpp for why it has to be. */
int px(const QString &name);

/** `--radius-pill` as Qt will actually draw it on a box @a boxPx across.
 *
 *  The token is 999 because that is the CSS idiom — a browser clamps an
 *  over-large radius to half the box and gives you a pill. **Qt does not
 *  clamp: it drops the rounding entirely.** Measured on a 24px button, a
 *  radius of 12 rounds and 13 is already a square corner, so `999px` written
 *  out longhand draws as a rectangle (JAN-216, in the Python suite, where this
 *  cost four sites).
 *
 *  So a pill in this window is `%{pill-<metric>}` in `app.qss` — which is this
 *  function of `px(<metric>)` — and never `%{radius-pill}`. It is the same
 *  clamp as the suite's `flat_pill()` and PAGEdesigner's `Flat::pill()`, which
 *  is what `spec/shared-metrics.json` means by one pill in three builds
 *  (JAN-871).
 *
 *  Takes the box in *scaled* pixels, because that is what `px()` hands back
 *  and what the stylesheet is laid out in. Half of nothing is nothing, so a
 *  box of 0 or 1 comes out square, which is what a 1px box is. */
int pill(int boxPx);

/** Colour token, e.g. colour("surface-chrome"). */
QColor colour(const QString &name);

/** Raw token text, e.g. value("font-ui"). */
QString value(const QString &name);

/** The UI font: the first family from --font-ui that is actually installed. */
QFont uiFont(int pixelSize = 0);

/** :/app/app.qss with every %{token} substituted for the current theme. */
QString styleSheet();

/** Glass (JAN-1137; docs/DESIGN-TOKENS.md §3.11–3.12). While on, styleSheet()
 *  ends with glassSheet(): the main window's see-through layer,
 *  `app/resources/glass.qss`. Off by default, and with it off styleSheet() is
 *  app.qss alone. Set by MainWindow when the desktop is frosting it; see
 *  `Glass.h`. */
void setGlass(bool glass);
bool glass();
QString glassSheet();

/** The pop-ups' half of glass (JAN-1156, PAGEdesigner's JAN-1152): while this
 *  and glass() are both on, styleSheet() ends with popupGlassSheet() as well,
 *  `app/resources/glass-popups.qss` — the menus, combo lists and tooltips on
 *  their glass sheet. Set by MainWindow only when the desktop frosts pop-ups
 *  too. */
void setGlassPopups(bool glass);
bool glassPopups();
QString popupGlassSheet();

/** Whether glass wears its dark table: Dark, or Follow desktop on a dark
 *  scheme. */
bool glassIsDark();

/** A §3.11 glass layer (`glass-sheet`, `--glass-desk`, …) in the current
 *  theme: its tint with the solidity as alpha. A token tint follows the live
 *  scheme like colour(). Invalid for a name the table does not have. Kept
 *  apart from colour(): nothing but the glass window reads these. */
QColor glassColour(const QString &name);
QStringList glassNames();

/** Token names asked for but not defined — empty unless there is a bug. */
QStringList unknownTokens();

} // namespace Tokens
