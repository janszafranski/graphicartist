#include "StudioDock.h"

#include "Controls.h"
#include "IconLoader.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "UiState.h"
#include "Version.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

QToolButton *headerButton(const QString &iconId, const QString &tip, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setObjectName(QStringLiteral("panelHeaderButton"));
    const int side = tk("btn-sm");
    b->setFixedSize(side, side);
    b->setToolTip(tip);
    b->setIcon(Icons::icon(iconId));
    b->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    return b;
}

/** The margin inside a floating panel's edge that resizes rather than does
 *  nothing. Four pixels is the splitter's hit area halved, which is as thin as
 *  a frameless edge can be and still be catchable. */
constexpr int kResizeMargin = 4;

/** The hairline JAN-270 draws round each dock group, so one section can be
 *  told from the next. Qt reserves no layout space for a stylesheet border on
 *  a plain QWidget — §11.1's floating panel is spelled the same way, a 1px
 *  layout margin with the paint in the stylesheet — so the group's own
 *  minimum, maximum and chrome heights have to carry it. */
constexpr int kGroupEdge = 1;

/** The floor for an open group: its strip, its §10.2 header, enough body to
 *  be worth showing, and its edge. */
int openGroupFloor()
{
    return tk("region-tabstrip") + tk("region-panelhdr") + 40 + 2 * kGroupEdge;
}

/** §10.2's tab strip, which has a stage between "it all fits" and "scroll it":
 *  *"When tabs do not fit, labels drop first (icon-only), then the strip gains
 *  `‹ ›` scroll chevrons."*
 *
 *  A plain QTabBar has no such stage. It elides each label to a few characters
 *  and an ellipsis and then grows its scroll arrows, which is how group 3's
 *  seven tabs rendered `Layers | Pages | A…  ‹ ›` at Jan's own 272px dock and
 *  left How-To off the end at 520px as well — the tab the DrawPlus corpus
 *  names in 22 of its 94 videos, reachable only by somebody who already knew
 *  it was there (JAN-942). Seven labels never fit at any width Jan would use;
 *  seven *icons* fit at 260, the narrowest the dock goes.
 *
 *  So the labels come off as a whole strip rather than a character at a time.
 *  The tab's text is left in place — it is the panel's name, and the dock, the
 *  drag code and the suite all read it — and only what the strip *shows* is
 *  reduced, which is why this is a paint and a size hint rather than a
 *  `setTabText("")`. */
class PanelTabBar : public QTabBar
{
public:
    explicit PanelTabBar(QWidget *parent) : QTabBar(parent) { }

    bool labelsVisible() const { return m_labels; }
    void setLabelsVisible(bool on) { m_labels = on; }

    /** What the strip would need to show every label, whatever it is showing
     *  now — the one measurement the fit decision is made against. The base
     *  class's hint always counts the text, which is what makes it askable
     *  from inside the icon-only state without flickering through it. */
    int widthWithLabels() const
    {
        int w = 0;
        for (int i = 0; i < count(); ++i)
            w += QTabBar::tabSizeHint(i).width();
        return w;
    }

protected:
    QSize tabSizeHint(int index) const override
    {
        const QSize full = QTabBar::tabSizeHint(index);
        if (m_labels)
            return full;
        // §10.2's own numbers for an icon-only tab: the icon, 6px either side,
        // and never under the 28px minimum the same line gives — which is
        // `btn`, the square every other 28px target in the chrome is cut from.
        return QSize(qMax(iconSize().width() + 2 * tk("sp-3"), tk("btn")), full.height());
    }

    void paintEvent(QPaintEvent *e) override
    {
        if (m_labels) {
            QTabBar::paintEvent(e);
            return;
        }
        // The same control the style draws for QTabBar, with the text taken
        // out of the option. Painting it ourselves is what keeps the label out
        // of a 28px tab: left to Qt, the text is elided into the space the
        // size hint above no longer leaves it, and an icon-only strip would
        // read `…  …  …`. The current tab goes last so it keeps the overlap
        // the style gives it, exactly as QTabBar's own paint does.
        QStylePainter p(this);
        QStyleOptionTab opt;
        for (int i = 0; i < count(); ++i) {
            if (i == currentIndex())
                continue;
            initStyleOption(&opt, i);
            opt.text.clear();
            p.drawControl(QStyle::CE_TabBarTab, opt);
        }
        if (currentIndex() >= 0) {
            initStyleOption(&opt, currentIndex());
            opt.text.clear();
            p.drawControl(QStyle::CE_TabBarTab, opt);
        }
    }

private:
    bool m_labels = true;
};

} // namespace

// ============================================================== PanelBanner ===

PanelBanner::PanelBanner(QWidget *parent)
    : QWidget(parent)
    , m_art(QStringLiteral(":/assets/brand/banner.png"))
    , m_collapsed(UiState::flag(QLatin1String(kCollapsedKey), false))
{
    setObjectName(QStringLiteral("studioBanner"));
    // Ignored across: the hint is not a request for width. Preferred down,
    // with heightForWidth, so the strip is as tall as the art at that width.
    QSizePolicy policy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setMinimumWidth(0);
    setCursor(Qt::PointingHandCursor);
    // Tab reaches it for Space and Return; a click does not take focus from
    // whatever the user was typing in.
    setFocusPolicy(Qt::TabFocus);
    setAccessibleName(name());
    syncHint();
    m_stripText = m_art.isNull() || qGray(m_art.toImage().pixel(0, 0)) < 140
                          ? QColor(Qt::white)
                          : QColor(0x1a, 0x1a, 0x1a);
    setVisible(!m_art.isNull());
}

QString PanelBanner::name()
{
    return QString::fromUtf8(App::kName);
}

int PanelBanner::collapsedHeight() const
{
    return fontMetrics().height() + 2 * tk("sp-1");
}

int PanelBanner::heightForWidth(int width) const
{
    if (m_art.isNull() || m_art.width() <= 0 || width <= 0)
        return 0;
    if (m_collapsed)
        return collapsedHeight();
    return qBound(1, qRound(double(width) * m_art.height() / m_art.width()), kMaxHeight);
}

QSize PanelBanner::sizeHint() const
{
    return QSize(0, heightForWidth(tk("region-dock")));
}

QSize PanelBanner::minimumSizeHint() const
{
    return QSize(0, 0);
}

void PanelBanner::setCollapsed(bool collapsed)
{
    if (collapsed == m_collapsed)
        return;
    m_collapsed = collapsed;
    UiState::setFlag(QLatin1String(kCollapsedKey), collapsed);
    syncHint();
    updateGeometry();
    update();
}

void PanelBanner::syncHint()
{
    const QString tip = m_collapsed ? tr("Click to show banner") : tr("Click to shrink banner");
    setToolTip(tip);
    setAccessibleDescription(tip);
}

void PanelBanner::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    m_scaled = QPixmap();
    const QSize size = e->size();
    if (m_art.isNull() || size.isEmpty())
        return;
    const qreal dpr = devicePixelRatioF();
    m_scaled = m_art.scaled(size * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_scaled.setDevicePixelRatio(dpr);
}

void PanelBanner::paintEvent(QPaintEvent *)
{
    if (m_art.isNull())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRect r = rect();

    if (m_collapsed) {
        // The art's top row is all background: the lettering starts below it.
        p.drawPixmap(r, m_art, QRect(0, 0, m_art.width(), 1));
        p.setPen(stripTextColor());
        const int pad = tk("sp-3");
        p.drawText(r.adjusted(pad, 0, -pad, 0), Qt::AlignLeft | Qt::AlignVCenter,
                   fontMetrics().elidedText(name(), Qt::ElideRight, r.width() - 2 * pad));
    } else if (!m_scaled.isNull()) {
        const QSizeF shown = m_scaled.deviceIndependentSize();
        const int left = qRound((r.width() - shown.width()) / 2.0);
        const int right = left + qRound(shown.width());
        // The gaps either side carry the art's own edge columns out to the edge.
        if (left > 0)
            p.drawPixmap(QRect(0, 0, left, r.height()), m_art, QRect(0, 0, 1, m_art.height()));
        if (right < r.width())
            p.drawPixmap(QRect(right, 0, r.width() - right, r.height()), m_art,
                         QRect(m_art.width() - 1, 0, 1, m_art.height()));
        p.drawPixmap(QPointF(left, (r.height() - shown.height()) / 2.0), m_scaled);
    }

    if (hasFocus()) {
        p.setPen(QPen(stripTextColor(), 1, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(0, 0, -1, -1));
    }
}

void PanelBanner::mousePressEvent(QMouseEvent *e)
{
    // Taken, so the release comes back here and not to the dock beneath.
    if (e->button() == Qt::LeftButton) {
        e->accept();
        return;
    }
    QWidget::mousePressEvent(e);
}

void PanelBanner::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) {
        setCollapsed(!m_collapsed);
        e->accept();
        return;
    }
    QWidget::mouseReleaseEvent(e);
}

void PanelBanner::keyPressEvent(QKeyEvent *e)
{
    switch (e->key()) {
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        setCollapsed(!m_collapsed);
        e->accept();
        return;
    default:
        QWidget::keyPressEvent(e);
    }
}

// ============================================================ FloatingPanel ===

FloatingPanel::FloatingPanel(const QString &name, QWidget *body, QWidget *parent)
    : QWidget(parent) // a child of the canvas area, not a toplevel — see the header
    , m_name(name)
    , m_body(body)
{
    setObjectName(QStringLiteral("floatingPanel"));
    setMinimumSize(180, 140); // §11.1
    setMouseTracking(true);
    // A frameless *window* got its background from being a window. A child
    // widget has to ask for the stylesheet's, and a float with no background
    // of its own is a panel you can read the drawing through.
    setAttribute(Qt::WA_StyledBackground, true);

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1); // the elev-2 hairline is drawn by the QSS
    v->setSpacing(0);

    m_titleBar = new QWidget(this);
    m_titleBar->setObjectName(QStringLiteral("floatTitle"));
    m_titleBar->setFixedHeight(tk("region-panelhdr"));
    auto *h = new QHBoxLayout(m_titleBar);
    h->setContentsMargins(tk("sp-3"), 0, tk("sp-1"), 0);
    h->setSpacing(tk("sp-1"));
    m_title = new QLabel(name, m_titleBar);
    QLabel *title = m_title;
    title->setObjectName(QStringLiteral("panelTitle"));
    // A label's own minimum is its text, which would stop a narrow float —
    // the floating tool column is 54px wide — from closing at all. The Dock
    // and Close buttons are the part of the bar that must always fit.
    title->setMinimumWidth(0);
    h->addWidget(title);
    h->addStretch();

    QToolButton *dock = headerButton(QStringLiteral("act-dock"), tr("Dock"), m_titleBar);
    connect(dock, &QToolButton::clicked, this, [this] {
        if (onDock)
            onDock();
    });
    h->addWidget(dock);
    QToolButton *close = headerButton(QStringLiteral("act-close"), tr("Close"), m_titleBar);
    connect(close, &QToolButton::clicked, this, [this] {
        if (onClose)
            onClose();
    });
    h->addWidget(close);
    v->addWidget(m_titleBar);

    body->setParent(this);
    body->show();
    v->addWidget(body, 1);

    // The buttons are children of the title bar and get their own clicks; what
    // is left over is a drag of the window, which the filter below picks up.
    m_titleBar->installEventFilter(this);
}

bool FloatingPanel::eventFilter(QObject *watched, QEvent *e)
{
    if (watched != m_titleBar)
        return QWidget::eventFilter(watched, e);
    auto *me = static_cast<QMouseEvent *>(e);
    switch (e->type()) {
    case QEvent::MouseButtonPress:
        if (me->button() == Qt::LeftButton) {
            raise(); // the one you touch comes to the front of the others
            m_moving = true;
            m_grab = me->globalPosition().toPoint();
            m_startGeom = geometry();
            return true;
        }
        break;
    case QEvent::MouseMove:
        if (m_moving) {
            const QPoint at = me->globalPosition().toPoint();
            // Parent coordinates, so this is Qt's arithmetic and not a request
            // to a compositor that will refuse it.
            setFloatGeometry(QRect(m_startGeom.topLeft() + (at - m_grab),
                                   m_startGeom.size()));
            // §11.2: moving a floating panel is also a dock drag, so the dock
            // gets to draw a drop indicator while it happens. The pointer goes
            // on past the host's edge after the panel has stopped at it, which
            // is how a float clamped to the canvas still reaches a tab strip.
            if (onDragMove)
                onDragMove(at, me->modifiers());
            return true;
        }
        break;
    case QEvent::MouseButtonRelease:
        if (m_moving) {
            m_moving = false;
            if (onDragEnd)
                onDragEnd(me->globalPosition().toPoint(), me->modifiers());
            return true;
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, e);
}

void FloatingPanel::setTitleText(const QString &text)
{
    m_title->setText(text);
}

QRect FloatingPanel::clampedToHost(const QRect &want) const
{
    QWidget *host = parentWidget();
    if (!host)
        return want;
    QRect r = want;
    // Moved, never resized: the size is the person's and the position is the
    // only thing in dispute. Top and left are hard stops, so a float can never
    // be pushed off the top of the canvas; the other two leave the title bar
    // on screen, which is the part that has to be grabbable to undo this. A
    // float wider or taller than the host sits flush and overflows, which is
    // visible and recoverable — unlike one parked outside.
    r.moveLeft(qBound(0, r.x(), qMax(0, host->width() - r.width())));
    r.moveTop(qBound(0, r.y(), qMax(0, host->height() - m_titleBar->minimumHeight())));
    return r;
}

void FloatingPanel::setFloatGeometry(const QRect &want)
{
    m_wanted = want;
    setGeometry(clampedToHost(want));
}

void FloatingPanel::reclamp()
{
    if (m_wanted.isNull())
        m_wanted = geometry();
    setGeometry(clampedToHost(m_wanted));
}

Qt::Edges FloatingPanel::edgeAt(const QPoint &p) const
{
    Qt::Edges edges;
    if (p.x() <= kResizeMargin)
        edges |= Qt::LeftEdge;
    if (p.x() >= width() - kResizeMargin)
        edges |= Qt::RightEdge;
    if (p.y() <= kResizeMargin)
        edges |= Qt::TopEdge;
    if (p.y() >= height() - kResizeMargin)
        edges |= Qt::BottomEdge;
    return edges;
}

void FloatingPanel::applyCursor(Qt::Edges edges)
{
    const bool horizontal = edges & (Qt::LeftEdge | Qt::RightEdge);
    const bool vertical = edges & (Qt::TopEdge | Qt::BottomEdge);
    if (horizontal && vertical) {
        // Top-left and bottom-right lie along the same diagonal.
        const bool down = (edges & (Qt::LeftEdge | Qt::TopEdge)) == (Qt::LeftEdge | Qt::TopEdge)
                || (edges & (Qt::RightEdge | Qt::BottomEdge)) == (Qt::RightEdge | Qt::BottomEdge);
        setCursor(down ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    } else if (horizontal) {
        setCursor(Qt::SizeHorCursor);
    } else if (vertical) {
        setCursor(Qt::SizeVerCursor);
    } else {
        unsetCursor();
    }
}

void FloatingPanel::mousePressEvent(QMouseEvent *e)
{
    raise();
    m_resizing = e->button() == Qt::LeftButton ? edgeAt(e->position().toPoint()) : Qt::Edges();
    if (!m_resizing) {
        QWidget::mousePressEvent(e);
        return;
    }
    m_grab = e->globalPosition().toPoint();
    m_startGeom = geometry();
}

void FloatingPanel::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_resizing) {
        applyCursor(edgeAt(e->position().toPoint()));
        QWidget::mouseMoveEvent(e);
        return;
    }
    const QPoint delta = e->globalPosition().toPoint() - m_grab;
    QRect r = m_startGeom;
    if (m_resizing & Qt::LeftEdge)
        r.setLeft(qMin(r.left() + delta.x(), r.right() - minimumWidth()));
    if (m_resizing & Qt::RightEdge)
        r.setRight(qMax(r.right() + delta.x(), r.left() + minimumWidth()));
    if (m_resizing & Qt::TopEdge)
        r.setTop(qMin(r.top() + delta.y(), r.bottom() - minimumHeight()));
    if (m_resizing & Qt::BottomEdge)
        r.setBottom(qMax(r.bottom() + delta.y(), r.top() + minimumHeight()));
    // The edge being dragged stops at the host's own, so a float cannot be
    // stretched to a side you can no longer reach. Clamping the dragged edge
    // and not the whole rect is what keeps the opposite edge still.
    if (QWidget *host = parentWidget()) {
        if (m_resizing & Qt::LeftEdge)
            r.setLeft(qMin(qMax(0, r.left()), m_startGeom.right() - minimumWidth()));
        if (m_resizing & Qt::TopEdge)
            r.setTop(qMin(qMax(0, r.top()), m_startGeom.bottom() - minimumHeight()));
        if (m_resizing & Qt::RightEdge)
            r.setRight(qMax(qMin(host->width() - 1, r.right()), r.left() + minimumWidth()));
        if (m_resizing & Qt::BottomEdge)
            r.setBottom(qMax(qMin(host->height() - 1, r.bottom()), r.top() + minimumHeight()));
    }
    m_wanted = r;
    setGeometry(r);
}

void FloatingPanel::cancelDrag()
{
    if (!m_moving)
        return;
    m_moving = false;
    setFloatGeometry(m_startGeom);
}

void FloatingPanel::mouseReleaseEvent(QMouseEvent *e)
{
    m_resizing = Qt::Edges();
    QWidget::mouseReleaseEvent(e);
}

void FloatingPanel::leaveEvent(QEvent *e)
{
    unsetCursor();
    QWidget::leaveEvent(e);
}

// =============================================================== StudioDock ===

struct StudioDock::Group
{
    QWidget *wrap = nullptr;
    QWidget *header = nullptr;
    QLabel *title = nullptr;
    PanelTabBar *tabs = nullptr;
    QStackedWidget *stack = nullptr;
    QStringList spec;  // the panels §10.1 puts in this group
    QStringList names; // the panels in it now — Move to Group ▸ changes this
    QStringList order; // the ones docked right now, in tab order
    bool collapsed = false;
    int openHeight = 0;
};

StudioDock::StudioDock(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("studioDock"));
    // §11.4: the dock is resizable between 220 and 480, which is why this is a
    // range rather than the fixed 272 the region table gives as its default.
    setMinimumWidth(tk("region-dock-min"));
    setMaximumWidth(tk("region-dock-max"));
    m_openWidth = tk("region-dock");

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // §11: the groups are separated by splitters, so the heights in §10.1 are
    // defaults and not a cage. They have to be — the Colour panel's own
    // contents are taller than its 196px default, and a panel you cannot make
    // taller is a panel with a colour wheel sliced in half.
    // The app's banner, across the top of the column (JAN-1005).
    m_banner = new PanelBanner(this);
    layout->addWidget(m_banner);

    m_splitter = new QSplitter(Qt::Vertical, this);
    m_splitter->setObjectName(QStringLiteral("dockSplitter"));
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(tk("hairline") + 4);
    layout->addWidget(m_splitter);

    const QVector<UiSpec::DockGroup> &groups = UiSpec::dockGroups();
    for (int i = 0; i < groups.size(); ++i) {
        QWidget *g = buildGroup(i, m_splitter);
        bool fixed = false;
        const int px = groups.at(i).defaultHeight.toInt(&fixed);
        m_defaultHeights.push_back(fixed && px > 0 ? px : 0);
        g->setMinimumHeight(openGroupFloor());
        m_splitter->addWidget(g);
        // Group 3 has no stated height and takes what is left (§10.1).
        m_splitter->setStretchFactor(i, m_defaultHeights.last() > 0 ? 0 : 1);
    }
}

void StudioDock::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    // Apply the spec's default heights once, when there is a height to divide.
    if (m_sized || !m_splitter || height() <= 0)
        return;
    m_sized = true;
    QList<int> sizes;
    int used = 0;
    for (int i = 0; i < m_defaultHeights.size(); ++i) {
        sizes << m_defaultHeights.at(i);
        used += m_defaultHeights.at(i);
    }
    for (int i = 0; i < sizes.size(); ++i) {
        if (sizes.at(i) == 0)
            sizes[i] = qMax(120, height() - used);
    }
    m_splitter->setSizes(sizes);
}

void StudioDock::giveGroup(int target, int want)
{
    if (!m_splitter || target < 0 || target >= m_groups.size())
        return;
    QList<int> sizes = m_splitter->sizes();
    if (sizes.size() != m_groups.size())
        return;
    int extra = want - sizes.at(target);
    if (extra <= 0)
        return;

    // Take it from the roomiest other group, never below its own minimum.
    for (int guard = 0; extra > 0 && guard < m_groups.size(); ++guard) {
        int donor = -1;
        for (int i = 0; i < sizes.size(); ++i) {
            if (i == target)
                continue;
            if (donor < 0 || sizes.at(i) > sizes.at(donor))
                donor = i;
        }
        if (donor < 0)
            break;
        const int floorHeight = m_groups.at(donor)->collapsed
                ? collapsedGroupHeight()
                : m_splitter->widget(donor)->minimumHeight();
        const int spare = sizes.at(donor) - floorHeight;
        if (spare <= 0)
            break;
        const int take = qMin(spare, extra);
        sizes[donor] -= take;
        sizes[target] += take;
        extra -= take;
    }
    m_splitter->setSizes(sizes);
}

void StudioDock::handBackHeight(int shrunk)
{
    if (!m_splitter || shrunk < 0 || shrunk >= m_groups.size())
        return;
    QList<int> sizes = m_splitter->sizes();
    if (sizes.size() != m_groups.size())
        return;
    const int freed = sizes.at(shrunk) - collapsedGroupHeight();
    if (freed <= 0)
        return;

    // A QSplitter keeps the sizes it was last given. Capping the widget makes
    // it 24px tall without moving the handle under it, so the section stands
    // at the top of a slot it no longer fills and the rest is bare dock —
    // which is what shrinking a section looked like until the chevron was
    // findable enough for anyone to do it twice (JAN-270).
    sizes[shrunk] = collapsedGroupHeight();
    int room = 0;
    int last = -1;
    for (int i = 0; i < sizes.size(); ++i) {
        if (i == shrunk || m_groups.at(i)->collapsed)
            continue;
        room += sizes.at(i);
        last = i;
    }
    if (last < 0 || room <= 0)
        return; // every other section is shrunk too: there is nowhere to put it

    // Shared out in proportion, so a section that was twice as tall stays
    // twice as tall. The remainder goes to the last one rather than being
    // rounded away.
    int handed = 0;
    for (int i = 0; i < sizes.size(); ++i) {
        if (i == last || i == shrunk || m_groups.at(i)->collapsed)
            continue;
        const int share = static_cast<int>(qint64(freed) * sizes.at(i) / room);
        sizes[i] += share;
        handed += share;
    }
    sizes[last] += freed - handed;
    m_splitter->setSizes(sizes);
}

void StudioDock::growGroupFor(const QString &panel)
{
    const int target = groupOf(panel);
    if (target < 0 || m_groups.at(target)->collapsed)
        return;
    // Raising a panel should show it. Ask for what the panel's *contents*
    // want — the scroll area's own hint is a small default and says nothing
    // about what is inside it — capped so one panel cannot swallow the dock.
    int content = 0;
    if (QWidget *host = m_groups.at(target)->stack->currentWidget()) {
        if (auto *area = host->findChild<QScrollArea *>()) {
            if (QWidget *inner = area->widget())
                content = inner->sizeHint().height();
        }
    }
    const int chrome = tk("region-tabstrip") + tk("region-panelhdr") + 4 + 2 * kGroupEdge;
    giveGroup(target, qMin(chrome + content, qRound(height() * 0.55)));
}

QWidget *StudioDock::buildGroup(int index, QWidget *parent)
{
    const UiSpec::DockGroup &spec = UiSpec::dockGroups().at(index);

    auto *g = new Group;
    g->spec = spec.tabs;
    g->names = spec.tabs;
    g->order = spec.tabs;
    m_groups.push_back(g);

    auto *wrap = new QWidget(parent);
    wrap->setObjectName(QStringLiteral("dockGroup"));
    g->wrap = wrap;
    auto *l = new QVBoxLayout(wrap);
    // The margin is JAN-270's edge; the stylesheet paints it. Without it the
    // strip and the stack cover the hairline they are supposed to sit inside.
    l->setContentsMargins(kGroupEdge, kGroupEdge, kGroupEdge, kGroupEdge);
    l->setSpacing(0);

    // The tab strip row. It used to end in the group's shrink/expand chevron
    // (JAN-270); that went on JAN-983, with PAGEdesigner's, after Jan asked
    // for the '∧' to go and the section to be resized instead — which the
    // splitter handle between two groups already does. The strip is still
    // the one piece of a collapsed group on screen, so a group a saved layout
    // brings back shrunk is opened again by clicking its tab.
    auto *strip = new QWidget(wrap);
    strip->setObjectName(QStringLiteral("dockStrip"));
    strip->setFixedHeight(tk("region-tabstrip"));
    auto *sl = new QHBoxLayout(strip);
    sl->setContentsMargins(0, 0, tk("sp-1"), 0);
    sl->setSpacing(0);

    g->tabs = new PanelTabBar(strip);
    g->tabs->setObjectName(QStringLiteral("panelTabs"));
    g->tabs->setExpanding(false);
    g->tabs->setDrawBase(false);
    g->tabs->setFixedHeight(tk("region-tabstrip"));
    g->tabs->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    // The strip takes all the room the row has, rather than only as
    // much as its tabs want, so that `tabs->width()` *is* the space a tab has
    // to fit in — which is what fitStrip() decides against. With
    // `setExpanding(false)` the tabs themselves stay their own width and the
    // remainder is strip background, which is the tone it already was.
    g->tabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    sl->addWidget(g->tabs, 1);
    l->addWidget(strip);

    // §10.2: the panel header names the visible panel and carries its actions.
    auto *header = new QWidget(wrap);
    header->setObjectName(QStringLiteral("panelHeader"));
    header->setFixedHeight(tk("region-panelhdr"));
    g->header = header;
    auto *hl = new QHBoxLayout(header);
    hl->setContentsMargins(tk("sp-3"), 0, tk("sp-1"), 0);
    hl->setSpacing(tk("sp-1"));
    g->title = new QLabel(spec.tabs.value(0), header);
    g->title->setObjectName(QStringLiteral("panelTitle"));
    hl->addWidget(g->title);
    hl->addStretch();

    QToolButton *menuButton =
            headerButton(QStringLiteral("act-menu"), tr("Panel menu"), header);
    auto *menu = new QMenu(menuButton);
    Controls::showHintsOnHover(menu);
    menuButton->setMenu(menu);
    menuButton->setPopupMode(QToolButton::InstantPopup);
    connect(menu, &QMenu::aboutToShow, menu, [this, g, menu, index] {
        // Rebuilt each time it opens: it acts on whichever panel is up.
        menu->clear();
        const QString panel = currentPanel(index);
        if (panel.isEmpty())
            return;
        // Composed rather than authored, because the panel's name is *in* the
        // label: "Float Colour" and "Float Layers" are one command over two
        // panels, and a row per panel in data/control-hints.json would be a
        // second copy of the dock's panel list.
        menu->addAction(tr("Float %1").arg(panel), this, [this, panel] { floatPanel(panel); })
                ->setToolTip(tr("Take %1 out of the dock into a window of its own").arg(panel));
        menu->addAction(g->collapsed ? tr("Expand Group") : tr("Collapse Group"), this,
                        [this, g, index] { setGroupCollapsed(index, !g->collapsed); })
                ->setToolTip(g->collapsed
                                     ? tr("Open this group back up to the height it had")
                                     : tr("Roll this group down to its tab strip, keeping the "
                                          "panels in it"));
        menu->addAction(tr("Close %1").arg(panel), this, [this, panel] { closePanel(panel); })
                ->setToolTip(tr("Put %1 away — View ▸ Studio brings it back").arg(panel));
    });
    hl->addWidget(menuButton);

    QToolButton *floatIt = headerButton(QStringLiteral("act-float"), tr("Float"), header);
    connect(floatIt, &QToolButton::clicked, this,
            [this, index] { floatPanel(currentPanel(index)); });
    hl->addWidget(floatIt);

    QToolButton *close = headerButton(QStringLiteral("act-close"), tr("Close"), header);
    connect(close, &QToolButton::clicked, this,
            [this, index] { closePanel(currentPanel(index)); });
    hl->addWidget(close);
    l->addWidget(header);

    g->stack = new QStackedWidget(wrap);
    g->stack->setObjectName(QStringLiteral("panelStack"));
    for (const QString &name : spec.tabs) {
        auto *lazy = new QWidget(g->stack);
        lazy->setProperty("panelName", name);
        auto *ll = new QVBoxLayout(lazy);
        ll->setContentsMargins(0, 0, 0, 0);
        g->stack->addWidget(lazy);
        m_hosts.insert(name, lazy);
        m_state.insert(name, State::Tabbed);
    }
    l->addWidget(g->stack, 1);

    connect(g->tabs, &QTabBar::currentChanged, g->tabs, [this, g](int at) {
        const QString name = g->order.value(at);
        if (name.isEmpty())
            return;
        g->title->setText(name);
        QWidget *host = m_hosts.value(name);
        if (host && host->parentWidget() == g->stack)
            g->stack->setCurrentWidget(host);
        realise(name, host);
    });
    // §11.2: a press on a tab that travels far enough is a dock drag, and the
    // strip never sees the rest of it.
    g->tabs->installEventFilter(this);

    // §10.2: right-click a tab.
    g->tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(g->tabs, &QTabBar::customContextMenuRequested, g->tabs,
            [this, g, index](const QPoint &at) {
                const QString panel = g->order.value(g->tabs->tabAt(at));
                if (panel.isEmpty())
                    return;
                auto *menu = new QMenu(g->tabs);
                Controls::showHintsOnHover(menu);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                // The tab names the panel, so these say which panel they are
                // about rather than repeating the one-word label: "Float" on
                // its own is the least useful hint there is, and the item was
                // reached by right-clicking a particular tab.
                menu->addAction(tr("Float"), this, [this, panel] { floatPanel(panel); })
                        ->setToolTip(
                                tr("Take %1 out of the dock into a window of its own").arg(panel));
                menu->addAction(tr("Close"), this, [this, panel] { closePanel(panel); })
                        ->setToolTip(tr("Put %1 away — View ▸ Studio brings it back").arg(panel));
                QMenu *to = menu->addMenu(tr("Move to Group"));
                // addMenu() builds a QMenu too, and the flag is per-menu: a
                // submenu left without it shows nothing on hover however good
                // its items' hints are.
                Controls::showHintsOnHover(to);
                // The handle's hint goes on menuAction(), not on the QMenu:
                // QMenu::setToolTip is the popup widget's own tooltip, and the
                // thing being hovered is the item in the parent menu.
                to->menuAction()->setToolTip(
                        tr("Dock %1 beside a different set of panels").arg(panel));
                for (int other = 0; other < m_groups.size(); ++other) {
                    const QString into = m_groups.at(other)->spec.value(0);
                    QAction *a = to->addAction(
                            QStringLiteral("%1 — %2").arg(other + 1).arg(into), this,
                            [this, panel, other] { movePanelToGroup(panel, other); });
                    a->setEnabled(other != index);
                    a->setToolTip(tr("Move %1 into the group %2 is in").arg(panel, into));
                }
                menu->addAction(tr("Reset Group"), this, [this, index] { resetGroup(index); })
                        ->setToolTip(tr("Put this group's panels back to the set and the order "
                                        "the application starts with"));
                menu->popup(g->tabs->mapToGlobal(at));
            });

    refreshTabs(index);
    // State the rung explicitly rather than leaving the property unset, so the
    // sheet's `[shrunk="false"]` and `[shrunk="true"]` both have something to
    // match and a group restored into the collapsed state is not styled as an
    // open one until it is next toggled.
    applyGroupRung(g);
    return wrap;
}

void StudioDock::refreshTabs(int group, const QString &raise)
{
    Group *g = m_groups.at(group);
    const QString keep = raise.isEmpty() ? currentPanel(group) : raise;

    QSignalBlocker quiet(g->tabs);
    while (g->tabs->count() > 0)
        g->tabs->removeTab(0);
    for (const QString &name : g->order) {
        const int at = g->tabs->addTab(name);
        const QString iconId = QStringLiteral("panel-%1").arg(name.toLower());
        if (Icons::exists(iconId))
            g->tabs->setTabIcon(at, Icons::icon(iconId));
        // While the labels are off, the hint is the only thing left that says
        // which icon is which — the same reason §11.3's rail buttons carry
        // their panel's name. With the labels on it would be a tooltip
        // repeating the word under the pointer, so it is not set then.
        if (!g->tabs->labelsVisible())
            g->tabs->setTabToolTip(at, name);
    }

    // A group whose every panel is floating or closed has nothing to show, and
    // an empty tab strip taking a third of the dock is worse than no group.
    g->wrap->setVisible(!g->order.isEmpty());
    if (g->order.isEmpty()) {
        g->title->clear();
        return;
    }

    const int at = qMax(0, g->order.indexOf(keep));
    quiet.unblock();
    if (g->tabs->currentIndex() == at) {
        // currentChanged will not fire for an index that did not change, and
        // the page behind it may have been taken away and brought back.
        g->title->setText(g->order.at(at));
        QWidget *host = m_hosts.value(g->order.at(at));
        if (host && host->parentWidget() == g->stack)
            g->stack->setCurrentWidget(host);
        realise(g->order.at(at), host);
    } else {
        g->tabs->setCurrentIndex(at);
    }

    // The set of tabs is what the fit is about, so a strip that has just
    // gained or lost one is asked again. The guard is for the one call back
    // the other way: fitStrip() changes the state and rebuilds the strip
    // through here, and that rebuild must not re-decide what put it there.
    if (!m_fitting) {
        m_fitting = true;
        fitStrip(group);
        m_fitting = false;
    }
}

void StudioDock::fitStrip(int group)
{
    Group *g = m_groups.at(group);
    // A rail has no strip to fit, and a hidden widget keeps the width it had
    // before it was hidden — which is not the width it will come back at.
    if (m_collapsed || g->tabs->count() == 0 || g->tabs->width() <= 0)
        return;
    const bool fits = g->tabs->widthWithLabels() <= g->tabs->width();
    if (fits == g->tabs->labelsVisible())
        return;
    g->tabs->setLabelsVisible(fits);
    // The size hints and the hints-on-hover both change with the state, and
    // rebuilding the strip is how both are applied — the same path a panel
    // joining or leaving the group already takes.
    refreshTabs(group);
}

QWidget *StudioDock::panelBody(const QString &name, QWidget *parent)
{
    const UiSpec::Panel *spec = UiSpec::panel(name);

    auto *area = new QScrollArea(parent);
    area->setObjectName(QStringLiteral("panelBody"));
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *body = new QWidget(area);
    auto *l = new QVBoxLayout(body);
    l->setContentsMargins(tk("sp-3"), tk("sp-3"), tk("sp-3"), tk("sp-3"));
    l->setSpacing(tk("sp-panel-row"));

    if (!spec) {
        // Every §10.1 tab has a §10.3 table; the spec build enforces it, so this
        // only fires if the app is running against a spec it was not built with.
        l->addWidget(new QLabel(QStringLiteral("%1 — not in the spec").arg(name), body));
    } else {
        for (const UiSpec::Control &c : spec->controls)
            l->addWidget(Controls::makePanel(c, body, name));
    }
    l->addStretch();

    area->setWidget(body);
    return area;
}

void StudioDock::realise(const QString &name, QWidget *host)
{
    if (!host || host->layout()->count() > 0)
        return;
    host->layout()->addWidget(panelBody(name, host));
    if (onPanelBuilt)
        onPanelBuilt(name, host);
}

void StudioDock::announceBuiltPanels()
{
    if (!onPanelBuilt)
        return;
    for (Group *g : m_groups) {
        for (const QString &name : g->names) {
            QWidget *host = m_hosts.value(name);
            if (host && host->layout()->count() > 0)
                onPanelBuilt(name, host);
        }
    }
}

QWidget *StudioDock::hostOf(const QString &name)
{
    QWidget *host = m_hosts.value(name);
    if (!host)
        return nullptr;
    realise(name, host);
    return host;
}

bool StudioDock::showPanel(const QString &name)
{
    const int group = groupOf(name);
    if (group < 0)
        return false;

    switch (panelState(name)) {
    case State::Floating:
        if (FloatingPanel *w = m_floats.value(name)) {
            w->show();
            w->raise();
        }
        return true;
    case State::Closed:
        dockPanel(name);
        return true;
    case State::Tabbed:
        break;
    }

    if (m_collapsed) {
        // The dock is a rail; a panel asked for by name gets the overlay rather
        // than the dock's 272px back, which is what a rail is for (§11.3).
        openOverlay(name);
        return true;
    }
    if (m_groups.at(group)->collapsed)
        setGroupCollapsed(group, false);
    refreshTabs(group, name);
    growGroupFor(name);
    return true;
}

void StudioDock::raiseTab(const QString &name)
{
    const int group = groupOf(name);
    if (group < 0 || panelState(name) != State::Tabbed || currentPanel(group) == name)
        return;
    refreshTabs(group, name);
}

QWidget *StudioDock::panelWidget(const QString &name)
{
    return hostOf(name);
}

QWidget *StudioDock::control(const QString &panel, const QString &label, const QString &member)
{
    QWidget *host = panelWidget(panel);
    if (!host)
        return nullptr;
    // findChildren walks parents before their own children, so the *last*
    // match is the innermost one — the field inside the labelled row rather
    // than the row. That is the thing a caller wants to connect to.
    QWidget *found = nullptr;
    for (QWidget *kid : host->findChildren<QWidget *>()) {
        if (kid->property("specLabel").toString().compare(label, Qt::CaseInsensitive) != 0)
            continue;
        const QString m = kid->property("specMember").toString();
        if (member.isEmpty() ? m.isEmpty() : m.startsWith(member, Qt::CaseInsensitive))
            found = kid;
    }
    return found;
}

QStringList StudioDock::panelNames() const
{
    QStringList out;
    for (const Group *g : m_groups)
        out << g->names;
    return out;
}

// ----------------------------------------------------------------- §11.1 ---

StudioDock::State StudioDock::panelState(const QString &name) const
{
    return m_state.value(name, State::Closed);
}

int StudioDock::groupOf(const QString &name) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i)->names.contains(name))
            return i;
    }
    return -1;
}

int StudioDock::homeGroup(const QString &name) const
{
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i)->spec.contains(name))
            return i;
    }
    return -1;
}

void StudioDock::movePanelToGroup(const QString &name, int group)
{
    const int from = groupOf(name);
    if (from < 0 || group < 0 || group >= m_groups.size() || from == group)
        return;
    const bool wasDocked = panelState(name) == State::Tabbed;
    if (m_overlayPanel == name)
        closeOverlay();

    Group *old = m_groups.at(from);
    old->names.removeAll(name);
    old->order.removeAll(name);
    Group *into = m_groups.at(group);
    into->names.append(name);
    if (wasDocked)
        into->order.append(name);

    if (QWidget *host = m_hosts.value(name)) {
        if (wasDocked)
            into->stack->addWidget(host);
    }
    refreshTabs(from);
    refreshTabs(group, wasDocked ? name : QString());
    if (m_collapsed)
        buildRail();
    Q_EMIT panelsChanged();
}

void StudioDock::resetGroup(int group)
{
    if (group < 0 || group >= m_groups.size())
        return;
    // Both directions: what belongs here comes back, and what does not goes
    // home. A reset that only did the first would leave a borrowed tab behind.
    const QStringList mine = m_groups.at(group)->spec;
    const QStringList strangers = m_groups.at(group)->names;
    for (const QString &name : strangers) {
        if (!mine.contains(name))
            movePanelToGroup(name, homeGroup(name));
    }
    for (const QString &name : mine) {
        if (groupOf(name) != group)
            movePanelToGroup(name, group);
        dockPanel(name);
    }
    // And in the spec's order, which a move appended to the end of.
    Group *g = m_groups.at(group);
    g->names = mine;
    QStringList order;
    for (const QString &name : mine) {
        if (panelState(name) == State::Tabbed)
            order << name;
    }
    g->order = order;
    refreshTabs(group, mine.value(0));
    Q_EMIT panelsChanged();
}

QWidget *StudioDock::groupWidget(int group) const
{
    return group >= 0 && group < m_groups.size() ? m_groups.at(group)->wrap : nullptr;
}

QTabBar *StudioDock::groupTabBar(int group) const
{
    return group >= 0 && group < m_groups.size() ? m_groups.at(group)->tabs : nullptr;
}

bool StudioDock::groupTabLabelsVisible(int group) const
{
    return group >= 0 && group < m_groups.size() && m_groups.at(group)->tabs->labelsVisible();
}

QStringList StudioDock::groupTabs(int group) const
{
    return group >= 0 && group < m_groups.size() ? m_groups.at(group)->order : QStringList();
}

QString StudioDock::currentPanel(int group) const
{
    if (group < 0 || group >= m_groups.size())
        return QString();
    const Group *g = m_groups.at(group);
    return g->order.value(g->tabs->currentIndex());
}

FloatingPanel *StudioDock::floatingWindow(const QString &name) const
{
    return m_floats.value(name);
}

void StudioDock::setFloatHost(QWidget *host)
{
    if (m_floatHost == host)
        return;
    if (m_floatHost)
        m_floatHost->removeEventFilter(this);
    m_floatHost = host;
    if (!m_floatHost)
        return;
    m_floatHost->installEventFilter(this);
    // Normally there is nothing to move: the window sets the host before any
    // panel has been torn off. If it ever does this later, the floats go with.
    for (FloatingPanel *w : std::as_const(m_floats)) {
        w->setParent(m_floatHost);
        w->show();
        w->raise();
        w->reclamp();
    }
}

QWidget *StudioDock::floatHost() const
{
    // With no host set — a dock built on its own, as a test does — the window
    // it is in is still a better parent than the desktop.
    return m_floatHost ? m_floatHost : window();
}

void StudioDock::floatPanel(const QString &name)
{
    const int group = groupOf(name);
    if (group < 0 || panelState(name) == State::Floating)
        return;
    if (m_overlayPanel == name)
        closeOverlay();

    QWidget *host = hostOf(name);
    if (!host)
        return;

    Group *g = m_groups.at(group);
    g->order.removeAll(name);
    m_state.insert(name, State::Floating);

    QWidget *layer = floatHost();
    auto *window = new FloatingPanel(name, host, layer);
    window->onDock = [this, name] { dockPanel(name); };
    window->onClose = [this, name] { closePanel(name); };
    // §11.2: dragged by its title bar, a floating panel is looking for a strip
    // to go back into. The dock draws the indicator and does the docking.
    window->onDragMove = [this, name](QPoint at, Qt::KeyboardModifiers mods) {
        m_drag.active = true;
        m_drag.fromFloat = true;
        m_drag.panel = name;
        updateGlobalFilter();
        showDrop(dropAt(at, mods));
    };
    window->onDragEnd = [this](QPoint at, Qt::KeyboardModifiers mods) {
        if (m_drag.active)
            endDrag(at, mods);
    };
    m_floats.insert(name, window);

    // Tall enough for what is in it: a panel torn off at a fixed height opens
    // with its own contents cut in half, which is the first thing you see.
    int content = 0;
    if (auto *area = host->findChild<QScrollArea *>()) {
        if (QWidget *inner = area->widget())
            content = inner->sizeHint().height();
    }
    const int tall = qBound(140, tk("region-panelhdr") + content + 2, 600);
    // Just inside the host's far edge — alongside the strip it came out of —
    // and cascaded so a second float does not land exactly on the first. There
    // is no spec position for a panel that has only just been torn off; next
    // to where it was is the least surprising place for it. The clamp catches
    // the cascade when it walks too far.
    const int wide = tk("region-dock");
    const int step = 24 * ((m_floats.size() - 1) % 6);
    window->setFloatGeometry(QRect(layer->width() - wide - tk("sp-5") - step,
                                   tk("sp-5") + step, wide, tall));
    window->show();
    window->raise();

    refreshTabs(group);
    if (m_collapsed)
        buildRail();
    Q_EMIT panelsChanged();
}

void StudioDock::dockPanel(const QString &name)
{
    const int group = groupOf(name);
    if (group < 0 || panelState(name) == State::Tabbed)
        return;

    removeFloat(name);
    m_state.insert(name, State::Tabbed);
    returnHost(name);

    Group *g = m_groups.at(group);
    if (!g->order.contains(name)) {
        // Back where the spec put it, among the tabs that are there — a panel
        // that comes back must not jump to the end of the strip.
        int at = 0;
        for (const QString &n : g->names) {
            if (n == name)
                break;
            if (g->order.contains(n))
                ++at;
        }
        g->order.insert(at, name);
    }
    refreshTabs(group, name);
    if (m_collapsed)
        buildRail();
    growGroupFor(name);
    Q_EMIT panelsChanged();
}

void StudioDock::closePanel(const QString &name)
{
    const int group = groupOf(name);
    if (group < 0 || panelState(name) == State::Closed)
        return;
    if (m_overlayPanel == name)
        closeOverlay();

    removeFloat(name);
    // The body is kept, parked back in its group's stack: a closed panel that
    // is reopened has to come back wired, and its wiring was done once.
    m_state.insert(name, State::Closed);
    returnHost(name);
    m_groups.at(group)->order.removeAll(name);
    refreshTabs(group);
    if (m_collapsed)
        buildRail();
    Q_EMIT panelsChanged();
}

void StudioDock::removeFloat(const QString &name)
{
    FloatingPanel *panel = m_floats.take(name);
    if (!panel)
        return;
    // A float is a child widget and cannot hold activation away from the
    // window, but it can hold the *focus* — and deleting the focus widget
    // leaves the application with nothing focused. A shortcut with nothing to
    // belong to never fires, which is how F4 stopped folding the dock after a
    // floating panel had been docked again.
    QWidget *focus = QApplication::focusWidget();
    const bool held = focus && (focus == panel || panel->isAncestorOf(focus));
    panel->hide();
    panel->deleteLater();
    if (QWidget *top = window()) {
        top->activateWindow();
        if (held)
            top->setFocus(Qt::OtherFocusReason);
    }
}

void StudioDock::returnHost(const QString &name)
{
    const int group = groupOf(name);
    QWidget *host = m_hosts.value(name);
    if (group < 0 || !host)
        return;
    Group *g = m_groups.at(group);
    if (host->parentWidget() == g->stack)
        return;
    int at = 0;
    for (const QString &n : g->names) {
        if (n == name)
            break;
        if (g->stack->indexOf(m_hosts.value(n)) >= 0)
            ++at;
    }
    g->stack->insertWidget(at, host);
}

// ----------------------------------------------------------------- §11.3 ---

bool StudioDock::isGroupCollapsed(int group) const
{
    return group >= 0 && group < m_groups.size() && m_groups.at(group)->collapsed;
}

/** A group shrunk to its tab strip: the strip, plus the edge above and below
 *  it. The strip is what stays on screen, which is why it is also what a
 *  collapsed group is clicked on. */
int StudioDock::collapsedGroupHeight()
{
    return tk("region-tabstrip") + 2 * kGroupEdge;
}

int StudioDock::groupEdge()
{
    return kGroupEdge;
}

/** JAN-910: which rung of the chrome tone ladder a group sits on.
 *
 *  An open group is L2 (`--surface-chrome`) with an L1 `--surface-panel` body
 *  inside it, and `#dockGroup`'s band reads against that body — which is the
 *  precondition app.qss states for the band working at all. Collapsing hides
 *  the body, so the band would be left being seen against the L2 dock behind
 *  it: an edge in the one colour the surface beside it *is*, which is exactly
 *  what JAN-509's item 3 took out everywhere else. A shrunk group therefore
 *  drops a rung to L1, and what tells it from the dock is tone rather than a
 *  line — DESIGN-TOKENS §3.9, and spec R1 before it.
 *
 *  The tab bar has to come with it: `QTabBar#panelTabs` carries L2 of its own,
 *  so dropping only the wrap would leave a vertical seam where the tab bar
 *  stops mid-strip. The selected tab inverts to L2 in this state, because its
 *  usual L1 exists to join it to the body below and there is no body to join;
 *  on an L1 strip it would vanish. `#dockStrip` needs no rule of its own and
 *  is deliberately not given one — it paints nothing, so it shows whichever
 *  rung the wrap is on.
 *
 *  The 1px band stays L2 throughout. That is the point: it now reads for the
 *  documented reason rather than by accident. */
void StudioDock::applyGroupRung(Group *g)
{
    const QVariant shrunk(g->collapsed);
    for (QWidget *w : {static_cast<QWidget *>(g->wrap), static_cast<QWidget *>(g->tabs)}) {
        if (!w || w->property("shrunk") == shrunk)
            continue;
        w->setProperty("shrunk", shrunk);
        // A dynamic property the sheet selects on is only re-read on a
        // re-polish; setProperty alone changes nothing on screen.
        w->style()->unpolish(w);
        w->style()->polish(w);
        w->update();
    }
}

void StudioDock::setGroupCollapsed(int group, bool on)
{
    if (group < 0 || group >= m_groups.size())
        return;
    Group *g = m_groups.at(group);
    if (g->collapsed == on)
        return;
    g->collapsed = on;
    applyGroupRung(g);

    if (on) {
        const QList<int> sizes = m_splitter->sizes();
        g->openHeight = sizes.value(group);
        g->header->hide();
        g->stack->hide();
        // The strip stays — it is what a collapsed group is clicked on to come
        // back — so the cage is a maximum rather than a hidden widget. The
        // *minimum* has to come down with it: a group whose floor is the tab
        // strip plus a panel's worth of body cannot be a tab strip tall, and
        // Qt resolves that disagreement in the minimum's favour.
        g->wrap->setMinimumHeight(collapsedGroupHeight());
        g->wrap->setMaximumHeight(collapsedGroupHeight());
        handBackHeight(group);
    } else {
        g->header->show();
        g->stack->show();
        g->wrap->setMinimumHeight(openGroupFloor());
        g->wrap->setMaximumHeight(QWIDGETSIZE_MAX);
        giveGroup(group, g->openHeight > 0 ? g->openHeight : qRound(height() * 0.4));
    }
}

void StudioDock::setCollapsed(bool on)
{
    if (m_collapsed == on)
        return;
    m_collapsed = on;
    closeOverlay();

    if (on) {
        m_openWidth = width();
        m_splitter->hide();
        m_banner->hide();
        buildRail();
        setMinimumWidth(tk("region-dock-collapsed"));
        setMaximumWidth(tk("region-dock-collapsed"));
    } else {
        if (m_rail) {
            m_rail->hide();
            m_rail->deleteLater();
            m_rail = nullptr;
            m_railButtons.clear();
        }
        m_splitter->show();
        m_banner->setVisible(!m_banner->art().isNull());
        setMinimumWidth(tk("region-dock-min"));
        setMaximumWidth(tk("region-dock-max"));
    }
    Q_EMIT collapsedChanged(on);
}

void StudioDock::buildRail()
{
    if (m_rail) {
        m_rail->hide();
        m_rail->deleteLater();
        m_railButtons.clear();
    }
    m_rail = new QWidget(this);
    m_rail->setObjectName(QStringLiteral("dockRail"));
    auto *v = new QVBoxLayout(m_rail);
    v->setContentsMargins(1, tk("sp-1"), 1, tk("sp-1"));
    v->setSpacing(tk("sp-1"));

    const int side = tk("region-dock-collapsed") - 2;
    for (const Group *g : m_groups) {
        for (const QString &name : g->order) {
            auto *b = new QToolButton(m_rail);
            b->setObjectName(QStringLiteral("railButton"));
            b->setFixedSize(side, side);
            b->setToolTip(name);
            const QString iconId = QStringLiteral("panel-%1").arg(name.toLower());
            b->setIcon(Icons::icon(Icons::exists(iconId) ? iconId
                                                         : QStringLiteral("act-expand")));
            b->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
            connect(b, &QToolButton::clicked, this, [this, name] { openOverlay(name); });
            v->addWidget(b);
            m_railButtons.insert(name, b);
        }
    }
    v->addStretch();
    layout()->addWidget(m_rail);
    m_rail->show();
}

QToolButton *StudioDock::railButton(const QString &name) const
{
    return m_collapsed ? m_railButtons.value(name) : nullptr;
}

void StudioDock::openOverlay(const QString &name)
{
    if (m_overlayPanel == name && m_overlay)
        return;
    closeOverlay();
    QWidget *host = hostOf(name);
    QWidget *top = window();
    if (!host || !top)
        return;

    m_overlayPanel = name;
    m_overlay = new QWidget(top);
    m_overlay->setObjectName(QStringLiteral("panelOverlay"));
    auto *v = new QVBoxLayout(m_overlay);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    auto *header = new QWidget(m_overlay);
    header->setObjectName(QStringLiteral("panelHeader"));
    header->setFixedHeight(tk("region-panelhdr"));
    auto *h = new QHBoxLayout(header);
    h->setContentsMargins(tk("sp-3"), 0, tk("sp-1"), 0);
    h->setSpacing(tk("sp-1"));
    auto *title = new QLabel(name, header);
    title->setObjectName(QStringLiteral("panelTitle"));
    h->addWidget(title);
    h->addStretch();
    QToolButton *close = headerButton(QStringLiteral("act-close"), tr("Close"), header);
    connect(close, &QToolButton::clicked, this, [this] { closeOverlay(); });
    h->addWidget(close);
    v->addWidget(header);

    host->setParent(m_overlay);
    host->show();
    v->addWidget(host, 1);

    // Immediately left of the rail, as tall as the dock or as tall as it needs
    // to be, whichever is less.
    const QPoint corner = mapTo(top, QPoint(0, 0));
    const int wide = tk("region-dock");
    const int tall = qMin(height(), 420);
    m_overlay->setGeometry(QRect(qMax(0, corner.x() - wide), corner.y(), wide, tall));
    m_overlay->show();
    m_overlay->raise();
    updateGlobalFilter();
}

void StudioDock::closeOverlay()
{
    if (!m_overlay)
        return;
    const QString name = m_overlayPanel;
    m_overlayPanel.clear();
    QWidget *overlay = m_overlay;
    m_overlay = nullptr;
    // The body goes back before the overlay dies, or it dies with it.
    if (panelState(name) == State::Tabbed)
        returnHost(name);
    else if (FloatingPanel *window = m_floats.value(name))
        window->body()->setParent(window);
    updateGlobalFilter();
    overlay->hide();
    overlay->deleteLater();
    const int group = groupOf(name);
    if (group >= 0 && !m_collapsed)
        refreshTabs(group);
}

bool StudioDock::eventFilter(QObject *watched, QEvent *e)
{
    if (auto *tabs = qobject_cast<QTabBar *>(watched)) {
        // §10.2's fit, decided on the strip's own resize rather than the
        // dock's: the dock is told its new width before its children are laid
        // out in it, so a strip asked from there would be measured against the
        // width it is leaving (JAN-942).
        if (e->type() == QEvent::Resize) {
            for (int i = 0; i < m_groups.size(); ++i) {
                if (m_groups.at(i)->tabs == tabs)
                    fitStrip(i);
            }
        }
        if (handleTabDrag(tabs, e))
            return true;
    }

    // A float is clamped to the host, so the host changing size is what makes
    // one that was inside it no longer be — dragging §11.4's splitter, folding
    // the dock to its rail, or the window being laid out for the first time
    // after a workspace put the floats back. Each float re-applies the
    // geometry it was *given* rather than the one it was squeezed into, so a
    // window that is briefly narrow does not permanently shuffle them left.
    if (watched == m_floatHost && e->type() == QEvent::Resize) {
        for (FloatingPanel *w : std::as_const(m_floats))
            w->reclamp();
    }

    // §11.2: Esc cancels a drag and returns the panel to where it started.
    if (m_drag.active && e->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Escape) {
        if (m_drag.fromFloat) {
            if (FloatingPanel *panel = m_floats.value(m_drag.panel))
                panel->cancelDrag();
        }
        m_drag = DragState();
        showDrop(Drop());
        updateGlobalFilter();
        return true;
    }

    if (e->type() == QEvent::MouseButtonPress && m_overlay) {
        if (auto *widget = qobject_cast<QWidget *>(watched)) {
            // A click inside the overlay is for the overlay; one on the rail is
            // the rail's own job (it may be opening a different panel);
            // anything else is "away", and away closes it.
            bool inside = false;
            for (QWidget *w = widget; w; w = w->parentWidget()) {
                if (w == m_overlay || w == m_rail)
                    inside = true;
            }
            if (!inside)
                closeOverlay();
        }
    }
    return QWidget::eventFilter(watched, e);
}

void StudioDock::updateGlobalFilter()
{
    // An application-wide filter costs a call on every event delivered, so it
    // is installed only while there is something to hear: a rail overlay to
    // dismiss, or a drag that Esc can cancel. See FORMATS §31.2.
    if (m_overlay || m_drag.active)
        qApp->installEventFilter(this);
    else
        qApp->removeEventFilter(this);
}

bool StudioDock::handleTabDrag(QTabBar *tabs, QEvent *e)
{
    int group = -1;
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i)->tabs == tabs)
            group = i;
    }
    if (group < 0)
        return false;

    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto *me = static_cast<QMouseEvent *>(e);
        if (me->button() != Qt::LeftButton)
            return false;
        const int on = tabs->tabAt(me->position().toPoint());
        const QString panel = m_groups.at(group)->order.value(on);
        if (panel.isEmpty())
            return false;
        // Armed, not dragging: a press on a tab is still a press on a tab, so
        // the strip gets this event and raises the panel.
        m_drag = DragState();
        m_drag.armed = true;
        m_drag.panel = panel;
        m_drag.wasCurrent = on == tabs->currentIndex();
        m_drag.press = me->globalPosition().toPoint();
        return false;
    }
    case QEvent::MouseMove: {
        auto *me = static_cast<QMouseEvent *>(e);
        if (!m_drag.armed && !m_drag.active)
            return false;
        const QPoint at = me->globalPosition().toPoint();
        if (!m_drag.active) {
            if ((at - m_drag.press).manhattanLength() < QApplication::startDragDistance())
                return false;
            m_drag.active = true;
            updateGlobalFilter();
        }
        showDrop(dropAt(at, me->modifiers()));
        return true;
    }
    case QEvent::MouseButtonRelease: {
        auto *me = static_cast<QMouseEvent *>(e);
        if (m_drag.active) {
            endDrag(me->globalPosition().toPoint(), me->modifiers());
            return true;
        }
        // §11.3's collapse, on the *release* and not on the press: a drag that
        // starts on the tab that is already up would otherwise fold the group
        // under it before it had moved anywhere.
        const DragState press = m_drag;
        m_drag = DragState();
        if (!press.armed || me->button() != Qt::LeftButton)
            return false;
        if (m_groups.at(group)->collapsed)
            setGroupCollapsed(group, false);
        else if (press.wasCurrent && tabs->tabAt(me->position().toPoint()) == tabs->currentIndex())
            setGroupCollapsed(group, true);
        return false;
    }
    default:
        break;
    }
    return false;
}

StudioDock::Drop StudioDock::dropAt(const QPoint &globalPos, Qt::KeyboardModifiers mods) const
{
    Drop out;
    // §11.2: Ctrl while dragging suppresses docking — always float.
    if (mods & Qt::ControlModifier)
        return out;
    if (m_collapsed)
        return out; // there is no strip to drop on while the dock is a rail

    const QPoint local = mapFromGlobal(globalPos);
    if (!rect().contains(local))
        return out;

    for (int i = 0; i < m_groups.size(); ++i) {
        const Group *g = m_groups.at(i);
        if (!g->wrap->isVisible())
            continue;
        const QRect box = QRect(g->wrap->mapTo(const_cast<StudioDock *>(this), QPoint(0, 0)),
                                g->wrap->size());
        if (!box.contains(local))
            continue;
        out.group = i;
        // Over the strip itself, the caret goes between the tabs it is
        // between; over the body, the panel joins at the end.
        const QPoint onStrip = g->tabs->mapFrom(const_cast<StudioDock *>(this), local);
        out.index = g->order.size();
        if (g->tabs->rect().contains(onStrip)) {
            for (int t = 0; t < g->tabs->count(); ++t) {
                const QRect tab = g->tabs->tabRect(t);
                if (onStrip.x() < tab.center().x()) {
                    out.index = t;
                    break;
                }
            }
        }
        return out;
    }
    return out;
}

void StudioDock::showDrop(const Drop &where)
{
    if (where.group < 0) {
        if (m_dropZone)
            m_dropZone->hide();
        if (m_dropCaret)
            m_dropCaret->hide();
        return;
    }
    // §11.2: the indicator is drawn in the chrome, not as a ghost window, so
    // the layout change is obvious before the mouse is released.
    if (!m_dropZone) {
        m_dropZone = new QWidget(this);
        m_dropZone->setObjectName(QStringLiteral("dropZone"));
        m_dropZone->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_dropCaret = new QWidget(this);
        m_dropCaret->setObjectName(QStringLiteral("dropCaret"));
        m_dropCaret->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    const Group *g = m_groups.at(where.group);
    const QRect box(g->wrap->mapTo(this, QPoint(0, 0)), g->wrap->size());
    m_dropZone->setGeometry(box);
    m_dropZone->show();
    m_dropZone->raise();

    // Off the strip's own corner rather than the group's: the strip sits inside
    // the group's edge and one pixel in from its left.
    const QPoint strip = g->tabs->mapTo(this, QPoint(0, 0));
    int x = strip.x();
    if (where.index >= g->tabs->count())
        x += g->tabs->count() > 0 ? g->tabs->tabRect(g->tabs->count() - 1).right() : 0;
    else
        x += g->tabs->tabRect(where.index).left();
    m_dropCaret->setGeometry(QRect(x, strip.y(), 2, tk("region-tabstrip")));
    m_dropCaret->show();
    m_dropCaret->raise();
}

void StudioDock::endDrag(const QPoint &globalPos, Qt::KeyboardModifiers mods)
{
    const Drop where = dropAt(globalPos, mods);
    const QString panel = m_drag.panel;
    const bool fromFloat = m_drag.fromFloat;
    m_drag = DragState();
    showDrop(Drop());
    updateGlobalFilter();
    if (panel.isEmpty())
        return;

    if (where.group < 0) {
        // Out of the dock, or Ctrl: float it, unless it already is one — a
        // floating panel dropped on the desktop just stays where it was put.
        if (!fromFloat)
            floatPanel(panel);
        return;
    }
    dropPanel(panel, where.group, where.index);
}

void StudioDock::dropPanel(const QString &name, int group, int index)
{
    if (group < 0 || group >= m_groups.size() || groupOf(name) < 0)
        return;
    if (panelState(name) != State::Tabbed)
        dockPanel(name);
    if (groupOf(name) != group)
        movePanelToGroup(name, group);

    Group *g = m_groups.at(group);
    const int was = g->order.indexOf(name);
    if (was < 0)
        return;
    // The index is an insertion point in the strip as it looks *now*, so
    // taking the tab out first shifts everything to its right.
    g->order.removeAt(was);
    const int to = qBound(0, index > was ? index - 1 : index, g->order.size());
    g->order.insert(to, name);
    refreshTabs(group, name);
    Q_EMIT panelsChanged();
}

// ----------------------------------------------------------------- §11.5 ---

QJsonObject StudioDock::saveLayout() const
{
    QJsonObject out;
    out.insert(QStringLiteral("collapsed"), m_collapsed);
    out.insert(QStringLiteral("width"), m_collapsed ? m_openWidth : width());

    const QList<int> sizes = m_splitter->sizes();
    QJsonArray groups;
    for (int i = 0; i < m_groups.size(); ++i) {
        const Group *g = m_groups.at(i);
        QJsonObject one;
        QJsonArray members;
        for (const QString &name : g->names)
            members.append(name);
        one.insert(QStringLiteral("members"), members);
        QJsonArray tabs;
        for (const QString &name : g->order)
            tabs.append(name);
        one.insert(QStringLiteral("tabs"), tabs);
        one.insert(QStringLiteral("active"), currentPanel(i));
        one.insert(QStringLiteral("collapsed"), g->collapsed);
        one.insert(QStringLiteral("height"),
                   g->collapsed && g->openHeight > 0 ? g->openHeight : sizes.value(i));
        groups.append(one);
    }
    out.insert(QStringLiteral("groups"), groups);

    // Host coordinates — the canvas area's, not the screen's. A float lives
    // inside the window, so where it is has nothing to do with where the
    // window is, and a layout written on one monitor restores on another.
    QJsonArray floating;
    for (auto it = m_floats.cbegin(); it != m_floats.cend(); ++it) {
        QJsonObject one;
        const QRect r = it.value()->floatGeometry();
        one.insert(QStringLiteral("panel"), it.key());
        one.insert(QStringLiteral("x"), r.x());
        one.insert(QStringLiteral("y"), r.y());
        one.insert(QStringLiteral("w"), r.width());
        one.insert(QStringLiteral("h"), r.height());
        floating.append(one);
    }
    out.insert(QStringLiteral("floating"), floating);

    QJsonArray closed;
    for (auto it = m_state.cbegin(); it != m_state.cend(); ++it) {
        if (it.value() == State::Closed)
            closed.append(it.key());
    }
    out.insert(QStringLiteral("closed"), closed);
    return out;
}

void StudioDock::restoreLayout(const QJsonObject &layout)
{
    if (layout.isEmpty())
        return;
    // Out of the rail first: every instruction below is about the expanded
    // dock, and applying them to a rail would be applying them to nothing.
    setCollapsed(false);

    const QJsonArray wanted = layout.value(QStringLiteral("groups")).toArray();
    // Composition before state: which group a panel is in decides which tab
    // strip the rest of this is talking about.
    for (int i = 0; i < m_groups.size() && i < wanted.size(); ++i) {
        for (const QJsonValue &v : wanted.at(i).toObject()
                                           .value(QStringLiteral("members"))
                                           .toArray()) {
            const QString name = v.toString();
            if (!name.isEmpty() && groupOf(name) >= 0 && groupOf(name) != i)
                movePanelToGroup(name, i);
        }
    }

    if (layout.contains(QStringLiteral("floating"))
        || layout.contains(QStringLiteral("closed"))) {
        QStringList wantFloating;
        QHash<QString, QRect> where;
        for (const QJsonValue &v : layout.value(QStringLiteral("floating")).toArray()) {
            const QJsonObject one = v.toObject();
            const QString name = one.value(QStringLiteral("panel")).toString();
            wantFloating << name;
            where.insert(name,
                         QRect(one.value(QStringLiteral("x")).toInt(),
                               one.value(QStringLiteral("y")).toInt(),
                               qMax(180, one.value(QStringLiteral("w")).toInt()),
                               qMax(140, one.value(QStringLiteral("h")).toInt())));
        }
        QStringList wantClosed;
        for (const QJsonValue &v : layout.value(QStringLiteral("closed")).toArray())
            wantClosed << v.toString();

        for (const QString &name : panelNames()) {
            if (wantFloating.contains(name)) {
                floatPanel(name);
                if (FloatingPanel *w = m_floats.value(name))
                    w->setFloatGeometry(where.value(name));
            } else if (wantClosed.contains(name)) {
                closePanel(name);
            } else {
                dockPanel(name);
            }
        }
    }

    const QJsonArray groups = layout.value(QStringLiteral("groups")).toArray();
    QList<int> sizes;
    for (int i = 0; i < m_groups.size() && i < groups.size(); ++i) {
        const QJsonObject one = groups.at(i).toObject();
        Group *g = m_groups.at(i);

        if (one.contains(QStringLiteral("tabs"))) {
            QStringList order;
            for (const QJsonValue &v : one.value(QStringLiteral("tabs")).toArray()) {
                const QString name = v.toString();
                if (g->names.contains(name) && panelState(name) == State::Tabbed)
                    order << name;
            }
            // Anything docked that the layout did not mention keeps its place
            // rather than disappearing — a layout from an older build has
            // fewer panels in it than this one has.
            for (const QString &name : g->names) {
                if (panelState(name) == State::Tabbed && !order.contains(name))
                    order << name;
            }
            g->order = order;
        }
        setGroupCollapsed(i, one.value(QStringLiteral("collapsed")).toBool(false));
        refreshTabs(i, one.value(QStringLiteral("active")).toString());
        const int h = one.value(QStringLiteral("height")).toInt();
        if (g->collapsed) {
            g->openHeight = h;
            sizes << collapsedGroupHeight();
        } else {
            sizes << qMax(0, h);
        }
    }
    if (sizes.size() == m_groups.size() && std::any_of(sizes.cbegin(), sizes.cend(),
                                                       [](int h) { return h > 0; })) {
        m_sized = true; // the layout is more specific than §10.1's defaults
        m_splitter->setSizes(sizes);
    }

    const int wide = layout.value(QStringLiteral("width")).toInt();
    if (wide > 0)
        m_openWidth = qBound(tk("region-dock-min"), wide, tk("region-dock-max"));
    if (layout.value(QStringLiteral("collapsed")).toBool(false))
        setCollapsed(true);
    else
        Q_EMIT collapsedChanged(false); // the window re-splits to m_openWidth
}
