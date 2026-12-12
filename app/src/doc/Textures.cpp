#include "Textures.h"

#include <QSet>
#include <QtMath>

#include <cmath>
#include <functional>
#include <iterator>

using namespace Doc;

namespace Textures {

namespace {

// --------------------------------------------------------------- the paint ---

/** A field to read grain, veining or speckle out of.
 *
 *  `Doc::Plasma` is the noise function this application has, and these
 *  generators use it rather than carrying a second one: it is periodic in both
 *  directions, so every texture below tiles without a seam by construction
 *  instead of by being drawn carefully, and it is deterministic from its seed,
 *  so the same entry is the same bytes every time this runs. */
Plasma field(quint32 seed, int octaves, qreal roughness, bool ridged = false)
{
    Plasma f;
    f.seed = seed;
    f.octaves = octaves;
    f.roughness = roughness;
    f.ridged = ridged;
    return f;
}

QRgb mix(const QColor &a, const QColor &b, qreal t)
{
    const qreal k = qBound(0.0, t, 1.0);
    const auto lerp = [k](int x, int y) { return qRound(x + (y - x) * k); };
    return qRgba(lerp(a.red(), b.red()), lerp(a.green(), b.green()), lerp(a.blue(), b.blue()),
                 lerp(a.alpha(), b.alpha()));
}

/** One texture, pixel by pixel, in **non**-premultiplied ARGB32 — a hole in the
 *  mesh below is a transparent pixel and premultiplying it would throw its
 *  colour away before the PNG writer saw it.
 *
 *  @a px is handed the pixel's *centre* in 0–1, so the field is sampled
 *  symmetrically and the first and last row of the tile are not the same
 *  lattice row twice. */
QImage render(int side, const std::function<QRgb(qreal, qreal)> &px)
{
    QImage img(side, side, QImage::Format_ARGB32);
    for (int y = 0; y < side; ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        const qreal v = (y + 0.5) / side;
        for (int x = 0; x < side; ++x)
            line[x] = px((x + 0.5) / side, v);
    }
    return img;
}

// ------------------------------------------------------------- the weaves ---

/** A plain weave of @a threads warp and weft across the tile: 1 on the crown
 *  of the thread that is on top, 0 where it dives under its neighbour.
 *
 *  Periodic because `threads` divides the tile exactly, which is the only
 *  constraint every entry below has to respect. */
qreal weave(qreal u, qreal v, int threads)
{
    const qreal cu = u * threads;
    const qreal cv = v * threads;
    const int x = int(std::floor(cu));
    const int y = int(std::floor(cv));
    // The thread on top alternates like a chequerboard — that *is* a plain
    // weave — and the one on top is lit across its own width.
    const bool warpOver = ((x + y) & 1) == 0;
    const qreal across = warpOver ? cu - x : cv - y;
    const qreal crown = std::cos((across - 0.5) * M_PI);
    // The weft sits a little lower than the warp, which is what stops a plain
    // weave reading as a chequerboard of two identical greys.
    return qBound(0.0, crown * (warpOver ? 1.0 : 0.82), 1.0);
}

/** A 3-end twill: the float steps one thread sideways per pick, which is the
 *  diagonal everybody recognises in denim. 1 on a warp float, 0 on a weft one.
 *  Periodic while @a threads is a multiple of three. */
qreal twill(qreal u, qreal v, int threads)
{
    return 0.5 + 0.5 * std::cos((u + v) * threads * 2.0 * M_PI / 3.0);
}

/** A staggered lattice of @a cells dents across the tile, lit from the top
 *  left: above 0.5 on a dent's lit flank, below it on the shadowed one, 0.5 on
 *  the flat between them.
 *
 *  The stagger offsets alternate rows by half a cell, so `cells` has to be even
 *  for the lattice — and therefore the tile — to stay periodic. */
qreal dents(qreal u, qreal v, int cells, qreal *depthOut = nullptr)
{
    const qreal cv = v * cells;
    const int row = int(std::floor(cv));
    const qreal cu = u * cells + ((row & 1) ? 0.5 : 0.0);
    const qreal du = cu - std::floor(cu) - 0.5;
    const qreal dv = cv - row - 0.5;
    const qreal depth = qBound(0.0, 1.0 - std::hypot(du, dv) * 2.0, 1.0);
    if (depthOut)
        *depthOut = depth;
    return qBound(0.0, 0.5 + 0.9 * depth * (-du - dv) / M_SQRT2, 1.0);
}

// ---------------------------------------------------------- the generators ---
//
// Twelve, three to each of the four families. Each is one lambda over the two
// helpers above and `Doc::Plasma::at`, and each respects the one rule that
// makes it a tile: everything periodic in u and v across the unit square.

QImage laidPaper(int side)
{
    const QColor light(0xf8, 0xf4, 0xe9);
    const QColor shade(0xdf, 0xd8, 0xc3);
    const Plasma tooth = field(0x1a2b3c4du, 5, 0.55);
    return render(side, [&](qreal u, qreal v) {
        // What a sheet of laid paper is: twenty-four laid wires across the
        // mould and a chain wire every eighth of it.
        const qreal laid = 0.5 + 0.5 * std::cos(v * 2 * M_PI * 24);
        const qreal chain = 0.5 + 0.5 * std::cos(u * 2 * M_PI * 8);
        return mix(light, shade, 0.26 * laid + 0.14 * chain + 0.42 * tooth.at(u, v));
    });
}

QImage cartridge(int side)
{
    const QColor light(0xfd, 0xfc, 0xf7);
    const QColor shade(0xe3, 0xdf, 0xd4);
    const Plasma tooth = field(0x2b3c4d5eu, 6, 0.62);
    return render(side, [&](qreal u, qreal v) {
        return mix(light, shade, tooth.at(u, v) * 0.92);
    });
}

QImage kraft(int side)
{
    const QColor light(0xcb, 0xa7, 0x74);
    const QColor shade(0xa3, 0x7b, 0x48);
    const QColor fleck(0x6d, 0x4e, 0x2a);
    const Plasma pulp = field(0x3c4d5e6fu, 4, 0.58);
    const Plasma flecks = field(0x4d5e6f70u, 7, 0.70);
    return render(side, [&](qreal u, qreal v) {
        const qreal f = flecks.at(u, v);
        // The flecks of unbleached fibre, which are what tells kraft from brown
        // paper: a threshold on the finest octave rather than a second noise.
        if (f > 0.88)
            return mix(shade, fleck, (f - 0.88) / 0.12);
        return mix(light, shade, pulp.at(u, v));
    });
}

QImage canvasWeave(int side)
{
    const QColor crown(0xeb, 0xe3, 0xcf);
    const QColor trough(0xb6, 0xaa, 0x8d);
    const Plasma grain = field(0x5e6f7081u, 5, 0.6);
    return render(side, [&](qreal u, qreal v) {
        return mix(trough, crown, weave(u, v, 16) * 0.86 + grain.at(u, v) * 0.18);
    });
}

QImage linen(int side)
{
    const QColor crown(0xf1, 0xee, 0xe4);
    const QColor trough(0xc3, 0xbd, 0xaa);
    const Plasma slub = field(0x6f708192u, 4, 0.52);
    return render(side, [&](qreal u, qreal v) {
        // Finer than canvas and unevenly spun — the slub is what linen has and
        // cotton duck has not.
        return mix(trough, crown, weave(u, v, 28) * 0.78 + slub.at(u, v) * 0.26);
    });
}

QImage denim(int side)
{
    const QColor warp(0x2d, 0x4b, 0x75);
    const QColor weft(0xd9, 0xd8, 0xcc);
    const Plasma wear = field(0x708192a3u, 5, 0.6);
    return render(side, [&](qreal u, qreal v) {
        // Indigo warp over undyed weft, which is why denim is blue on one face
        // and pale on the other.
        const qreal t = twill(u, v, 24) * 0.7 + 0.15 + wear.at(u, v) * 0.2;
        return mix(warp, weft, t);
    });
}

QImage granite(int side)
{
    const QColor pale(0xc3, 0xbe, 0xb6);
    const QColor mid(0x8d, 0x87, 0x7e);
    const QColor dark(0x33, 0x32, 0x30);
    const QColor quartz(0xe8, 0xe4, 0xdc);
    const Plasma blotch = field(0x8192a3b4u, 3, 0.5);
    const Plasma mineral = field(0x92a3b4c5u, 7, 0.74);
    return render(side, [&](qreal u, qreal v) {
        const qreal s = mineral.at(u, v);
        // Three minerals, not a gradient: the dark flecks and the quartz are
        // thresholds on the finest octave, over a slow blotch of feldspar.
        if (s > 0.76)
            return mix(mid, dark, (s - 0.76) / 0.24);
        if (s < 0.22)
            return mix(pale, quartz, (0.22 - s) / 0.22);
        return mix(pale, mid, blotch.at(u, v));
    });
}

QImage marble(int side)
{
    const QColor stone(0xf3, 0xf1, 0xed);
    const QColor vein(0x5c, 0x66, 0x6d);
    const Plasma drift = field(0xa3b4c5d6u, 3, 0.5);
    const Plasma veins = field(0xb4c5d6e7u, 5, 0.58, /*ridged=*/true);
    return render(side, [&](qreal u, qreal v) {
        // The veining is the ridged field *warped by another field*, which is
        // what bends a vein instead of leaving it running straight. Safe
        // because the warp is itself periodic, so the sum still is.
        const qreal w = (drift.at(u, v) - 0.5) * 0.35;
        const qreal t = veins.at(u + w, v - w);
        return mix(stone, vein, std::pow(t, 3.0));
    });
}

QImage slate(int side)
{
    const QColor light(0x50, 0x58, 0x5f);
    const QColor dark(0x25, 0x2a, 0x2f);
    const Plasma beds = field(0xc5d6e7f8u, 4, 0.6);
    return render(side, [&](qreal u, qreal v) {
        // Read at three times the rate down the tile, which flattens the field
        // into beds — slate is a rock with a grain, and an isotropic field
        // would have been stucco.
        const qreal cleavage = 0.5 + 0.5 * std::cos(v * 2 * M_PI * 6);
        return mix(light, dark, beds.at(u, v * 3) * 0.82 + cleavage * 0.18);
    });
}

QImage brushedSteel(int side)
{
    const QColor light(0xdc, 0xdf, 0xe3);
    const QColor dark(0x79, 0x80, 0x88);
    const Plasma coarse = field(0xd6e7f809u, 3, 0.5);
    const Plasma fine = field(0xe7f8091au, 6, 0.66);
    const Plasma dust = field(0xf8091a2bu, 7, 0.7);
    return render(side, [&](qreal u, qreal v) {
        // The streaks run *along* the tile, so the field is read as a function
        // of v alone: a brushed finish is one-dimensional, and a field that
        // varied across the brush as well would be a casting.
        const qreal streak = 0.62 * coarse.at(0.0, v) + 0.38 * fine.at(0.0, v);
        return mix(light, dark, streak * 0.9 + (dust.at(u, v) - 0.5) * 0.12);
    });
}

QImage hammered(int side)
{
    const QColor light(0xcf, 0xcb, 0xc2);
    const QColor dark(0x6c, 0x69, 0x62);
    const Plasma patina = field(0x091a2b3cu, 5, 0.6);
    return render(side, [&](qreal u, qreal v) {
        return mix(dark, light, dents(u, v, 8) * 0.88 + patina.at(u, v) * 0.14);
    });
}

QImage perforated(int side)
{
    const QColor plate(0xb4, 0xb8, 0xbd);
    const QColor rim(0x5e, 0x63, 0x69);
    return render(side, [&](qreal u, qreal v) {
        qreal depth = 0;
        const qreal lit = dents(u, v, 8, &depth);
        // Past the rim there is no metal at all. A hole that was merely dark
        // would stop being a hole the moment something was put behind it, and
        // the fill's whole job here is to let that something through.
        if (depth > 0.62)
            return qRgba(0, 0, 0, 0);
        if (depth > 0.44)
            return mix(rim, plate, (0.62 - depth) / 0.18 * lit);
        return mix(plate, rim, 0.25 - lit * 0.2);
    });
}

using Gen = QImage (*)(int);

struct Entry
{
    const char *name;
    const char *category;
    int side;
    Gen gen;
};

const Entry kEntries[] = {
        {"Laid Paper", "Paper", 128, &laidPaper},
        {"Cartridge", "Paper", 128, &cartridge},
        {"Kraft", "Paper", 128, &kraft},
        {"Canvas", "Fabric", 128, &canvasWeave},
        {"Linen", "Fabric", 128, &linen},
        {"Denim", "Fabric", 128, &denim},
        {"Granite", "Stone", 128, &granite},
        {"Marble", "Stone", 128, &marble},
        {"Slate", "Stone", 128, &slate},
        {"Brushed Steel", "Metal", 128, &brushedSteel},
        {"Hammered", "Metal", 128, &hammered},
        {"Perforated", "Metal", 128, &perforated},
};

QVector<Bitmap> makeLibrary()
{
    QVector<Bitmap> v;
    v.reserve(int(std::size(kEntries)));
    for (const Entry &e : kEntries) {
        Bitmap b;
        b.name = QString::fromUtf8(e.name);
        b.category = QString::fromUtf8(e.category);
        b.pixelSize = QSize(e.side, e.side);
        v.push_back(b);
    }
    return v;
}

// ------------------------------------------------------------ the plasmas ---

Paint plasmaDef(const char *name, const char *category, quint32 seed, int octaves,
                qreal roughness, bool ridged, qreal tile, const QVector<Stop> &ramp)
{
    Plasma f = field(seed, octaves, roughness, ridged);
    f.name = QString::fromUtf8(name);
    f.category = QString::fromUtf8(category);
    f.tile = QSizeF(tile, tile);
    Paint p = Paint::plasma(f, ramp.first().colour, ramp.last().colour);
    p.stops = ramp;
    p.colour = ramp.first().colour;
    return p;
}

Stop stop(qreal at, QRgb rgb, qreal alpha = 1.0)
{
    return Stop{at, QColor::fromRgb(rgb), alpha};
}

QVector<Paint> makePlasmaLibrary()
{
    QVector<Paint> v;

    // --- Cloud: slow fields with soft falloff, which is what a cloud is.
    v << plasmaDef("Cumulus", "Cloud", 0x51a9c3u, 5, 0.52, false, 220,
                   {stop(0.0, 0x4f86c6), stop(0.55, 0xbcd6ef), stop(1.0, 0xffffff)});
    v << plasmaDef("Overcast", "Cloud", 0x51a9c4u, 4, 0.62, false, 260,
                   {stop(0.0, 0x5b6470), stop(1.0, 0xd3d8de)});
    v << plasmaDef("Nebula", "Cloud", 0x51a9c5u, 6, 0.58, false, 300,
                   {stop(0.0, 0x120b2a), stop(0.45, 0x5b2a8c), stop(0.8, 0xc8569b),
                    stop(1.0, 0xffe9c2)});

    // --- Fire: short ramps with the bright end crowded into the top of the
    // field, so most of the fill is dark and the hot part is a minority.
    v << plasmaDef("Ember", "Fire", 0xf14e00u, 5, 0.60, false, 180,
                   {stop(0.0, 0x1b0a05), stop(0.6, 0x8c2708), stop(0.85, 0xe8711a),
                    stop(1.0, 0xffdf8a)});
    v << plasmaDef("Lava", "Fire", 0xf14e01u, 4, 0.68, true, 200,
                   {stop(0.0, 0x2a0d06), stop(0.5, 0xc23c08), stop(1.0, 0xffe17a)});
    v << plasmaDef("Sunset", "Fire", 0xf14e02u, 3, 0.55, false, 320,
                   {stop(0.0, 0x3c1a4b), stop(0.5, 0xd4572f), stop(1.0, 0xffc96b)});

    // --- Ice: ridged fields, which is what makes frost crystalline rather
    // than cloudy — the same switch marble uses for veining.
    v << plasmaDef("Frost", "Ice", 0x9ad3f0u, 6, 0.55, true, 160,
                   {stop(0.0, 0xdff1fb), stop(0.7, 0x8fc3e8), stop(1.0, 0x2f6f9e)});
    v << plasmaDef("Glacier", "Ice", 0x9ad3f1u, 4, 0.5, false, 240,
                   {stop(0.0, 0x1d5f7a), stop(0.55, 0x74b8cf), stop(1.0, 0xeaf7fb)});
    v << plasmaDef("Aurora", "Ice", 0x9ad3f2u, 5, 0.65, true, 280,
                   {stop(0.0, 0x05121f), stop(0.4, 0x1f8f74), stop(0.75, 0x7fe3b0),
                    stop(1.0, 0xcdb8ff)});

    // --- Spectrum: the ramp carries the whole character, so the fields are
    // plain and the stops are not.
    v << plasmaDef("Opal", "Spectrum", 0x0bada550u, 5, 0.55, false, 200,
                   {stop(0.0, 0xf6f2ff), stop(0.3, 0x9fd8e8), stop(0.55, 0xc8f0b4),
                    stop(0.8, 0xffd9a8), stop(1.0, 0xe6b9f0)});
    v << plasmaDef("Oil Slick", "Spectrum", 0x0bada551u, 6, 0.62, true, 170,
                   {stop(0.0, 0x101421), stop(0.25, 0x1f6f8c), stop(0.5, 0x7a4fa8),
                    stop(0.75, 0xc24a6a), stop(1.0, 0xe8c45a)});
    v << plasmaDef("Prism", "Spectrum", 0x0bada552u, 3, 0.5, false, 300,
                   {stop(0.0, 0xe2473c), stop(0.2, 0xe9a13b), stop(0.4, 0x3fae5a),
                    stop(0.6, 0x3f8ef0), stop(0.8, 0x7a4fa8), stop(1.0, 0xe2473c)});

    return v;
}

} // namespace

// ------------------------------------------------------------------ bitmap ---

const QVector<Bitmap> &builtIn()
{
    static const QVector<Bitmap> library = makeLibrary();
    return library;
}

QString defaultName()
{
    return QStringLiteral("Laid Paper");
}

QImage pixels(const QString &name)
{
    for (const Entry &e : kEntries) {
        if (name == QLatin1String(e.name))
            return e.gen(e.side);
    }
    return QImage();
}

QStringList categories()
{
    return {QStringLiteral("Document"), QStringLiteral("Paper"), QStringLiteral("Fabric"),
            QStringLiteral("Stone"), QStringLiteral("Metal")};
}

QVector<Bitmap> forCategory(const Document &d, const QString &category)
{
    if (category == QLatin1String("Document"))
        return inDocument(d);
    QVector<Bitmap> out;
    for (const Bitmap &b : builtIn()) {
        if (b.category == category)
            out.push_back(b);
    }
    return out;
}

const Bitmap *byName(const QVector<Bitmap> &all, const QString &name)
{
    for (const Bitmap &b : all) {
        if (b.name == name)
            return &b;
    }
    return nullptr;
}

QVector<Bitmap> inDocument(const Document &d)
{
    QVector<Bitmap> out;
    QSet<QString> seen;
    const auto note = [&out, &seen](const Bitmap &b) {
        if (b.asset.isEmpty() || seen.contains(b.asset))
            return;
        seen.insert(b.asset);
        Bitmap mine = b;
        mine.category = QStringLiteral("Document");
        // The knobs are the *object's* and have no business in a gallery cell.
        mine.scale = 1.0;
        mine.rotation = 0;
        out.push_back(mine);
    };
    // My Bitmaps first: a fill somebody *made* is the one they came looking
    // for, and unlike the two sources below it is in the gallery whether or
    // not anything in the drawing is wearing it yet (§34.3).
    for (const Bitmap &b : d.bitmaps)
        note(b);
    // Then bitmap fills in the drawing, because a fill already on the page is
    // the next thing somebody most often wants a second copy of.
    const auto fill = [&note](const Paint &p) {
        if (p.isBitmap())
            note(p.bmp);
    };
    std::function<void(const QVector<Node> &)> walk;
    QVector<const Node *> pictures;
    walk = [&](const QVector<Node> &nodes) {
        for (const Node &n : nodes) {
            fill(n.fill);
            fill(n.stroke.paint);
            if (n.type == NodeType::Picture && !n.pic.asset.isEmpty())
                pictures.push_back(&n);
            walk(n.children);
        }
    };
    for (const QVector<Page> *list : {&d.pages, &d.masters}) {
        for (const Page &p : *list) {
            for (const Layer &l : p.layers)
                walk(l.children);
        }
    }
    // Then every embedded picture's own pixels, which is the point of
    // referencing an asset by key rather than carrying it (§13.13): a
    // photograph already on the page becomes a fill with no second decode and
    // no second copy of the bytes.
    for (const Node *n : pictures) {
        Bitmap b;
        b.name = n->name.isEmpty() ? QStringLiteral("Picture") : n->name;
        b.asset = n->pic.asset;
        b.pixelSize = n->pic.pixelSize.isEmpty() ? QSize(128, 128) : n->pic.pixelSize;
        b.dpi = n->pic.dpi;
        note(b);
    }
    return out;
}

QImage pixelsFor(const Document &d, const Bitmap &b)
{
    if (const QImage img = b.image(&d); !img.isNull())
        return img;
    return pixels(b.name);
}

Paint paintFor(const Bitmap &b)
{
    return Paint::bitmap(b, QColor(0x9a, 0x9a, 0x9a));
}

// ------------------------------------------------------------------ plasma ---

const QVector<Paint> &builtInPlasmas()
{
    static const QVector<Paint> library = makePlasmaLibrary();
    return library;
}

QString defaultPlasmaName()
{
    return QStringLiteral("Cumulus");
}

QStringList plasmaCategories()
{
    return {QStringLiteral("Document"), QStringLiteral("Cloud"), QStringLiteral("Fire"),
            QStringLiteral("Ice"), QStringLiteral("Spectrum")};
}

QVector<Paint> plasmasForCategory(const Document &d, const QString &category)
{
    if (category == QLatin1String("Document"))
        return plasmasInDocument(d);
    QVector<Paint> out;
    for (const Paint &p : builtInPlasmas()) {
        if (p.plas.category == category)
            out.push_back(p);
    }
    return out;
}

const Paint *plasmaByName(const QString &name)
{
    for (const Paint &p : builtInPlasmas()) {
        if (p.plas.name == name)
            return &p;
    }
    return nullptr;
}

QVector<Paint> plasmasInDocument(const Document &d)
{
    QVector<Paint> out;
    const auto note = [&out](const Paint &p) {
        if (!p.isPlasma())
            return;
        for (const Paint &seen : out) {
            if (seen.plas.seed == p.plas.seed && seen.stops == p.stops)
                return;
        }
        Paint mine = p;
        mine.plas.scale = 1.0; // the object's knob, not the gallery's
        out.push_back(mine);
    };
    std::function<void(const QVector<Node> &)> walk;
    walk = [&](const QVector<Node> &nodes) {
        for (const Node &n : nodes) {
            note(n.fill);
            note(n.stroke.paint);
            walk(n.children);
        }
    };
    for (const QVector<Page> *list : {&d.pages, &d.masters}) {
        for (const Page &p : *list) {
            for (const Layer &l : p.layers)
                walk(l.children);
        }
    }
    return out;
}

Paint plasmaSwatch(const Paint &p, int side)
{
    Paint out = p;
    const qreal longest = qMax(out.plas.tile.width(), out.plas.tile.height());
    if (longest > 0.01 && side > 0) {
        // One repeat to the cell. A plasma is a field and not a motif, so a
        // cell showing a crop of one at document scale would show a flat
        // colour — which is the one thing a plasma is not.
        out.plas.scale = qBound(0.01, side / longest, 10.0);
    }
    return out;
}

} // namespace Textures
