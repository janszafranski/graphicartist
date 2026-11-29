#pragma once

#include "Tokens.h"

#include <QMainWindow>
#include <QMap>
#include <QString>

class CanvasView;
class Ruler;
class StudioDock;
class QLabel;
class QHBoxLayout;
class QToolButton;

// The application window: §2 of the UI spec, assembled from spec/ui-spec.json.
//
// Region order, every metric, the menu trees, the Drawing toolbar's slots and
// flyouts, all 32 context toolbars and the Studio dock's panels come from the
// spec. Changing docs/UI-SPEC.md and re-running the spec build changes this
// window without touching C++.
class MainWindow : public QMainWindow
{
public:
    explicit MainWindow(QWidget *parent = nullptr);

    /** Select a tool by id (its own, or a flyout member's). */
    bool selectTool(const QString &toolId);

    /** Laid-out width of one context-toolbar row, per zone, for --measure.
     *  Takes the row's own spec id, since a tool can have more than one. */
    QMap<QString, int> contextZoneWidths(const QString &rowId);

    // Read-only handles on the window's own state. The smoke test in
    // app/tests drives the window through real input and then asks it what
    // happened; without these it would have to guess at child widgets.
    QString currentTool() const { return m_tool; }
    QToolButton *toolButton(const QString &slotId) const { return m_toolButtons.value(slotId); }
    QWidget *contextToolbar() const { return m_contextToolbar; }
    CanvasView *canvas() const { return m_canvas; }
    QString hintText() const;
    QString statusToolName() const;
    QString pointerReadout() const;

private:
    void buildMenus();
    QWidget *buildStandardToolbar();
    QWidget *buildToolColumn();
    QWidget *buildCanvasArea();
    QWidget *buildStatusBar();
    QWidget *buildHintBar();
    void rebuildContextToolbar(const QString &toolId);
    void setHint(const QString &text);

    CanvasView *m_canvas = nullptr;
    Ruler *m_hRuler = nullptr;
    Ruler *m_vRuler = nullptr;
    StudioDock *m_studio = nullptr;
    QWidget *m_contextToolbar = nullptr;
    QHBoxLayout *m_contextLayout = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_toolName = nullptr;
    QLabel *m_pointer = nullptr;
    QString m_tool;
    QMap<QString, QToolButton *> m_toolButtons;
    QMap<QString, QString> m_memberOwner; // flyout member id -> slot id
};
