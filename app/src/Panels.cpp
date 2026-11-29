#include "Panels.h"

#include "CanvasView.h"
#include "ColourWidgets.h"
#include "StudioDock.h"
#include "UiSpec.h"
#include "Tokens.h"
#include "doc/Editor.h"
#include "render/Arrows.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QSpinBox>

using Doc::Arrow;
using Doc::Paint;
using Doc::Stroke;
using Doc::StrokeAlign;

namespace {

/** A line-width field is in points; the document is in pixels of 1/96 inch. */
qreal ptToPx(qreal pt)
{
    return Geom::fromUnit(pt, Geom::Unit::Pt);
}

qreal pxToPt(qreal px)
{
    return Geom::toUnit(px, Geom::Unit::Pt);
}

/** A readable name for an arrowhead, for the two drop-downs. */
QString arrowTitle(Arrow a)
{
    const QString raw = Doc::arrowName(a);
    return raw.left(1).toUpper() + raw.mid(1);
}

QPixmap arrowPreview(Arrow a)
{
    QPixmap pm(44, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = Tokens::colour(QStringLiteral("text"));
    p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(2, 7), QPointF(32, 7));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.translate(32, 7);
    p.drawPath(Arrows::path(a, 1.6));
    return pm;
}

QPixmap dashPreview(const QVector<qreal> &pattern)
{
    QPixmap pm(56, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    QPen pen(Tokens::colour(QStringLiteral("text")), 2, Qt::SolidLine, Qt::FlatCap);
    if (!pattern.isEmpty())
        pen.setDashPattern(pattern);
    p.setPen(pen);
    p.drawLine(1, 6, 55, 6);
    return pm;
}

/** A complete `#RRGGBB`, and nothing shorter.
 *
 *  The Hex field carries an input mask, so halfway through typing it holds
 *  "#22    " — and Qt reads "#225" as a *valid* three-digit colour, so a field
 *  that accepted whatever parsed would apply #222255 on the third keystroke and
 *  leave an undo entry behind for it. */
bool completeHex(const QString &text, QColor *out)
{
    const QString t = text.trimmed();
    if (t.size() != 7 || !t.startsWith(QLatin1Char('#')))
        return false;
    const QColor c(t);
    if (!c.isValid())
        return false;
    *out = c;
    return true;
}

/** Show a value in a field without disturbing what is being typed into it.
 *
 *  Panels follow the selection, and an edit made *from* a panel changes the
 *  selection, so sync() runs while the user is still in the field. Writing to
 *  it then moves the cursor and the next keystroke lands in the wrong place:
 *  typing "12" into the width field became "1", then "1.00", then "1.002".
 *
 *  The test that matters is numeric, not textual — "12" and "12.00" are the
 *  same width, and refusing to rewrite the field in that case needs no idea of
 *  where the keyboard focus is (which under an offscreen platform is not a
 *  thing that can be relied on anyway). */
void showText(QLineEdit *field, const QString &text)
{
    if (!field || field->hasFocus() || field->text() == text)
        return;
    bool haveOld = false;
    bool haveNew = false;
    const qreal oldValue = field->text().toDouble(&haveOld);
    const qreal newValue = text.toDouble(&haveNew);
    if (haveOld && haveNew && qAbs(oldValue - newValue) < 0.005)
        return;
    field->setText(text);
}

/** Colours actually used in the drawing, bottom to top, each once — the
 *  Document Palette of §10.3. */
QVector<QColor> documentColours(const Doc::Document &d)
{
    QVector<QColor> out;
    const auto note = [&out](const Paint &p) {
        if (p.kind == Paint::None)
            return;
        const auto add = [&out](const QColor &c) {
            for (const QColor &seen : out) {
                if (seen.rgb() == c.rgb())
                    return;
            }
            out.push_back(c);
        };
        if (p.isGradient()) {
            for (const Doc::Stop &s : p.stops)
                add(s.colour);
        } else {
            add(p.colour);
        }
    };
    std::function<void(const Doc::Node &)> walk = [&](const Doc::Node &n) {
        if (n.type == Doc::NodeType::Group) {
            for (const Doc::Node &c : n.children)
                walk(c);
            return;
        }
        note(n.fill);
        note(n.stroke.paint);
    };
    if (const Doc::Page *page = d.page()) {
        for (const Doc::Layer &l : page->layers) {
            for (const Doc::Node &n : l.children)
                walk(n);
        }
    }
    return out;
}

} // namespace

Panels::Panels(Editor *editor, CanvasView *canvas, StudioDock *dock, QObject *parent)
    : QObject(parent)
    , m_editor(editor)
    , m_canvas(canvas)
    , m_dock(dock)
{
}

void Panels::hint(const QString &text)
{
    if (onHint)
        onHint(text);
}

void Panels::claim(const QString &panel, const QString &label)
{
    QStringList &list = m_claimed[panel];
    if (!list.contains(label))
        list << label;
}

QStringList Panels::inertLabels(const QString &panel) const
{
    const UiSpec::Panel *spec = UiSpec::panel(panel);
    if (!spec)
        return {};
    const QStringList claimed = m_claimed.value(panel);
    QStringList out;
    for (const UiSpec::Control &c : spec->controls) {
        if (!claimed.contains(c.label))
            out << c.label;
    }
    return out;
}

void Panels::applyPaint(const Paint &p)
{
    // One rule for where a colour lands: the front swatch of the pair, or both
    // when the link is on. The canvas's own default style follows, so the next
    // shape drawn uses what was just chosen even with nothing selected.
    const bool toFill = m_fillActive || m_linked;
    const bool toLine = !m_fillActive || m_linked;
    if (toFill) {
        m_editor->setFill(p);
        m_canvas->setFillPaint(p);
    }
    if (toLine) {
        m_editor->setStrokePaint(p);
        Stroke s = m_canvas->strokeStyle();
        s.paint = p;
        m_canvas->setStrokeStyle(s);
    }
    if (!p.isGradient())
        noteRecent(p.colour);
    sync();
}

void Panels::noteRecent(const QColor &c)
{
    m_picked = c;
    m_recent.removeIf([&c](const QColor &seen) { return seen.rgb() == c.rgb(); });
    m_recent.prepend(c);
    while (m_recent.size() > 12)
        m_recent.removeLast();
}

void Panels::rebuildSwatchGrid()
{
    auto *grid = qobject_cast<PaintGrid *>(
            m_dock->control(QStringLiteral("Swatch"), QStringLiteral("Swatch grid")));
    if (!grid)
        return;

    if (m_swatchCategory == QLatin1String("Gradient")) {
        const Paint active = m_fillActive ? m_canvas->fillPaint() : m_canvas->strokeStyle().paint;
        const QColor base = active.kind == Paint::None ? QColor(0x3f, 0x8e, 0xf0)
                                                       : active.effective();
        QVector<Paint> cells = Palettes::automaticGradients(base);
        // Then the same four between each palette colour and white, so the
        // category is a palette rather than four cells.
        for (const Paint &solid : Palettes::paints(m_palette, documentColours(m_editor->doc()))) {
            cells.push_back(Paint::gradient(Paint::Linear, solid.colour, solid.colour.lighter(185)));
            cells.push_back(Paint::gradient(Paint::Elliptical, solid.colour, solid.colour.lighter(185)));
        }
        grid->setPaints(cells);
        return;
    }
    if (m_swatchCategory != QLatin1String("Solid")) {
        // Bitmap, Plasma and Vector fills are not implemented, so the category
        // shows nothing rather than showing solids under a false label.
        grid->setPaints({});
        hint(tr("Swatch — %1 fills are not implemented yet (FEATURE-PARITY §D)")
                     .arg(m_swatchCategory));
        return;
    }
    if (m_palette == QLatin1String("My Palette")) {
        QVector<Paint> cells;
        for (const QColor &c : m_mine)
            cells.push_back(Paint::solid(c));
        grid->setPaints(cells);
        return;
    }
    grid->setPaints(Palettes::paints(m_palette, documentColours(m_editor->doc())));
}

void Panels::rebuildMyPalette()
{
    if (m_palette == QLatin1String("My Palette"))
        rebuildSwatchGrid();
}

// ------------------------------------------------------------------ wiring ---

void Panels::wire(const QString &panel, QWidget *body)
{
    Q_UNUSED(body);
    if (m_wired.contains(panel))
        return;
    m_wired << panel;

    StudioDock *dock = m_dock;
    Editor *ed = m_editor;

    // The same small vocabulary of lookups the context toolbar's wiring uses.
    const auto button = [dock, &panel](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                dock->control(panel, QLatin1String(label),
                              member ? QString(QLatin1String(member)) : QString()));
    };
    const auto combo = [dock, &panel](const char *label, const char *member = nullptr) {
        return qobject_cast<QComboBox *>(
                dock->control(panel, QLatin1String(label),
                              member ? QString(QLatin1String(member)) : QString()));
    };
    const auto field = [dock, &panel](const char *label) {
        return qobject_cast<QLineEdit *>(dock->control(panel, QLatin1String(label)));
    };
    const auto spin = [dock, &panel](const char *label) {
        return qobject_cast<QSpinBox *>(dock->control(panel, QLatin1String(label)));
    };
    const auto onClick = [this, &panel](QAbstractButton *b, const char *label,
                                        std::function<void()> run) {
        if (!b)
            return;
        claim(panel, QLatin1String(label));
        connect(b, &QAbstractButton::clicked, this, [run] { run(); });
    };
    const auto onPick = [this, &button, &onClick](const char *label, const char *member,
                                                  std::function<void()> run) {
        onClick(button(label, member), label, std::move(run));
    };
    const auto onField = [this, &field, &panel](const char *label,
                                                std::function<void(qreal)> run) {
        auto *edit = field(label);
        if (!edit)
            return;
        claim(panel, QLatin1String(label));
        connect(edit, &QLineEdit::textChanged, this, [this, run](const QString &text) {
            if (m_syncing)
                return;
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (ok)
                run(v);
        });
    };

    const auto wirePair = [this, dock, &panel, ed] {
        auto *pair = qobject_cast<SwatchPair *>(
                dock->control(panel, QStringLiteral("Line / Fill swatch pair")));
        if (!pair)
            return;
        claim(panel, QStringLiteral("Line / Fill swatch pair"));
        connect(pair, &SwatchPair::activeChanged, this, [this](bool fill) {
            m_fillActive = fill;
            hint(fill ? tr("Colour — editing the fill") : tr("Colour — editing the line"));
            rebuildSwatchGrid();
            sync();
        });
        connect(pair, &SwatchPair::swapRequested, this, [this, ed] {
            const Paint fill = m_canvas->fillPaint();
            Stroke stroke = m_canvas->strokeStyle();
            const Paint line = stroke.paint;
            m_canvas->setFillPaint(line);
            stroke.paint = fill;
            m_canvas->setStrokeStyle(stroke);
            // On the selection, the swap is per object: each one exchanges its
            // own two paints, which is not the same as applying the panel's.
            ed->mutateNodes(tr("Swap fill and line"), QString(), [](Doc::Node &n) {
                std::swap(n.fill, n.stroke.paint);
            });
            sync();
        });
        connect(pair, &SwatchPair::noneRequested, this, [this] {
            applyPaint(Paint::none());
        });
    };

    if (panel == QLatin1String("Colour")) {
        wirePair();

        auto *body2 = qobject_cast<ColourBody *>(
                dock->control(panel, QStringLiteral("Model body")));
        if (body2) {
            claim(panel, QStringLiteral("Model body"));
            connect(body2, &ColourBody::colourPicked, this, [this](const QColor &c) {
                if (m_syncing)
                    return;
                applyPaint(Paint::solid(c));
            });
        }
        if (auto *model = combo("Colour Model")) {
            claim(panel, QStringLiteral("Colour Model"));
            model->clear();
            model->addItems(ColourBody::modelNames());
            model->setCurrentIndex(0);
            model->setFixedWidth(150);
            connect(model, &QComboBox::currentTextChanged, this, [body2](const QString &name) {
                ColourBody::Model m = ColourBody::Model::Wheel;
                if (body2 && ColourBody::modelFromName(name, &m))
                    body2->setModel(m);
            });
        }
        if (auto *hex = field("Hex")) {
            claim(panel, QStringLiteral("Hex"));
            hex->setInputMask(QStringLiteral("\\#HHHHHH"));
            connect(hex, &QLineEdit::textEdited, this, [this](const QString &text) {
                QColor c;
                if (completeHex(text, &c))
                    applyPaint(Paint::solid(c));
            });
        }
        onField("Opacity", [ed](qreal v) { ed->setOpacity(qBound(0.0, v / 100.0, 1.0)); });
        onClick(button("Colour Picker"), "Colour Picker", [this] {
            if (onSelectTool)
                onSelectTool(QStringLiteral("colour-picker"));
        });
        if (auto *recent = qobject_cast<PaintGrid *>(
                    dock->control(panel, QStringLiteral("Recent")))) {
            claim(panel, QStringLiteral("Recent"));
            connect(recent, &PaintGrid::picked, this,
                    [this](const Paint &p) { applyPaint(p); });
        }
        // Picked Colour reports rather than chooses, so it has no signal to
        // connect — sync() keeps it showing the last colour picked.
        if (dock->control(panel, QStringLiteral("Picked Colour")))
            claim(panel, QStringLiteral("Picked Colour"));
        // Blend Mode is specified but there is no blend field in the document
        // model, so it is left inert rather than made to look as if it works.
        if (auto *blend = combo("Blend Mode"))
            blend->setToolTip(tr("Blend Mode — not implemented yet (FEATURE-PARITY §D)"));
    }

    if (panel == QLatin1String("Swatch")) {
        wirePair();
        if (auto *palette = combo("Palette")) {
            claim(panel, QStringLiteral("Palette"));
            palette->clear();
            palette->addItems(Palettes::names() << QStringLiteral("My Palette"));
            palette->setCurrentText(m_palette);
            palette->setFixedWidth(150);
            connect(palette, &QComboBox::currentTextChanged, this, [this](const QString &name) {
                m_palette = name;
                rebuildSwatchGrid();
            });
        }
        for (const QString &category :
             {QStringLiteral("Solid"), QStringLiteral("Gradient"), QStringLiteral("Bitmap"),
              QStringLiteral("Plasma"), QStringLiteral("Vector")}) {
            auto *b = qobject_cast<QAbstractButton *>(
                    dock->control(panel, QStringLiteral("Category"), category));
            if (!b)
                continue;
            claim(panel, QStringLiteral("Category"));
            connect(b, &QAbstractButton::clicked, this, [this, category] {
                m_swatchCategory = category;
                rebuildSwatchGrid();
            });
        }
        if (auto *grid = qobject_cast<PaintGrid *>(
                    dock->control(panel, QStringLiteral("Swatch grid")))) {
            claim(panel, QStringLiteral("Swatch grid"));
            connect(grid, &PaintGrid::picked, this, [this](const Paint &p) { applyPaint(p); });
        }
        onPick("Add / Delete / Rename", "Add", [this] {
            const Paint active = m_fillActive ? m_canvas->fillPaint()
                                              : m_canvas->strokeStyle().paint;
            if (active.kind == Paint::None)
                return;
            m_mine.push_back(active.effective());
            m_palette = QStringLiteral("My Palette");
            if (auto *box = qobject_cast<QComboBox *>(
                        m_dock->control(QStringLiteral("Swatch"), QStringLiteral("Palette"))))
                box->setCurrentText(m_palette);
            rebuildSwatchGrid();
            hint(tr("My Palette — %1 swatch(es)").arg(m_mine.size()));
        });
        onPick("Add / Delete / Rename", "Delete", [this] {
            if (m_mine.isEmpty())
                return;
            m_mine.removeLast();
            rebuildMyPalette();
            hint(tr("My Palette — %1 swatch(es)").arg(m_mine.size()));
        });
        rebuildSwatchGrid();
    }

    if (panel == QLatin1String("Line")) {
        // Line Style. Four of the seven are brush and effect work that does not
        // exist yet; they say so instead of doing something else.
        onPick("Line Style", "None", [this, ed] {
            ed->setStrokePaint(Paint::none());
            Stroke s = m_canvas->strokeStyle();
            s.paint = Paint::none();
            m_canvas->setStrokeStyle(s);
        });
        onPick("Line Style", "Solid", [this, ed] {
            ed->mutateStroke(tr("Solid line"), QString(), [](Stroke &s) {
                s.dash.clear();
                if (s.paint.kind == Paint::None)
                    s.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
            });
            Stroke s = m_canvas->strokeStyle();
            s.dash.clear();
            m_canvas->setStrokeStyle(s);
        });
        onPick("Line Style", "Dash", [this, ed] {
            const QVector<qreal> pattern =
                    Doc::Dashes::presets().at(qBound(1, m_dashPreset, 7)).pattern;
            ed->mutateStroke(tr("Dashed line"), QString(),
                             [pattern](Stroke &s) { s.dash = pattern; });
            Stroke s = m_canvas->strokeStyle();
            s.dash = pattern;
            m_canvas->setStrokeStyle(s);
        });
        for (const char *member : {"Double", "Calligraphic", "Brush Stroke", "Edge Effect"}) {
            const QString name = QLatin1String(member);
            onPick("Line Style", member, [this, name] {
                hint(tr("Line Style — %1 is not implemented yet (FEATURE-PARITY §D)").arg(name));
            });
        }

        if (auto *variations = combo("Style variations")) {
            claim(panel, QStringLiteral("Style variations"));
            variations->clear();
            for (const Doc::Dashes::Preset &preset : Doc::Dashes::presets())
                variations->addItem(dashPreview(preset.pattern), preset.name);
            variations->setIconSize(QSize(56, 12));
            variations->setFixedWidth(150);
            variations->setCurrentIndex(m_dashPreset);
            connect(variations, &QComboBox::currentIndexChanged, this, [this, ed](int at) {
                if (m_syncing)
                    return;
                m_dashPreset = at;
                const QVector<qreal> pattern = Doc::Dashes::presets().at(at).pattern;
                ed->mutateStroke(tr("Dash pattern"), QString(),
                                 [pattern](Stroke &s) { s.dash = pattern; });
                Stroke s = m_canvas->strokeStyle();
                s.dash = pattern;
                m_canvas->setStrokeStyle(s);
            });
        }

        onField("Width", [this, ed](qreal pt) {
            ed->setStrokeWidth(ptToPx(pt));
            Stroke s = m_canvas->strokeStyle();
            s.width = ptToPx(pt);
            s.hairline = false;
            m_canvas->setStrokeStyle(s);
        });
        if (auto *width = field("Width")) {
            // The literal `Hairline` the spec puts at the bottom of the range.
            connect(width, &QLineEdit::textChanged, this, [this, ed](const QString &text) {
                if (m_syncing
                    || text.trimmed().compare(QStringLiteral("hairline"), Qt::CaseInsensitive) != 0)
                    return;
                ed->mutateStroke(tr("Hairline"), QString(), [](Stroke &s) { s.hairline = true; });
                Stroke s = m_canvas->strokeStyle();
                s.hairline = true;
                m_canvas->setStrokeStyle(s);
            });
        }

        const auto wireArrow = [this, &combo, &panel, ed](const char *member, bool start) {
            auto *box = combo("Start cap / End cap", member);
            if (!box)
                return;
            claim(panel, QStringLiteral("Start cap / End cap"));
            box->clear();
            for (Arrow a : Doc::allArrows())
                box->addItem(arrowPreview(a), arrowTitle(a));
            box->setIconSize(QSize(44, 14));
            box->setFixedWidth(118);
            connect(box, &QComboBox::currentIndexChanged, this, [this, ed, start](int at) {
                if (m_syncing)
                    return;
                const QVector<Arrow> all = Doc::allArrows();
                if (at < 0 || at >= all.size())
                    return;
                const Arrow a = all.at(at);
                ed->mutateStroke(start ? tr("Start cap") : tr("End cap"), QString(),
                                 [a, start](Stroke &s) {
                                     if (start)
                                         s.startArrow = a;
                                     else
                                         s.endArrow = a;
                                 });
                Stroke s = m_canvas->strokeStyle();
                if (start)
                    s.startArrow = a;
                else
                    s.endArrow = a;
                m_canvas->setStrokeStyle(s);
            });
        };
        wireArrow("Start cap", true);
        wireArrow("End cap", false);

        const auto wireCap = [&onPick, ed](const char *member, Qt::PenCapStyle style) {
            onPick("Cap", member, [ed, style] {
                ed->mutateStroke(QStringLiteral("Line cap"), QString(),
                                 [style](Stroke &s) { s.cap = style; });
            });
        };
        wireCap("Butt", Qt::FlatCap);
        wireCap("Round", Qt::RoundCap);
        wireCap("Square", Qt::SquareCap);

        const auto wireJoin = [&onPick, ed](const char *member, Qt::PenJoinStyle style) {
            onPick("Join", member, [ed, style] {
                ed->mutateStroke(QStringLiteral("Line join"), QString(),
                                 [style](Stroke &s) { s.join = style; });
            });
        };
        wireJoin("Mitre", Qt::MiterJoin);
        wireJoin("Round", Qt::RoundJoin);
        wireJoin("Bevel", Qt::BevelJoin);

        if (auto *mitre = spin("Mitre limit")) {
            claim(panel, QStringLiteral("Mitre limit"));
            connect(mitre, &QSpinBox::valueChanged, this, [this, ed](int v) {
                if (m_syncing)
                    return;
                ed->mutateStroke(tr("Mitre limit"), QString(),
                                 [v](Stroke &s) { s.mitre = qMax(1, v); });
            });
        }

        const auto wireAlign = [&onPick, ed](const char *member, StrokeAlign align) {
            onPick("Align stroke", member, [ed, align] {
                ed->mutateStroke(QStringLiteral("Align stroke"), QString(),
                                 [align](Stroke &s) { s.align = align; });
            });
        };
        wireAlign("Centre", StrokeAlign::Centre);
        wireAlign("Inside", StrokeAlign::Inside);
        wireAlign("Outside", StrokeAlign::Outside);

        onClick(button("Current brush"), "Current brush", [this] {
            m_dock->showPanel(QStringLiteral("Brushes"));
            hint(tr("Brushes — the brush engine is not implemented yet (FEATURE-PARITY §D)"));
        });
        if (auto *pressure = combo("Pressure profile")) {
            pressure->setToolTip(
                    tr("Pressure profile — the Pressure panel is not implemented yet "
                       "(FEATURE-PARITY §G)"));
        }
    }

    if (panel == QLatin1String("Transparency")) {
        if (auto *gallery = qobject_cast<PaintGrid *>(
                    dock->control(panel, QStringLiteral("Gallery")))) {
            claim(panel, QStringLiteral("Gallery"));
            gallery->setPaints(Palettes::transparencyRamps());
            connect(gallery, &PaintGrid::picked, this, [this, ed](const Paint &p) {
                const QVector<Doc::Stop> stops = p.rampStops();
                ed->applyTransparencyRamp(p.kind, stops.first().alpha, stops.last().alpha);
                sync();
            });
        }
        onField("Level", [ed](qreal v) {
            // §10.3 says the selected stop; there is no stop selection yet, so
            // this is the paint's overall level. Said out loud in FORMATS §13.
            ed->mutateFill(QStringLiteral("Transparency level"), QStringLiteral("alpha"),
                           [v](Paint &p) { p.alpha = qBound(0.0, v / 100.0, 1.0); });
        });
        onClick(button("Remove"), "Remove", [this, ed] {
            ed->clearTransparency();
            sync();
        });
        for (const char *member : {"Gradient", "Bitmap"}) {
            const QString name = QLatin1String(member);
            onPick("Category", member, [this, name] {
                if (name == QLatin1String("Bitmap"))
                    hint(tr("Transparency — bitmap transparency is not implemented yet "
                            "(FEATURE-PARITY §D)"));
            });
        }
    }

    sync();
}

// ------------------------------------------------------------------- sync ---

void Panels::sync()
{
    if (m_syncing)
        return;
    m_syncing = true;

    const Doc::Node *node = m_editor->firstSelected();
    const Paint fill = node ? node->fill : m_canvas->fillPaint();
    const Stroke stroke = node ? node->stroke : m_canvas->strokeStyle();
    const Paint active = m_fillActive ? fill : stroke.paint;

    for (const QString &panel : {QStringLiteral("Colour"), QStringLiteral("Swatch")}) {
        if (!m_wired.contains(panel))
            continue;
        if (auto *pair = qobject_cast<SwatchPair *>(
                    m_dock->control(panel, QStringLiteral("Line / Fill swatch pair")))) {
            pair->setPaints(fill, stroke.paint);
            pair->setFillActive(m_fillActive);
        }
    }

    if (m_wired.contains(QStringLiteral("Colour"))) {
        const QString colour = QStringLiteral("Colour");
        if (auto *body = qobject_cast<ColourBody *>(
                    m_dock->control(colour, QStringLiteral("Model body")))) {
            if (active.kind != Paint::None)
                body->setColour(active.effective());
        }
        if (active.kind != Paint::None) {
            showText(qobject_cast<QLineEdit *>(m_dock->control(colour, QStringLiteral("Hex"))),
                     active.effective().name(QColor::HexRgb));
        }
        showText(qobject_cast<QLineEdit *>(m_dock->control(colour, QStringLiteral("Opacity"))),
                 QString::number(qRound((node ? node->opacity : 1.0) * 100)));
        if (auto *picked = qobject_cast<PaintSwatch *>(
                    m_dock->control(colour, QStringLiteral("Picked Colour")))) {
            picked->setPaint(Paint::solid(m_picked));
        }
        if (auto *recent = qobject_cast<PaintGrid *>(
                    m_dock->control(colour, QStringLiteral("Recent")))) {
            QVector<Paint> cells;
            for (const QColor &c : m_recent)
                cells.push_back(Paint::solid(c));
            recent->setPaints(cells);
        }
    }

    if (m_wired.contains(QStringLiteral("Line"))) {
        const QString line = QStringLiteral("Line");
        showText(qobject_cast<QLineEdit *>(m_dock->control(line, QStringLiteral("Width"))),
                 stroke.hairline ? QStringLiteral("Hairline")
                                 : QString::number(pxToPt(stroke.width), 'f', 2));
        if (auto *mitre = qobject_cast<QSpinBox *>(
                    m_dock->control(line, QStringLiteral("Mitre limit")))) {
            if (!mitre->hasFocus())
                mitre->setValue(qBound(1, qRound(stroke.mitre), 20));
        }
        const QVector<Arrow> all = Doc::allArrows();
        const auto showArrow = [&](const char *member, Arrow a) {
            if (auto *box = qobject_cast<QComboBox *>(
                        m_dock->control(line, QStringLiteral("Start cap / End cap"),
                                        QLatin1String(member))))
                box->setCurrentIndex(qMax(0, int(all.indexOf(a))));
        };
        showArrow("Start cap", stroke.startArrow);
        showArrow("End cap", stroke.endArrow);
        if (auto *variations = qobject_cast<QComboBox *>(
                    m_dock->control(line, QStringLiteral("Style variations")))) {
            variations->setCurrentIndex(Doc::Dashes::indexOf(stroke.dash));
        }
        const auto check = [&](const char *label, const char *member, bool on) {
            if (auto *b = qobject_cast<QAbstractButton *>(
                        m_dock->control(line, QLatin1String(label), QLatin1String(member))))
                b->setChecked(on);
        };
        check("Cap", "Butt", stroke.cap == Qt::FlatCap);
        check("Cap", "Round", stroke.cap == Qt::RoundCap);
        check("Cap", "Square", stroke.cap == Qt::SquareCap);
        check("Join", "Mitre", stroke.join == Qt::MiterJoin);
        check("Join", "Round", stroke.join == Qt::RoundJoin);
        check("Join", "Bevel", stroke.join == Qt::BevelJoin);
        check("Align stroke", "Centre", stroke.align == StrokeAlign::Centre);
        check("Align stroke", "Inside", stroke.align == StrokeAlign::Inside);
        check("Align stroke", "Outside", stroke.align == StrokeAlign::Outside);
    }

    if (m_wired.contains(QStringLiteral("Transparency"))) {
        showText(qobject_cast<QLineEdit *>(m_dock->control(QStringLiteral("Transparency"),
                                                          QStringLiteral("Level"))),
                 QString::number(qRound(fill.alpha * 100)));
    }

    m_syncing = false;
}
