#pragma once

#include "UiSpec.h"

#include <QFrame>
#include <QString>
#include <QStringList>
#include <QWidget>

class QAction;
class QIcon;
class QMenu;
class QToolButton;

// Builds a real widget for one spec control.
//
// Every metric comes from the tokens and every control type from the spec's
// closed vocabulary (§1.1), so adding a control to docs/UI-SPEC.md is enough to
// make it appear in the window. Label -> icon resolution is shared with the
// HTML mockup through data/control-icons.json; a control with no icon renders
// as two-letter initials rather than borrowing an unrelated glyph, which keeps
// the gap in the icon set visible instead of hidden.
namespace Controls {

bool loadIconMap(QString *error);

/** Icon id for a control label, or empty if the set has no icon for it. */
QString iconForLabel(const QString &label);

/** Reads data/control-hints.json: one authored sentence per control label
 *  saying what the control *does*.
 *
 *  Every generated control has always had *a* tooltip, composed from the spec
 *  as "<Label> — <Values> · default <Default>". That is the gap JAN-723 is
 *  about: on a control labelled *Fill Type* a hint that opens with the words
 *  "Fill Type" tells a reader nothing they could not see. The authored
 *  sentence replaces that opening clause; the Values and default cells stay on
 *  as a second clause, which is worth having once you know what the number is
 *  for. */
bool loadHintMap(QString *error);

/** The authored hint for a control label, or empty when nobody wrote one. */
QString hintForLabel(const QString &label);

/** The hover hint for one menu item at @a path ("Arrange ▸ Rotate ▸ 90° left"),
 *  labelled @a label.
 *
 *  Two keys, in order. `byMenuPath` wins where it has a row, because a label is
 *  not unique in a menu tree: *Drawing* is four unrelated commands here and
 *  *Delete* three. Everything else falls back to the control's own row in
 *  `byLabel`, which is the common case and the point — *Group* the toolbar
 *  button and *Arrange ▸ Group* are one command and want one sentence, and 46
 *  of the 170 menu labels already had one written for the control of the same
 *  name before this card. labelKey() drops the ellipsis a dialog-opening item
 *  carries, so "Save As…" finds "save as".
 *
 *  Empty when nobody authored one, and the path is recorded. Returning the
 *  label instead would be the JAN-723 defect with extra steps: a menu item
 *  whose hover text is its own name is worse than no hover text, because it
 *  pops a box over the menu to say nothing. The empty return leaves the action
 *  with no tooltip at all, which Qt renders as nothing and
 *  ShellTest::everyMenuItemSaysWhatItDoesAndQtWillShowIt renders as a
 *  failure. */
QString menuHint(const QString &path, const QString &label);

/** Let @a menu show its items' hover hints at all.
 *
 *  `QMenu::toolTipsVisible` is **false** by default, and with it false
 *  QMenu::event() drops the ToolTip event without looking at the action under
 *  the pointer. So an action can carry a perfectly good hint and a person
 *  hovering it still sees nothing — which is how JAN-728's second fault hid
 *  behind its first: had the missing tooltips been added on their own, not one
 *  of them would have appeared, and a test asserting the strings were set
 *  would have passed anyway.
 *
 *  One function rather than a bare setToolTipsVisible() per site, and it lives
 *  here rather than in MainWindow.cpp, because the flag is needed at every
 *  `new QMenu` in the application and five different files build them. JAN-728
 *  set it in buildMenus() only, so the nine menu-bar menus showed their hints
 *  and the twelve menus that are not on the bar did not — a context menu is
 *  hovered like any other. ShellTest::everyMenuSaysWhatItDoesAndQtWillShowIt
 *  holds every menu it can reach to this. */
void showHintsOnHover(QMenu *menu);

/** Put the authored hint for the item at @a path on @a a, keyed by @a a's own
 *  text, and answer whether there was one.
 *
 *  Nothing is set when no row exists, rather than the label being used as its
 *  own hint: a box that repeats the name of the item you are already pointing
 *  at is the JAN-723 defect, and QMenu hides on an empty stored tooltip, so an
 *  unset hint renders as nothing rather than as a redundant box. The missing
 *  row comes back out of unhintedMenuItems() instead, which is what turns it
 *  into a test failure naming the row to add.
 *
 *  For the hand-built menus — the panel menus, the ruler menu, the dock's
 *  header and tab menus — whose items are commands, and so want the same
 *  sentence as the menu-bar item or toolbar button of the same name.
 *  Items whose label is *content* compose their own and do not come here. */
bool hintMenuAction(QAction *a, const QString &path);

/** Menu item paths that were built with no authored hint, for the guardrail.
 *  Paths rather than labels, because the path is what you add a row for when
 *  the label turns out to be one of the ambiguous ones. Separate from
 *  unhintedLabels() so a failure names the surface it is about. */
QStringList unhintedMenuItems();

/** Labels the hint file deliberately exempts, with the reason it gives. */
QStringList exemptHintLabels();

/** Every icon id data/control-icons.json names, from all three of its maps.
 *  A row naming a glyph nobody drew is a control that silently falls back to
 *  initials, so the test holds this set against the icon set itself. */
QStringList mappedIconIds();

/** Per-member icon ids for a radio run; entries may be empty. */
QStringList radioIcons(const QString &label, const QStringList &members);

/** Member labels for a radio/drop control, parsed from its Values cell. */
QStringList valueItems(const UiSpec::Control &c);

/** Member labels for a multi-instance control: its own label split on " / "
 *  when that accounts for every instance, otherwise its Values cell. */
QStringList memberNames(const UiSpec::Control &c);

/** A context-toolbar control, laid out horizontally and sized to its content.
 *  Panels supply their own label column, so they pass withLabel = false. */
QWidget *makeContext(const UiSpec::Control &c, QWidget *parent, bool withLabel = true);

/** A Studio-panel control: label above or beside its widget.
 *
 *  @a panel is the panel's spec name. Several panels declare a `grid` called
 *  "Gallery" and they are not the same control, so the few composites that
 *  have real behaviour are matched on the pair rather than on the label alone. */
QWidget *makePanel(const UiSpec::Control &c, QWidget *parent, const QString &panel = QString());

/** A square icon-only button, @a side pixels, for the chrome that is not
 *  generated from the spec: §12.5's status bar sits in a 24px region and
 *  cannot seat the 26px `btn` the toolbars use. Falls back to the label's
 *  initials when the icon set has no glyph, exactly as the generated controls
 *  do, so a missing icon shows up in the coverage report rather than as a
 *  blank button. */
QToolButton *glyph(const QString &label, const QString &iconId, bool checkable, int side,
                   QWidget *parent);

/** An icon with the small corner wedge that marks a button whose click opens
 *  a menu: the rail's flyout slots (§5.1) and every `split` (JAN-979). */
QIcon withFlyoutMarker(const QIcon &base, int size);

/** A `split` is one button (JAN-979). It used to be a 26px face plus an 11px
 *  arrow, and the arrow was the "tiny v" Jan asked to have gone on PAGE-6. Now
 *  a click on the face opens one menu: what the face itself does comes first,
 *  as an entry, then the items the arrow used to hold. The menu is put
 *  together each time it opens, so the parts below can be refilled or
 *  replaced at any time and what shows is what they hold then.
 *
 *  A split with no items is a plain button whose click is its action — the
 *  standard toolbar's New, Undo, Redo, Paste and Export, whose arrows only
 *  ever offered their own name again. */

/** The face's own entry. Triggering it does what a click on the face did
 *  (`toggled` for a checkable face, then `clicked`), so code wired to the
 *  face's signals needs no change. Hide it where the items say it all. */
QAction *splitFaceEntry(QToolButton *face);

/** The items the arrow used to hold. Never shown itself: the menu that opens
 *  emits its aboutToShow first, so a menu rebuilt there is still current. */
QMenu *splitMenu(QToolButton *face);

/** Replace the items with @a items, which keeps its owner. */
void setSplitMenu(QToolButton *face, QMenu *items);

/** Put @a items where the face's single entry goes — §7.10 #3's Line Style,
 *  whose face is five styles rather than one action. */
void setSplitFaceMenu(QToolButton *face, QMenu *items);

QFrame *separator(Qt::Orientation o, QWidget *parent);

/** A toolbar separator: §6.2's 1px rule with 3px either side. */
QWidget *contextSeparator(QWidget *parent);

/** Labels that got no icon, for the coverage report. */
QStringList unmappedLabels();

/** Labels that were built with no authored hint, for the coverage report.
 *  Populated as the window is built, exactly as unmappedLabels() is, so it
 *  reports the controls a person can actually hover rather than every row the
 *  spec happens to contain. */
QStringList unhintedLabels();

/** Labels whose authored hint only restates the label — "Fill Type" on *Fill
 *  Type*, or a hint that opens with the label and adds nothing. A hint like
 *  that passes a non-empty check and still fails the reader, so it is counted
 *  separately rather than not at all. */
QStringList tautologicalHints();

} // namespace Controls
