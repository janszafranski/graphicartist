#pragma once

#include "Help.h"
#include "geom/Geom.h"

#include <QDialog>
#include <QSizeF>
#include <QString>
#include <QVector>

#include <functional>

class QCheckBox;
class QListWidget;

// The Startup Assistant — UI-SPEC §3's File ▸ Start Screen…, and the first
// thing the application shows.
//
// Two columns under the product banner. Left: start a new drawing at one of
// eleven page presets. Right: open an existing one, from a file chooser or
// from the recent list, and two buttons into the guides.
//
// It is **additive**. Dismissing it leaves a blank page and a fully usable
// window, which is the whole reason it is allowed to be the first thing on
// screen; and a person who turns it off never sees it again unless they ask
// for it from the File menu.
class StartScreen : public QDialog
{
    Q_OBJECT
public:
    /** A page offered in the left-hand list. @a size is in the @a unit it is
     *  named in — a page is "A4" or "1920 × 1080", and showing one in the
     *  other's unit is how you get `209.97 mm`. */
    struct Preset
    {
        const char *name;
        qreal width;
        qreal height;
        Geom::Unit unit;

        QSizeF pixels() const
        {
            return QSizeF(Geom::fromUnit(width, unit), Geom::fromUnit(height, unit));
        }
    };

    /** What the dialog was closed *for*. Separate from accepted/rejected
     *  because three of the four outcomes accept: the caller needs to know
     *  which, and QDialog::result() is not available when a test's runner
     *  stands in for exec(). */
    struct Choice
    {
        enum class What {
            Nothing,  //!< dismissed — start with a blank page
            NewPage,  //!< start a new drawing at `page`
            OpenFile, //!< open `path`
            ReadGuide //!< open `guide` and get out of the way
        };

        What what = What::Nothing;
        QSizeF page;
        QString path;
        Help::Guide guide = Help::Guide::UserGuide;
    };

    /** @a recent is the recent-document list, newest first — already filtered
     *  to files that exist (Recent::load). @a chooser asks for a path to open
     *  and returns an empty string when it was cancelled; it comes from
     *  MainWindow::openChooser, because a QFileDialog static opened from here
     *  would be a modal with nobody to close it offscreen. */
    StartScreen(const QStringList &recent, std::function<QString()> chooser,
                bool showAtStartup, QWidget *parent = nullptr);

    Choice choice() const { return m_choice; }

    /** Whether the Assistant should be shown next time — i.e. the
     *  `Don't show this at startup` box, inverted.
     *
     *  Read it on **both** outcomes. Ticking the box and then dismissing the
     *  dialog is exactly how someone says "not again", and an accept-only
     *  write would silently ignore the one gesture that most needs to stick. */
    bool showAtStartup() const;

    /** The eleven presets, in list order. The fifth (index 4) is A4 portrait
     *  and is the one selected when the dialog opens. */
    static const QVector<Preset> &presets();

private:
    void chooseNew();
    void openRecent();

    Choice m_choice;
    QListWidget *m_pages = nullptr;
    QListWidget *m_recent = nullptr;
    QCheckBox *m_dontShow = nullptr;
    std::function<QString()> m_chooser;
};
