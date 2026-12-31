#include "PrefsDialog.h"

#include "Tokens.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QPainter>
#include <QStackedWidget>
#include <QTabletEvent>
#include <QVBoxLayout>

#include <cmath>

namespace {

/** The unit drop-down's order, and the mapping both ways. Not Geom's own
 *  enum order: a list that starts at Pixels when the application's own default
 *  is millimetres reads as though px were the normal case. */
constexpr Geom::Unit kUnits[] = {Geom::Unit::Mm, Geom::Unit::Cm, Geom::Unit::In,
                                 Geom::Unit::Pt, Geom::Unit::Pc, Geom::Unit::Px};

int unitIndex(Geom::Unit u)
{
    for (int i = 0; i < int(std::size(kUnits)); ++i) {
        if (kUnits[i] == u)
            return i;
    }
    return 0;
}

/** A numeric field, sized from the tokens rather than left to stretch. A
 *  spin box across the full width of a dialog reads as a text field and gives
 *  no clue that it has a value range. */
void sizeField(QWidget *w, const char *token)
{
    w->setFixedWidth(Tokens::px(QLatin1String(token)));
}

QLabel *note(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setWordWrap(true);
    l->setEnabled(false);
    return l;
}

} // namespace

// --------------------------------------- §K.4's pressure calibration pad ---

PressurePad::PressurePad(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("pressurePad"));
    // The pad is a target for a pen and nothing else, so it takes no keyboard
    // focus: the two spin boxes beside it are the keyboard route to the same
    // setting, and a Tab stop that cannot be operated by the keyboard once it
    // has focus is worse than no Tab stop (§K's accessibility case).
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_TabletTracking, false);
}

QSize PressurePad::sizeHint() const
{
    return QSize(Tokens::px(QStringLiteral("field-pct")) * 2, Tokens::px(QStringLiteral("btn")));
}

void PressurePad::sample(qreal raw)
{
    const qreal v = qBound(qreal(0), raw, qreal(1));
    m_latest = v;
    if (m_count == 0) {
        m_lowest = m_highest = v;
    } else {
        m_lowest = qMin(m_lowest, v);
        m_highest = qMax(m_highest, v);
    }
    ++m_count;
    update();
}

void PressurePad::forget()
{
    m_count = 0;
    m_lowest = 1.0;
    m_highest = 0.0;
    m_latest = -1.0;
    update();
}

void PressurePad::tabletEvent(QTabletEvent *e)
{
    if (e->type() == QEvent::TabletPress || e->type() == QEvent::TabletMove)
        sample(e->pressure());
    // Not accepted: a pad is a measuring instrument, and swallowing the event
    // would stop the synthesised mouse events that make it look pressed.
    e->ignore();
}

void PressurePad::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.fillRect(box, Tokens::colour(QStringLiteral("surface-sunken")));
    p.setPen(QPen(Tokens::colour(QStringLiteral("border-subtle")), 1));
    p.drawRect(box);

    if (m_count == 0) {
        p.setPen(Tokens::colour(QStringLiteral("text-muted")));
        p.drawText(box, Qt::AlignCenter, tr("press here with the pen"));
        return;
    }

    // The band between the lowest and the highest reading, with the latest
    // drawn as a line inside it — the range is what the buttons will take and
    // the line is the feedback that says the pen is being heard at all.
    const auto at = [&box](qreal t) { return box.left() + box.width() * t; };
    const QRectF band(at(m_lowest), box.top() + 2, qMax(qreal(1), box.width() * (m_highest - m_lowest)),
                      box.height() - 4);
    p.fillRect(band, Tokens::colour(QStringLiteral("accent-wash")));
    p.setPen(QPen(Tokens::colour(QStringLiteral("accent")), 2));
    p.drawLine(QPointF(at(m_latest), box.top() + 2), QPointF(at(m_latest), box.bottom() - 2));
    p.setPen(Tokens::colour(QStringLiteral("text-muted")));
    p.drawText(box, Qt::AlignCenter,
               tr("%1–%2%").arg(qRound(m_lowest * 100)).arg(qRound(m_highest * 100)));
}

PrefsDialog::PrefsDialog(const Prefs::Settings &initial, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Options"));

    auto *outer = new QVBoxLayout(this);
    auto *body = new QHBoxLayout;
    outer->addLayout(body, 1);

    m_pages = new QListWidget(this);
    m_pages->setFixedWidth(136);
    body->addWidget(m_pages);

    m_stack = new QStackedWidget(this);
    body->addWidget(m_stack, 1);
    connect(m_pages, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);

    // ----------------------------------------------- units and documents ---
    {
        auto *form = new QFormLayout(addPage(tr("Units")));

        auto *units = new QComboBox;
        for (Geom::Unit u : kUnits)
            units->addItem(Geom::unitName(u));
        units->setFixedWidth(Tokens::px(QLatin1String("field-len")));
        keep(QStringLiteral("units"), units);
        form->addRow(tr("New documents use"), units);
        form->addRow(QString(),
                     note(tr("A document that is already open keeps the units it was drawn "
                             "in. They travel in the file, so a drawing you send someone "
                             "arrives measured the way you measured it."),
                          this));

        auto *recent = new QSpinBox;
        recent->setRange(0, 50);
        keep(QStringLiteral("recent-limit"), recent);
        sizeField(recent, "field-count");
        form->addRow(tr("Recent files kept"), recent);

        auto *startScreen = new QCheckBox(tr("Show the Startup Assistant at startup"));
        keep(QStringLiteral("show-start-screen"), startScreen);
        form->addRow(QString(), startScreen);
        form->addRow(QString(),
                     note(tr("The Assistant's own \"Don't show this at startup\" box sets the "
                             "same preference. File ▸ Start Screen… opens it either "
                             "way."),
                          this));

        auto *restore = new QCheckBox(tr("Restore the last session at startup"));
        keep(QStringLiteral("restore-last-session"), restore);
        form->addRow(QString(), restore);
        form->addRow(QString(),
                     note(tr("Reopens the drawing you were last working on, instead of the "
                             "Assistant. File ▸ Restore Last Session does it once without "
                             "changing this. Closing a drawing takes it out of the session; "
                             "leaving the application does not."),
                          this));
    }

    // ---------------------------------------------------------- appearance ---
    // Its own page, and the reason is JAN-253: the colour scheme used to be on
    // the Units page, between "New documents use" and "Recent files kept", so
    // the only way to a light or dark window was Tools ▸ Options… ▸ **Units** ▸
    // Theme. Jan opened the application and asked where the toggle was; a
    // theme filed under Units is not a thing anyone finds. The menu item it
    // should have been all along is View ▸ Appearance ▸ (UI-SPEC §3), and this
    // page points at it rather than competing with it.
    {
        auto *form = new QFormLayout(addPage(tr("Appearance")));

        auto *theme = new QComboBox;
        // The Python collection's own three labels, letter for letter — one
        // setting with two names across a suite is the other half of JAN-253.
        theme->addItem(tr("Follow desktop"), QString());
        theme->addItem(tr("Light"), QStringLiteral("light"));
        theme->addItem(tr("Dark"), QStringLiteral("dark"));
        keep(QStringLiteral("theme"), theme);
        form->addRow(tr("Colour scheme"), theme);
        form->addRow(QString(),
                     note(tr("View ▸ Appearance ▸ is the same three modes without the "
                             "dialog, and it is where the rest of the \"just a…\" "
                             "applications keep them. Following the desktop is the default: "
                             "the chrome takes its colours from your desktop's own scheme "
                             "and follows it when the wallpaper changes it. Light and Dark "
                             "are fixed, whatever the desktop does."),
                          this));

        // Glass (JAN-1137, PAGEdesigner's JAN-1132): beside the colour scheme,
        // not one of its choices — light and dark glass follow whichever
        // scheme is in force. Greyed out and not ticked where glass cannot
        // work, with the one line that says why (setGlassSwitch).
        auto *glass = new QCheckBox(tr("Glass"));
        glass->setToolTip(tr("A see-through window the desktop frosts, in the light or dark "
                             "theme. The drawing page stays solid paper"));
        glass->setEnabled(false);
        keep(QStringLiteral("glass"), glass);
        form->addRow(QString(), glass);
        m_glassNote = note(QString(), this);
        m_glassNote->setObjectName(QStringLiteral("glassNote"));
        m_glassNote->hide();
        form->addRow(QString(), m_glassNote);
    }

    // ------------------------------------------------------------ snapping ---
    {
        auto *form = new QFormLayout(addPage(tr("Snapping")));
        form->addRow(QString(),
                     note(tr("Defaults for a new document. The View menu changes the "
                             "document you are in."),
                          this));

        const auto flag = [&](const QString &key, const QString &label) {
            auto *c = new QCheckBox(label);
            keep(key, c);
            form->addRow(QString(), c);
            return c;
        };
        flag(QStringLiteral("snap-enabled"), tr("Snapping on"));
        flag(QStringLiteral("snap-grid"), tr("Snap to grid"));
        flag(QStringLiteral("snap-guides"), tr("Snap to guides"));
        flag(QStringLiteral("snap-objects"), tr("Snap to objects"));
        flag(QStringLiteral("snap-page"), tr("Snap to page edges and centre"));

        auto *radius = new QDoubleSpinBox;
        radius->setRange(1, 64);
        radius->setDecimals(0);
        radius->setSuffix(tr(" px"));
        keep(QStringLiteral("snap-radius"), radius);
        sizeField(radius, "field-count");
        form->addRow(tr("Snap distance"), radius);
        form->addRow(QString(),
                     note(tr("Screen pixels, not document pixels: how close the pointer has "
                             "to come is a property of your hand, not of the zoom."),
                          this));
    }

    // ------------------------------------------------------------ autosave ---
    {
        auto *form = new QFormLayout(addPage(tr("Autosave")));

        auto *on = new QCheckBox(tr("Autosave while I work"));
        keep(QStringLiteral("autosave"), on);
        form->addRow(QString(), on);

        auto *minutes = new QSpinBox;
        minutes->setRange(1, 60);
        minutes->setSuffix(tr(" min"));
        keep(QStringLiteral("autosave-minutes"), minutes);
        sizeField(minutes, "field-count");
        form->addRow(tr("Every"), minutes);

        form->addRow(QString(),
                     note(tr("An autosave is never written over your document. It goes to a "
                             "recovery file of its own, and if the application stops without "
                             "closing, the next start offers it back. Saving your document "
                             "throws its recovery file away, because there is then nothing "
                             "to recover."),
                          this));
    }

    // -------------------------------------------------------------- tablet ---
    {
        auto *form = new QFormLayout(addPage(tr("Tablet")));

        auto *mode = new QComboBox;
        mode->addItem(tr("Ignore pen pressure"), int(Prefs::Pressure::Ignore));
        mode->addItem(tr("Pressure sets the width of each stroke"),
                      int(Prefs::Pressure::PerStroke));
        keep(QStringLiteral("pressure"), mode);
        form->addRow(tr("Pen pressure"), mode);

        auto *range = new QDoubleSpinBox;
        range->setRange(1, 8);
        range->setSingleStep(0.5);
        range->setPrefix(tr("× "));
        keep(QStringLiteral("pressure-range"), range);
        sizeField(range, "field-pct");
        form->addRow(tr("Heaviest against lightest"), range);

        auto *gamma = new QDoubleSpinBox;
        gamma->setRange(0.2, 5);
        gamma->setSingleStep(0.1);
        keep(QStringLiteral("pressure-gamma"), gamma);
        sizeField(gamma, "field-pct");
        form->addRow(tr("Response curve"), gamma);
        form->addRow(QString(),
                     note(tr("Below 1 a light touch counts for more; above 1 it counts for "
                             "less."),
                          this));

        // --- the calibration (JAN-802) ---
        //
        // Two numbers and a pad, and the two numbers are the feature: the pad
        // is only a way of filling them in without doing arithmetic on a
        // reading nothing shows you. So the spin boxes come first, they are
        // what settings() reads, and the page is fully operable with no stylus
        // attached at all — which matters here more than on most pages,
        // because the machine a drawing is calibrated on is not always the
        // machine it is set up on.
        auto *floorPct = new QSpinBox;
        floorPct->setRange(0, 95);
        floorPct->setSuffix(tr(" %"));
        keep(QStringLiteral("pressure-floor"), floorPct);
        sizeField(floorPct, "field-pct");
        form->addRow(tr("Lightest the pen reports"), floorPct);

        auto *ceilingPct = new QSpinBox;
        ceilingPct->setRange(5, 100);
        ceilingPct->setSuffix(tr(" %"));
        keep(QStringLiteral("pressure-ceiling"), ceilingPct);
        sizeField(ceilingPct, "field-pct");
        form->addRow(tr("Heaviest the pen reports"), ceilingPct);

        auto *pad = new PressurePad;
        keep(QStringLiteral("pressure-pad"), pad);
        form->addRow(tr("Test"), pad);

        auto *padRow = new QWidget;
        auto *padButtons = new QHBoxLayout(padRow);
        padButtons->setContentsMargins(0, 0, 0, 0);
        auto *use = new QPushButton(tr("Use this range"));
        auto *clear = new QPushButton(tr("Start again"));
        keep(QStringLiteral("pressure-use-range"), use);
        keep(QStringLiteral("pressure-clear-range"), clear);
        padButtons->addWidget(use);
        padButtons->addWidget(clear);
        padButtons->addStretch();
        form->addRow(QString(), padRow);

        connect(use, &QPushButton::clicked, this, [pad, floorPct, ceilingPct] {
            if (!pad->sawAnything())
                return;
            // Rounded *outwards*, so the calibration never excludes a reading
            // the pen has actually produced: rounding 0.153 to 16% would make
            // the lightest touch the device can report map to below zero.
            floorPct->setValue(int(std::floor(pad->lowest() * 100)));
            ceilingPct->setValue(int(std::ceil(pad->highest() * 100)));
        });
        connect(clear, &QPushButton::clicked, pad, &PressurePad::forget);
        // The two ends cannot cross. Clamping the *other* box rather than
        // refusing the edit is what keeps a drag through the range usable.
        connect(floorPct, &QSpinBox::valueChanged, this, [ceilingPct](int v) {
            if (ceilingPct->value() < v + 5)
                ceilingPct->setValue(v + 5);
        });
        connect(ceilingPct, &QSpinBox::valueChanged, this, [floorPct](int v) {
            if (floorPct->value() > v - 5)
                floorPct->setValue(v - 5);
        });

        form->addRow(QString(),
                     note(tr("Press on the pad above with the pen, as lightly and then as "
                             "hard as you ever draw, and take the range from what it saw. "
                             "A stylus that never reports more than 70% is a stylus whose "
                             "hardest press should still be the heaviest line — that is "
                             "what this corrects, and it is not what the response curve is "
                             "for."),
                          this));

        form->addRow(QString(),
                     note(tr("The width varies between strokes, not along one. A path in "
                             "this document carries a single line width, so a tapering "
                             "stroke would have to be a filled outline instead — which is "
                             "not in this build."),
                          this));
    }

    // --------------------------------------------------------- performance ---
    {
        auto *form = new QFormLayout(addPage(tr("Performance")));

        auto *undo = new QSpinBox;
        undo->setRange(10, 1000);
        keep(QStringLiteral("undo-limit"), undo);
        sizeField(undo, "field-count");
        form->addRow(tr("Undo steps kept"), undo);
        form->addRow(QString(),
                     note(tr("Each step is a copy of the whole document, so this is a "
                             "memory budget as much as a preference about history. A new "
                             "number applies once the history is empty — the next drawing "
                             "you start or open — because the history you already have "
                             "cannot be re-measured without being thrown away."),
                          this));

        auto *cull = new QCheckBox(tr("Skip objects that are off screen"));
        keep(QStringLiteral("cull-offscreen"), cull);
        form->addRow(QString(), cull);
        form->addRow(QString(),
                     note(tr("On is the only sensible setting. It is here so that a drawing "
                             "bug can be told apart from a culling bug without a rebuild."),
                          this));
    }

    // ------------------------------------------------------- accessibility ---
    {
        auto *form = new QFormLayout(addPage(tr("Accessibility")));

        auto *scale = new QDoubleSpinBox;
        scale->setRange(0.75, 2.0);
        scale->setSingleStep(0.25);
        scale->setPrefix(tr("× "));
        keep(QStringLiteral("ui-scale"), scale);
        sizeField(scale, "field-pct");
        form->addRow(tr("Interface size"), scale);
        form->addRow(QString(),
                     note(tr("Scales every metric in the window, not just the type, so the "
                             "controls grow with their labels rather than the labels "
                             "outgrowing their boxes. Takes effect on the next start."),
                          this));

        auto *contrast = new QCheckBox(tr("High contrast icons"));
        keep(QStringLiteral("high-contrast"), contrast);
        form->addRow(QString(), contrast);
        form->addRow(QString(),
                     note(tr("Draws every icon in one tone instead of two. The icon set is "
                             "designed so that the shape, not the second colour, is what "
                             "tells one icon from another — this is what takes that at its "
                             "word."),
                          this));
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                                 | QDialogButtonBox::RestoreDefaults,
                                         this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QAbstractButton::clicked, this,
            &PrefsDialog::restoreDefaults);
    outer->addWidget(buttons);

    if (auto *autosave = qobject_cast<QCheckBox *>(control(QStringLiteral("autosave"))))
        connect(autosave, &QCheckBox::toggled, this, &PrefsDialog::syncEnabled);
    if (auto *mode = qobject_cast<QComboBox *>(control(QStringLiteral("pressure"))))
        connect(mode, &QComboBox::currentIndexChanged, this, &PrefsDialog::syncEnabled);
    if (auto *on = qobject_cast<QCheckBox *>(control(QStringLiteral("snap-enabled"))))
        connect(on, &QCheckBox::toggled, this, &PrefsDialog::syncEnabled);

    setSettings(initial);
    m_pages->setCurrentRow(0);

    // Its own size, but never more than 0.8 of the screen it opens on
    // (JAN-981, the Python app's JAN-758): the tallest page sets the height,
    // and on a short or scaled screen that put OK and Cancel under the panel.
    if (QScreen *screen = parent ? parent->screen() : QGuiApplication::primaryScreen())
        resize(sizeHint().boundedTo(screen->availableGeometry().size() * 0.8));
}

QWidget *PrefsDialog::addPage(const QString &name)
{
    auto *page = new QWidget(m_stack);
    m_stack->addWidget(page);
    m_pages->addItem(name);
    return page;
}

void PrefsDialog::keep(const QString &name, QWidget *w)
{
    w->setObjectName(name);
    m_controls.insert(name, w);
}

QStringList PrefsDialog::pageNames() const
{
    QStringList out;
    for (int i = 0; i < m_pages->count(); ++i)
        out << m_pages->item(i)->text();
    return out;
}

void PrefsDialog::showPage(const QString &name)
{
    for (int i = 0; i < m_pages->count(); ++i) {
        if (m_pages->item(i)->text() == name) {
            m_pages->setCurrentRow(i);
            return;
        }
    }
}

QString PrefsDialog::currentPage() const
{
    const QListWidgetItem *item = m_pages->currentItem();
    return item ? item->text() : QString();
}

void PrefsDialog::restoreDefaults()
{
    setSettings(Prefs::Settings());
}

void PrefsDialog::syncEnabled()
{
    const bool autosave = qobject_cast<QCheckBox *>(control(QStringLiteral("autosave")))
            ->isChecked();
    control(QStringLiteral("autosave-minutes"))->setEnabled(autosave);

    const bool pressure =
            qobject_cast<QComboBox *>(control(QStringLiteral("pressure")))->currentData().toInt()
            != int(Prefs::Pressure::Ignore);
    control(QStringLiteral("pressure-range"))->setEnabled(pressure);
    control(QStringLiteral("pressure-gamma"))->setEnabled(pressure);

    const bool snapping = qobject_cast<QCheckBox *>(control(QStringLiteral("snap-enabled")))
            ->isChecked();
    for (const char *key : {"snap-grid", "snap-guides", "snap-objects", "snap-page",
                            "snap-radius"})
        control(QLatin1String(key))->setEnabled(snapping);
}

void PrefsDialog::setSettings(const Prefs::Settings &s)
{
    const auto combo = [&](const QString &key) {
        return qobject_cast<QComboBox *>(control(key));
    };
    const auto check = [&](const QString &key) {
        return qobject_cast<QCheckBox *>(control(key));
    };
    const auto spin = [&](const QString &key) { return qobject_cast<QSpinBox *>(control(key)); };
    const auto dspin = [&](const QString &key) {
        return qobject_cast<QDoubleSpinBox *>(control(key));
    };

    combo(QStringLiteral("units"))->setCurrentIndex(unitIndex(s.units));
    combo(QStringLiteral("theme"))->setCurrentIndex(qMax(0, combo(QStringLiteral("theme"))
                                                                    ->findData(s.theme)));
    spin(QStringLiteral("recent-limit"))->setValue(s.recentLimit);
    check(QStringLiteral("show-start-screen"))->setChecked(s.showStartScreen);
    check(QStringLiteral("restore-last-session"))->setChecked(s.restoreLastSession);

    check(QStringLiteral("autosave"))->setChecked(s.autosave);
    spin(QStringLiteral("autosave-minutes"))->setValue(s.autosaveMinutes);

    check(QStringLiteral("snap-enabled"))->setChecked(s.snap.enabled);
    check(QStringLiteral("snap-grid"))->setChecked(s.snap.toGrid);
    check(QStringLiteral("snap-guides"))->setChecked(s.snap.toGuides);
    check(QStringLiteral("snap-objects"))->setChecked(s.snap.toObjects);
    check(QStringLiteral("snap-page"))->setChecked(s.snap.toPage);
    dspin(QStringLiteral("snap-radius"))->setValue(s.snap.radius);

    combo(QStringLiteral("pressure"))
            ->setCurrentIndex(qMax(0, combo(QStringLiteral("pressure"))
                                              ->findData(int(s.pressure))));
    dspin(QStringLiteral("pressure-range"))->setValue(s.pressureRange);
    dspin(QStringLiteral("pressure-gamma"))->setValue(s.pressureGamma);
    // Whole percent on screen against a 0..1 setting: the ceiling is set
    // first, because the two boxes push each other apart and a floor written
    // against the old ceiling would be clamped on its way in.
    spin(QStringLiteral("pressure-ceiling"))->setValue(qRound(s.pressureCeiling * 100));
    spin(QStringLiteral("pressure-floor"))->setValue(qRound(s.pressureFloor * 100));

    spin(QStringLiteral("undo-limit"))->setValue(s.undoLimit);
    check(QStringLiteral("cull-offscreen"))->setChecked(s.cullOffscreen);

    dspin(QStringLiteral("ui-scale"))->setValue(s.uiScale);
    check(QStringLiteral("high-contrast"))->setChecked(s.highContrast);

    // The stored setting; what the box shows is setGlassSwitch's.
    m_glassStored = s.glass;
    if (!m_glassSwitch.available)
        check(QStringLiteral("glass"))->setChecked(false);
    else
        check(QStringLiteral("glass"))->setChecked(s.glass);
    m_glassShown = check(QStringLiteral("glass"))->isChecked();

    syncEnabled();
}

void PrefsDialog::setGlassSwitch(const Glass::Switch &glass)
{
    m_glassSwitch = glass;
    auto *box = qobject_cast<QCheckBox *>(control(QStringLiteral("glass")));
    box->setEnabled(glass.available);
    box->setChecked(glass.on);
    m_glassShown = glass.on;
    m_glassNote->setText(glass.note);
    m_glassNote->setVisible(!glass.note.isEmpty());
}

Prefs::Settings PrefsDialog::settings() const
{
    const auto combo = [&](const QString &key) {
        return qobject_cast<QComboBox *>(control(key));
    };
    const auto check = [&](const QString &key) {
        return qobject_cast<QCheckBox *>(control(key));
    };
    const auto spin = [&](const QString &key) { return qobject_cast<QSpinBox *>(control(key)); };
    const auto dspin = [&](const QString &key) {
        return qobject_cast<QDoubleSpinBox *>(control(key));
    };

    Prefs::Settings s;
    s.units = kUnits[qBound(0, combo(QStringLiteral("units"))->currentIndex(),
                            int(std::size(kUnits)) - 1)];
    s.theme = combo(QStringLiteral("theme"))->currentData().toString();
    s.recentLimit = spin(QStringLiteral("recent-limit"))->value();
    s.showStartScreen = check(QStringLiteral("show-start-screen"))->isChecked();
    s.restoreLastSession = check(QStringLiteral("restore-last-session"))->isChecked();

    s.autosave = check(QStringLiteral("autosave"))->isChecked();
    s.autosaveMinutes = spin(QStringLiteral("autosave-minutes"))->value();

    s.snap.enabled = check(QStringLiteral("snap-enabled"))->isChecked();
    s.snap.toGrid = check(QStringLiteral("snap-grid"))->isChecked();
    s.snap.toGuides = check(QStringLiteral("snap-guides"))->isChecked();
    s.snap.toObjects = check(QStringLiteral("snap-objects"))->isChecked();
    s.snap.toPage = check(QStringLiteral("snap-page"))->isChecked();
    s.snap.radius = dspin(QStringLiteral("snap-radius"))->value();

    s.pressure = Prefs::Pressure(combo(QStringLiteral("pressure"))->currentData().toInt());
    s.pressureRange = dspin(QStringLiteral("pressure-range"))->value();
    s.pressureGamma = dspin(QStringLiteral("pressure-gamma"))->value();
    s.pressureFloor = spin(QStringLiteral("pressure-floor"))->value() / 100.0;
    s.pressureCeiling = spin(QStringLiteral("pressure-ceiling"))->value() / 100.0;

    s.undoLimit = spin(QStringLiteral("undo-limit"))->value();
    s.cullOffscreen = check(QStringLiteral("cull-offscreen"))->isChecked();

    s.uiScale = dspin(QStringLiteral("ui-scale"))->value();
    s.highContrast = check(QStringLiteral("high-contrast"))->isChecked();
    // Only when it was changed: a box greyed out where glass cannot work, or
    // shown on because GRAPHICARTIST_GLASS forces glass for this run, must not
    // store anything when OK is pressed.
    const QCheckBox *glass = check(QStringLiteral("glass"));
    s.glass = glass->isEnabled() && glass->isChecked() != m_glassShown ? glass->isChecked()
                                                                        : m_glassStored;
    return s;
}
