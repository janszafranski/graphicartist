#include "AnimWidgets.h"

#include "IconLoader.h"
#include "Tokens.h"
#include "doc/Anim.h"
#include "geom/Geom.h"
#include "io/AnimExport.h"
#include "render/Scene.h"

#include <QCheckBox>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

QColor colour(const char *name)
{
    return Tokens::colour(QLatin1String(name));
}

/** One page through the same scene walk as the canvas, scaled into @a width.
 *  @a window is the document rectangle to show — the page itself for a frame,
 *  the camera for a slide. */
QPixmap thumbnail(const Doc::Document &d, const Doc::Page &page, const QRectF &window, int width)
{
    const QRectF box = window.isEmpty() ? page.rect() : window;
    const int h = qMax(8, int(width * box.height() / qMax(1.0, box.width())));
    QPixmap pm(width, h);
    pm.fill(Qt::white);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QTransform base = Geom::mul(Geom::scale(width / box.width(), h / box.height()),
                                      Geom::translate(-box.x(), -box.y()));
    Scene::paintPage(&p, d, page, base);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(colour("border"));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(0.5, 0.5, width - 1, h - 1));
    p.end();
    return pm;
}

const Doc::Page *pageById(const Doc::Document &d, int id)
{
    for (const Doc::Page &p : d.pages) {
        if (p.id == id)
            return &p;
    }
    return d.pages.isEmpty() ? nullptr : &d.pages.first();
}

} // namespace

// ------------------------------------------------------------- FrameStrip ---

FrameStrip::FrameStrip(Kind kind, int thumbWidth, QWidget *parent)
    : QListWidget(parent)
    , m_kind(kind)
    , m_thumbWidth(qBound(28, thumbWidth, 160))
{
    setObjectName(QStringLiteral("frameStrip"));
    setFlow(QListView::LeftToRight);
    setWrapping(false);
    setViewMode(QListView::IconMode);
    setIconSize(QSize(m_thumbWidth, m_thumbWidth));
    setUniformItemSizes(true); // FORMATS §18.1
    setMovement(QListView::Static);
    setDragDropMode(QAbstractItemView::InternalMove);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMinimumHeight(m_thumbWidth + 28);
    setMinimumWidth(m_thumbWidth * 3);

    connect(this, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_filling && row >= 0)
            Q_EMIT activated(row);
    });
}

void FrameStrip::setDocument(const Doc::Document &d)
{
    m_doc = d;
    refill();
}

void FrameStrip::refill()
{
    const bool slides = m_kind == Kind::Slides;
    const int active = slides ? m_doc.activeSlide : m_doc.activePage;
    if (m_everFilled && m_shownActive == active && m_shownPages == m_doc.pages
        && m_shownSlides == m_doc.slides)
        return;
    m_shownPages = m_doc.pages;
    m_shownSlides = m_doc.slides;
    m_shownActive = active;
    m_everFilled = true;

    m_filling = true;
    clear();
    if (slides) {
        for (int i = 0; i < m_doc.slides.size(); ++i) {
            const Doc::Slide &s = m_doc.slides.at(i);
            auto *item = new QListWidgetItem(
                    tr("%1 · %2 ms").arg(i + 1).arg(s.holdMs), this);
            item->setData(Qt::UserRole + 1, s.id);
            item->setToolTip(tr("%1 — %2, hold %3 ms, %4")
                                     .arg(s.name.isEmpty() ? tr("Slide %1").arg(i + 1) : s.name,
                                          s.transition)
                                     .arg(s.holdMs)
                                     .arg(s.reveal));
            if (const Doc::Page *p = pageById(m_doc, s.page))
                item->setIcon(QIcon(thumbnail(m_doc, *p, s.camera, m_thumbWidth)));
            if (i == active)
                setCurrentItem(item);
        }
    } else {
        for (int i = 0; i < m_doc.pages.size(); ++i) {
            const Doc::Page &p = m_doc.pages.at(i);
            // Numbered by position, not by name: a frame's number is where it
            // is in the sequence, and renaming a page must not renumber it.
            auto *item = new QListWidgetItem(
                    m_kind == Kind::Keyframes ? tr("%1 · %2 ms").arg(i + 1).arg(p.duration)
                                              : tr("%1 · %2 ms").arg(i + 1).arg(p.duration),
                    this);
            item->setData(Qt::UserRole + 1, p.id);
            item->setToolTip(tr("%1 — %2 ms").arg(p.name).arg(p.duration));
            item->setIcon(QIcon(thumbnail(m_doc, p, p.rect(), m_thumbWidth)));
            if (i == active)
                setCurrentItem(item);
        }
    }
    m_filling = false;
}

void FrameStrip::dropEvent(QDropEvent *e)
{
    const int from = currentRow();
    const QModelIndex under = indexAt(e->position().toPoint());
    const int to = under.isValid() ? under.row() : count() - 1;
    e->ignore(); // the document is reordered, and the strip refills from it
    if (from >= 0 && to >= 0 && from != to)
        Q_EMIT moved(from, to);
}

// ------------------------------------------------------------ EasingCurve ---

EasingCurve::EasingCurve(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("easingCurve"));
    setMinimumSize(96, 72);
    setCursor(Qt::CrossCursor);
}

void EasingCurve::setEasing(const Doc::Easing &e)
{
    m_easing = e;
    update();
}

QPointF EasingCurve::toWidget(QPointF unit) const
{
    const QRectF box = rect().adjusted(8, 8, -8, -8);
    return QPointF(box.left() + unit.x() * box.width(),
                   box.bottom() - unit.y() * box.height());
}

QPointF EasingCurve::toUnit(QPointF pos) const
{
    const QRectF box = rect().adjusted(8, 8, -8, -8);
    if (box.width() <= 0 || box.height() <= 0)
        return QPointF();
    return QPointF(qBound(0.0, (pos.x() - box.left()) / box.width(), 1.0),
                   // y is allowed outside 0–1: an overshoot is a legitimate
                   // envelope, and clamping it would silently flatten one.
                   qBound(-0.5, (box.bottom() - pos.y()) / box.height(), 1.5));
}

void EasingCurve::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = rect().adjusted(8, 8, -8, -8);

    p.fillRect(rect(), colour("surface-sunken"));
    p.setPen(QPen(colour("border"), 1));
    p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setPen(QPen(colour("grid"), 1, Qt::DotLine));
    p.drawLine(toWidget(QPointF(0, 0)), toWidget(QPointF(1, 1)));

    // The curve itself is sampled through Easing::at, so what is drawn is what
    // the tween will do — including Bounce, which is not a cubic at all.
    QPainterPath path(toWidget(QPointF(0, m_easing.at(0))));
    for (int i = 1; i <= 64; ++i) {
        const qreal t = qreal(i) / 64;
        path.lineTo(toWidget(QPointF(t, m_easing.at(t))));
    }
    p.setPen(QPen(colour("accent"), 2));
    p.drawPath(path);

    const bool draggable =
            m_easing.preset.compare(QStringLiteral("Bounce"), Qt::CaseInsensitive) != 0;
    if (!draggable)
        return;
    p.setPen(QPen(colour("handle-stroke"), 1));
    for (const QPointF &c : {m_easing.c1, m_easing.c2}) {
        p.setBrush(colour("handle-fill"));
        p.drawEllipse(toWidget(c), 4, 4);
    }
    p.setPen(QPen(colour("border"), 1, Qt::DashLine));
    p.drawLine(toWidget(QPointF(0, 0)), toWidget(m_easing.c1));
    p.drawLine(toWidget(QPointF(1, 1)), toWidget(m_easing.c2));
}

void EasingCurve::mousePressEvent(QMouseEvent *e)
{
    if (m_easing.preset.compare(QStringLiteral("Bounce"), Qt::CaseInsensitive) == 0)
        return;
    const QPointF pos = e->position();
    const qreal d1 = QLineF(pos, toWidget(m_easing.c1)).length();
    const qreal d2 = QLineF(pos, toWidget(m_easing.c2)).length();
    if (qMin(d1, d2) > 12)
        return;
    m_dragging = d1 <= d2 ? 0 : 1;
    mouseMoveEvent(e);
}

void EasingCurve::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging < 0)
        return;
    const QPointF u = toUnit(e->position());
    if (m_dragging == 0)
        m_easing.c1 = u;
    else
        m_easing.c2 = u;
    // Dragging makes it Custom…: the points no longer say what the preset name
    // said, and the name is what the file and the drop-down both read.
    m_easing.preset = QStringLiteral("Custom…");
    update();
    Q_EMIT changed(m_easing);
}

void EasingCurve::mouseReleaseEvent(QMouseEvent *)
{
    m_dragging = -1;
}

// ------------------------------------------------------------ AnimPreview ---

AnimPreview::AnimPreview(const Doc::Document &d, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preview"));
    setObjectName(QStringLiteral("animPreview"));
    m_loop = d.anim.loop;

    // The export's own frame list: whatever the preview shows is what the GIF
    // will hold, because there is no second renderer to disagree with.
    AnimExport::Options opts;
    opts.scale = 1.0;
    const AnimExport::Rendered frames = AnimExport::render(d, opts);
    m_images = frames.images;
    m_ms = frames.ms;

    // Fit a long page into something a screen can show.
    if (!m_images.isEmpty()) {
        const QSize size = m_images.first().size();
        const qreal k = qMin(1.0, qMin(900.0 / qMax(1, size.width()),
                                       640.0 / qMax(1, size.height())));
        if (k < 1.0) {
            for (QImage &img : m_images)
                img = img.scaled(size * k, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
    }

    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(tk("sp-3"), tk("sp-3"), tk("sp-3"), tk("sp-3"));
    v->setSpacing(tk("sp-2"));

    m_view = new QLabel(this);
    m_view->setObjectName(QStringLiteral("previewCanvas"));
    m_view->setAlignment(Qt::AlignCenter);
    m_view->setMinimumSize(240, 180);
    v->addWidget(m_view, 1);

    m_scrub = new QSlider(Qt::Horizontal, this);
    m_scrub->setRange(0, qMax(0, m_images.size() - 1));
    connect(m_scrub, &QSlider::valueChanged, this, [this](int at) {
        if (!isPlaying())
            showFrame(at);
    });
    v->addWidget(m_scrub);

    auto *row = new QHBoxLayout;
    row->setSpacing(tk("sp-2"));
    m_play = new QToolButton(this);
    m_play->setText(tr("Pause"));
    m_play->setToolTip(tr("Play or pause"));
    connect(m_play, &QToolButton::clicked, this, [this] { setPlaying(!isPlaying()); });
    row->addWidget(m_play);

    m_loopBox = new QCheckBox(tr("Loop"), this);
    m_loopBox->setChecked(m_loop);
    connect(m_loopBox, &QCheckBox::toggled, this, [this](bool on) { m_loop = on; });
    row->addWidget(m_loopBox);

    m_readout = new QLabel(this);
    m_readout->setObjectName(QStringLiteral("numeric"));
    row->addWidget(m_readout);
    row->addStretch();

    auto *close = new QToolButton(this);
    close->setText(tr("Close"));
    connect(close, &QToolButton::clicked, this, &QDialog::accept);
    row->addWidget(close);
    v->addLayout(row);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this] {
        step();
        if (m_playing)
            m_timer->start(qMax(10, m_ms.value(m_at, 100)));
    });

    if (m_images.isEmpty()) {
        m_view->setText(tr("There is nothing to play: this document has no frames."));
        m_play->setEnabled(false);
        m_scrub->setEnabled(false);
    } else {
        showFrame(0);
        setPlaying(true);
    }
}

int AnimPreview::totalMs() const
{
    int total = 0;
    for (int ms : m_ms)
        total += ms;
    return total;
}

bool AnimPreview::isPlaying() const
{
    return m_playing;
}

void AnimPreview::showFrame(int index)
{
    if (m_images.isEmpty())
        return;
    m_at = qBound(0, index, m_images.size() - 1);
    m_view->setPixmap(QPixmap::fromImage(m_images.at(m_at)));
    m_readout->setText(tr("frame %1 / %2 · %3 ms of %4")
                               .arg(m_at + 1)
                               .arg(m_images.size())
                               .arg(m_ms.value(m_at))
                               .arg(totalMs()));
    if (m_scrub->value() != m_at) {
        const QSignalBlocker blocked(m_scrub);
        m_scrub->setValue(m_at);
    }
}

void AnimPreview::setPlaying(bool on)
{
    if (m_images.isEmpty())
        return;
    m_playing = on;
    if (on)
        m_timer->start(qMax(10, m_ms.value(m_at, 100)));
    else
        m_timer->stop();
    m_play->setText(on ? tr("Pause") : tr("Play"));
}

void AnimPreview::step()
{
    if (m_images.isEmpty())
        return;
    const int next = m_at + 1;
    if (next >= m_images.size() && !m_loop) {
        setPlaying(false);
        return;
    }
    showFrame(next >= m_images.size() ? 0 : next);
}
