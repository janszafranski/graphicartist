#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Declared, not included: `StartScreen.h` holds an Entry in its Choice, and a
// dialog header has no business pulling the whole document model in behind it.
namespace Doc {
struct Document;
}

// Templates — the Startup Assistant's "instant drawing from a pre-designed
// sample" (g. 12), and File ▸ Save As Template… (UI-SPEC §3).
//
// A template is **a document, not a document type**. There is one rule the
// rest of the application depends on:
//
//   Using a template produces a *new, untitled* document. The template file is
//   never the document's path, so the first Save asks where — a template you
//   could save over by pressing Ctrl+S out of habit is a template you lose the
//   first time you use it. X8 has a separate `.dpx` extension to make that
//   impossible; we get the same guarantee from where the file lives and from
//   the window never adopting its path.
//
// The built-ins are built in **code**, the way `Workspace::builtIns()` and the
// brush library are, rather than shipped as `.jai` assets. A sample drawing
// that has to round-trip through the reader to be shown is a sample drawing
// that breaks when the schema moves; these are the same four presets described
// in the same terms as the pages they are built on, and they cannot drift away
// from a format they are not stored in.
namespace Templates {

struct Entry
{
    /** What the Assistant shows, and the suggested file name for one of the
     *  user's own. */
    QString name;

    /** One line under the name: what the sample is for. */
    QString note;

    /** Empty for a built-in; the `.jai` path for one of the user's own. */
    QString file;

    /** The sub-category the Assistant files this under, or empty for the
     *  ungrouped samples at the top of the list. g. 169's preset presentation
     *  layouts are offered "in sub-categories for either 16:9 or 4:3 aspect
     *  ratio slides", and this is that grouping — one list with headings
     *  rather than a second list beside it. */
    QString category;

    bool isBuiltIn() const { return file.isEmpty(); }
};

/** `AppDataLocation/templates`, or `$GRAPHICARTIST_CONFIG_DIR/templates` when
 *  that is set — the same override Prefs::path() takes, so a test and a
 *  side-by-side build get their own. */
QString directory();

/** The four built-ins, in the order the Assistant lists them. */
const QVector<Entry> &builtIns();

/** The built-ins, then whatever is in @a dir, by name. A directory that does
 *  not exist is a first run and not an error. */
QVector<Entry> all(const QString &dir);

/** The document @a e names.
 *
 *  For a built-in this constructs it; for one of the user's own it reads the
 *  file. Either way the result has **no path and no selection**, which is what
 *  makes it a new document rather than an opened one. @returns false with
 *  @a error set. */
bool document(const Entry &e, Doc::Document *out, QString *error);

/** Write @a d to @a dir as a template called @a name — File ▸ Save As
 *  Template…. The name is used as the file name with everything a file name
 *  cannot hold replaced, so "A4 poster (2026)" is a legal file and still reads
 *  as what it was called. @returns the path written, or an empty string with
 *  @a error set. */
QString save(const QString &name, const Doc::Document &d, const QString &dir, QString *error);

/** The file name @a name would be written to, without writing anything. */
QString fileNameFor(const QString &name);

/** @a name with everything a file name cannot hold taken out, and no suffix —
 *  @a fallback when nothing legible is left.
 *
 *  The half of `fileNameFor` that is not about templates at all, and shared
 *  rather than copied: g. 166's Export Name is also a label somebody typed
 *  that has to become a file name, and two copies of this rule would be two
 *  answers to "can I call it `Front/back`?". */
QString stemFor(const QString &name, const QString &fallback = QString());

} // namespace Templates
