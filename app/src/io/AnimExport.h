#pragma once

#include "doc/Doc.h"

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

// File ▸ Export ▸ for an animation: docs/FORMATS.md §21.7.
//
// Every frame is rendered by Scene::paintPage, the same walk as the screen, so
// an exported frame is what the canvas showed (FORMATS §9).
namespace AnimExport {

struct Options
{
    qreal scale = 1.0;      // 1 = the page at 96dpi
    bool loop = true;       // the GIF's NETSCAPE block
    int fps = 25;           // how a presentation's motion is sampled
    int columns = 0;        // sprite sheet; 0 picks a near-square grid
    bool transparent = false;
    /** Which of videoPresets() a video is encoded with. Empty is the first. */
    QString preset;
};

struct Result
{
    bool ok = false;
    QString error;
    int frames = 0;
    QSize frameSize;
    QStringList files;    // everything written, in order
    QStringList warnings; // e.g. frames of differing sizes
};

/** The frames an animation exports to, already rendered. Stopframe and
 *  Keyframe render the pages — a keyframe document samples each segment at
 *  @a fps so the tweening is in the file rather than only on screen.
 *  Presentation renders Anim::presentationStills through the camera. */
struct Rendered
{
    QVector<QImage> images;
    QVector<int> ms;
    QStringList warnings;
};
Rendered render(const Doc::Document &d, const Options &o);

/** Animated GIF. */
Result gif(const QString &path, const Doc::Document &d, const Options &o);

/** One PNG per frame: `name-0001.png`, zero-padded to the frame count. @a path
 *  names the first file or the stem; its suffix is replaced. */
Result sequence(const QString &path, const Doc::Document &d, const Options &o);

/** One PNG grid plus a `.json` sidecar giving each frame's rect and duration. */
Result spriteSheet(const QString &path, const Doc::Document &d, const Options &o);

// ------------------------------------------------------------------ video ---
// FORMATS §21.12. The frames are ours and the container is ffmpeg's: we render,
// lay the frames on a constant frame-rate grid and hand that to the encoder.

/** One of the Export Video dialog's presets: a container, a codec and a
 *  quality, named as one thing because picking them separately is three ways
 *  to ask for a file nothing will play. */
struct VideoPreset
{
    QString name;
    QString suffix;     // "mp4" / "webm"
    QString codec;      // the encoder's own name for it
    QStringList args;   // everything after -i, except the output path
};

/** The presets, in the order the dialog lists them. The first is the default. */
const QVector<VideoPreset> &videoPresets();

/** @a name's preset, or the first when @a name is empty or unknown — the same
 *  rule the easing presets follow, and for the same reason. */
const VideoPreset &videoPreset(const QString &name);

/** Where the encoder is, or an empty string when this build cannot find one.
 *
 *  `GRAPHICARTIST_FFMPEG` first, so a bundle and a test can both name the one
 *  they mean; then `ffmpeg` beside our own binary, which is what a bundled
 *  build ships; then the PATH. Empty is not an error here — it is the answer
 *  the Video… dialog reports instead of writing a file that is not a video. */
QString encoder();

/** @a ms laid on a constant @a fps grid: one entry per output frame, each the
 *  index of the rendered frame it shows.
 *
 *  A frame's duration is rarely a whole number of output frames — a 25ms frame
 *  at 25fps is 0.625 of one — so the error is **carried into the next frame**,
 *  exactly as the GIF's centisecond delays are (FORMATS §21.7). Without that a
 *  ten-frame animation of 25ms frames comes out a quarter of its length. */
QVector<int> videoGrid(const QVector<int> &ms, int fps);

/** Video, through `encoder()`. The container and codec come from @a o's preset
 *  and the file is written where @a path says.
 *
 *  Fails with a plain error — and writes nothing — when there is no encoder,
 *  which is the whole point: a build with no encoder says so rather than
 *  leaving a file that is not what its suffix claims. */
Result video(const QString &path, const Doc::Document &d, const Options &o);

} // namespace AnimExport
