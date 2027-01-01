#include "MainWindow.h"

#include "AnimWidgets.h"
#include "BottomDock.h"
#include "BrushDialog.h"
#include "CanvasView.h"
#include "ColourWidgets.h"
#include "ContextBar.h"
#include "Controls.h"
#include "ContourDialog.h"
#include "DrawingScaleDialog.h"
#include "Fonts.h"
#include "FxDialog.h"
#include "GridSpacingDialog.h"
#include "PageManagerDialog.h"
#include "Help.h"
#include "IconLoader.h"
#include "ModernStyle.h"
#include "PaintCanvas.h"
#include "Panels.h"
#include "Prefs.h"
#include "PrefsDialog.h"
#include "Recent.h"
#include "Session.h"
#include "ShortcutsDialog.h"
#include "RoughenDialog.h"
#include "StartScreen.h"
#include "StudioDock.h"
#include "Studios.h"
#include "SuiteTheme.h"
#include "Templates.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "ToolFlyout.h"
#include "Version.h"
#include "HowTo.h"
#include "DocWidgets.h"
#include "doc/Anim.h"
#include "doc/Brushes.h"
#include "doc/Doubles.h"
#include "doc/Patterns.h"
#include "doc/Textures.h"
#include "doc/Pressure.h"
#include "doc/Editor.h"
#include "doc/OpenType.h"
#include "doc/Raster.h"
#include "doc/Shapes.h"
#include "doc/Styles.h"
#include "doc/TextLayout.h"
#include "doc/Trace.h"
#include "ExportUi.h"
#include "PrintUi.h"
#include "io/AnimExport.h"
#include "io/DrawPlus.h"
#include "io/Eps.h"
#include "io/Pdf.h"
#include "io/Picture.h"
#include "io/Print.h"
#include "io/Jai.h"
#include "io/Recovery.h"
#include "io/Svg.h"
#include "render/Scene.h"
#include "render/Viewport.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QListView>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QPointer>
#include <QActionGroup>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QInputDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QAbstractItemView>
#include <QHeaderView>
#include <QTableWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QIcon>
#include <QMenu>
#include <QMenuBar>
#include <QTabBar>
#include <QMessageBox>
#include <QPainter>
#include <QPrinter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPolygonF>
#include <QProcess>
#include <QSet>
#include <QSlider>
#include <QSplitter>
#include <QSplitterHandle>
#include <QSpinBox>
#include <QPushButton>
#include <QShortcut>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <cmath>
#include <cstdio>
#include <functional>
#include <iterator>

using namespace Doc;

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** The icon for a Drawing toolbar flyout member: `tool-<id>` or `shape-<id>`,
 *  except for the five docs/ICONS.md drew under a shorter name. Those five
 *  had no icon in the flyout menu and nobody saw it; with the flyout a row of
 *  icons (JAN-996) a member with no icon is two letters in a row of glyphs. */
QString memberIcon(const QString &id)
{
    static const QHash<QString, QString> drawnAs{
        {QStringLiteral("b-spline"), QStringLiteral("tool-bspline")},
        {QStringLiteral("rounded-square"), QStringLiteral("shape-rounded")},
        {QStringLiteral("speech-bubble"), QStringLiteral("shape-bubble")},
        {QStringLiteral("freeform-paint"), QStringLiteral("tool-paint")},
        {QStringLiteral("clone-selection"), QStringLiteral("tool-clone")},
    };
    QStringList candidates{QStringLiteral("tool-%1").arg(id), QStringLiteral("shape-%1").arg(id)};
    if (drawnAs.contains(id))
        candidates.prepend(drawnAs.value(id));
    return Icons::firstExisting(candidates);
}

/** View ▸ Appearance ▸ — §3's three colour schemes, in the order the spec
 *  lists them.
 *
 *  The labels are the Python collection's own, letter for letter
 *  (`THEME_LABELS` in `apps/draw/draw.py`): this used to say "Follow the
 *  desktop" here and "Follow desktop" in the other seven applications, which
 *  is two names for one setting in a suite someone moves between. `pref` is
 *  the spelling the `theme` preference and `--theme` already use — the empty
 *  string is "follow", because that is the preference's default. */
struct ThemeMode
{
    const char *label;
    const char *pref;
    Tokens::Theme theme;
};
constexpr ThemeMode kThemeModes[] = {
    {"Follow desktop", "", Tokens::Theme::Desktop},
    {"Light", "light", Tokens::Theme::Light},
    {"Dark", "dark", Tokens::Theme::Dark},
};

QString themePath(const ThemeMode &m)
{
    return QStringLiteral("View ▸ Appearance ▸ %1").arg(QLatin1String(m.label));
}

/** "Format" -> "F&ormat": the first letter not already taken. */
QString withAccelerator(const QString &label, QSet<QChar> &taken)
{
    for (int i = 0; i < label.size(); ++i) {
        const QChar c = label.at(i).toUpper();
        if (!c.isLetter() || taken.contains(c))
            continue;
        taken.insert(c);
        return label.left(i) + QLatin1Char('&') + label.mid(i);
    }
    return label;
}

QVector<UiSpec::MenuItem> items(const QStringList &labels)
{
    QVector<UiSpec::MenuItem> out;
    for (const QString &l : labels)
        out.push_back({QStringLiteral("item"), l, l, {}, {}});
    return out;
}

/** Put the hover hint on one menu action.
 *
 *  A generated item brings its own (UiSpec::MenuItem::hint) because its label
 *  is content and cannot be in a hand-written file. Everything read from the
 *  spec is a command, and takes the sentence authored for its label in
 *  data/control-hints.json — the same row the toolbar button of the same name
 *  reads, because *Group* the button and *Arrange ▸ Group* are one command.
 *
 *  When there is no hint nothing is set, rather than the label being used as
 *  its own hint. Two reasons, and they agree: a box that repeats the name of
 *  the item you are already pointing at is the JAN-723 defect, and QMenu only
 *  pops a tooltip for an *explicitly* set one — QAction::toolTip() falls back
 *  to text(), but QMenu reads the stored tooltip and hides on empty, so an
 *  unset hint renders as nothing rather than as a redundant box. */
void hintAction(QAction *a, const QString &path, const UiSpec::MenuItem &item)
{
    const QString tip = item.hint.isEmpty() ? Controls::menuHint(path, item.label) : item.hint;
    if (!tip.isEmpty())
        a->setToolTip(tip);
}

/** Edit ▸ Select by Type ▸ (§3) — one row per `Doc::NodeType`, under the names
 *  the rest of the window uses for them. UI-SPEC leaves the submenu's members
 *  open on purpose: a list there would be a second place to keep in step with
 *  the enum, and the day a type was added it would be the stale one.
 *
 *  Both the menu items and their handlers come off this table, so a row cannot
 *  exist without something behind it. */
const QVector<QPair<QString, Doc::NodeType>> &selectByTypeRows()
{
    static const QVector<QPair<QString, Doc::NodeType>> rows = {
        {QStringLiteral("Rectangles"), Doc::NodeType::Rect},
        {QStringLiteral("Ellipses"), Doc::NodeType::Ellipse},
        {QStringLiteral("Lines"), Doc::NodeType::Line},
        {QStringLiteral("Curves"), Doc::NodeType::Path},
        {QStringLiteral("Text"), Doc::NodeType::Text},
        {QStringLiteral("Pictures"), Doc::NodeType::Picture},
        {QStringLiteral("Groups"), Doc::NodeType::Group},
    };
    return rows;
}

/** Format ▸ Graphic Style ▸ — one submenu per category, then the two actions
 *  that are not a style: §10.3's Add Style from Selection and Detach Style. */
QVector<UiSpec::MenuItem> graphicStyleMenu()
{
    QVector<UiSpec::MenuItem> out;
    const QVector<Doc::Style> all = Styles::builtIn();
    for (const QString &category : Styles::categories(all)) {
        UiSpec::MenuItem sub{QStringLiteral("submenu"), category, category, {}, {}};
        // These two hints are composed rather than authored because the labels
        // are the style library, not commands: a row per style in
        // data/control-hints.json is the hand-kept second copy the comment at
        // the `graphic-style` entry below exists to avoid.
        sub.hint = QObject::tr("Ready-made %1 looks you can drop on the selection")
                           .arg(category.toLower());
        for (const Doc::Style &s : Styles::inCategory(all, category))
            sub.items.push_back({QStringLiteral("item"), s.name, s.name, {}, {},
                                 QObject::tr("Give the selection the %1 look — fill, line and "
                                             "effects in one go")
                                         .arg(s.name)});
        out.push_back(sub);
    }
    out.push_back({QStringLiteral("sep"), {}, {}, {}, {}});
    out += items({QStringLiteral("Add Style from Selection…"), QStringLiteral("Detach Style")});
    return out;
}

} // namespace

/** Turns How-To to the recipe about what was just clicked (JAN-1005). One per
 *  window, on the application because menus and flyouts are windows of their
 *  own. Watches and never eats: the click goes where it was going, and How-To
 *  turns after it has been handled. */
class HowToFollower : public QObject
{
public:
    explicit HowToFollower(MainWindow *window)
        : QObject(window)
        , m_window(window)
    {
        qApp->installEventFilter(this);
    }
    ~HowToFollower() override { qApp->removeEventFilter(this); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::MouseButtonRelease)
            return false;
        auto *me = static_cast<QMouseEvent *>(event);
        auto *widget = qobject_cast<QWidget *>(watched);
        if (me->button() != Qt::LeftButton || !widget || !widget->isWidgetType())
            return false;
        const HowTo::Place place = m_window->howToPlaceAt(widget, me->globalPosition().toPoint());
        if (place.isNull())
            return false;
        QPointer<MainWindow> window = m_window;
        QTimer::singleShot(0, this, [window, place] {
            if (window && window->panels())
                window->panels()->followHowTo(place);
        });
        return false;
    }

private:
    MainWindow *m_window;
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    // The name glass.qss anchors every selector on, so the glass layer reaches
    // this window's own chrome and nothing that floats over it (JAN-1137).
    setObjectName(QStringLiteral("MainWindow"));
    // Glass (JAN-1137, as PAGEdesigner's JAN-1129). A window can only be made
    // see-through before its native window exists, and everything below can
    // create it, so this is the first thing the window does. Only when glass
    // is wanted, on a Wayland or Windows desktop, and the run is not
    // photographing (Glass::whyNotSeeThrough); with glass off the window is
    // built exactly as it was. Being see-through is not wearing glass: until
    // the desktop says it is frosting this window every surface is painted
    // solid, so the window looks as it does with glass off.
    if (Glass::windowMaySeeThrough()) {
        setAttribute(Qt::WA_TranslucentBackground);
        // And its pop-ups, each before its own window exists (JAN-1156).
        Glass::installPopupGlass();
    }
    // Whether the desktop frosts this window is asked even when glass is off
    // and the window is solid: it is what the Glass switch needs to know to be
    // greyed out where glass cannot work, before anyone ticks it. Asking
    // changes nothing on the screen; a solid window stays solid.
    if (Glass::whyUnavailable().isEmpty()) {
        m_frost = new Glass::FrostWatch(this);
        connect(m_frost, &Glass::FrostWatch::frostedChanged, this, [this] { applyGlass(); });
        connect(m_frost, &Glass::FrostWatch::settled, this, [this] {
            refreshGlassSwitch();
            rememberFrost();
        });
        // The window wears last run's answer from its first frame, and the
        // desktop's answer, once the window is on the screen to be asked
        // about, puts it right (JAN-1156, PAGEdesigner's JAN-1152). So glass
        // is in the stylesheet, and on this window's `glass` property, before
        // any widget below exists, and nothing is restyled after the show.
        if (testAttribute(Qt::WA_TranslucentBackground)) {
            const Prefs::Settings &kept = Prefs::current();
            m_frost->presume(kept.glassDesktopFrosts, kept.glassDesktopFrostsPopups,
                             kept.glassPopupFloor);
            if (m_frost->frosted() && Glass::wanted()) {
                Tokens::setGlass(true);
                Tokens::setGlassPopups(m_frost->popups());
                setProperty("glass", true);
                qApp->setStyleSheet(Tokens::styleSheet());
            }
        }
    }
    if (testAttribute(Qt::WA_TranslucentBackground)) {
        // What the frost has behind it decides how solid the sheet is: the
        // wallpaper, as the desktop finishes its frost (§3.11).
        QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
        if (configHome.isEmpty() && !QDir::homePath().isEmpty())
            configHome = QDir::home().filePath(QStringLiteral(".config"));
        m_backdrop = new Glass::BackdropWatch(this, configHome);
        connect(m_frost, &Glass::FrostWatch::finishRead, this,
                [this] { m_backdrop->setFinish(m_frost->finish()); });
        connect(m_backdrop, &Glass::BackdropWatch::changed, this, [this] { repaintGlass(); });
    }

    m_editor = new Editor(this);

    // Before any of the chrome, because setTheme writes through it and the
    // menu is built below. The colour scheme is the one setting this
    // application shares with the other seven (JAN-256): Jan sets it once and
    // every "just a..." window follows, including the one he set it from.
    // main() has already read the shared file; this is the other direction —
    // a Light or Dark picked in DRAWmaster while this window is open, which
    // `ApplicationPaletteChange` cannot announce because the *desktop* has not
    // changed.
    //
    // applyTheme and not setTheme: the file is where this came from, so
    // writing it back would be an echo, and the hint says where it came from
    // rather than pretending Jan used this menu.
    m_suiteTheme = new SuiteTheme::Follower(this);
    connect(m_suiteTheme, &SuiteTheme::Follower::modeChanged, this, [this](const QString &pref) {
        applyTheme(pref);
        setHint(tr("Appearance — %1, set in another \"just a...\" window")
                        .arg(themeLabel(pref)));
    });

    // The mode's file watched above; the *desktop's* scheme file watched here
    // (JAN-311). Nothing is connected to it: it puts the new colours on the
    // application, and Qt's own ApplicationPaletteChange is what repaints the
    // chrome — the path a wallpaper change has always taken. No hint either,
    // for the same reason: Jan changing his wallpaper is not another window
    // changing this one's settings.
    m_suiteScheme = new SuiteTheme::SchemeFollower(this);

    setMinimumSize(tk("win-min-w"), tk("win-min-h"));

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("chrome"));
    auto *v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    QWidget *standard = buildStandardToolbar();
    m_toolbarRegions.insert(QStringLiteral("Standard"), standard);
    v->addWidget(standard);
    v->addWidget(Controls::separator(Qt::Horizontal, central));

    m_contextToolbar = new ContextBar(central);
    m_toolbarRegions.insert(QStringLiteral("Context"), m_contextToolbar);
    v->addWidget(m_contextToolbar);
    v->addWidget(Controls::separator(Qt::Horizontal, central));

    m_middle = new QWidget(central);
    m_middle->setObjectName(QStringLiteral("middleRow"));
    QWidget *middle = m_middle;
    m_middleRow = new QHBoxLayout(middle);
    QHBoxLayout *mh = m_middleRow;
    mh->setContentsMargins(0, 0, 0, 0);
    mh->setSpacing(0);
    m_toolColumn = buildToolColumn();
    m_toolbarRegions.insert(QStringLiteral("Drawing"), m_toolColumn);
    mh->addWidget(m_toolColumn);
    m_toolColumnEdge = Controls::separator(Qt::Vertical, middle);
    mh->addWidget(m_toolColumnEdge);
    // §11.4: the canvas and the dock share a 4px splitter, so the dock's 272px
    // is a default and not a fixed region. The dock clamps itself to 220–480.
    m_dockSplitter = new QSplitter(Qt::Horizontal, middle);
    m_dockSplitter->setObjectName(QStringLiteral("canvasDockSplitter"));
    m_dockSplitter->setChildrenCollapsible(false);
    m_dockSplitter->setHandleWidth(tk("hairline") + 3);
    m_canvasArea = buildCanvasArea();
    m_dockSplitter->addWidget(m_canvasArea);
    m_studio = new StudioDock(m_dockSplitter);
    // §11.1's floats are frameless children of the drawing area, not windows
    // of their own — see FloatingPanel, and JAN-269. The dock is the canvas
    // area's *sibling* in the splitter, so a float can never cover the tab
    // strip it is being dragged back onto.
    m_studio->setFloatHost(m_canvasArea);
    // The floating tool column is clamped to the same area, and re-clamped
    // when it changes size — dragging the splitter, or the first layout pass
    // after a workspace restored a float at launch.
    m_canvasArea->installEventFilter(this);
    m_dockSplitter->addWidget(m_studio);
    m_dockSplitter->setStretchFactor(0, 1);
    m_dockSplitter->setStretchFactor(1, 0);
    mh->addWidget(m_dockSplitter, 1);
    v->addWidget(middle, 1);

    // §11.3's chevron. It lives *on* the splitter handle, which is the one
    // place the spec puts it and the only place where a 4px target makes
    // sense — the handle's own hit area is wider than its paint.
    if (QSplitterHandle *handle = m_dockSplitter->handle(1)) {
        auto *hl = new QVBoxLayout(handle);
        hl->setContentsMargins(0, 0, 0, 0);
        auto *chevron = new QToolButton(handle);
        chevron->setObjectName(QStringLiteral("dockChevron"));
        chevron->setCursor(Qt::PointingHandCursor);
        chevron->setFixedSize(m_dockSplitter->handleWidth(), 20);
        chevron->setToolTip(tr("Collapse the Studio (F4)"));
        chevron->setIcon(Icons::icon(QStringLiteral("act-chev-right")));
        chevron->setIconSize(QSize(tk("icon-sm"), tk("icon-sm")));
        connect(chevron, &QToolButton::clicked, this,
                [this] { m_studio->setCollapsed(!m_studio->isCollapsed()); });
        hl->addStretch();
        hl->addWidget(chevron);
        hl->addStretch();
        m_dockChevron = chevron;
    }
    connect(m_studio, &StudioDock::collapsedChanged, this, [this](bool collapsed) {
        if (m_dockChevron) {
            m_dockChevron->setIcon(Icons::icon(collapsed ? QStringLiteral("act-chev-left")
                                                         : QStringLiteral("act-chev-right")));
            m_dockChevron->setToolTip(collapsed ? tr("Open the Studio (F4)")
                                                : tr("Collapse the Studio (F4)"));
        }
        // A QSplitter will not shrink a child below its minimum, so the dock's
        // own clamp does the work; this is what divides what is left.
        const int keep = collapsed ? tk("region-dock-collapsed") : m_studio->openWidth();
        const int canvas = qMax(0, m_dockSplitter->width() - keep
                                        - m_dockSplitter->handleWidth());
        m_dockSplitter->setSizes({canvas, keep});
    });

    // §2.2's bottom dock: full width under everything, collapsing to its 12px
    // grip. Which panels it carries is the document's mode (§10.1).
    v->addWidget(Controls::separator(Qt::Horizontal, central));
    m_bottom = new BottomDock(central);
    v->addWidget(m_bottom);

    v->addWidget(Controls::separator(Qt::Horizontal, central));
    v->addWidget(buildStatusBar());
    v->addWidget(buildHintBar());

    setCentralWidget(central);

    // The Studio panels get their behaviour as they are built, because they are
    // built lazily — there is no one moment at startup to do it in.
    m_panels = new Panels(m_editor, m_canvas, m_studio, this);
    m_panels->onHint = [this](const QString &text) { setHint(text); };
    m_panels->onSelectTool = [this](const QString &id) { selectTool(id); };
    m_panels->onMenuCommand = [this](const QString &path) {
        if (QAction *a = menuAction(path))
            a->trigger();
    };
    m_panels->onPreviewAnimation = [this] { openPreview(); };
    m_panels->onFrameProperties = [this] { openFrameProperties(); };
    m_panels->onSlideProperties = [this] { openSlideProperties(); };
    m_panels->onStyleManager = [this] { openStyleManager(); };
    m_panels->onPaletteManager = [this] { openPaletteManager(); };
    m_panels->onImportPalettes = [this] { importPalettes(); };
    m_panels->onExportPalette = [this](const Doc::Palette &p) { exportPalette(p); };
    m_panels->onPageManager = [this] { openPageManager(); };
    m_panels->onEditBrush = [this](const Doc::BrushDef &start, bool spray) {
        openBrushEditor(start, spray);
    };
    m_panels->onApplyPreferences = [this](const Prefs::Settings &s) { applyPreferences(s); };
    // Each panel's host says which panel it is, so a click anywhere inside
    // one can be told to How-To (JAN-1005).
    m_studio->onPanelBuilt = [this](const QString &name, QWidget *body) {
        body->setProperty("howToPanel", name);
        m_panels->wire(name, body);
    };
    m_panels->setBottomDock(m_bottom);
    m_bottom->onPanelBuilt = [this](const QString &name, QWidget *body) {
        body->setProperty("howToPanel", name);
        m_panels->wire(name, body);
    };
    m_bottom->announceBuiltPanels();
    // Each group's default tab was built inside the dock's own constructor,
    // before the callback above existed, so those have to be caught up.
    m_studio->announceBuiltPanels();

    // The two replaceable hooks, with their real behaviour as the default. A
    // test swaps them out; nothing else does.
    pictureChooser = [this] {
        return QFileDialog::getOpenFileNames(
                this, tr("Insert Picture"), QString(),
                tr("Pictures (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff *.webp);;"
                   "All files (*)"));
    };
    studioRunner = [](QDialog *dlg) { return dlg->exec() == QDialog::Accepted; };
    saveChooser = [this](const QString &title, const QString &suggested, const QString &filter) {
        return QFileDialog::getSaveFileName(this, title, suggested, filter);
    };
    openChooser = [this](const QString &title, const QString &filter) {
        return QFileDialog::getOpenFileName(this, title, QString(), filter);
    };
    textChooser = [this](const QString &title, const QString &label, const QString &initial) {
        bool ok = false;
        const QString text =
                QInputDialog::getText(this, title, label, QLineEdit::Normal, initial, &ok);
        return ok ? text.trimmed() : QString();
    };
    urlOpener = [](const QString &url) { return Help::openExternal(url); };
    // Detached, and with no handle kept, for Help::openExternal's reason: the
    // editor outlives us if the drawing is closed with the picture still open,
    // and waiting on it would freeze this window behind a process we do not
    // own.
    appLauncher = [](const QString &exe, const QStringList &args) {
        return QProcess::startDetached(exe, args);
    };

    // Before the menus: View ▸ Workspace ▸ lists the user's saved layouts as
    // well as the four built-ins, and the submenu is filled as it is built.
    m_workspaces = Workspace::load(Workspace::path());
    m_workspaceName = m_workspaces.currentName.isEmpty() ? QStringLiteral("Default")
                                                         : m_workspaces.currentName;

    // After the widgets exist: the View menu toggles them and the Studio
    // submenu is "one item per panel" (§10.1), which needs the dock built.
    buildMenus();
    wireMenus();
    wireStandardToolbar(); // after wireMenus: the buttons trigger the actions

    // The keyboard, last: it needs the menu actions, §4's buttons and the tool
    // column's QShortcuts all to exist, and it is the one pass that puts a
    // sequence on any of them (UI-SPEC §3.1, FORMATS §38).
    m_shortcuts = Shortcuts::Map::load(Shortcuts::path());
    applyShortcuts();

    selectTool(QStringLiteral("pointer"));

    // §11.5: the layout in effect at exit comes back at launch. That is a
    // different promise from Restore Last Session (g. 16), which is about
    // documents — a workspace is per user and never travels in a `.jai`.
    if (!m_workspaces.current.isEmpty())
        applyLayout(m_workspaces.current);
    syncStudioMenu();

    // How-To is the open tab of its group at launch, over whatever the saved
    // layout had up there, and it turns to what is clicked (JAN-1005,
    // PAGEdesigner's JAN-1003 e).
    m_studio->raiseTab(QStringLiteral("How-To"));
    new HowToFollower(this);

    connect(m_editor, &Editor::changed, this, [this] {
        // First: an opened file can be in a different mode, and the bottom
        // dock, the status bar and the File ▸ Mode ▸ ticks all read it.
        syncMode();
        updateStatus();
        updateTitle();
        syncPointerGeometry();
        // An *edit* can change which §8 overlay applies, with the selection
        // never moving: putting a warp on, taking it off, releasing a blend,
        // lifting a stencil. Without this the row went on showing the overlay
        // for what the object used to be — six warp controls over an object
        // with no warp, or none over one that has just been given one.
        if (const QString overlay = overlayForSelection(); overlay != m_overlay) {
            m_overlay = overlay;
            rebuildContextToolbar(m_tool);
        }
        syncTextRow();
        syncEffectsRow();
        syncWarpRow();
        syncTransparencyRow();
        syncViewToggles();
        syncDetachTextAction();
        // Making a guide, deleting one, opening a file or undoing past any of
        // that changes whether there is anything to clear, and none of it moves
        // the selection — so this belongs on the edit signal and not on
        // selectionChanged, where the detach item also sits.
        syncClearGuidesAction();
        m_panels->sync();
    });
    connect(m_editor, &Editor::selectionChanged, this, [this] {
        // Two things make the row selection-dependent: §7.1's two Pointer
        // variants, and §8's overlays, which append to whatever row is
        // showing. The overlay is compared rather than rebuilt blindly —
        // rebuilding on every click would throw away a field being typed into.
        const QString overlay = overlayForSelection();
        if (m_tool == QLatin1String("pointer") || overlay != m_overlay) {
            m_overlay = overlay;
            rebuildContextToolbar(m_tool);
        }
        syncTextRow();
        syncEffectsRow();
        syncBlendRow();
        syncReplicateRow();
        syncWarpRow();
        syncTransparencyRow();
        updateStatus();
        // Fitting text to a curve is the one edit that changes which commands
        // apply without changing the selection, so its inverse is re-read here
        // as well as on every edit.
        syncDetachTextAction();
        m_panels->sync();
    });
    // §K: one recovery session per window, and the autosave timer that feeds
    // it. The session is made before the first edit can happen, because a
    // crash two seconds in is still a crash.
    m_recovery = std::make_unique<Recovery::Session>();
    m_autosave = new QTimer(this);
    m_autosave->setSingleShot(false);
    connect(m_autosave, &QTimer::timeout, this, [this] { autosaveNow(); });
    // Apply, but do not write: a window opening is not someone changing a
    // preference, and writing the file here would mean three test targets and
    // every --screenshot run rewriting the user's settings.
    syncToPreferences();

    // Everything above is the document's *initial* state, not an edit to it —
    // but the ten setters §K exempted from the undo stack still mark the file
    // dirty, and syncToPreferences and the View ▸ Grid/Guides defaults go
    // through four of them. So a window that had just opened reported unsaved
    // changes, and closing it asked whether to discard a drawing nobody had
    // made. Offscreen that question is a modal nobody can answer: it is why
    // `--screenshot` never returned, and why tools/run-app.sh --shots hung
    // after writing its last frame.
    m_editor->markSaved();

    updateTitle();
    updateStatus();
    // A window that has just opened has nothing selected, and a selection-only
    // command is enabled until something says otherwise. A new drawing has no
    // guides on it either, and Clear Guides must be greyed before the first
    // edit rather than after it.
    syncDetachTextAction();
    syncClearGuidesAction();
}

// ------------------------------------------------------------------ menus ---

void MainWindow::buildMenus()
{
    menuBar()->setObjectName(QStringLiteral("menuBar"));
    menuBar()->setFixedHeight(tk("region-menubar"));
    menuBar()->setNativeMenuBar(false); // the spec puts the menu in the window

    QSet<QChar> taken;

    // One handler for every item that has no behaviour yet: name it in the hint
    // bar rather than pretending it worked or greying out the whole menu.
    const auto inert = [this](const QString &path) {
        return [this, path] {
            setHint(QStringLiteral("%1 — specified, not implemented yet").arg(path));
        };
    };

    // Submenus the spec describes as a rule rather than a list.
    const QHash<QString, QVector<UiSpec::MenuItem>> generated = {
        {QStringLiteral("align-objects"),
         items({QStringLiteral("Left"), QStringLiteral("Centre"), QStringLiteral("Right"),
                QStringLiteral("Top"), QStringLiteral("Middle"), QStringLiteral("Bottom")})},
        {QStringLiteral("distribute"),
         items({QStringLiteral("Horizontally"), QStringLiteral("Vertically")})},
        {QStringLiteral("measurement-units"),
         items({QStringLiteral("Millimetres"), QStringLiteral("Centimetres"),
                QStringLiteral("Inches"), QStringLiteral("Points"), QStringLiteral("Pixels")})},
        {QStringLiteral("zoom"),
         items({QStringLiteral("25%"), QStringLiteral("50%"), QStringLiteral("75%"),
                QStringLiteral("100%"), QStringLiteral("200%"), QStringLiteral("400%"),
                QStringLiteral("800%")})},
        // Format ▸ Graphic Style ▸ is the style library, which is a table in
        // Styles.cpp rather than a list in the spec — a menu that had to be
        // kept in step with the library by hand would be wrong within a week.
        {QStringLiteral("graphic-style"), graphicStyleMenu()},
        // View ▸ Toolbars ▸ is empty in the spec because the toolbars are
        // §§4, 6 and 7's regions and listing them twice would be a second
        // place to keep in step. These are those three regions.
        {QStringLiteral("toolbars"),
         items({QStringLiteral("Standard"), QStringLiteral("Context"),
                QStringLiteral("Drawing")})},
        {QStringLiteral("select-by-type"), [] {
             QStringList labels;
             for (const auto &row : selectByTypeRows())
                 labels << row.first;
             return items(labels);
         }()},
    };

    for (const UiSpec::Menu &m : UiSpec::menus()) {
        QMenu *menu = menuBar()->addMenu(withAccelerator(m.label, taken));
        Controls::showHintsOnHover(menu);

        const auto addItems = [&](QMenu *into, const QVector<UiSpec::MenuItem> &list,
                                  const QString &prefix, auto &&self) -> void {
            for (const UiSpec::MenuItem &item : list) {
                if (item.kind == QLatin1String("sep")) {
                    into->addSeparator();
                    continue;
                }
                const QString path = QStringLiteral("%1 ▸ %2").arg(prefix, item.label);

                if (item.kind == QLatin1String("submenu")) {
                    QMenu *sub = into->addMenu(item.label);
                    Controls::showHintsOnHover(sub);
                    hintAction(sub->menuAction(), path, item);
                    QVector<UiSpec::MenuItem> members = item.items;

                    // Open Recent ▸ is neither a list in the spec nor a rule
                    // that can be turned into one here: its members are files
                    // that change while the application is running. Kept as a
                    // menu handle and refilled by rebuildRecentMenu().
                    if (item.id == QLatin1String("open-recent")) {
                        m_recentMenu = sub;
                        rebuildRecentMenu();
                        continue;
                    }

                    // §11.5's workspaces are the built-ins *plus* whatever the
                    // user has saved, which changes while the window is open —
                    // the same reason Open Recent is a handle and not a list.
                    if (item.id == QLatin1String("workspace")) {
                        m_workspaceMenu = sub;
                        rebuildWorkspaceMenu();
                        continue;
                    }

                    // §10.1: "Studio ▸ (one item per panel)" is a rule, not a list.
                    if (item.id == QLatin1String("studio")) {
                        members.clear();
                        for (const QString &name : m_studio ? m_studio->panelNames()
                                                            : QStringList())
                            members.push_back({QStringLiteral("item"), name, name, {}, {},
                                               tr("Show or hide the %1 panel down the right-hand "
                                                  "side of the window")
                                                       .arg(name)});
                    } else if (generated.contains(item.id)) {
                        members = generated.value(item.id);
                    }
                    if (members.isEmpty()) {
                        QAction *empty = sub->addAction(QStringLiteral("(none)"));
                        empty->setEnabled(false);
                        continue;
                    }
                    self(sub, members, path, self);
                    continue;
                }

                QAction *a = into->addAction(item.label);
                hintAction(a, path, item);
                if (!item.ref.isEmpty())
                    a->setStatusTip(QStringLiteral("%1 — user guide %2").arg(path, item.ref));
                connect(a, &QAction::triggered, this, inert(path));
                m_actions.insert(path, a);
            }
        };
        addItems(menu, m.items, m.label, addItems);
    }
}

void MainWindow::wireMenus()
{
    // Paths, not indexes: an item that moves in the spec keeps its handler, and
    // a path that stops existing is reported rather than silently unwired.
    //
    // No shortcut column. Accelerators are `Shortcuts::defaults()` and are put
    // on by applyShortcuts(), because they used to be literals here and a
    // literal beside a handler is a keyboard nobody can read: half of these
    // said `QKeySequence::New`, which is not a key but a per-platform list
    // whose first entry `setShortcut` takes — and two of them were taking the
    // wrong one and nothing else (FORMATS §38.5).
    struct Binding
    {
        const char *path;
        std::function<void()> run;
    };

    Editor *ed = m_editor;
    const auto fileFilterJai =
            QStringLiteral("%1 (*.jai)").arg(QString::fromUtf8(App::kName));

    const QVector<Binding> bindings = {
        // ------------------------------------------------------------ file ---
        {"File ▸ New ▸ Drawing", [this] { newDocument(); }},
        {"File ▸ Open…",
         [this, fileFilterJai] {
             if (!confirmDiscard())
                 return;
             const QString p = openChooser(tr("Open"), fileFilterJai);
             if (!p.isEmpty())
                 openFile(p);
         }},
        {"File ▸ Save",
         [this, fileFilterJai] {
             QString p = m_editor->path();
             if (p.isEmpty())
                 p = saveChooser(tr("Save"), QStringLiteral("untitled.jai"), fileFilterJai);
             if (!p.isEmpty())
                 saveTo(p);
         }},
        {"File ▸ Save As…",
         [this, fileFilterJai] {
             const QString p = saveChooser(
                     tr("Save As"),
                     m_editor->path().isEmpty() ? QStringLiteral("untitled.jai") : m_editor->path(),
                     fileFilterJai);
             if (!p.isEmpty())
                 saveTo(p);
         }},
        {"File ▸ Save As Template…", [this] { saveAsTemplate(); }},
        {"File ▸ Close",
         [this] {
             // Close takes the document out of the session and Exit leaves it
             // alone. That asymmetry is the whole definition of a session —
             // the guide's own "remember to close the program at the end of
             // your session (as opposed to closing individual drawings)".
             //
             // Read before and checked after, because newDocument() goes
             // through confirmDiscard() and a refused close must not forget
             // the document it did not close.
             const QString was = m_editor->path();
             newDocument();
             if (!was.isEmpty() && m_editor->path().isEmpty())
                 forgetSession(was);
         }},
        {"File ▸ Start Screen…", [this] { showStartScreen(); }},
        {"File ▸ Restore Last Session", [this] { restoreLastSession(); }},
        {"File ▸ Import ▸ Picture…",
         [this] {
             const QStringList paths = pictureChooser ? pictureChooser() : QStringList();
             if (!paths.isEmpty())
                 importPicture(paths.first(), !m_canvas->pictureEmbeds());
         }},
        {"File ▸ Import ▸ SVG",
         [this] {
             const QString p = openChooser(tr("Import SVG"), QStringLiteral("SVG (*.svg)"));
             if (!p.isEmpty())
                 importSvg(p);
         }},
        {"File ▸ Import ▸ PDF",
         [this] {
             if (!confirmDiscard())
                 return;
             const QString p = openChooser(tr("Import PDF"), QStringLiteral("PDF (*.pdf)"));
             if (!p.isEmpty())
                 importPdf(p);
         }},
        {"File ▸ Import ▸ EPS",
         [this] {
             if (!confirmDiscard())
                 return;
             const QString p = openChooser(tr("Import EPS"),
                                           QStringLiteral("Encapsulated PostScript (*.eps "
                                                          "*.epsf *.epsi)"));
             if (!p.isEmpty())
                 importEps(p);
         }},
        {"File ▸ Export ▸ Picture…", [this] { exportPicture(); }},
        // §14's four modes. New ▸ opens a fresh document in one; Mode ▸ changes
        // the one that is open and discards nothing.
        {"File ▸ New ▸ Stopframe Animation",
         [this] {
             newDocument();
             setDocumentMode(Doc::Mode::Stopframe);
         }},
        {"File ▸ New ▸ Keyframe Animation",
         [this] {
             newDocument();
             setDocumentMode(Doc::Mode::Keyframe);
         }},
        {"File ▸ New ▸ Presentation",
         [this] {
             newDocument();
             setDocumentMode(Doc::Mode::Presentation);
         }},

        {"File ▸ Export ▸ Animated GIF…",
         [this] {
             const QString p = saveChooser(tr("Export Animated GIF"),
                                           QStringLiteral("animation.gif"),
                                           QStringLiteral("GIF (*.gif)"));
             if (!p.isEmpty())
                 exportGif(p);
         }},
        {"File ▸ Export ▸ Image Sequence…",
         [this] {
             const QString p = saveChooser(tr("Export Image Sequence"),
                                           QStringLiteral("frame.png"),
                                           QStringLiteral("PNG (*.png)"));
             if (!p.isEmpty())
                 exportSequence(p);
         }},
        {"File ▸ Export ▸ Sprite Sheet…",
         [this] {
             const QString p = saveChooser(tr("Export Sprite Sheet"),
                                           QStringLiteral("sheet.png"),
                                           QStringLiteral("PNG (*.png)"));
             if (!p.isEmpty())
                 exportSpriteSheet(p);
         }},
        {"File ▸ Export ▸ Video…", [this] { openVideoExport(); }},
        // SWF is not implemented and says so rather than writing a file that is
        // not what it claims to be (FORMATS §21.10).
        {"File ▸ Export ▸ Flash SWF…",
         [this] {
             setHint(tr("Flash SWF export is not implemented: nothing can play SWF any more. "
                        "Animated GIF or an Image Sequence instead."));
         }},
        // §J: the three that put the drawing on paper or into a PDF. All three
        // lay the job out with io/Print, so what the preview shows is what the
        // other two produce (FORMATS §22.1).
        {"File ▸ Print/PDF Preview…", [this] { openPrintPreview(); }},
        {"File ▸ Print…", [this] { printDocument(); }},
        {"File ▸ Publish PDF…", [this] { publishPdf(); }},
        // Not DrawPlus's — see §3's menu note. It is on Tools ▸ as well, where
        // the Python build's Picture-menu copy of it landed, and both go
        // through the one method: unlike Grid Spacing… and Clear Guides there
        // is nothing here to grey out, so two items answering to one handler
        // is the whole of what "the same item twice" needs to mean.
        {"File ▸ Edit in PAINTcanvas…", [this] { editInPaintCanvas(); }},
        {"File ▸ Exit", [this] { close(); }},

        // ------------------------------------------------------------ edit ---
        {"Edit ▸ Undo", [ed] { ed->undoStack()->undo(); }},
        {"Edit ▸ Redo", [ed] { ed->undoStack()->redo(); }},
        {"Edit ▸ Cut", [ed] { ed->cutSelection(); }},
        {"Edit ▸ Copy", [ed] { ed->copySelection(); }},
        {"Edit ▸ Paste", [ed] { ed->paste(); }},
        {"Edit ▸ Paste in Place",
         [ed] { ed->pasteInPlace(); }},
        {"Edit ▸ Paste Format",
         [this, ed] {
             if (!ed->canPaste())
                 setHint(tr("Paste Format — nothing has been copied"));
             else if (ed->selection().isEmpty())
                 setHint(tr("Paste Format — select what to apply it to"));
             else
                 ed->pasteFormat();
         }},
        // The canvas first, because two of the three things Delete can mean
        // are selections the editor cannot see — the Node tool's nodes and the
        // export/print region (§34.4). This item is not just the menu's path
        // to Delete, it is the *key's*: `Del` is a window shortcut, and a
        // QShortcut is matched before the focus widget sees the key, so on an
        // active window CanvasView::keyPressEvent never runs for it (JAN-813).
        {"Edit ▸ Delete",
         [this, ed] {
             if (!m_canvas->deleteOwnSelection())
                 ed->deleteSelection();
         }},
        {"Edit ▸ Select All", [ed] { ed->selectAll(); }},
        {"Edit ▸ Deselect",
         [ed] { ed->clearSelection(); }},
        {"Edit ▸ Invert Selection",
         [this, ed] {
             ed->invertSelection();
             setHint(tr("Invert Selection — %n object(s) selected", nullptr,
                        ed->selection().size()));
         }},

        // ------------------------------------------------------------ view ---
        {"View ▸ Zoom In",
         [this] { m_canvas->zoomBy(1.25, QPointF(m_canvas->width() / 2.0,
                                                 m_canvas->height() / 2.0)); }},
        {"View ▸ Zoom Out",
         [this] { m_canvas->zoomBy(0.8, QPointF(m_canvas->width() / 2.0,
                                                m_canvas->height() / 2.0)); }},
        {"View ▸ Zoom to Selection", [this] { m_canvas->fitSelection(); }},
        {"View ▸ Fit Page",
         [this] { m_canvas->fitPage(); }},
        {"View ▸ Fit Width", [this] { m_canvas->fitWidth(); }},
        {"View ▸ Actual Size",
         [this] { m_canvas->setZoom(1.0); }},
        // §12.3. Beside View ▸ Grid rather than under Tools ▸ Options… because
        // the grid is document state and not a preference (Prefs.h).
        {"View ▸ Grid Spacing…", [this] { openGridSpacing(); }},
        // §12.1. Beside View ▸ Guides' tick for the same reason Grid Spacing…
        // is beside View ▸ Grid's: the aid and the command that acts on it.
        {"View ▸ Clear Guides", [this] { clearGuides(); }},

        // --------------------------------------------------------- arrange ---
        {"Arrange ▸ Bring to Front",
         [ed] { ed->reorderSelection(Editor::Order::Front); }},
        {"Arrange ▸ Forward One",
         [ed] { ed->reorderSelection(Editor::Order::Forward); }},
        {"Arrange ▸ Back One",
         [ed] { ed->reorderSelection(Editor::Order::Backward); }},
        {"Arrange ▸ Send to Back",
         [ed] { ed->reorderSelection(Editor::Order::Back); }},
        {"Arrange ▸ Group", [ed] { ed->groupSelection(); }},
        {"Arrange ▸ Ungroup",
         [ed] { ed->ungroupSelection(); }},
        {"Arrange ▸ Align Objects ▸ Left",
         [ed] { ed->alignSelection(Editor::Align::Left); }},
        {"Arrange ▸ Align Objects ▸ Centre",
         [ed] { ed->alignSelection(Editor::Align::HCentre); }},
        {"Arrange ▸ Align Objects ▸ Right",
         [ed] { ed->alignSelection(Editor::Align::Right); }},
        {"Arrange ▸ Align Objects ▸ Top", [ed] { ed->alignSelection(Editor::Align::Top); }},
        {"Arrange ▸ Align Objects ▸ Middle",
         [ed] { ed->alignSelection(Editor::Align::VCentre); }},
        {"Arrange ▸ Align Objects ▸ Bottom",
         [ed] { ed->alignSelection(Editor::Align::Bottom); }},
        {"Arrange ▸ Distribute ▸ Horizontally", [ed] { ed->distributeSelection(true); }},
        {"Arrange ▸ Distribute ▸ Vertically", [ed] { ed->distributeSelection(false); }},
        {"Arrange ▸ Rotate ▸ 90° left",
         [ed] { ed->transformAboutCentre(Geom::rotate(-90), QStringLiteral("Rotate 90° left")); }},
        {"Arrange ▸ Rotate ▸ 90° right",
         [ed] { ed->transformAboutCentre(Geom::rotate(90), QStringLiteral("Rotate 90° right")); }},
        {"Arrange ▸ Rotate ▸ 180°",
         [ed] { ed->transformAboutCentre(Geom::rotate(180), QStringLiteral("Rotate 180°")); }},
        {"Arrange ▸ Rotate ▸ 30°",
         [ed] { ed->transformAboutCentre(Geom::rotate(30), QStringLiteral("Rotate 30°")); }},
        {"Arrange ▸ Rotate ▸ 45°",
         [ed] { ed->transformAboutCentre(Geom::rotate(45), QStringLiteral("Rotate 45°")); }},
        {"Arrange ▸ Rotate ▸ 60°",
         [ed] { ed->transformAboutCentre(Geom::rotate(60), QStringLiteral("Rotate 60°")); }},
        {"Arrange ▸ Flip ▸ Horizontal",
         [ed] { ed->transformAboutCentre(Geom::scale(-1, 1), QStringLiteral("Flip Horizontal")); }},
        {"Arrange ▸ Flip ▸ Vertical",
         [ed] { ed->transformAboutCentre(Geom::scale(1, -1), QStringLiteral("Flip Vertical")); }},

        {"Arrange ▸ Join ▸ Add", [ed] { ed->booleanSelection(Editor::Boolean::Unite); }},
        {"Arrange ▸ Join ▸ Subtract",
         [ed] { ed->booleanSelection(Editor::Boolean::Subtract); }},
        {"Arrange ▸ Join ▸ Intersect",
         [ed] { ed->booleanSelection(Editor::Boolean::Intersect); }},
        {"Arrange ▸ Join ▸ Exclude",
         [ed] { ed->booleanSelection(Editor::Boolean::Exclude); }},
        {"Arrange ▸ Join ▸ Divide", [ed] { ed->booleanSelection(Editor::Boolean::Divide); }},
        {"Arrange ▸ Combine", [ed] { ed->combineSelection(); }},
        {"Arrange ▸ Split",
         [ed] { ed->splitSelection(); }},
        {"Arrange ▸ Lock", [ed] { ed->setSelectionLocked(true); }},
        {"Arrange ▸ Unlock All", [ed] { ed->unlockAll(); }},
        // No shortcut: Return is how a spin box commits, and a window-level
        // shortcut would take it before the field ever sees it.
        {"Arrange ▸ Enter Group",
         [this, ed] {
             if (ed->enterGroup())
                 setHint(tr("Entered the group — clicking now selects inside it; "
                            "click outside to leave"));
             else
                 setHint(tr("Enter Group — select a single group first"));
         }},
        {"Arrange ▸ Move to Layer…", [this] { moveSelectionToLayer(); }},

        // ---------------------------------------------------------- insert ---
        {"Insert ▸ Picture…",
         [this] {
             const QStringList paths = pictureChooser ? pictureChooser() : QStringList();
             if (paths.isEmpty())
                 return;
             // More than one file goes to the Insert Picture tool's pending
             // list (§7.30 #3) instead of landing in a stack on the page.
             if (paths.size() > 1) {
                 m_canvas->setPendingPictures(paths);
                 selectTool(QStringLiteral("insert-picture"));
                 setHint(tr("%1 pictures to place — click or drag on the page for each")
                                 .arg(paths.size()));
                 return;
             }
             importPicture(paths.first(), !m_canvas->pictureEmbeds());
         }},
        {"Insert ▸ Picture from Scanner…",
         [this] {
             // No scanner backend, and pretending otherwise with a dialog that
             // finds nothing would be worse than saying so.
             setHint(tr("Picture from Scanner — no scanner backend in this build "
                        "(FEATURE-PARITY §G)"));
         }},
        {"Insert ▸ Artistic Text",
         [this] { selectTool(QStringLiteral("artistic-text")); }},
        {"Insert ▸ Frame Text", [this] { selectTool(QStringLiteral("frame-text")); }},
        {"Insert ▸ Layer",
         [this, ed] {
             ed->addLayer();
             const Layer *l = ed->doc().layer();
             setHint(l ? tr("Added layer \"%1\" — new objects land on it").arg(l->name)
                       : tr("Added a layer"));
         }},
        {"Insert ▸ Frame (Stopframe)",
         [this, ed] {
             if (ed->doc().mode != Doc::Mode::Stopframe) {
                 setHint(tr("Insert Frame — this document is not a Stopframe animation "
                            "(File ▸ Mode ▸ Stopframe Animation)"));
                 return;
             }
             ed->addFrame();
             setHint(tr("Insert Frame — %1 frames").arg(ed->doc().pages.size()));
         }},
        {"Insert ▸ Keyframe (Keyframe)",
         [this, ed] {
             if (ed->doc().mode != Doc::Mode::Keyframe) {
                 setHint(tr("Insert Keyframe — this document is not a Keyframe animation "
                            "(File ▸ Mode ▸ Keyframe Animation)"));
                 return;
             }
             ed->addFrame();
             setHint(tr("Insert Keyframe — %1 keyframes").arg(ed->doc().pages.size()));
         }},
        {"Insert ▸ Slide (Presentation)",
         [this, ed] {
             if (ed->doc().mode != Doc::Mode::Presentation) {
                 setHint(tr("Insert Slide — this document is not a Presentation "
                            "(File ▸ Mode ▸ Presentation)"));
                 return;
             }
             // A new slide frames what the canvas is showing, which is the one
             // camera the user has actually chosen by now.
             ed->addSlide(m_canvas->visibleDocRect());
             setHint(tr("Insert Slide — %1 slides").arg(ed->doc().slides.size()));
         }},
        {"Insert ▸ Page ▸ Insert After", [ed] { ed->addPage(); }},
        {"Insert ▸ Page ▸ Insert Before",
         [ed] {
             // Insert after, then swap: one page-insert code path, and the
             // "matches the page you are on" rule stays in one place.
             const int id = ed->addPage();
             ed->movePage(id, -1);
         }},
        {"Insert ▸ Page ▸ Duplicate",
         [ed] {
             if (const Page *p = ed->doc().page())
                 ed->duplicatePage(p->id);
         }},
        {"Insert ▸ Page ▸ Delete",
         [this, ed] {
             if (ed->doc().activeList().size() < 2) {
                 setHint(tr("Delete Page — a document keeps at least one page"));
                 return;
             }
             if (const Page *p = ed->doc().page()) {
                 if (ed->doc().editingMaster)
                     ed->deleteMaster(p->id);
                 else
                     ed->deletePage(p->id);
             }
         }},
        {"Insert ▸ Master Page ▸ New",
         [this, ed] {
             ed->addMaster();
             setHint(tr("Added a master page — the Pages panel assigns it"));
         }},
        {"Insert ▸ Master Page ▸ Delete",
         [this, ed] {
             if (ed->doc().masters.isEmpty()) {
                 setHint(tr("Delete Master Page — there are none"));
                 return;
             }
             const int id = ed->doc().editingMaster && ed->doc().page()
                     ? ed->doc().page()->id
                     : ed->doc().masters.last().id;
             ed->deleteMaster(id);
         }},
        {"Insert ▸ Master Page ▸ Edit Masters",
         [this, ed] {
             if (ed->doc().masters.isEmpty())
                 ed->addMaster();
             ed->setEditingMaster(!ed->doc().editingMaster);
             setHint(ed->doc().editingMaster ? tr("Editing master pages")
                                             : tr("Editing pages"));
         }},

        // ---------------------------------------------------------- format ---
        {"Format ▸ Character…", [this] { characterDialog(); }},
        {"Format ▸ Paragraph…", [this] { paragraphDialog(); }},
        {"Format ▸ Bullets and Numbering…", [this] { bulletsDialog(); }},
        {"Format ▸ Fill…", [this] { chooseFillColour(); }},
        {"Format ▸ Line…", [this] { chooseLineColour(); }},
        {"Format ▸ Convert to Picture",
         [this] {
             if (m_editor->selection().isEmpty()) {
                 setHint(tr("Convert to Picture — select something first"));
                 return;
             }
             // Render exactly what is selected at the document's own
             // resolution, through the same scene walk as the screen, then put
             // it back as an embedded picture in the same place.
             const QRectF box = Doc::worldBounds(m_editor->doc(), m_editor->selection());
             if (box.isEmpty()) {
                 setHint(tr("Convert to Picture — the selection has no area"));
                 return;
             }
             // 2× so the raster still holds up at 200%, which is where a
             // flattened object is first noticed.
             const qreal scale = 2.0;
             QImage img(qMax(1, qRound(box.width() * scale)),
                        qMax(1, qRound(box.height() * scale)),
                        QImage::Format_ARGB32_Premultiplied);
             img.fill(Qt::transparent);
             {
                 QPainter p(&img);
                 p.setRenderHint(QPainter::Antialiasing, true);
                 const QTransform base = Geom::mul(Geom::scale(scale, scale),
                                                   Geom::translate(-box.x(), -box.y()));
                 for (int id : m_editor->selection()) {
                     const Node *n = Doc::find(m_editor->doc(), id);
                     if (!n)
                         continue;
                     Scene::paintNode(&p, *n, Geom::mul(base,
                                                        Doc::parentTransform(m_editor->doc(),
                                                                             id)),
                                      &m_editor->doc());
                 }
             }
             const int id = m_editor->insertImage(img, box, tr("Picture"));
             if (!id) {
                 setHint(tr("Convert to Picture — could not build the image"));
                 return;
             }
             setHint(tr("Converted to a %1 × %2 px embedded picture")
                             .arg(img.width())
                             .arg(img.height()));
         }},
        // §7.28 #15's inverse. It lives beside the other text items here and
        // last on the row's own arrow, so the fit and the way back out are
        // found in the same two places.
        {"Format ▸ Detach Text from Path", [this] { detachTextFromPath(); }},
        {"Format ▸ Filter Effects…",
         [this] { openFilterEffects(); }},
        {"Format ▸ Convert to Curves",
         [this] {
             const int n = m_editor->convertSelectionToCurves();
             setHint(n ? tr("Convert to Curves — %1 object(s) are now editable curves").arg(n)
                       : tr("Convert to Curves — nothing to convert"));
         }},

        // §H's warp (FORMATS §29). The three kinds and the two ways out. Each
        // reports what it did to how many objects, because a command that
        // reached none of the selection has to say so rather than leave
        // someone clicking it again — which is Convert Warp to Curves on a
        // group or a picture, the one pair it still skips (§29.12).
        {"Format ▸ Warp ▸ Instant 3D", [this] { warpSelection(Doc::Warp::Rotate); }},
        {"Format ▸ Warp ▸ Perspective", [this] { warpSelection(Doc::Warp::Perspective); }},
        {"Format ▸ Warp ▸ Envelope", [this] { warpSelection(Doc::Warp::Mesh); }},
        {"Format ▸ Warp ▸ Convert Warp to Curves",
         [this] {
             const int n = m_editor->bakeWarp();
             setHint(n ? tr("Convert Warp to Curves — %1 object(s) baked; the warped outline "
                            "is now the geometry")
                                 .arg(n)
                       : tr("Convert Warp to Curves — select a warped shape or text object; a "
                            "group and a picture have no single outline to become curves"));
         }},
        {"Format ▸ Warp ▸ Reset Warp", [this] { warpSelection(Doc::Warp::None); }},

        // ----------------------------------------------------------- tools ---
        {"Tools ▸ Options…", [this] { openPreferences(); }},
        {"Tools ▸ Create Contour…", [this] { openCreateContour(); }},
        // Not DrawPlus's — see §3's menu note and openRoughen().
        {"Tools ▸ Roughen…", [this] { openRoughen(); }},
        // g. 135. It needs a blend *and* a curve selected, so the failure is
        // named rather than silent: this is the one menu item whose
        // precondition is two objects of two different kinds.
        {"Tools ▸ Fit Blend to Curve",
         [this] {
             if (m_editor->fitBlendToCurve())
                 setHint(tr("Fit Blend to Curve — the blend follows the curve"));
             else
                 setHint(tr("Fit Blend to Curve — select one blend and one line or curve"));
         }},
        {"Tools ▸ Cutout…", [this] { openCutout(); }},
        {"Tools ▸ Photo Filters…", [this] { openPhotoFilters(); }},
        {"Tools ▸ AutoTrace ▸ B/W",
         [this] { openAutoTrace(QStringLiteral("B/W")); }},
        {"Tools ▸ AutoTrace ▸ Logo",
         [this] { openAutoTrace(QStringLiteral("Logo")); }},
        {"Tools ▸ AutoTrace ▸ Photo",
         [this] { openAutoTrace(QStringLiteral("Photo")); }},
        // The Python build's Picture-menu copy of the File item above: last in
        // the picture group, where that menu keeps it.
        {"Tools ▸ Edit in PAINTcanvas…", [this] { editInPaintCanvas(); }},
        // g. 20. Ahead of Measurement Units because the scale is the ratio
        // those units are then read in, which is §3's own order for the row.
        {"Tools ▸ Drawing Scale…", [this] { openDrawingScale(); }},
        {"Tools ▸ Measurement Units ▸ Millimetres",
         [ed] { ed->setUnits(Geom::Unit::Mm); }},
        {"Tools ▸ Measurement Units ▸ Centimetres",
         [ed] { ed->setUnits(Geom::Unit::Cm); }},
        {"Tools ▸ Measurement Units ▸ Inches", [ed] { ed->setUnits(Geom::Unit::In); }},
        {"Tools ▸ Measurement Units ▸ Points", [ed] { ed->setUnits(Geom::Unit::Pt); }},
        {"Tools ▸ Measurement Units ▸ Pixels", [ed] { ed->setUnits(Geom::Unit::Px); }},

        // ------------------------------------------------------------ help ---
        // The two guides are opened, not run: Help::open() shows a window and
        // returns, so nothing here goes through studioRunner and there is no
        // exec() for check-dialog-seams.mjs to object to.
        {"Help ▸ User Guide",
         [this] {
             if (!Help::open(Help::Guide::UserGuide, this))
                 setHint(tr("The User Guide is not in this build"));
         }},
        {"Help ▸ Quick Start Guide",
         [this] {
             if (!Help::open(Help::Guide::QuickStart, this))
                 setHint(tr("The Quick Start Guide is not in this build"));
         }},
        // The one inert item in this row that stopped being inert: it is the
        // keyboard, so it belongs beside the two guides and not under Options
        // (UI-SPEC §3.1, FORMATS §38).
        {"Help ▸ Keyboard Shortcuts…", [this] { openShortcutsDialog(); }},
        // Tutorials are the How-To panel's recipes, so the menu item raises
        // that tab rather than opening a second copy of them (JAN-980).
        {"Help ▸ Tutorials",
         [this] {
             m_studio->showPanel(QStringLiteral("How-To"));
             setHint(tr("Tutorials — the How-To tab: pick a topic, or search for one"));
         }},
        {"Help ▸ About", [this] { openAbout(); }},
        // The one item in the window that leaves the application. Through
        // urlOpener, so the test can assert *which* page it opens without a
        // browser appearing on the build machine; the hint bar carries the
        // result either way, because a menu item that silently did nothing is
        // exactly how this went wrong in the sibling app.
        {"Help ▸ Buy Me a Coffee ☕",
         [this] {
             const QString url = QString::fromLatin1(Help::kCoffeeUrl);
             if (urlOpener && urlOpener(url))
                 setHint(tr("Thank you — %1 is opening in your browser").arg(url));
             else
                 setHint(tr("Could not open %1 — no browser answered").arg(url));
         }},
    };

    QStringList missing;
    const auto wire = [&](const QString &path, const std::function<void()> &run) {
        QAction *a = m_actions.value(path);
        if (!a) {
            missing << path;
            return;
        }
        a->disconnect();
        connect(a, &QAction::triggered, this, [run] { run(); });
    };
    for (const Binding &b : bindings)
        wire(QString::fromUtf8(b.path), b.run);

    // Edit ▸ Select by Type ▸ comes off selectByTypeRows() here for the same
    // reason its menu items do in buildMenus(): one table, so a row and its
    // handler cannot drift apart.
    for (const auto &row : selectByTypeRows()) {
        const Doc::NodeType type = row.second;
        const QString label = row.first;
        wire(QStringLiteral("Edit ▸ Select by Type ▸ %1").arg(label), [this, ed, type, label] {
            ed->selectByType(type);
            const int n = ed->selection().size();
            // Said out loud, because a type with nothing of it on the page is
            // otherwise a menu item that clears your selection for no visible
            // reason.
            setHint(n ? tr("%1 — %n selected", nullptr, n).arg(label)
                      : tr("%1 — nothing of that type here").arg(label));
        });
    }
    if (!missing.isEmpty()) {
        // A handler whose menu path no longer exists is a bug in either the
        // spec or this list, and silence would hide it.
        qWarning("menu paths with a handler but no item: %s",
                 qPrintable(missing.join(QStringLiteral(", "))));
    }

    // The one item whose destination cannot be read off its label. Every other
    // status tip comes from the spec's guide reference (buildMenus); this one
    // names the address, so hovering it tells you where the click goes.
    if (QAction *a = m_actions.value(QStringLiteral("Help ▸ Buy Me a Coffee ☕")))
        a->setStatusTip(tr("Enjoying %1? Buy its maker a coffee — opens %2 in your browser")
                                .arg(QString::fromUtf8(App::kName),
                                     QString::fromLatin1(Help::kCoffeeUrl)));

    // Undo and Redo say what they will undo, and grey out when there is nothing.
    const auto syncUndo = [this] {
        QUndoStack *stack = m_editor->undoStack();
        if (QAction *a = m_actions.value(QStringLiteral("Edit ▸ Undo"))) {
            a->setEnabled(stack->canUndo());
            a->setText(stack->canUndo() ? tr("Undo %1").arg(stack->undoText()) : tr("Undo"));
        }
        if (QAction *a = m_actions.value(QStringLiteral("Edit ▸ Redo"))) {
            a->setEnabled(stack->canRedo());
            a->setText(stack->canRedo() ? tr("Redo %1").arg(stack->redoText()) : tr("Redo"));
        }
    };
    connect(m_editor->undoStack(), &QUndoStack::indexChanged, this, syncUndo);
    connect(m_editor->undoStack(), &QUndoStack::cleanChanged, this, [this] { updateTitle(); });
    syncUndo();

    // The checkable View items.
    // `state` is set for the toggles whose state lives in the document rather
    // than in a widget. Those have to be read back — a new document, an opened
    // file or an undo past the change leaves the tick saying one thing and the
    // document doing another. The widget-backed ones (rulers, hint bar,
    // margins, guides) are owned by the window and keep whatever they are set
    // to, so they only need their initial value.
    struct Toggle
    {
        const char *path;
        bool initial;
        std::function<void(bool)> apply;
        std::function<bool()> state = nullptr;
    };
    const QVector<Toggle> toggles = {
        {"View ▸ Grid", true, [this](bool on) { m_canvas->setShowGrid(on); },
         [this] { return m_canvas->showGrid(); }},
        {"View ▸ Margins", true, [this](bool on) { m_canvas->setShowMargins(on); }},
        {"View ▸ Guides", true, [this](bool on) { m_canvas->setShowGuides(on); }},
        // §12.2. The item was in the spec with nothing behind it, which is the
        // one kind of menu bug the census cannot see: it counts the items, not
        // what they do.
        {"View ▸ Pasteboard", true, [this](bool on) { m_canvas->setShowPasteboard(on); }},
        {"View ▸ Rulers", true,
         [this](bool on) {
             m_hRuler->setVisible(on);
             m_vRuler->setVisible(on);
         }},
        // Hiding the hint bar takes §12.6's solo eye off screen with it, so it
        // drops solo on the way out. Otherwise the one control that can undo
        // "the drawing has gone" is the control that has just been hidden.
        {"View ▸ Hint Bar", true,
         [this](bool on) {
             if (!on && m_soloButton && m_soloButton->isChecked())
                 m_soloButton->setChecked(false);
             m_hint->parentWidget()->setVisible(on);
         }},
        {"View ▸ Snap to Grid", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toGrid = on;
             m_editor->setSnap(s);
         },
         [this] { return m_editor->doc().snap.toGrid; }},
        {"View ▸ Snap to Guides", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toGuides = on;
             m_editor->setSnap(s);
         },
         [this] { return m_editor->doc().snap.toGuides; }},
        {"View ▸ Snap to Objects", true,
         [this](bool on) {
             Snap s = m_editor->doc().snap;
             s.toObjects = on;
             m_editor->setSnap(s);
         },
         [this] { return m_editor->doc().snap.toObjects; }},
        // Whether the dashed line a snap caught is *drawn*, not whether
        // snapping happens: that is the document's snap.enabled, and it is
        // §12.5's Snap button below. Turning the lines off used to turn
        // snapping off with them, which is not what the item says.
        {"View ▸ Dynamic Guides", true,
         [this](bool on) { m_canvas->setShowDynamicGuides(on); }},
    };
    for (const Toggle &t : toggles) {
        QAction *a = m_actions.value(QString::fromUtf8(t.path));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        const auto apply = t.apply;
        const QString name = a->text();
        connect(a, &QAction::toggled, this, [this, apply, name](bool on) {
            apply(on);
            setHint(QStringLiteral("%1 — %2").arg(name, on ? QStringLiteral("on")
                                                           : QStringLiteral("off")));
        });
        a->setChecked(t.initial);
        if (t.state)
            m_viewToggles.push_back({a, t.state});
    }

    // §12.5's view toggles. Grid and Guides are the View items under another
    // skin — one switch with two faces, kept in step in both directions, so
    // the tick and the button cannot disagree.
    for (const QPair<QString, QString> &m :
         {qMakePair(QStringLiteral("Grid"), QStringLiteral("View ▸ Grid")),
          qMakePair(QStringLiteral("Guides"), QStringLiteral("View ▸ Guides"))}) {
        QToolButton *b = m_statusButtons.value(m.first);
        QAction *a = m_actions.value(m.second);
        if (!b || !a)
            continue;
        b->setChecked(a->isChecked());
        connect(b, &QToolButton::toggled, a, &QAction::setChecked);
        connect(a, &QAction::toggled, b, &QToolButton::setChecked);
        // syncViewToggles blocks the action's signals, so the button would
        // not hear a change that came from the document.
        m_statusMirrors.push_back({b, [a] { return a->isChecked(); }});
    }
    // Snap is the master snapping flag. It is the document's, so it is read
    // back like the document-backed menu ticks are.
    if (QToolButton *b = m_statusButtons.value(QStringLiteral("Snap"))) {
        connect(b, &QToolButton::toggled, this, [this](bool on) {
            Snap s = m_editor->doc().snap;
            s.enabled = on;
            m_editor->setSnap(s);
            setHint(on ? tr("Snap — on") : tr("Snap — off"));
        });
        m_statusMirrors.push_back({b, [this] { return m_editor->doc().snap.enabled; }});
    }
    syncViewToggles();

    // §14's File ▸ Mode ▸: a checkable radio group over a document property,
    // so it is read back from the document (syncMode) rather than remembered
    // here — FORMATS §18.3's trap.
    auto *modeGroup = new QActionGroup(this);
    modeGroup->setExclusive(true);
    for (const Doc::Mode m : {Doc::Mode::Drawing, Doc::Mode::Stopframe, Doc::Mode::Keyframe,
                              Doc::Mode::Presentation}) {
        QAction *a = m_actions.value(
                QStringLiteral("File ▸ Mode ▸ %1").arg(Doc::modeMenuLabel(m)));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        modeGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, m] { setDocumentMode(m); });
    }
    syncMode();

    // §3's View ▸ Appearance ▸: an exclusive run of three over the colour
    // scheme, read back from Tokens rather than remembered here for the same
    // reason File ▸ Mode ▸ is read back from the document — the window can be
    // painted in a scheme nobody picked from this menu (`--theme dark`), and
    // a tick that disagreed with the window would be worse than no tick.
    auto *themeGroup = new QActionGroup(this);
    themeGroup->setExclusive(true);
    for (const ThemeMode &m : kThemeModes) {
        QAction *a = m_actions.value(themePath(m));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        themeGroup->addAction(a);
        const QString pref = QString::fromLatin1(m.pref);
        connect(a, &QAction::triggered, this, [this, pref] { setTheme(pref); });
    }

    // The Glass switch (JAN-1137, PAGEdesigner's JAN-1132), beside the three
    // schemes and not one of them: light and dark glass follow whichever
    // scheme is in force. Added here rather than in the spec because the spec
    // is the reference program's menu, which had no glass. The line under it
    // says why it is greyed out, or that it takes effect at the next start;
    // hidden when it has nothing to say.
    if (QAction *last = m_actions.value(themePath(kThemeModes[std::size(kThemeModes) - 1]))) {
        QMenu *appearance = nullptr;
        for (QObject *o : last->associatedObjects())
            if ((appearance = qobject_cast<QMenu *>(o)))
                break;
        if (appearance) {
            appearance->addSeparator();
            m_glassSwitch = appearance->addAction(tr("Glass"));
            m_glassSwitch->setObjectName(QStringLiteral("view.appearance.glass"));
            m_glassSwitch->setCheckable(true);
            m_glassSwitch->setToolTip(tr("A see-through window the desktop frosts, in the light "
                                         "or dark theme. The drawing page stays solid paper"));
            connect(m_glassSwitch, &QAction::triggered, this,
                    [this](bool on) { setGlassWanted(on); });
            m_glassNote = appearance->addAction(QString());
            m_glassNote->setObjectName(QStringLiteral("view.appearance.glass-note"));
            m_glassNote->setEnabled(false);
            connect(appearance, &QMenu::aboutToShow, this, [this] { refreshGlassSwitch(); });
            refreshGlassSwitch();
        }
    }

    // And the same three at the right-hand end of the menu bar, one click
    // each way round: Follow desktop → Light → Dark → Follow desktop (JAN-982,
    // All-1 — PAGEdesigner's `appearanceToggle` and the Python suite's). A
    // glyph and the word, because nobody reads a half-disc as "following the
    // desktop". It does not relabel itself on click: setTheme ends in
    // syncAppearance, which is also where a scheme picked from the menu or in
    // another "just a..." window relabels it, so the routes cannot drift.
    m_appearanceToggle = new QToolButton(menuBar());
    m_appearanceToggle->setObjectName(QStringLiteral("appearanceToggle"));
    m_appearanceToggle->setAutoRaise(true);
    m_appearanceToggle->setFocusPolicy(Qt::NoFocus);
    m_appearanceToggle->setCursor(Qt::PointingHandCursor);
    m_appearanceToggle->setToolButtonStyle(Qt::ToolButtonTextOnly);
    connect(m_appearanceToggle, &QToolButton::clicked, this, [this] {
        const int count = int(std::size(kThemeModes));
        for (int i = 0; i < count; ++i) {
            if (kThemeModes[i].theme == Tokens::theme()) {
                setTheme(QString::fromLatin1(kThemeModes[(i + 1) % count].pref));
                return;
            }
        }
    });
    menuBar()->setCornerWidget(m_appearanceToggle, Qt::TopRightCorner);
    syncAppearance();

    // The discrete zoom steps.
    for (const QString &label : {QStringLiteral("25%"), QStringLiteral("50%"),
                                 QStringLiteral("75%"), QStringLiteral("100%"),
                                 QStringLiteral("200%"), QStringLiteral("400%"),
                                 QStringLiteral("800%")}) {
        QAction *a = m_actions.value(QStringLiteral("View ▸ Zoom ▸ %1").arg(label));
        if (!a)
            continue;
        a->disconnect();
        const qreal z = label.chopped(1).toDouble() / 100.0;
        connect(a, &QAction::triggered, this, [this, z] { m_canvas->setZoom(z); });
    }

    // Format ▸ Graphic Style ▸ — one binding per style in the library, so
    // adding a style to Styles.cpp needs no edit here either (§H).
    const QVector<Style> library = Styles::builtIn();
    for (const QString &category : Styles::categories(library)) {
        for (const Style &s : Styles::inCategory(library, category)) {
            QAction *a = m_actions.value(
                    QStringLiteral("Format ▸ Graphic Style ▸ %1 ▸ %2").arg(category, s.name));
            if (!a)
                continue;
            a->disconnect();
            const Style style = s;
            connect(a, &QAction::triggered, this, [this, style] {
                if (m_editor->selection().isEmpty()) {
                    setHint(tr("%1 — select an object first").arg(style.name));
                    return;
                }
                m_editor->applyStyle(style);
                setHint(tr("Applied \"%1\" — Detach Style drops the name and keeps the look")
                                .arg(style.name));
            });
        }
    }
    if (QAction *a = m_actions.value(
                QStringLiteral("Format ▸ Graphic Style ▸ Add Style from Selection…"))) {
        a->disconnect();
        connect(a, &QAction::triggered, this, [this] {
            if (!m_editor->firstSelected()) {
                setHint(tr("Add Style from Selection — select an object first"));
                return;
            }
            bool ok = false;
            const QString name = QInputDialog::getText(
                    this, tr("Add Style from Selection"), tr("Style name:"), QLineEdit::Normal,
                    tr("My Style %1").arg(m_editor->doc().styles.size() + 1), &ok);
            if (!ok || name.trimmed().isEmpty())
                return;
            m_editor->addStyleFromSelection(name.trimmed());
            setHint(tr("\"%1\" is in My Styles, and travels with the document")
                            .arg(name.trimmed()));
            m_panels->sync();
        });
    }
    if (QAction *a = m_actions.value(QStringLiteral("Format ▸ Graphic Style ▸ Detach Style"))) {
        a->disconnect();
        connect(a, &QAction::triggered, this, [this] {
            m_editor->detachStyle();
            setHint(tr("Detached — the appearance is unchanged, the style link is gone"));
        });
    }

    wireDockMenus();
    // Needs the action table, so it cannot go where rebuildRecentMenu() goes:
    // File ▸ Restore Last Session is a plain item built from the spec, not a
    // menu handle the builder hands back.
    updateSessionAction();
}

// ------------------------------------------------- the dock's View items ---

void MainWindow::wireDockMenus()
{
    // View ▸ Studio ▸ (one item per panel). A tick is "this panel is in the
    // dock" — floating counts, because a floating panel has not been closed —
    // and unticking is §11.1's Closed.
    for (const QString &panel : m_studio->panelNames()) {
        QAction *a = m_actions.value(QStringLiteral("View ▸ Studio ▸ %1").arg(panel));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::triggered, this, [this, panel](bool on) {
            if (on) {
                m_studio->dockPanel(panel);
                m_studio->showPanel(panel);
                setHint(tr("%1 — in the Studio").arg(panel));
            } else {
                m_studio->closePanel(panel);
                setHint(tr("%1 — closed; View ▸ Studio brings it back").arg(panel));
            }
        });
    }
    connect(m_studio, &StudioDock::panelsChanged, this, [this] { syncStudioMenu(); });

    // View ▸ Toolbars ▸ — §§4, 6 and 7's three regions, which §11.5 counts as
    // part of a workspace.
    for (auto it = m_toolbarRegions.cbegin(); it != m_toolbarRegions.cend(); ++it) {
        QAction *a = m_actions.value(QStringLiteral("View ▸ Toolbars ▸ %1").arg(it.key()));
        if (!a)
            continue;
        a->disconnect();
        a->setCheckable(true);
        a->setChecked(true);
        QWidget *region = it.value();
        const QString label = it.key();
        connect(a, &QAction::toggled, this, [this, region, label](bool on) {
            // A floated Drawing toolbar is inside its float, and hiding the
            // column within it would leave an empty palette on the canvas.
            // The float is the region while there is one (JAN-269).
            QWidget *target = label == QLatin1String("Drawing") && m_toolColumnFloat
                    ? static_cast<QWidget *>(m_toolColumnFloat)
                    : region;
            target->setVisible(on);
            setHint(QStringLiteral("%1 toolbar — %2")
                            .arg(label, on ? QStringLiteral("shown")
                                           : QStringLiteral("hidden")));
        });
    }

    if (QAction *a = m_actions.value(QStringLiteral("View ▸ Bottom Dock"))) {
        a->disconnect();
        a->setCheckable(true);
        a->setChecked(!m_bottom->isCollapsed());
        connect(a, &QAction::toggled, this, [this](bool on) {
            m_bottom->setCollapsed(!on);
            // Drawing mode has no timeline-shaped panel to show (§10.1), so
            // the dock may decline to open; the tick has to say what happened.
            if (QAction *self = m_actions.value(QStringLiteral("View ▸ Bottom Dock"))) {
                QSignalBlocker quiet(self);
                self->setChecked(!m_bottom->isCollapsed());
            }
            setHint(m_bottom->isCollapsed()
                            ? tr("Bottom dock — collapsed")
                            : tr("Bottom dock — open"));
        });
    }

    if (QAction *a = m_actions.value(QStringLiteral("View ▸ Full Screen"))) {
        a->disconnect();
        a->setCheckable(true);
        // F11 is in the shortcut map like every other key (§3.1); nothing is
        // set here, or the map could not move it.
        connect(a, &QAction::toggled, this, [this](bool on) {
            if (on)
                showFullScreen();
            else
                showNormal();
        });
    }

    // §11.3's F4. The chevron on the splitter handle is the other way in.
    //
    // The sequence comes from the map in applyShortcuts(), so this is built
    // empty — an empty QShortcut is inert, which is also what the map leaves
    // behind when somebody clears the row.
    auto *collapseDock = new QShortcut(this);
    m_keyShortcuts.insert(QStringLiteral("Window: Collapse Studio"), collapseDock);
    // A floating panel is a window of its own (§11.1), and it is still this
    // application's chrome — F4 has to fold the dock while one has the focus.
    collapseDock->setContext(Qt::ApplicationShortcut);
    connect(collapseDock, &QShortcut::activated, this, [this] {
        m_studio->setCollapsed(!m_studio->isCollapsed());
        setHint(m_studio->isCollapsed() ? tr("Studio — collapsed to its rail")
                                        : tr("Studio — open"));
    });
}

void MainWindow::syncStudioMenu()
{
    for (const QString &panel : m_studio->panelNames()) {
        QAction *a = m_actions.value(QStringLiteral("View ▸ Studio ▸ %1").arg(panel));
        if (!a)
            continue;
        QSignalBlocker quiet(a);
        a->setChecked(m_studio->panelState(panel) != StudioDock::State::Closed);
    }
}

// ------------------------------------------------ saved layouts (§11.5) ---

void MainWindow::rebuildWorkspaceMenu()
{
    if (!m_workspaceMenu)
        return;
    // The actions are registered by path, so the ones this is replacing have
    // to go from the lookup as well or a stale pointer survives the rebuild.
    for (const QString &path : m_actions.keys()) {
        if (path.startsWith(QStringLiteral("View ▸ Workspace ▸ ")))
            m_actions.remove(path);
    }
    m_workspaceMenu->clear();

    for (const QString &name : Workspace::names(m_workspaces)) {
        QAction *a = m_workspaceMenu->addAction(name);
        a->setCheckable(true);
        a->setChecked(name == m_workspaceName);
        // A layout name is content — the user's own saved ones are in here too
        // — so the hint is composed from what picking it does, the same way
        // the Studio panels and the style library are done.
        if (Workspace::builtIns().contains(name)) {
            a->setStatusTip(tr("A built-in layout — saving over it makes a copy"));
            a->setToolTip(tr("Lay the panels and toolbars out for %1 work; saving over this "
                             "built-in layout makes a copy")
                                  .arg(name.toLower()));
        } else {
            a->setToolTip(tr("Go back to the panel and toolbar layout you saved as %1").arg(name));
        }
        connect(a, &QAction::triggered, this, [this, name] { applyWorkspace(name); });
        m_actions.insert(QStringLiteral("View ▸ Workspace ▸ %1").arg(name), a);
    }
    m_workspaceMenu->addSeparator();

    QAction *save = m_workspaceMenu->addAction(tr("Save Current…"));
    save->setToolTip(Controls::menuHint(QStringLiteral("View ▸ Workspace ▸ Save Current…"),
                                        QStringLiteral("Save Current…")));
    connect(save, &QAction::triggered, this, [this] { saveWorkspace(QString()); });
    m_actions.insert(QStringLiteral("View ▸ Workspace ▸ Save Current…"), save);

    QAction *manage = m_workspaceMenu->addAction(tr("Manage…"));
    manage->setToolTip(Controls::menuHint(QStringLiteral("View ▸ Workspace ▸ Manage…"),
                                          QStringLiteral("Manage…")));
    connect(manage, &QAction::triggered, this, [this] { openManageWorkspaces(); });
    m_actions.insert(QStringLiteral("View ▸ Workspace ▸ Manage…"), manage);
}

QJsonObject MainWindow::currentLayout() const
{
    QJsonObject out;
    out.insert(QStringLiteral("dock"), m_studio->saveLayout());
    out.insert(QStringLiteral("bottom"), m_bottom->saveLayout());
    QJsonObject toolbars;
    for (auto it = m_toolbarRegions.cbegin(); it != m_toolbarRegions.cend(); ++it)
        toolbars.insert(it.key(), it.value()->isVisible());
    if (QAction *a = m_actions.value(QStringLiteral("View ▸ Hint Bar")))
        toolbars.insert(QStringLiteral("Hint Bar"), a->isChecked());
    out.insert(QStringLiteral("toolbars"), toolbars);

    // §11.5 for the Drawing toolbar: whether it is floating, and where. In the
    // drawing area's coordinates, like the dock's floats (JAN-269).
    QJsonObject tools;
    tools.insert(QStringLiteral("floating"), m_toolColumnFloat != nullptr);
    if (m_toolColumnFloat) {
        const QRect r = m_toolColumnFloat->floatGeometry();
        tools.insert(QStringLiteral("x"), r.x());
        tools.insert(QStringLiteral("y"), r.y());
        tools.insert(QStringLiteral("w"), r.width());
        tools.insert(QStringLiteral("h"), r.height());
    }
    out.insert(QStringLiteral("toolColumn"), tools);
    return out;
}

void MainWindow::applyLayout(const QJsonObject &layout)
{
    if (layout.isEmpty())
        return;

    // The Drawing toolbar's own region first, because the tick below switches
    // the *float* when there is one — so the float has to exist by then. A
    // layout that says nothing about it means docked, which is §2.2's default
    // and what makes a read-only built-in a reset (JAN-269).
    const QJsonObject tools = layout.value(QStringLiteral("toolColumn")).toObject();
    if (tools.value(QStringLiteral("floating")).toBool(false)) {
        if (!m_toolColumnFloat)
            floatToolColumn(m_canvasArea->mapToGlobal(QPoint(0, 0)));
        const QSize least = toolColumnFloatSize();
        m_toolColumnFloat->setFloatGeometry(
                QRect(tools.value(QStringLiteral("x")).toInt(),
                      tools.value(QStringLiteral("y")).toInt(),
                      qMax(least.width(), tools.value(QStringLiteral("w")).toInt()),
                      qMax(140, tools.value(QStringLiteral("h")).toInt())));
    } else {
        dockToolColumn();
    }

    const QJsonObject toolbars = layout.value(QStringLiteral("toolbars")).toObject();
    for (auto it = toolbars.constBegin(); it != toolbars.constEnd(); ++it) {
        // Through the menu action, not the widget: the tick and the region are
        // one switch, and setting the widget behind the tick's back is how they
        // come to disagree.
        if (QAction *a = m_actions.value(QStringLiteral("View ▸ Toolbars ▸ %1").arg(it.key())))
            a->setChecked(it.value().toBool(true));
        else if (it.key() == QLatin1String("Hint Bar")) {
            if (QAction *a = m_actions.value(QStringLiteral("View ▸ Hint Bar")))
                a->setChecked(it.value().toBool(true));
        }
    }
    m_bottom->restoreLayout(layout.value(QStringLiteral("bottom")).toObject());
    if (QAction *a = m_actions.value(QStringLiteral("View ▸ Bottom Dock"))) {
        QSignalBlocker quiet(a);
        a->setChecked(!m_bottom->isCollapsed());
    }
    m_studio->restoreLayout(layout.value(QStringLiteral("dock")).toObject());
    syncStudioMenu();
}

bool MainWindow::restoreWindowGeometry()
{
    if (m_workspaces.geometry.isEmpty())
        return false;
    if (restoreGeometry(m_workspaces.geometry))
        return true;
    m_workspaces.geometry.clear();
    return false;
}

bool MainWindow::applyWorkspace(const QString &name)
{
    const QJsonObject layout = Workspace::layoutFor(name, m_workspaces);
    if (layout.isEmpty()) {
        setHint(tr("%1 — no such workspace").arg(name));
        return false;
    }
    m_workspaceName = name;
    applyLayout(layout);
    rebuildWorkspaceMenu();
    setHint(tr("Workspace — %1").arg(name));
    return true;
}

QString MainWindow::saveWorkspace(const QString &name)
{
    QString wanted = name;
    if (wanted.isEmpty()) {
        wanted = textChooser(tr("Save Workspace"), tr("Workspace name:"),
                             Workspace::nameForSaving(m_workspaceName, m_workspaces));
        if (wanted.isEmpty())
            return {};
    }
    // §11.5: a built-in is read-only, so saving over one is a copy rather than
    // a refusal — the layout is already on screen and the person asked for it.
    const QString under = Workspace::nameForSaving(wanted, m_workspaces);
    const QJsonObject layout = currentLayout();
    m_workspaces.saved.insert(under, layout);
    m_workspaceName = under;
    m_workspaces.currentName = under;
    m_workspaces.current = layout;
    Workspace::save(m_workspaces, Workspace::path());
    rebuildWorkspaceMenu();
    setHint(under == wanted ? tr("Workspace \"%1\" saved").arg(under)
                            : tr("\"%1\" is built in, so this is \"%2\"").arg(wanted, under));
    return under;
}

bool MainWindow::openManageWorkspaces()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("manageWorkspaces"));
    dialog.setWindowTitle(tr("Manage Workspaces"));
    auto *v = new QVBoxLayout(&dialog);

    auto *list = new QListWidget(&dialog);
    list->setObjectName(QStringLiteral("workspaceList"));
    const auto fill = [this, list] {
        list->clear();
        for (const QString &name : Workspace::names(m_workspaces)) {
            const bool builtIn = Workspace::builtIns().contains(name);
            auto *row = new QListWidgetItem(
                    builtIn ? tr("%1 — built in").arg(name) : name, list);
            row->setData(Qt::UserRole, name);
        }
    };
    fill();
    v->addWidget(list);

    auto *row = new QHBoxLayout;
    auto *apply = new QPushButton(tr("Apply"), &dialog);
    auto *remove = new QPushButton(tr("Delete"), &dialog);
    row->addWidget(apply);
    row->addWidget(remove);
    row->addStretch();
    v->addLayout(row);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(buttons);

    const auto selected = [list] {
        QListWidgetItem *item = list->currentItem();
        return item ? item->data(Qt::UserRole).toString() : QString();
    };
    connect(apply, &QPushButton::clicked, &dialog, [this, selected] {
        const QString name = selected();
        if (!name.isEmpty())
            applyWorkspace(name);
    });
    connect(remove, &QPushButton::clicked, &dialog, [this, selected, fill] {
        const QString name = selected();
        // A built-in cannot be deleted — it is not in the file to delete.
        if (name.isEmpty() || Workspace::builtIns().contains(name)) {
            setHint(tr("%1 is built in and cannot be deleted").arg(name));
            return;
        }
        m_workspaces.saved.remove(name);
        if (m_workspaceName == name)
            m_workspaceName = QStringLiteral("Default");
        Workspace::save(m_workspaces, Workspace::path());
        rebuildWorkspaceMenu();
        fill();
        setHint(tr("Workspace \"%1\" deleted").arg(name));
    });

    return studioRunner(&dialog);
}

// ------------------------------------------------------- standard toolbar ---

QWidget *MainWindow::buildStandardToolbar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("standardToolbar"));
    bar->setFixedHeight(tk("region-toolbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    l->setSpacing(tk("sp-1"));

    for (const UiSpec::Control &c : UiSpec::standardToolbar()) {
        if (c.isSeparator) {
            l->addWidget(Controls::contextSeparator(bar));
            continue;
        }
        QWidget *w = Controls::makeContext(c, bar);
        // The spec's own `Shortcut` cell is the arrow's menu as often as it is
        // a key — item 6 reads "arrow: Picture / Animation / Video / Selection"
        // — so it is the label alone here; applyShortcuts() appends the key
        // that is actually bound to the item behind the button.
        w->setToolTip(c.label);
        m_standardControls.insert(c.label, w);
        l->addWidget(w);
    }
    l->addStretch();
    return bar;
}

const QVector<QPair<const char *, const char *>> &MainWindow::standardToolbarMenuPaths()
{
    // Every button on §4's bar except Overlays is a second way to reach a menu
    // item, so it is wired to the item rather than to a copy of its code: one
    // behaviour, one place, and the button inherits the item's enabled state
    // for free.
    //
    // It is also the only thing in the tree that says *which* item a §4 row's
    // `Shortcut` cell is a claim about, which is why this is a named function
    // and not a local: `tools/check-shortcut-parity.mjs` reads it, and that is
    // what caught items 12 and 13 claiming `Ctrl+Shift+]` and `Ctrl+Shift+[`
    // while the menu bound `Ctrl+Shift+Up` and `Ctrl+Shift+Down`.
    static const QVector<QPair<const char *, const char *>> toMenu = {
        {"New", "File ▸ New ▸ Drawing"},
        {"Open", "File ▸ Open…"},
        {"Save", "File ▸ Save"},
        {"Print", "File ▸ Print…"},
        {"Publish PDF", "File ▸ Publish PDF…"},
        {"Export", "File ▸ Export ▸ Picture…"},
        {"Cut", "Edit ▸ Cut"},
        {"Copy", "Edit ▸ Copy"},
        {"Paste", "Edit ▸ Paste"},
        {"Undo", "Edit ▸ Undo"},
        {"Redo", "Edit ▸ Redo"},
        {"Bring to Front", "Arrange ▸ Bring to Front"},
        {"Send to Back", "Arrange ▸ Send to Back"},
        {"Rotate Left 90°", "Arrange ▸ Rotate ▸ 90° left"},
        {"Rotate Right 90°", "Arrange ▸ Rotate ▸ 90° right"},
        {"Group", "Arrange ▸ Group"},
        {"Ungroup", "Arrange ▸ Ungroup"},
        {"Options", "Tools ▸ Options…"},
    };
    return toMenu;
}

void MainWindow::wireStandardToolbar()
{
    for (const auto &pair : standardToolbarMenuPaths()) {
        QWidget *host = m_standardControls.value(QString::fromUtf8(pair.first));
        QAction *action = m_actions.value(QString::fromUtf8(pair.second));
        if (!host || !action)
            continue;
        // A `split` with no items of its own is a plain button (JAN-979), so
        // its click is the command, as every other button's is.
        QAbstractButton *b = host->findChild<QAbstractButton *>();
        if (!b && !(b = qobject_cast<QAbstractButton *>(host)))
            continue;
        connect(b, &QAbstractButton::clicked, action, &QAction::trigger);
        b->setEnabled(action->isEnabled());
        connect(action, &QAction::changed, b, [b, action] { b->setEnabled(action->isEnabled()); });
    }

    // §4 item 18 is the one control on this bar that is **not** a second way
    // to reach a menu item: there is no Overlays menu to point at, because an
    // overlay is a thing on the page and not a command. So it is wired here,
    // and it is the only entry below.
    //
    // A standard-toolbar row has no Values cell, so the split was built with
    // no items; these are the two the spec's notes column names. A click opens
    // them (JAN-979), and the first is the checkable Export Overlay — g. 165's,
    // the one the spec calls the one people use — which is what the face's own
    // toggle was. So the face's entry is hidden rather than offered twice, and
    // the face stays checkable only to show that overlay is on
    // (syncOverlayControls).
    if (QWidget *host = m_standardControls.value(QStringLiteral("Overlays"))) {
        if (auto *b = host->findChild<QToolButton *>()) {
            b->setCheckable(true);
            Controls::setSplitMenu(b, overlaysMenu());
            Controls::splitFaceEntry(b)->setVisible(false);
        }
        syncOverlayControls();
    }
}

// ------------------------------------------------------------- the keyboard ---

void MainWindow::applyShortcuts()
{
    // One pass over the map, and the only place in the window a shortcut is
    // set. That is what makes a rebind a two-line operation — bind, then this —
    // and it is why the keyboard can be read off `Shortcuts::defaults()`
    // instead of being gathered back out of forty call sites.
    QStringList unbound;
    for (const QString &command : m_shortcuts.commands()) {
        const QKeySequence key = m_shortcuts.sequence(command);
        switch (m_shortcuts.kind(command)) {
        case Shortcuts::Kind::Menu:
            if (QAction *a = m_actions.value(command))
                a->setShortcut(key);
            else
                unbound << command;
            break;
        case Shortcuts::Kind::Tool:
        case Shortcuts::Kind::Window:
            if (QShortcut *sc = m_keyShortcuts.value(command))
                sc->setKey(key);
            else
                unbound << command;
            break;
        }
    }
    if (!unbound.isEmpty()) {
        // The parity check refuses this at build time; saying it again here is
        // for the case where the spec and the map agree and the *window* does
        // not, which no static check can see.
        qWarning("shortcut commands with nothing to bind to: %s",
                 qPrintable(unbound.join(QStringLiteral(", "))));
    }

    // §4's tips and the tool column's, read back off the binding. A tooltip
    // naming a key is a claim, and a claim copied from the spec goes stale the
    // moment somebody moves the key — which is a feature this very dialog
    // ships.
    const auto tip = [](QWidget *w, const QString &label, const QKeySequence &key) {
        if (!w)
            return;
        w->setToolTip(key.isEmpty() ? label
                                    : QStringLiteral("%1 (%2)").arg(
                                              label, key.toString(QKeySequence::NativeText)));
    };
    for (const auto &pair : standardToolbarMenuPaths()) {
        const QString label = QString::fromUtf8(pair.first);
        QAction *a = m_actions.value(QString::fromUtf8(pair.second));
        tip(m_standardControls.value(label), label, a ? a->shortcut() : QKeySequence());
    }
    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.isSeparator)
            continue;
        tip(m_toolButtons.value(slot.id), slot.label,
            m_shortcuts.sequence(QStringLiteral("Tool: %1").arg(slot.label)));
    }
}

void MainWindow::openAbout()
{
    QMessageBox box(this);
    box.setObjectName(QStringLiteral("about-box"));
    box.setWindowTitle(tr("About"));
    box.setIconPixmap(windowIcon().pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(tr("<b>%3</b><br>Version %1<br>"
                   "A native vector drawing application.<br>"
                   "Qt %2 · C++17 · no web runtime.<br><br>"
                   "The window, the menus and all 32 context toolbars are generated from "
                   "docs/UI-SPEC.md.<br>"
                   "%4 bundled typefaces, all open-licence — see "
                   "assets/fonts/README.txt.<br><br>"
                   "<a href=\"%5\">This application's page</a> · "
                   "<a href=\"%6\">Buy Me a Coffee ☕</a>")
                        .arg(QString::fromLatin1(App::kVersion), QLatin1String(qVersion()),
                             QString::fromUtf8(App::kName))
                        .arg(Fonts::bundledFamilies().size())
                        .arg(QString::fromLatin1(Help::kAppPageUrl),
                             QString::fromLatin1(Help::kCoffeeUrl)));
    box.setStandardButtons(QMessageBox::Close);
    // QMessageBox opens its own links with QDesktopServices. Taken off it, and
    // handed to the same opener as the Help menu's coffee item.
    if (auto *label = box.findChild<QLabel *>(QStringLiteral("qt_msgbox_label"))) {
        label->setOpenExternalLinks(false);
        connect(label, &QLabel::linkActivated, &box, [this, &box](const QString &url) {
            if (urlOpener && urlOpener(url)) {
                setHint(tr("%1 is opening in your browser").arg(url));
                return;
            }
            setHint(tr("Could not open %1 — no browser answered").arg(url));
            QMessageBox failed(&box);
            failed.setObjectName(QStringLiteral("about-link-failed"));
            failed.setWindowTitle(tr("Could not open the link"));
            failed.setIcon(QMessageBox::Warning);
            failed.setTextFormat(Qt::PlainText);
            failed.setText(tr("No browser answered. Copy the address into one:\n\n%1").arg(url));
            failed.setTextInteractionFlags(Qt::TextSelectableByMouse);
            failed.setStandardButtons(QMessageBox::Close);
            studioRunner(&failed);
        });
    }
    studioRunner(&box);
}

void MainWindow::openShortcutsDialog()
{
    ShortcutsDialog dlg(m_shortcuts, this);
    if (!studioRunner(&dlg)) {
        // Cancel leaves the keyboard alone, including the rows that were
        // rebound inside the dialog and then reconsidered — the dialog edits
        // its own copy for exactly that reason.
        setHint(tr("Keyboard Shortcuts — nothing changed"));
        return;
    }
    m_shortcuts = dlg.map();
    const int moved = m_shortcuts.overrides().size();
    // Written before it is applied: a window that answers to a key the file
    // does not know about is a window whose keyboard changes back at the next
    // launch, and the hint below would have said otherwise.
    if (!m_shortcuts.save(Shortcuts::path())) {
        setHint(tr("Keyboard Shortcuts — %1 could not be written, so these keys last "
                   "until you close the window")
                        .arg(Shortcuts::path()));
    } else {
        setHint(moved == 0
                        ? tr("Keyboard Shortcuts — every key is back to its default")
                        : tr("Keyboard Shortcuts — %n key(s) moved from the default", nullptr,
                             moved));
    }
    applyShortcuts();
}

// ----------------------------------------------------------- tool  column ---

QWidget *MainWindow::buildToolColumn()
{
    auto *col = new QWidget(this);
    col->setObjectName(QStringLiteral("toolColumn"));
    col->setFixedWidth(tk("region-toolcol"));
    auto *l = new QVBoxLayout(col);
    l->setContentsMargins(0, tk("sp-2"), 0, tk("sp-2"));
    l->setSpacing(0);

    // The handle a docked toolbar is picked up by. §11.1's floats have a title
    // bar to drag; a toolbar at the edge of the window has nothing, and Jan
    // asked for the left side to come off as well as the right (JAN-269). It
    // goes away while the toolbar is floating, because then the float's own
    // title bar is the handle.
    m_toolColumnGrip = new QWidget(col);
    m_toolColumnGrip->setObjectName(QStringLiteral("toolColumnGrip"));
    m_toolColumnGrip->setFixedHeight(tk("sp-4"));
    m_toolColumnGrip->setCursor(Qt::SizeAllCursor);
    m_toolColumnGrip->setToolTip(tr("Drag to float the Drawing toolbar"));
    m_toolColumnGrip->installEventFilter(this);
    l->addWidget(m_toolColumnGrip);

    const int side = tk("btn");

    for (const UiSpec::ToolSlot &slot : UiSpec::drawingToolbar()) {
        if (slot.isSeparator) {
            auto *gap = new QWidget(col);
            gap->setFixedHeight(7);
            auto *gl = new QVBoxLayout(gap);
            gl->setContentsMargins(tk("sp-2"), 3, tk("sp-2"), 3);
            gl->addWidget(Controls::separator(Qt::Horizontal, gap));
            l->addWidget(gap, 0, Qt::AlignHCenter);
            continue;
        }

        // A flyout slot shows the icon of its current member (§5.3); the slot's
        // own id usually has no icon of its own.
        const QString ownIcon = QStringLiteral("tool-%1").arg(slot.id);
        QString iconId = Icons::exists(ownIcon) ? ownIcon : QString();
        QString current = slot.id;
        if (iconId.isEmpty() && !slot.members.isEmpty()) {
            for (const UiSpec::ToolMember &m : slot.members) {
                const QString candidate = memberIcon(m.id);
                if (!candidate.isEmpty()) {
                    iconId = candidate;
                    current = m.id;
                    break;
                }
            }
        }

        auto *b = new QToolButton(col);
        b->setObjectName(QStringLiteral("toolButton"));
        b->setFixedSize(side, side);
        b->setCheckable(true);
        b->setAutoRaise(false);
        b->setIconSize(QSize(tk("icon"), tk("icon")));
        if (!iconId.isEmpty()) {
            const QIcon icon = Icons::icon(iconId);
            b->setIcon(slot.flyout ? Controls::withFlyoutMarker(icon, tk("icon")) : icon);
        } else {
            b->setText(slot.label.left(2));
        }
        // The key goes on in applyShortcuts(), off the binding rather than off
        // the spec's column, so a rebound tool key cannot leave a tip naming
        // the old one.
        b->setToolTip(slot.label);

        m_toolButtons.insert(slot.id, b);
        b->setProperty("currentTool", current);


        const QString slotId = slot.id;
        connect(b, &QToolButton::clicked, this, [this, slotId] {
            selectTool(m_toolButtons.value(slotId)->property("currentTool").toString());
        });

        if (slot.flyout) {
            // The flyout is a row of icons that opens on hover (JAN-996), and
            // the slot is a plain button again whose click picks the tool it
            // shows: Jan, 23 Dec, *"the submenus should flyout on hover over
            // the icon, and not by clicking it. Also, the flyout should be a
            // row of icons, not a menu list, with hint tips... that way all the
            // flyout icons can be chosen, as well as the original one in the
            // actual iconbar"*. That replaces JAN-976's one click opening a
            // menu, which had replaced §5.2's press-and-hold. The tips are the
            // members' own hints the menu carried, under the same
            // "<slot> ▸ <member>" path, with the name first because an icon
            // does not say it. PAGEdesigner's rail is the same (ToolFlyout).
            QVector<ToolFlyout::Item> items;
            for (const UiSpec::ToolMember &m : slot.members) {
                const QString icon = memberIcon(m.id);
                items.append({m.id, m.label, icon.isEmpty() ? QIcon() : Icons::icon(icon),
                              Controls::menuHint(QStringLiteral("%1 ▸ %2").arg(slot.label, m.label),
                                                 m.label),
                              QString(), true});
                m_memberOwner.insert(m.id, slot.id);
            }
            auto *row = new ToolFlyout(slot.id, b, items, this);
            row->setCurrent(current);
            connect(row, &ToolFlyout::chosen, this, [this, slotId](const QString &memberId) {
                QToolButton *btn = m_toolButtons.value(slotId);
                btn->setProperty("currentTool", memberId);
                const QString icon = memberIcon(memberId);
                if (!icon.isEmpty())
                    btn->setIcon(Controls::withFlyoutMarker(Icons::icon(icon), tk("icon")));
                selectTool(memberId);
            });
            connect(b, &QToolButton::clicked, row, &ToolFlyout::dismiss);
            m_toolFlyouts.append(row);
        }

        // The key is the map's, not the spec's: §5.1's column is the default
        // and lives in Shortcuts::defaults(), and this is created empty for
        // applyShortcuts() to sequence. Keyed by the slot's *label*, because
        // that is what §3.1's sibling table and the dialog's rows are keyed by.
        {
            auto *sc = new QShortcut(this);
            m_keyShortcuts.insert(QStringLiteral("Tool: %1").arg(slot.label), sc);
            connect(sc, &QShortcut::activated, this, [this, slotId] {
                selectTool(m_toolButtons.value(slotId)->property("currentTool").toString());
            });
        }

        l->addWidget(b, 0, Qt::AlignHCenter);
        m_memberOwner.insert(slot.id, slot.id);
    }

    l->addStretch();
    return col;
}

// ------------------------------------------------- the floating toolbar ---

QSize MainWindow::toolColumnFloatSize() const
{
    // Wide enough for the title bar's own Dock and Close buttons: a float that
    // cannot draw its own chrome cannot be docked again from it. The column is
    // 34px, so the chrome is what decides, and the result is a narrow palette
    // with the tools centred in it.
    const int chrome = tk("sp-3") + 3 * tk("sp-1") + 2 * tk("btn-sm") + 2;
    const int wide = qMax(tk("region-toolcol") + 2, chrome);
    const int tall = tk("region-panelhdr") + m_toolColumn->sizeHint().height() + 2;
    return QSize(wide, qBound(140, tall, qMax(140, m_canvasArea->height() - 2 * tk("sp-5"))));
}

bool MainWindow::overToolColumnSlot(const QPoint &globalPos) const
{
    // Docked, the slot is the column itself. Floating, the column is gone from
    // the row and the drawing area has taken its place, so the slot is the
    // drawing area's own left edge — which is exactly where it will go back.
    const QWidget *anchor = m_toolColumnFloat ? m_canvasArea : m_toolColumn;
    if (!anchor)
        return false;
    const QPoint at = anchor->mapFromGlobal(globalPos);
    return at.y() >= 0 && at.y() < anchor->height() && at.x() >= -tk("sp-5")
            && at.x() < tk("region-toolcol") + tk("sp-6");
}

QRect MainWindow::toolColumnDropAt(const QPoint &globalPos) const
{
    if (overToolColumnSlot(globalPos)) {
        // The strip it would occupy, full height, at the left edge of the row.
        return QRect(0, 0, tk("region-toolcol"), m_middle->height());
    }
    const QSize want = toolColumnFloatSize();
    QRect box(QPoint(), want);
    box.moveTo(m_middle->mapFromGlobal(globalPos)
               - QPoint(want.width() / 2, tk("region-panelhdr") / 2));
    return box;
}

void MainWindow::showToolColumnDrop(const QRect &where)
{
    if (where.isNull()) {
        if (m_toolColumnDrop)
            m_toolColumnDrop->hide();
        return;
    }
    if (!m_toolColumnDrop) {
        // §11.2's wash and outline, the same one the dock draws, and for the
        // same reason: an indicator in the chrome says what the layout will
        // do, where a ghost picture of the toolbar says only where the mouse
        // is. Parented to the middle row, which is the one widget that covers
        // both the slot and the canvas.
        m_toolColumnDrop = new QWidget(m_middle);
        m_toolColumnDrop->setObjectName(QStringLiteral("dropZone"));
        m_toolColumnDrop->setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    m_toolColumnDrop->setGeometry(where);
    m_toolColumnDrop->show();
    m_toolColumnDrop->raise();
}

void MainWindow::floatToolColumn(const QPoint &globalPos)
{
    if (m_toolColumnFloat || !m_toolColumn)
        return;

    m_middleRow->removeWidget(m_toolColumn);
    if (m_toolColumnEdge)
        m_toolColumnEdge->hide();
    if (m_toolColumnGrip)
        m_toolColumnGrip->hide(); // the float's title bar is the handle now
    // Inside the float the column takes the whole width, so §5's buttons
    // centre in the palette instead of hugging a 34px edge. Docked it is a
    // fixed region again (§2.2), which is what dockToolColumn puts back.
    m_toolColumn->setMinimumWidth(tk("region-toolcol"));
    m_toolColumn->setMaximumWidth(QWIDGETSIZE_MAX);

    m_toolColumnFloat = new FloatingPanel(tr("Drawing"), m_toolColumn, m_canvasArea);
    // The palette is as wide as its own Dock and Close buttons and no wider,
    // so there is no room for a name — and two letters of one is worse than
    // none. The bar says what it is where there is room to say it.
    m_toolColumnFloat->setTitleText(QString());
    m_toolColumnFloat->titleBar()->setToolTip(
            tr("Drawing toolbar — drag to move it, or back to the left edge to dock it"));
    m_toolColumnFloat->onDock = [this] { dockToolColumn(); };
    // Close is the View ▸ Toolbars ▸ tick, not a second way to hide the same
    // region: two switches for one thing is how they come to disagree.
    m_toolColumnFloat->onClose = [this] {
        if (QAction *a = m_actions.value(QStringLiteral("View ▸ Toolbars ▸ Drawing")))
            a->setChecked(false);
    };
    m_toolColumnFloat->onDragMove = [this](QPoint at, Qt::KeyboardModifiers) {
        showToolColumnDrop(overToolColumnSlot(at) ? toolColumnDropAt(at) : QRect());
    };
    m_toolColumnFloat->onDragEnd = [this](QPoint at, Qt::KeyboardModifiers) {
        showToolColumnDrop(QRect());
        if (overToolColumnSlot(at))
            dockToolColumn();
    };

    // The row has to be re-laid-out before the drawing area is asked where it
    // is: it has just grown by the column's width, and a position measured
    // against the old geometry drops the float 38px from where the pointer is.
    m_middleRow->activate();
    const QSize want = toolColumnFloatSize();
    m_toolColumnFloat->setMinimumSize(want.width(), 140);
    m_toolColumnFloat->setFloatGeometry(
            QRect(m_canvasArea->mapFromGlobal(globalPos)
                          - QPoint(want.width() / 2, tk("region-panelhdr") / 2),
                  want));
    m_toolColumnFloat->show();
    m_toolColumnFloat->raise();
    setHint(tr("Drawing toolbar — floating. Drag its title bar back to the left edge to dock it"));
}

void MainWindow::dockToolColumn()
{
    if (!m_toolColumnFloat)
        return;
    FloatingPanel *gone = m_toolColumnFloat;
    m_toolColumnFloat = nullptr;
    showToolColumnDrop(QRect());

    // Back into the row, which reparents it out of the float — so this has to
    // happen before the float is destroyed, or the toolbar goes with it.
    m_toolColumn->setFixedWidth(tk("region-toolcol"));
    m_middleRow->insertWidget(0, m_toolColumn);
    m_toolColumn->show();
    if (m_toolColumnEdge) {
        m_middleRow->insertWidget(1, m_toolColumnEdge);
        m_toolColumnEdge->show();
    }
    if (m_toolColumnGrip)
        m_toolColumnGrip->show();

    gone->hide();
    gone->deleteLater();
    setHint(tr("Drawing toolbar — docked at the left edge"));
}

HowTo::Place MainWindow::howToPlaceAt(QWidget *widget, const QPoint &global) const
{
    // This window's, menus and flyouts included — they are windows of their
    // own, so the walk is up parents and not QWidget::isAncestorOf.
    bool ours = false;
    for (QWidget *w = widget; w && !ours; w = w->parentWidget())
        ours = w == this;
    if (!ours)
        return {};

    if (auto *menu = qobject_cast<QMenu *>(widget)) {
        QAction *a = menu->actionAt(menu->mapFromGlobal(global));
        if (!a || a->menu() || a->isSeparator())
            return {};
        const QString path = m_actions.key(a);
        return path.isEmpty() ? HowTo::Place() : HowTo::placeForCommand(path);
    }
    if (auto *bar = qobject_cast<QMenuBar *>(widget)) {
        QAction *a = bar->actionAt(bar->mapFromGlobal(global));
        if (!a || !a->menu())
            return {};
        return {HowTo::topicForMenu(a->text().remove(QLatin1Char('&'))), -1};
    }
    for (QWidget *w = widget; w; w = w->parentWidget()) {
        if (w == m_canvas)
            return {};
        const QString name = w->objectName();
        if (name.startsWith(QLatin1String("flyout-item:"))) {
            QString slot;
            for (QWidget *up = w->parentWidget(); up && slot.isEmpty(); up = up->parentWidget()) {
                if (up->objectName().startsWith(QLatin1String("flyout:")))
                    slot = up->objectName().section(QLatin1Char(':'), 1);
            }
            return HowTo::placeForTool(name.section(QLatin1Char(':'), 1), slot);
        }
        if (auto *b = qobject_cast<QToolButton *>(w)) {
            const QString slot = m_toolButtons.key(b);
            if (!slot.isEmpty())
                return HowTo::placeForTool(b->property("currentTool").toString(), slot);
        }
        if (auto *tabs = qobject_cast<QTabBar *>(w)) {
            const int at = tabs->tabAt(tabs->mapFromGlobal(global));
            const QString panel = at >= 0 ? tabs->tabText(at) : QString();
            // Opening How-To itself is not a question about How-To.
            if (!UiSpec::panel(panel) || panel == QLatin1String("How-To"))
                return {};
            return HowTo::placeForPanel(panel);
        }
        const QString panel = w->property("howToPanel").toString();
        if (!panel.isEmpty()) {
            // Nor is a click in How-To's own body.
            if (panel == QLatin1String("How-To"))
                return {};
            return HowTo::placeForPanel(panel);
        }
    }
    return {};
}

bool MainWindow::eventFilter(QObject *watched, QEvent *e)
{
    // The drawing area resizing is what moves a float that was inside it
    // outside — §11.4's splitter, the dock folding to its rail, or the first
    // real layout pass at launch. The dock re-clamps its own; this one is ours.
    if (watched == m_canvasArea && e->type() == QEvent::Resize && m_toolColumnFloat)
        m_toolColumnFloat->reclamp();

    if (watched == m_toolColumnGrip && !m_toolColumnFloat) {
        auto *me = static_cast<QMouseEvent *>(e);
        switch (e->type()) {
        case QEvent::MouseButtonPress:
            if (me->button() == Qt::LeftButton) {
                m_gripState = Grip::Armed;
                m_gripPress = me->globalPosition().toPoint();
                return true;
            }
            break;
        case QEvent::MouseMove: {
            if (m_gripState == Grip::None)
                break;
            const QPoint at = me->globalPosition().toPoint();
            if (m_gripState == Grip::Armed) {
                // Armed, not dragging: a click on the grip must not tear the
                // toolbar off, so it waits for the same travel §11.2 does.
                if ((at - m_gripPress).manhattanLength() < QApplication::startDragDistance())
                    return true;
                m_gripState = Grip::Dragging;
            }
            showToolColumnDrop(toolColumnDropAt(at));
            return true;
        }
        case QEvent::MouseButtonRelease: {
            const bool dragged = m_gripState == Grip::Dragging;
            m_gripState = Grip::None;
            showToolColumnDrop(QRect());
            // On the release, not on the threshold: the column is reparented
            // here, and reparenting a widget the mouse is grabbed on ends the
            // grab — the toolbar would pop out and then stop following the
            // pointer. §11.2's tab drag floats on the release for the same
            // reason, so this is also the gesture people already have.
            const QPoint at = me->globalPosition().toPoint();
            if (dragged && !overToolColumnSlot(at))
                floatToolColumn(at);
            return true;
        }
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, e);
}

// ------------------------------------------------------------ canvas area ---

QWidget *MainWindow::buildCanvasArea()
{
    auto *area = new QWidget(this);
    area->setObjectName(QStringLiteral("canvasArea"));
    auto *grid = new QGridLayout(area);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);

    m_rulerCorner = new RulerCorner(area);
    m_rulerCorner->setFixedSize(tk("region-ruler"), tk("region-ruler"));

    m_hRuler = new Ruler(Qt::Horizontal, area);
    m_vRuler = new Ruler(Qt::Vertical, area);
    m_canvas = new CanvasView(m_editor, area);

    // §12.1's three gestures on the ruler furniture. The rulers report in
    // global coordinates and know nothing about the canvas; the conversion is
    // here, which is the same seam onPointerMoved already uses in the other
    // direction.
    m_hRuler->onGuideDrag = [this](QPoint at, Qt::KeyboardModifiers m, bool done) {
        pullGuide(false, at, m, done);
    };
    m_vRuler->onGuideDrag = [this](QPoint at, Qt::KeyboardModifiers m, bool done) {
        pullGuide(true, at, m, done);
    };
    const auto rulerContext = [this](QPoint at) {
        m_rulerMenuAt = at;
        rulerMenu()->popup(at);
    };
    m_hRuler->onContextMenu = rulerContext;
    m_vRuler->onContextMenu = rulerContext;
    m_rulerCorner->onDrag = [this](QPoint step) {
        // The origin follows the pointer: drag the box out onto the page and
        // the zero mark goes where you took it.
        const qreal zoom = m_canvas->zoom();
        if (zoom > 0)
            setRulerOrigin(m_rulerOrigin + QPointF(step) / zoom);
    };
    m_rulerCorner->onReset = [this] { resetRulerOrigin(); };

    grid->addWidget(m_rulerCorner, 0, 0);
    grid->addWidget(m_hRuler, 0, 1);
    grid->addWidget(m_vRuler, 1, 0);
    grid->addWidget(m_canvas, 1, 1);
    grid->setRowStretch(1, 1);
    grid->setColumnStretch(1, 1);

    m_canvas->onResized = [this] { syncRulers(); };
    m_canvas->onHint = [this](const QString &text) { setHint(text); };
    // §8's Export and §9's: the dialog belongs to the window, and this is the
    // same `Export ▸ Picture…` the menu runs — which already opens on the
    // overlay's region, so the row adds a path and not a second behaviour.
    m_canvas->onExportOverlay = [this] { exportPicture(); };
    // §7.23 #1: the object bar's Replicate and Spacing buttons and the two
    // rows' Mode radio are one switch, so whichever is pressed the others have
    // to follow.
    m_canvas->onReplicateModeChanged = [this] { syncReplicateRow(); };
    // An overlay becoming the selected thing swaps the §8 row, and the
    // editor's own selectionChanged cannot say so: the overlay is not in the
    // editor's selection (CanvasView::overlaySelected).
    connect(m_canvas, &CanvasView::overlaySelectionChanged, this, [this] {
        const QString overlay = overlayForSelection();
        if (overlay != m_overlay) {
            m_overlay = overlay;
            rebuildContextToolbar(m_tool);
        }
    });
    m_canvas->onPointerMoved = [this](QPoint pos) {
        syncRulers();
        if (pos.x() < 0) {
            m_hRuler->setCursor(-1);
            m_vRuler->setCursor(-1);
            m_pointer->setText(QStringLiteral("—, —"));
            return;
        }
        m_hRuler->setCursor(pos.x());
        m_vRuler->setCursor(pos.y());

        const Document &d = m_editor->doc();
        const Geom::Unit u = d.units;
        const QPointF doc = m_canvas->viewport().screenToDoc(QPointF(pos));
        const int dp = Geom::unitPrecision(u);
        // Measured from the ruler origin, because the readout and the ruler
        // numerals are one thing: a cursor saying 40mm beside a ruler whose
        // 40 is somewhere else is worse than either on its own. An object's
        // own X/Y stay page-relative — that is what a stored coordinate is.
        m_pointer->setText(QStringLiteral("%1, %2 %3")
                                   .arg(d.toRuler(doc.x() - m_rulerOrigin.x()), 0, 'f', dp)
                                   .arg(d.toRuler(doc.y() - m_rulerOrigin.y()), 0, 'f', dp)
                                   .arg(Geom::unitSuffix(u)));
    };
    connect(m_canvas, &CanvasView::zoomChanged, this, [this](qreal z) {
        if (m_zoomBox) {
            const QString text = QStringLiteral("%1%").arg(qRound(z * 100));
            if (m_zoomBox->currentText() != text)
                m_zoomBox->setCurrentText(text);
        }
        syncZoomSlider(z);
        syncRulers();
    });
    return area;
}

void MainWindow::syncRulers()
{
    const Document &d = m_editor->doc();
    const Page *page = d.page();
    const Viewport &vp = m_canvas->viewport();
    const Geom::Unit u = d.units;
    const qreal scale = d.drawingScale.factor();
    m_hRuler->setViewport(vp.zoom, vp.origin.x(), u, page ? page->width : 0, scale);
    m_vRuler->setViewport(vp.zoom, vp.origin.y(), u, page ? page->height : 0, scale);
    m_hRuler->setOrigin(m_rulerOrigin.x());
    m_vRuler->setOrigin(m_rulerOrigin.y());
}

// --------------------------------------------------- overlays (§4 #18) ---

QString MainWindow::overlayChoice() const
{
    const Document &d = m_editor->doc();
    if (d.exportOverlay.visible)
        return tr("Export Overlay");
    if (d.printOverlay.visible)
        return tr("Print Overlay");
    return tr("None");
}

void MainWindow::setOverlayChoice(const QString &name)
{
    // Exactly one at a time from this control, which is what a three-way drop
    // means. Both can still be on — the arrow menu's items are independent
    // toggles — and overlayChoice() then answers with the Export one, which
    // is the one the button is about.
    const bool wantExport = name == tr("Export Overlay");
    const bool wantPrint = name == tr("Print Overlay");
    m_editor->setOverlayVisible(Editor::OverlayKind::Export, wantExport);
    m_editor->setOverlayVisible(Editor::OverlayKind::Print, wantPrint);
    syncOverlayControls();
    setHint(wantExport || wantPrint
                    ? tr("%1 — drag it to aim the region, handles resize it").arg(name)
                    : tr("Overlays — off"));
}

QMenu *MainWindow::overlaysMenu()
{
    if (m_overlaysMenu)
        return m_overlaysMenu;
    m_overlaysMenu = new QMenu(this);
    m_overlaysMenu->setObjectName(QStringLiteral("overlaysMenu"));
    Controls::showHintsOnHover(m_overlaysMenu);
    struct Item
    {
        const char *label;
        Editor::OverlayKind kind;
    };
    for (const Item &it : {Item{"Export Overlay", Editor::OverlayKind::Export},
                           Item{"Print Overlay", Editor::OverlayKind::Print}}) {
        QAction *a = m_overlaysMenu->addAction(tr(it.label));
        a->setCheckable(true);
        Controls::hintMenuAction(a, QStringLiteral("Overlays ▸ %1").arg(a->text()));
        const Editor::OverlayKind kind = it.kind;
        connect(a, &QAction::triggered, this, [this, kind](bool on) {
            m_editor->setOverlayVisible(kind, on);
            syncOverlayControls();
            setHint(on ? tr("%1 — drag it to aim the region, handles resize it")
                                 .arg(kind == Editor::OverlayKind::Export ? tr("Export Overlay")
                                                                          : tr("Print Overlay"))
                       : tr("Overlay hidden — the region it was aimed at is kept"));
        });
    }
    return m_overlaysMenu;
}

void MainWindow::syncOverlayControls()
{
    const Document &d = m_editor->doc();
    if (m_overlaysMenu) {
        const QList<QAction *> items = m_overlaysMenu->actions();
        if (items.size() == 2) {
            QSignalBlocker b0(items.at(0)), b1(items.at(1));
            items.at(0)->setChecked(d.exportOverlay.visible);
            items.at(1)->setChecked(d.printOverlay.visible);
        }
    }
    // The toolbar button shows the Export Overlay, which the spec calls "the
    // one people use"; its menu reaches both.
    if (QWidget *host = m_standardControls.value(QStringLiteral("Overlays"))) {
        if (auto *b = host->findChild<QAbstractButton *>()) {
            QSignalBlocker blocked(b);
            b->setCheckable(true);
            b->setChecked(d.exportOverlay.visible);
        }
    }
    if (m_contextToolbar) {
        if (auto *drop =
                    qobject_cast<QComboBox *>(m_contextToolbar->control(QStringLiteral("Overlays")))) {
            const QString want = overlayChoice();
            if (drop->currentText() != want) {
                QSignalBlocker blocked(drop);
                drop->setCurrentText(want);
            }
        }
    }
}

// ------------------------------------------------ rulers, guides (§12.1) ---

void MainWindow::setRulerOrigin(QPointF docPt)
{
    if (m_rulerOrigin == docPt)
        return;
    m_rulerOrigin = docPt;
    // Nothing on the page moved. What changed is what the numbers say, and
    // those live in the rulers and the cursor readout.
    syncRulers();
    const Document &d = m_editor->doc();
    setHint(docPt.isNull()
                    ? tr("Reset Origin — the rulers measure from the page's top-left again")
                    : tr("Set Origin Here — the rulers now measure from %1, %2 %3")
                              .arg(d.toRuler(docPt.x()), 0, 'f', Geom::unitPrecision(d.units))
                              .arg(d.toRuler(docPt.y()), 0, 'f', Geom::unitPrecision(d.units))
                              .arg(Geom::unitSuffix(d.units)));
}

void MainWindow::pullGuide(bool vertical, QPoint globalPos, Qt::KeyboardModifiers mods,
                           bool finished)
{
    const QPoint pos = m_canvas->mapFromGlobal(globalPos);
    const bool onCanvas = m_canvas->rect().contains(pos);
    const QPointF doc = m_canvas->viewport().screenToDoc(QPointF(pos));
    // The same snap rule a guide already on the page gets, Alt included:
    // a guide that lands on the grid when dragged and not when created
    // would be two behaviours for one thing.
    const qreal at = m_canvas->snapGuide(vertical, doc, CanvasView::snapSuspended(mods));

    if (!finished) {
        m_pullingGuide = onCanvas;
        m_canvas->setGuidePreview(onCanvas, vertical, at);
        return;
    }

    const bool had = m_pullingGuide;
    m_pullingGuide = false;
    m_canvas->setGuidePreview(false, vertical, at);
    if (!onCanvas) {
        // Taken out and put back. Nothing was ever added, so there is nothing
        // to undo — which is the point of drawing the drag as a preview.
        if (had)
            setHint(tr("Drag into the drawing to place a guide"));
        return;
    }
    m_editor->addGuide(vertical, at);
    const Document &d = m_editor->doc();
    setHint(tr("Guide at %1 %2 — drag it to move it, or off the page to delete it")
                    .arg(d.toRuler(at - (vertical ? m_rulerOrigin.x() : m_rulerOrigin.y())), 0,
                         'f', Geom::unitPrecision(d.units))
                    .arg(Geom::unitSuffix(d.units)));
}

QMenu *MainWindow::rulerMenu()
{
    if (m_rulerMenu)
        return m_rulerMenu;

    m_rulerMenu = new QMenu(this);
    m_rulerMenu->setObjectName(QStringLiteral("rulerMenu"));
    Controls::showHintsOnHover(m_rulerMenu);

    // An item lifted off the menu bar brings its hint with it, because it *is*
    // the menu-bar item — the reuse below is the same reason the hints need no
    // second row. The items this menu owns are hinted one by one.
    const auto hint = [](QAction *a) {
        Controls::hintMenuAction(a, QStringLiteral("Ruler ▸ %1").arg(a->text()));
        return a;
    };

    // g. 18's unit list is the five items Tools ▸ Measurement Units already
    // owns, and these are the *same* QActions rather than copies of them: two
    // menus for one setting would be two to keep in step, and reusing them
    // means the ticks here are already right.
    QMenu *units = m_rulerMenu->addMenu(tr("Units"));
    units->setObjectName(QStringLiteral("rulerUnits"));
    Controls::showHintsOnHover(units);
    hint(units->menuAction());
    for (const char *path : {"Tools ▸ Measurement Units ▸ Millimetres",
                             "Tools ▸ Measurement Units ▸ Centimetres",
                             "Tools ▸ Measurement Units ▸ Inches",
                             "Tools ▸ Measurement Units ▸ Points",
                             "Tools ▸ Measurement Units ▸ Pixels"}) {
        if (QAction *a = m_actions.value(QString::fromUtf8(path)))
            units->addAction(a);
    }

    m_rulerMenu->addSeparator();
    connect(hint(m_rulerMenu->addAction(tr("Guides Manager…"))), &QAction::triggered, this,
            [this] { openGuidesManager(); });
    // The *same* QAction as View ▸ Clear Guides, not a second one: this item
    // greys out on a page with no guides, and two copies of it would be two
    // things to grey. It goes next to the Manager because that is where
    // somebody who wants the guides gone has just been looking, and the
    // Manager is exactly what makes emptying the page tedious.
    if (QAction *clear = m_actions.value(QStringLiteral("View ▸ Clear Guides")))
        m_rulerMenu->addAction(clear);
    // §12.3's dialog, beside §12.1's: both are the numeric way in to something
    // you otherwise aim by hand on the canvas, and a reader who found one here
    // will come back here for the other. The *same* QAction as View ▸ Grid
    // Spacing…, for the unit list's reason above — one item cannot drift from
    // itself.
    if (QAction *spacing = m_actions.value(QStringLiteral("View ▸ Grid Spacing…")))
        m_rulerMenu->addAction(spacing);

    m_rulerMenu->addSeparator();
    // "Here" is where the menu was opened, which was recorded then rather than
    // asked of the pointer now: by the time the item is chosen the pointer is
    // over the menu, which is somewhere else entirely.
    connect(hint(m_rulerMenu->addAction(tr("Set Origin Here"))), &QAction::triggered, this, [this] {
        const QPoint at = m_canvas->mapFromGlobal(m_rulerMenuAt);
        setRulerOrigin(m_canvas->viewport().screenToDoc(QPointF(at)));
    });
    connect(hint(m_rulerMenu->addAction(tr("Reset Origin"))), &QAction::triggered, this,
            [this] { resetRulerOrigin(); });

    m_rulerMenu->addSeparator();
    // The same item as View ▸ Rulers, not a second one that could disagree:
    // this is the one place in the window where a control hides the control
    // it lives on, so it had better be the real toggle.
    if (QAction *rulers = m_actions.value(QStringLiteral("View ▸ Rulers"))) {
        connect(hint(m_rulerMenu->addAction(tr("Hide Rulers"))), &QAction::triggered, rulers,
                [rulers] { rulers->setChecked(false); });
    }
    return m_rulerMenu;
}

bool MainWindow::openGuidesManager()
{
    const Page *page = m_editor->doc().page();
    if (!page) {
        setHint(tr("Guides Manager — there is no page to put a guide on"));
        return false;
    }

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("guidesManager"));
    dialog.setWindowTitle(tr("Guides Manager"));
    auto *v = new QVBoxLayout(&dialog);

    const Document &d = m_editor->doc();
    const int dp = Geom::unitPrecision(d.units);
    auto *table = new QTableWidget(0, 2, &dialog);
    table->setObjectName(QStringLiteral("guideTable"));
    table->setHorizontalHeaderLabels(
            {tr("Direction"), tr("Position (%1)").arg(Geom::unitSuffix(d.units))});
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    v->addWidget(table);

    // The rows carry the guide's id in the first cell, so a row that was
    // already a guide stays the same guide through an edit and does not come
    // back as a new one — which would renumber every guide in the page every
    // time this dialog was opened.
    const auto addRow = [table, dp, &d](bool vertical, qreal at, int id) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto *kind = new QTableWidgetItem(vertical ? tr("Vertical") : tr("Horizontal"));
        kind->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        kind->setData(Qt::UserRole, id);
        kind->setData(Qt::UserRole + 1, vertical);
        table->setItem(row, 0, kind);
        table->setItem(row, 1,
                       new QTableWidgetItem(QString::number(d.toRuler(at), 'f', dp)));
    };
    for (const Guide &g : page->guides)
        addRow(g.vertical, g.at, g.id);

    auto *row = new QHBoxLayout;
    auto *addH = new QPushButton(tr("Add Horizontal"), &dialog);
    auto *addV = new QPushButton(tr("Add Vertical"), &dialog);
    auto *remove = new QPushButton(tr("Delete"), &dialog);
    row->addWidget(addH);
    row->addWidget(addV);
    row->addWidget(remove);
    row->addStretch();
    v->addLayout(row);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(buttons);

    // A new guide lands in the middle of the page rather than at zero: a guide
    // on the page edge is one you cannot see against the edge it is on.
    const qreal midX = page->width / 2;
    const qreal midY = page->height / 2;
    connect(addH, &QPushButton::clicked, &dialog, [addRow, midY] { addRow(false, midY, 0); });
    connect(addV, &QPushButton::clicked, &dialog, [addRow, midX] { addRow(true, midX, 0); });
    connect(remove, &QPushButton::clicked, &dialog, [table] {
        const int row = table->currentRow();
        if (row >= 0)
            table->removeRow(row);
    });

    if (!studioRunner(&dialog))
        return false;

    QVector<Guide> wanted;
    for (int i = 0; i < table->rowCount(); ++i) {
        const QTableWidgetItem *kind = table->item(i, 0);
        const QTableWidgetItem *at = table->item(i, 1);
        if (!kind || !at)
            continue;
        bool ok = false;
        const qreal value = at->text().toDouble(&ok);
        if (!ok)
            continue; // a row somebody typed nonsense into is left out, not guessed at
        Guide g;
        g.id = kind->data(Qt::UserRole).toInt();
        g.vertical = kind->data(Qt::UserRole + 1).toBool();
        g.at = m_editor->doc().fromRuler(value);
        wanted.push_back(g);
    }
    m_editor->setGuides(wanted);
    setHint(tr("Guides Manager — %1 guide(s) on this page").arg(wanted.size()));
    return true;
}

bool MainWindow::clearGuides()
{
    const Page *page = m_editor->doc().page();
    // Counted before the edit, because afterwards there is nothing to count
    // and the hint is the only thing that says how much went.
    const int had = page ? int(page->guides.size()) : 0;
    if (!m_editor->clearGuides()) {
        setHint(tr("Clear Guides — there are no guides on this page"));
        return false;
    }
    // No confirmation, by design: it is one Ctrl+Z away, and nothing else
    // undoable in this window asks first either. So the hint is where the way
    // back is named.
    setHint(tr("Cleared — %n guide(s) off this page; Ctrl+Z puts them all back at once",
               nullptr, had));
    return true;
}

void MainWindow::syncClearGuidesAction()
{
    QAction *a = menuAction(QStringLiteral("View ▸ Clear Guides"));
    if (!a)
        return;
    const Page *page = m_editor->doc().page();
    const bool any = page && !page->guides.isEmpty();
    a->setEnabled(any);
    // A greyed item still has to say why, as Format ▸ Detach Text from Path
    // does: disabled with no explanation reads as broken.
    a->setStatusTip(any ? tr("Remove every guide on this page in one step")
                        : tr("Clear Guides — there are no guides on this page"));
}

// ------------------------------------------------------- styles (§H, §10.3) ---

bool MainWindow::openStyleManager()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("styleManager"));
    dialog.setWindowTitle(tr("Style Manager"));
    auto *v = new QVBoxLayout(&dialog);

    // Said in the dialog, because it is the one place a user meets the trade
    // FORMATS §20 makes: there is no "update live" here, and Re-apply is what
    // stands where it would have been.
    auto *note = new QLabel(
            tr("A style is a recipe, not a link: applying one writes its fill, line and "
               "effects onto the object and records the name. Tick Re-apply to write a "
               "style back over every object wearing its name."),
            &dialog);
    note->setWordWrap(true);
    v->addWidget(note);

    auto *table = new QTableWidget(0, 4, &dialog);
    table->setObjectName(QStringLiteral("styleTable"));
    table->setHorizontalHeaderLabels(
            {tr("Name"), tr("Subcategory"), tr("Objects"), tr("Re-apply")});
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    v->addWidget(table);

    // The rows carry their style off to one side, keyed by a number that
    // nothing renames: the fill, the stroke and the effect stack are not
    // editable here, but they have to survive a rename, a re-order and a
    // duplicate, so they cannot live in the cells. UserRole+1 is the name the
    // row opened with, which is what makes a rename a rename rather than a
    // delete and an add.
    QHash<int, Style> recipes;
    int nextKey = 0;
    const Document &doc = m_editor->doc();
    const auto addRow = [&](const Style &s, const QString &original, int at = -1) {
        const int row = at < 0 ? table->rowCount() : at;
        const int key = nextKey++;
        recipes.insert(key, s);
        table->insertRow(row);
        auto *name = new QTableWidgetItem(s.name);
        name->setData(Qt::UserRole, key);
        name->setData(Qt::UserRole + 1, original);
        table->setItem(row, 0, name);
        table->setItem(row, 1, new QTableWidgetItem(s.subcategory));
        auto *used = new QTableWidgetItem(QString::number(Styles::wearers(doc, original)));
        used->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table->setItem(row, 2, used);
        auto *again = new QTableWidgetItem;
        again->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        again->setCheckState(Qt::Unchecked);
        table->setItem(row, 3, again);
        return row;
    };
    for (const Style &s : doc.styles)
        addRow(s, s.name);
    if (table->rowCount() > 0)
        table->setCurrentCell(0, 0);

    auto *row = new QHBoxLayout;
    auto *duplicate = new QPushButton(tr("Duplicate"), &dialog);
    auto *remove = new QPushButton(tr("Delete"), &dialog);
    auto *up = new QPushButton(tr("Move Up"), &dialog);
    auto *down = new QPushButton(tr("Move Down"), &dialog);
    auto *importStyles = new QPushButton(tr("Import…"), &dialog);
    auto *exportStyles = new QPushButton(tr("Export…"), &dialog);
    for (QPushButton *b : {duplicate, remove, up, down, importStyles, exportStyles})
        row->addWidget(b);
    row->addStretch();
    v->addLayout(row);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(buttons);

    // What the table says right now, in its own order, with the names made
    // unique: two My Styles called the same thing would be two rows one of
    // which can never be applied, since a style is looked up by name.
    const auto collect = [&] {
        QVector<Style> out;
        QStringList taken;
        for (int i = 0; i < table->rowCount(); ++i) {
            const QTableWidgetItem *name = table->item(i, 0);
            const QTableWidgetItem *sub = table->item(i, 1);
            if (!name)
                continue;
            Style s = recipes.value(name->data(Qt::UserRole).toInt());
            QString wanted = name->text().trimmed();
            if (wanted.isEmpty())
                wanted = tr("My Style %1").arg(i + 1);
            QString unique = wanted;
            for (int n = 2; taken.contains(unique); ++n)
                unique = QStringLiteral("%1 %2").arg(wanted).arg(n);
            taken << unique;
            s.name = unique;
            s.category = QStringLiteral("My Styles");
            s.subcategory = sub && !sub->text().trimmed().isEmpty()
                    ? sub->text().trimmed()
                    : QStringLiteral("Mine");
            out.push_back(s);
        }
        return out;
    };

    const auto currentRow = [table] {
        return table->currentRow() >= 0 ? table->currentRow()
                                        : (table->rowCount() ? 0 : -1);
    };
    connect(duplicate, &QPushButton::clicked, &dialog, [&] {
        const int i = currentRow();
        const QTableWidgetItem *name = i >= 0 ? table->item(i, 0) : nullptr;
        if (!name)
            return;
        Style copy = recipes.value(name->data(Qt::UserRole).toInt());
        copy.name = tr("%1 copy").arg(name->text().trimmed());
        copy.subcategory = table->item(i, 1) ? table->item(i, 1)->text() : copy.subcategory;
        // A duplicate has no original name: nothing is wearing it yet, so it
        // is an addition rather than a rename of the row it came from.
        table->setCurrentCell(addRow(copy, QString(), i + 1), 0);
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int i = currentRow();
        if (i >= 0)
            table->removeRow(i);
    });
    const auto move = [&](int delta) {
        const int i = currentRow();
        const int to = i + delta;
        if (i < 0 || to < 0 || to >= table->rowCount())
            return;
        // Taking the whole row out and putting it back is the only reordering
        // QTableWidget offers that keeps each cell's item — and the first
        // cell's item is where the key and the original name live.
        QList<QTableWidgetItem *> cells;
        for (int c = 0; c < table->columnCount(); ++c)
            cells << table->takeItem(i, c);
        table->removeRow(i);
        table->insertRow(to);
        for (int c = 0; c < cells.size(); ++c)
            table->setItem(to, c, cells.at(c));
        table->setCurrentCell(to, 0);
    };
    connect(up, &QPushButton::clicked, &dialog, [move] { move(-1); });
    connect(down, &QPushButton::clicked, &dialog, [move] { move(1); });

    // Import and export are a `.jai` either way, which is why there is no new
    // format here: a style library *is* a drawing that happens to carry only
    // styles, so exporting writes one and importing reads the styles out of
    // any drawing at all — including one somebody sent you.
    const QString filter = tr("%1 drawing (*.jai)").arg(QString::fromUtf8(App::kName));
    connect(importStyles, &QPushButton::clicked, &dialog, [&] {
        const QString path = openChooser(tr("Import Styles"), filter);
        if (path.isEmpty())
            return;
        Document in;
        QVector<int> ignored;
        QString error;
        if (!Jai::load(path, &in, &ignored, &error)) {
            QMessageBox::critical(&dialog, tr("Could not import styles"), error);
            return;
        }
        if (in.styles.isEmpty()) {
            QMessageBox::information(&dialog, tr("Import Styles"),
                                     tr("\"%1\" carries no styles of its own.")
                                             .arg(QFileInfo(path).fileName()));
            return;
        }
        int added = -1;
        for (const Style &s : in.styles)
            added = addRow(s, QString());
        table->setCurrentCell(added, 0);
    });
    connect(exportStyles, &QPushButton::clicked, &dialog, [&] {
        const QVector<Style> out = collect();
        if (out.isEmpty()) {
            QMessageBox::information(&dialog, tr("Export Styles"),
                                     tr("There are no styles to export."));
            return;
        }
        const QString path = saveChooser(tr("Export Styles"),
                                         QStringLiteral("styles.jai"), filter);
        if (path.isEmpty())
            return;
        // A blank page rather than no pages: the file has to be openable as
        // the drawing it claims to be, not a special case the reader knows.
        Document library = Document::blank();
        library.title = QStringLiteral("styles");
        library.styles = out;
        QString error;
        if (!Jai::save(path, library, {}, &error))
            QMessageBox::critical(&dialog, tr("Could not export styles"), error);
    });

    if (!studioRunner(&dialog))
        return false;

    const QVector<Style> wanted = collect();
    // Which labels move where. A row that opened with a name and leaves with
    // another is a rename; a name that opened and is no longer on any row is a
    // delete, and maps to nothing — the objects wearing it keep every pixel
    // and lose the label, which is what Detach Style already promises.
    QHash<QString, QString> renames;
    QStringList survived;
    QStringList reapply;
    for (int i = 0; i < table->rowCount() && i < wanted.size(); ++i) {
        const QTableWidgetItem *name = table->item(i, 0);
        if (!name)
            continue;
        const QString original = name->data(Qt::UserRole + 1).toString();
        if (!original.isEmpty()) {
            survived << original;
            if (original != wanted.at(i).name)
                renames.insert(original, wanted.at(i).name);
        }
        const QTableWidgetItem *again = table->item(i, 3);
        if (again && again->checkState() == Qt::Checked)
            reapply << wanted.at(i).name;
    }
    for (const Style &s : m_editor->doc().styles) {
        if (!survived.contains(s.name))
            renames.insert(s.name, QString());
    }

    m_editor->applyStyleLibrary(wanted, renames, reapply);
    m_panels->sync();
    if (!reapply.isEmpty()) {
        setHint(tr("Style Manager — %1 style(s), and %2 re-applied over everything "
                   "wearing its name")
                        .arg(wanted.size())
                        .arg(reapply.join(QStringLiteral(", "))));
    } else {
        setHint(tr("Style Manager — %1 style(s) in My Styles").arg(wanted.size()));
    }
    return true;
}

// ----------------------------------------------------- palettes (§10.3) ---

namespace {

/** The filter both palette commands use, and the reason there is no new format
 *  here: a palette library is a drawing that happens to carry only palettes,
 *  exactly as a style library is (FORMATS §40.5). Nothing of anybody else's is
 *  read or written, which is `docs/CLEAN-ROOM.md`'s line and the reason a
 *  documented third-party swatch format was not picked up instead. */
QString paletteFilter()
{
    return MainWindow::tr("%1 drawing (*.jai)").arg(QString::fromUtf8(App::kName));
}

/** The palettes in the drawing at @a path. Reports why not through a message
 *  box on @a parent and answers false; §I's watchdog is what closes one in a
 *  test (`tools/check-dialog-seams.mjs`). */
bool readPalettes(const QString &path, QVector<Doc::Palette> *out, QWidget *parent)
{
    Document in;
    QVector<int> ignored;
    QString error;
    if (!Jai::load(path, &in, &ignored, &error)) {
        QMessageBox::critical(parent, MainWindow::tr("Could not import palettes"), error);
        return false;
    }
    *out = in.palettes;
    if (!out->isEmpty())
        return true;
    // A drawing carrying no palettes of its own still has colours, and those
    // *are* a palette — it is the whole of what Document Palette means (FORMATS
    // §40.5). So Import… works on any drawing somebody sends you, which is most
    // of the reason this reads a `.jai` instead of a swatch format.
    Doc::Palette computed;
    computed.name = QFileInfo(path).completeBaseName();
    for (const QColor &c : Palettes::documentColours(in))
        computed.paints.push_back(Doc::Paint::solid(c));
    if (computed.paints.isEmpty()) {
        QMessageBox::information(parent, MainWindow::tr("Import Palettes"),
                                 MainWindow::tr("\"%1\" carries no palettes, and nothing "
                                                "coloured to make one out of.")
                                         .arg(QFileInfo(path).fileName()));
        return false;
    }
    out->push_back(computed);
    return true;
}

/** @a wanted, made unique against @a existing and the built-in palette names,
 *  for the same reason the Manager's `collect` does it. */
QString uniqueIn(const QVector<Doc::Palette> &existing, const QString &wanted)
{
    QStringList taken = Palettes::names();
    for (const Doc::Palette &p : existing)
        taken << p.name;
    const QString base = wanted.isEmpty() ? MainWindow::tr("My Palette") : wanted;
    QString out = base;
    for (int n = 2; taken.contains(out); ++n)
        out = QStringLiteral("%1 %2").arg(base).arg(n);
    return out;
}

/** @a palettes as a drawing that carries only them. */
bool writePalettes(const QString &path, const QVector<Doc::Palette> &palettes, QString *error)
{
    // A blank page rather than no pages, for openStyleManager's reason: the
    // file has to be openable as the drawing it claims to be.
    Document library = Document::blank();
    library.title = QStringLiteral("palettes");
    library.palettes = palettes;
    return Jai::save(path, library, {}, error);
}

} // namespace

bool MainWindow::exportPalette(const Doc::Palette &palette)
{
    if (palette.paints.isEmpty()) {
        QMessageBox::information(this, tr("Export Palette"),
                                 tr("\"%1\" has no swatches in it yet.").arg(palette.name));
        return false;
    }
    const QString suggested = QStringLiteral("%1.jai").arg(
            QString(palette.name).replace(QLatin1Char(' '), QLatin1Char('-')).toLower());
    const QString path = saveChooser(tr("Export Palette"), suggested, paletteFilter());
    if (path.isEmpty())
        return false;
    // Exported as a palette of *yours*, whatever it was here: a built-in
    // arriving in another drawing as a built-in would be a second palette
    // answering to a name that build already owns.
    Doc::Palette out = palette;
    out.category = QStringLiteral("Mine");
    QString error;
    if (!writePalettes(path, {out}, &error)) {
        QMessageBox::critical(this, tr("Could not export palette"), error);
        return false;
    }
    setHint(tr("Export Palette — \"%1\", %n swatch(es), written to %2", nullptr,
               out.paints.size())
                    .arg(out.name, QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::importPalettes()
{
    const QString path = openChooser(tr("Import Palettes"), paletteFilter());
    if (path.isEmpty())
        return false;
    QVector<Doc::Palette> incoming;
    if (!readPalettes(path, &incoming, this))
        return false;

    QVector<Doc::Palette> all = m_editor->doc().palettes;
    QStringList added;
    for (const Doc::Palette &p : incoming) {
        Doc::Palette copy = p;
        copy.name = uniqueIn(all, p.name);
        all.push_back(copy);
        added << copy.name;
    }
    // One undo entry for the import, however many palettes came in.
    m_editor->applyPaletteLibrary(all, tr("Import Palettes"));
    m_panels->sync();
    setHint(tr("Import Palettes — %1 from %2")
                    .arg(added.join(QStringLiteral(", ")), QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::openPaletteManager()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("paletteManager"));
    dialog.setWindowTitle(tr("Palette Manager"));
    auto *v = new QVBoxLayout(&dialog);

    auto *note = new QLabel(
            tr("These are your own palettes, and they travel with the drawing — the standard "
               "and themed palettes are this application's and are not listed. Use Export… to "
               "carry one to another drawing."),
            &dialog);
    note->setWordWrap(true);
    v->addWidget(note);

    auto *table = new QTableWidget(0, 3, &dialog);
    table->setObjectName(QStringLiteral("paletteTable"));
    table->setHorizontalHeaderLabels({tr("Name"), tr("Category"), tr("Swatches")});
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    v->addWidget(table);

    // The swatches travel off to one side, keyed by a number nothing renames —
    // openStyleManager's arrangement and for its reason: the paints are not
    // editable here but they have to survive a rename, a re-order and a
    // duplicate, so they cannot live in the cells.
    QHash<int, QVector<Doc::Paint>> swatches;
    int nextKey = 0;
    const auto addRow = [&](const Doc::Palette &p, int at = -1) {
        const int row = at < 0 ? table->rowCount() : at;
        const int key = nextKey++;
        swatches.insert(key, p.paints);
        table->insertRow(row);
        auto *name = new QTableWidgetItem(p.name);
        name->setData(Qt::UserRole, key);
        table->setItem(row, 0, name);
        table->setItem(row, 1, new QTableWidgetItem(p.category));
        auto *count = new QTableWidgetItem(QString::number(p.paints.size()));
        count->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        table->setItem(row, 2, count);
        return row;
    };
    for (const Doc::Palette &p : m_editor->doc().palettes)
        addRow(p);
    if (table->rowCount() > 0)
        table->setCurrentCell(0, 0);

    auto *row = new QHBoxLayout;
    auto *duplicate = new QPushButton(tr("Duplicate"), &dialog);
    auto *remove = new QPushButton(tr("Delete"), &dialog);
    auto *up = new QPushButton(tr("Move Up"), &dialog);
    auto *down = new QPushButton(tr("Move Down"), &dialog);
    auto *importThem = new QPushButton(tr("Import…"), &dialog);
    auto *exportThem = new QPushButton(tr("Export…"), &dialog);
    for (QPushButton *b : {duplicate, remove, up, down, importThem, exportThem})
        row->addWidget(b);
    row->addStretch();
    v->addLayout(row);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                                         &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    v->addWidget(buttons);

    // What the table says right now, in its own order, with the names made
    // unique and kept clear of the built-ins: a palette of yours called
    // "Standard RGB" would shadow one of ours in the Swatch panel's drop-down,
    // and two of yours under one name would be one palette you could not reach.
    const auto collect = [&] {
        QVector<Doc::Palette> out;
        QStringList taken = Palettes::names();
        for (int i = 0; i < table->rowCount(); ++i) {
            const QTableWidgetItem *name = table->item(i, 0);
            const QTableWidgetItem *category = table->item(i, 1);
            if (!name)
                continue;
            Doc::Palette p;
            p.paints = swatches.value(name->data(Qt::UserRole).toInt());
            QString wanted = name->text().trimmed();
            if (wanted.isEmpty())
                wanted = tr("My Palette %1").arg(i + 1);
            QString unique = wanted;
            for (int n = 2; taken.contains(unique); ++n)
                unique = QStringLiteral("%1 %2").arg(wanted).arg(n);
            taken << unique;
            p.name = unique;
            p.category = category && !category->text().trimmed().isEmpty()
                    ? category->text().trimmed()
                    : QStringLiteral("Mine");
            out.push_back(p);
        }
        return out;
    };

    const auto currentRow = [table] {
        return table->currentRow() >= 0 ? table->currentRow()
                                        : (table->rowCount() ? 0 : -1);
    };
    connect(duplicate, &QPushButton::clicked, &dialog, [&] {
        const int i = currentRow();
        const QTableWidgetItem *name = i >= 0 ? table->item(i, 0) : nullptr;
        if (!name)
            return;
        Doc::Palette copy;
        copy.name = tr("%1 copy").arg(name->text().trimmed());
        copy.category = table->item(i, 1) ? table->item(i, 1)->text() : copy.category;
        copy.paints = swatches.value(name->data(Qt::UserRole).toInt());
        table->setCurrentCell(addRow(copy, i + 1), 0);
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int i = currentRow();
        if (i >= 0)
            table->removeRow(i);
    });
    const auto move = [&](int delta) {
        const int i = currentRow();
        const int to = i + delta;
        if (i < 0 || to < 0 || to >= table->rowCount())
            return;
        // Taking the whole row out and putting it back, for the reason
        // openStyleManager gives: it is the only reordering QTableWidget offers
        // that keeps the first cell's item, which is where the key lives.
        QList<QTableWidgetItem *> cells;
        for (int c = 0; c < table->columnCount(); ++c)
            cells << table->takeItem(i, c);
        table->removeRow(i);
        table->insertRow(to);
        for (int c = 0; c < cells.size(); ++c)
            table->setItem(to, c, cells.at(c));
        table->setCurrentCell(to, 0);
    };
    connect(up, &QPushButton::clicked, &dialog, [move] { move(-1); });
    connect(down, &QPushButton::clicked, &dialog, [move] { move(1); });

    connect(importThem, &QPushButton::clicked, &dialog, [&] {
        const QString path = openChooser(tr("Import Palettes"), paletteFilter());
        if (path.isEmpty())
            return;
        QVector<Doc::Palette> incoming;
        if (!readPalettes(path, &incoming, &dialog))
            return;
        int added = -1;
        for (const Doc::Palette &p : incoming)
            added = addRow(p);
        if (added >= 0)
            table->setCurrentCell(added, 0);
    });
    connect(exportThem, &QPushButton::clicked, &dialog, [&] {
        // What the table says, not what the document still says — the point
        // openStyleManager's Export… makes, and the same trap: a rename made in
        // this dialog has not been applied yet.
        const QVector<Doc::Palette> out = collect();
        if (out.isEmpty()) {
            QMessageBox::information(&dialog, tr("Export Palettes"),
                                     tr("There are no palettes to export."));
            return;
        }
        const QString path = saveChooser(tr("Export Palettes"),
                                         QStringLiteral("palettes.jai"), paletteFilter());
        if (path.isEmpty())
            return;
        QString error;
        if (!writePalettes(path, out, &error))
            QMessageBox::critical(&dialog, tr("Could not export palettes"), error);
    });

    if (!studioRunner(&dialog))
        return false;

    const QVector<Doc::Palette> wanted = collect();
    m_editor->applyPaletteLibrary(wanted);
    m_panels->sync();
    setHint(tr("Palette Manager — %n palette(s) of yours, and they travel with the drawing",
               nullptr, wanted.size()));
    return true;
}

// ----------------------------------------------------- status and hint bar ---

QWidget *MainWindow::buildStatusBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("statusBar"));
    bar->setFixedHeight(tk("region-statusbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    l->setSpacing(tk("sp-5"));

    // The region is 24px, so every control here is shorter than a toolbar's
    // and sized from `ctl-h-sm` rather than `btn`. mockups/shell.html's status
    // bar is the drawing these metrics come from.
    const int side = tk("ctl-h-sm") + 2;
    const auto button = [&](const QString &label, const char *icon, bool checkable) {
        QToolButton *b = Controls::glyph(label, QString::fromLatin1(icon), checkable, side, bar);
        m_statusButtons.insert(label, b);
        return b;
    };

    m_toolName = new QLabel(bar);
    m_pointer = new QLabel(QStringLiteral("—, —"), bar);
    m_pointer->setMinimumWidth(110);
    m_selection = new QLabel(bar);
    m_layerLabel = new QLabel(bar);

    // §12.5's Pages section. One editable field reading "1 / 4" with First,
    // Previous, Next, Last and Add Page around it; in an animation the same
    // controls over the same pages, because a frame *is* a page (FORMATS
    // §21.1), with m_pageInfo saying which it is.
    QToolButton *first = button(tr("First Page"), "act-first-page", false);
    QToolButton *prev = button(tr("Previous Page"), "act-prev-page", false);
    m_pageField = new QLineEdit(bar);
    m_pageField->setObjectName(QStringLiteral("field"));
    m_pageField->setFixedSize(52, tk("ctl-h-sm"));
    m_pageField->setAlignment(Qt::AlignCenter);
    m_pageField->setToolTip(tr("Page — type a number to go to it"));
    QToolButton *next = button(tr("Next Page"), "act-next-page", false);
    QToolButton *last = button(tr("Last Page"), "act-last-page", false);
    QToolButton *add = button(tr("Add Page"), "act-add-page", false);
    m_pageInfo = new QLabel(bar);

    // A page is not an undoable edit, so these go straight at the editor and
    // not through the Insert ▸ Page ▸ actions, which do more than navigate.
    const auto goToPage = [this](int index) {
        const Document &d = m_editor->doc();
        m_editor->setActivePage(qBound(0, index, d.activeList().size() - 1));
        updateStatus();
    };
    connect(first, &QToolButton::clicked, this, [goToPage] { goToPage(0); });
    connect(prev, &QToolButton::clicked, this,
            [this, goToPage] { goToPage(m_editor->doc().activePage - 1); });
    connect(next, &QToolButton::clicked, this,
            [this, goToPage] { goToPage(m_editor->doc().activePage + 1); });
    connect(last, &QToolButton::clicked, this, [this, goToPage] {
        goToPage(m_editor->doc().activeList().size() - 1);
    });
    connect(add, &QToolButton::clicked, this, [this] {
        if (QAction *a = m_actions.value(QStringLiteral("Insert ▸ Page ▸ Insert After")))
            a->trigger();
    });
    // The field accepts "3" and "3 / 12" alike — what it shows is what it
    // reads back — and anything it cannot parse puts the current page back
    // rather than going somewhere arbitrary.
    connect(m_pageField, &QLineEdit::editingFinished, this, [this, goToPage] {
        bool ok = false;
        const int n = m_pageField->text().split(QLatin1Char('/')).first().trimmed().toInt(&ok);
        if (ok && n >= 1)
            goToPage(n - 1);
        else
            updateStatus();
    });

    // §12.5's three view toggles. They are built here and wired in wireMenus,
    // which is where the View items they mirror come from — the menus do not
    // exist yet at this point in the constructor.
    QToolButton *grid = button(tr("Grid"), "act-grid", true);
    QToolButton *guides = button(tr("Guides"), "act-guides", true);
    QToolButton *snap = button(tr("Snap"), "act-snap", true);

    // §12.5's Zoom section: out, slider, in, the combo, Fit Page.
    QToolButton *zoomOut = button(tr("Zoom Out"), "std-zoom-out", false);
    // Zoom is multiplicative, so the slider is logarithmic: an even drag is an
    // even *ratio*, and a linear slider over 0.02–50 would spend nine tenths of
    // its travel above 100%.
    m_zoomSlider = new QSlider(Qt::Horizontal, bar);
    m_zoomSlider->setRange(0, 1000);
    m_zoomSlider->setFixedSize(72, tk("ctl-h-sm"));
    m_zoomSlider->setToolTip(tr("Zoom"));
    QToolButton *zoomIn = button(tr("Zoom In"), "std-zoom-in", false);

    m_zoomBox = new QComboBox(bar);
    m_zoomBox->setEditable(true);
    m_zoomBox->addItems({QStringLiteral("25%"), QStringLiteral("50%"), QStringLiteral("75%"),
                         QStringLiteral("100%"), QStringLiteral("200%"), QStringLiteral("400%"),
                         QStringLiteral("Fit page"), QStringLiteral("Fit width")});
    m_zoomBox->setCurrentText(QStringLiteral("Fit page"));
    m_zoomBox->setFixedSize(84, tk("ctl-h-sm"));
    connect(m_zoomBox, &QComboBox::activated, this, [this](int) {
        const QString text = m_zoomBox->currentText();
        if (text == QLatin1String("Fit page"))
            m_canvas->fitPage();
        else if (text == QLatin1String("Fit width"))
            m_canvas->fitWidth();
        else {
            const qreal pct = QString(text).remove(QLatin1Char('%')).toDouble();
            if (pct > 0)
                m_canvas->setZoom(pct / 100.0);
        }
    });
    QToolButton *fit = button(tr("Fit Page"), "std-fit-page", false);

    connect(zoomOut, &QToolButton::clicked, m_canvas,
            [this] { m_canvas->zoomBy(1 / 1.25, QRectF(m_canvas->rect()).center()); });
    connect(zoomIn, &QToolButton::clicked, m_canvas,
            [this] { m_canvas->zoomBy(1.25, QRectF(m_canvas->rect()).center()); });
    connect(fit, &QToolButton::clicked, m_canvas, [this] { m_canvas->fitPage(); });
    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_syncingZoom)
            return;
        m_canvas->setZoom(zoomFromSlider(v));
    });
    syncZoomSlider(m_canvas->zoom());

    l->addWidget(m_toolName);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_pointer);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(m_selection);
    l->addStretch();
    l->addWidget(m_layerLabel);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(first);
    l->addWidget(prev);
    l->addWidget(m_pageField);
    l->addWidget(next);
    l->addWidget(last);
    l->addWidget(add);
    l->addWidget(m_pageInfo);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(grid);
    l->addWidget(guides);
    l->addWidget(snap);
    l->addWidget(Controls::separator(Qt::Vertical, bar));
    l->addWidget(zoomOut);
    l->addWidget(m_zoomSlider);
    l->addWidget(zoomIn);
    l->addWidget(m_zoomBox);
    l->addWidget(fit);
    return bar;
}

// Zoom runs 0.02–50 and the slider is 0–1000 positions over its logarithm, so
// the thumb sits at the same place for 50% as it does for 200%: equal travel,
// equal ratio.
qreal MainWindow::zoomFromSlider(int v) const
{
    const qreal lo = std::log(Viewport::kMinZoom);
    const qreal hi = std::log(Viewport::kMaxZoom);
    return std::exp(lo + (hi - lo) * v / 1000.0);
}

void MainWindow::syncZoomSlider(qreal zoom)
{
    if (!m_zoomSlider)
        return;
    const qreal lo = std::log(Viewport::kMinZoom);
    const qreal hi = std::log(Viewport::kMaxZoom);
    const int v = qRound(1000.0 * (std::log(qBound(Viewport::kMinZoom, zoom, Viewport::kMaxZoom))
                                   - lo)
                         / (hi - lo));
    // Setting the value fires valueChanged, which would zoom the canvas to the
    // rounded position the slider can represent and drift a little further on
    // every sync.
    m_syncingZoom = true;
    m_zoomSlider->setValue(v);
    m_syncingZoom = false;
}

QWidget *MainWindow::buildHintBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("hintBar"));
    bar->setFixedHeight(tk("region-hintbar"));
    auto *l = new QHBoxLayout(bar);
    l->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);

    // §12.6's eye: solo mode. It is on the hint bar and not on the status bar
    // beside Grid/Guides/Snap, which is where a toggle would normally go,
    // because that is where the reference application puts it and because the
    // hint beside it is the only thing on screen that can say what mode the
    // canvas is in — a canvas showing one stroke looks exactly like a canvas
    // with one stroke on it.
    //
    // 22px region, so the button is shorter again than the status bar's: the
    // same `ctl-h-sm` arithmetic with no +2, which is the most that fits
    // between a 22px edge and the 11px text beside it.
    m_soloButton = Controls::glyph(tr("Solo"), QStringLiteral("act-visible"), true,
                                   tk("ctl-h-sm") - 2, bar);
    // glyph() has already put the label on as a tooltip; the authored sentence
    // replaces it where there is one, and an unloaded hint map therefore leaves
    // a button that still says what it is rather than one that says nothing.
    if (const QString tip = Controls::hintForLabel(QStringLiteral("Solo")); !tip.isEmpty())
        m_soloButton->setToolTip(tip);
    m_statusButtons.insert(QStringLiteral("Solo"), m_soloButton);
    connect(m_soloButton, &QToolButton::toggled, this, [this](bool on) {
        if (!m_canvas)
            return;
        // enterSolo() refuses an empty selection and says why in the hint, so
        // the button has to go back up — a pressed eye over an unchanged canvas
        // would be the feature silently not working.
        if (on && !m_canvas->enterSolo()) {
            QSignalBlocker block(m_soloButton);
            m_soloButton->setChecked(false);
            return;
        }
        if (!on)
            m_canvas->leaveSolo();
    });
    l->addWidget(m_soloButton);

    m_hint = new QLabel(bar);
    m_hint->setObjectName(QStringLiteral("hint"));
    l->addWidget(m_hint);
    l->addStretch();

    // §12.6's right-hand 200px: transient messages — autosaved, exported —
    // which clear after four seconds. Separate from the hint because they are
    // not about what is under the pointer, and a hint that said "Autosaved"
    // would be wrong the moment the pointer moved.
    m_statusSlot = new QLabel(bar);
    m_statusSlot->setObjectName(QStringLiteral("statusSlot"));
    m_statusSlot->setFixedWidth(200);
    m_statusSlot->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    l->addWidget(m_statusSlot);

    m_slotTimer = new QTimer(this);
    m_slotTimer->setSingleShot(true);
    connect(m_slotTimer, &QTimer::timeout, m_statusSlot, &QLabel::clear);
    return bar;
}

void MainWindow::setHint(const QString &text)
{
    if (qEnvironmentVariableIsSet("GRAPHICARTIST_TRACE_HINTS"))
        qWarning().noquote() << "hint:" << text;
    if (m_hint)
        m_hint->setText(text);
}

QString MainWindow::hintText() const
{
    return m_hint ? m_hint->text() : QString();
}

QString MainWindow::statusToolName() const
{
    return m_toolName ? m_toolName->text() : QString();
}

QString MainWindow::pointerReadout() const
{
    return m_pointer ? m_pointer->text() : QString();
}

QString MainWindow::selectionReadout() const
{
    return m_selection ? m_selection->text() : QString();
}

QString MainWindow::pageReadout() const
{
    if (!m_pageField)
        return QString();
    const QString info = m_pageInfo ? m_pageInfo->text() : QString();
    return info.isEmpty() ? m_pageField->text()
                          : QStringLiteral("%1 · %2").arg(m_pageField->text(), info);
}

QString MainWindow::statusMessage() const
{
    return m_statusSlot ? m_statusSlot->text() : QString();
}

void MainWindow::setStatusMessage(const QString &text)
{
    if (!m_statusSlot)
        return;
    m_statusSlot->setText(text);
    // §12.6: four seconds, and a second message restarts the clock rather than
    // being wiped by the first one's timer.
    m_slotTimer->start(4000);
}

void MainWindow::updateStatus()
{
    if (!m_selection)
        return;
    const QVector<int> &sel = m_editor->selection();
    if (sel.isEmpty()) {
        const int count = m_editor->doc().page() ? allIds(m_editor->doc()).size() : 0;
        m_selection->setText(count == 0 ? tr("Empty page")
                                        : tr("%n object(s)", nullptr, count));
    } else if (sel.size() == 1) {
        const Node *n = Doc::find(m_editor->doc(), sel.first());
        const QRectF b = worldBounds(m_editor->doc(), sel.first());
        const Document &d = m_editor->doc();
        const Geom::Unit u = d.units;
        const int dp = Geom::unitPrecision(u);
        m_selection->setText(QStringLiteral("%1 — %2 × %3 %4")
                                     .arg(n ? n->name : tr("object"))
                                     .arg(d.toRuler(b.width()), 0, 'f', dp)
                                     .arg(d.toRuler(b.height()), 0, 'f', dp)
                                     .arg(Geom::unitSuffix(u)));
    } else {
        m_selection->setText(tr("%n selected", nullptr, sel.size()));
    }
    if (m_pageField) {
        const Document &d = m_editor->doc();
        const int count = d.activeList().size();
        // The field is the position and nothing else, so the same five buttons
        // and the same field serve a page, a master, a frame and a keyframe —
        // a frame *is* a page (FORMATS §21.1). What they are is m_pageInfo's
        // job, which is the only part that changes with the mode.
        m_pageField->setText(QStringLiteral("%1 / %2").arg(d.activePage + 1).arg(count));

        QString info;
        if (d.editingMaster) {
            info = tr("Master pages");
        } else if (d.mode == Doc::Mode::Stopframe || d.mode == Doc::Mode::Keyframe) {
            const Page *page = d.page();
            info = tr("%1 · %2 ms of %3")
                           .arg(d.mode == Doc::Mode::Stopframe ? tr("Frame") : tr("Key"))
                           .arg(page ? page->duration : 0)
                           .arg(Anim::totalDuration(d));
        } else if (d.mode == Doc::Mode::Presentation) {
            info = tr("Slide %1 of %2 · %3 ms")
                           .arg(d.slides.isEmpty() ? 0 : d.activeSlide + 1)
                           .arg(d.slides.size())
                           .arg(Anim::presentationDuration(d));
        }
        // Inside a group, say so: clicking behaves differently and nothing else
        // on screen would tell you why.
        if (const int depth = m_editor->groupContextStack().size()) {
            if (!info.isEmpty())
                info += QStringLiteral(" · ");
            info += tr("in group (%1 deep)").arg(depth);
        }
        m_pageInfo->setText(info);

        // The ends grey out at the ends. A button that cannot do anything and
        // looks as though it can is how you learn the page did not turn.
        const auto enable = [this](const QString &label, bool on) {
            if (QToolButton *b = m_statusButtons.value(label))
                b->setEnabled(on);
        };
        enable(QStringLiteral("First Page"), d.activePage > 0);
        enable(QStringLiteral("Previous Page"), d.activePage > 0);
        enable(QStringLiteral("Next Page"), d.activePage + 1 < count);
        enable(QStringLiteral("Last Page"), d.activePage + 1 < count);
        // A master is added from Insert ▸ Master Page ▸, not from here.
        enable(QStringLiteral("Add Page"), !d.editingMaster);
    }
    if (m_layerLabel) {
        // Not a constant. "Layer 1" was painted on when the window was built
        // and stayed there through every layer anybody added or renamed.
        const Layer *layer = m_editor->doc().layer();
        m_layerLabel->setText(layer ? layer->name : QString());
    }
}

void MainWindow::updateTitle()
{
    const QString name = m_editor->path().isEmpty()
            ? tr("Untitled")
            : QFileInfo(m_editor->path()).completeBaseName();
    setWindowTitle(QStringLiteral("%1%2 — %3")
                           .arg(name, m_editor->isDirty() ? QStringLiteral("*") : QString(),
                                QString::fromUtf8(App::kName)));
}

// -------------------------------------------------------------- documents ---

bool MainWindow::confirmDiscard()
{
    if (!m_editor->isDirty())
        return true;
    const auto answer = QMessageBox::warning(
            this, tr("Unsaved changes"),
            tr("This drawing has unsaved changes. Discard them?"),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
    return answer == QMessageBox::Discard;
}

void MainWindow::newDocument()
{
    newDocument(QSizeF());
}

void MainWindow::newDocument(const QSizeF &page)
{
    if (!confirmDiscard())
        return;
    Document d = Document::blank();
    // Set on the blank document rather than through Editor::setPageSize():
    // resizing the page is an undoable edit, and a new document that opens
    // with one entry already in its history — "undo" being "go back to A4" —
    // is not a new document.
    if (page.isValid() && !page.isEmpty() && !d.pages.isEmpty()) {
        d.pages[0].width = page.width();
        d.pages[0].height = page.height();
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    setHint(tr("New drawing"));
    updateTitle();
}

bool MainWindow::openFile(const QString &path)
{
    Document d;
    QVector<int> selection;
    QString error;
    QStringList warnings;
    if (path.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive))
        return importSvg(path);
    if (Pdf::isPdf(path))
        return importPdf(path);
    if (Eps::isEps(path))
        return importEps(path);
    if (DrawPlus::isDrawPlus(path))
        return importDrawPlus(path);
    if (!Jai::load(path, &d, &selection, &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not open"), error);
        return false;
    }
    m_editor->reset(d, path);
    m_editor->setSelection(selection);
    m_canvas->fitPage();
    updateTitle();
    noteRecent(path);
    noteSession(path);
    setHint(warnings.isEmpty() ? tr("Opened %1").arg(QFileInfo(path).fileName())
                               : tr("Opened %1 — %2")
                                         .arg(QFileInfo(path).fileName(),
                                              warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::saveTo(const QString &path)
{
    QString error;
    if (!Jai::save(path, m_editor->doc(), m_editor->selection(), &error)) {
        QMessageBox::critical(this, tr("Could not save"), error);
        return false;
    }
    m_editor->setPath(path);
    m_editor->markSaved();
    // The document is on disk, so there is nothing left to recover. Keeping
    // the snapshot would mean the next start offering to recover work that is
    // already saved, which teaches people to dismiss the offer.
    if (m_recovery)
        m_recovery->clear(0);
    updateTitle();
    noteRecent(path);
    noteSession(path);
    setHint(tr("Saved %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::exportPng(const QString &path, qreal dpi)
{
    const QImage img = m_canvas->renderPage(dpi);
    if (img.isNull() || !img.save(path)) {
        QMessageBox::critical(this, tr("Could not export"), tr("Writing %1 failed.").arg(path));
        return false;
    }
    setHint(tr("Exported %1 at %2 dpi (%3 × %4)")
                    .arg(QFileInfo(path).fileName())
                    .arg(dpi)
                    .arg(img.width())
                    .arg(img.height()));
    return true;
}

bool MainWindow::editInPaintCanvas()
{
    // Asked before anything is written, for openVideoExport()'s reason: a PNG
    // in the shared pictures folder is not worth leaving behind when there is
    // nothing to open it with, and the honest answer is one message rather
    // than an export whose last step fails.
    const QString exe = PaintCanvas::command();
    if (exe.isEmpty()) {
        const QString why = tr("just a... PAINTcanvas isn't installed yet. Install it from "
                               "the \"just a... CREATORsuite\" launcher.");
        QMessageBox::information(this, tr("Edit in PAINTcanvas"), why);
        setHint(tr("Edit in PAINTcanvas — %1").arg(why));
        return false;
    }

    const QString dir = PaintCanvas::picturesDir();
    if (dir.isEmpty()) {
        setHint(tr("Edit in PAINTcanvas — could not make the shared pictures folder"));
        return false;
    }
    // The drawing's own name, or `drawing` for one that has never been saved —
    // `draw.py`'s own choice, and the reason the PNG is recognisable in
    // PAINTcanvas's title bar rather than being `untitled.png` every time.
    const QString base = m_editor->path().isEmpty()
            ? QStringLiteral("drawing")
            : QFileInfo(m_editor->path()).completeBaseName();
    const QString png = QDir(dir).filePath(base + QStringLiteral(".png"));

    // 96 dpi: page pixels one for one (CanvasView::renderPage divides by 96),
    // which is the size the Python build rasterises at. exportPng() says why
    // when it fails, and the launch is after it rather than beside it, so a
    // failed write cannot open PAINTcanvas on a file that is not there.
    if (!exportPng(png, 96))
        return false;

    if (!appLauncher || !appLauncher(exe, {png})) {
        setHint(tr("Edit in PAINTcanvas — exported %1, but %2 would not start")
                        .arg(QFileInfo(png).fileName(), exe));
        return false;
    }
    // One-way, and said so: nothing watches this file, so an edit made over
    // there does not come back here and the hint must not imply that it will.
    setHint(tr("Opened %1 in PAINTcanvas for raster editing — the drawing here is unchanged")
                    .arg(QFileInfo(png).fileName()));
    return true;
}

bool MainWindow::exportSvg(const QString &path)
{
    QString error;
    QStringList warnings;
    if (!Svg::save(path, m_editor->doc(), &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not export"), error);
        return false;
    }
    // An effect that SVG cannot express is said out loud rather than left to be
    // discovered in a browser.
    setHint(warnings.isEmpty() ? tr("Exported %1").arg(QFileInfo(path).fileName())
                               : tr("Exported %1 — %2")
                                         .arg(QFileInfo(path).fileName(),
                                              warnings.join(QStringLiteral("; "))));
    return true;
}

// --------------------------------------------------- print, publish (§J) ---

bool MainWindow::exportPicture()
{
    const Document &d = m_editor->doc();
    if (!d.page()) {
        setHint(tr("Export as Picture — there is no page to export"));
        return false;
    }
    PictureExport::Options o = m_exportOptions;
    // The region the Export Overlay last defined is the Selected Area; with no
    // overlay it is the page, which is also what the dialog opens on. The
    // overlay wins over whatever the dialog was last left showing, because it
    // is the one of the two you can see.
    if (!d.exportOverlay.rect.isNull()) {
        o.region = d.exportOverlay.rect;
        // And the dialog opens **on** that region while the overlay is on the
        // page, rather than on whatever area was last used. An overlay that is
        // both visible and aimed is somebody saying which part they want; the
        // way to say "the page" again is the Overlays control's None, which
        // takes the box off and leaves the area where it was.
        if (d.exportOverlay.visible)
            o.area = PictureExport::Area::SelectedArea;
    }
    if (!o.region.isValid() || o.region.isEmpty())
        o.region = d.page()->rect();

    ExportPictureDialog dlg(&d, m_editor->selection(), o, this);
    const bool go = studioRunner(&dlg);
    // g. 165 step 6: "If you click Close, DrawPlus remembers your preferred
    // format and settings."
    m_exportOptions = dlg.options();
    if (!go)
        return false;

    const PictureExport::Options chosen = dlg.options();
    const QString suffix = PictureExport::suffix(chosen.format);
    // g. 166's Export Name is the file name the chooser opens on, which is the
    // whole of what a name on a region is for: a region you export repeatedly
    // is one you have already named. The document's own name is the answer
    // when nobody has typed one — what this offered before the field existed.
    // Only when the *region* is what is being exported, because a name aimed
    // at one rectangle has nothing to say about the whole page.
    // Through the same rule a template's name goes through, because this is
    // the same problem: a label somebody typed becoming a file name.
    QString stem = chosen.area == PictureExport::Area::SelectedArea
            ? Templates::stemFor(d.exportOverlay.name)
            : QString();
    if (stem.isEmpty())
        stem = QFileInfo(m_editor->path()).completeBaseName();
    if (stem.isEmpty())
        stem = QStringLiteral("untitled");
    const QString path = saveChooser(tr("Export as Picture"),
                                     stem + QStringLiteral(".") + suffix,
                                     tr("%1 (*.%2)")
                                             .arg(PictureExport::formatName(chosen.format),
                                                  suffix));
    if (path.isEmpty())
        return false;
    return exportPictureTo(path, chosen);
}

bool MainWindow::exportPictureTo(const QString &path, const PictureExport::Options &o)
{
    const PictureExport::Result r =
            PictureExport::write(path, m_editor->doc(), m_editor->selection(), o);
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not export"), r.error);
        return false;
    }
    QString head;
    if (r.files.size() > 1) {
        head = tr("Exported %1 files, %2 to %3")
                       .arg(r.files.size())
                       .arg(QFileInfo(r.files.first()).fileName(),
                            QFileInfo(r.files.last()).fileName());
    } else {
        head = tr("Exported %1 — %2, %3 × %4, %5 kB")
                       .arg(QFileInfo(path).fileName(), PictureExport::formatName(o.format))
                       .arg(r.pixelSize.width())
                       .arg(r.pixelSize.height())
                       .arg(r.bytes / 1024.0, 0, 'f', 1);
    }
    // What the format could not carry is said here, not discovered later.
    setHint(r.warnings.isEmpty() ? head
                                 : tr("%1 — %2").arg(head, r.warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::openPrintPreview()
{
    if (m_editor->doc().pages.isEmpty()) {
        setHint(tr("Print/PDF Preview — there are no pages to preview"));
        return false;
    }
    PrintPreviewStudio studio(&m_editor->doc(), m_printOptions, m_editor->selection(), this);
    if (!m_printerName.isEmpty())
        studio.setMargins(m_printOptions.margins);
    const bool accepted = studioRunner(&studio);

    // The settings are kept whether the preview was closed or printed from:
    // Preview is a way of looking at the job, not an edit to be rolled back,
    // and g. 157 says the settings carry over.
    m_printOptions = studio.options();
    const int count = studio.sheetCount();
    switch (accepted ? studio.next() : PrintPreviewStudio::Next::None) {
    case PrintPreviewStudio::Next::Print:
        m_printerName = studio.printerName();
        return printDocument();
    case PrintPreviewStudio::Next::Publish:
        return publishPdf();
    case PrintPreviewStudio::Next::None:
        break;
    }
    setHint(tr("Print/PDF Preview closed — %1 sheets laid out").arg(count));
    return true;
}

bool MainWindow::printDocument()
{
    const Document &d = m_editor->doc();
    if (d.pages.isEmpty()) {
        setHint(tr("Print — there are no pages to print"));
        return false;
    }
    PrintDialog dlg(&d, m_printOptions, m_editor->selection(), this);
    if (!m_printerName.isEmpty())
        dlg.setPrinterName(m_printerName);
    if (!studioRunner(&dlg))
        return false;
    m_printOptions = dlg.options();
    m_printerName = dlg.printerName();

    if (m_printerName == QLatin1String(Print::kToFile)) {
        const QString path = saveChooser(tr("Print to File"), QStringLiteral("untitled.pdf"),
                                         tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return false;
        // Printing to a file is the same job through the PDF writer rather than
        // through a driver, so it carries the dialog's own settings and no
        // profile's — a profile would change what was asked for.
        Print::Profile p;
        p.name = tr("Print to File");
        p.compatibility = QStringLiteral("1.6");
        p.rasterDpi = m_printOptions.rasterDpi;
        p.marks = m_printOptions.pageMarks;
        return publishPdfTo(path, m_printOptions, p);
    }

    QPrinter printer(QPrinter::HighResolution);
    printer.setPrinterName(m_printerName);
    const Print::Result r = Print::printTo(&printer, d, m_printOptions, m_editor->selection());
    if (!r.ok) {
        setHint(tr("Print — %1").arg(r.error));
        return false;
    }
    setHint(tr("Printed %1 — %2 sheets from %3 pages").arg(m_printerName).arg(r.sheets).arg(
            r.pages));
    return true;
}

bool MainWindow::publishPdf()
{
    const Document &d = m_editor->doc();
    if (d.pages.isEmpty()) {
        setHint(tr("Publish PDF — there are no pages to publish"));
        return false;
    }
    PublishPdfDialog dlg(&d, m_printOptions, m_editor->selection(), this);
    if (!m_pdfProfile.isEmpty())
        dlg.selectProfile(m_pdfProfile);
    if (!studioRunner(&dlg))
        return false;
    m_printOptions = dlg.options();
    m_pdfProfile = dlg.profile().name;

    QString stem = QFileInfo(m_editor->path()).completeBaseName();
    if (stem.isEmpty())
        stem = d.title;
    const QString path = saveChooser(tr("Publish PDF"), stem + QStringLiteral(".pdf"),
                                     tr("PDF (*.pdf)"));
    if (path.isEmpty())
        return false;
    return publishPdfTo(path, dlg.options(), dlg.profile());
}

bool MainWindow::publishPdfTo(const QString &path, const Print::Options &o,
                              const Print::Profile &profile)
{
    const Print::Result r =
            Print::publishPdf(path, m_editor->doc(), o, profile, m_editor->selection());
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not publish"), r.error);
        return false;
    }
    const QString head = tr("Published %1 — %2 sheets, %3")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(r.sheets)
                                 .arg(profile.name);
    // A flattened page or a profile that cannot keep its whole promise is said
    // here rather than left to be discovered in a prepress check.
    setHint(r.warnings.isEmpty() ? head
                                 : tr("%1 — %2").arg(head, r.warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::importSvg(const QString &path)
{
    Document d;
    QString error;
    QStringList warnings;
    if (!Svg::load(path, &d, &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not import"), error);
        return false;
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
    setHint(warnings.isEmpty()
                    ? tr("Imported %1").arg(QFileInfo(path).fileName())
                    : tr("Imported %1 — %2")
                              .arg(QFileInfo(path).fileName(), warnings.join(QStringLiteral("; "))));
    return true;
}

// The two formats of FORMATS §39. Both are imports and not opens for the same
// reason importDrawPlus below is: the document in the window came out of a
// reader that cannot write the file back, so reset() is called with **no
// path** and the first Save asks where to put it. Ctrl+S must not write a
// `.jai` over somebody's PDF.
bool MainWindow::importPdf(const QString &path)
{
    Document d;
    QString error;
    QStringList warnings;
    Pdf::Outcome outcome;
    // Scanning the objects and rendering a page that has to be placed are both
    // measured in hundreds of milliseconds on a real file, and a frozen window
    // with no cursor to explain it reads as a crash.
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = Pdf::load(path, &d, Pdf::Options(), &outcome, &error, &warnings);
    QGuiApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, tr("Could not import"), error);
        return false;
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
    // Which route each page took comes **first**, ahead of the warnings: it is
    // the one thing about the import that changes what the document is, and
    // a placed page and a vector page look identical in the page list.
    const QString head = outcome.summary().isEmpty()
            ? tr("Imported %1").arg(QFileInfo(path).fileName())
            : tr("Imported %1 — %2").arg(QFileInfo(path).fileName(), outcome.summary());
    setHint(warnings.isEmpty()
                    ? head
                    : tr("%1 — %2").arg(head, warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::importEps(const QString &path)
{
    Document d;
    QString error;
    QStringList warnings;
    if (!Eps::load(path, &d, &error, &warnings)) {
        QMessageBox::critical(this, tr("Could not import"), error);
        return false;
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
    setHint(warnings.isEmpty()
                    ? tr("Imported %1").arg(QFileInfo(path).fileName())
                    : tr("Imported %1 — %2")
                              .arg(QFileInfo(path).fileName(), warnings.join(QStringLiteral("; "))));
    return true;
}

// An import and not an open, which is why this is here beside importSvg and
// not in openFile's body: the drawing in the window came out of a converter
// (docs/FORMATS.md §32), and reset() is called with **no path** so that Save
// asks where to put it. Giving the editor the `.dpp` path would make Ctrl+S
// write a `.jai` over Jan's archive copy of a drawing from 2001, which is the
// one outcome this must not have.
bool MainWindow::importDrawPlus(const QString &path)
{
    Document d;
    QString error;
    QStringList warnings;
    // Converting runs another program and reads a document; on a pre-X3
    // drawing that is about a second, and a second of a frozen window with no
    // cursor to explain it reads as a crash.
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = DrawPlus::load(path, &d, &error, &warnings);
    QGuiApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::critical(this, tr("Could not open"), error);
        return false;
    }
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
    setHint(warnings.isEmpty()
                    ? tr("Imported %1").arg(QFileInfo(path).fileName())
                    : tr("Imported %1 — %2")
                              .arg(QFileInfo(path).fileName(), warnings.join(QStringLiteral("; "))));
    return true;
}

// ---------------------------------------------------------------- pictures ---

int MainWindow::importPicture(const QString &path, bool linked)
{
    QString error;
    // Centred on the page at its natural size: Insert ▸ Picture… is the "just
    // put it on the page" route, and the Insert Picture tool is the one that
    // places by hand.
    QPointF at(0, 0);
    if (const Page *p = m_editor->doc().page()) {
        QSizeF natural(0, 0);
        Document probe = m_editor->doc();
        Picture probed;
        if (Raster::load(&probe, path, linked, &probed, &natural, nullptr))
            at = QPointF((p->width - natural.width()) / 2, (p->height - natural.height()) / 2);
    }
    const int id = m_editor->insertPicture(path, linked, QRectF(), at, &error);
    if (!id) {
        setHint(error.isEmpty() ? tr("Could not place %1").arg(QFileInfo(path).fileName())
                                : error);
        return 0;
    }
    const Node *n = Doc::find(m_editor->doc(), id);
    setHint(tr("Placed %1 — %2 × %3 px, %4")
                    .arg(QFileInfo(path).fileName())
                    .arg(n ? n->pic.pixelSize.width() : 0)
                    .arg(n ? n->pic.pixelSize.height() : 0)
                    .arg(linked ? tr("linked") : tr("embedded")));
    return id;
}

int MainWindow::studioTarget(QImage *source, QString *why)
{
    const int id = m_editor->firstSelectedPicture();
    if (!id) {
        if (why)
            *why = tr("select a picture first");
        return 0;
    }
    const Node *n = Doc::find(m_editor->doc(), id);
    const QImage src = n ? Raster::source(&m_editor->doc(), n->pic) : QImage();
    if (src.isNull()) {
        if (why)
            *why = tr("the picture's pixels could not be read");
        return 0;
    }
    if (source)
        *source = src;
    return id;
}

void MainWindow::syncViewToggles()
{
    // Signals blocked: this reflects what the document says, so running the
    // apply lambda would write the value straight back and, for anything
    // document-backed, push an undo entry for a tick nobody clicked.
    for (const QPair<QAction *, std::function<bool()>> &t : m_viewToggles) {
        QSignalBlocker block(t.first);
        t.first->setChecked(t.second());
    }
    for (const QPair<QToolButton *, std::function<bool()>> &t : m_statusMirrors) {
        QSignalBlocker block(t.first);
        t.first->setChecked(t.second());
    }
}

void MainWindow::syncAppearance()
{
    for (const ThemeMode &m : kThemeModes) {
        QAction *a = m_actions.value(themePath(m));
        if (!a)
            continue;
        QSignalBlocker block(a);
        a->setChecked(m.theme == Tokens::theme());
    }

    if (!m_appearanceToggle)
        return;
    const int count = int(std::size(kThemeModes));
    for (int i = 0; i < count; ++i) {
        if (kThemeModes[i].theme != Tokens::theme())
            continue;
        const QString label = QString::fromLatin1(kThemeModes[i].label);
        const QString next = QString::fromLatin1(kThemeModes[(i + 1) % count].label);
        const char *glyph = kThemeModes[i].theme == Tokens::Theme::Light  ? "☀"
                            : kThemeModes[i].theme == Tokens::Theme::Dark ? "☾"
                                                                          : "◐";
        m_appearanceToggle->setText(QStringLiteral("%1  %2").arg(QString::fromUtf8(glyph), label));
        m_appearanceToggle->setToolTip(tr("Appearance — %1\nClick for %2.").arg(label, next));
        m_appearanceToggle->setAccessibleName(tr("Appearance: %1").arg(label));
        break;
    }
}

bool MainWindow::openCutout()
{
    QImage src;
    QString why;
    const int id = studioTarget(&src, &why);
    if (!id) {
        setHint(tr("Cutout — %1").arg(why));
        return false;
    }
    CutoutStudio studio(src, this);
    if (!studioRunner(&studio))
        return false;
    const QImage mask = studio.mask();
    if (mask.isNull()) {
        setHint(tr("Cutout — nothing was painted, so nothing changed"));
        return false;
    }
    const bool vector = studio.output() == CutoutStudio::Output::VectorCropped;
    if (!m_editor->applyCutout(id, mask, vector)) {
        setHint(tr("Cutout — could not apply the mask"));
        return false;
    }
    setHint(vector ? tr("Cutout applied as a vector crop — the Node tool can edit the edge")
                   : tr("Cutout applied — Release Crop or undo puts the background back"));
    return true;
}

bool MainWindow::openPhotoFilters()
{
    QImage src;
    QString why;
    const int id = studioTarget(&src, &why);
    if (!id) {
        setHint(tr("Photo Filters — %1").arg(why));
        return false;
    }
    const Node *n = Doc::find(m_editor->doc(), id);

    // §10.3's Images strip: every other photograph in the drawing, which is
    // what the strip is for — moving between them without leaving the studio.
    QVector<QImage> others;
    for (int other : Doc::allIds(m_editor->doc())) {
        if (other == id)
            continue;
        const Node *o = Doc::find(m_editor->doc(), other);
        if (!o || o->type != NodeType::Picture)
            continue;
        const QImage img = Raster::source(&m_editor->doc(), o->pic);
        if (!img.isNull())
            others.push_back(img);
    }

    FilterStudio studio(src, n->pic.filters, n->pic.clone, n->pic.retouch, others, this);
    if (!studioRunner(&studio))
        return false;
    const QVector<Filter> stack = studio.stack();
    const QVector<Doc::CloneDab> clone = studio.cloneDabs();
    const QVector<Doc::RetouchDab> retouch = studio.retouchDabs();
    // One undo entry for all three, because they are one visit to one window.
    m_editor->mutatePicture(tr("Photo Filters"), QString(),
                            [&stack, &clone, &retouch](Picture &p) {
                                p.filters = stack;
                                p.clone = clone;
                                p.retouch = retouch;
                            });
    const int dabs = clone.size() + retouch.size();
    setHint(dabs == 0
                    ? tr("Photo Filters — %1 filter(s); deleting one gets the original "
                         "pixels back")
                              .arg(stack.size())
                    : tr("Photo Filters — %1 filter(s) and %2 retouch dab(s); both are "
                         "stored over the original pixels, so both are still editable "
                         "after a reopen")
                              .arg(stack.size())
                              .arg(dabs));
    return true;
}

bool MainWindow::openAutoTrace(const QString &profile)
{
    QImage src;
    QString why;
    const int id = studioTarget(&src, &why);
    if (!id) {
        setHint(tr("AutoTrace — %1").arg(why));
        return false;
    }
    const Node *n = Doc::find(m_editor->doc(), id);
    const QRectF frame(0, 0, n->w, n->h);

    TraceStudio studio(src, this);
    Trace::Profile which = Trace::Profile::Logo;
    if (Trace::profileFromName(profile, &which))
        studio.setProfile(which);
    if (!studioRunner(&studio))
        return false;
    if (studio.result().isEmpty()) {
        setHint(tr("AutoTrace — press Trace first; nothing was traced"));
        return false;
    }

    // Built from the studio's own options, so what lands on the page is what
    // the preview showed. Positioned in the picture's local frame and then
    // given the picture's transform, so a rotated photograph's trace is
    // rotated with it.
    Node group = Trace::node(src, studio.options(), frame);
    group.t = Geom::mul(n->t, group.t);
    const int traced = m_editor->addTracedGroup(id, group);
    if (!traced) {
        setHint(tr("AutoTrace — could not place the result"));
        return false;
    }
    setHint(tr("AutoTrace — %1 region(s) as editable curves, over the picture")
                    .arg(group.children.size()));
    return true;
}

void MainWindow::loadAnimationSample(Doc::Mode mode)
{
    Document d = Document::blank();
    d.mode = mode;

    const auto ball = [&d](qreal x, qreal y, qreal r, const QColor &c) {
        Node n = Shapes::make(QStringLiteral("ellipse"), QRectF(x, y, r, r));
        n.id = d.takeId();
        n.name = QStringLiteral("Ball");
        n.fill = Paint::solid(c);
        n.stroke.paint = Paint::solid(QColor(0x1b, 0x20, 0x26));
        n.stroke.width = 2;
        return n;
    };
    const auto floorLine = [&d]() {
        Node n;
        n.id = d.takeId();
        n.type = NodeType::Line;
        n.name = QStringLiteral("Floor");
        n.t = Geom::translate(60, 700);
        n.p2 = QPointF(660, 0);
        n.fill = Paint::none();
        n.stroke.paint = Paint::solid(QColor(0x8a, 0x93, 0x9e));
        n.stroke.width = 2;
        return n;
    };

    if (mode == Doc::Mode::Presentation) {
        // One page, three cameras over it: that is what a presentation is
        // (FORMATS §21.6).
        Layer &l = d.pages[0].layers[0];
        l.children.push_back(ball(90, 120, 180, QColor(0x3f, 0x8e, 0xf0)));
        l.children.push_back(ball(330, 330, 200, QColor(0xf0, 0xa8, 0x3f)));
        l.children.push_back(ball(140, 560, 160, QColor(0xe0, 0x4f, 0x5f)));
        l.children.push_back(floorLine());
        const QRectF page = d.pages[0].rect();
        const struct
        {
            QRectF frame;
            const char *transition;
            const char *reveal;
        } shots[] = {{page, "Cut", "Progressive"},
                     {QRectF(60, 90, 300, 300), "Pan + Zoom", "All at once"},
                     {QRectF(300, 300, 360, 360), "Pan + Zoom", "All at once"}};
        for (int i = 0; i < 3; ++i) {
            Slide s;
            s.id = d.takeId();
            s.name = QStringLiteral("Slide %1").arg(i + 1);
            s.page = d.pages[0].id;
            s.camera = Anim::snapToRatio(shots[i].frame, d.slideRatio);
            s.transition = QString::fromLatin1(shots[i].transition);
            s.reveal = QString::fromLatin1(shots[i].reveal);
            s.holdMs = 1500;
            d.slides.push_back(s);
        }
    } else {
        // A bounce. Stopframe gets six drawn positions; Keyframe gets three
        // keys and lets the tweening do the rest — which is the difference
        // between the two modes in one sample.
        const int frames = mode == Doc::Mode::Keyframe ? 3 : 6;
        const int ballId = d.takeId();
        const int floorId = d.takeId();
        for (int i = 0; i < frames; ++i) {
            Page p = d.pages.first();
            if (i > 0) {
                p = Page();
                p.id = d.takeId();
                p.width = d.pages.first().width;
                p.height = d.pages.first().height;
                Layer l;
                l.id = d.takeId();
                l.name = QStringLiteral("Layer 1");
                p.layers.push_back(l);
            }
            p.name = QStringLiteral("Frame %1").arg(i + 1);
            p.duration = mode == Doc::Mode::Keyframe ? 500 : 120;
            p.layers[0].children.clear();

            const qreal u = frames > 1 ? qreal(i) / (frames - 1) : 0;
            // A parabola, so the drawn frames and the tween describe the same
            // motion and the two modes are comparable.
            const qreal x = 90 + u * 420;
            const qreal drop = 1 - 4 * (u - 0.5) * (u - 0.5);
            const qreal y = 160 + drop * 420;
            Node b = ball(x, y, 140, QColor(0x3f, 0x8e, 0xf0));
            b.id = ballId; // the same id in every frame: that is what tweens
            Node f = floorLine();
            f.id = floorId;
            if (mode == Doc::Mode::Keyframe && i == 0) {
                b.easing.insert(QStringLiteral("Position"),
                                Doc::Easing::fromPreset(QStringLiteral("Ease Out")));
            }
            p.layers[0].children.push_back(f);
            p.layers[0].children.push_back(b);
            if (i == 0)
                d.pages[0] = p;
            else
                d.pages.push_back(p);
        }
        d.anim.onionSkin = mode == Doc::Mode::Stopframe;
    }

    reseedNextId(&d);
    m_editor->reset(d);
    syncMode();
    m_canvas->fitPage();
    updateTitle();
    setHint(tr("%1 sample — %2")
                    .arg(Doc::modeMenuLabel(mode),
                         mode == Doc::Mode::Presentation
                                 ? tr("%n slide(s)", nullptr, m_editor->doc().slides.size())
                                 : tr("%n frame(s), %1 ms", nullptr,
                                      m_editor->doc().pages.size())
                                           .arg(Anim::totalDuration(m_editor->doc()))));
}

void MainWindow::loadSample()
{
    Document d = Document::blank();
    Layer &l = d.pages[0].layers[0];

    const auto add = [&](Node n, const QColor &fill, const QColor &line, qreal width) {
        n.id = d.takeId();
        n.fill = fill.alpha() == 0 ? Paint::none() : Paint::solid(fill);
        n.stroke.paint = Paint::solid(line);
        n.stroke.width = width;
        l.children.push_back(n);
    };

    add(Shapes::make(QStringLiteral("rounded-square"), QRectF(90, 120, 240, 160)),
        QColor(0x3f, 0x8e, 0xf0), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("ellipse"), QRectF(300, 230, 200, 200)),
        QColor(0xf0, 0xa8, 0x3f), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("star"), QRectF(430, 110, 170, 170)),
        QColor(0xe0, 0x4f, 0x5f), QColor(0x1b, 0x20, 0x26), 1.5);
    add(Shapes::make(QStringLiteral("triangle"), QRectF(110, 420, 180, 150)),
        QColor(0x4f, 0xc0, 0x8a), QColor(0x1b, 0x20, 0x26), 2);
    add(Shapes::make(QStringLiteral("spiral"), QRectF(360, 470, 180, 180)),
        QColor(Qt::transparent), QColor(0x5a, 0x3f, 0xd0), 2.5);
    add(Shapes::make(QStringLiteral("heart"), QRectF(120, 640, 150, 140)),
        QColor(0xd0, 0x3f, 0x8e), QColor(0x1b, 0x20, 0x26), 1.5);

    // One of each gradient kind, so a screenshot shows what §D actually does
    // rather than six flat shapes.
    const struct
    {
        Paint::Kind kind;
        QRectF box;
        QColor from;
        QColor to;
    } ramps[] = {{Paint::Linear, QRectF(90, 120, 240, 160), QColor(0x3f, 0x8e, 0xf0),
                  QColor(0xbf, 0xe2, 0xff)},
                 {Paint::Elliptical, QRectF(300, 230, 200, 200), QColor(0xf0, 0xa8, 0x3f),
                  QColor(0xff, 0xf2, 0xd0)},
                 {Paint::Conical, QRectF(430, 110, 170, 170), QColor(0xe0, 0x4f, 0x5f),
                  QColor(0x5a, 0x3f, 0xd0)}};
    for (int i = 0; i < 3; ++i) {
        Paint g = Paint::gradient(ramps[i].kind, ramps[i].from, ramps[i].to);
        if (ramps[i].kind == Paint::Linear) {
            g.from = QPointF(0, 0);
            g.to = QPointF(1, 1);
        }
        l.children[i].fill = g;
    }
    // A transparency ramp on the triangle: the same object, alpha only.
    {
        Paint t = Paint::gradient(Paint::Linear, QColor(0x4f, 0xc0, 0x8a),
                                  QColor(0x4f, 0xc0, 0x8a));
        t.stops = {Stop{0.0, QColor(0x4f, 0xc0, 0x8a), 1.0},
                   Stop{1.0, QColor(0x4f, 0xc0, 0x8a), 0.1}};
        l.children[3].fill = t;
    }
    // A dashed hairline on the spiral, and an inside-aligned heavy edge on the
    // heart — the two stroke features that are invisible in a flat screenshot.
    l.children[4].stroke.hairline = true;
    l.children[4].stroke.dash = Dashes::presets().at(2).pattern;
    l.children[5].stroke.width = 6;
    l.children[5].stroke.align = StrokeAlign::Inside;

    Node line;
    line.type = NodeType::Line;
    line.name = QStringLiteral("Line");
    line.t = Geom::translate(330, 700);
    line.p2 = QPointF(240, -90);
    line.fill = Paint::none();
    add(line, Qt::transparent, QColor(0x1b, 0x20, 0x26), 3);
    l.children.last().stroke.startArrow = Arrow::Dot;
    l.children.last().stroke.endArrow = Arrow::Concave;

    Node dim;
    dim.type = NodeType::Line;
    dim.name = QStringLiteral("Measure");
    dim.t = Geom::translate(90, 330);
    dim.p2 = QPointF(240, 0);
    dim.fill = Paint::none();
    add(dim, Qt::transparent, QColor(0x5a, 0x3f, 0xd0), 1.5);
    l.children.last().stroke.startArrow = Arrow::Bar;
    l.children.last().stroke.endArrow = Arrow::Bar;
    l.children.last().stroke.dash = Dashes::presets().at(4).pattern;

    // §F: artistic text with a gradient fill, a frame of wrapped text that
    // overflows, and a line of text riding a curve — the three flows, so a
    // screenshot shows what text does rather than that it exists.
    CharFmt base;
    base.family = TextLayout::defaultFamily();

    Node title;
    title.type = NodeType::Text;
    title.name = QStringLiteral("Artistic Text");
    title.t = Geom::translate(90, 40);
    CharFmt big = base;
    big.size = 44;
    big.bold = true;
    title.text = TextBody::of(QString::fromUtf8(App::kName), big);
    title.stroke.paint = Paint::none();
    Paint ink = Paint::gradient(Paint::Linear, QColor(0x1b, 0x20, 0x26), QColor(0x3f, 0x8e, 0xf0));
    ink.from = QPointF(0, 0);
    ink.to = QPointF(1, 0);
    title.id = d.takeId();
    title.fill = ink;
    l.children.push_back(title);

    Node frame;
    frame.type = NodeType::Text;
    frame.name = QStringLiteral("Frame Text");
    frame.t = Geom::translate(600, 330);
    frame.w = 150;
    frame.h = 190;
    CharFmt body = base;
    body.size = 11;
    frame.text = TextBody::of(
            QStringLiteral("Frame text wraps to the column it is poured into, in as many "
                           "columns as you ask for, and says so when there is more of it "
                           "than the frame can show. The red badge at the corner is the "
                           "overflow indicator; Link Frames pours the rest into the next "
                           "frame along."),
            body);
    frame.text.flow = TextBody::Frame;
    for (TextPara &para : frame.text.paras)
        para.fmt.align = ParaFmt::Justify;
    frame.fill = Paint::solid(QColor(0x1b, 0x20, 0x26));
    frame.stroke.paint = Paint::none();
    frame.id = d.takeId();
    l.children.push_back(frame);

    Node curved;
    curved.type = NodeType::Text;
    curved.name = QStringLiteral("Text on a Path");
    curved.t = Geom::translate(120, 820);
    CharFmt arc = base;
    arc.size = 26;
    curved.text = TextBody::of(QStringLiteral("text can ride a curve"), arc);
    curved.text.flow = TextBody::OnPath;
    curved.cmds = {PathCmd{'M', {}, {}, QPointF(0, 60)},
                   PathCmd{'C', QPointF(130, -70), QPointF(300, -70), QPointF(420, 60)}};
    curved.fill = Paint::solid(QColor(0x5a, 0x3f, 0xd0));
    curved.stroke.paint = Paint::none();
    curved.id = d.takeId();
    l.children.push_back(curved);

    // §H: a style off the gallery on three of the shapes, so a screenshot
    // shows what an effect stack does rather than that one exists. Applied
    // through Styles::applyTo, which is the same path the panel uses — a
    // sample built by hand would be a second definition of what a style is.
    const QVector<Style> library = Styles::builtIn();
    const struct
    {
        int child;
        const char *style;
    } styled[] = {{0, "Soft Drop"}, {2, "Warm Glow"}, {5, "Round"}};
    for (const auto &s : styled) {
        if (s.child >= l.children.size())
            continue;
        if (const Style *style = Styles::byName(library, QString::fromLatin1(s.style)))
            Styles::applyTo(l.children[s.child], *style);
    }
    // And one stack built up rather than applied, with two effects in it, so
    // the Filter Effects row has something with an order to show.
    if (l.children.size() > 3) {
        Fx::Effect bevel = Fx::Effect::make(Fx::Kind::Bevel);
        bevel.set(QStringLiteral("depth"), 9);
        Fx::Effect outline = Fx::Effect::make(Fx::Kind::Outline);
        outline.set(QStringLiteral("width"), 3);
        outline.colour = QColor(0x1b, 0x20, 0x26);
        l.children[3].effects = {bevel, outline};
    }

    reseedNextId(&d);
    m_editor->reset(d);
    m_canvas->fitPage();
    updateTitle();
}

void MainWindow::chooseFillColour()
{
    const QColor c = QColorDialog::getColor(m_canvas->fillPaint().colour, this, tr("Fill"));
    if (!c.isValid())
        return;
    const Paint picked = Paint::solid(c, m_canvas->fillPaint().alpha);
    m_canvas->setFillPaint(picked);
    m_editor->setFill(picked);
    setHint(tr("Fill — %1").arg(c.name()));
}

void MainWindow::chooseLineColour()
{
    Stroke s = m_canvas->strokeStyle();
    const QColor c = QColorDialog::getColor(s.paint.colour, this, tr("Line"));
    if (!c.isValid())
        return;
    s.paint = Paint::solid(c, s.paint.alpha);
    m_canvas->setStrokeStyle(s);
    m_editor->setStrokePaint(s.paint);
    setHint(tr("Line — %1").arg(c.name()));
}

void MainWindow::syncSmartSizing()
{
    if (!m_contextToolbar || !m_canvas)
        return;
    const bool on = m_canvas->smartSizing();
    const bool was = m_syncingRow;
    m_syncingRow = true;
    for (QWidget *w : m_contextToolbar->allControls(QStringLiteral("Smart Sizing"))) {
        if (auto *tgl = qobject_cast<QAbstractButton *>(w))
            tgl->setChecked(on);
    }
    m_syncingRow = was;
}

void MainWindow::wirePointerGeometry()
{
    // The row has no anchor pad, so these edit against the top-left — which is
    // also what the X/Y readout means.
    const auto box = [this](const char *label) {
        return qobject_cast<QDoubleSpinBox *>(
                m_contextToolbar->control(QString::fromUtf8(label), QLatin1String("")));
    };
    // The fields are in ruler units, so a drawing scale is divided back out on
    // the way in — type 50 m into W at 1:50 and the object becomes one page
    // metre wide, not fifty.
    const auto length = [this](QDoubleSpinBox *b, qreal fallback) {
        return b ? m_editor->doc().fromRuler(b->value()) : fallback;
    };
    // Each field is a continuous control: spinning X fires a change per step,
    // and without the EditRun each of those steps was its own undo entry.
    const auto onEdit = [this](const char *name, QDoubleSpinBox *b, std::function<void()> run) {
        if (!b)
            return;
        const QString key = QStringLiteral("pointer-row/") + QString::fromUtf8(name);
        connect(b, &QDoubleSpinBox::valueChanged, this, [this, run, key](qreal) {
            if (m_syncingRow)
                return;
            const Editor::EditRun one(m_editor, key);
            run();
            syncPointerGeometry();
        });
        m_contextToolbar->claim(b);
    };

    // §7.2 #8 is on the same row as these fields, so it governs them too: W, H,
    // Rotation and Shear are the typed way to do what the handles and the grip
    // do by hand, and a toggle that changed only the drag would be a toggle
    // that means two things. Read per edit rather than captured, because the
    // toggle and the fields are both live on the row at once.
    const auto spread = [this] {
        return m_canvas && m_canvas->smartSizing() ? Editor::Spread::Each
                                                   : Editor::Spread::Whole;
    };

    const auto place = [this, box, length] {
        const Editor::Placement now = m_editor->placement(Editor::Anchor::TopLeft);
        m_editor->setPlacementPos(QPointF(length(box("X"), now.pos.x()),
                                          length(box("Y"), now.pos.y())),
                                  Editor::Anchor::TopLeft);
    };
    const auto resize = [this, box, length, spread] {
        const Editor::Placement now = m_editor->placement(Editor::Anchor::TopLeft);
        m_editor->setPlacementSize(length(box("W"), now.w), length(box("H"), now.h),
                                   Editor::Anchor::TopLeft, true, true, spread());
    };
    onEdit("X", box("X"), place);
    onEdit("Y", box("Y"), place);
    onEdit("W", box("W"), resize);
    onEdit("H", box("H"), resize);
    onEdit("Rotation", box("Rotation"), [this, box, spread] {
        if (auto *b = box("Rotation"))
            m_editor->setPlacementRotation(b->value(), Editor::Anchor::TopLeft, spread());
    });
    onEdit("Shear", box("Shear"), [this, box, spread] {
        if (auto *b = box("Shear"))
            m_editor->setPlacementSkew(b->value(), Editor::Anchor::TopLeft, spread());
    });
    syncPointerGeometry();
}

void MainWindow::syncPointerGeometry()
{
    if (m_syncingRow || !m_contextToolbar || !m_rowOwnsGeometry)
        return;
    m_syncingRow = true;
    const Editor::Placement p = m_editor->placement(Editor::Anchor::TopLeft);
    const Geom::Unit u = m_editor->doc().units;
    const int decimals = qMax(1, Geom::unitPrecision(u));
    const auto show = [&](const char *label, qreal value, bool isLength) {
        auto *b = qobject_cast<QDoubleSpinBox *>(
                m_contextToolbar->control(QString::fromUtf8(label), QLatin1String("")));
        // The field being typed into is never rewritten — the Line panel's
        // "1.002" defect, and the rule belongs here too.
        if (!b || b->hasFocus())
            return;
        if (isLength) {
            b->setSuffix(QStringLiteral(" %1").arg(Geom::unitSuffix(u)));
            b->setDecimals(decimals);
        }
        if (qAbs(b->value() - value) > qPow(10.0, -decimals) / 2)
            b->setValue(value);
        b->setEnabled(p.valid);
    };
    const auto len = [this](qreal px) { return m_editor->doc().toRuler(px); };
    show("X", len(p.pos.x()), true);
    show("Y", len(p.pos.y()), true);
    show("W", len(p.w), true);
    show("H", len(p.h), true);
    show("Rotation", p.rotation, false);
    show("Shear", p.skewX, false);
    m_syncingRow = false;
}

void MainWindow::moveSelectionToLayer()
{
    const Page *p = m_editor->doc().page();
    if (!p)
        return;
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Move to Layer — select something first"));
        return;
    }
    if (p->layers.size() < 2) {
        setHint(tr("Move to Layer — the page has only one layer"));
        return;
    }
    QStringList names;
    for (int i = p->layers.size() - 1; i >= 0; --i) // top of the stack first
        names << p->layers.at(i).name;
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Move to Layer"), tr("Layer:"), names,
                                                 0, false, &ok);
    if (!ok)
        return;
    for (const Layer &l : p->layers) {
        if (l.name != chosen)
            continue;
        m_editor->moveSelectionToLayer(l.id);
        setHint(tr("Moved %1 object(s) to \"%2\"").arg(m_editor->selection().size()).arg(chosen));
        return;
    }
}

// ------------------------------------------ preferences, autosave (§K, §25) ---

bool MainWindow::openPreferences()
{
    PrefsDialog dlg(Prefs::current(), this);
    dlg.setGlassSwitch(glassSwitch());
    if (!studioRunner(&dlg))
        return false;
    const Prefs::Settings was = Prefs::current();
    const Prefs::Settings now = dlg.settings();
    applyPreferences(now);
    if (was.glass != now.glass)
        setGlassWanted(now.glass); // and the other windows
    // The dialog's Appearance page and View ▸ Appearance ▸ are one setting
    // with two faces, so the page repaints the window exactly as the menu
    // does. applyPreferences has already written the file, so setTheme finds
    // the preference it was going to set and only repaints.
    if (was.theme != now.theme)
        setTheme(now.theme);

    // The two that a window already built cannot take: every widget was sized
    // when it was created, and every button is holding a QIcon that was
    // rendered with the tones in force at the time. Said plainly rather than
    // half-applied, which would be a window at two scales at once.
    if (!qFuzzyCompare(was.uiScale, now.uiScale) || was.highContrast != now.highContrast)
        setHint(tr("Options — the interface size and icon contrast take effect the next "
                   "time the application starts"));
    else
        setHint(tr("Options — saved"));
    return true;
}

void MainWindow::applyPreferences(const Prefs::Settings &s)
{
    Prefs::setCurrent(s);
    Prefs::save(s, Prefs::path());
    syncToPreferences();
}

QString MainWindow::themeLabel(const QString &name)
{
    // Untranslated for the same reason every other menu label here is: they
    // come from the spec.
    for (const ThemeMode &m : kThemeModes) {
        if (QLatin1String(m.pref) == name)
            return QString::fromLatin1(m.label);
    }
    return name;
}

void MainWindow::applyTheme(const QString &name)
{
    if (Prefs::current().theme != name) {
        Prefs::Settings s = Prefs::current();
        s.theme = name;
        applyPreferences(s);
    }

    // Unlike the interface size and the icon contrast, this one *can* be taken
    // by a window that is already built: no metric moves — tokens §3.9 — so
    // re-substituting the stylesheet and re-polishing every widget is the
    // whole of it, and ModernStyle::reapply is already that call, written for
    // the desktop changing its own scheme underneath us.
    Tokens::setTheme(Tokens::themeFromName(name));
    ModernStyle::reapply();
    syncAppearance();
    // The context toolbar's brush thumbnails are drawn in the theme's ink
    // (JAN-1011); the Brushes panel's grid repaints itself.
    syncBrushRow(m_brushCategory);
    // How-To's pictures come in a light and a dark set.
    if (m_panels)
        m_panels->refreshHowTo();
}

void MainWindow::setTheme(const QString &name)
{
    applyTheme(name);
    // The mode's home is the suite's file, so this is what moves the other
    // seven applications (JAN-256). Through the follower rather than
    // SuiteTheme::write directly, so that the change coming back through the
    // watcher is recognised as ours and not reported as somebody else's.
    m_suiteTheme->setMode(name);

    // "Follow desktop" on its own does not say what it followed, which is
    // exactly the complaint when the window stays grey. The Python suite puts
    // this in the item's tooltip; the hint bar is where this application
    // answers that kind of question.
    const QString label = themeLabel(name);
    if (Tokens::theme() == Tokens::Theme::Desktop)
        setHint(tr("Appearance — %1, which is %2 just now")
                        .arg(label, Tokens::desktopIsDark() ? tr("dark") : tr("light")));
    else
        setHint(tr("Appearance — %1").arg(label));
}

MainWindow::~MainWindow()
{
    // The glass layer is the application's: a window that wore it takes it
    // with it, so a window opened after this one starts solid.
    if (m_glassActive) {
        Glass::setPainting(false);
        Glass::setPopupsPainting(false);
        Tokens::setGlass(false);
        Tokens::setGlassPopups(false);
    }
}

QString MainWindow::glassWhy() const
{
    if (!testAttribute(Qt::WA_TranslucentBackground)) {
        const QString why = Glass::whyNotSeeThrough();
        return why.isEmpty() ? QStringLiteral("glass was off when the window opened") : why;
    }
    if (!Glass::wanted())
        return QStringLiteral("glass is off");
    if (m_solidHolds > 0)
        return QStringLiteral("the window is being photographed");
    return m_frost ? m_frost->why() : QString();
}

Glass::Switch MainWindow::glassSwitch() const
{
    Glass::Switch s;
    const QString cannot = Glass::whyUnavailable();
    if (!cannot.isEmpty()) {
        s.note = tr("Not available: %1.").arg(cannot);
        return s;
    }
    if (!m_frost || !m_frost->frosted()) {
        // The desktop's own reason — "the desktop does not frost this window",
        // "the desktop has frost switched off" — is already the line.
        s.note = tr("Not available: %1.")
                         .arg(m_frost && m_frost->answered()
                                      ? m_frost->why()
                                      : tr("the desktop has not said yet whether it frosts this "
                                           "window"));
        return s;
    }
    s.available = true;
    // What is in force, which GRAPHICARTIST_GLASS can override for one run.
    s.on = Glass::wanted();
    if (s.on && !testAttribute(Qt::WA_TranslucentBackground))
        s.note = tr("Glass starts the next time %1 opens.").arg(QString::fromUtf8(App::kName));
    return s;
}

void MainWindow::setGlassWanted(bool on)
{
    if (Prefs::current().glass != on) {
        Prefs::Settings p = Prefs::current();
        p.glass = on;
        Prefs::setCurrent(p);
        Prefs::save(p, Prefs::path());
    }
    // Every window, not only this one: the glass layer of the stylesheet is
    // the application's, so one window going solid while another still paints
    // its glass sheet would be half of each.
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (auto *w = qobject_cast<MainWindow *>(top))
            w->applyGlass();
    }
    setHint(on ? tr("Appearance — Glass on") : tr("Appearance — Glass off"));
}

void MainWindow::refreshGlassSwitch()
{
    if (!m_glassSwitch)
        return;
    const Glass::Switch s = glassSwitch();
    QSignalBlocker block(m_glassSwitch);
    m_glassSwitch->setEnabled(s.available);
    m_glassSwitch->setChecked(s.on);
    m_glassNote->setText(s.note);
    m_glassNote->setVisible(!s.note.isEmpty());
}

void MainWindow::applyGlass()
{
    refreshGlassSwitch();
    const bool on = testAttribute(Qt::WA_TranslucentBackground) && m_frost && m_frost->frosted()
            && Glass::wanted() && m_solidHolds == 0;
    // The pop-ups only where the desktop frosts them as well (JAN-1156).
    const bool popups = on && m_frost->popups();
    if (on == m_glassActive && popups == m_glassPopups)
        return;
    m_glassActive = on;
    m_glassPopups = popups;
    // The painted surfaces (the desk round the page, the rulers, the pop-ups'
    // sheet) ask Glass::paints() and Glass::popupsPainting(); the styled ones
    // are app.qss plus glass.qss, and glass-popups.qss for the pop-ups.
    Glass::setPainting(on);
    Glass::setPopupsPainting(popups);
    Glass::setPopupFloor(m_frost ? m_frost->popupFloor() : 1);
    // Only when the stylesheet is not already saying it: the constructor puts
    // a presumed glass in before the window is built (JAN-1156), and
    // restyling a built window is what cost the time.
    if (Tokens::glass() != on || Tokens::glassPopups() != popups
        || property("glass").toBool() != on) {
        Tokens::setGlass(on);
        Tokens::setGlassPopups(popups);
        // What glass.qss anchors on: only the window wearing glass, so a solid
        // window open beside it keeps every surface it has.
        setProperty("glass", on);
        // Synchronously, not ModernStyle::reapply()'s next turn of the event
        // loop: a picture taken inside holdSolid() has to be of the solid sheet.
        QElapsedTimer took;
        took.start();
        qApp->setStyleSheet(Tokens::styleSheet());
        if (qEnvironmentVariableIsSet("GRAPHICARTIST_GLASS"))
            fprintf(stderr, "glass: restyled %s in %lld ms\n", on ? "to glass" : "to solid",
                    took.elapsed());
    }
    repaintGlass();
}

void MainWindow::rememberFrost()
{
    // What the next start presumes (FrostWatch::presume). Only a real answer,
    // and only written when it is a different one.
    if (!m_frost || !m_frost->answered())
        return;
    Prefs::Settings p = Prefs::current();
    if (p.glassDesktopFrosts == m_frost->frosted()
        && p.glassDesktopFrostsPopups == m_frost->popups()
        && qFuzzyCompare(p.glassPopupFloor, m_frost->popupFloor()))
        return;
    p.glassDesktopFrosts = m_frost->frosted();
    p.glassDesktopFrostsPopups = m_frost->popups();
    p.glassPopupFloor = m_frost->popupFloor();
    Prefs::setCurrent(p);
    Prefs::save(p, Prefs::path());
}

void MainWindow::repaintGlass()
{
    // The painted glass: the sheet, the desk round the page, the rulers.
    update();
    if (m_canvas)
        m_canvas->update();
    if (m_hRuler)
        m_hRuler->update();
    if (m_vRuler)
        m_vRuler->update();
}

bool MainWindow::event(QEvent *e)
{
    if (e->type() == QEvent::Paint && m_glassActive)
        Glass::paintSheet(this);
    // The theme moved (Light, Dark, or the desktop's own scheme under Follow
    // desktop): the glass table it reads is the other one now.
    if (e->type() == QEvent::ApplicationPaletteChange && m_glassActive)
        repaintGlass();
    return QMainWindow::event(e);
}

void MainWindow::holdSolid(bool hold)
{
    m_solidHolds += hold ? 1 : -1;
    applyGlass();
}

void MainWindow::syncToPreferences()
{
    const Prefs::Settings &s = Prefs::current();

    m_editor->setUndoLimit(s.undoLimit);

    // The timer, not just the number: an interval changed while the
    // application is up has to take effect now, or the preference appears to
    // have been ignored until the next run.
    if (m_autosave) {
        m_autosave->setInterval(s.autosaveMinutes * 60 * 1000);
        if (s.autosave)
            m_autosave->start();
        else
            m_autosave->stop();
    }
    // Autosave switched off means the snapshot goes too. Leaving it would
    // offer back a state from before the preference changed.
    if (!s.autosave && m_recovery)
        m_recovery->clear(0);

    // Set for the *next* window rather than this one: Tokens::setScale and
    // the icon tones are read while widgets are being built, so applying them
    // here would move the regions and leave their contents behind, or leave
    // half the buttons holding icons in the old tones. main() sets both
    // before any window exists; a second window opened afterwards gets them.
    Icons::setHighContrast(s.highContrast);
    // Culling, unlike the two above, *can* be taken live: it changes what the
    // next paint skips and nothing about how anything was built.
    Scene::setCulling(s.cullOffscreen);
    if (m_canvas)
        m_canvas->update();
    // §G's Pressure panel shows two of these, and the Options dialog can
    // change them from the other side, so the panel is told rather than left
    // to catch up at the next selection change.
    if (m_panels)
        m_panels->syncPreferences();

    // Glass follows its setting without a restart in one direction only. A
    // window built see-through can stop and start wearing glass at any time,
    // because solid is only a matter of what it paints. A window built solid
    // cannot become see-through: that is decided before its native window
    // exists. So switching glass on takes effect at the next start, and
    // switching it off (and on again) takes effect at once.
    applyGlass();
}

QString MainWindow::autosaveNow()
{
    if (!m_recovery || !m_recovery->isActive())
        return QString();
    // Nothing to recover when there is nothing unsaved — and an autosave of an
    // untouched document would make every clean start look like a crash.
    if (!m_editor->isDirty())
        return QString();
    const QString at = m_recovery->snapshot(0, m_editor->doc(), m_editor->selection(),
                                            m_editor->path());
    if (at.isEmpty()) {
        // A status line, not a modal: an autosave that cannot write must not
        // stop someone drawing, and the one thing worse than losing the
        // snapshot is a dialog over the canvas every five minutes. It goes in
        // the hint rather than §12.6's transient slot because this one is a
        // problem and should not clear itself after four seconds.
        setHint(tr("Autosave could not write to %1").arg(m_recovery->directory()));
        return QString();
    }
    // §12.6's slot, not the hint: a receipt for something that happened on a
    // timer, which has nothing to do with what is under the pointer.
    setStatusMessage(tr("Autosaved %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm"))));
    return at;
}

int MainWindow::offerRecovery()
{
    const QVector<Recovery::Orphan> found = Recovery::orphans(Recovery::directory());
    if (found.isEmpty())
        return 0;

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Recover unsaved work"));
    auto *outer = new QVBoxLayout(&dlg);
    auto *blurb = new QLabel(tr("The application stopped without closing. This is what it had "
                                "autosaved at the time."),
                             &dlg);
    blurb->setWordWrap(true);
    outer->addWidget(blurb);

    auto *list = new QListWidget(&dlg);
    list->setObjectName(QStringLiteral("recovery-list"));
    // Each row is a title, a filename and a time. Left to its own size hint
    // the list clips all three and shows a horizontal scroll bar instead,
    // which is the least useful thing to do with a list of one short line.
    list->setMinimumWidth(420);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideMiddle);
    for (const Recovery::Orphan &o : found) {
        const QString where = o.origin.isEmpty() ? tr("never saved")
                                                 : QFileInfo(o.origin).fileName();
        list->addItem(tr("%1 — %2, autosaved %3")
                              .arg(o.title, where,
                                   o.savedAt.toString(QStringLiteral("d MMM HH:mm"))));
    }
    list->setCurrentRow(0);
    outer->addWidget(list, 1);

    // Three outcomes, not two: Discard is destructive, so it must not be the
    // dialog's reject — closing the dialog has to leave the work where it is,
    // or a stray Escape loses it. The third outcome rides on a property
    // rather than on a second result code, because studioRunner answers
    // yes-or-no and a test's runner does not go through exec() at all, so
    // QDialog::result() is not a value this can read.
    const QString discarding = QStringLiteral("discard");
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Discard | QDialogButtonBox::Open,
                                         &dlg);
    buttons->button(QDialogButtonBox::Open)->setText(tr("Recover"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons->button(QDialogButtonBox::Discard), &QAbstractButton::clicked, &dlg,
            [&dlg, discarding] {
                dlg.setProperty(discarding.toLatin1(), true);
                dlg.accept();
            });
    outer->addWidget(buttons);

    const bool acted = studioRunner(&dlg);
    const Recovery::Orphan chosen = found.at(qBound(0, list->currentRow(), found.size() - 1));

    if (!acted) {
        // Closed rather than answered. The snapshot stays exactly where it is
        // and the next start offers it again.
        setHint(tr("%1 unsaved document(s) are still waiting to be recovered")
                        .arg(found.size()));
    } else if (dlg.property(discarding.toLatin1()).toBool()) {
        Recovery::discard(chosen);
        setHint(tr("Discarded the autosaved copy of %1").arg(chosen.title));
    } else {
        Document d;
        QVector<int> selection;
        QString error;
        if (Jai::load(chosen.snapshot, &d, &selection, &error)) {
            m_editor->reset(d, chosen.origin);
            m_editor->setSelection(selection);
            // Dirty on purpose. The snapshot is *not* what is on disk at
            // chosen.origin — that is the whole reason it exists — so the
            // window must not claim the recovered document is saved.
            m_editor->touch();
            m_canvas->fitPage();
            updateTitle();
            setHint(tr("Recovered %1 — save it where you want it").arg(chosen.title));
            Recovery::discard(chosen);
        } else {
            setHint(tr("Could not read the autosaved copy: %1").arg(error));
        }
    }
    return found.size();
}

// --------------------------------------- the Startup Assistant, recents ---

QStringList MainWindow::recentFiles() const
{
    return Recent::load(Recent::path());
}

void MainWindow::noteRecent(const QString &path)
{
    if (path.isEmpty())
        return;
    Recent::note(path, Recent::path(), Prefs::current().recentLimit);
    rebuildRecentMenu();
}

void MainWindow::rebuildRecentMenu()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();

    const QStringList files = recentFiles();
    if (files.isEmpty()) {
        // The same disabled "(none)" the generated submenus get when the spec
        // states no members, so an empty Open Recent looks like every other
        // empty submenu rather than like a menu that failed to build.
        QAction *empty = m_recentMenu->addAction(tr("(none)"));
        empty->setEnabled(false);
        return;
    }

    for (const QString &path : files) {
        QAction *a = m_recentMenu->addAction(QFileInfo(path).fileName());
        a->setStatusTip(path);
        a->setToolTip(path);
        connect(a, &QAction::triggered, this, [this, path] {
            if (confirmDiscard())
                openFile(path);
        });
    }
    m_recentMenu->addSeparator();
    QAction *forget = m_recentMenu->addAction(tr("Clear the list"));
    connect(forget, &QAction::triggered, this, [this] {
        Recent::clear(Recent::path());
        rebuildRecentMenu();
        setHint(tr("Open Recent — the list is empty"));
    });
}

// ------------------------------------------- Restore Last Session, g. 16 ---

QStringList MainWindow::sessionFiles() const
{
    return Session::load(Session::path()).documents;
}

void MainWindow::noteSession(const QString &path)
{
    if (path.isEmpty())
        return;
    Session::note(path, Session::path());
    updateSessionAction();
}

void MainWindow::forgetSession(const QString &path)
{
    if (path.isEmpty())
        return;
    Session::forget(path, Session::path());
    updateSessionAction();
}

void MainWindow::updateSessionAction()
{
    QAction *a = menuAction(QStringLiteral("File ▸ Restore Last Session"));
    if (!a)
        return;
    const bool any = !sessionFiles().isEmpty();
    a->setEnabled(any);
    // The disabled item still has to say *why*, because a greyed item with no
    // explanation is indistinguishable from one that is broken. §12.6's hint
    // bar is where the window answers that everywhere else.
    a->setStatusTip(any ? tr("Reopen the drawing you were last working on")
                        : tr("Restore Last Session — there is no saved session yet"));
}

bool MainWindow::restoreLastSession()
{
    const QStringList documents = sessionFiles();
    if (documents.isEmpty()) {
        setHint(tr("There is no saved session to restore"));
        return false;
    }
    if (!confirmDiscard())
        return false;
    // "This option opens the file you most recently saved" — the head of the
    // list, which is what Session::note() keeps it sorted by. One document,
    // not all of them: this window holds one drawing at a time, and the rest
    // of the list is what File ▸ Open Recent ▸ is for.
    const QString path = documents.first();
    if (!openFile(path))
        return false;
    setHint(tr("Restored %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool MainWindow::offerStartScreen()
{
    // Restoring is tried first and wins, because g. 16 is "instead of
    // launching the Startup Assistant". An empty session falls through to the
    // Assistant rather than leaving a blank window with nothing offered: the
    // preference says what to do when there *is* something to restore, and
    // answering it with silence when there is not would make a first run with
    // the box ticked look like a failed launch.
    if (Prefs::current().restoreLastSession && restoreLastSession())
        return true;
    // The preference is tested here and not inside showStartScreen(), because
    // File ▸ Start Screen… is somebody asking for the Assistant and the one
    // person who most needs it to open is the one who turned it off and wants
    // it back.
    return Prefs::current().showStartScreen && showStartScreen();
}

QVector<Templates::Entry> MainWindow::templates() const
{
    return Templates::all(Templates::directory());
}

bool MainWindow::newFromTemplate(const Templates::Entry &e)
{
    if (!confirmDiscard())
        return false;
    Document d;
    QString error;
    if (!Templates::document(e, &d, &error)) {
        QMessageBox::critical(this, tr("Could not use template"), error);
        return false;
    }
    // reset() with **no path**, which is the whole of what makes a template a
    // template here: the window never adopts the file it came from, so Ctrl+S
    // out of habit cannot write the drawing over the sample it was made from.
    // Nor is it noted as a recent or a session document — nobody opened a
    // drawing, they started one.
    m_editor->reset(d);
    m_canvas->fitPage();
    setHint(tr("New drawing from \"%1\"").arg(e.name));
    updateTitle();
    return true;
}

QString MainWindow::saveAsTemplate(const QString &name)
{
    QString wanted = name;
    if (wanted.isEmpty()) {
        // The document's own title, which is what the Assistant will show the
        // row as. Suggested and not imposed: `untitled-1` is a fine file name
        // and a useless thing to find in a template list.
        wanted = textChooser(tr("Save As Template"), tr("Template name:"),
                             m_editor->doc().title);
        if (wanted.isEmpty())
            return {};
    }
    QString error;
    const QString path =
            Templates::save(wanted, m_editor->doc(), Templates::directory(), &error);
    if (path.isEmpty()) {
        QMessageBox::critical(this, tr("Could not save template"), error);
        return {};
    }
    // The document in the window is untouched — not renamed, not marked saved,
    // not given the template's path. Saving a template is a copy out, and a
    // drawing that came to look saved because a template was written from it
    // is a drawing somebody will close without saving.
    setHint(tr("Template \"%1\" saved").arg(QFileInfo(path).completeBaseName()));
    return path;
}

namespace {

/** Modality for a surface that is not a window.
 *
 *  `QWidget::setWindowModality()` is for windows, and since JAN-536 the welcome
 *  surface is deliberately not one — `showStartScreen()` says why. So the input
 *  it ought to be swallowing is swallowed here: anything pointed or typed at
 *  the window it sits in, unless it is aimed at the surface itself.
 *
 *  Scoped to that one window on purpose. The Assistant's own Open… file dialog,
 *  a combo popup inside it and a message box are each a window of their own and
 *  have to keep working — a modality that stops Browse answering is not
 *  modality, it is a hang. */
class SurfaceModality : public QObject
{
public:
    explicit SurfaceModality(QWidget *surface)
        : m_surface(surface)
    {
        qApp->installEventFilter(this);
    }
    ~SurfaceModality() override { qApp->removeEventFilter(this); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
        case QEvent::ContextMenu:
        // Qt blocks a window-manager close on a window a modal dialog is over,
        // and this has to keep doing that: a window shut from under a nested
        // event loop leaves the loop running over nothing.
        case QEvent::Close:
            break;
        default:
            return QObject::eventFilter(watched, event);
        }
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || !m_surface)
            return QObject::eventFilter(watched, event);
        if (widget->window() != m_surface->window())
            return QObject::eventFilter(watched, event);
        if (widget == m_surface || m_surface->isAncestorOf(widget))
            return QObject::eventFilter(watched, event);
        return true;
    }

private:
    QPointer<QWidget> m_surface;
};

/** Holds the welcome surface in the middle of its host, and keeps it there
 *  while the window settles into the size the compositor gives it.
 *
 *  The recomputation is the half of "centred" that is easy to leave out. A
 *  centre worked out once, in `showStartScreen()`, is worked out before the
 *  toplevel has been configured — the window is at its minimum or at whatever
 *  Qt laid out first, and the centre of that is not the centre of what Jan ends
 *  up looking at. A surface placed once would sit up and to the left of the
 *  middle, which is exactly as off-centre as the thing JAN-509's item 8
 *  complains about. */
class WelcomePlacement : public QObject
{
public:
    WelcomePlacement(QWidget *host, QWidget *surface)
        : m_host(host)
        , m_surface(surface)
        , m_want(surface->size())
    {
        if (m_host)
            m_host->installEventFilter(this);
        place();
    }

    void place()
    {
        if (!m_host || !m_surface)
            return;
        m_surface->setGeometry(StartScreen::placeCentred(m_host->size(), m_want,
                                                         m_surface->minimumSizeHint()));
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_host && event->type() == QEvent::Resize)
            place();
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QWidget> m_host;
    QPointer<QWidget> m_surface;
    QSize m_want;
};

} // namespace

bool MainWindow::showStartScreen()
{
    const QString filter = QStringLiteral("%1 (*.jai)").arg(QString::fromUtf8(App::kName));
    StartScreen dlg(
            recentFiles(), templates(),
            [this, filter] { return openChooser ? openChooser(tr("Open"), filter) : QString(); },
            Prefs::current().showStartScreen, this);

    // JAN-536, applying JAN-509's item 8: *"I noticed the welcome popup isnt
    // centred any more. Don't like it. Put it back in the centre."*
    //
    // Centring it is not a matter of calling `move()`. A Wayland client cannot
    // position its own toplevels — Qt accepts `move()` on one, applies the size,
    // silently drops the position and reports success — which is the whole of
    // JAN-269 and is written out at length on `FloatingPanel` in StudioDock.h.
    // So a dialog's position is the compositor's to grant, and measured on the
    // installed build Hyprland was granting it: the surface came back dead
    // centre of the window, by luck rather than by anything this code did. The
    // ask is for a surface that is centred *because we centred it*, so the
    // welcome screen stops being a toplevel and becomes a child of the window's
    // own central widget, where `setGeometry()` is Qt's arithmetic and owes the
    // compositor nothing.
    //
    // The host is the central widget and so the centre is the **window's**,
    // which is what item 8 asks for in those words. PAGEdesigner centres its
    // Assistant on the canvas area instead, and for a reason of its own —
    // JAN-452 had put the surface there to keep it clear of the page. There is
    // no such history here and no reason to move what Jan is already looking at
    // off the middle of the window.
    //
    // `studioRunner` still runs it, unchanged: the default is `exec()`, which
    // on a `Qt::Widget` dialog shows it inside its parent and spins the same
    // nested loop, and every test that stands in for the runner keeps working.
    QWidget *host = centralWidget();
    if (host) {
        dlg.setWindowFlags(Qt::Widget);
        dlg.setParent(host);
        dlg.raise();
    }
    // Declared after the flag change, so the size it remembers is the one the
    // dialog's own constructor chose rather than a child widget's default.
    WelcomePlacement placement(host, &dlg);
    // `setWindowModality()` does nothing for a widget that is not a window, and
    // a welcome screen you can click straight past into the page behind is a
    // nested event loop waiting to be re-entered.
    SurfaceModality modal(&dlg);

    const bool accepted = studioRunner(&dlg);

    // Out of the host before this stack-allocated dialog goes out of scope, so
    // the order of destruction is ours rather than the parent's.
    dlg.hide();
    dlg.setParent(nullptr);

    // Written on both outcomes, and before anything is acted on. Ticking the
    // box and then pressing "Start with a blank page" is the clearest way
    // anybody says "do not show me this again", and it is the one an
    // accept-only write would throw away.
    if (dlg.showAtStartup() != Prefs::current().showStartScreen) {
        Prefs::Settings s = Prefs::current();
        s.showStartScreen = dlg.showAtStartup();
        applyPreferences(s);
    }

    if (!accepted)
        return false;

    const StartScreen::Choice choice = dlg.choice();
    switch (choice.what) {
    case StartScreen::Choice::What::NewPage:
        newDocument(choice.page);
        return true;
    case StartScreen::Choice::What::NewTemplate:
        return newFromTemplate(choice.templ);
    case StartScreen::Choice::What::OpenFile:
        return openFile(choice.path);
    case StartScreen::Choice::What::ReadGuide:
        // The Assistant closed itself to get out of the guide's way — see the
        // note on the Learn buttons. The blank page it leaves behind is the
        // one the window already had.
        if (!Help::open(choice.guide, this)) {
            setHint(tr("%1 is not in this build").arg(Help::title(choice.guide)));
            return false;
        }
        return true;
    case StartScreen::Choice::What::Nothing:
        break;
    }
    return false;
}

void MainWindow::showEvent(QShowEvent *e)
{
    QMainWindow::showEvent(e);
    if (m_dockSized || !m_dockSplitter || m_dockSplitter->width() <= 0)
        return;
    m_dockSized = true;
    // §2.1's 272px, as a division of a real width rather than a fixed region.
    const int keep = m_studio->isCollapsed() ? tk("region-dock-collapsed")
                                             : m_studio->openWidth();
    m_dockSplitter->setSizes(
            {qMax(0, m_dockSplitter->width() - keep - m_dockSplitter->handleWidth()), keep});
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!confirmDiscard()) {
        e->ignore();
        return;
    }
    // A clean exit, so the snapshots go. Recovery::Session's destructor
    // deliberately does *not* do this — see Recovery.h — because a destructor
    // runs on the way out of a crash as readily as on the way out of a close.
    if (m_recovery)
        m_recovery->finish();
    // §11.5: the layout in effect at exit is what opens next time, whichever
    // workspace it started from.
    m_workspaces.current = currentLayout();
    m_workspaces.currentName = m_workspaceName;
    // And the window's own size and place, which the layout does not carry
    // (JAN-981).
    m_workspaces.geometry = saveGeometry();
    Workspace::save(m_workspaces, Workspace::path());
    e->accept();
}

// -------------------------------------------------------- context toolbar ---

namespace {

/** The controls a tool's row actually shows, inherited ones first (§7.29). */
QVector<UiSpec::Control> rowControls(const UiSpec::ContextToolbar *t)
{
    QVector<UiSpec::Control> out;
    if (!t)
        return out;
    if (!t->extendsPrevious.isEmpty()) {
        for (const UiSpec::ContextToolbar &base : UiSpec::contextToolbars()) {
            if (base.id != t->extendsPrevious)
                continue;
            out = base.controls;
            UiSpec::Control sep;
            sep.isSeparator = true;
            out.push_back(sep);
            break;
        }
    }
    out += t->controls;
    return out;
}

} // namespace

void MainWindow::rebuildContextToolbar(const QString &toolId)
{
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarFor(toolId);
    // §7.1: the Pointer row depends on whether anything is selected, and now
    // there is a selection model to ask.
    if (toolId == QLatin1String("pointer") && !m_editor->selection().isEmpty()) {
        if (const UiSpec::ContextToolbar *selected =
                    UiSpec::contextToolbarById(QStringLiteral("pointer-object-s-selected")))
            spec = selected;
    }
    if (!spec) {
        m_contextToolbar->setMessage(
            QStringLiteral("No context toolbar in the spec for \"%1\"").arg(toolId));
        return;
    }

    // The status bar names the row that is actually showing, and this is the
    // only place that knows which §7.1 variant that is. Naming it in
    // selectTool() instead left the cell reading "Pointer — nothing selected"
    // over a row full of the selection's X/Y/W/H — and left it stale entirely
    // when the selection changed without the tool changing.
    if (m_toolName)
        m_toolName->setText(spec->title);

    QVector<UiSpec::Control> controls = rowControls(spec);
    m_overlay = overlayForSelection();

    // §8: the selection-type overlay is appended after a separator, whatever
    // tool is active. The text overlay is the exception the spec itself makes —
    // it *replaces* the row rather than appending to it, and that is done by
    // swapping to §7.28's row in selectTool rather than here.
    if (const UiSpec::SelectionOverlay *overlay = UiSpec::selectionOverlay(m_overlay)) {
        UiSpec::Control sep;
        sep.isSeparator = true;
        controls.push_back(sep);
        controls += overlay->controls;
    }

    m_contextToolbar->setControls(controls);
    wireContextToolbar(spec->tool);
}

QString MainWindow::overlayForSelection() const
{
    // §8's Export overlay row, ahead of the objects because the overlay
    // selection and the object selection are exclusive (FORMATS §34.4): while
    // a region is the selected thing there is nothing in `selection()` for the
    // rows below to be about. The Print Overlay has no row of its own — §8
    // names one and not two — so it leaves the row alone.
    if (m_canvas && m_canvas->overlaySelected()) {
        return m_canvas->selectedOverlay() == Editor::OverlayKind::Export
                ? QStringLiteral("export-overlay")
                : QString();
    }

    const QVector<int> &sel = m_editor->selection();
    if (sel.isEmpty())
        return QString();
    if (sel.size() > 1)
        return QStringLiteral("multiple-selection");

    const Node *n = Doc::find(m_editor->doc(), sel.first());
    if (!n)
        return QString();
    // §8's Stencil overlay: a stencil is a path, so this is ahead of the
    // path/rect/ellipse row below rather than inside it.
    if (n->isStencil())
        return QStringLiteral("stencil");
    // §H's warp, ahead of the shape row for the same reason: a warped object is
    // still a rectangle or a text run, and while there is a warp on it the six
    // controls that edit the warp are the ones worth having. Format ▸ Warp ▸ is
    // how one goes on, so the row never has to be the only way back.
    if (Doc::warpActive(n->warp))
        return QStringLiteral("warped-object");
    switch (n->type) {
    case NodeType::Picture:
        return QStringLiteral("picture");
    case NodeType::Group:
        // §8 gives a replication its own overlay for the same reason it gives a
        // blend one, and it is suppressed under its own tool on the same terms
        // — §7.23's row carries all six of its controls, which the subset test
        // keeps true.
        if (n->isReplicate()) {
            return m_tool == QLatin1String("replicate") ? QString()
                                                        : QStringLiteral("replicate-group");
        }
        if (!n->isBlend())
            return QStringLiteral("group");
        // §8 gives a blend its own overlay — Blend Steps, Reverse, Fit to
        // Curve and Release are the four things you can do to a blend and to
        // nothing else. Under the Blend tool it is suppressed, because every
        // one of those four is already in §7.21's own row and appending it
        // would put them all on screen twice. The same argument the spec
        // itself makes about the text overlay, and there is a test that the
        // subset relation it rests on still holds.
        return m_tool == QLatin1String("blend") ? QString() : QStringLiteral("blend-group");
    case NodeType::Path:
    case NodeType::Rect:
    case NodeType::Ellipse:
    case NodeType::Line:
        return QStringLiteral("curve-shape");
    case NodeType::Text:
        // §8 says the text overlay replaces zones B and C of whatever row is
        // showing, which the text rows already do. Appending it as well would
        // put every text control on screen twice.
        return QString();
    }
    return QString();
}

void MainWindow::wireContextToolbar(const QString &rowTool)
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;

    // --- the small vocabulary of lookups the wiring below is written in ---

    const auto button = [bar](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QString::fromUtf8(label),
                             member ? QString::fromUtf8(member) : QLatin1String("")));
    };
    // The claim is here and not in the lookup: a button() that found a widget
    // of another type returns null, connects nothing, and must not count.
    const auto onClick = [this, bar](QAbstractButton *b, std::function<void()> run) {
        if (!b)
            return;
        connect(b, &QAbstractButton::clicked, this, [run] { run(); });
        bar->claim(b);
    };
    const auto onPick = [this, &button, &onClick](const char *label, const char *member,
                                                  std::function<void()> run) {
        onClick(button(label, member), std::move(run));
    };
    /** Every copy of a button, not only the first. §8's overlays are *appended*
     *  to whichever row is showing, so a control §7's row already carries is on
     *  screen twice when the selection matches — and control() stops at the
     *  first, which leaves the overlay's copy inert. Smart Sizing below does
     *  this for the same reason; these are the object actions that need it. */
    const auto onClickAll = [this, bar](const char *label, const char *member,
                                        std::function<void()> run) {
        for (QWidget *w : bar->allControls(QString::fromUtf8(label),
                                           member ? QString::fromUtf8(member)
                                                  : QLatin1String(""))) {
            if (auto *b = qobject_cast<QAbstractButton *>(w)) {
                connect(b, &QAbstractButton::clicked, this, [run] { run(); });
                bar->claim(b);
            }
        }
    };
    /** A `slide`'s field, read as a number when the user commits it. */
    const auto onSlide = [this, bar, ed](const char *label, std::function<void(qreal)> run) {
        auto *edit = qobject_cast<QLineEdit *>(bar->control(QString::fromUtf8(label)));
        if (!edit)
            return;
        // Dragging the popup slider retypes the field on every pixel, so the
        // whole sweep is named and collapses into one undo entry (Editor's
        // EditRun). Without it, Line Width from 1 to 20 was twenty entries.
        const QString key = QStringLiteral("context-row/") + QString::fromUtf8(label);
        connect(edit, &QLineEdit::textChanged, this, [ed, run, key](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (!ok)
                return;
            const Editor::EditRun one(ed, key);
            run(v);
        });
        bar->claim(edit);
    };
    /** A `swatch` already opens the colour dialog itself and stores the result
     *  in its `colour` property. Slots run in connection order, so this one —
     *  connected after construction — sees the colour the user just picked. */
    const auto onSwatch = [this, bar](const char *label, std::function<void(QColor)> run) {
        auto *b = qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)));
        if (!b)
            return;
        connect(b, &QAbstractButton::clicked, this, [b, run] {
            const QColor c = b->property("colour").value<QColor>();
            if (c.isValid())
                run(c);
        });
        bar->claim(b);
    };

    // --- Smart Sizing, wherever a row declares it (§7.2 #8, §7.4 #9, §8) ---
    //
    // Three declarations, one mode: §7.2's row has it in zone A, §7.4's row has
    // it in zone A, and §8's Multiple selection overlay appends a third copy on
    // top of whichever of those is showing. allControls() rather than control()
    // for exactly that reason — two toggles for one piece of state have to move
    // together or the row contradicts itself.
    for (QWidget *w : bar->allControls(QStringLiteral("Smart Sizing"))) {
        auto *tgl = qobject_cast<QAbstractButton *>(w);
        if (!tgl)
            continue;
        tgl->setChecked(canvas->smartSizing());
        connect(tgl, &QAbstractButton::toggled, this, [this, canvas](bool on) {
            if (m_syncingRow)
                return;
            canvas->setSmartSizing(on);
            syncSmartSizing();
            setHint(on ? tr("Smart Sizing on — resize, rotate or shear several objects and "
                            "they keep their positions relative to one another; Alt toggles "
                            "it for one gesture, Ctrl scales each about its own centre")
                       : tr("Smart Sizing off — a resize scales the whole selection, spacing "
                            "and all"));
        });
        bar->claim(tgl);
    }

    // --- appearance, wherever a row declares it ---

    onSwatch("Line Colour", [ed, canvas](QColor c) {
        ed->setStrokePaint(Doc::Paint::solid(c));
        Doc::Stroke s = canvas->strokeStyle();
        s.paint = Doc::Paint::solid(c);
        canvas->setStrokeStyle(s);
    });
    onSwatch("Fill Colour", [ed, canvas](QColor c) {
        ed->setFill(Doc::Paint::solid(c));
        canvas->setFillPaint(Doc::Paint::solid(c));
    });
    // The field is in points — "0–200 pt" — and the document is in pixels of
    // 1/96 inch, so this is a conversion and not a copy.
    onSlide("Line Width", [ed, canvas](qreal pt) {
        const qreal px = Geom::fromUnit(pt, Geom::Unit::Pt);
        ed->setStrokeWidth(px);
        Doc::Stroke s = canvas->strokeStyle();
        s.width = px;
        s.hairline = false;
        canvas->setStrokeStyle(s);
    });
    // §§7.7–7.10 #4's Line Style, on whichever curve-tool row is showing. Sits
    // here with Line Colour and Line Width because it is the third statement
    // the same four rows make about the line they draw.
    wireLineStyleRow(rowTool);
    // Object opacity — except on the Brush and Flood rows, where §7.16 #5's
    // Opacity is the brush's own paint and §7.13 #6's is the next flood's fill.
    // One label, three rows, three meanings, and the spec says which is which.
    if (rowTool != QLatin1String("brush") && rowTool != QLatin1String("flood"))
        onSlide("Opacity", [ed](qreal v) { ed->setOpacity(qBound(0.0, v / 100.0, 1.0)); });
    // §7.10 #9's Join, the Straight Line row's `drop` (JAN-1040). Asked for as
    // a drop because §8's curve overlay has a `split` of the same label that
    // means a boolean, and wirePictureRows wires that one. The edit is the Line
    // panel's own — same undo name, same stroke field — plus the style the
    // next line is drawn with, which is what this row's Line Width also sets.
    if (auto *join = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Join")))) {
        static const QList<QPair<QString, Qt::PenJoinStyle>> joins = {
                {QStringLiteral("Mitre"), Qt::MiterJoin},
                {QStringLiteral("Round"), Qt::RoundJoin},
                {QStringLiteral("Bevel"), Qt::BevelJoin}};
        // Opened on what the next line will really be drawn with, and set before
        // the connect so a row rebuild is not recorded as an edit.
        for (const auto &j : joins) {
            if (j.second == canvas->strokeStyle().join) {
                const int at = join->findText(j.first);
                if (at >= 0)
                    join->setCurrentIndex(at);
            }
        }
        connect(join, &QComboBox::currentTextChanged, this, [this, ed, canvas](const QString &name) {
            if (m_syncingRow)
                return;
            for (const auto &j : joins) {
                if (j.first != name)
                    continue;
                const Qt::PenJoinStyle style = j.second;
                ed->mutateStroke(QStringLiteral("Line join"), QString(),
                                 [style](Doc::Stroke &s) { s.join = style; });
                Doc::Stroke s = canvas->strokeStyle();
                s.join = style;
                canvas->setStrokeStyle(s);
                return;
            }
        });
        bar->claim(join);
    }
    // §7's Fill Type drop-down, where a row has one: the gradient kinds, and
    // §7.14's Vector, which is a tile rather than a ramp.
    if (auto *fillType = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Fill Type")))) {
        connect(fillType, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
            static const QHash<QString, Doc::Paint::Kind> kinds = {
                    {QStringLiteral("None"), Doc::Paint::None},
                    {QStringLiteral("Solid"), Doc::Paint::Solid},
                    {QStringLiteral("Linear"), Doc::Paint::Linear},
                    {QStringLiteral("Radial"), Doc::Paint::Radial},
                    {QStringLiteral("Elliptical"), Doc::Paint::Elliptical},
                    {QStringLiteral("Conical"), Doc::Paint::Conical},
                    {QStringLiteral("Square"), Doc::Paint::Square},
                    {QStringLiteral("Three Colour"), Doc::Paint::ThreeColour},
                    {QStringLiteral("Four Colour"), Doc::Paint::FourColour},
                    {QStringLiteral("Mesh"), Doc::Paint::Mesh}};
            if (name.startsWith(QLatin1String("Vector"), Qt::CaseInsensitive)) {
                // The pattern the Fill tool opens on; the Swatch panel's Vector
                // gallery is where another one is chosen.
                if (const Doc::Pattern *tile =
                            Patterns::byName(Patterns::builtIn(), Patterns::defaultName())) {
                    ed->setFillPattern(*tile);
                    setHint(tr("Vector fill — \"%1\"; Scale, Spacing, Rotation and Recolour "
                               "are on this row")
                                    .arg(tile->name));
                }
                return;
            }
            // §7.14's two pixel fills. Same shape as Vector above — this row
            // opens the type on one entry and the Swatch panel's gallery is
            // where another is chosen — and the one difference is where the
            // definition comes from: a bitmap's pixels have to enter the
            // document, a plasma's field rides in the paint (FORMATS §§13.13–14).
            if (name.startsWith(QLatin1String("Bitmap"), Qt::CaseInsensitive)) {
                const QString texture = Textures::defaultName();
                const Doc::Bitmap *entry =
                        Textures::byName(Textures::builtIn(), texture);
                if (!entry)
                    return;
                ed->setFillBitmap(*entry, Textures::pixels(texture));
                setHint(tr("Bitmap fill — \"%1\"; Scale and Rotation are on this row, and "
                           "the Swatch panel's Bitmap gallery has eleven more")
                                .arg(texture));
                return;
            }
            if (name.startsWith(QLatin1String("Plasma"), Qt::CaseInsensitive)) {
                if (const Doc::Paint *field =
                            Textures::plasmaByName(Textures::defaultPlasmaName())) {
                    ed->setFillPlasma(*field);
                    setHint(tr("Plasma fill — \"%1\"; Scale is on this row, and the Swatch "
                               "panel's Plasma gallery has eleven more")
                                    .arg(field->plas.name));
                }
                return;
            }
            for (auto it = kinds.cbegin(); it != kinds.cend(); ++it) {
                if (!name.startsWith(it.key(), Qt::CaseInsensitive))
                    continue;
                ed->setFillGradientKind(it.value());
                Doc::Paint probe;
                probe.kind = it.value();
                // The three patch kinds are the only entries whose controls are
                // not on this row: their fill path is corners on the canvas, so
                // the hint is where the Fill tool is named.
                if (probe.isPatch()) {
                    setHint(tr("%1 fill — the Fill tool's corner handles aim it, one per "
                               "colour, and the Colour panel's stops are those colours")
                                    .arg(it.key()));
                }
                return;
            }
            // Every value §7.14 #1 lists is above. This is for a value the spec
            // grows that the model has not: the drop-down's entries are read out
            // of `spec/ui-spec.json`, so the two can get out of step in that one
            // direction without anything failing to build.
            setHint(tr("Fill Type — this build does not know \"%1\"").arg(name));
        });
        bar->claim(fillType);
    }

    // §7.14 #8–#11, the four controls a textured fill has and a ramp has not.
    // Each edits only the paints that already are one (Editor does that), so
    // they are harmless on a row whose object is filled with a solid — and #8
    // and #10 are **one pair of controls over three fill types** rather than a
    // pair each, which is what the spec's Notes cells describe and what
    // `Editor::setFillScale`/`setFillRotation` implement (FORMATS §13.13).
    //
    // Scoped to the Fill row by name, and that is load-bearing rather than
    // tidy: `Scale` and `Rotation` are labels the Insert Picture and Crop rows
    // carry too, and an unscoped lookup wired the *picture's* Scale spin to the
    // pattern's. Found by theInertPictureControlsAreTheOnesWeSaidTheyAre, which
    // reads the claimed labels off the bar for exactly this.
    if (rowTool == QLatin1String("fill")) {
        // Whether a `spin` row becomes a QSpinBox or a QDoubleSpinBox is the
        // spec's decision, not this wiring's — Scale and Spacing are whole
        // percentages, Rotation states tenths of a degree — so this takes
        // either. Nothing here re-states a range: the builder read it out of
        // the Values cell, and a second copy would be a second place to be
        // wrong.
        const auto fillSpin = [this, bar, ed](const char *label,
                                              void (Editor::*setter)(qreal), qreal toValue) {
            QWidget *w = bar->control(QString::fromUtf8(label));
            if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
                connect(d, &QDoubleSpinBox::valueChanged, this,
                        [this, ed, setter, toValue](double v) {
                            if (m_syncingRow)
                                return;
                            (ed->*setter)(v * toValue);
                        });
                bar->claim(d);
            } else if (auto *i = qobject_cast<QSpinBox *>(w)) {
                connect(i, &QSpinBox::valueChanged, this,
                        [this, ed, setter, toValue](int v) {
                            if (m_syncingRow)
                                return;
                            (ed->*setter)(v * toValue);
                        });
                bar->claim(i);
            }
        };
        // The spec's Scale and Spacing are percentages and the model's are
        // multipliers, so this is a conversion and not a copy — the same shape
        // the Line Width field has.
        fillSpin("Scale", &Editor::setFillScale, 0.01);
        fillSpin("Spacing", &Editor::setFillPatternSpacing, 0.01);
        fillSpin("Rotation", &Editor::setFillRotation, 1.0);

        const auto recolour = [this, bar](const char *member, void (Editor::*setter)(const QColor &)) {
            auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Recolour"), QString::fromUtf8(member)));
            if (!b)
                return;
            connect(b, &QAbstractButton::clicked, this, [this, b, setter] {
                const QColor start = b->property("colour").value<QColor>();
                const QColor c = QColorDialog::getColor(start.isValid() ? start : Qt::black, this,
                                                        tr("Pattern colour"),
                                                        QColorDialog::ShowAlphaChannel);
                if (!c.isValid())
                    return;
                b->setProperty("colour", c);
                (m_editor->*setter)(c);
            });
            bar->claim(b);
        };
        recolour("ink", &Editor::setFillPatternInk);
        recolour("paper", &Editor::setFillPatternPaper);
    }

    // --- the object actions of the Pointer row (§7.1) ---

    // onClickAll, not onClick: §8's Multiple selection overlay re-declares
    // Group, the Group overlay re-declares Ungroup and the Curve/shape overlay
    // re-declares Convert to Curves, so each is on screen twice whenever its
    // selection is the one showing.
    onClickAll("Group", nullptr, [ed] { ed->groupSelection(); });
    onClickAll("Ungroup", nullptr, [ed] { ed->ungroupSelection(); });
    onClickAll("Convert to Curves", nullptr, [this, ed] {
        const int n = ed->convertSelectionToCurves();
        setHint(tr("Convert to Curves — %1 object(s)").arg(n));
    });
    // §8's curve/shape overlay carries the same command as Tools ▸ Create
    // Contour…, dialog and all: a contour has five settings and none of them
    // has a defensible silent default.
    onClick(button("Create Contour"), [this] { openCreateContour(); });
    // §7.1 #9's Options, which the spec itself describes as "opens
    // preferences" — the document-level row, the one showing when nothing is
    // selected.
    onClick(button("Options"), [this] { openPreferences(); });
    // §7.1 #8's Overlays drop. Three-way, and it is the *same* state the
    // standard toolbar's split control shows — one setting with two faces,
    // not two settings to keep in step.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Overlays")))) {
        drop->setCurrentText(overlayChoice());
        connect(drop, &QComboBox::currentTextChanged, this,
                [this](const QString &name) { setOverlayChoice(name); });
        bar->claim(drop);
    }
    // §7.1 #2 and §7.25 #14 — g. 20 reaches the drawing scale from the context
    // toolbar with the Pointer tool selected, and the Dimension row carries
    // the same button because a dimension line is what reads the scale back.
    // One lookup serves both: the row that has the label gets the wiring.
    onClick(button("Drawing Scale"), [this] { openDrawingScale(); });
    onPick("Order", "front", [ed] { ed->reorderSelection(Editor::Order::Front); });
    onPick("Order", "forward", [ed] { ed->reorderSelection(Editor::Order::Forward); });
    onPick("Order", "backward", [ed] { ed->reorderSelection(Editor::Order::Backward); });
    onPick("Order", "back", [ed] { ed->reorderSelection(Editor::Order::Back); });
    // Align and Distribute are §7.2's and §8's both, and the overlay's copies
    // are the only ones on screen under every tool but the Pointer — so these
    // wire every copy. Until the overlay named its members they could not be
    // wired at all: six Align buttons and two Distribute buttons sat on the
    // Rotate row doing nothing (JAN-806).
    onClickAll("Align", "left", [ed] { ed->alignSelection(Editor::Align::Left); });
    onClickAll("Align", "centre-h", [ed] { ed->alignSelection(Editor::Align::HCentre); });
    onClickAll("Align", "right", [ed] { ed->alignSelection(Editor::Align::Right); });
    onClickAll("Align", "top", [ed] { ed->alignSelection(Editor::Align::Top); });
    onClickAll("Align", "centre-v", [ed] { ed->alignSelection(Editor::Align::VCentre); });
    onClickAll("Align", "bottom", [ed] { ed->alignSelection(Editor::Align::Bottom); });
    onClickAll("Distribute", "horizontal", [ed] { ed->distributeSelection(true); });
    onClickAll("Distribute", "vertical", [ed] { ed->distributeSelection(false); });
    onPick("Flip", "horizontal",
           [ed] { ed->transformAboutCentre(Geom::scale(-1, 1), tr("Flip Horizontal")); });
    onPick("Flip", "vertical",
           [ed] { ed->transformAboutCentre(Geom::scale(1, -1), tr("Flip Vertical")); });
    if (auto *lock = button("Lock")) {
        lock->setChecked(false);
        connect(lock, &QAbstractButton::toggled, this,
                [ed](bool on) { ed->setSelectionLocked(on); });
        bar->claim(lock);
    }
    // Not on the Fill row: its only field of these names is §7.14 #10's
    // Rotation, which is the *pattern's* angle and not the object's. Wiring
    // both to one spin box made the object turn when the pattern was meant to,
    // and the sync below then wrote the object's 0° back over the −45 the user
    // had just typed.
    m_rowOwnsGeometry = rowTool != QLatin1String("fill");
    if (m_rowOwnsGeometry)
        wirePointerGeometry();

    // --- the Node tool (§7.2) ---

    onPick("Node type", "Sharp", [canvas] { canvas->nodeSetKind(Curve::Kind::Sharp); });
    onPick("Node type", "Smooth", [canvas] { canvas->nodeSetKind(Curve::Kind::Smooth); });
    onPick("Node type", "Symmetric", [canvas] { canvas->nodeSetKind(Curve::Kind::Symmetric); });
    // "Smart" is the spec's auto mode; with no stored node type to be smart
    // about, it means the same as Smooth here. Said out loud rather than left
    // as a button that looks like it does something else.
    onPick("Node type", "Smart", [canvas] { canvas->nodeSetKind(Curve::Kind::Smooth); });

    onClick(button("Add Node"), [canvas] { canvas->nodeAdd(); });
    onClick(button("Delete Node"), [canvas] { canvas->nodeDelete(); });
    onClick(button("Join Curves"), [canvas] { canvas->nodeJoin(); });
    onClick(button("Break Curve"), [canvas] { canvas->nodeBreak(); });
    onClick(button("Reverse Curve"), [canvas] { canvas->nodeReverse(); });
    onClick(button("Select All Nodes"), [canvas] { canvas->nodeSelectAll(); });
    onClick(button("Average Nodes"), [canvas] { canvas->nodeAverage(true, true); });
    onSlide("Clean Curves", [canvas](qreal v) { canvas->nodeClean(v); });
    // §7.7 #10 and §7.16 #11 carry the same command as a `btn`, with no dial
    // of its own, so it cleans at the Node row's stated default of 20 — over
    // the stroke just drawn, which Select on Create left selected. The Node
    // row's copy is a field, so button() finds nothing there and claims nothing.
    onClick(button("Clean Curves"), [this, canvas] {
        if (!canvas->curveTarget()) {
            setHint(tr("Clean Curves — select a curve first"));
            return;
        }
        canvas->nodeClean(20);
    });

    // Close Curve belongs to three rows and means the same thing in all of
    // them: close what is being drawn, or what is selected.
    onClick(button("Close Curve"), [canvas] {
        if (canvas->penActive())
            canvas->closePenCurve();
        else
            canvas->nodeClose();
    });

    // --- the Pen tool's creation mode (§7.5) ---

    onPick("Creation Mode", "Smooth", [canvas] { canvas->setPenMode(CanvasView::PenMode::Smooth); });
    onPick("Creation Mode", "Smart", [canvas] { canvas->setPenMode(CanvasView::PenMode::Smart); });
    onPick("Creation Mode", "Line", [canvas] { canvas->setPenMode(CanvasView::PenMode::Line); });

    // --- the Pencil's fitting (§7.4), and the Brush's, which is the same ---

    onSlide("Smoothness", [canvas](qreal v) { canvas->setPencilSmoothness(v); });

    // --- §C's pressure profile: §7.7 #2 and §7.16 #6, one wiring ---
    //
    // The two rows carry the same control and set the same value, exactly as
    // their Smoothness sliders do (§7.16 #7): both are a statement about the
    // stroke the next drag will draw, and two that meant the same thing would
    // be two to keep in step. The Line panel's copy is the *selection's*
    // profile, which is a different question and is wired there.
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Pressure Profile")))) {
        // The built-ins *and* the document's My Profiles, which is the merge
        // `Pressure::names(d)` answers — read when the row is built, exactly
        // as the Brush row reads the document's brushes through
        // `Brushes::forCategory` (syncBrushRow). So a curve saved in the
        // Pressure panel is pickable here, and the row does not have to be
        // told when one is saved.
        box->clear();
        for (const QString &name : Pressure::names(&m_editor->doc()))
            box->addItem(name);
        const QString held = canvas->strokeStyle().profile;
        box->setCurrentIndex(qMax(0, int(Pressure::names(&m_editor->doc()).indexOf(held))));
        box->setToolTip(tr("Pressure Profile — the width the stroke carries along its length "
                           "(g. 58). The Pressure panel edits these and saves your own into "
                           "the document"));
        connect(box, &QComboBox::currentIndexChanged, this, [this, canvas](int at) {
            // Row 0 is `None` — the empty name, which is no profile rather
            // than a flat curve that happens to be 1 everywhere.
            const QString name =
                    at <= 0 ? QString() : Pressure::names(&m_editor->doc()).value(at);
            Doc::Stroke s = canvas->strokeStyle();
            s.profile = name;
            canvas->setStrokeStyle(s);
            setHint(name.isEmpty() ? tr("Pressure Profile — none; the stroke keeps one width")
                                   : tr("Pressure Profile — %1").arg(name));
        });
        bar->claim(box);
    }

    // --- §7.16's Brush row ---

    wireBrushRow(rowTool);

    // --- §8's Stencil overlay (g. 138) ---
    // The same two commands the object bar carries, which is the §9 rule the
    // spec states: the bar is a shortcut, not the only path.
    onClick(button("Lift Stencil"), [canvas] {
        canvas->runObjectBarCommand(QStringLiteral("Lift Stencil"));
    });

    // --- §8's Export overlay row (g. 166) ---
    // Three of the four go through `runObjectBarCommand` for the reason the
    // Stencil row above does: §9's own rule is that the bar is a shortcut and
    // not the only path, so the row and the bar have to be one implementation.
    // That is also the second path the two Make … Fill commands owed when they
    // landed (UI-SPEC §9).
    if (auto *field = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Export Name")))) {
        const Doc::Overlay &ov = m_editor->doc().exportOverlay;
        // Set before the connection, so opening the row on a named region does
        // not record the name it already has as an edit.
        field->setText(ov.name);
        field->setPlaceholderText(tr("the drawing's name"));
        connect(field, &QLineEdit::textEdited, this, [this](const QString &t) {
            m_editor->setOverlayName(Editor::OverlayKind::Export, t);
        });
        bar->claim(field);
    }
    onClick(button("Export"),
            [canvas] { canvas->runObjectBarCommand(QStringLiteral("Export")); });
    onClick(button("Make Bitmap Fill"),
            [canvas] { canvas->runObjectBarCommand(QStringLiteral("Make Bitmap Fill")); });
    onClick(button("Make Vector Fill"),
            [canvas] { canvas->runObjectBarCommand(QStringLiteral("Make Vector Fill")); });

    // --- §7.15's Transparency row ---
    wireTransparencyRow(rowTool);
    syncTransparencyRow(); // and showing what the selection is already wearing

    // --- §7.13's Flood row ---
    wireFloodRow(rowTool);
    syncFloodRow(); // the row opens showing what the next click will do

    // --- the five curve rows' Fill on Create / Select on Create ---
    wireCreateFlagRows(rowTool);
    syncCreateFlagRows(rowTool); // §6.4: the flags are the tool's, not the row's

    // --- §7.12's Shape Builder row ---
    wireShapeBuilderRow(rowTool);
    syncShapeBuilderRow(); // the row opens showing what the next gesture will do

    // --- §B's two rows (§7.25, §7.26) ---
    wireDimensionRow(rowTool);
    syncDimensionRow();
    wireConnectorRow(rowTool);
    syncConnectorRow();

    // --- §7.21's Blend row, and §8's Blend group overlay ---
    wireBlendRow();

    // --- §7.23's Replicate row, and §8's Replicate group overlay ---
    wireReplicateRow();

    // --- §8's Warped object overlay (§H, FORMATS §29) ---
    wireWarpRow();

    // --- pictures: §7.30, §7.20 and §8's Picture overlay ---
    wirePictureRows(rowTool);

    // --- the text rows (§§7.28–7.29) ---
    wireTextRow(rowTool);
    syncTextRow(); // the row opens showing what is actually selected

    // --- the effects row (§7.31) ---
    wireEffectsRow(rowTool);
    syncEffectsRow();
    syncBlendRow();
    syncReplicateRow();
    syncWarpRow();

    // --- the Presentation Camera row (§7.32) ---
    wireCameraRow(rowTool);
    if (rowTool == QLatin1String("pencil")) {
        if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Smoothness"))))
            edit->setText(QString::number(qRound(canvas->pencilSmoothness())));
    }
}

// ---------------------------------------------------------- effects row ---

namespace {

/** The member labels §7.31's three Parameter sliders are tagged with. Derived
 *  from the spec label, not written out here, so the spec stays the only place
 *  that says how many there are. */
QStringList parameterMembers()
{
    return {QStringLiteral("Parameter 1"), QStringLiteral("Parameter 2"),
            QStringLiteral("Parameter 3")};
}

} // namespace

void MainWindow::wireEffectsRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("filter-effects"))
        return;
    ContextBar *bar = m_contextToolbar;
    Editor *ed = m_editor;

    const auto button = [bar](const char *label) {
        return qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)));
    };
    const auto onClick = [this, bar](QAbstractButton *b, std::function<void()> run) {
        if (!b)
            return;
        connect(b, &QAbstractButton::clicked, this, [run] { run(); });
        bar->claim(b);
    };

    // Control 1: the stack itself. The index into the chosen effect is the
    // drop-down's row, so everything below reads it rather than keeping a
    // second copy of "which effect" that could fall out of step.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Effect")))) {
        connect(drop, &QComboBox::currentIndexChanged, this, [this](int) {
            if (!m_syncingRow)
                syncEffectsRow();
        });
        bar->claim(drop);
    }

    const auto currentEffect = [bar]() -> int {
        auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Effect")));
        return drop ? drop->currentIndex() : -1;
    };

    if (auto *toggle = button("Enable")) {
        connect(toggle, &QAbstractButton::toggled, this,
                [this, ed, currentEffect](bool on) {
                    if (m_syncingRow)
                        return;
                    ed->setEffectEnabled(currentEffect(), on);
                });
        bar->claim(toggle);
    }

    const QStringList members = parameterMembers();
    if (auto *up = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Move up / down"), QStringLiteral("Move up")))) {
        connect(up, &QAbstractButton::clicked, this, [this, ed, currentEffect] {
            ed->moveEffect(currentEffect(), -1);
            syncEffectsRow();
        });
        bar->claim(up);
    }
    if (auto *down = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Move up / down"), QStringLiteral("down")))) {
        connect(down, &QAbstractButton::clicked, this, [this, ed, currentEffect] {
            ed->moveEffect(currentEffect(), 1);
            syncEffectsRow();
        });
        bar->claim(down);
    }

    // Controls 4a–c: each slider takes the next parameter of the chosen
    // effect. Which parameter that is changes with the selection, so the key
    // is read off the widget at the moment of the edit rather than captured.
    for (int i = 0; i < members.size(); ++i) {
        auto *edit = qobject_cast<QLineEdit *>(
                bar->control(QStringLiteral("Parameter 1–3"), members.at(i)));
        if (!edit)
            continue;
        connect(edit, &QLineEdit::textChanged, this,
                [this, ed, edit, currentEffect](const QString &text) {
                    if (m_syncingRow)
                        return;
                    const QString key = edit->property("fxKey").toString();
                    if (key.isEmpty())
                        return;
                    bool ok = false;
                    const qreal v = text.toDouble(&ok);
                    if (ok)
                        ed->setEffectParam(currentEffect(), key, v,
                                           QStringLiteral("fx-%1").arg(key));
                });
        bar->claim(edit);
    }

    onClick(button("Edit…"), [this] { openFilterEffects(); });
    onClick(button("Remove"), [this, ed, currentEffect] {
        ed->removeEffect(currentEffect());
        syncEffectsRow();
    });
    onClick(button("Clear all"), [this, ed] {
        ed->clearEffects();
        syncEffectsRow();
    });
}

void MainWindow::syncEffectsRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || m_tool != QLatin1String("filter-effects"))
        return;
    auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Effect")));
    if (!drop)
        return;

    const QVector<Fx::Effect> stack = m_editor->selectionEffects();
    m_syncingRow = true;

    const int wanted = qBound(-1, drop->currentIndex(), stack.size() - 1);
    QStringList names;
    for (const Fx::Effect &e : stack)
        names << Fx::describe(e);
    if (names.isEmpty())
        names << tr("(no effects)");
    // Only refilled when the content actually changed: rebuilding the list on
    // every document change would reset the choice on every frame of a slider
    // drag, which is the one thing that must survive it.
    QStringList shown;
    for (int i = 0; i < drop->count(); ++i)
        shown << drop->itemText(i);
    if (shown != names) {
        drop->clear();
        drop->addItems(names);
    }
    drop->setCurrentIndex(stack.isEmpty() ? 0 : qMax(0, wanted));
    drop->setEnabled(!stack.isEmpty());

    const int index = stack.isEmpty() ? -1 : drop->currentIndex();
    const Fx::Effect *effect = index >= 0 && index < stack.size() ? &stack.at(index) : nullptr;

    if (auto *toggle = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Enable")))) {
        toggle->setEnabled(effect != nullptr);
        toggle->setChecked(effect ? effect->enabled : false);
    }

    const QVector<Fx::Param> schema = effect ? Fx::schema(effect->kind) : QVector<Fx::Param>();
    const QStringList members = parameterMembers();
    for (int i = 0; i < members.size(); ++i) {
        auto *edit = qobject_cast<QLineEdit *>(
                bar->control(QStringLiteral("Parameter 1–3"), members.at(i)));
        if (!edit)
            continue;
        if (i >= schema.size()) {
            // An effect with fewer than three parameters hides the spares. A
            // dead slider that looks live is worse than a missing one.
            edit->setProperty("fxKey", QString());
            edit->clear();
            edit->setToolTip(QString());
            edit->setEnabled(false);
            edit->setVisible(false);
            continue;
        }
        const Fx::Param &p = schema.at(i);
        edit->setVisible(true);
        edit->setEnabled(true);
        edit->setProperty("fxKey", p.key);
        edit->setProperty("slideMin", int(p.min));
        edit->setProperty("slideMax", int(p.max));
        edit->setToolTip(QStringLiteral("%1 — %2 to %3%4")
                                 .arg(p.label)
                                 .arg(p.min)
                                 .arg(p.max)
                                 .arg(p.suffix));
        edit->setText(QString::number(effect->value(p.key), 'f', p.isLength ? 1 : 0));
    }

    for (const char *label : {"Remove", "Edit…"}) {
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QString::fromUtf8(label))))
            b->setEnabled(!m_editor->selection().isEmpty());
    }
    if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Clear all"))))
        b->setEnabled(!stack.isEmpty());

    m_syncingRow = false;
}

// ------------------------------------------------------ the brush row (§7.16) ---

void MainWindow::wireBrushRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("brush"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;

    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Brush Category")))) {
        box->clear();
        box->addItems(Brushes::panelCategories());
        box->setCurrentText(m_brushCategory);
        connect(box, &QComboBox::currentTextChanged, this,
                [this](const QString &name) { syncBrushRow(name); });
        bar->claim(box);
    }

    // #4's Width is in points and the document is in pixels of 1/96 inch, so
    // this is a conversion and not a copy — the same arithmetic the Line
    // panel's own Width field does.
    if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Width")))) {
        edit->setText(QString::number(Geom::toUnit(canvas->brushWidth(), Geom::Unit::Pt), 'f', 1));
        connect(edit, &QLineEdit::textChanged, this, [canvas](const QString &text) {
            bool ok = false;
            const qreal pt = text.toDouble(&ok);
            if (ok)
                canvas->setBrushWidth(Geom::fromUnit(pt, Geom::Unit::Pt));
        });
        bar->claim(edit);
    }
    if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Opacity")))) {
        edit->setText(QString::number(qRound(canvas->brushOpacity())));
        connect(edit, &QLineEdit::textChanged, this, [canvas](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (ok)
                canvas->setBrushOpacity(v);
        });
        bar->claim(edit);
    }

    // #6's Pressure Profile is wired with the Pencil's, because it is the same
    // control saying the same thing (wireContextRow). Still not the brush's own
    // taper: a taper is a property of the brush and the same on every stroke
    // drawn with it, where a profile belongs to the stroke — so the two
    // multiply rather than one standing in for the other (FORMATS §35.3).

    // #8's Repeat maps a photo brush's bitmap along the stroke (FORMATS
    // §30.10). It sets the style the next stroke takes, like #4's Width and
    // #6's Profile beside it, rather than editing the selection — and it is
    // enabled only while the tool is holding a brush that has a bitmap to map,
    // which `syncBrushRow` decides because that is where the brush changes.
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Repeat")))) {
        box->clear();
        for (Doc::BrushRepeat r : Doc::allBrushRepeats())
            box->addItem(Doc::brushRepeatLabel(r));
        box->setCurrentIndex(
                qMax(0, int(Doc::allBrushRepeats().indexOf(canvas->strokeStyle().brushRepeat))));
        connect(box, &QComboBox::currentIndexChanged, this, [this, canvas](int at) {
            const QVector<Doc::BrushRepeat> all = Doc::allBrushRepeats();
            if (at < 0 || at >= all.size())
                return;
            Doc::Stroke s = canvas->strokeStyle();
            s.brushRepeat = all.at(at);
            canvas->setStrokeStyle(s);
            setHint(tr("Repeat — %1 maps a photo brush's bitmap along the stroke")
                            .arg(Doc::brushRepeatLabel(all.at(at))));
        });
        bar->claim(box);
    }

    syncBrushRow(m_brushCategory);
}

void MainWindow::syncBrushRow(const QString &category)
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;
    m_brushCategory = category;

    // #8's Repeat, before the gallery and not after it: it is a statement about
    // the brush the tool is *holding*, which is not always something in the
    // category being browsed, and the empty-category path below returns early.
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Repeat")))) {
        const Doc::BrushDef *held = Brushes::resolve(canvas->brushName(), &m_editor->doc());
        const bool maps = held && held->isPhoto();
        box->setEnabled(maps);
        box->setToolTip(maps ? tr("Repeat — how \"%1\"'s bitmap maps along the stroke "
                                  "(FORMATS §30.10)")
                                       .arg(held->name)
                             : tr("Repeat — maps a photo brush's bitmap along the stroke. "
                                  "\"%1\" is a nib and a rhythm, so it has none to map "
                                  "(FORMATS §30.1)")
                                       .arg(canvas->brushName()));
    }

    auto *gallery = qobject_cast<QToolButton *>(bar->control(QStringLiteral("Brush")));
    if (!gallery)
        return;
    // Claimed here, in a sync, because this is where the gallery gets its
    // menu: wireBrushRow calls this during the build, and a category with no
    // brushes yet still has a working gallery, saying so.
    bar->claim(gallery);

    const QVector<Doc::BrushDef> shown =
            Brushes::forCategory(m_editor->doc(), m_brushCategory);
    QMenu *menu = gallery->menu();
    if (!menu) {
        menu = new QMenu(gallery);
        Controls::showHintsOnHover(menu);
        gallery->setMenu(menu);
    }
    menu->clear();
    if (shown.isEmpty()) {
        // Two of the eight categories are the document's rather than the
        // library's, and both are empty until the drawing fills them. The other
        // six always have brushes in them.
        QAction *why = menu->addAction(tr("Nothing in %1 yet").arg(m_brushCategory));
        why->setEnabled(false);
        gallery->setText(tr("—"));
        return;
    }
    for (const Doc::BrushDef &b : shown) {
        QAction *a = menu->addAction(b.name);
        a->setIcon(QIcon(BrushGrid::thumbnail(b, 20, devicePixelRatioF())));
        // Composed, not authored: the labels here are the brush library, two
        // of whose eight categories are the *document's* and change while the
        // application is running. The sentence says what the brush is made of,
        // which is the one thing the name and the thumbnail do not.
        a->setToolTip(b.isPhoto() ? tr("Draw with %1 — a bitmap stamped along the stroke")
                                            .arg(b.name)
                                  : tr("Draw with %1 — a nib and a rhythm, sized by pressure")
                                            .arg(b.name));
        const QString name = b.name;
        connect(a, &QAction::triggered, this, [this, name] {
            m_canvas->setBrush(name);
            syncBrushRow(m_brushCategory);
            setHint(tr("Brush — %1").arg(name));
        });
    }

    // The button shows what the tool will actually draw with, which is not
    // always something in the category being browsed.
    const QString active = canvas->brushName();
    gallery->setText(active);
    if (const Doc::BrushDef *b = Brushes::resolve(active, &m_editor->doc()))
        gallery->setIcon(QIcon(BrushGrid::thumbnail(*b, 20, devicePixelRatioF())));
}

// ------------------------------------------------------------- blends (§H) ---

// ------------------------------------------------ transparency (§7.15) ---

namespace {

/** §7.15 #1's entries that this build has a transparency for, and which. The
 *  four ramp kinds are §13.2's — a gradient whose stops carry alpha — and
 *  `Bitmap` is §13.18's mask. Square, Three Colour and Four Colour are the
 *  gradient *types* §7.14's Fill Type does not have either (JAN-769), so they
 *  are named here by their absence rather than quietly behaving like Linear. */
const QHash<QString, Doc::Paint::Kind> &transparencyKinds()
{
    static const QHash<QString, Doc::Paint::Kind> kinds = {
            {QStringLiteral("Linear"), Doc::Paint::Linear},
            {QStringLiteral("Radial"), Doc::Paint::Radial},
            {QStringLiteral("Elliptical"), Doc::Paint::Elliptical},
            {QStringLiteral("Conical"), Doc::Paint::Conical}};
    return kinds;
}

} // namespace

void MainWindow::wireTransparencyRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("transparency"))
        return;
    ContextBar *bar = m_contextToolbar;
    Editor *ed = m_editor;
    if (!bar || !ed)
        return;

    // Opaque to clear — the gallery's own first cell, and the ramp §7.15's
    // defaults describe (Start Level 0, End Level 100, where a *level* is how
    // much transparency there is). The two ends are not read off #2 and #3
    // because those are not wired: see the note below them.
    const auto applyRamp = [this, ed](Doc::Paint::Kind kind) {
        ed->applyTransparencyRamp(kind, 1.0, 0.0);
        syncTransparencyRow();
    };

    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Transparency Type")))) {
        connect(box, &QComboBox::currentTextChanged, this,
                [this, ed, applyRamp](const QString &name) {
                    if (m_syncingRow)
                        return;
                    if (name.startsWith(QLatin1String("None"), Qt::CaseInsensitive)) {
                        ed->clearTransparency();
                        setHint(tr("Transparency — none; the objects are back to opaque"));
                        syncTransparencyRow();
                        return;
                    }
                    if (name.startsWith(QLatin1String("Bitmap"), Qt::CaseInsensitive)) {
                        applyTransparencyMask(Textures::defaultName());
                        return;
                    }
                    for (auto it = transparencyKinds().cbegin();
                         it != transparencyKinds().cend(); ++it) {
                        if (name.startsWith(it.key(), Qt::CaseInsensitive)) {
                            applyRamp(it.value());
                            return;
                        }
                    }
                    setHint(tr("Transparency Type — \"%1\" is a gradient type this build has "
                               "not got, for colour either (FEATURE-PARITY §D)")
                                    .arg(name));
                });
        bar->claim(box);
    }

    // #2 and #3, the ramp's two ends. A *level* here is how much transparency
    // there is — §7.15's defaults, Start 0 and End 100, are the opaque-to-clear
    // ramp `applyRamp` makes — where the panel's Level is the paint's overall
    // opacity. They are different fields as well as opposite readings: these
    // are the end stops' alphas and that one is `Paint::alpha`, which
    // multiplies them, so neither control can undo the other (FORMATS §13.18).
    const auto levelField = [this, bar, ed](const char *label, bool atEnd) {
        auto *edit = qobject_cast<QLineEdit *>(bar->control(QString::fromUtf8(label)));
        if (!edit)
            return;
        const QString key = QStringLiteral("context-row/") + QString::fromUtf8(label);
        connect(edit, &QLineEdit::textChanged, this, [this, ed, atEnd, key](const QString &t) {
            if (m_syncingRow)
                return;
            bool ok = false;
            const qreal v = t.toDouble(&ok);
            if (!ok)
                return;
            const Editor::EditRun one(ed, key);
            ed->setTransparencyLevel(atEnd, v);
        });
        bar->claim(edit);
    };
    levelField("Start Level", false);
    levelField("End Level", true);

    // #5.
    if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Reverse")))) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            const Doc::Node *n = ed->firstSelected();
            if (!n || !n->fill.isGradient()) {
                setHint(tr("Reverse — the selection has no transparency ramp to turn round"));
                return;
            }
            ed->reverseTransparency();
            syncTransparencyRow();
        });
        bar->claim(b);
    }

    // #4 and #6 are out of scope, with §7.14's own Mid stops and Spread, and
    // for the same two reasons: there is no stop editor in this build, and no
    // `spread` on `Doc::Paint` for any gradient to carry (FORMATS §13.18). They
    // are still looked up, because §7.15 disables them with the other three
    // when the type is Bitmap, so the disclosure is on the control itself —
    // the one place a person looks before clicking.
    const auto saysWhy = [bar](const char *label, const QString &why) {
        if (QWidget *w = bar->control(QString::fromUtf8(label)))
            w->setToolTip(why);
    };
    saysWhy("Mid stops", tr("Mid stops — not implemented yet: a ramp's middle stops need a stop "
                            "editor, and nothing in this build selects a stop (FORMATS §13)"));
    saysWhy("Spread", tr("Spread — not implemented yet: Pad, Repeat and Reflect need a spread "
                         "on Doc::Paint, which no gradient in this build has"));

    // #7's gallery, the mask library — the *same* library §7.14's Bitmap fill
    // browses, read as luminance (FORMATS §13.18). One list and not a second
    // one that would have held the same six generators.
    if (auto *gallery = qobject_cast<QToolButton *>(bar->control(QStringLiteral("Bitmap")))) {
        QMenu *menu = gallery->menu();
        if (!menu) {
            menu = new QMenu(gallery);
            Controls::showHintsOnHover(menu);
            gallery->setMenu(menu);
        }
        menu->clear();
        QVector<Doc::Bitmap> all = Textures::inDocument(ed->doc());
        all += Textures::builtIn();
        for (const Doc::Bitmap &b : all) {
            const QString name = b.name;
            QAction *a = menu->addAction(name);
            // Composed, like the brush library's: these labels are the mask
            // library, and the two of its entries that are the *document's*
            // change while the application runs. The sentence says what the
            // picture is used *as*, which is the thing its name does not —
            // light shows the object and dark hides it (FORMATS §13.18).
            a->setToolTip(tr("Fade the object out through %1 — the picture read as light and "
                             "dark, not as colour")
                                  .arg(name));
            connect(a, &QAction::triggered, this,
                    [this, name] { applyTransparencyMask(name); });
        }
        bar->claim(gallery);
    }

    // #8 and #9, the two knobs a mask has. Scoped to this row by name for the
    // reason the Fill row's pair is — `Scale` and `Rotation` are labels four
    // other rows carry, and an unscoped lookup once wired the picture's.
    const auto maskSpin = [this, bar, ed](const char *label, void (Editor::*setter)(qreal),
                                         qreal toValue) {
        QWidget *w = bar->control(QString::fromUtf8(label));
        if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
            connect(d, &QDoubleSpinBox::valueChanged, this,
                    [this, ed, setter, toValue](double v) {
                        if (m_syncingRow)
                            return;
                        (ed->*setter)(v * toValue);
                    });
            bar->claim(d);
        } else if (auto *i = qobject_cast<QSpinBox *>(w)) {
            connect(i, &QSpinBox::valueChanged, this, [this, ed, setter, toValue](int v) {
                if (m_syncingRow)
                    return;
                (ed->*setter)(v * toValue);
            });
            bar->claim(i);
        }
    };
    maskSpin("Scale", &Editor::setTransparencyScale, 0.01);
    maskSpin("Rotation", &Editor::setTransparencyRotation, 1.0);

    // #10.
    if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Remove")))) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            ed->clearTransparency();
            setHint(tr("Remove — the ramp and the mask are both off (FORMATS §13.18)"));
            syncTransparencyRow();
        });
        bar->claim(b);
    }
}

void MainWindow::applyTransparencyMask(const QString &texture)
{
    const Doc::Bitmap *entry = Textures::byName(Textures::builtIn(), texture);
    // A Document-category entry already carries its asset and brings no pixels;
    // a built-in is a generator and brings them. `pixels()` answers null for a
    // name the library has not got, which is exactly the first case.
    Doc::Bitmap mask = entry ? *entry : Doc::Bitmap();
    if (!entry) {
        for (const Doc::Bitmap &b : Textures::inDocument(m_editor->doc())) {
            if (b.name == texture) {
                mask = b;
                break;
            }
        }
    }
    if (mask.name.isEmpty() && mask.asset.isEmpty())
        return;
    m_editor->setTransparencyBitmap(mask, Textures::pixels(texture));
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Bitmap transparency — select an object first; the mask's pixels enter the "
                   "drawing with it"));
    } else {
        setHint(tr("Bitmap transparency — \"%1\" multiplies the object's own alpha; Scale and "
                   "Rotation are on this row")
                        .arg(texture));
    }
    syncTransparencyRow();
}

void MainWindow::syncTransparencyRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || m_tool != QLatin1String("transparency"))
        return;
    const Doc::Node *n = m_editor->firstSelected();
    const Doc::Bitmap mask = m_editor->selectionTransparency();
    const bool bitmap = n && n->masked();

    m_syncingRow = true;
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Transparency Type")))) {
        QString want = QStringLiteral("None");
        if (bitmap) {
            want = QStringLiteral("Bitmap");
        } else if (n && n->fill.isGradient()) {
            const QVector<Doc::Stop> stops = n->fill.rampStops();
            if (!qFuzzyCompare(stops.first().alpha + 1, stops.last().alpha + 1)) {
                for (auto it = transparencyKinds().cbegin(); it != transparencyKinds().cend();
                     ++it) {
                    if (it.value() == n->fill.kind)
                        want = it.key();
                }
            }
        }
        const int at = box->findText(want, Qt::MatchStartsWith);
        if (at >= 0)
            box->setCurrentIndex(at);
    }
    // §7.15, in the spec's own words: "Bitmap transparency values are not
    // editable along a path (g. 112): controls 2–6 disable when the type is
    // Bitmap." Five controls, named by the spec's numbers, greyed rather than
    // left live and inert — including the two that have no behaviour either
    // way, because the rule is about the *type* and not about what is wired.
    for (const char *label : {"Start Level", "End Level", "Mid stops", "Reverse", "Spread"}) {
        if (QWidget *w = bar->control(QString::fromUtf8(label)))
            w->setEnabled(!bitmap);
    }
    // And the mirror of it: the mask's own two knobs are live only when there
    // is a mask for them to turn.
    for (const char *label : {"Scale", "Rotation"}) {
        if (QWidget *w = bar->control(QString::fromUtf8(label)))
            w->setEnabled(bitmap);
    }
    // #2 and #3 read the ramp's end stops as levels, 0 opaque to 100 clear. A
    // fill that is not a ramp has no transparency at either end, so both say 0.
    const auto showLevel = [bar](const char *label, qreal alpha) {
        auto *edit = qobject_cast<QLineEdit *>(bar->control(QString::fromUtf8(label)));
        if (edit && !edit->hasFocus())
            edit->setText(QString::number(qRound((1.0 - alpha) * 100.0)));
    };
    if (n && n->fill.isGradient()) {
        const QVector<Doc::Stop> stops = n->fill.rampStops();
        showLevel("Start Level", stops.first().alpha);
        showLevel("End Level", stops.last().alpha);
    } else {
        showLevel("Start Level", 1.0);
        showLevel("End Level", 1.0);
    }
    if (auto *gallery = qobject_cast<QToolButton *>(bar->control(QStringLiteral("Bitmap")))) {
        if (bitmap && !mask.name.isEmpty())
            gallery->setText(mask.name);
    }
    const auto showSpin = [bar](const char *label, qreal v) {
        QWidget *w = bar->control(QString::fromUtf8(label));
        if (auto *d = qobject_cast<QDoubleSpinBox *>(w))
            d->setValue(v);
        else if (auto *i = qobject_cast<QSpinBox *>(w))
            i->setValue(qRound(v));
    };
    if (bitmap) {
        showSpin("Scale", mask.scale * 100.0);
        showSpin("Rotation", mask.rotation);
    }
    m_syncingRow = false;
}

void MainWindow::wireFloodRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("flood"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;

    // Every setting here edits one field of the Flood tool's own options and
    // nothing in the document: a flood is made by a click, and these decide
    // what that click will do. There is no selection to keep in step, which is
    // what makes this the shortest row in the window to wire and the easiest
    // one to wire to the wrong thing — see the header for the labels it shares.
    const auto edit = [this, canvas](const std::function<void(Flood::Options &)> &fn) {
        if (m_syncingRow)
            return;
        Flood::Options next = canvas->floodOptions();
        fn(next);
        canvas->setFloodOptions(next);
    };
    const auto field = [bar](const char *label) {
        return qobject_cast<QLineEdit *>(bar->control(QString::fromUtf8(label)));
    };
    const auto toggle = [bar](const char *label) {
        return qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)));
    };

    // #1 Tolerance and #6 Opacity are `slide`s, which are fields with a popup.
    if (auto *edit0 = field("Tolerance")) {
        connect(edit0, &QLineEdit::textChanged, this, [edit](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (ok)
                edit([v](Flood::Options &o) { o.tolerance = v; });
        });
        bar->claim(edit0);
    }
    // #6's Opacity is the next flood's *fill* opacity, which is the same place
    // a gradient's own alpha lives (FORMATS §13.2) — so it goes on the paint
    // the canvas is holding rather than on the selection.
    if (auto *opacity = field("Opacity")) {
        connect(opacity, &QLineEdit::textChanged, this, [this, canvas](const QString &text) {
            if (m_syncingRow)
                return;
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (!ok)
                return;
            Doc::Paint p = canvas->fillPaint();
            p.alpha = qBound(0.0, v / 100.0, 1.0);
            canvas->setFillPaint(p);
        });
        bar->claim(opacity);
    }

    // #2 Feature Size and #3 Inflate / Deflate are whole pixels, so the spec's
    // builder made them QSpinBoxes. Nothing here re-states a range: the Values
    // cell is the only place that says what they are.
    if (auto *spin = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Feature Size")))) {
        connect(spin, &QSpinBox::valueChanged, this, [edit](int v) {
            edit([v](Flood::Options &o) { o.featureSize = v; });
        });
        bar->claim(spin);
    }
    if (auto *spin =
                qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Inflate / Deflate")))) {
        connect(spin, &QSpinBox::valueChanged, this, [edit](int v) {
            edit([v](Flood::Options &o) { o.inflate = v; });
        });
        bar->claim(spin);
    }

    // #4 Sample. The spec's two entries, matched on the one word that differs,
    // so a build whose spec says "All visible layers" still reads.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Sample")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            const bool all = !name.contains(QStringLiteral("Current"), Qt::CaseInsensitive);
            edit([all](Flood::Options &o) { o.allLayers = all; });
        });
        bar->claim(drop);
    }

    // #5 Fill. The row's swatch is the *next* flood's colour and deliberately
    // does not touch the selection — the same division the shape tools draw.
    if (auto *swatch = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Fill")))) {
        connect(swatch, &QAbstractButton::clicked, this, [this, canvas, swatch] {
            const QColor c = swatch->property("colour").value<QColor>();
            if (!c.isValid())
                return;
            canvas->setFillPaint(Doc::Paint::solid(c, canvas->fillPaint().alpha));
            setHint(tr("Flood — the next flood is %1").arg(c.name()));
        });
        bar->claim(swatch);
    }

    // #7 and #8, both `tgl`.
    if (auto *line = toggle("Apply Line Style")) {
        line->setCheckable(true);
        connect(line, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](Flood::Options &o) { o.applyLineStyle = on; });
        });
        bar->claim(line);
    }
    if (auto *select = toggle("Select on Create")) {
        select->setCheckable(true);
        connect(select, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](Flood::Options &o) { o.selectOnCreate = on; });
        });
        bar->claim(select);
    }

    // #9 Clean Curves. The Node row's own command, over the flood the click
    // just selected (g. 41) — and it says so when there is nothing selected,
    // because Select on Create is a toggle and that is a reachable state.
    if (auto *clean = toggle("Clean Curves")) {
        connect(clean, &QAbstractButton::clicked, this, [this, canvas] {
            if (!canvas->curveTarget()) {
                setHint(tr("Clean Curves — select a flood shape first (§7.13 #8)"));
                return;
            }
            canvas->floodClean();
        });
        bar->claim(clean);
    }
}

void MainWindow::syncFloodRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas || m_tool != QLatin1String("flood"))
        return;
    const Flood::Options o = m_canvas->floodOptions();
    m_syncingRow = true;
    if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Tolerance"))))
        edit->setText(QString::number(qRound(o.tolerance)));
    if (auto *edit = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Opacity"))))
        edit->setText(QString::number(qRound(m_canvas->fillPaint().alpha * 100)));
    if (auto *spin = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Feature Size"))))
        spin->setValue(qRound(o.featureSize));
    if (auto *spin = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Inflate / Deflate"))))
        spin->setValue(qRound(o.inflate));
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Sample")))) {
        for (int i = 0; i < drop->count(); ++i) {
            if (drop->itemText(i).contains(QStringLiteral("Current"), Qt::CaseInsensitive)
                != o.allLayers) {
                drop->setCurrentIndex(i);
                break;
            }
        }
    }
    if (auto *line = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Apply Line Style"))))
        line->setChecked(o.applyLineStyle);
    if (auto *select = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Select on Create"))))
        select->setChecked(o.selectOnCreate);
    m_syncingRow = false;
}

// ------------------- the five curve rows' Fill/Select on Create (§7.7 #7) ---

namespace {

/** The tool ids whose rows declare `Fill on Create` — §7.7, §7.8, §7.9, §7.10
 *  and §7.16. Written once here because both halves below ask the same
 *  question, and a row that was in one list and not the other would be a
 *  control that took a click and then forgot it on the next tool change. */
bool rowHasCreateFlags(const QString &tool)
{
    static const QStringList five = {
        QStringLiteral("pencil"), QStringLiteral("pen"), QStringLiteral("b-spline"),
        QStringLiteral("straight-line"), QStringLiteral("brush")};
    return five.contains(tool);
}

} // namespace

void MainWindow::wireCreateFlagRows(const QString &rowTool)
{
    if (!rowHasCreateFlags(rowTool))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;

    if (auto *fill = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Fill on Create")))) {
        fill->setCheckable(true);
        connect(fill, &QAbstractButton::toggled, this,
                [this, canvas, rowTool](bool on) {
                    if (m_syncingRow)
                        return;
                    canvas->setFillOnCreate(on);
                    // The Straight Line is the one row where turning this on
                    // changes nothing you can see, so it is the one row that
                    // has to say so — a toggle that looks broken is how a
                    // wired control gets reported as an inert one.
                    if (on && rowTool == QLatin1String("straight-line"))
                        setHint(tr("Fill on Create — a single straight segment encloses no "
                                   "area, so the fill shows once the line is closed or "
                                   "joined (§7.10 #11)"));
                    else
                        setHint(on ? tr("Fill on Create — the next curve is filled %1 "
                                        "without being closed")
                                             .arg(canvas->fillPaint().kind == Doc::Paint::Solid
                                                          ? canvas->fillPaint().colour.name()
                                                          : tr("with the current fill"))
                                   : tr("Fill on Create — off; the next curve is an "
                                        "unfilled outline"));
                });
        bar->claim(fill);
    }

    // Only §7.7 and §7.16 declare Select on Create, so on the other three rows
    // this lookup finds nothing and the flag keeps whichever value the Pencil
    // or the Paintbrush left it with. That is the spec's shape, not an
    // oversight: see CanvasView::setSelectOnCreate.
    if (auto *select = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Select on Create")))) {
        select->setCheckable(true);
        connect(select, &QAbstractButton::toggled, this, [this, canvas](bool on) {
            if (m_syncingRow)
                return;
            canvas->setSelectOnCreate(on);
            setHint(on ? tr("Select on Create — the stroke you draw is left selected")
                       : tr("Select on Create — off; drawing leaves nothing selected, so "
                            "the next stroke starts on a clear page"));
        });
        bar->claim(select);
    }
}

void MainWindow::syncCreateFlagRows(const QString &rowTool)
{
    if (!rowHasCreateFlags(rowTool))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;
    m_syncingRow = true;
    if (auto *fill = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Fill on Create"))))
        fill->setChecked(canvas->fillOnCreate());
    if (auto *select = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Select on Create"))))
        select->setChecked(canvas->selectOnCreate());
    m_syncingRow = false;
}

// ------------------------------------------- §B's two rows (§7.25, §7.26) ---

namespace {

/** A `spin` the spec may have built as either box. The Values cell decides
 *  which — "0–20 px" is whole pixels and "length" is not — and a row that
 *  guessed would silently fail to wire half its own controls. */
void onSpin(QObject *ctx, ContextBar *bar, const char *label,
            const std::function<void(qreal)> &run)
{
    QWidget *w = bar->control(QString::fromUtf8(label));
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
        QObject::connect(d, &QDoubleSpinBox::valueChanged, ctx, [run](double v) { run(v); });
        bar->claim(d);
        return;
    }
    if (auto *i = qobject_cast<QSpinBox *>(w)) {
        QObject::connect(i, &QSpinBox::valueChanged, ctx, [run](int v) { run(v); });
        bar->claim(i);
    }
}

void setSpin(ContextBar *bar, const char *label, qreal value, const QString &suffix = QString())
{
    QWidget *w = bar->control(QString::fromUtf8(label));
    if (auto *d = qobject_cast<QDoubleSpinBox *>(w)) {
        if (!suffix.isEmpty())
            d->setSuffix(QStringLiteral(" ") + suffix);
        d->setValue(qBound(d->minimum(), value, d->maximum()));
        return;
    }
    if (auto *i = qobject_cast<QSpinBox *>(w)) {
        if (!suffix.isEmpty())
            i->setSuffix(QStringLiteral(" ") + suffix);
        i->setValue(qBound(i->minimum(), qRound(value), i->maximum()));
    }
}

/** Fill @a drop with @a items, keeping @a at selected, without the change
 *  signals the refill would otherwise fire as its own edits. */
void refill(QComboBox *drop, const QStringList &items, int at)
{
    const QSignalBlocker quiet(drop);
    drop->clear();
    drop->addItems(items);
    drop->setCurrentIndex(qBound(0, at, items.size() - 1));
}

/** Whether the row on screen is one of the two that mean §7.21's blend.
 *
 *  `wireBlendRow` and `syncBlendRow` are deliberately **not** gated on the
 *  active tool, because §8's blend-group overlay puts four of these controls on
 *  screen whenever a blend is selected, whatever tool that is. Ungated
 *  altogether they reached rows that merely share a *label*: §7.12's Shape
 *  Builder has its own "Release", and `syncBlendRow` was disabling it whenever
 *  no blend happened to be selected — which is almost always (JAN-799). One
 *  label, two rows, two meanings, and the Flood row's header says what to do
 *  about it: scope by row.
 *
 *  `Blend Steps` is the discriminator because both rows that mean *this*
 *  Release carry it and nothing else does: §7.21's row and §8's overlay. */
bool isBlendRow(const ContextBar *bar)
{
    return bar->controlLabels().contains(QLatin1String("Blend Steps"));
}

/** The same question for §7.23's replication, and for the same reason twice
 *  over. `Release` is the label §7.12's Shape Builder also carries, so an
 *  ungated `syncReplicateRow` disabled *its* Release whenever no replication
 *  was selected — JAN-799's bug again, one card later. And `Columns` is on
 *  §7.29's frame-text row, so an ungated `wireReplicateRow` wired that row's
 *  column count to the replication's.
 *
 *  `H Spacing` is the discriminator on the same grounds `Blend Steps` is: both
 *  rows that mean a replication carry it — §7.23's row and §8's Replicate group
 *  overlay — and no other row in the spec has one. */
bool isReplicateRow(const ContextBar *bar)
{
    return bar->controlLabels().contains(QLatin1String("H Spacing"));
}

/** The nine arrowheads §7.25 #11 offers and the thirteen §7.26 #5 and #6 do:
 *  one list, built from `Doc::allArrows` so the row cannot name a head the
 *  engine does not have. */
QStringList arrowNames()
{
    QStringList out;
    for (Doc::Arrow a : Doc::allArrows())
        out << Doc::arrowName(a);
    return out;
}

} // namespace

void MainWindow::wireDimensionRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("dimension"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;

    // Like the Flood row: every control edits the *tool's* record and nothing
    // in the document, because a dimension line is made by a gesture and these
    // decide what the next one will say. §7.25 #12–#14 are not here — Line
    // Colour, Line Width and Drawing Scale are wired once for every row that
    // declares them (wireContextToolbar).
    const auto edit = [this, canvas](const std::function<void(Doc::Dimension &)> &fn) {
        if (m_syncingRow)
            return;
        Doc::Dimension next = canvas->dimensionOptions();
        fn(next);
        canvas->setDimensionOptions(next);
    };

    // #1 Sub-tool. One toggle per kind, matched by the spec member against the
    // engine's own name for it, so the five buttons cannot drift from the five
    // values `Doc::allDimKinds` has.
    for (Doc::DimKind kind : Doc::allDimKinds()) {
        const QString name = Doc::dimKindName(kind);
        auto *b = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Sub-tool"), name));
        if (!b)
            continue;
        connect(b, &QAbstractButton::clicked, this, [edit, kind, this, name] {
            edit([kind](Doc::Dimension &o) { o.kind = kind; });
            setHint(tr("Dimension — %1").arg(name));
        });
        bar->claim(b);
    }

    // #2 Units. The document's own unit first, as the default the spec states,
    // then the five. Row 0 is "follow the document" and is a flag rather than a
    // unit, which is why it is an entry and not a sentinel value.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Units")))) {
        connect(drop, &QComboBox::currentIndexChanged, this, [edit](int at) {
            edit([at](Doc::Dimension &o) {
                o.useDocUnit = at <= 0;
                if (at > 0)
                    o.unit = Geom::Unit(at - 1);
            });
        });
        bar->claim(drop);
    }

    onSpin(this, bar, "Precision",
           [edit](qreal v) { edit([v](Doc::Dimension &o) { o.precision = qRound(v); }); });
    if (auto *tgl = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Show units")))) {
        connect(tgl, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](Doc::Dimension &o) { o.showUnits = on; });
        });
        bar->claim(tgl);
    }
    if (auto *field = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Prefix")))) {
        connect(field, &QLineEdit::textChanged, this, [edit](const QString &t) {
            edit([t](Doc::Dimension &o) { o.prefix = t; });
        });
        bar->claim(field);
    }
    if (auto *field = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Suffix")))) {
        connect(field, &QLineEdit::textChanged, this, [edit](const QString &t) {
            edit([t](Doc::Dimension &o) { o.suffix = t; });
        });
        bar->claim(field);
    }

    // #7 Label position. Matched on the spec's own first word, so "Centre
    // (break the line)" reads as Centre without the parenthesis having to be
    // repeated here.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Label position")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            Doc::DimLabelPos pos = Doc::DimLabelPos::Above;
            if (name.startsWith(QStringLiteral("Centre"), Qt::CaseInsensitive))
                pos = Doc::DimLabelPos::Centre;
            else if (name.startsWith(QStringLiteral("Below"), Qt::CaseInsensitive))
                pos = Doc::DimLabelPos::Below;
            edit([pos](Doc::Dimension &o) { o.labelPos = pos; });
        });
        bar->claim(drop);
    }
    onSpin(this, bar, "Label size",
           [edit](qreal v) { edit([v](Doc::Dimension &o) { o.labelSize = v; }); });

    // #9 and #10 are lengths, so the field is in the document's unit and the
    // record is in document pixels — a conversion, like Line Width's points.
    const auto lengthIn = [this](qreal shown) {
        return Geom::fromUnit(shown, m_editor->doc().units);
    };
    onSpin(this, bar, "Extension offset", [edit, lengthIn](qreal v) {
        edit([v, lengthIn](Doc::Dimension &o) { o.extOffset = lengthIn(v); });
    });
    onSpin(this, bar, "Extension overshoot", [edit, lengthIn](qreal v) {
        edit([v, lengthIn](Doc::Dimension &o) { o.extOvershoot = lengthIn(v); });
    });

    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Arrowheads")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            Doc::Arrow a = Doc::Arrow::Arrow;
            Doc::arrowFromName(name, &a);
            edit([a](Doc::Dimension &o) { o.arrow = a; });
        });
        bar->claim(drop);
    }
}

void MainWindow::syncDimensionRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas || m_tool != QLatin1String("dimension"))
        return;
    const Doc::Dimension o = m_canvas->dimensionOptions();
    const Geom::Unit unit = m_editor->doc().units;
    m_syncingRow = true;

    for (Doc::DimKind kind : Doc::allDimKinds()) {
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Sub-tool"), Doc::dimKindName(kind))))
            b->setChecked(kind == o.kind);
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Units")))) {
        QStringList items{tr("Document (%1)").arg(Geom::unitSuffix(unit))};
        for (int i = 0; i <= int(Geom::Unit::Pc); ++i)
            items << Geom::unitName(Geom::Unit(i));
        refill(drop, items, o.useDocUnit ? 0 : int(o.unit) + 1);
    }
    setSpin(bar, "Precision", o.precision);
    if (auto *tgl = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Show units"))))
        tgl->setChecked(o.showUnits);
    if (auto *field = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Prefix"))))
        field->setText(o.prefix);
    if (auto *field = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Suffix"))))
        field->setText(o.suffix);
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Label position")))) {
        refill(drop, {tr("Above"), tr("Centre (break the line)"), tr("Below")}, int(o.labelPos));
    }
    setSpin(bar, "Label size", o.labelSize, QStringLiteral("pt"));
    // The suffix comes from the document, which is what a "length" cell in the
    // spec means — it states no unit because the unit is not the spec's to say.
    setSpin(bar, "Extension offset", Geom::toUnit(o.extOffset, unit), Geom::unitSuffix(unit));
    setSpin(bar, "Extension overshoot", Geom::toUnit(o.extOvershoot, unit),
            Geom::unitSuffix(unit));
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Arrowheads"))))
        refill(drop, arrowNames(), int(Doc::allArrows().indexOf(o.arrow)));
    m_syncingRow = false;
}

void MainWindow::wireShapeBuilderRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("shape-builder"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;

    // Like the Flood row and §B's two: every control here edits the *tool's*
    // settings and nothing in the document, because a welded shape is an
    // ordinary object from the moment it exists.
    const auto edit = [this, canvas](const std::function<void(ShapeBuild::Options &)> &fn) {
        if (m_syncingRow)
            return;
        ShapeBuild::Options next = canvas->shapeBuilderOptions();
        fn(next);
        canvas->setShapeBuilderOptions(next);
    };
    const auto toggle = [bar](const char *label) {
        return qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)));
    };

    // #1 Mode. Matched on the member's own label rather than on its position,
    // so a reordered run cannot bind Add to Subtract.
    for (ShapeBuild::Mode mode : {ShapeBuild::Mode::Add, ShapeBuild::Mode::Subtract}) {
        const QString name = ShapeBuild::modeName(mode);
        auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Mode"), name));
        if (!b)
            continue;
        connect(b, &QAbstractButton::clicked, this, [this, edit, mode, name] {
            edit([mode](ShapeBuild::Options &o) { o.mode = mode; });
            setHint(tr("Shape Builder — %1. Alt inverts it while you hold it.").arg(name));
        });
        bar->claim(b);
    }

    // #2 and #3, both `drop`.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Result")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            ShapeBuild::Result r = ShapeBuild::Result::Single;
            if (ShapeBuild::resultFromName(name, &r))
                edit([r](ShapeBuild::Options &o) { o.result = r; });
        });
        bar->claim(drop);
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Take style from")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            ShapeBuild::StyleFrom s = ShapeBuild::StyleFrom::Topmost;
            if (ShapeBuild::styleFromName(name, &s))
                edit([s](ShapeBuild::Options &o) { o.style = s; });
        });
        bar->claim(drop);
    }

    // #4 and #5, both `tgl`.
    if (auto *keep = toggle("Keep originals")) {
        keep->setCheckable(true);
        connect(keep, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](ShapeBuild::Options &o) { o.keepOriginals = on; });
        });
        bar->claim(keep);
    }
    if (auto *clean = toggle("Clean result")) {
        clean->setCheckable(true);
        connect(clean, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](ShapeBuild::Options &o) { o.cleanResult = on; });
        });
        bar->claim(clean);
    }

    // #7 Fill. The *next* result's fill, and deliberately not the selection's —
    // the same division the Flood row's own Fill swatch draws, and the reason
    // this row has to wire the label itself rather than take the generic
    // "Fill Colour" wiring. #6's Line Colour needs no branch here: what it means
    // on this row is what it means everywhere, the current line default, which
    // `wireContextToolbar` already connects.
    if (auto *swatch = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Fill")))) {
        connect(swatch, &QAbstractButton::clicked, this, [this, canvas, swatch] {
            const QColor c = swatch->property("colour").value<QColor>();
            if (!c.isValid())
                return;
            canvas->setFillPaint(Doc::Paint::solid(c, canvas->fillPaint().alpha));
            setHint(tr("Shape Builder — a result taking the current defaults will be %1")
                            .arg(c.name()));
        });
        bar->claim(swatch);
    }

    // #8 Release: the selection back into one object per region. Says so when
    // there is nothing to take apart, rather than looking broken.
    if (auto *release = toggle("Release")) {
        connect(release, &QAbstractButton::clicked, this, [this, ed] {
            const int made = ed->releaseShapeBuilder();
            setHint(made ? tr("Release — %1 region(s) are separate objects again").arg(made)
                         : tr("Release — select a shape that was built from more than one "
                              "region"));
        });
        bar->claim(release);
    }
}

void MainWindow::syncShapeBuilderRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas || m_tool != QLatin1String("shape-builder"))
        return;
    const ShapeBuild::Options o = m_canvas->shapeBuilderOptions();
    m_syncingRow = true;
    for (ShapeBuild::Mode mode : {ShapeBuild::Mode::Add, ShapeBuild::Mode::Subtract}) {
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Mode"), ShapeBuild::modeName(mode))))
            b->setChecked(mode == o.mode);
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Result")))) {
        refill(drop,
               {ShapeBuild::resultName(ShapeBuild::Result::Single),
                ShapeBuild::resultName(ShapeBuild::Result::Separate)},
               int(o.result));
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Take style from")))) {
        refill(drop,
               {ShapeBuild::styleName(ShapeBuild::StyleFrom::Topmost),
                ShapeBuild::styleName(ShapeBuild::StyleFrom::Bottommost),
                ShapeBuild::styleName(ShapeBuild::StyleFrom::CurrentDefaults)},
               int(o.style));
    }
    if (auto *keep = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Keep originals"))))
        keep->setChecked(o.keepOriginals);
    if (auto *clean = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Clean result"))))
        clean->setChecked(o.cleanResult);
    m_syncingRow = false;
}

// --------------------------------------------------- the curve rows' style ---
// §§7.7–7.10's Line Style: g. 98's five base styles on the Pencil, Pen,
// B-Spline and Straight Line rows. Four controls, one wiring, and the mapping
// from the name to the stroke is `Doc::LineStyles` — the same one the Line
// panel's radio and the connector row's drop go through (JAN-820).

void MainWindow::wireLineStyleRow(const QString &rowTool)
{
    // §7.26 #8 is the connector's own, and means the next connector rather than
    // the selection; wireConnectorRow has it.
    if (rowTool == QLatin1String("connector"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;

    /** Both halves of a pick: the selection, in one undo entry, and the style
     *  the next line will be drawn with. The same pair Line Colour and Line
     *  Width make on these rows, because a curve tool's row is a statement
     *  about both — "re-applies to the most recent line" is what §7.7 #1 says
     *  of its neighbour. */
    const auto applyStyle = [this, canvas, ed](const QString &name, int dashPreset) {
        if (m_syncingRow)
            return;
        Doc::Stroke s = canvas->strokeStyle();
        if (!Doc::LineStyles::apply(name, &s, dashPreset)) {
            // A style the spec grows that this build has not. The drop-down's
            // entries are read out of `spec/ui-spec.json`, so the two can get
            // out of step in that one direction without anything failing to
            // build — the same case §7.14 #1's Fill Type reports. Checked
            // before the selection is touched, so an unknown name is a hint and
            // not an undo entry that changed nothing.
            setHint(tr("Line Style — this build does not know \"%1\"").arg(name));
            return;
        }
        // Named as the Line panel names the same three edits, because they are
        // the same edits and the undo list is one list.
        const QString what = name.startsWith(QLatin1String("None"), Qt::CaseInsensitive)
                ? tr("No line")
                : name.startsWith(QLatin1String("Dash"), Qt::CaseInsensitive)
                        ? tr("Dashed line")
                        : tr("%1 line").arg(name);
        ed->mutateStroke(what, QString(), [name, dashPreset](Doc::Stroke &on) {
            Doc::LineStyles::apply(name, &on, dashPreset);
        });
        canvas->setStrokeStyle(s);
        if (dashPreset >= 0) {
            setHint(tr("Line Style — Dash, \"%1\"")
                            .arg(Doc::Dashes::presets().at(dashPreset).name));
            return;
        }
        setHint(name.startsWith(QLatin1String("None"), Qt::CaseInsensitive)
                        ? tr("Line Style — None; the line has no outline left, so only a "
                             "fill would show")
                        : tr("Line Style — %1").arg(name));
    };

    // The three `drop` rows: §7.7 #4, §7.8 #4, §7.9 #5.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Line Style")))) {
        // Opened showing what the next line really will be drawn with, and set
        // *before* anything is connected — a row rebuild recording the style it
        // already wears as an edit would put an undo entry on every tool change.
        const int at = drop->findText(Doc::LineStyles::of(canvas->strokeStyle()),
                                      Qt::MatchStartsWith);
        if (at >= 0)
            drop->setCurrentIndex(at);
        connect(drop, &QComboBox::currentTextChanged, this,
                [applyStyle](const QString &name) { applyStyle(name, -1); });
        bar->claim(drop);
        return;
    }

    // And §7.10 #3, which is a `split`: the five styles, then the dash
    // patterns (g. 99), in the one menu a click on it opens (JAN-979). Neither
    // half can be generated — the builder gives the face no list at all and
    // puts the whole Values cell in the items, the patterns' half of the prose
    // included — so both are filled here, exactly as wireTextRow fills
    // Underline's.
    auto *split = qobject_cast<QToolButton *>(bar->control(QStringLiteral("Line Style")));
    if (!split)
        return;
    // Asked of the split rather than through ContextBar::action(), which
    // answers with the *first* action carrying the label — and once the styles
    // below exist, that is no longer the patterns'. A lookup that can be
    // pointed at the wrong menu would refill the one it was meant to leave
    // alone.
    QMenu *arrowMenu = Controls::splitMenu(split);
    if (!arrowMenu)
        return;

    // The authored hint, read off the button before the sentence below is added
    // to it: every item of both menus is hinted *from* it, the way Controls.cpp
    // hints the arrow items it generates.
    const QString tip = split->toolTip();

    /** Tagged with the two properties every generated control carries, so
     *  ContextBar::action() finds these exactly as it finds those — which is
     *  also what keeps them out of the inert census.
     *
     *  And hinted, which is the other half of being a generated item: an
     *  unhinted one fails `everyMenuOffTheMenuBarSaysWhatItDoesAndQtWillShowIt`
     *  (JAN-770) and deserves to. The composition is the `split` builder's own —
     *  the value, then what the control does with it — because an authored row
     *  per value would be a second copy of the spec's Values cell. */
    const auto tagged = [tip](QMenu *menu, const QString &item) {
        QAction *a = menu->addAction(item);
        a->setProperty("specLabel", QStringLiteral("Line Style"));
        a->setProperty("specMember", item);
        a->setToolTip(QStringLiteral("%1 — %2").arg(item, tip));
        return a;
    };
    if (!split->property("stylesFilled").toBool()) {
        split->setProperty("stylesFilled", true);
        auto *styles = new QMenu(split);
        // A hint set on an action is not a hint Qt will draw: QMenu reads
        // toolTipsVisible, which is false by default, and that is exactly where
        // this call sat missing across twelve menus before JAN-770.
        Controls::showHintsOnHover(styles);
        for (const QString &name : Doc::LineStyles::names()) {
            connect(tagged(styles, name), &QAction::triggered, this,
                    [applyStyle, name] { applyStyle(name, -1); });
        }
        Controls::setSplitFaceMenu(split, styles);
        // Added to the authored hint rather than over it: the sentence in
        // data/control-hints.json says what a line style *is*, and what this
        // adds is the one thing only the split shape needs explaining.
        split->setToolTip(tip + tr(" · the dash patterns follow the styles in its menu"));
    }
    if (!arrowMenu->property("itemsFilled").toBool()) {
        arrowMenu->setProperty("itemsFilled", true);
        arrowMenu->clear();
        const QVector<Doc::Dashes::Preset> &all = Doc::Dashes::presets();
        // From 1: row 0 of that table is Solid, which is the absence of a dash
        // pattern and is on the button with the other four styles.
        for (int i = 1; i < all.size(); ++i) {
            connect(tagged(arrowMenu, all.at(i).name), &QAction::triggered, this,
                    [applyStyle, i] { applyStyle(QStringLiteral("Dash"), i); });
        }
    }
    bar->claim(split);
}

void MainWindow::wireConnectorRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("connector"))
        return;
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    if (!bar || !canvas)
        return;

    const auto edit = [this, canvas](const std::function<void(Doc::Connector &)> &fn) {
        if (m_syncingRow)
            return;
        Doc::Connector next = canvas->connectorOptions();
        fn(next);
        canvas->setConnectorOptions(next);
    };

    // #1 Connector Type. The spec's three members are "Straight, Right-angle,
    // Curved" and so are the engine's three names, which is why this matches on
    // the name rather than on the position in the group.
    for (Doc::ConnKind kind : {Doc::ConnKind::Straight, Doc::ConnKind::RightAngle,
                               Doc::ConnKind::Curved}) {
        const QString name = Doc::connKindName(kind);
        auto *b = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Connector Type"), name));
        if (!b)
            continue;
        connect(b, &QAbstractButton::clicked, this, [edit, kind, this, name] {
            edit([kind](Doc::Connector &o) { o.kind = kind; });
            setHint(tr("Connector — %1").arg(name));
        });
        bar->claim(b);
    }

    if (auto *tgl = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Route around objects")))) {
        connect(tgl, &QAbstractButton::toggled, this, [edit](bool on) {
            edit([on](Doc::Connector &o) { o.routeAround = on; });
        });
        bar->claim(tgl);
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Jump style")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [edit](const QString &name) {
            Doc::JumpStyle j = Doc::JumpStyle::Arc;
            Doc::jumpStyleFromName(name, &j);
            edit([j](Doc::Connector &o) { o.jump = j; });
        });
        bar->claim(drop);
    }
    onSpin(this, bar, "Corner radius",
           [edit](qreal v) { edit([v](Doc::Connector &o) { o.cornerRadius = v; }); });

    const auto cap = [this, bar, edit](const char *label, bool start) {
        auto *drop = qobject_cast<QComboBox *>(bar->control(QString::fromUtf8(label)));
        if (!drop)
            return;
        connect(drop, &QComboBox::currentTextChanged, this, [edit, start](const QString &name) {
            Doc::Arrow a = Doc::Arrow::None;
            Doc::arrowFromName(name, &a);
            edit([a, start](Doc::Connector &o) {
                if (start)
                    o.startCap = a;
                else
                    o.endCap = a;
            });
        });
        bar->claim(drop);
    };
    cap("Start cap", true);
    cap("End cap", false);

    // #8 Line Style. Solid, Dash and Double, and all three become *geometry*
    // rather than a pen setting: a derived node has no pen for Qt to dash or to
    // double, so `Measure::ribbon` builds the dashes and the pair itself
    // (FORMATS §37.3, §30.11).
    //
    // Double is the stroke's own `doubleGap` and not a dash pattern that looks
    // like one. It was `{1, 1}` here until JAN-613 — one on, one off, which is
    // a *dotted* line under a control labelled Double, with nothing saying so.
    // The mapping is `Doc::LineStyles` rather than three lines here, which is
    // what makes that true of the Line panel's radio and the four curve rows'
    // drops at the same time (JAN-820); #8 lists three of its five, and a
    // choice between three is still a choice.
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Line Style")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [this, canvas](const QString &name) {
            if (m_syncingRow)
                return;
            Doc::Stroke s = canvas->strokeStyle();
            if (!Doc::LineStyles::apply(name, &s))
                return;
            canvas->setStrokeStyle(s);
        });
        bar->claim(drop);
    }

    // #10 Show connection points. The overlay is the one control here that is
    // about what you can *see* rather than what the next connector will be, so
    // it goes to the canvas directly.
    if (auto *tgl = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Show connection points")))) {
        connect(tgl, &QAbstractButton::toggled, this,
                [canvas](bool on) { canvas->setShowConnectionPoints(on); });
        bar->claim(tgl);
    }
}

void MainWindow::syncConnectorRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas || m_tool != QLatin1String("connector"))
        return;
    const Doc::Connector o = m_canvas->connectorOptions();
    m_syncingRow = true;
    for (Doc::ConnKind kind : {Doc::ConnKind::Straight, Doc::ConnKind::RightAngle,
                               Doc::ConnKind::Curved}) {
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Connector Type"), Doc::connKindName(kind))))
            b->setChecked(kind == o.kind);
    }
    if (auto *tgl = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Route around objects"))))
        tgl->setChecked(o.routeAround);
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Jump style")))) {
        refill(drop,
               {Doc::jumpStyleName(Doc::JumpStyle::None), Doc::jumpStyleName(Doc::JumpStyle::Arc),
                Doc::jumpStyleName(Doc::JumpStyle::Gap),
                Doc::jumpStyleName(Doc::JumpStyle::Square)},
               int(o.jump));
    }
    setSpin(bar, "Corner radius", o.cornerRadius, QStringLiteral("px"));
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Start cap"))))
        refill(drop, arrowNames(), int(Doc::allArrows().indexOf(o.startCap)));
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("End cap"))))
        refill(drop, arrowNames(), int(Doc::allArrows().indexOf(o.endCap)));
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Line Style")))) {
        // Read off the field that each style sets, rather than guessed from the
        // dash array. The guess — `dash.value(0) > 2 ? Dash : Double` — was
        // self-consistent with the `{1, 1}` that used to be written here and
        // wrong with it, which is exactly the shape of bug a round trip through
        // one field cannot have (JAN-613).
        const Doc::Stroke s = m_canvas->strokeStyle();
        const int at = Doubles::isDouble(s) ? 2 : (s.dash.isEmpty() ? 0 : 1);
        refill(drop, {tr("Solid"), tr("Dash"), tr("Double")}, at);
    }
    if (auto *tgl = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Show connection points"))))
        tgl->setChecked(m_canvas->showConnectionPoints());
    m_syncingRow = false;
}

void MainWindow::wireBlendRow()
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;
    if (!isBlendRow(bar))
        return;

    // Every control here means two things at once, and that is deliberate: it
    // edits the selected blend *and* becomes the default for the next one. The
    // shape tools draw the same division between the row's fill colour and the
    // selection's, and a blend whose step count you could only set before
    // drawing it would be the opposite of live.
    const auto edit = [this, canvas, ed](const QString &key,
                                         const std::function<void(Doc::Blend &)> &fn,
                                         const std::function<void(Editor *)> &push) {
        if (m_syncingRow)
            return;
        Doc::Blend next = canvas->blendSettings();
        fn(next);
        canvas->setBlendSettings(next);
        const Editor::EditRun one(ed, key);
        push(ed);
    };

    if (auto *steps = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Blend Steps")))) {
        connect(steps, &QSpinBox::valueChanged, this, [edit](int v) {
            edit(QStringLiteral("context-row/Blend Steps"), [v](Doc::Blend &b) { b.steps = v; },
                 [v](Editor *e) { e->setBlendSteps(v); });
        });
        bar->claim(steps);
    }
    for (const bool position : {true, false}) {
        const QString label = position ? QStringLiteral("Position Profile")
                                       : QStringLiteral("Attribute Profile");
        if (auto *drop = qobject_cast<QComboBox *>(bar->control(label))) {
            connect(drop, &QComboBox::currentTextChanged, this,
                    [edit, position, label](const QString &name) {
                        // An unknown name resolves to Linear rather than being
                        // rejected: these are §I's own easing presets, and a
                        // build with a longer list should still read.
                        const Doc::Easing e = Doc::Easing::fromPreset(name);
                        edit(label, [position, e](Doc::Blend &b) {
                            if (position)
                                b.position = e;
                            else
                                b.attribute = e;
                        }, [position, e](Editor *ed) { ed->setBlendProfile(position, e); });
                    });
            bar->claim(drop);
        }
    }
    if (auto *drop = qobject_cast<QComboBox *>(
                bar->control(QStringLiteral("Colour Blend Type")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [this, edit](const QString &name) {
            Doc::Blend::Space space = Doc::Blend::Rgb;
            if (!Doc::blendSpaceFromName(name, &space)) {
                setHint(tr("Colour Blend Type — \"%1\" is not one of RGB, HSL short or "
                           "HSL long").arg(name));
                return;
            }
            edit(QStringLiteral("Colour Blend Type"),
                 [space](Doc::Blend &b) { b.colour = space; },
                 [space](Editor *ed) { ed->setBlendColourSpace(space); });
        });
        bar->claim(drop);
    }
    if (auto *toggle = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Blend line")))) {
        toggle->setCheckable(true);
        connect(toggle, &QAbstractButton::toggled, this, [edit](bool on) {
            edit(QStringLiteral("Blend line"), [on](Doc::Blend &b) { b.line = on; },
                 [on](Editor *ed) { ed->setBlendLine(on); });
        });
        bar->claim(toggle);
    }

    // The three actions. Each one needs a blend selected and says so when
    // there is not, rather than appearing to have worked.
    const auto action = [this, bar](const char *label, std::function<void()> run) {
        if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)))) {
            connect(b, &QAbstractButton::clicked, this, [run] { run(); });
            bar->claim(b);
        }
    };
    action("Reverse", [this, ed] {
        if (!ed->selectedBlend()) {
            setHint(tr("Reverse — select a blend first"));
            return;
        }
        ed->reverseBlend();
        setHint(tr("Reverse — the blend runs the other way"));
    });
    action("Fit to Curve", [this, ed] {
        setHint(ed->fitBlendToCurve()
                        ? tr("Fit to Curve — the blend follows the curve")
                        : tr("Fit to Curve — select one blend and one line or curve (g. 135)"));
    });
    // §7.21 #8, §7.23 #8 and both §8 overlays put a Release on the row, and
    // which of the two kinds of generated artwork it bakes is the selection's
    // answer and not the row's — so all four go through the one dispatcher the
    // object bar already goes through rather than each releasing for itself
    // (CanvasView::runObjectBarCommand). The *connection* is still per row,
    // because `Release` is a label §7.12's Shape Builder carries too and it
    // releases something else entirely: this one is scoped by `isBlendRow` and
    // the replication's by `isReplicateRow`, and the Shape Builder's row is
    // neither.
    action("Release", [canvas] { canvas->runObjectBarCommand(QStringLiteral("Release")); });
}

void MainWindow::syncBlendRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas)
        return;
    if (!isBlendRow(bar))
        return;
    // A selected blend shows its own settings; with none selected the row
    // shows what the next blend drawn will use. Those are two different
    // things and the row has to be able to say which it is showing.
    const Doc::Node *blend = m_editor->selectedBlend();
    const Doc::Blend b = blend ? blend->blend : m_canvas->blendSettings();

    m_syncingRow = true;
    if (auto *steps = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Blend Steps"))))
        steps->setValue(b.steps);
    const auto pick = [bar](const QString &label, const QString &text) {
        if (auto *drop = qobject_cast<QComboBox *>(bar->control(label))) {
            const int at = drop->findText(text, Qt::MatchFixedString);
            if (at >= 0)
                drop->setCurrentIndex(at);
        }
    };
    pick(QStringLiteral("Position Profile"), b.position.preset);
    pick(QStringLiteral("Attribute Profile"), b.attribute.preset);
    pick(QStringLiteral("Colour Blend Type"), Doc::blendSpaceName(b.colour));
    if (auto *toggle = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Blend line"))))
        toggle->setChecked(b.line);
    for (const char *label : {"Reverse", "Release"}) {
        if (auto *button = qobject_cast<QAbstractButton *>(
                    bar->control(QString::fromUtf8(label))))
            button->setEnabled(blend != nullptr);
    }
    m_syncingRow = false;
}

// --------------------------------------------------------- replications ---

void MainWindow::wireReplicateRow()
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;
    if (!bar || !canvas)
        return;
    if (!isReplicateRow(bar))
        return;

    // Every control here means two things at once, exactly as §7.21's do: it
    // edits the selected replication *and* becomes the default for the next
    // one. A column count you could only set before dragging the boundary would
    // be the opposite of what g. 72 promises — "at any time, return to the
    // replicated objects to add or remove copies".
    const auto edit = [this, canvas, ed](const QString &key,
                                         const std::function<void(Doc::Replicate &)> &fn,
                                         const std::function<void(Editor *)> &push) {
        if (m_syncingRow)
            return;
        Doc::Replicate next = canvas->replicateSettings();
        fn(next);
        canvas->setReplicateSettings(next);
        const Editor::EditRun one(ed, key);
        push(ed);
    };

    // Nothing here re-states a range. §7.23's Values cells carry them and the
    // builder read them out; the §8 row's cells state none, exactly as the
    // Blend group's Blend Steps states none, and the clamp that matters is the
    // Editor's — one place to be right rather than three.
    const auto spin = [bar](const QString &label) {
        return qobject_cast<QSpinBox *>(bar->control(label));
    };
    const auto field = [bar](const QString &label) {
        return qobject_cast<QDoubleSpinBox *>(bar->control(label));
    };

    // Columns and Rows are pushed as a pair, and so are the two spacings: one
    // handle drag in g. 72 changes both of each, so a row edit that pushed one
    // and left the other to a second undo entry would not be the same operation
    // the drag is. The sibling field is read off the row rather than off the
    // record, because the row is what the person is looking at.
    for (const QString &label : {QStringLiteral("Columns"), QStringLiteral("Rows")}) {
        if (auto *box = spin(label)) {
            connect(box, &QSpinBox::valueChanged, this, [this, edit, spin](int) {
                const Doc::Replicate now = m_canvas->replicateSettings();
                auto *c = spin(QStringLiteral("Columns"));
                auto *r = spin(QStringLiteral("Rows"));
                const int columns = c ? c->value() : now.columns;
                const int rows = r ? r->value() : now.rows;
                edit(QStringLiteral("context-row/Replicate counts"),
                     [columns, rows](Doc::Replicate &rep) {
                         rep.columns = columns;
                         rep.rows = rows;
                     },
                     [columns, rows](Editor *e) { e->setReplicateCounts(columns, rows); });
            });
            bar->claim(box);
        }
    }

    for (const QString &label : {QStringLiteral("H Spacing"), QStringLiteral("V Spacing")}) {
        if (auto *box = field(label)) {
            connect(box, &QDoubleSpinBox::valueChanged, this, [this, edit, field](double) {
                const Doc::Replicate now = m_canvas->replicateSettings();
                auto *h = field(QStringLiteral("H Spacing"));
                auto *v = field(QStringLiteral("V Spacing"));
                const qreal wantH = h ? h->value() : now.hSpacing;
                const qreal wantV = v ? v->value() : now.vSpacing;
                edit(QStringLiteral("context-row/Replicate spacing"),
                     [wantH, wantV](Doc::Replicate &rep) {
                         rep.hSpacing = wantH;
                         rep.vSpacing = wantV;
                     },
                     [wantH, wantV](Editor *e) { e->setReplicateSpacing(wantH, wantV); });
            });
            bar->claim(box);
        }
    }

    if (auto *box = field(QStringLiteral("Angle"))) {
        connect(box, &QDoubleSpinBox::valueChanged, this, [edit](double v) {
            edit(QStringLiteral("context-row/Replicate Angle"),
                 [v](Doc::Replicate &r) { r.angle = v; },
                 [v](Editor *e) { e->setReplicateAngle(v); });
        });
        bar->claim(box);
    }

    if (auto *toggle = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Group result")))) {
        toggle->setCheckable(true);
        connect(toggle, &QAbstractButton::toggled, this, [edit](bool on) {
            edit(QStringLiteral("Group result"), [on](Doc::Replicate &r) { r.group = on; },
                 [on](Editor *e) { e->setReplicateGroupResult(on); });
        });
        bar->claim(toggle);
    }

    // §7.23 #1's Mode. Tool state, not document state, so it makes no undo
    // entry — and it is the same switch the object bar's two buttons throw,
    // reached through the canvas so the bar and the row cannot disagree.
    for (const bool spacing : {false, true}) {
        const QString member = spacing ? QStringLiteral("Spacing")
                                       : QStringLiteral("Replicate");
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Mode"), member))) {
            connect(b, &QAbstractButton::toggled, this, [this, canvas, spacing](bool on) {
                if (m_syncingRow || !on)
                    return;
                canvas->runObjectBarCommand(spacing ? QStringLiteral("Spacing")
                                                    : QStringLiteral("Replicate"));
            });
            bar->claim(b);
        }
    }

    // §7.23 #8's Release, into the same dispatcher §7.21's goes through. See
    // the note on wireBlendRow's: one implementation, one connection per row
    // that means it.
    if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Release")))) {
        connect(b, &QAbstractButton::clicked, this,
                [canvas] { canvas->runObjectBarCommand(QStringLiteral("Release")); });
        bar->claim(b);
    }
}

void MainWindow::syncReplicateRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar || !m_canvas)
        return;
    if (!isReplicateRow(bar))
        return;
    // A selected replication shows its own settings; with none selected the row
    // shows what the next one dragged out will use. Those are two different
    // things and the row has to be able to say which it is showing — the same
    // division syncBlendRow draws.
    const Doc::Node *group = m_editor->selectedReplicate();
    const Doc::Replicate r = group ? group->replicate : m_canvas->replicateSettings();

    m_syncingRow = true;
    if (auto *box = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Columns"))))
        box->setValue(qBound(box->minimum(), r.columns, box->maximum()));
    if (auto *box = qobject_cast<QSpinBox *>(bar->control(QStringLiteral("Rows"))))
        box->setValue(qBound(box->minimum(), r.rows, box->maximum()));
    if (auto *box = qobject_cast<QDoubleSpinBox *>(bar->control(QStringLiteral("H Spacing"))))
        box->setValue(r.hSpacing);
    if (auto *box = qobject_cast<QDoubleSpinBox *>(bar->control(QStringLiteral("V Spacing"))))
        box->setValue(r.vSpacing);
    if (auto *box = qobject_cast<QDoubleSpinBox *>(bar->control(QStringLiteral("Angle"))))
        box->setValue(r.angle);
    if (auto *toggle = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Group result"))))
        toggle->setChecked(r.group);
    const bool spacingMode = m_canvas->replicateSpacingMode();
    for (const bool spacing : {false, true}) {
        const QString member = spacing ? QStringLiteral("Spacing")
                                       : QStringLiteral("Replicate");
        if (auto *b = qobject_cast<QAbstractButton *>(
                    bar->control(QStringLiteral("Mode"), member)))
            b->setChecked(spacing == spacingMode);
    }
    // Release needs a replication, and says so by being off rather than by
    // appearing to have worked — exactly as Reverse and Release do on §7.21's
    // row. Safe to set unconditionally now that the row is scoped: a row
    // carrying `H Spacing` is this one, so the button cannot be the blend's or
    // the Shape Builder's.
    if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QStringLiteral("Release"))))
        b->setEnabled(group != nullptr);
    m_syncingRow = false;
}

// --------------------------------------------------------------- warps (§H) ---

namespace {

/** §8's Warp drop-down, which names the kinds rather than spelling the enum.
 *  One table, read both ways, so the row cannot offer a name the handler does
 *  not know. */
const QVector<QPair<QString, Doc::Warp::Kind>> &warpKindChoices()
{
    static const QVector<QPair<QString, Doc::Warp::Kind>> table = {
        {QStringLiteral("None"), Doc::Warp::None},
        {QStringLiteral("Instant 3D"), Doc::Warp::Rotate},
        {QStringLiteral("Perspective"), Doc::Warp::Perspective},
        {QStringLiteral("Envelope"), Doc::Warp::Mesh},
    };
    return table;
}

} // namespace

void MainWindow::warpSelection(Doc::Warp::Kind kind)
{
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Warp — select an object first"));
        return;
    }
    const int took = m_editor->setWarpKind(kind);
    if (!took) {
        // Nothing took it. Every type can be warped since FORMATS §§29.10 and
        // 29.11, so what is left is an object with no inside to map — a locked
        // one, or a zero-width one — and a reset with no warp on it to undo.
        setHint(kind == Doc::Warp::None
                        ? tr("Reset Warp — nothing selected is warped")
                        : tr("Warp — nothing selected has an area to map; a locked or "
                             "zero-sized object cannot take one"));
        return;
    }
    QString name = tr("Reset Warp");
    for (const auto &choice : warpKindChoices()) {
        if (choice.second == kind && kind != Doc::Warp::None)
            name = choice.first;
    }
    setHint(kind == Doc::Warp::None
                    ? tr("Reset Warp — %1 object(s) back to their own outline").arg(took)
                    : tr("%1 — drag it on the canvas, or use the row").arg(name));
}

void MainWindow::wireWarpRow()
{
    ContextBar *bar = m_contextToolbar;
    Editor *ed = m_editor;
    if (!bar)
        return;

    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Warp")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
            if (m_syncingRow)
                return;
            for (const auto &choice : warpKindChoices()) {
                if (choice.first != name)
                    continue;
                ed->setWarpKind(choice.second);
                setHint(choice.second == Doc::Warp::None
                                ? tr("Warp — reset; the object is back to its own outline")
                                : tr("Warp — %1").arg(name));
                return;
            }
        });
        bar->claim(drop);
    }

    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Envelope")))) {
        connect(drop, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
            if (m_syncingRow)
                return;
            const int took = ed->applyWarpPreset(name);
            setHint(took ? tr("Envelope — %1").arg(name)
                         : tr("Envelope — select a shape or a text object first"));
        });
        bar->claim(drop);
    }

    // The two angles are one call, because a projection is one thing: setting
    // X while holding Y is what a spin box does, not two independent edits.
    // Whole degrees — the row is a nudge, and the canvas grip is where a turn
    // is actually chosen.
    const auto angle = [this, bar, ed](const char *member, bool isX) {
        auto *spin = qobject_cast<QSpinBox *>(
                bar->control(QStringLiteral("Rotate"), QString::fromUtf8(member)));
        if (!spin)
            return;
        spin->setRange(-89, 89); // past 90° the face you are looking at is the back of it
        spin->setSuffix(QStringLiteral("°"));
        connect(spin, &QSpinBox::valueChanged, this, [this, ed, isX](int v) {
            if (m_syncingRow)
                return;
            const Doc::Node *n = ed->selectedWarpable();
            if (!n)
                return;
            ed->setWarpRotation(isX ? v : n->warp.rx, isX ? n->warp.ry : v, n->warp.rz);
        });
        bar->claim(spin);
    };
    angle("X", true);
    angle("Y", false);

    if (auto *spin = qobject_cast<QDoubleSpinBox *>(bar->control(QStringLiteral("Distance")))) {
        spin->setRange(1, 50);
        spin->setDecimals(1);
        spin->setSingleStep(0.5);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this, ed](double v) {
            if (m_syncingRow)
                return;
            ed->setWarpDistance(v);
        });
        bar->claim(spin);
    }

    if (auto *b = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Convert Warp to Curves")))) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            const int baked = ed->bakeWarp();
            setHint(baked ? tr("Convert Warp to Curves — %1 object(s) baked; the warp is now "
                               "the outline")
                                    .arg(baked)
                          : tr("Convert Warp to Curves — select a warped shape or text "
                               "object; a group and a picture have no single outline to "
                               "become curves"));
        });
        bar->claim(b);
    }
}

void MainWindow::syncWarpRow()
{
    ContextBar *bar = m_contextToolbar;
    if (!bar)
        return;
    const Doc::Node *n = m_editor->selectedWarpable();
    const Doc::Warp w = n ? n->warp : Doc::Warp();

    m_syncingRow = true;
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Warp")))) {
        for (const auto &choice : warpKindChoices()) {
            if (choice.second != w.kind)
                continue;
            const int at = drop->findText(choice.first, Qt::MatchFixedString);
            if (at >= 0)
                drop->setCurrentIndex(at);
            break;
        }
    }
    if (auto *drop = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Envelope")))) {
        const int at = drop->findText(w.preset, Qt::MatchFixedString);
        if (at >= 0)
            drop->setCurrentIndex(at);
        // A hand-dragged net is no longer any of the presets, and the
        // drop-down has nothing true to show: it is disabled rather than
        // claiming the shape is still the preset it started from.
        drop->setEnabled(w.kind == Doc::Warp::Mesh);
    }
    // Only Instant 3D has angles and an eye distance. A field that accepted a
    // number and did nothing with it is worse than one that is plainly off.
    const bool rotating = w.kind == Doc::Warp::Rotate;
    const auto setAngle = [bar, rotating](const char *member, qreal v) {
        if (auto *spin = qobject_cast<QSpinBox *>(
                    bar->control(QStringLiteral("Rotate"), QString::fromUtf8(member)))) {
            spin->setValue(qRound(v));
            spin->setEnabled(rotating);
        }
    };
    setAngle("X", w.rx);
    setAngle("Y", w.ry);
    if (auto *spin = qobject_cast<QDoubleSpinBox *>(bar->control(QStringLiteral("Distance")))) {
        spin->setValue(w.distance);
        spin->setEnabled(rotating);
    }
    if (auto *b = qobject_cast<QAbstractButton *>(
                bar->control(QStringLiteral("Convert Warp to Curves"))))
        b->setEnabled(n && Doc::warpActive(w));
    m_syncingRow = false;
}

bool MainWindow::openFilterEffects()
{
    const Node *n = m_editor->firstSelected();
    if (!n) {
        setHint(tr("Filter Effects — select an object first"));
        return false;
    }
    FxDialog dialog(*n, &m_editor->doc(), this);
    if (!studioRunner(&dialog))
        return false;
    const QVector<Fx::Effect> stack = dialog.stack();
    m_editor->setSelectionEffects(stack, tr("Filter Effects"));
    setHint(stack.isEmpty()
                    ? tr("Filter Effects — stack cleared")
                    : tr("Filter Effects — %1 effect(s); switching one off restores exactly "
                         "what was underneath it")
                              .arg(stack.size()));
    syncEffectsRow();
    return true;
}

// ---------------------------------------------------------- animation (§I) ---

Doc::Mode MainWindow::documentMode() const
{
    return m_editor->doc().mode;
}

void MainWindow::setDocumentMode(Doc::Mode mode)
{
    m_editor->setMode(mode);
    syncMode();
    // The mode decides which tool makes sense to be holding: a presentation is
    // aimed with the camera (§14), and nothing else pre-selects a tool.
    if (mode == Doc::Mode::Presentation)
        selectTool(QStringLiteral("presentation-camera"));
    setHint(tr("%1 — %2")
                    .arg(Doc::modeMenuLabel(mode),
                         mode == Doc::Mode::Drawing
                                 ? tr("the bottom dock is collapsed; nothing is animated")
                                 : tr("the bottom dock carries %1")
                                           .arg(m_bottom->panelNames().join(
                                                   QStringLiteral(" · ")))));
}

void MainWindow::syncMode()
{
    const Doc::Mode mode = m_editor->doc().mode;
    if (m_bottom && m_bottom->mode() != mode)
        m_bottom->setMode(mode);
    // The File ▸ Mode ▸ ticks are document state, so they are read back rather
    // than set once — the trap FORMATS §18.3 is about.
    for (const Doc::Mode m : {Doc::Mode::Drawing, Doc::Mode::Stopframe, Doc::Mode::Keyframe,
                              Doc::Mode::Presentation}) {
        if (QAction *a = menuAction(QStringLiteral("File ▸ Mode ▸ %1").arg(Doc::modeMenuLabel(m))))
            a->setChecked(m == mode);
    }
    m_canvas->update();
}

bool MainWindow::openPreview()
{
    // A Drawing-mode document is one static page, and AnimExport will render it
    // quite happily — a one-frame GIF of a drawing is a legitimate export. There
    // is still nothing to *play*, so the preview refuses rather than opening a
    // transport over a single frame that cannot move.
    const Doc::Mode mode = m_editor->doc().mode;
    if (mode == Doc::Mode::Drawing) {
        setHint(tr("Preview — there is nothing to play: %1 mode has no frames")
                        .arg(Doc::modeMenuLabel(mode)));
        return false;
    }
    AnimPreview dlg(m_editor->doc(), this);
    if (dlg.frameCount() == 0) {
        // The hint says why rather than a window with an apology in it — and a
        // modal nobody asked for is a modal a script cannot get out of.
        setHint(tr("Preview — there is nothing to play: this document has no frames"));
        return false;
    }
    setHint(tr("Preview — %1 frames, %2 ms").arg(dlg.frameCount()).arg(dlg.totalMs()));
    if (studioRunner)
        studioRunner(&dlg);
    return true;
}

bool MainWindow::openFrameProperties()
{
    const Page *page = m_editor->doc().page();
    if (!page) {
        setHint(tr("Properties — there is no frame"));
        return false;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Frame Properties"));
    auto *form = new QFormLayout(&dlg);
    auto *name = new QLineEdit(page->name, &dlg);
    auto *duration = new QSpinBox(&dlg);
    duration->setRange(10, 60000);
    duration->setSuffix(tr(" ms"));
    duration->setValue(page->duration);
    auto *onion = new QSpinBox(&dlg);
    onion->setRange(0, 10);
    onion->setValue(m_editor->doc().anim.onionPrev);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Duration"), duration);
    form->addRow(tr("Onion skin frames"), onion);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (!studioRunner || !studioRunner(&dlg))
        return false;

    const int id = page->id;
    if (name->text() != page->name)
        m_editor->renamePage(id, name->text());
    m_editor->setFrameDuration(id, duration->value());
    AnimSettings a = m_editor->doc().anim;
    a.onionPrev = onion->value();
    m_editor->setAnim(a);
    setHint(tr("%1 — %2 ms").arg(name->text()).arg(duration->value()));
    return true;
}

bool MainWindow::openPageManager()
{
    // The list the dialog manages is the active one, so Page Manager manages
    // master pages when the panel is showing masters — one code path, which is
    // the whole reason the dialog answers in indices rather than in page ids.
    const Document &d = m_editor->doc();
    QStringList names;
    for (const Page &p : d.activeList())
        names << p.name;
    if (names.isEmpty()) {
        setHint(tr("Page Manager — there are no pages"));
        return false;
    }

    PageManagerDialog dlg(names, d.activePage, this);
    if (!studioRunner || !studioRunner(&dlg))
        return false;

    const PageManagerDialog::Plan plan = dlg.plan();
    if (plan.kind == PageManagerDialog::Plan::Insert) {
        const int made = m_editor->insertPages(plan.at, plan.count, plan.copyFrom);
        setHint(plan.copyFrom < 0
                        ? tr("Page Manager — %n page(s) inserted", nullptr, made)
                        : tr("Page Manager — %n page(s) inserted, carrying the objects of "
                             "\"%1\"", nullptr, made)
                                  .arg(names.value(plan.copyFrom)));
        return made > 0;
    }
    const int went = m_editor->deletePages(plan.at, plan.count);
    // The count the dialog planned is already trimmed to what a drawing can
    // lose, so a mismatch here would mean the two disagree — said out loud
    // rather than left as a quietly smaller number.
    setHint(went == 0 ? tr("Page Manager — nothing to delete; a drawing keeps at least "
                           "one page")
                      : tr("Page Manager — %n page(s) deleted", nullptr, went));
    return went > 0;
}

bool MainWindow::openBrushEditor(const Doc::BrushDef &start, bool spray)
{
    BrushDialog dlg(spray ? BrushDialog::Kind::Spray : BrushDialog::Kind::Stroke, start, this);
    // Browse… goes through the window's own picture chooser rather than opening
    // a `QFileDialog` of its own: the same seam Insert Picture uses, and the
    // same reason — offscreen, an unrouted file dialog wedges the whole suite.
    dlg.imageChooser = [this] { return pictureChooser ? pictureChooser() : QStringList(); };
    if (!start.name.isEmpty()) {
        // The pixels it already has, decoded, so the strip has something to put
        // its dividers on. Marked *not* new, so pressing OK without browsing
        // keeps the asset it was already pointing at instead of re-encoding it.
        const QImage had = start.photo.image(&m_editor->doc());
        if (!had.isNull())
            dlg.setSource(had, false);
    } else {
        // A fresh brush is named for the slot it will take, like My Brush 3,
        // which is the name the panel's Add gives one and for the same reason:
        // a dialog that opened with an empty box would be a dialog you cannot
        // press OK on.
        dlg.setBrushName(tr("My Brush %1").arg(m_editor->doc().brushes.size() + 1));
    }

    if (!studioRunner || !studioRunner(&dlg))
        return false;

    const Doc::BrushDef made = dlg.brush();
    if (made.name.isEmpty()) {
        setHint(tr("Brush — a brush needs a name"));
        return false;
    }
    // Built-ins resolve first, so a made brush that reused one of their names
    // would be a brush nothing could ever select (§30.5). Said, not silently
    // renamed: the name is the user's.
    if (Brushes::byName(Brushes::builtIn(), made.name)) {
        setHint(tr("Brush — \"%1\" is a built-in brush's name; pick another")
                        .arg(made.name));
        return false;
    }

    m_editor->addBrush(made, dlg.source());
    m_canvas->setBrush(made.name);
    setHint(start.name.isEmpty()
                    ? tr("\"%1\" is in My Brushes, and travels with the document")
                              .arg(made.name)
                    : tr("\"%1\" edited — every stroke drawn with it has changed")
                              .arg(made.name));
    m_panels->sync();
    return true;
}

bool MainWindow::openSlideProperties()
{
    const Slide *slide = m_editor->activeSlide();
    if (!slide) {
        setHint(tr("Edit Slide — there is no slide; aim the camera to make one"));
        return false;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Slide"));
    auto *form = new QFormLayout(&dlg);
    auto *name = new QLineEdit(slide->name, &dlg);
    auto *transition = new QComboBox(&dlg);
    transition->addItems({QStringLiteral("Cut"), QStringLiteral("Fade"), QStringLiteral("Pan"),
                          QStringLiteral("Pan + Zoom")});
    transition->setCurrentText(slide->transition);
    auto *transitionMs = new QSpinBox(&dlg);
    transitionMs->setRange(0, 10000);
    transitionMs->setSuffix(tr(" ms"));
    transitionMs->setValue(slide->transitionMs);
    auto *hold = new QSpinBox(&dlg);
    hold->setRange(0, 60000);
    hold->setSuffix(tr(" ms"));
    hold->setValue(slide->holdMs);
    auto *reveal = new QComboBox(&dlg);
    reveal->addItems({QStringLiteral("All at once"), QStringLiteral("Progressive"),
                      QStringLiteral("Layer by layer")});
    reveal->setCurrentText(slide->reveal);
    form->addRow(tr("Name"), name);
    form->addRow(tr("Transition"), transition);
    form->addRow(tr("Transition time"), transitionMs);
    form->addRow(tr("Hold"), hold);
    form->addRow(tr("Reveal"), reveal);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (!studioRunner || !studioRunner(&dlg))
        return false;

    const QString newName = name->text();
    const QString newTransition = transition->currentText();
    const int newTransitionMs = transitionMs->value();
    const int newHold = hold->value();
    const QString newReveal = reveal->currentText();
    m_editor->mutateSlide(slide->id, tr("Edit Slide"), [&](Slide &s) {
        s.name = newName;
        s.transition = newTransition;
        s.transitionMs = newTransitionMs;
        s.holdMs = newHold;
        s.reveal = newReveal;
    });
    setHint(tr("%1 — %2, hold %3 ms, %4")
                    .arg(newName, newTransition)
                    .arg(newHold)
                    .arg(newReveal));
    return true;
}

bool MainWindow::exportGif(const QString &path, qreal scale)
{
    AnimExport::Options o;
    o.scale = scale;
    const AnimExport::Result r = AnimExport::gif(path, m_editor->doc(), o);
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not export"), r.error);
        setHint(tr("Animated GIF — %1").arg(r.error));
        return false;
    }
    setHint(tr("Exported %1 — %2 frames at %3 × %4%5")
                    .arg(QFileInfo(path).fileName())
                    .arg(r.frames)
                    .arg(r.frameSize.width())
                    .arg(r.frameSize.height())
                    .arg(r.warnings.isEmpty()
                                 ? QString()
                                 : QStringLiteral(" — ") + r.warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::exportSequence(const QString &path, qreal scale)
{
    AnimExport::Options o;
    o.scale = scale;
    const AnimExport::Result r = AnimExport::sequence(path, m_editor->doc(), o);
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not export"), r.error);
        setHint(tr("Image Sequence — %1").arg(r.error));
        return false;
    }
    setHint(tr("Exported %1 files, %2 to %3")
                    .arg(r.files.size())
                    .arg(QFileInfo(r.files.first()).fileName(),
                         QFileInfo(r.files.last()).fileName()));
    return true;
}

bool MainWindow::exportSpriteSheet(const QString &path, qreal scale, int columns)
{
    AnimExport::Options o;
    o.scale = scale;
    o.columns = columns;
    const AnimExport::Result r = AnimExport::spriteSheet(path, m_editor->doc(), o);
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not export"), r.error);
        setHint(tr("Sprite Sheet — %1").arg(r.error));
        return false;
    }
    setHint(tr("Exported %1 — %2 frames of %3 × %4, with %5")
                    .arg(QFileInfo(path).fileName())
                    .arg(r.frames)
                    .arg(r.frameSize.width())
                    .arg(r.frameSize.height())
                    .arg(QFileInfo(r.files.last()).fileName()));
    return true;
}

bool MainWindow::exportVideo(const QString &path, const QString &preset, qreal scale, int fps)
{
    AnimExport::Options o;
    o.scale = scale;
    o.fps = fps;
    o.preset = preset;
    const AnimExport::Result r = AnimExport::video(path, m_editor->doc(), o);
    if (!r.ok) {
        QMessageBox::critical(this, tr("Could not export"), r.error);
        setHint(tr("Video — %1").arg(r.error));
        return false;
    }
    setHint(tr("Exported %1 — %2 frames at %3 fps, %4 × %5%6")
                    .arg(QFileInfo(path).fileName())
                    .arg(r.frames)
                    .arg(fps)
                    .arg(r.frameSize.width())
                    .arg(r.frameSize.height())
                    .arg(r.warnings.isEmpty()
                                 ? QString()
                                 : QStringLiteral(" — ") + r.warnings.join(QStringLiteral("; "))));
    return true;
}

bool MainWindow::openVideoExport()
{
    // Asked before the dialog opens: a preset list and a frame rate are not
    // worth choosing when there is nothing to encode with, and the honest
    // answer is one message rather than a dialog that fails on OK.
    if (AnimExport::encoder().isEmpty()) {
        const QString why = tr("Video export needs ffmpeg, and this build cannot find one. "
                               "Install ffmpeg, or set GRAPHICARTIST_FFMPEG to it, or export "
                               "an Image Sequence and encode that.");
        QMessageBox::information(this, tr("Export Video"), why);
        setHint(tr("Video — %1").arg(why));
        return false;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Export Video"));
    auto *form = new QFormLayout(&dlg);
    auto *preset = new QComboBox(&dlg);
    for (const AnimExport::VideoPreset &p : AnimExport::videoPresets())
        preset->addItem(p.name);
    auto *fps = new QSpinBox(&dlg);
    fps->setRange(1, 60);
    fps->setValue(25);
    fps->setSuffix(tr(" fps"));
    auto *scale = new QSpinBox(&dlg);
    scale->setRange(10, 400);
    scale->setValue(100);
    scale->setSuffix(tr(" %"));
    form->addRow(tr("Preset"), preset);
    form->addRow(tr("Frame rate"), fps);
    form->addRow(tr("Scale"), scale);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    if (!studioRunner || !studioRunner(&dlg))
        return false;

    const AnimExport::VideoPreset &chosen = AnimExport::videoPreset(preset->currentText());
    // The chooser's filter and its suggested name both come from the preset, so
    // picking WebM and being handed "animation.mp4" cannot happen.
    const QString path = saveChooser(
            tr("Export Video"), QStringLiteral("animation.") + chosen.suffix,
            QStringLiteral("%1 (*.%2)").arg(chosen.suffix.toUpper(), chosen.suffix));
    if (path.isEmpty())
        return false;
    return exportVideo(path, chosen.name, scale->value() / 100.0, fps->value());
}

void MainWindow::wireCameraRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("presentation-camera"))
        return;
    ContextBar *bar = m_contextToolbar;
    Editor *ed = m_editor;
    if (!bar)
        return;

    const auto button = [bar](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QString::fromUtf8(label),
                             member ? QString::fromUtf8(member) : QLatin1String("")));
    };
    const auto combo = [bar](const char *label) {
        return qobject_cast<QComboBox *>(bar->control(QString::fromUtf8(label)));
    };
    const auto spin = [bar](const char *label) {
        return qobject_cast<QSpinBox *>(bar->control(QString::fromUtf8(label)));
    };

    if (auto *box = combo("Ratio")) {
        box->setCurrentText(ed->doc().slideRatio);
        connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
            ed->setSlideRatio(box->itemText(index));
            setHint(tr("Slide ratio %1 — every camera follows it").arg(box->itemText(index)));
        });
        bar->claim(box);
    }
    if (auto *b = button("Insert Slide")) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            ed->addSlide(m_canvas->visibleDocRect());
            setHint(tr("Insert Slide — %1 slides").arg(ed->doc().slides.size()));
        });
        bar->claim(b);
    }
    if (auto *b = button("Delete Slide")) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            if (const Slide *s = ed->activeSlide())
                ed->deleteSlide(s->id);
            else
                setHint(tr("Delete Slide — there is no slide to delete"));
        });
        bar->claim(b);
    }
    if (auto *box = combo("Transition")) {
        if (const Slide *s = ed->activeSlide())
            box->setCurrentText(s->transition);
        connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
            const Slide *s = ed->activeSlide();
            if (!s) {
                setHint(tr("Transition — there is no slide yet"));
                return;
            }
            const QString name = box->itemText(index);
            ed->mutateSlide(s->id, tr("Transition"),
                            [name](Slide &slide) { slide.transition = name; });
        });
        bar->claim(box);
    }
    const struct
    {
        const char *label;
        void (*set)(Slide &, int);
    } times[] = {{"Transition Time", [](Slide &s, int ms) { s.transitionMs = ms; }},
                 {"Hold Time", [](Slide &s, int ms) { s.holdMs = ms; }}};
    for (const auto &t : times) {
        if (auto *box = spin(t.label)) {
            if (const Slide *s = ed->activeSlide()) {
                box->setValue(QLatin1String(t.label) == QLatin1String("Hold Time") ? s->holdMs
                                                                                   : s->transitionMs);
            }
            const auto setter = t.set;
            const QString key = QStringLiteral("camera-row/") + QLatin1String(t.label);
            connect(box, &QSpinBox::valueChanged, this, [ed, setter, key](int ms) {
                const Editor::EditRun one(ed, key);
                if (const Slide *s = ed->activeSlide())
                    ed->mutateSlide(s->id, tr("Slide Timing"),
                                    [setter, ms](Slide &slide) { setter(slide, ms); });
            });
            bar->claim(box);
        }
    }
    if (auto *box = combo("Reveal")) {
        if (const Slide *s = ed->activeSlide())
            box->setCurrentText(s->reveal);
        connect(box, &QComboBox::activated, this, [this, ed, box](int index) {
            const Slide *s = ed->activeSlide();
            if (!s)
                return;
            const QString name = box->itemText(index);
            ed->mutateSlide(s->id, tr("Reveal"), [name](Slide &slide) { slide.reveal = name; });
            setHint(tr("Reveal — %1, %2 step(s)")
                            .arg(name)
                            .arg(Anim::revealSteps(ed->doc(), *ed->activeSlide())));
        });
        bar->claim(box);
    }
    if (auto *b = button("Loop")) {
        b->setCheckable(true);
        b->setChecked(ed->doc().anim.loop);
        connect(b, &QAbstractButton::toggled, this, [this, ed](bool on) {
            AnimSettings a = ed->doc().anim;
            a.loop = on;
            ed->setAnim(a);
            setHint(on ? tr("Loop — the presentation starts again at the end")
                       : tr("Loop off — the presentation stops on the last slide"));
        });
        bar->claim(b);
    }
    if (auto *b = button("Preview")) {
        connect(b, &QAbstractButton::clicked, this, [this] { openPreview(); });
        bar->claim(b);
    }
    if (auto *b = button("Export…")) {
        connect(b, &QAbstractButton::clicked, this, [this] {
            if (QAction *a = menuAction(QStringLiteral("File ▸ Export ▸ Animated GIF…")))
                a->trigger();
        });
        bar->claim(b);
    }
}

bool MainWindow::openCreateContour()
{
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Create Contour — select an object first"));
        return false;
    }
    ContourDialog dialog(worldBounds(m_editor->doc(), m_editor->selection()), this);
    if (!studioRunner(&dialog))
        return false;
    const int made = m_editor->createContour(dialog.contour());
    setHint(made ? tr("Create Contour — %1 contour object(s); select them with the Pointer "
                      "tool to move or colour them")
                           .arg(made)
                 : tr("Create Contour — nothing to contour: an inside contour that wide "
                      "consumes the shape"));
    return made > 0;
}

bool MainWindow::openDrawingScale()
{
    const Document &d = m_editor->doc();
    DrawingScaleDialog dlg(d.drawingScale, d.units, this);
    if (!studioRunner(&dlg))
        return false;
    const Doc::DrawingScale s = dlg.scale();
    if (s == d.drawingScale)
        return false;
    m_editor->setDrawingScale(s);
    // Nothing on the page moved, so a repaint of the canvas would say nothing.
    // What changed is every measurement, and those live in the rulers, the
    // status bar and the geometry fields.
    syncRulers();
    updateStatus();
    syncPointerGeometry();
    setHint(s.enabled ? tr("Drawing Scale — %1:%2; the rulers now measure what you are "
                           "drawing, not the page")
                                .arg(s.doc, 0, 'f', 2)
                                .arg(s.real, 0, 'f', 2)
                      : tr("Drawing Scale — 1:1; the rulers measure the page itself"));
    return true;
}

bool MainWindow::openGridSpacing()
{
    const Geom::Unit u = m_editor->doc().units;
    GridSpacingDialog dlg(m_editor->doc().grid, u, this);
    if (!studioRunner(&dlg))
        return false;
    const Doc::Grid g = dlg.grid();
    if (g == m_editor->doc().grid)
        return false;
    m_editor->setGrid(g);
    // The canvas repaints off Editor::changed like any other edit, so there is
    // nothing to ask it for here. What is worth saying is the step, because the
    // grid may well be switched off — the spacing is still what the snap moves
    // by, and that is the half of this a dialog-shaped reading of it misses.
    const int dp = Geom::unitPrecision(u);
    setHint(tr("Grid Spacing — %1 %2 in %3, so objects snap every %4 %2")
                    .arg(Geom::toUnit(g.spacing, u), 0, 'f', dp)
                    .arg(Geom::unitSuffix(u))
                    .arg(g.divisions)
                    .arg(Geom::toUnit(g.spacing, u) / qMax(1, g.divisions), 0, 'f', dp + 1));
    return true;
}

bool MainWindow::openRoughen()
{
    if (m_editor->selection().isEmpty()) {
        setHint(tr("Roughen — select an object first"));
        return false;
    }
    RoughenDialog dialog(this);
    if (!studioRunner(&dialog))
        return false;
    const int n = m_editor->roughenSelection(dialog.roughen());
    // Worth saying that the object is a curve now: a rectangle that went in
    // comes out as nodes you can drag, and the Node tool is the thing to reach
    // for next rather than the rectangle's own width and height.
    setHint(n ? tr("Roughen — %1 object(s) roughened; each is now an editable curve, so the "
                   "Node tool can tidy any spike you did not want")
                        .arg(n)
              : tr("Roughen — nothing roughened: a picture or a text object has no outline to "
                   "perturb (Convert to Curves first)"));
    return n > 0;
}

// ---------------------------------------------------------- picture rows ---

void MainWindow::wirePictureRows(const QString &rowTool)
{
    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;

    const auto button = [bar](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QString::fromUtf8(label),
                             member ? QString::fromUtf8(member) : QLatin1String("")));
    };
    const auto onClick = [this, bar](QAbstractButton *b, std::function<void()> run) {
        if (!b)
            return;
        connect(b, &QAbstractButton::clicked, this, [run] { run(); });
        bar->claim(b);
    };
    const auto combo = [bar](const char *label) {
        return qobject_cast<QComboBox *>(bar->control(QString::fromUtf8(label)));
    };

    // --- §8's Picture overlay: appended to whatever row is showing ----------

    onClick(button("Cutout…"), [this] { openCutout(); });
    onClick(button("Photo Filters…"), [this] { openPhotoFilters(); });
    onClick(button("Replace…"), [this] {
        const QStringList paths = pictureChooser ? pictureChooser() : QStringList();
        if (paths.isEmpty())
            return;
        QString error;
        if (!m_editor->replacePicture(paths.first(), !m_canvas->pictureEmbeds(), &error))
            setHint(error);
        else
            setHint(tr("Replaced — the filter stack carried over, the crop did not"));
    });
    onClick(button("Reset Crop"), [this] {
        m_editor->releaseCrop();
        setHint(tr("Reset Crop — the whole picture is back"));
    });
    // The AutoTrace split: the button traces with the Logo profile, the arrow
    // picks one. Each menu entry is a profile, so they go through one handler.
    onClick(button("AutoTrace"), [this] { openAutoTrace(QStringLiteral("Logo")); });
    for (const char *profile : {"B/W", "Logo", "Photo"}) {
        if (QAction *a = bar->action(QStringLiteral("AutoTrace"),
                                     QString::fromUtf8(profile))) {
            const QString name = QString::fromUtf8(profile);
            connect(a, &QAction::triggered, this, [this, name] { openAutoTrace(name); });
            bar->claim(a);
        }
    }
    if (QComboBox *link = combo("Link/Embed")) {
        // The two items come from the spec’s own Values list, so the index is
        // read back by text rather than assumed: a reordered list in
        // docs/UI-SPEC.md must not silently invert what this does.
        const int linkedAt = link->findText(tr("Linked"), Qt::MatchFixedString);
        const int id = ed->firstSelectedPicture();
        const Node *n = id ? Doc::find(ed->doc(), id) : nullptr;
        QSignalBlocker block(link);
        link->setCurrentIndex(n && n->pic.linked ? qMax(0, linkedAt)
                                                 : (linkedAt == 0 ? 1 : 0));
        block.unblock();
        connect(link, &QComboBox::currentIndexChanged, this, [this, linkedAt](int i) {
            QString error;
            const bool linked = i == linkedAt;
            if (!m_editor->setPictureLinked(linked, &error))
                setHint(error);
            else
                setHint(linked ? tr("Linked — the drawing now reads the file on disk")
                               : tr("Embedded — the pixels are inside the drawing"));
        });
        bar->claim(link);
    }
    // §8's Enter Group and the curve overlay's Join, which the Pointer row
    // does not carry.
    onClick(button("Enter Group"), [this, ed] {
        if (!ed->enterGroup())
            setHint(tr("Enter Group — select a single group first"));
    });
    static const QVector<QPair<const char *, Editor::Boolean>> joins = {
            {"Add", Editor::Boolean::Unite},
            {"Subtract", Editor::Boolean::Subtract},
            {"Intersect", Editor::Boolean::Intersect},
            {"Exclude", Editor::Boolean::Exclude},
            {"Divide", Editor::Boolean::Divide}};
    for (const auto &join : joins) {
        if (QAction *a = bar->action(QStringLiteral("Join"), QString::fromUtf8(join.first))) {
            const Editor::Boolean op = join.second;
            connect(a, &QAction::triggered, this, [ed, op] { ed->booleanSelection(op); });
            bar->claim(a);
        }
    }
    onClick(button("Join"), [ed] { ed->booleanSelection(Editor::Boolean::Unite); });

    // --- §7.30, the Insert Picture tool's own row --------------------------

    if (rowTool == QLatin1String("insert-picture")) {
        if (QComboBox *placement = combo("Placement")) {
            QSignalBlocker block(placement);
            placement->setCurrentIndex(canvas->picturePlacement() == CanvasView::Placement::Drag
                                               ? 1
                                               : 0);
            block.unblock();
            connect(placement, &QComboBox::currentIndexChanged, this, [canvas](int i) {
                canvas->setPicturePlacement(i == 1 ? CanvasView::Placement::Drag
                                                   : CanvasView::Placement::Click);
            });
            bar->claim(placement);
        }
        // The radio run's two members, which set what the *next* placement
        // does — not what is already on the page.
        if (auto *linked = button("Link / Embed", "Linked")) {
            linked->setChecked(!canvas->pictureEmbeds());
            connect(linked, &QAbstractButton::clicked, this,
                    [canvas] { canvas->setPictureEmbeds(false); });
            bar->claim(linked);
        }
        if (auto *embedded = button("Link / Embed", "Embedded")) {
            embedded->setChecked(canvas->pictureEmbeds());
            connect(embedded, &QAbstractButton::clicked, this,
                    [canvas] { canvas->setPictureEmbeds(true); });
            bar->claim(embedded);
        }
        onClick(button("Browse…"), [this] {
            const QStringList paths = pictureChooser ? pictureChooser() : QStringList();
            if (paths.isEmpty())
                return;
            m_canvas->setPendingPictures(paths);
            setHint(paths.size() == 1
                            ? tr("Click or drag on the page to place %1")
                                      .arg(QFileInfo(paths.first()).fileName())
                            : tr("%1 pictures to place — one click or drag each")
                                      .arg(paths.size()));
        });
        // §7.30 #3's Picture List: a `gallery`, so a QToolButton whose menu
        // holds the pending files in the order they will be placed, each with
        // its own thumbnail. Choosing one moves it to the head of the queue —
        // the one thing a queue needs to be more than a read-out. Disabled
        // when there is nothing to place, rather than showing an empty menu.
        if (auto *list = qobject_cast<QToolButton *>(bar->control(QStringLiteral("Picture List")))) {
            const QStringList pending = canvas->pendingPictures();
            auto *menu = list->menu();
            if (!menu) {
                menu = new QMenu(list);
                Controls::showHintsOnHover(menu);
                list->setMenu(menu);
            }
            menu->clear();
            for (int i = 0; i < pending.size(); ++i) {
                const QString path = pending.at(i);
                QAction *a = menu->addAction(QFileInfo(path).fileName());
                a->setProperty("specLabel", QStringLiteral("Picture List"));
                a->setProperty("specMember", QFileInfo(path).fileName());
                // Composed: the labels are the files somebody just chose. The
                // hint says what choosing one *does*, which is the thing that
                // makes this a queue rather than a read-out — and the head of
                // the queue needs a different sentence, because choosing it
                // does nothing at all.
                a->setToolTip(i == 0 ? tr("%1 is next — click or drag on the page to place it")
                                               .arg(QFileInfo(path).fileName())
                                     : tr("Place %1 next instead, ahead of the rest of the queue")
                                               .arg(QFileInfo(path).fileName()));
                QPixmap thumb(path);
                if (!thumb.isNull())
                    a->setIcon(QIcon(thumb.scaled(tk("icon") * 2, tk("icon") * 2,
                                                  Qt::KeepAspectRatio,
                                                  Qt::SmoothTransformation)));
                connect(a, &QAction::triggered, this, [this, path] {
                    QStringList queue = m_canvas->pendingPictures();
                    queue.removeAll(path);
                    queue.prepend(path);
                    m_canvas->setPendingPictures(queue);
                    setHint(tr("%1 is next — click or drag on the page")
                                    .arg(QFileInfo(path).fileName()));
                });
            }
            list->setText(pending.isEmpty()
                                  ? tr("nothing to place")
                                  : tr("%1 (%2)")
                                            .arg(QFileInfo(pending.first()).fileName())
                                            .arg(pending.size()));
            list->setEnabled(!pending.isEmpty());
            bar->claim(list);
        }
    }

    // --- §7.20, the Crop tool ----------------------------------------------

    if (rowTool == QLatin1String("crop")) {
        if (auto *crop = button("Mode", "Crop to Shape")) {
            crop->setChecked(canvas->cropMode() == CanvasView::CropMode::Crop);
            connect(crop, &QAbstractButton::clicked, this, [this, canvas] {
                canvas->setCropMode(CanvasView::CropMode::Crop);
                setHint(tr("Crop to Shape — drag over a picture; Release Crop puts it back"));
            });
            bar->claim(crop);
        }
        if (auto *clip = button("Mode", "Clip to Shape")) {
            clip->setChecked(canvas->cropMode() == CanvasView::CropMode::Clip);
            connect(clip, &QAbstractButton::clicked, this, [this, canvas] {
                canvas->setCropMode(CanvasView::CropMode::Clip);
                setHint(tr("Clip to Shape — drag over anything; the object stays whole"));
            });
            bar->claim(clip);
        }
        if (auto *feather = qobject_cast<QLineEdit *>(
                    bar->control(QStringLiteral("Feather")))) {
            const int id = ed->firstSelectedPicture();
            const Node *n = id ? Doc::find(ed->doc(), id) : nullptr;
            feather->setText(QString::number(n ? qRound(n->pic.feather) : 0));
            connect(feather, &QLineEdit::textChanged, this, [this](const QString &text) {
                bool ok = false;
                const qreal v = text.toDouble(&ok);
                if (ok)
                    m_editor->mutatePicture(tr("Feather"), QStringLiteral("feather"),
                                            [v](Picture &p) { p.feather = qBound(0.0, v, 100.0); });
            });
            bar->claim(feather);
        }
        onClick(button("Release Crop"), [this] {
            m_editor->releaseCrop();
            setHint(tr("Release Crop — the whole picture is back and the clip is off"));
        });
        onClick(button("Select Cropped Object"), [this, ed] {
            const int id = ed->firstSelectedPicture();
            if (!id) {
                setHint(tr("Select Cropped Object — no cropped picture is selected"));
                return;
            }
            // The content *is* the node here: a crop narrows the picture's own
            // crop rect rather than putting it inside a frame object, so this
            // selects the picture and says so rather than pretending to dig
            // into a container that does not exist.
            ed->setSelection({id});
            setHint(tr("The picture is the object — a crop is stored on it, not in a frame"));
        });
    }
}

// ------------------------------------------------------------- text rows ---

void MainWindow::wireTextRow(const QString &rowTool)
{
    if (rowTool != QLatin1String("artistic-text") && rowTool != QLatin1String("frame-text"))
        return;

    ContextBar *bar = m_contextToolbar;
    CanvasView *canvas = m_canvas;
    Editor *ed = m_editor;

    const auto button = [bar](const char *label, const char *member = nullptr) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QString::fromUtf8(label),
                             member ? QString::fromUtf8(member) : QLatin1String("")));
    };
    const auto combo = [bar](const char *label) {
        return qobject_cast<QComboBox *>(bar->control(QString::fromUtf8(label)));
    };
    const auto slide = [bar](const char *label) {
        return qobject_cast<QLineEdit *>(bar->control(QString::fromUtf8(label)));
    };
    const auto spin = [bar](const char *label) {
        return bar->control(QString::fromUtf8(label), QLatin1String(""));
    };
    /** Character formatting, guarded against the sync that follows it. */
    const auto charFmt = [this, canvas](const char *what,
                                        std::function<void(Doc::CharFmt &)> fn) {
        if (m_syncingRow)
            return;
        canvas->applyTextFormat(tr(what), fn);
        syncTextRow();
    };
    const auto paraFmt = [this, canvas](const char *what,
                                        std::function<void(Doc::ParaFmt &)> fn) {
        if (m_syncingRow)
            return;
        canvas->applyTextParaFormat(tr(what), fn);
        syncTextRow();
    };

    /** Replace a generated control's placeholder items once. A Values cell
     *  that is prose — "installed fonts, previewed in their own face" — is
     *  parsed into items like any list, so counting them is not a reliable
     *  "has this been filled in yet"; a property is. */
    const auto fillOnce = [](QWidget *w) {
        if (!w || w->property("itemsFilled").toBool())
            return false;
        w->setProperty("itemsFilled", true);
        return true;
    };
    /** A `split`'s arrow menu, so a prose Values cell can be replaced by the
     *  presets the row actually offers. */
    const auto setSplitItems = [bar](const char *label, const QStringList &items) {
        QAction *first = bar->action(QString::fromUtf8(label), QString());
        auto *menu = first ? qobject_cast<QMenu *>(first->parent()) : nullptr;
        if (!menu || menu->property("itemsFilled").toBool())
            return;
        menu->setProperty("itemsFilled", true);
        menu->clear();
        // clear() took the generated items' hints with them, so these compose
        // their own the way Controls' split items do — and off the same
        // sentence, read back from the button the menu hangs under, which
        // cannot disagree with the control's own hint because it *is* it.
        //
        // This is the thirteenth place in app/src that puts items on a menu and
        // the only one `grep "new QMenu"` does not find, which is how it was
        // missed when JAN-770 was written: the menu is Controls', the items are
        // these. ShellTest::everyMenuOffTheMenuBarSaysWhatItDoesAndQtWillShowIt
        // found it on its first run, which is the case earning its keep.
        const QString tip = menu->parentWidget() ? menu->parentWidget()->toolTip() : QString();
        for (const QString &item : items) {
            QAction *a = menu->addAction(item);
            if (!tip.isEmpty())
                a->setToolTip(QStringLiteral("%1 — %2").arg(item, tip));
            // The same two properties the generated controls carry, so
            // ContextBar::action() finds these exactly as it finds those.
            a->setProperty("specLabel", QString::fromUtf8(label));
            a->setProperty("specMember", item);
        }
    };

    // Two of the splits have prose in their Values cell — it describes the
    // control rather than listing items — so they get the items the row really
    // offers, before anything connects to them. Preset Text Paths does not
    // need this: §7.28 #15 names its four presets, so the generated menu is
    // already right.
    setSplitItems("Underline", {QStringLiteral("single"), QStringLiteral("double"),
                                QStringLiteral("thick")});
    setSplitItems("Bullets / Numbering", {QStringLiteral("none"), QStringLiteral("disc"),
                                          QStringLiteral("circle"), QStringLiteral("square")});

    // --- #1 Font: the installed families, each drawn in its own face -------
    if (auto *box = combo("Font")) {
        if (fillOnce(box)) {
            box->clear();
            const QStringList families = QFontDatabase::families();
            box->addItems(families);
            for (int i = 0; i < families.size(); ++i) {
                // "previewed in their own face" — the one thing that makes a
                // font list usable rather than a list of names.
                QFont f(families.at(i));
                // The window font is set in pixels from the tokens, and a
                // pixel-sized QFont answers -1 for its point size — so asking
                // for "one point bigger" set every preview to 0 and Qt
                // warned about it 40 times a row build.
                if (font().pointSizeF() > 0)
                    f.setPointSizeF(font().pointSizeF() + 1);
                else
                    f.setPixelSize(qMax(1, font().pixelSize() + 1));
                box->setItemData(i, f, Qt::FontRole);
            }
            box->setMaxVisibleItems(24);
            box->setInsertPolicy(QComboBox::NoInsert);
            box->setFixedWidth(148);
            // Each item carrying its own face is what makes the list usable,
            // and it is also a trap: QListView asks the delegate for a size
            // hint per item, and a distinct font per item means a distinct
            // font engine per item — FT_New_Face once for all 700-odd
            // families. That happens on every layout of the item view, and
            // re-parenting the combo (which every context-row rebuild does,
            // §6.2) re-resolves its font and relayouts the view. The row was
            // taking minutes to swap away from a text tool.
            //
            // Uniform item sizes means one size hint for the whole list, and
            // only the ~24 visible rows ever load a face. The trade is that a
            // family taller than the first one is clipped rather than growing
            // its row; every preview is set to the same point size, so the
            // spread is small, and a freeze is the worse of the two.
            if (auto *view = qobject_cast<QListView *>(box->view()))
                view->setUniformItemSizes(true);
        }
        connect(box, &QComboBox::currentTextChanged, this,
                [charFmt](const QString &family) {
                    if (family.isEmpty())
                        return;
                    charFmt("Font", [family](Doc::CharFmt &f) { f.family = family; });
                });
        bar->claim(box);
    }

    // --- #2 Size ----------------------------------------------------------
    if (auto *box = combo("Size")) {
        if (fillOnce(box)) {
            box->clear();
            for (int pt : {4, 6, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 60, 72,
                           96, 144})
                box->addItem(QString::number(pt));
            box->setFixedWidth(62);
        }
        connect(box, &QComboBox::currentTextChanged, this, [charFmt](const QString &text) {
            bool ok = false;
            const qreal pt = text.toDouble(&ok);
            if (!ok)
                return;
            const qreal clamped = qBound(4.0, pt, 1638.0); // §7.28 #2
            charFmt("Size", [clamped](Doc::CharFmt &f) { f.size = clamped; });
        });
        bar->claim(box);
    }

    // --- #3–6 the character toggles --------------------------------------
    if (auto *b = button("Bold")) {
        connect(b, &QAbstractButton::toggled, this,
                [charFmt](bool on) { charFmt("Bold", [on](Doc::CharFmt &f) { f.bold = on; }); });
        bar->claim(b);
    }
    if (auto *b = button("Italic")) {
        connect(b, &QAbstractButton::toggled, this, [charFmt](bool on) {
            charFmt("Italic", [on](Doc::CharFmt &f) { f.italic = on; });
        });
        bar->claim(b);
    }
    if (auto *b = button("Underline")) {
        b->setCheckable(true);
        connect(b, &QAbstractButton::toggled, this, [charFmt](bool on) {
            charFmt("Underline", [on](Doc::CharFmt &f) {
                f.underline = on ? Doc::CharFmt::Single : Doc::CharFmt::NoUnderline;
            });
        });
        bar->claim(b);
    }
    for (const auto &pair : {std::make_pair("single", Doc::CharFmt::Single),
                             std::make_pair("double", Doc::CharFmt::Double),
                             std::make_pair("thick", Doc::CharFmt::Thick)}) {
        if (auto *a = bar->action(QStringLiteral("Underline"), QLatin1String(pair.first))) {
            const Doc::CharFmt::Underline u = pair.second;
            connect(a, &QAction::triggered, this, [charFmt, u] {
                charFmt("Underline", [u](Doc::CharFmt &f) { f.underline = u; });
            });
            bar->claim(a);
        }
    }
    for (const auto &pair : {std::make_pair("Superscript", Doc::CharFmt::Super),
                             std::make_pair("Subscript", Doc::CharFmt::Sub)}) {
        if (auto *b = button("Script", pair.first)) {
            const Doc::CharFmt::Script sc = pair.second;
            connect(b, &QAbstractButton::clicked, this, [charFmt, sc](bool on) {
                // The run's default is "none", so clicking the active member
                // again turns it off rather than being a no-op.
                charFmt("Script", [sc, on](Doc::CharFmt &f) {
                    f.script = on ? sc : Doc::CharFmt::Baseline;
                });
            });
            bar->claim(b);
        }
    }

    // --- #7 OpenType features --------------------------------------------
    // The only control on this row whose *items* are not the same twice: which
    // features exist is a question about the font under the caret, so the menu
    // is rebuilt every time it opens rather than filled once like Underline's.
    if (QAction *first = bar->action(QStringLiteral("OpenType features"), QString())) {
        if (auto *menu = qobject_cast<QMenu *>(first->parent())) {
            connect(menu, &QMenu::aboutToShow, this, [this, menu] { rebuildOpenTypeMenu(menu); });
            // Claimed before the rebuild below, which clears the menu and so
            // deletes `first`.
            bar->claim(first);
            // Once now as well: the generated items are the Values cell's four
            // group names ("ligatures, alternates, …"), which are prose about
            // the control and not features anything could apply.
            rebuildOpenTypeMenu(menu);
            if (auto *b = qobject_cast<QToolButton *>(button("OpenType features"))) {
                // No one feature stands for the rest — a face has whichever it
                // has — so the button has no entry of its own: its click opens
                // the list and the list is all of it (JAN-979).
                Controls::splitFaceEntry(b)->setVisible(false);
            }
        }
    }

    // --- #8 Align, #9 Tracking, #10 Leading ------------------------------
    for (const auto &pair : {std::make_pair("left", Doc::ParaFmt::Left),
                             std::make_pair("centre", Doc::ParaFmt::Centre),
                             std::make_pair("right", Doc::ParaFmt::Right),
                             std::make_pair("justify", Doc::ParaFmt::Justify)}) {
        if (auto *b = button("Align", pair.first)) {
            const Doc::ParaFmt::Align a = pair.second;
            connect(b, &QAbstractButton::clicked, this, [paraFmt, a] {
                paraFmt("Align", [a](Doc::ParaFmt &p) { p.align = a; });
            });
            bar->claim(b);
        }
    }
    if (auto *e = slide("Tracking")) {
        connect(e, &QLineEdit::textChanged, this, [ed, charFmt](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (!ok)
                return;
            const qreal t = qBound(-200.0, v, 800.0);
            const Editor::EditRun one(ed, QStringLiteral("text-row/Tracking"));
            charFmt("Tracking", [t](Doc::CharFmt &f) { f.tracking = t; });
        });
        bar->claim(e);
    }
    if (auto *e = slide("Leading")) {
        connect(e, &QLineEdit::textChanged, this, [ed, paraFmt](const QString &text) {
            bool ok = false;
            const qreal v = text.toDouble(&ok);
            if (!ok)
                return;
            const qreal l = qBound(50.0, v, 400.0);
            const Editor::EditRun one(ed, QStringLiteral("text-row/Leading"));
            paraFmt("Leading", [l](Doc::ParaFmt &p) { p.leading = l; });
        });
        bar->claim(e);
    }

    // --- #11 Bullets, #12 Level ------------------------------------------
    static const QVector<QPair<QString, Doc::ParaFmt::Bullet>> kBullets = {
            {QStringLiteral("none"), Doc::ParaFmt::NoBullet},
            {QStringLiteral("disc"), Doc::ParaFmt::Disc},
            {QStringLiteral("circle"), Doc::ParaFmt::Circle},
            {QStringLiteral("square"), Doc::ParaFmt::Square}};
    for (const auto &pair : kBullets) {
        if (auto *a = bar->action(QStringLiteral("Bullets / Numbering"), pair.first)) {
            const Doc::ParaFmt::Bullet b = pair.second;
            connect(a, &QAction::triggered, this, [paraFmt, b] {
                paraFmt("Bullets", [b](Doc::ParaFmt &p) { p.bullet = b; });
            });
            bar->claim(a);
        }
    }
    if (auto *b = button("Bullets / Numbering")) {
        connect(b, &QAbstractButton::clicked, this, [paraFmt] {
            // The button itself toggles the simplest list on and off; the
            // arrow picks which kind.
            paraFmt("Bullets", [](Doc::ParaFmt &p) {
                p.bullet = p.bullet == Doc::ParaFmt::NoBullet ? Doc::ParaFmt::Disc
                                                              : Doc::ParaFmt::NoBullet;
            });
        });
        bar->claim(b);
    }
    for (const auto &pair : {std::make_pair("promote", -1), std::make_pair("demote", 1)}) {
        if (auto *b = button("Level", pair.first)) {
            const int delta = pair.second;
            connect(b, &QAbstractButton::clicked, this, [paraFmt, delta] {
                // A level is an indent you can count: promote and demote move
                // it by one em of the paragraph's own measure.
                paraFmt("Level", [delta](Doc::ParaFmt &p) {
                    const int was = p.level;
                    p.level = qBound(0, p.level + delta, 8);
                    p.indent = qMax(0.0, p.indent + (p.level - was) * 24.0);
                });
            });
            bar->claim(b);
        }
    }

    // --- #14 Fill: the row calls it "Fill", not "Fill Colour" ------------
    if (auto *b = button("Fill")) {
        connect(b, &QAbstractButton::clicked, this, [b, ed, canvas] {
            const QColor c = b->property("colour").value<QColor>();
            if (!c.isValid())
                return;
            ed->setFill(Doc::Paint::solid(c));
            canvas->setFillPaint(Doc::Paint::solid(c));
        });
        bar->claim(b);
    }

    // --- #15 Preset Text Paths, #16 Text Fitting, #17 Edit Text ----------
    if (auto *b = button("Preset Text Paths")) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            // A curve selected alongside the text is the path the user already
            // drew; only when there is none does a preset make sense.
            if (ed->fitTextToPath()) {
                setHint(tr("Fit Text to Path — the selected curve is now the text's baseline"));
                return;
            }
            if (m_canvas->applyTextPathPreset(QStringLiteral("arch")))
                setHint(tr("Preset Text Paths — arch. Its menu has the other presets."));
            else
                setHint(tr("Preset Text Paths — select a text object first"));
        });
        bar->claim(b);
    }
    for (const char *preset : {"arch", "arc", "circle", "wave"}) {
        if (auto *a = bar->action(QStringLiteral("Preset Text Paths"), QLatin1String(preset))) {
            const QString which = QLatin1String(preset);
            connect(a, &QAction::triggered, this, [this, which] {
                if (m_canvas->applyTextPathPreset(which))
                    setHint(tr("Preset Text Paths — %1").arg(which));
            });
            bar->claim(a);
        }
    }
    // The last item on the same arrow is the way back off the curve, so the
    // row offers the pair rather than only the door in. The menu item is the
    // other way to it; both run the same command.
    if (auto *a = bar->action(QStringLiteral("Preset Text Paths"), QStringLiteral("detach"))) {
        a->setText(tr("Detach Text from Path"));
        connect(a, &QAction::triggered, this, [this] { detachTextFromPath(); });
        bar->claim(a);
    }
    if (auto *box = combo("Text Fitting")) {
        connect(box, &QComboBox::currentTextChanged, this, [this, ed](const QString &name) {
            if (m_syncingRow)
                return;
            const Doc::TextBody::Fit fit = name.startsWith(QLatin1String("Shrink"))
                    ? Doc::TextBody::ShrinkText
                    : (name.startsWith(QLatin1String("Grow")) ? Doc::TextBody::GrowFrame
                                                              : Doc::TextBody::NoFit);
            const int id = m_canvas->textNode() ? m_canvas->textNode() : ed->firstSelectedText();
            if (!id)
                return;
            ed->editText(id, tr("Text Fitting"), QString(),
                         [fit](Doc::TextBody &b) { b.fit = fit; });
        });
        bar->claim(box);
    }
    if (auto *b = button("Edit Text window")) {
        connect(b, &QAbstractButton::clicked, this, [this] { editTextWindow(); });
        bar->claim(b);
    }

    if (rowTool != QLatin1String("frame-text"))
        return;

    // --- §7.29: the frame's own controls ---------------------------------
    /** A frame setting, applied to the frame being edited or to the selection.
     *  The frame being edited wins: the caret is the more specific answer to
     *  "which frame did you mean". */
    const auto onFrame = [this, ed](const char *what, std::function<void(Doc::Node &)> fn) {
        if (m_syncingRow)
            return;
        // Columns, Gutter and Inset are spun, so each is a named run.
        const Editor::EditRun one(ed, QStringLiteral("frame-row/") + QLatin1String(what));
        if (const int id = m_canvas->textNode())
            ed->mutateTextNode(id, tr(what), fn);
        else
            ed->mutateSelectedText(tr(what), fn);
    };

    if (auto *box = qobject_cast<QSpinBox *>(spin("Columns"))) {
        connect(box, &QSpinBox::valueChanged, this, [onFrame](int v) {
            onFrame("Columns", [v](Doc::Node &n) { n.text.columns = qBound(1, v, 20); });
        });
        bar->claim(box);
    }
    for (const auto &pair : {std::make_pair("Gutter", true), std::make_pair("Inset", false)}) {
        auto *box = qobject_cast<QDoubleSpinBox *>(spin(pair.first));
        if (!box)
            continue;
        const bool isGutter = pair.second;
        // The field is a length in the document's units; the document is in
        // pixels of 1/96 inch. A copy here would be a 72/96 error.
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, onFrame, isGutter](qreal v) {
            const qreal px = Geom::fromUnit(v, m_editor->doc().units);
            onFrame(isGutter ? "Gutter" : "Inset", [px, isGutter](Doc::Node &n) {
                if (isGutter)
                    n.text.gutter = qMax(0.0, px);
                else
                    n.text.inset = qMax(0.0, px);
            });
        });
        bar->claim(box);
    }
    for (const auto &pair : {std::make_pair("top", Doc::TextBody::Top),
                             std::make_pair("middle", Doc::TextBody::Middle),
                             std::make_pair("bottom", Doc::TextBody::Bottom)}) {
        if (auto *b = button("Vertical align", pair.first)) {
            const Doc::TextBody::VAlign v = pair.second;
            connect(b, &QAbstractButton::clicked, this, [onFrame, v] {
                onFrame("Vertical Align", [v](Doc::Node &n) { n.text.vAlign = v; });
            });
            bar->claim(b);
        }
    }
    if (auto *b = button("Link Frames")) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            if (ed->linkTextFrames())
                setHint(tr("Link Frames — overflow now pours into the next frame"));
            else
                setHint(tr("Link Frames — select two frames; the second must be empty"));
        });
        bar->claim(b);
    }
    if (auto *b = button("Unlink")) {
        connect(b, &QAbstractButton::clicked, this, [this, ed] {
            ed->unlinkTextFrames();
            setHint(tr("Unlink — each frame keeps the text it was showing"));
        });
        bar->claim(b);
    }
    if (auto *box = combo("Autofit")) {
        connect(box, &QComboBox::currentTextChanged, this, [this, onFrame](const QString &name) {
            const Doc::TextBody::Fit fit = name.startsWith(QLatin1String("Shrink"))
                    ? Doc::TextBody::ShrinkText
                    : (name.startsWith(QLatin1String("Grow")) ? Doc::TextBody::GrowFrame
                                                              : Doc::TextBody::NoFit);
            onFrame("Autofit", [fit](Doc::Node &n) { n.text.fit = fit; });
        });
        bar->claim(box);
    }
}

void MainWindow::syncTextRow()
{
    if (m_tool != QLatin1String("artistic-text") && m_tool != QLatin1String("frame-text"))
        return;
    ContextBar *bar = m_contextToolbar;
    const Doc::CharFmt f = m_canvas->currentTextFormat();
    const Doc::ParaFmt p = m_canvas->currentTextParaFormat();

    m_syncingRow = true; // the fields write back, so the sync must not look like typing
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Font")))) {
        const int at = box->findText(f.family.isEmpty() ? TextLayout::defaultFamily() : f.family);
        if (at >= 0)
            box->setCurrentIndex(at);
    }
    if (auto *box = qobject_cast<QComboBox *>(bar->control(QStringLiteral("Size"))))
        box->setCurrentText(QString::number(f.size, 'g', 4));
    const auto check = [bar](const char *label, bool on) {
        if (auto *b = qobject_cast<QAbstractButton *>(bar->control(QString::fromUtf8(label)))) {
            if (b->isCheckable())
                b->setChecked(on);
        }
    };
    check("Bold", f.bold);
    check("Italic", f.italic);
    check("Underline", f.underline != Doc::CharFmt::NoUnderline);
    const auto member = [bar](const char *label, const char *m) {
        return qobject_cast<QAbstractButton *>(
                bar->control(QString::fromUtf8(label), QString::fromUtf8(m)));
    };
    if (auto *b = member("Script", "Superscript"))
        b->setChecked(f.script == Doc::CharFmt::Super);
    if (auto *b = member("Script", "Subscript"))
        b->setChecked(f.script == Doc::CharFmt::Sub);
    static const char *aligns[] = {"left", "centre", "right", "justify"};
    for (int i = 0; i < 4; ++i) {
        if (auto *b = member("Align", aligns[i]))
            b->setChecked(int(p.align) == i);
    }
    if (auto *e = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Tracking"))))
        e->setText(QString::number(qRound(f.tracking)));
    if (auto *e = qobject_cast<QLineEdit *>(bar->control(QStringLiteral("Leading"))))
        e->setText(QString::number(qRound(p.leading)));

    const int id = m_canvas->textNode() ? m_canvas->textNode() : m_editor->firstSelectedText();
    const Doc::Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (n && n->type == Doc::NodeType::Text) {
        if (auto *box = qobject_cast<QSpinBox *>(
                    bar->control(QStringLiteral("Columns"), QString())))
            box->setValue(n->text.columns);
        const Geom::Unit u = m_editor->doc().units;
        if (auto *box = qobject_cast<QDoubleSpinBox *>(
                    bar->control(QStringLiteral("Gutter"), QString())))
            box->setValue(Geom::toUnit(n->text.gutter, u));
        if (auto *box = qobject_cast<QDoubleSpinBox *>(
                    bar->control(QStringLiteral("Inset"), QString())))
            box->setValue(Geom::toUnit(n->text.inset, u));
        static const char *vAligns[] = {"top", "middle", "bottom"};
        for (int i = 0; i < 3; ++i) {
            if (auto *b = member("Vertical align", vAligns[i]))
                b->setChecked(int(n->text.vAlign) == i);
        }
        const QString fit = n->text.fit == Doc::TextBody::ShrinkText
                ? QStringLiteral("Shrink")
                : (n->text.fit == Doc::TextBody::GrowFrame ? QStringLiteral("Grow")
                                                           : QStringLiteral("None"));
        for (const char *label : {"Text Fitting", "Autofit"}) {
            if (auto *box = qobject_cast<QComboBox *>(bar->control(QString::fromUtf8(label)))) {
                for (int i = 0; i < box->count(); ++i) {
                    if (box->itemText(i).startsWith(fit)) {
                        box->setCurrentIndex(i);
                        break;
                    }
                }
            }
        }
    }
    // #15's Detach item follows the same rule as the menu item it duplicates:
    // greyed on anything that is not text riding a curve, never hidden.
    if (QAction *detach =
                bar->action(QStringLiteral("Preset Text Paths"), QStringLiteral("detach")))
        detach->setEnabled(textOnPathId() != 0);
    m_syncingRow = false;
}

// ------------------------------------------------------ OpenType features ---

void MainWindow::rebuildOpenTypeMenu(QMenu *menu)
{
    if (!menu || !m_canvas)
        return;
    menu->clear();
    // JAN-728's rule, which this menu is built too late to have inherited from
    // the row: an item that carries a hint in a menu that will not show one is
    // a hint nobody ever reads.
    menu->setToolTipsVisible(true);

    // Which font to ask. Unlike PAGEdesigner's menu there is no "put the caret
    // in some text" case to answer: currentTextFormat() falls back to the style
    // the *next* text object will take, which is a real answer and the one
    // Bold and Size next door have always given with nothing selected.
    const Doc::CharFmt fmt = m_canvas->currentTextFormat();
    const QFont font = TextLayout::shapingFont(fmt);
    const QStringList offered = OpenType::offered(font);
    if (offered.isEmpty()) {
        // Never absent, and never present and silently doing nothing: the menu
        // says which face came up empty, because the answer is about the font
        // and not about the application.
        QAction *note = menu->addAction(
                tr("%1 offers no OpenType features").arg(font.family()));
        note->setEnabled(false);
        return;
    }

    for (const OpenType::Feature &feature : OpenType::features()) {
        if (!offered.contains(feature.tag))
            continue;
        QAction *item = menu->addAction(feature.name);
        item->setObjectName(QStringLiteral("opentype:%1").arg(feature.tag));
        // The two properties every generated control carries, so that
        // ContextBar::action() finds these exactly as it finds those.
        item->setProperty("specLabel", QStringLiteral("OpenType features"));
        item->setProperty("specMember", feature.tag);
        item->setCheckable(true);
        item->setChecked(fmt.features.contains(feature.tag));
        // The sample is the preview: what this feature changes, in the face it
        // would change it in. On the tooltip so it reads over the open menu and
        // on the status tip so it reads in the hint bar — the item is in a
        // popup, and which of the two a person is looking at depends on how
        // they got there.
        const QString preview = QStringLiteral("%1 — %2").arg(feature.name, feature.sample);
        item->setToolTip(preview);
        item->setStatusTip(preview);
        const QString tag = feature.tag;
        connect(item, &QAction::triggered, this,
                [this, tag](bool on) { setOpenTypeFeature(tag, on); });
    }
}

void MainWindow::setOpenTypeFeature(const QString &tag, bool on)
{
    const OpenType::Feature *feature = OpenType::feature(tag);
    if (!feature || m_syncingRow)
        return;
    const QString what = on ? tr("Apply %1").arg(feature->name)
                            : tr("Remove %1").arg(feature->name);
    m_canvas->applyTextFormat(what, [tag, on](Doc::CharFmt &f) {
        f.features = OpenType::toggle(f.features, tag, on);
    });
    setHint(what + QLatin1Char('.'));
    syncTextRow();
}

int MainWindow::textOnPathId() const
{
    // The object being typed into counts even when it is not in the selection,
    // which is how every other control on §7.28's row reads the node.
    const int id = m_canvas->textNode() ? m_canvas->textNode()
                                        : m_editor->firstSelectedTextOnPath();
    const Doc::Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    const bool onPath = n && n->type == Doc::NodeType::Text
            && n->text.flow == Doc::TextBody::OnPath && !n->locked;
    return onPath ? id : 0;
}

void MainWindow::detachTextFromPath()
{
    const int id = textOnPathId();
    if (!id) {
        setHint(tr("Detach Text from Path — select a text object that is on a path"));
        return;
    }
    m_editor->detachTextFromPath(id);
    setHint(tr("Detached — ordinary text again, where it was sitting on the curve"));
}

void MainWindow::syncDetachTextAction()
{
    QAction *a = menuAction(QStringLiteral("Format ▸ Detach Text from Path"));
    if (!a)
        return;
    const bool on = textOnPathId() != 0;
    a->setEnabled(on);
    // A greyed item still has to say why, as File ▸ Restore Last Session does:
    // disabled with no explanation reads as broken.
    a->setStatusTip(on ? tr("Take the text off its curve and leave it where it is")
                       : tr("Detach Text from Path — select a text object that is on a path"));
}

void MainWindow::editTextWindow()
{
    const int id = m_canvas->textNode() ? m_canvas->textNode() : m_editor->firstSelectedText();
    const Doc::Node *n = id ? Doc::find(m_editor->doc(), id) : nullptr;
    if (!n || n->type != Doc::NodeType::Text) {
        setHint(tr("Edit Text — select a text object first"));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Text"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *edit = new QPlainTextEdit(n->text.plain(), &dlg);
    edit->setMinimumSize(420, 240);
    // The window shows the characters, not the formatting: it is for getting a
    // lot of text in, and saying so is better than losing runs silently.
    auto *note = new QLabel(tr("Characters only — formatting is kept as it is."), &dlg);
    note->setObjectName(QStringLiteral("hint"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(edit);
    lay->addWidget(note);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!studioRunner(&dlg))
        return;

    const QString text = edit->toPlainText();
    const Doc::CharFmt keep = TextLayout::formatAt(n->text, 0);
    const Doc::ParaFmt keepPara = TextLayout::paraFormatAt(n->text, 0);
    m_editor->editText(id, tr("Edit Text"), QString(), [&text, keep, keepPara](Doc::TextBody &b) {
        const Doc::TextBody made = Doc::TextBody::of(text, keep);
        b.paras = made.paras;
        for (Doc::TextPara &para : b.paras)
            para.fmt = keepPara;
    });
    setHint(tr("Edit Text — %1 character(s)").arg(text.size()));
}

void MainWindow::characterDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Character"));
    auto *form = new QFormLayout;
    const Doc::CharFmt now = m_canvas->currentTextFormat();

    auto *family = new QComboBox(&dlg);
    family->addItems(QFontDatabase::families());
    family->setCurrentText(now.family.isEmpty() ? TextLayout::defaultFamily() : now.family);
    auto *size = new QDoubleSpinBox(&dlg);
    size->setRange(4, 1638);
    size->setDecimals(1);
    size->setSuffix(QStringLiteral(" pt"));
    size->setValue(now.size);
    auto *bold = new QCheckBox(tr("Bold"), &dlg);
    bold->setChecked(now.bold);
    auto *italic = new QCheckBox(tr("Italic"), &dlg);
    italic->setChecked(now.italic);
    auto *underline = new QComboBox(&dlg);
    underline->addItems({tr("None"), tr("Single"), tr("Double"), tr("Thick")});
    underline->setCurrentIndex(int(now.underline));
    auto *script = new QComboBox(&dlg);
    script->addItems({tr("Normal"), tr("Superscript"), tr("Subscript")});
    script->setCurrentIndex(int(now.script));
    auto *tracking = new QDoubleSpinBox(&dlg);
    tracking->setRange(-200, 800);
    tracking->setSuffix(QStringLiteral(" /1000 em"));
    tracking->setValue(now.tracking);

    form->addRow(tr("Font"), family);
    form->addRow(tr("Size"), size);
    form->addRow(QString(), bold);
    form->addRow(QString(), italic);
    form->addRow(tr("Underline"), underline);
    form->addRow(tr("Script"), script);
    form->addRow(tr("Tracking"), tracking);

    auto *lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!studioRunner(&dlg))
        return;

    m_canvas->applyTextFormat(tr("Character"), [&](Doc::CharFmt &f) {
        f.family = family->currentText();
        f.size = size->value();
        f.bold = bold->isChecked();
        f.italic = italic->isChecked();
        f.underline = Doc::CharFmt::Underline(underline->currentIndex());
        f.script = Doc::CharFmt::Script(script->currentIndex());
        f.tracking = tracking->value();
    });
    syncTextRow();
}

void MainWindow::paragraphDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Paragraph"));
    const Doc::ParaFmt now = m_canvas->currentTextParaFormat();
    const Geom::Unit u = m_editor->doc().units;

    auto *align = new QComboBox(&dlg);
    align->addItems({tr("Left"), tr("Centre"), tr("Right"), tr("Justify")});
    align->setCurrentIndex(int(now.align));
    auto *leading = new QDoubleSpinBox(&dlg);
    leading->setRange(50, 400);
    leading->setSuffix(QStringLiteral(" %"));
    leading->setValue(now.leading);
    const auto lengthBox = [&dlg, u](qreal px) {
        auto *b = new QDoubleSpinBox(&dlg);
        b->setRange(0, 1000);
        b->setDecimals(2);
        b->setSuffix(QStringLiteral(" %1").arg(Geom::unitSuffix(u)));
        b->setValue(Geom::toUnit(px, u));
        return b;
    };
    auto *before = lengthBox(now.spaceBefore);
    auto *after = lengthBox(now.spaceAfter);
    auto *indent = lengthBox(now.indent);

    auto *form = new QFormLayout;
    form->addRow(tr("Align"), align);
    form->addRow(tr("Leading"), leading);
    form->addRow(tr("Space before"), before);
    form->addRow(tr("Space after"), after);
    form->addRow(tr("Left indent"), indent);

    auto *lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!studioRunner(&dlg))
        return;

    m_canvas->applyTextParaFormat(tr("Paragraph"), [&](Doc::ParaFmt &p) {
        p.align = Doc::ParaFmt::Align(align->currentIndex());
        p.leading = leading->value();
        p.spaceBefore = Geom::fromUnit(before->value(), u);
        p.spaceAfter = Geom::fromUnit(after->value(), u);
        p.indent = Geom::fromUnit(indent->value(), u);
    });
    syncTextRow();
}

void MainWindow::bulletsDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Bullets and Numbering"));
    const Doc::ParaFmt now = m_canvas->currentTextParaFormat();
    auto *kind = new QComboBox(&dlg);
    kind->addItems({tr("None"), tr("Disc"), tr("Circle"), tr("Square"), tr("Numbered")});
    kind->setCurrentIndex(int(now.bullet));
    auto *form = new QFormLayout;
    form->addRow(tr("List"), kind);
    auto *note = new QLabel(tr("Numbered lists draw no numeral yet — FEATURE-PARITY §F."), &dlg);
    note->setObjectName(QStringLiteral("hint"));
    auto *lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (!studioRunner(&dlg))
        return;
    m_canvas->applyTextParaFormat(tr("Bullets and Numbering"), [kind](Doc::ParaFmt &p) {
        p.bullet = Doc::ParaFmt::Bullet(kind->currentIndex());
    });
}

QMap<QString, int> MainWindow::contextZoneWidths(const QString &rowId)
{
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarById(rowId);
    if (!spec)
        spec = UiSpec::contextToolbarFor(rowId);
    QMap<QString, int> out{{QStringLiteral("A"), 0},
                           {QStringLiteral("B"), 0},
                           {QStringLiteral("B2"), 0},
                           {QStringLiteral("C"), 0},
                           {QStringLiteral("D"), 0},
                           {QStringLiteral("sep"), 0}};
    if (!spec)
        return out;

    // Lay the row out in a detached host so the real Qt metrics are measured,
    // not an estimate of them.
    auto *host = new QWidget;
    host->setFont(font());
    const int gap = tk("sp-2");
    for (const UiSpec::Control &c : rowControls(spec)) {
        QWidget *w = c.isSeparator ? Controls::contextSeparator(host) : Controls::makeContext(c, host);
        w->ensurePolished();
        const QString zone = c.isSeparator ? QStringLiteral("sep")
                                           : (c.zone.isEmpty() ? QStringLiteral("B") : c.zone);
        out[zone] += w->sizeHint().width() + gap;
    }
    delete host;
    return out;
}

// ------------------------------------------------------------------ tools ---

bool MainWindow::selectTool(const QString &toolId)
{
    const QString owner = m_memberOwner.value(toolId);
    const UiSpec::ContextToolbar *spec = UiSpec::contextToolbarFor(toolId);
    if (!spec && !owner.isEmpty())
        spec = UiSpec::contextToolbarFor(owner); // §5.2: members share the slot's row
    if (!spec && owner.isEmpty())
        return false;

    m_tool = toolId;
    for (auto it = m_toolButtons.cbegin(); it != m_toolButtons.cend(); ++it)
        it.value()->setChecked(it.key() == owner);
    for (ToolFlyout *row : std::as_const(m_toolFlyouts))
        row->setCurrent(toolId);

    rebuildContextToolbar(spec ? spec->tool : toolId);
    if (m_canvas)
        m_canvas->setTool(toolId);

    // rebuildContextToolbar() has named the row, including which §7.1 variant
    // it chose. Only a tool with no row at all is left to name here.
    if (!spec)
        m_toolName->setText(toolId);
    const QString title = m_toolName->text();

    static const QHash<QString, QString> hints = {
        {QStringLiteral("pointer"),
         tr("Click to select, drag to move. Handles resize; the round grip rotates. Shift "
            "constrains, Delete removes.")},
        {QStringLiteral("node"), tr("Drag a point to reshape the selected line or curve.")},
        {QStringLiteral("rotate"), tr("Drag to rotate the selection. Shift snaps to 15°.")},
        {QStringLiteral("pan"), tr("Drag to pan. Middle-drag or hold Space does this in any tool.")},
        {QStringLiteral("zoom"),
         tr("Click to zoom in, Alt-click to zoom out, drag a box to zoom to it.")},
        {QStringLiteral("straight-line"), tr("Drag to draw a line. Shift snaps to 15°.")},
        {QStringLiteral("pencil"), tr("Drag to draw freehand.")},
        {QStringLiteral("pen"), tr("Click to place points; Enter finishes, click the first point to "
                                   "close, Escape cancels.")},
        {QStringLiteral("fill"), tr("Click an object to fill it with the current colour.")},
        {QStringLiteral("flood"),
         tr("Click an area bounded by lines to flood it. What you get is a real closed "
            "shape, under the ink that bounded it — Clean Curves tidies its nodes.")},
        {QStringLiteral("colour-picker"), tr("Click anywhere to pick that colour as the fill.")},
        {QStringLiteral("artistic-text"),
         tr("Click to place a line of text and type. Click existing text to edit it; Escape "
            "finishes.")},
        {QStringLiteral("frame-text"),
         tr("Drag out a frame and type. Text that does not fit shows a red badge — Link Frames "
            "pours it into the next frame.")},
        {QStringLiteral("crop"),
         tr("Drag a handle to crop the selected picture. Nothing is thrown away — drag back out "
            "to recover it.")},
        {QStringLiteral("insert-picture"),
         tr("Click to place the picture at its own size, or drag out a frame to fit it to.")},
        {QStringLiteral("filter-effects"),
         tr("Pick an effect and set its parameters, or Edit… for the whole stack. The eye "
            "switches one off without losing its settings.")},
        {QStringLiteral("blend"),
         tr("Drag from one object to another to blend between them. The steps are generated, "
            "not drawn — change the count and they change. Release bakes them.")},
        {QStringLiteral("shape-builder"),
         tr("Drag from one shape to another to join them; click a shape to split it along "
            "whatever crosses it. Alt inverts Add and Subtract while you hold it.")},
        {QStringLiteral("replicate"),
         tr("Select an object, then drag out the boundary box to fill it with copies. The "
            "copies are generated, not drawn — come back and drag again to add or remove "
            "them. Spacing mode drags the gaps instead; Release bakes them.")},
        {QStringLiteral("transparency"),
         tr("Pick a type for the selection: a ramp of the colour it already has, or Bitmap "
            "for a mask whose light decides what shows. Start/End Level, Mid stops, Reverse "
            "and Spread are not in yet; each says why.")},
    };

    if (hints.contains(toolId)) {
        setHint(QStringLiteral("%1 — %2").arg(title, hints.value(toolId)));
    } else if (Shapes::exists(toolId) || toolId == QLatin1String("smart-shapes")) {
        setHint(QStringLiteral("%1 — %2").arg(
                title, tr("Drag on the page to draw. Shift keeps it square.")));
    } else if (spec) {
        setHint(QStringLiteral("%1 — %2 controls, UI-SPEC §%3. Specified; the tool itself is not "
                               "implemented yet.")
                        .arg(title)
                        .arg(rowControls(spec).size())
                        .arg(spec->section));
    } else {
        setHint(QStringLiteral("%1 — no context toolbar in the spec").arg(toolId));
    }
    return true;
}
