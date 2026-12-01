#include "PrefsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

/** The units offered, in the order Tools ▸ Measurement Units ▸ offers them, so
 *  the two lists cannot disagree. */
constexpr Geom::Unit kUnits[] = {Geom::Unit::Mm, Geom::Unit::Cm, Geom::Unit::In,
                                 Geom::Unit::Pt, Geom::Unit::Px, Geom::Unit::Pc};

/** A note under a page, in the smaller type the hint bar uses. Stated rather
 *  than implied: a page that cannot do everything its title suggests should say
 *  so where the person reading it is standing. */
QLabel *note(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    QFont f = l->font();
    // A font can be sized in points *or* in pixels, and the UI font here is
    // sized in pixels — asking for its point size then answers -1, and scaling
    // that is how you get a warning and no change.
    if (f.pointSizeF() > 0)
        f.setPointSizeF(f.pointSizeF() * 0.9);
    else if (f.pixelSize() > 0)
        f.setPixelSize(qMax(9, int(f.pixelSize() * 0.9)));
    l->setFont(f);
    l->setEnabled(false); // drawn in the disabled ink, which is what a note is
    return l;
}

} // namespace

PrefsDialog::PrefsDialog(const Prefs::Settings &s, QWidget *parent)
    : QDialog(parent), m_initial(s)
{
    setWindowTitle(tr("Options"));

    auto *outer = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    outer->addWidget(m_tabs);

    m_tabs->addTab(buildUnits(), tr("Units"));
    m_tabs->addTab(buildSnapping(), tr("Snapping"));
    m_tabs->addTab(buildAutosave(), tr("Autosave"));
    m_tabs->addTab(buildTablet(), tr("Tablet"));
    m_tabs->addTab(buildPerformance(), tr("Performance"));

    auto *buttons = new QDialogButtonBox(
            QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults,
            this);
    outer->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    // Restore Defaults goes through setSettings, the same path the form was
    // first filled by, rather than a second written-out copy of the defaults.
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
            [this] { setSettings(Prefs::defaults()); });

    setSettings(s);
}

void PrefsDialog::setSettings(const Prefs::Settings &s)
{
    // m_initial carries the values the controls cannot show exactly — see the
    // rounding note in settings() — so it moves with the form.
    m_initial = s;

    for (int i = 0; i < int(std::size(kUnits)); ++i) {
        if (kUnits[i] == s.units)
            m_units->setCurrentIndex(i);
    }
    m_snapEnabled->setChecked(s.snap.enabled);
    m_snapGrid->setChecked(s.snap.toGrid);
    m_snapGuides->setChecked(s.snap.toGuides);
    m_snapObjects->setChecked(s.snap.toObjects);
    m_snapPage->setChecked(s.snap.toPage);
    m_snapRadius->setValue(s.snap.radius);
    m_gridSpacing->setValue(s.grid.spacing);
    m_gridDivisions->setValue(s.grid.divisions);
    m_gridVisible->setChecked(s.grid.visible);
    m_autosave->setChecked(s.autosave);
    m_autosaveMinutes->setValue(s.autosaveMinutes);
    m_keepDeclined->setChecked(s.keepDeclinedRecovery);
    m_tabletPressure->setChecked(s.tabletPressure);
    m_tabletTilt->setChecked(s.tabletTilt);
    m_tabletMinWidth->setValue(s.tabletMinWidth);
    m_undoLimit->setValue(s.undoLimit);
    m_antialias->setChecked(s.antialias);
    m_cull->setChecked(s.cullOffscreen);
    m_imageCache->setValue(s.imageCacheMb);
    syncEnabled();
}

QWidget *PrefsDialog::buildUnits()
{
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    v->addLayout(form);

    m_units = named(QStringLiteral("Units"), new QComboBox(page));
    for (Geom::Unit u : kUnits)
        m_units->addItem(Geom::unitName(u));
    for (int i = 0; i < int(std::size(kUnits)); ++i) {
        if (kUnits[i] == m_initial.units)
            m_units->setCurrentIndex(i);
    }
    form->addRow(tr("New documents use"), m_units);

    v->addWidget(note(tr("Units are saved with each drawing, so this is only what a new one "
                         "starts in. Opening someone else's drawing keeps theirs; Tools ▸ "
                         "Measurement Units changes the one you have open."),
                      page));
    v->addStretch(1);
    return page;
}

QWidget *PrefsDialog::buildSnapping()
{
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    v->addLayout(form);

    m_snapEnabled = named(QStringLiteral("Snapping on"), new QCheckBox(page));
    m_snapEnabled->setChecked(m_initial.snap.enabled);
    form->addRow(tr("Snapping"), m_snapEnabled);

    const auto flag = [&](const QString &name, const QString &label, bool on) {
        auto *c = named(name, new QCheckBox(page));
        c->setChecked(on);
        form->addRow(label, c);
        connect(c, &QCheckBox::toggled, this, [this] { syncEnabled(); });
        return c;
    };
    m_snapGrid = flag(QStringLiteral("Snap to grid"), tr("Snap to grid"), m_initial.snap.toGrid);
    m_snapGuides =
            flag(QStringLiteral("Snap to guides"), tr("Snap to guides"), m_initial.snap.toGuides);
    m_snapObjects = flag(QStringLiteral("Snap to objects"), tr("Snap to objects"),
                         m_initial.snap.toObjects);
    m_snapPage = flag(QStringLiteral("Snap to page"), tr("Snap to page edges and margins"),
                      m_initial.snap.toPage);

    m_snapRadius = named(QStringLiteral("Snap distance"), new QDoubleSpinBox(page));
    m_snapRadius->setRange(1, 64);
    m_snapRadius->setDecimals(0);
    m_snapRadius->setSuffix(tr(" px"));
    m_snapRadius->setValue(m_initial.snap.radius);
    form->addRow(tr("Snap distance"), m_snapRadius);

    m_gridSpacing = named(QStringLiteral("Grid spacing"), new QDoubleSpinBox(page));
    m_gridSpacing->setRange(1, 10000);
    // Three, not two: the default grid is 5mm, which is 18.898 document
    // pixels, and a control that cannot show a value cannot leave it alone.
    m_gridSpacing->setDecimals(3);
    m_gridSpacing->setSuffix(tr(" px"));
    m_gridSpacing->setValue(m_initial.grid.spacing);
    form->addRow(tr("Grid spacing"), m_gridSpacing);

    m_gridDivisions = named(QStringLiteral("Grid divisions"), new QSpinBox(page));
    m_gridDivisions->setRange(1, 100);
    m_gridDivisions->setValue(m_initial.grid.divisions);
    form->addRow(tr("Subdivisions"), m_gridDivisions);

    m_gridVisible = named(QStringLiteral("Show grid"), new QCheckBox(page));
    m_gridVisible->setChecked(m_initial.grid.visible);
    form->addRow(tr("Show the grid"), m_gridVisible);

    connect(m_snapEnabled, &QCheckBox::toggled, this, [this] { syncEnabled(); });
    v->addWidget(note(tr("Also saved with each drawing, and also only the starting point for "
                         "a new one. The View menu changes the drawing you have open."),
                      page));
    v->addStretch(1);
    return page;
}

QWidget *PrefsDialog::buildAutosave()
{
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    v->addLayout(form);

    m_autosave = named(QStringLiteral("Autosave on"), new QCheckBox(page));
    m_autosave->setChecked(m_initial.autosave);
    form->addRow(tr("Autosave"), m_autosave);
    connect(m_autosave, &QCheckBox::toggled, this, [this] { syncEnabled(); });

    m_autosaveMinutes = named(QStringLiteral("Autosave every"), new QSpinBox(page));
    m_autosaveMinutes->setRange(1, 120);
    m_autosaveMinutes->setSuffix(tr(" min"));
    m_autosaveMinutes->setValue(m_initial.autosaveMinutes);
    form->addRow(tr("Every"), m_autosaveMinutes);

    m_keepDeclined = named(QStringLiteral("Keep declined recoveries"), new QCheckBox(page));
    m_keepDeclined->setChecked(m_initial.keepDeclinedRecovery);
    form->addRow(tr("Offer a declined recovery again"), m_keepDeclined);

    v->addWidget(note(tr("An autosave is written to its own folder and never to the file you "
                         "opened, so a crash during one cannot damage your drawing. Whatever "
                         "is left there after a crash is offered back the next time the "
                         "application starts."),
                      page));
    v->addStretch(1);
    return page;
}

QWidget *PrefsDialog::buildTablet()
{
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    v->addLayout(form);

    m_tabletPressure = named(QStringLiteral("Pressure"), new QCheckBox(page));
    m_tabletPressure->setChecked(m_initial.tabletPressure);
    form->addRow(tr("Use pen pressure"), m_tabletPressure);
    connect(m_tabletPressure, &QCheckBox::toggled, this, [this] { syncEnabled(); });

    m_tabletTilt = named(QStringLiteral("Tilt"), new QCheckBox(page));
    m_tabletTilt->setChecked(m_initial.tabletTilt);
    form->addRow(tr("Use pen tilt"), m_tabletTilt);

    m_tabletMinWidth = named(QStringLiteral("Minimum width"), new QSpinBox(page));
    m_tabletMinWidth->setRange(0, 100);
    m_tabletMinWidth->setSuffix(tr(" %"));
    m_tabletMinWidth->setValue(m_initial.tabletMinWidth);
    form->addRow(tr("Width at the lightest touch"), m_tabletMinWidth);

    v->addWidget(note(tr("These are stored and nothing reads them yet. No drawing tool has a "
                         "variable-width stroke for pressure to vary until the brush engine "
                         "lands (FEATURE-PARITY §D), so setting them changes nothing you can "
                         "see. Said here rather than left to be discovered."),
                      page));
    v->addStretch(1);
    return page;
}

QWidget *PrefsDialog::buildPerformance()
{
    auto *page = new QWidget(this);
    auto *v = new QVBoxLayout(page);
    auto *form = new QFormLayout;
    v->addLayout(form);

    m_undoLimit = named(QStringLiteral("Undo history"), new QSpinBox(page));
    m_undoLimit->setRange(1, 10000);
    m_undoLimit->setSuffix(tr(" edits"));
    m_undoLimit->setValue(m_initial.undoLimit);
    form->addRow(tr("Undo history"), m_undoLimit);

    m_antialias = named(QStringLiteral("Antialias"), new QCheckBox(page));
    m_antialias->setChecked(m_initial.antialias);
    form->addRow(tr("Smooth edges on screen"), m_antialias);

    m_cull = named(QStringLiteral("Cull offscreen"), new QCheckBox(page));
    m_cull->setChecked(m_initial.cullOffscreen);
    form->addRow(tr("Skip objects that are off screen"), m_cull);

    m_imageCache = named(QStringLiteral("Picture cache"), new QSpinBox(page));
    m_imageCache->setRange(8, 8192);
    m_imageCache->setSuffix(tr(" MB"));
    m_imageCache->setSingleStep(16);
    m_imageCache->setValue(m_initial.imageCacheMb);
    form->addRow(tr("Picture cache"), m_imageCache);

    v->addWidget(note(tr("Undo keeps a whole copy of the drawing per edit, so a longer history "
                         "costs memory in proportion to how big the drawing is. Skipping "
                         "off-screen objects is what keeps a large drawing smooth; turn it off "
                         "if something that should be visible is not."),
                      page));
    v->addStretch(1);
    return page;
}

void PrefsDialog::syncEnabled()
{
    // A disabled control is the honest way to show that another setting has
    // taken it out of play, rather than leaving it live and ignored.
    for (QCheckBox *c : {m_snapGrid, m_snapGuides, m_snapObjects, m_snapPage})
        c->setEnabled(m_snapEnabled->isChecked());
    m_snapRadius->setEnabled(m_snapEnabled->isChecked());
    m_gridSpacing->setEnabled(m_gridVisible->isChecked() || m_snapGrid->isChecked());
    m_autosaveMinutes->setEnabled(m_autosave->isChecked());
    m_keepDeclined->setEnabled(m_autosave->isChecked());
    m_tabletTilt->setEnabled(m_tabletPressure->isChecked());
    m_tabletMinWidth->setEnabled(m_tabletPressure->isChecked());
}

Prefs::Settings PrefsDialog::settings() const
{
    Prefs::Settings s = m_initial;
    const int u = m_units->currentIndex();
    if (u >= 0 && u < int(std::size(kUnits)))
        s.units = kUnits[u];

    s.snap.enabled = m_snapEnabled->isChecked();
    s.snap.toGrid = m_snapGrid->isChecked();
    s.snap.toGuides = m_snapGuides->isChecked();
    s.snap.toObjects = m_snapObjects->isChecked();
    s.snap.toPage = m_snapPage->isChecked();
    // A spinbox shows a *rounded* value, so reading one back is not the same as
    // leaving it alone: pressing OK on a form nobody touched must not rewrite
    // 18.898 as 18.90. A control still showing what it was given answers with
    // the original.
    const auto untouched = [](QDoubleSpinBox *b, qreal initial) {
        const qreal shown = QString::number(initial, 'f', b->decimals()).toDouble();
        return qFuzzyCompare(1 + b->value(), 1 + shown) ? initial : b->value();
    };
    s.snap.radius = untouched(m_snapRadius, m_initial.snap.radius);
    s.grid.spacing = untouched(m_gridSpacing, m_initial.grid.spacing);
    s.grid.divisions = m_gridDivisions->value();
    s.grid.visible = m_gridVisible->isChecked();

    s.autosave = m_autosave->isChecked();
    s.autosaveMinutes = m_autosaveMinutes->value();
    s.keepDeclinedRecovery = m_keepDeclined->isChecked();

    s.tabletPressure = m_tabletPressure->isChecked();
    s.tabletTilt = m_tabletTilt->isChecked();
    s.tabletMinWidth = m_tabletMinWidth->value();

    s.undoLimit = m_undoLimit->value();
    s.antialias = m_antialias->isChecked();
    s.cullOffscreen = m_cull->isChecked();
    s.imageCacheMb = m_imageCache->value();
    return s;
}

QStringList PrefsDialog::pageNames() const
{
    QStringList out;
    for (int i = 0; i < m_tabs->count(); ++i)
        out << m_tabs->tabText(i);
    return out;
}

bool PrefsDialog::showPage(const QString &name)
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->tabText(i) != name)
            continue;
        m_tabs->setCurrentIndex(i);
        return true;
    }
    return false;
}

QString PrefsDialog::currentPage() const
{
    return m_tabs->tabText(m_tabs->currentIndex());
}

QWidget *PrefsDialog::control(const QString &name) const
{
    return m_controls.value(name);
}

QStringList PrefsDialog::controlNames() const
{
    QStringList out = m_controls.keys();
    out.sort();
    return out;
}
