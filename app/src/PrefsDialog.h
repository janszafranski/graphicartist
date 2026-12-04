#pragma once

#include "Prefs.h"

#include <QDialog>
#include <QHash>
#include <QStringList>

class QListWidget;
class QStackedWidget;

// The Preferences dialog — Tools ▸ Options…, the standard toolbar's Options
// button (UI-SPEC §4 #19) and the selection overlay's Options (§8 #9).
//
// Seven pages, a list down the side. Like every other dialog here it does not
// write anything: it answers with a Prefs::Settings and the caller decides
// what to do with it, so Cancel genuinely leaves nothing behind — including no
// half-applied UI scale.
//
// Every control is registered under a name (control("autosave-minutes")), for
// two reasons that turned out to be the same reason: the test can drive the
// dialog without guessing at child widgets, and §K's keyboard case can walk
// the registry and require that each one is reachable by Tab and operable
// without a mouse.
class PrefsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PrefsDialog(const Prefs::Settings &initial, QWidget *parent = nullptr);

    Prefs::Settings settings() const;
    void setSettings(const Prefs::Settings &s);

    QStringList pageNames() const;
    void showPage(const QString &name);
    QString currentPage() const;

    /** A control by its registered name, or nullptr. */
    QWidget *control(const QString &name) const { return m_controls.value(name); }
    QStringList controlNames() const { return m_controls.keys(); }

    /** Put everything back to the built-in defaults — the dialog's own
     *  Restore Defaults. Does not close, so it can be looked at before it is
     *  accepted. */
    void restoreDefaults();

private:
    QWidget *addPage(const QString &name);
    void keep(const QString &name, QWidget *w);
    void syncEnabled();

    QListWidget *m_pages = nullptr;
    QStackedWidget *m_stack = nullptr;
    QHash<QString, QWidget *> m_controls;
};
