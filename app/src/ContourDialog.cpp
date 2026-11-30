#include "ContourDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

/** Small, Medium and Large as fractions of the object's smaller side, so the
 *  three named sizes mean the same thing visually whatever the object's size.
 *  A fixed px triple would make "Large" invisible on a big shape and ruinous
 *  on a small one. */
constexpr qreal kNamed[] = {0.02, 0.06, 0.12};

/** Below this the object has no side to take a fraction of — a hairline rule,
 *  say — so the named sizes fall back to a flat distance. */
constexpr qreal kDegenerate = 1.0;

} // namespace

ContourDialog::ContourDialog(QRectF bounds, QWidget *parent)
    : QDialog(parent), m_bounds(bounds)
{
    setWindowTitle(tr("Create Contour"));

    auto *outer = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    outer->addLayout(form);

    m_difference = new QComboBox(this);
    m_difference->addItems({tr("Small"), tr("Medium"), tr("Large"), tr("Percentage"),
                            tr("Exact measure")});
    m_difference->setCurrentIndex(Medium);
    form->addRow(tr("Difference"), m_difference);

    m_percentage = new QDoubleSpinBox(this);
    m_percentage->setRange(0.1, 100);
    m_percentage->setValue(6);
    m_percentage->setSuffix(tr(" %"));
    form->addRow(tr("Percentage"), m_percentage);

    m_exact = new QDoubleSpinBox(this);
    m_exact->setRange(0.1, 2000);
    m_exact->setValue(12);
    m_exact->setSuffix(tr(" px"));
    form->addRow(tr("Exact measure"), m_exact);

    m_steps = new QSpinBox(this);
    m_steps->setRange(1, 50);
    m_steps->setValue(3);
    form->addRow(tr("Number of steps"), m_steps);

    m_alignment = new QComboBox(this);
    m_alignment->addItems({tr("Outside"), tr("Inside")});
    form->addRow(tr("Alignment"), m_alignment);

    m_join = new QComboBox(this);
    m_join->addItems({tr("Bevelled"), tr("Round"), tr("Sharp")});
    m_join->setCurrentIndex(2);
    form->addRow(tr("Join"), m_join);

    m_mitre = new QDoubleSpinBox(this);
    m_mitre->setRange(1, 20);
    m_mitre->setValue(4);
    form->addRow(tr("Mitre limit"), m_mitre);

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    const auto sync = [this] { syncEnabled(); };
    connect(m_difference, &QComboBox::currentIndexChanged, this, sync);
    connect(m_join, &QComboBox::currentIndexChanged, this, sync);
    connect(m_percentage, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_exact, &QDoubleSpinBox::valueChanged, this, sync);
    connect(m_steps, &QSpinBox::valueChanged, this, sync);
    syncEnabled();
}

void ContourDialog::syncEnabled()
{
    const int d = m_difference->currentIndex();
    m_percentage->setEnabled(d == Percentage);
    m_exact->setEnabled(d == Exact);
    // Mitre limit only governs a sharp corner — the guide says so, and a live
    // field that cannot affect the result is worse than a greyed one.
    m_mitre->setEnabled(m_join->currentIndex() == 2);

    const qreal total = distance();
    m_readout->setText(m_steps->value() == 1
                               ? tr("%1 px from the original").arg(total, 0, 'f', 1)
                               : tr("%1 px from the original, a step every %2 px")
                                         .arg(total, 0, 'f', 1)
                                         .arg(total / m_steps->value(), 0, 'f', 1));
}

qreal ContourDialog::distance() const
{
    const qreal side = qMin(m_bounds.width(), m_bounds.height());
    switch (m_difference->currentIndex()) {
    case Small:
    case Medium:
    case Large: {
        const qreal f = kNamed[m_difference->currentIndex()];
        return side > kDegenerate ? side * f : 24 * f;
    }
    case Percentage:
        return side > kDegenerate ? side * m_percentage->value() / 100.0
                                  : 24 * m_percentage->value() / 100.0;
    default:
        return m_exact->value();
    }
}

Editor::Contour ContourDialog::contour() const
{
    Editor::Contour c;
    c.difference = distance();
    c.steps = m_steps->value();
    c.inside = m_alignment->currentIndex() == 1;
    switch (m_join->currentIndex()) {
    case 0:
        c.join = Qt::BevelJoin;
        break;
    case 1:
        c.join = Qt::RoundJoin;
        break;
    default:
        c.join = Qt::MiterJoin;
        break;
    }
    c.mitre = m_mitre->value();
    return c;
}

void ContourDialog::setDifference(Difference d)
{
    m_difference->setCurrentIndex(int(d));
}
void ContourDialog::setPercentage(qreal pct)
{
    m_percentage->setValue(pct);
}
void ContourDialog::setExact(qreal px)
{
    m_exact->setValue(px);
}
void ContourDialog::setSteps(int n)
{
    m_steps->setValue(n);
}
void ContourDialog::setInside(bool on)
{
    m_alignment->setCurrentIndex(on ? 1 : 0);
}
void ContourDialog::setJoin(Qt::PenJoinStyle j)
{
    m_join->setCurrentIndex(j == Qt::BevelJoin ? 0 : j == Qt::RoundJoin ? 1 : 2);
}
void ContourDialog::setMitre(qreal m)
{
    m_mitre->setValue(m);
}
