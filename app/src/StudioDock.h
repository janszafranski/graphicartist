#pragma once

#include "PanelHost.h"

#include <QHash>
#include <QJsonObject>
#include <QPoint>
#include <QRect>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>

class QLabel;
class QSplitter;
class QStackedWidget;
class QTabBar;
class QToolButton;

/** A panel in a window of its own — §11.1's **Floating** state.
 *
 *  Frameless on purpose: the 22px title bar with its Dock and Close buttons is
 *  the spec's, not the window manager's, so moving it and resizing it from any
 *  edge are ours to implement rather than the desktop's to provide. The
 *  minimum is §11.1's 180×140.
 *
 *  The panel body is not rebuilt to float. The same widget is moved out of the
 *  dock's stack and back again, which is what keeps a floating Colour panel
 *  connected to the selection — its wiring was done once, when it was built. */
class FloatingPanel : public QWidget
{
    Q_OBJECT
public:
    FloatingPanel(const QString &name, QWidget *body, QWidget *parent);

    QString panelName() const { return m_name; }
    QWidget *body() const { return m_body; }
    /** The title bar, which is also the drag handle. */
    QWidget *titleBar() const { return m_titleBar; }

    /** Re-dock, and close — set by the dock that owns the panel. */
    std::function<void()> onDock;
    std::function<void()> onClose;

    /** §11.2: dragging the title bar is a dock drag as well as a move, so the
     *  dock is told where the pointer is and where it was let go. */
    std::function<void(QPoint, Qt::KeyboardModifiers)> onDragMove;
    std::function<void(QPoint, Qt::KeyboardModifiers)> onDragEnd;
    /** Esc during a title-bar drag puts the window back (§11.2). */
    void cancelDrag();

protected:
    bool eventFilter(QObject *watched, QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    /** Which edges of the window @a p (local) is within the resize margin of.
     *  Empty anywhere else, which is where a press starts nothing. */
    Qt::Edges edgeAt(const QPoint &p) const;
    void applyCursor(Qt::Edges edges);

    QString m_name;
    QWidget *m_body = nullptr;
    QWidget *m_titleBar = nullptr;
    Qt::Edges m_resizing;
    bool m_moving = false;
    QPoint m_grab;      // where the press was, in global coordinates
    QRect m_startGeom;  // the geometry it was at when the press landed
};

// The Studio dock: §10 of the UI spec, with §11's docking rules.
//
// Three tab groups at the right edge, each a tab strip over one visible panel,
// built from the spec's panel tables. Panel bodies are created on first use, so
// twenty panels do not cost twenty panels' worth of widgets at startup.
//
// §11.1's four states are all real here: a panel is one of the tabs of its
// group, in a window of its own, in a group that has been collapsed to its tab
// strip, or closed and reachable again from View ▸ Studio. The whole dock
// collapses to §11.3's 26px rail, and a rail icon opens its panel as a
// temporary overlay over the canvas rather than giving the dock's width back.
//
// §11.2's drag is here too: a tab dragged onto another group's strip joins it
// there, dragged out of the dock floats, and a floating panel's title bar
// dragged back over a strip docks again. What is **not** in are its two
// structural targets — dropping on a group's top or bottom edge to *split* it
// into a new group, and on the dock's left edge to make a second column. Both
// need a dock whose group count is not §10.1's three.
class StudioDock : public QWidget, public PanelHost
{
    Q_OBJECT
public:
    /** §11.1, minus Collapsed: a collapsed *group* is a property of the group
     *  and not of the panel, so the panel inside one is still Tabbed. */
    enum class State { Tabbed, Floating, Closed };

    explicit StudioDock(QWidget *parent = nullptr);

    /** Raise the named panel, switching group, re-docking or expanding as
     *  needed. Returns false if unknown. */
    bool showPanel(const QString &name) override;

    /** Every panel the spec gives the dock, including the ones currently closed
     *  — View ▸ Studio has to be able to offer one back. */
    QStringList panelNames() const override;

    /** The named panel's body, built if it has not been shown yet. Null if the
     *  spec has no such panel. */
    QWidget *panelWidget(const QString &name) override;

    /** One control inside a panel, by the spec label it was built from — the
     *  same label-not-position rule the context toolbar uses, so a reordered
     *  panel table cannot connect the wrong widget. Builds the panel if
     *  needed. */
    QWidget *control(const QString &panel, const QString &label,
                     const QString &member = QString()) override;

    /** Announce the panels already built — the default tab of each group, which
     *  exists before the window has had a chance to install onPanelBuilt.
     *  Without this those three panels would be the only inert ones. */
    void announceBuiltPanels();

    // ----------------------------------------------------------- §11.1 ---

    State panelState(const QString &name) const;
    /** Take the panel out of the dock and into a window of its own. */
    void floatPanel(const QString &name);
    /** Put it back in the group it came from, and raise it there. */
    void dockPanel(const QString &name);
    /** Remove it from the dock without destroying it (§11.1 Closed). */
    void closePanel(const QString &name);
    FloatingPanel *floatingWindow(const QString &name) const;

    // ----------------------------------------------------------- §11.3 ---

    int groupCount() const { return m_groups.size(); }
    /** Which group the panel belongs to, floating or not. -1 if unknown. */
    int groupOf(const QString &name) const;
    /** The group §10.1 puts it in, which is where Reset Group sends it back. */
    int homeGroup(const QString &name) const;
    /** §10.2's Move to Group ▸ — the composition change §11.2's drag would
     *  otherwise be the only way to make. */
    void movePanelToGroup(const QString &name, int group);
    /** §10.2's Reset Group — the tabs §10.1 put there, back in its order. */
    void resetGroup(int group);
    /** §11.2's drop: the panel lands in @a group at tab position @a index,
     *  changing group if it has to. */
    void dropPanel(const QString &name, int group, int index);

    /** The panel being dragged right now, empty when none is (§11.2). */
    QString draggingPanel() const { return m_drag.active ? m_drag.panel : QString(); }
    /** The drop indicator drawn in the chrome — §11.2 is explicit that it is
     *  not a ghost window. Null when nothing is being dragged over a group. */
    QWidget *dropZone() const { return m_dropZone; }
    /** The group's tabs as they are now: docked panels, in tab order. */
    QStringList groupTabs(int group) const;
    /** The tab showing in that group, or empty when it has none. */
    QString currentPanel(int group) const;

    void setGroupCollapsed(int group, bool on);
    bool isGroupCollapsed(int group) const;
    /** The height a group shrunk to its tab strip settles at: the strip, plus
     *  JAN-270's hairline above and below it. */
    static int collapsedGroupHeight();

    /** Read-only handles on a group's own widgets, in §10.1's order. The GUI
     *  test drives the real tab strip and the real header buttons through
     *  these; `findChildren` cannot, because a QSplitter does not keep its
     *  children in the order they were added to it. */
    QWidget *groupWidget(int group) const;
    QTabBar *groupTabBar(int group) const;
    /** The group's shrink/expand chevron. It is on the tab strip and not in the
     *  panel header, because the header is what a collapse hides — a button
     *  that disappears at the moment it would read "expand" is not a toggle
     *  (JAN-270). */
    QToolButton *groupCollapseButton(int group) const;

    /** The whole dock, down to §11.3's 26px rail and back. */
    void setCollapsed(bool on);
    bool isCollapsed() const { return m_collapsed; }
    /** The width to give the dock back when it comes out of the rail. */
    int openWidth() const { return m_openWidth; }
    /** A rail icon, by the panel it opens. Null unless the dock is collapsed. */
    QToolButton *railButton(const QString &name) const;
    /** The temporary overlay a rail icon opened, or null. */
    QWidget *overlay() const { return m_overlay; }
    void closeOverlay();

    // ----------------------------------------------------------- §11.5 ---

    /** Everything a workspace remembers about this dock: group composition,
     *  which tab is up, collapsed state, group heights, and the floating
     *  windows with their geometry. */
    QJsonObject saveLayout() const;
    /** Apply what @a layout carries and leave the rest alone, so a layout
     *  written by an older build is a partial instruction rather than a
     *  reset. */
    void restoreLayout(const QJsonObject &layout);

Q_SIGNALS:
    /** The dock's width changed category — collapsed to the rail, or back.
     *  The splitter it sits in belongs to the window, not to the dock. */
    void collapsedChanged(bool collapsed);

    /** A panel floated, closed, came back or changed group. View ▸ Studio's
     *  ticks are a view of this and cannot be left to guess. */
    void panelsChanged();

protected:
    void resizeEvent(QResizeEvent *e) override;
    /** §11.3: a click anywhere outside a rail overlay closes it again. */
    bool eventFilter(QObject *watched, QEvent *e) override;

private:
    struct Group;

    QWidget *buildGroup(int index, QWidget *parent);
    /** Rebuild a group's tab strip from the panels currently docked in it,
     *  keeping @a raise up if it is one of them. */
    void refreshTabs(int group, const QString &raise = QString());
    /** Give the group holding @a panel enough height to show it, taking the
     *  space from the roomiest other group. */
    void growGroupFor(const QString &panel);
    /** Grow group @a target to @a want pixels, taking what it needs from the
     *  roomiest other group and never below a group's own minimum. */
    void giveGroup(int target, int want);
    /** The reverse, for a group that has just been shrunk to its strip: share
     *  the height it is no longer using among the sections that still are,
     *  rather than leaving it as a hole in the dock. */
    void handBackHeight(int shrunk);
    QWidget *panelBody(const QString &name, QWidget *parent);
    /** Fill in a stack page the first time it is needed. */
    void realise(const QString &name, QWidget *host);
    /** The host widget of a panel, built, wherever it currently lives. */
    QWidget *hostOf(const QString &name);
    /** Put a host back in its group's stack, at its spec position among the
     *  pages that are there. */
    void returnHost(const QString &name);
    void buildRail();
    void openOverlay(const QString &name);

    // ------------------------------------------------- §11.2's drag ---

    struct Drop
    {
        int group = -1;  // -1 means "nowhere in the dock": float it
        int index = 0;   // where in that group's tab strip
    };
    /** Where a pointer at @a globalPos would drop. Ctrl always floats (§11.2). */
    Drop dropAt(const QPoint &globalPos, Qt::KeyboardModifiers mods) const;
    /** Draw — or hide — the drop indicator for @a where. */
    void showDrop(const Drop &where);
    /** The tab-strip half of §11.2, filtered off each group's QTabBar.
     *  Returns true when the event was the drag's and not the strip's. */
    bool handleTabDrag(class QTabBar *tabs, QEvent *e);
    void endDrag(const QPoint &globalPos, Qt::KeyboardModifiers mods);
    /** qApp's filter is installed only while something needs it: a rail
     *  overlay to dismiss, or a drag to hear Esc. */
    void updateGlobalFilter();
    /** Destroy the panel's floating window, if it has one, and hand activation
     *  back to the main window when that window was the active one. A tool
     *  window that closes without doing so leaves the application with no
     *  active window at all, and then no keyboard shortcut fires. */
    void removeFloat(const QString &name);

    QVector<Group *> m_groups;
    QSplitter *m_splitter = nullptr;
    QWidget *m_rail = nullptr;
    QWidget *m_overlay = nullptr;
    QString m_overlayPanel;
    QHash<QString, QToolButton *> m_railButtons;
    QHash<QString, QWidget *> m_hosts;
    QHash<QString, FloatingPanel *> m_floats;
    QHash<QString, State> m_state;
    QWidget *m_dropZone = nullptr;  // the wash over the group being dropped on
    QWidget *m_dropCaret = nullptr; // the insertion caret in its tab strip

    struct DragState
    {
        bool armed = false;  // a press on a tab, not yet far enough to be a drag
        bool active = false;
        bool wasCurrent = false; // the pressed tab was already the one showing
        bool fromFloat = false;
        QString panel;
        QPoint press;     // global, where the press landed
        QRect startGeom;  // a floating window's geometry when the drag began
    };
    DragState m_drag;

    QVector<int> m_defaultHeights;
    bool m_sized = false;
    bool m_collapsed = false;
    int m_openWidth = 0;
};
