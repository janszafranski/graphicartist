#pragma once

#include "Prefs.h"

#include <QDialog>
#include <QHash>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QTabWidget;

// The Options dialog — Tools ▸ Options…, the standard toolbar's Options and
// §7.1's Options button. UI-SPEC §13.2.
//
// Like ContourDialog and FxDialog it owns no state of its own: it is handed a
// Prefs::Settings, it edits a copy, and `settings()` hands back the result.
// The caller decides whether to keep it, so Cancel leaves nothing behind and
// OK is one call to Prefs::set().
//
// Every control is reachable by the name it is declared with — `control()` —
// which is how the test drives all five pages without knowing the layout, and
// how a page that gains a control but no behaviour shows up as inert in the
// same way a panel's does.
class PrefsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PrefsDialog(const Prefs::Settings &s, QWidget *parent = nullptr);

    /** What the form says right now. */
    Prefs::Settings settings() const;

    /** Load the form from @a s. The constructor and Restore Defaults both go
     *  through here, so there is one place that knows which control shows which
     *  setting and no way for the two to drift apart. */
    void setSettings(const Prefs::Settings &s);

    /** The five pages, in order, by their tab labels. */
    QStringList pageNames() const;
    /** Show a page by name, for the test and for the three entry points that
     *  want to land somewhere specific. */
    bool showPage(const QString &name);
    QString currentPage() const;

    /** A control by the name it was built with — "Autosave every". */
    QWidget *control(const QString &name) const;
    /** Every name, so a test can assert the dialog has not quietly lost one. */
    QStringList controlNames() const;

private:
    QWidget *buildUnits();
    QWidget *buildSnapping();
    QWidget *buildAutosave();
    QWidget *buildTablet();
    QWidget *buildPerformance();
    /** Remember a control by name and hand it back, so building a row and
     *  registering it are one step and cannot disagree. */
    template<typename T>
    T *named(const QString &name, T *w)
    {
        m_controls.insert(name, w);
        return w;
    }
    void syncEnabled();

    Prefs::Settings m_initial;
    QTabWidget *m_tabs = nullptr;
    QHash<QString, QWidget *> m_controls;

    QComboBox *m_units = nullptr;
    QCheckBox *m_snapEnabled = nullptr;
    QCheckBox *m_snapGrid = nullptr;
    QCheckBox *m_snapGuides = nullptr;
    QCheckBox *m_snapObjects = nullptr;
    QCheckBox *m_snapPage = nullptr;
    QDoubleSpinBox *m_snapRadius = nullptr;
    QDoubleSpinBox *m_gridSpacing = nullptr;
    QSpinBox *m_gridDivisions = nullptr;
    QCheckBox *m_gridVisible = nullptr;
    QCheckBox *m_autosave = nullptr;
    QSpinBox *m_autosaveMinutes = nullptr;
    QCheckBox *m_keepDeclined = nullptr;
    QCheckBox *m_tabletPressure = nullptr;
    QCheckBox *m_tabletTilt = nullptr;
    QSpinBox *m_tabletMinWidth = nullptr;
    QSpinBox *m_undoLimit = nullptr;
    QCheckBox *m_antialias = nullptr;
    QCheckBox *m_cull = nullptr;
    QSpinBox *m_imageCache = nullptr;
};
