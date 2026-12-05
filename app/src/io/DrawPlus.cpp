#include "DrawPlus.h"

#include "Svg.h"
#include "Version.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace DrawPlus {

using Doc::Document;
using Doc::Layer;
using Doc::Node;
using Doc::Page;


namespace {

/** The command DRAWcreator installs as, and the directory it installs into.
 *
 *  Both, because a process the desktop started does not necessarily have the
 *  session's PATH: a `.desktop` Exec runs under whatever environment the
 *  launcher hands over, and on this machine `~/.local/bin` is on PATH because
 *  Jan's shell profile puts it there. Looking in the one place DRAWcreator's
 *  own installer writes to is what makes a double-click behave the same as a
 *  terminal run. */
constexpr auto kCommand = "drawcreator";

/** How long the converter gets. A pre-X3 drawing is an MFC object graph walked
 *  in Python and the poster takes about a second; a minute is "something is
 *  wrong", not "this is a big drawing". */
constexpr int kStartMs = 10000;
constexpr int kConvertMs = 60000;

void reassignIds(Node *n, Document *d)
{
    n->id = d->takeId();
    for (Node &c : n->children)
        reassignIds(&c, d);
}

/** The first line of @a text that says anything, for an error message. */
QString firstLine(const QByteArray &text)
{
    const QStringList lines = QString::fromUtf8(text).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (!line.trimmed().isEmpty())
            return line.trimmed();
    }
    return QString();
}

} // namespace

bool isDrawPlus(const QString &path)
{
    // `.dpx` and `.dpa` are in the type's globs and are not in DRAWcreator's
    // READABLE set, so one of those reaches the converter and is refused by
    // name. That is the right way round: the question this answers is "is this
    // a DrawPlus file", and a template this build cannot convert is still one.
    static const QStringList suffixes{QStringLiteral("dpp"), QStringLiteral("dpa"),
                                      QStringLiteral("dpx")};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QString converter()
{
    // An explicit override is the whole answer. When it is set and does not
    // name something executable the answer is "there is no converter", not
    // "look elsewhere": running a different program from the one that was
    // named is the failure mode an override exists to rule out.
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString key = QStringLiteral("GRAPHICARTIST_DRAWCREATOR");
    if (env.contains(key)) {
        const QString named = env.value(key);
        return QFileInfo(named).isExecutable() ? named : QString();
    }
    const QString onPath = QStandardPaths::findExecutable(QString::fromLatin1(kCommand));
    if (!onPath.isEmpty())
        return onPath;
    const QString local =
            QDir(QDir::homePath()).absoluteFilePath(QStringLiteral(".local/bin/")
                                                    + QString::fromLatin1(kCommand));
    return QFileInfo(local).isExecutable() ? local : QString();
}

bool load(const QString &path, Document *out, QString *error, QStringList *warnings)
{
    const auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QString name = QFileInfo(path).fileName();

    if (!QFileInfo(path).isFile())
        return fail(QStringLiteral("There is no file at %1.").arg(path));

    const QString tool = converter();
    if (tool.isEmpty()) {
        // Named, and with a way out of it. This is the message that replaces
        // the one JAN-272 is about: handing a `.dpp` to Jai::load got "Could
        // not open" and the ZIP reader's complaint, which told nobody that the
        // file was a DrawPlus drawing or what opens one.
        return fail(QStringLiteral(
                            "%1 is a Serif DrawPlus drawing. %2 does not read "
                            "DrawPlus files itself — it converts them with "
                            "“%3”, from the just a… DRAWcreator install, and "
                            "that command is not on this machine.\n\n"
                            "Install serif-linux, or open the drawing in DRAWcreator and "
                            "export it as an SVG.")
                            .arg(name, QString::fromUtf8(App::kName),
                                 QString::fromLatin1(kCommand)));
    }

    QTemporaryDir dir;
    if (!dir.isValid())
        return fail(QStringLiteral("Could not make a working directory to convert %1 in.")
                            .arg(name));

    QProcess convert;
    convert.setProgram(tool);
    // Not --quiet: the summary it prints is where "3 object(s) this reader
    // cannot place" comes from, and a page that arrives three objects short
    // has to say so. NO_COLOR because the summary is parsed, and serif-linux's
    // theme module puts escapes in it for a terminal that can take them.
    convert.setArguments({path, QStringLiteral("--export"), dir.path(),
                          QStringLiteral("--embed-images")});
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("NO_COLOR"), QStringLiteral("1"));
    convert.setProcessEnvironment(env);
    convert.start();
    if (!convert.waitForStarted(kStartMs))
        return fail(QStringLiteral("Could not run %1 to convert %2.").arg(tool, name));
    if (!convert.waitForFinished(kConvertMs)) {
        convert.kill();
        convert.waitForFinished();
        return fail(QStringLiteral("%1 did not finish converting %2 within %3 seconds.")
                            .arg(QString::fromLatin1(kCommand), name)
                            .arg(kConvertMs / 1000));
    }
    if (convert.exitStatus() != QProcess::NormalExit || convert.exitCode() != 0) {
        // The converter refuses by naming what it looked for, so its own words
        // are a better error than anything that could be written here.
        const QString said = firstLine(convert.readAllStandardError());
        return fail(said.isEmpty()
                            ? QStringLiteral("%1 could not read %2.")
                                      .arg(QString::fromLatin1(kCommand), name)
                            : QStringLiteral("%1 could not read %2:\n\n%3")
                                      .arg(QString::fromLatin1(kCommand), name, said));
    }

    // One SVG per page, `page-001.svg` upwards — DRAWcreator writes one file
    // per page rather than stacking them, because a multi-page drawing does
    // not map onto one SVG. Sorted by name, which is sorted by page: the
    // number is zero-padded for exactly that reason.
    const QStringList files = QDir(dir.path())
                                      .entryList({QStringLiteral("page-*.svg")},
                                                 QDir::Files, QDir::Name);
    if (files.isEmpty()) {
        const QString said = firstLine(convert.readAllStandardOutput());
        return fail(QStringLiteral("%1 read %2 but wrote no pages%3")
                            .arg(QString::fromLatin1(kCommand), name,
                                 said.isEmpty() ? QStringLiteral(".")
                                                : QStringLiteral(":\n\n") + said));
    }

    Document d = Document::blank();
    d.title = QFileInfo(path).completeBaseName();
    d.pages.clear();

    for (const QString &file : files) {
        const QString full = QDir(dir.path()).absoluteFilePath(file);
        Document one;
        QString why;
        QStringList pageWarnings;
        if (!Svg::load(full, &one, &why, &pageWarnings))
            return fail(QStringLiteral("%1 converted %2, but its page %3 could not be read:\n\n%4")
                                .arg(QString::fromLatin1(kCommand), name, file, why));
        if (one.pages.isEmpty())
            continue;

        // Content-addressed keys, so two pages that place the same photograph
        // contribute one asset and there is nothing to rename.
        for (auto it = one.assets.cbegin(); it != one.assets.cend(); ++it)
            d.assets.insert(it.key(), it.value());

        Page page = one.pages.first();
        page.id = d.takeId();
        page.name = QStringLiteral("Page %1").arg(d.pages.size() + 1);
        // Ids are per document and every page arrived from its own Svg::read
        // with its own counter, so the second page's "node 3" is the first
        // page's as well. Selection, hit-testing and undo are all by id.
        for (Layer &layer : page.layers) {
            layer.id = d.takeId();
            for (Node &n : layer.children)
                reassignIds(&n, &d);
        }
        d.pages.append(page);

        for (const QString &w : pageWarnings) {
            const QString note = files.size() > 1
                    ? QStringLiteral("page %1: %2").arg(d.pages.size()).arg(w)
                    : w;
            if (warnings && !warnings->contains(note))
                warnings->append(note);
        }
    }

    if (d.pages.isEmpty())
        return fail(QStringLiteral("%1 wrote %2 page file(s) for %3 and none of them had a page "
                                   "in it.")
                            .arg(QString::fromLatin1(kCommand))
                            .arg(files.size())
                            .arg(name));

    // What the converter itself said about the reading, relayed rather than
    // swallowed. The first line is its summary — object counts, and the count
    // of objects it could not place — and each "note:" after it is one thing
    // the file asked for that the reader could not do.
    const QStringList said = QString::fromUtf8(convert.readAllStandardOutput())
                                     .split(QLatin1Char('\n'));
    for (const QString &line : said) {
        const QString note = line.trimmed();
        // "Written to DIR" is the converter telling a terminal where the
        // files went, and the directory is a temporary one nobody can look in.
        if (note.isEmpty() || note.startsWith(QStringLiteral("Written to ")))
            continue;
        if (warnings)
            warnings->append(note.startsWith(QStringLiteral("note: ")) ? note.mid(6) : note);
    }

    *out = d;
    if (error)
        error->clear();
    return true;
}

} // namespace DrawPlus
