#pragma once

#include <QIcon>
#include <QPixmap>
#include <QString>
#include <QStringList>

// The icon set, loaded from the compiled-in assets/icons/*.svg.
//
// Our icons are two-tone and theme themselves through CSS custom properties
// (`var(--icon-base, …)`), which Qt's SVG renderer does not resolve. We
// substitute the tone colours from the current theme before handing the
// document to QSvgRenderer, which keeps one asset tree serving both themes and
// every interaction state — no duplicate light/dark icon folders.
namespace Icons {

enum class Tone { Normal, Active, Disabled };

bool exists(const QString &id);

/** Full QIcon with Normal, Selected/Active and Disabled modes. */
QIcon icon(const QString &id);

QPixmap pixmap(const QString &id, int size, Tone tone = Tone::Normal);

/** First id in `candidates` that exists, or an empty string. */
QString firstExisting(const QStringList &candidates);

/** Drop the cache after a theme change. */
void themeChanged();

/** §K's high-contrast icons: draw every icon in the base tone alone, dropping
 *  the accent (docs/ICONS.md §3). The set is designed so that the *shape*
 *  distinguishes one icon from another and the accent only emphasises, which
 *  is what makes this safe — and tools/lint-icons.mjs fails an icon that has
 *  no base-tone element at all, because that is the one way this could leave
 *  a blank button. Clears the cache. */
void setHighContrast(bool on);
bool highContrast();

/** Ids that were asked for and do not exist. */
QStringList missing();

} // namespace Icons
