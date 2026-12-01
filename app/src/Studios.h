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
                 const QVector<QImage> &others, QWidget *parent = nullptr);

    QVector<Doc::Filter> stack() const { return m_stack; }

    /** The retouched pixels, or a null image when no retouch tool was used.
     *  Retouching *is* destructive — it edits pixels, not a description of an
     *  edit — so it is answered separately and the caller decides whether to
     *  replace the source with it. */
    QImage retouched() const;

    /** Exposed for the test. */
    void addFilter(const QString &id);
    void removeCurrentFilter();
    void setTrialZone(bool on);
    QVector<Doc::Filter> stackForPreview() const { return m_stack; }

private:
    class Canvas;
    void refreshStackList();
    void refreshPreview();
    void rebuildFilterList(const QString &group);

    Canvas *m_canvas = nullptr;
    QListWidget *m_stackList = nullptr;
    QListWidget *m_choices = nullptr;
    QVBoxLayout *m_params = nullptr;
    QVector<Doc::Filter> m_stack;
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
