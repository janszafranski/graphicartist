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

/** Numeric token, e.g. px("region-toolcol") -> 34. */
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
