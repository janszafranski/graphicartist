#include "AnimExport.h"

#include "doc/Anim.h"
#include "geom/Geom.h"
#include "io/Gif.h"
#include "render/Scene.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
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
        for (int i = 0; i < d.pages.size(); ++i) {
            const int span = qBound(10, d.pages.at(i).duration, 60000);
            if (i == d.pages.size() - 1) {
                out.images.push_back(
                        renderPage(d, d.pages.at(i), size, d.pages.at(i).rect(), o));
                out.ms.push_back(span);
                break;
            }
            // The sample grid comes from Anim, because it is not just the fps:
            // a per-object key has to be one of the times sampled or the pose
            // it was set for is in the preview and not in the file.
            const QVector<int> times = Anim::sampleTimes(d, i, o.fps);
            for (int k = 0; k < times.size(); ++k) {
                const int at = times.at(k);
                const qreal u = qreal(at) / span;
                out.images.push_back(renderPage(d, Anim::tween(d, i, u), size,
                                                d.pages.at(i).rect(), o));
                out.ms.push_back((k + 1 < times.size() ? times.at(k + 1) : span) - at);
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

// ------------------------------------------------------------------ video ---

const QVector<VideoPreset> &videoPresets()
{
    // Two containers, each at two qualities. Both codecs are the free ones a
    // browser plays without a plug-in, which is what an animation exported to
    // be shared is for. CRF rather than a bitrate: the frames here are flat
    // vector artwork, and a bitrate chosen for one drawing is wrong for the
    // next one.
    static const QVector<VideoPreset> presets = {
            {QStringLiteral("MP4 — H.264, high quality"), QStringLiteral("mp4"),
             QStringLiteral("libx264"),
             {QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"),
              QStringLiteral("medium"), QStringLiteral("-crf"), QStringLiteral("18"),
              QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
              QStringLiteral("-movflags"), QStringLiteral("+faststart")}},
            {QStringLiteral("MP4 — H.264, smaller file"), QStringLiteral("mp4"),
             QStringLiteral("libx264"),
             {QStringLiteral("-c:v"), QStringLiteral("libx264"), QStringLiteral("-preset"),
              QStringLiteral("medium"), QStringLiteral("-crf"), QStringLiteral("28"),
              QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
              QStringLiteral("-movflags"), QStringLiteral("+faststart")}},
            {QStringLiteral("WebM — VP9, high quality"), QStringLiteral("webm"),
             QStringLiteral("libvpx-vp9"),
             {QStringLiteral("-c:v"), QStringLiteral("libvpx-vp9"), QStringLiteral("-crf"),
              QStringLiteral("24"), QStringLiteral("-b:v"), QStringLiteral("0"),
              QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")}},
            {QStringLiteral("WebM — VP9, smaller file"), QStringLiteral("webm"),
             QStringLiteral("libvpx-vp9"),
             {QStringLiteral("-c:v"), QStringLiteral("libvpx-vp9"), QStringLiteral("-crf"),
              QStringLiteral("36"), QStringLiteral("-b:v"), QStringLiteral("0"),
              QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p")}},
    };
    return presets;
}

const VideoPreset &videoPreset(const QString &name)
{
    const QVector<VideoPreset> &all = videoPresets();
    for (const VideoPreset &p : all) {
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return p;
    }
    return all.first();
}

QString encoder()
{
    // Named first, because a bundle and a test both have to be able to say
    // which encoder they mean — and a test that silently used whatever was on
    // the PATH would pass or fail for reasons that are not ours.
    const QString named = qEnvironmentVariable("GRAPHICARTIST_FFMPEG");
    if (!named.isEmpty())
        return QFileInfo(named).isExecutable() ? named : QString();

    const QString beside = QCoreApplication::applicationDirPath() + QStringLiteral("/ffmpeg");
    if (QFileInfo(beside).isExecutable())
        return beside;
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

QVector<int> videoGrid(const QVector<int> &ms, int fps)
{
    QVector<int> out;
    const int rate = qBound(1, fps, 120);
    // The clock is in output frames and is kept as an exact rational — elapsed
    // milliseconds against the frame period — so the error from one frame's
    // rounding is spent by the next one rather than accumulating.
    qint64 elapsed = 0;
    for (int i = 0; i < ms.size(); ++i) {
        elapsed += qMax(0, ms.at(i));
        // How many output frames should have been emitted by now.
        const qint64 want = (elapsed * rate + 500) / 1000;
        while (out.size() < want)
            out.push_back(i);
    }
    // An animation shorter than one output frame is still one frame of video.
    if (out.isEmpty() && !ms.isEmpty())
        out.push_back(0);
    return out;
}

Result video(const QString &path, const Document &d, const Options &o)
{
    Result r;
    const QString tool = encoder();
    if (tool.isEmpty()) {
        r.error = QStringLiteral(
                "video export needs ffmpeg, and this build cannot find one. Install ffmpeg, or "
                "set GRAPHICARTIST_FFMPEG to it, or export an Image Sequence and encode that.");
        return r;
    }

    const Rendered frames = render(d, o);
    r.warnings = frames.warnings;
    if (frames.images.isEmpty()) {
        r.error = QStringLiteral("there is nothing to export: the document has no frames");
        return r;
    }

    const VideoPreset &preset = videoPreset(o.preset);
    if (!path.endsWith(QLatin1Char('.') + preset.suffix, Qt::CaseInsensitive)) {
        r.warnings << QStringLiteral("%1 writes a .%2 file; \"%3\" keeps the name you gave it")
                              .arg(preset.name, preset.suffix, QFileInfo(path).fileName());
    }

    QTemporaryDir dir;
    if (!dir.isValid()) {
        r.error = QStringLiteral("could not make a working directory for the frames");
        return r;
    }

    // One PNG per *rendered* frame, and a concat list that holds each of them
    // for one output frame as many times as the grid says. A frame held for two
    // seconds is one file and fifty list entries rather than fifty copies of
    // the same picture.
    for (int i = 0; i < frames.images.size(); ++i) {
        const QString name = dir.filePath(QStringLiteral("f%1.png")
                                                  .arg(i + 1, 6, 10, QLatin1Char('0')));
        if (!frames.images.at(i).save(name)) {
            r.error = QStringLiteral("could not write a frame to %1").arg(name);
            return r;
        }
    }

    const int fps = qBound(1, o.fps, 120);
    const QVector<int> grid = videoGrid(frames.ms, fps);
    QByteArray list = QByteArrayLiteral("ffconcat version 1.0\n");
    const auto entry = [&](int which) {
        return QStringLiteral("f%1.png").arg(which + 1, 6, 10, QLatin1Char('0')).toUtf8();
    };
    for (int which : grid) {
        list += "file '" + entry(which) + "'\n";
        list += QStringLiteral("duration %1\n").arg(1.0 / fps, 0, 'f', 6).toUtf8();
    }
    // The concat demuxer gives the last entry no duration of its own unless the
    // file is named once more. Without this the video is one frame short.
    if (!grid.isEmpty())
        list += "file '" + entry(grid.last()) + "'\n";
    if (!writeBytes(dir.filePath(QStringLiteral("frames.txt")), list, &r.error))
        return r;

    const QSize size = frames.images.first().size();
    QStringList args{QStringLiteral("-nostdin"), QStringLiteral("-y"),
                     QStringLiteral("-f"),       QStringLiteral("concat"),
                     QStringLiteral("-safe"),    QStringLiteral("0"),
                     QStringLiteral("-i"),       QStringLiteral("frames.txt")};
    args << preset.args;
    // H.264 and VP9 both want even dimensions in 4:2:0, and a page is whatever
    // size the drawing is. Cropping the odd row would silently lose a pixel of
    // artwork, so the frame is padded to the next even size instead.
    if (size.width() % 2 || size.height() % 2) {
        args << QStringLiteral("-vf")
             << QStringLiteral("pad=%1:%2:0:0:white")
                        .arg(size.width() + size.width() % 2)
                        .arg(size.height() + size.height() % 2);
        r.warnings << QStringLiteral("%1 × %2 is not an even size; the video is padded to %3 × %4")
                              .arg(size.width())
                              .arg(size.height())
                              .arg(size.width() + size.width() % 2)
                              .arg(size.height() + size.height() % 2);
    }
    args << QStringLiteral("-r") << QString::number(fps);
    args << QFileInfo(path).absoluteFilePath();

    QProcess ffmpeg;
    ffmpeg.setWorkingDirectory(dir.path());
    ffmpeg.setProcessChannelMode(QProcess::MergedChannels);
    ffmpeg.start(tool, args);
    if (!ffmpeg.waitForStarted(10000)) {
        r.error = QStringLiteral("%1 would not start: %2").arg(tool, ffmpeg.errorString());
        return r;
    }
    // Generous, and bounded: a long animation at a high quality is minutes of
    // encoding, and a hung encoder must not hang the application for ever.
    if (!ffmpeg.waitForFinished(600000)) {
        ffmpeg.kill();
        ffmpeg.waitForFinished(2000);
        r.error = QStringLiteral("%1 did not finish within ten minutes").arg(tool);
        return r;
    }
    if (ffmpeg.exitStatus() != QProcess::NormalExit || ffmpeg.exitCode() != 0) {
        // The encoder's own last words, not a summary of them: "unknown encoder
        // libvpx-vp9" and "permission denied" are different repairs.
        const QStringList said = QString::fromLocal8Bit(ffmpeg.readAll())
                                         .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        r.error = QStringLiteral("%1 failed: %2")
                          .arg(QFileInfo(tool).fileName(),
                               said.isEmpty() ? QStringLiteral("no output")
                                              : said.last().trimmed());
        return r;
    }
    if (!QFileInfo::exists(path)) {
        r.error = QStringLiteral("%1 reported success and wrote no file").arg(tool);
        return r;
    }

    r.ok = true;
    r.frames = grid.size();
    r.frameSize = size;
    r.files << path;
    return r;
}

} // namespace AnimExport
