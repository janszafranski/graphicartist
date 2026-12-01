#pragma once

#include "doc/Doc.h"

#include <QDialog>
#include <QImage>
#include <QListWidget>
#include <QVector>
#include <QWidget>

class QLabel;
class QTimer;
class QToolButton;
class QCheckBox;
class QSlider;

// The composite controls of the Frames, Storyboard, Easing and Slides panels —
// the `strip` and `curve` types of UI-SPEC §1.1 — and the preview window.
//
// Same rule as DocWidgets: the generated panel body declares the slot and one
// of these drops into it. They read Doc types and emit intent; the Editor is
// never touched from here.

/** §10.3's frame, keyframe and slide strips. One widget for all three, because
 *  they are the same control over different things: thumbnails in sequence,
 *  numbered, draggable to reorder.
 *
 *  Thumbnails go through `Scene::paintPage` — the same walk as the canvas — so
 *  a frame's thumbnail cannot disagree with what the frame looks like. */
class FrameStrip : public QListWidget
{
    Q_OBJECT
public:
    enum class Kind {
        Frames,     // Stopframe: pages, with their durations
        Keyframes,  // Keyframe: pages, numbered as keys
        Slides      // Presentation: the camera rectangles
    };

    explicit FrameStrip(Kind kind, int thumbWidth, QWidget *parent = nullptr);

    void setDocument(const Doc::Document &d);
    Kind kind() const { return m_kind; }

Q_SIGNALS:
    /** A row was clicked: the frame or slide at @a index is now the one being
     *  edited. */
    void activated(int index);
    /** A row was dragged from @a from to @a to. */
    void moved(int from, int to);

protected:
    void dropEvent(QDropEvent *e) override;

private:
    void refill();

    Kind m_kind;
    int m_thumbWidth;
    Doc::Document m_doc;
    bool m_filling = false;
    // The strip rebuilds only when what it shows has actually changed: a
    // rebuild re-renders every thumbnail, and the panels sync on every
    // document change including every frame of a drag. Same argument as
    // PageList (FORMATS §18.1).
    QVector<Doc::Page> m_shownPages;
    QVector<Doc::Slide> m_shownSlides;
    int m_shownActive = -1;
    bool m_everFilled = false;
};

/** §10.3's Easing panel envelope: the unit square with the cubic drawn across
 *  it, and its two control points draggable.
 *
 *  Bounce is not a cubic (FORMATS §21.4), so its envelope is drawn from the
 *  curve's own values and cannot be dragged — a preset that cannot be dragged
 *  is better than one that silently is not what it says. */
class EasingCurve : public QWidget
{
    Q_OBJECT
public:
    explicit EasingCurve(QWidget *parent = nullptr);

    void setEasing(const Doc::Easing &e);
    Doc::Easing easing() const { return m_easing; }

Q_SIGNALS:
    void changed(const Doc::Easing &e);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QPointF toWidget(QPointF unit) const;
    QPointF toUnit(QPointF pos) const;

    Doc::Easing m_easing;
    int m_dragging = -1; // 0 or 1, the control point under the pointer
};

/** The preview window (g. 146, 150): the animation played at its own
 *  durations.
 *
 *  It plays **the export's own frame list** rather than a second renderer, so
 *  what the preview shows and what lands in the GIF cannot disagree. */
class AnimPreview : public QDialog
{
    Q_OBJECT
public:
    explicit AnimPreview(const Doc::Document &d, QWidget *parent = nullptr);

    int frameCount() const { return m_images.size(); }
    int currentFrame() const { return m_at; }
    int totalMs() const;
    bool isPlaying() const;

    /** Show frame @a index. Public so a screenshot or a test can hold the
     *  preview on a known frame instead of racing the timer. */
    void showFrame(int index);
    void setPlaying(bool on);
    /** Advance one frame, as the timer does. */
    void step();

private:
    QVector<QImage> m_images;
    QVector<int> m_ms;
    int m_at = 0;
    bool m_loop = true;
    // Kept apart from the timer being active: a single-shot timer is inactive
    // between frames, and "is it playing" must not flicker with it.
    bool m_playing = false;
    QLabel *m_view = nullptr;
    QLabel *m_readout = nullptr;
    QToolButton *m_play = nullptr;
    QCheckBox *m_loopBox = nullptr;
    QSlider *m_scrub = nullptr;
    QTimer *m_timer = nullptr;
};
