#pragma once

#include <QDialog>
#include <QStringList>

class QComboBox;
class QLabel;
class QSpinBox;
class QTabWidget;

// Page Manager — the Pages panel's `Page Manager…` button (UI-SPEC §10.3).
//
// This is the **many-at-once** dialog and nothing else. Adding, duplicating and
// deleting one page already work from the panel's own three buttons, and the
// guide gives this dialog its own job: "DrawPlus lets you add a page after the
// last page in your drawing. You can also add one or more pages before or after
// a currently selected page; you can also copy objects from a chosen page", and
// "On Page Manager's Delete Page tab, specify the number of pages to delete and
// the page after which pages should be deleted."
//
// Two tabs, because the guide names one of them out loud and the sentence above
// it describes the other. Each is three controls, which is what those two
// sentences ask for and no more.
//
// Like GridSpacingDialog, DrawingScaleDialog and ContourDialog it **does not
// touch the document**: it answers with a Plan and the caller puts that through
// the Editor, so Cancel leaves nothing behind and there is one undo entry for
// the whole operation rather than one per page.
class PageManagerDialog : public QDialog
{
    Q_OBJECT
public:
    /** What the dialog was asked for, in document terms rather than in the
     *  dialog's own wording: indices into the list the dialog was given, which
     *  is `Document::activeList()` — so Page Manager works on master pages when
     *  the panel is showing masters, with no second code path. */
    struct Plan
    {
        enum Kind { Insert, Delete };
        Kind kind = Insert;
        /** How many pages. Never less than 1. */
        int count = 1;
        /** Insert: where the first new page lands. Delete: the first page to
         *  go. Both are 0-based and already resolved from the tab's own
         *  before/after wording, so the Editor needs no opinion about it. */
        int at = 0;
        /** Insert only: the page whose objects each new page starts with, or
         *  -1 for empty pages. */
        int copyFrom = -1;
    };

    /** @a pageNames is the active list in order, which is both what the two
     *  pickers offer and how many pages there are to reason about. */
    PageManagerDialog(const QStringList &pageNames, int activeIndex, QWidget *parent = nullptr);

    /** The plan for whichever tab is in front. */
    Plan plan() const;

    // Driven by the test, and by the widgets.
    void showInsertTab();
    void showDeleteTab();
    void setCount(int n);
    /** The page the operation is relative to: the one new pages go before or
     *  after, or the one deletion starts after. */
    void setRelativeTo(int index);
    void setInsertBefore(bool before);
    void setCopyFrom(int index);

    /** The sentence under the fields — the only place this dialog says what it
     *  is about to do, in pages rather than in indices. Read by the test, for
     *  the reason DrawingScaleDialog's readout is: an off-by-one in the
     *  before/after arithmetic is invisible in the fields and obvious here. */
    QString readout() const;

private:
    void syncReadout();
    /** How many pages a delete would actually take: a document keeps at least
     *  one page, so a request for more than there are is trimmed rather than
     *  refused. */
    int deletableCount() const;

    QStringList m_names;
    QTabWidget *m_tabs = nullptr;
    QSpinBox *m_insertCount = nullptr;
    QComboBox *m_insertWhere = nullptr; // Before / After
    QComboBox *m_insertPage = nullptr;
    QComboBox *m_copyFrom = nullptr;
    QSpinBox *m_deleteCount = nullptr;
    QComboBox *m_deleteAfter = nullptr;
    QLabel *m_readout = nullptr;
};
