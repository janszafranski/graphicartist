#pragma once

#include <QString>

class QWidget;

// Help ▸ User Guide and Help ▸ Quick Start Guide — UI-SPEC §3.
//
// The guides are written as Markdown in docs/guide/, converted to Qt-flavoured
// HTML by tools/build-guide.mjs and compiled into the binary. They are shown
// in a QTextBrowser in a window of our own, not handed to a browser: this
// application has no web runtime (docs/STACK.md), and a help window that only
// works on a machine with a configured default browser is a help window that
// fails exactly where it is needed.
//
// The window has Back and Contents, a zoom, Print…, Full Screen and Close,
// and a key for each — Esc or Ctrl+W, Ctrl+P, F11, Ctrl+- / Ctrl++ / Ctrl+0 —
// which are the Python suite's guide window's (JAN-740), so a guide reads the
// same in every app in the collection (JAN-980).
//
// The window is **not modal** — you read the guide with the drawing still in
// front of you, and nothing waits for it to be closed. That is also why
// nothing here goes through MainWindow::studioRunner: there is no exec() to
// route, which is what tools/check-dialog-seams.mjs is protecting against.
namespace Help {

enum class Guide {
    UserGuide,  //!< docs/guide/user-guide.md
    QuickStart, //!< docs/guide/quick-start.md
};

/** Open @a guide in its own window, or raise the one that is already open —
 *  one window per guide, so clicking the menu item twice does not stack two
 *  copies of the manual.
 *
 *  @a parent is the window the help belongs to; the help window is a sibling
 *  of it rather than a child, so it gets a task-bar entry and can be left open
 *  behind the drawing.
 *
 *  @returns false when the guide is not in this build — which means a target
 *  that was linked without the help resource, since the guides otherwise ship
 *  inside the executable. The caller reports it; there is nowhere else to
 *  look. */
bool open(Guide guide, QWidget *parent);

/** Where @a guide lives in the resource tree. Public for the smoke test, which
 *  asserts that both guides are actually compiled in — a Help menu with two
 *  items that open nothing is the thing this whole file exists to avoid. */
QString resourcePath(Guide guide);

/** The window title for @a guide, e.g. “just a… GRAPHICartist — User Guide”.
 *  Typographic quotes, because tools/check-app-name.mjs reads an ASCII quote
 *  before the name as the start of a second string copy of it. */
QString title(Guide guide);

/** Help ▸ Buy Me a Coffee ☕ — UI-SPEC §3, last item in the menu.
 *
 *  The same page `just a... PAGEdesigner` and `just a... WEBcreator` open, so
 *  it is a fact about the collection rather than about this application, and
 *  it lives in one place here. */
constexpr const char *kCoffeeUrl = "https://buymeacoffee.com/IryQXWM5Id";

/** This application's page on the collection's site — Help ▸ About's link. */
constexpr const char *kAppPageUrl =
        "https://janszafranski.github.io/just-a-collection-of-apps/graphicartist.html";

/** Hand @a url to the desktop. True when something took it.
 *
 *  `xdg-open` first and QDesktopServices only as the fallback, which is the
 *  wrong way round until you have seen it fail: Qt's openUrl() returns false
 *  and does nothing at all on some Wayland desktops, and that is how the
 *  sibling Python app's links became dead buttons. `xdg-open` honours the
 *  user's own default browser and works there.
 *
 *  Nothing in this window calls it directly — MainWindow::urlOpener is the
 *  seam, because a test driving the menu item for real would open a browser on
 *  the build machine. */
bool openExternal(const QString &url);

} // namespace Help
