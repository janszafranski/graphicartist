#pragma once

#include "doc/Doc.h"

#include <QImage>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>

class QPainter;
class QPrinter;

// Print, publish and share: docs/FORMATS.md §22.
//
// The whole chapter stands on one idea — a **sheet** is a list of placements,
// and a placement is "page p, drawn into this rect on the sheet, turned by this
// much". Imposition, tiling, scale-to-fit, auto-rotation and separations are
// all just different ways of building that list. Nothing in here owns a
// printer, a dialog or a window: `sheets()` is a pure function of the document
// and the options, so the preview, the PDF and the paper all ask the same
// question and cannot disagree about the answer (FORMATS §22.1).
namespace Print {

/** g. 160 step 5: what the range drop-down offers.
 *
 *  `Overlay` is §4 item 18's Print Overlay — the current page cropped to the
 *  rectangle that overlay is aimed at, which is what makes the overlay a
 *  control and not a drawing. Appended rather than inserted: PrintUi indexes
 *  this enum straight into its combo, so a value in the middle would silently
 *  renumber every range in every saved job. */
enum class Range { EntireDrawing, CurrentPage, Pages, CurrentSelection, Overlay };

/** g. 160's Include drop-down, which narrows whatever the range chose. */
enum class Include { All, Odd, Even };

/** g. 161 step 6. Percent uses `scale`; the two fits compute their own. */
enum class Scaling { Percent, ShrinkToFit, ScaleToFit };

/** g. 158's Imposition Mode. The guide names "folded books, booklets, and
 *  more" without listing the modes, so this set is ours and FORMATS §22.4
 *  writes down exactly what each one does. */
enum class Imposition { None, NUp, Booklet, Fold };

/** g. 159's "separations basics". A plate is one ink's coverage. */
enum class Plate { Composite, Cyan, Magenta, Yellow, Black };

QString plateName(Plate p);

// ------------------------------------------------------------------- ink ---

/** One place's worth of ink, as four fractions of full coverage.
 *
 *  The document model is RGB throughout (`Doc::Paint`), so this is a
 *  **conversion made where the ink is laid down** — on a separation plate and
 *  in a CMYK PDF — and not a colour a document can hold. It is one struct and
 *  one rule for both, which is the only reason a plate and a published file
 *  cannot disagree about how much cyan is in a colour (FORMATS §22.6). */
struct Ink
{
    qreal c = 0, m = 0, y = 0, k = 0;
    /** One plate's coverage. `Composite` answers the black, which is what the
     *  composite proof of a plate job shows. */
    qreal of(Plate p) const;
};

/** FORMATS §22.6's rule, and the whole of it: **maximum black generation and
 *  nothing else**. The black takes as much as it can (`1 - max(r,g,b)`), the
 *  three chromatic inks carry what is left of each channel, and there is no
 *  under-colour removal, no ink limit, no dot gain and no profile anywhere in
 *  it. Alpha is not ink and is ignored — transparency is a separate question,
 *  answered by flattening.
 *
 *  Stated, and not inherited: Qt's own `QColor::toCmyk` happens to compute the
 *  same four numbers, and a CMYK PDF is written through it, so the suite reads
 *  the published file back and checks its operands against this function
 *  rather than trusting that the two will always agree. */
Ink inkOf(const QColor &colour);

/** inkOf() inverted, exactly: `(1-c)(1-k)` per channel. Lossless for every
 *  colour inkOf() produced, which is what makes the conversion safe to apply
 *  to a page that is then drawn on screen. */
QColor colourOf(const Ink &ink);

struct Options
{
    Range range = Range::EntireDrawing;
    QString pages;                  // "1,3,5" or "2-5" — Range::Pages only
    Include include = Include::All;
    bool reverse = false;           // g. 160: print the range backwards

    Scaling scaling = Scaling::Percent;
    qreal scale = 100.0;            // percent, Scaling::Percent only
    bool autoRotate = true;         // g. 161 step 7

    Imposition imposition = Imposition::None;
    int rows = 1;                   // NUp
    int columns = 2;                // NUp

    /** g. 157: "switch on/off page marks when generating professional
     *  output" — crop marks, registration targets, a tint bar and an info
     *  line, all drawn in the sheet's margin. */
    bool pageMarks = false;

    QVector<Plate> plates = {Plate::Composite};

    /** The printer sheet and its margins, in document pixels (96 per inch).
     *  Defaults to A4 portrait with 10mm margins, which is what the Margins
     *  toolbar opens on. */
    QSizeF sheet = QSizeF(793.701, 1122.520);
    Doc::Margins margins{37.8, 37.8, 37.8, 37.8};

    int copies = 1;
    bool collate = true;

    /** When the scaled page is larger than the printable area, carry it across
     *  several sheets rather than clipping it. `tileOverlap` is in document
     *  pixels and is repeated on both tiles, so a 10mm overlap leaves 10mm of
     *  the drawing on each of the two sheets that meet there. */
    bool tile = false;
    qreal tileOverlap = 37.8;

    /** Raster resolution for the parts that cannot stay vector: a separation
     *  plate, and a flattened page in a PDF/X profile. */
    qreal rasterDpi = 300;

    /** Set by a PDF profile that may not carry transparency: a page that uses
     *  any goes down as one image at `rasterDpi` instead of as vectors. It
     *  lives here rather than in Profile so the preview can show the flattened
     *  page rather than a prettier lie (FORMATS §22.7). */
    bool flattenTransparency = false;

    /** Set by a PDF profile that writes CMYK: every colour in the file is
     *  converted by `inkOf()`'s rule, and a flattened page goes in as CMYK
     *  pixels rather than RGB ones. Beside `flattenTransparency` and for the
     *  same reason — the preview is rendered through these options, so what
     *  the dialog shows is what the file will be. */
    bool cmyk = false;
};

/** One page on a sheet. `rotation` is 0 or 180 for an imposition, 90 or 270
 *  when auto-rotation turned the page to fit the sheet. The rect is the page's
 *  box on the sheet *before* the rotation is applied about its centre, which is
 *  why a rotated placement's rect is still the size of the slot it sits in. */
struct Placement
{
    int page = -1; // index into Document::pages
    QRectF rect;   // on the sheet, document pixels from the sheet's top-left
    qreal rotation = 0;
    /** The part of the page that goes into `rect`, in page coordinates. Null
     *  means the whole page, which is every range but Range::Overlay. It is on
     *  the placement rather than read from the document in the painter so that
     *  `sheets()` stays the one answer to "what is printed where" — the
     *  preview, the PDF and the paper all read this. */
    QRectF source;
};

struct Sheet
{
    QVector<Placement> places;
    Plate plate = Plate::Composite;
    /** What the info mark and the preview's navigator call this sheet —
     *  "Sheet 2 of 6", plus the plate when there is more than one. */
    QString label;
    /** Tile coordinates, 0-based, for the label. (0,0) when not tiling. */
    int tileRow = 0;
    int tileColumn = 0;
};

/** g. 160: "enter 1,3,5 or 2-5, or any combination of the two". 1-based in,
 *  0-based out, de-duplicated, in the order written. An entry outside the
 *  document is named in @a warnings and dropped rather than clamped — a typo
 *  that silently prints page 1 is worse than one that says so. */
QVector<int> parsePageList(const QString &spec, int pageCount, QStringList *warnings = nullptr);

/** The pages the range and the Include drop-down select, in print order.
 *  @a selection is the ids of the selected objects: Range::CurrentSelection
 *  prints the pages those objects are on. */
QVector<int> pagesForRange(const Doc::Document &d, const Options &o,
                           const QVector<int> &selection = {}, QStringList *warnings = nullptr);

/** The sheets a job comes to. One sheet per plate per tile per imposition
 *  sheet, in the order they are printed. */
QVector<Sheet> sheets(const Doc::Document &d, const Options &o, const QVector<int> &pages);

/** pagesForRange() then sheets() — what every caller that has not already
 *  resolved the range wants. */
QVector<Sheet> sheetsForRange(const Doc::Document &d, const Options &o,
                              const QVector<int> &selection = {},
                              QStringList *warnings = nullptr);

/** The printable area inside the sheet's margins. */
QRectF printable(const Options &o);

/** Draw one sheet. @a base maps sheet coordinates (document pixels, origin at
 *  the sheet's top-left) to the device. Paints the pages, their marks and, for
 *  a plate, that ink's coverage.
 *
 *  @a onlySelected restricts the artwork to those node ids, which is what
 *  Range::CurrentSelection means for the page the selection is on. */
void paintSheet(QPainter *p, const Doc::Document &d, const Sheet &s, const Options &o,
                const QTransform &base, const QVector<int> &onlySelected = {});

/** One sheet as an image at @a dpi — the preview, and what a separation plate
 *  goes into a PDF as. */
QImage renderSheet(const Doc::Document &d, const Sheet &s, const Options &o, qreal dpi,
                   const QVector<int> &onlySelected = {});

// ------------------------------------------------------------------- PDF ---

/** g. 161's Profile drop-down: "ready-to-go PDF profiles for both screen-ready
 *  and professional use". A profile is a named set of the options below — it
 *  never adds behaviour of its own, so what a profile does is readable in one
 *  struct rather than spread through the publisher. */
struct Profile
{
    QString name;
    QString compatibility; // the PDF version written into the file
    /** The resolution of the parts that cannot be vectors — a flattened page,
     *  a separation plate. Placed pictures go in at their own resolution; this
     *  build does not downsample them, so a profile cannot claim to. */
    qreal rasterDpi = 300;
    bool marks = false;    // page marks on
    bool flatten = false;  // a page that uses transparency goes in as an image
    bool separations = false;
    /** Colours go in as DeviceCMYK, by `inkOf()`'s rule. What this does **not**
     *  reach is pixels that came from the document — a placed picture, a
     *  bitmap or plasma fill, a photo brush's tone — which Qt's writer puts in
     *  the file as RGB whatever the colour model is. `usesPixels()` is that
     *  question and the publisher warns rather than claiming otherwise
     *  (FORMATS §22.7). */
    bool cmyk = false;
    /** What this profile does and does not promise, shown under the drop-down
     *  and carried into Result::warnings. A PDF/X profile says plainly that it
     *  is PDF/X-shaped and not certified — see FORMATS §22.7. */
    QString note;
};

/** Screen-ready, Professional, PDF/X-1a, PDF/X-1, PDF/X-3, in that order. */
const QVector<Profile> &profiles();
const Profile *profileByName(const QString &name);

struct Result
{
    bool ok = false;
    QString error;
    int sheets = 0;
    int pages = 0;             // document pages that went in
    QVector<int> flattened;    // page indices that had to be rasterised
    QStringList warnings;
    QStringList files;
};

/** File ▸ Publish PDF… (g. 161). Vector throughout, except a page the profile
 *  had to flatten and a separation plate, both of which go in at
 *  Options::rasterDpi and are reported in Result. */
Result publishPdf(const QString &path, const Doc::Document &d, const Options &o,
                  const Profile &profile, const QVector<int> &selection = {});

/** Whether @a page uses anything a PDF/X profile is not allowed to carry —
 *  object opacity, a paint alpha, a transparency gradient, a blend mode, a
 *  bitmap transparency mask or an effect stack.
 *  Exposed because it is the one question behind Profile::flatten, and a test
 *  that can ask it directly is worth more than one that infers it from bytes. */
bool usesTransparency(const Doc::Document &d, const Doc::Page &page);

/** Whether @a page puts **pixels** in the file: a placed picture, a bitmap,
 *  pattern or plasma fill, or a photo brush's stroke. Those go in as RGB
 *  images whatever Profile::cmyk says, because they are drawn through
 *  `QPainter` and Qt's writer converts colours and not images — so a CMYK
 *  profile warns about the page rather than claiming the whole file is CMYK
 *  (FORMATS §22.7). The list is the pixel sources this build knows it has;
 *  it is a warning and not a promise about the bytes. */
bool usesPixels(const Doc::Document &d, const Doc::Page &page);

// ----------------------------------------------------------------- paper ---

/** File ▸ Print… (g. 159). @a printer is already configured by the dialog;
 *  this walks the sheets onto it. Honours Options::copies and collate. */
Result printTo(QPrinter *printer, const Doc::Document &d, const Options &o,
               const QVector<int> &selection = {});

} // namespace Print
