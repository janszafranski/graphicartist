#pragma once

#include "doc/Curve.h"

#include <QDialog>

class QDoubleSpinBox;
class QLabel;
class QSpinBox;

// The Roughen dialog — Tools ▸ Roughen… (§3's menu note; not DrawPlus's).
//
// Like ContourDialog and FxDialog it does not touch the document: it answers
// with a Curve::Roughen and the caller puts that through the Editor, so OK is
// one undo entry and Cancel leaves nothing behind.
//
// Seed is on the dialog rather than derived from the geometry, which is the one
// decision here worth stating. The Python original hashed the shape's first
// point into a seed and hid it, so asking for a *different* wobble of the same
// amplitude meant nudging a slider you did not want to move and nudging it
// back. Roughen is deterministic (Curve::roughenPolyline); a visible seed is
// what turns that from an implementation note into the control it buys you.
class RoughenDialog : public QDialog
{
    Q_OBJECT
public:
    explicit RoughenDialog(QWidget *parent = nullptr);

    Curve::Roughen roughen() const;

    // Driven by the test, and by the widgets.
    void setAmplitude(qreal px);
    void setDetail(qreal perHundredPx);
    void setSmoothness(qreal percent);
    void setSeed(int seed);

private:
    void syncReadout();

    QDoubleSpinBox *m_amplitude = nullptr;
    QDoubleSpinBox *m_detail = nullptr;
    QSpinBox *m_smoothness = nullptr;
    QSpinBox *m_seed = nullptr;
    QLabel *m_readout = nullptr;
};
