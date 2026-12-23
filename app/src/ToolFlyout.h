#pragma once

#include <QFrame>
#include <QIcon>
#include <QPointer>
#include <QTimer>
#include <QVector>

class QGridLayout;
class QToolButton;

// A Drawing toolbar slot's flyout: a row of icon buttons, one per member, that opens
// when the pointer rests on the slot (JAN-996).
//
// Jan, 23 Dec 2026: *"the submenus should flyout on hover over the icon, and
// not by clicking it. Also, the flyout should be a row of icons, not a menu
// list, with hint tips... that way all the flyout icons can be chosen, as well
// as the original one in the actual iconbar"*. So the slot itself is a plain
// button again — a click picks the tool it shows (§5.3: the member last
// picked) — and the flyout is reached by resting on it, which replaces
// JAN-976's one-click menu. The same as PAGEdesigner's rail, line for line
// where the two can be.
//
// A child of the window and not a popup window of its own. A `Qt::Popup` grabs
// the pointer, so the column under it could not be hovered and the row would
// never close by the pointer leaving it; a `Qt::ToolTip` window takes no
// keyboard focus, and the row has to be walkable with the arrow keys. A child
// widget raised over the canvas has neither problem, and on Wayland it needs
// no positioning from the compositor at all.
//
// It opens:
//   - after kOpenDelayMs resting on the slot, or at once when another slot's
//     row is already open (the pointer is running down the column);
//   - on Down, Right, Return or Enter with the slot focused, focus in the row;
//   - on a press held for kLongPressMs, or a press on the slot's corner mark —
//     the two ways in on a touch screen, which has no hover.
// It closes when the pointer has left both slot and row for kCloseGraceMs (the
// grace is what carries the pointer across the gap between them), on Esc, and
// when a tool is chosen from it or from the slot.
class ToolFlyout : public QFrame
{
    Q_OBJECT

public:
    struct Item
    {
        QString id;
        QString label;
        QIcon icon;
        QString hint;
        QString key;
        bool enabled = true;
    };

    static constexpr int kOpenDelayMs = 250;
    static constexpr int kCloseGraceMs = 300;
    static constexpr int kLongPressMs = 450;

    /** A row for the slot @a slotId, whose button is @a slot, shown over
     *  @a window. */
    ToolFlyout(const QString &slotId, QToolButton *slot, const QVector<Item> &items,
               QWidget *window);

    QToolButton *slotButton() const { return m_slot; }
    /** The row's button for member @a id, or null. */
    QToolButton *itemButton(const QString &id) const;

    /** Highlight the member whose id is @a id, if it is one of these. */
    void setCurrent(const QString &id);

    void open(bool focusRow);
    void dismiss();

Q_SIGNALS:
    void chosen(const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void place();
    void focusItem(int index);
    void closeSoon();
    bool onCornerMark(const QPoint &pos) const;
    bool appEvent(QObject *watched, QEvent *event);

    QToolButton *m_slot;
    QWidget *m_window;
    QGridLayout *m_grid;
    QObject *m_appWatch = nullptr;
    QVector<QToolButton *> m_buttons;
    QTimer m_openTimer;
    QTimer m_closeTimer;
    QTimer m_longPress;
    bool m_inSlot = false;
    bool m_inRow = false;
    bool m_longPressed = false;
    int m_columns = 1;

    /** The one row open, so opening another closes it first. */
    static QPointer<ToolFlyout> s_open;
};
