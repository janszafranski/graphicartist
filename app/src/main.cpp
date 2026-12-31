// just a... GRAPHICartist — native application entry point.
//
//   graphicartist                              open the window
//   graphicartist --version                    print the version, e.g. 2.611-01
//   graphicartist --theme dark                 dark theme; desktop (the
//                                              default) follows the desktop's
//                                              own colours, light is the baked
//                                              light set a screenshot wants
//   graphicartist --tool pencil                start with a tool selected
//   graphicartist --sample                     open with a drawing in it
//   graphicartist --mode stopframe             a document mode (§14); with
//                                              --sample, its animation sample
//   graphicartist --frame 3                    show frame 3 of an animation
//   graphicartist --panel Colour               raise a Studio panel
//   graphicartist --size 1440x900              window size
//   graphicartist --screenshot out.png         render the window, save, exit
//                                              (works headless under
//                                              QT_QPA_PLATFORM=offscreen)
//   graphicartist --export out.png file.jai    render the *document*: no window,
//                                              no chrome. --dpi, --page and
//                                              --transparent go with it, and the
//                                              output's suffix picks the format
//   graphicartist --measure                    print context-toolbar widths as JSON
//   graphicartist --report                     spec and icon coverage
//   graphicartist --paths                      where settings and recovery live
//
// --screenshot and --measure exist so the chrome can be checked in a build
// without a human looking at it. --export is for someone else: it is how an
// application that is not this one renders a `.jai` without carrying a second
// copy of this renderer (src/io/ExportCommand.h).

#include "Controls.h"
#include "HowTo.h"
#include "IconLoader.h"
#include "BottomDock.h"
#include "Glass.h"
#include "MainWindow.h"
#include "Migrate.h"
#include "ModernStyle.h"
#include "Fonts.h"
#include "Prefs.h"
#include "StudioDock.h"
#include "SuiteTheme.h"
#include "Tokens.h"
#include "UiSpec.h"
#include "Version.h"
#include "doc/Doc.h"
#include "render/Scene.h"
#include "doc/Editor.h"
#include "io/ExportCommand.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTextStream>
#include <QDir>
#include <QImage>
#include <QTimer>

namespace {

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

QSize parseSize(const QString &text, QSize fallback)
{
    const QStringList parts = text.split(QLatin1Char('x'), Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return fallback;
    const QSize size(parts.at(0).toInt(), parts.at(1).toInt());
    return size.isValid() ? size : fallback;
}

void printMeasurements(MainWindow &w)
{
    // §6.2's A+B rule: the non-collapsing zones must fit the canvas width that
    // the minimum 1024px window leaves for the row.
    constexpr int kAvailableAt1024 = 974;
    QJsonObject rows;
    int worst = 0;
    QString worstTool;

    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        const QMap<QString, int> zones = w.contextZoneWidths(t.id);
        QJsonObject row;
        int total = 0;
        for (auto it = zones.cbegin(); it != zones.cend(); ++it) {
            row.insert(it.key(), it.value());
            total += it.value();
        }
        const int ab = zones.value(QStringLiteral("A")) + zones.value(QStringLiteral("B"))
                       + zones.value(QStringLiteral("sep"));
        row.insert(QStringLiteral("total"), total);
        row.insert(QStringLiteral("A+B"), ab);
        row.insert(QStringLiteral("fitsAt1024"), ab <= kAvailableAt1024);
        rows.insert(t.id, row);
        if (ab > worst) {
            worst = ab;
            worstTool = t.id;
        }
    }

    QJsonObject root;
    root.insert(QStringLiteral("$note"),
                QStringLiteral("Laid out by Qt with real font metrics; widths are "
                               "device-independent pixels at 100%."));
    root.insert(QStringLiteral("availableAt1024"), kAvailableAt1024);
    root.insert(QStringLiteral("worstTool"), worstTool);
    root.insert(QStringLiteral("worstAB"), worst);
    root.insert(QStringLiteral("rows"), rows);
    out() << QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented)) << Qt::flush;
}

void printReport()
{
    int tools = 0;
    int controls = 0;
    for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars()) {
        ++tools;
        for (const UiSpec::Control &c : t.controls)
            if (!c.isSeparator)
                ++controls;
    }
    out() << QStringLiteral("version          %1\n").arg(QString::fromLatin1(App::kVersion));
    out() << QStringLiteral("menus            %1\n").arg(UiSpec::menus().size());
    out() << QStringLiteral("standard toolbar %1 entries\n").arg(UiSpec::standardToolbar().size());
    out() << QStringLiteral("drawing toolbar  %1 slots\n").arg(UiSpec::drawingToolbar().size());
    out() << QStringLiteral("context toolbars %1 tools, %2 controls\n").arg(tools).arg(controls);
    out() << QStringLiteral("studio panels    %1\n").arg(UiSpec::panels().size());

    const QStringList unmapped = Controls::unmappedLabels();
    out() << QStringLiteral("\ncontrols with no icon: %1\n").arg(unmapped.size());
    for (const QString &label : unmapped)
        out() << QStringLiteral("  %1\n").arg(label);

    const QStringList missing = Icons::missing();
    if (!missing.isEmpty()) {
        out() << QStringLiteral("\nicons named but absent: %1\n").arg(missing.size());
        for (const QString &id : missing)
            out() << QStringLiteral("  %1\n").arg(id);
    }
    const QStringList badTokens = Tokens::unknownTokens();
    if (!badTokens.isEmpty())
        out() << QStringLiteral("\nunknown tokens: %1\n").arg(badTokens.join(QStringLiteral(", ")));
    out() << Qt::flush;
}

} // namespace

int main(int argc, char **argv)
{
    // --version is answered before QApplication exists, because QApplication
    // aborts outright when there is no platform plugin. Asking a headless
    // machine what version the binary is — a packaging script, a CI job, the
    // thing the version is *for* — got an abort and an empty line instead of
    // an answer. Same text QCommandLineParser's version option would print.
    for (int i = 1; i < argc; ++i) {
        const QByteArray arg(argv[i]);
        if (arg == "--version" || arg == "-v") {
            out() << QString::fromUtf8(App::kNameAscii) << QLatin1Char(' ')
                  << QString::fromLatin1(App::kVersion) << Qt::endl;
            return 0;
        }
    }

    QApplication app(argc, argv);
    // ASCII, not kName: QStandardPaths builds the config and recovery
    // directories out of these two, and an ellipsis in a path is a trap.
    QApplication::setApplicationName(QString::fromUtf8(App::kNameAscii));
    QApplication::setApplicationVersion(QString::fromLatin1(App::kVersion));
    QApplication::setOrganizationName(QString::fromUtf8(App::kNameAscii));
    QApplication::setDesktopFileName(QStringLiteral("graphicartist"));
    // The name of the entry install.sh writes, and of the icon it puts in
    // hicolor — that is the pairing a compositor uses to put artwork on a
    // window. The compiled-in copy is the fallback for the two cases where
    // that lookup has nothing to find: a build run straight out of app/build/,
    // and a session whose icon theme does not include hicolor.
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/assets/brand/icon.svg")));
    // The application and organisation names are what QStandardPaths builds
    // the config and data directories out of, so this has to come after them
    // and before anything reads a preference: it carries those directories
    // across from the superseded spelling of the name, once (src/Migrate.h).
    Migrate::legacyDirectories();

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QString::fromUtf8(App::kNameAscii)
        + QStringLiteral(" — a native vector drawing application.\n"
                         "Shapes, curves, nodes, booleans, gradients, line styles, save and "
                         "export all work; the chrome is driven by spec/ui-spec.json."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption themeOpt(
            {QStringLiteral("theme")},
            QStringLiteral("desktop, light or dark. desktop takes the chrome colours from "
                           "the desktop's own scheme and follows it when it changes."),
            QStringLiteral("name"), QStringLiteral("desktop"));
    const QCommandLineOption toolOpt({QStringLiteral("tool")},
                                     QStringLiteral("Tool to start with, e.g. pencil."),
                                     QStringLiteral("id"));
    const QCommandLineOption sizeOpt({QStringLiteral("size")},
                                     QStringLiteral("Window size, e.g. 1440x900."),
                                     QStringLiteral("WxH"), QStringLiteral("1440x900"));
    const QCommandLineOption shotOpt({QStringLiteral("screenshot")},
                                     QStringLiteral("Render the window to a PNG and exit."),
                                     QStringLiteral("path"));
    const QCommandLineOption exportOpt({QStringLiteral("export")},
                                       QStringLiteral("Render a document to this file and exit; "
                                                      "the suffix picks the format (png, jpg, "
                                                      "tif, gif, bmp, svg, eps, pdf). No window "
                                                      "is opened."),
                                       QStringLiteral("path"));
    const QCommandLineOption dpiOpt({QStringLiteral("dpi")},
                                    QStringLiteral("Resolution for --export to a pixel format. "
                                                   "96 is 1:1 with document pixels."),
                                    QStringLiteral("n"));
    const QCommandLineOption pageOpt({QStringLiteral("page")},
                                     QStringLiteral("Which page --export writes (1-based). The "
                                                    "default is the page the document was saved "
                                                    "on."),
                                     QStringLiteral("n"));
    const QCommandLineOption transparentOpt(
            {QStringLiteral("transparent")},
            QStringLiteral("Leave the page colour out of an --export, where the format has an "
                           "alpha channel."));
    const QCommandLineOption measureOpt({QStringLiteral("measure")},
                                        QStringLiteral("Print context-toolbar widths as JSON."));
    const QCommandLineOption reportOpt({QStringLiteral("report")},
                                       QStringLiteral("Print spec and icon coverage."));
    const QCommandLineOption listOpt({QStringLiteral("list-tools")},
                                     QStringLiteral("Print every selectable tool id."));
    const QCommandLineOption sampleOpt({QStringLiteral("sample")},
                                       QStringLiteral("Open with a sample drawing."));
    const QCommandLineOption modeOpt({QStringLiteral("mode")},
                                     QStringLiteral("Document mode: drawing, stopframe, "
                                                    "keyframe or presentation."),
                                     QStringLiteral("name"));
    const QCommandLineOption frameOpt({QStringLiteral("frame")},
                                      QStringLiteral("Show frame N of an animation (1-based)."),
                                      QStringLiteral("n"));
    const QCommandLineOption panelOpt({QStringLiteral("panel")},
                                      QStringLiteral("Raise a Studio panel, e.g. Colour."),
                                      QStringLiteral("name"));
    const QCommandLineOption howToShotsOpt(
            {QStringLiteral("howto-shots")},
            QStringLiteral("Take every How-To picture in the current theme into this directory "
                           "and exit (tools/howto-shots.sh runs it once per theme)."),
            QStringLiteral("dir"));
    const QCommandLineOption pathsOpt({QStringLiteral("paths")},
                                      QStringLiteral("Print the directories this build reads "
                                                     "and writes, and exit."));
    parser.addOption(themeOpt);
    parser.addOption(toolOpt);
    parser.addOption(sizeOpt);
    parser.addOption(shotOpt);
    parser.addOption(howToShotsOpt);
    parser.addOption(exportOpt);
    parser.addOption(dpiOpt);
    parser.addOption(pageOpt);
    parser.addOption(transparentOpt);
    parser.addOption(measureOpt);
    parser.addOption(reportOpt);
    parser.addOption(listOpt);
    parser.addOption(sampleOpt);
    parser.addOption(modeOpt);
    parser.addOption(frameOpt);
    parser.addOption(panelOpt);
    parser.addOption(pathsOpt);
    // Glass (JAN-1137) is off in the code, and is switched on for one computer
    // by whoever installs it there, on purpose and once — not by install.sh,
    // which writes no settings for anybody. This stores the same setting as
    // the Glass switch in Tools ▸ Options ▸ Appearance, and opens no window.
    const QCommandLineOption glassOpt(
            {QStringLiteral("glass")},
            QStringLiteral("Store the Glass setting, on or off, in this account's preferences and "
                           "exit without opening a window. The same switch as Tools > Options > "
                           "Appearance > Glass; for switching glass on once at installation."),
            QStringLiteral("on|off"));
    parser.addOption(glassOpt);
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QStringLiteral("A document to open, or the one --export reads: "
                                                "a .jai, an SVG, or a Serif DrawPlus drawing "
                                                "(.dpp, converted with drawcreator)."),
                                 QStringLiteral("[file]"));
    parser.process(app);

    // Before the spec loads, because this has to answer on a build that is
    // broken in every other way — "where would you keep my settings" is the
    // question you ask when the settings are not where you expected.
    //
    // It exists because of JAN-78: Jan's session sets XDG_CONFIG_HOME to
    // ~/.config-ii, and the standing failure there is an installer that
    // resolves one config root while the application it installed resolves
    // another, with nothing printing either. install.sh --check runs this and
    // compares the answer with the root it resolved from the session, so the
    // two agreeing is measured rather than assumed. Tab-separated, one
    // key per line, so the shell can cut it.
    if (parser.isSet(pathsOpt)) {
        out() << QStringLiteral("config\t%1\n").arg(QFileInfo(Prefs::path()).absolutePath())
              << QStringLiteral("data\t%1\n")
                         .arg(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
              // The one setting that is not in either of those, because it is
              // not ours alone: the suite's colour-scheme mode (JAN-256).
              // "Which file is my theme actually in" is exactly the question
              // this switch exists to answer.
              << QStringLiteral("suite-theme\t%1\n").arg(SuiteTheme::path())
              // And where "Follow desktop" reads the desktop *from* (JAN-311),
              // which is the other file in that answer and the one that is not
              // ours to write.
              << QStringLiteral("desktop-scheme\t%1\n").arg(SuiteTheme::schemePath())
              << Qt::flush;
        return 0;
    }

    QString error;
    if (!Tokens::load(&error) || !UiSpec::load(&error) || !Controls::loadIconMap(&error)
        || !Controls::loadHintMap(&error)) {
        err() << QStringLiteral("fatal: %1\n").arg(error) << Qt::flush;
        return 2;
    }

    // §K: preferences before the window, because the UI scale and the theme
    // are read while the widgets are being sized and there is no second
    // chance at that. --theme on the command line still wins over the
    // preference: it is what the screenshot runs use.
    QStringList fixed;
    Prefs::setCurrent(Prefs::load(Prefs::path(), &fixed));
    for (const QString &problem : fixed)
        err() << QStringLiteral("preferences: %1\n").arg(problem);
    // After the preferences are read, so the setting is written into the file
    // as it is, with nothing else in it changed by hand.
    if (parser.isSet(glassOpt)) {
        const QString value = parser.value(glassOpt).trimmed().toLower();
        if (value != QLatin1String("on") && value != QLatin1String("off")) {
            err() << QStringLiteral("--glass takes on or off\n") << Qt::flush;
            return 2;
        }
        Prefs::Settings s = Prefs::current();
        s.glass = value == QLatin1String("on");
        if (!Prefs::save(s, Prefs::path())) {
            err() << QStringLiteral("could not write %1\n").arg(Prefs::path()) << Qt::flush;
            return 1;
        }
        out() << QStringLiteral("glass\t%1\t%2\n").arg(value, Prefs::path()) << Qt::flush;
        return 0;
    }
    Tokens::setScale(Prefs::current().uiScale);
    Icons::setHighContrast(Prefs::current().highContrast);
    Scene::setCulling(Prefs::current().cullOffscreen);

    // The preference's default is the empty string — View ▸ Appearance ▸
    // "Follow desktop" — and that is now what it says: the chrome colours
    // come from the desktop's palette (Tokens §3.9). "light" and "dark" are
    // the two baked sets, and someone who has picked one has asked for a fixed
    // theme and gets it whatever the desktop does.
    //
    // Where the *mode* is kept is the suite's business and not ours: one file
    // for all eight applications (JAN-256, SuiteTheme.h). Our own `theme`
    // preference is the fallback for a machine with no suite installed, so the
    // shared file wins where there is one — and the preference is put in step
    // with it in memory, because the Options dialog's Appearance page reads
    // the preference and would otherwise show a scheme the window is not in.
    // Not written back here: a window opening is not someone changing a
    // setting, and the file is read again on the next start anyway.
    if (const QString shared = SuiteTheme::read(); !shared.isNull()) {
        Prefs::Settings s = Prefs::current();
        s.theme = shared;
        Prefs::setCurrent(s);
    }

    // Two per-launch overrides, and either of them pins the mode for the run:
    // an override that the next write from another application could overturn
    // is not an override. JUSTA_THEME is the collection's own — honoured here
    // so that a launcher setting it gets eight windows in one scheme rather
    // than seven and this one. `--theme` is ours and wins over it, because it
    // is what the screenshot runs use.
    QString theme = Prefs::current().theme;
    if (const QString env = SuiteTheme::envOverride(); !env.isNull()) {
        theme = env;
        SuiteTheme::pinForThisRun();
    }
    if (parser.isSet(themeOpt)) {
        theme = parser.value(themeOpt);
        SuiteTheme::pinForThisRun();
    }
    bool unknownTheme = false;
    Tokens::setTheme(Tokens::themeFromName(theme, &unknownTheme));
    if (unknownTheme)
        err() << QStringLiteral("theme \"%1\" is not light, dark or desktop — following the "
                                "desktop\n")
                         .arg(theme);

    // And *which* desktop "Follow desktop" follows: the scheme file the other
    // seven applications read, rather than whatever filled Qt's palette on
    // this session (JAN-311, SuiteTheme.h). Here, because every token lookup
    // below resolves through the application palette and the window is sized
    // and painted from them — a palette set after the first frame is a window
    // that starts in one scheme and changes its mind. A no-op on a machine
    // with no such file, which is every machine that is not Jan's.
    SuiteTheme::applyScheme();
    Icons::themeChanged();

    // The bundled typefaces, before anything is built: the context toolbar's
    // family drop-down and the Text panel's are filled from
    // QFontDatabase::families() while they are being constructed, so a face
    // registered after the window exists is simply not in the list.
    Fonts::loadBundled();

    // --export, here: after the typefaces, because a text object's outline is
    // laid out with the real font metrics and a face that is not registered yet
    // is a face the export substitutes; and before the style and the window,
    // because it needs neither. It renders the *document* and returns —
    // nothing below this line runs.
    if (parser.isSet(exportOpt)) {
        ExportCommand::Request req;
        req.output = parser.value(exportOpt);
        req.transparent = parser.isSet(transparentOpt);

        const QStringList files = parser.positionalArguments();
        if (files.size() > 1) {
            err() << QStringLiteral("--export writes one document; %1 were named\n")
                             .arg(files.size())
                  << Qt::flush;
            return 2;
        }
        req.input = files.value(0);

        bool numeric = true;
        if (parser.isSet(dpiOpt))
            req.dpi = parser.value(dpiOpt).toDouble(&numeric);
        if (!numeric) {
            err() << QStringLiteral("--dpi \"%1\" is not a number\n").arg(parser.value(dpiOpt))
                  << Qt::flush;
            return 2;
        }
        if (parser.isSet(pageOpt))
            req.page = parser.value(pageOpt).toInt(&numeric);
        if (!numeric) {
            err() << QStringLiteral("--page \"%1\" is not a number\n").arg(parser.value(pageOpt))
                  << Qt::flush;
            return 2;
        }

        const ExportCommand::Outcome done = ExportCommand::run(req);
        // Warnings first and always: a format that could not carry an effect
        // still wrote a file, and the caller wants both facts.
        for (const QString &warning : done.warnings)
            err() << QStringLiteral("%1\n").arg(warning);
        if (!done.ok()) {
            err() << QStringLiteral("%1\n").arg(done.error) << Qt::flush;
            return done.exitCode;
        }
        err() << Qt::flush;
        out() << QStringLiteral("wrote %1 (%2x%3%4)\n")
                         .arg(QFileInfo(req.output).fileName())
                         .arg(done.pixelSize.width())
                         .arg(done.pixelSize.height())
                         .arg(done.vector ? QStringLiteral(" document pixels") : QString())
              << Qt::flush;
        return 0;
    }

    // Style, font and stylesheet in one call, so the application and the GUI
    // suite cannot end up looking at two differently-painted windows.
    ModernStyle::install();

    if (parser.isSet(listOpt)) {
        for (const UiSpec::ToolSlot &s : UiSpec::drawingToolbar()) {
            if (s.isSeparator)
                continue;
            out() << QStringLiteral("%1\t%2\n").arg(s.id, s.key);
            for (const UiSpec::ToolMember &m : s.members)
                out() << QStringLiteral("  %1\n").arg(m.id);
        }
        out() << Qt::flush;
        return 0;
    }

    // Before the window, which decides once whether it may be see-through:
    // these runs photograph or measure it, and a photograph has no desktop
    // behind it to frost (JAN-1137). They are offscreen already when the tools
    // run them; this makes them solid on a real desktop too.
    Glass::setPhotographing(parser.isSet(shotOpt) || parser.isSet(howToShotsOpt)
                            || parser.isSet(measureOpt));
    MainWindow window;
    window.resize(parseSize(parser.value(sizeOpt), QSize(1440, 900)));
    // The size and place the last run was closed at (JAN-981), unless a size
    // was asked for, or the run is a screenshot or a measurement, whose output
    // must not depend on how this machine's window was last left.
    if (!parser.isSet(sizeOpt) && !parser.isSet(shotOpt) && !parser.isSet(measureOpt)
        && !parser.isSet(reportOpt))
        window.restoreWindowGeometry();

    if (parser.isSet(toolOpt) && !window.selectTool(parser.value(toolOpt))) {
        err() << QStringLiteral("unknown tool \"%1\"; try --list-tools\n")
                     .arg(parser.value(toolOpt))
              << Qt::flush;
        return 2;
    }

    if (parser.isSet(measureOpt)) {
        window.ensurePolished();
        printMeasurements(window);
        return 0;
    }

    window.show();
    // After show(): fitting the page to the canvas needs the canvas to have a
    // size, which it does not have until the window is laid out.
    Doc::Mode mode = Doc::Mode::Drawing;
    const bool haveMode = parser.isSet(modeOpt)
            && Doc::modeFromName(parser.value(modeOpt), &mode);
    if (parser.isSet(modeOpt) && !haveMode) {
        err() << QStringLiteral("unknown mode \"%1\"; try drawing, stopframe, keyframe or "
                                "presentation\n")
                         .arg(parser.value(modeOpt))
              << Qt::flush;
        return 2;
    }
    if (parser.isSet(sampleOpt)) {
        // --sample with a mode gets the animation sample for it: a stopframe
        // document full of pages is what a screenshot of the Frames panel
        // needs, and the drawing sample has one page.
        if (haveMode && mode != Doc::Mode::Drawing)
            window.loadAnimationSample(mode);
        else
            window.loadSample();
    } else if (haveMode) {
        window.setDocumentMode(mode);
    }
    if (haveMode && parser.isSet(sampleOpt) && mode != Doc::Mode::Drawing)
        window.bottomDock()->setCollapsed(false);
    if (parser.isSet(frameOpt))
        window.editor()->setActivePage(parser.value(frameOpt).toInt() - 1);

    // A document named on the command line — which is also what the desktop
    // entry's %f hands over, and the reason the entry may now carry one
    // (JAN-263). Until this existed the argument was registered and then only
    // read by --export, so a GUI launch parsed the path and dropped it: a
    // double-click opened an empty page, which is why install.sh wrote no %f
    // and no MimeType.
    //
    // Here, for the same reason --sample is here: openFile fits the page to
    // the canvas and the canvas has no size until the window is laid out.
    // Before recovery and the Startup Assistant, because both of those decide
    // what they do based on whether the window already has a document in it.
    const QStringList toOpen = parser.positionalArguments();
    if (toOpen.size() > 1) {
        err() << QStringLiteral("one document opens in one window; %1 were named\n")
                         .arg(toOpen.size())
              << Qt::flush;
        return 2;
    }
    // Not fatal when it fails: openFile has already said why in a dialog, and
    // an empty window someone can use beats an application that exits on a
    // double-click.
    const bool openedFile = !toOpen.isEmpty() && window.openFile(toOpen.first());

    // §K: work left behind by a session that stopped without closing. After
    // the window is up and before anything is drawn in it, and silent on an
    // ordinary start because there is nothing to offer. Not under
    // --screenshot or --measure: those are not someone sitting down to work,
    // and a modal over the shot is not a shot of the application. Not when a
    // document was just opened either: offering to replace the file someone
    // double-clicked with an autosave of something else is the same harm the
    // Startup Assistant is kept back for, and the snapshot is left alone, so
    // the next plain launch still offers it.
    const bool unattended = parser.isSet(shotOpt) || parser.isSet(measureOpt)
                            || parser.isSet(reportOpt) || parser.isSet(howToShotsOpt);
    const int recovered = (unattended || openedFile) ? 0 : window.offerRecovery();

    // §3's Startup Assistant, last of the three things that can be in front of
    // a new window. Not under the unattended switches, for the reason above;
    // not when --sample put a drawing in the window, since there is nothing
    // left to start; and **not when something was just recovered**, because
    // offering to start a new drawing over work the application has only this
    // second handed back is the one place a launcher could do real harm. Not
    // over an opened document, for that same reason.
    if (!unattended && recovered == 0 && !openedFile && !parser.isSet(sampleOpt))
        window.offerStartScreen();

    if (parser.isSet(panelOpt) && !window.studio()->showPanel(parser.value(panelOpt))) {
        err() << QStringLiteral("unknown panel \"%1\"\n").arg(parser.value(panelOpt))
              << Qt::flush;
        return 2;
    }

    if (parser.isSet(reportOpt)) {
        // Build every context toolbar once so the icon coverage is complete.
        for (const UiSpec::ContextToolbar &t : UiSpec::contextToolbars())
            window.selectTool(t.tool);
        window.selectTool(QStringLiteral("pointer"));
        // And every panel, both docks: a control with no icon in a panel
        // nobody opened is still a gap in the icon set.
        for (const QString &name : window.studio()->panelNames())
            window.studio()->panelWidget(name);
        for (const UiSpec::DockBottom &b : UiSpec::dockBottom()) {
            for (const QString &name : b.tabs)
                window.bottomDock()->panelWidget(name);
        }
        printReport();
        return 0;
    }

    if (parser.isSet(howToShotsOpt)) {
        const QString dir = parser.value(howToShotsOpt);
        QTimer::singleShot(200, &app, [&app, &window, dir] {
            const bool dark = Tokens::theme() == Tokens::Theme::Dark
                              || (Tokens::theme() == Tokens::Theme::Desktop
                                  && Tokens::desktopIsDark());
            const QString theme = dark ? QStringLiteral("dark") : QStringLiteral("light");
            QDir().mkpath(dir);
            int written = 0;
            for (const HowTo::Topic &topic : HowTo::topics()) {
                for (const HowTo::Shot &shot : topic.shots) {
                    QString why;
                    const QImage img = window.howToShot(shot.target, &why);
                    const QString path =
                            QDir(dir).filePath(QStringLiteral("%1-%2.png").arg(shot.key, theme));
                    if (img.isNull() || !img.save(path)) {
                        err() << QStringLiteral("%1 (%2): %3\n")
                                         .arg(shot.key, shot.target,
                                              img.isNull() ? why : QStringLiteral("could not write"))
                              << Qt::flush;
                        app.exit(3);
                        return;
                    }
                    ++written;
                }
            }
            out() << QStringLiteral("wrote %1 %2 pictures\n").arg(written).arg(theme) << Qt::flush;
            app.quit();
        });
    }

    if (parser.isSet(shotOpt)) {
        const QString path = parser.value(shotOpt);
        // One turn of the event loop so layouts settle and the first paint runs.
        QTimer::singleShot(200, &app, [&app, &window, path] {
            const QPixmap shot = window.grab();
            if (!shot.save(path)) {
                err() << QStringLiteral("could not write %1\n").arg(path) << Qt::flush;
                app.exit(3);
                return;
            }
            out() << QStringLiteral("wrote %1 (%2x%3)\n")
                         .arg(QFileInfo(path).fileName())
                         .arg(shot.width())
                         .arg(shot.height())
                  << Qt::flush;
            app.quit();
        });
    }

    return app.exec();
}
