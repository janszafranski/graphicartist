#include "io/ExportCommand.h"

#include "doc/Doc.h"
#include "io/DrawPlus.h"
#include "io/Eps.h"
#include "io/Jai.h"
#include "io/Pdf.h"
#include "io/Picture.h"
#include "io/Svg.h"

#include <QFileInfo>
#include <QVector>

namespace ExportCommand {
namespace {

using PictureExport::Format;

constexpr int kBadRequest = 2;
constexpr int kCannotWrite = 3;

Outcome fail(int code, const QString &error)
{
    Outcome o;
    o.exitCode = code;
    o.error = error;
    return o;
}

QString suffixList()
{
    QStringList all;
    for (Format f : PictureExport::formats())
        all << PictureExport::suffix(f);
    return all.join(QStringLiteral(", "));
}

/** The reader is chosen by the input's suffix, as File ▸ Open does — and the
 *  error comes back with the path in front of it, because the caller of a
 *  helper process is reporting on a file it chose rather than one it is looking
 *  at. "No such file or directory" on its own names nothing. */
bool readDocument(const QString &path, Doc::Document *out, QString *error, QStringList *warnings)
{
    QString why;
    const bool isSvg = QFileInfo(path).suffix().compare(QStringLiteral("svg"), Qt::CaseInsensitive)
            == 0;
    // The saved selection is read and dropped: §23.2's Selected Objects is a
    // request about what is selected *now*, in a window, and there is no window
    // here. `--export` is always the page.
    QVector<int> selection;
    // **Five** readers, the same five and in the same order as openFile,
    // because the sentence above is a promise: a `.dpp` that opens in the
    // window and cannot be rendered by the command line would make this
    // interface a different application from the one it reports for (§32), and
    // the same goes for the PDF and the EPS that joined the list in §39.
    //
    // A PDF comes in with its routes unreported here, which is the one place
    // that is acceptable: §39.3's per-page route goes in the hint bar, and
    // there is no hint bar in a pipe. What a page lost still reaches the
    // caller, because `warnings` is this interface's hint bar and `run()`
    // relays it.
    const bool ok = isSvg ? Svg::load(path, out, &why, warnings)
            : Pdf::isPdf(path)
            ? Pdf::load(path, out, Pdf::Options(), nullptr, &why, warnings)
            : Eps::isEps(path)
            ? Eps::load(path, out, &why, warnings)
            : DrawPlus::isDrawPlus(path)
            ? DrawPlus::load(path, out, &why, warnings)
            : Jai::load(path, out, &selection, &why, warnings);
    if (!ok)
        *error = QStringLiteral("%1: %2").arg(path, why);
    return ok;
}

} // namespace

Outcome run(const Request &r)
{
    if (r.input.isEmpty())
        return fail(kBadRequest, QStringLiteral("--export needs a document to export"));

    // The output's suffix is the only way this interface names a format, so an
    // absent or unknown one is refused. The alternative is §23.4's worse
    // outcome arrived at from the other direction: `--export design.jai` would
    // write a PNG under a name that says it is a drawing.
    const QString suffix = QFileInfo(r.output).suffix();
    bool knownSuffix = false;
    const Format format = PictureExport::formatForSuffix(suffix, &knownSuffix);
    if (!knownSuffix) {
        return fail(kBadRequest,
                    suffix.isEmpty()
                            ? QStringLiteral("%1: no suffix, so there is no format to write — "
                                             "name it one of %2")
                                      .arg(r.output, suffixList())
                            : QStringLiteral("%1: %2 is not a format this writes — try %3")
                                      .arg(r.output, suffix, suffixList()));
    }

    const bool vector = PictureExport::isVector(format);
    if (r.dpi != 0 && (r.dpi < PictureExport::kMinDpi || r.dpi > PictureExport::kMaxDpi)) {
        return fail(kBadRequest, QStringLiteral("--dpi %1 is outside %2 to %3")
                                         .arg(r.dpi)
                                         .arg(PictureExport::kMinDpi)
                                         .arg(PictureExport::kMaxDpi));
    }

    Outcome out;
    Doc::Document doc;
    if (!readDocument(r.input, &doc, &out.error, &out.warnings)) {
        out.exitCode = kBadRequest;
        return out;
    }

    // Read, but there is nothing in it to draw. A problem with the file the
    // caller gave us, not with the file we are writing, so it answers with the
    // other code. Everything from here keeps the read's warnings: whatever the
    // reader could not make sense of is part of why this went the way it did.
    if (doc.pages.isEmpty()) {
        out.exitCode = kBadRequest;
        out.error = QStringLiteral("%1: read, but it has no pages to export").arg(r.input);
        return out;
    }

    if (r.page != 0) {
        if (r.page < 1 || r.page > doc.pages.size()) {
            out.exitCode = kBadRequest;
            out.error = QStringLiteral("%1 has %2 page(s), so there is no page %3")
                                .arg(r.input)
                                .arg(doc.pages.size())
                                .arg(r.page);
            return out;
        }
        // A master page is a page of the document in every other sense, but it
        // is not what "page 3" means to someone who asked for page 3.
        doc.editingMaster = false;
        doc.activePage = r.page - 1;
    }

    PictureExport::Options o;
    o.area = PictureExport::Area::Page;
    o.format = format;
    o.transparent = r.transparent;
    if (r.dpi != 0) {
        o.dpi = r.dpi;
        // Not ignored in silence: a caller that asked for 300dpi and got an SVG
        // has asked for something the format does not have, and the file it
        // gets is right while its expectation of the file is not.
        if (vector) {
            out.warnings << QStringLiteral("%1 holds curves, not pixels, so --dpi %2 does not "
                                           "apply to it")
                                    .arg(PictureExport::formatName(format))
                                    .arg(r.dpi);
        }
    }

    const PictureExport::Result res = PictureExport::write(r.output, doc, {}, o);
    out.warnings += res.warnings;
    if (!res.ok) {
        out.exitCode = kCannotWrite;
        // The path in front, even where the writer already names the file:
        // its messages carry the basename only, and "could not write out.png"
        // does not tell a caller which `out.png` — which is the one thing it
        // cannot work out for itself. Saying the directory twice is cheaper
        // than not saying it once.
        out.error = QStringLiteral("%1: %2").arg(r.output, res.error);
        return out;
    }

    out.exitCode = 0;
    out.pixelSize = res.pixelSize;
    out.vector = vector;
    return out;
}

} // namespace ExportCommand
