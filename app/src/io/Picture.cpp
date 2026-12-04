#include "Picture.h"

#include "Version.h"
#include "geom/Geom.h"
#include "io/Eps.h"
#include "io/Gif.h"
#include "io/Svg.h"
#include "render/Scene.h"

#include <QDir>
#include <QFileInfo>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSaveFile>

#include <functional>

namespace PictureExport {
namespace {

using namespace Doc;

constexpr qreal kPxPerMm = 96.0 / 25.4;

const Page *pageAt(const Document &d, int index)
{
    if (index >= 0 && index < d.pages.size())
        return &d.pages.at(index);
    return d.page();
}

/** @a page with everything but @a keep hidden, for Area::SelectedObjects. */
Page onlyThese(const Page &page, const QVector<int> &keep)
{
    Page out = page;
    const std::function<bool(Node &)> prune = [&](Node &n) {
        if (keep.contains(n.id))
            return true;
        bool any = false;
        for (Node &c : n.children) {
            if (prune(c))
                any = true;
            else
                c.visible = false;
        }
        return any;
    };
    for (Layer &l : out.layers) {
        for (Node &n : l.children) {
            if (!prune(n))
                n.visible = false;
        }
    }
    return out;
}

QString numbered(const QString &path, int n, int of)
{
    const QFileInfo info(path);
    const int width = QString::number(of).size();
    return info.dir().filePath(info.completeBaseName() + QStringLiteral("-")
                               + QStringLiteral("%1").arg(n, width, 10, QLatin1Char('0'))
                               + QStringLiteral(".") + info.suffix());
}

qint64 sizeOf(const QString &path)
{
    return QFileInfo(path).size();
}

/** A PDF of exactly @a area — not the print path's sheet, which has a printer's
 *  page size and margins. Export as Picture means "this rectangle", and a PDF
 *  of a rectangle is a page the size of that rectangle. More than one entry in
 *  @a pages writes a multi-page PDF, which is the one place where All Pages
 *  does not mean several files. */
bool writePdf(const QString &path, const Document &d, const QVector<QPair<Page, QRectF>> &pages,
              QString *error)
{
    if (pages.isEmpty()) {
        if (error)
            *error = QStringLiteral("there is nothing to write");
        return false;
    }
    const QRectF area = pages.first().second;
    QPdfWriter w(path);
    w.setTitle(d.title);
    w.setCreator(QStringLiteral("%1 %2").arg(QString::fromUtf8(App::kName),
                                             QLatin1String(App::kVersion)));
    w.setResolution(300);
    w.setPageSize(QPageSize(QSizeF(area.width() / kPxPerMm, area.height() / kPxPerMm),
                            QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));

    QPainter p;
    if (!p.begin(&w)) {
        if (error)
            *error = QStringLiteral("could not write %1").arg(QFileInfo(path).fileName());
        return false;
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal k = w.resolution() / 96.0;
    for (int i = 0; i < pages.size(); ++i) {
        const QRectF box = pages.at(i).second;
        if (i) {
            w.setPageSize(QPageSize(QSizeF(box.width() / kPxPerMm, box.height() / kPxPerMm),
                                    QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
            if (!w.newPage())
                break;
        }
        const QTransform base =
                Geom::mul(Geom::scale(k, k), Geom::translate(-box.x(), -box.y()));
        Scene::paintPage(&p, d, pages.at(i).first, base);
    }
    p.end();
    return true;
}

} // namespace

const QVector<Format> &formats()
{
    static const QVector<Format> all = {Format::Png, Format::Jpeg, Format::Tiff, Format::Gif,
                                        Format::Bmp, Format::Svg,  Format::Eps,  Format::Pdf};
    return all;
}

QString suffix(Format f)
{
    switch (f) {
    case Format::Png:
        return QStringLiteral("png");
    case Format::Jpeg:
        return QStringLiteral("jpg");
    case Format::Tiff:
        return QStringLiteral("tif");
    case Format::Gif:
        return QStringLiteral("gif");
    case Format::Bmp:
        return QStringLiteral("bmp");
    case Format::Svg:
        return QStringLiteral("svg");
    case Format::Eps:
        return QStringLiteral("eps");
    case Format::Pdf:
        return QStringLiteral("pdf");
    }
    return QStringLiteral("png");
}

QString formatName(Format f)
{
    switch (f) {
    case Format::Png:
        return QStringLiteral("PNG");
    case Format::Jpeg:
        return QStringLiteral("JPEG");
    case Format::Tiff:
        return QStringLiteral("TIFF");
    case Format::Gif:
        return QStringLiteral("GIF");
    case Format::Bmp:
        return QStringLiteral("BMP");
    case Format::Svg:
        return QStringLiteral("SVG");
    case Format::Eps:
        return QStringLiteral("EPS");
    case Format::Pdf:
        return QStringLiteral("PDF");
    }
    return QStringLiteral("PNG");
}

Format formatForSuffix(const QString &s, bool *known)
{
    const QString lower = s.toLower();
    for (Format f : formats()) {
        if (lower == suffix(f)) {
            if (known)
                *known = true;
            return f;
        }
    }
    // The two spellings Qt accepts and this table does not list.
    if (lower == QStringLiteral("jpeg")) {
        if (known)
            *known = true;
        return Format::Jpeg;
    }
    if (lower == QStringLiteral("tiff")) {
        if (known)
            *known = true;
        return Format::Tiff;
    }
    if (known)
        *known = false;
    return Format::Png;
}

bool isVector(Format f)
{
    return f == Format::Svg || f == Format::Eps || f == Format::Pdf;
}

bool hasAlpha(Format f)
{
    return f == Format::Png || f == Format::Tiff || f == Format::Svg;
}

QRectF areaRect(const Document &d, const QVector<int> &selection, const Options &o)
{
    const Page *page = d.page();
    switch (o.area) {
    case Area::Page:
    case Area::AllPages:
        return page ? page->rect() : QRectF();
    case Area::SelectedObjects:
        return worldBounds(d, selection);
    case Area::SelectedArea:
        return o.region.normalized();
    }
    return QRectF();
}

QImage render(const Document &d, const QVector<int> &selection, const Options &o, int pageIndex)
{
    const Page *src = pageAt(d, pageIndex);
    if (!src)
        return QImage();
    QRectF area = o.area == Area::AllPages ? src->rect() : areaRect(d, selection, o);
    if (!area.isValid() || area.isEmpty())
        return QImage();

    // The dialog's Width and Height win over the dpi when they are set, which
    // is what g. 164 step 2 offers: "scale the picture to a new size … or
    // adjust the dpi".
    const qreal k = o.pixelSize.isValid() && o.pixelSize.width() > 0
            ? o.pixelSize.width() / area.width()
            : o.dpi / 96.0;
    const int w = o.pixelSize.isValid() && o.pixelSize.width() > 0
            ? o.pixelSize.width()
            : qMax(1, qRound(area.width() * k));
    const int h = o.pixelSize.isValid() && o.pixelSize.height() > 0
            ? o.pixelSize.height()
            : qMax(1, qRound(area.height() * k));

    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull())
        return img;
    // The resolution it was actually rendered at, stamped on it. Without this
    // the file carries Qt's `QImage` default of 96 dpi whatever was asked for,
    // so a 300-dpi export of an A4 page says it is twenty-five inches wide —
    // and the resolution in a raster file is exactly how every layout and
    // print application decides how big to place it. The pixels were always
    // right; the file's statement about itself was not, which is §23.4's rule
    // about claiming one thing and containing another, from the metadata side.
    //
    // Worked out from the pixels written rather than from `o.dpi`, so that the
    // dialog's Width and Height fields — which override the dpi, and can be
    // set independently of each other — come out labelled with the two
    // resolutions they actually implied.
    img.setDotsPerMeterX(qRound(w / area.width() * 96.0 / 0.0254));
    img.setDotsPerMeterY(qRound(h / area.height() * 96.0 / 0.0254));
    const bool alpha = o.transparent && hasAlpha(o.format);
    img.fill(alpha ? Qt::transparent : QColor(Qt::white));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const Page shown =
            o.area == Area::SelectedObjects && !selection.isEmpty() ? onlyThese(*src, selection)
                                                                    : *src;
    // The area's top-left goes to the image's, and the scale is the image's own
    // — so what is exported is exactly the rectangle that was asked for, at the
    // resolution that was asked for, through the same scene walk as the canvas.
    const QTransform base = Geom::mul(Geom::scale(w / area.width(), h / area.height()),
                                      Geom::translate(-area.x(), -area.y()));
    Scene::paintPage(&p, d, shown, base);
    p.end();
    return img;
}

Result write(const QString &path, const Document &d, const QVector<int> &selection,
             const Options &options)
{
    Result r;
    Options o = options;
    bool knownSuffix = false;
    const QString given = QFileInfo(path).suffix();
    if (!given.isEmpty()) {
        const Format fromName = formatForSuffix(given, &knownSuffix);
        // The suffix the user typed wins: a file called .png that is a TIFF
        // inside is a worse outcome than ignoring the Format drop-down.
        if (knownSuffix && fromName != o.format) {
            r.warnings << QStringLiteral("%1 names a %2, so a %2 is what was written")
                                  .arg(QFileInfo(path).fileName(), formatName(fromName));
            o.format = fromName;
        }
    }

    const Page *page = d.page();
    if (!page) {
        r.error = QStringLiteral("there is no page to export");
        return r;
    }
    if (o.area == Area::SelectedObjects && selection.isEmpty()) {
        r.error = QStringLiteral("nothing is selected, so there is no selection to export");
        return r;
    }
    const QRectF area = areaRect(d, selection, o);
    if (!area.isValid() || area.isEmpty()) {
        r.error = QStringLiteral("that export area is empty");
        return r;
    }
    if (o.transparent && !hasAlpha(o.format)) {
        r.warnings << QStringLiteral("%1 cannot carry transparency, so the page colour was "
                                     "written behind the artwork")
                              .arg(formatName(o.format));
    }
    if (o.area == Area::AllPages && o.format == Format::Svg) {
        r.warnings << QStringLiteral("an SVG holds one page, so All Pages wrote the page you "
                                     "are on");
    }

    // ------------------------------------------------------------ vectors ---
    if (o.format == Format::Svg) {
        if (o.area != Area::Page && o.area != Area::AllPages) {
            r.warnings << QStringLiteral("SVG is written as the whole page: the export area "
                                         "cannot crop curves without cutting them");
        }
        QString error;
        QStringList warnings;
        if (!Svg::save(path, d, &error, &warnings)) {
            r.error = error;
            return r;
        }
        r.warnings += warnings;
        r.files << path;
        r.bytes = sizeOf(path);
        r.pixelSize = QSize(qRound(area.width()), qRound(area.height()));
        r.ok = true;
        return r;
    }
    if (o.format == Format::Eps) {
        QString error;
        QStringList warnings;
        if (!Eps::save(path, d, area, &error, &warnings)) {
            r.error = error;
            return r;
        }
        r.warnings += warnings;
        r.files << path;
        r.bytes = sizeOf(path);
        r.pixelSize = QSize(qRound(area.width()), qRound(area.height()));
        r.ok = true;
        return r;
    }
    if (o.format == Format::Pdf) {
        QString error;
        QVector<QPair<Page, QRectF>> pages;
        if (o.area == Area::AllPages) {
            for (const Page &p : d.pages)
                pages << qMakePair(p, p.rect());
        } else {
            pages << qMakePair(o.area == Area::SelectedObjects ? onlyThese(*page, selection)
                                                               : *page,
                               area);
        }
        if (!writePdf(path, d, pages, &error)) {
            r.error = error;
            return r;
        }
        r.files << path;
        r.bytes = sizeOf(path);
        r.pixelSize = QSize(qRound(area.width()), qRound(area.height()));
        r.ok = true;
        return r;
    }

    // ------------------------------------------------------------- pixels ---
    const auto writeRaster = [&](const QString &where, const QImage &img) {
        if (img.isNull()) {
            r.error = QStringLiteral("that export area is empty");
            return false;
        }
        if (o.format == Format::Gif) {
            // Qt's GIF handler reads and does not write, so ours does — the
            // same encoder §21.7's animation goes through, with one frame.
            QString error;
            const QByteArray bytes = Gif::encode({{img.convertToFormat(QImage::Format_RGB32), 0}},
                                                 false, &error);
            if (bytes.isEmpty()) {
                r.error = error.isEmpty() ? QStringLiteral("could not encode the GIF") : error;
                return false;
            }
            QSaveFile f(where);
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
                r.error = QStringLiteral("could not write %1").arg(QFileInfo(where).fileName());
                return false;
            }
        } else {
            QImage out = img;
            if (!hasAlpha(o.format))
                out = img.convertToFormat(QImage::Format_RGB32);
            if (!out.save(where, nullptr, o.format == Format::Jpeg ? o.quality : -1)) {
                r.error = QStringLiteral("could not write %1").arg(QFileInfo(where).fileName());
                return false;
            }
        }
        r.files << where;
        r.bytes += sizeOf(where);
        r.pixelSize = img.size();
        return true;
    };

    if (o.area == Area::AllPages) {
        for (int i = 0; i < d.pages.size(); ++i) {
            const QString where = numbered(path, i + 1, d.pages.size());
            if (!writeRaster(where, render(d, selection, o, i)))
                return r;
        }
        r.ok = true;
        return r;
    }

    if (!writeRaster(path, render(d, selection, o)))
        return r;
    r.ok = true;
    return r;
}

} // namespace PictureExport
