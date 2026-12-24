#pragma once

#include "PanelHost.h"

#include <QHash>
#include <QColor>
#include <QJsonObject>
#include <QPixmap>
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

/** A panel torn off its tab strip — §11.1's **Floating** state.
 *
 *  Frameless on purpose: the 22px title bar with its Dock and Close buttons is
 *  the spec's, not the window manager's, so moving it and resizing it from any
 *  edge are ours to implement rather than the desktop's to provide. The
 *  minimum is §11.1's 180×140.
 *
 *  **It is a child widget, not a window** — §11.1's float is placed over the
 *  drawing area, and that is also the only place it *can* be placed. A Wayland
 *  client cannot position its own toplevels: Qt accepts `move()` and
 *  `setGeometry()` on one, applies the size, silently drops the position, and
 *  reports success. So every frame of the title-bar drag below worked and
 *  nothing on screen moved. Worse, a new toplevel with no compositor float
 *  rule is *tiled* — tearing a panel off shoved the drawing window aside and
 *  parked the panel beside it. Inside the window `move()` is Qt's own
 *  arithmetic and owes the compositor nothing. StudioDock::setFloatHost is
 *  where the parent comes from. See JAN-269.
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
    /** What the title bar reads, which is the panel's name unless something
     *  says otherwise. The floating tool column is 54px wide — only its Dock
     *  and Close buttons fit — so it clears the text and says what it is in
     *  the bar's tooltip instead of showing two letters of it. */
    void setTitleText(const QString &text);

    /** Put it at @a want, in the host's coordinates, clamped so the title bar
     *  stays catchable: never off the top or the left, and never further right
     *  or further down than leaves it something to be grabbed by. A float you
     *  cannot pick up again is a panel you have lost. */
    void setFloatGeometry(const QRect &want);
    /** The geometry it was *asked* for, which is what §11.5 remembers. A float
     *  squeezed by a window that is briefly too small must not have the
     *  squeeze saved as the place somebody put it. */
    QRect floatGeometry() const { return m_wanted.isNull() ? geometry() : m_wanted; }
    /** Apply floatGeometry() against the host's size as it is now. The host
     *  resizing is what turns a float that was inside it into one that is not
     *  — and at launch the canvas has no size at all until the window has been
     *  laid out, which is the restore path's whole problem. */
    void reclamp();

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
    /** @a want, moved — never resized — until it is somewhere the title bar
     *  can be reached. */
    QRect clampedToHost(const QRect &want) const;

    QString m_name;
    QWidget *m_body = nullptr;
    QWidget *m_titleBar = nullptr;
    QLabel *m_title = nullptr;
    Qt::Edges m_resizing;
    bool m_moving = false;
    QPoint m_grab;      // where the press was, in global coordinates
    QRect m_startGeom;  // the geometry it was at when the press landed
    QRect m_wanted;     // where it was put, before the host had its say
};

/** The app's own banner across the top of the Studio dock (JAN-1005, the
 *  JAN-1000 banner PAGEdesigner wears over its left-hand column). This window's
 *  panel column is the dock on the right, so that is where it goes; nothing
 *  sits above it, so there is no title to take away (JAN-1003 c).
 *
 *  **It asks for no width.** The art is 1200 × 320, and a pixmap's size as a
 *  minimum would stop the dock narrowing to §11.4's 220. So the hints carry no
 *  width, the art is scaled to the width it is given, and the height follows
 *  up to `kMaxHeight`.
 *
 *  **It fills the column, edge to edge.** Past the cap the art is narrower
 *  than the dock, and the gaps either side are painted with the art's own
 *  outermost columns, so the gradient carries on and nothing is cropped.
 *
 *  **A click folds it to one line** — the art's top row (background only)
 *  stretched across, with the name left-aligned on it. Space or Return does
 *  the same with focus, and the choice is kept under `kCollapsedKey`. */
class PanelBanner : public QWidget
{
    Q_OBJECT
public:
    static constexpr int kMaxHeight = 64;
    static constexpr const char *kCollapsedKey = "panelBannerCollapsed";

    explicit PanelBanner(QWidget *parent = nullptr);

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    const QPixmap &art() const { return m_art; }
    bool isCollapsed() const { return m_collapsed; }
    /** Folds or unfolds it, and remembers which for the next start. */
    void setCollapsed(bool collapsed);
    /** The strip's height: one line of the banner's font. */
    int collapsedHeight() const;
    /** White or near-black, whichever reads on the art's background. */
    QColor stripTextColor() const { return m_stripText; }
    /** What the strip says. */
    static QString name();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

private:
    void syncHint();

    QPixmap m_art;
    QPixmap m_scaled;
    QColor m_stripText;
    bool m_collapsed = false;
};

// The Studio dock: §10 of the UI spec, with §11's docking rules.
//
// Three tab groups at the right edge, each a tab strip over one visible panel,
// built from the spec's panel tables. Panel bodies are created on first use, so
// twenty panels do not cost twenty panels' worth of widgets at startup.
//
// §11.1's four states are all real here: a panel is one of the tabs of its
// group, floating over the canvas, in a group that has been collapsed to its
// tab strip, or closed and reachable again from View ▸ Studio. The whole dock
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
    /** Make the named panel the open tab of its group, and nothing else: no
     *  group grown or expanded, no closed or floating panel brought back.
     *  How-To at launch (JAN-1005) — the tab wins, the layout stays. */
    void raiseTab(const QString &name);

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

    /** The widget a torn-off panel is placed over and clamped to — the
     *  window's canvas area, set by MainWindow. Floats are frameless children
     *  of it and not windows of their own; FloatingPanel says why. The dock
     *  itself stays a sibling of this widget in §11.4's splitter, which is
     *  what keeps a float from ever painting over the tab strip it is being
     *  dragged back onto. Defaults to `window()` when nothing sets one. */
    void setFloatHost(QWidget *host);
    QWidget *floatHost() const;

    State panelState(const QString &name) const;
    /** Take the panel out of its tab strip and float it over the canvas. */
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
    /** JAN-270's hairline, as a layout inset. The group's contents are held
     *  this far in on every side so the strip and the stack cannot cover the
     *  border the stylesheet paints there. Exposed because chrome drawn over
     *  chrome looks identical whether the border is present or not, so the
     *  only way a test can see the frame at all is as geometry (JAN-908). */
    static int groupEdge();

    /** Read-only handles on a group's own widgets, in §10.1's order. The GUI
     *  test drives the real tab strip and the real header buttons through
     *  these; `findChildren` cannot, because a QSplitter does not keep its
     *  children in the order they were added to it. */
    QWidget *groupWidget(int group) const;
    QTabBar *groupTabBar(int group) const;
    /** Whether that group's strip is showing its labels, or is in §10.2's
     *  icon-only state because they stopped fitting. The tab *text* is the
     *  panel's name in either state — what the strip paints is the difference
     *  — so this is the only way to ask which one is on screen (JAN-942). */
    bool groupTabLabelsVisible(int group) const;

    /** The whole dock, down to §11.3's 26px rail and back. */
    void setCollapsed(bool on);
    bool isCollapsed() const { return m_collapsed; }
    /** The width to give the dock back when it comes out of the rail. */
    int openWidth() const { return m_openWidth; }
    /** A rail icon, by the panel it opens. Null unless the dock is collapsed. */
    QToolButton *railButton(const QString &name) const;
    /** The temporary overlay a rail icon opened, or null. */
    QWidget *overlay() const { return m_overlay; }
    /** The app's banner over the groups (JAN-1005). Hidden while collapsed. */
    PanelBanner *banner() const { return m_banner; }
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
    /** §10.2's overflow decision for one group: the labels are on while every
     *  label fits in the strip, and come off as a set when they stop fitting.
     *  Re-asked whenever the strip changes width or changes tabs. */
    void fitStrip(int group);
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
    /** Put @a g on the rung its collapsed state calls for: L2 open, L1 shrunk,
     *  so a shrunk section is told from the dock by tone and not by a drawn
     *  line (JAN-910, DESIGN-TOKENS §3.9). Idempotent, and a no-op for the
     *  open state, so an open group is pixel-identical to before. */
    void applyGroupRung(Group *g);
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
    /** Destroy the panel's float, if it has one, and hand the keyboard back to
     *  the window if the float was holding it. Deleting the focus widget
     *  leaves the application with nothing focused, and then no shortcut
     *  fires — which is how F4 stopped folding the dock after a floating panel
     *  had been docked again. */
    void removeFloat(const QString &name);

    QVector<Group *> m_groups;
    QSplitter *m_splitter = nullptr;
    PanelBanner *m_banner = nullptr;
    QWidget *m_rail = nullptr;
    QWidget *m_floatHost = nullptr;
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
    bool m_fitting = false; // fitStrip() is rebuilding a strip through refreshTabs()
    bool m_collapsed = false;
    int m_openWidth = 0;
};
