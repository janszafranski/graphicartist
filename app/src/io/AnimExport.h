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

} // namespace AnimExport
