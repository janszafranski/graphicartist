#include "Studios.h"

#include "IconLoader.h"
#include "Tokens.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Doc;

namespace {

/** How a studio draws a picture: centred, fitted, never enlarged past 1:1 by
 *  more than a factor of eight, over a chequerboard so transparency reads as
 *  transparency rather than as white. */
QRect fitRect(const QSize &image, const QRect &into)
{
    if (image.isEmpty() || into.isEmpty())
        return QRect();
    const qreal scale = qMin(qreal(into.width()) / image.width(),
                             qreal(into.height()) / image.height());
    const QSize size = (QSizeF(image) * qMin(scale, 8.0)).toSize();
    return QRect(into.x() + (into.width() - size.width()) / 2,
                 into.y() + (into.height() - size.height()) / 2, qMax(1, size.width()),
                 qMax(1, size.height()));
}

void paintChequer(QPainter *p, const QRect &r)
{
    const int cell = 8;
    const QColor a = Tokens::colour(QStringLiteral("surface-sunken"));
    const QColor b = Tokens::colour(QStringLiteral("surface-raised"));
    for (int y = r.top(); y <= r.bottom(); y += cell) {
        for (int x = r.left(); x <= r.right(); x += cell) {
            const bool odd = ((x - r.left()) / cell + (y - r.top()) / cell) % 2;
            p->fillRect(QRect(x, y, cell, cell).intersected(r), odd ? b : a);
        }
    }
}

QToolButton *toolButton(const QString &iconId, const QString &label, bool checkable)
{
    auto *b = new QToolButton;
    b->setToolTip(label);
    b->setProperty("specLabel", label);
    b->setCheckable(checkable);
    b->setAutoRaise(true);
    const int side = qMax(24, Tokens::px(QStringLiteral("ctl-h")));
    b->setFixedSize(side + 2, side + 2);
    if (!iconId.isEmpty() && Icons::exists(iconId)) {
        b->setIcon(Icons::icon(iconId));
        // --icon, not 16: this was the last icon box in the application still
        // written as a literal, and 16 was the token's value until JAN-480
        // moved it to 20. A literal that happens to agree with the spec is a
        // literal that stops agreeing the next time the spec moves.
        const int box = Tokens::px(QStringLiteral("icon"));
        b->setIconSize(QSize(box, box));
    } else {
        // The same rule the generated controls follow: initials rather than a
        // borrowed glyph, so a gap in the icon set stays visible.
        b->setText(label.left(2));
    }
    return b;
}

} // namespace

// ------------------------------------------------------------------ frame ---

Studio::Studio(const QString &title, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    setModal(true);
    setMinimumSize(760, 520);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    // §13's 30px title bar. Drawn by us rather than left to the window manager
    // because the studios are the one place the spec puts a title inside the
    // frame, next to the workspace it names.
    auto *bar = new QLabel(title);
    bar->setFixedHeight(qMax(24, Tokens::px(QStringLiteral("region-titlebar"))));
    bar->setContentsMargins(10, 0, 10, 0);
    bar->setObjectName(QStringLiteral("studioTitle"));
    QFont titleFont = Tokens::uiFont();
    titleFont.setBold(true);
    bar->setFont(titleFont);
    outer->addWidget(bar);

    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    outer->addLayout(body, 1);

    auto *column = new QWidget;
    column->setObjectName(QStringLiteral("studioTools"));
    column->setFixedWidth(qMax(28, Tokens::px(QStringLiteral("region-toolcol"))));
    m_toolColumn = new QVBoxLayout(column);
    m_toolColumn->setContentsMargins(2, 4, 2, 4);
    m_toolColumn->setSpacing(2);
    m_toolColumn->addStretch(1);
    body->addWidget(column);

    auto *centre = new QWidget;
    m_centre = new QVBoxLayout(centre);
    m_centre->setContentsMargins(0, 0, 0, 0);
    body->addWidget(centre, 1);

    auto *right = new QWidget;
    right->setObjectName(QStringLiteral("studioControls"));
    right->setFixedWidth(248);
    m_controls = new QVBoxLayout(right);
    m_controls->setContentsMargins(8, 8, 8, 8);
    m_controls->setSpacing(8);
    body->addWidget(right);

    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(10, 6, 10, 8);
    m_note = new QLabel;
    m_note->setObjectName(QStringLiteral("studioNote"));
    footer->addWidget(m_note, 1);
    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(m_buttons);
    outer->addLayout(footer);

    setStyleSheet(QStringLiteral("#studioTitle { background: %1; color: %2; }"
                                 "#studioTools, #studioControls { background: %3; }"
                                 "#studioNote { color: %4; }")
                          .arg(Tokens::colour(QStringLiteral("surface-chrome")).name(),
                               Tokens::colour(QStringLiteral("text")).name(),
                               Tokens::colour(QStringLiteral("surface-chrome")).name(),
                               Tokens::colour(QStringLiteral("text-muted")).name()));
}

QToolButton *Studio::addTool(const QString &iconId, const QString &label, bool checkable)
{
    QToolButton *b = toolButton(iconId, label, checkable);
    m_toolColumn->insertWidget(m_toolColumn->count() - 1, b);
    if (checkable) {
        m_tools.push_back(b);
        connect(b, &QToolButton::clicked, this, [this, b] {
            for (QToolButton *other : m_tools)
                other->setChecked(other == b);
        });
        if (m_tools.size() == 1)
            b->setChecked(true);
    }
    return b;
}

void Studio::addToolGap()
{
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(1);
    m_toolColumn->insertWidget(m_toolColumn->count() - 1, line);
}

void Studio::setWorkspace(QWidget *w)
{
    m_centre->addWidget(w, 1);
}

QBoxLayout *Studio::addGroup(const QString &title)
{
    auto *heading = new QLabel(title);
    QFont f = Tokens::uiFont();
    f.setBold(true);
    heading->setFont(f);
    m_controls->addWidget(heading);
    auto *inner = new QVBoxLayout;
    inner->setSpacing(4);
    m_controls->addLayout(inner);
    return inner;
}

QSlider *Studio::addSlider(QBoxLayout *into, const QString &label, int min, int max, int value)
{
    auto *row = new QHBoxLayout;
    auto *name = new QLabel(label);
    name->setMinimumWidth(92);
    auto *slider = new QSlider(Qt::Horizontal);
    slider->setRange(min, max);
    slider->setValue(value);
    slider->setProperty("specLabel", label);
    auto *readout = new QLabel(QString::number(value));
    readout->setMinimumWidth(34);
    readout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(slider, &QSlider::valueChanged, readout,
            [readout](int v) { readout->setText(QString::number(v)); });
    row->addWidget(name);
    row->addWidget(slider, 1);
    row->addWidget(readout);
    into->addLayout(row);
    return slider;
}

QComboBox *Studio::addDrop(QBoxLayout *into, const QString &label, const QStringList &items)
{
    auto *row = new QHBoxLayout;
    auto *name = new QLabel(label);
    name->setMinimumWidth(92);
    auto *box = new QComboBox;
    box->addItems(items);
    box->setProperty("specLabel", label);
    row->addWidget(name);
    row->addWidget(box, 1);
    into->addLayout(row);
    return box;
}

QToolButton *Studio::addAction(QBoxLayout *into, const QString &label)
{
    auto *b = new QToolButton;
    b->setText(label);
    b->setProperty("specLabel", label);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    into->addWidget(b);
    return b;
}

QString Studio::currentTool() const
{
    for (QToolButton *b : m_tools) {
        if (b->isChecked())
            return b->property("specLabel").toString();
    }
    return QString();
}

void Studio::setCurrentTool(const QString &label)
{
    for (QToolButton *b : m_tools)
        b->setChecked(b->property("specLabel").toString() == label);
}

// ----------------------------------------------------------------- cutout ---

/** The cutout workspace: the picture, the mask over it, and the brush. */
class CutoutStudio::Canvas : public QWidget
{
public:
    explicit Canvas(CutoutStudio *owner)
        : m_owner(owner)
    {
        setMinimumSize(320, 240);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
    }

    void setPreview(bool on)
    {
        m_preview = on;
        update();
    }
    bool preview() const { return m_preview; }

    /** Image pixel under a widget point, for the brush. */
    QPointF imageAt(QPointF pos) const
    {
        const QRect box = fitRect(m_owner->source().size(), rect());
        if (box.isEmpty())
            return QPointF(-1, -1);
        return QPointF((pos.x() - box.x()) / box.width() * m_owner->source().width(),
                       (pos.y() - box.y()) / box.height() * m_owner->source().height());
    }

    /** Widget pixels per image pixel, so a brush radius in image units draws
     *  at the right size whatever the fit. */
    qreal scale() const
    {
        const QRect box = fitRect(m_owner->source().size(), rect());
        const int w = m_owner->source().width();
        return w > 0 && !box.isEmpty() ? qreal(box.width()) / w : 1.0;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
        const QRect box = fitRect(m_owner->source().size(), rect());
        if (box.isEmpty())
            return;
        paintChequer(&p, box);

        QImage shown = m_owner->source();
        const QImage mask = m_owner->mask();
        if (!mask.isNull() && m_preview) {
            // Preview shows the result: the mask multiplied into the alpha.
            shown = shown.convertToFormat(QImage::Format_ARGB32);
            const QImage grey = mask.convertToFormat(QImage::Format_Grayscale8);
            for (int y = 0; y < shown.height(); ++y) {
                QRgb *row = reinterpret_cast<QRgb *>(shown.scanLine(y));
                const uchar *m = grey.constScanLine(y);
                for (int x = 0; x < shown.width(); ++x) {
                    const QRgb c = row[x];
                    row[x] = qRgba(qRed(c), qGreen(c), qBlue(c), qAlpha(c) * m[x] / 255);
                }
            }
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(box, shown);

        if (!mask.isNull() && !m_preview) {
            // Working view: a red wash over what will go, so the brush strokes
            // and the result are both visible at once.
            const QImage grey = mask.convertToFormat(QImage::Format_Grayscale8);
            QImage wash(grey.size(), QImage::Format_ARGB32);
            for (int y = 0; y < grey.height(); ++y) {
                const uchar *m = grey.constScanLine(y);
                QRgb *row = reinterpret_cast<QRgb *>(wash.scanLine(y));
                for (int x = 0; x < grey.width(); ++x)
                    row[x] = qRgba(0xd0, 0x20, 0x20, (255 - m[x]) * 110 / 255);
            }
            p.drawImage(box, wash);
        }

        p.setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0, 0, -1, -1));

        if (m_brush > 0 && underMouse()) {
            const qreal r = m_brush * scale();
            p.setPen(QPen(Qt::white, 2));
            p.drawEllipse(m_last, r, r);
            p.setPen(QPen(Qt::black, 1));
            p.drawEllipse(m_last, r, r);
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        m_down = true;
        paint(e->position(), e->button() == Qt::RightButton);
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        m_last = e->position();
        if (m_down)
            paint(e->position(), e->buttons() & Qt::RightButton);
        update();
    }
    void mouseReleaseEvent(QMouseEvent *) override { m_down = false; }
    void leaveEvent(QEvent *) override { update(); }

private:
    void paint(QPointF pos, bool invert)
    {
        const QPointF at = imageAt(pos);
        if (at.x() < 0)
            return;
        // Right-drag is the other brush, which is the one shortcut worth
        // having here: a cutout is a conversation between the two.
        const QString tool = m_owner->currentTool();
        bool keep = tool != QStringLiteral("Discard Brush");
        if (invert)
            keep = !keep;
        m_owner->dabAt(at, keep);
    }

    CutoutStudio *m_owner;
    bool m_down = false;
    bool m_preview = false;
    QPointF m_last;

public:
    qreal m_brush = 12;
};

CutoutStudio::CutoutStudio(const QImage &src, QWidget *parent)
    : Studio(tr("Cutout"), parent)
{
    setSource(src.convertToFormat(QImage::Format_ARGB32));

    addTool(Icons::firstExisting({QStringLiteral("tool-freeform-paint"),
                                  QStringLiteral("tool-brush")}),
            tr("Keep Brush"));
    addTool(Icons::firstExisting({QStringLiteral("tool-erase"),
                                  QStringLiteral("panel-delete")}),
            tr("Discard Brush"));
    addToolGap();

    m_canvas = new Canvas(this);
    setWorkspace(m_canvas);

    QBoxLayout *brush = addGroup(tr("Brush"));
    m_size = addSlider(brush, tr("Brush Size"), 1, 80, 12);
    m_tolerance = addSlider(brush, tr("Grow Tolerance"), 0, 100, 25);
    connect(m_size, &QSlider::valueChanged, this, [this](int v) {
        m_canvas->m_brush = v;
        m_canvas->update();
    });
    connect(m_tolerance, &QSlider::valueChanged, this, [this] { recompute(); });

    QBoxLayout *edge = addGroup(tr("Edge"));
    m_feather = addSlider(edge, tr("Feather"), 0, 20, 1);
    connect(m_feather, &QSlider::valueChanged, this, [this] { recompute(); });
    m_output = addDrop(edge, tr("Output Type"),
                       {tr("Alpha-edged"), tr("Vector-cropped")});

    QBoxLayout *actions = addGroup(tr("Actions"));
    QToolButton *preview = addAction(actions, tr("Preview"));
    preview->setCheckable(true);
    connect(preview, &QToolButton::toggled, this,
            [this](bool on) { m_canvas->setPreview(on); });
    connect(addAction(actions, tr("Undo")), &QToolButton::clicked, this, [this] {
        if (!m_dabs.isEmpty())
            m_dabs.removeLast();
        recompute();
    });
    connect(addAction(actions, tr("Reset")), &QToolButton::clicked, this, [this] {
        m_dabs.clear();
        recompute();
    });

    m_canvas->m_brush = m_size->value();
    recompute();
}

CutoutStudio::Output CutoutStudio::output() const
{
    return m_output && m_output->currentIndex() == 1 ? Output::VectorCropped
                                                     : Output::AlphaEdged;
}

void CutoutStudio::dabAt(QPointF imagePoint, bool keep)
{
    Raster::Dab dab;
    dab.at = imagePoint;
    dab.radius = m_size ? m_size->value() : 12;
    dab.keep = keep;
    m_dabs.push_back(dab);
    recompute();
}

void CutoutStudio::recompute()
{
    if (m_dabs.isEmpty()) {
        m_mask = QImage();
        footerNote()->setText(
                tr("Paint over what to keep, then over what to remove. "
                   "Right-drag is the other brush."));
    } else {
        m_mask = Raster::cutoutMask(source(), m_dabs, m_tolerance ? m_tolerance->value() : 25,
                                    m_feather ? m_feather->value() : 0);
        int kept = 0, gone = 0;
        for (const Raster::Dab &d : m_dabs)
            (d.keep ? kept : gone)++;
        footerNote()->setText(tr("%1 keep stroke(s), %2 discard — %3")
                                      .arg(kept)
                                      .arg(gone)
                                      .arg(gone ? tr("OK applies the cutout")
                                                : tr("paint a discard stroke to remove "
                                                     "something")));
    }
    if (m_canvas)
        m_canvas->update();
}

// ----------------------------------------------------------- photo filters ---

/** Before and after, with §13's Trial Zone: the right half of the picture
 *  shows the stack applied and the left half does not, so a filter is judged
 *  against the original rather than against a memory of it. */
class FilterStudio::Canvas : public QWidget
{
public:
    explicit Canvas(FilterStudio *owner)
        : m_owner(owner)
    {
        setMinimumSize(320, 240);
    }

    void setTrial(bool on)
    {
        m_trial = on;
        update();
    }
    bool trial() const { return m_trial; }

    void setProcessed(const QImage &img)
    {
        m_processed = img;
        update();
    }

    /** Image pixel under a widget point, or (-1,-1) outside the picture — the
     *  same mapping the Cutout workspace uses, for the same reason. */
    QPointF imageAt(QPointF pos) const
    {
        const QRect box = fitRect(m_owner->source().size(), rect());
        if (box.isEmpty() || !box.contains(pos.toPoint()))
            return QPointF(-1, -1);
        return QPointF((pos.x() - box.x()) / box.width() * m_owner->source().width(),
                       (pos.y() - box.y()) / box.height() * m_owner->source().height());
    }

    QPointF widgetAt(QPointF imagePoint) const
    {
        const QRect box = fitRect(m_owner->source().size(), rect());
        const QSize size = m_owner->source().size();
        if (box.isEmpty() || size.isEmpty())
            return QPointF(-1, -1);
        return QPointF(box.x() + imagePoint.x() / size.width() * box.width(),
                       box.y() + imagePoint.y() / size.height() * box.height());
    }

protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        const QString tool = m_owner->currentTool();
        const bool clone = tool == QStringLiteral("Clone");
        const bool retouch = tool == QStringLiteral("Red-eye")
                || tool == QStringLiteral("Spot-repair");
        if (!clone && !retouch)
            return;
        const QPointF at = imageAt(e->position());
        if (at.x() < 0)
            return;
        if (clone) {
            // Ctrl+click and right-click both set the source. Two ways in
            // because the modifier is the convention and the right button is
            // the one a tablet user has to hand. Neither other tool has a
            // source to pick — a spot repair's "from" is the ring around it —
            // so this is the clone's branch and not the workspace's.
            if (e->button() == Qt::RightButton || (e->modifiers() & Qt::ControlModifier)) {
                m_owner->setCloneSource(at);
                return;
            }
        }
        m_painting = true;
        if (clone)
            m_owner->cloneDabAt(at);
        else
            m_owner->retouchDabAt(at);
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (!m_painting)
            return;
        const QPointF at = imageAt(e->position());
        if (at.x() < 0)
            return;
        // Each thins its own stream, for the reason on cloneDabAt: how often a
        // dab is laid down is the size of this feature in the file.
        if (m_owner->currentTool() == QStringLiteral("Clone"))
            m_owner->cloneDabAt(at);
        else
            m_owner->retouchDabAt(at);
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        m_painting = false;
        m_owner->endCloneStroke();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
        const QImage &src = m_owner->source();
        const QRect box = fitRect(src.size(), rect());
        if (box.isEmpty())
            return;
        paintChequer(&p, box);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QImage &after = m_processed.isNull() ? src : m_processed;
        if (!m_trial) {
            p.drawImage(box, after);
        } else {
            const QRect left(box.x(), box.y(), box.width() / 2, box.height());
            const QRect right(box.x() + left.width(), box.y(), box.width() - left.width(),
                              box.height());
            p.setClipRect(left);
            p.drawImage(box, src);
            p.setClipRect(right);
            p.drawImage(box, after);
            p.setClipping(false);
            p.setPen(QPen(Tokens::colour(QStringLiteral("accent")), 1));
            p.drawLine(right.topLeft(), right.bottomLeft());
        }
        // Where the clone brush is lifting from. Drawn over the picture rather
        // than only implied by the result, because an offset you cannot see is
        // one you cannot aim.
        if (m_owner->currentTool() == QStringLiteral("Clone")
            && m_owner->cloneSource().x() >= 0) {
            const QPointF at = widgetAt(m_owner->cloneSource());
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::white, 2));
            p.drawEllipse(at, 6, 6);
            p.setPen(QPen(Qt::black, 1));
            p.drawEllipse(at, 6, 6);
            p.drawLine(at - QPointF(9, 0), at + QPointF(9, 0));
            p.drawLine(at - QPointF(0, 9), at + QPointF(0, 9));
        }

        p.setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0, 0, -1, -1));
    }

private:
    FilterStudio *m_owner;
    QImage m_processed;
    bool m_trial = false;
    bool m_painting = false;
};

FilterStudio::FilterStudio(const QImage &src, const QVector<Filter> &stack,
                           const QVector<CloneDab> &clone,
                           const QVector<Doc::RetouchDab> &retouch,
                           const QVector<QImage> &others, QWidget *parent)
    : Studio(tr("Photo Filters"), parent)
    , m_stack(stack)
    , m_clone(clone)
    , m_retouch(retouch)
    , m_others(others)
{
    setSource(src.convertToFormat(QImage::Format_ARGB32));

    // The three retouch tools of g. 121, all three of which now do something.
    // Spelled as the guide spells them — "Spot-repair tool", hyphenated — so
    // the label, the footer and `Doc::retouchKindName` all say one thing.
    for (QToolButton *tool :
         {addTool(Icons::firstExisting({QStringLiteral("tool-colour-picker")}), tr("Red-eye")),
          addTool(Icons::firstExisting({QStringLiteral("tool-freeform-paint")}),
                  tr("Spot-repair")),
          addTool(Icons::firstExisting({QStringLiteral("tool-clone-selection")}),
                  tr("Clone"))}) {
        connect(tool, &QToolButton::clicked, this, [this] {
            // "That dab found no red" is about the last dab, not about the
            // tool, so it does not survive picking a different one.
            m_lastRedEyePixels = -1;
            refreshNote();
            if (m_canvas)
                m_canvas->update();
        });
    }
    setCurrentTool(QString());

    auto *centre = new QWidget;
    auto *centreLayout = new QVBoxLayout(centre);
    centreLayout->setContentsMargins(0, 0, 0, 0);
    centreLayout->setSpacing(0);
    m_canvas = new Canvas(this);
    centreLayout->addWidget(m_canvas, 1);

    // §10.3's Images strip, which lives in this studio and nowhere else. Hidden
    // by default, as the spec says, so it costs nothing when there is one photo.
    auto *strip = new QListWidget;
    strip->setFlow(QListView::LeftToRight);
    strip->setFixedHeight(68);
    strip->setIconSize(QSize(52, 52));
    strip->setVisible(false);
    for (const QImage &other : m_others) {
        auto *item = new QListWidgetItem;
        item->setIcon(QIcon(QPixmap::fromImage(
                other.scaled(52, 52, Qt::KeepAspectRatio, Qt::SmoothTransformation))));
        strip->addItem(item);
    }
    centreLayout->addWidget(strip);
    setWorkspace(centre);

    QBoxLayout *view = addGroup(tr("View"));
    QToolButton *trial = addAction(view, tr("Trial Zone"));
    trial->setCheckable(true);
    connect(trial, &QToolButton::toggled, this, [this](bool on) { setTrialZone(on); });
    QToolButton *images = addAction(view, tr("Images"));
    images->setCheckable(true);
    images->setEnabled(!m_others.isEmpty());
    connect(images, &QToolButton::toggled, strip, &QWidget::setVisible);

    // The clone brush's own two numbers, and the two ways out of a dab you did
    // not mean. No OK/Cancel of its own: the studio's Cancel already discards
    // the dabs, because they are a value this window answers with rather than
    // an edit it made.
    QBoxLayout *retouchGroup = addGroup(tr("Retouch"));
    m_cloneSize = addSlider(retouchGroup, tr("Brush Size"), 2, 120, 16);
    m_cloneOpacity = addSlider(retouchGroup, tr("Opacity"), 10, 100, 100);
    // Both actions work on **whichever tool is up**, which is what makes one
    // pair serve three tools: Undo Dab under Red-eye must not take the last
    // clone dab off somebody's photograph, and Clear with Clone up must not
    // throw away the red-eye work.
    connect(addAction(retouchGroup, tr("Undo Dab")), &QToolButton::clicked, this, [this] {
        if (currentTool() == QStringLiteral("Clone") || currentTool().isEmpty()) {
            if (!m_clone.isEmpty())
                m_clone.removeLast();
        } else if (!m_retouch.isEmpty()) {
            m_retouch.removeLast();
        }
        m_lastRedEyePixels = -1;
        refreshPreview();
    });
    connect(addAction(retouchGroup, tr("Clear Retouch")), &QToolButton::clicked, this, [this] {
        if (currentTool() == QStringLiteral("Clone") || currentTool().isEmpty()) {
            m_clone.clear();
            m_cloneSource = QPointF(-1, -1);
        } else {
            m_retouch.clear();
        }
        m_lastRedEyePixels = -1;
        refreshPreview();
    });

    // The filter tabs of g. 118, and the thumbnails under them.
    auto *tabs = new QTabBar;
    tabs->addTab(tr("Favourites"));
    tabs->addTab(tr("Adjustments"));
    tabs->addTab(tr("Effects"));
    tabs->setCurrentIndex(1);
    controls()->addWidget(tabs);

    m_choices = new QListWidget;
    m_choices->setFixedHeight(132);
    controls()->addWidget(m_choices);
    connect(tabs, &QTabBar::currentChanged, this,
            [this, tabs](int i) { rebuildFilterList(tabs->tabText(i)); });
    connect(m_choices, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        addFilter(item->data(Qt::UserRole).toString());
    });
    QBoxLayout *add = addGroup(tr("Stack"));
    connect(addAction(add, tr("Add Filter")), &QToolButton::clicked, this, [this] {
        if (QListWidgetItem *item = m_choices->currentItem())
            addFilter(item->data(Qt::UserRole).toString());
    });

    m_stackList = new QListWidget;
    m_stackList->setMinimumHeight(96);
    controls()->addWidget(m_stackList, 1);
    connect(m_stackList, &QListWidget::currentRowChanged, this, [this] { refreshStackList(); });
    connect(m_stackList, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        const int row = m_stackList->row(item);
        if (row >= 0 && row < m_stack.size()) {
            m_stack[row].enabled = item->checkState() == Qt::Checked;
            refreshPreview();
        }
    });

    auto *stackActions = new QHBoxLayout;
    const auto smallAction = [this, stackActions](const QString &label) {
        auto *b = new QToolButton;
        b->setText(label);
        b->setProperty("specLabel", label);
        stackActions->addWidget(b);
        return b;
    };
    connect(smallAction(tr("Up")), &QToolButton::clicked, this, [this] {
        const int row = m_stackList->currentRow();
        if (row > 0) {
            m_stack.move(row, row - 1);
            refreshStackList();
            m_stackList->setCurrentRow(row - 1);
            refreshPreview();
        }
    });
    connect(smallAction(tr("Down")), &QToolButton::clicked, this, [this] {
        const int row = m_stackList->currentRow();
        if (row >= 0 && row + 1 < m_stack.size()) {
            m_stack.move(row, row + 1);
            refreshStackList();
            m_stackList->setCurrentRow(row + 1);
            refreshPreview();
        }
    });
    connect(smallAction(tr("Reset")), &QToolButton::clicked, this, [this] {
        const int row = m_stackList->currentRow();
        if (row >= 0 && row < m_stack.size()) {
            m_stack[row] = Raster::make(m_stack.at(row).id);
            refreshStackList();
            refreshPreview();
        }
    });
    connect(smallAction(tr("Delete")), &QToolButton::clicked, this,
            [this] { removeCurrentFilter(); });
    controls()->addLayout(stackActions);

    auto *paramsHost = new QWidget;
    m_params = new QVBoxLayout(paramsHost);
    m_params->setContentsMargins(0, 0, 0, 0);
    m_params->setSpacing(4);
    controls()->addWidget(paramsHost);

    rebuildFilterList(tr("Adjustments"));
    refreshStackList();
    refreshPreview();
}

void FilterStudio::rebuildFilterList(const QString &group)
{
    m_choices->clear();
    // Favourites is the set the application ships as a starting point; it is a
    // view over the same declarations, not a second list to keep in step.
    static const QStringList favourites = {QStringLiteral("brightness"),
                                           QStringLiteral("contrast"),
                                           QStringLiteral("vibrance"),
                                           QStringLiteral("clarity"),
                                           QStringLiteral("greyscale"),
                                           QStringLiteral("vignette")};
    for (const Raster::Decl &decl : Raster::filters()) {
        const bool wanted = group == QStringLiteral("Favourites")
                ? favourites.contains(decl.id)
                : decl.group == group;
        if (!wanted)
            continue;
        auto *item = new QListWidgetItem(decl.label);
        item->setData(Qt::UserRole, decl.id);
        // A thumbnail of the filter's own effect, which is the only honest way
        // to label one: the word "Clarity" does not tell you anything.
        QImage thumb = source().scaled(28, 28, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        Raster::apply(&thumb, Raster::make(decl.id));
        item->setIcon(QIcon(QPixmap::fromImage(thumb)));
        m_choices->addItem(item);
    }
    if (m_choices->count())
        m_choices->setCurrentRow(0);
}

void FilterStudio::addFilter(const QString &id)
{
    if (!Raster::filter(id))
        return;
    m_stack.push_back(Raster::make(id));
    refreshStackList();
    m_stackList->setCurrentRow(m_stack.size() - 1);
    refreshPreview();
}

void FilterStudio::removeCurrentFilter()
{
    const int row = m_stackList->currentRow();
    if (row < 0 || row >= m_stack.size())
        return;
    m_stack.remove(row);
    refreshStackList();
    refreshPreview();
}

void FilterStudio::setTrialZone(bool on)
{
    m_canvas->setTrial(on);
}

void FilterStudio::refreshStackList()
{
    const int row = m_stackList->currentRow();
    {
        QSignalBlocker block(m_stackList);
        m_stackList->clear();
        for (const Filter &f : m_stack) {
            const Raster::Decl *decl = Raster::filter(f.id);
            auto *item = new QListWidgetItem(decl ? decl->label : f.id);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(f.enabled ? Qt::Checked : Qt::Unchecked);
            m_stackList->addItem(item);
        }
        // A populated stack always has a current row. Reopening the studio on a
        // picture that already carries filters starts with currentRow() == -1,
        // and -1 left the parameter pane blank and Delete, Move Up, Move Down
        // and Reset all dead until the user happened to click a row.
        m_stackList->setCurrentRow(m_stack.isEmpty() ? -1
                                                     : qBound(0, row, m_stack.size() - 1));
    }

    // The selected filter's own parameters, generated from its declaration —
    // which is why adding a filter to Raster::filters() adds its controls here
    // with no edit to this file.
    while (QLayoutItem *item = m_params->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    const int current = m_stackList->currentRow();
    if (current < 0 || current >= m_stack.size())
        return;
    const Filter &f = m_stack.at(current);
    const Raster::Decl *decl = Raster::filter(f.id);
    if (!decl)
        return;
    for (const Raster::Param &p : decl->params) {
        // Sliders are integers, so a fractional parameter — Gamma's 0.1–5 —
        // is scaled by a hundred and divided back out on the way in.
        const bool fine = p.step < 1;
        const int factor = fine ? 100 : 1;
        QSlider *slider = addSlider(m_params, p.label, int(p.min * factor),
                                    int(p.max * factor), int(f.param(p.id) * factor));
        const QString id = p.id;
        connect(slider, &QSlider::valueChanged, this, [this, current, id, factor](int v) {
            if (current < m_stack.size()) {
                m_stack[current].params.insert(id, qreal(v) / factor);
                refreshPreview();
            }
        });
    }
    QComboBox *mask = addDrop(m_params, tr("Mask"),
                              {tr("Whole picture"), tr("Linear"), tr("Radial")});
    mask->setCurrentIndex(int(f.mask));
    connect(mask, &QComboBox::currentIndexChanged, this, [this, current](int i) {
        if (current < m_stack.size()) {
            m_stack[current].mask = Filter::Mask(i);
            refreshPreview();
        }
    });
}

void FilterStudio::setCloneSource(QPointF imagePoint)
{
    m_cloneSource = imagePoint;
    m_strokeFrom = QPointF(-1, -1); // a new source starts a new stroke
    refreshNote();
    if (m_canvas)
        m_canvas->update();
}

void FilterStudio::cloneDabAt(QPointF imagePoint)
{
    if (m_cloneSource.x() < 0) {
        refreshNote();
        return;
    }
    const qreal radius = m_cloneSize ? m_cloneSize->value() / 2.0 : 8.0;

    // The first dab of a stroke fixes the offset; every later one keeps it, so
    // a stroke lifts a region and does not smear one disc.
    if (m_strokeFrom.x() < 0) {
        m_strokeFrom = imagePoint;
    } else if (QLineF(m_clone.isEmpty() ? m_strokeFrom : m_clone.last().to, imagePoint).length()
               < qMax(1.0, radius / 3.0)) {
        // Thinned here rather than in the workspace: the dabs are *stored*, so
        // how often one is laid down is the size of this feature in the file,
        // and a slow drag across a photograph would otherwise write thousands.
        return;
    }

    Doc::CloneDab dab;
    dab.to = imagePoint;
    dab.from = m_cloneSource + (imagePoint - m_strokeFrom);
    dab.radius = radius;
    dab.opacity = m_cloneOpacity ? m_cloneOpacity->value() / 100.0 : 1.0;
    m_clone.push_back(dab);
    refreshPreview();
}

void FilterStudio::retouchDabAt(QPointF imagePoint)
{
    const QString tool = currentTool();
    Doc::RetouchDab dab;
    if (tool == QStringLiteral("Red-eye")) {
        dab.kind = Doc::RetouchDab::RedEye;
    } else if (tool == QStringLiteral("Spot-repair")) {
        dab.kind = Doc::RetouchDab::SpotRepair;
    } else {
        return; // not one of these two tools; Clone has its own entry point
    }
    dab.at = imagePoint;
    dab.radius = m_cloneSize ? m_cloneSize->value() / 2.0 : 8.0;
    dab.strength = m_cloneOpacity ? m_cloneOpacity->value() / 100.0 : 1.0;

    // Thinned on the same rule and for the same reason as a clone stroke: these
    // dabs are stored, so how often one is laid down is the size of the feature
    // in the file.
    if (!m_retouch.isEmpty()
        && QLineF(m_retouch.last().at, imagePoint).length() < qMax(1.0, dab.radius / 3.0))
        return;

    // Measured against the pixels the dab will actually land on — the running
    // retouch, not the bare source — so a second dab over a pupil already fixed
    // reports honestly that there is no red left.
    if (dab.kind == Doc::RetouchDab::RedEye) {
        QImage sofar = source();
        Raster::applyClone(&sofar, m_clone);
        Raster::applyRetouch(&sofar, m_retouch);
        m_lastRedEyePixels = Raster::redEyePixels(sofar, dab);
        if (m_lastRedEyePixels == 0) {
            // Nothing under it is red. The dab is not stored, because a stored
            // instruction that changes no pixel is a line in the file and in the
            // undo history that stands for nothing — and the footer says so,
            // which is the difference between "it did nothing" and "it broke".
            refreshNote();
            return;
        }
    }
    m_retouch.push_back(dab);
    refreshPreview();
}

void FilterStudio::refreshPreview()
{
    QImage out = source();
    Raster::applyClone(&out, m_clone);
    Raster::applyRetouch(&out, m_retouch);
    for (const Filter &f : m_stack)
        Raster::apply(&out, f);
    m_canvas->setProcessed(out);
    refreshNote();
}

void FilterStudio::refreshNote()
{
    int enabled = 0;
    for (const Filter &f : m_stack) {
        if (f.enabled)
            ++enabled;
    }
    QString line = tr("%1 filter(s), %2 enabled — the stack is stored, never the pixels, so "
                      "deleting one gets the original back.")
                           .arg(m_stack.size())
                           .arg(enabled);
    // How many of the stored dabs belong to the tool that is up, so each tool's
    // own line counts its own work rather than the sum of all three.
    const auto kindCount = [this](Doc::RetouchDab::Kind k) {
        int n = 0;
        for (const Doc::RetouchDab &d : m_retouch) {
            if (d.kind == k)
                ++n;
        }
        return n;
    };

    if (currentTool() == QStringLiteral("Clone")) {
        line += QLatin1Char(' ');
        line += m_cloneSource.x() < 0
                ? tr("Clone — Ctrl+click or right-click to pick what to copy from, "
                     "then drag.")
                : tr("Clone — %n dab(s); the dabs are stored, so this is undoable after "
                     "a reopen too.",
                     nullptr, int(m_clone.size()));
    } else if (currentTool() == QStringLiteral("Red-eye")) {
        line += QLatin1Char(' ');
        // The zero case is its own sentence rather than a count of none: a dab
        // that found no red is the one outcome of this tool that looks like a
        // broken brush, so it says which it was.
        line += m_lastRedEyePixels == 0
                ? tr("Red-eye — nothing under that dab was red; it touches only pixels "
                     "where red dominates, so the eyelashes and the skin are safe.")
                : tr("Red-eye — %n dab(s); click a red pupil, and only the red in it "
                     "comes down.",
                     nullptr, kindCount(Doc::RetouchDab::RedEye));
    } else if (currentTool() == QStringLiteral("Spot-repair")) {
        line += QLatin1Char(' ');
        line += tr("Spot-repair — %n dab(s); each one fills from the ring around it, so "
                   "there is nothing to pick a source from.",
                   nullptr, kindCount(Doc::RetouchDab::SpotRepair));
    } else if (!m_clone.isEmpty() || !m_retouch.isEmpty()) {
        line += QLatin1Char(' ');
        line += tr("%n clone dab(s), ", nullptr, int(m_clone.size()));
        line += tr("%n retouch dab(s).", nullptr, int(m_retouch.size()));
    }
    footerNote()->setText(line);
}

// --------------------------------------------------------------- autotrace ---

/** The traced result over the picture, which is the only comparison that
 *  matters while the sliders move. */
class TraceStudio::Canvas : public QWidget
{
public:
    explicit Canvas(TraceStudio *owner)
        : m_owner(owner)
    {
        setMinimumSize(320, 240);
    }

    void setRegions(const QVector<Trace::Region> &regions)
    {
        m_regions = regions;
        update();
    }
    void setShowSource(bool on)
    {
        m_showSource = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.fillRect(rect(), Tokens::colour(QStringLiteral("surface-sunken")));
        const QRect box = fitRect(m_owner->source().size(), rect());
        if (box.isEmpty())
            return;
        paintChequer(&p, box);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (m_showSource || m_regions.isEmpty())
            p.drawImage(box, m_owner->source());

        if (!m_regions.isEmpty()) {
            p.setRenderHint(QPainter::Antialiasing, true);
            p.save();
            p.translate(box.topLeft());
            p.scale(qreal(box.width()) / m_owner->source().width(),
                    qreal(box.height()) / m_owner->source().height());
            for (const Trace::Region &r : m_regions) {
                Node n;
                n.type = NodeType::Path;
                n.cmds = r.cmds;
                n.evenOdd = true;
                p.setPen(Qt::NoPen);
                p.setBrush(r.colour);
                p.drawPath(n.path());
            }
            p.restore();
        }
        p.setPen(QPen(Tokens::colour(QStringLiteral("border-strong")), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0, 0, -1, -1));
    }

private:
    TraceStudio *m_owner;
    QVector<Trace::Region> m_regions;
    bool m_showSource = true;
};

TraceStudio::TraceStudio(const QImage &src, QWidget *parent)
    : Studio(tr("AutoTrace"), parent)
{
    setSource(src.convertToFormat(QImage::Format_ARGB32));

    addTool(Icons::firstExisting({QStringLiteral("tool-pointer")}), tr("Adjust ▸ Node"));
    addTool(Icons::firstExisting({QStringLiteral("join-add")}), tr("Adjust ▸ Merge"));
    addTool(Icons::firstExisting({QStringLiteral("tool-fill")}), tr("Adjust ▸ Fill"));
    setCurrentTool(QString());

    m_canvas = new Canvas(this);
    setWorkspace(m_canvas);

    QBoxLayout *profile = addGroup(tr("Profile"));
    m_profile = addDrop(profile, tr("Profile"),
                        {Trace::profileName(Trace::Profile::BlackWhite),
                         Trace::profileName(Trace::Profile::Logo),
                         Trace::profileName(Trace::Profile::Photo)});
    m_profile->setCurrentIndex(1);
    connect(m_profile, &QComboBox::currentIndexChanged, this, [this](int i) {
        setProfile(Trace::Profile(i));
    });

    QBoxLayout *params = addGroup(tr("Settings"));
    m_threshold = addSlider(params, tr("Threshold"), 0, 255, m_opt.threshold);
    m_colours = addSlider(params, tr("Colours"), 2, 64, m_opt.colours);
    m_simplify = addSlider(params, tr("Simplify"), 0, 100, int(m_opt.simplify));
    m_smoothness = addSlider(params, tr("Smoothness"), 0, 100, int(m_opt.smoothness));
    m_minArea = addSlider(params, tr("Remove Speckle"), 0, 40, m_opt.minArea);
    for (QSlider *s : {m_threshold, m_colours, m_simplify, m_smoothness, m_minArea})
        connect(s, &QSlider::valueChanged, this, [this] { syncParams(); });

    m_palette = new QLabel;
    m_palette->setMinimumHeight(22);
    controls()->addWidget(m_palette);

    QBoxLayout *actions = addGroup(tr("Actions"));
    QToolButton *show = addAction(actions, tr("Show Original"));
    show->setCheckable(true);
    show->setChecked(true);
    connect(show, &QToolButton::toggled, this,
            [this](bool on) { m_canvas->setShowSource(on); });
    connect(addAction(actions, tr("Trace")), &QToolButton::clicked, this,
            [this] { runTrace(); });

    setProfile(Trace::Profile::Logo);
    footerNote()->setText(tr("Press Trace to see the result, then OK to put it on the page."));
}

void TraceStudio::setProfile(Trace::Profile p)
{
    m_opt.profile = p;
    if (m_profile)
        m_profile->setCurrentIndex(int(p));
    // Only the controls the profile uses are enabled: a Threshold slider that
    // does nothing in Logo mode is worse than an absent one.
    m_threshold->setEnabled(p == Trace::Profile::BlackWhite);
    m_colours->setEnabled(p != Trace::Profile::BlackWhite);
    // The guide's own defaults per profile: a logo wants few colours and hard
    // edges, a photograph many colours and more smoothing.
    switch (p) {
    case Trace::Profile::BlackWhite:
        m_opt.simplify = 30;
        m_opt.smoothness = 50;
        break;
    case Trace::Profile::Logo:
        m_opt.colours = 8;
        m_opt.simplify = 40;
        m_opt.smoothness = 45;
        break;
    case Trace::Profile::Photo:
        m_opt.colours = 24;
        m_opt.simplify = 55;
        m_opt.smoothness = 70;
        break;
    }
    QSignalBlocker a(m_colours), b(m_simplify), c(m_smoothness);
    m_colours->setValue(m_opt.colours);
    m_simplify->setValue(int(m_opt.simplify));
    m_smoothness->setValue(int(m_opt.smoothness));
}

void TraceStudio::syncParams()
{
    m_opt.threshold = m_threshold->value();
    m_opt.colours = m_colours->value();
    m_opt.simplify = m_simplify->value();
    m_opt.smoothness = m_smoothness->value();
    m_opt.minArea = m_minArea->value();
}

void TraceStudio::runTrace()
{
    syncParams();
    m_result = Trace::regions(source(), m_opt);
    m_canvas->setRegions(m_result);

    int nodes = 0;
    QStringList swatches;
    for (const Trace::Region &r : m_result) {
        for (const PathCmd &c : r.cmds) {
            if (c.k != 'Z')
                ++nodes;
        }
        if (swatches.size() < 12)
            swatches << r.colour.name(QColor::HexRgb);
    }
    // The palette the trace actually used — the Logo profile's colour list.
    QString html;
    for (const QString &c : swatches) {
        html += QStringLiteral("<span style='background:%1'>&nbsp;&nbsp;&nbsp;</span>").arg(c);
    }
    m_palette->setText(html);
    footerNote()->setText(tr("%1 region(s), %2 node(s) — OK puts them on the page as a group")
                                  .arg(m_result.size())
                                  .arg(nodes));
}
