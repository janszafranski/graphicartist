#include "ShapeBuild.h"

#include "Curve.h"

#include <QLatin1String>

#include <limits>

using namespace Doc;

namespace ShapeBuild {

namespace {

/** The spec's own labels, not slugs. Unlike `Doc::connKindName` these names are
 *  never written to a file — they are matched against §7.12's control values,
 *  which is also what the row's radio members and drop-down entries are built
 *  from, so one spelling serves the lookup and the hint. */
template<typename T, int N>
QString nameOf(const std::pair<const char *, T> (&table)[N], T v)
{
    for (const auto &e : table) {
        if (e.second == v)
            return QString::fromLatin1(e.first);
    }
    return QString::fromLatin1(table[0].first);
}

/** Matched on the leading word, so a spec that spells #2 "Separate shapes" and
 *  a build that spells it "Separate" both read. */
template<typename T, int N>
bool fromName(const std::pair<const char *, T> (&table)[N], const QString &name, T *out)
{
    for (const auto &e : table) {
        if (name.startsWith(QLatin1String(e.first), Qt::CaseInsensitive)) {
            *out = e.second;
            return true;
        }
    }
    return false;
}

const std::pair<const char *, Mode> kModes[] = {{"Add", Mode::Add},
                                                {"Subtract", Mode::Subtract}};

const std::pair<const char *, Result> kResults[] = {{"Single shape", Result::Single},
                                                    {"Separate shapes", Result::Separate}};

const std::pair<const char *, StyleFrom> kStyles[] = {
        {"Topmost", StyleFrom::Topmost},
        {"Bottom-most", StyleFrom::Bottommost},
        {"Current defaults", StyleFrom::CurrentDefaults}};

/** Half a document pixel — 1/192 inch. See `toCmds`. */
constexpr qreal kCleanTolerance = 0.5;

} // namespace

QString modeName(Mode m)
{
    return nameOf(kModes, m);
}

bool modeFromName(const QString &name, Mode *out)
{
    return fromName(kModes, name, out);
}

QString resultName(Result r)
{
    return nameOf(kResults, r);
}

bool resultFromName(const QString &name, Result *out)
{
    return fromName(kResults, name, out);
}

QString styleName(StyleFrom s)
{
    return nameOf(kStyles, s);
}

bool styleFromName(const QString &name, StyleFrom *out)
{
    return fromName(kStyles, name, out);
}

QPainterPath combine(const QPainterPath &bottom, const QPainterPath &top, Mode mode)
{
    return mode == Mode::Add ? bottom.united(top) : bottom.subtracted(top);
}

QVector<QPainterPath> regions(const QPainterPath &path)
{
    const QVector<Curve::Sub> subs = Curve::fromCmds(Curve::fromPainterPath(path));
    if (subs.size() < 2)
        return path.isEmpty() ? QVector<QPainterPath>() : QVector<QPainterPath>{path};

    QVector<QPainterPath> outlines;
    outlines.reserve(subs.size());
    for (const Curve::Sub &s : subs)
        outlines.push_back(Curve::toPainterPath({s}));

    // Each outline's immediate container: the *smallest* outline that encloses
    // it, so a hole attaches to its own ring rather than to the first shape
    // that happens to be drawn round both.
    QVector<int> owner(outlines.size(), -1);
    for (int i = 0; i < outlines.size(); ++i) {
        qreal smallest = std::numeric_limits<qreal>::max();
        for (int j = 0; j < outlines.size(); ++j) {
            if (i == j || !outlines.at(j).contains(outlines.at(i)))
                continue;
            const QRectF box = outlines.at(j).boundingRect();
            const qreal area = box.width() * box.height();
            if (area < smallest) {
                smallest = area;
                owner[i] = j;
            }
        }
    }

    // Every outline joins the region its *outermost* ancestor started, and the
    // region is filled even-odd. That is what makes an island inside a hole come
    // out right without a second rule for it: at depth 0 the fill is on, at 1
    // off, at 2 on again, which is exactly what the reader sees on the page.
    QVector<QPainterPath> out;
    QVector<int> rootOf(outlines.size(), -1);
    for (int i = 0; i < outlines.size(); ++i) {
        int root = i;
        for (int up = owner.at(i); up >= 0; up = owner.at(up))
            root = up;
        rootOf[i] = root;
    }
    for (int root = 0; root < outlines.size(); ++root) {
        if (rootOf.at(root) != root)
            continue;
        QPainterPath region;
        region.setFillRule(Qt::OddEvenFill);
        for (int i = 0; i < outlines.size(); ++i) {
            if (rootOf.at(i) == root)
                region.addPath(outlines.at(i));
        }
        if (!region.isEmpty())
            out.push_back(region);
    }
    return out;
}

QVector<Doc::PathCmd> toCmds(const QPainterPath &path, bool clean)
{
    const QVector<PathCmd> cmds = Curve::fromPainterPath(path);
    if (!clean)
        return cmds;
    return Curve::toCmds(Curve::simplify(Curve::fromCmds(cmds), kCleanTolerance));
}

} // namespace ShapeBuild
