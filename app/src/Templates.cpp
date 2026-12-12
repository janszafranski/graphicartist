#include "Templates.h"

#include "doc/Anim.h"
#include "doc/Doc.h"
#include "doc/Shapes.h"
#include "doc/TextLayout.h"
#include "geom/Geom.h"
#include "io/Jai.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include <functional>

using namespace Doc;

namespace Templates {
namespace {

/** A page of @a w × @a h in @a unit, with @a margin all round in the same
 *  unit. Every built-in starts here, so the margins of a sample are in the
 *  unit it is specified in rather than in document pixels nobody chose. */
Document pageOf(qreal w, qreal h, Geom::Unit unit, qreal margin)
{
    Document d = Document::blank();
    d.units = unit;
    Page &p = d.pages[0];
    p.width = Geom::fromUnit(w, unit);
    p.height = Geom::fromUnit(h, unit);
    const qreal m = Geom::fromUnit(margin, unit);
    p.margins = {m, m, m, m};
    return d;
}

void guide(Document *d, bool vertical, qreal at)
{
    Guide g;
    g.id = d->takeId();
    g.vertical = vertical;
    g.at = at;
    d->pages[0].guides.push_back(g);
}

/** The four edges of the margin box as guides. A margin is drawn and does not
 *  snap; a guide snaps. A sample whose safe area you cannot snap to is a
 *  sample that has told you where the safe area is and then left you to
 *  eyeball it. */
void guideTheMargins(Document *d)
{
    const Page &p = d->pages[0];
    guide(d, true, p.margins.left);
    guide(d, true, p.width - p.margins.right);
    guide(d, false, p.margins.top);
    guide(d, false, p.height - p.margins.bottom);
}

Node textAt(Document *d, const QString &text, QRectF frame, qreal pt, const QColor &colour)
{
    CharFmt f;
    f.family = TextLayout::defaultFamily();
    f.size = pt;
    Node n;
    n.id = d->takeId();
    n.type = NodeType::Text;
    n.name = text;
    n.text = TextBody::of(text, f);
    n.text.flow = TextBody::Frame;
    n.t = Geom::translate(frame.left(), frame.top());
    n.w = frame.width();
    n.h = frame.height();
    n.fill = Paint::solid(colour);
    n.stroke.paint = Paint::none();
    return n;
}

Node boxAt(Document *d, const QString &name, const QRectF &box, const QColor &line)
{
    Node n = Shapes::make(QStringLiteral("square"), box);
    n.id = d->takeId();
    n.name = name;
    n.fill = Paint::none();
    n.stroke.paint = Paint::solid(line);
    n.stroke.width = 1;
    return n;
}

const QColor kInk(0x1b, 0x20, 0x26);
const QColor kFaint(0x8a, 0x93, 0x9e);

// ------------------------------------------------------------- built-ins ---

Document businessCard()
{
    // 85 × 55 mm is the ISO 7810 ID-1 card every European printer quotes, and
    // 4mm is the bleed-safe inset they all ask for.
    Document d = pageOf(85, 55, Geom::Unit::Mm, 4);
    d.title = QStringLiteral("Business card");
    guideTheMargins(&d);
    const Page &p = d.pages[0];
    Layer &l = d.pages[0].layers[0];
    const qreal x = p.margins.left;
    const qreal w = p.width - p.margins.left - p.margins.right;
    l.children.push_back(textAt(&d, QStringLiteral("Your Name"),
                                QRectF(x, p.margins.top + Geom::fromUnit(6, Geom::Unit::Mm), w,
                                       Geom::fromUnit(9, Geom::Unit::Mm)),
                                16, kInk));
    l.children.push_back(textAt(&d, QStringLiteral("What you do"),
                                QRectF(x, p.margins.top + Geom::fromUnit(16, Geom::Unit::Mm), w,
                                       Geom::fromUnit(6, Geom::Unit::Mm)),
                                9, kFaint));
    return d;
}

Document posterA4()
{
    Document d = pageOf(210, 297, Geom::Unit::Mm, 15);
    d.title = QStringLiteral("A4 poster");
    guideTheMargins(&d);
    // And the optical centre of the top third, which is where a poster's
    // headline goes and is not something the margin guides can tell you.
    guide(&d, false, d.pages[0].height / 3);
    const Page &p = d.pages[0];
    Layer &l = d.pages[0].layers[0];
    const qreal x = p.margins.left;
    const qreal w = p.width - p.margins.left - p.margins.right;
    l.children.push_back(
            textAt(&d, QStringLiteral("Headline"),
                   QRectF(x, p.margins.top, w, Geom::fromUnit(30, Geom::Unit::Mm)), 48, kInk));
    l.children.push_back(textAt(&d, QStringLiteral("Everything else"),
                                QRectF(x, p.height / 3 + Geom::fromUnit(8, Geom::Unit::Mm), w,
                                       Geom::fromUnit(20, Geom::Unit::Mm)),
                                14, kInk));
    return d;
}

Document socialSquare()
{
    // Pixels, not millimetres: this one is never printed, and a page measured
    // in mm would report its own size in a unit nobody posting it uses.
    Document d = pageOf(1080, 1080, Geom::Unit::Px, 96);
    d.title = QStringLiteral("Social square");
    guideTheMargins(&d);
    guide(&d, true, d.pages[0].width / 2);
    guide(&d, false, d.pages[0].height / 2);
    return d;
}

Document storyboardSix()
{
    Document d = pageOf(297, 210, Geom::Unit::Mm, 12);
    d.title = QStringLiteral("Storyboard — six frames");
    const Page &p = d.pages[0];
    Layer &l = d.pages[0].layers[0];
    const qreal gap = Geom::fromUnit(6, Geom::Unit::Mm);
    const qreal left = p.margins.left;
    const qreal top = p.margins.top;
    const qreal across = (p.width - p.margins.left - p.margins.right - 2 * gap) / 3;
    const qreal down = (p.height - p.margins.top - p.margins.bottom - gap) / 2;
    // 16:9 inside each cell, with the caption line under it — a storyboard
    // whose frames are not the aspect ratio you are shooting is a storyboard
    // that lies about the framing.
    for (int row = 0; row < 2; ++row) {
        for (int col = 0; col < 3; ++col) {
            const qreal x = left + col * (across + gap);
            const qreal y = top + row * (down + gap);
            const qreal frameH = qMin(down * 0.72, across * 9 / 16);
            l.children.push_back(boxAt(&d, QStringLiteral("Frame %1").arg(row * 3 + col + 1),
                                       QRectF(x, y, across, frameH), kInk));
            l.children.push_back(textAt(&d, QStringLiteral("Shot %1").arg(row * 3 + col + 1),
                                        QRectF(x, y + frameH + gap / 2, across,
                                               Geom::fromUnit(5, Geom::Unit::Mm)),
                                        9, kFaint));
        }
    }
    for (int col = 1; col < 3; ++col)
        guide(&d, true, left + col * (across + gap) - gap / 2);
    guide(&d, false, top + down + gap / 2);
    return d;
}

// ------------------------------------------------- presentation layouts ---
// g. 169's "preset page layout": a page array of already created but empty
// slides, offered per aspect ratio. A slide is a camera over the drawing
// (FORMATS §21.6), so a layout is **a page big enough and a list of cameras**
// — there is no slide artwork to ship, and the greyed-out rectangles the guide
// tells you to design inside are the camera chrome the canvas already draws.

/** @a across × @a down cameras of @a ratio, laid out with a gutter between
 *  them, numbered in reading order. The page is sized to hold the array with
 *  one gutter all round, so the whole presentation is visible when the
 *  document opens. */
Document slideArray(const QString &name, const QString &ratio, int across, int down)
{
    // 960 across a slide at 96dpi: a 16:9 slide is then 960 × 540, which is a
    // round number of pixels in both directions at both ratios we offer.
    const qreal slideW = 960;
    const qreal slideH = qRound(slideW / Anim::ratioValue(ratio));
    const qreal gutter = qRound(slideW / 12.0);

    Document d = Document::blank();
    d.units = Geom::Unit::Px;
    d.mode = Mode::Presentation;
    d.slideRatio = ratio;
    d.title = name;
    Page &p = d.pages[0];
    p.width = across * slideW + (across + 1) * gutter;
    p.height = down * slideH + (down + 1) * gutter;
    p.margins = {gutter, gutter, gutter, gutter};

    for (int row = 0; row < down; ++row) {
        for (int col = 0; col < across; ++col) {
            Slide s;
            s.id = d.takeId();
            s.name = QStringLiteral("Slide %1").arg(row * across + col + 1);
            s.page = p.id;
            s.camera = QRectF(gutter + col * (slideW + gutter), gutter + row * (slideH + gutter),
                              slideW, slideH);
            // Pan + Zoom between slides of one size is a pan, and it is the
            // transition the mode exists for; the first slide's own transition
            // is never played, so it costs nothing to set it the same.
            s.transition = QStringLiteral("Pan + Zoom");
            s.transitionMs = 1000;
            s.holdMs = 3000;
            s.reveal = QStringLiteral("All at once");
            d.slides.push_back(s);
        }
    }
    // The gutters as guides: a slide's own edge is drawn by the camera chrome,
    // and what you cannot see without a guide is where the next one begins.
    for (int col = 1; col < across; ++col)
        guide(&d, true, gutter + col * (slideW + gutter) - gutter / 2);
    for (int row = 1; row < down; ++row)
        guide(&d, false, gutter + row * (slideH + gutter) - gutter / 2);
    return d;
}

/** The three array shapes, at one ratio. Named for what the camera does rather
 *  than for the grid — "pans across" is what the audience sees. */
struct Layout
{
    const char *shape; // what the entry is called, after the ratio
    const char *note;
    int across;
    int down;
};

const QVector<Layout> &layouts()
{
    static const QVector<Layout> kLayouts = {
            {"three across", "three slides, the camera pans left to right", 3, 1},
            {"four down", "four slides, the camera pans down the page", 1, 4},
            {"six in a grid", "six slides, three across and two down", 3, 2},
    };
    return kLayouts;
}

} // namespace

QString directory()
{
    const QString dir = qEnvironmentVariable("GRAPHICARTIST_CONFIG_DIR");
    if (!dir.isEmpty())
        return QDir(dir).filePath(QStringLiteral("templates"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath(QStringLiteral("templates"));
}

const QVector<Entry> &builtIns()
{
    static const QVector<Entry> kBuiltIns = [] {
        QVector<Entry> out = {
            {QStringLiteral("Business card"), QStringLiteral("85 × 55 mm, safe area guided"),
             {}, {}},
            {QStringLiteral("A4 poster"), QStringLiteral("210 × 297 mm, headline third"), {}, {}},
            {QStringLiteral("Social square"), QStringLiteral("1080 × 1080 px, centred"), {}, {}},
            {QStringLiteral("Storyboard — six frames"),
             QStringLiteral("A4 landscape, 16:9 cells"), {}, {}},
        };
        // g. 169's layouts, per ratio. Generated from one table rather than
        // written out six times: the only difference between a 16:9 layout and
        // its 4:3 twin is the camera's shape, and two hand-written lists is how
        // they come to disagree about everything else.
        for (const QString &ratio : {QStringLiteral("16:9"), QStringLiteral("4:3")}) {
            for (const Layout &l : layouts()) {
                out.push_back({QStringLiteral("Presentation %1 — %2")
                                       .arg(ratio, QString::fromUtf8(l.shape)),
                               QString::fromUtf8(l.note), {},
                               QStringLiteral("Presentations · %1").arg(ratio)});
            }
        }
        return out;
    }();
    return kBuiltIns;
}

QVector<Entry> all(const QString &dir)
{
    QVector<Entry> out = builtIns();
    const QFileInfoList files = QDir(dir).entryInfoList(
            {QStringLiteral("*.jai")}, QDir::Files | QDir::Readable, QDir::Name);
    for (const QFileInfo &f : files) {
        out.push_back({f.completeBaseName(), QStringLiteral("Your own template"),
                       f.absoluteFilePath(), QStringLiteral("Your templates")});
    }
    return out;
}

bool document(const Entry &e, Document *out, QString *error)
{
    if (!out)
        return false;
    if (e.isBuiltIn()) {
        // Matched on the name the Assistant showed, so a built-in that is
        // renamed in one place and not the other fails here rather than
        // silently handing back a blank page.
        static const QVector<std::function<Document()>> kMakers = [] {
            QVector<std::function<Document()>> made = {&businessCard, &posterA4, &socialSquare,
                                                       &storyboardSix};
            // In the same order builtIns() lists them, and from the same table,
            // so the two cannot drift apart.
            for (const QString &ratio : {QStringLiteral("16:9"), QStringLiteral("4:3")}) {
                for (const Layout &l : layouts()) {
                    const QString name = QStringLiteral("Presentation %1 — %2")
                                                 .arg(ratio, QString::fromUtf8(l.shape));
                    made.push_back([name, ratio, l] {
                        return slideArray(name, ratio, l.across, l.down);
                    });
                }
            }
            return made;
        }();
        for (int i = 0; i < builtIns().size(); ++i) {
            if (builtIns().at(i).name == e.name) {
                *out = kMakers.at(i)();
                return true;
            }
        }
        if (error)
            *error = QStringLiteral("no built-in template called \"%1\"").arg(e.name);
        return false;
    }

    QVector<int> selection;
    if (!Jai::load(e.file, out, &selection, error))
        return false;
    // A template hands back a *document*, never a path and never a selection:
    // the window must not adopt the template's file, or the first Ctrl+S
    // overwrites the template with the drawing made from it.
    out->title = e.name;
    return true;
}

QString stemFor(const QString &name, const QString &fallback)
{
    // An apostrophe is kept: "Jan's sheet" is a legal file name on every
    // platform this ships on and is what a person actually types. A slash or a
    // colon is not, and becomes a space rather than a refusal at the prompt —
    // the name is the label, and a label that has to be a file name is a label
    // with the file system's rules leaking into it.
    static const QRegularExpression illegal(QStringLiteral("[^\\w '.()+-]+"));
    QString base = name.trimmed();
    base.replace(illegal, QStringLiteral(" "));
    base = base.simplified();
    return base.isEmpty() ? fallback : base;
}

QString fileNameFor(const QString &name)
{
    return stemFor(name, QStringLiteral("template")) + QStringLiteral(".jai");
}

QString save(const QString &name, const Document &d, const QString &dir, QString *error)
{
    if (!QDir().mkpath(dir)) {
        if (error)
            *error = QStringLiteral("cannot create %1").arg(dir);
        return {};
    }
    const QString path = QDir(dir).filePath(fileNameFor(name));
    Document copy = d;
    copy.title = name.trimmed();
    // No selection: a template that arrives with three objects already picked
    // is a template whose next keystroke edits them.
    if (!Jai::save(path, copy, {}, error))
        return {};
    return path;
}

} // namespace Templates
