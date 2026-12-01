#pragma once

#include <QString>
#include <QStringList>

#include <functional>

class QWidget;

// What the Studio dock and the bottom dock have in common, so Panels can wire
// a panel without knowing which dock it landed in.
//
// There are two docks because §10.1 says so — three tall groups at the right
// edge, and the wide timeline-shaped panels along the bottom — and exactly one
// place that gives a panel its behaviour. Without this, every lookup in
// Panels.cpp would have to try one dock and then the other.
class PanelHost
{
public:
    virtual ~PanelHost() = default;

    /** Raise the named panel. False when this host does not have it. */
    virtual bool showPanel(const QString &name) = 0;

    /** The panel's body, built if it has not been shown yet; null if this host
     *  does not have it. */
    virtual QWidget *panelWidget(const QString &name) = 0;

    /** One control inside a panel, by the spec label it was built from. */
    virtual QWidget *control(const QString &panel, const QString &label,
                             const QString &member = QString()) = 0;

    /** The panels this host can show right now. */
    virtual QStringList panelNames() const = 0;

    /** Called with (panel name, body) each time a panel body is created.
     *  Panels are built lazily, so there is no single moment at startup to give
     *  them their behaviour in. */
    std::function<void(QString, QWidget *)> onPanelBuilt;
};
