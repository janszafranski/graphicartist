#pragma once

#include "HowTo.h"
#include "Prefs.h"

#include "doc/Editor.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QWidget>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

class BottomDock;
class CanvasView;
class Editor;
class PanelHost;
class StudioDock;
class QComboBox;
class QWidget;

// Behaviour for the Studio panels of UI-SPEC §10.3 — Colour, Swatch, Line and
// Transparency.
//
// The widgets themselves are generated from the spec's control tables, exactly
// like the context toolbar's, and this is where they are connected to the
// document. Everything is looked up by the spec label it was built from, so
// reordering a panel table cannot connect the wrong control, and a control the
// spec declares but nothing here wires stays visibly inert rather than
// silently missing.
//
// Panel bodies are built lazily, so wire() runs once per panel the first time
// it is shown, and sync() runs whenever the selection or the document changes.
class Panels : public QObject
{
    Q_OBJECT
public:
    Panels(Editor *editor, CanvasView *canvas, StudioDock *dock, QObject *parent = nullptr);

    /** The bottom dock, once the window has built it. §10.1 puts five panels
     *  there rather than in the Studio dock, and they are wired by exactly the
     *  same rules — which is what PanelHost is for. */
    void setBottomDock(BottomDock *bottom);

    /** Give one freshly built panel body its behaviour. */
    void wire(const QString &panel, QWidget *body);

    /** Show the selection's own values in whichever panels exist. */
    void sync();

    /** Show the *preferences* in whichever panels report one. Separate from
     *  sync() because that one is about the selection and a preference has
     *  nothing to do with the selection: the Pressure panel's Tablet input and
     *  Tilt toggles are §25's own settings, and the Options dialog can change
     *  them from the other side. The window calls this when it applies
     *  preferences, so the two cannot disagree. */
    void syncPreferences();

    /** Whether the Colour panel is editing the fill or the line. */
    bool fillActive() const { return m_fillActive; }

    /** Panels that have been wired, for the tests. */
    QStringList wired() const { return m_wired; }

    /** Labels in @a panel that nothing here connected — "specified but inert",
     *  as a number rather than a vibe. */
    QStringList inertLabels(const QString &panel) const;

    std::function<void(QString)> onHint;
    /** Panels that pick up a tool — the Colour panel's picker — ask the window
     *  rather than the canvas, so the tool column and the context toolbar
     *  follow too. */
    std::function<void(QString)> onSelectTool;
    /** A panel control that duplicates a menu item runs the menu item, rather
     *  than a second copy of the command — the rule the standard toolbar
     *  already follows (§4). The argument is a spec menu path. */
    std::function<void(QString)> onMenuCommand;
    /** §I: the Preview button, and the two Properties dialogs. The window owns
     *  all three — a panel does not open a window of its own. */
    std::function<void()> onPreviewAnimation;
    std::function<void()> onFrameProperties;
    std::function<void()> onSlideProperties;
    /** §10.3's Style Manager…, from the Styles panel's own menu. The window
     *  owns it for the same reason it owns the two above: a panel does not open
     *  a window of its own. */
    std::function<void()> onStyleManager;

    /** §10.3's Palette menu ▸ Palette Manager…, Import… and Export…, from the
     *  Swatch panel. The window owns all three for the reason it owns Style
     *  Manager… — a panel does not open a window of its own — and the two file
     *  commands for a second reason as well: a path is asked for through the
     *  window's own `openChooser` / `saveChooser` seams, because a
     *  `QFileDialog` static would wedge the test suite (§J,
     *  `tools/check-dialog-seams.mjs`).
     *
     *  Export… is handed the palette *resolved to its paints*, so the window
     *  needs to know nothing about computed palettes: exporting the Document
     *  Palette writes the colours the drawing is actually using. */
    std::function<void()> onPaletteManager;
    std::function<void()> onImportPalettes;
    std::function<void(Doc::Palette)> onExportPalette;

    /** The Pages panel's `Page Manager…` — the bulk insert/delete dialog
     *  (FORMATS §14.8). The window owns it for the reason above, and because
     *  every modal this application opens goes through its studioRunner so a
     *  test can answer one. */
    std::function<void()> onPageManager;

    /** §10.3's brush editor (FORMATS §30.12) — a double-click on a gallery
     *  cell, or the gallery's context menu ▸ Add Stroke Brush… / Add Spray….
     *  The window owns it for the reason it owns Page Manager…, and for a
     *  second: the dialog browses for a source image, and a path is asked for
     *  through the window's `pictureChooser` seam.
     *
     *  A `BrushDef` with an empty `name` means *make one*; anything else means
     *  edit that brush. @a spray picks which of g. 56's two right-click
     *  commands opened it, which decides where a new brush's sliders start and
     *  nothing else. */
    std::function<void(Doc::BrushDef start, bool spray)> onEditBrush;

    /** The Pressure panel's two global toggles write §25's preferences, and
     *  they go out through the window rather than straight to `Prefs` for the
     *  same reason a panel's commands go through `onMenuCommand`: the window's
     *  `applyPreferences` saves the file *and* re-applies what a setting
     *  changes about the running application, and a second copy of that is a
     *  copy that drifts. */
    std::function<void(Prefs::Settings)> onApplyPreferences;

    /** g. 53's "you'll be prompted to type a name for the design", and the
     *  Gallery's Rename. A replaceable seam for the same reason the window's
     *  file choosers are: a test that drove this for real would stop on a modal
     *  dialog nobody can answer. Answers an empty string for cancel. */
    std::function<QString(QString title, QString label, QString initial)> textChooser;

    // ------------------------------------------------- How-To (JAN-1005) ---
    /** Turn How-To to @a place: the recipe, and the step when there is one.
     *  Does nothing when Follow is off, when @a place is null (nothing
     *  matches, so the recipe showing stays), while the Search box holds a
     *  query, or for a moment after the steps were scrolled by hand. Never
     *  takes focus and never raises the panel's tab. */
    void followHowTo(const HowTo::Place &place);
    bool howToFollows() const { return m_howToFollow; }
    /** The Follow toggle, remembered between runs. */
    void setHowToFollows(bool on);
    QString howToTopic() const { return m_howToTopic; }
    /** The step the recipe showing was turned to, or -1. */
    int howToStep() const { return m_howToStep; }
    /** Write the recipe out again — the theme changed, so its pictures did. */
    void refreshHowTo();
    /** The widget showing a picture at full size, while one is open. */
    QWidget *howToEnlarged() const { return m_howToEnlarged.data(); }
    static constexpr const char *kFollowKey = "howToFollow";
    /** The tallest a picture under a step is drawn; a click shows it whole. */
    static constexpr int kShotMaxHeight = 220;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /** Open @a key's picture at its own size, over the window. */
    void enlargeHowToShot(const QString &key);
    /** Whichever dock carries @a panel right now, or nullptr. */
    PanelHost *hostFor(const QString &panel) const;
    /** A control by panel and spec label, from either dock. */
    QWidget *control(const QString &panel, const QString &label,
                     const QString &member = QString()) const;

    // The one rule for where a colour goes: the front swatch of the pair, or
    // both when they are linked.
    void applyPaint(const Doc::Paint &p);
    /** `applyPaint` for a §7.14 bitmap cell, which cannot go through it: the
     *  pixels have to enter the asset store in the same undo entry as the
     *  paint (FORMATS §13.13). */
    void applyBitmapPaint(const Doc::Paint &p);
    /** The pixels behind a §7.14 bitmap fill, for the swatches that have to
     *  draw one and no document to resolve it with. Null for every other kind
     *  of paint, which draws itself. */
    QImage bitmapPreview(const Doc::Paint &p) const;
    void noteRecent(const QColor &c);
    void rebuildSwatchGrid();
    void rebuildMyPalette();
    /** The document's palette called @a name, or nullptr for a built-in — which
     *  is also the one test for "is the palette on show one of yours", and
     *  therefore for whether Add, Delete and Rename have anything to write. */
    const Doc::Palette *myPalette(const QString &name) const;
    /** The palette on show, resolved to its cells: the document's own, or the
     *  built-in computed now. */
    Doc::Palette currentPalette() const;
    /** @a wanted, made unique against the built-in names and the document's own
     *  palettes, ignoring @a except — the palette being renamed. Two entries
     *  under one name in the drop-down would be one palette nothing could
     *  reach, since a palette is looked up by name. */
    QString uniquePaletteName(const QString &wanted, const QString &except = QString()) const;
    /** Show palette @a name — the field, the drop-down and the grid together. */
    void showPalette(const QString &name);
    /** Refill the Swatch panel's Palette drop-down for whichever Category
     *  radio is up: the colour palettes, or §7.14's pattern categories. */
    void fillSwatchPalettes();
    /** The Styles gallery for the current category and subcategory, built from
     *  the library plus the document's own My Styles. */
    void rebuildStyleGallery();
    /** The Stencils gallery for the current category — the built-in library
     *  plus the document's own My Stencils. */
    void rebuildStencilGallery();
    /** The Brushes gallery for the current category and search text — the
     *  built-in library plus the document's own My Brushes. */
    void rebuildBrushGallery();
    /** The Transparency panel's one gallery, holding whichever kind the
     *  Category radio is on: §13.2's ramps, or §13.18's bitmap masks. */
    void rebuildTransparencyGallery();
    /** Put @a mask on the selection, with its pixels, and say what happened —
     *  the mask's counterpart of `applyBitmapPaint`, and separate for the same
     *  reason: the pixels have to enter the asset store inside the same undo
     *  entry as the reference to them (FORMATS §13.18). */
    void applyTransparencyMask(const Doc::Bitmap &mask);
    /** The Gallery grid for the current folder, category and search text — the
     *  built-in library plus the document's own My Designs. */
    void rebuildDesignGallery();
    /** The How-To panel's Topics tree for the current Search text: grouped
     *  when nothing is typed, one flat `Matches` branch when something is.
     *  Always leaves a recipe chosen, so the panel is never showing nothing —
     *  which is the failure JAN-927 exists to avoid. */
    void rebuildHowToTopics();
    /** Write the chosen recipe's title and numbered steps into the Steps
     *  label, and enable Do It for the ones that have a command to run. */
    void showHowToTopic(const QString &id);
    /** Fill a pressure-profile drop-down — `None`, the seven built-ins and the
     *  document's own My Profiles, each with a preview of its ink. Shared by
     *  the Line panel's row and the Pressure panel's, and a no-op when the
     *  list it already shows is the right one, so it can be called from
     *  sync() without throwing away what the user is looking at. */
    void fillProfileDrop(QComboBox *box) const;
    /** Refill the Pressure panel's Profile drop from the library and the
     *  document's My Profiles, and show @a name's curve on the chart and in
     *  the Min / Max width spins. */
    void showProfile(const QString &name);
    /** The Pressure panel's one way of writing a profile down: into the
     *  document's My Profiles, under @a def's own name.
     *
     *  Which is also how an edit to a *built-in* is kept. A built-in is a row
     *  in a table in Pressure.cpp and cannot be edited, so dragging its chart
     *  saves a profile of the same name into the document — and
     *  `Pressure::resolve` prefers the document's, so the drawing is drawn
     *  with the edit immediately and Delete profile puts the preset back. One
     *  undo entry per drag, not one per pixel of it. */
    void commitProfile(const Doc::PressureDef &def);
    void hint(const QString &text);
    /** Mark a spec label as connected, for inertLabels(). */
    void claim(const QString &panel, const QString &label);

    Editor *m_editor;
    CanvasView *m_canvas;
    StudioDock *m_dock;
    BottomDock *m_bottom = nullptr;

    bool m_fillActive = true;
    bool m_linked = false;
    QString m_swatchCategory = QStringLiteral("Solid");
    QString m_palette = QStringLiteral("Document Palette");
    /** Name and category of each palette the drop-down was last filled from, so
     *  sync() can see that an undo took one away or put one back. Panel state
     *  about the document, like nothing else on this class — but the alternative
     *  was refilling the drop-down on every selection change, which throws away
     *  the entry the user is looking at. */
    QStringList m_paletteKeys;
    /** Which pattern category the Vector swatch gallery is showing. Its own
     *  field and not `m_palette`, so switching back to Solid returns to the
     *  palette that was up rather than to a pattern category's name. */
    QString m_patternCategory = QStringLiteral("Hatch");
    /** And the same for §7.14's two pixel fills, for the same reason: one
     *  drop-down, four meanings, each remembering where it was. */
    QString m_bitmapCategory = QStringLiteral("Paper");
    QString m_plasmaCategory = QStringLiteral("Cloud");
    /** Which half of the Transparency panel is up — §7.15 #1's type, as far as
     *  the panel's two-member radio goes. It gates the gallery's contents and
     *  whether Level is editable at all (§7.15: "controls 2–6 disable when the
     *  type is Bitmap"). */
    QString m_transparencyCategory = QStringLiteral("Gradient");
    QVector<QColor> m_recent;
    // The My Palette the Add/Delete buttons manage used to be a QVector<QColor>
    // here, which meant it died with the window. It is `Document::palettes` now
    // (FORMATS §40.1), so the panel carries only the *name* of the one on show —
    // which is panel state, like every other drop-down's position on this
    // class, and `m_palette` above already is it.
    QColor m_picked = QColor(0x3f, 0x8e, 0xf0);
    int m_dashPreset = 2; // "Dash", the one the Dash line style applies
    /** And the same for the other style §10.3 gives variations to: which of
     *  `Doubles::presets()` the Double line style applies, remembered so that
     *  leaving Double and coming back returns to the gap that was chosen
     *  rather than to the default one. */
    int m_doublePreset = 1; // "Even", the gap the Double line style applies
    /** Which of the two lists `Style variations` is currently showing — the
     *  dash patterns or the double-line options. The spec has one drop-down
     *  meaning whatever the chosen style gives variations to ("shown only for
     *  the relevant style", §10.3), so which list is up is the one thing a
     *  pick in it cannot work out for itself. */
    bool m_doubleVariations = false;

    // Align and Transform state. These are panel settings rather than document
    // state — a different workspace could remember them, the drawing does not.
    Editor::Relative m_relative = Editor::Relative::Selection;
    bool m_spaced = false;
    bool m_includePage = false;
    Editor::Anchor m_anchor = Editor::Anchor::TopLeft;
    bool m_lockAspect = false;
    bool m_scaleLineWeights = true;
    bool m_scaleEffects = true;
    // The Styles panel's two drop-downs. Panel state, not document state.
    QString m_styleCategory;
    QString m_styleSubcategory;
    // The Stencils panel's category drop. Panel state, not document state.
    QString m_stencilCategory;
    // The Brushes panel's category drop and Search box. Panel state, not
    // document state.
    QString m_brushCategory = QStringLiteral("Natural Media");
    QString m_brushSearch;
    QString m_designFolder = QStringLiteral("Clipart");
    QString m_designCategory;
    QString m_designSearch;
    int m_rotateStep = 90; // the Arrange panel's Rotate split button
    // The Easing panel's Attribute drop. Panel state: which of the seven
    // attributes the envelope is editing.
    QString m_easingAttribute = QStringLiteral("Position");
    // The Storyboard panel's Key time. Panel state too: where inside the
    // current keyframe's segment Key Object plants a key (FORMATS §21.11).
    int m_keyTime = 0;
    // The How-To panel's Search box and the recipe showing in it. Panel state
    // like every drop-down's position above, and nothing to do with the
    // drawing — this is the one panel in the dock that never reads the
    // document at all.
    QString m_howToSearch;
    QString m_howToTopic;
    int m_howToStep = -1;
    bool m_howToJump = false; // scroll to m_howToStep on the next write
    QString m_howToShown;    // the recipe m_howToStep belongs to
    QString m_howToRendered; // the recipe last written into the steps
    int m_howToWidth = -1;   // the browser's width the pictures were fitted to
    bool m_howToFollow = true;
    qint64 m_howToScrolledAt = 0; // msecs since epoch, a hand on the scroll
    QPointer<QWidget> m_howToEnlarged;
    // Which profile the Pressure panel's chart is editing. Panel state and not
    // document state: a profile is named by the strokes that use it, and
    // "the one the panel is showing" is not something the drawing knows.
    QString m_profileName;

    QStringList m_wired;
    QHash<QString, QStringList> m_claimed;
    bool m_syncing = false;
};
