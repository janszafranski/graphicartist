#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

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

private:
    QWidget *buildGroup(int index, QWidget *parent);
    QWidget *panelBody(const QString &name, QWidget *parent);

    struct Group;
    QVector<Group *> m_groups;
};
