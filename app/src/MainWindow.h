#pragma once

#include "Glass.h"
#include "HowTo.h"

#include <QImage>

#include "Prefs.h"
#include "Shortcuts.h"
#include "SuiteTheme.h"
#include "Templates.h"
#include "Tokens.h"
#include "Workspace.h"
#include "doc/Doc.h"
#include "io/Picture.h"
#include "io/Print.h"
#include "io/Recovery.h"

#include <QHash>
#include <QDialog>
#include <QJsonObject>
#include <QMainWindow>
#include <QMap>
#include <QString>

#include <functional>
#include <memory>

class BottomDock;
class CanvasView;
class ContextBar;
class Editor;
class FloatingPanel;
class Panels;
class Ruler;
class RulerCorner;
class StudioDock;
class QAction;
class QComboBox;
class QMenu;
class QLabel;
class QHBoxLayout;
class QLineEdit;
class QShortcut;
class QSlider;
class QSplitter;
class QTimer;
class QToolButton;

// The application window: §2 of the UI spec, assembled from spec/ui-spec.json.
//
// Region order, every metric, the menu trees, the Drawing toolbar's slots and
// flyouts, all 32 context toolbars and the Studio dock's panels come from the
// spec. Changing docs/UI-SPEC.md and re-running the spec build changes this
// window without touching C++.
//
// The window owns the Editor — one document, one selection, one undo stack —
// and the canvas draws it. Menu items that have behaviour are wired by their
// spec path ("File ▸ Save"), so an item cannot be connected to the wrong thing
// by sitting at the wrong index.
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    /** Select a tool by id (its own, or a flyout member's). */
    bool selectTool(const QString &toolId);

    /** Laid-out width of one context-toolbar row, per zone, for --measure.
     *  Takes the row's own spec id, since a tool can have more than one. */
    QMap<QString, int> contextZoneWidths(const QString &rowId);

    Editor *editor() const { return m_editor; }

    void newDocument();
    /** File ▸ New ▸ Drawing at a page size other than the default — what the
     *  Startup Assistant's presets open. @a page is in document pixels. */
    void newDocument(const QSizeF &page);
    bool openFile(const QString &path);
    bool saveTo(const QString &path);
    bool exportPng(const QString &path, qreal dpi);
    bool exportSvg(const QString &path);
    bool importSvg(const QString &path);
    /** A PDF — docs/FORMATS.md §39. One document page per PDF page; a page
     *  whose marks are all paths comes in as nodes and a page with text, an
     *  image or a shading on it is **placed** as a picture instead. The hint
     *  bar says which each page took, per page, because the two are different
     *  documents and nothing else on screen distinguishes them. */
    bool importPdf(const QString &path);
    /** An EPS — docs/FORMATS.md §39. The declarative subset comes in as
     *  nodes; everything else is named and comes in as nothing. */
    bool importEps(const QString &path);
    /** A Serif DrawPlus drawing, converted and imported — docs/FORMATS.md §32.
     *  openFile() routes a `.dpp` here; the file itself is never written to. */
    bool importDrawPlus(const QString &path);

    // ------------------------------------------- print, publish (§J, §22) ---

    /** File ▸ Print/PDF Preview… (g. 156): UI-SPEC §13's fourth studio. What
     *  the preview was set to is kept, and its Print and Publish PDF buttons
     *  open the matching dialog with those settings already in it (g. 157). */
    bool openPrintPreview();

    /** File ▸ Print… (g. 159) and the standard toolbar's Print. Opens the
     *  dialog; printing to "Print to File (PDF)" asks for a path instead of a
     *  printer, which is how a machine with no printer still gets the job. */
    bool printDocument();

    /** File ▸ Publish PDF… (g. 161). */
    bool publishPdf();

    /** File ▸ Export ▸ Picture… (g. 163): the Export as Picture dialog, which
     *  owns the area, the resolution, the format and its options. The settings
     *  are remembered whether it was exported or closed, which is what g. 165
     *  step 6 promises. */
    bool exportPicture();
    bool exportPictureTo(const QString &path, const PictureExport::Options &o);
    const PictureExport::Options &exportOptions() const { return m_exportOptions; }
    void setExportOptions(const PictureExport::Options &o) { m_exportOptions = o; }

    /** The publish itself, without the dialog — for the test, and for the
     *  dialog once it has been accepted. */
    bool publishPdfTo(const QString &path, const Print::Options &o, const Print::Profile &p);

    /** The print and publish settings the window is carrying. They survive the
     *  preview, both dialogs and the document, because g. 157's "settings are
     *  carried over from Preview mode" is only true if something holds them. */
    const Print::Options &printOptions() const { return m_printOptions; }
    void setPrintOptions(const Print::Options &o) { m_printOptions = o; }

    // -------------------------------------------------------- styles (§H) ---

    /** §10.3's Style Manager…, from the Styles panel's own menu: the
     *  document's My Styles, with the name and subcategory editable in place,
     *  Duplicate, Delete, Move Up/Down, Import…, Export… and a Re-apply tick
     *  per row.
     *
     *  Re-apply is here rather than "update live" because a style is a recipe,
     *  not a link (FORMATS §20) — so writing an edited recipe back over the
     *  objects wearing its name is an explicit command, and an undoable one.
     *
     *  Applies the whole list through Editor::applyStyleLibrary on OK, so a
     *  dialog's worth of edits is one undo entry and Cancel leaves nothing
     *  behind. Runs through studioRunner like every other modal. */
    bool openStyleManager();

    // ------------------------------------------------- palettes (§10.3) ---

    /** §10.3's Palette Manager…, from the Swatch panel's Palette menu: the
     *  document's My Palettes in a table with the name and category edited in
     *  place, Duplicate, Delete, Move Up/Down and Import…/Export….
     *
     *  Here for the reason Style Manager… is here — a panel does not open a
     *  window of its own — and applied in one go through
     *  `Editor::applyPaletteLibrary` on OK, so a dialogful of edits is one undo
     *  entry and Cancel leaves nothing behind. Runs through studioRunner. */
    bool openPaletteManager();

    /** Palette menu ▸ Import…: the palettes out of another drawing, added to
     *  this one's. Asks for the path through `openChooser`.
     *
     *  A drawing that carries no palettes of its own is not a failure — its
     *  *colours* are a palette, which is exactly what the Document Palette
     *  means, so they come in under the file's name. That is the one case where
     *  this differs from Import Styles, and it differs because a palette can be
     *  computed from a drawing and a style cannot (FORMATS §40.5).
     *
     *  @returns false when it was cancelled or the file could not be read. */
    bool importPalettes();

    /** Palette menu ▸ Export…: @a palette as a drawing that carries only it.
     *  Asks for the path through `saveChooser`. The palette arrives already
     *  resolved to its paints, so exporting a built-in or the Document Palette
     *  writes the swatches it was showing. */
    bool exportPalette(const Doc::Palette &palette);

    // ----------------------------------------------------- animation (§I) ---
    // UI-SPEC §14's modes, §10.3's five bottom-dock panels and File ▸ Export ▸.

    /** File ▸ Mode ▸ — and what File ▸ New ▸ Stopframe Animation opens into.
     *  Switches the bottom dock to the panels §10.1 gives the mode and leaves
     *  every object where it was. */
    void setDocumentMode(Doc::Mode mode);
    Doc::Mode documentMode() const;

    /** The preview window (g. 146): the animation played at its own durations.
     *  Returns false when the document has no frames to play. */
    bool openPreview();

    /** The Frames panel's Properties… (g. 144) and the Slides panel's Edit
     *  Slide… (g. 172). Both run through studioRunner, so a test can drive
     *  them. */
    bool openFrameProperties();
    bool openSlideProperties();

    /** The Pages panel's `Page Manager…`: the bulk insert/delete dialog
     *  (FORMATS §14.8). Runs through studioRunner like every other modal, so a
     *  test can drive it. False when it was cancelled or had nothing to do. */
    bool openPageManager();

    /** §10.3's brush editor (FORMATS §30.12): the Brushes gallery's
     *  double-click, and its right-click ▸ Add Stroke Brush… / Add Spray….
     *  @a start with an empty name makes a brush; anything else edits that one,
     *  and @a spray picks which face a *new* one starts in.
     *
     *  Runs through studioRunner like every other modal, and hands the dialog
     *  `pictureChooser` for its Browse… — the two seams
     *  `tools/check-dialog-seams.mjs` exists to keep every modal behind. False
     *  when it was cancelled or the name was empty. */
    bool openBrushEditor(const Doc::BrushDef &start, bool spray);

    /** File ▸ Export ▸ Animated GIF… / Image Sequence… / Sprite Sheet…. Each
     *  takes the path and renders the document's own frames; @a scale is 1 for
     *  the page at 96dpi. */
    bool exportGif(const QString &path, qreal scale = 1.0);
    bool exportSequence(const QString &path, qreal scale = 1.0);
    bool exportSpriteSheet(const QString &path, qreal scale = 1.0, int columns = 0);

    /** File ▸ Export ▸ Video… (g. 151). @a preset is one of
     *  `AnimExport::videoPresets()`; empty is the first. Needs an encoder, and
     *  says so when there is none rather than writing a file that is not a
     *  video (FORMATS §21.12). */
    bool exportVideo(const QString &path, const QString &preset = QString(), qreal scale = 1.0,
                     int fps = 25);

    /** The Video… dialog — preset, scale and frame rate — then the export.
     *  Runs through studioRunner, so a test can drive it. */
    bool openVideoExport();

    // ------------------------------------------------------------ pictures ---
    // UI-SPEC §7.30, §8's Picture overlay and §13's three raster studios.

    /** Import @a path and place it with the Insert Picture tool's current
     *  settings, or at its natural size when no frame is being dragged.
     *  Returns the new node's id, or 0. */
    int importPicture(const QString &path, bool linked = false);

    /** §8's studio buttons. Each returns false when nothing is selected that
     *  they can work on, or when the studio was cancelled. */
    bool openCutout();
    bool openPhotoFilters();
    bool openAutoTrace(const QString &profile);

    /** §7.31's Filter Effects dialog (g. 129) — Format ▸ Filter Effects…, the
     *  row's Edit… button, or the tool. Not a §13 studio: it edits one
     *  object's effect stack, not its pixels. Returns false when nothing is
     *  selected or the dialog was cancelled. */
    bool openFilterEffects();

    /** Tools ▸ Create Contour… (g. 78), and the §8 curve/shape overlay's
     *  button. Returns false when nothing is selected or it was cancelled. */
    bool openCreateContour();

    /** Tools ▸ Roughen… — one of the three commands the Python DRAWmaster had
     *  and this application did not (JAN-160), so it carries no guide
     *  reference. Returns false when nothing is selected, the dialog was
     *  cancelled, or the selection had no outline to perturb. */
    bool openRoughen();

    /** `File ▸ Edit in PAINTcanvas…`, and the same action on `Tools ▸` —
     *  another of JAN-160's deferrals, lifted on JAN-712, so it carries no
     *  guide reference either.
     *
     *  Rasterises the drawing into `PaintCanvas::picturesDir()` at 96 dpi and
     *  starts PAINTcanvas on the PNG, detached. **One-way**: nothing watches
     *  the file, nothing writes back, and there is no undo entry, because
     *  nothing re-enters the document (UI-SPEC §3).
     *
     *  Returns false, with the reason in the hint bar, when PAINTcanvas is not
     *  installed — said before anything is written — when the export failed,
     *  or when the launch did not take. */
    bool editInPaintCanvas();

    /** Tools ▸ Drawing Scale… (g. 20), and the Drawing Scale button on §7.1's
     *  Pointer row, which is the way in the guide describes. Returns false
     *  when the dialog was cancelled or left the scale as it was. Needs no
     *  selection: the scale belongs to the document, not to an object. */
    bool openDrawingScale();

    /** How the window asks for picture files, and how it runs a modal dialog.
     *  Both are replaceable so the GUI test can drive Insert ▸ Picture… and
     *  every modal the window owns without one blocking the run — a dialog
     *  that can only be driven by a human hand is a dialog with no test.
     *
     *  Every `QDialog` this window opens goes through studioRunner. Nothing
     *  calls `exec()` directly, because offscreen there is nobody to close it:
     *  one unrouted modal hangs the whole suite until ctest's timeout instead
     *  of failing one case. */
    std::function<QStringList()> pictureChooser;
    std::function<bool(QDialog *)> studioRunner;

    /** How the window asks for a path to write to, and for one to read from.
     *  Replaceable for the same reason studioRunner is: a `QFileDialog` static
     *  is a modal with nobody to close it offscreen, so an action that asks
     *  for a path could not be driven end to end by a test at all.
     *
     *  Every one of them goes through here —  File ▸ Save, Save As, Open,
     *  Import, all three animation exports and the three §J writers — which
     *  `tools/check-dialog-seams.mjs` holds to by failing the build on a
     *  `QFileDialog::get*` outside the two lambdas that define these. §J
     *  converted three call sites and left five, and the five would each have
     *  wedged the suite for twenty-five minutes rather than failing. */
    std::function<QString(const QString &title, const QString &suggested,
                          const QString &filter)> saveChooser;
    std::function<QString(const QString &title, const QString &filter)> openChooser;

    /** How the window asks for a single line of text — the name for View ▸
     *  Workspace ▸ Save Current…. `QInputDialog::getText` is a static with no
     *  seam of its own, so it lives in one lambda here for the same reason the
     *  file choosers do. */
    std::function<QString(const QString &title, const QString &label,
                          const QString &initial)> textChooser;

    /** How the window hands a URL to the desktop — Help ▸ Buy Me a Coffee ☕.
     *
     *  A seam for a different reason from the choosers above: nothing blocks
     *  here, but the real behaviour launches a web browser, and a test that
     *  drove the menu item would launch one on the build machine. */
    std::function<bool(const QString &url)> urlOpener;

    /** How the window starts another application on a file — `Edit in
     *  PAINTcanvas…`, the second of the two things in the chrome that leave
     *  this one. A seam for urlOpener's reason, not the choosers': nothing
     *  blocks, but a test that drove the item for real would start PAINTcanvas
     *  on the build machine. */
    std::function<bool(const QString &exe, const QStringList &args)> appLauncher;

    // -------------------------------------------- saved layouts (§11.5) ---

    /** Everything the chrome looks like right now, as a workspace. */
    QJsonObject currentLayout() const;
    /** Apply a layout, ignoring anything it does not mention. */
    void applyLayout(const QJsonObject &layout);
    /** Switch to a named workspace — one of the four built-ins or one of the
     *  user's own. False for a name that is neither. */
    bool applyWorkspace(const QString &name);
    QString workspaceName() const { return m_workspaceName; }
    /** Put the window back the size and place it was closed at (JAN-981).
     *  False, with the window untouched, when nothing is remembered or Qt
     *  cannot read what is; an unreadable one is dropped, and the next close
     *  writes a good one over it. */
    bool restoreWindowGeometry();
    /** Save the chrome as it is now. An empty @a name asks for one through
     *  textChooser; a built-in's name becomes a copy (§11.5). Returns the name
     *  it was saved under, empty if the request was cancelled. */
    QString saveWorkspace(const QString &name);
    /** View ▸ Workspace ▸ Manage… — rename, delete, apply. Through
     *  studioRunner like every other modal. */
    bool openManageWorkspaces();

    // ------------------------------------------ preferences, autosave (§K) ---

    /** Tools ▸ Options…, the standard toolbar's Options button and §8's
     *  overlay Options. Returns false when it was cancelled.
     *
     *  Accepting writes the preferences file and applies what can be applied
     *  to a window that is already up — the autosave interval, the undo
     *  limit, the focus rings. The UI scale cannot be, and the dialog says so
     *  rather than half-doing it. */
    bool openPreferences();

    /** Take @a s as the current preferences: store them, write the file, and
     *  put the window in step with them. */
    void applyPreferences(const Prefs::Settings &s);

    /** View ▸ Appearance ▸ — the colour scheme, by the name the `theme`
     *  preference uses: empty for "Follow desktop", `light` or `dark`
     *  (UI-SPEC §3, tokens §3.9).
     *
     *  Repaints the window it is called on rather than waiting for the next
     *  start, which is the whole difference between this and where the control
     *  used to live: a scheme you cannot see change is a scheme you cannot
     *  tell you have changed.
     *
     *  Remembers it in the two places it belongs: the suite's shared
     *  `theme.json`, which is the mode's home and reaches the other seven
     *  applications (JAN-256, SuiteTheme.h), and our own `theme` preference,
     *  which is the fallback a machine with no suite installed reads. */
    void setTheme(const QString &name);

    /** The shared file's follower, so a test can drive it without waiting out
     *  a QFileSystemWatcher. Never null. */
    SuiteTheme::Follower *suiteTheme() const { return m_suiteTheme; }

    /** The desktop scheme file's follower, for the same reason. Never null. */
    SuiteTheme::SchemeFollower *suiteScheme() const { return m_suiteScheme; }

    /** Write a recovery snapshot now, if the document has anything to
     *  recover. Called by the autosave timer; separate so a test does not
     *  have to wait a minute for one. @returns the snapshot's path, or empty
     *  when there was nothing to write. */
    QString autosaveNow();

    /** Work left behind by a session that is no longer running (FORMATS
     *  §25.6). Offers it in a dialog — through studioRunner, so the test can
     *  drive it — and opens the one the user picks. Recovering or discarding
     *  both clear the snapshot; closing the dialog leaves it for next time.
     *
     *  @returns how many snapshots were offered, which is 0 on the ordinary
     *  start where nothing crashed. */
    int offerRecovery();

    /** The session this window's autosaves belong to. */
    Recovery::Session *recoverySession() const { return m_recovery.get(); }

    // ---------------------------------------- the Startup Assistant (§3) ---

    /** File ▸ Start Screen… — show the Assistant now, whatever the preference
     *  says, because this one is somebody asking for it.
     *
     *  Runs through studioRunner like every other modal the window owns, and
     *  then does what was asked: a new document at the chosen page size, an
     *  open, or a guide. Dismissing it does nothing at all, which is the point
     *  — the window behind it is already a usable blank page.
     *
     *  Writes Prefs::showStartScreen from the dialog's checkbox on **both**
     *  outcomes, so ticking the box and then dismissing it sticks. Which is
     *  also how the preference gets turned back *on* from in here.
     *
     *  @returns false when it was dismissed without a choice. */
    bool showStartScreen();

    /** The startup path: the last session if Prefs::restoreLastSession is on
     *  and there is one, otherwise the Assistant if Prefs::showStartScreen is
     *  on, otherwise nothing at all. Named like offerRecovery() because it is
     *  the same kind of thing — something main() offers once, which usually
     *  declines to appear.
     *
     *  Restoring is tried **first and wins**, because g. 16's wording is
     *  "instead of launching the Startup Assistant". A session that turns out
     *  to be empty falls through to the Assistant rather than leaving a blank
     *  window: the preference is a preference about what to do when there is
     *  something to restore.
     *
     *  @returns what showStartScreen() returned, true when a document was
     *  restored, or false when neither applies, so main() can call it
     *  unconditionally. */
    bool offerStartScreen();

    /** File ▸ Restore Last Session (g. 16) — reopen the document recorded in
     *  `session.json`, whatever Prefs::restoreLastSession says, because this
     *  one is somebody asking for it.
     *
     *  @returns false when there is no session to restore, or the open
     *  failed. */
    bool restoreLastSession();

    // ------------------------------------------- overlays (§4 item 18) ---

    /** Which overlay is on, as §7.1 #8's drop names it: `None`,
     *  `Export Overlay` or `Print Overlay`. One state behind two controls —
     *  the standard toolbar's split and the Pointer row's drop — because two
     *  controls over one setting that each kept their own answer is two
     *  answers for somebody to find disagreeing. */
    QString overlayChoice() const;
    void setOverlayChoice(const QString &name);
    /** Put both faces of that one setting back in step with the document —
     *  after a toggle, and after anything that replaces the document. */
    void syncOverlayControls();

    /** The standard toolbar's arrow menu, built here rather than from the
     *  spec's `Values` cell: a standard-toolbar row has no such cell, so the
     *  two items live in the notes column as prose. Checkable, and in step
     *  with the document. */
    QMenu *overlaysMenu();

    // ----------------------------------------- rulers and guides (§12.1) ---

    /** §12.1's Guides Manager…, from either ruler's context menu: the page's
     *  guides in ruler units, with Add, the position editable in place and
     *  Delete. Applies the whole list through Editor::setGuides on OK, so a
     *  dialog's worth of edits is one undo entry and Cancel leaves nothing
     *  behind. Runs through studioRunner like every other modal. */
    bool openGuidesManager();

    /** §12.1's View ▸ Clear Guides — the page emptied of guides in one undo
     *  entry, where the Guides Manager deletes one row at a time. The *same*
     *  QAction appears on either ruler's context menu beside Guides Manager…,
     *  so the two cannot disagree about whether it is available. Returns false
     *  when there was no page, or no guide on it to clear. */
    bool clearGuides();

    /** §12.3's Grid Spacing…, from View ▸ and from either ruler's context menu,
     *  where it sits beside Guides Manager… because the two are the same kind
     *  of thing and a reader looking for one will look where the other is.
     *  Spacing and divisions in the document's own unit, applied through
     *  Editor::setGrid on OK as one undo entry. Returns false when the dialog
     *  was cancelled or left the grid as it was. */
    bool openGridSpacing();

    /** The ruler context menu, already built and populated. Not shown — the
     *  caller pops it up, and the test reads it. */
    QMenu *rulerMenu();

    /** §12.1's origin, in document pixels: where the rulers' zero sits. View
     *  state — see m_rulerOrigin for why it is neither undoable nor saved. */
    QPointF rulerOrigin() const { return m_rulerOrigin; }
    void setRulerOrigin(QPointF docPt);
    void resetRulerOrigin() { setRulerOrigin(QPointF()); }

    /** One step of §12.1's drag from a ruler, reported in global coordinates
     *  by the Ruler and mapped onto the canvas here. @a vertical is which
     *  ruler it came off — the left one makes a vertical guide.
     *
     *  Nothing reaches the document until @a finished, and then only if the
     *  pointer is over the canvas: a drag that goes back onto the ruler and is
     *  let go there leaves no guide and no undo entry, because it is somebody
     *  changing their mind rather than an edit. */
    void pullGuide(bool vertical, QPoint globalPos, Qt::KeyboardModifiers mods,
                   bool finished);

    // ------------------------------------------------- templates (§3, g. 12) ---

    /** The Assistant's middle column — the built-ins plus whatever is in
     *  Templates::directory(). */
    QVector<Templates::Entry> templates() const;

    /** Start a new drawing from @a e: what `Use Template` does.
     *
     *  The result is a **new, untitled** document — the template's path is
     *  never adopted, so the first Ctrl+S asks where to put the drawing rather
     *  than writing it over the template it came from. It is also not a recent
     *  document and not a session document: a template is not a drawing
     *  anybody opened.
     *
     *  @returns false when the request was refused (unsaved changes) or the
     *  template could not be read. */
    bool newFromTemplate(const Templates::Entry &e);

    /** File ▸ Save As Template… — keep the document in the window as a
     *  template of its own. An empty @a name asks for one through textChooser,
     *  suggesting the document's title, exactly as saveWorkspace() does.
     *
     *  @returns the path written, empty when it was cancelled or failed. */
    QString saveAsTemplate(const QString &name = QString());

    /** The last session's documents, most recently touched first — already
     *  filtered to files that still exist. For the smoke test, which has to be
     *  able to check that opening a document put it in the session. */
    QStringList sessionFiles() const;

    /** Enable File ▸ Restore Last Session only when there is one, and put the
     *  reason in its status tip either way, so the menu answers the question
     *  before it is clicked.
     *
     *  Called from the two places that change the session and once at
     *  construction. Public because the session lives in a file: anything that
     *  edits it without going through this window — a second window, or the
     *  test — leaves the item saying what used to be true. */
    void updateSessionAction();

    /** The recent-document list this window is showing, newest first. For the
     *  smoke test, which has to be able to check that opening a document put
     *  it at the top without reading the menu back. */
    QStringList recentFiles() const;

    /** A handful of shapes, for screenshots and for the smoke test: the window
     *  with an empty page proves less than the window with a drawing in it. */
    void loadSample();

    /** A sample animation in @a mode — a bounce in six drawn frames, the same
     *  bounce in three keyframes, or one drawing under three slide cameras.
     *  For `--sample --mode`, the screenshots and the GUI test. */
    void loadAnimationSample(Doc::Mode mode);

    // Read-only handles on the window's own state. The smoke test in
    // app/tests drives the window through real input and then asks it what
    // happened; without these it would have to guess at child widgets.
    QString currentTool() const { return m_tool; }
    QToolButton *toolButton(const QString &slotId) const { return m_toolButtons.value(slotId); }
    ContextBar *contextToolbar() const { return m_contextToolbar; }
    StudioDock *studio() const { return m_studio; }
    /** What How-To should turn to for a left click on @a widget at @a global
     *  (JAN-1005): a tool, a flyout member, a Studio tab or panel, a menu
     *  title or command. Null for anything else — the canvas, How-To itself,
     *  another window — which leaves the recipe showing where it is. */
    HowTo::Place howToPlaceAt(QWidget *widget, const QPoint &global) const;
    /** Stage one How-To picture's target in this window and cut it out
     *  (HowToShots.cpp). Null, with the reason in @a why, when the target names
     *  a menu item, tool or panel the window does not have. */
    QImage howToShot(const QString &target, QString *why = nullptr);
    BottomDock *bottomDock() const { return m_bottom; }
    Panels *panels() const { return m_panels; }
    CanvasView *canvas() const { return m_canvas; }
    /** §12.1's furniture. Named rather than found with findChild, because a
     *  Ruler is a plain QWidget subclass with no metaobject to cast to. */
    Ruler *horizontalRuler() const { return m_hRuler; }
    Ruler *verticalRuler() const { return m_vRuler; }
    RulerCorner *rulerCorner() const { return m_rulerCorner; }
    /** The drawing area §11.1's floats live over and are clamped to: the grid
     *  holding the rulers and the canvas. Not the canvas itself — a float at
     *  0,0 belongs at the corner of the region, not under the ruler. */
    QWidget *canvasArea() const { return m_canvasArea; }
    /** §5's Drawing toolbar, in its docked column. The same widget either way;
     *  only its parent changes. */
    QWidget *toolColumn() const { return m_toolColumn; }
    /** The grip at the top of the docked column — drag it off to float the
     *  toolbar. Hidden while it is floating, which is when the float's own
     *  title bar is the handle instead. */
    QWidget *toolColumnGrip() const { return m_toolColumnGrip; }
    /** The floating Drawing toolbar, or null when it is docked. */
    FloatingPanel *toolColumnFloat() const { return m_toolColumnFloat; }
    QAction *menuAction(const QString &path) const { return m_actions.value(path); }
    /** The keyboard, as the window is currently bound (UI-SPEC §3.1,
     *  FORMATS §38). Read by the suite's parity census, which compares it
     *  against the `QAction`s and the `QShortcut`s that actually fire. */
    const Shortcuts::Map &shortcuts() const { return m_shortcuts; }
    /** A standard-toolbar control by its spec label, for the smoke test. */
    QWidget *standardControl(const QString &label) const { return m_standardControls.value(label); }
    QStringList menuPaths() const { return m_actions.keys(); }
    QString hintText() const;
    QString statusToolName() const;
    QString pointerReadout() const;
    QString selectionReadout() const;
    /** The status bar's page section — frame navigation in an animation
     *  (§12.5), so the test can tell which it is showing. */
    QString pageReadout() const;
    /** A §12.5 status-bar button by its label: "Next Page", "Snap", "Fit
     *  Page". These are not generated from the spec — the region is 24px and
     *  takes its own metrics — so they have their own lookup. */
    QToolButton *statusButton(const QString &label) const { return m_statusButtons.value(label); }
    QSlider *zoomSlider() const { return m_zoomSlider; }
    QLineEdit *pageField() const { return m_pageField; }
    /** §12.6's transient slot, right of the hint. Empty once it has cleared. */
    QString statusMessage() const;
    /** Put @a text in that slot for four seconds. */
    void setStatusMessage(const QString &text);

    /** Glass (JAN-1137; docs/DESIGN-TOKENS.md §3.12). Whether this window is
     *  see-through and wearing glass right now: it was made see-through when
     *  it was built (the setting was on, on a Wayland or Windows desktop, not
     *  photographing), the setting is still on, the desktop says it is
     *  frosting it, and nothing is photographing it. Anything short of all
     *  four is the solid look. */
    bool glassActive() const { return m_glassActive; }
    /** Why glass is or is not showing, in a few words. */
    QString glassWhy() const;
    /** What the Glass switch shows: greyed out with a reason where glass
     *  cannot work on this run or this desktop, otherwise the stored setting —
     *  with a note when it is on and waits for the next start. */
    Glass::Switch glassSwitch() const;
    /** The Glass switch, flipped: store it and apply it in every window. */
    void setGlassWanted(bool on);
    /** The window's desktop question, for the tests: null when this run has
     *  no desktop to ask. */
    Glass::FrostWatch *frostWatch() const { return m_frost; }
    /** Around every picture this window takes of itself: a photograph has no
     *  desktop behind it, so it is always taken solid. Counted, because one
     *  picture can be taken inside another. */
    void holdSolid(bool hold);

protected:
    /** While wearing glass, the window's own surface — the one sheet and its
     *  rim (`Glass::paintSheet`) — before anything else paints over it. */
    bool event(QEvent *e) override;
    void closeEvent(QCloseEvent *e) override;
    /** The canvas/dock splitter can only be divided once there is a width to
     *  divide, which is the first time the window is shown. */
    void showEvent(QShowEvent *e) override;
    /** The tool column's grip, and the canvas area's size. See floatToolColumn
     *  and FloatingPanel::reclamp. */
    bool eventFilter(QObject *watched, QEvent *e) override;

private:
    /** Put glass on or take it off to match glassActive()'s four conditions. */
    void applyGlass();
    /** Paint the glass surfaces again, after the backdrop changed how solid
     *  the sheet is. */
    void repaintGlass();
    /** Match View ▸ Appearance ▸ Glass to glassSwitch(). */
    void refreshGlassSwitch();
    /** Keeps the desktop's last answer for the next start (JAN-1156). */
    void rememberFrost();
    QAction *m_glassSwitch = nullptr;
    QAction *m_glassNote = nullptr;
    Glass::FrostWatch *m_frost = nullptr;
    Glass::BackdropWatch *m_backdrop = nullptr;
    bool m_glassActive = false;
    bool m_glassPopups = false;
    int m_solidHolds = 0;

    void buildMenus();
    void wireMenus();
    /** Put the map on the window: every menu accelerator, every tool key and
     *  §11.3's F4, in one pass. The only place a shortcut is set, so a rebind
     *  is `m_shortcuts.bind(...)` and then this (FORMATS §38). The §4 toolbar
     *  tips and the tool column's tips are rewritten here too, off the
     *  binding rather than off the spec's own column, so a rebound key cannot
     *  leave a tooltip naming the old one. */
    void applyShortcuts();
    /** Help ▸ Keyboard Shortcuts… — the dialog, then the file, then the
     *  window. Runs through studioRunner like every other modal. */
    void openShortcutsDialog();
    /** Help ▸ About — the build's facts, this application's page and the
     *  coffee. Its links go through urlOpener, not through QMessageBox's own
     *  link handling, which is QDesktopServices and opens nothing on Jan's
     *  desktop; a link that cannot be opened says so with the address written
     *  out, so it can still be typed. Runs through studioRunner. */
    void openAbout();
    /** §4's buttons and the menu items they are a second way to reach. One
     *  table: the wiring reads it, `applyShortcuts` reads it for the tips, and
     *  `tools/check-shortcut-parity.mjs` reads it to decide which menu item a
     *  toolbar row's `Shortcut` cell is a claim about. */
    static const QVector<QPair<const char *, const char *>> &standardToolbarMenuPaths();
    QWidget *buildStandardToolbar();
    void wireStandardToolbar();
    /** Give the generated context-toolbar controls their behaviour. Called on
     *  every rebuild, because the widgets are new each time. */
    void wireContextToolbar(const QString &rowTool);
    QWidget *buildToolColumn();
    QWidget *buildCanvasArea();

    // ------------------------------------------- the floating toolbar ---
    //
    // DrawPlus X8's Drawing toolbar floats and re-docks, and Jan asked for the
    // left side as well as the right (JAN-269). §11.1's float is the model: the
    // same widget, moved out of the layout and back, over the canvas and never
    // into a window of its own. Only the handle differs — a docked toolbar has
    // no title bar, so it carries a grip.

    /** Take the column out of the middle row and float it, with the title bar
     *  landing under @a globalPos. */
    void floatToolColumn(const QPoint &globalPos);
    /** Put it back at the left edge. A no-op when it is already there, which
     *  is what makes a built-in workspace a reset. */
    void dockToolColumn();
    /** Whether a pointer at @a globalPos is over the slot the column docks
     *  into — the left edge of the drawing area, plus a little grace. */
    bool overToolColumnSlot(const QPoint &globalPos) const;
    /** The size the float opens at: wide enough for its own Dock and Close
     *  buttons, tall enough for the tools. */
    QSize toolColumnFloatSize() const;
    /** §11.2's indicator for the column, in m_middle's coordinates: the slot
     *  it would go back into, or the box it would float as. A null rect hides
     *  it. Drawn in the chrome, like the dock's. */
    void showToolColumnDrop(const QRect &where);
    /** Where showToolColumnDrop should draw for a pointer at @a globalPos. */
    QRect toolColumnDropAt(const QPoint &globalPos) const;
    QWidget *buildStatusBar();
    QWidget *buildHintBar();
    /** §12.5's zoom slider is logarithmic over Viewport's zoom range. */
    qreal zoomFromSlider(int value) const;
    void syncZoomSlider(qreal zoom);
    void rebuildContextToolbar(const QString &toolId);
    void setHint(const QString &text);
    void syncRulers();
    void updateStatus();
    void updateTitle();
    bool confirmDiscard();
    /** The §7.30 and §7.20 rows, and §8's Picture overlay. */
    void wirePictureRows(const QString &rowTool);
    /** §7.32's Presentation Camera row. */
    void wireCameraRow(const QString &rowTool);
    /** Put the bottom dock, the status bar's frame navigation and the File ▸
     *  Mode ▸ ticks in step with the document's mode. */
    void syncMode();

    /** §8: which selection-type overlay applies right now, or empty. */
    QString overlayForSelection() const;
    /** The picture under the studio buttons, with its decoded source. 0 when
     *  there is none; @a why then says so. */
    int studioTarget(QImage *source, QString *why);

    void chooseFillColour();
    void chooseLineColour();
    /** Arrange ▸ Move to Layer…: pick a layer on the active page. */
    void moveSelectionToLayer();

    /** The Pointer row's X/Y/W/H/Rotation/Shear fields — the same arithmetic as
     *  the Transform panel, against the selection's top-left. */
    void wirePointerGeometry();
    /** §§7.28–7.29: the two text rows. Kept apart from wireContextToolbar()
     *  because they are 26 controls and they all need their state read back
     *  from the selection, which no other row does. */
    void wireTextRow(const QString &rowTool);
    void syncTextRow();
    /** §7.28 #7's menu, filled from the features the font under the caret
     *  **actually offers** — which is a property of that font, so the menu is
     *  built when it opens and not when the row is. */
    void rebuildOpenTypeMenu(QMenu *menu);
    /** Turn one OpenType feature on or off over the caret's run, the selection,
     *  or the style the next text object will take. */
    void setOpenTypeFeature(const QString &tag, bool on);
    /** §7.31's row. Kept apart from wireContextToolbar() for the same reason
     *  the text rows are: its three Parameter sliders are retargeted from the
     *  chosen effect's schema every time the selection or the choice changes,
     *  which no other row does. */
    void wireEffectsRow(const QString &rowTool);
    void syncEffectsRow();

    /** §7.16's Brush row. Kept apart from wireContextToolbar() because its
     *  Brush control is a gallery whose contents depend on the Category
     *  beside it, so the two have to be built together. */
    void wireBrushRow(const QString &rowTool);
    /** Refill the Brush row's gallery from @a category and show @a chosen on
     *  the button. */
    void syncBrushRow(const QString &category);
    /** Which category the Brush row's gallery is showing. */
    QString m_brushCategory = QStringLiteral("Natural Media");

    /** §7.13's Flood row. Its own function because **eight of its nine labels
     *  are labels another row carries** — Fill, Opacity, Sample, Select on
     *  Create, Clean Curves — and every one of them means something else over
     *  there: the flood's Opacity is the next flood's fill, not the selection's.
     *  Scoping by row is the only thing that keeps those apart, and the Scale
     *  collision §13.11 cost us is why that is stated rather than assumed. */
    void wireFloodRow(const QString &rowTool);
    void syncFloodRow();

    /** `Fill on Create` and `Select on Create` on the five curve rows — §7.7
     *  #7/#8 (Pencil), §7.8 #2 (Pen), §7.9 #8 (B-Spline), §7.10 #11 (Straight
     *  Line) and §7.16 #9/#10 (Paintbrush).
     *
     *  One function for all five and **not** folded into wireContextToolbar's
     *  unscoped block, for the Flood row's reason in reverse: `Select on
     *  Create` is a label the Flood row also carries, and over there it means
     *  *the next flood*, which is a different object with a different setting.
     *  Gating on the five tool ids is what keeps a Flood-row lookup from
     *  reaching this wiring and the other way round.
     *
     *  Both flags live on the canvas rather than in the document, because
     *  neither is a property of anything on the page: they decide what the
     *  *next* curve will be, exactly as the Flood row's own copies do. §6.4's
     *  "per-tool values persist for the session" is what sync puts back when
     *  the row is rebuilt on a tool change. */
    void wireCreateFlagRows(const QString &rowTool);
    void syncCreateFlagRows(const QString &rowTool);

    /** §7.15's Transparency row. Its own function for the Flood row's reason —
     *  `Scale`, `Rotation` and `Remove` are labels four other rows carry and
     *  mean something else on each — and because the row's halves are two
     *  features: #1's ramp kinds are §13.2's gradient transparency, which was
     *  already in, and #7–#9 are §13.18's bitmap mask, which is the new one.
     *  #2–#6 are inert and say why. */
    void wireTransparencyRow(const QString &rowTool);
    /** Show the selection's transparency, and apply §7.15's own rule that
     *  controls 2–6 disable when the type is Bitmap. */
    void syncTransparencyRow();
    /** Put the mask named @a texture on the selection, with its pixels. */
    void applyTransparencyMask(const QString &texture);

    /** §7.25's and §7.26's rows. Both edit the *tool's* settings and nothing in
     *  the document, like the Flood row and for the same reason: a dimension
     *  line and a connector are made by a gesture, and these decide what that
     *  gesture will make. The exception is Drawing Scale, §7.25 #14, which is a
     *  document property and opens the same dialog the Tools menu does. */
    void wireDimensionRow(const QString &rowTool);
    void syncDimensionRow();
    void wireConnectorRow(const QString &rowTool);
    void syncConnectorRow();

    /** §§7.7–7.10's `Line Style`, on whichever of the four curve-tool rows is
     *  showing — three `drop`s and, on §7.10 #3, a `split` whose arrow drops
     *  the dash patterns (g. 99). One function for four rows, the way Line
     *  Colour and Line Width above are one wiring for every row that declares
     *  them, and the name-to-stroke mapping itself is `Doc::LineStyles` so the
     *  panel's radio and these cannot disagree.
     *
     *  Not §7.26 #8's: the connector row's copy edits the *next connector* and
     *  not the selection as well, and `wireConnectorRow` has it. */
    void wireLineStyleRow(const QString &rowTool);

    /** §7.12's row. Its own function for the reason the Flood row has one:
     *  three of its eight labels — Mode, Result, Fill — are labels another row
     *  carries, and all three mean something else over there. Scoping by row is
     *  what keeps them apart. */
    void wireShapeBuilderRow(const QString &rowTool);
    void syncShapeBuilderRow();

    /** §7.21's row and §8's Blend group overlay. Not gated on the active
     *  tool, because the overlay puts four of these controls on screen
     *  whenever a blend is selected, whatever tool that is. */
    void wireBlendRow();
    void syncBlendRow();
    /** §7.23's Replicate row, and §8's Replicate group overlay — one function
     *  for both, because the overlay is a label-subset of the row and the two
     *  must not grow two implementations. */
    void wireReplicateRow();
    void syncReplicateRow();

    void warpSelection(Doc::Warp::Kind kind);
    void wireWarpRow();
    void syncWarpRow();
    /** §7.28 #17's Edit Text window: the whole object as plain text, for when
     *  typing on the canvas is the wrong tool for the job. */
    void editTextWindow();
    /** The text object this window would detach from its curve — the one being
     *  edited, else the first selected one that is on a path — or 0 when
     *  there is none, which is when the command is disabled. */
    int textOnPathId() const;
    /** §7.28 #15's inverse, from the menu item and from the row's arrow. */
    void detachTextFromPath();
    /** Enable `Format ▸ Detach Text from Path` only on text that is on a path;
     *  disabled and saying why, never hidden. */
    void syncDetachTextAction();
    /** Enable `View ▸ Clear Guides` only on a page that has a guide on it;
     *  disabled and saying why, never hidden. Re-read on every edit, because
     *  making or deleting a guide changes the answer without the selection
     *  moving. */
    void syncClearGuidesAction();
    /** Format ▸ Character… and Format ▸ Paragraph…. */
    void characterDialog();
    void paragraphDialog();
    void bulletsDialog();
    /** Show the selection's geometry in those fields. */
    void syncPointerGeometry();
    /** Put every copy of §7.2 #8's Smart Sizing toggle in step with the canvas.
     *  Plural because §8's Multiple selection overlay appends a second one on
     *  top of the row that already declares it. */
    void syncSmartSizing();
    /** Put the checkable View items back in step with the document, which is
     *  where the grid and the snapping flags actually live. */
    void syncViewToggles();
    /** Tick the View ▸ Appearance ▸ mode the window is *painted* in, which is
     *  Tokens::theme() and not the preference: `--theme dark` paints a dark
     *  window with the preference still saying "Follow desktop", and the menu
     *  has to say what is on the screen. */
    void syncAppearance();
    /** Put the window in step with Prefs::current() without writing the file.
     *  Separate from applyPreferences() because a window opening is not
     *  someone changing a preference. */
    void syncToPreferences();

    /** Put @a path at the top of the recent list and rebuild the menu. Called
     *  from openFile() and saveTo(), which is every way a document gets a
     *  path. */
    void noteRecent(const QString &path);
    /** Fill File ▸ Open Recent ▸ from the list on disk. */
    void rebuildRecentMenu();

    /** Put @a path at the top of the session, and grey File ▸ Restore Last
     *  Session in or out. Called from the same two places as noteRecent() —
     *  the recent list and the session disagree about what to *keep*, not
     *  about when a path becomes the current one. */
    void noteSession(const QString &path);
    /** Take @a path out of the session — File ▸ Close only. Exiting
     *  deliberately leaves the list alone, because the list *is* what exiting
     *  is supposed to leave behind (Session.h). */
    void forgetSession(const QString &path);
    /** View ▸ Studio ▸, View ▸ Toolbars ▸, View ▸ Workspace ▸ and the dock's
     *  own F4 — §11's half of the View menu. */
    void wireDockMenus();
    void rebuildWorkspaceMenu();
    /** Put View ▸ Studio ▸'s ticks in step with which panels are in the dock.
     *  A panel can be closed from its own header, not just from here. */
    void syncStudioMenu();

    Editor *m_editor = nullptr;
    CanvasView *m_canvas = nullptr;
    Ruler *m_hRuler = nullptr;
    Ruler *m_vRuler = nullptr;
    RulerCorner *m_rulerCorner = nullptr;
    QMenu *m_rulerMenu = nullptr;
    QMenu *m_overlaysMenu = nullptr;
    /** §12.1's ruler origin, in document pixels. **View** state: it changes
     *  what a number says and moves nothing, so it is neither in the undo
     *  snapshot — sliding the origin is not an edit to undo — nor in the
     *  `.jai`, which would mean a drawing arrived measured from somewhere the
     *  person who opened it did not choose. Same reasoning as the text caret
     *  (FORMATS §18.3). */
    QPointF m_rulerOrigin;
    /** Where the ruler context menu was opened, in global coordinates — what
     *  `Set Origin Here` means by "here". Recorded when the menu pops rather
     *  than read off the pointer when the item is chosen, because by then the
     *  pointer is over the menu. */
    QPoint m_rulerMenuAt;
    /** The guide being pulled off a ruler, or 0. It is not in the document
     *  until the drag is let go — CanvasView::setGuidePreview says why. */
    bool m_pullingGuide = false;
    StudioDock *m_studio = nullptr;
    QWidget *m_canvasArea = nullptr;      // rulers + canvas; §11.1's floats live in here
    QWidget *m_middle = nullptr;          // tool column | canvas area | dock
    QHBoxLayout *m_middleRow = nullptr;   // its layout, which the column leaves and rejoins
    QWidget *m_toolColumn = nullptr;      // §5's Drawing toolbar
    QWidget *m_toolColumnEdge = nullptr;  // the separator to its right
    QWidget *m_toolColumnGrip = nullptr;  // the handle a docked toolbar is dragged off by
    FloatingPanel *m_toolColumnFloat = nullptr;
    QWidget *m_toolColumnDrop = nullptr;  // §11.2's indicator, for the column
    /** A press on the grip, before it has moved far enough to be a drag — the
     *  same two-step §11.2's tab drag uses, so a click on the grip does not
     *  tear the toolbar off. */
    enum class Grip { None, Armed, Dragging };
    Grip m_gripState = Grip::None;
    QPoint m_gripPress; // global, where the press landed
    QSplitter *m_dockSplitter = nullptr;  // §11.4's canvas/dock splitter
    QToolButton *m_dockChevron = nullptr; // §11.3's collapse chevron, on its handle
    bool m_dockSized = false;
    QMenu *m_workspaceMenu = nullptr;
    Workspace::File m_workspaces;
    QString m_workspaceName;
    /** View ▸ Toolbars ▸, by the label the menu item carries. */
    QHash<QString, QWidget *> m_toolbarRegions;
    BottomDock *m_bottom = nullptr;
    Panels *m_panels = nullptr;
    ContextBar *m_contextToolbar = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_toolName = nullptr;
    QLabel *m_pointer = nullptr;
    QLabel *m_selection = nullptr;
    QLabel *m_layerLabel = nullptr;
    QLineEdit *m_pageField = nullptr; // §12.5's editable "1 / 4"
    QLabel *m_pageInfo = nullptr;     // what the field cannot say: mode, masters, group depth
    QComboBox *m_zoomBox = nullptr;
    QSlider *m_zoomSlider = nullptr;
    QLabel *m_statusSlot = nullptr; // §12.6's transient slot, right of the hint
    QTimer *m_slotTimer = nullptr;
    /** §12.5's status bar and §12.6's one hint-bar control, by label: "Next
     *  Page" -> its button. One map for the two regions because they are one
     *  question — "the chrome button called X" — and `statusButton()` is how
     *  the suite asks it. */
    QMap<QString, QToolButton *> m_statusButtons;
    /** §12.6's solo eye. Held by name as well, because the toggle has to be
     *  put back up when enterSolo() refuses an empty selection. */
    QToolButton *m_soloButton = nullptr;
    QString m_tool;
    QString m_overlay; // §8: the overlay the row was last built with
    bool m_syncingRow = false; // guards the Pointer row's own fields
    /** Whether the row showing owns X/Y/W/H/Rotation/Shear as the *object's*
     *  geometry. The Fill row does not: §7.14 #10's Rotation is the pattern's,
     *  and a sync that wrote the object's angle into it turned the object and
     *  then told the field it had not moved. */
    bool m_rowOwnsGeometry = true;
    QMap<QString, QToolButton *> m_toolButtons;
    QList<class ToolFlyout *> m_toolFlyouts;
    QMap<QString, QWidget *> m_standardControls; // "Save" -> its button
    QMap<QString, QString> m_memberOwner; // flyout member id -> slot id
    QHash<QString, QAction *> m_actions;  // "File ▸ Save" -> the action
    // The keyboard (FORMATS §38). `shortcuts.json` is read once at launch and
    // written when the dialog is accepted; applyShortcuts() is what puts it on
    // the widgets.
    Shortcuts::Map m_shortcuts;
    // The tool keys and §11.3's F4 are QShortcuts rather than QActions, so
    // they are kept by command id to be re-sequenced on a rebind. A QShortcut
    // with an empty sequence is inert, which is what a cleared row leaves.
    QHash<QString, QShortcut *> m_keyShortcuts;
    QMenu *m_recentMenu = nullptr;        // File ▸ Open Recent ▸, refilled as it changes
    // The checkable View items whose state is document-backed, with the reader
    // that answers what the document currently says. See syncViewToggles().
    QVector<QPair<QAction *, std::function<bool()>>> m_viewToggles;
    // §12.5's view toggles, read back the same way: syncViewToggles blocks the
    // mirrored action's signals, so the button has to be told separately.
    QVector<QPair<QToolButton *, std::function<bool()>>> m_statusMirrors;
    bool m_syncingZoom = false; // guards the zoom slider against its own echo
    Print::Options m_printOptions;
    QString m_printerName;  // carried between the preview and the Print dialog
    QString m_pdfProfile;   // the profile Publish PDF last used
    PictureExport::Options m_exportOptions;

    // §K: autosave writes into a session of its own and never over the
    // document. A unique_ptr because a Session holds a lock file and cannot be
    // copied, and because a window that failed to make one runs without
    // autosave rather than refusing to open.
    std::unique_ptr<Recovery::Session> m_recovery;
    QTimer *m_autosave = nullptr;

    /** The suite's colour-scheme mode, watched so that a Light or Dark picked
     *  in another "just a..." window reaches this one without a restart. */
    SuiteTheme::Follower *m_suiteTheme = nullptr;
    /** The menu bar's Follow desktop / Light / Dark toggle (JAN-982). */
    QToolButton *m_appearanceToggle = nullptr;

    /** The desktop's own scheme, watched so that a new wallpaper reaches this
     *  window in the colours the other seven read it in. */
    SuiteTheme::SchemeFollower *m_suiteScheme = nullptr;

    /** Repaint in @a name and remember it in the preference, without writing
     *  the shared file. What setTheme() and the follower have in common: the
     *  difference between them is only who the change came from, which is the
     *  file and the hint. */
    void applyTheme(const QString &name);
    /** The menu's own label for a `theme` preference spelling, so a hint and a
     *  tick cannot say different things. */
    static QString themeLabel(const QString &name);
};
