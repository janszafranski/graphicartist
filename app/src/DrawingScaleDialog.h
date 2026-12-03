#pragma once

#include "doc/Doc.h"
#include "geom/Geom.h"

#include <QDialog>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;

// The Drawing Scale dialog — Tools ▸ Drawing Scale…, and the Drawing Scale
// button on §7.1's Pointer row, which is where g. 20 says to reach it from.
//
// g. 20's three steps are its three controls: check Scale Drawing, then set a
// proportion between the **Page Distance**, in page units that define the
// document's actual printing dimensions, and the **Ruler Distance**, in
// on-screen ruler units that represent the real-world thing being depicted.
//
// Like RoughenDialog and ContourDialog it does not touch the document: it
// answers with a Doc::DrawingScale and the caller puts that through the Editor,
// so Cancel leaves nothing behind.
//
// The unit is the document's and is not editable here. A drawing scale is a
// *ratio*, so it is the same ratio in any unit, and a unit picker on this
// dialog would be a second way to set something Tools ▸ Measurement Units
// already owns — two controls for one field, disagreeing.
class DrawingScaleDialog : public QDialog
{
    Q_OBJECT
public:
    DrawingScaleDialog(const Doc::DrawingScale &initial, Geom::Unit unit,
                       QWidget *parent = nullptr);

    Doc::DrawingScale scale() const;

    // Driven by the test, and by the widgets.
    void setScaleDrawing(bool on);
    void setPageDistance(qreal v);
    void setRulerDistance(qreal v);

    /** The sentence under the fields, which is the only place the ratio is
     *  stated the way the guide states it. Read by the test. */
    QString readout() const;

private:
    void syncReadout();

    Geom::Unit m_unit;
    QCheckBox *m_enabled = nullptr;
    QDoubleSpinBox *m_page = nullptr;
    QDoubleSpinBox *m_ruler = nullptr;
    QLabel *m_readout = nullptr;
};
