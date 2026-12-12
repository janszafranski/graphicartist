#include "Shortcuts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace Shortcuts {
namespace {

constexpr const char *kBindings = "bindings";

/** The one place a sequence becomes text and back. `PortableText` and not
 *  `NativeText`: the file is meant to be read, and `NativeText` writes `Ctrl`
 *  as a glyph on one platform and would not read back on another. It is also
 *  how the defaults below are spelled, so this table reads as the spec's. */
QString asText(const QKeySequence &key)
{
    return key.toString(QKeySequence::PortableText);
}

QKeySequence fromText(const QString &text)
{
    return QKeySequence::fromString(text, QKeySequence::PortableText);
}

/** Whether @a seq is a key at all. `fromString` does not fail on a word it
 *  cannot read — it returns a sequence whose key is `Qt::Key_unknown`, which is
 *  not empty, has a count of one, and renders back as an empty string. A reader
 *  that only asked `isEmpty()` would therefore accept `Ctrl+Nonsense` out of a
 *  hand-edited file and bind the command to a key no keyboard has. */
bool readable(const QKeySequence &seq)
{
    if (seq.isEmpty())
        return false;
    for (int i = 0; i < seq.count(); ++i) {
        if (seq[i].key() == Qt::Key_unknown)
            return false;
    }
    return true;
}

Binding menu(const char *command, const char *key,
             QKeySequence::StandardKey standard = QKeySequence::UnknownKey)
{
    return {QString::fromUtf8(command), fromText(QString::fromLatin1(key)), Kind::Menu, standard};
}

Binding tool(const char *label, const char *key)
{
    return {QStringLiteral("Tool: %1").arg(QString::fromUtf8(label)),
            fromText(QString::fromLatin1(key)), Kind::Tool, QKeySequence::UnknownKey};
}

Binding window(const char *name, const char *key)
{
    return {QStringLiteral("Window: %1").arg(QString::fromUtf8(name)),
            fromText(QString::fromLatin1(key)), Kind::Window, QKeySequence::UnknownKey};
}

/** UI-SPEC §3.1, row for row and in its order, then §5.1's `Key` column.
 *  `node tools/check-shortcut-parity.mjs` compares the two and fails the build
 *  on a difference in either direction, so this is a copy that cannot drift
 *  rather than a copy somebody has to remember to keep. */
const QVector<Binding> &table()
{
    static const QVector<Binding> t = {
        // --------------------------------------------------------- §3.1 ---
        menu("File ▸ New ▸ Drawing", "Ctrl+N", QKeySequence::New),
        menu("File ▸ Open…", "Ctrl+O", QKeySequence::Open),
        menu("File ▸ Save", "Ctrl+S", QKeySequence::Save),
        menu("File ▸ Save As…", "Ctrl+Shift+S", QKeySequence::SaveAs),
        // Written out, not QKeySequence::Close, which is `Ctrl+F4, Ctrl+W`
        // here — so this item answered to Ctrl+F4 and the key everybody
        // presses did nothing (§38.5). No `standard` for that reason: the
        // suite's census would compare it against Qt's first answer and this
        // is deliberately not that.
        menu("File ▸ Close", "Ctrl+W"),
        menu("File ▸ Print…", "Ctrl+P", QKeySequence::Print),
        // Written out, not QKeySequence::Quit, which resolves to *nothing* on
        // this platform: Qt leaves Quit to the platform theme and the X11 one
        // offers none, so File ▸ Exit had no shortcut at all.
        menu("File ▸ Exit", "Ctrl+Q"),

        menu("Edit ▸ Undo", "Ctrl+Z", QKeySequence::Undo),
        menu("Edit ▸ Redo", "Ctrl+Y", QKeySequence::Redo),
        menu("Edit ▸ Cut", "Ctrl+X", QKeySequence::Cut),
        menu("Edit ▸ Copy", "Ctrl+C", QKeySequence::Copy),
        menu("Edit ▸ Paste", "Ctrl+V", QKeySequence::Paste),
        menu("Edit ▸ Paste in Place", "Ctrl+Shift+V"),
        menu("Edit ▸ Paste Format", "Ctrl+Shift+E"),
        menu("Edit ▸ Delete", "Del", QKeySequence::Delete),
        menu("Edit ▸ Select All", "Ctrl+A", QKeySequence::SelectAll),
        menu("Edit ▸ Deselect", "Ctrl+Shift+A"),

        menu("View ▸ Zoom In", "Ctrl++", QKeySequence::ZoomIn),
        menu("View ▸ Zoom Out", "Ctrl+-", QKeySequence::ZoomOut),
        menu("View ▸ Fit Page", "Ctrl+Shift+P"),
        menu("View ▸ Actual Size", "Ctrl+1"),
        menu("View ▸ Full Screen", "F11"),

        menu("Insert ▸ Picture…", "Ctrl+Shift+I"),

        menu("Format ▸ Filter Effects…", "Ctrl+Shift+F"),
        menu("Format ▸ Convert to Curves", "Ctrl+Shift+Q"),

        menu("Arrange ▸ Bring to Front", "Ctrl+Shift+Up"),
        menu("Arrange ▸ Forward One", "Ctrl+Up"),
        menu("Arrange ▸ Back One", "Ctrl+Down"),
        menu("Arrange ▸ Send to Back", "Ctrl+Shift+Down"),
        menu("Arrange ▸ Group", "Ctrl+G"),
        menu("Arrange ▸ Ungroup", "Ctrl+Shift+G"),
        menu("Arrange ▸ Combine", "Ctrl+K"),
        menu("Arrange ▸ Split", "Ctrl+Shift+K"),

        window("Collapse Studio", "F4"),

        // ---------------------------------------------------------- §5.1 ---
        // By slot label, because that is what the spec's table is keyed by and
        // what the dialog has to show somebody. MainWindow maps the label back
        // to the slot id it builds the button under.
        tool("Pointer", "V"),
        tool("Node", "N"),
        tool("Rotate", "R"),
        tool("Pan", "H"),
        tool("Zoom", "Z"),
        tool("Line Tools", "P"),
        tool("Smart Shapes", "Q"),
        tool("Shape Builder", "U"),
        tool("Vector Edit", "E"),
        tool("Fill", "G"),
        tool("Colour Picker", "I"),
        tool("Brush", "B"),
        tool("Text", "T"),
        tool("Object Tools", "M"),
        tool("Shadow", "S"),
        tool("Connector", "C"),
        tool("Insert Picture", "Shift+I"),
        tool("Filter Effects", "F"),
        tool("Presentation Camera", "K"),
    };
    return t;
}

const Binding *row(const QString &command)
{
    for (const Binding &b : table()) {
        if (b.command == command)
            return &b;
    }
    return nullptr;
}

} // namespace

const QVector<Binding> &defaults()
{
    return table();
}

QString path()
{
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("shortcuts.json"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
            .filePath(QStringLiteral("shortcuts.json"));
}

Map::Map()
{
    for (const Binding &b : table())
        m_keys.insert(b.command, b.key);
}

Map Map::load(const QString &file)
{
    Map m;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return m; // a first run, with nothing rebound

    const QJsonObject bindings =
            QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String(kBindings)).toObject();

    // §38.4: apply everything first, then resolve collisions. A reader that
    // refused as it went would give two different keyboards for two orderings
    // of the same file.
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        if (!m.m_keys.contains(it.key()))
            continue; // an id that is no longer a command; there is nothing to bind
        const QString text = it.value().toString();
        const QKeySequence seq = fromText(text);
        if (!text.isEmpty() && !readable(seq))
            continue; // a sequence this Qt cannot read; the default stands
        m.m_keys.insert(it.key(), seq);
    }

    // The first holder in table() order keeps the key; the rest are cleared
    // rather than reset, because a reset could collide a second time and a
    // cleared row is visible in the dialog where a shadowed one is visible
    // nowhere.
    QSet<QString> taken;
    for (const Binding &b : table()) {
        const QKeySequence seq = m.m_keys.value(b.command);
        if (seq.isEmpty())
            continue;
        const QString text = asText(seq);
        if (taken.contains(text))
            m.m_keys.insert(b.command, QKeySequence());
        else
            taken.insert(text);
    }
    return m;
}

bool Map::save(const QString &file) const
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    QJsonObject bindings;
    for (const Binding &b : overrides())
        bindings.insert(b.command, asText(b.key));
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QLatin1String(kBindings), bindings);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

QStringList Map::commands() const
{
    QStringList out;
    for (const Binding &b : table())
        out << b.command;
    return out;
}

bool Map::has(const QString &command) const
{
    return m_keys.contains(command);
}

Kind Map::kind(const QString &command) const
{
    const Binding *b = row(command);
    return b ? b->kind : Kind::Menu;
}

QKeySequence Map::sequence(const QString &command) const
{
    return m_keys.value(command);
}

QKeySequence Map::defaultSequence(const QString &command) const
{
    const Binding *b = row(command);
    return b ? b->key : QKeySequence();
}

bool Map::isDefault(const QString &command) const
{
    return sequence(command) == defaultSequence(command);
}

QString Map::holder(const QKeySequence &key) const
{
    if (key.isEmpty())
        return {};
    for (const Binding &b : table()) {
        if (m_keys.value(b.command) == key)
            return b.command;
    }
    return {};
}

Refusal Map::bind(const QString &command, const QKeySequence &key, QString *holderOut)
{
    if (!m_keys.contains(command))
        return Refusal::NoSuchCommand;
    // Clearing is never refused: taking a key away collides with nothing.
    if (!key.isEmpty()) {
        const QString who = holder(key);
        if (!who.isEmpty() && who != command) {
            if (holderOut)
                *holderOut = who;
            return Refusal::Taken;
        }
    }
    m_keys.insert(command, key);
    return Refusal::None;
}

void Map::reset(const QString &command)
{
    const QKeySequence back = defaultSequence(command);
    if (!back.isEmpty()) {
        const QString who = holder(back);
        if (!who.isEmpty() && who != command)
            m_keys.insert(who, QKeySequence());
    }
    m_keys.insert(command, back);
}

void Map::resetAll()
{
    for (const Binding &b : table())
        m_keys.insert(b.command, b.key);
}

QVector<Binding> Map::overrides() const
{
    QVector<Binding> out;
    for (const Binding &b : table()) {
        const QKeySequence seq = m_keys.value(b.command);
        if (seq == b.key)
            continue;
        out.push_back({b.command, seq, b.kind, b.standard});
    }
    return out;
}

} // namespace Shortcuts
