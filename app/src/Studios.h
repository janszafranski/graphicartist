#pragma once

#include "doc/Doc.h"
#include "doc/Raster.h"
#include "doc/Trace.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QImage>
#include <QVector>

class QBoxLayout;
class QComboBox;
class QLabel;
class QListWidget;
class QSlider;
class QToolButton;
class QVBoxLayout;

// UI-SPEC §13's modal studios — the three that work on a picture.
//
// They share one frame class, because §13 specifies one: a title bar, a left
// tool column, a central workspace, a right control stack and an OK/Cancel
// footer. A studio does not use the context toolbar; it owns the whole window
// while it is open.
//
// None of them touches the document. Each answers with a value — a mask, a
// filter stack, a set of trace options — and the caller puts that through the
// Editor, so a studio's result is one undo entry like any other edit and a
// cancelled studio leaves nothing behind.

/** The shared frame. */
class Studio : public QDialog
{
    Q_OBJECT
public:
    Studio(const QString &title, QWidget *parent = nullptr);

    /** The studio's own working copy of the picture. */
    const QImage &source() const { return m_source; }

protected:
    void setSource(const QImage &img) { m_source = img; }

    /** A left-column tool. Checkable tools are mutually exclusive. */
    QToolButton *addTool(const QString &iconId, const QString &label, bool checkable = true);
    void addToolGap();

    /** Fill the centre. */
    void setWorkspace(QWidget *w);

    /** A titled group in the right-hand control stack. */
    QBoxLayout *addGroup(const QString &title);
    /** A labelled slider in @a into, 0–@a max, starting at @a value. */
    QSlider *addSlider(QBoxLayout *into, const QString &label, int min, int max, int value);
    QComboBox *addDrop(QBoxLayout *into, const QString &label, const QStringList &items);
    QToolButton *addAction(QBoxLayout *into, const QString &label);

    /** The checked tool's label, or empty. */
    QString currentTool() const;
    void setCurrentTool(const QString &label);

    QLabel *footerNote() const { return m_note; }

    /** The footer's own buttons, for a studio whose way out is not "OK". g. 158
     *  calls the Preview's exit **Close Preview**, and a studio that changes
     *  nothing has nothing to cancel. */
    QDialogButtonBox *footerButtons() const { return m_buttons; }

    /** The right-hand control stack, for a studio that adds a widget of its
     *  own rather than one of the helpers above. */
    QVBoxLayout *controls() const { return m_controls; }

private:
    QImage m_source;
    QVBoxLayout *m_toolColumn = nullptr;
    QVBoxLayout *m_controls = nullptr;
    QBoxLayout *m_centre = nullptr;
    QLabel *m_note = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    QVector<QToolButton *> m_tools;
};

// ----------------------------------------------------------------- cutout ---

/** Background removal: keep and discard brushes, a grow tolerance and an edge
 *  feather (§13, g. 115–117). */
class CutoutStudio : public Studio
{
    Q_OBJECT
public:
    CutoutStudio(const QImage &source, QWidget *parent = nullptr);

    /** The alpha mask to store on the picture, or a null image when nothing
     *  was painted. */
    QImage mask() const { return m_mask; }

    /** §13's Output Type. `Vector` traces the mask's edge into a clip path
     *  instead of storing an alpha mask, which is what "vector-cropped"
     *  means — and it is why the two options are not just a quality setting. */
    enum class Output { AlphaEdged, VectorCropped };
    Output output() const;

    /** Exposed for the test: paint a dab at @a imagePoint in image pixels. */
    void dabAt(QPointF imagePoint, bool keep);
    int dabCount() const { return m_dabs.size(); }
    void recompute();

private:
    class Canvas;
    Canvas *m_canvas = nullptr;
    QVector<Raster::Dab> m_dabs;
    QImage m_mask;
    QSlider *m_size = nullptr;
    QSlider *m_tolerance = nullptr;
    QSlider *m_feather = nullptr;
    QComboBox *m_output = nullptr;
};

// ----------------------------------------------------------- photo filters ---

/** The non-destructive filter stack, its thumbnails, the Trial Zone and the
 *  three retouch tools (§13, g. 118–121). */
class FilterStudio : public Studio
{
    Q_OBJECT
public:
    FilterStudio(const QImage &source, const QVector<Doc::Filter> &stack,
                 const QVector<Doc::CloneDab> &clone, const QVector<Doc::RetouchDab> &retouch,
                 const QVector<QImage> &others, QWidget *parent = nullptr);

    QVector<Doc::Filter> stack() const { return m_stack; }

    /** The clone brush's dabs, the ones it was opened with included.
     *
     *  Dabs and not pixels, which is what makes the clone brush re-editable
     *  after a reopen — the reason is on `Doc::CloneDab`. It is why this studio
     *  still touches nothing destructively despite carrying g. 121's one
     *  genuinely destructive-looking tool. */
    QVector<Doc::CloneDab> cloneDabs() const { return m_clone; }

    /** g. 121's other two retouch tools' dabs, the ones it was opened with
     *  included. Kept apart from the clone dabs because they are replayed by a
     *  different function over the same pixels, not because they are a different
     *  kind of thing: all three are instructions stored over the original
     *  bytes. */
    QVector<Doc::RetouchDab> retouchDabs() const { return m_retouch; }

    /** Exposed for the test. */
    void addFilter(const QString &id);
    void removeCurrentFilter();
    void setTrialZone(bool on);
    QVector<Doc::Filter> stackForPreview() const { return m_stack; }
    /** The tool column is the frame's, but which retouch tool is up decides
     *  what the workspace and the footer do here, so a test has to be able to
     *  pick one. */
    using Studio::setCurrentTool;

    /** Where the clone brush lifts from, in source-image pixels. Ctrl+click,
     *  or a right-click, on the workspace does this. */
    void setCloneSource(QPointF imagePoint);
    QPointF cloneSource() const { return m_cloneSource; }
    /** Lay one dab down at @a imagePoint. The first dab of a stroke fixes the
     *  offset between the brush and its source, and the rest of the stroke
     *  keeps it — which is what makes a clone stroke copy a *region* rather
     *  than smear one disc. Does nothing until a source has been set. */
    void cloneDabAt(QPointF imagePoint);
    /** End the stroke, so the next one takes its offset afresh. */
    void endCloneStroke() { m_strokeFrom = QPointF(-1, -1); }

    /** Lay one Red-eye or Spot-repair dab at @a imagePoint, whichever of the
     *  two is the current tool. Does nothing under any other tool — including
     *  Clone, which has its own entry point because it needs a source first. */
    void retouchDabAt(QPointF imagePoint);

private:
    class Canvas;
    void refreshStackList();
    void refreshPreview();
    void rebuildFilterList(const QString &group);
    /** The footer line: the stack, and what each of g. 121's three retouch
     *  tools has done — all three of them do something now, so what this has to
     *  say is what the current one is for and what it has laid down. */
    void refreshNote();

    Canvas *m_canvas = nullptr;
    QListWidget *m_stackList = nullptr;
    QListWidget *m_choices = nullptr;
    QVBoxLayout *m_params = nullptr;
    QSlider *m_cloneSize = nullptr;
    QSlider *m_cloneOpacity = nullptr;
    QVector<Doc::Filter> m_stack;
    QVector<Doc::CloneDab> m_clone;
    QVector<Doc::RetouchDab> m_retouch;
    /** How much red the last red-eye dab actually found, so the footer can say
     *  "that dab found no red" rather than leaving a no-op to be discovered.
     *  -1 before the first one. */
    int m_lastRedEyePixels = -1;
    /** Negative until a source is picked — the same "outside the image"
     *  sentinel the workspace's own `imageAt()` answers, rather than a second
     *  boolean to keep in step with it. */
    QPointF m_cloneSource = QPointF(-1, -1);
    /** The first dab of the stroke in progress, negative between strokes. */
    QPointF m_strokeFrom = QPointF(-1, -1);
    QVector<QImage> m_others;
    QStringList m_favourites;
};

// --------------------------------------------------------------- autotrace ---

/** Bitmap to vectors: the three profiles, their sliders, the traced preview
 *  and Accept (§13, g. 121–123). */
class TraceStudio : public Studio
{
    Q_OBJECT
public:
    TraceStudio(const QImage &source, QWidget *parent = nullptr);

    Trace::Options options() const { return m_opt; }
    /** What the last Trace produced — the regions Accept will put on the page.
     *  Empty until Trace has been pressed, which is deliberate: tracing a
     *  photograph is seconds of work and should not happen on every keystroke. */
    QVector<Trace::Region> result() const { return m_result; }

    /** Exposed for the test. */
    void setProfile(Trace::Profile p);
    void runTrace();

private:
    class Canvas;
    void syncParams();

    Canvas *m_canvas = nullptr;
    Trace::Options m_opt;
    QVector<Trace::Region> m_result;
    QComboBox *m_profile = nullptr;
    QSlider *m_threshold = nullptr;
    QSlider *m_colours = nullptr;
    QSlider *m_simplify = nullptr;
    QSlider *m_smoothness = nullptr;
    QSlider *m_minArea = nullptr;
    QLabel *m_palette = nullptr;
};
