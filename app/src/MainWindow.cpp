#include "MainWindow.h"

#include "CanvasView.h"
#include "ContextBar.h"
#include "Controls.h"
#include "IconLoader.h"
#include "Panels.h"
#include "StudioDock.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "doc/Editor.h"
#include "doc/Shapes.h"
#include "io/Jai.h"
#include "io/Svg.h"

#include <QAbstractButton>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPolygonF>
#include <QSet>
#include <QShortcut>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <functional>

using namespace Doc;

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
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

QVector<UiSpec::MenuItem> items(const QStringList &labels)
{
    QVector<UiSpec::MenuItem> out;
    for (const QString &l : labels)
        out.push_back({QStringLiteral("item"), l, l, {}, {}});
    return out;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    m_editor = new Editor(this);

    setMinimumSize(tk("win-min-w"), tk("win-min-h"));

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("chrome"));
    auto *v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    v->addWidget(buildStandardToolbar());
    v->addWidget(Controls::separator(Qt::Horizontal, central));

    m_contextToolbar = new ContextBar(central);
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

    // The Studio panels get their behaviour as they are built, because they are
    // built lazily — there is no one moment at startup to do it in.
    m_panels = new Panels(m_editor, m_canvas, m_studio, this);
    m_panels->onHint = [this](const QString &text) { setHint(text); };
    m_panels->onSelectTool = [this](const QString &id) { selectTool(id); };
    m_studio->onPanelBuilt = [this](const QString &name, QWidget *body) {
        m_panels->wire(name, body);
    };
    // Each group's default tab was built inside the dock's own constructor,
    // before the callback above existed, so those have to be caught up.
    m_studio->announceBuiltPanels();

    // After the widgets exist: the View menu toggles them and the Studio
    // submenu is "one item per panel" (§10.1), which needs the dock built.
    buildMenus();
    wireMenus();
    wireStandardToolbar(); // after wireMenus: the buttons trigger the actions
    selectTool(QStringLiteral("pointer"));

    connect(m_editor, &Editor::changed, this, [this] {
        updateStatus();
        updateTitle();
        syncPointerGeometry();
        m_panels->sync();
    });
    connect(m_editor, &Editor::selectionChanged, this, [this] {
        // The Pointer tool's row is selection-dependent (§7.1), so the context
        // toolbar has to be rebuilt when the selection comes and goes.
        if (m_tool == QLatin1String("pointer"))
            rebuildContextToolbar(QStringLiteral("pointer"));
        updateStatus();
        m_panels->sync();
    });
    updateTitle();
    updateStatus();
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

    // Submenus the spec describes as a rule rather than a list.
    const QHash<QString, QVector<UiSpec::MenuItem>> generated = {
        {QStringLiteral("align-objects"),
         items({QStringLiteral("Left"), QStringLiteral("Centre"), QStringLiteral("Right"),
                QStringLiteral("Top"), QStringLiteral("Middle"), QStringLiteral("Bottom")})},
        {QStringLiteral("distribute"),
         items({QStringLiteral("Horizontally"), QStringLiteral("Vertically")})},
        {QStringLiteral("measurement-units"),
         items({QStringLiteral("Millimetres"), QStringLiteral("Centimetres"),
                QStringLiteral("Inches"), QStringLiteral("Points"), QStringLiteral("Pixels")})},
        {QStringLiteral("zoom"),
         items({QStringLiteral("25%"), QStringLiteral("50%"), QStringLiteral("75%"),
                QStringLiteral("100%"), QStringLiteral("200%"), QStringLiteral("400%"),
                QStringLiteral("800%")})},
    };

    for (const UiSpec::Menu &m : UiSpec::menus()) {
        QMenu *menu = menuBar()->addMenu(withAccelerator(m.label, taken));

        const auto addItems = [&](QMenu *into, const QVector<UiSpec::MenuItem> &list,
                                  const QString &prefix, auto &&self) -> void {
            for (const UiSpec::MenuItem &item : list) {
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
                    } else if (generated.contains(item.id)) {
                        members = generated.value(item.id);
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
                m_actions.insert(path, a);
            }
        };
        addItems(menu, m.items, m.label, addItems);
    }
}

void MainWindow::wireMenus()
{
    // Paths, not indexes: an item that moves in the spec keeps its handler, and
    // a path that stops existing is reported rather than silently unwired.
    struct Binding
    {
        const char *path;
        QKeySequence shortcut;
        std::function<void()> run;
    };

    Editor *ed = m_editor;
    const auto fileFilterJai = QStringLiteral("just a… ILLUSTRATION (*.jai)");

    const QVector<Binding> bindings = {
        // ------------------------------------------------------------ file ---
        {"File ▸ New ▸ Drawing", QKeySequence::New, [this] { newDocument(); }},
        {"File ▸ Open…", QKeySequence::Open,
         [this, fileFilterJai] {
             if (!confirmDiscard())
                 return;
             const QString p = QFileDialog::getOpenFileName(this, tr("Open"), QString(),
                                                            fileFilterJai);
             if (!p.isEmpty())
                 openFile(p);
         }},
        {"File ▸ Save", QKeySequence::Save,
         [this, fileFilterJai] {
             QString p = m_editor->path();
             if (p.isEmpty())
                 p = QFileDialog::getSaveFileName(this, tr("Save"), QStringLiteral("untitled.jai"),
                                                  fileFilterJai);
             if (!p.isEmpty())
                 saveTo(p);
         }},
        {"File ▸ Save As…", QKeySequence::SaveAs,
         [this, fileFilterJai] {
             const QString p = QFileDialog::getSaveFileName(
                     this, tr("Save As"),
                     m_editor->path().isEmpty() ? QStringLiteral("untitled.jai") : m_editor->path(),
                     fileFilterJai);
             if (!p.isEmpty())
                 saveTo(p);
         }},
        {"File ▸ Close", QKeySequence::Close, [this] { newDocument(); }},
        {"File ▸ Import ▸ SVG", {},
         [this] {
             const QString p = QFileDialog::getOpenFileName(this, tr("Import SVG"), QString(),
                                                            QStringLiteral("SVG (*.svg)"));
             if (!p.isEmpty())
                 importSvg(p);
         }},
        {"File ▸ Export ▸ Picture…", {},
         [this] {
             const QString p = QFileDialog::getSaveFileName(
                     this, tr("Export Picture"), QStringLiteral("untitled.png"),
                     QStringLiteral("PNG (*.png);;SVG (*.svg)"));
             if (p.isEmpty())
                 return;
             if (p.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive))
                 exportSvg(p);
             else
                 exportPng(p, 300);
         }},
        {"File ▸ Exit", QKeySequence::Quit, [this] { close(); }},

        // ------------------------------------------------------------ edit ---
        {"Edit ▸ Undo", QKeySequence::Undo, [ed] { ed->undoStack()->undo(); }},
        {"Edit ▸ Redo", QKeySequence::Redo, [ed] { ed->undoStack()->redo(); }},
        {"Edit ▸ Cut", QKeySequence::Cut, [ed] { ed->cutSelection(); }},
        {"Edit ▸ Copy", QKeySequence::Copy, [ed] { ed->copySelection(); }},
        {"Edit ▸ Paste", QKeySequence::Paste, [ed] { ed->paste(); }},
        {"Edit ▸ Paste in Place", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V),
         [ed] { ed->pasteInPlace(); }},
        {"Edit ▸ Paste Format", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E),
         [this, ed] {
             if (!ed->canPaste())
                 setHint(tr("Paste Format — nothing has been copied"));
             else if (ed->selection().isEmpty())
                 setHint(tr("Paste Format — select what to apply it to"));
             else
                 ed->pasteFormat();
         }},
        {"Edit ▸ Delete", QKeySequence::Delete, [ed] { ed->deleteSelection(); }},
        {"Edit ▸ Select All", QKeySequence::SelectAll, [ed] { ed->selectAll(); }},
        {"Edit ▸ Deselect", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A),
         [ed] { ed->clearSelection(); }},
        {"Edit ▸ Invert Selection", {},
         [ed] {
             QVector<int> next;
             const Page *p = ed->doc().page();
             if (!p)
                 return;
             for (const Layer &l : p->layers) {
                 for (const Node &n : l.children) {
                     if (!ed->isSelected(n.id))
                         next.push_back(n.id);
                 }
             }
             ed->setSelection(next);
         }},

        // ------------------------------------------------------------ view ---
        {"View ▸ Zoom In", QKeySequence::ZoomIn,
         [this] { m_canvas->zoomBy(1.25, QPointF(m_canvas->width() / 2.0,
                                                 m_canvas->height() / 2.0)); }},
        {"View ▸ Zoom Out", QKeySequence::ZoomOut,
         [this] { m_canvas->zoomBy(0.8, QPointF(m_canvas->width() / 2.0,
                                                m_canvas->height() / 2.0)); }},
        {"View ▸ Zoom to Selection", {}, [this] { m_canvas->fitSelection(); }},
        {"View ▸ Fit Page", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P),
         [this] { m_canvas->fitPage(); }},
        {"View ▸ Fit Width", {}, [this] { m_canvas->fitWidth(); }},
        {"View ▸ Actual Size", QKeySequence(Qt::CTRL | Qt::Key_1),
         [this] { m_canvas->setZoom(1.0); }},

        // --------------------------------------------------------- arrange ---
        {"Arrange ▸ Bring to Front", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Up),
         [ed] { ed->reorderSelection(Editor::Order::Front); }},
        {"Arrange ▸ Forward One", QKeySequence(Qt::CTRL | Qt::Key_Up),
         [ed] { ed->reorderSelection(Editor::Order::Forward); }},
        {"Arrange ▸ Back One", QKeySequence(Qt::CTRL | Qt::Key_Down),
         [ed] { ed->reorderSelection(Editor::Order::Backward); }},
        {"Arrange ▸ Send to Back", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Down),
         [ed] { ed->reorderSelection(Editor::Order::Back); }},
        {"Arrange ▸ Group", QKeySequence(Qt::CTRL | Qt::Key_G), [ed] { ed->groupSelection(); }},
        {"Arrange ▸ Ungroup", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G),
         [ed] { ed->ungroupSelection(); }},
        {"Arrange ▸ Align Objects ▸ Left", {},
         [ed] { ed->alignSelection(Editor::Align::Left); }},
        {"Arrange ▸ Align Objects ▸ Centre", {},
         [ed] { ed->alignSelection(Editor::Align::HCentre); }},
        {"Arrange ▸ Align Objects ▸ Right", {},
         [ed] { ed->alignSelection(Editor::Align::Right); }},
        {"Arrange ▸ Align Objects ▸ Top", {}, [ed] { ed->alignSelection(Editor::Align::Top); }},
        {"Arrange ▸ Align Objects ▸ Middle", {},
         [ed] { ed->alignSelection(Editor::Align::VCentre); }},
        {"Arrange ▸ Align Objects ▸ Bottom", {},
         [ed] { ed->alignSelection(Editor::Align::Bottom); }},
        {"Arrange ▸ Distribute ▸ Horizontally", {}, [ed] { ed->distributeSelection(true); }},
        {"Arrange ▸ Distribute ▸ Vertically", {}, [ed] { ed->distributeSelection(false); }},
        {"Arrange ▸ Rotate ▸ 90° left", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(-90), QStringLiteral("Rotate 90° left")); }},
        {"Arrange ▸ Rotate ▸ 90° right", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(90), QStringLiteral("Rotate 90° right")); }},
        {"Arrange ▸ Rotate ▸ 180°", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(180), QStringLiteral("Rotate 180°")); }},
        {"Arrange ▸ Rotate ▸ 30°", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(30), QStringLiteral("Rotate 30°")); }},
        {"Arrange ▸ Rotate ▸ 45°", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(45), QStringLiteral("Rotate 45°")); }},
        {"Arrange ▸ Rotate ▸ 60°", {},
         [ed] { ed->transformAboutCentre(Geom::rotate(60), QStringLiteral("Rotate 60°")); }},
        {"Arrange ▸ Flip ▸ Horizontal", {},
         [ed] { ed->transformAboutCentre(Geom::scale(-1, 1), QStringLiteral("Flip Horizontal")); }},
        {"Arrange ▸ Flip ▸ Vertical", {},
         [ed] { ed->transformAboutCentre(Geom::scale(1, -1), QStringLiteral("Flip Vertical")); }},

        {"Arrange ▸ Join ▸ Add", {}, [ed] { ed->booleanSelection(Editor::Boolean::Unite); }},
        {"Arrange ▸ Join ▸ Subtract", {},
         [ed] { ed->booleanSelection(Editor::Boolean::Subtract); }},
        {"Arrange ▸ Join ▸ Intersect", {},
         [ed] { ed->booleanSelection(Editor::Boolean::Intersect); }},
        {"Arrange ▸ Join ▸ Exclude", {},
         [ed] { ed->booleanSelection(Editor::Boolean::Exclude); }},
        {"Arrange ▸ Join ▸ Divide", {}, [ed] { ed->booleanSelection(Editor::Boolean::Divide); }},
        {"Arrange ▸ Combine", QKeySequence(Qt::CTRL | Qt::Key_K), [ed] { ed->combineSelection(); }},
        {"Arrange ▸ Split", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K),
         [ed] { ed->splitSelection(); }},
        {"Arrange ▸ Lock", {}, [ed] { ed->setSelectionLocked(true); }},
        {"Arrange ▸ Unlock All", {}, [ed] { ed->unlockAll(); }},
        // No shortcut: Return is how a spin box commits, and a window-level
        // shortcut would take it before the field ever sees it.
        {"Arrange ▸ Enter Group", {},
         [this, ed] {
             if (ed->enterGroup())
                 setHint(tr("Entered the group — clicking now selects inside it; "
                            "click outside to leave"));
             else
                 setHint(tr("Enter Group — select a single group first"));
         }},
        {"Arrange ▸ Move to Layer…", {}, [this] { moveSelectionToLayer(); }},

        // ---------------------------------------------------------- insert ---
        {"Insert ▸ Layer", {},
         [this, ed] {
             ed->addLayer();
             const Layer *l = ed->doc().layer();
             setHint(l ? tr("Added layer \"%1\" — new objects land on it").arg(l->name)
                       : tr("Added a layer"));
         }},
        {"Insert ▸ Page ▸ Insert After", {}, [ed] { ed->addPage(); }},
        {"Insert ▸ Page ▸ Insert Before", {},
         [ed] {
             // Insert after, then swap: one page-insert code path, and the
             // "matches the page you are on" rule stays in one place.
             const int id = ed->addPage();
             ed->movePage(id, -1);
         }},
        {"Insert ▸ Page ▸ Duplicate", {},
         [ed] {
             if (const Page *p = ed->doc().page())
                 ed->duplicatePage(p->id);
         }},
        {"Insert ▸ Page ▸ Delete", {},
         [this, ed] {
             if (ed->doc().activeList().size() < 2) {
                 setHint(tr("Delete Page — a document keeps at least one page"));
                 return;
             }
             if (const Page *p = ed->doc().page()) {
                 if (ed->doc().editingMaster)
                     ed->deleteMaster(p->id);
                 else
                     ed->deletePage(p->id);
             }
         }},
        {"Insert ▸ Master Page ▸ New", {},
         [this, ed] {
             ed->addMaster();
             setHint(tr("Added a master page — the Pages panel assigns it"));
         }},
        {"Insert ▸ Master Page ▸ Delete", {},
         [this, ed] {
             if (ed->doc().masters.isEmpty()) {
                 setHint(tr("Delete Master Page — there are none"));
                 return;
             }
             const int id = ed->doc().editingMaster && ed->doc().page()
                     ? ed->doc().page()->id
                     : ed->doc().masters.last().id;
             ed->deleteMaster(id);
         }},
        {"Insert ▸ Master Page ▸ Edit Masters", {},
         [this, ed] {
             if (ed->doc().masters.isEmpty())
                 ed->addMaster();
             ed->setEditingMaster(!ed->doc().editingMaster);
             setHint(ed->doc().editingMaster ? tr("Editing master pages")
                                             : tr("Editing pages"));
         }},

        // ---------------------------------------------------------- format ---
        {"Format ▸ Fill…", {}, [this] { chooseFillColour(); }},
        {"Format ▸ Line…", {}, [this] { chooseLineColour(); }},
        {"Format ▸ Convert to Curves", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Q),
         [this] {
             const int n = m_editor->convertSelectionToCurves();
             setHint(n ? tr("Convert to Curves — %1 object(s) are now editable curves").arg(n)
                       : tr("Convert to Curves — nothing to convert"));
         }},

        // ----------------------------------------------------------- tools ---
        {"Tools ▸ Measurement Units ▸ Millimetres", {},
         [ed] { ed->setUnits(Geom::Unit::Mm); }},
        {"Tools ▸ Measurement Units ▸ Centimetres", {},
         [ed] { ed->setUnits(Geom::Unit::Cm); }},
        {"Tools ▸ Measurement Units ▸ Inches", {}, [ed] { ed->setUnits(Geom::Unit::In); }},
        {"Tools ▸ Measurement Units ▸ Points", {}, [ed] { ed->setUnits(Geom::Unit::Pt); }},
        {"Tools ▸ Measurement Units ▸ Pixels", {}, [ed] { ed->setUnits(Geom::Unit::Px); }},

        // ------------------------------------------------------------ help ---
        {"Help ▸ About", {},
         [this] {
             QMessageBox::about(
                     this, tr("About"),
                     tr("<b>just a… ILLUSTRATION</b><br>A native vector drawing application.<br>"
                        "Qt %1 · C++17 · no web runtime.<br><br>"
                        "The window, the menus and all 32 context toolbars are generated from "
                        "docs/UI-SPEC.md.")
                             .arg(QLatin1String(qVersion())));
         }},
    };

    QStringList missing;
    for (const Binding &b : bindings) {
        QAction *a = m_actions.value(QString::fromUtf8(b.path));
        if (!a) {
            missing << QString::fromUtf8(b.path);
            continue;
        }
        a->disconnect();
        if (!b.shortcut.isEmpty())
            a->setShortcut(b.shortcut);
        const auto run = b.run;
        connect(a, &QAction::triggered, this, [run] { run(); });
    }
    if (!missing.isEmpty()) {
        // A handler whose menu path no longer exists is a bug in either the
        // spec or this list, and silence would hide it.
        qWarning("menu paths with a handler but no item: %s",
                 qPrintable(missing.join(QStringLiteral(", "))));
    }

    // Undo and Redo say what they will undo, and grey out when there is nothing.
    const auto syncUndo = [this] {
        QUndoStack *stack = m_editor->undoStack();
        if (QAction *a = m_actions.value(QStringLiteral("Edit ▸ Undo"))) {
            a->setEnabled(stack->canUndo());
            a->setText(stack->canUndo() ? tr("Undo %1").arg(stack->undoText()) : tr("Undo"));
        }
        if (QAction *a = m_actions.value(QStringLiteral("Edit ▸ Redo"))) {
            a->setEnabled(stack->canRedo());
            a->setText(stack->canRedo() ? tr("Redo %1").arg(stack->redoText()) : tr("Redo"));
        }
    };
    connect(m_editor->undoStack(), &QUndoStack::indexChanged, this, syncUndo);
    connect(m_editor->undoStack(), &QUndoStack::cleanChanged, this, [this] { updateTitle(); });
    syncUndo();

    // The checkable View items.
    struct Toggle
    {
        const char *path;
        bool initial;
        std::function<void(bool)> apply;
    };
    const QVector<Toggle> toggles = {
        {"View ▸ Grid", true, [this](bool on) { m_canvas->setShowGrid(on); }},
        {"View ▸ Margins", true, [this](bool on) { m_canvas->setShowMargins(on); }},
        {"View ▸ Guides", true, [this](bool on) { m_canvas->setShowGuides(on); }},
        {"View ▸ Rulers", true,
         [this](bool on) {
             m_hRuler->setVisible(on);
             m_vRuler->setVisible(on);
         }},
        {"View ▸ Hint Bar", true, [this](bool on) { m_hint->parentWidget()->setVisible(on); }},
        {"View ▸ Snap to Grid", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toGrid = on;
             m_editor->setSnap(s);
         }},
        {"View ▸ Snap to Guides", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toGuides = on;
             m_editor->setSnap(s);
         }},
        {"View ▸ Snap to Objects", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toObjects = on;
             m_editor->setSnap(s);
         }},
        {"View ▸ Dynamic Guides", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.enabled = on;
             m_editor->setSnap(s);
         }},
    };
    for (const Toggle &t : toggles) {
        QAction *a = m_actions.value(QString::fromUtf8(t.path));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        const auto apply = t.apply;
        const QString name = a->text();
        connect(a, &QAction::toggled, this, [this, apply, name](bool on) {
            apply(on);
            setHint(QStringLiteral("%1 — %2").arg(name, on ? QStringLiteral("on")
                                                           : QStringLiteral("off")));
        });
        a->setChecked(t.initial);
    }

    // The discrete zoom steps.
    for (const QString &label : {QStringLiteral("25%"), QStringLiteral("50%"),
                                 QStringLiteral("75%"), QStringLiteral("100%"),
                                 QStringLiteral("200%"), QStringLiteral("400%"),
                                 QStringLiteral("800%")}) {
        QAction *a = m_actions.value(QStringLiteral("View ▸ Zoom ▸ %1").arg(label));
        if (!a)
            continue;
        a->disconnect();
        const qreal z = label.chopped(1).toDouble() / 100.0;
        connect(a, &QAction::triggered, this, [this, z] { m_canvas->setZoom(z); });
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
            l->addWidget(Controls::contextSeparator(bar));
            continue;
        }
        QWidget *w = Controls::makeContext(c, bar);
        if (!c.shortcut.isEmpty())
            w->setToolTip(QStringLiteral("%1 (%2)").arg(c.label, c.shortcut));
        m_standardControls.insert(c.label, w);
        l->addWidget(w);
    }
    l->addStretch();
    return bar;
}

void MainWindow::wireStandardToolbar()
{
    // Every button here is a second way to reach a menu item, so it is wired to
    // the item rather than to a copy of its code: one behaviour, one place, and
    // the button inherits the item's enabled state for free.
    static const QVector<QPair<const char *, const char *>> toMenu = {
        {"New", "File ▸ New ▸ Drawing"},
        {"Open", "File ▸ Open…"},
        {"Save", "File ▸ Save"},
        {"Export", "File ▸ Export ▸ Picture…"},
        {"Cut", "Edit ▸ Cut"},
        {"Copy", "Edit ▸ Copy"},
        {"Paste", "Edit ▸ Paste"},
        {"Undo", "Edit ▸ Undo"},
        {"Redo", "Edit ▸ Redo"},
        {"Bring to Front", "Arrange ▸ Bring to Front"},
        {"Send to Back", "Arrange ▸ Send to Back"},
        {"Rotate Left 90°", "Arrange ▸ Rotate ▸ 90° left"},
        {"Rotate Right 90°", "Arrange ▸ Rotate ▸ 90° right"},
        {"Group", "Arrange ▸ Group"},
        {"Ungroup", "Arrange ▸ Ungroup"},
    };

    for (const auto &pair : toMenu) {
        QWidget *host = m_standardControls.value(QString::fromUtf8(pair.first));
        QAction *action = m_actions.value(QString::fromUtf8(pair.second));
        if (!host || !action)
            continue;
        // A `split` control is a button plus an arrow; only the button runs the
        // command, and the arrow keeps its own menu.
        QAbstractButton *b = host->findChild<QAbstractButton *>();
        if (!b && !(b = qobject_cast<QAbstractButton *>(host)))
            continue;
        connect(b, &QAbstractButton::clicked, action, &QAction::trigger);
        b->setEnabled(action->isEnabled());
        connect(action, &QAction::changed, b, [b, action] { b->setEnabled(action->isEnabled()); });
    }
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
    m_canvas = new CanvasView(m_editor, area);

    grid->addWidget(corner, 0, 0);
    grid->addWidget(m_hRuler, 0, 1);
    grid->addWidget(m_vRuler, 1, 0);
    grid->addWidget(m_canvas, 1, 1);
    grid->setRowStretch(1, 1);
    grid->setColumnStretch(1, 1);

    m_canvas->onResized = [this] { syncRulers(); };
    m_canvas->onHint = [this](const QString &text) { setHint(text); };
    m_canvas->onPointerMoved = [this](QPoint pos) {
        syncRulers();
        if (pos.x() < 0) {
            m_hRuler->setCursor(-1);
            m_vRuler->setCursor(-1);
            m_pointer->setText(QStringLiteral("—, —"));
            return;
        }
        m_hRuler->setCursor(pos.x());
        m_vRuler->setCursor(pos.y());

        const Geom::Unit u = m_editor->doc().units;
        const QPointF doc = m_canvas->viewport().screenToDoc(QPointF(pos));
        const int dp = Geom::unitPrecision(u);
        m_pointer->setText(QStringLiteral("%1, %2 %3")
                                   .arg(Geom::toUnit(doc.x(), u), 0, 'f', dp)
                                   .arg(Geom::toUnit(doc.y(), u), 0, 'f', dp)
                                   .arg(Geom::unitSuffix(u)));
    };
    connect(m_canvas, &CanvasView::zoomChanged, this, [this](qreal z) {
        if (m_zoomBox) {
            const QString text = QStringLiteral("%1%").arg(qRound(z * 100));
            if (m_zoomBox->currentText() != text)
                m_zoomBox->setCurrentText(text);
        }
        syncRulers();
    });
    return area;
}

void MainWindow::syncRulers()
{
    const Page *page = m_editor->doc().page();
    const Viewport &vp = m_canvas->viewport();
    const Geom::Unit u = m_editor->doc().units;
    m_hRuler->setViewport(vp.zoom, vp.origin.x(), u, page ? page->width : 0);
    m_vRuler->setViewport(vp.zoom, vp.origin.y(), u, page ? page->height : 0);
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
    m_pointer = new QLabel(QStringLiteral("—, —"), bar);
    m_pointer->setMinimumWidth(110);
    m_selection = new QLabel(bar);
    m_pageLabel = new QLabel(QStringLiteral("Page 1 of 1"), bar);
    auto *layer = new QLabel(QStringLiteral("Layer 1"), bar);

    m_zoomBox = new QComboBox(bar);
    m_zoomBox->setEditable(true);
    m_zoomBox->addItems({QStringLiteral("25%"), QStringLiteral("50%"), QStringLiteral("75%"),
                         QStringLiteral("100%"), QStringLiteral("200%"), QStringLiteral("400%"),
                         QStringLiteral("Fit page"), QStringLiteral("Fit width")});
    m_zoomBox->setCurrentText(QStringLiteral("Fit page"));
    m_zoomBox->setFixedSize(84, tk("ctl-h-sm"));
    connect(m_zoomBox, &QComboBox::activated, this, [this](int) {
        const QString text = m_zoomBox->currentText();
        if (text == QLatin1String("Fit page"))
            m_canvas->fitPage();
        else if (text == QLatin1String("Fit width"))
            m_canvas->fitWidth();
        else {
            const qreal pct = QString(text).remove(QLatin1Char('%')).toDouble();
            if (pct > 0)
                m_canvas->setZoom(pct / 100.0);
        }
    });

    l->addWidget(m_toolName);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_pointer);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_selection);
    l->addStretch();
    l->addWidget(layer);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_pageLabel);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_zoomBox);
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

QString MainWindow::selectionReadout() const
{
    return m_selection ? m_selection->text() : QString();
}

void MainWindow::updateStatus()
{
    if (!m_selection)
        return;
    const QVector<int> &sel = m_editor->selection();
    if (sel.isEmpty()) {
        const int count = m_editor->doc().page() ? allIds(m_editor->doc()).size() : 0;
        m_selection->setText(count == 0 ? tr("Empty page")
                                        : tr("%n object(s)", nullptr, count));
    } else if (sel.size() == 1) {
        const Node *n = Doc::find(m_editor->doc(), sel.first());
        const QRectF b = worldBounds(m_editor->doc(), sel.first());
        const Geom::Unit u = m_editor->doc().units;
        const int dp = Geom::unitPrecision(u);
        m_selection->setText(QStringLiteral("%1 — %2 × %3 %4")
                                     .arg(n ? n->name : tr("object"))
                                     .arg(Geom::toUnit(b.width(), u), 0, 'f', dp)
                                     .arg(Geom::toUnit(b.height(), u), 0, 'f', dp)
                                     .arg(Geom::unitSuffix(u)));
    } else {
        m_selection->setText(tr("%n selected", nullptr, sel.size()));
    }
    if (m_pageLabel) {
        const Document &d = m_editor->doc();
        QString text = d.editingMaster
                ? tr("Master %1 of %2").arg(d.activePage + 1).arg(d.masters.size())
                : tr("Page %1 of %2").arg(d.activePage + 1).arg(d.pages.size());
        // Inside a group, say so: clicking behaves differently and nothing else
        // on screen would tell you why.
        if (const int depth = m_editor->groupContextStack().size())
            text += tr(" · in group (%1 deep)").arg(depth);
        m_pageLabel->setText(text);
    }
}

void MainWindow::updateTitle()
{
    const QString name = m_editor->path().isEmpty()
            ? tr("Untitled")
            : QFileInfo(m_editor->path()).completeBaseName();
    setWindowTitle(QStringLiteral("%1%2 — just a… ILLUSTRATION")
                           .arg(name, m_editor->isDirty() ? QStringLiteral("*") : QString()));
}

// -------------------------------------------------------------- documents ---

bool MainWindow::confirmDiscard()
{
    if (!m_editor->isDirty())
        return true;
    const auto answer = QMessageBox::warning(
            this, tr("Unsaved changes"),
            tr("This drawing has unsaved changes. Discard them?"),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
    return answer == QMessageBox::Discard;
}

void MainWindow::newDocument()
{
    if (!confirmDiscard())
        return;
    m_editor->reset(Document::blank());
    m_canvas->fitPage();
    setHint(tr("New drawing"));
    updateTitle();
}

bool MainWindow::openFile(const QString &path)
{
    Document d;
    QVector<int> selection;
    QString error;
    QStringList warnings;
    if (path.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive))
        return importSvg(path);
    if (!Jai::load(path, &d, &selection, &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not open"), error);
        return false;
    }
    m_editor->reset(d, path);
    m_editor->setSelection(selection);
    m_canvas->fitPage();
    updateTitle();
    setHint(warnings.isEmpty() ? tr("Opened %1").arg(QFileInfo(path).fileName())
                               : tr("Opened %1 — %2")
                                         .arg(QFileInfo(path).fileName(),
                                              warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::saveTo(const QString &path)
{
    QString error;
    if (!Jai::save(path, m_editor->doc(), m_editor->selection(), &error)) {
        QMessageBox::critical(this, tr("Could not save"), error);
        return false;
    }
    m_editor->setPath(path);
    m_editor->markSaved();
    updateTitle();
    setHint(tr("Saved %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::exportPng(const QString &path, qreal dpi)
{
    const QImage img = m_canvas->renderPage(dpi);
    if (img.isNull() || !img.save(path)) {
        QMessageBox::critical(this, tr("Could not export"), tr("Writing %1 failed.").arg(path));
        return false;
    }
    setHint(tr("Exported %1 at %2 dpi (%3 × %4)")
                    .arg(QFileInfo(path).fileName())
                    .arg(dpi)
                    .arg(img.width())
                    .arg(img.height()));
    return true;
}

bool MainWindow::exportSvg(const QString &path)
{
    QString error;
    if (!Svg::save(path, m_editor->doc(), &error)) {
        QMessageBox::critical(this, tr("Could not export"), error);
        return false;
    }
    setHint(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::importSvg(const QString &path)
{
    Document d;
    QString error;
    QStringList warnings;
    if (!Svg::load(path, &d, &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not import"), error);
        return false;
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
    setHint(warnings.isEmpty()
                    ? tr("Imported %1").arg(QFileInfo(path).fileName())
                    : tr("Imported %1 — %2")
                              .arg(QFileInfo(path).fileName(), warnings.join(QStringLiteral("; "))));
    return true;
}

void MainWindow::loadSample()
{
    Document d = Document::blank();
    Layer &l = d.pages[0].layers[0];

    const auto add = [&](Node n, const QColor &fill, const QColor &line, qreal width) {
        n.id = d.takeId();
        n.fill = fill.alpha() == 0 ? Paint::none() : Paint::solid(fill);
        n.stroke.paint = Paint::solid(line);
        n.stroke.width = width;
        l.children.push_back(n);
    };

    add(Shapes::make(QStringLiteral("rounded-square"), QRectF(90, 120, 240, 160)),
        QColor(0x3f, 0x8e, 0xf0), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("ellipse"), QRectF(300, 230, 200, 200)),
        QColor(0xf0, 0xa8, 0x3f), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("star"), QRectF(430, 110, 170, 170)),
        QColor(0xe0, 0x4f, 0x5f), QColor(0x1b, 0x20, 0x26), 1.5);
    add(Shapes::make(QStringLiteral("triangle"), QRectF(110, 420, 180, 150)),
        QColor(0x4f, 0xc0, 0x8a), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("spiral"), QRectF(360, 470, 180, 180)),
        QColor(Qt::transparent), QColor(0x5a, 0x3f, 0xd0), 2.5);
    add(Shapes::make(QStringLiteral("heart"), QRectF(120, 640, 150, 140)),
        QColor(0xd0, 0x3f, 0x8e), QColor(0x1b, 0x20, 0x26), 1.5);

    // One of each gradient kind, so a screenshot shows what §D actually does
    // rather than six flat shapes.
    const struct
    {
        Paint::Kind kind;
        QRectF box;
        QColor from;
        QColor to;
    } ramps[] = {{Paint::Linear, QRectF(90, 120, 240, 160), QColor(0x3f, 0x8e, 0xf0),
                  QColor(0xbf, 0xe2, 0xff)},
                 {Paint::Elliptical, QRectF(300, 230, 200, 200), QColor(0xf0, 0xa8, 0x3f),
                  QColor(0xff, 0xf2, 0xd0)},
                 {Paint::Conical, QRectF(430, 110, 170, 170), QColor(0xe0, 0x4f, 0x5f),
                  QColor(0x5a, 0x3f, 0xd0)}};
    for (int i = 0; i < 3; ++i) {
        Paint g = Paint::gradient(ramps[i].kind, ramps[i].from, ramps[i].to);
        if (ramps[i].kind == Paint::Linear) {
            g.from = QPointF(0, 0);
            g.to = QPointF(1, 1);
        }
        l.children[i].fill = g;
    }
    // A transparency ramp on the triangle: the same object, alpha only.
    {
        Paint t = Paint::gradient(Paint::Linear, QColor(0x4f, 0xc0, 0x8a),
                                  QColor(0x4f, 0xc0, 0x8a));
        t.stops = {Stop{0.0, QColor(0x4f, 0xc0, 0x8a), 1.0},
                   Stop{1.0, QColor(0x4f, 0xc0, 0x8a), 0.1}};
        l.children[3].fill = t;
    }
    // A dashed hairline on the spiral, and an inside-aligned heavy edge on the
    // heart — the two stroke features that are invisible in a flat screenshot.
    l.children[4].stroke.hairline = true;
    l.children[4].stroke.dash = Dashes::presets().at(2).pattern;
    l.children[5].stroke.width = 6;
    l.children[5].stroke.align = StrokeAlign::Inside;

    Node line;
    line.type = NodeType::Line;
    line.name = QStringLiteral("Line");
    line.t = Geom::translate(330, 700);
    line.p2 = QPointF(240, -90);
    line.fill = Paint::none();
    add(line, Qt::transparent, QColor(0x1b, 0x20, 0x26), 3);
    l.children.last().stroke.startArrow = Arrow::Dot;
    l.children.last().stroke.endArrow = Arrow::Concave;

    Node dim;
    dim.type = NodeType::Line;
    dim.name = QStringLiteral("Measure");
    dim.t = Geom::translate(90, 330);
    dim.p2 = QPointF(240, 0);
    dim.fill = Paint::none();
    add(dim, Qt::transparent, QColor(0x5a, 0x3f, 0xd0), 1.5);
    l.children.last().stroke.startArrow = Arrow::Bar;
    l.children.last().stroke.endArrow = Arrow::Bar;
    l.children.last().stroke.dash = Dashes::presets().at(4).pattern;

    reseedNextId(&d);
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
}

void MainWindow::chooseFillColour()
{
    const QColor c = QColorDialog::getColor(m_canvas->fillPaint().colour, this, tr("Fill"));
    if (!c.isValid())
        return;
    const Paint picked = Paint::solid(c, m_canvas->fillPaint().alpha);
    m_canvas->setFillPaint(picked);
    m_editor->setFill(picked);
    setHint(tr("Fill — %1").arg(c.name()));
}

void MainWindow::chooseLineColour()
{
    Stroke s = m_canvas->strokeStyle();
    const QColor c = QColorDialog::getColor(s.paint.colour, this, tr("Line"));
    if (!c.isValid())
        return;
    s.paint = Paint::solid(c, s.paint.alpha);
    m_canvas->setStrokeStyle(s);
    m_editor->setStrokePaint(s.paint);
    setHint(tr("Line — %1").arg(c.name()));
}

void MainWindow::wirePointerGeometry()
{
    // The row has no anchor pad, so these edit against the top-left — which is
    // also what the X/Y readout means.
    const auto box = [this](const char *label) {
        return qobject_cast<QDoubleSpinBox *>(
                m_contextToolbar->control(QLatin1String(label), QLatin1String("")));
    };
    const auto length = [this](QDoubleSpinBox *b, qreal fallback) {
        return b ? Geom::fromUnit(b->value(), m_editor->doc().units) : fallback;
    };
    const auto onEdit = [this](QDoubleSpinBox *b, std::function<void()> run) {
        if (!b)
            return;
        connect(b, &QDoubleSpinBox::valueChanged, this, [this, run](qreal) {
            if (m_syncingRow)
                return;
            run();
            syncPointerGeometry();
        });
    };

    const auto place = [this, box, length] {
        const Editor::Placement now = m_editor->placement(Editor::Anchor::TopLeft);
        m_editor->setPlacementPos(QPointF(length(box("X"), now.pos.x()),
                                          length(box("Y"), now.pos.y())),
                                  Editor::Anchor::TopLeft);
    };
    const auto resize = [this, box, length] {
        const Editor::Placement now = m_editor->placement(Editor::Anchor::TopLeft);
        m_editor->setPlacementSize(length(box("W"), now.w), length(box("H"), now.h),
                                   Editor::Anchor::TopLeft, true);
    };
    onEdit(box("X"), place);
    onEdit(box("Y"), place);
    onEdit(box("W"), resize);
    onEdit(box("H"), resize);
    onEdit(box("Rotation"), [this, box] {
        if (auto *b = box("Rotation"))
            m_editor->setPlacementRotation(b->value(), Editor::Anchor::TopLeft);
    });
    onEdit(box("Shear"), [this, box] {
        if (auto *b = box("Shear"))
            m_editor->setPlacementSkew(b->value(), Editor::Anchor::TopLeft);
    });
    syncPointerGeometry();
}

void MainWindow::syncPointerGeometry()
{
    if (m_syncingRow || !m_contextToolbar)
        return;
    m_syncingRow = true;
    const Editor::Placement p = m_editor->placement(Editor::Anchor::TopLeft);
    const Geom::Unit u = m_editor->doc().units;
    const int decimals = qMax(1, Geom::unitPrecision(u));
    const auto show = [&](const char *label, qreal value, bool isLength) {
        auto *b = qobject_cast<QDoubleSpinBox *>(
                m_contextToolbar->control(QLatin1String(label), QLatin1String("")));
        // The field being typed into is never rewritten — the Line panel's
        // "1.002" defect, and the rule belongs here too.
        if (!b || b->hasFocus())
            return;
        if (isLength) {
            b->setSuffix(QStringLiteral(" %1").arg(Geom::unitSuffix(u)));
            b->setDecimals(decimals);
        }
        if (qAbs(b->value() - value) > qPow(10.0, -decimals) / 2)
            b->setValue(value);
        b->setEnabled(p.valid);
    };
    const auto len = [u](qreal px) { return Geom::toUnit(px, u); };
    show("X", len(p.pos.x()), true);
    show("Y", len(p.pos.y()), true);
    show("W", len(p.w), true);
    show("H", len(p.h), true);
    show("Rotation", p.rotation, false);
    show("Shear", p.skewX, false);
    m_syncingRow = false;
}

void MainWindow::moveSelectionToLayer()
{
    const Page *p = m_editor->doc().page();
    if (!p)
        return;
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Move to Layer — select something first"));
        return;
    }
    if (p->layers.size() < 2) {
        setHint(tr("Move to Layer — the page has only one layer"));
        return;
    }
    QStringList names;
    for (int i = p->layers.size() - 1; i >= 0; --i) // top of the stack first
        names << p->layers.at(i).name;
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Move to Layer"), tr("Layer:"), names,
                                                 0, false, &ok);
    if (!ok)
        return;
    for (const Layer &l : p->layers) {
        if (l.name != chosen)
            continue;
        m_editor->moveSelectionToLayer(l.id);
        setHint(tr("Moved %1 object(s) to \"%2\"").arg(m_editor->selection().size()).arg(chosen));
        return;
    }
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (confirmDiscard())
        e->accept();
    else
        e->ignore();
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
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarFor(toolId);
    // §7.1: the Pointer row depends on whether anything is selected, and now
    // there is a selection model to ask.
    if (toolId == QLatin1String("pointer") && !m_editor->selection().isEmpty()) {
        if (const UiSpec::ContextToolbar *selected =
                    UiSpec::contextToolbarById(QStringLiteral("pointer-object-s-selected")))
            spec = selected;
    }
    if (!spec) {
        m_contextToolbar->setMessage(
            QStringLiteral("No context toolbar in the spec for \"%1\"").arg(toolId));
        return;
    }

    m_contextToolbar->setControls(rowControls(spec));
    wireContextToolbar(spec->tool);
}

void MainWindow::wireContextToolbar(const QString &rowTool)
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;

    // --- the small vocabulary of lookups the wiring below is written in ---

    const auto button = [bar](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QLatin1String(label),
                             member ? QLatin1String(member) : QLatin1String("")));
    };
    const auto onClick = [this](QAbstractButton *b, std::function<void()> run) {
        if (b)
            connect(b, &QAbstractButton::clicked, this, [run] { run(); });
    };
    const auto onPick = [this, &button, &onClick](const char *label, const char *member,
                                                  std::function<void()> run) {
        onClick(button(label, member), std::move(run));
    };
    /** A `slide`'s field, read as a number when the user commits it. */
    const auto onSlide = [this, bar](const char *label, std::function<void(qreal)> run) {
        auto *edit = qobject_cast<QLineEdit *>(bar->control(QLatin1String(label)));
        if (!edit)
            return;
        connect(edit, &QLineEdit::textChanged, this, [run](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (ok)
                run(v);
        });
    };
    /** A `swatch` already opens the colour dialog itself and stores the result
     *  in its `colour` property. Slots run in connection order, so this one —
     *  connected after construction — sees the colour the user just picked. */
    const auto onSwatch = [this, bar](const char *label, std::function<void(QColor)> run) {
        auto *b = qobject_cast<QAbstractButton *>(bar->control(QLatin1String(label)));
        if (!b)
            return;
        connect(b, &QAbstractButton::clicked, this, [b, run] {
            const QColor c = b->property("colour").value<QColor>();
            if (c.isValid())
                run(c);
        });
    };

    // --- appearance, wherever a row declares it ---

    onSwatch("Line Colour", [ed, canvas](QColor c) {
        ed->setStrokePaint(Doc::Paint::solid(c));
        Doc::Stroke s = canvas->strokeStyle();
        s.paint = Doc::Paint::solid(c);
        canvas->setStrokeStyle(s);
    });
    onSwatch("Fill Colour", [ed, canvas](QColor c) {
        ed->setFill(Doc::Paint::solid(c));
        canvas->setFillPaint(Doc::Paint::solid(c));
    });
    // The field is in points — "0–200 pt" — and the document is in pixels of
    // 1/96 inch, so this is a conversion and not a copy.
    onSlide("Line Width", [ed, canvas](qreal pt) {
        const qreal px = Geom::fromUnit(pt, Geom::Unit::Pt);
        ed->setStrokeWidth(px);
        Doc::Stroke s = canvas->strokeStyle();
        s.width = px;
        s.hairline = false;
        canvas->setStrokeStyle(s);
    });
    onSlide("Opacity", [ed](qreal v) { ed->setOpacity(qBound(0.0, v / 100.0, 1.0)); });
    // §7's Fill Type drop-down, where a row has one: the gradient kinds.
    if (auto *fillType = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Fill Type")))) {
        connect(fillType, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
            static const QHash<QString, Doc::Paint::Kind> kinds = {
                    {QStringLiteral("None"), Doc::Paint::None},
                    {QStringLiteral("Solid"), Doc::Paint::Solid},
                    {QStringLiteral("Linear"), Doc::Paint::Linear},
                    {QStringLiteral("Radial"), Doc::Paint::Radial},
                    {QStringLiteral("Elliptical"), Doc::Paint::Elliptical},
                    {QStringLiteral("Conical"), Doc::Paint::Conical}};
            for (auto it = kinds.cbegin(); it != kinds.cend(); ++it) {
                if (name.startsWith(it.key(), Qt::CaseInsensitive)) {
                    ed->setFillGradientKind(it.value());
                    return;
                }
            }
            setHint(tr("Fill Type — \"%1\" is not implemented yet (FEATURE-PARITY §D)").arg(name));
        });
    }

    // --- the object actions of the Pointer row (§7.1) ---

    onClick(button("Group"), [ed] { ed->groupSelection(); });
    onClick(button("Ungroup"), [ed] { ed->ungroupSelection(); });
    onClick(button("Convert to Curves"), [this, ed] {
        const int n = ed->convertSelectionToCurves();
        setHint(tr("Convert to Curves — %1 object(s)").arg(n));
    });
    onPick("Order", "front", [ed] { ed->reorderSelection(Editor::Order::Front); });
    onPick("Order", "forward", [ed] { ed->reorderSelection(Editor::Order::Forward); });
    onPick("Order", "backward", [ed] { ed->reorderSelection(Editor::Order::Backward); });
    onPick("Order", "back", [ed] { ed->reorderSelection(Editor::Order::Back); });
    onPick("Align", "left", [ed] { ed->alignSelection(Editor::Align::Left); });
    onPick("Align", "centre-h", [ed] { ed->alignSelection(Editor::Align::HCentre); });
    onPick("Align", "right", [ed] { ed->alignSelection(Editor::Align::Right); });
    onPick("Align", "top", [ed] { ed->alignSelection(Editor::Align::Top); });
    onPick("Align", "centre-v", [ed] { ed->alignSelection(Editor::Align::VCentre); });
    onPick("Align", "bottom", [ed] { ed->alignSelection(Editor::Align::Bottom); });
    onPick("Distribute", "horizontal", [ed] { ed->distributeSelection(true); });
    onPick("Distribute", "vertical", [ed] { ed->distributeSelection(false); });
    onPick("Flip", "horizontal",
           [ed] { ed->transformAboutCentre(Geom::scale(-1, 1), tr("Flip Horizontal")); });
    onPick("Flip", "vertical",
           [ed] { ed->transformAboutCentre(Geom::scale(1, -1), tr("Flip Vertical")); });
    if (auto *lock = button("Lock")) {
        lock->setChecked(false);
        connect(lock, &QAbstractButton::toggled, this,
                [ed](bool on) { ed->setSelectionLocked(on); });
    }
    wirePointerGeometry();

    // --- the Node tool (§7.2) ---

    onPick("Node type", "Sharp", [canvas] { canvas->nodeSetKind(Curve::Kind::Sharp); });
    onPick("Node type", "Smooth", [canvas] { canvas->nodeSetKind(Curve::Kind::Smooth); });
    onPick("Node type", "Symmetric", [canvas] { canvas->nodeSetKind(Curve::Kind::Symmetric); });
    // "Smart" is the spec's auto mode; with no stored node type to be smart
    // about, it means the same as Smooth here. Said out loud rather than left
    // as a button that looks like it does something else.
    onPick("Node type", "Smart", [canvas] { canvas->nodeSetKind(Curve::Kind::Smooth); });

    onClick(button("Add Node"), [canvas] { canvas->nodeAdd(); });
    onClick(button("Delete Node"), [canvas] { canvas->nodeDelete(); });
    onClick(button("Join Curves"), [canvas] { canvas->nodeJoin(); });
    onClick(button("Break Curve"), [canvas] { canvas->nodeBreak(); });
    onClick(button("Reverse Curve"), [canvas] { canvas->nodeReverse(); });
    onClick(button("Select All Nodes"), [canvas] { canvas->nodeSelectAll(); });
    onClick(button("Average Nodes"), [canvas] { canvas->nodeAverage(true, true); });
    onSlide("Clean Curves", [canvas](qreal v) { canvas->nodeClean(v); });

    // Close Curve belongs to three rows and means the same thing in all of
    // them: close what is being drawn, or what is selected.
    onClick(button("Close Curve"), [canvas] {
        if (canvas->penActive())
            canvas->closePenCurve();
        else
            canvas->nodeClose();
    });

    // --- the Pen tool's creation mode (§7.5) ---

    onPick("Creation Mode", "Smooth", [canvas] { canvas->setPenMode(CanvasView::PenMode::Smooth); });
    onPick("Creation Mode", "Smart", [canvas] { canvas->setPenMode(CanvasView::PenMode::Smart); });
    onPick("Creation Mode", "Line", [canvas] { canvas->setPenMode(CanvasView::PenMode::Line); });

    // --- the Pencil's fitting (§7.4) ---

    onSlide("Smoothness", [canvas](qreal v) { canvas->setPencilSmoothness(v); });
    if (rowTool == QLatin1String("pencil")) {
        if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Smoothness"))))
            edit->setText(QString::number(qRound(canvas->pencilSmoothness())));
    }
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
        QWidget *w = c.isSeparator ? Controls::contextSeparator(host) : Controls::makeContext(c, host);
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
    if (m_canvas)
        m_canvas->setTool(toolId);

    const QString title = spec ? spec->title : toolId;
    m_toolName->setText(title);

    static const QHash<QString, QString> hints = {
        {QStringLiteral("pointer"),
         tr("Click to select, drag to move. Handles resize; the round grip rotates. Shift "
            "constrains, Delete removes.")},
        {QStringLiteral("node"), tr("Drag a point to reshape the selected line or curve.")},
        {QStringLiteral("rotate"), tr("Drag to rotate the selection. Shift snaps to 15°.")},
        {QStringLiteral("pan"), tr("Drag to pan. Middle-drag or hold Space does this in any tool.")},
        {QStringLiteral("zoom"),
         tr("Click to zoom in, Alt-click to zoom out, drag a box to zoom to it.")},
        {QStringLiteral("straight-line"), tr("Drag to draw a line. Shift snaps to 15°.")},
        {QStringLiteral("pencil"), tr("Drag to draw freehand.")},
        {QStringLiteral("pen"), tr("Click to place points; Enter finishes, click the first point to "
                                   "close, Escape cancels.")},
        {QStringLiteral("fill"), tr("Click an object to fill it with the current colour.")},
        {QStringLiteral("colour-picker"), tr("Click anywhere to pick that colour as the fill.")},
    };

    if (hints.contains(toolId)) {
        setHint(QStringLiteral("%1 — %2").arg(title, hints.value(toolId)));
    } else if (Shapes::exists(toolId) || toolId == QLatin1String("smart-shapes")) {
        setHint(QStringLiteral("%1 — %2").arg(
                title, tr("Drag on the page to draw. Shift keeps it square.")));
    } else if (spec) {
        setHint(QStringLiteral("%1 — %2 controls, UI-SPEC §%3. Specified; the tool itself is not "
                               "implemented yet.")
                        .arg(title)
                        .arg(rowControls(spec).size())
                        .arg(spec->section));
    } else {
        setHint(QStringLiteral("%1 — no context toolbar in the spec").arg(toolId));
    }
    return true;
}
