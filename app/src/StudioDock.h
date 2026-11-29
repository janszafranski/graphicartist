#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>

// The Studio dock: §10 of the UI spec.
//
// Three tab groups at the right edge, each a tab strip over one visible panel,
// built from the spec's panel tables. Panel bodies are created on first use, so
// twenty panels do not cost twenty panels' worth of widgets at startup.
//
// §11's real docking — float, re-dock, drag between groups, collapse to the
// 26px rail — is specified but not implemented here; the groups are fixed in
// place for this milestone.
class StudioDock : public QWidget
{
public:
    explicit StudioDock(QWidget *parent = nullptr);

    /** Raise the named panel, switching group if needed. Returns false if unknown. */
    bool showPanel(const QString &name);

    QStringList panelNames() const;

    /** The named panel's body, built if it has not been shown yet. Null if the
     *  spec has no such panel. */
    QWidget *panelWidget(const QString &name);

    /** One control inside a panel, by the spec label it was built from — the
     *  same label-not-position rule the context toolbar uses, so a reordered
     *  panel table cannot connect the wrong widget. Builds the panel if
     *  needed. */
    QWidget *control(const QString &panel, const QString &label,
                     const QString &member = QString());

    /** Called with (panel name, body) each time a panel body is created, which
     *  is when the window gives its controls their behaviour. Panels are built
     *  lazily, so there is no single moment at startup to do it in. */
    std::function<void(QString, QWidget *)> onPanelBuilt;

    /** Announce the panels already built — the default tab of each group, which
     *  exists before the window has had a chance to install onPanelBuilt.
     *  Without this those three panels would be the only inert ones. */
    void announceBuiltPanels();

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    QWidget *buildGroup(int index, QWidget *parent);
    /** Give the group holding @a panel enough height to show it, taking the
     *  space from the roomiest other group. */
    void growGroupFor(const QString &panel);
    QWidget *panelBody(const QString &name, QWidget *parent);
    /** Fill in a stack page the first time it is needed. */
    void realise(const QString &name, QWidget *host);

    struct Group;
    QVector<Group *> m_groups;
    class QSplitter *m_splitter = nullptr;
    QVector<int> m_defaultHeights;
    bool m_sized = false;
};
