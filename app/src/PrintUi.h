#pragma once

#include "Studios.h"
#include "io/Print.h"

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

// The print, publish and preview surfaces: UI-SPEC §13's fourth modal studio
// and the two dialogs behind File ▸ Print… and File ▸ Publish PDF… (g. 156–162).
//
// All three ask Print::sheets() the same question and draw the answer with
// Print::renderSheet(), so the preview in the Print dialog, the preview studio
// and the PDF are three views of one laid-out job rather than three guesses at
// it (FORMATS §22.1).

/** The sheet under the glass: one Print::Sheet, fitted, with a shadow and the
 *  printable area dashed. Navigation belongs to whoever owns it. */
class SheetView : public QWidget
{
    Q_OBJECT
public:
    explicit SheetView(QWidget *parent = nullptr);

    /** @a d is held by reference by the caller's lifetime, not copied: a
     *  preview of a 300-object drawing should not copy it on every keystroke. */
    void setJob(const Doc::Document *d, const Print::Options &o, const QVector<int> &selection);
    void setSheets(const QVector<Print::Sheet> &sheets);
    void showSheet(int index);

    int sheetIndex() const { return m_index; }
    int sheetCount() const { return m_sheets.size(); }
    QString sheetLabel() const;

signals:
    void sheetChanged(int index);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    const Doc::Document *m_doc = nullptr;
    Print::Options m_options;
    QVector<int> m_selection;
    QVector<Print::Sheet> m_sheets;
    int m_index = 0;
    QImage m_cache;
    int m_cached = -1;
};

/** The controls g. 160–161 shares between printing and publishing: Range,
 *  Include, Reverse, Scale and its fit modes, Auto Rotate, and the imposition,
 *  marks, separation and tiling settings behind More Options.
 *
 *  One widget rather than two copies, because the two dialogs disagreeing about
 *  what "Shrink to Fit" means is exactly the class of bug the single
 *  Print::Options struct exists to prevent. */
class PrintOptionsForm : public QWidget
{
    Q_OBJECT
public:
    explicit PrintOptionsForm(QWidget *parent = nullptr);

    void setOptions(const Print::Options &o);
    Print::Options options() const;

    /** Range::CurrentSelection is offered only when something is selected,
     *  which is what g. 160's "appearing in the Range drop-down list after
     *  selection" means. */
    void setHasSelection(bool has);

    /** More Options (g. 159): the second half of the form, hidden until asked
     *  for. A profile that forces marks on shows them here already ticked. */
    void setMoreVisible(bool on);
    bool moreVisible() const;

signals:
    void changed();

private:
    void syncEnabled();

    QComboBox *m_range = nullptr;
    QLineEdit *m_pages = nullptr;
    QComboBox *m_include = nullptr;
    QCheckBox *m_reverse = nullptr;
    QDoubleSpinBox *m_scale = nullptr;
    QComboBox *m_fit = nullptr;
    QCheckBox *m_autoRotate = nullptr;
    QWidget *m_more = nullptr;
    QComboBox *m_imposition = nullptr;
    QSpinBox *m_rows = nullptr;
    QSpinBox *m_columns = nullptr;
    QCheckBox *m_marks = nullptr;
    QCheckBox *m_separations = nullptr;
    QCheckBox *m_tile = nullptr;
    QDoubleSpinBox *m_overlap = nullptr;
    bool m_hasSelection = false;
    bool m_loading = false;
};

/** g. 159's Print dialog: the printer, the profile-free settings above, the
 *  copies, and a live preview with page navigation. */
class PrintDialog : public QDialog
{
    Q_OBJECT
public:
    PrintDialog(const Doc::Document *d, const Print::Options &o, const QVector<int> &selection,
                QWidget *parent = nullptr);

    Print::Options options() const;
    /** The chosen printer's name, or Print::kToFile for "Print to File (PDF)",
     *  which is always offered — a build on a machine with no printer at all
     *  can still produce the job. */
    QString printerName() const;
    void setPrinterName(const QString &name);

    /** For the test and for Preview's own Print button. */
    PrintOptionsForm *form() const { return m_form; }
    SheetView *preview() const { return m_preview; }

private:
    void refresh();

    const Doc::Document *m_doc = nullptr;
    QVector<int> m_selection;
    QComboBox *m_printer = nullptr;
    QSpinBox *m_copies = nullptr;
    QCheckBox *m_collate = nullptr;
    PrintOptionsForm *m_form = nullptr;
    SheetView *m_preview = nullptr;
    QLabel *m_sheetLabel = nullptr;
};

/** g. 161's Publish PDF dialog: the profile first, because it sets everything
 *  else, then the range and the scale. */
class PublishPdfDialog : public QDialog
{
    Q_OBJECT
public:
    PublishPdfDialog(const Doc::Document *d, const Print::Options &o,
                     const QVector<int> &selection, QWidget *parent = nullptr);

    Print::Options options() const;
    Print::Profile profile() const;
    void selectProfile(const QString &name);

    PrintOptionsForm *form() const { return m_form; }
    SheetView *preview() const { return m_preview; }
    /** The profile's own sentence about what it promises — g. 162's "the dialog
     *  updates with the selected profile's new settings". */
    QString profileNote() const;

private:
    void refresh();

    const Doc::Document *m_doc = nullptr;
    QVector<int> m_selection;
    QComboBox *m_profileBox = nullptr;
    QLabel *m_compatibility = nullptr;
    QLabel *m_note = nullptr;
    PrintOptionsForm *m_form = nullptr;
    SheetView *m_preview = nullptr;
    QLabel *m_sheetLabel = nullptr;
};

/** UI-SPEC §13's fourth studio — Print/PDF Preview (g. 156–158).
 *
 *  "Print Preview is interactive because a main feature is to provide
 *  print-time imposition": the Imposition toolbar relays the sheets as you
 *  change the mode, and whatever is set here is carried into the Print or the
 *  Publish PDF dialog the studio hands back to (g. 157). */
class PrintPreviewStudio : public Studio
{
    Q_OBJECT
public:
    PrintPreviewStudio(const Doc::Document *d, const Print::Options &o,
                       const QVector<int> &selection, QWidget *parent = nullptr);

    /** What the studio was closed with. Close Preview answers None. */
    enum class Next { None, Print, Publish };
    Next next() const { return m_next; }

    Print::Options options() const { return m_options; }
    QString printerName() const;

    SheetView *preview() const { return m_preview; }
    int sheetCount() const;

    /** Driven by the toolbars, and by the test. */
    void setImposition(Print::Imposition mode);
    void setPageMarks(bool on);
    void setMargins(const Doc::Margins &m);
    void nextSheet();
    void previousSheet();

private:
    void relayout();

    const Doc::Document *m_doc = nullptr;
    QVector<int> m_selection;
    Print::Options m_options;
    Next m_next = Next::None;
    SheetView *m_preview = nullptr;
    QComboBox *m_printer = nullptr;
    QComboBox *m_imposition = nullptr;
    QSpinBox *m_rows = nullptr;
    QSpinBox *m_columns = nullptr;
    QDoubleSpinBox *m_margin[4] = {nullptr, nullptr, nullptr, nullptr};
    QCheckBox *m_marks = nullptr;
    QLabel *m_sheetLabel = nullptr;
};

namespace Print {
/** The printer drop-down's always-present last entry. */
extern const char *const kToFile;

/** Installed printers, plus kToFile. */
QStringList printerNames();
} // namespace Print
