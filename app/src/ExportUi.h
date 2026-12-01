#pragma once

#include "io/Picture.h"

#include <QDialog>
#include <QRectF>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSlider;
class QSpinBox;
class QTimer;

// g. 163's Export as Picture dialog.
//
// The dialog's whole purpose is the sentence in the guide: "see how your
// picture will look (and how much space it will take up) before you save it".
// So the preview is the real renderer at the real area, and the size is the
// real encoder's real byte count — not an estimate from a formula, which would
// be wrong in exactly the cases a user is choosing between.
class ExportPictureDialog : public QDialog
{
    Q_OBJECT
public:
    ExportPictureDialog(const Doc::Document *d, const QVector<int> &selection,
                        const PictureExport::Options &o, QWidget *parent = nullptr);

    PictureExport::Options options() const;
    void setOptions(const PictureExport::Options &o);

    /** What the current settings will cost, in bytes, or -1 before the first
     *  measurement has finished. */
    qint64 measuredBytes() const { return m_bytes; }
    /** Measure now rather than on the timer — for the test, and for the moment
     *  the dialog opens. */
    void measureNow();

    QSize pixelSize() const;
    QString summary() const;

private:
    void formatChanged();
    void scheduleMeasure();

    const Doc::Document *m_doc = nullptr;
    QVector<int> m_selection;
    QRectF m_region; // Area::SelectedArea; the dialog shows it, the overlay sets it
    QComboBox *m_area = nullptr;
    QSpinBox *m_width = nullptr;
    QSpinBox *m_height = nullptr;
    QDoubleSpinBox *m_dpi = nullptr;
    QComboBox *m_format = nullptr;
    QCheckBox *m_transparent = nullptr;
    QSlider *m_quality = nullptr;
    QLabel *m_qualityValue = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_summary = nullptr;
    QTimer *m_measure = nullptr;
    qint64 m_bytes = -1;
    bool m_loading = false;
};
