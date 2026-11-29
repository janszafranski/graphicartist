// just a... ILLUSTRATION — engine tests.
//
// The rules these pin are the ones docs/FORMATS.md says were learned the hard
// way: multiplication order, decompose over reflections, zoomAt holding a
// screen point still, world-space edits through a scaled group, the ZIP epoch,
// and the round trips. The Vitest suite that originally caught them did not
// survive the stack change; the rules did, and this is where they live now.
//
// No window is involved. `ctest --test-dir app/build` runs it next to the GUI
// smoke test.

#include "doc/Doc.h"
#include "doc/Editor.h"
#include "doc/Shapes.h"
#include "geom/Geom.h"
#include "io/Jai.h"
#include "io/Svg.h"
#include "io/Zip.h"
#include "render/Handles.h"
#include "render/Scene.h"
#include "render/Snapping.h"
#include "render/Viewport.h"

#include <QImage>
#include <QPainter>
#include <QTest>
#include <QUndoStack>

using namespace Doc;

namespace {

bool nearly(qreal a, qreal b, qreal tol = 1e-6)
{
    return qAbs(a - b) <= tol;
}

bool nearly(QPointF a, QPointF b, qreal tol = 1e-6)
{
    return nearly(a.x(), b.x(), tol) && nearly(a.y(), b.y(), tol);
}

Node rect(qreal x, qreal y, qreal w, qreal h)
{
    Node n;
    n.type = NodeType::Rect;
    n.name = QStringLiteral("Rectangle");
    n.t = Geom::translate(x, y);
    n.w = w;
    n.h = h;
    return n;
}

/** One of every node type, each transformed differently, plus guides, a
 *  non-default grid, a drawing scale and a non-default unit — the round-trip
 *  fixture FORMATS §4 asks for. */
Document kitchenSink()
{
    Document d = Document::blank();
    d.title = QStringLiteral("round trip");
    d.units = Geom::Unit::In;
    d.drawingScale = {2, 50};
    d.grid.spacing = 24;
    d.grid.divisions = 4;
    d.grid.visible = true;
    d.snap.toObjects = false;
    d.snap.radius = 11;
    d.guidesVisible = false;

    Page &p = d.pages[0];
    p.margins = {10, 11, 12, 13};
    Guide gx;
    gx.id = d.takeId();
    gx.vertical = true;
    gx.at = 100;
    Guide gy;
    gy.id = d.takeId();
    gy.vertical = false;
    gy.at = 250.5;
    p.guides << gx << gy;

    Layer &l = p.layers[0];

    Node r = rect(40, 50, 120, 80);
    r.id = d.takeId();
    r.rx = 6;
    r.fill = Paint::solid(QColor(0x3f, 0x8e, 0xf0), 0.8);
    r.stroke.width = 2;
    r.stroke.cap = Qt::RoundCap;
    r.stroke.join = Qt::BevelJoin;
    r.stroke.dash = {4, 2};
    l.children << r;

    Node e;
    e.id = d.takeId();
    e.type = NodeType::Ellipse;
    e.name = QStringLiteral("Ellipse");
    e.w = 90;
    e.h = 60;
    e.t = Geom::mul(Geom::translate(200, 90), Geom::rotate(31));
    e.opacity = 0.42;
    l.children << e;

    Node line;
    line.id = d.takeId();
    line.type = NodeType::Line;
    line.name = QStringLiteral("Line");
    line.p1 = QPointF(0, 0);
    line.p2 = QPointF(80, -40);
    line.t = Geom::translate(30, 300);
    line.fill = Paint::none();
    l.children << line;

    Node path;
    path.id = d.takeId();
    path.type = NodeType::Path;
    path.name = QStringLiteral("Path");
    path.evenOdd = false;
    path.t = Geom::mul(Geom::translate(300, 400), Geom::scale(1.5, -1.0)); // a reflection
    PathCmd m;
    m.k = 'M';
    m.p = QPointF(0, 0);
    PathCmd c;
    c.k = 'C';
    c.c1 = QPointF(10, 20);
    c.c2 = QPointF(40, 30);
    c.p = QPointF(60, 0);
    PathCmd lto;
    lto.k = 'L';
    lto.p = QPointF(60, 50);
    PathCmd z;
    z.k = 'Z';
    path.cmds << m << c << lto << z;
    path.locked = true;
    l.children << path;

    Node group;
    group.id = d.takeId();
    group.type = NodeType::Group;
    group.name = QStringLiteral("Group");
    group.t = Geom::mul(Geom::translate(500, 600), Geom::scale(2, 3));
    Node inner = rect(5, 6, 20, 30);
    inner.id = d.takeId();
    inner.visible = false;
    group.children << inner;
    l.children << group;

    reseedNextId(&d);
    return d;
}

} // namespace

class EngineTest : public QObject
{
    Q_OBJECT

private slots:
    // geom
    void multiplicationOrderIsNFirst();
    void decomposeRoundTrips_data();
    void decomposeRoundTrips();
    void unitTableMatchesTheSpec();
    void pointToSegmentDistance();

    // viewport
    void zoomAtHoldsAScreenPointStill();
    void fitRectCentresAndClamps();

    // document and undo
    void worldEditThroughAScaledGroup();
    void dragMergesIntoOneUndoEntry();
    void idsRollBackOnUndo();
    void selectionRidesAlongWithUndo();
    void openingAFileClearsDirtyAndHistory();
    void groupThenUngroupKeepsWorldTransforms();
    void alignAndDistribute();
    void zOrder();

    // hit-testing and handles
    void hitTestPerNodeType();
    void unfilledShapesAreHitOnTheirOutline();
    void toleranceScalesWithZoomAndNodeScale();
    void handlesAreSevenPixelsAtEveryZoom();
    void scaleDragPivotsAboutTheOppositeHandle();
    void marqueeTakesOnlyEnclosedObjects();

    // shapes
    void everySmartShapeHasGeometry();

    // snapping
    void snapsToGridAndGuides();

    // io
    void zipRoundTrip();
    void zipStampsThe1980Epoch();
    void jaiRoundTripsTheWholeDocument();
    void jaiIsByteIdentical();
    void jaiRefusesANewerSchema();
    void jaiDropsAnUnknownNodeType();
    void jaiRaisesNextIdAboveEveryIdPresent();
    void svgRoundTripsThroughAGroup();
    void svgTransformListsApplyLeftToRight();
    void svgPathGrammar();
    void svgQuadraticsConvertExactly();
    void svgArcsAreApproximatedAndSaidSo();
    void renderingTheSameSceneTwiceAtDifferentScales();
};

// ------------------------------------------------------------------- geom ---

void EngineTest::multiplicationOrderIsNFirst()
{
    // Translate then scale: the translation is scaled.
    const QTransform t = Geom::translate(10, 0);
    const QTransform s = Geom::scale(2, 2);

    // mul(s, t) means "t first, then s".
    QVERIFY(nearly(Geom::mul(s, t).map(QPointF(0, 0)), QPointF(20, 0)));
    // The other way round the translation is not scaled.
    QVERIFY(nearly(Geom::mul(t, s).map(QPointF(0, 0)), QPointF(10, 0)));

    // And it is the opposite of Qt's own operator*, which is the whole reason
    // the wrapper exists.
    QCOMPARE(Geom::mul(s, t), t * s);
}

void EngineTest::decomposeRoundTrips_data()
{
    QTest::addColumn<QTransform>("t");
    QTest::newRow("identity") << QTransform();
    QTest::newRow("translate") << Geom::translate(13, -7);
    QTest::newRow("scale") << Geom::scale(2, 3);
    QTest::newRow("rotate") << Geom::rotate(37);
    QTest::newRow("rotate+scale") << Geom::mul(Geom::rotate(37), Geom::scale(2, 3));
    QTest::newRow("reflect x") << Geom::scale(-1, 1);
    QTest::newRow("reflect y") << Geom::scale(1, -1);
    QTest::newRow("reflect both") << Geom::scale(-2, -3);
    QTest::newRow("shear") << QTransform(1, 0, 0.5, 1, 0, 0);
    QTest::newRow("shear+reflect")
            << Geom::mul(QTransform(1, 0, 0.5, 1, 0, 0), Geom::scale(1, -2));
    QTest::newRow("everything")
            << Geom::mul(Geom::translate(100, -40),
                         Geom::mul(Geom::rotate(-115),
                                   Geom::mul(QTransform(1, 0, -0.3, 1, 0, 0),
                                             Geom::scale(1.7, -0.4))));
}

void EngineTest::decomposeRoundTrips()
{
    QFETCH(QTransform, t);
    const QTransform back = Geom::recompose(Geom::decompose(t));
    for (const QPointF &probe : {QPointF(0, 0), QPointF(1, 0), QPointF(0, 1), QPointF(-7, 13)}) {
        QVERIFY2(nearly(t.map(probe), back.map(probe), 1e-9),
                 qPrintable(QStringLiteral("%1,%2 -> %3,%4 but recomposed to %5,%6")
                                    .arg(probe.x())
                                    .arg(probe.y())
                                    .arg(t.map(probe).x())
                                    .arg(t.map(probe).y())
                                    .arg(back.map(probe).x())
                                    .arg(back.map(probe).y())));
    }
}

void EngineTest::unitTableMatchesTheSpec()
{
    QVERIFY(nearly(Geom::perUnit(Geom::Unit::Px), 1.0));
    QVERIFY(nearly(Geom::perUnit(Geom::Unit::In), 96.0));
    QVERIFY(nearly(Geom::perUnit(Geom::Unit::Mm), 96.0 / 25.4));
    QVERIFY(nearly(Geom::perUnit(Geom::Unit::Pt), 96.0 / 72.0));
    QVERIFY(nearly(Geom::perUnit(Geom::Unit::Pc), 16.0));

    // A4 portrait is 793.701 × 1122.52 document pixels.
    QVERIFY(nearly(Geom::fromUnit(210, Geom::Unit::Mm), 793.7007874, 1e-5));
    QVERIFY(nearly(Geom::fromUnit(297, Geom::Unit::Mm), 1122.519685, 1e-5));

    for (Geom::Unit u : {Geom::Unit::Px, Geom::Unit::Mm, Geom::Unit::Cm, Geom::Unit::In,
                         Geom::Unit::Pt, Geom::Unit::Pc})
        QCOMPARE(Geom::unitFromName(Geom::unitName(u)), u);
}

void EngineTest::pointToSegmentDistance()
{
    QVERIFY(nearly(Geom::distanceToSegment(QPointF(0, 5), QPointF(0, 0), QPointF(10, 0)), 5));
    // Beyond the end it is the distance to the endpoint, not to the infinite line.
    QVERIFY(nearly(Geom::distanceToSegment(QPointF(20, 0), QPointF(0, 0), QPointF(10, 0)), 10));
    QVERIFY(nearly(Geom::distanceToSegment(QPointF(3, 4), QPointF(0, 0), QPointF(0, 0)), 5));

    const QVector<QPointF> square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    QVERIFY(Geom::pointInPolygon(QPointF(5, 5), square));
    QVERIFY(!Geom::pointInPolygon(QPointF(15, 5), square));
}

// --------------------------------------------------------------- viewport ---

void EngineTest::zoomAtHoldsAScreenPointStill()
{
    Viewport v;
    v.zoom = 1.3;
    v.origin = QPointF(42, -17);

    for (const QPointF &anchor : {QPointF(0, 0), QPointF(317, 211), QPointF(-40, 900)}) {
        for (qreal z : {0.1, 0.5, 1.0, 2.75, 19.0}) {
            Viewport probe = v;
            const QPointF before = probe.screenToDoc(anchor);
            probe.zoomAt(z, anchor);
            const QPointF after = probe.screenToDoc(anchor);
            QVERIFY2(nearly(before, after, 1e-9),
                     "zoomAt moved the document point under the anchor");
            QVERIFY(nearly(probe.zoom, z));
        }
    }

    // And the clamp still holds the point still.
    Viewport clamped = v;
    clamped.zoomAt(1e9, QPointF(100, 100));
    QVERIFY(nearly(clamped.zoom, Viewport::kMaxZoom));
}

void EngineTest::fitRectCentresAndClamps()
{
    Viewport v;
    v.fitRect(QRectF(0, 0, 800, 400), QSizeF(400, 400), 0);
    QVERIFY(nearly(v.zoom, 0.5));
    // The rect's centre lands in the middle of the view.
    QVERIFY(nearly(v.docToScreen(QPointF(400, 200)), QPointF(200, 200), 1e-9));

    // The matrix and the two mappings agree.
    QVERIFY(nearly(v.matrix().map(QPointF(123, 456)), v.docToScreen(QPointF(123, 456)), 1e-9));
    QVERIFY(nearly(v.screenToDoc(v.docToScreen(QPointF(7, 9))), QPointF(7, 9), 1e-9));
}

// ------------------------------------------------------- document and undo ---

void EngineTest::worldEditThroughAScaledGroup()
{
    // Group two objects, scale the group, move one child, and assert the child
    // moved by exactly the distance asked for in page space (FORMATS §3).
    Editor ed;
    Node a = rect(0, 0, 40, 40);
    Node b = rect(100, 0, 40, 40);
    const int ida = ed.addNode(a, QStringLiteral("A"));
    const int idb = ed.addNode(b, QStringLiteral("B"));
    ed.setSelection({ida, idb});
    ed.groupSelection();
    QCOMPARE(ed.selection().size(), 1);
    const int group = ed.selection().first();

    ed.setSelection({group});
    ed.nudgeSelection(Geom::scale(3, 3), QStringLiteral("Scale group"));

    // The child is now inside a 3× group. Move it 10 page pixels right.
    const Node *g = Doc::find(ed.doc(), group);
    QVERIFY(g);
    const int childId = g->children.first().id;
    const QRectF before = worldBounds(ed.doc(), childId);

    ed.setSelection({childId});
    ed.beginGesture(QStringLiteral("Move"));
    ed.transformSelection(Geom::translate(10, 0));
    ed.endGesture();

    const QRectF after = worldBounds(ed.doc(), childId);
    QVERIFY2(nearly(after.left() - before.left(), 10, 1e-6),
             qPrintable(QStringLiteral("the child moved %1 page px, not 10")
                                .arg(after.left() - before.left())));
    QVERIFY(nearly(after.width(), before.width(), 1e-6));
}

void EngineTest::dragMergesIntoOneUndoEntry()
{
    Editor ed;
    const int id = ed.addNode(rect(0, 0, 50, 50), QStringLiteral("R"));
    ed.setSelection({id});
    const int base = ed.undoStack()->count();

    ed.beginGesture(QStringLiteral("Move"));
    for (int i = 1; i <= 60; ++i)
        ed.transformSelection(Geom::translate(i, 0));
    ed.endGesture();

    QCOMPARE(ed.undoStack()->count(), base + 1); // sixty commits, one entry
    QVERIFY(nearly(worldBounds(ed.doc(), id).left(), 60));

    // A second gesture must not join the first.
    ed.beginGesture(QStringLiteral("Move"));
    ed.transformSelection(Geom::translate(0, 5));
    ed.endGesture();
    QCOMPARE(ed.undoStack()->count(), base + 2);

    ed.undoStack()->undo();
    QVERIFY(nearly(worldBounds(ed.doc(), id).left(), 60));
    ed.undoStack()->undo();
    QVERIFY(nearly(worldBounds(ed.doc(), id).left(), 0));

    // A drag recomputes from the baseline, so returning the pointer returns the
    // object: no accumulated drift.
    ed.undoStack()->redo();
    ed.beginGesture(QStringLiteral("Move"));
    ed.transformSelection(Geom::translate(500, 300));
    ed.transformSelection(Geom::translate(0, 0));
    ed.endGesture();
    QVERIFY(nearly(worldBounds(ed.doc(), id).left(), 60));
}

void EngineTest::idsRollBackOnUndo()
{
    Editor ed;
    const int first = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("A"));
    const int nextBefore = ed.doc().nextId;
    const int second = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("B"));
    QVERIFY(second > first);
    QVERIFY(ed.doc().nextId > nextBefore);

    ed.undoStack()->undo();
    QCOMPARE(ed.doc().nextId, nextBefore); // the counter came back with the object
    QVERIFY(!Doc::find(ed.doc(), second));

    // So the next allocation reissues the same id — and there is only ever one
    // live object with it.
    const int again = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("C"));
    QCOMPARE(again, second);
}

void EngineTest::selectionRidesAlongWithUndo()
{
    Editor ed;
    const int a = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("A"));
    const int b = ed.addNode(rect(20, 0, 10, 10), QStringLiteral("B"));
    ed.setSelection({a, b});
    const int entries = ed.undoStack()->count();

    ed.deleteSelection();
    QVERIFY(ed.selection().isEmpty());
    QCOMPARE(ed.undoStack()->count(), entries + 1);

    ed.undoStack()->undo();
    // Undoing a delete brings the objects back *and* reselects them.
    QCOMPARE(ed.selection(), QVector<int>({a, b}));

    // Selecting is not an edit, so it makes no entry of its own.
    const int before = ed.undoStack()->count();
    ed.setSelection({a});
    ed.clearSelection();
    QCOMPARE(ed.undoStack()->count(), before);
}

void EngineTest::openingAFileClearsDirtyAndHistory()
{
    Editor ed;
    QVERIFY(!ed.isDirty());
    ed.addNode(rect(0, 0, 10, 10), QStringLiteral("A"));
    QVERIFY(ed.isDirty());

    ed.markSaved();
    QVERIFY(!ed.isDirty());
    ed.addNode(rect(0, 0, 10, 10), QStringLiteral("B"));
    QVERIFY(ed.isDirty());
    // Undone back to how it was saved reads as clean.
    ed.undoStack()->undo();
    QVERIFY(!ed.isDirty());

    ed.addNode(rect(0, 0, 10, 10), QStringLiteral("C"));
    ed.reset(kitchenSink(), QStringLiteral("/tmp/x.jai"));
    QVERIFY2(!ed.isDirty(), "opening a file must clear the dirty flag");
    QCOMPARE(ed.undoStack()->count(), 0);
    QVERIFY(ed.selection().isEmpty());
}

void EngineTest::groupThenUngroupKeepsWorldTransforms()
{
    Editor ed;
    const int a = ed.addNode(rect(10, 20, 40, 30), QStringLiteral("A"));
    Node spun = rect(100, 40, 60, 20);
    spun.t = Geom::mul(Geom::translate(100, 40), Geom::rotate(23));
    const int b = ed.addNode(spun, QStringLiteral("B"));

    const QTransform worldA = worldTransform(ed.doc(), a);
    const QTransform worldB = worldTransform(ed.doc(), b);

    ed.setSelection({a, b});
    ed.groupSelection();
    const int group = ed.selection().first();
    const Node *g = Doc::find(ed.doc(), group);
    QVERIFY(g);
    QCOMPARE(g->children.size(), 2);
    QVERIFY2(nearly(worldTransform(ed.doc(), a).dx(), worldA.dx(), 1e-9),
             "grouping moved a member");

    ed.setSelection({group});
    ed.ungroupSelection();
    QCOMPARE(ed.selection().size(), 2);
    QVERIFY(nearly(worldTransform(ed.doc(), a).dx(), worldA.dx(), 1e-9));
    for (qreal m : {worldB.m11(), worldB.m12(), worldB.m21(), worldB.m22()})
        Q_UNUSED(m);
    const QTransform afterB = worldTransform(ed.doc(), b);
    QVERIFY(nearly(afterB.m11(), worldB.m11(), 1e-9));
    QVERIFY(nearly(afterB.m12(), worldB.m12(), 1e-9));
    QVERIFY(nearly(afterB.dx(), worldB.dx(), 1e-9));
    QVERIFY(nearly(afterB.dy(), worldB.dy(), 1e-9));
}

void EngineTest::alignAndDistribute()
{
    Editor ed;
    const int a = ed.addNode(rect(0, 0, 20, 20), QStringLiteral("A"));
    const int b = ed.addNode(rect(50, 10, 20, 20), QStringLiteral("B"));
    const int c = ed.addNode(rect(200, 40, 20, 20), QStringLiteral("C"));

    ed.setSelection({a, b, c});
    ed.alignSelection(Editor::Align::Top);
    for (int id : {a, b, c})
        QVERIFY(nearly(worldBounds(ed.doc(), id).top(), 0));

    ed.distributeSelection(true);
    const qreal ca = worldBounds(ed.doc(), a).center().x();
    const qreal cb = worldBounds(ed.doc(), b).center().x();
    const qreal cc = worldBounds(ed.doc(), c).center().x();
    QVERIFY2(nearly(cb - ca, cc - cb, 1e-6),
             qPrintable(QStringLiteral("gaps %1 and %2").arg(cb - ca).arg(cc - cb)));
}

void EngineTest::zOrder()
{
    Editor ed;
    const int a = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("A"));
    const int b = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("B"));
    const int c = ed.addNode(rect(0, 0, 10, 10), QStringLiteral("C"));

    const auto order = [&] {
        QVector<int> ids;
        for (const Node &n : ed.doc().page()->layers.at(0).children)
            ids << n.id;
        return ids;
    };
    QCOMPARE(order(), QVector<int>({a, b, c}));

    ed.setSelection({a});
    ed.reorderSelection(Editor::Order::Front);
    QCOMPARE(order(), QVector<int>({b, c, a}));
    ed.reorderSelection(Editor::Order::Backward);
    QCOMPARE(order(), QVector<int>({b, a, c}));
    ed.reorderSelection(Editor::Order::Back);
    QCOMPARE(order(), QVector<int>({a, b, c}));

    // Front-most wins the stacking contest: the topmost object is hit first.
    QCOMPARE(Scene::hitTest(ed.doc(), QPointF(5, 5), 2, 1.0), c);
}

// ------------------------------------------------- hit-testing and handles ---

void EngineTest::hitTestPerNodeType()
{
    Document d = Document::blank();
    Layer &l = d.pages[0].layers[0];

    Node r = rect(0, 0, 100, 50);
    r.id = d.takeId();
    l.children << r;

    Node e;
    e.id = d.takeId();
    e.type = NodeType::Ellipse;
    e.t = Geom::translate(200, 0);
    e.w = 100;
    e.h = 100;
    l.children << e;

    Node line;
    line.id = d.takeId();
    line.type = NodeType::Line;
    line.t = Geom::translate(0, 200);
    line.p2 = QPointF(100, 0);
    line.fill = Paint::none();
    l.children << line;

    QCOMPARE(Scene::hitTest(d, QPointF(50, 25), 2, 1.0), r.id);
    QCOMPARE(Scene::hitTest(d, QPointF(150, 25), 2, 1.0), 0);

    // Inside the ellipse's bounding box but outside the ellipse.
    QCOMPARE(Scene::hitTest(d, QPointF(250, 50), 2, 1.0), e.id);
    QCOMPARE(Scene::hitTest(d, QPointF(202, 2), 2, 1.0), 0);

    QCOMPARE(Scene::hitTest(d, QPointF(50, 200), 2, 1.0), line.id);
    QCOMPARE(Scene::hitTest(d, QPointF(50, 215), 2, 1.0), 0);

    // A group hits if any descendant does, and answers with its own id.
    Node g;
    g.id = d.takeId();
    g.type = NodeType::Group;
    g.t = Geom::translate(400, 400);
    Node inner = rect(0, 0, 20, 20);
    inner.id = d.takeId();
    g.children << inner;
    l.children << g;
    QCOMPARE(Scene::hitTest(d, QPointF(410, 410), 2, 1.0), g.id);
    QCOMPARE(Scene::hitTest(d, QPointF(450, 450), 2, 1.0), 0);
}

void EngineTest::unfilledShapesAreHitOnTheirOutline()
{
    Document d = Document::blank();
    Node r = rect(0, 0, 100, 100);
    r.id = d.takeId();
    r.fill = Paint::none();
    r.stroke.width = 1;
    d.pages[0].layers[0].children << r;

    QCOMPARE(Scene::hitTest(d, QPointF(0, 50), 2, 1.0), r.id);  // on the edge
    QCOMPARE(Scene::hitTest(d, QPointF(50, 50), 2, 1.0), 0);    // the hollow middle
}

void EngineTest::toleranceScalesWithZoomAndNodeScale()
{
    Document d = Document::blank();
    Node line;
    line.id = d.takeId();
    line.type = NodeType::Line;
    line.p2 = QPointF(100, 0);
    line.fill = Paint::none();
    line.stroke.width = 0.2; // a hairline
    d.pages[0].layers[0].children << line;

    // 4 screen px of grab tolerance. At 25% that is 16 document pixels away;
    // at 400% it is one.
    QCOMPARE(Scene::hitTest(d, QPointF(50, 12), 4, 0.25), line.id);
    QCOMPARE(Scene::hitTest(d, QPointF(50, 12), 4, 4.0), 0);
    QCOMPARE(Scene::hitTest(d, QPointF(50, 0.8), 4, 4.0), line.id);

    // And it divides by the node's own scale, so a line inside a 10× group is
    // no harder to grab.
    Document scaled = Document::blank();
    Node g;
    g.id = scaled.takeId();
    g.type = NodeType::Group;
    g.t = Geom::scale(10, 10);
    Node inner = line;
    inner.id = scaled.takeId();
    g.children << inner;
    scaled.pages[0].layers[0].children << g;
    QCOMPARE(Scene::hitTest(scaled, QPointF(500, 3), 4, 1.0), g.id);
    QCOMPARE(Scene::hitTest(scaled, QPointF(500, 40), 4, 1.0), 0);
}

void EngineTest::handlesAreSevenPixelsAtEveryZoom()
{
    Document d = Document::blank();
    Node r = rect(100, 100, 200, 100);
    r.id = d.takeId();
    d.pages[0].layers[0].children << r;

    const Handles::Frame f = Handles::frameFor(d, {r.id});
    QVERIFY(f.valid);
    QVERIFY(f.single);

    for (qreal z : {0.1, 1.0, 8.0}) {
        Viewport v;
        v.zoom = z;
        const QPointF nw = Handles::screenPos(f, v, Handles::Kind::NW);
        const QPointF se = Handles::screenPos(f, v, Handles::Kind::SE);
        // The frame itself scales with the zoom...
        QVERIFY(nearly(se.x() - nw.x(), 200 * z, 1e-6));
        // ...but the handle you can grab does not.
        QCOMPARE(Handles::hitHandle(f, v, nw), Handles::Kind::NW);
        QCOMPARE(Handles::hitHandle(f, v, nw + QPointF(3, 3)), Handles::Kind::NW);
        if (z >= 1) {
            // At 10% the whole frame is 20×10px, so its handles overlap and
            // "9px away is nothing" is not a statement about this frame.
            QCOMPARE(Handles::hitHandle(f, v, nw + QPointF(9, 9)), Handles::Kind::None);
        }

        // The rotation grip sits a fixed 22px beyond the top edge.
        const QPointF grip = Handles::screenPos(f, v, Handles::Kind::Rotate);
        const QPointF top = Handles::screenPos(f, v, Handles::Kind::N);
        QVERIFY(nearly(QLineF(top, grip).length(), Handles::kGripOffset, 1e-6));
    }

    QCOMPARE(Handles::opposite(Handles::Kind::NW), Handles::Kind::SE);
    QCOMPARE(Handles::opposite(Handles::Kind::E), Handles::Kind::W);
}

void EngineTest::scaleDragPivotsAboutTheOppositeHandle()
{
    Editor ed;
    const int id = ed.addNode(rect(100, 100, 200, 100), QStringLiteral("R"));
    ed.setSelection({id});

    const Handles::Frame f = Handles::frameFor(ed.doc(), {id});
    const QPointF pivot = f.world.map(f.localFor(Handles::Kind::NW));
    QVERIFY(nearly(pivot, QPointF(100, 100)));

    // Drag the SE handle to double the box. The NW corner must not move.
    const QPointF local = f.localFor(Handles::Kind::NW);
    const QTransform scaleLocal = Geom::about(Geom::scale(2, 2), local);
    const QTransform world =
            Geom::mul(f.world, Geom::mul(scaleLocal, f.world.inverted()));

    ed.beginGesture(QStringLiteral("Resize"));
    ed.transformSelection(world);
    ed.endGesture();

    const QRectF box = worldBounds(ed.doc(), id);
    QVERIFY(nearly(box.topLeft(), QPointF(100, 100), 1e-6));
    QVERIFY(nearly(box.width(), 400, 1e-6));
    QVERIFY(nearly(box.height(), 200, 1e-6));

    // The geometry is untouched; only the transform changed. A rotated or
    // scaled rectangle still reports its own clean size.
    const Node *n = Doc::find(ed.doc(), id);
    QVERIFY(n);
    QVERIFY(nearly(n->w, 200));
    QVERIFY(nearly(n->h, 100));
}

void EngineTest::marqueeTakesOnlyEnclosedObjects()
{
    Document d = Document::blank();
    Node inside = rect(10, 10, 20, 20);
    inside.id = d.takeId();
    Node straddling = rect(90, 10, 40, 20);
    straddling.id = d.takeId();
    d.pages[0].layers[0].children << inside << straddling;

    const QVector<int> hit = Scene::hitTestRect(d, QRectF(0, 0, 100, 100));
    QCOMPARE(hit, QVector<int>({inside.id}));
}

// ----------------------------------------------------------------- shapes ---

void EngineTest::everySmartShapeHasGeometry()
{
    const QStringList ids = Shapes::known();
    QVERIFY(ids.size() >= 14);
    for (const QString &id : ids) {
        const Node n = Shapes::make(id, QRectF(10, 20, 120, 80));
        const QRectF local = n.localBounds();
        QVERIFY2(!local.isEmpty(), qPrintable(QStringLiteral("%1 has no geometry").arg(id)));

        // Whatever the shape, it ends up occupying the box it was asked for.
        const QRectF world = n.t.mapRect(local);
        QVERIFY2(nearly(world.width(), 120, 0.001) && nearly(world.height(), 80, 0.001),
                 qPrintable(QStringLiteral("%1 occupies %2x%3, not 120x80")
                                    .arg(id)
                                    .arg(world.width())
                                    .arg(world.height())));
        QVERIFY2(nearly(world.left(), 10, 0.001) && nearly(world.top(), 20, 0.001),
                 qPrintable(QStringLiteral("%1 sits at %2,%3").arg(id).arg(world.left()).arg(
                         world.top())));
    }
    QVERIFY(Shapes::isOutlineOnly(QStringLiteral("spiral")));
    QVERIFY(!Shapes::isOutlineOnly(QStringLiteral("star")));
}

// ---------------------------------------------------------------- snapping ---

void EngineTest::snapsToGridAndGuides()
{
    Document d = Document::blank();
    d.grid.spacing = 50;
    d.grid.divisions = 1;
    d.snap.enabled = true;
    d.snap.toGrid = true;
    d.snap.toObjects = false;
    d.snap.toPage = false;
    d.snap.toGuides = true;
    d.snap.radius = 6;
    Guide g;
    g.id = d.takeId();
    g.vertical = true;
    g.at = 123;
    d.pages[0].guides << g;

    Viewport v;
    v.zoom = 1;

    // Near a grid line: snapped. Far from everything: untouched.
    Snapping::Result r = Snapping::snapPoint(d, v, QPointF(103, 148));
    QVERIFY(r.snappedX);
    QVERIFY(nearly(r.point.x(), 100));
    QVERIFY(nearly(r.point.y(), 150));

    r = Snapping::snapPoint(d, v, QPointF(130, 130));
    QVERIFY(!r.snappedX);
    QVERIFY(nearly(r.point.x(), 130));

    // The guide wins when it is nearer than the grid line.
    r = Snapping::snapPoint(d, v, QPointF(124, 400));
    QVERIFY(r.snappedX);
    QVERIFY(nearly(r.point.x(), 123));

    // The radius is in screen pixels, so zooming in makes snapping finer.
    v.zoom = 8;
    r = Snapping::snapPoint(d, v, QPointF(103, 400));
    QVERIFY2(!r.snappedX, "a 6px radius at 800% must not reach 3 document pixels");

    d.snap.enabled = false;
    r = Snapping::snapPoint(d, v, QPointF(101, 400));
    QVERIFY(!r.snappedX);
}

// --------------------------------------------------------------------- io ---

void EngineTest::zipRoundTrip()
{
    const QVector<QPair<QString, QByteArray>> entries = {
        {QStringLiteral("a.json"), QByteArray("{\"x\":1}")},
        {QStringLiteral("nested/b.bin"), QByteArray::fromHex("00ff10deadbeef")},
        {QStringLiteral("empty.txt"), QByteArray()},
    };
    const QByteArray archive = Zip::write(entries);
    QString error;
    const QMap<QString, QByteArray> back = Zip::read(archive, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(back.size(), 3);
    for (const auto &e : entries)
        QCOMPARE(back.value(e.first), e.second);

    // A truncated archive is reported, not half-read.
    Zip::read(archive.left(10), &error);
    QVERIFY(!error.isEmpty());

    // The CRC is the standard one.
    QCOMPARE(Zip::crc32(QByteArray("123456789")), 0xCBF43926u);
}

void EngineTest::zipStampsThe1980Epoch()
{
    const QByteArray archive =
            Zip::write({{QStringLiteral("a"), QByteArray("x")}});
    // Local header: time at offset 10, date at 12. ZIP cannot represent
    // anything before 1980, so a zero date is not a valid choice.
    const quint16 time = quint8(archive.at(10)) | (quint8(archive.at(11)) << 8);
    const quint16 date = quint8(archive.at(12)) | (quint8(archive.at(13)) << 8);
    QCOMPARE(time, Zip::kEpochTime);
    QCOMPARE(date, Zip::kEpochDate);
    QVERIFY2(date != 0, "a zero mtime is not a representable ZIP date");
    QCOMPARE(date >> 9, 0);        // 1980 - 1980
    QCOMPARE((date >> 5) & 0xf, 1); // January
    QCOMPARE(date & 0x1f, 1);       // the 1st
}

void EngineTest::jaiRoundTripsTheWholeDocument()
{
    const Document original = kitchenSink();
    const QVector<int> selection = {Doc::allIds(original).first()};

    const QByteArray bytes = Jai::write(original, selection);
    Document back;
    QVector<int> backSelection;
    QString error;
    QStringList warnings;
    QVERIFY2(Jai::read(bytes, &back, &backSelection, &error, &warnings), qPrintable(error));
    QVERIFY(warnings.isEmpty());

    // The whole structure at once, not field by field — a field-by-field
    // assertion drifts out of date the moment the schema grows.
    QVERIFY2(back == original, "the document did not survive the round trip");
    QCOMPARE(backSelection, selection);
}

void EngineTest::jaiIsByteIdentical()
{
    const Document d = kitchenSink();
    QCOMPARE(Jai::write(d, {}), Jai::write(d, {}));
}

void EngineTest::jaiRefusesANewerSchema()
{
    QByteArray bytes = Jai::write(kitchenSink(), {});
    QString error;
    QMap<QString, QByteArray> parts = Zip::read(bytes, &error);
    QVERIFY(error.isEmpty());
    QByteArray doc = parts.value(QStringLiteral("document.json"));
    doc.replace("\"schema\":1", "\"schema\":9");

    const QByteArray forged = Zip::write({{QStringLiteral("document.json"), doc}});
    Document out;
    QVERIFY(!Jai::read(forged, &out, nullptr, &error, nullptr));
    QVERIFY2(error.contains(QStringLiteral("9")) && error.contains(QStringLiteral("1")),
             qPrintable(QStringLiteral("the message should name both versions: %1").arg(error)));
}

void EngineTest::jaiDropsAnUnknownNodeType()
{
    QByteArray bytes = Jai::write(kitchenSink(), {});
    QString error;
    QMap<QString, QByteArray> parts = Zip::read(bytes, &error);
    QByteArray doc = parts.value(QStringLiteral("document.json"));
    doc.replace("\"type\":\"ellipse\"", "\"type\":\"hypercube\"");

    const QByteArray forged = Zip::write({{QStringLiteral("document.json"), doc}});
    Document out;
    QStringList warnings;
    QVERIFY2(Jai::read(forged, &out, nullptr, &error, &warnings), qPrintable(error));
    // The user keeps the rest of their drawing.
    QCOMPARE(Doc::allIds(out).size(), Doc::allIds(kitchenSink()).size() - 1);
    QVERIFY(!warnings.isEmpty());
}

void EngineTest::jaiRaisesNextIdAboveEveryIdPresent()
{
    QByteArray bytes = Jai::write(kitchenSink(), {});
    QString error;
    QMap<QString, QByteArray> parts = Zip::read(bytes, &error);
    QByteArray doc = parts.value(QStringLiteral("document.json"));
    doc.replace("\"nextId\":10", "\"nextId\":1"); // a file that lies

    const QByteArray forged = Zip::write({{QStringLiteral("document.json"), doc}});
    Document out;
    QVERIFY2(Jai::read(forged, &out, nullptr, &error, nullptr), qPrintable(error));
    for (int id : Doc::allIds(out))
        QVERIFY2(out.nextId > id, "nextId would reissue a live object's id");
}

void EngineTest::svgRoundTripsThroughAGroup()
{
    Document original = Document::blank();
    Layer &l = original.pages[0].layers[0];

    Node g;
    g.id = original.takeId();
    g.type = NodeType::Group;
    g.t = Geom::mul(Geom::translate(100, 50), Geom::scale(2, 2));
    Node inner = rect(10, 10, 30, 20);
    inner.id = original.takeId();
    inner.fill = Paint::solid(QColor(0x11, 0x22, 0x33));
    inner.stroke.paint = Paint::solid(QColor(0xaa, 0xbb, 0xcc));
    inner.stroke.width = 3;
    g.children << inner;
    l.children << g;

    Node e;
    e.id = original.takeId();
    e.type = NodeType::Ellipse;
    e.t = Geom::translate(300, 200);
    e.w = 80;
    e.h = 40;
    e.fill = Paint::solid(QColor(0x44, 0x55, 0x66));
    l.children << e;

    const QTransform innerWorld = worldTransform(original, inner.id);
    const QRectF ellipseBox = worldBounds(original, e.id);

    const QByteArray svg = Svg::write(original);
    QVERIFY(svg.contains("viewBox=\"0 0 793.701 1122.52\""));
    QVERIFY(svg.contains("mm\""));

    Document back;
    QString error;
    QStringList warnings;
    QVERIFY2(Svg::read(svg, &back, &error, &warnings), qPrintable(error));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QStringLiteral("; "))));

    QCOMPARE(back.pages.size(), 1);
    QVERIFY(nearly(back.pages[0].width, original.pages[0].width, 1e-3));

    const QVector<Node> &children = back.pages[0].layers[0].children;
    QCOMPARE(children.size(), 2);
    QCOMPARE(children.at(0).type, NodeType::Group);
    QCOMPARE(children.at(0).children.size(), 1);

    // The child's world transform is unchanged through the group.
    const int backInner = children.at(0).children.first().id;
    const QTransform backWorld = worldTransform(back, backInner);
    QVERIFY(nearly(backWorld.m11(), innerWorld.m11(), 1e-5));
    QVERIFY(nearly(backWorld.dx(), innerWorld.dx(), 1e-5));
    QVERIFY(nearly(backWorld.dy(), innerWorld.dy(), 1e-5));

    const Node &backRect = children.at(0).children.first();
    QCOMPARE(backRect.fill.colour.name(), QStringLiteral("#112233"));
    QCOMPARE(backRect.stroke.paint.colour.name(), QStringLiteral("#aabbcc"));
    QVERIFY(nearly(backRect.stroke.width, 3));

    // An ellipse comes back as an ellipse of the same size in the same place.
    const QRectF backBox = worldBounds(back, children.at(1).id);
    QVERIFY(nearly(backBox.topLeft(), ellipseBox.topLeft(), 1e-5));
    QVERIFY(nearly(backBox.size().width(), ellipseBox.width(), 1e-5));
}

void EngineTest::svgTransformListsApplyLeftToRight()
{
    // translate(10 0) scale(2) scales, then translates by an unscaled 10.
    const QTransform t = Svg::parseTransformList(QStringLiteral("translate(10 0) scale(2)"));
    QVERIFY(nearly(t.map(QPointF(0, 0)), QPointF(10, 0)));
    QVERIFY(nearly(t.map(QPointF(5, 5)), QPointF(20, 10)));

    // rotate(a cx cy) is translate · rotate · translate back.
    const QTransform r = Svg::parseTransformList(QStringLiteral("rotate(90 10 10)"));
    QVERIFY(nearly(r.map(QPointF(10, 10)), QPointF(10, 10), 1e-9));
    QVERIFY(nearly(r.map(QPointF(20, 10)), QPointF(10, 20), 1e-9));

    const QTransform m =
            Svg::parseTransformList(QStringLiteral("matrix(1,0,0,1,5,6) skewX(45)"));
    QVERIFY(nearly(m.map(QPointF(0, 1)), QPointF(6, 7), 1e-9));
}

void EngineTest::svgPathGrammar()
{
    QStringList warnings;

    // A bare moveto followed by more pairs means implicit linetos.
    QVector<PathCmd> cmds = Svg::parsePathData(QStringLiteral("M0 0 10 0 10 10"), &warnings);
    QCOMPARE(cmds.size(), 3);
    QCOMPARE(cmds.at(0).k, 'M');
    QCOMPARE(cmds.at(1).k, 'L');
    QVERIFY(nearly(cmds.at(2).p, QPointF(10, 10)));

    // Relative commands, H/V, and a close.
    cmds = Svg::parsePathData(QStringLiteral("m 5 5 l 10 0 h 5 v 10 z"), &warnings);
    QCOMPARE(cmds.size(), 5);
    QVERIFY(nearly(cmds.at(1).p, QPointF(15, 5)));
    QVERIFY(nearly(cmds.at(2).p, QPointF(20, 5)));
    QVERIFY(nearly(cmds.at(3).p, QPointF(20, 15)));
    QCOMPARE(cmds.at(4).k, 'Z');

    // S reflects the previous control point, and only after a C or an S.
    cmds = Svg::parsePathData(QStringLiteral("M0 0 C10 10 20 10 30 0 S40 -10 50 0"), &warnings);
    QCOMPARE(cmds.size(), 3);
    QVERIFY2(nearly(cmds.at(2).c1, QPointF(40, -10)),
             "the reflected control point should be 2·cursor − last control");

    // Without a matching previous command the control point is the cursor.
    cmds = Svg::parsePathData(QStringLiteral("M0 0 L10 0 S20 10 30 0"), &warnings);
    QVERIFY(nearly(cmds.at(2).c1, QPointF(10, 0)));

    // Numbers jammed together, and exponents.
    cmds = Svg::parsePathData(QStringLiteral("M.5.5L1e1-2"), &warnings);
    QCOMPARE(cmds.size(), 2);
    QVERIFY(nearly(cmds.at(0).p, QPointF(0.5, 0.5)));
    QVERIFY(nearly(cmds.at(1).p, QPointF(10, -2)));
}

void EngineTest::svgQuadraticsConvertExactly()
{
    // The control points are p0 + ⅔(q − p0) and p1 + ⅔(q − p1).
    QStringList warnings;
    const QVector<PathCmd> cmds =
            Svg::parsePathData(QStringLiteral("M0 0 Q30 30 60 0"), &warnings);
    QCOMPARE(cmds.size(), 2);
    QCOMPARE(cmds.at(1).k, 'C');
    QVERIFY(nearly(cmds.at(1).c1, QPointF(20, 20)));
    QVERIFY(nearly(cmds.at(1).c2, QPointF(40, 20)));
    QVERIFY(nearly(cmds.at(1).p, QPointF(60, 0)));
}

void EngineTest::svgArcsAreApproximatedAndSaidSo()
{
    QStringList warnings;
    // A half circle of radius 50 from (0,0) to (100,0).
    const QVector<PathCmd> cmds =
            Svg::parsePathData(QStringLiteral("M0 0 A50 50 0 0 1 100 0"), &warnings);
    QVERIFY(cmds.size() >= 2);
    QVERIFY(nearly(cmds.last().p, QPointF(100, 0), 1e-6));

    // sweep-flag 1 means "positive angle direction", which with y pointing
    // down puts the midpoint 50 *above* the chord. The midpoint should land
    // there within the error a cubic approximation allows.
    QPainterPath p;
    for (const PathCmd &c : cmds) {
        if (c.k == 'M')
            p.moveTo(c.p);
        else if (c.k == 'C')
            p.cubicTo(c.c1, c.c2, c.p);
    }
    const QPointF mid = p.pointAtPercent(0.5);
    QVERIFY2(nearly(mid.x(), 50, 0.5) && nearly(mid.y(), -50, 0.5),
             qPrintable(QStringLiteral("arc midpoint %1,%2").arg(mid.x()).arg(mid.y())));

    // And it says so rather than silently straightening them.
    QVERIFY(!warnings.isEmpty());

    // The sweep flag picks the other side.
    const QVector<PathCmd> other =
            Svg::parsePathData(QStringLiteral("M0 0 A50 50 0 0 0 100 0"), &warnings);
    QPainterPath q;
    for (const PathCmd &c : other) {
        if (c.k == 'M')
            q.moveTo(c.p);
        else if (c.k == 'C')
            q.cubicTo(c.c1, c.c2, c.p);
    }
    QVERIFY(q.pointAtPercent(0.5).y() > 40);
}

void EngineTest::renderingTheSameSceneTwiceAtDifferentScales()
{
    // The scene walk takes a base matrix rather than reading a viewport, so the
    // same code draws the screen and a 300dpi export. What you export is what
    // you saw.
    Document d = Document::blank();
    Node r = rect(100, 100, 200, 100);
    r.id = d.takeId();
    r.fill = Paint::solid(QColor(Qt::red));
    r.stroke.paint = Paint::none();
    d.pages[0].layers[0].children << r;

    const auto render = [&](qreal k) {
        QImage img(qRound(800 * k), qRound(800 * k), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        Scene::paintArtwork(&p, d, Geom::scale(k, k));
        p.end();
        return img;
    };

    const QImage small = render(1.0);
    const QImage large = render(3.0);

    QCOMPARE(small.pixelColor(200, 150), QColor(Qt::red));
    QCOMPARE(large.pixelColor(600, 450), QColor(Qt::red));
    QCOMPARE(small.pixelColor(50, 50), QColor(Qt::white));
    QCOMPARE(large.pixelColor(150, 150), QColor(Qt::white));

    // An invisible node is not drawn at either scale.
    d.pages[0].layers[0].children[0].visible = false;
    QCOMPARE(render(1.0).pixelColor(200, 150), QColor(Qt::white));
}

QTEST_MAIN(EngineTest)
#include "tst_engine.moc"
