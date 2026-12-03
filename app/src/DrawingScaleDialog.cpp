#include "DrawingScaleDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

DrawingScaleDialog::DrawingScaleDialog(const Doc::DrawingScale &initial, Geom::Unit unit,
                                       QWidget *parent)
    : QDialog(parent)
    , m_unit(unit)
{
    setWindowTitle(tr("Drawing Scale"));

    auto *outer = new QVBoxLayout(this);

    m_enabled = new QCheckBox(tr("Scale Drawing"), this);
    m_enabled->setChecked(initial.enabled);
    outer->addWidget(m_enabled);

    auto *form = new QFormLayout;
    outer->addLayout(form);

    const QString suffix = QStringLiteral(" %1").arg(Geom::unitSuffix(unit));
    const auto distance = [this, suffix](qreal value) {
        auto *b = new QDoubleSpinBox(this);
        // The low end is 0.01 rather than 0: a Page Distance of zero is not a
        // scale, it is a division by zero on every ruler repaint, and refusing
        // it in the control is better than clamping it silently afterwards.
        b->setRange(0.01, 100000);
        b->setDecimals(2);
        b->setSuffix(suffix);
        b->setValue(value);
        return b;
    };
    m_page = distance(initial.doc);
    form->addRow(tr("Page Distance"), m_page);
    m_ruler = distance(initial.real);
    form->addRow(tr("Ruler Distance"), m_ruler);

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    m_readout->setWordWrap(true);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    const auto sync = [this] { syncReadout(); };
    connect(m_enabled, &QCheckBox::toggled, this, sync);
    connect(m_page, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_ruler, &QDoubleSpinBox::valueChanged, this, sync);
    syncReadout();
}

void DrawingScaleDialog::syncReadout()
{
    // The two fields are greyed rather than hidden when Scale Drawing is off,
    // so unchecking the box does not make the ratio you set disappear — which
    // is the whole reason DrawingScale carries `enabled` as a field.
    const bool on = m_enabled->isChecked();
    m_page->setEnabled(on);
    m_ruler->setEnabled(on);

    const QString unit = Geom::unitSuffix(m_unit);
    if (!on) {
        m_readout->setText(tr("1:1 — the rulers measure the page itself."));
        return;
    }
    Doc::DrawingScale s = scale();
    m_readout->setText(tr("%1:%2 — %3 %4 on the page measures %5 %4 on the rulers.")
                               .arg(m_page->value(), 0, 'f', 2)
                               .arg(m_ruler->value(), 0, 'f', 2)
                               .arg(1.0, 0, 'f', 0)
                               .arg(unit)
                               .arg(s.factor(), 0, 'f', 2));
}

Doc::DrawingScale DrawingScaleDialog::scale() const
{
    Doc::DrawingScale s;
    s.enabled = m_enabled->isChecked();
    s.doc = m_page->value();
    s.real = m_ruler->value();
    return s;
}

QString DrawingScaleDialog::readout() const
{
    return m_readout->text();
}

void DrawingScaleDialog::setScaleDrawing(bool on)
{
    m_enabled->setChecked(on);
}
void DrawingScaleDialog::setPageDistance(qreal v)
{
    m_page->setValue(v);
}
void DrawingScaleDialog::setRulerDistance(qreal v)
{
    m_ruler->setValue(v);
}
