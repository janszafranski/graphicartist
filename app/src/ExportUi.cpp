#include "ExportUi.h"

#include "Tokens.h"
#include "io/Eps.h"
#include "io/Gif.h"
#include "io/Svg.h"

#include <QBuffer>
#include <QDir>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryFile>
#include <QTimer>
#include <QVBoxLayout>

using PictureExport::Area;
using PictureExport::Format;

namespace {

// The drop-down's order is the writer's own list, so a format added there is in
// this dialog without anyone editing it (§23.1).
const QVector<Format> &kFormats = PictureExport::formats();

QString readable(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("measuring…");
    if (bytes < 1024)
        return QStringLiteral("%1 bytes").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 kB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

/** The bytes the chosen format would actually produce, encoded in memory. */
qint64 encodedSize(const Doc::Document &d, const QVector<int> &selection,
                   const PictureExport::Options &o)
{
    if (o.format == Format::Svg) {
        return Svg::write(d, nullptr).size();
    }
    if (o.format == Format::Eps) {
        return Eps::write(d, PictureExport::areaRect(d, selection, o), nullptr).size();
    }
    const QImage img = PictureExport::render(d, selection, o);
    if (img.isNull())
        return -1;
    if (o.format == Format::Gif)
        return Gif::encode({{img.convertToFormat(QImage::Format_RGB32), 0}}, false).size();
    if (o.format == Format::Pdf) {
        // The export writes to a path, so the measurement writes to a path —
        // a temporary one. The figure is then the file, not a guess at it,
        // which is the whole point of showing it.
        QTemporaryFile probe(QDir::tempPath() + QStringLiteral("/export-XXXXXX.pdf"));
        if (!probe.open())
            return -1;
        probe.close();
        const PictureExport::Result r =
                PictureExport::write(probe.fileName(), d, selection, o);
        return r.ok ? r.bytes : -1;
    }

    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    QImage out = img;
    if (!PictureExport::hasAlpha(o.format))
        out = img.convertToFormat(QImage::Format_RGB32);
    const QByteArray name = PictureExport::formatName(o.format).toLatin1();
    if (!out.save(&buffer, name.constData(), o.format == Format::Jpeg ? o.quality : -1))
        return -1;
    return buffer.data().size();
}

} // namespace

ExportPictureDialog::ExportPictureDialog(const Doc::Document *d, const QVector<int> &selection,
                                         const PictureExport::Options &o, QWidget *parent)
    : QDialog(parent), m_doc(d), m_selection(selection)
{
    setWindowTitle(tr("Export as Picture"));
    setModal(true);
    setMinimumSize(700, 460);

    auto *outer = new QHBoxLayout(this);
    auto *left = new QVBoxLayout;
    outer->addLayout(left, 1);

    // --------------------------------------------------- Export Area ---
    auto *areaBox = new QGroupBox(tr("Export Area"));
    auto *area = new QFormLayout(areaBox);
    m_area = new QComboBox;
    m_area->addItems({tr("Page"), tr("All Pages"), tr("Selected Objects"), tr("Selected Area")});
    m_area->setProperty("specLabel", QStringLiteral("Area"));
    area->addRow(tr("Export"), m_area);

    m_width = new QSpinBox;
    m_width->setRange(1, 20000);
    m_width->setProperty("specLabel", QStringLiteral("Width"));
    m_height = new QSpinBox;
    m_height->setRange(1, 20000);
    m_height->setProperty("specLabel", QStringLiteral("Height"));
    auto *size = new QHBoxLayout;
    size->addWidget(m_width);
    size->addWidget(new QLabel(QStringLiteral("×")));
    size->addWidget(m_height);
    size->addWidget(new QLabel(tr("px")));
    size->addStretch(1);
    area->addRow(tr("Size"), size);

    m_dpi = new QDoubleSpinBox;
    m_dpi->setRange(PictureExport::kMinDpi, PictureExport::kMaxDpi);
    m_dpi->setDecimals(0);
    m_dpi->setSuffix(QStringLiteral(" dpi"));
    m_dpi->setProperty("specLabel", QStringLiteral("dpi"));
    area->addRow(tr("Resolution"), m_dpi);
    left->addWidget(areaBox);

    // ---------------------------------------------------- Properties ---
    auto *propsBox = new QGroupBox(tr("Properties"));
    auto *props = new QFormLayout(propsBox);
    m_format = new QComboBox;
    for (Format f : kFormats)
        m_format->addItem(PictureExport::formatName(f));
    m_format->setProperty("specLabel", QStringLiteral("Format"));
    props->addRow(tr("Format"), m_format);

    m_transparent = new QCheckBox(tr("Transparent background"));
    m_transparent->setProperty("specLabel", QStringLiteral("Transparent"));
    props->addRow(QString(), m_transparent);

    m_quality = new QSlider(Qt::Horizontal);
    m_quality->setRange(10, 100);
    m_quality->setProperty("specLabel", QStringLiteral("Quality"));
    m_qualityValue = new QLabel;
    auto *quality = new QHBoxLayout;
    quality->addWidget(m_quality, 1);
    quality->addWidget(m_qualityValue);
    props->addRow(tr("Quality"), quality);
    left->addWidget(propsBox);
    left->addStretch(1);

    auto *buttons = new QDialogButtonBox;
    auto *exportIt = buttons->addButton(tr("Export"), QDialogButtonBox::AcceptRole);
    exportIt->setDefault(true);
    buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    left->addWidget(buttons);

    // ------------------------------------------------------ preview ---
    auto *right = new QVBoxLayout;
    outer->addLayout(right, 1);
    m_preview = new QLabel;
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setMinimumSize(260, 320);
    m_preview->setStyleSheet(
            QStringLiteral("background: %1;")
                    .arg(Tokens::colour(QStringLiteral("surface-sunken")).name()));
    right->addWidget(m_preview, 1);
    m_summary = new QLabel;
    m_summary->setAlignment(Qt::AlignCenter);
    m_summary->setWordWrap(true);
    right->addWidget(m_summary);

    // Encoding on every keystroke of a dpi field would be unusable, so the
    // measurement is debounced — and taken for real when it does run.
    m_measure = new QTimer(this);
    m_measure->setSingleShot(true);
    m_measure->setInterval(250);
    connect(m_measure, &QTimer::timeout, this, &ExportPictureDialog::measureNow);

    const auto changed = [this] {
        if (m_loading)
            return;
        formatChanged();
        scheduleMeasure();
    };
    connect(m_area, &QComboBox::currentIndexChanged, this, [this, changed] {
        // A new area has a new natural size, so the fields follow it rather
        // than holding the last area's pixel count.
        if (!m_loading) {
            PictureExport::Options o = options();
            o.pixelSize = QSize();
            const QRectF r = PictureExport::areaRect(*m_doc, m_selection, o);
            if (r.isValid() && !r.isEmpty()) {
                const QSignalBlocker b1(m_width), b2(m_height);
                m_width->setValue(qMax(1, qRound(r.width() * o.dpi / 96.0)));
                m_height->setValue(qMax(1, qRound(r.height() * o.dpi / 96.0)));
            }
        }
        changed();
    });
    connect(m_format, &QComboBox::currentIndexChanged, this, changed);
    connect(m_transparent, &QCheckBox::toggled, this, changed);
    connect(m_quality, &QSlider::valueChanged, this, changed);
    connect(m_dpi, &QDoubleSpinBox::valueChanged, this, [this, changed] {
        if (!m_loading) {
            // The dpi and the pixel size are two views of one number; moving
            // one moves the other rather than the two disagreeing.
            PictureExport::Options o = options();
            o.pixelSize = QSize();
            const QRectF r = PictureExport::areaRect(*m_doc, m_selection, o);
            if (r.isValid() && !r.isEmpty()) {
                const QSignalBlocker b1(m_width), b2(m_height);
                m_width->setValue(qMax(1, qRound(r.width() * m_dpi->value() / 96.0)));
                m_height->setValue(qMax(1, qRound(r.height() * m_dpi->value() / 96.0)));
            }
        }
        changed();
    });
    connect(m_width, &QSpinBox::valueChanged, this, [this, changed](int w) {
        if (!m_loading) {
            PictureExport::Options o = options();
            o.pixelSize = QSize();
            const QRectF r = PictureExport::areaRect(*m_doc, m_selection, o);
            if (r.isValid() && !r.isEmpty()) {
                const QSignalBlocker b1(m_height), b2(m_dpi);
                m_height->setValue(qMax(1, qRound(w * r.height() / r.width())));
                m_dpi->setValue(qRound(96.0 * w / r.width()));
            }
        }
        changed();
    });
    connect(m_height, &QSpinBox::valueChanged, this, changed);

    setOptions(o);
    measureNow();
}

void ExportPictureDialog::formatChanged()
{
    const Format f = kFormats.value(m_format->currentIndex(), Format::Png);
    const bool vector = PictureExport::isVector(f);
    m_transparent->setEnabled(PictureExport::hasAlpha(f) && !vector);
    m_quality->setEnabled(f == Format::Jpeg);
    m_qualityValue->setText(f == Format::Jpeg ? QString::number(m_quality->value())
                                              : QStringLiteral("—"));
    // A vector format has no resolution, so the size fields stop claiming one.
    m_dpi->setEnabled(!vector);
    m_width->setEnabled(!vector);
    m_height->setEnabled(!vector);
}

void ExportPictureDialog::scheduleMeasure()
{
    m_bytes = -1;
    m_summary->setText(summary());
    m_measure->start();
}

void ExportPictureDialog::measureNow()
{
    if (!m_doc)
        return;
    const PictureExport::Options o = options();
    m_bytes = encodedSize(*m_doc, m_selection, o);

    if (!PictureExport::isVector(o.format)) {
        const QImage img = PictureExport::render(*m_doc, m_selection, o);
        if (!img.isNull()) {
            m_preview->setPixmap(QPixmap::fromImage(img).scaled(
                    m_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            m_preview->setText(tr("nothing to export"));
        }
    } else {
        // A vector format's preview is the artwork, drawn at view resolution:
        // there are no pixels to show the real file as.
        PictureExport::Options raster = o;
        raster.format = Format::Png;
        const QImage img = PictureExport::render(*m_doc, m_selection, raster);
        if (!img.isNull())
            m_preview->setPixmap(QPixmap::fromImage(img).scaled(
                    m_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    m_summary->setText(summary());
}

QSize ExportPictureDialog::pixelSize() const
{
    return QSize(m_width->value(), m_height->value());
}

QString ExportPictureDialog::summary() const
{
    const PictureExport::Options o = options();
    const QString name = PictureExport::formatName(o.format);
    if (PictureExport::isVector(o.format))
        return tr("%1 — %2").arg(name, readable(m_bytes));
    return tr("%1 — %2 × %3 px at %4 dpi, %5")
            .arg(name)
            .arg(m_width->value())
            .arg(m_height->value())
            .arg(m_dpi->value())
            .arg(readable(m_bytes));
}

PictureExport::Options ExportPictureDialog::options() const
{
    PictureExport::Options o;
    o.area = Area(m_area->currentIndex());
    o.format = kFormats.value(m_format->currentIndex(), Format::Png);
    o.dpi = m_dpi->value();
    o.pixelSize = QSize(m_width->value(), m_height->value());
    o.transparent = m_transparent->isChecked() && m_transparent->isEnabled();
    o.quality = m_quality->value();
    o.region = m_region;
    return o;
}

void ExportPictureDialog::setOptions(const PictureExport::Options &o)
{
    m_loading = true;
    m_region = o.region;
    m_area->setCurrentIndex(int(o.area));
    m_format->setCurrentIndex(int(kFormats.indexOf(o.format)));
    m_dpi->setValue(o.dpi);
    m_transparent->setChecked(o.transparent);
    m_quality->setValue(o.quality);

    PictureExport::Options probe = o;
    probe.pixelSize = QSize();
    const QRectF r = m_doc ? PictureExport::areaRect(*m_doc, m_selection, probe) : QRectF();
    const QSize natural = r.isValid() && !r.isEmpty()
            ? QSize(qMax(1, qRound(r.width() * o.dpi / 96.0)),
                    qMax(1, qRound(r.height() * o.dpi / 96.0)))
            : QSize(1, 1);
    m_width->setValue(o.pixelSize.width() > 0 ? o.pixelSize.width() : natural.width());
    m_height->setValue(o.pixelSize.height() > 0 ? o.pixelSize.height() : natural.height());
    m_loading = false;
    formatChanged();
    scheduleMeasure();
}
