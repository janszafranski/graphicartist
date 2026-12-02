#include "RoughenDialog.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

RoughenDialog::RoughenDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Roughen"));

    auto *outer = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    outer->addLayout(form);

    m_amplitude = new QDoubleSpinBox(this);
    m_amplitude->setRange(0, 200);
    m_amplitude->setValue(10);
    m_amplitude->setSuffix(tr(" px"));
    form->addRow(tr("Amplitude"), m_amplitude);

    m_detail = new QDoubleSpinBox(this);
    m_detail->setRange(1, 100);
    m_detail->setDecimals(0);
    m_detail->setValue(12);
    form->addRow(tr("Detail (points / 100px)"), m_detail);

    m_smoothness = new QSpinBox(this);
    m_smoothness->setRange(0, 100);
    m_smoothness->setValue(0);
    m_smoothness->setSuffix(tr(" %"));
    form->addRow(tr("Smoothness"), m_smoothness);

    m_seed = new QSpinBox(this);
    m_seed->setRange(1, 99999);
    m_seed->setValue(1);
    form->addRow(tr("Seed"), m_seed);

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    m_readout->setWordWrap(true);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    const auto sync = [this] { syncReadout(); };
    connect(m_amplitude, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_detail, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_smoothness, &QSpinBox::valueChanged, this, sync);
    connect(m_seed, &QSpinBox::valueChanged, this, sync);
    syncReadout();
}

void RoughenDialog::syncReadout()
{
    // The shape the four numbers add up to, in words, because none of them says
    // on its own what you are going to get: "0 %" is the difference between a
    // torn edge and a wobbly one, and a seed is meaningless without the note
    // that changing it is how you ask for another go.
    m_readout->setText(
            m_smoothness->value() == 0
                    ? tr("Jagged corner nodes, up to %1 px off the outline, about %2 of them "
                         "every 100 px. Change the seed for a different wobble of the same "
                         "size.")
                              .arg(m_amplitude->value(), 0, 'f', 1)
                              .arg(m_detail->value(), 0, 'f', 0)
                    : tr("Flowing nodes, up to %1 px off the outline, about %2 of them every "
                         "100 px. Change the seed for a different wobble of the same size.")
                              .arg(m_amplitude->value(), 0, 'f', 1)
                              .arg(m_detail->value(), 0, 'f', 0));
}

Curve::Roughen RoughenDialog::roughen() const
{
    Curve::Roughen r;
    r.amplitude = m_amplitude->value();
    r.detail = m_detail->value();
    r.smoothness = m_smoothness->value();
    r.seed = quint32(m_seed->value());
    return r;
}

void RoughenDialog::setAmplitude(qreal px)
{
    m_amplitude->setValue(px);
}
void RoughenDialog::setDetail(qreal perHundredPx)
{
    m_detail->setValue(perHundredPx);
}
void RoughenDialog::setSmoothness(qreal percent)
{
    m_smoothness->setValue(int(percent));
}
void RoughenDialog::setSeed(int seed)
{
    m_seed->setValue(seed);
}
