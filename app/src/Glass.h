#pragma once

// Glass (JAN-1137): whether the main window may be see-through, whether the
// desktop is actually frosting it, and how solid the sheet has to be for text
// to read. PAGEdesigner's `App::Glass` (JAN-1129 to JAN-1132, Windows in
// JAN-1136), carried over line for line so the two applications decide glass
// the same way; only the names round it are this application's.
//
// Route A (Jan, 30 December 2026, JAN-1124): the window is see-through and the
// *desktop* frosts what is behind it. The app never paints frost of its own.
// So a see-through window is only readable while the desktop is frosting it,
// and the app has to know that rather than assume it. On Jan's desktop a rule
// switches frost off for every window and one line lets PAGEdesigner's
// windows through (JAN-1127). just a... GRAPHICartist's windows need a line of their
// own; without it the desktop answers "no_blur" and the window stays solid,
// which is the point of asking rather than assuming.
//
// The answer comes from the desktop itself. Hyprland answers, over its own
// socket, `getprop <window> no_blur` for one window and
// `getoption decoration:blur:enabled` for all of them — the same two facts
// its renderer reads when it decides whether to frost a window. Anything other
// than a clear "frost is on for this window" is solid: not Hyprland, no
// socket, a socket that does not answer, a window it does not list, an answer
// that does not parse. So the failure direction is always today's look, never
// clear glass.
//
// What it cannot see: a compositor other than Hyprland. KWin and GNOME have no
// equivalent question an app can ask, so on those the window stays solid. That
// is the plan's "Other desktops: the apps keep the solid look" (JAN-1123).
//
// Windows (JAN-1136) asks Windows instead, with the same rule. The frost there
// is Mica, the material Windows 11 22H2 (build 22621) and later draws behind a
// whole window on request (`DWMWA_SYSTEMBACKDROP_TYPE`), and which, like
// Hyprland's frost on Jan's desktop, shows only the wallpaper. Frosted only on
// that build or later, with Settings' Transparency effects on, and when both
// DWM calls that put Mica behind the window return S_OK (`judgeWindows`).
// Anything else is solid. The calls themselves are in GlassWindows.cpp, the one
// file that differs between the two builds.

#include <QByteArray>
#include <QColor>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QFileSystemWatcher;
class QImage;
class QLocalSocket;
class QSize;
class QTimer;
class QWidget;

namespace Glass {

/** What the stored setting asks for, unless the environment overrides it:
 *  `GRAPHICARTIST_GLASS=1` forces glass on for this run and `=0` forces it off,
 *  without touching the saved preferences. Off by default. */
bool wanted();

/** Set by `main()` when the run exists to photograph the window —
 *  `--screenshot`, `--measure` and `--howto-shots` — so its pictures are solid whatever the
 *  setting is. They have no desktop behind them. */
void setPhotographing(bool photographing);
bool photographing();

/** Why the main window will not be made see-through on this run, or empty when
 *  it may be. Decided once, before the window exists: a window can only be
 *  made see-through before its native window is created. Glass is off, the run
 *  is photographing, or the platform is neither a Wayland nor a Windows desktop
 *  (`offscreen`, which the tests and `tools/howto-shots.sh` use, has no
 *  desktop behind it at all). */
QString whyNotSeeThrough();

/** The half of `whyNotSeeThrough()` the setting has nothing to do with: why
 *  this run could not have glass even with it switched on (photographing, or
 *  not a Wayland desktop). Empty when it could. */
QString whyUnavailable();

/** What the Glass switch shows (JAN-1132), in Tools ▸ Options ▸ Appearance and
 *  in View ▸ Appearance. Where glass cannot work it is greyed out and not
 *  ticked, whatever the stored setting says, so it never looks on while the
 *  window is solid; `note` is the one short line that says why. The stored
 *  setting is left alone: a greyed-out switch does not write. */
struct Switch {
    bool available = false;
    bool on = false;
    QString note;
};

/** Tests only: treat the offscreen platform as a desktop that could frost
 *  the window, so a test can build a real see-through `MainWindow` against a
 *  fake Hyprland and measure what glass paints. Never set by the app. */
void assumeDesktopForTests(bool assume);
inline bool windowMaySeeThrough() { return whyNotSeeThrough().isEmpty(); }

/** Whether @a widget should paint glass now: the main window it sits in was
 *  made see-through *and* is currently wearing glass (`setPainting`). The
 *  canvas and the rulers ask this before every paint; anything not inside the
 *  see-through main window — a dialog, a print preview, a test's bare widget —
 *  always answers no. */
bool paints(const QWidget *widget);
void setPainting(bool painting);

/** The shapes of the glass Jan chose (JAN-1134; docs/DESIGN-TOKENS.md §3.11).
 *  Fixed numbers, not metric tokens: the gap and the window rim are odd, and
 *  §1 rule 6 keeps metric tokens even. A Studio panel is a card with corner
 *  radius kCardRadius and kCardGap px of sheet round it; the window's rim is
 *  kRimWidth px, corner radius kRimRadius, and fades from full strength at the
 *  top to kRimFadeQuarter of it a quarter of the way down and kRimFadeBottom
 *  at the bottom. */
constexpr int kCardRadius = 10;
constexpr int kCardGap = 5;
constexpr double kRimWidth = 1.5;
constexpr double kRimRadius = 18;
constexpr double kRimFadeQuarter = 0.55;
constexpr double kRimFadeBottom = 0.35;

/** Paints the glass window's own surface on @a window: the one sheet
 *  (`--glass-sheet`) over the whole of it, *replacing* what was there, and the
 *  window's rim (`--glass-edge`) on top. Everything the chrome paints sits on
 *  this. Only called while the window wears glass. */
void paintSheet(QWidget *window);

// ---------------------------------------------------------------- pop-ups
//
// JAN-1156 (PAGEdesigner's JAN-1152): the menus, a combo box's list and the
// tooltips wear glass too, but only where the desktop frosts pop-ups as well as
// the window. Hyprland has one switch for every application's pop-ups,
// `decoration:blur:popups`, and it does not look at a window's `no_blur` rule;
// with it off a see-through pop-up would be clear glass, so with it off they
// stay solid (app.qss). It also discards every pixel of a frosted pop-up less
// solid than `decoration:blur:popups_ignorealpha`, so a pop-up's sheet is never
// less solid than that (`popupSheetColour`).

/** Whether @a widget is a pop-up that can wear glass: a menu, a combo box's
 *  drop-down list, a tooltip. */
bool isGlassPopup(const QWidget *widget);

/** Makes every glass pop-up see-through before its native window exists, and
 *  paints its sheet under it while pop-ups wear glass. A pop-up, like the main
 *  window, can only be made see-through before it exists, and a menu or a
 *  tooltip is created on its first showing, long after the main window — so
 *  this watches the whole application: a menu when it is polished (which Qt
 *  does before it creates the menu's window), a combo box's list when the combo
 *  adopts it. Installed once, on Hyprland only (Windows pop-ups are left as they
 *  are), and it touches nothing on a run whose window may not be see-through. */
void installPopupGlass();

/** Whether the glass pop-ups paint glass now, and how solid the desktop needs
 *  a frosted pop-up's pixels to be (`popups_ignorealpha`). Set by `MainWindow`. */
void setPopupsPainting(bool painting);
bool popupsPainting();
void setPopupFloor(double solidity);

/** The sheet a glass pop-up paints under its contents: `sheetColour()`, and
 *  never less solid than the pop-up floor, so the desktop frosts all of it. */
QColor popupSheetColour();

// ------------------------------------------------------------ readability
//
// Stage 4 (JAN-1131): text on glass stays readable on any wallpaper. The
// colour behind a glass surface is the sheet's tint over the frosted desktop,
// and on Jan's desktop the frost only ever shows the wallpaper (Hyprland's
// `blur:xray`). So the app works out what the frosted wallpaper can look like
// behind the window and paints the sheet at least solid enough that every
// text-bearing layer — the bars, a card, a tab, a field — keeps §8's contrast,
// for ordinary and secondary text alike. Jan's chosen solidity (§3.11) is the
// starting point; it only ever goes up, never down.
//
// The wallpaper comes from the desktop shell's own settings (`wallpaperPath()`)
// and the frost's finishing from Hyprland (`BlurFinish`). When either cannot be
// read, the backdrop is the worst there is: pure white and pure black.

/** §8's rule for text: 4.5 to 1. The sheet is chosen to clear kTextTarget, a
 *  little above it, so rounding in the desktop's blending cannot take it under. */
constexpr double kTextContrast = 4.5;
constexpr double kTextTarget = 4.6;
/** One cell of the wallpaper, in screen pixels. Hyprland's frost on Jan's
 *  desktop (size 10, 3 passes) spreads a pixel over roughly 80px, so a 32px
 *  average is never smoother than the real frost: its lightest and darkest
 *  cells are at least as extreme as anything that can sit behind the window. */
constexpr int kCellPx = 32;

/** WCAG 2 contrast ratio between two colours, ignoring alpha. */
double contrastRatio(const QColor &a, const QColor &b);

/** @a top, with its alpha, painted over the opaque @a under — the way both Qt
 *  and Hyprland blend, on the encoded 0–255 values. */
QColor over(const QColor &top, const QColor &under);

/** How Hyprland finishes its frost (`decoration:blur:*`): the contrast and
 *  brightness it applies, and the saturation boost while blurring. `known` is
 *  false unless all three were read. Its `noise` is left out: a grain of a
 *  few levels either way, pixel by pixel, that averages out across a letter
 *  and does not move the colour text is read against. */
struct BlurFinish {
    double contrast = 1;
    double brightness = 1;
    double vibrancy = 0;
    bool known = false;
};

/** The wallpaper as the screen shows it — scaled to cover @a screen and
 *  cropped, as the shell does — averaged into kCellPx cells. */
QList<QColor> wallpaperCells(const QImage &wallpaper, const QSize &screen);

/** Every colour the frost can put behind the window, from @a cells: each cell
 *  run through @a finish, with the saturation boost at none, half and all of
 *  what it can add. Only the
 *  lightest, darkest and most colourful cells are kept, which are the ones
 *  that can be worst. With no cells, or @a finish not known, the worst case:
 *  pure white and pure black. */
QList<QColor> backdrop(const QList<QColor> &cells, const BlurFinish &finish);

/** The layers text sits on, painted over the sheet, in the current theme:
 *  none (the bars, rail, rulers, hint line and status bar), the card, the card
 *  and a tab at rest, the card and the open tab, the card and a field. */
QList<QList<QColor>> textLayers();

/** The least solidity, from @a chosen up in steps of 0.01, at which @a tint
 *  with every stack in @a layers over it, over every colour in @a behind,
 *  gives each of @a texts at least kTextTarget. 1 if nothing short of solid
 *  does. */
double sheetFloor(const QColor &tint, double chosen, const QList<QList<QColor>> &layers,
                  const QList<QColor> &texts, const QList<QColor> &behind);

/** The colours that can be behind the window now (`backdrop()`); the worst
 *  case until something says otherwise. Setting it repaints nothing by itself. */
void setBackdrop(const QList<QColor> &behind);
QList<QColor> currentBackdrop();

/** The sheet as it is painted now: §3.11's `--glass-sheet`, at Jan's chosen
 *  solidity or the floor for the current backdrop and theme, whichever is more
 *  solid. And the desk, never less solid than the sheet. */
QColor sheetColour();
QColor deskColour();

/** The desktop shell's wallpaper: illogical-impulse's `background.wallpaperPath`
 *  in `<config>/illogical-impulse/config.json` (a video's thumbnail for a
 *  video), where @a configHome is `XDG_CONFIG_HOME` or `~/.config`. Empty when
 *  the shell, the file or the key is not there. */
QString wallpaperSettings(const QString &configHome);
QString wallpaperPath(const QString &settingsFile);

/** Keeps currentBackdrop() up to date: reads the wallpaper from the shell's
 *  settings, measures it off the main thread, and does it again when the
 *  settings file or the wallpaper changes, or the frost's finishing does.
 *  Emits changed() after every new backdrop. */
class BackdropWatch : public QObject
{
    Q_OBJECT
public:
    explicit BackdropWatch(QWidget *window, const QString &configHome);

    void setFinish(const BlurFinish &finish);
    /** What the backdrop came from, for the log: the wallpaper's path, or why
     *  it is the worst case. */
    QString source() const { return m_source; }

Q_SIGNALS:
    void changed();

private:
    void reload();
    void apply(quint64 generation, const QList<QColor> &cells, const QString &source);

    QPointer<QWidget> m_window;
    QString m_settings;
    QFileSystemWatcher *m_watcher;
    QTimer *m_debounce;
    BlurFinish m_finish;
    QList<QColor> m_cells;
    QString m_from;   // where the cells came from
    QString m_source; // the same, with what the backdrop is missing
    quint64 m_generation = 0;
};

/** Hyprland's socket directory for this session, from `XDG_RUNTIME_DIR` and
 *  `HYPRLAND_INSTANCE_SIGNATURE`; empty when either is missing, which is any
 *  desktop that is not Hyprland. */
QString hyprlandSocketDir();

/** The address of this window in Hyprland's `j/clients` answer: the entry with
 *  this process id whose title is @a title, or failing that the largest window
 *  of this process. Empty when the process has no window in the list. */
QString findWindow(const QByteArray &clientsJson, qint64 pid, const QString &title);

/** The verdict from the three answers: `j/getoption decoration:blur:enabled`,
 *  `j/getprop <address> no_blur` and `j/getprop <address> opaque`. Frosted
 *  only when blur is on, this window's `no_blur` is false and it is not
 *  forced opaque. @a why says which answer decided it, for the log. */
bool judge(const QByteArray &blurEnabled, const QByteArray &noBlur, const QByteArray &opaque,
           QString *why = nullptr);

/** Windows' side of the question (JAN-1136). `build` is the third number of
 *  Windows' version, 0 when it is not known. `effects` is Settings ▸
 *  Personalisation ▸ Colours ▸ Transparency effects. `asked` is whether the
 *  window put the request to DWM at all: only a see-through window does, a
 *  solid one only wants to know whether it could. `extend` and `backdrop` are
 *  the HRESULTs of `DwmExtendFrameIntoClientArea` and of
 *  `DwmSetWindowAttribute(DWMWA_SYSTEMBACKDROP_TYPE, DWMSBT_MAINWINDOW)`. */
struct WindowsAnswer {
    unsigned build = 0;
    bool effectsKnown = false;
    bool effects = false;
    bool asked = false;
    long extend = -1;
    long backdrop = -1;
};
/** The first Windows build that can put Mica behind a whole window. */
constexpr unsigned kMicaBuild = 22621;

/** The verdict from Windows' answers: frosted only on kMicaBuild or later,
 *  with transparency effects on and, when asked, both calls S_OK. A solid
 *  window that was not asked is "could be frosted", which is what the Glass
 *  switch needs. @a why says which answer decided it. */
bool judgeWindows(const WindowsAnswer &answer, QString *why = nullptr);

/** A number from `j/getoption`: `{"float": 0.89}` or `{"int": 1}`. False when
 *  the answer carries neither. */
bool optionNumber(const QByteArray &json, double *value);
/** A switch from `j/getoption`: `{"bool": true}`, or `{"int": 1}` from older
 *  releases. False when the answer carries neither. */
bool optionBool(const QByteArray &json, bool *value);

/** Asks the desktop whether it is frosting @a window, now and again whenever
 *  the desktop re-reads its settings (Hyprland's `configreloaded` event) or the
 *  window is activated. Starts solid, unless `presume()` says otherwise;
 *  `frosted()` turns true only on a clear answer. Every question is asynchronous, so a desktop that does not answer
 *  never holds up the window. */
class FrostWatch : public QObject
{
    Q_OBJECT
public:
    explicit FrostWatch(QWidget *window);

    bool frosted() const { return m_frosted; }
    /** Why the last answer was what it was, in a few words. */
    QString why() const { return m_why; }
    /** Whether the desktop has answered at least once. */
    bool answered() const { return m_answered; }
    /** How the desktop finishes its frost, read in the same round as a
     *  "frosted" answer; not known otherwise. */
    BlurFinish finish() const { return m_finish; }
    /** Whether the desktop frosts this window's pop-ups too
     *  (`decoration:blur:popups`), and how solid a pop-up's pixels must be for
     *  it to (`popups_ignorealpha`). Read in the same round as a "frosted"
     *  answer; never true while the window is not frosted. */
    bool popups() const { return m_popups; }
    double popupFloor() const { return m_popupFloor; }

    /** Start from the last run's answer instead of from solid (JAN-1156).
     *  Hyprland can only say whether it frosts a window once the window is on
     *  the screen, so a window that waited for the answer opened solid and
     *  turned to glass later. The answer for this app does not change between
     *  runs unless the desktop's settings do, so the window wears what it wore
     *  last time from its first frame, and the real answer, asked as before,
     *  puts it right if it is different. Not answered() until then. */
    void presume(bool frosted, bool popups, double popupFloor);

    /** Ask again. Coalesced: several calls in one turn of the event loop make
     *  one round of questions. */
    void check();

Q_SIGNALS:
    /** When frosted() changes, or popups() does. */
    void frostedChanged(bool frosted);
    /** After every answer, changed or not — `why()` may have. */
    void settled();
    /** After every round of questions that read finish(). */
    void finishRead();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void begin();
    void ask(const QByteArray &request, std::function<void(bool ok, const QByteArray &)> answer);
    void settle(bool frosted, const QString &why, bool popups = false, double popupFloor = 1);
    void readFinish(int round, const QString &why, BlurFinish finish, int i);
    void readPopups(int round, const QString &why);
    void listen();
    void askWindows();

    QPointer<QWidget> m_window;
    QString m_dir;
    QTimer *m_coalesce;
    QLocalSocket *m_events = nullptr;
    QByteArray m_eventBuffer;
    int m_round = 0;
    int m_lookups = 0;
    bool m_frosted = false;
    bool m_popups = false;
    double m_popupFloor = 1;
    bool m_answered = false;
    QString m_why;
    BlurFinish m_finish;
};

} // namespace Glass
