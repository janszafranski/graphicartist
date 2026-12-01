#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVector>

// An animated GIF writer: docs/FORMATS.md §21.7.
//
// Ours, because Qt's GIF handler reads and does not write. GIF89a, one global
// palette, LZW, a NETSCAPE 2.0 loop block.
//
// Three things it has to get right, each of which has a test: the delays are
// centiseconds and the rounding error is carried rather than dropped; the
// palette is exact whenever the frames have 256 colours or fewer; and each
// frame is its own LZW stream with its own clear and end codes.
namespace Gif {

struct Frame
{
    QImage image;
    int ms = 100;
};

/** Encode @a frames, which must all be the same size. @a loop writes the
 *  NETSCAPE loop block; false plays once. Empty on failure, with @a error set.
 *
 *  Transparency is not written: a GIF's transparency is one palette index, and
 *  a drawing exported against a white page has no use for it. The frames
 *  arrive composited. */
QByteArray encode(const QVector<Frame> &frames, bool loop, QString *error = nullptr);

/** The delays that will be written, in centiseconds — what the rounding
 *  carry actually produced. Exposed so a test can assert the total length of
 *  the animation rather than eyeballing it. */
QVector<int> delays(const QVector<Frame> &frames);

} // namespace Gif
