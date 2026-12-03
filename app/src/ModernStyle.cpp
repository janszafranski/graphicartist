#include "ModernStyle.h"

#include "IconLoader.h"
#include "Tokens.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QStyleFactory>
#include <QStyleOption>
#include <QTimer>
#include <QWidget>

namespace {

QColor tone(const char *token)
{
    return Tokens::colour(QLatin1String(token));
}

int tk(const char *token)
{
    return Tokens::px(QLatin1String(token));
}

/** Stroke weight for a glyph, in device-independent pixels. 1.4 rather than 1
 *  because a 1px antialiased diagonal at 11px reads as grey rather than as a
 *  line; it grows with the interface scale like everything else. */
qreal weight()
{
    return 1.4 * Tokens::scale();
}

/** The square a tick, a dot or a chevron is drawn in: centred in whatever the
 *  style was handed, which for an item-view check is not the indicator size we
 *  asked for in pixelMetric(). */
QRectF glyphBox(const QRect &rect, int side)
{
    const qreal s = qMin(qreal(side), qreal(qMin(rect.width(), rect.height())));
    return QRectF(rect.center().x() - s / 2.0 + 0.5, rect.center().y() - s / 2.0 + 0.5, s - 1, s - 1);
}

/** Fill for a control that is on: brighter under the pointer, strongest while
 *  it is being pressed. */
QColor accentFor(QStyle::State state)
{
    if (!(state & QStyle::State_Enabled))
        return tone("border");
    if (state & QStyle::State_Sunken)
        return tone("accent-press");
    if (state & QStyle::State_MouseOver)
        return tone("accent-hover");
    return tone("accent");
}

void drawFocusRing(QPainter *p, const QRectF &box, qreal radius)
{
    const int ring = qMax(1, tk("focus-ring"));
    QPen pen(tone("accent"), ring);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    const qreal out = ring / 2.0 + 1.0;
    p->drawRoundedRect(box.adjusted(-out, -out, out, out), radius + out, radius + out);
}

void drawTick(QPainter *p, const QRectF &box, const QColor &colour)
{
    QPainterPath tick;
    tick.moveTo(box.left() + box.width() * 0.24, box.top() + box.height() * 0.52);
    tick.lineTo(box.left() + box.width() * 0.43, box.top() + box.height() * 0.71);
    tick.lineTo(box.left() + box.width() * 0.77, box.top() + box.height() * 0.30);
    QPen pen(colour, weight() * 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(tick);
}

/** A chevron rather than a filled triangle: the one shape that separates a
 *  2010 combo box from a current one. */
void drawChevron(QPainter *p, const QRectF &rect, Qt::ArrowType dir, const QColor &colour)
{
    const qreal side = qMin(rect.width(), rect.height()) * 0.55;
    const QPointF c = rect.center();
    const qreal h = side / 2.0;
    // Half as deep as it is wide, which is what keeps it from reading as a V.
    const qreal d = h * 0.62;

    QPointF a, b, e;
    switch (dir) {
    case Qt::UpArrow:
        a = {c.x() - h, c.y() + d / 2}; b = {c.x(), c.y() - d / 2}; e = {c.x() + h, c.y() + d / 2};
        break;
    case Qt::LeftArrow:
        a = {c.x() + d / 2, c.y() - h}; b = {c.x() - d / 2, c.y()}; e = {c.x() + d / 2, c.y() + h};
        break;
    case Qt::RightArrow:
        a = {c.x() - d / 2, c.y() - h}; b = {c.x() + d / 2, c.y()}; e = {c.x() - d / 2, c.y() + h};
        break;
    case Qt::DownArrow:
    case Qt::NoArrow:
        a = {c.x() - h, c.y() - d / 2}; b = {c.x(), c.y() + d / 2}; e = {c.x() + h, c.y() - d / 2};
        break;
    }

    QPainterPath path;
    path.moveTo(a);
    path.lineTo(b);
    path.lineTo(e);
    QPen pen(colour, weight(), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
}

QColor glyphColour(QStyle::State state)
{
    if (!(state & QStyle::State_Enabled))
        return tone("text-faint");
    if (state & (QStyle::State_MouseOver | QStyle::State_Sunken))
        return tone("text");
    return tone("text-muted");
}

} // namespace

ModernStyle::ModernStyle()
    // Fusion, not the desktop's style. Every surface in the window is painted
    // from our own tokens, and a platform style would repaint half of them in
    // its own colours; the context-row widths in spec/context-toolbar-widths.json
    // are Fusion's metrics too, so the A+B check means something.
    : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion")))
{
    setObjectName(QStringLiteral("modern"));
}

namespace {
ModernStyle *g_installed = nullptr;
bool g_reapplyQueued = false;

/** "Follow the desktop" has to keep following it — and this is a window that
 *  is never shown, which looks like a trick and is the cheap way round a
 *  measured mistake.
 *
 *  Qt delivers QEvent::ApplicationPaletteChange to the application object and
 *  to every *top-level* widget. An event filter on the application would hear
 *  it too, and would cost a call on every event delivered to anything: that
 *  filter has already been written once here, for the rail overlay's
 *  click-away, and docs/FORMATS.md §31.2 records what it cost — §26's
 *  5,000-object pan went from 12.7ms a frame to 17.5, through the 60fps
 *  budget, watching for something that had not happened. A top-level widget
 *  is simply told, and costs nothing until the day it is.
 *
 *  Nothing is read out of the event: the tokens resolve from
 *  QGuiApplication::palette() when they are next asked, so this only has to
 *  say "ask again". The order Qt notifies things in therefore cannot matter,
 *  which is the kind of dependency a theme change is bad at keeping. */
class SchemeWatcher : public QWidget
{
public:
    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ApplicationPaletteChange
            && Tokens::theme() == Tokens::Theme::Desktop) {
            ModernStyle::reapply();
        }
        return QWidget::event(e);
    }
};
} // namespace

void ModernStyle::install()
{
    g_installed = new ModernStyle;
    QApplication::setStyle(g_installed);
    QApplication::setFont(Tokens::uiFont());
    qApp->setStyleSheet(Tokens::styleSheet());

    // Once per process, however many times install() is called — the GUI
    // suite calls it in its own init — and never shown and never deleted,
    // because it has to outlive everything that could be repainted. An unshown
    // window is not a window as far as the application is concerned:
    // quitOnLastWindowClosed counts visible ones.
    static SchemeWatcher *watcher = nullptr;
    if (!watcher)
        watcher = new SchemeWatcher;
}

void ModernStyle::reapply()
{
    if (!g_installed || g_reapplyQueued)
        return;
    g_reapplyQueued = true;
    QTimer::singleShot(0, qApp, [] {
        g_reapplyQueued = false;
        // The icons first: the cache holds pixmaps with the old tones already
        // substituted into them, which is why a theme change clears it.
        Icons::themeChanged();
        QApplication::setFont(Tokens::uiFont());
        // Re-setting the stylesheet re-polishes every widget, which is what
        // repaints the chrome. What it does not reach is a widget that paints
        // itself — the canvas, the rulers, the colour strips — so they are
        // asked directly.
        qApp->setStyleSheet(Tokens::styleSheet());
        for (QWidget *w : QApplication::allWidgets()) {
            // A QIcon already on a button is a set of *rendered* pixmaps and
            // clearing the cache does not touch it. Every glyph button carries
            // the id it was built from (Controls::glyphButton keeps it so the
            // suite can ask), so the toolbars can be re-rendered in the new
            // tones here. A menu item's or a tab's icon cannot — it has no id
            // on it — and comes back in the new tones when it is next built;
            // docs/DESIGN-TOKENS.md §3.9 says so rather than leaving it to be
            // discovered.
            const QVariant iconId = w->property("iconId");
            if (iconId.isValid()) {
                if (auto *button = qobject_cast<QAbstractButton *>(w))
                    button->setIcon(Icons::icon(iconId.toString()));
            }
            w->update();
        }
    });
}

const ModernStyle *ModernStyle::installed()
{
    return g_installed;
}

void ModernStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p,
                                const QWidget *w) const
{
    const State state = opt->state;
    const bool enabled = state & State_Enabled;

    switch (element) {
    // No PE_IndicatorRadioButton: nothing in this application is a radio
    // button — a "radio run" in a toolbar row is a set of tool buttons — and
    // an untestable branch here would be a branch that quietly rots.
    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck: {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = glyphBox(opt->rect, tk("indicator"));
        const qreal radius = qMax(1, tk("radius-sm"));
        const bool on = state & (State_On | State_NoChange);

        p->setPen(QPen(on ? accentFor(state)
                          : (enabled && (state & State_MouseOver) ? tone("accent")
                                                                  : tone("border-strong")),
                       qMax(qreal(1), Tokens::scale())));
        p->setBrush(on ? accentFor(state)
                       : (enabled ? tone("surface-field") : tone("surface-sunken")));
        p->drawRoundedRect(box, radius, radius);

        if (state & State_NoChange) {
            // Partially checked: a bar, not a half-drawn tick.
            QPen bar(tone("text-on-accent"), weight() * 1.15, Qt::SolidLine, Qt::RoundCap);
            p->setPen(bar);
            p->drawLine(QPointF(box.left() + box.width() * 0.26, box.center().y()),
                        QPointF(box.right() - box.width() * 0.26, box.center().y()));
        } else if (state & State_On) {
            drawTick(p, box, tone("text-on-accent"));
        }
        if (state & State_HasFocus)
            drawFocusRing(p, box, radius);
        p->restore();
        return;
    }

    case PE_IndicatorArrowUp:
    case PE_IndicatorArrowDown:
    case PE_IndicatorArrowLeft:
    case PE_IndicatorArrowRight:
    case PE_IndicatorSpinUp:
    case PE_IndicatorSpinPlus:
    case PE_IndicatorSpinDown:
    case PE_IndicatorSpinMinus:
    case PE_IndicatorHeaderArrow: {
        Qt::ArrowType dir = Qt::DownArrow;
        if (element == PE_IndicatorArrowUp || element == PE_IndicatorSpinUp
            || element == PE_IndicatorSpinPlus)
            dir = Qt::UpArrow;
        else if (element == PE_IndicatorArrowLeft)
            dir = Qt::LeftArrow;
        else if (element == PE_IndicatorArrowRight)
            dir = Qt::RightArrow;
        if (element == PE_IndicatorHeaderArrow) {
            const auto *header = qstyleoption_cast<const QStyleOptionHeader *>(opt);
            dir = header && header->sortIndicator == QStyleOptionHeader::SortUp ? Qt::UpArrow
                                                                               : Qt::DownArrow;
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        drawChevron(p, opt->rect, dir, glyphColour(state));
        p->restore();
        return;
    }

    case PE_IndicatorBranch: {
        // A chevron where the platform draws a box with a + in it, and no
        // dotted elbow lines at all: the tree's indentation already says what
        // they said.
        if (!(state & State_Children))
            return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        drawChevron(p, opt->rect, (state & State_Open) ? Qt::DownArrow : Qt::RightArrow,
                    glyphColour(state));
        p->restore();
        return;
    }

    case PE_IndicatorMenuCheckMark: {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        drawTick(p, glyphBox(opt->rect, tk("indicator")),
                 enabled ? tone("accent") : tone("text-faint"));
        p->restore();
        return;
    }

    case PE_FrameFocusRect: {
        // Keyboard focus has to be visible — §K checks every control can be
        // reached by keyboard, and a ring nobody can see makes that useless.
        // A rounded accent ring rather than the platform's dotted rectangle.
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        const qreal radius = qMax(1, tk("radius-sm"));
        QRectF box = QRectF(opt->rect).adjusted(0.5, 0.5, -0.5, -0.5);
        p->setPen(QPen(tone("accent"), qMax(1, tk("focus-ring")) / 2.0 + 0.5));
        p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(box, radius, radius);
        p->restore();
        return;
    }

    default:
        break;
    }

    QProxyStyle::drawPrimitive(element, opt, p, w);
}

int ModernStyle::pixelMetric(PixelMetric metric, const QStyleOption *opt, const QWidget *w) const
{
    switch (metric) {
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
        return tk("indicator");
    case PM_ScrollBarExtent:
        // The stylesheet draws a 10px bar; without this the scroll area keeps
        // Fusion's 14px of room for it.
        return tk("scrollbar");
    default:
        break;
    }
    return QProxyStyle::pixelMetric(metric, opt, w);
}

// There is no styleHint() override, and that is a finding rather than an
// omission. Etched disabled text, dithered disabled text, the pressed-label
// shift, the default-button halo and a combo box that opens as a menu are all
// the skeuomorphism this style set out to turn off — and Qt 6.12's Fusion
// already answers every one of them the way we would. Overriding them would
// have been five lines of reassurance that changed no pixel; they were
// measured and then deleted.

void ModernStyle::polish(QWidget *w)
{
    QProxyStyle::polish(w);

    // A dialog gets dialog room. The chrome's 2px gaps are what thirty
    // controls in a toolbar row need; six controls in a dialog laid out that
    // tightly is most of what "old" looks like.
    auto *dlg = qobject_cast<QDialog *>(w);
    if (!dlg || !dlg->layout())
        return;
    // Only when the dialog has not asked for margins of its own — a studio
    // that wants its preview full-bleed has said so, and this is not the
    // place to overrule it. An untouched layout reports exactly what the base
    // style handed it.
    const int fallback = QProxyStyle::pixelMetric(PM_LayoutLeftMargin, nullptr, w);
    if (dlg->layout()->contentsMargins()
        != QMargins(fallback, fallback, fallback, fallback))
        return;
    const int pad = tk("dialog-pad");
    dlg->layout()->setContentsMargins(pad, pad, pad, pad);
    dlg->layout()->setSpacing(tk("dialog-gap"));
}
