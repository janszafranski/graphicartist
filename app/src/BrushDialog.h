#pragma once

#include "doc/Doc.h"

#include <QDialog>
#include <QImage>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;

/** The source image with its trim margins and, when it has them, its two
 *  dividing lines — and all four of those handles **draggable** on the strip
 *  itself (FORMATS §30.12).
 *
 *  The sliders beside it set the same four numbers, and both are needed rather
 *  than one being the real control: a divider is a place *in a picture*, so
 *  putting it by eye on the picture is the natural way to say where the snake's
 *  head ends, and a spin box is the only way to say it again exactly or to say
 *  it with a keyboard.
 */
class BrushSourceStrip : public QWidget
{
    Q_OBJECT
public:
    explicit BrushSourceStrip(QWidget *parent = nullptr);

    void setSource(const QImage &pixels);
    /** All four handles at once, as fractions: the trims of the source's width,
     *  the splits of what is left after them. */
    void setHandles(qreal trimLeft, qreal trimRight, qreal headSplit, qreal tailSplit);
    /** Whether the two dividers are shown and grabbable at all. */
    void setThreePart(bool on);

    QSize sizeHint() const override;

Q_SIGNALS:
    /** One handle has been dragged. The four are sent together because they
     *  constrain each other — a trim that swallowed a divider would leave the
     *  panel showing a head that is not there. */
    void handlesMoved(qreal trimLeft, qreal trimRight, qreal headSplit, qreal tailSplit);

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

private:
    enum class Handle { None, TrimLeft, TrimRight, Head, Tail };

    /** Where each handle sits, in widget x. */
    qreal xFor(Handle h) const;
    Handle nearest(qreal x) const;
    void moveTo(Handle h, qreal x);

    QImage m_source;
    qreal m_trimLeft = 0;
    qreal m_trimRight = 0;
    qreal m_headSplit = 0;
    qreal m_tailSplit = 1;
    bool m_threePart = false;
    Handle m_dragging = Handle::None;
};

/** A stroke of the brush as it stands, which is the only honest preview of one:
 *  every control in the dialog changes the *shape of some ink*, and a form full
 *  of numbers says nothing about what that shape is. */
class BrushPreview : public QWidget
{
    Q_OBJECT
public:
    explicit BrushPreview(QWidget *parent = nullptr);

    void setBrush(const Doc::BrushDef &b, const QImage &source);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    Doc::BrushDef m_brush;
    QImage m_source;
};

/** §10.3's brush editor — FORMATS §30.12.
 *
 *  Reached by double-clicking a brush in the gallery, and by the gallery's own
 *  context menu ▸ Add Stroke Brush… / Add Spray… (g. 56's right-click). Two
 *  entry points into one dialog rather than Serif's two dialogs, because both
 *  of them edit the same `Doc::BrushDef` and a second dialog would have been a
 *  second place for the same eleven controls to drift.
 *
 *  Like ContourDialog, FxDialog and RoughenDialog it **does not touch the
 *  document**: it answers with a `BrushDef` and, when one was browsed for, the
 *  pixels behind it, and the caller puts both through `Editor::addBrush` — so
 *  OK is one undo entry and Cancel leaves nothing behind.
 *
 *  There is no category control, and that is a cost rather than an oversight.
 *  A brush the document carries *is* in My Brushes — `Brushes::available()`
 *  says so by overwriting the field, and the panel's eight categories are the
 *  spec's eight (§10.3) — so a free-text category would be a box whose value
 *  the gallery has nowhere to show. g. 56's right-click also makes a new
 *  category; that needs a category list in the document and is not this card.
 */
class BrushDialog : public QDialog
{
    Q_OBJECT
public:
    /** Which of g. 56's two right-click commands opened this. The kind is not
     *  stored on the brush: it only decides which controls are worth showing
     *  and what a *new* brush starts as — a stroke brush is a tight ribbon that
     *  follows the line, a spray is a loose scatter that does not. A brush that
     *  has been edited into the other shape is simply that brush. */
    enum class Kind { Stroke, Spray };

    BrushDialog(Kind kind, const Doc::BrushDef &start, QWidget *parent = nullptr);

    /** The brush as the controls now describe it. */
    Doc::BrushDef brush() const;
    /** The source image chosen in this sitting, or a null one when the brush
     *  keeps whatever pixels it arrived with. */
    QImage source() const { return m_sourceIsNew ? m_source : QImage(); }

    /** Browse…, through a seam for the reason MainWindow's file dialogs are
     *  behind one: a `QFileDialog` static under the offscreen platform has
     *  nobody to answer it and wedges the whole suite
     *  (`tools/check-dialog-seams.mjs`). Answers the chosen paths, empty for
     *  cancel. */
    std::function<QStringList()> imageChooser;

    // Driven by the test, and by the widgets.
    void setBrushName(const QString &name);
    /** @a isNew false for the pixels the brush arrived with, which the strip
     *  and the preview need to draw but which are already in the asset store —
     *  so `source()` keeps answering null and OK does not re-encode them. */
    void setSource(const QImage &pixels, bool isNew = true);
    void setTrim(qreal left, qreal right);
    void setThreePart(bool on);
    void setSplits(qreal head, qreal tail);
    void setBodyRepeat(Doc::BrushRepeat r);
    void setMinimumPressure(qreal fraction);
    void setSpacing(qreal multipleOfWidth);
    void setJitterAlong(qreal multipleOfWidth);
    void setScatter(qreal multipleOfWidth);
    void setSizeJitter(qreal fraction);
    void setOpacity(qreal fraction);
    void setRotation(qreal degrees);

private:
    void browse();
    /** Push the current numbers at the strip and the preview, and enable the
     *  controls the brush can actually use. One function, called from every
     *  widget, because a dialog whose preview is refreshed from twelve places
     *  is a dialog with a control that forgot. */
    void sync();

    Kind m_kind;
    Doc::BrushDef m_start;
    QImage m_source;
    /** Whether `m_source` is a *new* image or just the one the brush arrived
     *  with, decoded so the strip has something to draw. Only a new one is
     *  handed back for the asset store. */
    bool m_sourceIsNew = false;

    QLineEdit *m_name = nullptr;
    QLabel *m_sourceName = nullptr;
    BrushSourceStrip *m_strip = nullptr;
    BrushPreview *m_preview = nullptr;

    QSpinBox *m_trimLeft = nullptr;
    QSpinBox *m_trimRight = nullptr;
    QCheckBox *m_threePart = nullptr;
    QSpinBox *m_head = nullptr;
    QSpinBox *m_tail = nullptr;
    QComboBox *m_repeat = nullptr;
    QSpinBox *m_minPressure = nullptr;

    QDoubleSpinBox *m_spacing = nullptr;
    QDoubleSpinBox *m_jitterAlong = nullptr;
    QDoubleSpinBox *m_scatter = nullptr;
    QSpinBox *m_sizeJitter = nullptr;
    QSpinBox *m_opacity = nullptr;
    QSpinBox *m_rotation = nullptr;

    QLabel *m_readout = nullptr;
    bool m_syncing = false;
};
