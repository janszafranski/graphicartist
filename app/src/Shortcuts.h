#pragma once

#include <QHash>
#include <QKeySequence>
#include <QString>
#include <QStringList>
#include <QVector>

// The keyboard — docs/UI-SPEC.md §3.1 and §5.1, docs/FORMATS.md §38.
//
// One table holds every key the window binds, and the window reads its
// accelerators out of it rather than carrying literals beside the handlers.
// That is what makes the keyboard a thing anybody can see: before this,
// `MainWindow`'s binding list named `QKeySequence::Close` and nobody could say
// from the source which key that was. It is `Ctrl+F4` here, not `Ctrl+W` —
// a StandardKey is a per-platform *list* and `setShortcut` takes the first
// entry, so the keyboard the application actually had was written down nowhere
// (§38.5).
//
// `shortcuts.json` is the user's own edits on top, beside `preferences.json`,
// `workspaces.json` and `session.json` under the same
// `GRAPHICARTIST_CONFIG_DIR` override, for the reason the other three give:
// nothing in this tree persists through a `QSettings`, and a key somebody
// moved has to survive a restart in a file a person can read.
namespace Shortcuts {

/** What a command id addresses, which is also how the parity check resolves
 *  it. §38.1. */
enum class Kind {
    Menu,   //!< a menu path — "File ▸ Open…", the id m_actions holds
    Tool,   //!< "Tool: Pointer", a §5.1 Drawing-toolbar slot by its label
    Window, //!< "Window: Collapse Studio" — a key with no menu item behind it
};

struct Binding
{
    QString command;
    QKeySequence key;
    Kind kind = Kind::Menu;
    /** The `QKeySequence::StandardKey` this default is Qt's own answer to, or
     *  `UnknownKey`. Not used to bind anything — the text above is what binds
     *  — but the suite compares the two for every row that has one, so a
     *  platform where Qt disagrees with this table fails a case instead of
     *  moving a key quietly (§38.5). */
    QKeySequence::StandardKey standard = QKeySequence::UnknownKey;
};

/** §3.1's table and §5.1's `Key` column, in that order. Built in code, the way
 *  `Workspace::builtIns()` is: a default that had to be read back out of a
 *  file is a default that breaks when the schema moves. */
const QVector<Binding> &defaults();

/** `AppConfigLocation/shortcuts.json`, or
 *  `$GRAPHICARTIST_CONFIG_DIR/shortcuts.json` when that is set — the same
 *  override `Prefs::path()` takes. */
QString path();

/** Why a `bind` did nothing. */
enum class Refusal {
    None,
    NoSuchCommand, //!< not a command in defaults()
    Taken,         //!< another command already holds that sequence
};

/** The whole keyboard: every command in `defaults()` with the key it currently
 *  answers to. A command with an empty sequence is bound to nothing, which is
 *  a thing somebody can deliberately ask for (§38.2). */
class Map
{
public:
    /** The defaults. */
    Map();

    /** @a file applied on top of the defaults. A missing or unreadable file is
     *  not an error — it is a first run with nothing rebound. §38.4 is what a
     *  hand-edited one may not do. */
    static Map load(const QString &file);

    /** Writes the rows that differ from the defaults, and nothing else, so a
     *  default corrected in a later version still reaches somebody who never
     *  rebound it (§38.2). An empty override file is written rather than
     *  deleted: "I reset everything" and "I have never opened the dialog" look
     *  the same from here, and neither needs the file to be absent. */
    bool save(const QString &file) const;

    /** Every command, in `defaults()` order. */
    QStringList commands() const;
    bool has(const QString &command) const;
    Kind kind(const QString &command) const;

    QKeySequence sequence(const QString &command) const;
    QKeySequence defaultSequence(const QString &command) const;
    bool isDefault(const QString &command) const;

    /** The command that holds @a key now, or an empty string. An empty @a key
     *  is held by nobody. */
    QString holder(const QKeySequence &key) const;

    /** Give @a command the sequence @a key, or refuse and change nothing.
     *  An empty @a key clears the binding and is never refused. When the
     *  answer is `Taken`, @a holder — when given — is the command that has it,
     *  because "that key is taken" without saying by what leaves the person to
     *  find it by pressing things (§38.3). */
    Refusal bind(const QString &command, const QKeySequence &key, QString *holder = nullptr);

    /** Back to the table. `reset` on a command whose default is held by
     *  somebody else's override clears that other command instead of
     *  colliding — the same rule as a conflicting bind, from the other end. */
    void reset(const QString &command);
    void resetAll();

    /** The rows that are not the default — what `save` writes. */
    QVector<Binding> overrides() const;

private:
    QHash<QString, QKeySequence> m_keys;
};

} // namespace Shortcuts
