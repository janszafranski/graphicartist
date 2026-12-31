#pragma once

#include "Glass.h"
#include "Prefs.h"

#include <QDialog>
#include <QHash>
#include <QStringList>
#include <QWidget>

class QLabel;
class QListWidget;
class QStackedWidget;
class QTabletEvent;

/** §K.4's pressure calibration pad: press on it with the stylus and it reports
 *  the lightest and the heaviest **raw** reading the device has produced since
 *  it was last cleared.
 *
 *  It reads `QTabletEvent` directly, which is the only way to see a reading
 *  before `Prefs::calibrate` has been applied to it — a canvas stroke is
 *  already calibrated by the time anything else can look at it, so calibrating
 *  from one would compound the correction every time somebody repeated it.
 *
 *  `sample()` is public for the same reason `CanvasView::setPenPressure` is:
 *  the suite cannot manufacture a tablet device, and a widget whose only
 *  behaviour is unreachable from a test is a widget with no evidence. */
class PressurePad : public QWidget
{
    Q_OBJECT
public:
    explicit PressurePad(QWidget *parent = nullptr);

    /** Record one raw reading, 0..1. Out-of-range values are clamped rather
     *  than dropped: a driver that reports 1.02 has still reported a hardest
     *  press, and dropping it would calibrate the ceiling to the second
     *  hardest. */
    void sample(qreal raw);
    /** Throw the readings away — the dialog's Start again. */
    void forget();

    bool sawAnything() const { return m_count > 0; }
    qreal lowest() const { return m_lowest; }
    qreal highest() const { return m_highest; }
    /** The most recent reading, which is what the bar draws. -1 before any. */
    qreal latest() const { return m_latest; }

protected:
    void paintEvent(QPaintEvent *e) override;
    void tabletEvent(QTabletEvent *e) override;
    QSize sizeHint() const override;

private:
    int m_count = 0;
    qreal m_lowest = 1.0;
    qreal m_highest = 0.0;
    qreal m_latest = -1.0;
};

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

    /** What the Appearance page's Glass box shows (JAN-1137):
     *  `MainWindow::glassSwitch()`. Greyed out, it leaves `glass` as it was. */
    void setGlassSwitch(const Glass::Switch &glass);

private:
    QWidget *addPage(const QString &name);
    void keep(const QString &name, QWidget *w);
    void syncEnabled();

    QListWidget *m_pages = nullptr;
    QStackedWidget *m_stack = nullptr;
    QHash<QString, QWidget *> m_controls;
    Glass::Switch m_glassSwitch;
    QLabel *m_glassNote = nullptr;
    bool m_glassStored = false;
    bool m_glassShown = false;
};
