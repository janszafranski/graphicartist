#include "BrushDialog.h"

#include "Tokens.h"
#include "doc/Brushes.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

/** The strip's picture area. Padded so a handle sitting at 0 or at 1 has its
 *  whole grab region inside the widget. */
QRectF stripBox(const QRect &r)
{
    return QRectF(r).adjusted(8, 4, -8, -4);
}

/** How close a click has to be to a handle to be a grab, in widget pixels. */
constexpr qreal kGrab = 7.0;

QColor ink()
{
    const QColor c = Tokens::colour(QStringLiteral("text"));
    return c.isValid() ? c : QColor(0x1b, 0x20, 0x26);
}

} // namespace

// ------------------------------------------------------------ the strip ---

BrushSourceStrip::BrushSourceStrip(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(64);
    setCursor(Qt::SizeHorCursor);
    setToolTip(tr("Drag the outer handles to trim transparent margin, the inner two to "
                  "move the head and tail dividers"));
}

void BrushSourceStrip::setSource(const QImage &pixels)
{
    m_source = pixels;
    update();
}

void BrushSourceStrip::setHandles(qreal trimLeft, qreal trimRight, qreal headSplit,
                                  qreal tailSplit)
{
    m_trimLeft = trimLeft;
    m_trimRight = trimRight;
    m_headSplit = headSplit;
    m_tailSplit = tailSplit;
    update();
}

void BrushSourceStrip::setThreePart(bool on)
{
    m_threePart = on;
    update();
}

QSize BrushSourceStrip::sizeHint() const
{
    return QSize(320, 72);
}

qreal BrushSourceStrip::xFor(Handle h) const
{
    const QRectF box = stripBox(rect());
    // The trims are fractions of the whole source; the splits are fractions of
    // what the trims left, which is why they are not the same arithmetic.
    const qreal left = box.left() + m_trimLeft * box.width();
    const qreal right = box.right() - m_trimRight * box.width();
    switch (h) {
    case Handle::TrimLeft:
        return left;
    case Handle::TrimRight:
        return right;
    case Handle::Head:
        return left + m_headSplit * (right - left);
    case Handle::Tail:
        return left + m_tailSplit * (right - left);
    case Handle::None:
        break;
    }
    return box.left();
}

BrushSourceStrip::Handle BrushSourceStrip::nearest(qreal x) const
{
    Handle best = Handle::None;
    qreal bestBy = kGrab;
    const QVector<Handle> all = m_threePart
            ? QVector<Handle>{Handle::TrimLeft, Handle::Head, Handle::Tail, Handle::TrimRight}
            : QVector<Handle>{Handle::TrimLeft, Handle::TrimRight};
    for (Handle h : all) {
        const qreal by = qAbs(xFor(h) - x);
        if (by <= bestBy) {
            bestBy = by;
            best = h;
        }
    }
    return best;
}

void BrushSourceStrip::moveTo(Handle h, qreal x)
{
    const QRectF box = stripBox(rect());
    if (box.width() <= 1)
        return;
    const qreal t = qBound(qreal(0), (x - box.left()) / box.width(), qreal(1));
    switch (h) {
    case Handle::TrimLeft:
        // Never past the other trim, and never so far that there is no artwork
        // left: 45% each is the same bound the file reader enforces.
        m_trimLeft = qBound(qreal(0), t, qMin(qreal(0.45), 1.0 - m_trimRight - 0.1));
        break;
    case Handle::TrimRight:
        m_trimRight = qBound(qreal(0), 1.0 - t, qMin(qreal(0.45), 1.0 - m_trimLeft - 0.1));
        break;
    case Handle::Head:
    case Handle::Tail: {
        const qreal left = m_trimLeft;
        const qreal span = qMax(qreal(1e-6), 1.0 - m_trimLeft - m_trimRight);
        const qreal u = qBound(qreal(0), (t - left) / span, qreal(1));
        if (h == Handle::Head)
            m_headSplit = qMin(u, m_tailSplit);
        else
            m_tailSplit = qMax(u, m_headSplit);
        break;
    }
    case Handle::None:
        return;
    }
    update();
    Q_EMIT handlesMoved(m_trimLeft, m_trimRight, m_headSplit, m_tailSplit);
}

void BrushSourceStrip::mousePressEvent(QMouseEvent *e)
{
    m_dragging = nearest(e->position().x());
    if (m_dragging == Handle::None) {
        QWidget::mousePressEvent(e);
        return;
    }
    moveTo(m_dragging, e->position().x());
}

void BrushSourceStrip::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging == Handle::None) {
        QWidget::mouseMoveEvent(e);
        return;
    }
    moveTo(m_dragging, e->position().x());
}

void BrushSourceStrip::mouseReleaseEvent(QMouseEvent *e)
{
    m_dragging = Handle::None;
    QWidget::mouseReleaseEvent(e);
}

void BrushSourceStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF box = stripBox(rect());
    const QColor line = ink();

    if (m_source.isNull()) {
        p.setPen(QPen(QColor(line.red(), line.green(), line.blue(), 90), 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);
        p.setPen(QColor(line.red(), line.green(), line.blue(), 140));
        p.drawText(box, Qt::AlignCenter, tr("No source image — Browse…"));
        return;
    }

    p.drawImage(box, m_source);

    // The trimmed-off margin is dimmed rather than hidden: what the slider is
    // throwing away is the thing worth seeing, and a strip that simply got
    // shorter would make it impossible to tell 10% from 40%.
    const qreal left = xFor(Handle::TrimLeft);
    const qreal right = xFor(Handle::TrimRight);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 170));
    p.drawRect(QRectF(box.left(), box.top(), left - box.left(), box.height()));
    p.drawRect(QRectF(right, box.top(), box.right() - right, box.height()));

    p.setBrush(Qt::NoBrush);
    const auto handle = [&](qreal x, bool strong) {
        p.setPen(QPen(strong ? line : QColor(line.red(), line.green(), line.blue(), 150),
                      strong ? 2 : 1, strong ? Qt::SolidLine : Qt::DashLine));
        p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
    };
    handle(left, false);
    handle(right, false);
    if (m_threePart) {
        handle(xFor(Handle::Head), true);
        handle(xFor(Handle::Tail), true);
    }
}

// ---------------------------------------------------------- the preview ---

BrushPreview::BrushPreview(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(56);
}

void BrushPreview::setBrush(const Doc::BrushDef &b, const QImage &source)
{
    m_brush = b;
    m_source = source;
    update();
}

QSize BrushPreview::sizeHint() const
{
    return QSize(320, 64);
}

void BrushPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    // The engine's own preview, not a second drawing of one: whatever the
    // gallery cell shows, this shows, which is the point of there being one
    // `paintPreview` (FORMATS §30.1).
    Brushes::paintPreview(&p, m_brush, width(), height(), ink(), devicePixelRatioF(), nullptr,
                          m_source);
}

// ----------------------------------------------------------- the dialog ---

BrushDialog::BrushDialog(Kind kind, const Doc::BrushDef &start, QWidget *parent)
    : QDialog(parent)
    , m_kind(kind)
    , m_start(start)
{
    const bool fresh = start.name.isEmpty();
    setWindowTitle(fresh ? (kind == Kind::Stroke ? tr("Add Stroke Brush") : tr("Add Spray"))
                         : tr("Edit Brush — %1").arg(start.name));

    if (fresh) {
        // What a *new* brush starts as. A stroke brush is a tight ribbon that
        // follows the line; a spray is a loose scatter that does not. Neither
        // is a mode the brush remembers — the kind only decides where the
        // sliders start, so a brush edited into the other shape is simply that
        // brush (§30.12).
        m_start.category = QStringLiteral("My Brushes");
        m_start.seed = 1;
        if (kind == Kind::Stroke) {
            m_start.nib = Doc::BrushDef::Nib::Square;
            m_start.aspect = 0.35;
            m_start.follow = true;
            m_start.spacing = 0.06;
            m_start.taper = 0.08;
        } else {
            m_start.nib = Doc::BrushDef::Nib::Round;
            m_start.aspect = 1.0;
            m_start.follow = false;
            m_start.spacing = 0.6;
            m_start.scatter = 0.5;
            m_start.sizeJitter = 0.35;
            m_start.angleJitter = 180;
            m_start.dropout = 0.1;
            m_start.repeat = Doc::BrushRepeat::Repeat;
        }
    }

    auto *outer = new QVBoxLayout(this);

    auto *top = new QFormLayout;
    outer->addLayout(top);

    m_name = new QLineEdit(this);
    m_name->setText(m_start.name.isEmpty() ? tr("My Brush") : m_start.name);
    top->addRow(tr("Name"), m_name);

    auto *sourceRow = new QHBoxLayout;
    m_sourceName = new QLabel(this);
    m_sourceName->setWordWrap(false);
    sourceRow->addWidget(m_sourceName, 1);
    auto *browse = new QPushButton(tr("Browse…"), this);
    sourceRow->addWidget(browse, 0);
    top->addRow(tr("Source image"), sourceRow);

    m_strip = new BrushSourceStrip(this);
    outer->addWidget(m_strip);

    // ------------------------------------------------- the stroke half ---

    auto *strokeBox = new QGroupBox(tr("Along the stroke"), this);
    auto *strokeForm = new QFormLayout(strokeBox);
    outer->addWidget(strokeBox);

    const auto percent = [this](int lo, int hi, int value) {
        auto *s = new QSpinBox(this);
        s->setRange(lo, hi);
        s->setSuffix(tr(" %"));
        s->setValue(value);
        return s;
    };

    auto *trimRow = new QHBoxLayout;
    m_trimLeft = percent(0, 45, qRound(m_start.trimLeft * 100));
    m_trimRight = percent(0, 45, qRound(m_start.trimRight * 100));
    trimRow->addWidget(new QLabel(tr("left"), this));
    trimRow->addWidget(m_trimLeft);
    trimRow->addWidget(new QLabel(tr("right"), this));
    trimRow->addWidget(m_trimRight);
    trimRow->addStretch(1);
    strokeForm->addRow(tr("Trim margin"), trimRow);

    m_repeat = new QComboBox(this);
    for (Doc::BrushRepeat r : Doc::allBrushRepeats())
        m_repeat->addItem(Doc::brushRepeatLabel(r), Doc::brushRepeatName(r));
    m_repeat->setCurrentIndex(Doc::allBrushRepeats().indexOf(m_start.repeat));
    strokeForm->addRow(tr("Body repeat"), m_repeat);

    m_threePart = new QCheckBox(tr("Head, body and tail"), this);
    m_threePart->setChecked(m_start.isThreePart());
    m_threePart->setToolTip(tr("Only the body repeats, so one long snake instead of "
                               "several snakes"));
    strokeForm->addRow(QString(), m_threePart);

    auto *splitRow = new QHBoxLayout;
    m_head = percent(0, 100, qRound(m_start.headSplit * 100));
    m_tail = percent(0, 100, qRound(m_start.tailSplit * 100));
    splitRow->addWidget(new QLabel(tr("head ends"), this));
    splitRow->addWidget(m_head);
    splitRow->addWidget(new QLabel(tr("tail starts"), this));
    splitRow->addWidget(m_tail);
    splitRow->addStretch(1);
    strokeForm->addRow(tr("Dividers"), splitRow);

    m_minPressure = percent(0, 100, qRound(m_start.minPressure * 100));
    m_minPressure->setToolTip(tr("The lightest a pressure profile can draw this brush. At "
                                 "20 % a very light stroke is visible rather than nothing"));
    strokeForm->addRow(tr("Minimum pressure"), m_minPressure);

    // -------------------------------------------------- the spray half ---

    auto *sprayBox = new QGroupBox(tr("The rhythm"), this);
    auto *sprayForm = new QFormLayout(sprayBox);
    outer->addWidget(sprayBox);

    const auto multiple = [this](qreal hi, qreal value) {
        auto *s = new QDoubleSpinBox(this);
        s->setRange(0, hi);
        s->setDecimals(2);
        s->setSingleStep(0.02);
        s->setSuffix(tr(" × width"));
        s->setValue(value);
        return s;
    };

    m_spacing = multiple(4.0, m_start.spacing);
    m_spacing->setRange(0.02, 4.0);
    sprayForm->addRow(tr("Spacing"), m_spacing);

    m_jitterAlong = multiple(2.0, m_start.jitterAlong);
    m_jitterAlong->setToolTip(tr("How far a stamp may slide along the stroke from its place "
                                 "in the rhythm"));
    sprayForm->addRow(tr("Horizontal jitter"), m_jitterAlong);

    m_scatter = multiple(2.0, m_start.scatter);
    m_scatter->setToolTip(tr("The same displacement, across the stroke"));
    sprayForm->addRow(tr("Scatter"), m_scatter);

    m_sizeJitter = percent(0, 100, qRound(m_start.sizeJitter * 100));
    sprayForm->addRow(tr("Size jitter"), m_sizeJitter);

    m_rotation = new QSpinBox(this);
    m_rotation->setRange(0, 180);
    m_rotation->setSuffix(tr(" °"));
    m_rotation->setValue(qRound(qAbs(m_start.angleJitter)));
    m_rotation->setToolTip(tr("How far either way a stamp may turn from the brush's own angle"));
    sprayForm->addRow(tr("Rotation"), m_rotation);

    m_opacity = percent(1, 100, qRound(qBound(0.0, m_start.opacity, 1.0) * 100));
    m_opacity->setToolTip(tr("One opacity over the whole stroke — a brush stroke is one body "
                             "of ink, not a pile of stamps"));
    sprayForm->addRow(tr("Opacity"), m_opacity);

    // ------------------------------------------------------------------ ---

    m_preview = new BrushPreview(this);
    outer->addWidget(m_preview);

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    m_readout->setWordWrap(true);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    connect(browse, &QPushButton::clicked, this, &BrushDialog::browse);
    connect(m_strip, &BrushSourceStrip::handlesMoved, this,
            [this](qreal left, qreal right, qreal head, qreal tail) {
                if (m_syncing)
                    return;
                // The strip is the authority while it is being dragged, so the
                // spin boxes follow it rather than the other way round — and
                // `sync()` then pushes the bounded result back at the strip, so
                // a divider dragged under a trim cannot end up outside it.
                setTrim(left, right);
                setSplits(head, tail);
            });

    const auto touched = [this] { sync(); };
    connect(m_name, &QLineEdit::textChanged, this, touched);
    connect(m_repeat, &QComboBox::currentIndexChanged, this, touched);
    connect(m_threePart, &QCheckBox::toggled, this, touched);
    for (QSpinBox *s : {m_trimLeft, m_trimRight, m_head, m_tail, m_minPressure, m_sizeJitter,
                        m_opacity, m_rotation})
        connect(s, &QSpinBox::valueChanged, this, touched);
    for (QDoubleSpinBox *s : {m_spacing, m_jitterAlong, m_scatter})
        connect(s, &QDoubleSpinBox::valueChanged, this, touched);

    sync();
}

Doc::BrushDef BrushDialog::brush() const
{
    Doc::BrushDef b = m_start;
    b.name = m_name->text().trimmed();
    b.category = QStringLiteral("My Brushes");
    b.trimLeft = m_trimLeft->value() / 100.0;
    b.trimRight = m_trimRight->value() / 100.0;
    // Unchecked means one piece, and it says so in the numbers rather than in a
    // flag beside them: `isThreePart()` is the dividers, so there is one place
    // the renderer, the file and this dialog all read it from.
    b.headSplit = m_threePart->isChecked() ? m_head->value() / 100.0 : 0.0;
    b.tailSplit = m_threePart->isChecked() ? m_tail->value() / 100.0 : 1.0;
    if (b.tailSplit < b.headSplit)
        b.tailSplit = b.headSplit;
    b.minPressure = m_minPressure->value() / 100.0;
    b.spacing = m_spacing->value();
    b.jitterAlong = m_jitterAlong->value();
    b.scatter = m_scatter->value();
    b.sizeJitter = m_sizeJitter->value() / 100.0;
    b.angleJitter = m_rotation->value();
    b.opacity = m_opacity->value() / 100.0;
    if (const int at = m_repeat->currentIndex(); at >= 0)
        b.repeat = Doc::allBrushRepeats().value(at);
    // A brush with pixels is a photo brush, and the `name` on the bitmap is the
    // label the panel shows — §13.13's arrangement, unchanged. The asset key is
    // the caller's to fill in, because the pixels enter the store in the same
    // undo entry as the brush (`Editor::addBrush`).
    if (!m_source.isNull())
        b.photo.name = b.name;
    return b;
}

void BrushDialog::browse()
{
    if (!imageChooser)
        return;
    const QStringList paths = imageChooser();
    if (paths.isEmpty())
        return;
    QImageReader reader(paths.first());
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull()) {
        m_sourceName->setText(tr("%1 — not an image this build can read")
                                      .arg(QFileInfo(paths.first()).fileName()));
        return;
    }
    setSource(img);
    m_sourceName->setText(QFileInfo(paths.first()).fileName());
}

void BrushDialog::sync()
{
    if (m_syncing)
        return;
    m_syncing = true;

    const bool three = m_threePart->isChecked();
    m_head->setEnabled(three);
    m_tail->setEnabled(three);
    // A divider cannot sit behind the other one, and the spin boxes say so
    // themselves rather than leaving `brush()` to sort it out silently.
    m_head->setMaximum(m_tail->value());
    m_tail->setMinimum(m_head->value());
    // The trims cannot meet: ten percent of the source is the least that is
    // still a brush, which is also the bound the strip's drag enforces.
    m_trimLeft->setMaximum(qMin(45, 90 - m_trimRight->value()));
    m_trimRight->setMaximum(qMin(45, 90 - m_trimLeft->value()));

    // Everything on the left of the dialog is about a source image, so without
    // one it is disabled rather than quietly inert.
    const bool hasPixels = !m_source.isNull();
    m_trimLeft->setEnabled(hasPixels);
    m_trimRight->setEnabled(hasPixels);
    m_repeat->setEnabled(hasPixels);
    m_threePart->setEnabled(hasPixels);
    m_head->setEnabled(hasPixels && three);
    m_tail->setEnabled(hasPixels && three);

    const Doc::BrushDef b = brush();
    m_strip->setSource(m_source);
    m_strip->setThreePart(three);
    m_strip->setHandles(b.trimLeft, b.trimRight, b.headSplit, b.tailSplit);
    m_preview->setBrush(b, m_source);

    if (m_sourceName->text().isEmpty()) {
        m_sourceName->setText(hasPixels ? tr("%1 × %2 px")
                                                  .arg(m_source.width())
                                                  .arg(m_source.height())
                                        : tr("none — a nib and a rhythm"));
    }

    // What the numbers add up to, in words, because none of them says on its
    // own what you are going to get — the same reason RoughenDialog carries a
    // readout rather than four bare spin boxes.
    QStringList says;
    if (!hasPixels) {
        says << tr("No image, so this is a nib and a rhythm: %1 stamps to the width, "
                   "scattered %2 across and %3 along.")
                        .arg(1.0 / qMax(0.02, m_spacing->value()), 0, 'f', 1)
                        .arg(m_scatter->value(), 0, 'f', 2)
                        .arg(m_jitterAlong->value(), 0, 'f', 2);
    } else if (three) {
        says << tr("Head to %1 %, tail from %2 %; only the body between them repeats, "
                   "so a long stroke is one long shape and not a row of them.")
                        .arg(m_head->value())
                        .arg(m_tail->value());
    } else {
        says << tr("One piece, %1.").arg(m_repeat->currentText().toLower());
    }
    if (m_minPressure->value() > 0) {
        says << tr("A pressure profile cannot take it below %1 % of the width.")
                        .arg(m_minPressure->value());
    }
    if (m_opacity->value() < 100)
        says << tr("Drawn at %1 % opacity.").arg(m_opacity->value());
    m_readout->setText(says.join(QStringLiteral(" ")));

    m_syncing = false;
}

// ----------------------------------------------------------- the setters ---

void BrushDialog::setBrushName(const QString &name)
{
    m_name->setText(name);
}

void BrushDialog::setSource(const QImage &pixels, bool isNew)
{
    m_source = pixels;
    m_sourceIsNew = isNew && !pixels.isNull();
    if (!isNew && !pixels.isNull())
        m_sourceName->setText(m_start.photo.name.isEmpty() ? QString() : m_start.photo.name);
    sync();
}

void BrushDialog::setTrim(qreal left, qreal right)
{
    m_trimLeft->setValue(qRound(qBound(0.0, left, 0.45) * 100));
    m_trimRight->setValue(qRound(qBound(0.0, right, 0.45) * 100));
    sync();
}

void BrushDialog::setThreePart(bool on)
{
    m_threePart->setChecked(on);
    sync();
}

void BrushDialog::setSplits(qreal head, qreal tail)
{
    // Tail first when it is moving up, head first when it is moving down: the
    // two spin boxes bound each other, so setting them in the wrong order would
    // clamp the one that was meant to make room.
    if (qRound(tail * 100) >= m_tail->value()) {
        m_tail->setMaximum(100);
        m_tail->setValue(qRound(qBound(0.0, tail, 1.0) * 100));
        m_head->setValue(qRound(qBound(0.0, head, 1.0) * 100));
    } else {
        m_head->setMinimum(0);
        m_head->setValue(qRound(qBound(0.0, head, 1.0) * 100));
        m_tail->setValue(qRound(qBound(0.0, tail, 1.0) * 100));
    }
    sync();
}

void BrushDialog::setBodyRepeat(Doc::BrushRepeat r)
{
    m_repeat->setCurrentIndex(qMax(0, Doc::allBrushRepeats().indexOf(r)));
    sync();
}

void BrushDialog::setMinimumPressure(qreal fraction)
{
    m_minPressure->setValue(qRound(qBound(0.0, fraction, 1.0) * 100));
    sync();
}

void BrushDialog::setSpacing(qreal multipleOfWidth)
{
    m_spacing->setValue(multipleOfWidth);
    sync();
}

void BrushDialog::setJitterAlong(qreal multipleOfWidth)
{
    m_jitterAlong->setValue(multipleOfWidth);
    sync();
}

void BrushDialog::setScatter(qreal multipleOfWidth)
{
    m_scatter->setValue(multipleOfWidth);
    sync();
}

void BrushDialog::setSizeJitter(qreal fraction)
{
    m_sizeJitter->setValue(qRound(qBound(0.0, fraction, 1.0) * 100));
    sync();
}

void BrushDialog::setOpacity(qreal fraction)
{
    m_opacity->setValue(qRound(qBound(0.01, fraction, 1.0) * 100));
    sync();
}

void BrushDialog::setRotation(qreal degrees)
{
    m_rotation->setValue(qRound(qBound(0.0, qAbs(degrees), 180.0)));
    sync();
}
