#pragma once

#include "UiSpec.h"

#include <QStringList>
#include <QVector>
#include <QSet>
#include <QWidget>

class QHBoxLayout;
class QToolButton;
class QAction;

// The context toolbar strip, with the collapse behaviour of UI-SPEC §6.2.
//
// A plain QHBoxLayout is not enough: when the controls need more width than the
// window has, Qt distributes the shortfall and the controls overlap each other.
// The spec's answer is zones. When the row does not fit, whole zones move into
// an overflow popup behind a chevron — D first, then C, then B2 — and zones A
// and B never collapse, which is what the A + B rule in §6.2 guarantees is
// always possible.
class ContextBar : public QWidget
{
    Q_OBJECT

public:
    explicit ContextBar(QWidget *parent = nullptr);

    /** Build the row. Separators inherit the zone of the control they precede,
     *  so a collapsing zone does not leave its rule behind. */
    void setControls(const QVector<UiSpec::Control> &controls);

    /** A single full-width message, for a tool the spec has no row for. */
    void setMessage(const QString &text);

    /** Zones currently in the overflow popup, in collapse order. Tests read
     *  this; nothing in the application does. */
    QStringList collapsedZones() const { return m_collapsed; }

    /** Width the row wants with nothing collapsed. */
    int naturalWidth() const;

    /** The widget built for one spec control, by its label — and for a radio
     *  run or a multi-button control, by the member label too. Returns the
     *  innermost interactive widget (the button, the box, the field), or
     *  nullptr when this row has no such control. This is how the window gives
     *  a generated control its behaviour: wiring by label rather than by
     *  position means a reordered row cannot connect the wrong thing. */
    QWidget *control(const QString &label, const QString &member = QString()) const;

    /** Every widget built for @a label, in row order, rather than only the
     *  first.
     *
     *  A row can genuinely hold two of the same control: §8's overlays are
     *  *appended* to whatever row is showing, and the Multiple selection
     *  overlay re-declares Group, Align, Distribute and Smart Sizing — all of
     *  which §7.2's own row already has. Wiring through control() alone leaves
     *  the second copy on screen and inert, which for a `tgl` is worse than for
     *  a `btn`: the two would disagree about whether the mode is on. */
    QVector<QWidget *> allControls(const QString &label,
                                   const QString &member = QString()) const;

    /** The QAction behind a `split`'s arrow menu entry — the one part of a
     *  generated control that is not a widget and so cannot be reached by
     *  control() above. */
    QAction *action(const QString &label, const QString &member) const;

    /** Every control's spec label, in row order and de-duplicated. The tests
     *  subtract the ones they know are wired from this, so "specified but
     *  inert" is a list rather than a vibe. */
    QStringList controlLabels() const;

    /** Record that @a wired — a widget or action control() / allControls() /
     *  action() returned — has been given behaviour. The wiring calls this
     *  *after* its qobject_cast succeeded and its connection is made, not the
     *  lookup: a lookup that finds a `spin` where the wiring asked for a combo
     *  has matched the label and connected nothing (JAN-669), and claiming on
     *  the lookup counted that control live. The shape Panels::claim has. */
    void claim(const QObject *wired);

    /** Labels the wiring has claim()ed since this row was built. The wiring
     *  runs during the build, so a label missing from this set is a control
     *  nothing gave behaviour to — which is how a lookup that silently fails
     *  (a UTF-8 label asked for as Latin-1, say) or a cast to the wrong widget
     *  type becomes a test failure rather than a widget that does nothing. */
    QStringList claimedLabels() const;

protected:
    void resizeEvent(QResizeEvent *e) override;
    /** The popup hands its borrowed widgets back when it closes. */
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Item
    {
        QWidget *w = nullptr;
        QString zone;
        bool separator = false;
    };

    /** The one scan both lookups above are: @a firstOnly stops at the first
     *  match, which is what keeps control() as cheap as it was. */
    QVector<QWidget *> match(const QString &label, const QString &member, bool firstOnly) const;

    void clear();
    void rebuildLayout();
    void relayout();
    void openOverflow();

    QHBoxLayout *m_layout = nullptr;
    QToolButton *m_chevron = nullptr;
    QVector<Item> m_items;
    QStringList m_collapsed;
    QSet<QString> m_claimed;
    QWidget *m_popup = nullptr;
    bool m_laying = false;
};
