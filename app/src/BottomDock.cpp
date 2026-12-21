#include "BottomDock.h"

#include "Controls.h"
#include "IconLoader.h"
#include "Tokens.h"
#include "UiSpec.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** Every panel any mode puts in the bottom dock, from the spec's §10.1 table.
 *  The union, so a panel's widgets survive a mode switch and back. */
QStringList bottomPanels()
{
    QStringList out;
    for (const UiSpec::DockBottom &b : UiSpec::dockBottom()) {
        for (const QString &t : b.tabs) {
            if (!out.contains(t))
                out << t;
        }
    }
    return out;
}

/** A bottom-dock panel body.
 *
 *  Deliberately not the Studio dock's layout: these panels are 94px tall and
 *  as wide as the window, so the `strip` or `curve` takes the width and
 *  everything else goes into a column beside it. A vertical stack of rows in a
 *  94px region would show two controls and scroll the rest.  */
QWidget *buildBody(const QString &name, QWidget *parent)
{
    const UiSpec::Panel *spec = UiSpec::panel(name);

    auto *body = new QWidget(parent);
    body->setObjectName(QStringLiteral("panelBody"));
    auto *h = new QHBoxLayout(body);
    h->setContentsMargins(tk("sp-3"), tk("sp-2"), tk("sp-3"), tk("sp-2"));
    h->setSpacing(tk("sp-3"));

    if (!spec) {
        h->addWidget(new QLabel(QStringLiteral("%1 — not in the spec").arg(name), body));
        return body;
    }

    auto *column = new QWidget(body);
    auto *cv = new QVBoxLayout(column);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(tk("sp-1"));

    for (const UiSpec::Control &c : spec->controls) {
        QWidget *w = Controls::makePanel(c, body, name);
        const bool wide = c.type == QLatin1String("strip") || c.type == QLatin1String("curve")
                || c.type == QLatin1String("gallery");
        if (wide) {
            w->setParent(body);
            h->addWidget(w, 1);
        } else {
            w->setParent(column);
            cv->addWidget(w);
        }
    }
    cv->addStretch();

    auto *area = new QScrollArea(body);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(column);
    area->setMinimumWidth(qMin(300, column->sizeHint().width() + 20));
    area->setMaximumWidth(qMax(320, column->sizeHint().width() + 20));
    h->addWidget(area);
    return body;
}

} // namespace

BottomDock::BottomDock(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("bottomDock"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // The collapsed state is a real 12px region (§2.2), not a hidden widget:
    // clicking the grip is how it comes back.
    auto *grip = new QToolButton(this);
    grip->setObjectName(QStringLiteral("bottomGrip"));
    grip->setFixedHeight(tk("region-botdock-grip"));
    // The region *is* the grip. A QToolButton is horizontally Fixed by default
    // and an empty one hints 21px wide, so this used to be a 12px strip across
    // the whole window of which the leftmost 21px answered a click and the
    // other 1419 did not — measured on JAN-910: `childAt(720, 6)` was null and
    // a click there left it collapsed. Identical in kind to JAN-270's chevron
    // that hid itself: something that reads as a control over its whole extent
    // and is one in a corner of it. §2.2 calls this "a real 12px region", so
    // the button covers the region.
    grip->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grip->setCursor(Qt::PointingHandCursor);
    grip->setToolTip(tr("Bottom dock — click to open"));
    connect(grip, &QToolButton::clicked, this, [this] { setCollapsed(false); });
    m_grip = grip;
    outer->addWidget(m_grip);

    m_body = new QWidget(this);
    auto *v = new QVBoxLayout(m_body);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    m_tabs = new QTabBar(m_body);
    m_tabs->setObjectName(QStringLiteral("panelTabs"));
    m_tabs->setExpanding(false);
    m_tabs->setDrawBase(false);
    m_tabs->setFixedHeight(tk("region-tabstrip"));
    m_tabs->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    v->addWidget(m_tabs);

    auto *header = new QWidget(m_body);
    header->setObjectName(QStringLiteral("panelHeader"));
    header->setFixedHeight(tk("region-panelhdr"));
    auto *hl = new QHBoxLayout(header);
    hl->setContentsMargins(tk("sp-3"), 0, tk("sp-1"), 0);
    hl->setSpacing(tk("sp-1"));
    m_title = new QLabel(header);
    m_title->setObjectName(QStringLiteral("panelTitle"));
    hl->addWidget(m_title);
    hl->addStretch();
    auto *collapse = new QToolButton(header);
    collapse->setObjectName(QStringLiteral("panelHeaderButton"));
    collapse->setFixedSize(tk("btn-sm"), tk("btn-sm"));
    collapse->setToolTip(tr("Collapse"));
    collapse->setIcon(Icons::icon(QStringLiteral("act-collapse")));
    collapse->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    connect(collapse, &QToolButton::clicked, this, [this] { setCollapsed(true); });
    hl->addWidget(collapse);
    v->addWidget(header);

    m_stack = new QStackedWidget(m_body);
    m_stack->setObjectName(QStringLiteral("panelStack"));
    // One lazy host per panel any mode can show, kept for the window's life, so
    // switching mode and back does not rebuild a strip or lose a scroll
    // position.
    for (const QString &name : bottomPanels()) {
        auto *lazy = new QWidget(m_stack);
        lazy->setProperty("panelName", name);
        auto *ll = new QVBoxLayout(lazy);
        ll->setContentsMargins(0, 0, 0, 0);
        m_stack->addWidget(lazy);
        m_built.insert(name, lazy);
    }
    v->addWidget(m_stack, 1);
    outer->addWidget(m_body, 1);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int at) {
        const QString name = m_names.value(at);
        if (name.isEmpty())
            return;
        QWidget *host = m_built.value(name);
        if (!host)
            return;
        m_stack->setCurrentWidget(host);
        m_title->setText(name);
        realise(name, host);
    });

    setMode(Doc::Mode::Drawing);
}

void BottomDock::setMode(Doc::Mode mode)
{
    m_mode = mode;
    const UiSpec::DockBottom *row = UiSpec::dockBottomFor(Doc::modeName(mode));
    const QString wanted = currentPanel();
    m_names = row ? row->tabs : QStringList{QStringLiteral("Pages")};
    if (row)
        m_openHeight = row->height;
    rebuild();
    // Keep the tab the user was on when the new mode still carries it.
    const int keep = m_names.indexOf(wanted);
    if (keep > 0)
        m_tabs->setCurrentIndex(keep);
    setCollapsed(row ? !row->open : true);
}

void BottomDock::rebuild()
{
    const QSignalBlocker blocked(m_tabs);
    while (m_tabs->count() > 0)
        m_tabs->removeTab(0);
    for (const QString &name : m_names) {
        const int at = m_tabs->addTab(name);
        const QString iconId = QStringLiteral("panel-%1").arg(name.toLower());
        if (Icons::exists(iconId))
            m_tabs->setTabIcon(at, Icons::icon(iconId));
    }
    if (m_names.isEmpty())
        return;
    m_tabs->setCurrentIndex(0);
    QWidget *host = m_built.value(m_names.first());
    if (host) {
        m_stack->setCurrentWidget(host);
        m_title->setText(m_names.first());
        realise(m_names.first(), host);
    }
}

void BottomDock::realise(const QString &name, QWidget *host)
{
    if (!host || host->layout()->count() > 0)
        return;
    host->layout()->addWidget(buildBody(name, host));
    if (onPanelBuilt)
        onPanelBuilt(name, host);
}

void BottomDock::announceBuiltPanels()
{
    if (!onPanelBuilt)
        return;
    for (auto it = m_built.cbegin(); it != m_built.cend(); ++it) {
        if (it.value()->layout()->count() > 0)
            onPanelBuilt(it.key(), it.value());
    }
}

void BottomDock::setCollapsed(bool on)
{
    // Drawing mode carries nothing (§10.1), so there is nothing to open.
    if (!on && m_names.isEmpty())
        on = true;
    m_collapsed = on;
    m_body->setVisible(!on);
    m_grip->setVisible(on);
    if (on) {
        setFixedHeight(tk("region-botdock-grip"));
    } else {
        setMinimumHeight(tk("region-botdock-min")); // §2.2's floor
        setMaximumHeight(QWIDGETSIZE_MAX);
        resize(width(), m_openHeight);
        setFixedHeight(m_openHeight);
    }
}

QJsonObject BottomDock::saveLayout() const
{
    QJsonObject o;
    o.insert(QStringLiteral("collapsed"), m_collapsed);
    o.insert(QStringLiteral("height"), m_openHeight);
    o.insert(QStringLiteral("active"), currentPanel());
    return o;
}

void BottomDock::restoreLayout(const QJsonObject &layout)
{
    if (layout.isEmpty())
        return;
    const int tall = layout.value(QStringLiteral("height")).toInt();
    if (tall >= tk("region-botdock-min"))
        m_openHeight = tall;
    // Collapsed first: showPanel() opens the dock, so the order the other way
    // round would apply the tab and then undo it.
    setCollapsed(layout.value(QStringLiteral("collapsed")).toBool(m_collapsed));
    const QString active = layout.value(QStringLiteral("active")).toString();
    if (!m_collapsed && !active.isEmpty())
        showPanel(active);
}

bool BottomDock::showPanel(const QString &name)
{
    const int at = m_names.indexOf(name);
    if (at < 0)
        return false;
    if (m_collapsed)
        setCollapsed(false);
    m_tabs->setCurrentIndex(at);
    QWidget *host = m_built.value(name);
    if (host) {
        m_stack->setCurrentWidget(host);
        m_title->setText(name);
        realise(name, host);
    }
    return true;
}

QWidget *BottomDock::panelWidget(const QString &name)
{
    QWidget *host = m_built.value(name);
    if (!host)
        return nullptr;
    realise(name, host);
    return host;
}

QWidget *BottomDock::control(const QString &panel, const QString &label, const QString &member)
{
    QWidget *host = panelWidget(panel);
    if (!host)
        return nullptr;
    // Same rule as the Studio dock: findChildren walks parents first, so the
    // last match is the innermost widget — the field, not the row around it.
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

QStringList BottomDock::panelNames() const
{
    return m_names;
}

QString BottomDock::currentPanel() const
{
    if (!m_tabs || m_tabs->currentIndex() < 0)
        return QString();
    return m_names.value(m_tabs->currentIndex());
}
