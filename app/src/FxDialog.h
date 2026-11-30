#pragma once

#include "doc/Doc.h"
#include "doc/Effects.h"

#include <QDialog>
#include <QVector>

class QListWidget;
class QVBoxLayout;
class QToolButton;

// The Filter Effects dialog — UI-SPEC §7.31 (g. 129).
//
// Not one of §13's four modal studios: those own the whole window and work on
// pixels, this is an ordinary dialog over one object's effect stack.
//
// **The parameter pane is generated from the effect schema**, exactly as the
// context toolbar and the Studio panels are generated from `spec/ui-spec.json`.
// Adding an effect kind in Effects.cpp puts it in this dialog with no widget
// code, and — the part that matters — a parameter whose range or default is
// changed there cannot disagree with the slider here, because there is only
// one statement of it.
//
// Like a studio, it does not touch the document: it answers with a stack and
// the caller puts that through the Editor, so OK is one undo entry and Cancel
// leaves nothing behind.
class FxDialog : public QDialog
{
    Q_OBJECT
public:
    /** @a node is previewed live; @a doc is needed only by a linked text frame,
     *  which cannot lay itself out without the frames before it. */
    FxDialog(const Doc::Node &node, const Doc::Document *doc, QWidget *parent = nullptr);

    QVector<Fx::Effect> stack() const { return m_stack; }

    // Driven by the test, and by the buttons.
    void addEffect(Fx::Kind k);
    void removeCurrent();
    void clearAll();
    void moveCurrent(int delta);
    void setCurrentIndex(int i);
    int currentIndex() const;
    void setEnabledAt(int i, bool on);
    /** Set one parameter of the current effect by its schema key. */
    void setParam(const QString &key, qreal value);
    /** The schema keys the parameter pane is currently showing. */
    QStringList parameterKeys() const;

private:
    class Preview;

    void refreshList();
    void refreshParams();
    void refreshPreview();

    Doc::Node m_node;
    const Doc::Document *m_doc;
    QVector<Fx::Effect> m_stack;
    int m_current = -1;

    QListWidget *m_list = nullptr;
    QVBoxLayout *m_params = nullptr;
    Preview *m_preview = nullptr;
    QToolButton *m_up = nullptr;
    QToolButton *m_down = nullptr;
    QToolButton *m_remove = nullptr;
    QToolButton *m_reset = nullptr;
    QStringList m_paramKeys;
    bool m_syncing = false;
};
