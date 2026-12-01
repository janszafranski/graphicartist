#pragma once

#include <QColor>
#include <QFont>
#include <QString>

// The design tokens, loaded from the compiled-in spec/tokens.json.
//
// docs/DESIGN-TOKENS.md is the source of truth; mockups/tokens.css is its
// machine-readable copy and spec/tokens.json is that flattened per theme by
// tools/build-tokens.mjs. Nothing here invents a value: an unknown token name
// is a programming error and is reported, not guessed.
namespace Tokens {

enum class Theme { Light, Dark };

bool load(QString *error);

Theme theme();
void setTheme(Theme t);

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

/** Numeric token, e.g. px("region-toolcol") -> 34, scaled by scale(). */
int px(const QString &name);

/** Colour token, e.g. colour("surface-chrome"). */
QColor colour(const QString &name);

/** Raw token text, e.g. value("font-ui"). */
QString value(const QString &name);

/** The UI font: the first family from --font-ui that is actually installed. */
QFont uiFont(int pixelSize = 0);

/** :/app/app.qss with every %{token} substituted for the current theme. */
QString styleSheet();

/** Token names asked for but not defined — empty unless there is a bug. */
QStringList unknownTokens();

} // namespace Tokens
