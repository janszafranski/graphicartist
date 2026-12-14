#pragma once

#include "doc/Doc.h"
#include "geom/Geom.h"

#include <QDialog>

class QDoubleSpinBox;
class QLabel;
class QSpinBox;

// The Grid Spacing dialog — View ▸ Grid Spacing…, and the same item on either
// ruler's context menu, beside Guides Manager….
//
// Two fields, because `Doc::Grid` has two numbers in it: the **spacing** between
// the major lines, in the document's own unit, and the **divisions** each of
// those is cut into. The second is the one that is easy to miss and the one
// that matters most, because the snap step is `spacing / divisions`
// (`render/Snapping.cpp`) — so a drawing can be laid out on 5mm squares and
// still snap every millimetre.
//
// The grid is **document** state and not a preference, which `Prefs.h` says and
// this dialog does not undo: a drawing you send someone has to arrive measured
// the way you drew it. So there is no grid row under Tools ▸ Options…, and this
// is the way in.
//
// Like DrawingScaleDialog, RoughenDialog and ContourDialog it does not touch
// the document: it answers with a Doc::Grid and the caller puts that through
// the Editor, so Cancel leaves nothing behind.
//
// The unit is the document's and is not editable here, for DrawingScaleDialog's
// reason — a unit picker on this dialog would be a second way to set something
// Tools ▸ Measurement Units already owns.
class GridSpacingDialog : public QDialog
{
    Q_OBJECT
public:
    GridSpacingDialog(const Doc::Grid &initial, Geom::Unit unit, QWidget *parent = nullptr);

    /** The initial grid with the two fields written over it. `visible` is
     *  carried through untouched: whether the grid is *shown* is View ▸ Grid's
     *  and not this dialog's. */
    Doc::Grid grid() const;

    // Driven by the test, and by the widgets.
    void setSpacing(qreal valueInUnit);
    void setDivisions(int n);

    /** The sentence under the fields, which is the only place the snap step is
     *  stated rather than left to be worked out. Read by the test. */
    QString readout() const;

private:
    void syncReadout();

    Doc::Grid m_initial;
    Geom::Unit m_unit;
    /** What the spacing box held when the dialog opened, so an untouched field
     *  can be told from one somebody set to the same number. */
    qreal m_spacingAtOpen = 0;
    QDoubleSpinBox *m_spacing = nullptr;
    QSpinBox *m_divisions = nullptr;
    QLabel *m_readout = nullptr;
};
