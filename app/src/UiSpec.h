#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// spec/ui-spec.json, compiled into the binary.
//
// docs/UI-SPEC.md is the source of truth and tools/build-ui-spec.mjs generates
// the JSON from it. The app reads the JSON and never hard-codes a control, a
// tool order or a menu: if the spec changes, the window changes on the next
// build with no C++ edit.
namespace UiSpec {

struct Control
{
    bool isSeparator = false;
    int n = 0;
    QString label;
    QString type;
    QString zone;
    QString values;
    QString defaultValue;
    QString notes;
    QString icon;
    QString shortcut;
    int count = 1;
    bool selectionOnly = false;
};

struct ToolMember
{
    QString id;
    QString label;
};

struct ToolSlot
{
    bool isSeparator = false;
    int n = 0;
    QString id;
    QString label;
    QString key;
    bool flyout = false;
    QVector<ToolMember> members;
};

struct ContextToolbar
{
    QString id;
    QString tool;
    QString title;
    QString section;
    QString state;
    QString extendsPrevious;
    QVector<Control> controls;
};

/** §8's selection-type overlays: controls appended to whatever row is showing
 *  when the selection matches. `selection` is the spec's own wording — the
 *  Picture overlay's is literally "Picture". */
struct SelectionOverlay
{
    QString id;
    QString selection;
    QString kind; // "append" | "replace"
    QVector<Control> controls;
};

/** §9's on-canvas object bar: at most four buttons under the selection's
 *  bounding box, chosen by what is selected. `selection` is the spec's own
 *  wording — "Blend group", "Stencil" — and the buttons are its labels. */
struct ObjectBarRow
{
    QString selection;
    QStringList buttons;
};

struct MenuItem
{
    QString kind; // "item" | "submenu" | "sep"
    QString label;
    QString id;
    QString ref;
    QVector<MenuItem> items;

    /** A hover hint supplied by whoever generated this item, for the members
     *  that are *content* rather than commands — a style out of the library, a
     *  Studio panel, a file in Open Recent. Those cannot have a row in
     *  data/control-hints.json: the list changes while the application is
     *  running, and the ones that do not would be a second copy of the style
     *  library kept in step by hand. Empty on everything read from the spec,
     *  which is a command and gets its authored sentence by label. */
    QString hint;
};

struct Menu
{
    QString label;
    QString id;
    QVector<MenuItem> items;
};

struct Panel
{
    QString name;
    QString id;
    QString placement;
    QString group;
    int defaultHeight = 0;
    QVector<Control> controls;
};

struct DockGroup
{
    QString title;
    QString defaultHeight;
    QStringList tabs;
};

/** One row of §10.1's bottom-dock table: which panels a document mode puts in
 *  the bottom dock, and whether it starts open. */
struct DockBottom
{
    QString mode;
    QStringList tabs;
    bool open = false;
    int height = 140;
};

struct Region
{
    QString name;
    QString size;
    QString notes;
};

bool load(QString *error);

const QVector<Region> &regions();
const QVector<Menu> &menus();
const QVector<Control> &standardToolbar();
const QVector<ToolSlot> &drawingToolbar();
const QVector<ContextToolbar> &contextToolbars();
const QVector<SelectionOverlay> &selectionOverlays();
const SelectionOverlay *selectionOverlay(const QString &id);

/** §9's object bar rows, in spec order. */
const QVector<ObjectBarRow> &objectBar();
/** The row for @a selection — the spec's own wording — or nullptr. */
const ObjectBarRow *objectBarRow(const QString &selection);
const QVector<DockGroup> &dockGroups();
const QVector<DockBottom> &dockBottom();
/** The bottom-dock row for a mode name — "Stopframe" — or nullptr. */
const DockBottom *dockBottomFor(const QString &mode);
const QVector<Panel> &panels();

/** The context toolbar for a tool id, preferring the stateless variant. */
const ContextToolbar *contextToolbarFor(const QString &toolId);

/** One exact row by its own id — "pointer" has two, one per selection state. */
const ContextToolbar *contextToolbarById(const QString &id);
const Panel *panel(const QString &name);

} // namespace UiSpec
