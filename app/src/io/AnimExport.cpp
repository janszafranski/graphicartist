#include "AnimExport.h"

#include "doc/Anim.h"
#include "geom/Geom.h"
#include "io/Gif.h"
#include "render/Scene.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QSaveFile>
#include <QtMath>

namespace AnimExport {
namespace {

using namespace Doc;

QImage blank(QSize size, bool transparent)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(transparent ? Qt::transparent : QColor(Qt::white));
    return img;
}

/** One page, through the same scene walk as the canvas. @a hidden are node ids
 *  the reveal is holding back. */
QImage renderPage(const Document &d, const Page &page, QSize size, const QRectF &window,
                  const Options &o, const QVector<int> &hidden = {})
{
    QImage img = blank(size, o.transparent);
    Page shown = page;
    if (!hidden.isEmpty()) {
        for (Layer &l : shown.layers) {
            for (Node &n : l.children) {
                if (hidden.contains(n.id))
                    n.visible = false;
            }
        }
    }

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const qreal kx = window.width() > 0 ? size.width() / window.width() : 1.0;
    const qreal ky = window.height() > 0 ? size.height() / window.height() : 1.0;
    const QTransform base =
            Geom::mul(Geom::scale(kx, ky), Geom::translate(-window.x(), -window.y()));
    Scene::paintPage(&p, d, shown, base);
    p.end();
    return img;
}

const Page *pageById(const Document &d, int id)
{
    for (const Page &p : d.pages) {
        if (p.id == id)
            return &p;
    }
    return d.pages.isEmpty() ? nullptr : &d.pages.first();
}

QString stem(const QString &path)
{
    const QFileInfo info(path);
    QString base = info.completeBaseName();
    // A path the user typed as "walk-0001.png" should produce walk-0001,
    // walk-0002 … rather than walk-0001-0001.
    static const QString digits = QStringLiteral("0123456789");
    while (base.size() > 1 && digits.contains(base.back()))
        base.chop(1);
    while (base.endsWith(QLatin1Char('-')) || base.endsWith(QLatin1Char('_')))
        base.chop(1);
    if (base.isEmpty())
        base = QStringLiteral("frame");
    return info.absolutePath() + QLatin1Char('/') + base;
}

bool writeBytes(const QString &path, const QByteArray &bytes, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        *error = QStringLiteral("could not open %1: %2").arg(path, f.errorString());
        return false;
    }
    f.write(bytes);
    if (!f.commit()) {
        *error = QStringLiteral("could not write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}

} // namespace

Rendered render(const Document &d, const Options &o)
{
    Rendered out;
    const qreal scale = qBound(0.05, o.scale, 8.0);

    if (d.mode == Mode::Presentation) {
        if (d.slides.isEmpty()) {
            out.warnings << QStringLiteral("no slides to export");
            return out;
        }
        // Every frame is the first slide's camera size: a GIF, a sheet and a
        // video all have one canvas.
        const QRectF first = d.slides.first().camera;
        const QSize size(qMax(1, qRound(first.width() * scale)),
                         qMax(1, qRound(first.height() * scale)));
        for (const Anim::Still &still : Anim::presentationStills(d, o.fps)) {
            const Page *page = pageById(d, still.shot.page);
            if (!page)
                continue;
            const Slide &slide = d.slides.at(qBound(0, still.shot.slide, d.slides.size() - 1));
            const QVector<int> hidden = Anim::revealHidden(d, slide, still.shot.revealStep);
            out.images.push_back(renderPage(d, *page, size, still.shot.camera, o, hidden));
            out.ms.push_back(still.ms);
        }
        return out;
    }

    if (d.pages.isEmpty())
        return out;

    const Page &first = d.pages.first();
    const QSize size(qMax(1, qRound(first.width * scale)), qMax(1, qRound(first.height * scale)));
    for (const Page &p : d.pages) {
        if (qAbs(p.width - first.width) > 0.5 || qAbs(p.height - first.height) > 0.5) {
            out.warnings << QStringLiteral(
                    "frames are not all the same size; every frame is exported at %1 × %2")
                                 .arg(size.width())
                                 .arg(size.height());
            break;
        }
    }

    if (d.mode == Mode::Keyframe && d.pages.size() > 1) {
        // Sample each segment, so the tweening is in the file rather than only
        // on the screen. The last keyframe is one frame of its own duration.
        const int step = qMax(10, 1000 / qMax(1, o.fps));
        for (int i = 0; i < d.pages.size(); ++i) {
            const int span = qBound(10, d.pages.at(i).duration, 60000);
            if (i == d.pages.size() - 1) {
                out.images.push_back(
                        renderPage(d, d.pages.at(i), size, d.pages.at(i).rect(), o));
                out.ms.push_back(span);
                break;
            }
            for (int at = 0; at < span; at += step) {
                const qreal u = qreal(at) / span;
                out.images.push_back(renderPage(d, Anim::tween(d, i, u), size,
                                                d.pages.at(i).rect(), o));
                out.ms.push_back(qMin(step, span - at));
            }
        }
        return out;
    }

    for (const Page &p : d.pages) {
        out.images.push_back(renderPage(d, p, size, p.rect(), o));
        out.ms.push_back(qBound(10, p.duration, 60000));
    }
    return out;
}

Result gif(const QString &path, const Document &d, const Options &o)
{
    Result r;
    const Rendered frames = render(d, o);
    r.warnings = frames.warnings;
    if (frames.images.isEmpty()) {
        r.error = QStringLiteral("there is nothing to export: the document has no frames");
        return r;
    }

    QVector<Gif::Frame> gifFrames;
    gifFrames.reserve(frames.images.size());
    for (int i = 0; i < frames.images.size(); ++i)
        gifFrames.push_back({frames.images.at(i), frames.ms.at(i)});

    QString error;
    const QByteArray bytes = Gif::encode(gifFrames, o.loop && d.anim.loop, &error);
    if (bytes.isEmpty()) {
        r.error = error;
        return r;
    }
    if (!writeBytes(path, bytes, &r.error))
        return r;

    r.ok = true;
    r.frames = frames.images.size();
    r.frameSize = frames.images.first().size();
    r.files << path;
    return r;
}

Result sequence(const QString &path, const Document &d, const Options &o)
{
    Result r;
    const Rendered frames = render(d, o);
    r.warnings = frames.warnings;
    if (frames.images.isEmpty()) {
        r.error = QStringLiteral("there is nothing to export: the document has no frames");
        return r;
    }

    const QString base = stem(path);
    const int width = qMax(4, QString::number(frames.images.size()).size());
    for (int i = 0; i < frames.images.size(); ++i) {
        const QString name = QStringLiteral("%1-%2.png")
                                     .arg(base, QString::number(i + 1).rightJustified(width,
                                                                                      QLatin1Char('0')));
        if (!frames.images.at(i).save(name)) {
            r.error = QStringLiteral("could not write %1").arg(name);
            return r;
        }
        r.files << name;
    }
    r.ok = true;
    r.frames = frames.images.size();
    r.frameSize = frames.images.first().size();
    return r;
}

Result spriteSheet(const QString &path, const Document &d, const Options &o)
{
    Result r;
    const Rendered frames = render(d, o);
    r.warnings = frames.warnings;
    if (frames.images.isEmpty()) {
        r.error = QStringLiteral("there is nothing to export: the document has no frames");
        return r;
    }

    const int count = frames.images.size();
    const QSize cell = frames.images.first().size();
    int columns = o.columns > 0 ? o.columns : qCeil(qSqrt(qreal(count)));
    columns = qBound(1, columns, count);
    const int rows = (count + columns - 1) / columns;
    if (qint64(columns) * cell.width() > 32767 || qint64(rows) * cell.height() > 32767) {
        r.error = QStringLiteral("that sheet would be %1 × %2 — pick fewer columns or a smaller "
                                 "scale")
                          .arg(columns * cell.width())
                          .arg(rows * cell.height());
        return r;
    }

    QImage sheet = blank(QSize(columns * cell.width(), rows * cell.height()), o.transparent);
    QJsonArray entries;
    {
        QPainter p(&sheet);
        for (int i = 0; i < count; ++i) {
            const int cx = (i % columns) * cell.width();
            const int cy = (i / columns) * cell.height();
            p.drawImage(cx, cy, frames.images.at(i));
            entries.append(QJsonObject{{QStringLiteral("frame"), i + 1},
                                       {QStringLiteral("x"), cx},
                                       {QStringLiteral("y"), cy},
                                       {QStringLiteral("w"), cell.width()},
                                       {QStringLiteral("h"), cell.height()},
                                       {QStringLiteral("ms"), frames.ms.at(i)}});
        }
    }
    if (!sheet.save(path)) {
        r.error = QStringLiteral("could not write %1").arg(path);
        return r;
    }

    // The sidecar is the half that makes a sheet usable: the grid alone does
    // not say how long a frame is held for.
    QJsonObject meta;
    meta.insert(QStringLiteral("image"), QFileInfo(path).fileName());
    meta.insert(QStringLiteral("frames"), count);
    meta.insert(QStringLiteral("columns"), columns);
    meta.insert(QStringLiteral("rows"), rows);
    meta.insert(QStringLiteral("frameWidth"), cell.width());
    meta.insert(QStringLiteral("frameHeight"), cell.height());
    meta.insert(QStringLiteral("loop"), o.loop && d.anim.loop);
    meta.insert(QStringLiteral("sequence"), entries);

    const QString json = QFileInfo(path).absolutePath() + QLatin1Char('/')
            + QFileInfo(path).completeBaseName() + QStringLiteral(".json");
    if (!writeBytes(json, QJsonDocument(meta).toJson(QJsonDocument::Indented), &r.error))
        return r;

    r.ok = true;
    r.frames = count;
    r.frameSize = cell;
    r.files << path << json;
    return r;
}

} // namespace AnimExport
