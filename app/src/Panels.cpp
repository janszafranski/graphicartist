#include "Panels.h"

#include "AnimWidgets.h"
#include "BottomDock.h"
#include "CanvasView.h"
#include "ColourWidgets.h"
#include "Controls.h"
#include "DocWidgets.h"
#include "HowTo.h"
#include "UiState.h"
#include "Prefs.h"
#include "StudioDock.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "doc/Editor.h"
#include "doc/Brushes.h"
#include "doc/Doubles.h"
#include "doc/Patterns.h"
#include "doc/Textures.h"
#include "doc/Gallery.h"
#include "doc/Pressure.h"
#include "doc/Stencils.h"
#include "doc/Styles.h"
#include "doc/Anim.h"
#include "render/Arrows.h"

#include <QImage>
#include <QUrl>
#include <QTimer>
#include <QResizeEvent>
#include <QBoxLayout>
#include <QScrollBar>
#include <QDialog>
#include <QDateTime>
#include <QCheckBox>
#include <QTextBrowser>
#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTreeWidget>

using Doc::Arrow;
using Doc::Paint;
using Doc::Stroke;
using Doc::StrokeAlign;

namespace {

/** A line-width field is in points; the document is in pixels of 1/96 inch. */
qreal ptToPx(qreal pt)
{
    return Geom::fromUnit(pt, Geom::Unit::Pt);
}

qreal pxToPt(qreal px)
{
    return Geom::toUnit(px, Geom::Unit::Pt);
}

/** A readable name for an arrowhead, for the two drop-downs. */
QString arrowTitle(Arrow a)
{
    const QString raw = Doc::arrowName(a);
    return raw.left(1).toUpper() + raw.mid(1);
}

QPixmap arrowPreview(Arrow a)
{
    QPixmap pm(44, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = Tokens::colour(QStringLiteral("text"));
    p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(2, 7), QPointF(32, 7));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.translate(32, 7);
    p.drawPath(Arrows::path(a, 1.6));
    return pm;
}

/** A row preview for the Pressure Profile drop-downs: the profile's own ink,
 *  drawn through the same `Pressure::preview` the panel will use, so a row
 *  shows the shape it names rather than its name alone. */
QPixmap profilePreview(const QString &name, const Doc::Document *d = nullptr)
{
    QPixmap pm(56, 12);
    pm.fill(Qt::transparent);
    const Pressure::Def *p = Pressure::resolve(name, d);
    if (!p)
        return pm; // `None`: an empty row, because there is no ink to show
    QPainter g(&pm);
    g.setRenderHint(QPainter::Antialiasing);
    g.setPen(Qt::NoPen);
    g.setBrush(Tokens::colour(QStringLiteral("text")));
    g.drawPath(Pressure::preview(*p, pm.width(), pm.height()));
    return pm;
}

QPixmap dashPreview(const QVector<qreal> &pattern)
{
    QPixmap pm(56, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    QPen pen(Tokens::colour(QStringLiteral("text")), 2, Qt::SolidLine, Qt::FlatCap);
    if (!pattern.isEmpty())
        pen.setDashPattern(pattern);
    p.setPen(pen);
    p.drawLine(1, 6, 55, 6);
    return pm;
}

/** The same cell for a double-line option: the two strokes the gap puts either
 *  side of the line a dash preview draws, at the same 2px the dash cells use so
 *  that the two lists read as the same drop-down. */
QPixmap doublePreview(qreal gap)
{
    QPixmap pm(56, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Tokens::colour(QStringLiteral("text")), 2, Qt::SolidLine, Qt::FlatCap));
    // `gap` is in multiples of the width, and the width here is the cell's 2px.
    const qreal off = (gap * 2 + 2) / 2;
    p.drawLine(QLineF(1, 6 - off, 55, 6 - off));
    p.drawLine(QLineF(1, 6 + off, 55, 6 + off));
    return pm;
}

/** §10.3's one `Style variations` drop-down, refilled for whichever style is
 *  up: the eight dash patterns, or the four double-line options. The spec has
 *  it "shown only for the relevant style" and there is only one of it, so
 *  switching the list is what switching the style has to do.
 *
 *  Silent, because this runs from a style pick as well as from a sync and a
 *  refill that re-applied its own first row would undo the pick that caused
 *  it. */
void fillVariations(QComboBox *box, bool doubles, int at)
{
    const QSignalBlocker quiet(box);
    box->clear();
    if (doubles) {
        for (const Doubles::Preset &preset : Doubles::presets())
            box->addItem(doublePreview(preset.gap), preset.name);
    } else {
        for (const Doc::Dashes::Preset &preset : Doc::Dashes::presets())
            box->addItem(dashPreview(preset.pattern), preset.name);
    }
    box->setCurrentIndex(qBound(0, at, box->count() - 1));
}

/** A complete `#RRGGBB`, and nothing shorter.
 *
 *  The Hex field carries an input mask, so halfway through typing it holds
 *  "#22    " — and Qt reads "#225" as a *valid* three-digit colour, so a field
 *  that accepted whatever parsed would apply #222255 on the third keystroke and
 *  leave an undo entry behind for it. */
bool completeHex(const QString &text, QColor *out)
{
    const QString t = text.trimmed();
    if (t.size() != 7 || !t.startsWith(QLatin1Char('#')))
        return false;
    const QColor c(t);
    if (!c.isValid())
        return false;
    *out = c;
    return true;
}

/** Show a value in a field without disturbing what is being typed into it.
 *
 *  Panels follow the selection, and an edit made *from* a panel changes the
 *  selection, so sync() runs while the user is still in the field. Writing to
 *  it then moves the cursor and the next keystroke lands in the wrong place:
 *  typing "12" into the width field became "1", then "1.00", then "1.002".
 *
 *  The test that matters is numeric, not textual — "12" and "12.00" are the
 *  same width, and refusing to rewrite the field in that case needs no idea of
 *  where the keyboard focus is (which under an offscreen platform is not a
 *  thing that can be relied on anyway). */
void showText(QLineEdit *field, const QString &text)
{
    if (!field || field->hasFocus() || field->text() == text)
        return;
    bool haveOld = false;
    bool haveNew = false;
    const qreal oldValue = field->text().toDouble(&haveOld);
    const qreal newValue = text.toDouble(&haveNew);
    if (haveOld && haveNew && qAbs(oldValue - newValue) < 0.005)
        return;
    field->setText(text);
}

/** Hint one item on a panel's own menu, under the path that names the panel.
 *
 *  "Layers ▸ Panel menu ▸ Move Layer Up" rather than "Move Layer Up", for the
 *  reason the menu bar's paths exist: a panel-menu label is not unique in the
 *  application, and `byMenuPath` is how the ambiguous ones are keyed. The
 *  common case still falls through to the label's own row, so an item that is
 *  the same command as a menu-bar one gets the same sentence rather than a
 *  second one to keep in step.
 *
 *  @a button names the control the menu hangs off, because not every panel
 *  calls it "Panel menu" — the Colours panel's is "Palette menu", and its
 *  *Duplicate* is a palette where the menu bar's is a page. That pair is the
 *  reason the path comes first in the lookup. */
QAction *hintItem(QAction *a, const QString &panel,
                  const QString &button = QStringLiteral("Panel menu"))
{
    Controls::hintMenuAction(
            a, QStringLiteral("%1 ▸ %2 ▸ %3").arg(panel, button, a->text()));
    return a;
}

} // namespace

Panels::Panels(Editor *editor, CanvasView *canvas, StudioDock *dock, QObject *parent)
    : QObject(parent)
    , m_editor(editor)
    , m_canvas(canvas)
    , m_dock(dock)
{
    textChooser = [this](const QString &title, const QString &label, const QString &initial) {
        bool ok = false;
        const QString text = QInputDialog::getText(m_dock, title, label, QLineEdit::Normal,
                                                   initial, &ok);
        return ok ? text.trimmed() : QString();
    };
}

void Panels::setBottomDock(BottomDock *bottom)
{
    m_bottom = bottom;
}

PanelHost *Panels::hostFor(const QString &panel) const
{
    if (m_bottom && m_bottom->panelNames().contains(panel))
        return m_bottom;
    return m_dock;
}

QWidget *Panels::control(const QString &panel, const QString &label, const QString &member) const
{
    if (QWidget *w = hostFor(panel)->control(panel, label, member))
        return w;
    // A bottom-dock panel that the current mode does not show is still built,
    // so the fallback is what lets a test or a screenshot reach it.
    if (m_bottom && hostFor(panel) != m_bottom)
        return m_bottom->control(panel, label, member);
    return m_dock->control(panel, label, member);
}

void Panels::hint(const QString &text)
{
    if (onHint)
        onHint(text);
}

void Panels::claim(const QString &panel, const QString &label)
{
    QStringList &list = m_claimed[panel];
    if (!list.contains(label))
        list << label;
}

QStringList Panels::inertLabels(const QString &panel) const
{
    const UiSpec::Panel *spec = UiSpec::panel(panel);
    if (!spec)
        return {};
    const QStringList claimed = m_claimed.value(panel);
    QStringList out;
    for (const UiSpec::Control &c : spec->controls) {
        if (!claimed.contains(c.label))
            out << c.label;
    }
    return out;
}

void Panels::applyBitmapPaint(const Paint &p)
{
    // The one gallery cell that is not simply a paint to hand over. Its pixels
    // have to enter the asset store in the *same* undo entry as the paint, so
    // this goes through the Editor's own pair of setters rather than through
    // applyPaint (FORMATS §13.13) — but it follows applyPaint's rule about
    // where a pick lands, because a cell in this grid means the same thing
    // whichever category is up. A cell from the Document category already has
    // its asset and brings no pixels, which is the point of a key.
    const QImage pixels = Textures::pixels(p.bmp.name);
    const bool toFill = m_fillActive || m_linked;
    const bool toLine = !m_fillActive || m_linked;
    if (toFill) {
        m_editor->setFillBitmap(p.bmp, pixels);
        // The canvas's own default style follows a pick, so the next shape
        // drawn wears what was just chosen — but only once the asset is really
        // in the document. A default pointing at an asset nothing holds would
        // draw the fallback grey, which is worse than leaving the default be.
        if (const Doc::Node *n = m_editor->firstSelected(); n && n->fill.isBitmap())
            m_canvas->setFillPaint(n->fill);
    }
    if (toLine) {
        m_editor->setStrokeBitmap(p.bmp, pixels);
        if (const Doc::Node *n = m_editor->firstSelected(); n && n->stroke.paint.isBitmap()) {
            Stroke s = m_canvas->strokeStyle();
            s.paint = n->stroke.paint;
            m_canvas->setStrokeStyle(s);
        }
    }
    sync();
    if (m_editor->selection().isEmpty()) {
        hint(tr("Bitmap fill — select an object first; the pixels enter the drawing with "
                "the fill"));
        return;
    }
    hint(tr("Bitmap fill — \"%1\"; Scale and Rotation are on the Fill row").arg(p.bmp.name));
}

void Panels::applyTransparencyMask(const Doc::Bitmap &mask)
{
    // A built-in entry carries a generator's name and no asset until it is
    // applied; one from the Document category already has its key and brings no
    // pixels. The same split a bitmap *fill* has, because it is the same
    // library and the same store (FORMATS §13.13, §13.18).
    const QImage pixels = Textures::pixels(mask.name);
    m_editor->setTransparencyBitmap(mask, pixels);
    sync();
    // The pixels are in the drawing now, so the Document part of the list has
    // grown by one — the same refresh the Swatch panel does after a pick.
    rebuildTransparencyGallery();
    if (m_editor->selection().isEmpty()) {
        hint(tr("Bitmap transparency — select an object first; the mask's pixels enter the "
                "drawing with it"));
        return;
    }
    hint(tr("Bitmap transparency — \"%1\" multiplies the object's own alpha: where the mask is "
            "light the object shows, where it is dark the page does")
                 .arg(mask.name));
}

void Panels::rebuildTransparencyGallery()
{
    auto *grid = qobject_cast<PaintGrid *>(
            control(QStringLiteral("Transparency"), QStringLiteral("Gallery")));
    if (!grid)
        return;
    if (m_transparencyCategory != QLatin1String("Bitmap")) {
        grid->setPaints(Palettes::transparencyRamps());
        return;
    }

    // §7.15 #7's gallery. The drawing's own images first and then the texture
    // library, flat: the spec draws a category drop-down above this grid and
    // §10.3's panel table has no control for one, so one list in a sensible
    // order is what the panel can honestly offer — the Swatch panel is where
    // the same library is browsed by category.
    const Doc::Document &d = m_editor->doc();
    QVector<Doc::Bitmap> all = Textures::inDocument(d);
    all += Textures::builtIn();

    QVector<Paint> cells;
    QVector<QImage> previews;
    for (const Doc::Bitmap &b : all) {
        cells.push_back(Paint::bitmap(b));
        // Shown as the mask rather than as the picture: a cell that previewed a
        // sepia photograph would be advertising a colour it does not apply.
        // Greyscale is what the renderer reads out of it, so greyscale is what
        // the cell should look like.
        const QImage px = Textures::pixelsFor(d, b);
        previews.push_back(px.isNull() ? QImage()
                                       : px.convertToFormat(QImage::Format_Grayscale8));
    }
    grid->setPaints(cells, previews);
}

QImage Panels::bitmapPreview(const Paint &p) const
{
    if (!p.isBitmap())
        return QImage();
    return Textures::pixelsFor(m_editor->doc(), p.bmp);
}

void Panels::applyPaint(const Paint &p)
{
    // One rule for where a colour lands: the front swatch of the pair, or both
    // when the link is on. The canvas's own default style follows, so the next
    // shape drawn uses what was just chosen even with nothing selected.
    const bool toFill = m_fillActive || m_linked;
    const bool toLine = !m_fillActive || m_linked;
    if (toFill) {
        m_editor->setFill(p);
        m_canvas->setFillPaint(p);
    }
    if (toLine) {
        m_editor->setStrokePaint(p);
        Stroke s = m_canvas->strokeStyle();
        s.paint = p;
        m_canvas->setStrokeStyle(s);
    }
    if (!p.isGradient())
        noteRecent(p.colour);
    sync();
}

void Panels::noteRecent(const QColor &c)
{
    m_picked = c;
    m_recent.removeIf([&c](const QColor &seen) { return seen.rgb() == c.rgb(); });
    m_recent.prepend(c);
    while (m_recent.size() > 12)
        m_recent.removeLast();
}

void Panels::rebuildSwatchGrid()
{
    auto *grid = qobject_cast<PaintGrid *>(
            control(QStringLiteral("Swatch"), QStringLiteral("Swatch grid")));
    if (!grid)
        return;

    if (m_swatchCategory == QLatin1String("Gradient")) {
        const Paint active = m_fillActive ? m_canvas->fillPaint() : m_canvas->strokeStyle().paint;
        const QColor base = active.kind == Paint::None ? QColor(0x3f, 0x8e, 0xf0)
                                                       : active.effective();
        QVector<Paint> cells = Palettes::automaticGradients(base);
        // Then the four of g. 102's list that are not automatic gradients —
        // Square's iso-contour and the three patch kinds — so every fill type
        // §7.14 #1 offers is reachable from the panel and not only from the row.
        cells += Palettes::gradientShapes(base);
        // Then the same four between each palette colour and white, so the
        // category is a palette rather than four cells — over the palette on
        // show, one of yours as readily as a built-in.
        for (const Paint &solid : currentPalette().paints) {
            cells.push_back(Paint::gradient(Paint::Linear, solid.colour, solid.colour.lighter(185)));
            cells.push_back(Paint::gradient(Paint::Elliptical, solid.colour, solid.colour.lighter(185)));
        }
        grid->setPaints(cells);
        return;
    }
    if (m_swatchCategory == QLatin1String("Vector")) {
        // §7.14's vector patterns. The Palette drop-down above the grid carries
        // the pattern category while this one is up — one second axis, used for
        // whichever library the Category radio has chosen, rather than a second
        // drop-down that is empty five sixths of the time.
        QVector<Paint> cells;
        for (const Doc::Pattern &p :
             Patterns::forCategory(m_editor->doc(), m_patternCategory)) {
            cells.push_back(Patterns::swatch(p, 18));
        }
        grid->setPaints(cells);
        if (cells.isEmpty()) {
            hint(m_patternCategory == QLatin1String("My Patterns")
                         ? tr("Swatch — My Patterns is empty; Add makes a pattern from the "
                              "selected shapes")
                         : tr("Swatch — no %1 patterns in this drawing yet")
                                   .arg(m_patternCategory));
        }
        return;
    }
    if (m_swatchCategory == QLatin1String("Bitmap")) {
        // §7.14's bitmap textures. The cells carry a *preview image* as well as
        // a paint, because a bitmap fill's pixels live in the document and a
        // built-in has not entered one yet (FORMATS §13.13) — picking the cell
        // is what puts them there.
        QVector<Paint> cells;
        QVector<QImage> previews;
        for (const Doc::Bitmap &b :
             Textures::forCategory(m_editor->doc(), m_bitmapCategory)) {
            cells.push_back(Textures::paintFor(b));
            previews.push_back(Textures::pixelsFor(m_editor->doc(), b));
        }
        grid->setPaints(cells, previews);
        if (cells.isEmpty()) {
            hint(tr("Swatch — no bitmap fills or pictures in this drawing yet; the four "
                    "texture categories are beside Document"));
        }
        return;
    }
    if (m_swatchCategory == QLatin1String("Plasma")) {
        // A plasma carries its whole field in the paint, so unlike the bitmaps
        // above these cells render themselves with nothing else in hand — the
        // same way a pattern's do.
        QVector<Paint> cells;
        for (const Paint &p :
             Textures::plasmasForCategory(m_editor->doc(), m_plasmaCategory)) {
            cells.push_back(Textures::plasmaSwatch(p, 18));
        }
        grid->setPaints(cells);
        if (cells.isEmpty())
            hint(tr("Swatch — no plasma fills in this drawing yet"));
        return;
    }
    if (m_swatchCategory != QLatin1String("Solid")) {
        grid->setPaints({});
        hint(tr("Swatch — \"%1\" is not a fill category this build has")
                     .arg(m_swatchCategory));
        return;
    }
    // One path for a palette of yours and a built-in alike, because
    // currentPalette() has already resolved which (FORMATS §40.1). The previews
    // are there because a palette can hold a §7.14 bitmap fill, whose pixels
    // live in the document and which a cell therefore cannot draw on its own
    // (FORMATS §13.13); `bitmapPreview` is null for every other paint.
    const Doc::Palette shown = currentPalette();
    QVector<QImage> previews;
    previews.reserve(shown.paints.size());
    for (const Paint &p : shown.paints)
        previews.push_back(bitmapPreview(p));
    grid->setPaints(shown.paints, previews);
}

const Doc::Palette *Panels::myPalette(const QString &name) const
{
    for (const Doc::Palette &p : m_editor->doc().palettes) {
        if (p.name == name)
            return &p;
    }
    return nullptr;
}

QString Panels::uniquePaletteName(const QString &wanted, const QString &except) const
{
    QStringList taken = Palettes::names();
    for (const Doc::Palette &p : m_editor->doc().palettes) {
        if (p.name != except)
            taken << p.name;
    }
    const QString base = wanted.isEmpty() ? tr("My Palette") : wanted;
    QString out = base;
    for (int n = 2; taken.contains(out); ++n)
        out = QStringLiteral("%1 %2").arg(base).arg(n);
    return out;
}

Doc::Palette Panels::currentPalette() const
{
    if (const Doc::Palette *mine = myPalette(m_palette))
        return *mine;
    // A built-in, computed now: the Document Palette from the drawing itself,
    // the rest generated. Handed back as a Palette rather than a paint list so
    // that Duplicate and Export… can treat the two kinds alike — duplicating
    // Standard RGB gives you an editable copy of it, which is the cheapest way
    // the guide's "create your own palettes" is ever used.
    Doc::Palette out;
    out.name = m_palette;
    out.paints = Palettes::paints(m_palette, Palettes::documentColours(m_editor->doc()));
    return out;
}

void Panels::fillSwatchPalettes()
{
    auto *box = qobject_cast<QComboBox *>(
            control(QStringLiteral("Swatch"), QStringLiteral("Palette")));
    if (!box)
        return;
    // One drop-down, four meanings — whichever the Category radio is on. The
    // three texture categories each bring their own library's categories;
    // Solid and Gradient share the colour palettes.
    QStringList items;
    QString current;
    if (m_swatchCategory == QLatin1String("Vector")) {
        items = Patterns::panelCategories();
        current = m_patternCategory;
    } else if (m_swatchCategory == QLatin1String("Bitmap")) {
        items = Textures::categories();
        current = m_bitmapCategory;
    } else if (m_swatchCategory == QLatin1String("Plasma")) {
        items = Textures::plasmaCategories();
        current = m_plasmaCategory;
    } else {
        // The built-ins this application computes or generates, then the
        // document's own, under their categories (FORMATS §40.3). `categories`
        // is parallel to `items` and empty for an entry that needs no heading
        // above it, which is how the two lists stay in step through the
        // separators below.
        items = Palettes::names();
        QStringList categories(items.size());
        QString heading;
        m_paletteKeys.clear();
        for (const Doc::Palette &p : m_editor->doc().palettes) {
            items << p.name;
            categories << (p.category == heading ? QString() : p.category);
            heading = p.category;
            m_paletteKeys << p.name + QLatin1Char('/') + p.category;
        }
        current = m_palette;

        const QSignalBlocker quiet(box);
        box->clear();
        for (int i = 0; i < items.size(); ++i) {
            if (!categories.at(i).isEmpty()) {
                box->insertSeparator(box->count());
                // The heading is a disabled row rather than a bare line,
                // because "palette categories" is the guide's own term for
                // them and a line names nothing.
                box->addItem(categories.at(i));
                auto *model = qobject_cast<QStandardItemModel *>(box->model());
                if (QStandardItem *row = model ? model->item(box->count() - 1) : nullptr)
                    row->setEnabled(false);
            }
            box->addItem(items.at(i));
        }
        box->setCurrentText(current);
        return;
    }
    // Blocked, because clear() emits currentTextChanged and would otherwise
    // write the first item back over the selection being restored.
    const QSignalBlocker quiet(box);
    box->clear();
    box->addItems(items);
    box->setCurrentText(current);
}

void Panels::showPalette(const QString &name)
{
    // The three things that have to agree about which palette is up: the field,
    // the drop-down and the grid. One function, because the five Palette menu
    // commands each move all three and a command that moved two would leave the
    // panel showing a palette it is not editing.
    m_palette = name;
    fillSwatchPalettes();
    rebuildSwatchGrid();
}

void Panels::rebuildMyPalette()
{
    if (myPalette(m_palette))
        rebuildSwatchGrid();
}

void Panels::rebuildStyleGallery()
{
    const QString panel = QStringLiteral("Styles");
    if (!m_wired.contains(panel))
        return;
    // The library plus whatever the document carries, so My Styles is populated
    // by the file rather than by application settings (FORMATS §20).
    const QVector<Doc::Style> all = Styles::available(m_editor->doc().styles);
    const QStringList categories = Styles::categories(all);
    if (m_styleCategory.isEmpty() || !categories.contains(m_styleCategory))
        m_styleCategory = categories.value(0);

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    if (auto *box = qobject_cast<QComboBox *>(
                control(panel, QStringLiteral("Category")))) {
        QStringList shown;
        for (int i = 0; i < box->count(); ++i)
            shown << box->itemText(i);
        if (shown != categories) {
            box->clear();
            box->addItems(categories);
        }
        box->setCurrentText(m_styleCategory);
    }

    QStringList subs = Styles::subcategories(all, m_styleCategory);
    subs.prepend(QStringLiteral("All"));
    if (auto *box = qobject_cast<QComboBox *>(
                control(panel, QStringLiteral("Subcategory")))) {
        QStringList shown;
        for (int i = 0; i < box->count(); ++i)
            shown << box->itemText(i);
        if (shown != subs) {
            box->clear();
            box->addItems(subs);
        }
        box->setCurrentText(m_styleSubcategory.isEmpty() ? QStringLiteral("All")
                                                         : m_styleSubcategory);
    }
    m_syncing = wasSyncing;

    if (auto *grid = qobject_cast<StyleGrid *>(
                control(panel, QStringLiteral("Gallery")))) {
        grid->setStyles(Styles::inCategory(all, m_styleCategory, m_styleSubcategory));
    }
}

void Panels::rebuildStencilGallery()
{
    const QString panel = QStringLiteral("Stencils");
    if (!m_wired.contains(panel))
        return;
    // The library plus whatever the document carries, so My Stencils is
    // populated by the file rather than by application settings — the same
    // rule as My Styles (FORMATS §28.4).
    const QVector<Doc::StencilDef> all = Stencils::available(m_editor->doc().stencils);
    const QStringList categories = Stencils::categories(all);
    if (m_stencilCategory.isEmpty() || !categories.contains(m_stencilCategory))
        m_stencilCategory = categories.value(0);

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    if (auto *box = qobject_cast<QComboBox *>(control(panel, QStringLiteral("Category")))) {
        QStringList shown;
        for (int i = 0; i < box->count(); ++i)
            shown << box->itemText(i);
        if (shown != categories) {
            box->clear();
            box->addItems(categories);
        }
        box->setCurrentText(m_stencilCategory);
    }
    m_syncing = wasSyncing;

    if (auto *grid = qobject_cast<StencilGrid *>(control(panel, QStringLiteral("Grid"))))
        grid->setStencils(Stencils::inCategory(all, m_stencilCategory));
}

void Panels::rebuildDesignGallery()
{
    const QString panel = QStringLiteral("Gallery");
    if (!m_wired.contains(panel))
        return;
    const QVector<Doc::DesignDef> all = Gallery::available(m_editor->doc());
    const QStringList folders = Gallery::folders();
    if (!folders.contains(m_designFolder))
        m_designFolder = folders.value(0);
    const QStringList categories = Gallery::categories(all, m_designFolder);
    if (!categories.contains(m_designCategory))
        m_designCategory = categories.value(0);

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    const auto fill = [this](const QString &panel, const char *label,
                             const QStringList &items, const QString &current) {
        auto *box = qobject_cast<QComboBox *>(control(panel, QString::fromUtf8(label)));
        if (!box)
            return;
        QStringList shown;
        for (int i = 0; i < box->count(); ++i)
            shown << box->itemText(i);
        if (shown != items) {
            box->clear();
            box->addItems(items);
        }
        box->setCurrentText(current);
        // My Designs starts empty, so its Category drop has nothing in it until
        // you put something there. Disabled rather than left looking broken.
        box->setEnabled(!items.isEmpty());
    };
    fill(panel, "Folder", folders, m_designFolder);
    fill(panel, "Category", categories, m_designCategory);
    m_syncing = wasSyncing;

    if (auto *grid = qobject_cast<DesignGrid *>(control(panel, QStringLiteral("Grid"))))
        grid->setDesigns(Gallery::shown(all, m_designFolder, m_designCategory, m_designSearch));

    // Add, Delete and Rename are "My Designs only" (UI-SPEC §10.3) — the
    // built-in library is not the document's to edit. Add is the exception: it
    // stores the *selection*, so it is live wherever you are browsing and takes
    // you to My Designs rather than refusing from the wrong folder.
    const bool mine = m_designFolder == Gallery::myFolder();
    for (const char *member : {"Delete", "Rename"}) {
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Add / Delete / Rename"),
                            QString::fromUtf8(member))))
            b->setEnabled(mine);
    }
}

void Panels::rebuildHowToTopics()
{
    const QString panel = QStringLiteral("How-To");
    auto *tree = qobject_cast<QTreeWidget *>(control(panel, QStringLiteral("Topics")));
    if (!tree)
        return;

    const auto add = [](QTreeWidgetItem *under, const HowTo::Topic &topic) {
        auto *item = new QTreeWidgetItem(under, {topic.title});
        item->setData(0, Qt::UserRole, topic.id);
    };

    // Clearing the tree moves the current item, and the signal that follows
    // would write an empty recipe into the Steps label on the way past. The
    // chosen recipe is decided at the bottom of this function, not by the
    // intermediate states of filling it.
    QSignalBlocker quiet(tree);
    tree->clear();
    if (m_howToSearch.isEmpty()) {
        for (const QString &group : HowTo::groups()) {
            auto *node = new QTreeWidgetItem(tree, {group});
            for (const HowTo::Topic &topic : HowTo::topicsIn(group))
                add(node, topic);
            node->setExpanded(true);
        }
    } else {
        // Searching flattens the tree. Somebody who typed "gif" wants the one
        // recipe, not the branch it happens to live under.
        auto *node = new QTreeWidgetItem(tree, {tr("Matches")});
        for (const HowTo::Topic &topic : HowTo::search(m_howToSearch))
            add(node, topic);
        node->setExpanded(true);
    }

    // Keep the recipe that was showing if the new list still has it; otherwise
    // the first one, so the panel is never showing nothing.
    QTreeWidgetItem *keep = nullptr;
    QTreeWidgetItem *first = nullptr;
    for (int g = 0; g < tree->topLevelItemCount(); ++g) {
        QTreeWidgetItem *group = tree->topLevelItem(g);
        for (int t = 0; t < group->childCount(); ++t) {
            QTreeWidgetItem *item = group->child(t);
            if (!first)
                first = item;
            if (item->data(0, Qt::UserRole).toString() == m_howToTopic)
                keep = item;
        }
    }
    quiet.unblock();
    tree->setCurrentItem(keep ? keep : first);
    // setCurrentItem on an unchanged item emits nothing, and after a clear()
    // there is nothing it could have matched — so the label is written from
    // here rather than left to the signal.
    showHowToTopic(tree->currentItem()
                           ? tree->currentItem()->data(0, Qt::UserRole).toString()
                           : QString());
}

void Panels::showHowToTopic(const QString &id)
{
    const QString panel = QStringLiteral("How-To");
    m_howToTopic = id;
    const HowTo::Topic topic = HowTo::topic(id);

    if (id != m_howToShown)
        m_howToStep = -1;
    m_howToShown = id;
    if (auto *steps = qobject_cast<QTextBrowser *>(control(panel, QStringLiteral("Steps")))) {
        if (topic.isNull()) {
            steps->setHtml(m_howToSearch.isEmpty()
                                   ? QString()
                                   : tr("<i>Nothing matches “%1”.</i>").arg(
                                             m_howToSearch.toHtmlEscaped()));
        } else {
            // Each picture under its step (JAN-1005), in the theme the panel
            // is wearing, as wide as the panel and never wider than it was
            // taken, and capped in height — a click shows it whole.
            const bool dark = Tokens::theme() == Tokens::Theme::Dark
                              || (Tokens::theme() == Tokens::Theme::Desktop
                                  && Tokens::desktopIsDark());
            // From the browser's own width, not its viewport's: a scroll bar
            // coming and going must not re-fit the pictures, or it could
            // decide its own presence. The slack is the list's indent.
            m_howToWidth = steps->width();
            const int room = qMax(80, steps->width() - Tokens::px(QStringLiteral("scrollbar")) - 4
                                              - 2 * int(steps->document()->documentMargin()) - 40);
            QString html = QStringLiteral("<b>%1</b><ol>").arg(topic.title.toHtmlEscaped());
            for (int i = 0; i < topic.steps.size(); ++i) {
                html += QStringLiteral("<li><a name=\"step-%1\"></a>%2")
                                .arg(i)
                                .arg(topic.steps.at(i).toHtmlEscaped());
                for (const HowTo::Shot &shot : topic.shots) {
                    if (shot.step != i)
                        continue;
                    const QString path = HowTo::shotPath(shot.key, dark);
                    const QSize full = QImage(path).size();
                    if (full.isEmpty())
                        continue;
                    QSize shown = full;
                    if (shown.width() > room)
                        shown = QSize(room, qRound(double(full.height()) * room / full.width()));
                    if (shown.height() > kShotMaxHeight)
                        shown = QSize(qRound(double(shown.width()) * kShotMaxHeight / shown.height()),
                                      kShotMaxHeight);
                    html += QStringLiteral("<br><a href=\"shot:%1\"><img src=\"qrc%2\" "
                                           "width=\"%3\" height=\"%4\"></a>")
                                    .arg(shot.key, path)
                                    .arg(shown.width())
                                    .arg(shown.height());
                }
                html += QStringLiteral("</li>");
            }
            // Keep the reader's place on a redraw of the same recipe — a
            // resize or a theme change is not a reason to jump to the top.
            const int keep = steps->verticalScrollBar()->value();
            steps->setHtml(html + QStringLiteral("</ol>"));
            // Follow lands on the step once; after that the scroll is the
            // reader's.
            if (m_howToJump && m_howToStep >= 0)
                steps->scrollToAnchor(QStringLiteral("step-%1").arg(m_howToStep));
            else if (id == m_howToRendered)
                steps->verticalScrollBar()->setValue(keep);
            m_howToJump = false;
            m_howToRendered = id;
        }
    }

    // Do It runs the menu item the recipe is about. A recipe with no item —
    // one about a *tool*, where there is nothing in §3 to trigger — greys out
    // and says why on hover, rather than being a button that does nothing.
    if (auto *b = qobject_cast<QAbstractButton *>(
                control(panel, QStringLiteral("Do It / Open User Guide"),
                        QStringLiteral("Do It")))) {
        const bool runnable = !topic.action.isEmpty();
        b->setEnabled(runnable);
        if (runnable)
            b->setToolTip(tr("Run %1, which is what these steps are about").arg(topic.action));
        else if (topic.isNull())
            b->setToolTip(tr("Pick a recipe in Topics above and this runs the command it is "
                             "about"));
        else
            b->setToolTip(tr("“%1” is about a tool rather than a menu command, so there is "
                             "nothing to run — follow the steps")
                                  .arg(topic.title));
    }
}

void Panels::setHowToFollows(bool on)
{
    m_howToFollow = on;
    UiState::setFlag(QLatin1String(kFollowKey), on);
    if (auto *box = m_dock ? m_dock->panelWidget(QStringLiteral("How-To")) : nullptr) {
        if (auto *follow = box->findChild<QCheckBox *>(QStringLiteral("howToFollow"))) {
            const QSignalBlocker quiet(follow);
            follow->setChecked(on);
        }
    }
}

void Panels::followHowTo(const HowTo::Place &place)
{
    if (!m_howToFollow || place.isNull() || HowTo::topic(place.topic).isNull())
        return;
    // A query typed in Search is somebody reading; a recipe it does not match
    // is not in the tree to be turned to.
    if (!m_howToSearch.isEmpty())
        return;
    // Nor while the steps are being scrolled by hand.
    if (QDateTime::currentMSecsSinceEpoch() - m_howToScrolledAt < 1500)
        return;
    if (place.topic == m_howToTopic && place.step == m_howToStep)
        return;
    auto *tree = qobject_cast<QTreeWidget *>(control(QStringLiteral("How-To"), QStringLiteral("Topics")));
    if (!tree)
        return;
    for (int g = 0; g < tree->topLevelItemCount(); ++g) {
        QTreeWidgetItem *group = tree->topLevelItem(g);
        for (int t = 0; t < group->childCount(); ++t) {
            QTreeWidgetItem *item = group->child(t);
            if (item->data(0, Qt::UserRole).toString() != place.topic)
                continue;
            {
                const QSignalBlocker quiet(tree);
                tree->setCurrentItem(item);
            }
            tree->scrollToItem(item);
            m_howToShown = place.topic;
            m_howToStep = place.step;
            m_howToJump = true;
            showHowToTopic(place.topic);
            return;
        }
    }
}

void Panels::refreshHowTo()
{
    if (!m_wired.contains(QStringLiteral("How-To")))
        return;
    showHowToTopic(m_howToTopic);
}

void Panels::enlargeHowToShot(const QString &key)
{
    const bool dark = Tokens::theme() == Tokens::Theme::Dark
                      || (Tokens::theme() == Tokens::Theme::Desktop && Tokens::desktopIsDark());
    const QPixmap pm(HowTo::shotPath(key, dark));
    if (pm.isNull())
        return;
    QWidget *anchor = m_dock ? m_dock->window() : nullptr;
    if (m_howToEnlarged)
        m_howToEnlarged->close();
    auto *view = new QDialog(anchor);
    view->setObjectName(QStringLiteral("howToEnlarged"));
    view->setAttribute(Qt::WA_DeleteOnClose);
    view->setWindowTitle(tr("How-To picture"));
    auto *v = new QVBoxLayout(view);
    auto *picture = new QLabel(view);
    picture->setObjectName(QStringLiteral("howToEnlargedPicture"));
    picture->setPixmap(pm);
    picture->setToolTip(tr("Click or press Esc to close"));
    v->addWidget(picture);
    picture->installEventFilter(this);
    m_howToEnlarged = view;
    view->show();
}

bool Panels::eventFilter(QObject *watched, QEvent *event)
{
    if (m_howToEnlarged && watched->parent() == m_howToEnlarged
        && event->type() == QEvent::MouseButtonRelease) {
        m_howToEnlarged->close();
        return true;
    }
    if (auto *steps = qobject_cast<QTextBrowser *>(watched->parent())) {
        if (event->type() == QEvent::Wheel)
            m_howToScrolledAt = QDateTime::currentMSecsSinceEpoch();
        else if (event->type() == QEvent::Resize && steps->width() != m_howToWidth)
            QTimer::singleShot(0, this, [this] { refreshHowTo(); });
    }
    return QObject::eventFilter(watched, event);
}

void Panels::fillProfileDrop(QComboBox *box) const
{
    if (!box)
        return;
    const QStringList want = Pressure::names(&m_editor->doc());
    QStringList shown;
    for (int i = 0; i < box->count(); ++i)
        shown << box->itemText(i);
    if (shown == want)
        return;
    const QSignalBlocker block(box);
    const QString was = box->currentText();
    box->clear();
    for (const QString &one : want)
        box->addItem(profilePreview(one, &m_editor->doc()), one);
    box->setCurrentIndex(qMax(0, int(want.indexOf(was))));
}

void Panels::showProfile(const QString &name)
{
    const QString panel = QStringLiteral("Pressure");
    if (!m_wired.contains(panel))
        return;
    const QStringList available = Pressure::names(&m_editor->doc());
    m_profileName = available.contains(name) ? name : QString();

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    if (auto *box = qobject_cast<QComboBox *>(control(panel, QStringLiteral("Profile")))) {
        fillProfileDrop(box);
        box->setCurrentIndex(qMax(0, int(available.indexOf(m_profileName))));
    }

    const Pressure::Def *p = Pressure::resolve(m_profileName, &m_editor->doc());
    if (auto *curve = qobject_cast<PressureCurve *>(control(panel, QStringLiteral("Chart")))) {
        // None has no curve of its own, and a flat one at full width is the
        // honest picture of "the stroke keeps its nominal width". It is not
        // editable — there is no profile to edit, and a drag would have to
        // invent a name mid-gesture — so dragging it says so in the hint
        // rather than silently doing nothing. Min / Max width are disabled
        // below for the same reason, which is the visible half of it.
        Doc::PressureDef shown;
        if (p) {
            shown = *p;
        } else {
            shown.name = tr("None");
            shown.samples = {1.0, 1.0};
        }
        curve->setProfile(shown);
    }
    for (const char *member : {"Min", "Max"}) {
        if (auto *box = qobject_cast<QSpinBox *>(
                    control(panel, QStringLiteral("Min / Max width"),
                            QString::fromUtf8(member)))) {
            const qreal v = !p ? (QLatin1String(member) == QLatin1String("Min") ? 0.0 : 1.0)
                               : (QLatin1String(member) == QLatin1String("Min") ? p->min
                                                                               : p->max);
            box->setValue(qRound(v * 100));
            box->setEnabled(p != nullptr);
        }
    }
    m_syncing = wasSyncing;
    syncPreferences();
}

void Panels::syncPreferences()
{
    const QString panel = QStringLiteral("Pressure");
    if (!m_wired.contains(panel))
        return;
    // Both toggles report a preference rather than the document, which is why
    // they are read here and not in sync(). Blocked, so reflecting a setting
    // does not write it back.
    if (auto *b = qobject_cast<QAbstractButton *>(
                control(panel, QStringLiteral("Tablet input")))) {
        const QSignalBlocker block(b);
        b->setChecked(Prefs::current().pressure != Prefs::Pressure::Ignore);
    }
    if (auto *b = qobject_cast<QAbstractButton *>(control(panel, QStringLiteral("Tilt")))) {
        const QSignalBlocker block(b);
        b->setChecked(Prefs::current().tilt);
    }
}

void Panels::commitProfile(const Doc::PressureDef &def)
{
    if (def.samples.size() < 2)
        return;
    Doc::PressureDef saved = def;
    // A built-in's own name, so the document's copy *overrides* the preset
    // (Pressure::resolve prefers the document's) and every stroke naming it
    // follows the drag. m_profileName and not def.name, because the chart was
    // handed the resolved curve and a resolved built-in's name is the preset's.
    saved.name = m_profileName;
    if (saved.name.isEmpty()) {
        hint(tr("Pressure — pick a profile before reshaping one"));
        return;
    }
    // One undo entry for the whole drag, the same way a slider's popup sweep
    // is one entry (Editor::EditRun).
    const Editor::EditRun one(m_editor, QStringLiteral("profile/") + saved.name);
    m_editor->addProfile(saved);
}

void Panels::rebuildBrushGallery()
{
    const QString panel = QStringLiteral("Brushes");
    if (!m_wired.contains(panel))
        return;
    const QStringList categories = Brushes::panelCategories();
    if (m_brushCategory.isEmpty() || !categories.contains(m_brushCategory))
        m_brushCategory = categories.value(1); // Natural Media, §7.16's default

    const bool wasSyncing = m_syncing;
    m_syncing = true;
    if (auto *box = qobject_cast<QComboBox *>(control(panel, QStringLiteral("Category")))) {
        QStringList shown;
        for (int i = 0; i < box->count(); ++i)
            shown << box->itemText(i);
        if (shown != categories) {
            box->clear();
            box->addItems(categories);
        }
        box->setCurrentText(m_brushCategory);
    }
    m_syncing = wasSyncing;

    QVector<Doc::BrushDef> shown = Brushes::forCategory(m_editor->doc(), m_brushCategory);
    if (!m_brushSearch.isEmpty()) {
        // The Search box filters the *library*, not the category: looking for
        // "chalk" and being told the Spray category has none of it would be a
        // search that made you pick the right drawer first.
        shown = Brushes::available(m_editor->doc());
        QVector<Doc::BrushDef> hits;
        for (const Doc::BrushDef &b : shown) {
            if (b.name.contains(m_brushSearch, Qt::CaseInsensitive))
                hits.push_back(b);
        }
        shown = hits;
    }
    if (auto *grid = qobject_cast<BrushGrid *>(control(panel, QStringLiteral("Gallery")))) {
        // The document goes in with them so a brush you made shows its own
        // pixels in its cell rather than the no-pixels fallback (§30.12).
        grid->setBrushes(shown, &m_editor->doc());
        grid->select(m_canvas->brushName());
    }
}

// ------------------------------------------------------------------ wiring ---

void Panels::wire(const QString &panel, QWidget *body)
{
    if (m_wired.contains(panel))
        return;
    m_wired << panel;

    // Every lookup below goes through Panels::control(), which asks both docks,
    // rather than through hostFor() — which asks only the dock the *current*
    // mode puts this panel in.
    //
    // A bottom-dock panel is built once and kept for the window's life, and it
    // can be built while a different mode is showing: Panels::control()'s own
    // fallback reaches an out-of-mode panel, and reaching it realises it. With
    // hostFor() here, wiring such a panel looked its controls up in the Studio
    // dock, found none of them, and connected and claimed nothing — while
    // m_wired had already recorded the panel as done. So the panel stayed
    // inert for the rest of the window's life: Frames took no durations,
    // Storyboard added no keyframes, Slides never changed the active slide,
    // and all five of the Actions panel's controls reported themselves
    // unimplemented. Which dock is showing is not a property of the wiring.
    Editor *ed = m_editor;

    // The same small vocabulary of lookups the context toolbar's wiring uses.
    const auto button = [this, &panel](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                control(panel, QString::fromUtf8(label),
                              member ? QString(QString::fromUtf8(member)) : QString()));
    };
    const auto combo = [this, &panel](const char *label, const char *member = nullptr) {
        return qobject_cast<QComboBox *>(
                control(panel, QString::fromUtf8(label),
                              member ? QString(QString::fromUtf8(member)) : QString()));
    };
    const auto field = [this, &panel](const char *label) {
        return qobject_cast<QLineEdit *>(control(panel, QString::fromUtf8(label)));
    };
    const auto spin = [this, &panel](const char *label) {
        return qobject_cast<QSpinBox *>(control(panel, QString::fromUtf8(label)));
    };
    const auto onClick = [this, &panel](QAbstractButton *b, const char *label,
                                        std::function<void()> run) {
        if (!b)
            return;
        claim(panel, QString::fromUtf8(label));
        connect(b, &QAbstractButton::clicked, this, [run] { run(); });
    };
    const auto onPick = [this, &button, &onClick](const char *label, const char *member,
                                                  std::function<void()> run) {
        onClick(button(label, member), label, std::move(run));
    };
    const auto onField = [this, &field, &panel](const char *label,
                                                std::function<void(qreal)> run) {
        auto *edit = field(label);
        if (!edit)
            return;
        claim(panel, QString::fromUtf8(label));
        // A `slide`'s popup retypes this field on every pixel of the drag, so
        // the sweep is one named run and one undo entry (Editor::EditRun).
        const QString key = panel + QLatin1Char('/') + QString::fromUtf8(label);
        connect(edit, &QLineEdit::textChanged, this, [this, run, key](const QString &text) {
            if (m_syncing)
                return;
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (!ok)
                return;
            const Editor::EditRun one(m_editor, key);
            run(v);
        });
    };

    // A preference written from a panel goes out through the window, which
    // saves it and re-applies whatever it changes about the running
    // application (Panels::onApplyPreferences). Falling back to Prefs directly
    // keeps a Panels built without a window — a test's — working rather than
    // silently dropping the setting.
    const auto applyPrefs = [this](const Prefs::Settings &s) {
        if (onApplyPreferences) {
            onApplyPreferences(s);
        } else {
            Prefs::setCurrent(s);
            Prefs::save(s, Prefs::path());
        }
        syncPreferences();
    };

    const auto wirePair = [this, &panel, ed] {
        auto *pair = qobject_cast<SwatchPair *>(
                control(panel, QStringLiteral("Line / Fill swatch pair")));
        if (!pair)
            return;
        claim(panel, QStringLiteral("Line / Fill swatch pair"));
        connect(pair, &SwatchPair::activeChanged, this, [this](bool fill) {
            m_fillActive = fill;
            hint(fill ? tr("Colour — editing the fill") : tr("Colour — editing the line"));
            rebuildSwatchGrid();
            sync();
        });
        connect(pair, &SwatchPair::swapRequested, this, [this, ed] {
            const Paint fill = m_canvas->fillPaint();
            Stroke stroke = m_canvas->strokeStyle();
            const Paint line = stroke.paint;
            m_canvas->setFillPaint(line);
            stroke.paint = fill;
            m_canvas->setStrokeStyle(stroke);
            // On the selection, the swap is per object: each one exchanges its
            // own two paints, which is not the same as applying the panel's.
            ed->mutateNodes(tr("Swap fill and line"), QString(), [](Doc::Node &n) {
                std::swap(n.fill, n.stroke.paint);
            });
            sync();
        });
        connect(pair, &SwatchPair::noneRequested, this, [this] {
            applyPaint(Paint::none());
        });
    };

    if (panel == QLatin1String("Colour")) {
        wirePair();

        auto *body2 = qobject_cast<ColourBody *>(
                control(panel, QStringLiteral("Model body")));
        if (body2) {
            claim(panel, QStringLiteral("Model body"));
            connect(body2, &ColourBody::colourPicked, this, [this](const QColor &c) {
                if (m_syncing)
                    return;
                applyPaint(Paint::solid(c));
            });
        }
        if (auto *model = combo("Colour Model")) {
            claim(panel, QStringLiteral("Colour Model"));
            model->clear();
            model->addItems(ColourBody::modelNames());
            model->setCurrentIndex(0);
            model->setFixedWidth(150);
            connect(model, &QComboBox::currentTextChanged, this, [body2](const QString &name) {
                ColourBody::Model m = ColourBody::Model::Wheel;
                if (body2 && ColourBody::modelFromName(name, &m))
                    body2->setModel(m);
            });
        }
        if (auto *hex = field("Hex")) {
            claim(panel, QStringLiteral("Hex"));
            hex->setInputMask(QStringLiteral("\\#HHHHHH"));
            connect(hex, &QLineEdit::textEdited, this, [this](const QString &text) {
                QColor c;
                if (completeHex(text, &c))
                    applyPaint(Paint::solid(c));
            });
        }
        onField("Opacity", [ed](qreal v) { ed->setOpacity(qBound(0.0, v / 100.0, 1.0)); });
        onClick(button("Colour Picker"), "Colour Picker", [this] {
            if (onSelectTool)
                onSelectTool(QStringLiteral("colour-picker"));
        });
        if (auto *recent = qobject_cast<PaintGrid *>(
                    control(panel, QStringLiteral("Recent")))) {
            claim(panel, QStringLiteral("Recent"));
            connect(recent, &PaintGrid::picked, this,
                    [this](const Paint &p) { applyPaint(p); });
        }
        // Picked Colour reports rather than chooses, so it has no signal to
        // connect — sync() keeps it showing the last colour picked.
        if (control(panel, QStringLiteral("Picked Colour")))
            claim(panel, QStringLiteral("Picked Colour"));
        if (auto *blend = combo("Blend Mode")) {
            claim(panel, QStringLiteral("Blend Mode"));
            blend->clear();
            blend->addItems(Doc::blendModeNames());
            blend->setCurrentIndex(0);
            blend->setFixedWidth(150);
            connect(blend, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
                if (m_syncing)
                    return;
                Doc::BlendMode mode = Doc::BlendMode::Normal;
                if (!Doc::blendModeFromName(name, &mode))
                    return;
                ed->setBlendMode(mode);
                // The four at the end of the list are the ones Qt has no
                // composition mode for, so they are the ones worth confirming
                // landed — and saying which four they are is more use than a
                // generic acknowledgement.
                hint(Doc::blendModeSeparable(mode)
                             ? tr("Blend Mode — %1, against whatever is underneath").arg(name)
                             : tr("Blend Mode — %1 takes the hue, saturation and lightness "
                                  "apart rather than the channels")
                                       .arg(name));
            });
        }
    }

    if (panel == QLatin1String("Swatch")) {
        wirePair();
        if (auto *palette = combo("Palette")) {
            claim(panel, QStringLiteral("Palette"));
            palette->setFixedWidth(150);
            fillSwatchPalettes();
            connect(palette, &QComboBox::currentTextChanged, this, [this](const QString &name) {
                if (name.isEmpty())
                    return;
                // One drop-down, two meanings — whichever the Category radio is
                // on. Kept in two fields so switching categories back and forth
                // returns to what each was showing.
                if (m_swatchCategory == QLatin1String("Vector"))
                    m_patternCategory = name;
                else if (m_swatchCategory == QLatin1String("Bitmap"))
                    m_bitmapCategory = name;
                else if (m_swatchCategory == QLatin1String("Plasma"))
                    m_plasmaCategory = name;
                else
                    m_palette = name;
                rebuildSwatchGrid();
            });
        }
        for (const QString &category :
             {QStringLiteral("Solid"), QStringLiteral("Gradient"), QStringLiteral("Bitmap"),
              QStringLiteral("Plasma"), QStringLiteral("Vector")}) {
            auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Category"), category));
            if (!b)
                continue;
            claim(panel, QStringLiteral("Category"));
            connect(b, &QAbstractButton::clicked, this, [this, category] {
                m_swatchCategory = category;
                fillSwatchPalettes();
                rebuildSwatchGrid();
            });
        }
        if (auto *grid = qobject_cast<PaintGrid *>(
                    control(panel, QStringLiteral("Swatch grid")))) {
            claim(panel, QStringLiteral("Swatch grid"));
            connect(grid, &PaintGrid::picked, this, [this](const Paint &p) {
                if (p.isBitmap()) {
                    applyBitmapPaint(p);
                    return;
                }
                if (p.isPlasma()) {
                    // The gallery cell's scale is the *cell's* (one repeat to
                    // 18px) and has no business on the page, so the preset goes
                    // on at document scale. Past that a plasma is an ordinary
                    // paint — it carries its whole field — so it goes through
                    // the one place that knows about the Line/Fill pair.
                    Paint field = p;
                    field.plas.scale = 1.0;
                    applyPaint(field);
                    hint(tr("Plasma fill — \"%1\"; Scale is on the Fill row")
                                 .arg(p.plas.name));
                    return;
                }
                applyPaint(p);
            });
        }
        onPick("Add / Delete / Rename", "Add", [this] {
            if (m_swatchCategory == QLatin1String("Vector")) {
                // g. 106's own words: a pattern of yours is made from drawn
                // shapes, so Add here means "tile the selection".
                const QString name = tr("My Pattern %1").arg(m_editor->doc().patterns.size() + 1);
                if (!m_editor->addPatternFromSelection(name)) {
                    hint(tr("Add Pattern — select one or more shapes to tile first"));
                    return;
                }
                m_patternCategory = QStringLiteral("My Patterns");
                fillSwatchPalettes();
                rebuildSwatchGrid();
                hint(tr("My Patterns — \"%1\" added from the selection").arg(name));
                return;
            }
            if (m_swatchCategory == QLatin1String("Bitmap")) {
                // Nothing to add *here*, and adding the fallback *colour* of a
                // bitmap fill to My Palette — which is what falling through
                // would do — is a grey swatch nobody asked for. An image of
                // your own becomes a fill one of two ways, and both put it in
                // the Document category this panel already shows: place it
                // (`Insert ▸ Picture…`), or aim the Export Overlay and press
                // Make Bitmap Fill, which is the one that makes a fill out of
                // the drawing itself (FORMATS §13.13, §34.3).
                hint(tr("Add Bitmap — place a picture on the page, or aim the Export Overlay "
                        "and use Make Bitmap Fill; both appear in the Document category"));
                return;
            }
            if (m_swatchCategory == QLatin1String("Plasma")) {
                hint(tr("Add Plasma — the twelve presets are the library; a plasma of your "
                        "own is one of them with the Fill row's Scale and the Colour "
                        "panel's stops moved"));
                return;
            }
            const Paint active = m_fillActive ? m_canvas->fillPaint()
                                              : m_canvas->strokeStyle().paint;
            if (active.kind == Paint::None)
                return;
            // Into the palette on show when that one is yours, and into "My
            // Palette" when it is a built-in — which is the same reach the
            // button has always had, except that the palette it reaches is now
            // in the document and therefore outlives the window (FORMATS §40.1).
            Doc::Palette target;
            if (const Doc::Palette *shown = myPalette(m_palette)) {
                target = *shown;
            } else if (const Doc::Palette *fallback = myPalette(tr("My Palette"))) {
                // The one you already have, and *not* a fresh empty one of the
                // same name: `addPalette` replaces by name, so that would have
                // emptied My Palette on the first Add made from a built-in.
                target = *fallback;
            } else {
                target.name = tr("My Palette");
            }
            // The paint, not `effective()`: Add adds the swatch the Fill pair is
            // holding, and flattening a gradient to its first colour would be a
            // different swatch from the one on the button.
            target.paints.push_back(active);
            m_editor->addPalette(target, tr("Add Swatch"));
            showPalette(target.name);
            hint(tr("%1 — %n swatch(es)", nullptr, target.paints.size()).arg(target.name));
        });
        onPick("Add / Delete / Rename", "Rename", [this] {
            if (m_swatchCategory != QLatin1String("Solid")
                && m_swatchCategory != QLatin1String("Gradient")) {
                hint(tr("Rename — the %1 categories are a library, not a list of yours")
                             .arg(m_swatchCategory));
                return;
            }
            const Doc::Palette *mine = myPalette(m_palette);
            if (!mine) {
                hint(tr("Rename — \"%1\" is one of ours; the Palette menu's Duplicate makes a "
                        "copy you can rename")
                             .arg(m_palette));
                return;
            }
            const QString from = mine->name;
            const QString to = textChooser
                    ? textChooser(tr("Rename Palette"), tr("Palette name"), from).trimmed()
                    : QString();
            if (to.isEmpty() || to == from)
                return;
            // Through the library rather than as a delete and an add, so a
            // rename is one undo entry and keeps the palette's place in the
            // drop-down.
            const QString unique = uniquePaletteName(to, from);
            QVector<Doc::Palette> all = m_editor->doc().palettes;
            for (Doc::Palette &p : all) {
                if (p.name == from)
                    p.name = unique;
            }
            m_editor->applyPaletteLibrary(all, tr("Rename Palette"));
            showPalette(unique);
            hint(tr("Palette — \"%1\" is now \"%2\"").arg(from, m_palette));
        });
        onPick("Add / Delete / Rename", "Delete", [this] {
            if (m_swatchCategory == QLatin1String("Vector")) {
                const QVector<Doc::Pattern> &mine = m_editor->doc().patterns;
                if (mine.isEmpty()) {
                    hint(tr("Delete Pattern — My Patterns is empty"));
                    return;
                }
                const QString name = mine.last().name;
                m_editor->deletePattern(name);
                rebuildSwatchGrid();
                hint(tr("My Patterns — \"%1\" deleted").arg(name));
                return;
            }
            if (m_swatchCategory == QLatin1String("Bitmap")
                || m_swatchCategory == QLatin1String("Plasma")) {
                // Nothing of yours to delete, and deleting a *built-in* is not
                // what this button means anywhere else in the application.
                hint(tr("Delete — the %1 categories are a library, not a list of yours")
                             .arg(m_swatchCategory));
                return;
            }
            const Doc::Palette *mine = myPalette(m_palette);
            if (!mine) {
                hint(tr("Delete — \"%1\" is one of ours, not a palette of yours")
                             .arg(m_palette));
                return;
            }
            if (mine->paints.isEmpty()) {
                // An empty palette of yours: the thing to delete is the palette,
                // and the Palette Manager is where that is done — said here
                // rather than done here, because a button labelled Delete under
                // a grid deletes a swatch.
                hint(tr("Delete — \"%1\" is empty; the Palette Manager deletes the palette "
                        "itself")
                             .arg(mine->name));
                return;
            }
            Doc::Palette shorter = *mine;
            shorter.paints.removeLast();
            m_editor->addPalette(shorter, tr("Delete Swatch"));
            rebuildMyPalette();
            hint(tr("%1 — %n swatch(es)", nullptr, shorter.paints.size()).arg(shorter.name));
        });
        if (auto *b = qobject_cast<QToolButton *>(
                    control(panel, QStringLiteral("Palette menu")))) {
            claim(panel, QStringLiteral("Palette menu"));
            auto *menu = new QMenu(b);
            Controls::showHintsOnHover(menu);
            connect(hintItem(menu->addAction(tr("New Palette")), panel,
                             QStringLiteral("Palette menu")),
                    &QAction::triggered, this, [this] {
                const QString asked = textChooser
                        ? textChooser(tr("New Palette"), tr("Palette name"),
                                      tr("My Palette %1")
                                              .arg(m_editor->doc().palettes.size() + 1))
                                  .trimmed()
                        : QString();
                if (asked.isEmpty())
                    return;
                Doc::Palette fresh;
                fresh.name = uniquePaletteName(asked);
                m_editor->addPalette(fresh);
                showPalette(fresh.name);
                hint(tr("New Palette — \"%1\" is empty; Add puts the Fill swatch in it, and it "
                        "travels with the drawing")
                             .arg(fresh.name));
            });
            connect(hintItem(menu->addAction(tr("Duplicate")), panel,
                             QStringLiteral("Palette menu")),
                    &QAction::triggered, this, [this] {
                // A built-in duplicates too, and that is the point: this is how
                // a palette of yours starts from Standard RGB rather than from
                // nothing (FORMATS §40.4).
                Doc::Palette copy = currentPalette();
                copy.name = uniquePaletteName(tr("%1 copy").arg(copy.name));
                copy.category = QStringLiteral("Mine");
                m_editor->addPalette(copy, tr("Duplicate Palette"));
                showPalette(copy.name);
                hint(tr("Duplicate — \"%1\", %n swatch(es), and this one is yours to edit",
                        nullptr, copy.paints.size())
                             .arg(copy.name));
            });
            QAction *in = menu->addAction(tr("Import…"));
            in->setToolTip(tr("Read the palettes out of another drawing"));
            connect(in, &QAction::triggered, this, [this] {
                if (onImportPalettes)
                    onImportPalettes();
            });
            QAction *out = menu->addAction(tr("Export…"));
            out->setToolTip(tr("Write the palette on show to a drawing of its own"));
            connect(out, &QAction::triggered, this, [this] {
                if (onExportPalette)
                    onExportPalette(currentPalette());
            });
            QAction *manager = menu->addAction(tr("Palette Manager…"));
            manager->setToolTip(tr("Rename, delete, duplicate, re-order, import and export "
                                   "your own palettes"));
            connect(manager, &QAction::triggered, this, [this] {
                if (onPaletteManager)
                    onPaletteManager();
            });
            b->setMenu(menu);
            b->setPopupMode(QToolButton::InstantPopup);
        }
        rebuildSwatchGrid();
    }

    if (panel == QLatin1String("Line")) {
        // Line Style. All seven do their own thing now: three pen styles, three
        // brush styles (FORMATS §30.7) and Double, which is neither and is its
        // own geometry (§30.11).
        //
        // Every one of them clears the other two mechanisms. A line style is a
        // choice between seven alternatives, so picking Solid after Brush
        // Stroke has to put the pen back and picking Dash after Double has to
        // take the second stroke away — otherwise a style would quietly outlive
        // the one that replaced it.
        //
        // Which list `Style variations` shows follows the style too, since the
        // spec has one drop-down "shown only for the relevant style".
        const auto showVariations = [this](bool doubles) {
            m_doubleVariations = doubles;
            if (auto *box = qobject_cast<QComboBox *>(
                        control(QStringLiteral("Line"), QStringLiteral("Style variations"))))
                fillVariations(box, doubles, doubles ? m_doublePreset : m_dashPreset);
        };
        onPick("Line Style", "None", [this, ed] {
            ed->setStrokePaint(Paint::none());
            Stroke s = m_canvas->strokeStyle();
            s.paint = Paint::none();
            m_canvas->setStrokeStyle(s);
        });
        // Three of the seven are g. 98's own base styles, and those three go
        // through `Doc::LineStyles` rather than setting the fields here: the
        // four curve-tool rows and the connector row apply the same three, and
        // "Double is `doubleGap` and not a dash that looks like one" is a
        // sentence that was wrong once already for having been written twice
        // (JAN-613, JAN-820).
        onPick("Line Style", "Solid", [this, ed, showVariations] {
            ed->mutateStroke(tr("Solid line"), QString(), [](Stroke &s) {
                Doc::LineStyles::apply(QStringLiteral("Solid"), &s);
            });
            Stroke s = m_canvas->strokeStyle();
            Doc::LineStyles::apply(QStringLiteral("Solid"), &s);
            m_canvas->setStrokeStyle(s);
            showVariations(false);
        });
        onPick("Line Style", "Dash", [this, ed, showVariations] {
            // Never row 0 of that table: it is Solid, and a *Dash* button that
            // left the line solid because the variations drop happened to be
            // showing Solid would be a button that did nothing.
            const int preset = qMax(1, m_dashPreset);
            ed->mutateStroke(tr("Dashed line"), QString(), [preset](Stroke &s) {
                Doc::LineStyles::apply(QStringLiteral("Dash"), &s, preset);
            });
            Stroke s = m_canvas->strokeStyle();
            Doc::LineStyles::apply(QStringLiteral("Dash"), &s, preset);
            m_canvas->setStrokeStyle(s);
            showVariations(false);
        });
        // Three of the remaining four are brush strokes, and a brush stroke is
        // what §D's engine makes: Calligraphic is a flat nib held at a fixed
        // angle, Edge Effect is a deckle, and Brush Stroke is whatever brush
        // the Brush tool is holding. One mechanism, three entry points
        // (FORMATS §30.7).
        const auto applyBrush = [this, ed, showVariations](const QString &style,
                                                           const QString &brush) {
            ed->mutateStroke(tr("%1 line").arg(style), QString(), [brush](Stroke &s) {
                s.brush = brush;
                s.dash.clear(); // a dash is the pen's, and the pen is not drawing
                s.doubleGap = 0; // and so is the second stroke of a pair
                if (s.paint.kind == Paint::None)
                    s.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
            });
            Stroke s = m_canvas->strokeStyle();
            s.brush = brush;
            s.dash.clear();
            s.doubleGap = 0;
            m_canvas->setStrokeStyle(s);
            m_canvas->setBrush(brush);
            hint(tr("%1 — the \"%2\" brush; the Brushes panel has the rest").arg(style, brush));
            rebuildBrushGallery();
            showVariations(false);
        };
        onPick("Line Style", "Calligraphic", [applyBrush] {
            applyBrush(tr("Calligraphic"), Doc::LineStyles::calligraphicBrush());
        });
        onPick("Line Style", "Edge Effect",
               [applyBrush] { applyBrush(tr("Edge Effect"), QStringLiteral("Rough Edge")); });
        onPick("Line Style", "Brush Stroke",
               [this, applyBrush] { applyBrush(tr("Brush Stroke"), m_canvas->brushName()); });
        // And Double, the seventh: two parallel strokes with a gap, which is
        // neither a pen style nor a brush and is its own geometry
        // (FORMATS §30.11). It clears the brush for the reason above and the
        // dash because the two are exclusive — a pair of dashed strokes whose
        // dashes do not line up is not a line style anything in this panel
        // could explain.
        onPick("Line Style", "Double", [this, ed, showVariations] {
            const int preset = m_doublePreset;
            ed->mutateStroke(tr("Double line"), QString(), [preset](Stroke &s) {
                Doc::LineStyles::apply(QStringLiteral("Double"), &s, -1, preset);
            });
            Stroke s = m_canvas->strokeStyle();
            Doc::LineStyles::apply(QStringLiteral("Double"), &s, -1, preset);
            m_canvas->setStrokeStyle(s);
            showVariations(true);
        });

        if (auto *variations = combo("Style variations")) {
            claim(panel, QStringLiteral("Style variations"));
            variations->setIconSize(QSize(56, 12));
            variations->setFixedWidth(150);
            fillVariations(variations, m_doubleVariations,
                           m_doubleVariations ? m_doublePreset : m_dashPreset);
            connect(variations, &QComboBox::currentIndexChanged, this, [this, ed](int at) {
                if (m_syncing || at < 0)
                    return;
                // One drop-down, two lists. Which one is up decides what a pick
                // in it means, and the style handlers above are what put it
                // there (§10.3).
                if (m_doubleVariations) {
                    m_doublePreset = at;
                    const qreal gap = Doubles::presets().at(at).gap;
                    ed->mutateStroke(tr("Double line options"), QString(),
                                     [gap](Stroke &s) { s.doubleGap = gap; });
                    Stroke s = m_canvas->strokeStyle();
                    s.doubleGap = gap;
                    m_canvas->setStrokeStyle(s);
                    return;
                }
                m_dashPreset = at;
                const QVector<qreal> pattern = Doc::Dashes::presets().at(at).pattern;
                ed->mutateStroke(tr("Dash pattern"), QString(),
                                 [pattern](Stroke &s) { s.dash = pattern; });
                Stroke s = m_canvas->strokeStyle();
                s.dash = pattern;
                m_canvas->setStrokeStyle(s);
            });
        }

        onField("Width", [this, ed](qreal pt) {
            ed->setStrokeWidth(ptToPx(pt));
            Stroke s = m_canvas->strokeStyle();
            s.width = ptToPx(pt);
            s.hairline = false;
            m_canvas->setStrokeStyle(s);
        });
        if (auto *width = field("Width")) {
            // The literal `Hairline` the spec puts at the bottom of the range.
            connect(width, &QLineEdit::textChanged, this, [this, ed](const QString &text) {
                if (m_syncing
                    || text.trimmed().compare(QStringLiteral("hairline"), Qt::CaseInsensitive) != 0)
                    return;
                ed->mutateStroke(tr("Hairline"), QString(), [](Stroke &s) { s.hairline = true; });
                Stroke s = m_canvas->strokeStyle();
                s.hairline = true;
                m_canvas->setStrokeStyle(s);
            });
        }

        const auto wireArrow = [this, &combo, &panel, ed](const char *member, bool start) {
            auto *box = combo("Start cap / End cap", member);
            if (!box)
                return;
            claim(panel, QStringLiteral("Start cap / End cap"));
            box->clear();
            for (Arrow a : Doc::allArrows())
                box->addItem(arrowPreview(a), arrowTitle(a));
            box->setIconSize(QSize(44, 14));
            box->setFixedWidth(118);
            connect(box, &QComboBox::currentIndexChanged, this, [this, ed, start](int at) {
                if (m_syncing)
                    return;
                const QVector<Arrow> all = Doc::allArrows();
                if (at < 0 || at >= all.size())
                    return;
                const Arrow a = all.at(at);
                ed->mutateStroke(start ? tr("Start cap") : tr("End cap"), QString(),
                                 [a, start](Stroke &s) {
                                     if (start)
                                         s.startArrow = a;
                                     else
                                         s.endArrow = a;
                                 });
                Stroke s = m_canvas->strokeStyle();
                if (start)
                    s.startArrow = a;
                else
                    s.endArrow = a;
                m_canvas->setStrokeStyle(s);
            });
        };
        wireArrow("Start cap", true);
        wireArrow("End cap", false);

        const auto wireCap = [&onPick, ed](const char *member, Qt::PenCapStyle style) {
            onPick("Cap", member, [ed, style] {
                ed->mutateStroke(QStringLiteral("Line cap"), QString(),
                                 [style](Stroke &s) { s.cap = style; });
            });
        };
        wireCap("Butt", Qt::FlatCap);
        wireCap("Round", Qt::RoundCap);
        wireCap("Square", Qt::SquareCap);

        const auto wireJoin = [&onPick, ed](const char *member, Qt::PenJoinStyle style) {
            onPick("Join", member, [ed, style] {
                ed->mutateStroke(QStringLiteral("Line join"), QString(),
                                 [style](Stroke &s) { s.join = style; });
            });
        };
        wireJoin("Mitre", Qt::MiterJoin);
        wireJoin("Round", Qt::RoundJoin);
        wireJoin("Bevel", Qt::BevelJoin);

        if (auto *mitre = spin("Mitre limit")) {
            claim(panel, QStringLiteral("Mitre limit"));
            connect(mitre, &QSpinBox::valueChanged, this, [this, ed](int v) {
                if (m_syncing)
                    return;
                const Editor::EditRun one(ed, QStringLiteral("line/Mitre limit"));
                ed->mutateStroke(tr("Mitre limit"), QString(),
                                 [v](Stroke &s) { s.mitre = qMax(1, v); });
            });
        }

        const auto wireAlign = [&onPick, ed](const char *member, StrokeAlign align) {
            onPick("Align stroke", member, [ed, align] {
                ed->mutateStroke(QStringLiteral("Align stroke"), QString(),
                                 [align](Stroke &s) { s.align = align; });
            });
        };
        wireAlign("Centre", StrokeAlign::Centre);
        wireAlign("Inside", StrokeAlign::Inside);
        wireAlign("Outside", StrokeAlign::Outside);

        onClick(button("Current brush"), "Current brush", [this] {
            m_dock->showPanel(QStringLiteral("Brushes"));
            rebuildBrushGallery();
            hint(tr("Brushes — \"%1\" is the current brush").arg(m_canvas->brushName()));
        });
        // §C's pressure profile, which asks about the *selection*. The spec's
        // values are "profiles from the Pressure panel", and what that means is
        // the library that panel edits rather than the panel widget: the
        // built-ins are a table in Pressure.cpp and My Profiles is in the
        // document (FORMATS §35.1), so this row lists the merge of the two and
        // sync() keeps it in step when the panel saves one.
        if (auto *pressure = combo("Pressure profile")) {
            claim(panel, QStringLiteral("Pressure profile"));
            fillProfileDrop(pressure);
            pressure->setIconSize(QSize(56, 12));
            pressure->setFixedWidth(150);
            pressure->setToolTip(tr("Pressure profile — the width the stroke carries along its "
                                    "length (g. 59). The Pressure panel edits these and saves "
                                    "your own into the document"));
            connect(pressure, &QComboBox::currentIndexChanged, this, [this, ed](int at) {
                if (m_syncing)
                    return;
                // Row 0 is `None`, which is the empty name: no profile at all
                // rather than a flat curve that happens to be 1 everywhere.
                const QString name = at <= 0 ? QString()
                                             : Pressure::names(&ed->doc()).value(at);
                ed->mutateStroke(tr("Pressure profile"), QString(),
                                 [name](Stroke &s) { s.profile = name; });
                Stroke s = m_canvas->strokeStyle();
                s.profile = name;
                m_canvas->setStrokeStyle(s);
            });
        }
    }

    if (panel == QLatin1String("Gallery")) {
        if (auto *grid = qobject_cast<DesignGrid *>(control(panel, QStringLiteral("Grid")))) {
            claim(panel, QStringLiteral("Grid"));
            // g. 52 drags a design onto the page, and the canvas's own drop
            // handler is what answers that. A click is the same gesture
            // without the aim — it lands the design in the middle of what you
            // are looking at, which is the §9 rule the spec states: a shortcut,
            // never the only path.
            connect(grid, &DesignGrid::designChosen, this, [this, ed](const Doc::DesignDef &def) {
                const QPointF at = m_canvas ? m_canvas->viewCentreDoc() : QPointF(300, 400);
                const int id = ed->placeDesign(def, at);
                if (!id) {
                    hint(tr("\"%1\" has no artwork to place").arg(def.name));
                    return;
                }
                ed->setSelection({id});
                hint(tr("\"%1\" placed — or drag a thumbnail to aim it").arg(def.name));
            });
            // g. 53's other direction: an object dragged off the page and
            // dropped here. The drag carries no artwork, because the selection
            // it came from is still the selection (FORMATS §36.2).
            connect(grid, &DesignGrid::objectDropped, this, [this, ed] {
                // g. 53: "you'll be prompted to type a name for the design.
                // ... By default, designs are labelled as Untitled."
                const QString name = textChooser
                        ? textChooser(tr("Add to My Designs"), tr("Design name"),
                                      tr("Untitled %1").arg(ed->doc().designs.size() + 1))
                        : QString();
                if (name.trimmed().isEmpty())
                    return;
                if (!ed->addDesignFromSelection(name.trimmed(), m_designCategory)) {
                    hint(tr("Add — nothing in the selection to store"));
                    return;
                }
                m_designFolder = Gallery::myFolder();
                m_designCategory = m_designCategory.isEmpty() ? QStringLiteral("Untitled")
                                                              : m_designCategory;
                m_designSearch.clear();
                hint(tr("\"%1\" is in My Designs, and travels with the document")
                             .arg(name.trimmed()));
                rebuildDesignGallery();
            });
        }
        if (auto *box = combo("Folder")) {
            claim(panel, QStringLiteral("Folder"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_designFolder = text;
                m_designCategory.clear(); // the first category of the new folder
                rebuildDesignGallery();
            });
        }
        if (auto *box = combo("Category")) {
            claim(panel, QStringLiteral("Category"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_designCategory = text;
                rebuildDesignGallery();
            });
        }
        if (auto *search = field("Search")) {
            claim(panel, QStringLiteral("Search"));
            connect(search, &QLineEdit::textChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_designSearch = text.trimmed();
                rebuildDesignGallery();
            });
        }
        onPick("Add / Delete / Rename", "Add", [this, ed] {
            if (ed->selection().isEmpty()) {
                hint(tr("Add — select the artwork on the page first, or drag it here"));
                return;
            }
            const QString name = tr("Untitled %1").arg(ed->doc().designs.size() + 1);
            if (!ed->addDesignFromSelection(name, m_designCategory)) {
                hint(tr("Add — nothing in the selection to store"));
                return;
            }
            m_designFolder = Gallery::myFolder();
            m_designSearch.clear();
            // g. 53: "by default, designs are labelled as Untitled", and
            // Rename is the item next to this one.
            hint(tr("\"%1\" is in My Designs — Rename gives it a better name").arg(name));
            rebuildDesignGallery();
        });
        onPick("Add / Delete / Rename", "Delete", [this, ed, panel] {
            auto *grid = qobject_cast<DesignGrid *>(control(panel, QStringLiteral("Grid")));
            const Doc::DesignDef *chosen = grid ? grid->chosen() : nullptr;
            if (!chosen) {
                hint(tr("Delete — choose a design in the gallery first"));
                return;
            }
            const QString name = chosen->name;
            if (!Gallery::byName(ed->doc().designs, name)) {
                hint(tr("Delete — \"%1\" is a built-in design; only your own can go")
                             .arg(name));
                return;
            }
            ed->deleteDesign(name);
            hint(tr("Deleted \"%1\"").arg(name));
            rebuildDesignGallery();
        });
        onPick("Add / Delete / Rename", "Rename", [this, ed, panel] {
            auto *grid = qobject_cast<DesignGrid *>(control(panel, QStringLiteral("Grid")));
            const Doc::DesignDef *chosen = grid ? grid->chosen() : nullptr;
            if (!chosen) {
                hint(tr("Rename — choose a design in the gallery first"));
                return;
            }
            const QString from = chosen->name;
            if (!Gallery::byName(ed->doc().designs, from)) {
                hint(tr("Rename — \"%1\" is a built-in design; only your own can be renamed")
                             .arg(from));
                return;
            }
            const QString to = textChooser
                    ? textChooser(tr("Rename Design"), tr("Design name"), from)
                    : QString();
            if (to.trimmed().isEmpty() || to == from)
                return;
            if (!ed->renameDesign(from, to.trimmed())) {
                hint(tr("Rename — \"%1\" is already taken").arg(to.trimmed()));
                return;
            }
            hint(tr("\"%1\" is now \"%2\"").arg(from, to.trimmed()));
            rebuildDesignGallery();
        });
        rebuildDesignGallery();
    }

    if (panel == QLatin1String("Brushes")) {
        if (auto *grid = qobject_cast<BrushGrid *>(control(panel, QStringLiteral("Gallery")))) {
            claim(panel, QStringLiteral("Gallery"));
            // A theme change: the same brushes, painted again in the new ink.
            connect(grid, &BrushGrid::inkChanged, this, &Panels::rebuildBrushGallery);
            connect(grid, &BrushGrid::brushChosen, this, [this, ed](const Doc::BrushDef &b) {
                // Two things at once, and both are what the click means: the
                // Brush tool picks the brush up, and anything selected is
                // redrawn with it — g. 56's "click a brush then paint", and
                // g. 111's "drag a thumbnail onto an object", which this
                // panel's click is the aimless version of.
                m_canvas->setBrush(b.name);
                const QString brush = b.name;
                // §30.12's `BrushDef::repeat` arrives with it, as a *default*:
                // a brush made as a tiling one should tile the moment it is
                // used instead of arriving stretched until the context bar's
                // Repeat drop-down is found. The stroke still owns the value.
                const Doc::BrushRepeat repeat = b.repeat;
                if (!ed->selection().isEmpty()) {
                    ed->mutateStroke(tr("Brush \"%1\"").arg(brush), QString(),
                                     [brush, repeat](Stroke &s) {
                                         s.brush = brush;
                                         s.brushRepeat = repeat;
                                         s.dash.clear();
                                         s.doubleGap = 0;
                                         if (s.paint.kind == Paint::None)
                                             s.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
                                     });
                    hint(tr("\"%1\" — applied to %2 object(s)")
                                 .arg(brush)
                                 .arg(ed->selection().size()));
                } else {
                    hint(tr("\"%1\" — the Brush tool draws with it").arg(brush));
                }
                Stroke s = m_canvas->strokeStyle();
                s.brush = brush;
                s.brushRepeat = repeat;
                m_canvas->setStrokeStyle(s);
                rebuildBrushGallery();
            });
            // g. 56's double-click: the way into §30.12's editor for a brush
            // that already exists.
            connect(grid, &BrushGrid::brushEditRequested, this, [this](const Doc::BrushDef &b) {
                if (onEditBrush)
                    onEditBrush(b, b.category == QLatin1String("Spray"));
            });
            // And g. 56's right-click, which is where the two Add commands are.
            // Edit… is here too rather than only on the double-click, because a
            // command you can only reach by a gesture is a command half the
            // people using it will never find.
            connect(grid, &BrushGrid::customContextMenuRequested, this,
                    [this, ed, grid, panel](const QPoint &at) {
                        // `popup`, not `exec`: an `exec` here is a nested event
                        // loop, and under the offscreen platform there is
                        // nobody to dismiss one — the trap
                        // tools/check-dialog-seams.mjs exists for. The actions
                        // carry what they do instead, which is also the idiom
                        // the Palette and Styles menus in this file use.
                        auto *menu = new QMenu(grid);
                        Controls::showHintsOnHover(menu);
                        menu->setAttribute(Qt::WA_DeleteOnClose);
                        connect(hintItem(menu->addAction(tr("Add Stroke Brush…")), panel,
                                         QStringLiteral("Gallery")),
                                &QAction::triggered, this, [this] {
                                    if (onEditBrush)
                                        onEditBrush(Doc::BrushDef(), false);
                                });
                        connect(hintItem(menu->addAction(tr("Add Spray…")), panel,
                                         QStringLiteral("Gallery")),
                                &QAction::triggered, this, [this] {
                                    if (onEditBrush)
                                        onEditBrush(Doc::BrushDef(), true);
                                });
                        const Doc::BrushDef *under = nullptr;
                        if (QListWidgetItem *item = grid->itemAt(at))
                            under = grid->brushAt(grid->row(item));
                        if (under) {
                            const Doc::BrushDef one = *under;
                            menu->addSeparator();
                            // Composed rather than authored, because the label
                            // carries the brush's *name* and so is not a key
                            // any row could be written for — and because the
                            // authored rows for the bare words "Edit" and
                            // "Delete" belong to §7.31's effect sequence, which
                            // is the mistake composing here cannot make.
                            QAction *edit = menu->addAction(tr("Edit \"%1\"…").arg(one.name));
                            edit->setToolTip(tr("Open \"%1\" in the brush editor — its image, "
                                                "its spacing and how pressure sizes it")
                                                     .arg(one.name));
                            connect(edit, &QAction::triggered, this, [this, one] {
                                if (onEditBrush)
                                    onEditBrush(one, one.category == QLatin1String("Spray"));
                            });
                            QAction *remove =
                                    menu->addAction(tr("Delete \"%1\"").arg(one.name));
                            remove->setToolTip(tr("Take \"%1\" out of My Brushes — strokes "
                                                  "already drawn with it keep their shape")
                                                       .arg(one.name));
                            // Only your own can go, which is the same rule the
                            // Delete button states out loud (§30.8).
                            remove->setEnabled(Brushes::byName(ed->doc().brushes, one.name)
                                               != nullptr);
                            connect(remove, &QAction::triggered, this, [this, ed, one] {
                                ed->deleteBrush(one.name);
                                hint(tr("Deleted \"%1\"").arg(one.name));
                                rebuildBrushGallery();
                            });
                        }
                        menu->popup(grid->mapToGlobal(at));
                    });
        }
        if (auto *box = combo("Category")) {
            claim(panel, QStringLiteral("Category"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_brushCategory = text;
                rebuildBrushGallery();
            });
        }
        if (auto *search = field("Search")) {
            claim(panel, QStringLiteral("Search"));
            connect(search, &QLineEdit::textChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_brushSearch = text.trimmed();
                rebuildBrushGallery();
            });
        }
        // Add copies the brush in hand into My Brushes with a fresh seed, so
        // the same scatter brush used twice does not scatter identically
        // (FORMATS §30.8). It kept that meaning when §30.12 put an editor
        // behind the panel, and deliberately: "duplicate this one" is the thing
        // you want most often and the thing a *button* can say, where "make a
        // brush" needs an image, two dividers and five numbers and belongs in
        // the dialog the gallery's right-click and double-click open.
        onPick("Add / Delete", "Add", [this, ed] {
            const Doc::BrushDef *b = Brushes::resolve(m_canvas->brushName(), &ed->doc());
            if (!b)
                return;
            const QString name = tr("My Brush %1").arg(ed->doc().brushes.size() + 1);
            ed->addBrush(Brushes::variant(*b, name));
            m_canvas->setBrush(name);
            m_brushCategory = QStringLiteral("My Brushes");
            m_brushSearch.clear();
            hint(tr("\"%1\" is in My Brushes, and travels with the document").arg(name));
            rebuildBrushGallery();
        });
        onPick("Add / Delete", "Delete", [this, ed, panel] {
            auto *grid = qobject_cast<BrushGrid *>(control(panel, QStringLiteral("Gallery")));
            const Doc::BrushDef *chosen = grid ? grid->chosen() : nullptr;
            if (!chosen) {
                hint(tr("Delete — choose a brush in the gallery first"));
                return;
            }
            // Only the document's own. The built-in library is not the
            // document's to delete from, and a Delete that silently did
            // nothing would be worse than one that says why.
            const QString name = chosen->name;
            if (!Brushes::byName(ed->doc().brushes, name)) {
                hint(tr("Delete — \"%1\" is a built-in brush; only your own can go").arg(name));
                return;
            }
            ed->deleteBrush(name);
            hint(tr("Deleted \"%1\"").arg(name));
            rebuildBrushGallery();
        });
        rebuildBrushGallery();
    }

    if (panel == QLatin1String("Transparency")) {
        if (auto *gallery = qobject_cast<PaintGrid *>(
                    control(panel, QStringLiteral("Gallery")))) {
            claim(panel, QStringLiteral("Gallery"));
            connect(gallery, &PaintGrid::picked, this, [this, ed](const Paint &p) {
                // One grid, two kinds — which the paint itself says, so the
                // click does not have to ask the radio what it meant. A ramp
                // rewrites the fill's stop alphas (§13.2); a bitmap writes the
                // node's mask and puts its pixels in the asset store (§13.18).
                if (p.isBitmap()) {
                    applyTransparencyMask(p.bmp);
                    return;
                }
                const QVector<Doc::Stop> stops = p.rampStops();
                ed->applyTransparencyRamp(p.kind, stops.first().alpha, stops.last().alpha);
                sync();
            });
        }
        onField("Level", [ed](qreal v) {
            // §10.3 says the selected stop; there is no stop selection yet, so
            // this is the paint's overall level. Said out loud in FORMATS §13.
            ed->mutateFill(QStringLiteral("Transparency level"), QStringLiteral("alpha"),
                           [v](Paint &p) { p.alpha = qBound(0.0, v / 100.0, 1.0); });
        });
        onClick(button("Remove"), "Remove", [this, ed] {
            ed->clearTransparency();
            sync();
        });
        for (const char *member : {"Gradient", "Bitmap"}) {
            const QString name = QString::fromUtf8(member);
            onPick("Category", member, [this, name] {
                m_transparencyCategory = name;
                rebuildTransparencyGallery();
                // And sync(), because the category decides more than the
                // gallery: §7.15 disables the ramp's own controls when the
                // type is Bitmap, and that is read back there with everything
                // else the panel shows.
                sync();
            });
        }
        rebuildTransparencyGallery();
    }

    // ------------------------------------------- layers, pages, geometry ---

    // By value, not by reference: unlike the lookups above, this one is called
    // from inside connect() callbacks that outlive wire(), and `panel` is one
    // of wire()'s own parameters.
    const QString panelName = panel;
    const auto dspin = [this, panelName](const char *label, const char *member = nullptr) {
        return qobject_cast<QDoubleSpinBox *>(
                control(panelName, QString::fromUtf8(label),
                              member ? QString(QString::fromUtf8(member)) : QString()));
    };
    const auto onToggle = [this, &button, &panel](const char *label,
                                                  std::function<void(bool)> run) {
        auto *b = button(label);
        if (!b)
            return;
        claim(panel, QString::fromUtf8(label));
        b->setCheckable(true);
        connect(b, &QAbstractButton::toggled, this, [run](bool on) { run(on); });
    };

    if (panel == QLatin1String("Layers")) {
        onToggle("Edit All Layers", [this, ed](bool on) {
            ed->setEditAllLayers(on);
            hint(on ? tr("Edit All Layers — selections cross layers")
                    : tr("Edit All Layers off — only the active layer can be selected on"));
        });
        if (auto *b = button("Edit All Layers"))
            b->setChecked(ed->doc().editAllLayers);

        if (auto *tree = qobject_cast<LayerTree *>(
                    control(panel, QStringLiteral("Layer list")))) {
            claim(panel, QStringLiteral("Layer list"));
            connect(tree, &LayerTree::layerActivated, this,
                    [ed](int id) { ed->setActiveLayer(id); });
            connect(tree, &LayerTree::visibilityChanged, this,
                    [ed](int id, bool on) { ed->setLayerVisible(id, on); });
            connect(tree, &LayerTree::lockChanged, this,
                    [ed](int id, bool on) { ed->setLayerLocked(id, on); });
            connect(tree, &LayerTree::nameChanged, this,
                    [ed](int id, const QString &name) { ed->renameLayer(id, name); });
        }
        if (auto *tree = qobject_cast<ObjectTree *>(
                    control(panel, QStringLiteral("Object tree")))) {
            claim(panel, QStringLiteral("Object tree"));
            connect(tree, &ObjectTree::selectionRequested, this,
                    [ed](const QVector<int> &ids) { ed->setSelection(ids); });
            connect(tree, &ObjectTree::visibilityChanged, this, [ed](int id, bool on) {
                ed->editNode(id, on ? tr("Show Object") : tr("Hide Object"), QString(),
                             [on](Doc::Node &n) { n.visible = on; });
            });
            connect(tree, &ObjectTree::nameChanged, this, [ed](int id, const QString &name) {
                ed->editNode(id, tr("Rename Object"), QString(),
                             [name](Doc::Node &n) { n.name = name; });
            });
        }
        const auto currentLayer = [this] {
            auto *tree = qobject_cast<LayerTree *>(
                    control(QStringLiteral("Layers"), QStringLiteral("Layer list")));
            if (tree && tree->currentLayerId())
                return tree->currentLayerId();
            const Doc::Layer *l = m_editor->doc().layer();
            return l ? l->id : 0;
        };
        onPick("Add / Delete / Duplicate / Merge Down", "Add", [ed] { ed->addLayer(); });
        onPick("Add / Delete / Duplicate / Merge Down", "Delete", [this, ed, currentLayer] {
            if (m_editor->doc().page() && m_editor->doc().page()->layers.size() < 2) {
                hint(tr("Delete Layer — a page keeps at least one layer"));
                return;
            }
            ed->deleteLayer(currentLayer());
        });
        onPick("Add / Delete / Duplicate / Merge Down", "Duplicate",
               [ed, currentLayer] { ed->duplicateLayer(currentLayer()); });
        onPick("Add / Delete / Duplicate / Merge Down", "Merge Down",
               [this, ed, currentLayer] {
                   const Doc::Page *p = m_editor->doc().page();
                   const int id = currentLayer();
                   if (p && !p->layers.isEmpty() && p->layers.first().id == id) {
                       hint(tr("Merge Down — the bottom layer has nothing below it"));
                       return;
                   }
                   ed->mergeLayerDown(id);
               });
        // NB: the label carries a UTF-8 ellipsis, so it has to be a
        // QStringLiteral — QLatin1String would mangle it into two bytes of
        // nonsense and the lookup would silently return nothing, which looks
        // exactly like a control nobody wired.
        const QString properties = QStringLiteral("Layer Properties…");
        auto *propertiesButton =
                qobject_cast<QAbstractButton *>(control(panel, properties));
        if (propertiesButton) {
            claim(panel, properties);
            propertiesButton->setToolTip(
                    tr("Layer Properties — renames the layer; paper texture is not "
                       "implemented yet (FEATURE-PARITY §E)"));
            connect(propertiesButton, &QAbstractButton::clicked, this, [this, ed, currentLayer] {
                const int id = currentLayer();
                const Doc::Page *p = m_editor->doc().page();
                if (!p || id == 0)
                    return;
                QString was;
                for (const Doc::Layer &l : p->layers) {
                    if (l.id == id)
                        was = l.name;
                }
                bool ok = false;
                const QString name =
                        QInputDialog::getText(m_dock, tr("Layer Properties"), tr("Layer name:"),
                                              QLineEdit::Normal, was, &ok);
                if (ok)
                    ed->renameLayer(id, name);
            });
        }
        if (auto *b = qobject_cast<QToolButton *>(
                    control(panel, QStringLiteral("Panel menu")))) {
            claim(panel, QStringLiteral("Panel menu"));
            auto *menu = new QMenu(b);
            Controls::showHintsOnHover(menu);
            hintItem(menu->addAction(tr("Move Layer Up"), this,
                                     [ed, currentLayer] { ed->moveLayer(currentLayer(), 1); }),
                     panel);
            hintItem(menu->addAction(tr("Move Layer Down"), this,
                                     [ed, currentLayer] { ed->moveLayer(currentLayer(), -1); }),
                     panel);
            menu->addSeparator();
            hintItem(menu->addAction(tr("Select All on Layer"), this, [this, ed, currentLayer] {
                const Doc::Page *p = m_editor->doc().page();
                if (!p)
                    return;
                QVector<int> ids;
                for (const Doc::Layer &l : p->layers) {
                    if (l.id != currentLayer())
                        continue;
                    for (const Doc::Node &n : l.children)
                        ids.push_back(n.id);
                }
                ed->setSelection(ids);
            }),
                     panel);
            hintItem(menu->addAction(
                             tr("Move Objects to Layer…"), this,
                             [ed, currentLayer] { ed->moveSelectionToLayer(currentLayer()); }),
                     panel);
            b->setMenu(menu);
            b->setPopupMode(QToolButton::InstantPopup);
        }
    }

    if (panel == QLatin1String("Pages")) {
        for (const char *member : {"Pages", "Master Pages"}) {
            const bool masters = QString::fromUtf8(member) == QLatin1String("Master Pages");
            onPick("View", member, [this, ed, masters] {
                if (masters && ed->doc().masters.isEmpty())
                    ed->addMaster(); // nothing to show otherwise
                ed->setEditingMaster(masters);
                hint(masters ? tr("Editing master pages") : tr("Editing pages"));
            });
        }
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("View"), QStringLiteral("Pages"))))
            b->setChecked(true);

        if (auto *list = qobject_cast<PageList *>(
                    control(panel, QStringLiteral("Thumbnail list")))) {
            claim(panel, QStringLiteral("Thumbnail list"));
            connect(list, &PageList::pageActivated, this,
                    [ed](int index) { ed->setActivePage(index); });
            connect(list, &PageList::nameChanged, this,
                    [ed](int id, const QString &name) { ed->renamePage(id, name); });
        }
        const auto currentPageId = [this] {
            const Doc::Page *p = m_editor->doc().page();
            return p ? p->id : 0;
        };
        onPick("Add / Duplicate / Delete", "Add", [ed] {
            if (ed->doc().editingMaster)
                ed->addMaster();
            else
                ed->addPage();
        });
        onPick("Add / Duplicate / Delete", "Duplicate",
               [ed, currentPageId] { ed->duplicatePage(currentPageId()); });
        onPick("Add / Duplicate / Delete", "Delete", [this, ed, currentPageId] {
            if (ed->doc().activeList().size() < 2) {
                hint(tr("Delete Page — a document keeps at least one page"));
                return;
            }
            if (ed->doc().editingMaster)
                ed->deleteMaster(currentPageId());
            else
                ed->deletePage(currentPageId());
        });
        if (auto *box = combo("Assign Master")) {
            claim(panel, QStringLiteral("Assign Master"));
            connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
                if (m_syncing)
                    return;
                ed->assignMaster(box->itemData(index).toInt());
                sync();
            });
        }
        // Page Manager… is the bulk insert/delete dialog (FORMATS §14.8). The
        // window opens it, because every modal goes through its studioRunner.
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Page Manager…")))) {
            claim(panel, QStringLiteral("Page Manager…"));
            b->setToolTip(tr("Page Manager… — insert or delete several pages at once"));
            connect(b, &QAbstractButton::clicked, this, [this] {
                if (onPageManager)
                    onPageManager();
            });
        }
    }

    if (panel == QLatin1String("Arrange")) {
        onField("Depth", [this, ed](qreal v) {
            // Live Z-order: the field is the object's index within its layer.
            const Doc::Node *n = ed->firstSelected();
            if (!n)
                return;
            const Doc::NodeRef r = Doc::locate(ed->doc(), n->id);
            if (!r.isValid() || r.path.size() != 1)
                return;
            const int want = qRound(v);
            const int delta = want - r.path.first();
            for (int i = 0; i < qAbs(delta); ++i)
                ed->reorderSelection(delta > 0 ? Editor::Order::Forward
                                               : Editor::Order::Backward);
        });
        struct OrderPick
        {
            const char *member;
            Editor::Order order;
        };
        for (const OrderPick &p : {OrderPick{"Bring to Front", Editor::Order::Front},
                                   OrderPick{"Forward One", Editor::Order::Forward},
                                   OrderPick{"Back One", Editor::Order::Backward},
                                   OrderPick{"Send to Back", Editor::Order::Back}}) {
            const Editor::Order o = p.order;
            onPick("Order", p.member, [ed, o] { ed->reorderSelection(o); });
        }
        struct JoinPick
        {
            const char *member;
            Editor::Boolean op;
        };
        for (const JoinPick &p : {JoinPick{"Add", Editor::Boolean::Unite},
                                  JoinPick{"Subtract", Editor::Boolean::Subtract},
                                  JoinPick{"Intersect", Editor::Boolean::Intersect},
                                  JoinPick{"Exclude", Editor::Boolean::Exclude},
                                  JoinPick{"Divide", Editor::Boolean::Divide}}) {
            const Editor::Boolean op = p.op;
            onPick("Join", p.member, [ed, op] { ed->booleanSelection(op); });
        }
        onPick("Combine / Split", "Combine", [ed] { ed->combineSelection(); });
        onPick("Combine / Split", "Split", [ed] { ed->splitSelection(); });
        onPick("Flip", "horizontal", [ed] {
            ed->transformAboutCentre(Geom::scale(-1, 1), tr("Flip Horizontal"));
        });
        onPick("Flip", "vertical", [ed] {
            ed->transformAboutCentre(Geom::scale(1, -1), tr("Flip Vertical"));
        });
        onClick(button("Convert to Curves"), "Convert to Curves",
                [this, ed] {
                    const int n = ed->convertSelectionToCurves();
                    hint(n ? tr("Convert to Curves — %1 object(s)").arg(n)
                           : tr("Convert to Curves — nothing to convert"));
                });
        // The Rotate split button: the menu picks the angle, the button
        // re-applies it, which is what "split" means in §1.1.
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Rotate")))) {
            claim(panel, QStringLiteral("Rotate"));
            connect(b, &QAbstractButton::clicked, this, [this, ed] {
                ed->transformAboutCentre(Geom::rotate(m_rotateStep),
                                         tr("Rotate %1°").arg(m_rotateStep));
            });
        }
        // The menu entries are QActions, not widgets, so they are found by the
        // same spec properties rather than through StudioDock::control.
        for (QAction *act : body->findChildren<QAction *>()) {
            if (act->property("specLabel").toString() != QLatin1String("Rotate"))
                continue;
            const QString member = act->property("specMember").toString();
            static const QRegularExpression deg(QStringLiteral("(\\d+)"));
            const QRegularExpressionMatch m = deg.match(member);
            if (!m.hasMatch())
                continue;
            const int angle = m.captured(1).toInt();
            const int sign = member.contains(QStringLiteral("left")) ? -1 : 1;
            connect(act, &QAction::triggered, this, [this, ed, angle, sign] {
                m_rotateStep = angle * sign;
                ed->transformAboutCentre(Geom::rotate(m_rotateStep),
                                         tr("Rotate %1°").arg(m_rotateStep));
            });
        }
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Create Contour…")))) {
            connect(b, &QAbstractButton::clicked, this, [this] {
                if (onMenuCommand)
                    onMenuCommand(QStringLiteral("Tools ▸ Create Contour…"));
            });
            claim(panel, QStringLiteral("Create Contour…"));
        }
    }

    if (panel == QLatin1String("Align")) {
        struct AlignPick
        {
            const char *member;
            Editor::Align align;
        };
        for (const AlignPick &p : {AlignPick{"left", Editor::Align::Left},
                                   AlignPick{"centre-h", Editor::Align::HCentre},
                                   AlignPick{"right", Editor::Align::Right},
                                   AlignPick{"top", Editor::Align::Top},
                                   AlignPick{"centre-v", Editor::Align::VCentre},
                                   AlignPick{"bottom", Editor::Align::Bottom}}) {
            const Editor::Align a = p.align;
            onPick("Align", p.member, [this, ed, a] { ed->alignSelection(a, m_relative); });
        }
        onPick("Distribute", "horizontal", [this, ed] {
            ed->distributeSelection(true, m_spaced,
                                    m_includePage ? Editor::Relative::Page : m_relative);
        });
        onPick("Distribute", "vertical", [this, ed] {
            ed->distributeSelection(false, m_spaced,
                                    m_includePage ? Editor::Relative::Page : m_relative);
        });
        onToggle("Spaced", [this](bool on) { m_spaced = on; });
        onToggle("Include Page", [this](bool on) { m_includePage = on; });
        if (auto *box = combo("Relative to")) {
            claim(panel, QStringLiteral("Relative to"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (text.startsWith(QStringLiteral("Page")))
                    m_relative = Editor::Relative::Page;
                else if (text.startsWith(QStringLiteral("Margins")))
                    m_relative = Editor::Relative::Margins;
                else if (text.startsWith(QStringLiteral("Last")))
                    m_relative = Editor::Relative::Last;
                else
                    m_relative = Editor::Relative::Selection;
            });
        }
    }

    // ------------------------------------------------- Styles (§10.3, §H) ---

    if (panel == QLatin1String("Styles")) {
        if (auto *grid = qobject_cast<StyleGrid *>(
                    control(panel, QStringLiteral("Gallery")))) {
            claim(panel, QStringLiteral("Gallery"));
            connect(grid, &StyleGrid::styleChosen, this, [this, ed](const Doc::Style &s) {
                if (ed->selection().isEmpty()) {
                    hint(tr("%1 — select an object first").arg(s.name));
                    return;
                }
                ed->applyStyle(s);
                hint(tr("Applied \"%1\" — Detach Style keeps the look and drops the name")
                             .arg(s.name));
            });
        }
        if (auto *box = combo("Category")) {
            claim(panel, QStringLiteral("Category"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_styleCategory = text;
                m_styleSubcategory.clear(); // a new category's subcategories are its own
                rebuildStyleGallery();
            });
        }
        if (auto *box = combo("Subcategory")) {
            claim(panel, QStringLiteral("Subcategory"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_styleSubcategory =
                        text == QStringLiteral("All") ? QString() : text;
                rebuildStyleGallery();
            });
        }
        // The two sliders are not styles: they add, replace or remove exactly
        // one Bevel and one Feather in whatever stack the object already has,
        // so they compose with a style rather than overwriting it.
        onField("Bevel & Emboss", [ed](qreal v) { ed->setBevelAmount(v); });
        onField("Feather Edge", [ed](qreal v) { ed->setFeatherEdge(v); });
        onPick("Detach Style", nullptr, [this, ed] {
            ed->detachStyle();
            hint(tr("Detached — the appearance is unchanged, the style link is gone"));
        });
        if (auto *b = qobject_cast<QToolButton *>(
                    control(panel, QStringLiteral("Panel menu")))) {
            claim(panel, QStringLiteral("Panel menu"));
            auto *menu = new QMenu(b);
            Controls::showHintsOnHover(menu);
            connect(hintItem(menu->addAction(tr("Add Style from Selection")), panel),
                    &QAction::triggered, this,
                    [this, ed] {
                        if (!ed->firstSelected()) {
                            hint(tr("Add Style from Selection — select an object first"));
                            return;
                        }
                        const QString name =
                                tr("My Style %1").arg(ed->doc().styles.size() + 1);
                        ed->addStyleFromSelection(name);
                        m_styleCategory = QStringLiteral("My Styles");
                        m_styleSubcategory.clear();
                        hint(tr("\"%1\" is in My Styles, and travels with the document")
                                     .arg(name));
                        sync();
                    });
            QAction *manager = menu->addAction(tr("Style Manager…"));
            manager->setToolTip(tr("Rename, delete, duplicate, re-order and re-apply "
                                   "your own styles"));
            connect(manager, &QAction::triggered, this, [this] {
                if (onStyleManager)
                    onStyleManager();
            });
            b->setMenu(menu);
            b->setPopupMode(QToolButton::InstantPopup);
        }
        rebuildStyleGallery();
    }

    // ----------------------------------------------- Stencils (§10.3, §H) ---

    if (panel == QLatin1String("Stencils")) {
        if (auto *grid = qobject_cast<StencilGrid *>(
                    control(panel, QStringLiteral("Grid")))) {
            claim(panel, QStringLiteral("Grid"));
            connect(grid, &StencilGrid::stencilChosen, this,
                    [this, ed](const Doc::StencilDef &def) {
                        // g. 136 drags a thumbnail onto the page; a click puts
                        // it in the middle of what you are looking at, which is
                        // the same gesture without the aim. Either way the
                        // stencil lands selected, because the next thing you do
                        // is move it over the artwork.
                        const QPointF at = m_canvas ? m_canvas->viewCentreDoc()
                                                    : QPointF(300, 400);
                        const int id = ed->addStencil(def, at);
                        if (!id) {
                            hint(tr("%1 — this stencil has nothing cut out of it")
                                         .arg(def.name));
                            return;
                        }
                        ed->setSelection({id});
                        hint(tr("\"%1\" — paint across it, then Lift Stencil under it "
                                "keeps only what went through")
                                     .arg(def.name));
                    });
        }
        if (auto *box = combo("Category")) {
            claim(panel, QStringLiteral("Category"));
            connect(box, &QComboBox::currentTextChanged, this, [this](const QString &text) {
                if (m_syncing)
                    return;
                m_stencilCategory = text;
                rebuildStencilGallery();
            });
        }
        onPick("Add from Selection / Delete", "Add from Selection", [this, ed] {
            const QString name = tr("My Stencil %1").arg(ed->doc().stencils.size() + 1);
            if (!ed->addStencilFromSelection(name)) {
                hint(tr("Add from Selection — select something with an outline to cut out"));
                return;
            }
            m_stencilCategory = QStringLiteral("My Stencils");
            hint(tr("\"%1\" is in My Stencils, and travels with the document").arg(name));
            rebuildStencilGallery();
        });
        onPick("Add from Selection / Delete", "Delete", [this, ed, panel] {
            auto *grid = qobject_cast<StencilGrid *>(
                    control(panel, QStringLiteral("Grid")));
            const Doc::StencilDef *chosen = grid ? grid->chosen() : nullptr;
            if (!chosen) {
                hint(tr("Delete — choose a stencil in the gallery first"));
                return;
            }
            // Only the document's own: the built-in library is not the
            // document's to delete from, and a Delete that silently did
            // nothing would be worse than one that says why.
            const QString name = chosen->name;
            if (!Stencils::byName(m_editor->doc().stencils, name)) {
                hint(tr("Delete — \"%1\" is a built-in stencil; only your own can go")
                             .arg(name));
                return;
            }
            ed->deleteStencil(name);
            hint(tr("Deleted \"%1\"").arg(name));
            rebuildStencilGallery();
        });
        rebuildStencilGallery();
    }

    // ------------------------------------------------ How-To (§10.3, §16.6) ---
    //
    // The one panel here that never touches the document. A recipe is read,
    // and — where the spec has a menu item for what it describes — run, which
    // goes out through onMenuCommand for the reason every other panel command
    // does: the item is the command, and a second copy of it here would be a
    // copy that drifts.

    if (panel == QLatin1String("How-To")) {
        if (auto *box = field("Search")) {
            claim(panel, QStringLiteral("Search"));
            connect(box, &QLineEdit::textChanged, this, [this](const QString &text) {
                m_howToSearch = text.trimmed();
                rebuildHowToTopics();
            });
        }
        if (auto *tree = qobject_cast<QTreeWidget *>(
                    control(panel, QStringLiteral("Topics")))) {
            claim(panel, QStringLiteral("Topics"));
            connect(tree, &QTreeWidget::currentItemChanged, this,
                    [this](QTreeWidgetItem *now) {
                        showHowToTopic(now ? now->data(0, Qt::UserRole).toString() : QString());
                    });
        }
        // The Steps label is written by showHowToTopic and read by nobody, so
        // there is no signal to connect — but it is a specified control, and a
        // control this file never claims is one the inert census reports.
        // Claimed here rather than in showHowToTopic, which a panel built with
        // an empty recipe table would never reach.
        if (auto *steps = qobject_cast<QTextBrowser *>(control(panel, QStringLiteral("Steps")))) {
            claim(panel, QStringLiteral("Steps"));
            connect(steps, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
                if (url.scheme() == QLatin1String("shot"))
                    enlargeHowToShot(url.path());
            });
            // A resize re-fits the pictures; a hand on the wheel or the bar
            // keeps Follow from scrolling out from under it.
            steps->viewport()->installEventFilter(this);
            connect(steps->verticalScrollBar(), &QScrollBar::sliderPressed, this,
                    [this] { m_howToScrolledAt = QDateTime::currentMSecsSinceEpoch(); });
            // The steps take the panel's spare height rather than a trailing
            // stretch, which is where a picture-length recipe wants it to go.
            if (auto *l = qobject_cast<QBoxLayout *>(steps->parentWidget()->layout())) {
                const int last = l->count() - 1;
                if (last >= 0 && l->itemAt(last)->spacerItem())
                    delete l->takeAt(last);
                l->setStretchFactor(steps, 1);
                // Follow (JAN-1005): on by default, and remembered. Off, the
                // panel stays on the recipe somebody chose.
                auto *follow = new QCheckBox(tr("Follow"), steps->parentWidget());
                follow->setObjectName(QStringLiteral("howToFollow"));
                follow->setFocusPolicy(Qt::TabFocus);
                follow->setToolTip(tr("Follow — How-To turns to the recipe about the tool, "
                                      "panel or menu you click. Untick to keep this one."));
                m_howToFollow = UiState::flag(QLatin1String(kFollowKey), true);
                follow->setChecked(m_howToFollow);
                connect(follow, &QCheckBox::toggled, this,
                        [this](bool on) { setHowToFollows(on); });
                l->insertWidget(1, follow);
            }
        }
        onPick("Do It / Open User Guide", "Do It", [this] {
            const HowTo::Topic topic = HowTo::topic(m_howToTopic);
            if (topic.action.isEmpty()) {
                hint(tr("\"%1\" is about a tool rather than a menu command — follow the steps")
                             .arg(topic.title));
                return;
            }
            if (onMenuCommand)
                onMenuCommand(topic.action);
        });
        onPick("Do It / Open User Guide", "Open User Guide", [this] {
            if (onMenuCommand)
                onMenuCommand(QStringLiteral("Help ▸ User Guide"));
        });
        rebuildHowToTopics();
    }

    if (panel == QLatin1String("Transform")) {
        if (auto *pad = qobject_cast<AnchorPad *>(
                    control(panel, QStringLiteral("Anchor")))) {
            claim(panel, QStringLiteral("Anchor"));
            connect(pad, &AnchorPad::anchorChanged, this, [this](int index) {
                m_anchor = Editor::Anchor(index);
                sync();
            });
        }
        const auto geometry = [this, dspin] {
            // Everything the four geometry fields currently say, in document
            // pixels, so an edit to one of them keeps the other three.
            struct Fields
            {
                qreal x = 0, y = 0, w = 0, h = 0;
            } f;
            // The fields are in ruler units, so a drawing scale comes back out
            // here — the same conversion the context row's X/Y/W/H make.
            const auto read = [this](QDoubleSpinBox *b, qreal fallback) {
                return b ? m_editor->doc().fromRuler(b->value()) : fallback;
            };
            const Editor::Placement now = m_editor->placement(m_anchor);
            f.x = read(dspin("X, Y", "X"), now.pos.x());
            f.y = read(dspin("X, Y", "Y"), now.pos.y());
            f.w = read(dspin("W, H", "W"), now.w);
            f.h = read(dspin("W, H", "H"), now.h);
            return f;
        };
        const auto onGeometry = [this, dspin, &panel, geometry](const char *label,
                                                                const char *member) {
            auto *box = dspin(label, member);
            if (!box)
                return;
            claim(panel, QString::fromUtf8(label));
            connect(box, &QDoubleSpinBox::valueChanged, this, [this, geometry, member](qreal) {
                if (m_syncing)
                    return;
                // Spun, so the whole run is one undo entry (Editor::EditRun).
                const Editor::EditRun one(m_editor,
                                          QStringLiteral("transform/") + QLatin1String(member));
                const auto f = geometry();
                const QString which = QString::fromUtf8(member);
                if (which == QLatin1String("X") || which == QLatin1String("Y")) {
                    m_editor->setPlacementPos(QPointF(f.x, f.y), m_anchor);
                } else {
                    qreal w = f.w;
                    qreal h = f.h;
                    if (m_lockAspect) {
                        const Editor::Placement was = m_editor->placement(m_anchor);
                        if (was.valid && was.w > 1e-9 && was.h > 1e-9) {
                            if (which == QLatin1String("W"))
                                h = w * was.h / was.w;
                            else
                                w = h * was.w / was.h;
                        }
                    }
                    m_editor->setPlacementSize(w, h, m_anchor, m_scaleLineWeights,
                                               m_scaleEffects);
                }
                sync();
            });
        };
        onGeometry("X, Y", "X");
        onGeometry("X, Y", "Y");
        onGeometry("W, H", "W");
        onGeometry("W, H", "H");

        if (auto *box = dspin("Rotation")) {
            claim(panel, QStringLiteral("Rotation"));
            connect(box, &QDoubleSpinBox::valueChanged, this, [this](qreal v) {
                if (m_syncing)
                    return;
                const Editor::EditRun one(m_editor, QStringLiteral("transform/Rotation"));
                m_editor->setPlacementRotation(v, m_anchor);
                sync();
            });
        }
        if (auto *box = dspin("Shear X, Shear Y", "Shear X")) {
            claim(panel, QStringLiteral("Shear X, Shear Y"));
            connect(box, &QDoubleSpinBox::valueChanged, this, [this](qreal v) {
                if (m_syncing)
                    return;
                const Editor::EditRun one(m_editor, QStringLiteral("transform/Shear X"));
                m_editor->setPlacementSkew(v, m_anchor);
                sync();
            });
        }
        // Shear Y has no model behind it: Decomposed carries one shear, and a
        // y-shear is an x-shear with a rotation (FORMATS §14). Said out loud.
        if (auto *box = dspin("Shear X, Shear Y", "Shear Y")) {
            box->setEnabled(false);
            box->setToolTip(tr("Shear Y — a y-shear is an x-shear plus a rotation; "
                               "not offered separately (FORMATS §14)"));
        }
        onToggle("Lock aspect", [this](bool on) { m_lockAspect = on; });
        onToggle("Scale line weights", [this](bool on) { m_scaleLineWeights = on; });
        if (auto *b = button("Scale line weights"))
            b->setChecked(m_scaleLineWeights);
        // §H exists now, so this is a real toggle rather than a note. On is the
        // default because the renderer scales effects with the object anyway;
        // off is the setting that costs work (Editor::setPlacementSize).
        onToggle("Scale effects", [this](bool on) { m_scaleEffects = on; });
        if (auto *b = button("Scale effects"))
            b->setChecked(m_scaleEffects);
        onPick("Apply / Reset", "Apply", [this, geometry] {
            const auto f = geometry();
            m_editor->setPlacementPos(QPointF(f.x, f.y), m_anchor);
            m_editor->setPlacementSize(f.w, f.h, m_anchor, m_scaleLineWeights, m_scaleEffects);
            sync();
        });
        onPick("Apply / Reset", "Reset", [this] { sync(); });
    }

    // ------------------------------------------------------- animation (§I) ---
    // §10.1's five bottom-dock panels. Same rules as the ones above: looked up
    // by the spec label the widget was generated from, and anything this does
    // not connect stays visibly inert.

    const auto strip = [this, panelName](const char *label) {
        return qobject_cast<FrameStrip *>(control(panelName, QString::fromUtf8(label)));
    };

    if (panel == QLatin1String("Frames") || panel == QLatin1String("Storyboard")) {
        const char *stripLabel =
                panel == QLatin1String("Frames") ? "Frame strip" : "Keyframe strip";
        if (auto *s = strip(stripLabel)) {
            claim(panel, QString::fromUtf8(stripLabel));
            connect(s, &FrameStrip::activated, this, [ed](int index) {
                ed->setActivePage(index);
            });
            connect(s, &FrameStrip::moved, this, [ed](int from, int to) {
                const QVector<Doc::Page> &pages = ed->doc().pages;
                if (from >= 0 && from < pages.size())
                    ed->movePage(pages.at(from).id, to - from);
            });
        }
        onPick("Insert / Clone / Delete", "Insert", [this, ed] {
            ed->addFrame();
            hint(tr("Insert Frame — %1 frames").arg(ed->doc().pages.size()));
        });
        onPick("Insert / Clone / Delete", "Clone", [this, ed] {
            ed->cloneFrame();
            hint(tr("Clone Frame — %1 frames").arg(ed->doc().pages.size()));
        });
        onPick("Insert / Clone / Delete", "Delete", [this, ed] {
            if (ed->doc().pages.size() < 2)
                hint(tr("Delete Frame — an animation needs at least one frame"));
            else
                ed->deleteFrame();
        });
        onPick("Insert / Delete", "Insert", [this, ed] {
            ed->addFrame();
            hint(tr("Insert Keyframe — %1 keyframes").arg(ed->doc().pages.size()));
        });
        onPick("Insert / Delete", "Delete", [this, ed] {
            if (ed->doc().pages.size() < 2)
                hint(tr("Delete Keyframe — an animation needs at least one keyframe"));
            else
                ed->deleteFrame();
        });
        if (auto *box = spin("Duration")) {
            claim(panel, QStringLiteral("Duration"));
            connect(box, &QSpinBox::valueChanged, this, [this, ed](int ms) {
                if (m_syncing)
                    return;
                const Editor::EditRun one(ed, QStringLiteral("frames/Duration"));
                if (const Doc::Page *p = ed->doc().page())
                    ed->setFrameDuration(p->id, ms);
            });
        }
        // Onion Skinning is a split: the button turns it on, the arrow chooses
        // how many frames back (§10.3).
        if (auto *b = button("Onion Skinning")) {
            claim(panel, QStringLiteral("Onion Skinning"));
            b->setCheckable(true);
            b->setChecked(ed->doc().anim.onionSkin);
            connect(b, &QAbstractButton::toggled, this, [this, ed](bool on) {
                Doc::AnimSettings a = ed->doc().anim;
                a.onionSkin = on;
                ed->setAnim(a);
                hint(on ? tr("Onion Skinning — %1 frame(s) behind").arg(a.onionPrev)
                        : tr("Onion Skinning off"));
            });
        }
        for (QAction *act : body->findChildren<QAction *>()) {
            if (act->property("specLabel").toString() != QLatin1String("Onion Skinning"))
                continue;
            // The arrow's members are the spec's own words; the count comes out
            // of the chosen one rather than from a second list here.
            const QString text = act->text();
            connect(act, &QAction::triggered, this, [this, ed, text] {
                static const QRegularExpression digits(QStringLiteral("(\\d+)"));
                const QRegularExpressionMatch m = digits.match(text);
                Doc::AnimSettings a = ed->doc().anim;
                a.onionPrev = m.hasMatch() ? qBound(0, m.captured(1).toInt(), 10) : 1;
                a.onionSkin = a.onionPrev > 0;
                ed->setAnim(a);
                hint(tr("Onion Skinning — %1 frame(s) behind").arg(a.onionPrev));
            });
        }
        onClick(button("Preview"), "Preview", [this] {
            if (onPreviewAnimation)
                onPreviewAnimation();
        });
        onPick("Preview", "browser", [this] {
            if (onPreviewAnimation)
                onPreviewAnimation();
        });
        onPick("Preview", "player", [this] {
            if (onPreviewAnimation)
                onPreviewAnimation();
        });
        onClick(button("Export"), "Export", [this] {
            if (onMenuCommand)
                onMenuCommand(QStringLiteral("File ▸ Export ▸ Animated GIF…"));
        });
        onClick(button("Properties…"), "Properties…", [this] {
            if (onFrameProperties)
                onFrameProperties();
        });
        onPick("Run Forward / Backward", "Run Forward", [this, ed] {
            const int n = ed->runObjects(true);
            hint(n ? tr("Run Forward — %1 object(s) into the next keyframe").arg(n)
                   : tr("Run Forward — nothing to carry forward"));
        });
        onPick("Run Forward / Backward", "Run Backward", [this, ed] {
            const int n = ed->runObjects(false);
            hint(n ? tr("Run Backward — %1 object(s) into the previous keyframe").arg(n)
                   : tr("Run Backward — nothing to carry back"));
        });
        onToggle("Tween", [this, ed](bool on) {
            if (m_syncing)
                return;
            if (ed->selection().isEmpty()) {
                hint(tr("Tween — select the object it applies to"));
                return;
            }
            ed->setSelectionTween(on);
            hint(on ? tr("Tween on — this object interpolates to the next keyframe")
                    : tr("Tween off — this object snaps"));
        });

        // §I's per-object keys (FORMATS §21.11). The spin says *when* inside
        // this keyframe's own segment, so changing another keyframe's duration
        // never moves a key out from under the pose it was set for.
        if (auto *box = spin("Key time")) {
            claim(panel, QStringLiteral("Key time"));
            connect(box, &QSpinBox::valueChanged, this, [this](int ms) {
                if (m_syncing)
                    return;
                m_keyTime = ms;
                sync();
            });
        }
        onPick("Key Object / Remove Key", "Key Object", [this, ed] {
            if (ed->selection().isEmpty()) {
                hint(tr("Key Object — select the object to key"));
                return;
            }
            const int n = ed->keySelection(m_keyTime);
            if (n == 0) {
                const int span = ed->doc().page() ? ed->doc().page()->duration : 0;
                hint(tr("Key Object — a key goes between 1 and %1 ms, which is this "
                        "keyframe's own segment; 0 and %1 are the keyframes")
                             .arg(qMax(0, span - 1)));
                return;
            }
            hint(tr("Key Object — %n object(s) keyed at %1 ms; move the object back to its "
                    "keyframe pose to keep the key as a detour",
                    nullptr, n)
                         .arg(m_keyTime));
        });
        onPick("Key Object / Remove Key", "Remove Key", [this, ed] {
            const int n = ed->unkeySelection(m_keyTime);
            hint(n ? tr("Remove Key — %n key(s) at %1 ms gone", nullptr, n).arg(m_keyTime)
                   : tr("Remove Key — nothing is keyed at %1 ms").arg(m_keyTime));
        });
    }

    if (panel == QLatin1String("Easing")) {
        if (auto *box = combo("Attribute")) {
            claim(panel, QStringLiteral("Attribute"));
            connect(box, &QComboBox::activated, this, [this, box](int index) {
                m_easingAttribute = box->itemText(index);
                sync();
            });
        }
        if (auto *curve = qobject_cast<EasingCurve *>(
                    control(panel, QStringLiteral("Envelope")))) {
            claim(panel, QStringLiteral("Envelope"));
            connect(curve, &EasingCurve::changed, this, [this, ed](const Doc::Easing &e) {
                if (m_syncing)
                    return;
                ed->setSelectionEasing(m_easingAttribute, e);
            });
        }
        if (auto *box = combo("Preset")) {
            claim(panel, QStringLiteral("Preset"));
            connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
                const QString name = box->itemText(index);
                if (name.startsWith(QStringLiteral("Custom")))
                    return; // Custom… is what dragging the envelope produces
                ed->setSelectionEasing(m_easingAttribute, Doc::Easing::fromPreset(name));
                hint(tr("%1 easing on %2").arg(name, m_easingAttribute));
                sync();
            });
        }
    }

    if (panel == QLatin1String("Pressure")) {
        if (auto *box = combo("Profile")) {
            claim(panel, QStringLiteral("Profile"));
            connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
                const QString name = index <= 0 ? QString() : box->itemText(index);
                m_profileName = name;
                // Both, and both are what picking a profile here means: the
                // chart starts editing it, and anything selected is drawn
                // with it. The Line panel's own drop does only the second —
                // it is a property of the selection, not a library (§35).
                if (!ed->selection().isEmpty()) {
                    ed->mutateStroke(tr("Pressure profile"), QString(),
                                     [name](Stroke &s) { s.profile = name; });
                }
                showProfile(name);
                hint(name.isEmpty()
                             ? tr("Pressure — None; the stroke keeps one even width")
                             : tr("\"%1\" — drag the chart to reshape it").arg(name));
            });
        }
        if (auto *curve = qobject_cast<PressureCurve *>(
                    control(panel, QStringLiteral("Chart")))) {
            claim(panel, QStringLiteral("Chart"));
            connect(curve, &PressureCurve::changed, this, [this](const Doc::PressureDef &p) {
                if (m_syncing)
                    return;
                commitProfile(p);
            });
        }
        for (const char *member : {"Min", "Max"}) {
            auto *box = qobject_cast<QSpinBox *>(
                    control(panel, QStringLiteral("Min / Max width"),
                            QString::fromUtf8(member)));
            if (!box)
                continue;
            claim(panel, QStringLiteral("Min / Max width"));
            const bool isMin = QLatin1String(member) == QLatin1String("Min");
            connect(box, &QSpinBox::valueChanged, this, [this, ed, isMin](int percent) {
                if (m_syncing)
                    return;
                const Pressure::Def *p = Pressure::resolve(m_profileName, &ed->doc());
                if (!p)
                    return;
                Doc::PressureDef edited = *p;
                // The two ends of the range the samples run between. Min above
                // Max is a profile that reads backwards rather than an error,
                // and is allowed. A zero-width range is a stroke that
                // vanishes, and is refused below — the spin box keeps the
                // number it was typed and the curve keeps the range it had,
                // because clamping it would move the *other* end under a
                // number the user is still typing their way past.
                if (isMin)
                    edited.min = qBound(0.0, percent / 100.0, 1.0);
                else
                    edited.max = qBound(0.0, percent / 100.0, 1.0);
                if (qFuzzyCompare(edited.min + 1, edited.max + 1))
                    return;
                commitProfile(edited);
            });
        }
        onPick("Save / Delete profile", "Save", [this, ed] {
            const Pressure::Def *p = Pressure::resolve(m_profileName, &ed->doc());
            if (!p) {
                hint(tr("Save profile — pick a profile to start from first"));
                return;
            }
            const QString name = textChooser
                    ? textChooser(tr("Save Profile"), tr("Profile name"),
                                  tr("My Profile %1").arg(ed->doc().profiles.size() + 1))
                    : QString();
            if (name.trimmed().isEmpty())
                return;
            Doc::PressureDef saved = *p;
            saved.name = name.trimmed();
            ed->addProfile(saved);
            m_profileName = saved.name;
            // Saving under a new name moves the selection onto it, because
            // otherwise the thing you just shaped is drawn with the old curve.
            if (!ed->selection().isEmpty()) {
                const QString pick = saved.name;
                ed->mutateStroke(tr("Pressure profile"), QString(),
                                 [pick](Stroke &s) { s.profile = pick; });
            }
            showProfile(saved.name);
            hint(tr("\"%1\" is in My Profiles, and travels with the document")
                         .arg(saved.name));
        });
        onPick("Save / Delete profile", "Delete", [this, ed] {
            // The document's own only. A built-in is not the document's to
            // delete, and on one the document has overridden this is what
            // puts the preset back — which is the honest meaning of Delete
            // here and is said rather than left to be discovered.
            bool mine = false;
            for (const Doc::PressureDef &p : ed->doc().profiles)
                mine = mine || p.name == m_profileName;
            if (!mine) {
                hint(tr("Delete profile — \"%1\" is built in; only a profile you saved "
                        "can be deleted")
                             .arg(m_profileName.isEmpty() ? tr("None") : m_profileName));
                return;
            }
            const QString name = m_profileName;
            ed->deleteProfile(name);
            showProfile(name); // the built-in of that name, or None
            hint(tr("\"%1\" deleted from My Profiles").arg(name));
        });
        onToggle("Tablet input", [this, applyPrefs](bool on) {
            // §25's own Tablet preference, written through the window so it
            // goes the same way the Options dialog's does. One setting and not
            // two: a toggle here and a drop-down in Options that disagreed
            // would be unexplainable.
            Prefs::Settings s = Prefs::current();
            s.pressure = on ? Prefs::Pressure::PerStroke : Prefs::Pressure::Ignore;
            applyPrefs(s);
            hint(on ? tr("Tablet input on — a pen's pressure scales the stroke's width")
                    : tr("Tablet input off — every stroke takes the nominal width"));
        });
        onToggle("Tilt", [this, applyPrefs](bool on) {
            Prefs::Settings s = Prefs::current();
            s.tilt = on;
            applyPrefs(s);
            hint(on ? tr("Tilt on — leaning the pen over widens the stroke as well")
                    : tr("Tilt off — only pressure scales the width"));
        });
        showProfile(m_profileName);
    }

    if (panel == QLatin1String("Actions")) {
        if (auto *box = combo("Target")) {
            claim(panel, QStringLiteral("Target"));
            connect(box, &QComboBox::activated, this, [this, box](int index) {
                // Only the object half is stored: a Page has no actions, and a
                // control that silently drops what you typed is worse than one
                // that says so (FORMATS §21.9).
                if (box->itemText(index).contains(QStringLiteral("keyframe"),
                                                  Qt::CaseInsensitive))
                    hint(tr("Actions are stored on the object; a keyframe cannot carry one"));
            });
        }
        for (const char *label : {"Event", "Action"}) {
            if (auto *box = combo(label))
                claim(panel, QString::fromUtf8(label));
            Q_UNUSED(label);
        }
        if (auto *edit = field("Parameter"))
            claim(panel, QStringLiteral("Parameter"));
        onPick("Add / Delete", "Add", [this, ed, panelName] {
            if (ed->selection().isEmpty()) {
                hint(tr("Add Action — select the object it belongs to"));
                return;
            }
            const auto at = [this, panelName](const char *label) {
                return control(panelName, QString::fromUtf8(label));
            };
            Doc::Action a;
            if (auto *box = qobject_cast<QComboBox *>(at("Event")))
                a.event = box->currentText();
            if (auto *box = qobject_cast<QComboBox *>(at("Action")))
                a.action = box->currentText();
            if (auto *edit = qobject_cast<QLineEdit *>(at("Parameter")))
                a.parameter = edit->text();
            ed->addAction(a);
            hint(tr("%1 on %2 — stored with the object; nothing plays it yet")
                         .arg(a.action, a.event));
        });
        onPick("Add / Delete", "Delete", [this, ed] {
            const QVector<Doc::Action> actions = ed->selectionActions();
            if (actions.isEmpty()) {
                hint(tr("Delete Action — this object has none"));
                return;
            }
            ed->removeAction(actions.size() - 1);
        });
    }

    if (panel == QLatin1String("Slides")) {
        if (auto *s = strip("Slide strip")) {
            claim(panel, QStringLiteral("Slide strip"));
            connect(s, &FrameStrip::activated, this, [ed](int index) {
                ed->setActiveSlide(index);
            });
            connect(s, &FrameStrip::moved, this, [ed](int from, int to) {
                const QVector<Doc::Slide> &slides = ed->doc().slides;
                if (from >= 0 && from < slides.size())
                    ed->moveSlide(slides.at(from).id, to - from);
            });
        }
        onClick(button("Edit Slide…"), "Edit Slide…", [this] {
            if (onSlideProperties)
                onSlideProperties();
        });
        if (auto *box = combo("Transition")) {
            claim(panel, QStringLiteral("Transition"));
            connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
                const Doc::Slide *s = ed->activeSlide();
                if (!s)
                    return;
                const QString name = box->itemText(index);
                ed->mutateSlide(s->id, tr("Transition"),
                                [name](Doc::Slide &slide) { slide.transition = name; });
            });
        }
        if (auto *box = spin("Hold")) {
            claim(panel, QStringLiteral("Hold"));
            connect(box, &QSpinBox::valueChanged, this, [this, ed](int ms) {
                if (m_syncing)
                    return;
                const Doc::Slide *s = ed->activeSlide();
                if (!s)
                    return;
                const Editor::EditRun one(ed, QStringLiteral("slides/Hold"));
                ed->mutateSlide(s->id, tr("Hold Time"),
                                [ms](Doc::Slide &slide) { slide.holdMs = ms; });
            });
        }
        if (auto *box = combo("Reveal")) {
            claim(panel, QStringLiteral("Reveal"));
            connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
                const Doc::Slide *s = ed->activeSlide();
                if (!s)
                    return;
                const QString name = box->itemText(index);
                ed->mutateSlide(s->id, tr("Reveal"),
                                [name](Doc::Slide &slide) { slide.reveal = name; });
                hint(tr("Reveal — %1, %2 step(s)")
                             .arg(name)
                             .arg(Anim::revealSteps(ed->doc(), *ed->activeSlide())));
            });
        }
        onClick(button("Delete"), "Delete", [this, ed] {
            const Doc::Slide *s = ed->activeSlide();
            if (!s) {
                hint(tr("Delete — there is no slide to delete"));
                return;
            }
            ed->deleteSlide(s->id);
        });
    }

    sync();
}

// ------------------------------------------------------------------- sync ---

void Panels::sync()
{
    if (m_syncing)
        return;
    m_syncing = true;

    const Doc::Node *node = m_editor->firstSelected();
    const Paint fill = node ? node->fill : m_canvas->fillPaint();
    const Stroke stroke = node ? node->stroke : m_canvas->strokeStyle();
    const Paint active = m_fillActive ? fill : stroke.paint;

    for (const QString &panel : {QStringLiteral("Colour"), QStringLiteral("Swatch")}) {
        if (!m_wired.contains(panel))
            continue;
        if (auto *pair = qobject_cast<SwatchPair *>(
                    control(panel, QStringLiteral("Line / Fill swatch pair")))) {
            // A bitmap fill cannot draw itself in a widget — its pixels are in
            // the document (FORMATS §13.13) — so the panel, which has the
            // document, resolves them on its behalf.
            pair->setPaints(fill, stroke.paint, bitmapPreview(fill),
                            bitmapPreview(stroke.paint));
            pair->setFillActive(m_fillActive);
        }
    }

    // The two swatch categories whose cells are *derived* rather than fixed:
    // the Document Palette is the colours the drawing uses, and the Gradient
    // category's first ramps are built from the active paint. Both were filled
    // in once, when the panel was first shown, and then never again — so
    // drawing a red rectangle with the Swatch panel already open left red out
    // of the palette that claims to list what the drawing uses, until you
    // switched palettes and back. A fixed palette ("Greys") owes the document
    // nothing and is deliberately left alone.
    // The same goes for the three texture libraries' own `Document` category,
    // which is computed from the drawing for the same reason and would
    // otherwise go on claiming the drawing has no bitmap fills in it until the
    // category was switched away and back.
    const QString textureCategory = m_swatchCategory == QLatin1String("Vector")
            ? m_patternCategory
            : (m_swatchCategory == QLatin1String("Bitmap")
                       ? m_bitmapCategory
                       : (m_swatchCategory == QLatin1String("Plasma") ? m_plasmaCategory
                                                                     : QString()));
    const bool computedTexture = textureCategory == QLatin1String("Document");
    if (m_wired.contains(QStringLiteral("Swatch"))
        && (m_palette == QLatin1String("Document Palette")
            || m_swatchCategory == QLatin1String("Gradient") || computedTexture))
        rebuildSwatchGrid();

    // And a palette of yours is document state, so undo can take one away or
    // put one back under the panel while it is open (FORMATS §40.1) — which the
    // drop-down has to notice, or it goes on offering a palette that is no
    // longer there. Only while the colour palettes are the ones on show: with a
    // texture category up this drop-down is carrying that library's categories
    // and has nothing to say about palettes.
    if (m_wired.contains(QStringLiteral("Swatch"))
        && (m_swatchCategory == QLatin1String("Solid")
            || m_swatchCategory == QLatin1String("Gradient"))) {
        QStringList keys;
        for (const Doc::Palette &p : m_editor->doc().palettes)
            keys << p.name + QLatin1Char('/') + p.category;
        if (keys != m_paletteKeys) {
            // The palette on show may be the one that just went: fall back to
            // the computed one rather than to a name nothing can resolve, which
            // would draw a generated ramp under a heading that is not there.
            if (!myPalette(m_palette) && !Palettes::names().contains(m_palette))
                m_palette = QStringLiteral("Document Palette");
            fillSwatchPalettes();
            rebuildSwatchGrid();
        } else if (myPalette(m_palette)) {
            // Same palettes, possibly different swatches in them — an undone
            // Add is exactly that.
            rebuildSwatchGrid();
        }
    }

    if (m_wired.contains(QStringLiteral("Colour"))) {
        const QString colour = QStringLiteral("Colour");
        if (auto *body = qobject_cast<ColourBody *>(
                    control(colour, QStringLiteral("Model body")))) {
            if (active.kind != Paint::None)
                body->setColour(active.effective());
        }
        if (active.kind != Paint::None) {
            showText(qobject_cast<QLineEdit *>(control(colour, QStringLiteral("Hex"))),
                     active.effective().name(QColor::HexRgb));
        }
        showText(qobject_cast<QLineEdit *>(control(colour, QStringLiteral("Opacity"))),
                 QString::number(qRound((node ? node->opacity : 1.0) * 100)));
        if (auto *picked = qobject_cast<PaintSwatch *>(
                    control(colour, QStringLiteral("Picked Colour")))) {
            picked->setPaint(Paint::solid(m_picked));
        }
        if (auto *recent = qobject_cast<PaintGrid *>(
                    control(colour, QStringLiteral("Recent")))) {
            QVector<Paint> cells;
            for (const QColor &c : m_recent)
                cells.push_back(Paint::solid(c));
            recent->setPaints(cells);
        }
        if (auto *blend = qobject_cast<QComboBox *>(
                    control(colour, QStringLiteral("Blend Mode")))) {
            // Read off the selection rather than remembered here: the mode is
            // the object's, so clicking from a Multiply rectangle to a plain
            // one has to move the drop-down back to Normal.
            const int at = blend->findText(
                    Doc::blendModeName(m_editor->selectionBlendMode()));
            if (at >= 0)
                blend->setCurrentIndex(at);
        }
    }

    if (m_wired.contains(QStringLiteral("Line"))) {
        const QString line = QStringLiteral("Line");
        showText(qobject_cast<QLineEdit *>(control(line, QStringLiteral("Width"))),
                 stroke.hairline ? QStringLiteral("Hairline")
                                 : QString::number(pxToPt(stroke.width), 'f', 2));
        if (auto *mitre = qobject_cast<QSpinBox *>(
                    control(line, QStringLiteral("Mitre limit")))) {
            if (!mitre->hasFocus())
                mitre->setValue(qBound(1, qRound(stroke.mitre), 20));
        }
        const QVector<Arrow> all = Doc::allArrows();
        const auto showArrow = [&](const char *member, Arrow a) {
            if (auto *box = qobject_cast<QComboBox *>(
                        control(line, QStringLiteral("Start cap / End cap"),
                                        QString::fromUtf8(member))))
                box->setCurrentIndex(qMax(0, int(all.indexOf(a))));
        };
        showArrow("Start cap", stroke.startArrow);
        showArrow("End cap", stroke.endArrow);
        if (auto *variations = qobject_cast<QComboBox *>(
                    control(line, QStringLiteral("Style variations")))) {
            // Which of the two lists is up follows the *selection* and not only
            // the last pick: select a double-lined object and the drop-down has
            // to be showing the gaps, or picking a row in it would set a dash
            // pattern on a stroke that has no pen (§10.3).
            const bool doubles = Doubles::isDouble(stroke);
            const int at = doubles ? Doubles::indexOf(stroke.doubleGap)
                                   : Doc::Dashes::indexOf(stroke.dash);
            if (doubles != m_doubleVariations) {
                m_doubleVariations = doubles;
                fillVariations(variations, doubles, at);
            } else {
                // Refilled only when the list has to change. Eight preview
                // pixmaps per sync, for a drop-down that already holds the
                // right eight, would be a repaint's worth of work per
                // selection change.
                variations->setCurrentIndex(at);
            }
            if (doubles)
                m_doublePreset = at;
        }
        if (auto *pressure = qobject_cast<QComboBox *>(
                    control(line, QStringLiteral("Pressure profile")))) {
            // Refilled here and not only in wire(), because My Profiles is
            // document state: a profile saved in the Pressure panel has to
            // become pickable here without the panel being rebuilt.
            fillProfileDrop(pressure);
            // A profile this build has not got reads as None rather than as a
            // row that is not there, which is the same fallback the file format
            // takes for an unknown name (FORMATS §35.4).
            pressure->setCurrentIndex(
                    qMax(0, int(Pressure::names(&m_editor->doc()).indexOf(stroke.profile))));
        }
        const auto check = [&](const char *label, const char *member, bool on) {
            if (auto *b = qobject_cast<QAbstractButton *>(
                        control(line, QString::fromUtf8(label), QString::fromUtf8(member))))
                b->setChecked(on);
        };
        check("Cap", "Butt", stroke.cap == Qt::FlatCap);
        check("Cap", "Round", stroke.cap == Qt::RoundCap);
        check("Cap", "Square", stroke.cap == Qt::SquareCap);
        check("Join", "Mitre", stroke.join == Qt::MiterJoin);
        check("Join", "Round", stroke.join == Qt::RoundJoin);
        check("Join", "Bevel", stroke.join == Qt::BevelJoin);
        check("Align stroke", "Centre", stroke.align == StrokeAlign::Centre);
        check("Align stroke", "Inside", stroke.align == StrokeAlign::Inside);
        check("Align stroke", "Outside", stroke.align == StrokeAlign::Outside);
    }

    if (m_wired.contains(QStringLiteral("Transparency"))) {
        const QString transparency = QStringLiteral("Transparency");
        showText(qobject_cast<QLineEdit *>(control(transparency, QStringLiteral("Level"))),
                 QString::number(qRound(fill.alpha * 100)));
        // §7.15, in the spec's own words: "Bitmap transparency values are not
        // editable along a path (g. 112): controls 2–6 disable when the type is
        // Bitmap." Level is this panel's #2/#3 — the spec's Values cell for it
        // is "0–100%, selected stop" — so it is the control that rule lands on
        // here, and it greys rather than silently doing nothing to a mask.
        if (QWidget *level = control(transparency, QStringLiteral("Level")))
            level->setEnabled(m_transparencyCategory != QLatin1String("Bitmap"));
    }

    const Doc::Document &d = m_editor->doc();

    if (m_wired.contains(QStringLiteral("Layers"))) {
        const QString layers = QStringLiteral("Layers");
        if (const Doc::Page *page = d.page()) {
            if (auto *tree = qobject_cast<LayerTree *>(
                        control(layers, QStringLiteral("Layer list"))))
                tree->setPage(*page);
            if (auto *tree = qobject_cast<ObjectTree *>(
                        control(layers, QStringLiteral("Object tree")))) {
                const Doc::Layer *l = d.layer();
                tree->setLayer(l ? *l : Doc::Layer{}, m_editor->selection());
            }
        }
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(layers, QStringLiteral("Edit All Layers"))))
            b->setChecked(d.editAllLayers);
    }

    if (m_wired.contains(QStringLiteral("Pages"))) {
        const QString pages = QStringLiteral("Pages");
        if (auto *list = qobject_cast<PageList *>(
                    control(pages, QStringLiteral("Thumbnail list"))))
            list->setDocument(d);
        if (auto *box = qobject_cast<QComboBox *>(
                    control(pages, QStringLiteral("Assign Master")))) {
            box->clear();
            box->addItem(tr("None"), 0);
            for (const Doc::Page &m : d.masters)
                box->addItem(m.name, m.id);
            const Doc::Page *p = d.page();
            const int want = p && !d.editingMaster ? p->master : 0;
            box->setCurrentIndex(qMax(0, box->findData(want)));
            box->setEnabled(!d.editingMaster && !d.masters.isEmpty());
        }
    }

    if (m_wired.contains(QStringLiteral("Arrange"))) {
        // The Depth field reports where the selection sits in its layer.
        QString depth;
        if (node) {
            const Doc::NodeRef r = Doc::locate(d, node->id);
            if (r.isValid() && r.path.size() == 1)
                depth = QString::number(r.path.first());
        }
        showText(qobject_cast<QLineEdit *>(
                         control(QStringLiteral("Arrange"), QStringLiteral("Depth"))),
                 depth);
    }

    if (m_wired.contains(QStringLiteral("Transform"))) {
        const QString transform = QStringLiteral("Transform");
        const Editor::Placement p = m_editor->placement(m_anchor);
        const Geom::Unit u = d.units;
        const QString suffix = QStringLiteral(" %1").arg(Geom::unitSuffix(u));
        const int decimals = qMax(1, Geom::unitPrecision(u));
        const auto show = [&](const char *label, const char *member, qreal value, bool unit) {
            auto *box = qobject_cast<QDoubleSpinBox *>(
                    control(transform, QString::fromUtf8(label),
                                    member ? QString(QString::fromUtf8(member)) : QString()));
            // Never rewrite the field being typed into: that was the Line
            // panel's "1.002" defect, and the fix belongs everywhere.
            if (!box || box->hasFocus())
                return;
            if (unit) {
                box->setSuffix(suffix);
                box->setDecimals(decimals);
            }
            if (qAbs(box->value() - value) > qPow(10.0, -decimals) / 2)
                box->setValue(value);
            box->setEnabled(p.valid);
        };
        const auto len = [&d](qreal px) { return d.toRuler(px); };
        show("X, Y", "X", len(p.pos.x()), true);
        show("X, Y", "Y", len(p.pos.y()), true);
        show("W, H", "W", len(p.w), true);
        show("W, H", "H", len(p.h), true);
        show("Rotation", nullptr, p.rotation, false);
        show("Shear X, Shear Y", "Shear X", p.skewX, false);
        if (auto *pad = qobject_cast<AnchorPad *>(
                    control(transform, QStringLiteral("Anchor"))))
            pad->setAnchor(int(m_anchor));
    }

    if (m_wired.contains(QStringLiteral("Styles"))) {
        const QString styles = QStringLiteral("Styles");
        // The two sliders read the object's own stack, not the style's: the
        // point of them is to adjust what is there.
        showText(qobject_cast<QLineEdit *>(
                         control(styles, QStringLiteral("Bevel & Emboss"))),
                 QString::number(node ? qRound(Styles::bevelAmount(*node)) : 0));
        showText(qobject_cast<QLineEdit *>(
                         control(styles, QStringLiteral("Feather Edge"))),
                 QString::number(node ? qRound(Styles::featherEdge(*node)) : 0));
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(styles, QStringLiteral("Detach Style")))) {
            // Detach is meaningless on an object with no style link, and a
            // button that always looks available is a button that lies.
            b->setEnabled(node && !node->style.isEmpty());
            b->setToolTip(node && !node->style.isEmpty()
                                  ? tr("Detach \"%1\" — keeps the appearance").arg(node->style)
                                  : tr("Detach Style — this object has no style link"));
        }
        rebuildStyleGallery();
    }

    // My Designs is the document's, so opening a file changes what the Gallery
    // holds. Cheap to ask: the grid keeps its thumbnails when the list has not
    // moved, and a scene walk per cell is exactly what that guard is for.
    rebuildDesignGallery();

    // My Brushes is the document's too, for the same reason, and it was missing
    // from here — every other caller of `rebuildBrushGallery` is a *control* on
    // the Brushes panel, so the gallery only ever refreshed when you touched
    // that panel yourself. The panel's own Add got away with it by calling the
    // rebuild by hand; §30.12's editor did not, and the symptom was the
    // sharpest kind there is: the brush went into the document, and the gallery
    // being looked at did not show it — but *only* when the category already was
    // My Brushes, so switching away and back appeared to "fix" it. Costs one
    // list comparison per sync, which is what `setBrushes`' unchanged-list guard
    // is there for.
    rebuildBrushGallery();

    // ------------------------------------------------------- animation (§I) ---

    const Doc::Document &anim = m_editor->doc();
    for (const QString &panel : {QStringLiteral("Frames"), QStringLiteral("Storyboard")}) {
        if (!m_wired.contains(panel))
            continue;
        const QString stripLabel = panel == QLatin1String("Frames")
                ? QStringLiteral("Frame strip")
                : QStringLiteral("Keyframe strip");
        if (auto *s = qobject_cast<FrameStrip *>(control(panel, stripLabel)))
            s->setDocument(anim);
        if (auto *box = qobject_cast<QSpinBox *>(control(panel, QStringLiteral("Duration")))) {
            const int ms = anim.page() ? anim.page()->duration : anim.anim.defaultDuration;
            if (box->value() != ms)
                box->setValue(ms);
        }
        if (auto *b = qobject_cast<QAbstractButton *>(
                    control(panel, QStringLiteral("Onion Skinning")))) {
            b->setChecked(anim.anim.onionSkin);
        }
        if (auto *b = qobject_cast<QAbstractButton *>(control(panel, QStringLiteral("Tween")))) {
            b->setChecked(m_editor->selectionTweens());
            b->setEnabled(!m_editor->selection().isEmpty());
        }
        // The key time's ceiling is this keyframe's own duration, and Remove
        // Key only offers itself where there is a key to remove — the strip
        // shows the keyframes and nothing else would say where the keys are.
        if (auto *box = qobject_cast<QSpinBox *>(control(panel, QStringLiteral("Key time")))) {
            const int span = anim.page() ? qBound(10, anim.page()->duration, 60000) : 0;
            box->setMaximum(qMax(0, span - 1));
            if (box->value() != m_keyTime)
                box->setValue(m_keyTime);
            m_keyTime = box->value();
            const QVector<int> keys = m_editor->selectionKeyTimes();
            QStringList at;
            for (int ms : keys)
                at << tr("%1 ms").arg(ms);
            box->setToolTip(keys.isEmpty()
                                    ? tr("Key time — this object has no keys of its own")
                                    : tr("Key time — keyed at %1").arg(at.join(", ")));
            if (auto *b = qobject_cast<QAbstractButton *>(
                        control(panel, QStringLiteral("Key Object / Remove Key"),
                                QStringLiteral("Remove Key"))))
                b->setEnabled(keys.contains(m_keyTime));
        }
        // §10.3: the total is shown on the strip rather than being a number
        // nobody can see — it is a `label`, so it is the one control here that
        // only ever reads.
        if (auto *total = qobject_cast<QLabel *>(
                    control(panel, QStringLiteral("Total duration")))) {
            claim(panel, QStringLiteral("Total duration"));
            total->setText(tr("%1 ms over %2")
                                   .arg(Anim::totalDuration(anim))
                                   .arg(tr("%n keyframe(s)", nullptr, anim.pages.size())));
        }
    }

    if (m_wired.contains(QStringLiteral("Easing"))) {
        const QString easing = QStringLiteral("Easing");
        const Doc::Easing e = m_editor->selectionEasing(m_easingAttribute);
        if (auto *curve = qobject_cast<EasingCurve *>(
                    control(easing, QStringLiteral("Envelope"))))
            curve->setEasing(e);
        if (auto *box = qobject_cast<QComboBox *>(control(easing, QStringLiteral("Preset")))) {
            const int at = box->findText(e.preset);
            if (at >= 0 && box->currentIndex() != at)
                box->setCurrentIndex(at);
        }
        if (auto *box = qobject_cast<QComboBox *>(control(easing, QStringLiteral("Attribute")))) {
            const int at = box->findText(m_easingAttribute);
            if (at >= 0 && box->currentIndex() != at)
                box->setCurrentIndex(at);
        }
    }

    if (m_wired.contains(QStringLiteral("Actions"))) {
        if (auto *edit = qobject_cast<QLineEdit *>(
                    control(QStringLiteral("Actions"), QStringLiteral("Parameter")))) {
            const QVector<Doc::Action> actions = m_editor->selectionActions();
            edit->setPlaceholderText(actions.isEmpty()
                                             ? tr("URL or marker")
                                             : tr("%n action(s) on this object", nullptr,
                                                  actions.size()));
        }
    }

    if (m_wired.contains(QStringLiteral("Slides"))) {
        const QString slides = QStringLiteral("Slides");
        if (auto *s = qobject_cast<FrameStrip *>(control(slides, QStringLiteral("Slide strip"))))
            s->setDocument(anim);
        const Doc::Slide *slide = m_editor->activeSlide();
        if (auto *box = qobject_cast<QComboBox *>(control(slides, QStringLiteral("Transition")))) {
            const int at = slide ? box->findText(slide->transition) : -1;
            if (at >= 0 && box->currentIndex() != at)
                box->setCurrentIndex(at);
            box->setEnabled(slide);
        }
        if (auto *box = qobject_cast<QSpinBox *>(control(slides, QStringLiteral("Hold")))) {
            if (slide && box->value() != slide->holdMs)
                box->setValue(slide->holdMs);
            box->setEnabled(slide);
        }
        if (auto *box = qobject_cast<QComboBox *>(control(slides, QStringLiteral("Reveal")))) {
            const int at = slide ? box->findText(slide->reveal) : -1;
            if (at >= 0 && box->currentIndex() != at)
                box->setCurrentIndex(at);
            box->setEnabled(slide);
        }
    }

    m_syncing = false;
}
