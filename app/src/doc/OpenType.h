#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

class QFont;

// OpenType features — §7.28 #7's control on the text rows, the feature the
// DrawPlus X8 guide names among the character attributes (p. 63).
//
// A feature is a four-character tag the font itself implements: `liga` turns
// "fi" into a ligature, `onum` draws figures with ascenders and descenders,
// `smcp` draws lower case as small capitals. Applying one is
// `QFont::setFeature`, so the whole of the rendering change is in
// `TextLayout::shapingFont()` — which is also what makes the *measurement*
// right, because the layout measures with the same font it draws with.
//
// **Which features a font offers** is a question about the font's GSUB and
// GPOS tables, and Qt exposes neither. So it is answered the way a person
// would answer it: set the feature on and off over a sample string and see
// whether the font draws anything differently. A face that does not implement
// `smcp` draws the sample identically with it on and off, and is reported as
// not offering it. That is a true answer to "does this do anything here",
// which is the question the menu is really asking.
//
// Ported from PAGEdesigner's `app/src/text/OpenType.{h,cpp}` (its §E line, its
// section M), which settled the two decisions that are easy to get wrong:
// enumerate from the font rather than from a fixed list, and say "none" rather
// than show an empty menu. Two deliberate differences, both argued where they
// happen: there is no Qt-version guard here (§"Build" requires Qt 6.8, which
// has `setFeature` — a branch for a build that cannot exist), and the probe is
// measured at a fixed size rather than the caller's (see offered()).
namespace OpenType {

struct Feature
{
    /** The four-character OpenType tag — "liga", "onum". */
    QString tag;
    /** What the menu calls it. */
    QString name;
    /** A string the feature visibly changes, used both for the hover preview
     *  §7.28 asks for and for the detection above. */
    QString sample;
    /** True for a feature fonts normally apply unasked, so the menu item
     *  starts checked and unchecking it is the meaningful act. */
    bool onByDefault = false;
};

/** The features this application offers, in menu order. Not every tag in the
 *  OpenType register: the ones a drawing application actually reaches for,
 *  which is §7.28 #7's four groups — ligatures, alternates, figures,
 *  fractions — because a menu of 150 four-letter codes is not a menu. */
const QVector<Feature> &features();

/** The feature with tag @a tag, or nullptr. */
const Feature *feature(const QString &tag);

/** The tags of the features @a font actually does something with. Cached per
 *  family, weight and slant, because it costs one sample render per feature
 *  and the menu asks every time it opens.
 *
 *  The probe is measured at a fixed size, not at @a font's own: the cache key
 *  has no size in it, so a 6 pt caller whose advances round to equal must not
 *  be allowed to answer for a 72 pt one. */
QStringList offered(const QFont &font);

/** Put @a tags on @a font: each listed tag on, and each default-on feature
 *  that is **not** listed off. That second half is what makes unticking
 *  Standard Ligatures mean something. */
void apply(QFont *font, const QStringList &tags);

/** @a tags with one tag toggled, kept in the table's own order so that a
 *  run's feature list is stable in the file. */
QStringList toggle(const QStringList &tags, const QString &tag, bool on);

/** The default set: every feature a font applies unasked. What a run that has
 *  never been told otherwise asks for, and what `CharFmt::features` starts
 *  as — so an older `.jai` with no feature list of its own reopens drawing
 *  exactly as it did. */
QStringList byDefault();

} // namespace OpenType
