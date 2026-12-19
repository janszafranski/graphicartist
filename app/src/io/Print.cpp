#include "Print.h"

#include "Version.h"
#include "doc/Brushes.h"
#include "geom/Geom.h"
#include "render/Scene.h"

#include <QFileInfo>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QtMath>

#include <algorithm>
#include <functional>

namespace Print {
namespace {

using namespace Doc;

constexpr qreal kPxPerMm = 96.0 / 25.4;

/** @a page with everything but @a keep hidden — Range::CurrentSelection, which
 *  prints the selected objects on their own page rather than a second kind of
 *  page. Ids are matched at any depth, so selecting one member of a group
 *  prints that member. */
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

bool paintHasAlpha(const Paint &p)
{
    if (p.kind == Paint::None)
        return false;
    if (p.alpha < 1.0)
        return true;
    // A bitmap fill's pixels can carry an alpha channel of their own — the
    // Perforated texture *is* one — and answering that without decoding the
    // asset is not possible here, so it is assumed. A false positive costs a
    // flattened page; a false negative loses the holes.
    if (p.isBitmap())
        return true;
    if (!p.isGradient() && !p.isPlasma())
        return p.colour.alpha() < 255;
    for (const Stop &s : p.stops) {
        if (s.alpha < 1.0 || s.colour.alpha() < 255)
            return true;
    }
    return false;
}

/** Whether @a n is drawn as pixels rather than as geometry: §G's pictures,
 *  §7.14's three pixel fills, and §7.16's photo brushes. Qt's PDF writer
 *  converts *colours* to the colour model it was given and leaves images in
 *  the colour space they arrive in, so this is the list of things a CMYK
 *  profile cannot reach (FORMATS §22.7). */
bool nodeUsesPixels(const Node &n, const Document *d)
{
    if (n.type == NodeType::Picture)
        return true;
    // A pattern fill is in here with the two pixel fills because the renderer
    // draws all three through a `QBrush` texture — the tile is vector artwork,
    // and what lands in the file is the tile rasterised. §13.16's four are here
    // for exactly that reason and no other: Qt has no gradient that can express
    // them, so `Paint::brush()` renders them and hands back a texture too.
    if (n.fill.isBitmap() || n.fill.isPlasma() || n.fill.isPattern() || n.fill.isSampled())
        return true;
    if (Brushes::isPhotoStroke(n, d))
        return true;
    for (const Node &c : n.children) {
        if (nodeUsesPixels(c, d))
            return true;
    }
    return false;
}

bool nodeUsesTransparency(const Node &n)
{
    if (n.opacity < 1.0 || !n.effects.isEmpty())
        return true;
    // §10.3's Blend Mode counts, and has to. Neither PDF/X nor Qt's 1.4 writer
    // carries one, so a blended page that was *not* flattened would publish
    // source-over — the one page in the file that does not look like the
    // drawing. Flattening renders it through the scene walk, which composites
    // it properly (FORMATS §13.16), and `publishPdf` already reports every
    // page it flattened, so this stays visible rather than silent.
    if (n.blendMode != Doc::BlendMode::Normal)
        return true;
    // And §7.15's bitmap transparency, for the same reason: Qt's PDF writer has
    // no soft mask, so an unflattened masked object would publish at full
    // opacity. Flattening renders it through the scene walk, which applies the
    // mask properly (FORMATS §13.18).
    if (n.masked())
        return true;
    if (paintHasAlpha(n.fill) || paintHasAlpha(n.stroke.paint))
        return true;
    if (n.pic.feather > 0 || !n.pic.mask.isEmpty())
        return true;
    for (const Node &c : n.children) {
        if (nodeUsesTransparency(c))
            return true;
    }
    return false;
}

/** The page's own box, which is what a placement is sized from. */
QSizeF pageSize(const Document &d, int index)
{
    if (index < 0 || index >= d.pages.size())
        return QSizeF(793.701, 1122.520);
    return QSizeF(d.pages.at(index).width, d.pages.at(index).height);
}

/** One page centred in @a slot, scaled per @a o and turned if that fits
 *  better. `fitOnly` is set for the slots of an imposition, where the page has
 *  to fit the slot it was given and the Scale field does not apply. */
Placement place(const Document &d, int page, const QRectF &slot, const Options &o, bool fitOnly,
                const QRectF &source = QRectF())
{
    Placement pl;
    pl.page = page;
    pl.source = source;
    // What is being placed is the source region when there is one, so every
    // line below — the auto-rotate question, the fit, the scale — is asked
    // about the thing that will actually be on the sheet.
    const QSizeF ps = source.isNull() ? pageSize(d, page) : source.size();
    if (ps.isEmpty() || slot.isEmpty())
        return pl;

    // Auto-rotate asks one question: is the page's orientation the slot's? A
    // square page answers yes and is never turned.
    const bool pageWide = ps.width() > ps.height();
    const bool slotWide = slot.width() > slot.height();
    const bool turn = o.autoRotate && pageWide != slotWide
            && !qFuzzyCompare(ps.width(), ps.height()) && !qFuzzyCompare(slot.width(), slot.height());
    pl.rotation = turn ? 90 : 0;

    // The footprint is the page's box after the turn, so the fit is computed
    // against what will actually sit on the sheet.
    const qreal fw = turn ? ps.height() : ps.width();
    const qreal fh = turn ? ps.width() : ps.height();
    const qreal fit = qMin(slot.width() / fw, slot.height() / fh);

    // An imposition slot is *filled* — a booklet with half-size pages in it is
    // not a booklet — so the Scale field applies only when there is one page
    // on the sheet.
    qreal k = fit;
    if (!fitOnly) {
        switch (o.scaling) {
        case Scaling::Percent:
            k = o.scale / 100.0;
            break;
        case Scaling::ShrinkToFit:
            k = qMin(1.0, fit);
            break;
        case Scaling::ScaleToFit:
            k = fit;
            break;
        }
    }
    if (k <= 0)
        k = 1.0;

    const QSizeF box(ps.width() * k, ps.height() * k);
    pl.rect = QRectF(slot.center().x() - box.width() / 2, slot.center().y() - box.height() / 2,
                     box.width(), box.height());
    return pl;
}

/** g. 158's booklet order. @a n is the padded page count, a multiple of four;
 *  the answer is 1-based positions into the padded sequence, two per sheet
 *  front and two per sheet back, outermost sheet first. */
QVector<QPair<int, int>> bookletOrder(int n)
{
    QVector<QPair<int, int>> out;
    for (int i = 0; i < n / 4; ++i) {
        out << qMakePair(n - 2 * i, 1 + 2 * i);     // front: last, first
        out << qMakePair(2 + 2 * i, n - 1 - 2 * i); // back: second, second-last
    }
    return out;
}

QVector<Sheet> expandPlates(const QVector<Sheet> &in, const Options &o)
{
    QVector<Plate> plates = o.plates;
    if (plates.isEmpty())
        plates = {Plate::Composite};
    if (plates.size() == 1 && plates.first() == Plate::Composite)
        return in;

    QVector<Sheet> out;
    // A sheet's plates stay together rather than printing all the cyan first:
    // on a desktop printer the proof is read sheet by sheet, and a press
    // operator reorders plates anyway.
    for (const Sheet &s : in) {
        for (Plate pl : plates) {
            Sheet copy = s;
            copy.plate = pl;
            out << copy;
        }
    }
    return out;
}

void labelSheets(QVector<Sheet> *sheets)
{
    const int total = sheets->size();
    for (int i = 0; i < total; ++i) {
        Sheet &s = (*sheets)[i];
        QString label = QStringLiteral("Sheet %1 of %2").arg(i + 1).arg(total);
        if (s.tileRow || s.tileColumn)
            label += QStringLiteral(" · tile %1,%2").arg(s.tileColumn + 1).arg(s.tileRow + 1);
        if (s.plate != Plate::Composite)
            label += QStringLiteral(" · %1").arg(plateName(s.plate));
        s.label = label;
    }
}

/** The greyscale coverage of one ink, from a composite RGB sheet. One ink is
 *  `inkOf()` and nothing else, so the plate a proof is made from and the CMYK
 *  a PDF is published in are the same conversion — FORMATS §22.6. */
QImage plateOf(const QImage &composite, Plate plate)
{
    QImage src = composite.convertToFormat(QImage::Format_RGB32);
    QImage out(src.size(), QImage::Format_Grayscale8);
    for (int y = 0; y < src.height(); ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        uchar *dst = out.scanLine(y);
        for (int x = 0; x < src.width(); ++x) {
            const qreal ink = inkOf(QColor(in[x])).of(plate);
            // Ink is shown as it is laid down: full coverage is black on white.
            dst[x] = uchar(qRound(255.0 * (1.0 - qBound(0.0, ink, 1.0))));
        }
    }
    return out;
}

/** Crop marks, registration targets, a tint bar and the info line — g. 157's
 *  "page marks when generating professional output". All of it is drawn in the
 *  margin, outside the trim, so nothing lands on the artwork. */
void paintMarks(QPainter *p, const Sheet &s, const Options &o, const QTransform &base,
                const QString &title)
{
    const qreal arm = 5 * kPxPerMm;  // mark length
    const qreal gap = 2 * kPxPerMm;  // clear of the trim
    QPen pen(Qt::black);
    pen.setWidthF(0.25 * kPxPerMm);
    pen.setCosmetic(false);

    p->save();
    p->setWorldTransform(base, true);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);

    for (const Placement &pl : s.places) {
        if (pl.page < 0 || pl.rect.isEmpty())
            continue;
        const QRectF r = pl.rect;
        const QVector<QPointF> corners{r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
        for (int i = 0; i < corners.size(); ++i) {
            const QPointF c = corners.at(i);
            const qreal sx = (i == 0 || i == 2) ? -1 : 1;
            const qreal sy = (i < 2) ? -1 : 1;
            p->drawLine(QPointF(c.x() + sx * gap, c.y()), QPointF(c.x() + sx * (gap + arm), c.y()));
            p->drawLine(QPointF(c.x(), c.y() + sy * gap), QPointF(c.x(), c.y() + sy * (gap + arm)));
        }
    }

    // Registration targets: a ringed cross at the middle of each sheet edge,
    // in the margin. A plate that is out of register shows it here.
    const QRectF area = printable(o);
    const qreal rr = 2 * kPxPerMm;
    const QVector<QPointF> regs{QPointF(area.center().x(), area.top() - 2 * rr),
                                QPointF(area.center().x(), area.bottom() + 2 * rr),
                                QPointF(area.left() - 2 * rr, area.center().y()),
                                QPointF(area.right() + 2 * rr, area.center().y())};
    for (const QPointF &c : regs) {
        p->drawEllipse(c, rr, rr);
        p->drawLine(QPointF(c.x() - rr * 1.6, c.y()), QPointF(c.x() + rr * 1.6, c.y()));
        p->drawLine(QPointF(c.x(), c.y() - rr * 1.6), QPointF(c.x(), c.y() + rr * 1.6));
    }

    // Tint bar: 0, 25, 50, 75, 100% of the sheet's ink.
    const qreal bw = 6 * kPxPerMm;
    const qreal bh = 3 * kPxPerMm;
    qreal x = area.left();
    for (int i = 0; i <= 4; ++i) {
        const int v = 255 - qRound(255.0 * i / 4.0);
        p->setBrush(QColor(v, v, v));
        p->drawRect(QRectF(x, area.bottom() + 2 * rr, bw, bh));
        x += bw;
    }
    p->setBrush(Qt::NoBrush);

    QFont f = p->font();
    f.setPointSizeF(6);
    p->setFont(f);
    const QString info = QStringLiteral("%1 — %2").arg(title, s.label);
    p->drawText(QRectF(area.left(), o.margins.top - 5 * kPxPerMm, area.width(), 4 * kPxPerMm),
                Qt::AlignLeft | Qt::AlignVCenter, info);
    p->restore();
}

} // namespace

QString plateName(Plate p)
{
    switch (p) {
    case Plate::Cyan:
        return QStringLiteral("Cyan");
    case Plate::Magenta:
        return QStringLiteral("Magenta");
    case Plate::Yellow:
        return QStringLiteral("Yellow");
    case Plate::Black:
        return QStringLiteral("Black");
    case Plate::Composite:
        break;
    }
    return QStringLiteral("Composite");
}

qreal Ink::of(Plate p) const
{
    switch (p) {
    case Plate::Cyan:
        return c;
    case Plate::Magenta:
        return m;
    case Plate::Yellow:
        return y;
    case Plate::Black:
    case Plate::Composite:
        break;
    }
    return k;
}

Ink inkOf(const QColor &colour)
{
    const QColor rgb = colour.toRgb();
    const qreal r = rgb.redF();
    const qreal g = rgb.greenF();
    const qreal b = rgb.blueF();
    Ink ink;
    // Maximum black generation: the black takes everything all three channels
    // have in common, which for a grey is the whole of it — a 50% grey is
    // 0/0/0/50 and not 50/50/50/0, and that is the one decision in the rule
    // somebody would notice on a press (FORMATS §22.6).
    ink.k = 1.0 - qMax(r, qMax(g, b));
    if (ink.k >= 1.0 - 1e-9) {
        ink.k = 1.0; // black, with no chromatic ink under it
        return ink;
    }
    ink.c = (1.0 - r - ink.k) / (1.0 - ink.k);
    ink.m = (1.0 - g - ink.k) / (1.0 - ink.k);
    ink.y = (1.0 - b - ink.k) / (1.0 - ink.k);
    return ink;
}

QColor colourOf(const Ink &ink)
{
    const qreal left = 1.0 - qBound(0.0, ink.k, 1.0);
    return QColor::fromRgbF(float((1.0 - qBound(0.0, ink.c, 1.0)) * left),
                            float((1.0 - qBound(0.0, ink.m, 1.0)) * left),
                            float((1.0 - qBound(0.0, ink.y, 1.0)) * left));
}

QRectF printable(const Options &o)
{
    const QRectF r(o.margins.left, o.margins.top,
                   o.sheet.width() - o.margins.left - o.margins.right,
                   o.sheet.height() - o.margins.top - o.margins.bottom);
    if (r.width() <= 0 || r.height() <= 0)
        return QRectF(QPointF(0, 0), o.sheet); // margins that leave nothing are ignored
    return r;
}

QVector<int> parsePageList(const QString &spec, int pageCount, QStringList *warnings)
{
    QVector<int> out;
    const auto add = [&](int oneBased) {
        if (oneBased < 1 || oneBased > pageCount) {
            if (warnings)
                *warnings << QStringLiteral("there is no page %1").arg(oneBased);
            return;
        }
        if (!out.contains(oneBased - 1))
            out << oneBased - 1;
    };

    const QStringList parts = spec.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        const QString part = raw.trimmed();
        if (part.isEmpty())
            continue;
        const int dash = part.indexOf(QLatin1Char('-'), 1);
        if (dash > 0) {
            bool okA = false, okB = false;
            const int a = part.left(dash).trimmed().toInt(&okA);
            const int b = part.mid(dash + 1).trimmed().toInt(&okB);
            if (!okA || !okB) {
                if (warnings)
                    *warnings << QStringLiteral("\"%1\" is not a page range").arg(part);
                continue;
            }
            // "5-2" is a range written backwards, not an empty one.
            const int lo = qMin(a, b), hi = qMax(a, b);
            if (a <= b) {
                for (int i = lo; i <= hi; ++i)
                    add(i);
            } else {
                for (int i = hi; i >= lo; --i)
                    add(i);
            }
            continue;
        }
        bool ok = false;
        const int one = part.toInt(&ok);
        if (!ok) {
            if (warnings)
                *warnings << QStringLiteral("\"%1\" is not a page number").arg(part);
            continue;
        }
        add(one);
    }
    return out;
}

QVector<int> pagesForRange(const Document &d, const Options &o, const QVector<int> &selection,
                           QStringList *warnings)
{
    QVector<int> chosen;
    switch (o.range) {
    case Range::EntireDrawing:
        for (int i = 0; i < d.pages.size(); ++i)
            chosen << i;
        break;
    case Range::CurrentPage: {
        const int at = d.pages.isEmpty() ? -1 : qBound(0, d.activePage, d.pages.size() - 1);
        if (at >= 0)
            chosen << at;
        break;
    }
    case Range::Pages:
        chosen = parsePageList(o.pages, d.pages.size(), warnings);
        break;
    case Range::Overlay: {
        // One page: an overlay is aimed at a place on the drawing, and the
        // same rectangle on page four is not the thing anybody aimed at.
        const int at = d.pages.isEmpty() ? -1 : qBound(0, d.activePage, d.pages.size() - 1);
        if (at >= 0)
            chosen << at;
        if (d.printOverlay.rect.isNull() && warnings)
            *warnings << QStringLiteral("the Print Overlay has not been placed, so the whole "
                                        "page is printed");
        break;
    }
    case Range::CurrentSelection: {
        // The pages the selected objects are actually on — which for one
        // selection is one page, and for a multi-page selection is all of them.
        for (int i = 0; i < d.pages.size(); ++i) {
            bool hit = false;
            for (const Layer &l : d.pages.at(i).layers) {
                for (const Node &n : l.children) {
                    if (selection.contains(n.id)) {
                        hit = true;
                        break;
                    }
                }
                if (hit)
                    break;
            }
            if (hit)
                chosen << i;
        }
        if (chosen.isEmpty() && warnings)
            *warnings << QStringLiteral("nothing is selected, so there is nothing to print");
        break;
    }
    }

    // g. 160: Include narrows the range by sheet parity, counted in the
    // document's own page numbers rather than in the range's positions — "even
    // sheets of 3-8" means 4, 6 and 8.
    QVector<int> filtered;
    for (int i : chosen) {
        const bool odd = (i % 2) == 0; // page 1 is odd
        if (o.include == Include::Odd && !odd)
            continue;
        if (o.include == Include::Even && odd)
            continue;
        filtered << i;
    }
    if (o.reverse)
        std::reverse(filtered.begin(), filtered.end());
    return filtered;
}

QVector<Sheet> sheets(const Document &d, const Options &o, const QVector<int> &pages)
{
    QVector<Sheet> out;
    const QRectF area = printable(o);
    if (pages.isEmpty() || area.isEmpty())
        return out;

    switch (o.imposition) {
    case Imposition::None: {
        const QRectF crop = o.range == Range::Overlay ? d.printOverlay.rect : QRectF();
        for (int page : pages) {
            const Placement pl = place(d, page, area, o, false, crop);
            if (!o.tile || pl.rect.isEmpty()
                || (pl.rect.width() <= area.width() + 0.5
                    && pl.rect.height() <= area.height() + 0.5)) {
                Sheet s;
                s.places << pl;
                out << s;
                continue;
            }
            // Tiling: step by the printable area less the overlap, so the
            // overlap appears on both of the sheets that meet at a seam.
            const qreal stepX = qMax(1.0, area.width() - o.tileOverlap);
            const qreal stepY = qMax(1.0, area.height() - o.tileOverlap);
            const int cols = qMax(1, int(qCeil((pl.rect.width() - area.width()) / stepX)) + 1);
            const int rows = qMax(1, int(qCeil((pl.rect.height() - area.height()) / stepY)) + 1);
            for (int r = 0; r < rows; ++r) {
                for (int c = 0; c < cols; ++c) {
                    Placement t = pl;
                    // The page is nailed to the top-left of the printable area
                    // and slid left and up by whole tiles.
                    t.rect.moveTo(area.left() - c * stepX, area.top() - r * stepY);
                    Sheet s;
                    s.places << t;
                    s.tileRow = r;
                    s.tileColumn = c;
                    out << s;
                }
            }
        }
        break;
    }
    case Imposition::NUp: {
        const int rows = qMax(1, o.rows);
        const int cols = qMax(1, o.columns);
        const qreal sw = area.width() / cols;
        const qreal sh = area.height() / rows;
        for (int i = 0; i < pages.size(); i += rows * cols) {
            Sheet s;
            for (int j = 0; j < rows * cols && i + j < pages.size(); ++j) {
                const QRectF slot(area.left() + (j % cols) * sw, area.top() + (j / cols) * sh, sw,
                                  sh);
                s.places << place(d, pages.at(i + j), slot, o, true);
            }
            out << s;
        }
        break;
    }
    case Imposition::Booklet: {
        // A booklet is folded, so its page count is a multiple of four. The
        // pad is blank placements rather than repeats of the last page.
        QVector<int> padded = pages;
        while (padded.size() % 4)
            padded << -1;
        const qreal half = area.width() / 2;
        const QRectF left(area.left(), area.top(), half, area.height());
        const QRectF right(area.left() + half, area.top(), half, area.height());
        for (const auto &pair : bookletOrder(padded.size())) {
            Sheet s;
            const int a = padded.at(pair.first - 1);
            const int b = padded.at(pair.second - 1);
            if (a >= 0)
                s.places << place(d, a, left, o, true);
            if (b >= 0)
                s.places << place(d, b, right, o, true);
            out << s;
        }
        break;
    }
    case Imposition::Fold: {
        // Our quarter fold (FORMATS §22.4): four panels on one side of one
        // sheet. Page 1 is the front, bottom right; the inside pair sits above
        // it upside down, so one fold up and one fold left brings 1, 2, 3, 4
        // out in order.
        const qreal hw = area.width() / 2;
        const qreal hh = area.height() / 2;
        const QRectF tl(area.left(), area.top(), hw, hh);
        const QRectF tr(area.left() + hw, area.top(), hw, hh);
        const QRectF bl(area.left(), area.top() + hh, hw, hh);
        const QRectF br(area.left() + hw, area.top() + hh, hw, hh);
        for (int i = 0; i < pages.size(); i += 4) {
            Sheet s;
            const auto at = [&](int k) { return i + k < pages.size() ? pages.at(i + k) : -1; };
            const QVector<QPair<int, QRectF>> panels{
                    {at(0), br}, {at(1), tr}, {at(2), tl}, {at(3), bl}};
            for (int k = 0; k < panels.size(); ++k) {
                if (panels.at(k).first < 0)
                    continue;
                Placement pl = place(d, panels.at(k).first, panels.at(k).second, o, true);
                if (k == 1 || k == 2)
                    pl.rotation = pl.rotation + 180; // the inside pair is upside down
                s.places << pl;
            }
            out << s;
        }
        break;
    }
    }

    out = expandPlates(out, o);
    labelSheets(&out);
    return out;
}

QVector<Sheet> sheetsForRange(const Document &d, const Options &o, const QVector<int> &selection,
                              QStringList *warnings)
{
    return sheets(d, o, pagesForRange(d, o, selection, warnings));
}

namespace {

/** Whether any visible node on @a page — or on the master under it, which is
 *  printed with it — answers @a question. */
bool anyNodeOn(const Document &d, const Page &page,
               const std::function<bool(const Node &)> &question)
{
    const auto scan = [&](const Page &p) {
        for (const Layer &l : p.layers) {
            if (!l.visible)
                continue;
            for (const Node &n : l.children) {
                if (n.visible && question(n))
                    return true;
            }
        }
        return false;
    };
    if (scan(page))
        return true;
    if (const Page *m = d.masterById(page.master))
        return scan(*m);
    return false;
}

} // namespace

bool usesTransparency(const Document &d, const Page &page)
{
    return anyNodeOn(d, page, [](const Node &n) { return nodeUsesTransparency(n); });
}

bool usesPixels(const Document &d, const Page &page)
{
    return anyNodeOn(d, page, [&d](const Node &n) { return nodeUsesPixels(n, &d); });
}

void paintSheet(QPainter *p, const Document &d, const Sheet &s, const Options &o,
                const QTransform &base, const QVector<int> &onlySelected)
{
    // A plate is the composite sheet seen through one ink, so it is rendered
    // once as a composite and separated — there is no second scene walk and
    // therefore no way for a plate to disagree with the proof (FORMATS §22.6).
    if (s.plate != Plate::Composite) {
        Sheet composite = s;
        composite.plate = Plate::Composite;
        Options noMarks = o;
        noMarks.pageMarks = false; // the marks are drawn on the plate, in ink
        const QImage img = renderSheet(d, composite, noMarks, o.rasterDpi, onlySelected);
        if (!img.isNull()) {
            QImage ink = plateOf(img, s.plate);
            // A plate is grey, and Qt writes a grey image into a CMYK file as
            // RGB — so in a CMYK profile the plate is converted here, which
            // puts it in the file as the black-only ink it already is.
            if (o.cmyk)
                ink = ink.convertToFormat(QImage::Format_CMYK8888);
            p->save();
            p->setWorldTransform(base, true);
            p->setRenderHint(QPainter::SmoothPixmapTransform, true);
            p->drawImage(QRectF(QPointF(0, 0), o.sheet), ink);
            p->restore();
        }
        if (o.pageMarks)
            paintMarks(p, s, o, base, d.title);
        return;
    }

    for (const Placement &pl : s.places) {
        if (pl.page < 0 || pl.page >= d.pages.size() || pl.rect.isEmpty())
            continue;
        const Page &src = d.pages.at(pl.page);
        const Page page = onlySelected.isEmpty() ? src : onlyThese(src, onlySelected);
        // What goes on the sheet is the placement's source region, or the
        // whole page when it has none — §4 item 18's Print Overlay is the only
        // thing that sets one.
        const QRectF from = pl.source.isNull() ? QRectF(0, 0, src.width, src.height) : pl.source;
        const qreal sx = pl.rect.width() / qMax(1e-6, from.width());
        const qreal sy = pl.rect.height() / qMax(1e-6, from.height());

        // page space -> the source's own corner -> sheet space -> the turn
        // about the slot -> the device.
        const QTransform intoSheet =
                Geom::mul(Geom::translate(pl.rect.x(), pl.rect.y()),
                          Geom::mul(Geom::scale(sx, sy), Geom::translate(-from.x(), -from.y())));
        const QTransform turned = qFuzzyIsNull(pl.rotation)
                ? intoSheet
                : Geom::mul(Geom::about(Geom::rotate(pl.rotation), pl.rect.center()), intoSheet);
        const QTransform dev = Geom::mul(base, turned);

        p->save();
        // Clip to the page's own box: artwork hanging off the page is not
        // printed, and on an imposition it must not spill into the next panel.
        p->setWorldTransform(dev, true);
        p->setClipRect(from, Qt::IntersectClip);
        p->setWorldTransform(QTransform(), false);

        if (o.flattenTransparency && usesTransparency(d, page)) {
            // A PDF/X profile may not carry transparency, so the page goes in
            // as one image at rasterDpi. Flattening is visible, not silent:
            // publishPdf() reports every page this happened to.
            const qreal k = o.rasterDpi / 96.0;
            const int w = qMax(1, qRound(from.width() * k));
            const int h = qMax(1, qRound(from.height() * k));
            QImage img(w, h, QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter ip(&img);
            ip.setRenderHint(QPainter::Antialiasing, true);
            ip.setRenderHint(QPainter::SmoothPixmapTransform, true);
            // The region, not the page: the image is the size of `from`, so
            // the page is drawn into it shifted by the region's own corner.
            Scene::paintPage(&ip, d, page,
                             Geom::mul(Geom::scale(k, k),
                                       Geom::translate(-from.x(), -from.y())));
            ip.end();
            // A CMYK profile's flattened page goes in as CMYK pixels: Qt's
            // writer converts the colours it is given and leaves an image in
            // the space it arrives in, so the conversion has to happen here or
            // the one page the profile rasterised is the one page in the file
            // that is still RGB (FORMATS §22.7). The rule is `inkOf()`'s and
            // the round trip is exact, so the page looks the same.
            if (o.cmyk)
                img = img.convertToFormat(QImage::Format_CMYK8888);
            p->setWorldTransform(dev, true);
            p->setRenderHint(QPainter::SmoothPixmapTransform, true);
            p->drawImage(from, img);
        } else {
            Scene::paintPage(p, d, page, dev);
        }
        p->restore();
    }

    if (o.pageMarks)
        paintMarks(p, s, o, base, d.title);
}

QImage renderSheet(const Document &d, const Sheet &s, const Options &o, qreal dpi,
                   const QVector<int> &onlySelected)
{
    const qreal k = dpi / 96.0;
    const int w = qMax(1, qRound(o.sheet.width() * k));
    const int h = qMax(1, qRound(o.sheet.height() * k));
    QImage img(w, h, QImage::Format_RGB32);
    if (img.isNull())
        return img;
    img.fill(Qt::white);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    paintSheet(&p, d, s, o, Geom::scale(k, k), onlySelected);
    p.end();
    return img;
}

const QVector<Profile> &profiles()
{
    static const QVector<Profile> list = {
            {QStringLiteral("Screen-ready"), QStringLiteral("1.6"), 150, false, false, false,
             false, QStringLiteral("RGB, no marks, transparency left live — for email and the "
                                   "web.")},
            {QStringLiteral("Professional"), QStringLiteral("1.6"), 300, true, false, false, false,
             QStringLiteral("Crop and registration marks on, transparency left live — for a "
                            "commercial printer that takes a composite PDF.")},
            {QStringLiteral("PDF/X-1a"), QStringLiteral("1.4"), 300, true, true, false, true,
             QStringLiteral("Colours go in as CMYK — maximum black generation, no ICC profile — "
                            "pages that use transparency are flattened to 300dpi, marks on. "
                            "PDF/X-shaped, not certified: no output intent is embedded, so "
                            "nothing in the file names the printing condition the ink is for, "
                            "and pixels that came from the drawing — a placed picture, a "
                            "bitmap fill — stay RGB.")},
            {QStringLiteral("PDF/X-1"), QStringLiteral("1.4"), 300, true, true, false, true,
             QStringLiteral("As PDF/X-1a. Same caveat: PDF/X-shaped, not certified.")},
            {QStringLiteral("PDF/X-3"), QStringLiteral("1.4"), 300, true, true, false, true,
             QStringLiteral("As PDF/X-1a, which is what this build can honestly offer for all "
                            "three X profiles — CMYK, flattened, marked, and PDF/X-shaped, not "
                            "certified.")}};
    return list;
}

const Profile *profileByName(const QString &name)
{
    for (const Profile &p : profiles()) {
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return &p;
    }
    return nullptr;
}

Result publishPdf(const QString &path, const Document &d, const Options &options,
                  const Profile &profile, const QVector<int> &selection)
{
    Result r;
    Options o = options;
    // A profile is a set of options and nothing else, so what it does is
    // readable here in four lines (FORMATS §22.7).
    o.pageMarks = o.pageMarks || profile.marks;
    o.flattenTransparency = profile.flatten;
    o.cmyk = profile.cmyk;
    o.rasterDpi = profile.rasterDpi;
    if (profile.separations && o.plates.size() <= 1)
        o.plates = {Plate::Cyan, Plate::Magenta, Plate::Yellow, Plate::Black};

    const QVector<int> pages = pagesForRange(d, o, selection, &r.warnings);
    const QVector<Sheet> list = sheets(d, o, pages);
    if (list.isEmpty()) {
        r.error = QStringLiteral("there are no pages in that range");
        return r;
    }

    QPdfWriter w(path);
    w.setTitle(d.title);
    w.setCreator(QStringLiteral("%1 %2").arg(QString::fromUtf8(App::kName),
                                             QLatin1String(App::kVersion)));
    w.setPdfVersion(profile.compatibility == QStringLiteral("1.4") ? QPdfWriter::PdfVersion_1_4
                                                                   : QPdfWriter::PdfVersion_1_6);
    // DeviceCMYK for every colour in the file — fills, lines, the shadings a
    // gradient becomes, the text and the marks. Qt converts each colour with
    // the same four-number rule `inkOf()` states, which is why the suite
    // checks the operands in the published file against ours rather than
    // taking it on trust (FORMATS §22.6).
    //
    // What this does not make CMYK is an **output intent**: Qt writes one only
    // in its PDF/X-4 mode, which also writes a PDF 1.6 header and identifies
    // the file as PDF/X-4, and these three profiles are 1.4-based X-1, X-1a
    // and X-3. So the colour space is in and the intent is not, and §22.7 says
    // what is left rather than the dialog claiming the standard.
    if (profile.cmyk)
        w.setColorModel(QPdfWriter::ColorModel::CMYK);
    w.setResolution(int(qRound(qMax(72.0, profile.rasterDpi))));
    const QPageSize size(QSizeF(o.sheet.width() / kPxPerMm, o.sheet.height() / kPxPerMm),
                         QPageSize::Millimeter, QString(), QPageSize::ExactMatch);
    w.setPageSize(size);
    w.setPageMargins(QMarginsF(0, 0, 0, 0));

    QPainter p;
    if (!p.begin(&w)) {
        r.error = QStringLiteral("could not write %1").arg(QFileInfo(path).fileName());
        return r;
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal k = w.resolution() / 96.0;

    for (int i = 0; i < list.size(); ++i) {
        if (i && !w.newPage())
            break;
        paintSheet(&p, d, list.at(i), o, Geom::scale(k, k),
                   o.range == Range::CurrentSelection ? selection : QVector<int>{});
    }
    p.end();

    if (o.flattenTransparency) {
        for (int page : pages) {
            if (page >= 0 && page < d.pages.size() && usesTransparency(d, d.pages.at(page)))
                r.flattened << page;
        }
    }
    if (!r.flattened.isEmpty()) {
        QStringList names;
        for (int i : r.flattened)
            names << d.pages.at(i).name;
        r.warnings << QStringLiteral("%1 flattened to %2dpi, because %3 may not carry "
                                     "transparency")
                              .arg(names.join(QStringLiteral(", ")))
                              .arg(int(profile.rasterDpi))
                              .arg(profile.name);
    }
    // A page the profile did *not* rasterise but that draws pixels has those
    // pixels in the file in the space Qt put them in, which is RGB. Named
    // rather than left to a prepress check, the same rule flattening follows:
    // a flattened page is already CMYK (paintSheet converts it), so it is not
    // in this list.
    if (o.cmyk) {
        QStringList names;
        for (int page : pages) {
            if (page < 0 || page >= d.pages.size() || r.flattened.contains(page))
                continue;
            if (usesPixels(d, d.pages.at(page)))
                names << d.pages.at(page).name;
        }
        if (!names.isEmpty())
            r.warnings << QStringLiteral("pixels on %1 — a picture, a bitmap or plasma fill, a "
                                         "photo brush — went in as RGB, which %2 does not "
                                         "allow; the colours around them are CMYK")
                                  .arg(names.join(QStringLiteral(", ")), profile.name);
    }
    if (!profile.note.isEmpty() && profile.name.startsWith(QStringLiteral("PDF/X")))
        r.warnings << profile.note;

    r.ok = true;
    r.sheets = list.size();
    r.pages = pages.size();
    r.files << path;
    return r;
}

Result printTo(QPrinter *printer, const Document &d, const Options &o,
               const QVector<int> &selection)
{
    Result r;
    if (!printer) {
        r.error = QStringLiteral("no printer");
        return r;
    }
    const QVector<int> pages = pagesForRange(d, o, selection, &r.warnings);
    const QVector<Sheet> list = sheets(d, o, pages);
    if (list.isEmpty()) {
        r.error = QStringLiteral("there are no pages in that range");
        return r;
    }

    // The sheet the job was laid out for is the sheet it is printed on: the
    // printer's own page size is set from Options, not read back from it, so
    // the preview and the paper agree.
    printer->setPageSize(QPageSize(QSizeF(o.sheet.width() / kPxPerMm, o.sheet.height() / kPxPerMm),
                                   QPageSize::Millimeter));
    printer->setPageMargins(QMarginsF(0, 0, 0, 0));
    printer->setFullPage(true);

    QPainter p;
    if (!p.begin(printer)) {
        r.error = QStringLiteral("could not start the printer");
        return r;
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal k = printer->resolution() / 96.0;

    // Qt prints `copyCount` copies of the whole job itself when the driver can;
    // uncollated copies are page-by-page, which only we can do.
    const int copies = qMax(1, o.copies);
    const int outer = o.collate ? copies : 1;
    const int inner = o.collate ? 1 : copies;
    bool first = true;
    for (int c = 0; c < outer; ++c) {
        for (const Sheet &s : list) {
            for (int i = 0; i < inner; ++i) {
                if (!first && !printer->newPage())
                    break;
                first = false;
                paintSheet(&p, d, s, o, Geom::scale(k, k),
                           o.range == Range::CurrentSelection ? selection : QVector<int>{});
                ++r.sheets;
            }
        }
    }
    p.end();
    r.ok = true;
    r.pages = pages.size();
    return r;
}

} // namespace Print
