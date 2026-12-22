#include "HowTo.h"

namespace HowTo {

namespace {

struct Recipe
{
    const char *id;
    const char *group;
    const char *title;
    /** A UI-SPEC §3 menu path, or "" for a recipe about a tool. Checked
     *  against the real menu by the suite, so a path that stops existing
     *  fails the build rather than greying a button nobody looks at. */
    const char *action;
    const char *keywords;
    /** Up to five steps; a null ends the list. */
    const char *steps[5];
};

const Recipe kTopics[] = {
    // --- Starting out ---
    {"start-from-template", "Starting out", "Start a drawing from a template",
     "File ▸ Start Screen…", "template start new drawing page size assistant",
     {"Open the Start Screen from the File menu.",
      "The middle column is templates — four of ours, then any you have saved; "
      "the left column is eleven blank page sizes.",
      "Dismissing it leaves a usable blank page, and nothing is written to disk "
      "until you save with Ctrl+S.",
      nullptr}},
    {"open-drawplus", "Starting out", "Open a DrawPlus drawing",
     "File ▸ Open…", "dpp dpa dpx drawplus serif open import x3 x8",
     {"File ▸ Open, and choose the `.dpp`, `.dpa` or `.dpx`.",
      "The Serif file is only ever read, never written back to; what opens is a "
      "new, unsaved drawing of ours.",
      "Anything DrawPlus carried that this application has no model for is "
      "listed when the import finishes, rather than dropped quietly.",
      nullptr}},
    {"drawing-scale", "Starting out", "Draw to a real-world scale",
     "Tools ▸ Drawing Scale…", "scale plan metric ratio architectural real world",
     {"Tools ▸ Drawing Scale, and tick Scale Drawing.",
      "Set the proportion: Page Distance is how much paper, Ruler Distance is "
      "how much of the thing you are drawing.",
      "The rulers, the status bar readout and the Dimension tool then all "
      "measure in the world's units; the artwork itself does not move.",
      nullptr}},
    {"restore-session", "Starting out", "Pick up where you left off",
     "File ▸ Restore Last Session", "session reopen restore last crash recover",
     {"File ▸ Restore Last Session reopens the drawings that were open when the "
      "application last closed.",
      "Asking for it is asking for it — the preference below is only about what "
      "happens without being asked.",
      "Tools ▸ Options ▸ Units can make it the default, instead of the Start "
      "Screen.",
      nullptr}},

    // --- Lines and shapes ---
    {"draw-a-curve", "Lines and shapes", "Draw a smooth curve", "",
     "pencil pen bspline curve line freehand smoothness node",
     {"Press P for the line tools, and pick Pencil to draw freehand or Pen to "
      "place nodes one at a time.",
      "With the Pen, a click plants a corner and a drag pulls a curve out of "
      "it; click the first node again to close the shape.",
      "Smoothness on the context toolbar decides how hard a freehand stroke is "
      "tidied up — set it before you draw, not after.",
      nullptr}},
    {"reshape-an-object", "Lines and shapes", "Reshape something you have drawn",
     "Format ▸ Convert to Curves", "node edit handles reshape curves convert quickshape",
     {"A Smart Shape or a text object has no nodes until it is one: "
      "Format ▸ Convert to Curves, or Ctrl+Shift+Q.",
      "Press N for the Node tool and drag a node, or drag the segment between "
      "two of them.",
      "The context toolbar's node types — sharp, smooth, symmetric — decide "
      "what the handles do to the neighbouring segments.",
      nullptr}},
    {"smart-shape", "Lines and shapes", "Use a Smart Shape and adjust it", "",
     "quickshape smart shape star spiral arrow heart handle parameter",
     {"Press Q and choose one of the fourteen shapes from the flyout.",
      "Drag on the page to place it; hold Shift to keep it square.",
      "The sliders on the context toolbar are that shape's own parameters, and "
      "so are the handles on the shape — dragging either moves both.",
      "It stays a Smart Shape, and adjustable, until you convert it to curves.",
      nullptr}},
    {"weld-and-cut", "Lines and shapes", "Weld and cut shapes by painting over them", "",
     "shape builder weld cut region overlap boolean paint",
     {"Draw two outlines so they cross, and press U for Shape Builder.",
      "Drag across two of the regions the crossing made and they weld into "
      "one.",
      "Click a single region and it is cut away from the rest.",
      nullptr}},
    {"join-shapes", "Lines and shapes", "Combine two shapes into one",
     "Arrange ▸ Join ▸ Add", "join add subtract intersect exclude divide boolean combine",
     {"Select both objects — the order matters for Subtract, where the first "
      "one selected is the one kept.",
      "Arrange ▸ Join, then Add, Subtract, Intersect, Exclude or Divide.",
      "Arrange ▸ Combine is the other one: it keeps both outlines as one "
      "object, with the overlap as a hole, and Split undoes that.",
      nullptr}},
    {"contour", "Lines and shapes", "Put a border round an object",
     "Tools ▸ Create Contour…", "contour outline inset outset border offset",
     {"Select the object and open Tools ▸ Create Contour.",
      "A positive step grows the outline outwards, a negative one shrinks it "
      "inwards; the count is how many rings you get.",
      "The result is curves, so it can be node-edited like anything else.",
      nullptr}},
    {"roughen", "Lines and shapes", "Make a clean outline look hand-drawn",
     "Tools ▸ Roughen…", "roughen rough sketch hand drawn jitter random seed",
     {"Select the object and open Tools ▸ Roughen.",
      "Displacement is how far each point moves off the outline; Detail is how "
      "often.",
      "The same seed always gives the same result, which is why the dialog "
      "shows it — change it for a different roughening of the same strength.",
      nullptr}},

    // --- Colour and fill ---
    {"fill-an-object", "Colour and fill", "Fill an object with a colour",
     "Format ▸ Fill…", "fill colour paint swatch solid none",
     {"The Colour panel's overlapping pair of swatches is line and fill; click "
      "one to bring it to the front, and whatever you pick next goes there.",
      "A swatch dragged out of the Swatch panel and dropped on an object fills "
      "it without selecting it first.",
      "The None button on the pair gives it no fill at all, which is a hole you can "
      "see the page through rather than a white one.",
      nullptr}},
    {"gradient", "Colour and fill", "Run a gradient across an object",
     "Format ▸ Fill…", "gradient linear radial elliptical conical mesh ramp stop",
     {"With the object selected, pick a gradient from the Swatch panel's "
      "Gradient category.",
      "Press G for the Fill tool and drag across the object — that drag is the "
      "gradient's direction and length.",
      "Click a stop on the on-canvas ramp to select it, then set its colour in "
      "the Colour panel.",
      nullptr}},
    {"transparency", "Colour and fill", "Fade an object out",
     "Format ▸ Transparency…", "transparency opacity fade mask alpha see through",
     {"The Colour panel's Opacity slider fades the whole object evenly.",
      "For a fade *across* it, use the Transparency panel: pick a ramp from "
      "the gallery, then aim it with the Transparency tool (G, second member).",
      "The Bitmap category masks with a texture's brightness instead of a "
      "ramp.",
      nullptr}},
    {"line-properties", "Colour and fill", "Change a line's weight and ends",
     "Format ▸ Line…", "line stroke width weight dash cap join arrowhead hairline",
     {"The Line panel holds all of it: style, width, caps, joins and the two "
      "arrowhead drops.",
      "Width takes the literal value Hairline as well as a number of points.",
      "Dash and Double have a second drop-down of their own variations, shown "
      "only while that style is chosen.",
      nullptr}},
    {"filter-effects", "Colour and fill", "Add a shadow, glow or bevel",
     "Format ▸ Filter Effects…", "effect shadow glow bevel emboss blur outline stack",
     {"Select the object and press Ctrl+Shift+F.",
      "Tick an effect to add it to the stack and its parameters appear beside "
      "it; the stack is in painting order and can be reordered.",
      "Nothing is baked in — untick the effect and the original object is "
      "back, with its nodes intact.",
      "The Styles panel is the same stack saved under a name, if you want the "
      "look again later.",
      nullptr}},

    // --- Brushes and paint ---
    {"paint-a-stroke", "Brushes and paint", "Paint with a brush", "",
     "brush stroke natural media paint spray bristle texture",
     {"Press B for the Brush tool, then pick a brush from the Brushes panel "
      "gallery.",
      "The Category drop-down narrows the library; Document lists only the "
      "brushes this drawing already uses.",
      "A brush stroke is still a curve — it has nodes, and the Line panel can "
      "change its width after the fact.",
      nullptr}},
    {"pressure", "Brushes and paint", "Make a stroke thicken as you press",
     "Tools ▸ Options…", "pressure tablet stylus profile taper width calibrate",
     {"The Pressure panel's Profile drop-down picks the curve a stroke "
      "follows; drag the points on the chart to change it.",
      "Save profile keeps your edit in the drawing, so the drawing carries the "
      "curve it was drawn with.",
      "For a real stylus, switch Tablet input on — and if the pen never seems "
      "to reach full width, calibrate its range on the Tablet page of "
      "Tools ▸ Options.",
      nullptr}},
    {"stencil", "Brushes and paint", "Paint through a stencil", "",
     "stencil mask card cut out airbrush lift",
     {"Pick a stencil from the Stencils panel — it lands on the page selected, "
      "so the next drag moves it over the artwork.",
      "Paint across it; only what went through the cut-out marks the page.",
      "Lift Stencil, under the stencil on the canvas, takes the card away and "
      "keeps the paint.",
      "Add from Selection turns any outline of yours into a stencil, kept in "
      "the drawing.",
      nullptr}},

    // --- Text ---
    {"artistic-text", "Text", "Put a line of display text on the page",
     "Insert ▸ Artistic Text", "artistic text headline title type font letter",
     {"Press T and choose Artistic Text, then click where it should start.",
      "Drag before typing to set the point size by eye instead of choosing a "
      "number.",
      "It is an object like any other — it scales, rotates and takes a "
      "gradient fill.",
      nullptr}},
    {"frame-text", "Text", "Flow a paragraph inside a frame",
     "Insert ▸ Frame Text", "frame text paragraph body column flow wrap gutter",
     {"Press T, choose Frame Text, and drag out the frame the text is to sit "
      "in.",
      "The frame holds the text; resizing it reflows the paragraph instead of "
      "stretching the letters.",
      "Artistic Text is for a headline, Frame Text for a paragraph — that is "
      "the whole difference.",
      nullptr}},
    {"format-text", "Text", "Change how the text looks",
     "Format ▸ Character…", "font size bold italic tracking kerning leading character",
     {"Select the characters, or the whole object with the Pointer.",
      "Format ▸ Character for the font, size and spacing; Format ▸ Paragraph "
      "for alignment, indents and the space between paragraphs.",
      "The context toolbar carries the same controls while a text tool is "
      "active, which is the quicker route mid-sentence.",
      nullptr}},

    // --- Pictures ---
    {"place-a-picture", "Pictures", "Put a photograph on the page",
     "Insert ▸ Picture…", "picture photo image place insert link embed scanner",
     {"Insert ▸ Picture, or Ctrl+Shift+I, or drag the file onto the page.",
      "The context toolbar's Linked / Embedded pair decides whether the "
      "pixels travel in the drawing or stay in the file on disk.",
      "A linked picture keeps the drawing small and breaks if the file moves; "
      "an embedded one cannot break.",
      nullptr}},
    {"cutout", "Pictures", "Take the background out of a photograph",
     "Tools ▸ Cutout…", "cutout background remove keep discard feather matte mask",
     {"Select the picture and open Tools ▸ Cutout.",
      "Brush over what to keep, then switch brushes and go over what to "
      "discard; Grow Tolerance decides how far each stroke spreads.",
      "Feather softens the edge, and Output Type chooses between an alpha mask "
      "and a real clip path.",
      "The file is untouched: the whole picture is still there and the cutout "
      "can be undone or redrawn.",
      nullptr}},
    {"photo-filters", "Pictures", "Correct or restyle a photograph",
     "Tools ▸ Photo Filters…", "photolab filter brightness contrast levels curves retouch red eye",
     {"Select the picture and open Tools ▸ Photo Filters.",
      "Pick a filter to put it in the Trial Zone, adjust it there, then Commit "
      "to add it to the stack.",
      "The stack can be reordered, and each entry switched off on its own — "
      "nothing is written into the pixels.",
      "The retouch tools in the left column — red-eye, spot repair, clone — "
      "paint on the picture rather than filtering it.",
      nullptr}},
    {"autotrace", "Pictures", "Turn a photograph into curves",
     "Tools ▸ AutoTrace ▸ Photo", "autotrace trace vector bitmap convert logo mono photo",
     {"Select the picture and choose Tools ▸ AutoTrace, then the profile that "
      "fits: B/W for line art, Logo for flat colour, Photo for everything "
      "else.",
      "Trace, then look at the preview before you accept it — the sliders are "
      "worth a second pass.",
      "Accept puts the curves on the page as a group, beside the original, so "
      "you can compare the two and delete the one you do not want.",
      nullptr}},
    {"edit-in-paintcanvas", "Pictures", "Paint on the drawing in PAINTcanvas",
     "Tools ▸ Edit in PAINTcanvas…", "paintcanvas paint export bitmap raster round trip",
     {"Tools ▸ Edit in PAINTcanvas writes the drawing out as a PNG under "
      "~/Pictures and opens PAINTcanvas on it.",
      "It is **one-way on purpose**: a vector drawing cannot re-absorb an "
      "edited bitmap, so nothing is watched and nothing comes back.",
      "If PAINTcanvas is not installed, this says which launcher installs it "
      "before anything is exported.",
      nullptr}},

    // --- Animation and presentation ---
    {"stopframe", "Animation and presentation", "Make a frame-by-frame animation",
     "File ▸ Mode ▸ Stopframe Animation", "stopframe animation frame onion skin gif cel",
     {"File ▸ Mode ▸ Stopframe Animation moves the Frames panel into the "
      "bottom dock; the artwork you already have is kept.",
      "Insert adds an empty frame and Clone copies the one you are on, which "
      "is how most frames start.",
      "Switch Onion Skinning on to see the frame before yours faintly behind "
      "the one you are drawing.",
      "Duration is per frame, in milliseconds, and the GIF export honours each "
      "one.",
      nullptr}},
    {"keyframe", "Animation and presentation", "Tween between keyframes",
     "File ▸ Mode ▸ Keyframe Animation", "keyframe tween inbetween storyboard easing envelope",
     {"File ▸ Mode ▸ Keyframe Animation puts the Storyboard, Easing and "
      "Actions panels in the bottom dock.",
      "Run Forward carries the selected objects into the next keyframe, which "
      "is what gives the tween something to move between.",
      "Tween is per object, so one thing can move while the rest of the scene "
      "holds still.",
      "The Easing panel's envelope shapes *how* each attribute changes — "
      "position, scale, rotation and colour each have their own.",
      nullptr}},
    {"presentation", "Animation and presentation", "Build a presentation",
     "File ▸ Mode ▸ Presentation", "presentation slide camera pan zoom transition reveal",
     {"File ▸ Mode ▸ Presentation puts the Slides panel in the bottom dock.",
      "A slide is a view of the one drawing, not a page of its own — lay the "
      "whole talk out on the canvas and aim slides at parts of it.",
      "Press K for the Presentation Camera and drag a rectangle over what the "
      "slide should show; the transition between two slides is the move "
      "between their rectangles.",
      "Edit Slide sets the hold, the transition and how the layers are "
      "revealed.",
      nullptr}},

    // --- Finishing ---
    {"export-picture", "Finishing", "Save the drawing as a picture",
     "File ▸ Export ▸ Picture…", "export png jpeg tiff picture dpi resolution area",
     {"File ▸ Export ▸ Picture, then pick the format and the resolution.",
      "The dialog reports the pixel size it is about to write before it writes "
      "it, which is the number worth checking.",
      "Selected area exports the Export Overlay rectangle instead of the whole "
      "page — put that rectangle where you want it first, from the standard "
      "toolbar's Overlays button.",
      nullptr}},
    {"export-gif", "Finishing", "Export an animation",
     "File ▸ Export ▸ Animated GIF…", "gif video mp4 webm sprite sheet image sequence export",
     {"File ▸ Export, then Animated GIF, Video, Image Sequence or Sprite "
      "Sheet.",
      "The frames are the ones in the bottom dock's strip, with their own "
      "durations; a GIF keeps them and a video lays them on a frame rate.",
      "Video needs ffmpeg — if it is not there, the dialog says so and names "
      "the three places it looked rather than writing a broken file.",
      nullptr}},
    {"publish-pdf", "Finishing", "Make a PDF someone can print",
     "File ▸ Publish PDF…", "pdf publish press print profile x1a x3 bleed marks",
     {"File ▸ Publish PDF, then choose the profile the printer asked for.",
      "The profile sets what it can: the colour space, the bleed and the "
      "printer's marks.",
      "What a profile cannot promise, the dialog says out loud rather than "
      "implying — read that line before sending the file off.",
      nullptr}},
    {"print", "Finishing", "Print it",
     "File ▸ Print…", "print paper sheet tile scale preview imposition",
     {"File ▸ Print/PDF Preview first: it shows exactly what will come out, "
      "sheet by sheet.",
      "Ctrl+P to print. Range ▸ Overlay Area prints the Print Overlay "
      "rectangle rather than the page.",
      "A page bigger than the paper is tiled rather than cropped, and the "
      "preview shows where the joins fall.",
      nullptr}},
    {"shortcuts", "Finishing", "Find a keyboard shortcut",
     "Help ▸ Keyboard Shortcuts…", "shortcut key keyboard accelerator binding list",
     {"Help ▸ Keyboard Shortcuts lists every one of them, by command.",
      "The tools have single-letter keys — V, N, R, H, Z, P, Q, U, E, G, I, B, "
      "T, M, S, C, F, K — which is the set worth learning first.",
      "F4 folds the Studio dock down to its rail and back, which is the "
      "fastest way to get the whole width of the window for the drawing.",
      nullptr}},
};

const Recipe *recipeFor(const QString &id)
{
    for (const Recipe &recipe : kTopics) {
        if (id == QLatin1String(recipe.id))
            return &recipe;
    }
    return nullptr;
}

Topic topicFrom(const Recipe &recipe)
{
    Topic topic;
    topic.id = QString::fromLatin1(recipe.id);
    topic.group = QString::fromUtf8(recipe.group);
    topic.title = QString::fromUtf8(recipe.title);
    topic.action = QString::fromUtf8(recipe.action);
    topic.keywords =
            QString::fromUtf8(recipe.keywords).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const char *step : recipe.steps) {
        if (!step)
            break;
        topic.steps.append(QString::fromUtf8(step));
    }
    return topic;
}

} // namespace

const QVector<Topic> &topics()
{
    static const QVector<Topic> table = [] {
        QVector<Topic> out;
        for (const Recipe &recipe : kTopics)
            out.append(topicFrom(recipe));
        return out;
    }();
    return table;
}

QStringList groups()
{
    QStringList out;
    for (const Topic &topic : topics()) {
        if (!out.contains(topic.group))
            out.append(topic.group);
    }
    return out;
}

QVector<Topic> topicsIn(const QString &group)
{
    QVector<Topic> out;
    for (const Topic &topic : topics()) {
        if (topic.group == group)
            out.append(topic);
    }
    return out;
}

Topic topic(const QString &id)
{
    if (const Recipe *recipe = recipeFor(id))
        return topicFrom(*recipe);
    return {};
}

QVector<Topic> search(const QString &query)
{
    QVector<Topic> out;
    const QStringList terms =
            query.simplified().toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (terms.isEmpty())
        return out;
    for (const Topic &topic : topics()) {
        const QString haystack = (topic.title + QLatin1Char(' ') + topic.group
                                  + QLatin1Char(' ') + topic.keywords.join(QLatin1Char(' '))
                                  + QLatin1Char(' ') + topic.steps.join(QLatin1Char(' ')))
                                         .toLower();
        bool all = true;
        for (const QString &term : terms) {
            if (!haystack.contains(term)) {
                all = false;
                break;
            }
        }
        if (all)
            out.append(topic);
    }
    return out;
}

} // namespace HowTo
