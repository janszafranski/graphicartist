#include "OpenType.h"

#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QImage>
#include <QPainter>

#include <iterator>
#include <optional>

namespace OpenType {
namespace {

struct Row
{
    const char *tag;
    const char *name;
    const char *sample;
    bool onByDefault;
};

// §7.28 #7's four groups, spelled out as the tags that implement them:
// ligatures, alternates, figures, fractions.
//
// **Not** `kern`. PAGEdesigner leaves it out because GPOS kerning has a
// control of its own there, and one property set from two places is a property
// that ends up disagreeing with itself. This row keeps the omission even
// though nothing here owns kerning yet: §7.28 #9's Tracking is a letter-space
// in thousandths of an em, applied in `shapingFont()` after the features, and
// the day a Kerning control arrives it should find the tag unclaimed.
//
// The sample for each is a string that feature visibly changes, so it serves
// as both the preview and the test for "does this font do anything with it".
const Row kRows[] = {
    {"liga", "Standard Ligatures", "fi fl ffi ffl", true},
    {"dlig", "Discretionary Ligatures", "st ct sp", false},
    {"hlig", "Historical Ligatures", "ſt ct", false},
    {"calt", "Contextual Alternates", "the quick brown fox", true},
    {"clig", "Contextual Ligatures", "fi fl ffi", true},
    {"smcp", "Small Capitals", "Small Capitals", false},
    {"c2sc", "Capitals to Small Capitals", "ALL CAPS", false},
    {"onum", "Oldstyle Figures", "0123456789", false},
    {"lnum", "Lining Figures", "0123456789", false},
    {"pnum", "Proportional Figures", "0123456789", false},
    {"tnum", "Tabular Figures", "0123456789", false},
    {"zero", "Slashed Zero", "0 00 100", false},
    {"frac", "Fractions", "1/2 3/4 5/8", false},
    {"ordn", "Ordinals", "1st 2nd 3rd", false},
    {"sups", "Superscript Figures", "123", false},
    {"subs", "Subscript Figures", "123", false},
    {"swsh", "Swashes", "Quietly", false},
    {"salt", "Stylistic Alternates", "agly", false},
    {"titl", "Titling Alternates", "TITLE CASE", false},
};

/** The size every probe is measured at. Big enough that a substitution which
 *  changes the advance by a fraction of a glyph is not lost to rounding, and
 *  small enough that the sample image is a few kilobytes. */
constexpr int kProbePixels = 64;

/** The sample drawn at a fixed size, as pixels. Greyscale and small: this is
 *  compared for difference, not looked at. */
QImage sampleImage(const QFont &font, const QString &text)
{
    const QFontMetricsF metrics(font);
    const int width = qMax(8, int(qRound(metrics.horizontalAdvance(text))) + 8);
    const int height = qMax(8, int(qRound(metrics.height())) + 8);
    QImage image(QSize(qMin(width, 2400), qMin(height, 200)), QImage::Format_Grayscale8);
    image.fill(255);
    QPainter p(&image);
    p.setFont(font);
    p.setPen(Qt::black);
    p.drawText(QRectF(2, 2, image.width() - 4, image.height() - 4), Qt::AlignLeft, text);
    p.end();
    return image;
}

QString cacheKey(const QFont &font)
{
    return QStringLiteral("%1|%2|%3")
            .arg(font.family())
            .arg(font.bold() ? 1 : 0)
            .arg(font.italic() ? 1 : 0);
}

} // namespace

const QVector<Feature> &features()
{
    static const QVector<Feature> table = [] {
        QVector<Feature> out;
        out.reserve(int(std::size(kRows)));
        for (const Row &row : kRows) {
            Feature one;
            one.tag = QString::fromLatin1(row.tag);
            one.name = QString::fromUtf8(row.name);
            one.sample = QString::fromUtf8(row.sample);
            one.onByDefault = row.onByDefault;
            out.append(one);
        }
        return out;
    }();
    return table;
}

const Feature *feature(const QString &tag)
{
    for (const Feature &one : features()) {
        if (one.tag == tag)
            return &one;
    }
    return nullptr;
}

QStringList byDefault()
{
    // Built once and handed out by implicit share. `CharFmt::features` starts
    // as this, and a CharFmt is constructed once per run per layout pass, so
    // rebuilding three strings here would be three allocations in a loop.
    static const QStringList table = [] {
        QStringList out;
        for (const Feature &one : features()) {
            if (one.onByDefault)
                out.append(one.tag);
        }
        return out;
    }();
    return table;
}

void apply(QFont *font, const QStringList &tags)
{
    if (!font)
        return;
    for (const Feature &one : features()) {
        const std::optional<QFont::Tag> tag = QFont::Tag::fromString(one.tag);
        if (!tag)
            continue;
        if (tags.contains(one.tag))
            font->setFeature(*tag, 1);
        else if (one.onByDefault)
            // Off explicitly, not merely unmentioned: a font applies `liga`
            // unasked, so "no ligatures" has to be said out loud.
            font->setFeature(*tag, 0);
    }
}

QStringList offered(const QFont &font)
{
    static QHash<QString, QStringList> cache;
    const QString key = cacheKey(font);
    const auto found = cache.constFind(key);
    if (found != cache.constEnd())
        return *found;

    // The family, weight and slant of the font asked about — and nothing else
    // of it, so that the answer this caches is the same answer for every size.
    QFont probe = font;
    probe.setPixelSize(kProbePixels);
    probe.setLetterSpacing(QFont::PercentageSpacing, 100.0);

    QStringList offered;
    for (const Feature &one : features()) {
        const std::optional<QFont::Tag> tag = QFont::Tag::fromString(one.tag);
        if (!tag)
            continue;
        QFont on = probe;
        on.setFeature(*tag, 1);
        QFont off = probe;
        off.setFeature(*tag, 0);
        // The width first, because it is cheap and catches every feature that
        // substitutes a glyph of a different advance — which is most of them.
        const double widthOn = QFontMetricsF(on).horizontalAdvance(one.sample);
        const double widthOff = QFontMetricsF(off).horizontalAdvance(one.sample);
        if (!qFuzzyCompare(widthOn + 1.0, widthOff + 1.0)) {
            offered.append(one.tag);
            continue;
        }
        // Then the pixels, for a substitution that keeps the advance — a
        // small-cap or an oldstyle figure in a face whose metrics match.
        if (sampleImage(on, one.sample) != sampleImage(off, one.sample))
            offered.append(one.tag);
    }
    cache.insert(key, offered);
    return offered;
}

QStringList toggle(const QStringList &tags, const QString &tag, bool on)
{
    QStringList wanted = tags;
    wanted.removeAll(tag);
    if (on)
        wanted.append(tag);
    // Back into the table's order, so that a run's list is the same list
    // however it was arrived at — which is what keeps a saved file stable.
    QStringList out;
    for (const Feature &one : features()) {
        if (wanted.contains(one.tag))
            out.append(one.tag);
    }
    return out;
}

} // namespace OpenType
