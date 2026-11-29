#include "MainWindow.h"

#include "CanvasView.h"
#include "Controls.h"
#include "IconLoader.h"
#include "StudioDock.h"
#include "Tokens.h"
#include "UiSpec.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPolygonF>
#include <QSet>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** §6.2: a 1px rule with 3px either side. */
QWidget *contextSeparator(QWidget *parent)
{
    auto *w = new QWidget(parent);
    w->setFixedWidth(7);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(3, 4, 3, 4);
    l->addWidget(Controls::separator(Qt::Vertical, w));
    return w;
}

/** A tool-slot icon with the small corner wedge that marks a flyout (§5.1). */
QIcon withFlyoutMarker(const QIcon &base, int size)
{
    QPixmap pm = base.pixmap(QSize(size, size));
    if (pm.isNull())
        return base;

    const qreal dpr = pm.devicePixelRatio();
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(Tokens::colour(QStringLiteral("icon-base")));
    const qreal w = pm.width() / dpr;
    const qreal h = pm.height() / dpr;
    QPolygonF wedge;
    wedge << QPointF(w, h) << QPointF(w - 4.5, h) << QPointF(w, h - 4.5);
    p.drawPolygon(wedge);
    p.end();

    QIcon out(pm);
    return out;
}

/** "Format" -> "F&ormat": the first letter not already taken. */
QString withAccelerator(const QString &label, QSet<QChar> &taken)
{
    for (int i = 0; i < label.size(); ++i) {
        const QChar c = label.at(i).toUpper();
        if (!c.isLetter() || taken.contains(c))
            continue;
        taken.insert(c);
        return label.left(i) + QLatin1Char('&') + label.mid(i);
    }
    return label;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Untitled 1 — just a… ILLUSTRATION"));
    setMinimumSize(tk("win-min-w"), tk("win-min-h"));

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("chrome"));
    auto *v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    v->addWidget(buildStandardToolbar());
    v->addWidget(Controls::separator(Qt::Horizontal, central));

    m_contextToolbar = new QWidget(central);
    m_contextToolbar->setObjectName(QStringLiteral("contextToolbar"));
    m_contextToolbar->setFixedHeight(tk("region-context"));
    m_contextLayout = new QHBoxLayout(m_contextToolbar);
    m_contextLayout->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    m_contextLayout->setSpacing(tk("sp-2"));
    v->addWidget(m_contextToolbar);
    v->addWidget(Controls::separator(Qt::Horizontal, central));

    auto *middle = new QWidget(central);
    auto *mh = new QHBoxLayout(middle);
    mh->setContentsMargins(0, 0, 0, 0);
    mh->setSpacing(0);
    mh->addWidget(buildToolColumn());
    mh->addWidget(Controls::separator(Qt::Vertical, middle));
    mh->addWidget(buildCanvasArea(), 1);
    mh->addWidget(Controls::separator(Qt::Vertical, middle));
    m_studio = new StudioDock(middle);
    mh->addWidget(m_studio);
    v->addWidget(middle, 1);

    v->addWidget(Controls::separator(Qt::Horizontal, central));
    v->addWidget(buildStatusBar());
    v->addWidget(buildHintBar());

    setCentralWidget(central);

    // After the widgets exist: the View menu toggles them and the Studio
    // submenu is "one item per panel" (§10.1), which needs the dock built.
    buildMenus();
    selectTool(QStringLiteral("pointer"));
}

// ------------------------------------------------------------------ menus ---

void MainWindow::buildMenus()
{
    menuBar()->setObjectName(QStringLiteral("menuBar"));
    menuBar()->setFixedHeight(tk("region-menubar"));
    menuBar()->setNativeMenuBar(false); // the spec puts the menu in the window

    QSet<QChar> taken;

    // One handler for every item that has no behaviour yet: name it in the hint
    // bar rather than pretending it worked or greying out the whole menu.
    const auto inert = [this](const QString &path) {
        return [this, path] {
            setHint(QStringLiteral("%1 — specified, not implemented yet").arg(path));
        };
    };

    for (const UiSpec::Menu &m : UiSpec::menus()) {
        QMenu *menu = menuBar()->addMenu(withAccelerator(m.label, taken));

        const auto addItems = [&](QMenu *into, const QVector<UiSpec::MenuItem> &items,
                                  const QString &prefix, auto &&self) -> void {
            for (const UiSpec::MenuItem &item : items) {
                if (item.kind == QLatin1String("sep")) {
                    into->addSeparator();
                    continue;
                }
                const QString path = QStringLiteral("%1 ▸ %2").arg(prefix, item.label);

                if (item.kind == QLatin1String("submenu")) {
                    QMenu *sub = into->addMenu(item.label);
                    QVector<UiSpec::MenuItem> members = item.items;

                    // §10.1: "Studio ▸ (one item per panel)" is a rule, not a list.
                    if (item.id == QLatin1String("studio")) {
                        members.clear();
                        for (const QString &name : m_studio ? m_studio->panelNames()
                                                            : QStringList())
                            members.push_back({QStringLiteral("item"), name, name, {}, {}});
                    }
                    if (members.isEmpty()) {
                        QAction *empty = sub->addAction(QStringLiteral("(none)"));
                        empty->setEnabled(false);
                        continue;
                    }
                    self(sub, members, path, self);
                    continue;
                }

                QAction *a = into->addAction(item.label);
                if (!item.ref.isEmpty())
                    a->setStatusTip(QStringLiteral("%1 — user guide %2").arg(path, item.ref));
                connect(a, &QAction::triggered, this, inert(path));
            }
        };
        addItems(menu, m.items, m.label, addItems);
    }

    // The handful of menu items that do work at this milestone.
    const auto find = [this](const QString &menu, const QString &item) -> QAction * {
        for (QAction *top : menuBar()->actions()) {
            if (QString(top->text()).remove(QLatin1Char('&')) != menu || !top->menu())
                continue;
            for (QAction *a : top->menu()->actions()) {
                if (a->text() == item)
                    return a;
            }
        }
        return nullptr;
    };

    if (QAction *a = find(QStringLiteral("File"), QStringLiteral("Exit"))) {
        a->disconnect();
        a->setShortcut(QKeySequence::Quit);
        connect(a, &QAction::triggered, this, &MainWindow::close);
    }

    struct Toggle
    {
        const char *item;
        bool initial;
        std::function<void(bool)> apply;
    };
    const QVector<Toggle> toggles = {
        {"Grid", true, [this](bool on) { m_canvas->setShowGrid(on); }},
        {"Margins", true, [this](bool on) { m_canvas->setShowMargins(on); }},
        {"Rulers", true,
         [this](bool on) {
             m_hRuler->setVisible(on);
             m_vRuler->setVisible(on);
         }},
        {"Hint Bar", true, [this](bool on) { m_hint->parentWidget()->setVisible(on); }},
    };
    for (const Toggle &t : toggles) {
        QAction *a = find(QStringLiteral("View"), QLatin1String(t.item));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        a->setChecked(t.initial);
        const auto apply = t.apply;
        const QString name = a->text();
        connect(a, &QAction::toggled, this, [this, apply, name](bool on) {
            apply(on);
            setHint(QStringLiteral("View ▸ %1 — %2").arg(name, on ? QStringLiteral("shown")
                                                                  : QStringLiteral("hidden")));
        });
    }
}

// ------------------------------------------------------- standard toolbar ---

QWidget *MainWindow::buildStandardToolbar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("standardToolbar"));
    bar->setFixedHeight(tk("region-toolbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    l->setSpacing(tk("sp-1"));

    for (const UiSpec::Control &c : UiSpec::standardToolbar()) {
        if (c.isSeparator) {
            l->addWidget(contextSeparator(bar));
            continue;
        }
        QWidget *w = Controls::makeContext(c, bar);
        if (!c.shortcut.isEmpty())
            w->setToolTip(QStringLiteral("%1 (%2)").arg(c.label, c.shortcut));
        l->addWidget(w);
    }
    l->addStretch();
    return bar;
}

// ----------------------------------------------------------- tool  column ---

QWidget *MainWindow::buildToolColumn()
{
    auto *col = new QWidget(this);
    col->setObjectName(QStringLiteral("toolColumn"));
    col->setFixedWidth(tk("region-toolcol"));
    auto *l = new QVBoxLayout(col);
    l->setContentsMargins(0, tk("sp-2"), 0, tk("sp-2"));
    l->setSpacing(0);

    const int side = tk("btn");

    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.isSeparator) {
            auto *gap = new QWidget(col);
            gap->setFixedHeight(7);
            auto *gl = new QVBoxLayout(gap);
            gl->setContentsMargins(tk("sp-2"), 3, tk("sp-2"), 3);
            gl->addWidget(Controls::separator(Qt::Horizontal, gap));
            l->addWidget(gap, 0, Qt::AlignHCenter);
            continue;
        }

        // A flyout slot shows the icon of its current member (§5.3); the slot's
        // own id usually has no icon of its own.
        const QString ownIcon = QStringLiteral("tool-%1").arg(slot.id);
        QString iconId = Icons::exists(ownIcon) ? ownIcon : QString();
        QString current = slot.id;
        if (iconId.isEmpty() && !slot.members.isEmpty()) {
            for (const UiSpec::ToolMember &m : slot.members) {
                const QString candidate = Icons::firstExisting(
                    {QStringLiteral("tool-%1").arg(m.id), QStringLiteral("shape-%1").arg(m.id)});
                if (!candidate.isEmpty()) {
                    iconId = candidate;
                    current = m.id;
                    break;
                }
            }
        }

        auto *b = new QToolButton(col);
        b->setObjectName(QStringLiteral("toolButton"));
        b->setFixedSize(side, side);
        b->setCheckable(true);
        b->setAutoRaise(false);
        b->setIconSize(QSize(tk("icon"), tk("icon")));
        if (!iconId.isEmpty()) {
            const QIcon icon = Icons::icon(iconId);
            b->setIcon(slot.flyout ? withFlyoutMarker(icon, tk("icon")) : icon);
        } else {
            b->setText(slot.label.left(2));
        }
        b->setToolTip(slot.key.isEmpty()
                          ? slot.label
                          : QStringLiteral("%1 (%2)").arg(slot.label, slot.key));

        m_toolButtons.insert(slot.id, b);
        b->setProperty("currentTool", current);

        if (slot.flyout) {
            auto *menu = new QMenu(b);
            for (const UiSpec::ToolMember &m : slot.members) {
                QAction *a = menu->addAction(m.label);
                const QString memberIcon = Icons::firstExisting(
                    {QStringLiteral("tool-%1").arg(m.id), QStringLiteral("shape-%1").arg(m.id)});
                if (!memberIcon.isEmpty())
                    a->setIcon(Icons::icon(memberIcon));
                m_memberOwner.insert(m.id, slot.id);
                const QString memberId = m.id;
                const QString slotId = slot.id;
                connect(a, &QAction::triggered, this, [this, slotId, memberId, memberIcon] {
                    QToolButton *btn = m_toolButtons.value(slotId);
                    btn->setProperty("currentTool", memberId);
                    if (!memberIcon.isEmpty())
                        btn->setIcon(withFlyoutMarker(Icons::icon(memberIcon), tk("icon")));
                    selectTool(memberId);
                });
            }
            b->setMenu(menu);
            b->setPopupMode(QToolButton::DelayedPopup); // press and hold, as §5.2
        }

        const QString slotId = slot.id;
        connect(b, &QToolButton::clicked, this, [this, slotId] {
            selectTool(m_toolButtons.value(slotId)->property("currentTool").toString());
        });

        if (!slot.key.isEmpty()) {
            auto *sc = new QShortcut(QKeySequence(slot.key), this);
            connect(sc, &QShortcut::activated, this, [this, slotId] {
                selectTool(m_toolButtons.value(slotId)->property("currentTool").toString());
            });
        }

        l->addWidget(b, 0, Qt::AlignHCenter);
        m_memberOwner.insert(slot.id, slot.id);
    }

    l->addStretch();
    return col;
}

// ------------------------------------------------------------ canvas area ---

QWidget *MainWindow::buildCanvasArea()
{
    auto *area = new QWidget(this);
    auto *grid = new QGridLayout(area);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);

    auto *corner = new QWidget(area);
    corner->setObjectName(QStringLiteral("rulerCorner"));
    corner->setFixedSize(tk("region-ruler"), tk("region-ruler"));

    m_hRuler = new Ruler(Qt::Horizontal, area);
    m_vRuler = new Ruler(Qt::Vertical, area);
    m_canvas = new CanvasView(area);

    grid->addWidget(corner, 0, 0);
    grid->addWidget(m_hRuler, 0, 1);
    grid->addWidget(m_vRuler, 1, 0);
    grid->addWidget(m_canvas, 1, 1);
    grid->setRowStretch(1, 1);
    grid->setColumnStretch(1, 1);

    m_canvas->onResized = [this] {
        const QRect page = m_canvas->pageRect();
        m_hRuler->setOrigin(page.left());
        m_vRuler->setOrigin(page.top());
    };
    m_canvas->onPointerMoved = [this](QPoint pos) {
        const QRect page = m_canvas->pageRect();
        m_hRuler->setOrigin(page.left());
        m_vRuler->setOrigin(page.top());
        m_hRuler->setCursor(pos.x());
        m_vRuler->setCursor(pos.y());
        // 96dpi: 1mm is 3.78px. Report in mm from the page's top-left corner.
        m_pointer->setText(QStringLiteral("%1, %2 mm")
                               .arg((pos.x() - page.left()) / 3.78, 0, 'f', 1)
                               .arg((pos.y() - page.top()) / 3.78, 0, 'f', 1));
    };
    return area;
}

// ----------------------------------------------------- status and hint bar ---

QWidget *MainWindow::buildStatusBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("statusBar"));
    bar->setFixedHeight(tk("region-statusbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    l->setSpacing(tk("sp-5"));

    m_toolName = new QLabel(bar);
    m_pointer = new QLabel(QStringLiteral("—, — mm"), bar);
    m_pointer->setMinimumWidth(96);
    auto *page = new QLabel(QStringLiteral("Page 1 of 1 · A4 portrait"), bar);
    auto *layer = new QLabel(QStringLiteral("Layer 1"), bar);

    auto *zoom = new QComboBox(bar);
    zoom->setEditable(true);
    zoom->addItems({QStringLiteral("25%"), QStringLiteral("50%"), QStringLiteral("75%"),
                    QStringLiteral("100%"), QStringLiteral("200%"), QStringLiteral("400%"),
                    QStringLiteral("Fit page"), QStringLiteral("Fit width")});
    zoom->setCurrentText(QStringLiteral("Fit page"));
    zoom->setFixedSize(84, tk("ctl-h-sm"));

    l->addWidget(m_toolName);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_pointer);
    l->addStretch();
    l->addWidget(layer);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(page);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(zoom);
    return bar;
}

QWidget *MainWindow::buildHintBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("hintBar"));
    bar->setFixedHeight(tk("region-hintbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    m_hint = new QLabel(bar);
    m_hint->setObjectName(QStringLiteral("hint"));
    l->addWidget(m_hint);
    l->addStretch();
    return bar;
}

void MainWindow::setHint(const QString &text)
{
    if (m_hint)
        m_hint->setText(text);
}

QString MainWindow::hintText() const
{
    return m_hint ? m_hint->text() : QString();
}

QString MainWindow::statusToolName() const
{
    return m_toolName ? m_toolName->text() : QString();
}

QString MainWindow::pointerReadout() const
{
    return m_pointer ? m_pointer->text() : QString();
}

// -------------------------------------------------------- context toolbar ---

namespace {

/** The controls a tool's row actually shows, inherited ones first (§7.29). */
QVector<UiSpec::Control> rowControls(const UiSpec::ContextToolbar *t)
{
    QVector<UiSpec::Control> out;
    if (!t)
        return out;
    if (!t->extendsPrevious.isEmpty()) {
        for (const UiSpec::ContextToolbar &base : UiSpec::contextToolbars()) {
            if (base.id != t->extendsPrevious)
                continue;
            out = base.controls;
            UiSpec::Control sep;
            sep.isSeparator = true;
            out.push_back(sep);
            break;
        }
    }
    out += t->controls;
    return out;
}

} // namespace

void MainWindow::rebuildContextToolbar(const QString &toolId)
{
    while (QLayoutItem *item = m_contextLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarFor(toolId);
    if (!spec) {
        m_contextLayout->addWidget(
            new QLabel(QStringLiteral("No context toolbar in the spec for \"%1\"").arg(toolId),
                       m_contextToolbar));
        m_contextLayout->addStretch();
        return;
    }

    bool spacerPlaced = false;
    for (const UiSpec::Control &c : rowControls(spec)) {
        // §6.2: zone D is right-aligned.
        if (!spacerPlaced && c.zone == QLatin1String("D")) {
            m_contextLayout->addStretch();
            spacerPlaced = true;
        }
        m_contextLayout->addWidget(c.isSeparator ? contextSeparator(m_contextToolbar)
                                                 : Controls::makeContext(c, m_contextToolbar));
    }
    if (!spacerPlaced)
        m_contextLayout->addStretch();
}

QMap<QString, int> MainWindow::contextZoneWidths(const QString &rowId)
{
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarById(rowId);
    if (!spec)
        spec = UiSpec::contextToolbarFor(rowId);
    QMap<QString, int> out{{QStringLiteral("A"), 0},
                           {QStringLiteral("B"), 0},
                           {QStringLiteral("B2"), 0},
                           {QStringLiteral("C"), 0},
                           {QStringLiteral("D"), 0},
                           {QStringLiteral("sep"), 0}};
    if (!spec)
        return out;

    // Lay the row out in a detached host so the real Qt metrics are measured,
    // not an estimate of them.
    auto *host = new QWidget;
    host->setFont(font());
    const int gap = tk("sp-2");
    for (const UiSpec::Control &c : rowControls(spec)) {
        QWidget *w = c.isSeparator ? contextSeparator(host) : Controls::makeContext(c, host);
        w->ensurePolished();
        const QString zone = c.isSeparator ? QStringLiteral("sep")
                                           : (c.zone.isEmpty() ? QStringLiteral("B") : c.zone);
        out[zone] += w->sizeHint().width() + gap;
    }
    delete host;
    return out;
}

// ------------------------------------------------------------------ tools ---

bool MainWindow::selectTool(const QString &toolId)
{
    const QString owner = m_memberOwner.value(toolId);
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarFor(toolId);
    if (!spec && !owner.isEmpty())
        spec = UiSpec::contextToolbarFor(owner); // §5.2: members share the slot's row
    if (!spec && owner.isEmpty())
        return false;

    m_tool = toolId;
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it)
        it.value()->setChecked(it.key() == owner);

    rebuildContextToolbar(spec ? spec->tool : toolId);

    const QString title = spec ? spec->title : toolId;
    m_toolName->setText(title);
    setHint(spec ? QStringLiteral("%1 — %2 controls, UI-SPEC §%3. Chrome only: drawing arrives "
                                  "with Phase 1 M2.")
                       .arg(title)
                       .arg(rowControls(spec).size())
                       .arg(spec->section)
                 : QStringLiteral("%1 — no context toolbar in the spec").arg(toolId));
    return true;
}
