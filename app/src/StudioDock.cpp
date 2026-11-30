#include "StudioDock.h"

#include "Controls.h"
#include "IconLoader.h"
#include "Tokens.h"
#include "UiSpec.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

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

} // namespace

struct StudioDock::Group
{
    QTabBar *tabs = nullptr;
    QStackedWidget *stack = nullptr;
    QStringList names;
};

StudioDock::StudioDock(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("studioDock"));
    setFixedWidth(tk("region-dock"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // §11: the groups are separated by splitters, so the heights in §10.1 are
    // defaults and not a cage. They have to be — the Colour panel's own
    // contents are taller than its 196px default, and a panel you cannot make
    // taller is a panel with a colour wheel sliced in half.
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
        g->setMinimumHeight(tk("region-tabstrip") + tk("region-panelhdr") + 40);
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

void StudioDock::growGroupFor(const QString &panel)
{
    if (!m_splitter)
        return;
    int target = -1;
    for (int i = 0; i < m_groups.size(); ++i) {
        if (m_groups.at(i)->names.contains(panel))
            target = i;
    }
    if (target < 0)
        return;

    QList<int> sizes = m_splitter->sizes();
    if (sizes.size() != m_groups.size())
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
    const int chrome = tk("region-tabstrip") + tk("region-panelhdr") + 4;
    const int want = qMin(chrome + content, qRound(height() * 0.55));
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
        const int spare = sizes.at(donor) - m_splitter->widget(donor)->minimumHeight();
        if (spare <= 0)
            break;
        const int take = qMin(spare, extra);
        sizes[donor] -= take;
        sizes[target] += take;
        extra -= take;
    }
    m_splitter->setSizes(sizes);
}

QWidget *StudioDock::buildGroup(int index, QWidget *parent)
{
    const UiSpec::DockGroup &spec = UiSpec::dockGroups().at(index);

    auto *g = new Group;
    g->names = spec.tabs;
    m_groups.push_back(g);

    auto *wrap = new QWidget(parent);
    wrap->setObjectName(QStringLiteral("dockGroup"));
    auto *l = new QVBoxLayout(wrap);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);

    g->tabs = new QTabBar(wrap);
    g->tabs->setObjectName(QStringLiteral("panelTabs"));
    g->tabs->setExpanding(false);
    g->tabs->setDrawBase(false);
    g->tabs->setFixedHeight(tk("region-tabstrip"));
    for (const QString &name : spec.tabs) {
        const int at = g->tabs->addTab(name);
        const QString iconId = QStringLiteral("panel-%1").arg(name.toLower());
        if (Icons::exists(iconId))
            g->tabs->setTabIcon(at, Icons::icon(iconId));
    }
    g->tabs->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
    l->addWidget(g->tabs);

    // §10.2: the panel header names the visible panel and carries its actions.
    auto *header = new QWidget(wrap);
    header->setObjectName(QStringLiteral("panelHeader"));
    header->setFixedHeight(tk("region-panelhdr"));
    auto *hl = new QHBoxLayout(header);
    hl->setContentsMargins(tk("sp-3"), 0, tk("sp-1"), 0);
    hl->setSpacing(tk("sp-1"));
    auto *title = new QLabel(spec.tabs.value(0), header);
    title->setObjectName(QStringLiteral("panelTitle"));
    hl->addWidget(title);
    hl->addStretch();
    hl->addWidget(headerButton(QStringLiteral("act-menu"), QStringLiteral("Panel menu"), header));
    hl->addWidget(headerButton(QStringLiteral("act-float"), QStringLiteral("Float"), header));
    hl->addWidget(headerButton(QStringLiteral("act-close"), QStringLiteral("Close"), header));
    l->addWidget(header);

    g->stack = new QStackedWidget(wrap);
    g->stack->setObjectName(QStringLiteral("panelStack"));
    for (const QString &name : spec.tabs) {
        auto *lazy = new QWidget(g->stack);
        lazy->setProperty("panelName", name);
        auto *ll = new QVBoxLayout(lazy);
        ll->setContentsMargins(0, 0, 0, 0);
        g->stack->addWidget(lazy);
    }
    l->addWidget(g->stack, 1);

    const auto activate = [this, g, title](int at) {
        if (at < 0 || at >= g->stack->count())
            return;
        g->stack->setCurrentIndex(at);
        title->setText(g->names.value(at));
        realise(g->names.value(at), g->stack->widget(at));
    };
    QObject::connect(g->tabs, &QTabBar::currentChanged, g->tabs, activate);
    activate(0);

    return wrap;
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
    l->setSpacing(tk("sp-2"));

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
        for (int i = 0; i < g->stack->count(); ++i) {
            QWidget *host = g->stack->widget(i);
            if (host->layout()->count() > 0)
                onPanelBuilt(g->names.value(i), host);
        }
    }
}

bool StudioDock::showPanel(const QString &name)
{
    for (Group *g : m_groups) {
        const int at = g->names.indexOf(name);
        if (at >= 0) {
            g->tabs->setCurrentIndex(at);
            realise(name, g->stack->widget(at));
            growGroupFor(name);
            return true;
        }
    }
    return false;
}

QWidget *StudioDock::panelWidget(const QString &name)
{
    for (Group *g : m_groups) {
        const int at = g->names.indexOf(name);
        if (at < 0)
            continue;
        QWidget *host = g->stack->widget(at);
        realise(name, host);
        return host;
    }
    return nullptr;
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
