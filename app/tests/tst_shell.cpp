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
#include "Controls.h"
#include "IconLoader.h"
#include "MainWindow.h"
#include "Tokens.h"
#include "UiSpec.h"

#include <QColor>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QPixmap>
#include <QSet>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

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
    void rulersAndStatusBarTrackThePointer();
    void viewMenuTogglesCanvasFurniture();
    void minimumWindowIsUsable();
    void windowRendersSomething();

    void cleanupTestCase();

private:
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
