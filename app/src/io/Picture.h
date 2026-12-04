#pragma once

#include "doc/Doc.h"

#include <QImage>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

// File ▸ Export ▸ Picture… — g. 163's Export as Picture: docs/FORMATS.md §23.
//
// Every format goes through one `write()`, because the thing a user is choosing
// between in that dialog is the *format*, and a dialog whose formats are wired
// to five different code paths is a dialog where four of them are wrong.
namespace PictureExport {

/** g. 164 step 3's drop-down. */
enum class Area { Page, AllPages, SelectedObjects, SelectedArea };

enum class Format { Png, Jpeg, Tiff, Gif, Bmp, Svg, Eps, Pdf };

/** The resolutions this writer will be asked for: the dialog's spin box and
 *  `--export --dpi` share them, so there is one answer to "how big is too big"
 *  rather than a dialog that refuses what the command line accepts. */
constexpr qreal kMinDpi = 9;
constexpr qreal kMaxDpi = 2400;

struct Options
{
    Area area = Area::Page;
    Format format = Format::Png;
    /** Area::SelectedArea, in document pixels — g. 165's export region. */
    QRectF region;
    /** g. 164 step 2. 96 is the document's own resolution, so 1 document pixel
     *  is 1 image pixel. */
    qreal dpi = 96;
    /** Overrides the dpi when set: the dialog's Width and Height fields. */
    QSize pixelSize;
    bool transparent = false;
    int quality = 85; // JPEG
};

/** Every format, in the order the dialog's drop-down lists them. One list,
 *  because there were three — the drop-down's, the suffix lookup's and the
 *  command line's — and the ninth format would have been added to two of
 *  them. */
const QVector<Format> &formats();

QString suffix(Format f);
QString formatName(Format f);
Format formatForSuffix(const QString &suffix, bool *known = nullptr);
/** Whether the format carries curves rather than pixels — the dpi and the
 *  transparency tick do not apply to those. */
bool isVector(Format f);
/** Whether the format can carry an alpha channel at all. */
bool hasAlpha(Format f);

/** The part of the document the options select, in document pixels. Null when
 *  the selection is empty and Area::SelectedObjects was asked for. */
QRectF areaRect(const Doc::Document &d, const QVector<int> &selection, const Options &o);

/** The chosen area as pixels, at the chosen resolution. Vector formats do not
 *  go through here; the preview in the dialog does. */
QImage render(const Doc::Document &d, const QVector<int> &selection, const Options &o,
              int page = -1);

struct Result
{
    bool ok = false;
    QString error;
    QStringList files;  // Area::AllPages writes one per page
    QSize pixelSize;    // of the last file written
    qint64 bytes = 0;   // total, so the dialog can say what it will cost
    QStringList warnings;
};

Result write(const QString &path, const Doc::Document &d, const QVector<int> &selection,
             const Options &o);

} // namespace PictureExport
