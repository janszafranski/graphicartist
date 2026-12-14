#include "GridSpacingDialog.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

GridSpacingDialog::GridSpacingDialog(const Doc::Grid &initial, Geom::Unit unit, QWidget *parent)
    : QDialog(parent)
    , m_initial(initial)
    , m_unit(unit)
{
    setWindowTitle(tr("Grid Spacing"));

    auto *outer = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    outer->addLayout(form);

    const int dp = Geom::unitPrecision(unit);
    m_spacing = new QDoubleSpinBox(this);
    m_spacing->setDecimals(dp);
    // The low end is the smallest number the field can actually show rather
    // than 0: a spacing of zero is not a grid, it is a grid that is never drawn
    // and never snapped to (both `paintGrid` and `collect` guard `spacing > 0`),
    // and refusing it in the control is better than accepting it and silently
    // doing nothing. The high end is a thousand of whatever the document is
    // measured in, which is past any spacing worth having in every one of them.
    m_spacing->setRange(std::pow(10.0, -dp), 1000);
    m_spacing->setSingleStep(std::pow(10.0, -dp) * 10);
    m_spacing->setSuffix(QStringLiteral(" %1").arg(Geom::unitSuffix(unit)));
    m_spacing->setValue(Geom::toUnit(initial.spacing, unit));
    m_spacingAtOpen = m_spacing->value();
    form->addRow(tr("Spacing"), m_spacing);

    m_divisions = new QSpinBox(this);
    // One division is a grid with no subdivisions, which is why the low end is
    // 1 and not 0. Twenty is where a subdivision stops being something you
    // could aim at: at the default 5mm spacing it is already under a pixel at
    // 100%, and `paintGrid` has stopped drawing the minor lines well before it.
    m_divisions->setRange(1, 20);
    m_divisions->setValue(qMax(1, initial.divisions));
    form->addRow(tr("Divisions"), m_divisions);

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    m_readout->setWordWrap(true);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    const auto sync = [this] { syncReadout(); };
    connect(m_spacing, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_divisions, &QSpinBox::valueChanged, this, sync);
    syncReadout();
}

void GridSpacingDialog::syncReadout()
{
    // The snap step, said out loud. It is `spacing / divisions` and not the
    // spacing, which is the one thing about this dialog a reader would
    // otherwise have to find out by dragging something.
    const QString unit = Geom::unitSuffix(m_unit);
    const int dp = Geom::unitPrecision(m_unit);
    const int divisions = m_divisions->value();
    if (divisions == 1) {
        m_readout->setText(tr("%1 %2 between grid lines, and objects snap to every line.")
                                   .arg(m_spacing->value(), 0, 'f', dp)
                                   .arg(unit));
        return;
    }
    m_readout->setText(tr("%1 %2 between major lines, each cut into %3 — so objects snap "
                          "every %4 %2.")
                               .arg(m_spacing->value(), 0, 'f', dp)
                               .arg(unit)
                               .arg(divisions)
                               .arg(m_spacing->value() / divisions, 0, 'f', dp + 1));
}

Doc::Grid GridSpacingDialog::grid() const
{
    Doc::Grid g = m_initial;
    g.divisions = m_divisions->value();
    // An untouched field keeps the spacing the document actually holds rather
    // than the field's rounding of it. The default is 18.898px, which reads as
    // 5.0mm and goes back as 18.8976px — close enough to be the same grid and
    // different enough to make an undo entry out of opening the dialog and
    // pressing OK.
    if (!qFuzzyCompare(m_spacing->value(), m_spacingAtOpen))
        g.spacing = Geom::fromUnit(m_spacing->value(), m_unit);
    return g;
}

QString GridSpacingDialog::readout() const
{
    return m_readout->text();
}

void GridSpacingDialog::setSpacing(qreal valueInUnit)
{
    m_spacing->setValue(valueInUnit);
}
void GridSpacingDialog::setDivisions(int n)
{
    m_divisions->setValue(n);
}
