// just a... ILLUSTRATION — GUI smoke test.
//
// This builds the real MainWindow and drives it the way a person would: real
// mouse clicks on real widgets, real key presses, real menu popups. Then it
// asks the window what happened. Nothing here calls a private helper to fake
// an interaction.
//
// It runs under QT_QPA_PLATFORM=offscreen, so it works on a build machine with
// no display and can be part of the build rather than something a human has to
// remember to check. `ctest --test-dir app/build` runs it.

#include "CanvasView.h"
#include "ContextBar.h"
#include "Controls.h"
#include "IconLoader.h"
#include "MainWindow.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "doc/Curve.h"
#include "doc/Editor.h"
#include "doc/Shapes.h"
#include "render/Handles.h"

#include <QAbstractButton>
#include <QColor>
#include <QDebug>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QUndoStack>

namespace {

// Tokens::px returns 0 for a name it does not know, which makes a typo'd token
// collapse a region to nothing instead of failing. The test refuses the 0.
int tk(const char *name)
{
    const int v = Tokens::px(QLatin1String(name));
    if (v <= 0)
        qFatal("token \"%s\" is not a number in spec/tokens.json", name);
    return v;
}

QWidget *regionNamed(QWidget *root, const QString &objectName)
{
    return root->findChild<QWidget *>(objectName);
}

/** With ILLUSTRATION_SHOT_DIR set, the test photographs the states it drives
 *  the window through, so a person can look at what the assertions checked.
 *  Unset, it does nothing and the test is pure. */
void shot(QWidget *w, const QString &name, QWidget *popup = nullptr)
{
    static const QString dir = qEnvironmentVariable("ILLUSTRATION_SHOT_DIR");
    if (dir.isEmpty())
        return;
    QDir().mkpath(dir);

    QPixmap frame = w->grab();
    // A popup is its own top-level window, so grabbing the main window alone
    // would not show it. Paint it where it sits relative to the window.
    if (popup && popup->isVisible()) {
        QPainter p(&frame);
        p.drawPixmap(w->mapFromGlobal(popup->mapToGlobal(QPoint())), popup->grab());
    }

    const QString path = QDir(dir).filePath(name + QStringLiteral(".png"));
    if (!frame.save(path))
        qWarning("could not write %s", qPrintable(path));
}

/** Mirrors MainWindow's rowControls(): a row that extends another shows that
 *  row's controls, a separator, then its own. */
int controlCount(const UiSpec::ContextToolbar &t)
{
    int n = t.controls.size();
    if (t.extendsPrevious.isEmpty())
        return n;
    for (const UiSpec::ContextToolbar &base : UiSpec::contextToolbars()) {
        if (base.id == t.extendsPrevious)
            return n + base.controls.size() + 1;
    }
    return n;
}

/** A real press-move-move-release, the way a hand does it. The intermediate
 *  moves matter: a tool that only looked at press and release would pass a
 *  two-event drag and fail a human one. */
void drag(QWidget *w, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}, int steps = 6)
{
    QTest::mousePress(w, Qt::LeftButton, mods, from.toPoint());
    for (int i = 1; i <= steps; ++i)
        QTest::mouseMove(w, (from + (to - from) * (qreal(i) / steps)).toPoint());
    QTest::mouseRelease(w, Qt::LeftButton, mods, to.toPoint());
    qApp->processEvents();
}

} // namespace

class ShellTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void windowOpens();
    void regionsMatchTheSpec();
    void everyToolIsReachableByClick();
    void everyShortcutSelectsItsTool();
    void flyoutOpensOnPressAndHold();
    void flyoutMemberBecomesTheSlotsTool();
    void menusOpenAndMatchTheSpec();
    void contextToolbarRebuildsForEveryTool();
    void everyRowFitsTheMinimumWindow();
    void everyRowLaysOutWithoutOverlapping();
    void collapsedControlsAreReachableFromTheChevron();
    void rulersAndStatusBarTrackThePointer();
    void viewMenuTogglesCanvasFurniture();

    // Drawing — the application doing its actual job, driven by the mouse.
    void draggingWithAShapeToolDrawsIt();
    void everyShapeToolDrawsItsOwnShape();
    void theCanvasShowsWhatWasDrawn();
    void clickSelectsAndDragMoves();
    void dragAHandleToResize();
    void theRotationGripRotates();
    void marqueeSelectsAndDeleteRemoves();
    void pencilDrawsAFreehandPath();
    void theLineToolDrawsALine();
    void undoAndRedoFromTheEditMenu();
    void saveAndReopenKeepsTheDrawing();
    void exportProducesAPictureOfThePage();
    void wheelZoomHoldsThePointUnderTheCursor();

    // Curves and nodes — the part of a vector editor that is not rectangles.
    void penDrawsBezierCurves();
    void clickingTheFirstNodeClosesThePenCurve();
    void theNodeToolMovesNodesAndHandles();
    void theNodeToolsContextButtonsDoTheirJob();
    void booleanOperationsFromTheArrangeMenu();
    void convertToCurvesFromTheFormatMenu();
    void standardToolbarButtonsRunTheirMenuItem();
    void thePencilSmoothnessSliderChangesTheFit();

    void minimumWindowIsUsable();
    void windowRendersSomething();

    void cleanupTestCase();

private:
    /** An empty page, the Pointer tool, fitted. Each drawing case starts here
     *  rather than inheriting whatever the last one left behind. */
    void reset();
    QPointF screenFor(QPointF doc) const;

    MainWindow *m_w = nullptr;
};

void ShellTest::initTestCase()
{
    QString error;
    QVERIFY2(Tokens::load(&error), qPrintable(error));
    QVERIFY2(UiSpec::load(&error), qPrintable(error));
    QVERIFY2(Controls::loadIconMap(&error), qPrintable(error));
    Icons::themeChanged();
    qApp->setFont(Tokens::uiFont());
    qApp->setStyleSheet(Tokens::styleSheet());

    m_w = new MainWindow;
    m_w->resize(1440, 900);
    m_w->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_w));
    m_w->activateWindow();
}

void ShellTest::windowOpens()
{
    QVERIFY(m_w->isVisible());
    QCOMPARE(m_w->size(), QSize(1440, 900));
    // The window starts on the Pointer tool, so the chrome is never empty.
    QCOMPARE(m_w->currentTool(), QStringLiteral("pointer"));
    QVERIFY(!m_w->statusToolName().isEmpty());
    QVERIFY(!m_w->hintText().isEmpty());
    shot(m_w, QStringLiteral("01-opened-on-pointer"));
}

void ShellTest::regionsMatchTheSpec()
{
    // Every region's height is a token, so a spec edit that moves a region can
    // never silently disagree with the window. §2.
    QCOMPARE(m_w->menuBar()->height(), tk("region-menubar"));
    QCOMPARE(regionNamed(m_w, QStringLiteral("standardToolbar"))->height(),
             tk("region-toolbar"));
    QCOMPARE(m_w->contextToolbar()->height(), tk("region-context"));
    QCOMPARE(regionNamed(m_w, QStringLiteral("toolColumn"))->width(), tk("region-toolcol"));
    QCOMPARE(regionNamed(m_w, QStringLiteral("statusBar"))->height(), tk("region-statusbar"));
    QCOMPARE(regionNamed(m_w, QStringLiteral("hintBar"))->height(), tk("region-hintbar"));
    QCOMPARE(regionNamed(m_w, QStringLiteral("ruler"))->height(), tk("region-ruler"));
}

void ShellTest::everyToolIsReachableByClick()
{
    int clicked = 0;
    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.isSeparator)
            continue;
        QToolButton *b = m_w->toolButton(slot.id);
        QVERIFY2(b, qPrintable(QStringLiteral("no button for tool slot \"%1\"").arg(slot.id)));
        QVERIFY2(b->isVisible(),
                 qPrintable(QStringLiteral("tool \"%1\" is off-window: the column is %2px and "
                                           "its slots do not fit")
                                .arg(slot.id)
                                .arg(regionNamed(m_w, QStringLiteral("toolColumn"))->height())));

        QTest::mouseClick(b, Qt::LeftButton);
        QVERIFY2(b->isChecked(),
                 qPrintable(QStringLiteral("clicking \"%1\" did not select it").arg(slot.id)));

        // Selecting a tool must change the status bar and the hint bar, or the
        // user has no feedback that the click landed.
        QVERIFY2(!m_w->statusToolName().isEmpty(),
                 qPrintable(QStringLiteral("tool \"%1\" left the status bar blank").arg(slot.id)));
        QVERIFY2(m_w->hintText().contains(m_w->statusToolName()),
                 qPrintable(QStringLiteral("tool \"%1\": hint bar does not name the tool")
                                .arg(slot.id)));
        ++clicked;
    }
    QVERIFY(clicked >= 19); // §5.1: 19 tool slots at minimum.

    m_w->selectTool(QStringLiteral("pencil"));
    shot(m_w, QStringLiteral("02-pencil-clicked"));
}

void ShellTest::everyShortcutSelectsItsTool()
{
    QSet<QString> seen;
    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.isSeparator || slot.key.isEmpty())
            continue;
        QVERIFY2(!seen.contains(slot.key),
                 qPrintable(QStringLiteral("shortcut \"%1\" is claimed twice").arg(slot.key)));
        seen.insert(slot.key);

        // Park on a different tool first, so a pass cannot come from the
        // previous test having left the right one selected.
        m_w->selectTool(QStringLiteral("pointer"));
        const QKeySequence seq(slot.key);
        QVERIFY(seq.count() == 1);
        QTest::keyClick(m_w, Qt::Key(seq[0].key()), seq[0].keyboardModifiers());

        QToolButton *b = m_w->toolButton(slot.id);
        QVERIFY2(b->isChecked(),
                 qPrintable(QStringLiteral("\"%1\" did not select tool \"%2\"")
                                .arg(slot.key, slot.id)));
    }
    QVERIFY(seen.size() >= 19);
}

void ShellTest::flyoutOpensOnPressAndHold()
{
    const UiSpec::ToolSlot *flyout = nullptr;
    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.flyout && slot.members.size() > 1) {
            flyout = &slot;
            break;
        }
    }
    QVERIFY2(flyout, "the spec declares no flyout slots");

    QToolButton *b = m_w->toolButton(flyout->id);
    QMenu *menu = b->menu();
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), flyout->members.size());
    QVERIFY(!menu->isVisible());

    // §5.2: press and hold, not click. A plain click picks the current member.
    QTest::mousePress(b, Qt::LeftButton);
    QVERIFY2(QTest::qWaitFor([menu] { return menu->isVisible(); }, 2000),
             "holding a flyout slot did not open its flyout");
    shot(m_w, QStringLiteral("03-flyout-held-open"), menu);
    menu->close();
    QTest::mouseRelease(b, Qt::LeftButton);
}

void ShellTest::flyoutMemberBecomesTheSlotsTool()
{
    // Choosing a flyout member selects it and makes it what the slot does on a
    // later plain click (§5.3).
    const UiSpec::ToolSlot *flyout = nullptr;
    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.flyout && slot.members.size() > 1) {
            flyout = &slot;
            break;
        }
    }
    QVERIFY(flyout);

    QToolButton *b = m_w->toolButton(flyout->id);
    const QString last = flyout->members.last().id;
    b->menu()->actions().last()->trigger();
    QCOMPARE(m_w->currentTool(), last);
    QCOMPARE(b->property("currentTool").toString(), last);

    m_w->selectTool(QStringLiteral("pointer"));
    QTest::mouseClick(b, Qt::LeftButton);
    QCOMPARE(m_w->currentTool(), last);
}

void ShellTest::menusOpenAndMatchTheSpec()
{
    const QList<QAction *> bar = m_w->menuBar()->actions();
    QCOMPARE(bar.size(), UiSpec::menus().size());

    int items = 0;
    for (int i = 0; i < bar.size(); ++i) {
        const UiSpec::Menu &spec = UiSpec::menus().at(i);
        QMenu *menu = bar.at(i)->menu();
        QVERIFY2(menu, qPrintable(QStringLiteral("menu \"%1\" has no popup").arg(spec.label)));
        // Accelerators are inserted by the window, so compare without them.
        QCOMPARE(bar.at(i)->text().remove(QLatin1Char('&')), spec.label);
        QCOMPARE(menu->actions().size(), spec.items.size());

        for (int j = 0; j < spec.items.size(); ++j) {
            QAction *a = menu->actions().at(j);
            const UiSpec::MenuItem &mi = spec.items.at(j);
            if (mi.kind == QLatin1String("sep")) {
                QVERIFY2(a->isSeparator(),
                         qPrintable(QStringLiteral("%1 item %2 should be a separator")
                                        .arg(spec.label)
                                        .arg(j)));
                continue;
            }
            QCOMPARE(a->text().remove(QLatin1Char('&')), mi.label);
            if (mi.kind == QLatin1String("submenu"))
                QVERIFY2(a->menu(),
                         qPrintable(QStringLiteral("%1 ‣ %2 should be a submenu")
                                        .arg(spec.label, mi.label)));
            ++items;
        }
    }
    QCOMPARE(items, 111); // §3: every menu item the spec declares, bar separators.

    // And one of them actually opens when clicked.
    QMenu *file = bar.first()->menu();
    file->popup(m_w->mapToGlobal(QPoint(8, 40)));
    QVERIFY2(QTest::qWaitFor([file] { return file->isVisible(); }, 2000),
             "the File menu did not open");
    QVERIFY(file->height() > 0);
    shot(m_w, QStringLiteral("04-file-menu-open"), file);
    file->close();
}

void ShellTest::contextToolbarRebuildsForEveryTool()
{
    // §6.1: changing tool replaces the row. Every one of the 32 rows must
    // build without leaving the fallback label behind.
    //
    // Rows with a `state` are chosen by what is selected, and there is no
    // selection model yet, so selectTool() lands on the stateless variant.
    // They are still width-checked by everyRowFitsTheMinimumWindow(); the
    // count below fails when Phase 1 adds a selection model, as a reminder to
    // drive those rows here too.
    int stateRows = 0;
    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars())
        if (!t.state.isEmpty())
            ++stateRows;
    QCOMPARE(stateRows, 2);

    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        QVERIFY2(m_w->selectTool(t.tool),
                 qPrintable(QStringLiteral("tool \"%1\" is not selectable").arg(t.tool)));
        qApp->processEvents(); // the old row is deleteLater()'d

        int widgets = 0;
        for (QWidget *child : m_w->contextToolbar()->findChildren<QWidget *>(
                 QString(), Qt::FindDirectChildrenOnly)) {
            if (child->isVisible() || !child->isHidden())
                ++widgets;
        }
        QVERIFY2(widgets > 0,
                 qPrintable(QStringLiteral("tool \"%1\" built an empty context toolbar")
                                .arg(t.tool)));

        for (QLabel *l : m_w->contextToolbar()->findChildren<QLabel *>()) {
            QVERIFY2(!l->text().startsWith(QStringLiteral("No context toolbar")),
                     qPrintable(QStringLiteral("tool \"%1\" fell through to the no-spec label")
                                    .arg(t.tool)));
        }
        if (t.state.isEmpty())
            QCOMPARE(m_w->statusToolName(), t.title);
        if (t.tool == QLatin1String("artistic-text"))
            shot(m_w, QStringLiteral("05-artistic-text-row"));
    }
}

void ShellTest::everyRowFitsTheMinimumWindow()
{
    // §6.2's A+B rule, held against Qt's own layout rather than an estimate.
    constexpr int kAvailableAt1024 = 974;
    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        const QMap<QString, int> z = m_w->contextZoneWidths(t.id);
        const int ab = z.value(QStringLiteral("A")) + z.value(QStringLiteral("B"))
                       + z.value(QStringLiteral("sep"));
        QVERIFY2(ab <= kAvailableAt1024,
                 qPrintable(QStringLiteral("\"%1\" needs %2px for zones A+B but only %3px exist "
                                           "at the 1024px minimum window; move a cluster to B2")
                                .arg(t.id)
                                .arg(ab)
                                .arg(kAvailableAt1024)));
    }
}

void ShellTest::everyRowLaysOutWithoutOverlapping()
{
    // A QHBoxLayout given less width than its children ask for does not clip
    // them, it overlaps them — which is what a row wider than the window did
    // before §6.2's collapse was implemented. So: at the minimum window and at
    // the default one, no two visible controls may intersect and none may hang
    // off the right edge. The widest rows are expected to collapse a zone;
    // zones A and B never do, which the A+B rule above is what guarantees.
    MainWindow w;
    for (const QSize &size : {QSize(tk("win-min-w"), tk("win-min-h")), QSize(1440, 900)}) {
        w.resize(size);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));

        for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
            QVERIFY(w.selectTool(t.tool));
            qApp->processEvents();

            ContextBar *bar = w.contextToolbar();
            QVector<QRect> placed;
            for (QWidget *c :
                 bar->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
                if (c->isHidden())
                    continue;
                const QRect r = c->geometry();
                if (r.isEmpty())
                    continue;
                for (const QRect &other : placed) {
                    QVERIFY2(!r.intersects(other),
                             qPrintable(QStringLiteral("\"%1\" at %2px: controls overlap "
                                                       "(%3 over %4)")
                                                .arg(t.id)
                                                .arg(size.width())
                                                .arg(QDebug::toString(r),
                                                     QDebug::toString(other))));
                }
                QVERIFY2(r.right() <= bar->width(),
                         qPrintable(QStringLiteral("\"%1\" at %2px: a control runs %3px past "
                                                   "the right edge")
                                            .arg(t.id)
                                            .arg(size.width())
                                            .arg(r.right() - bar->width())));
                placed.push_back(r);
            }

            // The other way a row used to end up a mess: the old rebuild
            // scheduled the previous row's widgets with deleteLater() and they
            // went on painting, unlaid-out, under the new ones. The bar owns
            // exactly one widget per control plus the chevron, or something
            // from a previous tool is still in there.
            // Rows chosen by selection state are not what selectTool lands on,
            // so only the stateless rows can be counted against their spec.
            if (t.state.isEmpty()) {
                const int children =
                        bar->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly).size();
                QCOMPARE(children, controlCount(t) + 1);
            }
        }
    }
}

void ShellTest::collapsedControlsAreReachableFromTheChevron()
{
    // §6.2: what collapses is not lost. Whatever the narrowest window takes
    // out of the row has to come back when the window is wide again, and the
    // chevron has to appear exactly when something is hidden.
    MainWindow w;
    w.resize(tk("win-min-w"), tk("win-min-h"));
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));

    ContextBar *bar = w.contextToolbar();
    int rowsThatCollapsed = 0;
    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        QVERIFY(w.selectTool(t.tool));
        qApp->processEvents();

        const QStringList collapsed = bar->collapsedZones();
        QWidget *chevron = bar->findChild<QWidget *>(QStringLiteral("contextOverflow"));
        QVERIFY(chevron);
        QCOMPARE(!chevron->isHidden(), !collapsed.isEmpty());

        // Only the collapsing zones ever collapse, and always in order.
        const QStringList order{QStringLiteral("D"), QStringLiteral("C"), QStringLiteral("B2")};
        QCOMPARE(collapsed, order.mid(0, collapsed.size()));
        if (!collapsed.isEmpty())
            ++rowsThatCollapsed;
    }
    QVERIFY2(rowsThatCollapsed > 0,
             "no row collapsed at the minimum window, so this proves nothing");

    // Wide again: nothing stays hidden.
    w.resize(1920, 1080);
    qApp->processEvents();
    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        QVERIFY(w.selectTool(t.tool));
        qApp->processEvents();
        QVERIFY2(bar->collapsedZones().isEmpty() || bar->naturalWidth() > bar->width(),
                 qPrintable(QStringLiteral("\"%1\" collapsed a zone it had room for").arg(t.id)));
    }
}

void ShellTest::rulersAndStatusBarTrackThePointer()
{
    CanvasView *canvas = m_w->canvas();
    QVERIFY(canvas);
    QVERIFY2(canvas->hasMouseTracking(),
             "the canvas does not track the pointer, so the rulers cannot follow it");

    const QString before = m_w->pointerReadout();
    QTest::mouseMove(canvas, canvas->rect().center());
    qApp->processEvents();
    const QString after = m_w->pointerReadout();

    QVERIFY2(after != before,
             qPrintable(QStringLiteral("moving over the canvas left the readout at \"%1\"")
                            .arg(before)));
    QVERIFY(after.endsWith(QStringLiteral("mm")));
    shot(m_w, QStringLiteral("06-pointer-over-canvas"));
}

void ShellTest::viewMenuTogglesCanvasFurniture()
{
    // The View menu's checkable items have to be wired to the canvas, not just
    // present. Find them by the ids the spec gives them.
    CanvasView *canvas = m_w->canvas();
    QAction *grid = nullptr;
    for (QAction *a : m_w->findChildren<QAction *>()) {
        if (a->isCheckable() && a->text().remove(QLatin1Char('&')) == QStringLiteral("Grid"))
            grid = a;
    }
    QVERIFY2(grid, "the View menu has no checkable Grid item");

    const bool was = canvas->showGrid();
    QCOMPARE(grid->isChecked(), was);
    grid->trigger();
    QCOMPARE(canvas->showGrid(), !was);
    grid->trigger();
    QCOMPARE(canvas->showGrid(), was);
}

// --------------------------------------------------------------- drawing ---

void ShellTest::reset()
{
    m_w->editor()->reset(Doc::Document::blank());
    m_w->selectTool(QStringLiteral("pointer"));
    m_w->canvas()->setZoom(1.0);
    m_w->canvas()->fitPage();
    qApp->processEvents();
}

QPointF ShellTest::screenFor(QPointF doc) const
{
    return m_w->canvas()->viewport().docToScreen(doc);
}

void ShellTest::draggingWithAShapeToolDrawsIt()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 0);

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(100, 100)), screenFor(QPointF(300, 220)));

    const QVector<int> ids = Doc::allIds(ed->doc());
    QCOMPARE(ids.size(), 1);
    // The new object is selected, so the context toolbar and the handles are
    // immediately about it.
    QCOMPARE(ed->selection(), ids);

    const QRectF box = Doc::worldBounds(ed->doc(), ids.first());
    QVERIFY2(qAbs(box.width() - 200) < 2 && qAbs(box.height() - 120) < 2,
             qPrintable(QStringLiteral("drew %1 x %2, expected 200 x 120")
                                .arg(box.width())
                                .arg(box.height())));
    QVERIFY2(qAbs(box.left() - 100) < 2 && qAbs(box.top() - 100) < 2,
             qPrintable(QStringLiteral("drew at %1,%2").arg(box.left()).arg(box.top())));

    // Geometry in local space, nothing baked in: the rectangle reports its own
    // clean size whatever its transform.
    const Doc::Node *n = Doc::find(ed->doc(), ids.first());
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Rect);
    QVERIFY(qAbs(n->w - 200) < 2);

    // And it is one undo entry, not one per mouse-move.
    QCOMPARE(ed->undoStack()->count(), 1);
    shot(m_w, QStringLiteral("10-drew-a-rectangle"));
}

void ShellTest::everyShapeToolDrawsItsOwnShape()
{
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    for (const QString &shape : Shapes::known()) {
        reset();
        QVERIFY2(m_w->selectTool(shape), qPrintable(shape));
        drag(canvas, screenFor(QPointF(120, 150)), screenFor(QPointF(320, 310)));

        const QVector<int> ids = Doc::allIds(ed->doc());
        QVERIFY2(ids.size() == 1,
                 qPrintable(QStringLiteral("the %1 tool drew %2 objects").arg(shape).arg(
                         ids.size())));
        const QRectF box = Doc::worldBounds(ed->doc(), ids.first());
        QVERIFY2(qAbs(box.width() - 200) < 2 && qAbs(box.height() - 160) < 2,
                 qPrintable(QStringLiteral("%1 came out %2 x %3")
                                    .arg(shape)
                                    .arg(box.width())
                                    .arg(box.height())));
    }
}

void ShellTest::theCanvasShowsWhatWasDrawn()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    canvas->setFillPaint(Doc::Paint::solid(QColor(Qt::red)));
    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(120, 140)), screenFor(QPointF(360, 300)));
    ed->clearSelection(); // so the handles are not what we are looking at
    qApp->processEvents();

    const QImage shown = canvas->grab().toImage();
    const QPoint middle = screenFor(QPointF(240, 220)).toPoint();
    const QColor pixel = shown.pixelColor(middle);
    QVERIFY2(pixel.red() > 180 && pixel.green() < 80 && pixel.blue() < 80,
             qPrintable(QStringLiteral("the middle of a red rectangle came out %1")
                                .arg(pixel.name())));
    shot(m_w, QStringLiteral("11-red-rectangle-on-the-canvas"));
}

void ShellTest::clickSelectsAndDragMoves()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(100, 100)), screenFor(QPointF(260, 220)));
    const int id = Doc::allIds(ed->doc()).first();

    QVERIFY(m_w->selectTool(QStringLiteral("pointer")));
    ed->clearSelection();

    // Clicking empty pasteboard selects nothing; clicking the object selects it.
    QTest::mouseClick(canvas, Qt::LeftButton, {}, screenFor(QPointF(600, 900)).toPoint());
    qApp->processEvents();
    QVERIFY(ed->selection().isEmpty());

    QTest::mouseClick(canvas, Qt::LeftButton, {}, screenFor(QPointF(180, 160)).toPoint());
    qApp->processEvents();
    QCOMPARE(ed->selection(), QVector<int>({id}));
    // §7.1: the Pointer row is selection-dependent, and now there is a
    // selection model for it to depend on.
    QVERIFY(m_w->statusToolName().contains(QStringLiteral("Pointer")));

    const QRectF before = Doc::worldBounds(ed->doc(), id);
    // Snapping is on, so move a long way to a place no grid line or page edge
    // will pull the result off the expected spot.
    const Doc::Snap off{false, false, false, false, false, 7};
    ed->setSnap(off);
    drag(canvas, screenFor(QPointF(180, 160)), screenFor(QPointF(380, 410)));
    const QRectF after = Doc::worldBounds(ed->doc(), id);

    QVERIFY2(qAbs((after.left() - before.left()) - 200) < 2
                     && qAbs((after.top() - before.top()) - 250) < 2,
             qPrintable(QStringLiteral("moved by %1,%2 instead of 200,250")
                                .arg(after.left() - before.left())
                                .arg(after.top() - before.top())));
    QVERIFY(qAbs(after.width() - before.width()) < 0.01); // a move is not a resize
    shot(m_w, QStringLiteral("12-moved-with-the-pointer"));
}

void ShellTest::dragAHandleToResize()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();
    ed->setSnap(Doc::Snap{false, false, false, false, false, 7});

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(100, 100)), screenFor(QPointF(300, 200)));
    const int id = Doc::allIds(ed->doc()).first();
    QVERIFY(m_w->selectTool(QStringLiteral("pointer")));

    const Handles::Frame frame = Handles::frameFor(ed->doc(), {id});
    QVERIFY(frame.valid);
    const QPointF se = Handles::screenPos(frame, canvas->viewport(), Handles::Kind::SE);

    // Drag the bottom-right handle down and right; the top-left must not move,
    // because a scale drag pivots about the opposite handle.
    drag(canvas, se, se + QPointF(100, 50));
    const QRectF box = Doc::worldBounds(ed->doc(), id);
    QVERIFY2(qAbs(box.left() - 100) < 1 && qAbs(box.top() - 100) < 1,
             qPrintable(QStringLiteral("the pivot corner moved to %1,%2")
                                .arg(box.left())
                                .arg(box.top())));
    QVERIFY2(box.width() > 240 && box.height() > 130,
             qPrintable(QStringLiteral("resized to %1 x %2").arg(box.width()).arg(box.height())));

    // The geometry is untouched; only the transform changed.
    const Doc::Node *n = Doc::find(ed->doc(), id);
    QVERIFY(n);
    QVERIFY(qAbs(n->w - 200) < 2);
    shot(m_w, QStringLiteral("13-resized-by-a-handle"));
}

void ShellTest::theRotationGripRotates()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(200, 200)), screenFor(QPointF(400, 300)));
    const int id = Doc::allIds(ed->doc()).first();
    QVERIFY(m_w->selectTool(QStringLiteral("pointer")));

    const Handles::Frame frame = Handles::frameFor(ed->doc(), {id});
    const QPointF grip = Handles::screenPos(frame, canvas->viewport(), Handles::Kind::Rotate);
    const QPointF centre = Handles::screenPos(frame, canvas->viewport(), Handles::Kind::None);

    // Swing the grip a quarter turn round the centre.
    const QPointF quarter = centre + QPointF(grip.y() - centre.y(), -(grip.x() - centre.x()));
    drag(canvas, grip, quarter);

    const Doc::Node *n = Doc::find(ed->doc(), id);
    QVERIFY(n);
    const Geom::Decomposed d = Geom::decompose(Doc::worldTransform(ed->doc(), id));
    QVERIFY2(qAbs(qAbs(d.rotation) - 90) < 6,
             qPrintable(QStringLiteral("rotated %1°, expected about 90").arg(d.rotation)));
    // Its own geometry is still a clean 200 x 100.
    QVERIFY(qAbs(n->w - 200) < 2);
    QVERIFY(qAbs(n->h - 100) < 2);
    shot(m_w, QStringLiteral("14-rotated-by-the-grip"));
}

void ShellTest::marqueeSelectsAndDeleteRemoves()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(100, 100)), screenFor(QPointF(180, 180)));
    drag(canvas, screenFor(QPointF(220, 100)), screenFor(QPointF(300, 180)));
    drag(canvas, screenFor(QPointF(100, 400)), screenFor(QPointF(180, 480)));
    QCOMPARE(Doc::allIds(ed->doc()).size(), 3);

    QVERIFY(m_w->selectTool(QStringLiteral("pointer")));
    ed->clearSelection();
    // A marquee round the top two only.
    drag(canvas, screenFor(QPointF(60, 60)), screenFor(QPointF(340, 220)));
    QCOMPARE(ed->selection().size(), 2);

    QTest::keyClick(canvas, Qt::Key_Delete);
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);

    // And undo brings them back, reselected.
    ed->undoStack()->undo();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 3);
    QCOMPARE(ed->selection().size(), 2);
}

void ShellTest::pencilDrawsAFreehandPath()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("pencil")));
    // A curve, not a straight drag, so the path has to carry real points.
    const QPointF start = screenFor(QPointF(120, 500));
    QTest::mousePress(canvas, Qt::LeftButton, {}, start.toPoint());
    for (int i = 1; i <= 40; ++i) {
        const qreal x = 120 + i * 8;
        const qreal y = 500 + 60 * std::sin(i / 4.0);
        QTest::mouseMove(canvas, screenFor(QPointF(x, y)).toPoint());
    }
    QTest::mouseRelease(canvas, Qt::LeftButton, {}, screenFor(QPointF(440, 500)).toPoint());
    qApp->processEvents();

    const QVector<int> ids = Doc::allIds(ed->doc());
    QCOMPARE(ids.size(), 1);
    const Doc::Node *n = Doc::find(ed->doc(), ids.first());
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Path);
    QVERIFY2(n->cmds.size() > 10,
             qPrintable(QStringLiteral("the stroke kept only %1 points").arg(n->cmds.size())));
    QCOMPARE(n->fill.kind, Doc::Paint::None); // a pencil stroke is a line, not an area
    shot(m_w, QStringLiteral("15-pencil-stroke"));
}

void ShellTest::theLineToolDrawsALine()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();
    ed->setSnap(Doc::Snap{false, false, false, false, false, 7});

    QVERIFY(m_w->selectTool(QStringLiteral("straight-line")));
    drag(canvas, screenFor(QPointF(150, 600)), screenFor(QPointF(450, 720)));

    const QVector<int> ids = Doc::allIds(ed->doc());
    QCOMPARE(ids.size(), 1);
    const Doc::Node *n = Doc::find(ed->doc(), ids.first());
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Line);
    // Local geometry starts at the origin and the transform carries the start.
    QCOMPARE(n->p1, QPointF(0, 0));
    QVERIFY(qAbs(n->p2.x() - 300) < 2);
    QVERIFY(qAbs(n->p2.y() - 120) < 2);
}

void ShellTest::undoAndRedoFromTheEditMenu()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QAction *undo = m_w->menuAction(QStringLiteral("Edit ▸ Undo"));
    QAction *redo = m_w->menuAction(QStringLiteral("Edit ▸ Redo"));
    QVERIFY2(undo && redo, "the Edit menu has no Undo/Redo item");
    QVERIFY2(!undo->isEnabled(), "Undo is enabled with nothing to undo");

    QVERIFY(m_w->selectTool(QStringLiteral("ellipse")));
    drag(canvas, screenFor(QPointF(100, 100)), screenFor(QPointF(260, 260)));
    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);

    QVERIFY(undo->isEnabled());
    // The item says what it will undo, rather than just "Undo".
    QVERIFY2(undo->text().contains(QStringLiteral("Ellipse")),
             qPrintable(QStringLiteral("Undo reads \"%1\"").arg(undo->text())));

    undo->trigger();
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 0);
    QVERIFY(redo->isEnabled());

    redo->trigger();
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);
}

void ShellTest::saveAndReopenKeepsTheDrawing()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("star")));
    drag(canvas, screenFor(QPointF(120, 120)), screenFor(QPointF(320, 320)));
    QVERIFY(m_w->selectTool(QStringLiteral("ellipse")));
    drag(canvas, screenFor(QPointF(360, 140)), screenFor(QPointF(500, 280)));

    const Doc::Document before = ed->doc();
    QVERIFY2(ed->isDirty(), "a drawing with two new objects is not marked dirty");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("drawing.jai"));
    QVERIFY(m_w->saveTo(path));
    QVERIFY2(!ed->isDirty(), "saving did not clear the dirty flag");
    QVERIFY(QFileInfo::exists(path));

    m_w->editor()->reset(Doc::Document::blank());
    QCOMPARE(Doc::allIds(ed->doc()).size(), 0);

    QVERIFY(m_w->openFile(path));
    QVERIFY2(ed->doc() == before, "the reopened drawing is not the one that was saved");
    QVERIFY2(!ed->isDirty(), "opening a file must clear the dirty flag");
    QCOMPARE(ed->undoStack()->count(), 0);

    // SVG out and back keeps the object count and the page size.
    const QString svg = dir.filePath(QStringLiteral("drawing.svg"));
    QVERIFY(m_w->exportSvg(svg));
    QVERIFY(m_w->importSvg(svg));
    QCOMPARE(Doc::allIds(ed->doc()).size(), 2);
    QVERIFY(qAbs(ed->doc().pages.first().width - before.pages.first().width) < 0.01);
}

void ShellTest::exportProducesAPictureOfThePage()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    canvas->setFillPaint(Doc::Paint::solid(QColor(Qt::blue)));
    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(0, 0)), screenFor(QPointF(400, 400)));

    // 96dpi is 1:1 with document pixels, so the page comes out A4-sized.
    const QImage at96 = canvas->renderPage(96);
    QCOMPARE(at96.width(), 794);
    QCOMPARE(at96.height(), 1123);
    QCOMPARE(at96.pixelColor(200, 200), QColor(Qt::blue));
    QCOMPARE(at96.pixelColor(600, 900), QColor(Qt::white));

    // 300dpi is the same picture, larger — the same scene walk with a different
    // base matrix.
    const QImage at300 = canvas->renderPage(300);
    QCOMPARE(at300.width(), qRound(793.701 * 300 / 96.0));
    QCOMPARE(at300.pixelColor(625, 625), QColor(Qt::blue));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString png = dir.filePath(QStringLiteral("page.png"));
    QVERIFY(m_w->exportPng(png, 150));
    QImage back(png);
    QVERIFY(!back.isNull());
    QCOMPARE(back.width(), qRound(793.701 * 150 / 96.0));
}

void ShellTest::wheelZoomHoldsThePointUnderTheCursor()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    const QPointF anchor(canvas->width() * 0.3, canvas->height() * 0.7);
    const QPointF docBefore = canvas->viewport().screenToDoc(anchor);
    const qreal zoomBefore = canvas->zoom();

    canvas->zoomBy(2.0, anchor);
    qApp->processEvents();

    QVERIFY(canvas->zoom() > zoomBefore);
    const QPointF docAfter = canvas->viewport().screenToDoc(anchor);
    QVERIFY2(QLineF(docBefore, docAfter).length() < 1e-6,
             "zooming moved the document point under the cursor");
}

void ShellTest::penDrawsBezierCurves()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("pen")));
    QCOMPARE(canvas->penMode(), CanvasView::PenMode::Smooth);

    // Click-drag at each node is what makes this a Bézier tool: the drag pulls
    // the handles out of the node it just placed.
    drag(canvas, screenFor(QPointF(120, 300)), screenFor(QPointF(160, 240)));
    drag(canvas, screenFor(QPointF(300, 300)), screenFor(QPointF(340, 360)));
    drag(canvas, screenFor(QPointF(460, 240)), screenFor(QPointF(500, 200)));
    QVERIFY2(canvas->penActive(), "the pen forgot it was mid-curve");
    shot(m_w, QStringLiteral("31-pen-in-progress"));

    QTest::keyClick(canvas, Qt::Key_Return);
    qApp->processEvents();
    QVERIFY(!canvas->penActive());

    const QVector<int> ids = Doc::allIds(ed->doc());
    QCOMPARE(ids.size(), 1);
    const Doc::Node *n = Doc::find(ed->doc(), ids.first());
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Path);

    int cubics = 0;
    for (const Doc::PathCmd &c : n->cmds) {
        if (c.k == 'C')
            ++cubics;
    }
    QVERIFY2(cubics >= 2, qPrintable(QStringLiteral("%1 cubic segments of %2 commands")
                                             .arg(cubics)
                                             .arg(n->cmds.size())));
    const QVector<Curve::Sub> subs = Curve::fromCmds(n->cmds);
    QCOMPARE(subs.size(), 1);
    QCOMPARE(subs.first().anchors.size(), 3);
    QVERIFY(!subs.first().closed);
    // The middle node was dragged, so it is not a corner.
    QVERIFY(Curve::kindAt(subs.first(), 1) != Curve::Kind::Sharp);

    // Line mode is the opt-out: same gestures, corners only.
    reset();
    QVERIFY(m_w->selectTool(QStringLiteral("pen")));
    canvas->setPenMode(CanvasView::PenMode::Line);
    drag(canvas, screenFor(QPointF(120, 300)), screenFor(QPointF(160, 240)));
    drag(canvas, screenFor(QPointF(300, 300)), screenFor(QPointF(340, 360)));
    QTest::keyClick(canvas, Qt::Key_Return);
    qApp->processEvents();
    const Doc::Node *line = Doc::find(ed->doc(), Doc::allIds(ed->doc()).first());
    QVERIFY(line);
    for (const Doc::PathCmd &c : line->cmds)
        QVERIFY2(c.k != 'C', "Line mode produced a curve");
}

void ShellTest::clickingTheFirstNodeClosesThePenCurve()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("pen")));
    const QPointF first = screenFor(QPointF(200, 200));
    QTest::mouseClick(canvas, Qt::LeftButton, {}, first.toPoint());
    QTest::mouseClick(canvas, Qt::LeftButton, {}, screenFor(QPointF(400, 220)).toPoint());
    QTest::mouseClick(canvas, Qt::LeftButton, {}, screenFor(QPointF(320, 400)).toPoint());
    QTest::mouseClick(canvas, Qt::LeftButton, {}, first.toPoint());
    qApp->processEvents();

    QVERIFY(!canvas->penActive());
    const Doc::Node *n = Doc::find(ed->doc(), Doc::allIds(ed->doc()).first());
    QVERIFY(n);
    const QVector<Curve::Sub> subs = Curve::fromCmds(n->cmds);
    QCOMPARE(subs.size(), 1);
    QVERIFY2(subs.first().closed, "clicking the first node did not close the curve");
    QCOMPARE(subs.first().anchors.size(), 3);
    // A closed curve is an area, so it gets the fill a closed shape would.
    QCOMPARE(n->fill.kind, Doc::Paint::Solid);
}

void ShellTest::theNodeToolMovesNodesAndHandles()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    // A rectangle, converted: that is the normal route to a curve.
    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(150, 150)), screenFor(QPointF(450, 350)));
    const int id = Doc::allIds(ed->doc()).first();
    QCOMPARE(ed->convertSelectionToCurves(), 1);
    QCOMPARE(Doc::find(ed->doc(), id)->type, Doc::NodeType::Path);

    QVERIFY(m_w->selectTool(QStringLiteral("node")));
    QCOMPARE(canvas->curveTarget(), id);
    QCOMPARE(canvas->nodeCount(), 4);
    QVERIFY(canvas->nodeSelection().isEmpty());

    // Drag the top-left node down and right. It is a node move, so the
    // rectangle's own transform must not change — the geometry does.
    const QTransform was = Doc::find(ed->doc(), id)->t;
    drag(canvas, screenFor(QPointF(150, 150)), screenFor(QPointF(200, 200)));
    QCOMPARE(canvas->nodeSelection().size(), 1);
    QCOMPARE(Doc::find(ed->doc(), id)->t, was);
    QCOMPARE(canvas->nodeCount(), 4); // moved, not added to
    // The node that was dragged is where it was dropped. The other three are
    // untouched, so the bounding box barely changes — asserting on the box
    // would pass for a drag that moved the whole object instead.
    const QVector<QPointF> dropped =
            Curve::anchorPoints(Curve::fromCmds(Doc::find(ed->doc(), id)->cmds));
    const QPointF world = Doc::worldTransform(ed->doc(), id)
                                  .map(dropped.at(canvas->nodeSelection().first()));
    QVERIFY2(QLineF(world, QPointF(200, 200)).length() < 10,
             qPrintable(QStringLiteral("the node landed at %1,%2")
                                .arg(world.x())
                                .arg(world.y())));
    QVERIFY2(qAbs(Doc::worldBounds(ed->doc(), id).right() - 450) < 1.0,
             "the far side of the shape moved too");
    shot(m_w, QStringLiteral("32-node-moved"));

    // Make it smooth, then drag a handle. A smooth node keeps its handles
    // collinear through the drag, which is the whole point of the type.
    canvas->nodeSetKind(Curve::Kind::Symmetric);
    qApp->processEvents();
    QCOMPARE(canvas->nodeKind(), Curve::Kind::Symmetric);

    const QVector<Curve::Sub> subs = Curve::fromCmds(Doc::find(ed->doc(), id)->cmds);
    const Curve::Site site = Curve::siteAt(subs, canvas->nodeSelection().first());
    const Curve::Anchor &a = subs.at(site.sub).anchors.at(site.index);
    QVERIFY(a.hasOut);
    const QTransform toScreen =
            Geom::mul(canvas->viewport().matrix(), Doc::worldTransform(ed->doc(), id));
    drag(canvas, toScreen.map(a.out), toScreen.map(a.out) + QPointF(40, -30));
    qApp->processEvents();

    const QVector<Curve::Sub> after = Curve::fromCmds(Doc::find(ed->doc(), id)->cmds);
    const Curve::Anchor &moved = after.at(site.sub).anchors.at(site.index);
    QVERIFY2(QLineF(moved.out, a.out).length() > 5, "the handle did not move");
    QCOMPARE(Curve::kindAt(after.at(site.sub), site.index), Curve::Kind::Symmetric);
    shot(m_w, QStringLiteral("33-node-handle"));
}

void ShellTest::theNodeToolsContextButtonsDoTheirJob()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();
    ContextBar *bar = m_w->contextToolbar();

    QVERIFY(m_w->selectTool(QStringLiteral("pen")));
    for (const QPointF &p : {QPointF(150, 200), QPointF(300, 200), QPointF(300, 350)})
        QTest::mouseClick(canvas, Qt::LeftButton, {}, screenFor(p).toPoint());
    QTest::keyClick(canvas, Qt::Key_Return);
    qApp->processEvents();
    const int id = Doc::allIds(ed->doc()).first();

    QVERIFY(m_w->selectTool(QStringLiteral("node")));
    QCOMPARE(canvas->nodeCount(), 3);

    // Click a context-toolbar button by its spec label, the way a hand would.
    const auto press = [&](const char *label, const char *member = nullptr) {
        QWidget *w = bar->control(QLatin1String(label),
                                  member ? QLatin1String(member) : QLatin1String(""));
        auto *b = qobject_cast<QAbstractButton *>(w);
        if (!b) {
            qWarning("the node row has no button for \"%s\"", label);
            return false;
        }
        QTest::mouseClick(b, Qt::LeftButton);
        qApp->processEvents();
        return true;
    };

    // Select All Nodes, then Add Node: both are buttons the spec declares, and
    // both now do something.
    QVERIFY(press("Select All Nodes"));
    QCOMPARE(canvas->nodeSelection().size(), 3);

    QVERIFY(press("Add Node"));
    QCOMPARE(canvas->nodeCount(), 4);
    QCOMPARE(canvas->nodeSelection().size(), 1);

    QVERIFY(press("Delete Node"));
    QCOMPARE(canvas->nodeCount(), 3);

    QVERIFY(press("Close Curve"));
    QVERIFY(Curve::fromCmds(Doc::find(ed->doc(), id)->cmds).first().closed);

    QVERIFY(press("Node type", "Symmetric"));
    QVERIFY(press("Select All Nodes"));
    QVERIFY(press("Node type", "Sharp"));
    const QVector<Curve::Sub> sharp = Curve::fromCmds(Doc::find(ed->doc(), id)->cmds);
    for (int i = 0; i < sharp.first().anchors.size(); ++i)
        QCOMPARE(Curve::kindAt(sharp.first(), i), Curve::Kind::Sharp);

    QVERIFY(press("Break Curve"));
    QVERIFY(!Curve::fromCmds(Doc::find(ed->doc(), id)->cmds).first().closed);

    // Reverse turns the node order round. The break left the start node
    // duplicated at both ends, so it is the *second* node that has to move.
    const QVector<Curve::Anchor> was =
            Curve::fromCmds(Doc::find(ed->doc(), id)->cmds).first().anchors;
    QVERIFY(press("Reverse Curve"));
    const QVector<Curve::Anchor> now =
            Curve::fromCmds(Doc::find(ed->doc(), id)->cmds).first().anchors;
    QCOMPARE(now.size(), was.size());
    for (int i = 0; i < now.size(); ++i)
        QCOMPARE(now.at(i).p, was.at(was.size() - 1 - i).p);
    QVERIFY2(now.at(1).p != was.at(1).p, "Reverse Curve left the node order alone");
    shot(m_w, QStringLiteral("34-node-context-row"));
}

void ShellTest::booleanOperationsFromTheArrangeMenu()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(150, 200)), screenFor(QPointF(350, 400)));
    QVERIFY(m_w->selectTool(QStringLiteral("ellipse")));
    drag(canvas, screenFor(QPointF(250, 300)), screenFor(QPointF(450, 500)));
    const QVector<int> ids = Doc::allIds(ed->doc());
    QCOMPARE(ids.size(), 2);

    ed->setSelection(ids);
    QAction *unite = m_w->menuAction(QStringLiteral("Arrange ▸ Join ▸ Add"));
    QVERIFY2(unite, "Arrange ▸ Join ▸ Add is not in the menu");
    unite->trigger();
    qApp->processEvents();

    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);
    const Doc::Node *n = Doc::find(ed->doc(), Doc::allIds(ed->doc()).first());
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Path);
    // The union of the two covers both, and is not simply one of them.
    const QRectF box = Doc::worldBounds(ed->doc(), n->id);
    QVERIFY2(box.width() > 250 && box.height() > 250,
             qPrintable(QStringLiteral("union is %1x%2").arg(box.width()).arg(box.height())));
    shot(m_w, QStringLiteral("35-boolean-add"));

    m_w->menuAction(QStringLiteral("Edit ▸ Undo"))->trigger();
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 2);
}

void ShellTest::convertToCurvesFromTheFormatMenu()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    QVERIFY(m_w->selectTool(QStringLiteral("ellipse")));
    drag(canvas, screenFor(QPointF(200, 200)), screenFor(QPointF(400, 340)));
    const int id = Doc::allIds(ed->doc()).first();
    const QRectF before = Doc::worldBounds(ed->doc(), id);

    QAction *convert = m_w->menuAction(QStringLiteral("Format ▸ Convert to Curves"));
    QVERIFY2(convert, "Format ▸ Convert to Curves is not in the menu");
    convert->trigger();
    qApp->processEvents();

    const Doc::Node *n = Doc::find(ed->doc(), id);
    QVERIFY(n);
    QCOMPARE(n->type, Doc::NodeType::Path);
    const QRectF after = Doc::worldBounds(ed->doc(), id);
    // Nothing moved: this is a change of representation, not of the drawing.
    QVERIFY2(qAbs(after.x() - before.x()) < 0.6 && qAbs(after.width() - before.width()) < 1.2,
             qPrintable(QStringLiteral("%1,%2 %3x%4 became %5,%6 %7x%8")
                                .arg(before.x()).arg(before.y())
                                .arg(before.width()).arg(before.height())
                                .arg(after.x()).arg(after.y())
                                .arg(after.width()).arg(after.height())));
}

void ShellTest::standardToolbarButtonsRunTheirMenuItem()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    const auto buttonFor = [this](const char *label) -> QAbstractButton * {
        QWidget *host = m_w->standardControl(QString::fromUtf8(label));
        if (!host)
            return nullptr;
        return host->findChild<QAbstractButton *>();
    };

    QAbstractButton *undo = buttonFor("Undo");
    QVERIFY2(undo, "the standard toolbar has no Undo button");
    QVERIFY2(!undo->isEnabled(), "Undo is clickable with nothing to undo");

    QVERIFY(m_w->selectTool(QStringLiteral("square")));
    drag(canvas, screenFor(QPointF(120, 120)), screenFor(QPointF(260, 240)));
    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);
    QVERIFY2(undo->isEnabled(), "Undo did not come alive after an edit");

    QTest::mouseClick(undo, Qt::LeftButton);
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 0);

    QAbstractButton *redo = buttonFor("Redo");
    QVERIFY(redo && redo->isEnabled());
    QTest::mouseClick(redo, Qt::LeftButton);
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 1);

    // Copy then Paste through the buttons, not the menu.
    ed->setSelection(Doc::allIds(ed->doc()));
    QAbstractButton *copy = buttonFor("Copy");
    QAbstractButton *paste = buttonFor("Paste");
    QVERIFY(copy && paste);
    QTest::mouseClick(copy, Qt::LeftButton);
    QTest::mouseClick(paste, Qt::LeftButton);
    qApp->processEvents();
    QCOMPARE(Doc::allIds(ed->doc()).size(), 2);

    // Group, through the button.
    ed->setSelection(Doc::allIds(ed->doc()));
    QAbstractButton *group = buttonFor("Group");
    QVERIFY(group);
    QTest::mouseClick(group, Qt::LeftButton);
    qApp->processEvents();
    const Doc::Page *page = ed->doc().page();
    QVERIFY(page);
    QCOMPARE(page->layers.first().children.size(), 1);
    QCOMPARE(page->layers.first().children.first().type, Doc::NodeType::Group);
}

void ShellTest::thePencilSmoothnessSliderChangesTheFit()
{
    reset();
    CanvasView *canvas = m_w->canvas();
    Editor *ed = m_w->editor();

    const auto scribble = [&] {
        m_w->selectTool(QStringLiteral("pencil"));
        const QPointF start = screenFor(QPointF(120, 400));
        QTest::mousePress(canvas, Qt::LeftButton, {}, start.toPoint());
        for (int i = 1; i <= 60; ++i) {
            const qreal x = 120 + i * 5;
            const qreal y = 400 + 50 * std::sin(i / 5.0);
            QTest::mouseMove(canvas, screenFor(QPointF(x, y)).toPoint());
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, screenFor(QPointF(420, 400)).toPoint());
        qApp->processEvents();
        const Doc::Node *n = Doc::find(ed->doc(), Doc::allIds(ed->doc()).first());
        return n ? n->cmds : QVector<Doc::PathCmd>();
    };

    canvas->setPencilSmoothness(100);
    const QVector<Doc::PathCmd> loose = scribble();
    reset();
    canvas->setPencilSmoothness(0);
    const QVector<Doc::PathCmd> tight = scribble();

    QVERIFY(!loose.isEmpty() && !tight.isEmpty());
    // Fitted: cubics at high smoothness, corners at zero.
    QVERIFY2(loose.at(1).k == 'C', "a smooth freehand stroke is not fitted to curves");
    QCOMPARE(tight.at(1).k, 'L');
    QVERIFY2(loose.size() < tight.size(),
             qPrintable(QStringLiteral("%1 commands at 100, %2 at 0")
                                .arg(loose.size())
                                .arg(tight.size())));
}

void ShellTest::minimumWindowIsUsable()
{
    // §2: 1024x700 is the stated floor. At the floor every region must still
    // be on screen and the canvas must still have room.
    QCOMPARE(m_w->minimumSize(), QSize(tk("win-min-w"), tk("win-min-h")));

    MainWindow small;
    small.resize(tk("win-min-w"), tk("win-min-h"));
    small.show();
    QVERIFY(QTest::qWaitForWindowExposed(&small));

    shot(&small, QStringLiteral("07-minimum-window"));
    QVERIFY(small.canvas()->width() > 400);
    QVERIFY(small.canvas()->height() > 300);
    for (const char *name : {"standardToolbar", "contextToolbar", "toolColumn", "statusBar",
                             "hintBar", "studioDock"}) {
        QWidget *region = regionNamed(&small, QLatin1String(name));
        QVERIFY2(region, name);
        QVERIFY2(region->isVisible(),
                 qPrintable(QStringLiteral("%1 is not visible at the minimum window size")
                                .arg(QLatin1String(name))));
        const QRect r = QRect(region->mapTo(&small, QPoint()), region->size());
        QVERIFY2(small.rect().contains(r),
                 qPrintable(QStringLiteral("%1 hangs outside the minimum window: %2 vs %3")
                                .arg(QLatin1String(name))
                                .arg(QString::number(r.right()))
                                .arg(QString::number(small.rect().right()))));
    }
}

void ShellTest::windowRendersSomething()
{
    // A window can be laid out correctly and still paint nothing. Grab it and
    // check there is real variation, and that the canvas area is not the same
    // flat colour as the chrome around it.
    const QImage shot = m_w->grab().toImage();
    QCOMPARE(shot.size(), m_w->size() * shot.devicePixelRatio());

    QSet<QRgb> colours;
    for (int y = 0; y < shot.height(); y += 4)
        for (int x = 0; x < shot.width(); x += 4)
            colours.insert(shot.pixel(x, y));
    QVERIFY2(colours.size() > 50,
             qPrintable(QStringLiteral("the window painted only %1 distinct colours")
                            .arg(colours.size())));

    // The page is white in both themes (§12), so the middle of the canvas must
    // be near-white whichever theme is loaded.
    const QImage page = m_w->canvas()->grab().toImage();
    const QColor mid = page.pixelColor(page.width() / 2, page.height() / 2);
    QVERIFY2(mid.lightness() > 200,
             qPrintable(QStringLiteral("the page is not white: %1").arg(mid.name())));
}

void ShellTest::cleanupTestCase()
{
    // By now the window has built every tool row, every menu and every panel.
    // Any token the app asked for that the token file does not define was
    // silently answered with 0 or magenta, so name them here.
    const QStringList unknown = Tokens::unknownTokens();
    QVERIFY2(unknown.isEmpty(),
             qPrintable(QStringLiteral("the app asked for tokens that do not exist: %1")
                            .arg(unknown.join(QStringLiteral(", ")))));

    const QStringList missingIcons = Icons::missing();
    QVERIFY2(missingIcons.isEmpty(),
             qPrintable(QStringLiteral("the spec names icons that are not in assets/icons: %1")
                            .arg(missingIcons.join(QStringLiteral(", ")))));
}

QTEST_MAIN(ShellTest)
#include "tst_shell.moc"
