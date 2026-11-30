#pragma once

#include <QColor>
#include <QImage>
#include <QMap>
#include <QMarginsF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>

// Filter effects: FEATURE-PARITY §H, UI-SPEC §7.31, docs/FORMATS.md §19.
//
// An effect stack is a live, ordered, re-editable list on the object. Nothing
// is ever baked into the geometry or the pixels: the stack is rendered on the
// way to the screen, so turning an effect off restores exactly what was there
// before it, and reordering two effects is a swap in a vector.
//
// **Parameters are a schema, not fields.** Each kind declares its parameters —
// key, label, range, default, suffix — and an Effect carries a sparse map of
// the ones that differ from their defaults. That is the same move the rest of
// this application makes with `spec/ui-spec.json`: the Filter Effects dialog
// and §7.31's "Parameter 1–3" sliders are *generated* from the schema, so
// adding a kind here puts it in the UI, in the file format and in the style
// library with no widget code to write. It is also why a file written by a
// later build loses only the parameters this one does not know, rather than
// the whole effect.
namespace Fx {

/** The effects of §H. Order is the menu order and is also the order they are
 *  offered in; it is *not* the order they are applied in, which is whatever
 *  the object's stack says. */
enum class Kind {
    // 2D (g. 128)
    DropShadow,
    InnerShadow,
    OuterGlow,
    InnerGlow,
    Bevel,
    Emboss,
    Blur,
    Feather,
    Outline,
    ColourFill,
    Reflection,
    Trail,
    // 3D (g. 129) — one kind, because lighting, the bevel profile, the texture
    // and the pattern depth are four knobs on one shaded height map rather
    // than four independent passes.
    ThreeD,
};

QString kindName(Kind k);
QString kindLabel(Kind k);
/** The icon id for @a k — "fx-drop-shadow". Derived from the file-format name
 *  rather than listed again, so a kind cannot exist without an icon id and the
 *  icon lint catches a missing file. */
QString kindIcon(Kind k);
bool kindFromName(const QString &name, Kind *out);
/** Every kind in menu order. */
const QVector<Kind> &allKinds();

/** One parameter of one kind. `min`/`max` are the slider's ends in the unit
 *  `suffix` names; a parameter in document pixels is scaled by the render
 *  scale, one in degrees or per cent is not. */
struct Param
{
    QString key;
    QString label;
    qreal min = 0;
    qreal max = 100;
    qreal def = 0;
    QString suffix;
    /** True when the value is a length in document pixels and must be
     *  multiplied by the render scale. Getting this wrong is the difference
     *  between a shadow that stays attached when you zoom and one that
     *  crawls. */
    bool isLength = false;
};

/** @a k's parameters, in the order the dialog shows them. The first three are
 *  what §7.31's row exposes, so the schema's order decides which three a user
 *  gets without opening the dialog — put the ones that matter first. */
const QVector<Param> &schema(Kind k);

/** The parameter named @a key, or nullptr. */
const Param *param(Kind k, const QString &key);

/** True when @a k paints with a colour of its own. */
bool hasColour(Kind k);
/** The colour a newly added @a k starts with. */
QColor defaultColour(Kind k);

struct Effect
{
    Kind kind = Kind::DropShadow;
    bool enabled = true;
    QColor colour;
    /** Sparse: only values that differ from the schema default. Read through
     *  value(), never directly. */
    QMap<QString, qreal> params;

    bool operator==(const Effect &o) const;
    bool operator!=(const Effect &o) const { return !(*this == o); }

    /** @a key's value, or its schema default when unset. An unknown key
     *  answers 0 rather than asserting: a file from a later build can name a
     *  parameter this one has never heard of. */
    qreal value(const QString &key) const;
    void set(const QString &key, qreal v);
    /** Back to the schema defaults, keeping the kind and the enabled flag. */
    void reset();

    /** A new effect of @a k with its default colour and no parameters set. */
    static Effect make(Kind k);
};

/** A one-line description for the stack list and the hint bar: "Drop Shadow —
 *  4.0px, 45°". Generated from the schema, so it cannot fall behind it. */
QString describe(const Effect &e);

// ---------------------------------------------------------------- padding ---

/** How far past @a localSize an effect stack paints, in the same units as
 *  @a localSize. The render needs this *before* it allocates the layer, which
 *  is why it is a separate function and why Reflection — the one effect whose
 *  reach depends on the object's own height — takes the size.
 *
 *  Deliberately generous: a shadow clipped by its own layer is a visible
 *  defect, while an over-wide layer only costs memory. */
QMarginsF padding(const QVector<Effect> &stack, QSizeF localSize);

/** True when anything in @a stack is enabled — the test the renderer uses to
 *  decide whether to allocate a layer at all. An object whose every effect is
 *  switched off must take the ordinary path, or switching the last one off
 *  would still cost a full offscreen render. */
bool active(const QVector<Effect> &stack);

// ----------------------------------------------------------------- render ---

/** Run @a stack over @a layer in place.
 *
 *  @a layer must be ARGB32_Premultiplied and must already carry the padding
 *  `padding()` asked for; @a artwork is where the unpadded artwork sits inside
 *  it, in layer pixels. The reflection needs it to know which edge to mirror
 *  about, and the gradient feather to know what it is a gradient across — an
 *  effect cannot read either off a padded layer.
 *
 *  @a scale converts a parameter in document pixels into layer pixels. It is
 *  the object's own world scale times the device pixel ratio, so a shadow
 *  scales with the zoom and with the object, and is crisp on a 2× display. */
void apply(QImage &layer, const QVector<Effect> &stack, qreal scale,
           const QRectF &artwork);

// ------------------------------------------------------------- primitives ---
// Public because the tests pin them directly and because the 3D effect, the
// bevel and the outline are all built out of the same two.

/** A separable three-pass box blur, which is a close enough approximation of a
 *  Gaussian for this and is O(pixels) rather than O(pixels × radius). Operates
 *  on all four premultiplied channels. */
void blur(QImage &img, qreal radius);

/** Euclidean distance, in pixels, from every pixel to the nearest pixel whose
 *  alpha is at least half. Negative inside the shape, positive outside — a
 *  signed distance field.
 *
 *  Exact (Felzenszwalb's separable squared-distance transform), not a blur
 *  threshold, which is what lets Outline put its edge at exactly the width
 *  asked for and gives the bevel a height map with no banding. */
QVector<float> distanceField(const QImage &img);

} // namespace Fx
