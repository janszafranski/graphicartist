#pragma once

#include "doc/Doc.h"

#include <QAbstractButton>
#include <QImage>
#include <QVector>
#include <QWidget>

// The composite controls of the Colour, Swatch, Line and Transparency panels —
// UI-SPEC §10.3's `compound` and `grid` types.
//
// The rest of the chrome is generated straight from the spec's control tables,
// but a colour wheel is not a combo box: these four are hand-built widgets that
// the generated panel bodies drop into the slot the spec declares. They know
// about Doc::Paint and nothing else, so the same swatch draws a solid, a
// gradient and a transparency ramp.

class QLineEdit;
class QStackedWidget;

// The Colour panel's own pieces, defined in ColourWidgets.cpp.
class ColourWheel;
class ColourBox;
class SliderRow;

/** A button showing a Doc::Paint — a colour, or a gradient as its real ramp —
 *  over a checkerboard, so transparency is visible rather than implied. */
class PaintSwatch : public QAbstractButton
{
    Q_OBJECT
public:
    explicit PaintSwatch(int side, QWidget *parent = nullptr);

    /** @a preview is the pixels to draw instead of asking @a p for a brush,
     *  and only a §7.14 bitmap fill ever needs one: its pixels live in
     *  `Document::assets` and a widget has no document (FORMATS §13.13). Null
     *  for every other paint, which renders itself. */
    void setPaint(const Doc::Paint &p, const QImage &preview = QImage());
    const Doc::Paint &paint() const { return m_paint; }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    Doc::Paint m_paint;
    QImage m_preview;
};

/** §10.3's "Line / Fill swatch pair": two overlapping swatches, the front one
 *  being what the Colour panel edits, with link, swap and none beside them. */
class SwatchPair : public QWidget
{
    Q_OBJECT
public:
    explicit SwatchPair(QWidget *parent = nullptr);

    bool fillActive() const { return m_fillFront; }
    void setFillActive(bool on);
    bool linked() const;
    /** @a fillPreview and @a linePreview are `PaintSwatch::setPaint`'s: the
     *  pixels of a §7.14 bitmap fill, which a widget cannot resolve itself. */
    void setPaints(const Doc::Paint &fill, const Doc::Paint &line,
                   const QImage &fillPreview = QImage(),
                   const QImage &linePreview = QImage());
    Doc::Paint activePaint() const;

Q_SIGNALS:
    /** The user brought one of the two to the front. */
    void activeChanged(bool fillActive);
    void swapRequested();
    void noneRequested();

private:
    void relayout();

    PaintSwatch *m_fill = nullptr;
    PaintSwatch *m_line = nullptr;
    QAbstractButton *m_link = nullptr;
    bool m_fillFront = true;
};

/** The seven colour models of the Colour panel (§10.3).
 *
 *  Every model edits the same colour, so switching model mid-pick keeps the
 *  colour and only changes how it is being steered. */
class ColourBody : public QWidget
{
    Q_OBJECT
public:
    enum class Model { Wheel, Box, HslSliders, RgbSliders, Hex, CmykSliders, Tinting };

    explicit ColourBody(QWidget *parent = nullptr);

    /** Resolve one of the spec's Colour Model drop-down entries. */
    static bool modelFromName(const QString &name, Model *out);
    static QStringList modelNames();

    Model model() const { return m_model; }
    void setModel(Model m);

    QColor colour() const { return m_colour; }
    /** Show @a c without emitting — how the panel follows the selection. */
    void setColour(const QColor &c);

    /** The widget the current model is steered through, so the GUI test can
     *  click the wheel rather than call a setter and pretend. */
    QWidget *modelWidget() const;

Q_SIGNALS:
    void colourPicked(const QColor &c);

private:
    void emitColour(const QColor &c);
    void syncControls();

    Model m_model = Model::Wheel;
    QColor m_colour = QColor(0x3f, 0x8e, 0xf0);
    QColor m_tintBase = QColor(0x3f, 0x8e, 0xf0);
    QStackedWidget *m_stack = nullptr;
    bool m_syncing = false;
    ColourWheel *m_wheel = nullptr;
    ColourBox *m_box = nullptr;
    QVector<SliderRow *> m_hsl, m_rgb, m_cmyk;
    QLineEdit *m_hex = nullptr;
    SliderRow *m_tint = nullptr;
};

/** A grid of paint cells: the Swatch panel's palette, the Colour panel's Recent
 *  row, and the Transparency panel's gallery of ramps. */
class PaintGrid : public QWidget
{
    Q_OBJECT
public:
    PaintGrid(int cell, QWidget *parent = nullptr);

    /** @a previews is parallel to @a paints and may be shorter or full of null
     *  images: a cell with one draws it, a cell without one asks its paint for
     *  a brush. That is what lets the Bitmap gallery show textures whose pixels
     *  are not in any document yet (FORMATS §13.13) — and it is also why those
     *  cells show one copy scaled to the cell rather than a tiling, which is
     *  the right thing for a photograph and the wrong thing for a hatch. */
    void setPaints(const QVector<Doc::Paint> &paints,
                   const QVector<QImage> &previews = QVector<QImage>());
    const QVector<Doc::Paint> &paints() const { return m_paints; }
    int count() const { return m_paints.size(); }

    /** Pick cell @a index as if it had been clicked. The tests use this; so
     *  does dropping a swatch from elsewhere. */
    void pick(int index);

Q_SIGNALS:
    void picked(const Doc::Paint &p);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    QSize sizeHint() const override;
    bool event(QEvent *e) override;

private:
    int indexAt(QPoint pos) const;
    int columns() const;

    QVector<Doc::Paint> m_paints;
    QVector<QImage> m_previews;
    int m_cell;
    int m_hover = -1;
};

/** Named palettes for the Swatch panel. The document palette is computed from
 *  the drawing itself, the rest are ours. */
namespace Palettes {

/** The built-in palettes — the ones this application computes or generates. A
 *  palette of *yours* is in the document (FORMATS §40.1) and is not in here;
 *  the Swatch panel shows the two lists one after the other. */
QStringList names();
/** @a document is the colours actually used in the drawing, for the
 *  "Document Palette" entry; ignored for the others. */
QVector<Doc::Paint> paints(const QString &name, const QVector<QColor> &document);

/** Colours actually used in the drawing's active page, bottom to top, each
 *  once — the Document Palette of §10.3, which is the one palette that is
 *  computed rather than stored.
 *
 *  Here rather than in the Swatch panel because two callers want it now: the
 *  panel, and Palette menu ▸ Import…, which reads the colours out of a drawing
 *  that carries no palettes of its own (FORMATS §40.5). */
QVector<QColor> documentColours(const Doc::Document &d);

/** The four automatic gradients of §10.3, tracking @a base. */
QVector<Doc::Paint> automaticGradients(const QColor &base);

/** The rest of g. 102's list — Square, Three Colour, Four Colour and Mesh —
 *  tracking @a base the same way. Kept apart from `automaticGradients` rather
 *  than appended to it because §10.3 names *four* automatic gradients and says
 *  they are the category's first four cells; these follow them. */
QVector<Doc::Paint> gradientShapes(const QColor &base);

/** The transparency gallery: ramps from opaque to clear and back. */
QVector<Doc::Paint> transparencyRamps();

} // namespace Palettes
