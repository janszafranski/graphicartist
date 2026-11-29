#pragma once

#include "UiSpec.h"

#include <QStringList>
#include <QVector>
#include <QWidget>

class QHBoxLayout;
class QToolButton;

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

    /** Labels of every control in the row that nothing has wired. The tests
     *  read it, so "specified but inert" is a number rather than a vibe. */
    QStringList controlLabels() const;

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

    void clear();
    void rebuildLayout();
    void relayout();
    void openOverflow();

    QHBoxLayout *m_layout = nullptr;
    QToolButton *m_chevron = nullptr;
    QVector<Item> m_items;
    QStringList m_collapsed;
    QWidget *m_popup = nullptr;
    bool m_laying = false;
};
