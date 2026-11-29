#include "StudioDock.h"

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

    const QVector<UiSpec::DockGroup> &groups = UiSpec::dockGroups();
    for (int i = 0; i < groups.size(); ++i) {
        QWidget *g = buildGroup(i, this);
        // §10.1: groups 1 and 2 have fixed default heights, group 3 takes the rest.
        const QString h = groups.at(i).defaultHeight;
        bool fixed = false;
        const int px = h.toInt(&fixed);
        if (fixed && px > 0) {
            g->setFixedHeight(px);
            layout->addWidget(g);
        } else {
            g->setMinimumHeight(180);
            layout->addWidget(g, 1);
        }
        if (i + 1 < groups.size())
            layout->addWidget(Controls::separator(Qt::Horizontal, this));
    }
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
        auto *host = g->stack->widget(at);
        if (host->layout()->count() == 0)
            host->layout()->addWidget(panelBody(g->names.value(at), host));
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
            l->addWidget(Controls::makePanel(c, body));
    }
    l->addStretch();

    area->setWidget(body);
    return area;
}

bool StudioDock::showPanel(const QString &name)
{
    for (Group *g : m_groups) {
        const int at = g->names.indexOf(name);
        if (at >= 0) {
            g->tabs->setCurrentIndex(at);
            return true;
        }
    }
    return false;
}

QStringList StudioDock::panelNames() const
{
    QStringList out;
    for (const Group *g : m_groups)
        out << g->names;
    return out;
}
