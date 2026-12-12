#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QStringList>
#include <QTransform>

#include <functional>

// One imaging model, two spellings — docs/FORMATS.md §39.
//
// A PDF content stream and the page body of an EPS describe the same thing in
// the same way: a postfix stream of numbers and operators over a graphics
// state, building paths and painting them. They differ in **spelling** and in
// almost nothing else —
//
//     PDF          m      l      c        re        f      S      q       Q
//     PostScript   moveto lineto curveto  (none)    fill   stroke gsave   grestore
//
// — so this is one interpreter with two operator tables, rather than two
// readers that would drift apart. Cairo makes the point for us: the EPS it
// writes defines PDF's spellings as PostScript procedures in its prolog and
// then writes the page in PDF's vocabulary (§39.4).
//
// What comes out is `Doc::Node`s with geometry in **document pixels** and an
// identity transform: a painted path is a path, and nothing here is a picture
// of one. What cannot come out — text, images, shadings, patterns — is
// **counted by kind** rather than approximated, so the caller can decide what
// to do about a page that has some (PDF places it instead; EPS says so).
namespace PageStream {

/** Which spelling the bytes are written in. */
enum class Spelling { Pdf, PostScript };

/** What the stream asked for that a path-and-paint reader cannot carry.
 *
 *  By kind and not as a count, because the kinds are not interchangeable: a
 *  page whose only shortfall is one image is a different decision from a page
 *  that is entirely text, and `Pdf::read` makes that decision per page. */
struct Refusals
{
    bool text = false;    // BT…ET, Tj, TJ, show — glyphs, which need the font
    bool image = false;   // Do on an image XObject, BI…EI, PostScript `image`
    bool shading = false; // sh, shfill — a gradient with no node to put it on
    bool pattern = false; // a /Pattern colour space, a tiling pattern
    bool softMask = false;// /SMask — a mask we have no node field for
    /** A named operator this reader does not have, or an EPS procedure whose
     *  body it could not recognise (§39.4). */
    bool unknown = false;

    bool any() const { return text || image || shading || pattern || softMask || unknown; }
};

/** Resolving the names a stream mentions. A PDF supplies these out of the
 *  page's `/Resources`; an EPS has no resource dictionary and supplies none,
 *  which is why both are optional rather than two interpreters. */
struct Lookup
{
    /** `/name gs` — an ExtGState's fill and stroke alpha (`/ca`, `/CA`) and
     *  whether it carries a soft mask. False for a name that resolves to
     *  nothing, which is a warning and not a guess. */
    std::function<bool(const QByteArray &name, qreal *fillAlpha, qreal *strokeAlpha,
                       bool *softMask)>
            extGState;

    /** `/name Do` — a **Form** XObject's content stream and its `/Matrix`, so
     *  a form is interpreted in place rather than refused. @a isImage comes
     *  back true for an image XObject, which has no geometry to read and is
     *  counted as one. False for a name that resolves to nothing. */
    std::function<bool(const QByteArray &name, QByteArray *content, QTransform *matrix,
                       bool *isImage)>
            xObject;

    /** An EPS prolog's `/name { … } def` aliases, from `readDefinitions`: the
     *  operator each name stands for, or an empty value for one whose body was
     *  not recognised. Checked **before** the spelling's own table, because a
     *  file that redefines `m` means its own definition and not ours. Empty
     *  for a PDF, which has no prolog. */
    QMap<QByteArray, QByteArray> definitions;
};

struct Result
{
    QVector<Doc::Node> nodes;
    Refusals refused;
};

/** Interpret @a bytes and return a node per painted path.
 *
 *  @a base maps the stream's own space onto document pixels and carries the
 *  y-flip: PDF and PostScript both measure up from the bottom left, and a
 *  document pixel measures down from the top left (FORMATS §1).
 *
 *  @a warnings names every refusal once. Nothing is approximated silently and
 *  nothing is dropped silently — that is the rule every other reader and
 *  writer in this tree follows. */
Result run(const QByteArray &bytes, Spelling spelling, const QTransform &base,
           const Lookup &lookup, QStringList *warnings);

/** Exposed for the tests: an EPS prolog's `/name { … } def` definitions,
 *  resolved to the operators this reader knows.
 *
 *  The value is the operator the name stands for, or an **empty** byte array
 *  for a definition whose body could not be recognised — which makes the name
 *  refused where it is used rather than guessed at (§39.4).
 *
 *  A body this reader cannot run but can *read* resolves to the operator whose
 *  refusal it earns: cairo's `/Tj { show … }` comes back as `Tj`, so a page
 *  that draws text is told it lost text and a page that merely has the
 *  procedure defined above it is told nothing. Nothing here warns — a
 *  definition is not a shortfall until something uses it. */
QMap<QByteArray, QByteArray> readDefinitions(const QByteArray &prolog);

} // namespace PageStream
