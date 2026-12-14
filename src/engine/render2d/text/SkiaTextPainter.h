#pragma once

#include "engine/render2d/text/TextLayout.h"
#include "engine/render2d/skia/VectorPainter.h"
#include "core/project/clip/Clip.h"
#include "core/text/animation/TextAnimator.h"

#include <QColor>
#include <QList>
#include <QMatrix4x4>
#include <QRectF>
#include <QString>

#include <memory>

// The Skia text painter. Layout is TextLayout's (SkParagraph pieces, bleed and cache keys); the
// animator engine's frame says where every fragment sits at this instant; the shading stack says
// how each is painted. Skia-free header.

#include <limits>

namespace drift::skia {

// Which layers a painter draws. A video fill is composited on the GPU: the host asks for the stack
// without its video layers (SkipVideoFill) and for their coverage as white-on-clear (VideoFillMatte).
// A video fill honours layer order: the host asks for the layers below the first video layer
// (SkipVideoFill with `layerTo` set to it), the coverage of each video layer (VideoFillMatte over
// `[layerFrom, layerTo)`), and the layers between two video layers or above the last one
// (SkipVideoFill over that range). Only the range starting at layer 0 draws the box, pills, echo,
// underlines, caret and particles.
// GlyphIndex draws every fragment's outline in a flat colour that encodes its place: R the fragment's
// reading-order ordinal, G its word's and B its line's, each as (ordinal + 1) / count out of 255, A the
// coverage. The raster is premultiplied, so a reader divides the colour by A.
enum class TextFillPass { Full, SkipVideoFill, VideoFillMatte, GlyphIndex };

struct GlyphCounts
{
    int glyphs = 0, words = 0, lines = 0;
};

// One video layer: `matte` is its coverage (white on clear), the video shows through it over everything
// beneath, and `above` holds the layers up to the next video layer (null when there are none).
struct TextVideoFillStep
{
    int layer = 0; // index into the style's layers
    std::shared_ptr<const VectorPainter> matte;
    std::shared_ptr<const VectorPainter> above;
};

struct TextPainterResult
{
    std::shared_ptr<const VectorPainter> painter; // null when there is nothing to draw
    // Set for a SkipVideoFill request whose style has video layers, bottom layer first: the rasters
    // have the size and rect of `painter`, which holds the layers beneath the first video layer.
    QList<TextVideoFillStep> fillSteps;
    // Set when the request asked for a glyph index: same size and rect as `painter`.
    std::shared_ptr<const VectorPainter> glyphIndex;
    GlyphCounts glyphCounts;
    QRectF fillBox; // the block's ink box in raster px: what the video is fitted into
    QRectF rect;                                  // destination in canvas px, bleed included
    // Whole-block motion the painter leaves to its host: the compositor puts it on the GPU
    // layer, a CPU card has to apply it itself.
    textanim::BlockProps block;
};

struct TextPaintRequest
{
    std::shared_ptr<const text::FragmentSet> set;
    textanim::Frame frame;
    TextStyle style; // already resolvedAt() the instant
    QRectF layoutRect;
    double renderScale = 1.0;
    // Canvas px per project px, without the clip's own scale, and the clip's rotation: what a long
    // shadow needs to hold its canvas direction and length. 0 reads as `renderScale`.
    double worldScale = 0.0;
    double clipRotationDeg = 0.0;
    double timeSec = 0.0; // since the window start; drives time-based paints
    double frameRate = 0.0; // the project's, for frame-stepped paints; 0 reads as 30
    textanim::Bounds envelope;
    TextAnchorGrouping anchorGrouping = TextAnchorGrouping::Character;
    QPointF anchorAlignment;
    // The word being spoken, for a Karaoke style; -1 for none. Painted over the layout, which does
    // not depend on it.
    int activeWordIndex = -1;
    // Per-word times (timeline time) and the playhead, for the effects tied to a word's own clock:
    // the Active pill's glide, sweeping underlines and the emoji pop. Without them those rest.
    textanim::WordTiming timing;
    TimeUs timelineUs = -1;
    TextFillPass fillPass = TextFillPass::Full;
    // The style layers [layerFrom, layerTo) the SkipVideoFill and VideoFillMatte passes draw.
    int layerFrom = 0;
    int layerTo = std::numeric_limits<int>::max();
    // Also build `TextPainterResult::glyphIndex`. The set should be split into characters, or the
    // index tells words apart rather than glyphs.
    bool wantGlyphIndex = false;
    // Keep the full-frame background anchored when padded glyphs align to their ink.
    QPointF frameBackgroundOffset;
};

TextPainterResult makeTextPainter(const TextPaintRequest &request);

// Where the painter puts each piece, as rows for the extruded text's palette: out[i] is piece i's
// block-local 2D matrix M conjugated into the model's axes (F * M * F, F = diag(1, -1, 1); y up there,
// down in the block). `out` holds request.set->frags.size() rows. A hidden piece gets a zero-scale row.
// Works from the same request the painter takes, so the two cannot disagree; nothing allocates once
// the thread's scratch has grown.
void textPieceRows(const TextPaintRequest &request, QMatrix4x4 *out);

// The inline editor's decorations for a text block, drawn apart from the glyphs so the clip's
// effects never touch them: the selection, the preedit underline and the caret. Offsets are
// UTF-16 into the text `set` was laid out from; -1 / empty ranges draw nothing.
struct TextEditPaintRequest
{
    std::shared_ptr<const text::FragmentSet> set;
    QRectF layoutRect;
    double renderScale = 1.0;
    int cursor = -1;
    int selStart = -1;
    int selEnd = -1;
    int preeditStart = -1;
    int preeditLength = 0;
    QColor caretColor;     // invalid = white
    QColor selectionColor; // invalid = translucent blue
};

// The painter's rect is the layout rect grown evenly on every side, so a layer that rotates about
// its centre turns it the same way the text's own layer turns.
TextPainterResult makeTextEditPainter(const TextEditPaintRequest &request);

// Lays the text out and evaluates its animation at clipTimeUs inside the clip's own window (3 s
// when the clip has no duration); -1 picks the middle of the hold. For thumbnails and tests.
TextPainterResult makeTextPainter(const Clip &clip, const QString &text, const QRectF &layoutRect,
                                  double renderScale, int activeWordIndex = -1, TimeUs clipTimeUs = -1,
                                  TextFillPass fillPass = TextFillPass::Full, bool glyphIndex = false);

void clearTextGeometryCache();

// Sample sets of the particle animations currently cached; for tests.
int textGrainsCacheCount();

} // namespace drift::skia
