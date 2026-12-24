#include "DocWidgets.h"

#include "IconLoader.h"
#include "Tokens.h"
#include "doc/Brushes.h"
#include "doc/Gallery.h"
#include "doc/Pressure.h"
#include "doc/Stencils.h"
#include "doc/Styles.h"
#include "render/Scene.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QGridLayout>
#include <QHeaderView>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>

#include <functional>

using namespace Doc;

namespace {

/** The id a row carries, so a row built before a reorder still operates on the
 *  thing it was built for. */
constexpr int kIdRole = Qt::UserRole + 1;

int idOf(const QTreeWidgetItem *item)
{
    return item ? item->data(0, kIdRole).toInt() : 0;
}

QIcon headerIcon(const QString &id)
{
    return Icons::exists(id) ? Icons::icon(id) : QIcon();
}

/** A string that changes exactly when the tree's contents would. Cheaper to
 *  compare than the widgets are to rebuild, and it is what keeps a rename or an
 *  expanded group from being thrown away by an unrelated document change. */
QString signatureOf(const Page &p)
{
    QString out = QStringLiteral("%1/%2").arg(p.id).arg(p.activeLayer);
    for (const Layer &l : p.layers) {
        out += QStringLiteral("|%1:%2:%3:%4:%5")
                       .arg(l.id)
                       .arg(l.name)
                       .arg(l.visible ? 1 : 0)
                       .arg(l.locked ? 1 : 0)
                       .arg(l.children.size());
    }
    return out;
}

QString nodeLabel(const Node &n)
{
    if (!n.name.isEmpty())
        return n.name;
    // No name of its own: say what it is. Naming every object on creation would
    // fill a drawing with "Rectangle 47" that nobody chose.
    const QString type = nodeTypeName(n.type);
    return type.left(1).toUpper() + type.mid(1);
}

} // namespace

// ------------------------------------------------------------- layer tree ---

LayerTree::LayerTree(QWidget *parent)
    : QTreeWidget(parent)
{
    setColumnCount(3);
    setHeaderLabels({QString(), QString(), tr("Layer")});
    headerItem()->setIcon(0, headerIcon(QStringLiteral("act-visible")));
    headerItem()->setIcon(1, headerIcon(QStringLiteral("act-locked")));
    headerItem()->setToolTip(0, tr("Visible"));
    headerItem()->setToolTip(1, tr("Locked"));
    header()->setSectionResizeMode(0, QHeaderView::Fixed);
    header()->setSectionResizeMode(1, QHeaderView::Fixed);
    header()->setSectionResizeMode(2, QHeaderView::Stretch);
    header()->resizeSection(0, 22);
    header()->resizeSection(1, 22);
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    setMinimumHeight(Tokens::px("ctl-h") * 4);

    connect(this, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *now, QTreeWidgetItem *) {
                if (!m_filling && now)
                    Q_EMIT layerActivated(idOf(now));
            });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (m_filling || !item)
            return;
        // Read the row now, emit once the stack has unwound.
        //
        // Acting on this signal changes the document; the panel then syncs and
        // setPage() clear()s every row — including this one, which is still
        // inside its own QTreeWidgetItem::setData(). Deleting it there left
        // setData() writing to freed memory and killed the application on the
        // way out of a visibility tick. Queuing the emission is the same
        // remedy ContextBar::clear() applies to a button that changes the
        // selection from its own clicked().
        const int id = idOf(item);
        m_notifying = item;
        const bool visible = item->checkState(0) == Qt::Checked;
        const bool locked = item->checkState(1) == Qt::Checked;
        const QString name = item->text(2);
        QMetaObject::invokeMethod(
                this,
                [this, column, id, visible, locked, name] {
                    if (column == 0)
                        Q_EMIT visibilityChanged(id, visible);
                    else if (column == 1)
                        Q_EMIT lockChanged(id, locked);
                    else if (column == 2)
                        Q_EMIT nameChanged(id, name);
                },
                Qt::QueuedConnection);
        m_notifying = nullptr;
    });
}

void LayerTree::setPage(const Page &p)
{
    const QString signature = signatureOf(p);
    if (signature == m_shown)
        return;
    m_shown = signature;
    // clear() below deletes every row. If one of them is mid-setData() we are
    // about to free it underneath Qt, which is what used to kill the
    // application on a visibility tick — intermittently, because it only
    // faults when the allocator reuses the block before setData() is done with
    // it. The itemChanged handler queues its emission precisely so this cannot
    // happen; the counter is here so a test can say so rather than wait for a
    // crash that shows up 5 runs in 8.
    if (m_notifying)
        ++m_reentrantRebuilds;
    m_filling = true;
    clear();
    // Top of the stack first: a layer panel reads the way the drawing stacks.
    for (int i = p.layers.size() - 1; i >= 0; --i) {
        const Layer &l = p.layers.at(i);
        auto *item = new QTreeWidgetItem(this);
        item->setData(0, kIdRole, l.id);
        item->setCheckState(0, l.visible ? Qt::Checked : Qt::Unchecked);
        item->setCheckState(1, l.locked ? Qt::Checked : Qt::Unchecked);
        item->setText(2, l.name);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(2, tr("%1 — %2 object(s)").arg(l.name).arg(l.children.size()));
        if (i == p.activeLayer)
            setCurrentItem(item);
    }
    m_filling = false;
}

int LayerTree::currentLayerId() const
{
    return idOf(currentItem());
}

// ------------------------------------------------------------ object tree ---

ObjectTree::ObjectTree(QWidget *parent)
    : QTreeWidget(parent)
{
    setColumnCount(2);
    setHeaderLabels({QString(), tr("Object")});
    headerItem()->setIcon(0, headerIcon(QStringLiteral("act-visible")));
    header()->setSectionResizeMode(0, QHeaderView::Fixed);
    header()->setSectionResizeMode(1, QHeaderView::Stretch);
    header()->resizeSection(0, 22);
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    setMinimumHeight(Tokens::px("ctl-h") * 4);

    connect(this, &QTreeWidget::itemSelectionChanged, this, [this] {
        if (m_filling)
            return;
        QVector<int> ids;
        for (const QTreeWidgetItem *item : selectedItems()) {
            if (const int id = idOf(item))
                ids.push_back(id);
        }
        // Read the selection now, emit once the stack has unwound — the same
        // remedy as itemChanged below, one layer deeper in Qt.
        //
        // QTreeWidgetItem::setSelected() writes the row's own selected flag
        // *after* the selection model has emitted this signal. Acting on it
        // here changes the selection on the canvas; the panel then syncs, and
        // setLayer() clear()s every row — including the one setSelected() is
        // about to write to. That freed the row underneath Qt and killed the
        // process on the way back out (JAN-496), intermittently, because it
        // only faults when the allocator hands the block to something other
        // than the replacement row.
        m_notifying = true;
        QMetaObject::invokeMethod(
                this, [this, ids] { Q_EMIT selectionRequested(ids); }, Qt::QueuedConnection);
        m_notifying = false;
    });
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
        if (m_filling || !item)
            return;
        // Queued for the reason spelled out in LayerTree's constructor:
        // setLayer() deletes this row while it is still inside its own
        // setData().
        const int id = idOf(item);
        m_notifying = true;
        const bool visible = item->checkState(0) == Qt::Checked;
        const QString name = item->text(1);
        QMetaObject::invokeMethod(
                this,
                [this, column, id, visible, name] {
                    if (column == 0)
                        Q_EMIT visibilityChanged(id, visible);
                    else if (column == 1)
                        Q_EMIT nameChanged(id, name);
                },
                Qt::QueuedConnection);
        m_notifying = false;
    });
}

void ObjectTree::setLayer(const Layer &l, const QVector<int> &selection)
{
    QString signature = QStringLiteral("%1:%2").arg(l.id).arg(l.name);
    std::function<void(const QVector<Node> &)> sign = [&](const QVector<Node> &nodes) {
        for (const Node &n : nodes) {
            signature += QStringLiteral("|%1:%2:%3:%4")
                                 .arg(n.id)
                                 .arg(nodeLabel(n))
                                 .arg(n.visible ? 1 : 0)
                                 .arg(n.locked ? 1 : 0);
            sign(n.children);
        }
    };
    sign(l.children);
    for (int id : selection)
        signature += QStringLiteral("/%1").arg(id);
    if (signature == m_shown)
        return;
    m_shown = signature;
    // clear() below deletes every row, so landing here from inside a row's own
    // notification would free that row underneath Qt. Both handlers above queue
    // their emission precisely so this cannot happen; the counter is here so a
    // test can assert it rather than wait for the crash.
    if (m_notifying)
        ++m_reentrantRebuilds;
    m_filling = true;
    clear();
    std::function<void(const QVector<Node> &, QTreeWidgetItem *)> fill =
            [&](const QVector<Node> &nodes, QTreeWidgetItem *parent) {
                // Front-most first, matching the layer list and the canvas.
                for (int i = nodes.size() - 1; i >= 0; --i) {
                    const Node &n = nodes.at(i);
                    auto *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(this);
                    item->setData(0, kIdRole, n.id);
                    item->setCheckState(0, n.visible ? Qt::Checked : Qt::Unchecked);
                    item->setText(1, nodeLabel(n));
                    item->setFlags(item->flags() | Qt::ItemIsEditable);
                    if (n.locked)
                        item->setIcon(1, headerIcon(QStringLiteral("act-locked")));
                    if (selection.contains(n.id))
                        item->setSelected(true);
                    if (n.type == NodeType::Group) {
                        fill(n.children, item);
                        item->setExpanded(selection.contains(n.id));
                    }
                }
            };
    fill(l.children, nullptr);
    m_filling = false;
}

// -------------------------------------------------------------- page list ---

PageList::PageList(int thumbWidth, QWidget *parent)
    : QListWidget(parent)
    , m_thumbWidth(qBound(28, thumbWidth, 160))
{
    setSelectionMode(QAbstractItemView::SingleSelection);
    setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    setMinimumHeight(m_thumbWidth * 2);
    setMode(Mode::Thumbnails);

    connect(this, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_filling && row >= 0)
            Q_EMIT pageActivated(row);
    });
    connect(this, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_filling || !item)
            return;
        // Queued for the reason spelled out in LayerTree's constructor:
        // refill() deletes this row while it is still inside its own
        // setData().
        const int id = item->data(Qt::UserRole + 1).toInt();
        const QString name = item->text();
        QMetaObject::invokeMethod(
                this, [this, id, name] { Q_EMIT nameChanged(id, name); }, Qt::QueuedConnection);
    });
}

void PageList::setMode(Mode m)
{
    m_mode = m;
    if (m == Mode::Thumbnails) {
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setResizeMode(QListView::Adjust);
        setMovement(QListView::Static);
        setIconSize(QSize(m_thumbWidth, m_thumbWidth * 3 / 2));
        setSpacing(Tokens::px("sp-2"));
    } else {
        setViewMode(QListView::ListMode);
        setFlow(QListView::TopToBottom);
        setWrapping(false);
        setIconSize(QSize(Tokens::px("icon"), Tokens::px("icon")));
        setSpacing(0);
    }
    refill();
}

void PageList::setDocument(const Document &d)
{
    m_doc = d;
    refill();
}

int PageList::pageIdAt(int index) const
{
    const QListWidgetItem *it = item(index);
    return it ? it->data(Qt::UserRole + 1).toInt() : 0;
}

void PageList::refill()
{
    const QVector<Page> &current = m_doc.activeList();
    if (m_everFilled && m_shownMaster == m_doc.editingMaster
        && m_shownActive == m_doc.activePage && m_shownMode == m_mode
        && m_shownPages == current)
        return;
    m_shownPages = current;
    m_shownMaster = m_doc.editingMaster;
    m_shownActive = m_doc.activePage;
    m_shownMode = m_mode;
    m_everFilled = true;

    m_filling = true;
    clear();
    const QVector<Page> &pages = m_doc.activeList();
    for (int i = 0; i < pages.size(); ++i) {
        const Page &p = pages.at(i);
        auto *item = new QListWidgetItem(p.name, this);
        item->setData(Qt::UserRole + 1, p.id);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(m_doc.editingMaster
                                 ? tr("Master: %1").arg(p.name)
                                 : tr("%1 — %2 layer(s)").arg(p.name).arg(p.layers.size()));

        if (m_mode == Mode::Thumbnails && p.width > 0 && p.height > 0) {
            const int h = qMax(8, int(m_thumbWidth * p.height / p.width));
            QPixmap pm(m_thumbWidth, h);
            pm.fill(Qt::white);
            QPainter painter(&pm);
            painter.setRenderHint(QPainter::Antialiasing, true);
            // The same scene walk the canvas uses, at a different scale.
            Scene::paintPage(&painter, m_doc, p, Geom::scale(m_thumbWidth / p.width, h / p.height));
            // The page edge, or a white page on a light panel is invisible and
            // an empty page looks like a missing thumbnail.
            painter.setRenderHint(QPainter::Antialiasing, false);
            painter.setPen(Tokens::colour(QStringLiteral("border")));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(0.5, 0.5, m_thumbWidth - 1, h - 1));
            painter.end();
            item->setIcon(QIcon(pm));
        } else {
            item->setIcon(Icons::exists(QStringLiteral("panel-pages"))
                                  ? Icons::icon(QStringLiteral("panel-pages"))
                                  : QIcon());
        }
        if (i == m_doc.activePage)
            setCurrentItem(item);
    }
    m_filling = false;
}

// ----------------------------------------------------------- style grid ---

StyleGrid::StyleGrid(int cell, QWidget *parent)
    : QListWidget(parent)
    , m_cell(qBound(24, cell, 96))
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setIconSize(QSize(m_cell, m_cell));
    setGridSize(QSize(m_cell + 10, m_cell + 10));
    setSpacing(2);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMinimumHeight(m_cell * 2 + 16);
    setWordWrap(false);

    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const int row = this->row(item);
        if (const Style *s = styleAt(row))
            Q_EMIT styleChosen(*s);
    });
}

const Style *StyleGrid::styleAt(int index) const
{
    if (index < 0 || index >= m_styles.size())
        return nullptr;
    return &m_styles.at(index);
}

void StyleGrid::setStyles(const QVector<Style> &styles)
{
    // Rendering a gallery means running every style's whole effect stack, so
    // an unchanged list is left alone — the same rule the page thumbnails
    // follow, and for the same reason: the panels sync on every document
    // change, including every frame of a drag.
    if (styles == m_shown && count() == styles.size())
        return;
    m_shown = styles;
    m_styles = styles;

    clear();
    for (const Style &s : styles) {
        auto *item = new QListWidgetItem(QString(), this);
        item->setToolTip(s.subcategory.isEmpty()
                                 ? s.name
                                 : QStringLiteral("%1 — %2").arg(s.name, s.subcategory));
        item->setData(Qt::UserRole, s.name);

        const qreal dpr = devicePixelRatioF();
        QPixmap pm(QSize(m_cell, m_cell) * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            // Inset by a quarter, so a style whose whole point is what it does
            // outside the shape — a glow, a shadow, a reflection — has room to
            // show it rather than being clipped at the thumbnail edge.
            const qreal inset = m_cell * 0.22;
            const Node preview = Styles::previewNode(
                    s, QSizeF(m_cell - inset * 2, (m_cell - inset * 2) * 0.72));
            Scene::paintNode(&p, preview,
                             Geom::translate(inset, m_cell / 2.0 - (m_cell - inset * 2) * 0.36));
        }
        item->setIcon(QIcon(pm));
    }
}

// --------------------------------------------------------- stencil grid ---

StencilGrid::StencilGrid(int cell, QWidget *parent)
    : QListWidget(parent)
    , m_cell(qBound(24, cell, 96))
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setIconSize(QSize(m_cell, m_cell));
    setGridSize(QSize(m_cell + 10, m_cell + 10));
    setSpacing(2);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMinimumHeight(m_cell * 2 + 16);
    setWordWrap(false);

    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (const Doc::StencilDef *s = stencilAt(row(item)))
            Q_EMIT stencilChosen(*s);
    });
}

const Doc::StencilDef *StencilGrid::stencilAt(int index) const
{
    if (index < 0 || index >= m_stencils.size())
        return nullptr;
    return &m_stencils.at(index);
}

const Doc::StencilDef *StencilGrid::chosen() const
{
    return stencilAt(currentRow());
}

void StencilGrid::setStencils(const QVector<Doc::StencilDef> &stencils)
{
    // An unchanged list is left alone: the panels sync on every document
    // change, including every frame of a drag, and every thumbnail here is a
    // whole scene walk.
    if (stencils == m_shown && count() == stencils.size())
        return;
    m_shown = stencils;
    m_stencils = stencils;

    clear();
    for (const Doc::StencilDef &def : stencils) {
        auto *item = new QListWidgetItem(QString(), this);
        item->setToolTip(def.category.isEmpty()
                                 ? def.name
                                 : QStringLiteral("%1 — %2").arg(def.name, def.category));
        item->setData(Qt::UserRole, def.name);

        const qreal dpr = devicePixelRatioF();
        QPixmap pm(QSize(m_cell, m_cell) * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        {
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            // Drawn by the same scene walk as the canvas, so a thumbnail
            // cannot disagree with the stencil it puts on the page.
            Doc::Node n = Stencils::nodeFor(def, m_cell - 6);
            const QRectF box = Geom::mapRect(n.t, n.localBounds());
            Scene::paintNode(&p, n,
                             Geom::translate(3 - box.x(),
                                             (m_cell - box.height()) / 2.0 - box.y()));
        }
        item->setIcon(QIcon(pm));
    }
}

// --------------------------------------------------------- design gallery ---

const char *DesignGrid::designMime()
{
    return "application/x-graphicartist-design";
}

const char *DesignGrid::selectionMime()
{
    return "application/x-graphicartist-selection";
}

DesignGrid::DesignGrid(int cell, QWidget *parent)
    : QListWidget(parent)
    , m_cell(qBound(32, cell, 96))
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setIconSize(QSize(m_cell, m_cell));
    // Taller than it is wide, and wider than the icon: the cell has to hold
    // the name under the thumbnail, which the spec asks for by name.
    setGridSize(QSize(m_cell + 22, m_cell + 26));
    setSpacing(2);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMinimumHeight(m_cell + 40);
    setWordWrap(true);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(false);
    setDragDropMode(QAbstractItemView::DragDrop);
    // **And the viewport as well**, which is not the same call and is not
    // implied by either of the two above. A QAbstractScrollArea copies
    // `acceptDrops()` onto its viewport when the viewport is *created* — which
    // is before this constructor body runs — so a view that turns drops on
    // afterwards has a viewport that still refuses them, and the viewport is
    // the widget a drag actually lands on. One line, and without it this grid
    // is a drop target that never hears a drop (FORMATS §36.2).
    viewport()->setAcceptDrops(true);

    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (const Doc::DesignDef *def = designAt(row(item)))
            Q_EMIT designChosen(*def);
    });
}

const Doc::DesignDef *DesignGrid::designAt(int index) const
{
    if (index < 0 || index >= m_designs.size())
        return nullptr;
    return &m_designs.at(index);
}

const Doc::DesignDef *DesignGrid::chosen() const
{
    return designAt(currentRow());
}

QPixmap DesignGrid::thumbnail(const Doc::DesignDef &def, int cell, qreal dpr)
{
    QPixmap pm(QSize(cell, cell) * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Drawn by the same scene walk as the canvas, so a thumbnail cannot
    // disagree with the design it puts on the page.
    const Doc::Node n = Gallery::nodeFor(def, QPointF(cell / 2.0, cell / 2.0), cell - 8);
    Scene::paintNode(&p, n, QTransform());
    return pm;
}

void DesignGrid::setDesigns(const QVector<Doc::DesignDef> &designs)
{
    // An unchanged list is left alone, for the reason StencilGrid gives: the
    // panels sync on every document change and every thumbnail is a scene walk.
    if (designs == m_shown && count() == designs.size())
        return;
    m_shown = designs;
    m_designs = designs;

    clear();
    for (const Doc::DesignDef &def : designs) {
        auto *item = new QListWidgetItem(def.name, this);
        item->setToolTip(QStringLiteral("%1 — %2 ▸ %3")
                                 .arg(def.name, def.folder, def.category));
        item->setData(Qt::UserRole, def.name);
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom);
        item->setIcon(QIcon(thumbnail(def, m_cell, devicePixelRatioF())));
    }
}

void DesignGrid::startDrag(Qt::DropActions supported)
{
    Q_UNUSED(supported);
    const Doc::DesignDef *def = chosen();
    if (!def)
        return;
    auto *data = new QMimeData;
    // The name, and nothing else. The canvas resolves it against the library
    // and the document, which is the same lookup a file's stroke does for its
    // brush — so a drag cannot carry artwork that disagrees with the gallery.
    data->setData(QLatin1String(designMime()), def->name.toUtf8());
    data->setText(def->name);

    auto *drag = new QDrag(this);
    drag->setMimeData(data);
    const qreal dpr = devicePixelRatioF();
    drag->setPixmap(thumbnail(*def, m_cell, dpr));
    drag->setHotSpot(QPoint(m_cell / 2, m_cell / 2));
    drag->exec(Qt::CopyAction);
}

void DesignGrid::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasFormat(QLatin1String(selectionMime())))
        e->acceptProposedAction();
    else
        e->ignore();
}

void DesignGrid::dragMoveEvent(QDragMoveEvent *e)
{
    // Overridden as well as dragEnterEvent because QAbstractItemView's own
    // dragMoveEvent decides whether the drop is on an *item* and would refuse
    // one that lands in the empty space below the last thumbnail — which, in a
    // gallery you are adding to, is most of the panel.
    if (e->mimeData()->hasFormat(QLatin1String(selectionMime())))
        e->acceptProposedAction();
    else
        e->ignore();
}

void DesignGrid::dropEvent(QDropEvent *e)
{
    if (!e->mimeData()->hasFormat(QLatin1String(selectionMime()))) {
        e->ignore();
        return;
    }
    e->acceptProposedAction();
    Q_EMIT objectDropped();
}

// ----------------------------------------------------------- brush gallery ---

BrushGrid::BrushGrid(int cell, QWidget *parent)
    : QListWidget(parent)
    , m_cell(qBound(24, cell, 96))
{
    setViewMode(QListView::IconMode);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setIconSize(QSize(m_cell, m_cell));
    setGridSize(QSize(m_cell + 10, m_cell + 10));
    setSpacing(2);
    setUniformItemSizes(true);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setMinimumHeight(m_cell * 2 + 16);
    setWordWrap(false);

    // g. 56's right-click, which the panel fills in: Add Stroke Brush…, Add
    // Spray… and Edit… are commands about the *gallery*, so they belong on it
    // rather than on buttons the spec's four controls leave no room for
    // (FORMATS §30.12).
    setContextMenuPolicy(Qt::CustomContextMenu);

    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (const Doc::BrushDef *b = brushAt(row(item)))
            Q_EMIT brushChosen(*b);
    });
    // The double-click is read in `mouseDoubleClickEvent` below rather than
    // taken from `itemDoubleClicked`; the override says why.
}

void BrushGrid::mouseDoubleClickEvent(QMouseEvent *event)
{
    // **Not** `itemDoubleClicked`, and this cost a test to find. A double-click
    // necessarily begins with a single one, that single click applies the
    // brush, and the panel rebuilds the gallery to show it as selected — which
    // recreates the items and so invalidates `QAbstractItemView`'s own
    // `pressedIndex`. That index is exactly what the base class compares before
    // it will emit a double click, so the signal never arrived for the one
    // gesture that matters most: a double-click on a brush that was *not*
    // already the current one. The brush was merely selected and the editor
    // never opened, which on a second attempt would then work — the worst shape
    // a bug can take.
    //
    // The item under the cursor needs none of that bookkeeping to find.
    if (const QModelIndex at = indexAt(event->position().toPoint()); at.isValid()) {
        if (const Doc::BrushDef *b = brushAt(at.row())) {
            Q_EMIT brushEditRequested(*b);
            return;
        }
    }
    QListWidget::mouseDoubleClickEvent(event);
}

const Doc::BrushDef *BrushGrid::brushAt(int index) const
{
    if (index < 0 || index >= m_brushes.size())
        return nullptr;
    return &m_brushes.at(index);
}

const Doc::BrushDef *BrushGrid::chosen() const
{
    return brushAt(currentRow());
}

void BrushGrid::select(const QString &name)
{
    for (int i = 0; i < m_brushes.size(); ++i) {
        if (m_brushes.at(i).name == name) {
            setCurrentRow(i);
            return;
        }
    }
}

QPixmap BrushGrid::thumbnail(const Doc::BrushDef &b, int cell, qreal dpr, const Doc::Document *d)
{
    const qreal ratio = dpr > 0 ? dpr : 1.0;
    QPixmap pm(QSize(cell, cell) * ratio);
    pm.setDevicePixelRatio(ratio);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Painted by the engine rather than filled here, because a photo brush's
    // preview is not a path: a cell that drew only `preview()`'s outline would
    // show all six of them as the same grey ribbon (FORMATS §30.10).
    //
    // The ink is the theme's `text`, because the cell is transparent and what
    // shows through it is the view's `surface-field`. It was a fixed
    // `#1b2026` — Light's `text`, so Light looks exactly as it did — which in
    // Dark is near-black on `#1f242a` and left the gallery all but empty
    // (JAN-1011).
    Brushes::paintPreview(&p, b, cell, cell, inkColour(), ratio, d);
    return pm;
}

QColor BrushGrid::inkColour()
{
    return Tokens::colour(QStringLiteral("text"));
}

void BrushGrid::changeEvent(QEvent *event)
{
    QListWidget::changeEvent(event);
    // A theme change re-sets the stylesheet, which re-polishes every widget —
    // that is the StyleChange; a desktop's new scheme under Follow desktop is
    // the PaletteChange. Either can move `text`, and the cells keep the ink
    // they were painted with, so the panel is asked to paint them again: it is
    // the one holding the document a My Brushes cell needs.
    if ((event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        && count() > 0 && m_ink != inkColour())
        Q_EMIT inkChanged();
}

void BrushGrid::setBrushes(const QVector<Doc::BrushDef> &brushes, const Doc::Document *d)
{
    // An unchanged list is left alone: the panels sync on every document
    // change, including every frame of a drag, and every thumbnail here is a
    // whole stroke built stamp by stamp. Unless the ink has moved, which is a
    // theme change and leaves every cell painted in the old one.
    if (brushes == m_brushes && count() == brushes.size() && m_ink == inkColour())
        return;
    m_ink = inkColour();
    const QString was = currentRow() >= 0 && currentRow() < m_brushes.size()
            ? m_brushes.at(currentRow()).name
            : QString();
    m_brushes = brushes;

    clear();
    for (const Doc::BrushDef &b : brushes) {
        auto *item = new QListWidgetItem(QString(), this);
        item->setToolTip(b.category.isEmpty() ? b.name
                                              : QStringLiteral("%1 — %2").arg(b.name, b.category));
        item->setData(Qt::UserRole, b.name);
        item->setIcon(QIcon(thumbnail(b, m_cell, devicePixelRatioF(), d)));
    }
    if (!was.isEmpty())
        select(was);
}

// -------------------------------------------------------- pressure chart ---

namespace {

/** The chart's plot area. Padded enough that a sample sitting at 0 or at 1 has
 *  its whole handle inside the widget — a handle half outside is one you
 *  cannot grab. */
QRectF plotBox(const QRect &r)
{
    return QRectF(r).adjusted(9, 9, -9, -9);
}

} // namespace

PressureCurve::PressureCurve(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pressureCurve"));
    setMinimumSize(96, 72);
    setCursor(Qt::CrossCursor);
}

void PressureCurve::setProfile(const PressureDef &p)
{
    m_profile = p;
    update();
}

QPointF PressureCurve::widgetAt(int index) const
{
    const QRectF box = plotBox(rect());
    const int n = int(m_profile.samples.size());
    if (n < 1 || box.isEmpty())
        return QPointF(-1, -1);
    const qreal x = n == 1 ? box.center().x()
                           : box.left() + box.width() * index / (n - 1);
    return QPointF(x, box.bottom() - box.height() * qBound(0.0, m_profile.samples.at(index), 1.0));
}

int PressureCurve::sampleNear(QPointF pos) const
{
    int best = -1;
    qreal nearest = 12; // within a finger of the handle, in px
    for (int i = 0; i < m_profile.samples.size(); ++i) {
        const qreal d = QLineF(pos, widgetAt(i)).length();
        if (d < nearest) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

void PressureCurve::dragSample(int index, qreal value)
{
    if (index < 0 || index >= m_profile.samples.size())
        return;
    m_profile.samples[index] = qBound(0.0, value, 1.0);
    update();
    Q_EMIT changed(m_profile);
}

void PressureCurve::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = plotBox(rect());

    p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
    p.setPen(QPen(Tokens::colour(QStringLiteral("border")), 1));
    p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setPen(QPen(Tokens::colour(QStringLiteral("grid")), 1, Qt::DotLine));
    for (int i = 1; i < 4; ++i) {
        const qreal y = box.top() + box.height() * i / 4;
        p.drawLine(QPointF(box.left(), y), QPointF(box.right(), y));
    }

    if (m_profile.samples.size() < 2)
        return;

    // The ink the profile makes, drawn through the library's own preview so the
    // chart and the drop-down's rows cannot disagree about what a curve means.
    p.setPen(Qt::NoPen);
    p.setBrush(Tokens::colour(QStringLiteral("text-muted")));
    p.save();
    p.translate(box.topLeft());
    p.drawPath(Pressure::preview(m_profile, box.width(), box.height()));
    p.restore();

    QPainterPath line(widgetAt(0));
    for (int i = 1; i < m_profile.samples.size(); ++i)
        line.lineTo(widgetAt(i));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Tokens::colour(QStringLiteral("accent")), 2));
    p.drawPath(line);

    p.setPen(QPen(Tokens::colour(QStringLiteral("handle-stroke")), 1));
    p.setBrush(Tokens::colour(QStringLiteral("handle-fill")));
    for (int i = 0; i < m_profile.samples.size(); ++i)
        p.drawEllipse(widgetAt(i), 4, 4);
}

void PressureCurve::mousePressEvent(QMouseEvent *e)
{
    m_dragging = sampleNear(e->position());
    if (m_dragging >= 0)
        mouseMoveEvent(e);
}

void PressureCurve::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging < 0)
        return;
    const QRectF box = plotBox(rect());
    if (box.height() <= 0)
        return;
    // Only the height moves. A sample's position *along* the stroke is its
    // index, so dragging one sideways would mean resampling the curve — a
    // different operation, and not one g. 59's chart offers.
    dragSample(m_dragging, (box.bottom() - e->position().y()) / box.height());
}

void PressureCurve::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = -1;
}

// ------------------------------------------------------------ anchor pad ---

AnchorPad::AnchorPad(QWidget *parent)
    : QWidget(parent)
{
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(1);
    static const char *names[] = {"top left",   "top",    "top right",
                                  "left",       "centre", "right",
                                  "bottom left", "bottom", "bottom right"};
    const int side = Tokens::px("ctl-h") - 8;
    // Fixed, not merely preferred: in a panel's vertical layout a 3x3 grid with
    // no minimum collapses to its first row, which is what this did.
    setFixedSize(side * 3 + 2, side * 3 + 2);
    for (int i = 0; i < 9; ++i) {
        auto *b = new QToolButton(this);
        b->setCheckable(true);
        b->setFixedSize(side, side);
        b->setToolTip(tr("Anchor: %1").arg(QString::fromUtf8(names[i])));
        b->setProperty("anchorIndex", i);
        // The buttons stay invisible and the pad paints the state. Nine flat
        // tool buttons draw nothing at all when they are not checked, which is
        // a 3x3 grid that looks like one square.
        b->setStyleSheet(QStringLiteral("QToolButton { border: none; background: transparent; }"));
        grid->addWidget(b, i / 3, i % 3);
        connect(b, &QAbstractButton::clicked, this, [this, i] { setAnchor(i); });
        m_cells.push_back(b);
    }
    setAnchor(0);
}

void AnchorPad::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal cw = box.width() / 3;
    const qreal ch = box.height() / 3;

    p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
    p.setPen(Qt::NoPen);
    p.setBrush(Tokens::colour(QStringLiteral("accent")));
    p.drawRect(QRectF(box.left() + (m_anchor % 3) * cw, box.top() + (m_anchor / 3) * ch, cw, ch));

    p.setBrush(Qt::NoBrush);
    p.setPen(Tokens::colour(QStringLiteral("border")));
    for (int i = 1; i < 3; ++i) {
        p.drawLine(QPointF(box.left() + i * cw, box.top()),
                   QPointF(box.left() + i * cw, box.bottom()));
        p.drawLine(QPointF(box.left(), box.top() + i * ch),
                   QPointF(box.right(), box.top() + i * ch));
    }
    p.drawRect(box);
}

void AnchorPad::setAnchor(int index)
{
    const int want = qBound(0, index, 8);
    const bool changed = want != m_anchor;
    m_anchor = want;
    for (int i = 0; i < m_cells.size(); ++i)
        m_cells.at(i)->setChecked(i == m_anchor);
    update();
    if (changed)
        Q_EMIT anchorChanged(m_anchor);
}
