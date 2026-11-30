#pragma once

#include "doc/Editor.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QDoubleSpinBox;
class QSpinBox;

// The Create Contour dialog — Tools ▸ Create Contour… (g. 78).
//
// Like FxDialog, it does not touch the document: it answers with a
// Editor::Contour and the caller puts that through the Editor, so OK is one
// undo entry and Cancel leaves nothing behind.
//
// Difference is the guide's own control: three named sizes, a percentage of the
// object, or an exact measure. The first four are *relative to the object*, so
// the dialog needs its bounds to turn them into a distance — which is why
// `bounds` is a constructor argument rather than the caller's problem.
class ContourDialog : public QDialog
{
    Q_OBJECT
public:
    ContourDialog(QRectF bounds, QWidget *parent = nullptr);

    Editor::Contour contour() const;

    // Driven by the test, and by the widgets.
    enum Difference { Small, Medium, Large, Percentage, Exact };
    void setDifference(Difference d);
    void setPercentage(qreal pct);
    void setExact(qreal px);
    void setSteps(int n);
    void setInside(bool on);
    void setJoin(Qt::PenJoinStyle j);
    void setMitre(qreal m);

    /** The distance the current Difference setting works out to, in document
     *  px. Shown under the control, because "Medium" on a 40px star and on a
     *  400px one are not the same thing and the user cannot be expected to
     *  guess which. */
    qreal distance() const;

private:
    void syncEnabled();

    QRectF m_bounds;
    QComboBox *m_difference = nullptr;
    QDoubleSpinBox *m_percentage = nullptr;
    QDoubleSpinBox *m_exact = nullptr;
    QSpinBox *m_steps = nullptr;
    QComboBox *m_alignment = nullptr;
    QComboBox *m_join = nullptr;
    QDoubleSpinBox *m_mitre = nullptr;
    QLabel *m_readout = nullptr;
};
