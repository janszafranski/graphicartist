#include "UiSpec.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

QVector<UiSpec::Region> g_regions;
QVector<UiSpec::Menu> g_menus;
QVector<UiSpec::Control> g_standard;
QVector<UiSpec::ToolSlot> g_drawing;
QVector<UiSpec::ContextToolbar> g_context;
QVector<UiSpec::SelectionOverlay> g_overlays;
QVector<UiSpec::ObjectBarRow> g_objectBar;
QVector<UiSpec::DockGroup> g_dockGroups;
QVector<UiSpec::DockBottom> g_dockBottom;
QVector<UiSpec::Panel> g_panels;

QString str(const QJsonObject &o, const char *key)
{
    return o.value(QLatin1String(key)).toString();
}

UiSpec::Control readControl(const QJsonObject &o)
{
    UiSpec::Control c;
    if (str(o, "kind") == QLatin1String("sep")) {
        c.isSeparator = true;
        return c;
    }
    c.n = o.value(QLatin1String("n")).toInt();
    c.label = str(o, "label");
    c.type = str(o, "type");
    c.zone = str(o, "zone");
    c.values = str(o, "values");
    c.defaultValue = str(o, "default");
    c.notes = str(o, "notes");
    c.icon = str(o, "icon");
    c.shortcut = str(o, "shortcut");
    c.count = o.value(QLatin1String("count")).toInt(1);
    c.selectionOnly = o.value(QLatin1String("selectionOnly")).toBool();
    return c;
}

UiSpec::MenuItem readMenuItem(const QJsonObject &o)
{
    UiSpec::MenuItem m;
    m.kind = str(o, "kind");
    m.label = str(o, "label");
    m.id = str(o, "id");
    m.ref = str(o, "ref");
    for (const QJsonValue &v : o.value(QLatin1String("items")).toArray())
        m.items << readMenuItem(v.toObject());
    return m;
}

} // namespace

namespace UiSpec {

bool load(QString *error)
{
    QFile f(QStringLiteral(":/spec/ui-spec.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("spec/ui-spec.json is not embedded in this binary");
        return false;
    }

    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parse);
    if (doc.isNull()) {
        if (error)
            *error = QStringLiteral("spec/ui-spec.json: %1").arg(parse.errorString());
        return false;
    }
    const QJsonObject root = doc.object();

    for (const QJsonValue &v : root.value(QStringLiteral("regions")).toArray()) {
        const QJsonObject o = v.toObject();
        g_regions.push_back({str(o, "region"), str(o, "size"), str(o, "notes")});
    }

    for (const QJsonValue &v : root.value(QStringLiteral("menus")).toArray()) {
        const QJsonObject o = v.toObject();
        Menu m;
        m.label = str(o, "label");
        m.id = str(o, "id");
        for (const QJsonValue &i : o.value(QStringLiteral("items")).toArray())
            m.items << readMenuItem(i.toObject());
        g_menus.push_back(m);
    }

    for (const QJsonValue &v : root.value(QStringLiteral("standardToolbar")).toArray())
        g_standard.push_back(readControl(v.toObject()));

    for (const QJsonValue &v : root.value(QStringLiteral("drawingToolbar")).toArray()) {
        const QJsonObject o = v.toObject();
        ToolSlot s;
        if (str(o, "kind") == QLatin1String("sep")) {
            s.isSeparator = true;
            g_drawing.push_back(s);
            continue;
        }
        s.n = o.value(QStringLiteral("n")).toInt();
        s.label = str(o, "label");
        s.id = str(o, "id");
        s.key = str(o, "key");
        s.flyout = o.value(QStringLiteral("flyout")).toBool();
        for (const QJsonValue &m : o.value(QStringLiteral("members")).toArray()) {
            const QJsonObject mo = m.toObject();
            s.members.push_back({str(mo, "id"), str(mo, "label")});
        }
        g_drawing.push_back(s);
    }

    for (const QJsonValue &v : root.value(QStringLiteral("contextToolbars")).toArray()) {
        const QJsonObject o = v.toObject();
        ContextToolbar t;
        t.id = str(o, "id");
        t.tool = str(o, "tool");
        t.title = str(o, "title");
        t.section = str(o, "section");
        t.state = str(o, "state");
        t.extendsPrevious = str(o, "extendsPrevious");
        for (const QJsonValue &c : o.value(QStringLiteral("controls")).toArray())
            t.controls << readControl(c.toObject());
        g_context.push_back(t);
    }

    for (const QJsonValue &v : root.value(QStringLiteral("objectBar")).toArray()) {
        const QJsonObject o = v.toObject();
        ObjectBarRow row;
        row.selection = str(o, "selection");
        for (const QJsonValue &b : o.value(QStringLiteral("buttons")).toArray())
            row.buttons << b.toString();
        if (!row.selection.isEmpty() && !row.buttons.isEmpty())
            g_objectBar.push_back(row);
    }

    for (const QJsonValue &v : root.value(QStringLiteral("selectionOverlays")).toArray()) {
        const QJsonObject o = v.toObject();
        SelectionOverlay s;
        s.id = str(o, "id");
        s.selection = str(o, "selection");
        s.kind = str(o, "kind");
        for (const QJsonValue &c : o.value(QStringLiteral("controls")).toArray()) {
            Control control = readControl(c.toObject());
            // §8's overlay tables state no zone, because an overlay is
            // secondary to whatever tool is active. Zone C puts them in front
            // of the row's own D buttons in the collapse order and behind
            // everything in A and B, which is the reading of "appended" that
            // keeps the active tool's controls on screen.
            if (control.zone.isEmpty())
                control.zone = QStringLiteral("C");
            s.controls << control;
        }
        g_overlays.push_back(s);
    }

    const QJsonObject dock = root.value(QStringLiteral("dock")).toObject();
    for (const QJsonValue &v : dock.value(QStringLiteral("groups")).toArray()) {
        const QJsonObject o = v.toObject();
        DockGroup g;
        g.title = str(o, "group");
        g.defaultHeight = str(o, "defaultHeight");
        for (const QJsonValue &t : o.value(QStringLiteral("tabs")).toArray())
            g.tabs << t.toString();
        g_dockGroups.push_back(g);
    }
    for (const QJsonValue &v : dock.value(QStringLiteral("bottom")).toArray()) {
        const QJsonObject o = v.toObject();
        DockBottom b;
        b.mode = str(o, "mode");
        for (const QJsonValue &t : o.value(QStringLiteral("tabs")).toArray())
            b.tabs << t.toString();
        // "open, 140" / "collapsed" — the spec states both facts in one cell.
        const QString def = str(o, "default");
        b.open = !def.contains(QStringLiteral("collapsed"), Qt::CaseInsensitive);
        static const QRegularExpression px(QStringLiteral("(\\d+)"));
        const QRegularExpressionMatch m = px.match(def);
        if (m.hasMatch())
            b.height = m.captured(1).toInt();
        g_dockBottom.push_back(b);
    }
    for (const QJsonValue &v : dock.value(QStringLiteral("panels")).toArray()) {
        const QJsonObject o = v.toObject();
        Panel p;
        p.name = str(o, "name");
        p.id = str(o, "id");
        p.placement = str(o, "placement");
        p.group = str(o, "group");
        p.defaultHeight = o.value(QStringLiteral("defaultHeight")).toInt();
        for (const QJsonValue &c : o.value(QStringLiteral("controls")).toArray()) {
            const QJsonObject co = c.toObject();
            Control ctl;
            ctl.label = str(co, "label");
            ctl.type = str(co, "type");
            ctl.values = str(co, "values");
            ctl.count = co.value(QStringLiteral("count")).toInt(1);
            p.controls << ctl;
        }
        g_panels.push_back(p);
    }

    if (g_drawing.isEmpty() || g_context.isEmpty() || g_menus.isEmpty()) {
        if (error)
            *error = QStringLiteral("spec/ui-spec.json parsed but is missing menus, tools "
                                    "or context toolbars");
        return false;
    }
    return true;
}

const QVector<Region> &regions()
{
    return g_regions;
}
const QVector<Menu> &menus()
{
    return g_menus;
}
const QVector<Control> &standardToolbar()
{
    return g_standard;
}
const QVector<ToolSlot> &drawingToolbar()
{
    return g_drawing;
}
const QVector<SelectionOverlay> &selectionOverlays()
{
    return g_overlays;
}

const QVector<ObjectBarRow> &objectBar()
{
    return g_objectBar;
}

const ObjectBarRow *objectBarRow(const QString &selection)
{
    for (const ObjectBarRow &r : g_objectBar) {
        if (r.selection.compare(selection, Qt::CaseInsensitive) == 0)
            return &r;
    }
    return nullptr;
}

const SelectionOverlay *selectionOverlay(const QString &id)
{
    for (const SelectionOverlay &o : g_overlays) {
        if (o.id == id)
            return &o;
    }
    return nullptr;
}

const QVector<ContextToolbar> &contextToolbars()
{
    return g_context;
}
const QVector<DockGroup> &dockGroups()
{
    return g_dockGroups;
}
const QVector<DockBottom> &dockBottom()
{
    return g_dockBottom;
}
const DockBottom *dockBottomFor(const QString &mode)
{
    for (const DockBottom &b : g_dockBottom) {
        if (b.mode.compare(mode, Qt::CaseInsensitive) == 0)
            return &b;
    }
    return nullptr;
}
const QVector<Panel> &panels()
{
    return g_panels;
}

const ContextToolbar *contextToolbarFor(const QString &toolId)
{
    const ContextToolbar *firstMatch = nullptr;
    for (const ContextToolbar &t : g_context) {
        if (t.tool != toolId)
            continue;
        if (t.state.isEmpty())
            return &t; // the stateless variant wins
        if (!firstMatch)
            firstMatch = &t;
    }
    return firstMatch;
}

const ContextToolbar *contextToolbarById(const QString &id)
{
    for (const ContextToolbar &t : g_context) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

const Panel *panel(const QString &name)
{
    for (const Panel &p : g_panels) {
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return &p;
    }
    return nullptr;
}

} // namespace UiSpec
