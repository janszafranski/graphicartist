#pragma once

#include "Shortcuts.h"

#include <QDialog>

class QKeySequenceEdit;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// Help ▸ Keyboard Shortcuts… — UI-SPEC §3.1, FORMATS §38.
//
// Like DrawingScaleDialog it does not touch anything: it holds a copy of the
// map, and the caller takes `map()` on accept and writes it. Cancel leaves the
// keyboard exactly as it was, including the rows that were rebound and then
// reconsidered.
//
// One rule carries the whole dialog: a sequence another command already holds
// is **refused**, and the refusal names the holder. It is not accepted and
// sorted out afterwards, because two QActions on one sequence is Qt's
// AmbiguousShortcut — neither of them fires, the key looks dead, and nothing on
// screen says why (§38.3). So "assign" is a button and not a side effect of
// typing into the field: there has to be a moment at which the answer can be
// no.
class ShortcutsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShortcutsDialog(const Shortcuts::Map &map, QWidget *parent = nullptr);

    const Shortcuts::Map &map() const { return m_map; }

    // Driven by the test, and by the widgets.

    /** Put the cursor on @a command's row. False when there is no such row. */
    bool selectCommand(const QString &command);
    /** The command the selected row is for, or empty on a group row. */
    QString selectedCommand() const;
    /** Type @a key into the field, as `Assign` will read it. */
    void setTypedKey(const QKeySequence &key);
    /** The four buttons, by the names they wear. */
    void assign();
    void clearKey();
    void resetOne();
    void resetAll();

    /** The line under the field: what just happened, or why it did not. The
     *  only place a refusal is said out loud, so the test reads it rather than
     *  inferring one from the map not having changed. */
    QString message() const;

private:
    void rebuild();
    void syncRow(const QString &command);
    void syncButtons();

    Shortcuts::Map m_map;
    QTreeWidget *m_tree = nullptr;
    QKeySequenceEdit *m_edit = nullptr;
    QLabel *m_message = nullptr;
    QPushButton *m_assign = nullptr;
    QPushButton *m_clear = nullptr;
    QPushButton *m_resetOne = nullptr;
    QPushButton *m_resetAll = nullptr;
    QHash<QString, QTreeWidgetItem *> m_rows;
};
