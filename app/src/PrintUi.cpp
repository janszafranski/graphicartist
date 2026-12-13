#include "PrintUi.h"

#include "IconLoader.h"
#include "Tokens.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

namespace Print {
const char *const kToFile = "Print to File (PDF)";

QStringList printerNames()
{
    QStringList names = QPrinterInfo::availablePrinterNames();
    // Always last, always there: a machine with no printer configured — a
    // build server, this one — can still produce the job, and the job it
    // produces is laid out by exactly the same code.
    names << QString::fromLatin1(kToFile);
    return names;
}
} // namespace Print

namespace {

constexpr qreal kPxPerMm = 96.0 / 25.4;

QString impositionName(Print::Imposition m)
{
    switch (m) {
    case Print::Imposition::NUp:
        return QStringLiteral("N-up");
    case Print::Imposition::Booklet:
        return QStringLiteral("Booklet");
    case Print::Imposition::Fold:
        return QStringLiteral("Quarter fold");
    case Print::Imposition::None:
        break;
    }
    return QStringLiteral("None");
}

QStringList impositionNames()
{
    return {impositionName(Print::Imposition::None), impositionName(Print::Imposition::NUp),
            impositionName(Print::Imposition::Booklet), impositionName(Print::Imposition::Fold)};
}

QComboBox *drop(const QStringList &items, const QString &specLabel)
{
    auto *box = new QComboBox;
    box->addItems(items);
    box->setProperty("specLabel", specLabel);
    return box;
}

QDoubleSpinBox *spin(qreal min, qreal max, qreal value, const QString &suffix,
                     const QString &specLabel)
{
    auto *s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setDecimals(1);
    s->setSuffix(suffix);
    s->setProperty("specLabel", specLabel);
    return s;
}

} // namespace

// ------------------------------------------------------------- sheet view ---

SheetView::SheetView(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(220, 300);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void SheetView::setJob(const Doc::Document *d, const Print::Options &o,
                       const QVector<int> &selection)
{
    m_doc = d;
    m_options = o;
    m_selection = selection;
    m_cached = -1;
    update();
}

void SheetView::setSheets(const QVector<Print::Sheet> &sheets)
{
    m_sheets = sheets;
    m_index = qBound(0, m_index, qMax(0, sheets.size() - 1));
    m_cached = -1;
    update();
    emit sheetChanged(m_index);
}

void SheetView::showSheet(int index)
{
    if (m_sheets.isEmpty())
        return;
    const int at = qBound(0, index, m_sheets.size() - 1);
    if (at == m_index)
        return;
    m_index = at;
    m_cached = -1;
    update();
    emit sheetChanged(m_index);
}

QString SheetView::sheetLabel() const
{
    if (m_sheets.isEmpty())
        return QStringLiteral("nothing to print");
    return m_sheets.at(m_index).label;
}

void SheetView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
    if (!m_doc || m_sheets.isEmpty() || m_options.sheet.isEmpty())
        return;

    // The sheet is drawn at the size it will be looked at, not at 300dpi and
    // scaled down: the preview's job is "where will it land", and rendering it
    // at view resolution keeps a 20-sheet booklet responsive.
    const QRect box = rect().adjusted(12, 12, -12, -12);
    const qreal k = qMin(box.width() / m_options.sheet.width(),
                         box.height() / m_options.sheet.height());
    if (k <= 0)
        return;
    const QSize size(qMax(1, int(m_options.sheet.width() * k)),
                     qMax(1, int(m_options.sheet.height() * k)));
    const QRect where(box.x() + (box.width() - size.width()) / 2,
                      box.y() + (box.height() - size.height()) / 2, size.width(), size.height());

    if (m_cached != m_index || m_cache.size() != size) {
        m_cache = Print::renderSheet(*m_doc, m_sheets.at(m_index), m_options, k * 96.0,
                                     m_selection);
        m_cached = m_index;
    }
    p.drawImage(where, m_cache);

    p.setPen(QPen(Tokens::colour(QStringLiteral("border")), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(where.adjusted(0, 0, -1, -1));

    // The printable area, dashed — the Margins toolbar has to show what it is
    // doing, and the margin is otherwise invisible on a white sheet.
    const QRectF area = Print::printable(m_options);
    QPen dash(Tokens::colour(QStringLiteral("accent")), 1, Qt::DashLine);
    p.setPen(dash);
    p.drawRect(QRectF(where.x() + area.x() * k, where.y() + area.y() * k, area.width() * k,
                      area.height() * k));

    // And where each page lands. Chrome, not ink: a blank page on a white sheet
    // is otherwise invisible, so an imposition would have nothing to show for
    // itself until there happened to be artwork on both halves.
    p.setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
    for (const Print::Placement &pl : m_sheets.at(m_index).places) {
        if (pl.page < 0 || pl.rect.isEmpty())
            continue;
        const QRectF r(where.x() + pl.rect.x() * k, where.y() + pl.rect.y() * k,
                       pl.rect.width() * k, pl.rect.height() * k);
        if (qFuzzyIsNull(pl.rotation)) {
            p.drawRect(r);
        } else {
            // A turned placement's outline is turned with it.
            p.save();
            p.translate(r.center());
            p.rotate(-pl.rotation);
            p.translate(-r.center());
            p.drawRect(r);
            p.restore();
        }
    }
}

// ----------------------------------------------------------- options form ---

PrintOptionsForm::PrintOptionsForm(QWidget *parent) : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(8);

    auto *top = new QFormLayout;
    top->setSpacing(6);
    outer->addLayout(top);

    // In the enum's own order, so the combo's index *is* the Range value and
    // nothing has to map between them — which is also why Range::Overlay was
    // appended to the enum rather than inserted.
    m_range = drop({QStringLiteral("Entire Drawing"), QStringLiteral("Current Page"),
                    QStringLiteral("Pages"), QStringLiteral("Current Selection"),
                    QStringLiteral("Overlay Area")},
                   QStringLiteral("Range"));
    m_pages = new QLineEdit;
    m_pages->setPlaceholderText(QStringLiteral("1,3,5 or 2-5"));
    m_pages->setProperty("specLabel", QStringLiteral("Pages"));
    auto *rangeRow = new QHBoxLayout;
    rangeRow->addWidget(m_range, 1);
    rangeRow->addWidget(m_pages, 1);
    top->addRow(tr("Range"), rangeRow);

    m_include = drop({QStringLiteral("All Sheets"), QStringLiteral("Odd Sheets"),
                      QStringLiteral("Even Sheets")},
                     QStringLiteral("Include"));
    m_reverse = new QCheckBox(tr("Reverse order"));
    m_reverse->setProperty("specLabel", QStringLiteral("Reverse"));
    auto *includeRow = new QHBoxLayout;
    includeRow->addWidget(m_include, 1);
    includeRow->addWidget(m_reverse);
    top->addRow(tr("Include"), includeRow);

    m_scale = spin(1, 1000, 100, QStringLiteral(" %"), QStringLiteral("Scale"));
    m_fit = drop({QStringLiteral("Scale"), QStringLiteral("Shrink to Fit"),
                  QStringLiteral("Scale to Fit")},
                 QStringLiteral("Fit"));
    auto *scaleRow = new QHBoxLayout;
    scaleRow->addWidget(m_scale, 1);
    scaleRow->addWidget(m_fit, 1);
    top->addRow(tr("Scale"), scaleRow);

    m_autoRotate = new QCheckBox(tr("Auto Rotate"));
    m_autoRotate->setChecked(true);
    m_autoRotate->setProperty("specLabel", QStringLiteral("Auto Rotate"));
    top->addRow(QString(), m_autoRotate);

    // ---------------------------------------------------- more options ---
    m_more = new QGroupBox(tr("More Options"));
    auto *more = new QFormLayout(m_more);
    more->setSpacing(6);
    outer->addWidget(m_more);

    m_imposition = drop(impositionNames(), QStringLiteral("Imposition Mode"));
    more->addRow(tr("Layout"), m_imposition);

    m_rows = new QSpinBox;
    m_rows->setRange(1, 8);
    m_rows->setProperty("specLabel", QStringLiteral("Rows"));
    m_columns = new QSpinBox;
    m_columns->setRange(1, 8);
    m_columns->setValue(2);
    m_columns->setProperty("specLabel", QStringLiteral("Columns"));
    auto *grid = new QHBoxLayout;
    grid->addWidget(new QLabel(tr("rows")));
    grid->addWidget(m_rows);
    grid->addWidget(new QLabel(tr("columns")));
    grid->addWidget(m_columns);
    grid->addStretch(1);
    more->addRow(tr("N-up grid"), grid);

    m_marks = new QCheckBox(tr("Page marks"));
    m_marks->setProperty("specLabel", QStringLiteral("Page Marks"));
    more->addRow(QString(), m_marks);

    m_separations = new QCheckBox(tr("Separations (C, M, Y, K plates)"));
    m_separations->setProperty("specLabel", QStringLiteral("Separations"));
    more->addRow(QString(), m_separations);

    m_tile = new QCheckBox(tr("Tile across sheets"));
    m_tile->setProperty("specLabel", QStringLiteral("Tile"));
    m_overlap = spin(0, 100, 10, QStringLiteral(" mm"), QStringLiteral("Overlap"));
    auto *tileRow = new QHBoxLayout;
    tileRow->addWidget(m_tile);
    tileRow->addWidget(m_overlap);
    tileRow->addStretch(1);
    more->addRow(QString(), tileRow);

    m_more->setVisible(false);

    const auto notify = [this] {
        if (m_loading)
            return;
        syncEnabled();
        emit changed();
    };
    connect(m_range, &QComboBox::currentIndexChanged, this, notify);
    connect(m_pages, &QLineEdit::textChanged, this, notify);
    connect(m_include, &QComboBox::currentIndexChanged, this, notify);
    connect(m_reverse, &QCheckBox::toggled, this, notify);
    connect(m_scale, &QDoubleSpinBox::valueChanged, this, notify);
    connect(m_fit, &QComboBox::currentIndexChanged, this, notify);
    connect(m_autoRotate, &QCheckBox::toggled, this, notify);
    connect(m_imposition, &QComboBox::currentIndexChanged, this, notify);
    connect(m_rows, &QSpinBox::valueChanged, this, notify);
    connect(m_columns, &QSpinBox::valueChanged, this, notify);
    connect(m_marks, &QCheckBox::toggled, this, notify);
    connect(m_separations, &QCheckBox::toggled, this, notify);
    connect(m_tile, &QCheckBox::toggled, this, notify);
    connect(m_overlap, &QDoubleSpinBox::valueChanged, this, notify);
    syncEnabled();
}

void PrintOptionsForm::syncEnabled()
{
    m_pages->setEnabled(m_range->currentIndex() == int(Print::Range::Pages));
    m_scale->setEnabled(m_fit->currentIndex() == int(Print::Scaling::Percent));
    const bool nup = m_imposition->currentIndex() == int(Print::Imposition::NUp);
    m_rows->setEnabled(nup);
    m_columns->setEnabled(nup);
    // Tiling and an imposition are two answers to "what goes on one sheet", so
    // only one of them can be in charge.
    const bool plain = m_imposition->currentIndex() == int(Print::Imposition::None);
    m_tile->setEnabled(plain);
    m_overlap->setEnabled(plain && m_tile->isChecked());
}

void PrintOptionsForm::setOptions(const Print::Options &o)
{
    // One changed() for the whole load rather than fourteen, each of which
    // would relay a booklet and render a sheet.
    m_loading = true;
    m_range->setCurrentIndex(int(o.range));
    m_pages->setText(o.pages);
    m_include->setCurrentIndex(int(o.include));
    m_reverse->setChecked(o.reverse);
    m_scale->setValue(o.scale);
    m_fit->setCurrentIndex(int(o.scaling));
    m_autoRotate->setChecked(o.autoRotate);
    m_imposition->setCurrentIndex(int(o.imposition));
    m_rows->setValue(qMax(1, o.rows));
    m_columns->setValue(qMax(1, o.columns));
    m_marks->setChecked(o.pageMarks);
    m_separations->setChecked(o.plates.size() > 1);
    m_tile->setChecked(o.tile);
    m_overlap->setValue(o.tileOverlap / kPxPerMm);
    m_loading = false;
    syncEnabled();
    emit changed();
}

Print::Options PrintOptionsForm::options() const
{
    Print::Options o;
    o.range = Print::Range(m_range->currentIndex());
    o.pages = m_pages->text();
    o.include = Print::Include(m_include->currentIndex());
    o.reverse = m_reverse->isChecked();
    o.scaling = Print::Scaling(m_fit->currentIndex());
    o.scale = m_scale->value();
    o.autoRotate = m_autoRotate->isChecked();
    o.imposition = Print::Imposition(m_imposition->currentIndex());
    o.rows = m_rows->value();
    o.columns = m_columns->value();
    o.pageMarks = m_marks->isChecked();
    o.plates = m_separations->isChecked()
            ? QVector<Print::Plate>{Print::Plate::Cyan, Print::Plate::Magenta,
                                    Print::Plate::Yellow, Print::Plate::Black}
            : QVector<Print::Plate>{Print::Plate::Composite};
    o.tile = m_tile->isChecked() && o.imposition == Print::Imposition::None;
    o.tileOverlap = m_overlap->value() * kPxPerMm;
    return o;
}

void PrintOptionsForm::setHasSelection(bool has)
{
    m_hasSelection = has;
    // g. 160: Current Selection "appears in the Range drop-down list after
    // selection". Disabled rather than removed, so the index and the enum stay
    // the same number and nothing has to map between them.
    if (auto *model = m_range->model())
        model->setData(model->index(int(Print::Range::CurrentSelection), 0),
                       has ? QVariant() : QVariant(0), Qt::UserRole - 1);
    if (!has && m_range->currentIndex() == int(Print::Range::CurrentSelection))
        m_range->setCurrentIndex(int(Print::Range::EntireDrawing));
}

void PrintOptionsForm::setMoreVisible(bool on)
{
    m_more->setVisible(on);
}

bool PrintOptionsForm::moreVisible() const
{
    return m_more->isVisible();
}

// ----------------------------------------------------------- print dialog ---

PrintDialog::PrintDialog(const Doc::Document *d, const Print::Options &o,
                         const QVector<int> &selection, QWidget *parent)
    : QDialog(parent), m_doc(d), m_selection(selection)
{
    setWindowTitle(tr("Print"));
    setModal(true);
    setMinimumSize(720, 480);

    auto *outer = new QHBoxLayout(this);
    auto *left = new QVBoxLayout;
    outer->addLayout(left, 1);

    auto *printerRow = new QFormLayout;
    m_printer = drop(Print::printerNames(), QStringLiteral("Printer"));
    printerRow->addRow(tr("Printer"), m_printer);
    m_copies = new QSpinBox;
    m_copies->setRange(1, 999);
    m_copies->setValue(qMax(1, o.copies));
    m_copies->setProperty("specLabel", QStringLiteral("Copies"));
    m_collate = new QCheckBox(tr("Collate"));
    m_collate->setChecked(o.collate);
    m_collate->setProperty("specLabel", QStringLiteral("Collate"));
    auto *copiesRow = new QHBoxLayout;
    copiesRow->addWidget(m_copies);
    copiesRow->addWidget(m_collate);
    copiesRow->addStretch(1);
    printerRow->addRow(tr("Copies"), copiesRow);
    left->addLayout(printerRow);

    m_form = new PrintOptionsForm;
    m_form->setOptions(o);
    m_form->setHasSelection(!selection.isEmpty());
    left->addWidget(m_form);
    left->addStretch(1);

    auto *more = new QPushButton(tr("More Options"));
    more->setCheckable(true);
    connect(more, &QPushButton::toggled, m_form, &PrintOptionsForm::setMoreVisible);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(more, QDialogButtonBox::ActionRole);
    auto *print = buttons->addButton(tr("Print"), QDialogButtonBox::AcceptRole);
    print->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    left->addWidget(buttons);

    // g. 159's "navigable live Preview window".
    auto *right = new QVBoxLayout;
    outer->addLayout(right, 1);
    m_preview = new SheetView;
    right->addWidget(m_preview, 1);
    m_sheetLabel = new QLabel;
    m_sheetLabel->setAlignment(Qt::AlignCenter);
    auto *nav = new QHBoxLayout;
    auto *prev = new QToolButton;
    prev->setText(QStringLiteral("‹"));
    auto *next = new QToolButton;
    next->setText(QStringLiteral("›"));
    connect(prev, &QToolButton::clicked, this,
            [this] { m_preview->showSheet(m_preview->sheetIndex() - 1); });
    connect(next, &QToolButton::clicked, this,
            [this] { m_preview->showSheet(m_preview->sheetIndex() + 1); });
    nav->addStretch(1);
    nav->addWidget(prev);
    nav->addWidget(m_sheetLabel, 1);
    nav->addWidget(next);
    nav->addStretch(1);
    right->addLayout(nav);

    connect(m_form, &PrintOptionsForm::changed, this, &PrintDialog::refresh);
    connect(m_copies, &QSpinBox::valueChanged, this, &PrintDialog::refresh);
    connect(m_collate, &QCheckBox::toggled, this, &PrintDialog::refresh);
    connect(m_preview, &SheetView::sheetChanged, this,
            [this] { m_sheetLabel->setText(m_preview->sheetLabel()); });
    refresh();
}

void PrintDialog::refresh()
{
    if (!m_doc)
        return;
    const Print::Options o = options();
    m_preview->setJob(m_doc, o, o.range == Print::Range::CurrentSelection ? m_selection
                                                                         : QVector<int>{});
    m_preview->setSheets(Print::sheetsForRange(*m_doc, o, m_selection));
    m_sheetLabel->setText(m_preview->sheetLabel());
}

Print::Options PrintDialog::options() const
{
    Print::Options o = m_form->options();
    o.copies = m_copies->value();
    o.collate = m_collate->isChecked();
    return o;
}

QString PrintDialog::printerName() const
{
    return m_printer->currentText();
}

void PrintDialog::setPrinterName(const QString &name)
{
    const int at = m_printer->findText(name);
    if (at >= 0)
        m_printer->setCurrentIndex(at);
}

// ----------------------------------------------------- publish pdf dialog ---

PublishPdfDialog::PublishPdfDialog(const Doc::Document *d, const Print::Options &o,
                                   const QVector<int> &selection, QWidget *parent)
    : QDialog(parent), m_doc(d), m_selection(selection)
{
    setWindowTitle(tr("Publish PDF"));
    setModal(true);
    setMinimumSize(720, 480);

    auto *outer = new QHBoxLayout(this);
    auto *left = new QVBoxLayout;
    outer->addLayout(left, 1);

    QStringList names;
    for (const Print::Profile &p : Print::profiles())
        names << p.name;
    auto *head = new QFormLayout;
    m_profileBox = drop(names, QStringLiteral("Profile"));
    head->addRow(tr("Profile"), m_profileBox);
    m_compatibility = new QLabel;
    head->addRow(tr("Compatibility"), m_compatibility);
    left->addLayout(head);

    // g. 162: "the dialog updates with the selected profile's new settings" —
    // and says what they are, because "PDF/X-1a" on its own is a promise this
    // build cannot keep in full (FORMATS §22.7).
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setObjectName(QStringLiteral("profileNote"));
    left->addWidget(m_note);

    m_form = new PrintOptionsForm;
    m_form->setOptions(o);
    m_form->setHasSelection(!selection.isEmpty());
    left->addWidget(m_form);
    left->addStretch(1);

    auto *more = new QPushButton(tr("More Options"));
    more->setCheckable(true);
    connect(more, &QPushButton::toggled, m_form, &PrintOptionsForm::setMoreVisible);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(more, QDialogButtonBox::ActionRole);
    auto *ok = buttons->addButton(tr("OK"), QDialogButtonBox::AcceptRole);
    ok->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    left->addWidget(buttons);

    auto *right = new QVBoxLayout;
    outer->addLayout(right, 1);
    m_preview = new SheetView;
    right->addWidget(m_preview, 1);
    m_sheetLabel = new QLabel;
    m_sheetLabel->setAlignment(Qt::AlignCenter);
    right->addWidget(m_sheetLabel);

    connect(m_profileBox, &QComboBox::currentIndexChanged, this, &PublishPdfDialog::refresh);
    connect(m_form, &PrintOptionsForm::changed, this, &PublishPdfDialog::refresh);
    connect(m_preview, &SheetView::sheetChanged, this,
            [this] { m_sheetLabel->setText(m_preview->sheetLabel()); });
    refresh();
}

void PublishPdfDialog::refresh()
{
    const Print::Profile p = profile();
    m_compatibility->setText(tr("PDF %1").arg(p.compatibility));
    m_note->setText(p.note);
    if (!m_doc)
        return;
    const Print::Options o = options();
    m_preview->setJob(m_doc, o, o.range == Print::Range::CurrentSelection ? m_selection
                                                                         : QVector<int>{});
    m_preview->setSheets(Print::sheetsForRange(*m_doc, o, m_selection));
    m_sheetLabel->setText(m_preview->sheetLabel());
}

Print::Options PublishPdfDialog::options() const
{
    // The preview shows what the profile will do, not what the form says on its
    // own: a PDF/X profile forces the marks on and flattens, and a preview that
    // hid that would be the one thing this dialog must not do.
    Print::Options o = m_form->options();
    const Print::Profile p = profile();
    o.pageMarks = o.pageMarks || p.marks;
    o.flattenTransparency = p.flatten;
    o.cmyk = p.cmyk;
    o.rasterDpi = p.rasterDpi;
    return o;
}

Print::Profile PublishPdfDialog::profile() const
{
    if (const Print::Profile *p = Print::profileByName(m_profileBox->currentText()))
        return *p;
    return Print::profiles().first();
}

void PublishPdfDialog::selectProfile(const QString &name)
{
    const int at = m_profileBox->findText(name);
    if (at >= 0)
        m_profileBox->setCurrentIndex(at);
}

QString PublishPdfDialog::profileNote() const
{
    return m_note->text();
}

// ---------------------------------------------------------- preview studio ---

PrintPreviewStudio::PrintPreviewStudio(const Doc::Document *d, const Print::Options &o,
                                       const QVector<int> &selection, QWidget *parent)
    : Studio(QStringLiteral("Print/PDF Preview"), parent), m_doc(d), m_selection(selection),
      m_options(o)
{
    m_preview = new SheetView;
    setWorkspace(m_preview);

    // §13 gives the studio a left tool column; the Preview's tools are its
    // navigation, which is what g. 157's "page navigation controls" are.
    QToolButton *prev = addTool(QStringLiteral("act-prev-page"), QStringLiteral("Previous Sheet"),
                                false);
    QToolButton *next = addTool(QStringLiteral("act-next-page"), QStringLiteral("Next Sheet"), false);
    connect(prev, &QToolButton::clicked, this, &PrintPreviewStudio::previousSheet);
    connect(next, &QToolButton::clicked, this, &PrintPreviewStudio::nextSheet);

    // ------------------------------------------------- Printer toolbar ---
    QBoxLayout *printer = addGroup(tr("Printer"));
    m_printer = new QComboBox;
    m_printer->addItems(Print::printerNames());
    m_printer->setProperty("specLabel", QStringLiteral("Printer"));
    printer->addWidget(m_printer);
    auto *print = new QPushButton(tr("Print"));
    print->setProperty("specLabel", QStringLiteral("Print"));
    auto *publish = new QPushButton(tr("Publish PDF"));
    publish->setProperty("specLabel", QStringLiteral("Publish PDF"));
    printer->addWidget(print);
    printer->addWidget(publish);
    // g. 157: "settings are carried over from Preview mode" — the studio
    // closes and hands the window which dialog to open, rather than opening a
    // second modal on top of itself.
    connect(print, &QPushButton::clicked, this, [this] {
        m_next = Next::Print;
        accept();
    });
    connect(publish, &QPushButton::clicked, this, [this] {
        m_next = Next::Publish;
        accept();
    });

    // ------------------------------------------------- Margins toolbar ---
    QBoxLayout *margins = addGroup(tr("Margins"));
    static const char *const sides[] = {"Left", "Top", "Right", "Bottom"};
    const qreal start[] = {o.margins.left, o.margins.top, o.margins.right, o.margins.bottom};
    for (int i = 0; i < 4; ++i) {
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(QLatin1String(sides[i])));
        m_margin[i] = spin(0, 100, start[i] / kPxPerMm, QStringLiteral(" mm"),
                           QLatin1String(sides[i]));
        row->addWidget(m_margin[i], 1);
        margins->addLayout(row);
        connect(m_margin[i], &QDoubleSpinBox::valueChanged, this, [this] {
            m_options.margins = Doc::Margins{m_margin[0]->value() * kPxPerMm,
                                             m_margin[1]->value() * kPxPerMm,
                                             m_margin[2]->value() * kPxPerMm,
                                             m_margin[3]->value() * kPxPerMm};
            relayout();
        });
    }

    // ---------------------------------------------- Imposition toolbar ---
    QBoxLayout *imp = addGroup(tr("Imposition"));
    m_imposition = new QComboBox;
    m_imposition->addItems(impositionNames());
    m_imposition->setProperty("specLabel", QStringLiteral("Imposition Mode"));
    m_imposition->setCurrentIndex(int(o.imposition));
    imp->addWidget(m_imposition);
    auto *grid = new QHBoxLayout;
    m_rows = new QSpinBox;
    m_rows->setRange(1, 8);
    m_rows->setValue(qMax(1, o.rows));
    m_rows->setProperty("specLabel", QStringLiteral("Rows"));
    m_columns = new QSpinBox;
    m_columns->setRange(1, 8);
    m_columns->setValue(qMax(1, o.columns));
    m_columns->setProperty("specLabel", QStringLiteral("Columns"));
    grid->addWidget(new QLabel(tr("rows")));
    grid->addWidget(m_rows);
    grid->addWidget(new QLabel(tr("cols")));
    grid->addWidget(m_columns);
    imp->addLayout(grid);
    m_marks = new QCheckBox(tr("Page marks"));
    m_marks->setChecked(o.pageMarks);
    m_marks->setProperty("specLabel", QStringLiteral("Page Marks"));
    imp->addWidget(m_marks);

    const auto fromControls = [this] {
        m_options.imposition = Print::Imposition(m_imposition->currentIndex());
        m_options.rows = m_rows->value();
        m_options.columns = m_columns->value();
        m_options.pageMarks = m_marks->isChecked();
        relayout();
    };
    connect(m_imposition, &QComboBox::currentIndexChanged, this, fromControls);
    connect(m_rows, &QSpinBox::valueChanged, this, fromControls);
    connect(m_columns, &QSpinBox::valueChanged, this, fromControls);
    connect(m_marks, &QCheckBox::toggled, this, fromControls);

    // g. 158: the way out of Preview is Close Preview, and there is nothing to
    // cancel — the studio changes no document.
    if (QDialogButtonBox *footer = footerButtons()) {
        if (QPushButton *ok = footer->button(QDialogButtonBox::Ok))
            ok->setText(tr("Close Preview"));
        if (QPushButton *cancel = footer->button(QDialogButtonBox::Cancel))
            cancel->hide();
    }

    m_sheetLabel = footerNote();
    connect(m_preview, &SheetView::sheetChanged, this, [this] {
        if (m_sheetLabel)
            m_sheetLabel->setText(m_preview->sheetLabel());
    });
    relayout();
}

void PrintPreviewStudio::relayout()
{
    if (!m_doc)
        return;
    m_preview->setJob(m_doc, m_options,
                      m_options.range == Print::Range::CurrentSelection ? m_selection
                                                                        : QVector<int>{});
    m_preview->setSheets(Print::sheetsForRange(*m_doc, m_options, m_selection));
    if (m_sheetLabel)
        m_sheetLabel->setText(m_preview->sheetLabel());
}

QString PrintPreviewStudio::printerName() const
{
    return m_printer->currentText();
}

int PrintPreviewStudio::sheetCount() const
{
    return m_preview->sheetCount();
}

void PrintPreviewStudio::setImposition(Print::Imposition mode)
{
    m_imposition->setCurrentIndex(int(mode));
}

void PrintPreviewStudio::setPageMarks(bool on)
{
    m_marks->setChecked(on);
}

void PrintPreviewStudio::setMargins(const Doc::Margins &m)
{
    const qreal mm[] = {m.left, m.top, m.right, m.bottom};
    for (int i = 0; i < 4; ++i)
        m_margin[i]->setValue(mm[i] / kPxPerMm);
}

void PrintPreviewStudio::nextSheet()
{
    m_preview->showSheet(m_preview->sheetIndex() + 1);
}

void PrintPreviewStudio::previousSheet()
{
    m_preview->showSheet(m_preview->sheetIndex() - 1);
}
