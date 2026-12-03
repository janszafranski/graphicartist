#pragma once

#include "PanelHost.h"
#include "doc/Doc.h"

#include <QHash>
#include <QJsonObject>
#include <QWidget>

class QStackedWidget;
class QTabBar;
class QLabel;

// The bottom dock: §10.1's wide, timeline-shaped panels, and §2.2's 140px
// region that collapses to a 12px grip.
//
// Which panels it carries is the document's mode, read from the spec's own
// §10.1 table rather than hard-coded here — so moving Easing out of Keyframe
// mode is an edit to docs/UI-SPEC.md.
class BottomDock : public QWidget, public PanelHost
{
    Q_OBJECT
public:
    explicit BottomDock(QWidget *parent = nullptr);

    /** Show the tab set §10.1 gives @a mode, and open or collapse as that
     *  table says. Keeps the current tab when the new mode still has it. */
    void setMode(Doc::Mode mode);
    Doc::Mode mode() const { return m_mode; }

    bool showPanel(const QString &name) override;
    QWidget *panelWidget(const QString &name) override;
    QWidget *control(const QString &panel, const QString &label,
                     const QString &member = QString()) override;
    QStringList panelNames() const override;

    /** The tab currently showing, or empty when collapsed. */
    QString currentPanel() const;

    void setCollapsed(bool on);
    bool isCollapsed() const { return m_collapsed; }

    /** Announce the panel bodies already built, for a host that installed
     *  onPanelBuilt after construction — the same catch-up StudioDock needs. */
    void announceBuiltPanels();

    /** The part of a workspace (§11.5) this dock owns: its height, whether it
     *  is open, and which of the mode's tabs is up. Which tabs it *has* is the
     *  document's mode and not the workspace's business. */
    QJsonObject saveLayout() const;
    void restoreLayout(const QJsonObject &layout);

private:
    void rebuild();
    void realise(const QString &name, QWidget *host);

    Doc::Mode m_mode = Doc::Mode::Drawing;
    bool m_collapsed = true;
    int m_openHeight = 140;
    QTabBar *m_tabs = nullptr;
    QStackedWidget *m_stack = nullptr;
    QLabel *m_title = nullptr;
    QWidget *m_body = nullptr;  // tabs + header + stack
    QWidget *m_grip = nullptr;  // the 12px collapsed state
    QStringList m_names;
    QHash<QString, QWidget *> m_built; // panel name -> its host, kept across modes
};
