#pragma once

#include "core/project/SubtitleCue.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "core/text/animation/TextAnimator.h"
#include "core/text/TextStyle.h"

#include <QColor>
#include <QList>
#include <QMarginsF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include <QMap>

#include <limits>
#include <memory>
#include <optional>
#include <utility>

// The layout half of text rendering: word/grapheme splitting, SkParagraph line breaking and
// shaping, placement, accent resolution, bleed and cache keys. The Skia painter (SkiaTextPainter)
// draws exactly these pieces; the animator engine (core/TextAnimator) gets their metadata as
// fragments.

namespace drift::text {

struct PieceGeometry; // Skia types; see SkiaTextGeometry.h

// One drawable piece of the block: a whole word, or a single character of one when the caller
// asked for a character split. Everything is in block-local coordinates (0,0 = layout rect
// top-left) and the piece carries the word's accent state, so painting never re-derives it.
struct StyledWord
{
    std::shared_ptr<const PieceGeometry> geometry;
    QRectF inkRect;
    QRectF cellRect;      // advance width × the font's ascent..descent band: the highlight pill
    double baselineY = 0.0;
    int index = 0;        // reading-order word index; shared by every character of a word
    int line = 0;
    bool accent = false;  // any role but Base
    int role = 0;         // the layout's role for the word: Base, an explicit mark, or the accent rule's
    QColor markColor;     // a per-word colour override; invalid = none
    double scale = 1.0;   // the word's size relative to the block's, as laid out
    int charIndex = 0;    // grapheme ordinal in the source text, spaces included
    int nonSpaceIndex = 0;// ordinal among the drawn pieces
    int textStart = 0;    // [textStart, textStart + textLength) in the source string
    int textLength = 0;

    // A colour glyph run (emoji): no outline to fill, drawn as glyphs at paint time.
    bool colour = false;
};

enum class WordSplit { Whole, Characters };

// A per-word restyle on top of the style's accent rule: an explicit role (-1 = follow the rule), a
// colour and a size factor. Indexed by reading-order word index; it is part of the layout key.
struct WordMark
{
    int role = -1;
    QColor color;
    double scale = 1.0;
    bool bold = false;
    bool italic = false;
    bool operator==(const WordMark &) const = default;
};

QList<WordMark> wordMarksFromCue(const QList<drift::CueWord> &words);
QList<WordMark> wordMarksFromRoles(const QMap<int, int> &roles);

struct WordRange { int start; int length; };

// Everything about a style that changes pixels; excludes the animation and the time.
quint64 styleHash(const TextStyle &s);
// Everything that determines the laid-out pieces.
// The word being spoken is not part of it: Active-role paint is applied per fragment at draw time.
quint64 layoutKey(const QString &text, const TextStyle &s, double wrapWidth, double blockHeight,
                  double renderScale, WordSplit split, const QList<WordMark> &marks = {});

// The grapheme cluster boundaries inside [from, to), ends included.
QList<int> graphemeBoundaries(const QString &source, int from, int to);
QList<WordRange> wordRanges(const QString &source);

// The shaped paragraph behind a layout, kept for the inline editor: hit-testing and range
// rectangles come from it in paragraph coordinates, and the offsets below move those into the
// block-local space the pieces use. The header stays Skia-free, hence the opaque handle: paragraphOf()
// (SkiaFontCollection.h) gets the typed pointer. Paragraph calls are not thread-safe; hold
// drift::skia::textLayoutMutex() (SkiaFontCollection.h) around them.
struct ParagraphLayout
{
    std::shared_ptr<void> paragraph; // a skia::textlayout::Paragraph; see paragraphOf()
    QList<double> lineX;        // per line: x added to the paragraph's x (the manual alignment)
    QList<double> lineBaseline; // per line: block-local baseline y
    double blockTop = 0.0;      // the valign offset applied to the paragraph's own y
    // UTF-16 offsets a caret may stop at, ascending, 0 and text.size() included: grapheme
    // boundaries that are also shaping-cluster boundaries, so a Sinhala conjunct or a
    // consonant plus its pre-base vowel is never split.
    QList<int> caretStops;

    // What the inline editor's geometry needs without going back to Skia for the basics.
    QString text;
    double emPx = 0.0;            // the base font size at this render scale
    QList<double> lineAscent;     // per line: the band above the baseline (the font's, or the line's
    QList<double> lineDescent;    //   own when an accent scales it) and below it
    QList<int> lineStart;         // per line: first UTF-16 offset
    QList<int> lineEnd;           // per line: offset of its newline, or of the text end
    QList<int> lineVisibleEnd;    // per line: lineEnd, less the spaces a soft wrap leaves behind
    QList<bool> lineHardBreak;
    double naturalWidth = 0.0;
    double naturalHeight = 0.0;
};

// Glyphs no font in the collection could draw (the missing-glyph boxes), and the family the
// first run was shaped with.
int unresolvedGlyphs(const ParagraphLayout &layout);
QString firstFontFamily(const ParagraphLayout &layout);

struct TextLayoutResult
{
    QList<StyledWord> words;
    std::shared_ptr<const ParagraphLayout> paragraph;
};

// Lay the text out and split it into per-word (or per-character) pieces.
TextLayoutResult layoutStyledText(const QString &text, const TextStyle &style, double renderScale,
                                  double wrapWidth, double blockHeight, WordSplit split,
                                  const QList<WordMark> &marks = {});

QSizeF naturalTextSize(const QString &text, const TextStyle &style, double wrapWidth,
                       double renderScale = 1.0, const QList<WordMark> &marks = {});
QMarginsF textBoxPadding(const TextStyle &style, bool insideBounds, double renderScale = 1.0);
QRectF textContentRect(const QRectF &boundsRect, const TextStyle &style, bool insideBounds,
                       double renderScale = 1.0);
QSizeF naturalTextBoxSize(const QString &text, const TextStyle &style, double boundsWidth,
                          bool insideBounds, double renderScale = 1.0, const QList<WordMark> &marks = {});
// The box around the text with only its own line breaks; a pixel wider than its longest line, so
// laying the text out in it never wraps.
QSizeF unwrappedTextBoxSize(const QString &text, const TextStyle &style, bool insideBounds,
                            double renderScale = 1.0, const QList<WordMark> &marks = {});

// One layout run, shared by every consumer that needs the same text at the same size: the
// pieces plus the per-fragment metadata the animator engine works from.
struct FragmentSet
{
    QList<StyledWord> frags;
    QList<textanim::FragmentInfo> infos; // index-parallel with frags
    textanim::Domains domains;
    std::shared_ptr<const ParagraphLayout> paragraph;
    QRectF ink;                          // paintedBounds() at rest
    quint64 key = 0;
    WordSplit split = WordSplit::Whole;
};
// Cached (mutex-guarded LRU) so the preview workers, the export thread and the thumbnail
// provider never repeat a paragraph layout for the same request.
std::shared_ptr<const FragmentSet> fragmentsFor(const QString &text, const TextStyle &style, double wrapWidth,
                                                double blockHeight, double renderScale, WordSplit split,
                                                const QList<WordMark> &marks = {});
void clearLayoutCache();
// Lookups of fragmentsFor since the last reset: a hit reused a cached layout, a miss laid out.
struct LayoutCacheStats { quint64 hits = 0; quint64 misses = 0; };
LayoutCacheStats layoutCacheStats();
void resetLayoutCacheStats();

// The largest size the word being spoken is painted at, as a factor of the size it is laid out in:
// the Karaoke accent's scale, the loop's Karaoke animators and the Active role's emphasis together.
double spokenWordGrowth(const TextStyle &style);

// The split the animators need: characters when any selector works per character (or the line
// is bent, which places glyphs one at a time), else whole words.
WordSplit splitFor(const textanim::ResolvedSlots &resolved, const TextStyle &style);
// The evaluation context for one text window (a clip, or a subtitle cue) at `timelineUs`.
// `activeWordIndex` is the word being spoken whatever the accent rule; `timing` its per-word times
// (timeline time), empty when unknown.
textanim::EvalContext evalContextFor(const TextStyle &style, const QRectF &layoutRect, double renderScale,
                                     TimeUs windowStartUs, TimeUs windowDurationUs, TimeUs timelineUs,
                                     int activeWordIndex, const textanim::WordTiming &timing = {});

// Whether the style does anything that reads the words' times: a Karaoke accent, a role that fires an
// emphasis animation, or an animator with a Karaoke selector.
bool styleFollowsWordTiming(const TextStyle &style, const textanim::ResolvedSlots &resolved);

// The animation `role` fires on each of its words (WordRoleStyle::emphasisAnimation), resolved: an
// In-capable preset plays once from the word's start, a Loop-only one runs while the word lasts.
struct RoleEmphasis
{
    int role = 0;
    TextAnimationSet set;
    textanim::ResolvedSlots resolved;
};
QList<RoleEmphasis> roleEmphasisFor(const TextStyle &style);

// The animator engine's frame for a laid-out block, with the roles' emphasis animations fired on
// top and `envelope` widened to hold them. `paintActiveWord` is the word the painter gives the
// Active role (-1 unless the accent rule is Karaoke). The frame stays static outside any firing window.
textanim::Frame evaluateTextFrame(const TextStyle &style, const TextAnimationSet &set,
                                  const textanim::ResolvedSlots &resolved, const FragmentSet &fragments,
                                  const textanim::EvalContext &ctx, int paintActiveWord,
                                  textanim::Bounds *envelope);

// Active-role pill glide: the progress 0..1 (eased) of a tween that began `sinceSwitchUs` ago, and the
// pill's rect part-way from the previous word's cell to the new one.
double pillTweenProgress(const TextHighlight &highlight, TimeUs sinceSwitchUs);
QRectF lerpPillRect(const QRectF &from, const QRectF &to, double progress);
// An emoji's pop-in scale `sinceStartUs` after its word starts: 0 before, a back-eased 0 -> 1 over
// kEmojiPopUs, 1 after.
constexpr TimeUs kEmojiPopUs = 200000;
double emojiPopScale(TimeUs sinceStartUs);
// How far a sweeping underline has grown (0..1) over the word's [start, end) at `timelineUs`.
double wordSweepProgress(TimeUs timelineUs, TimeUs startUs, TimeUs endUs);

// Inline-editor geometry. Offsets are UTF-16 into the text the set was laid out from; rectangles
// are block-local, the space StyledWord::cellRect is in (0,0 = layout rect top-left, render px),
// so the manual alignment offsets and the valign shift are already in them. The block is treated
// as unbent: a pathBend arc is not mapped back, so on a bent line the editor's geometry sits on
// the straight baseline the glyphs were laid out on. All of these are no-ops (an empty result)
// on a set without a paragraph.
const QList<int> &caretStops(const FragmentSet &set);
// The caret at `pos`: x at the stop, zero wide, spanning its line's ascent..descent band. At a soft
// wrap the start of the next line wins; the end of the text belongs to the last line.
QRectF caretRect(const FragmentSet &set, int pos);
// One band-tall rectangle per line (and per visually contiguous run on it) covering [from, to).
QList<QRectF> selectionRects(const FragmentSet &set, int from, int to);
// The caret stop nearest `local`; above or below the block picks the first or last line.
int hitTest(const FragmentSet &set, const QPointF &local);
// The word around `pos` as [start, end), snapped to caret stops.
std::pair<int, int> wordAt(const FragmentSet &set, int pos);
// Up/Down: the stop `deltaLines` away at `preferredX` (block-local; NaN keeps the caret's own x).
// Moving off the first line lands on 0, off the last on the text end.
int lineMoveCaret(const FragmentSet &set, int pos, int deltaLines, double preferredX = std::numeric_limits<double>::quiet_NaN());
// Home/End on the caret's line. End stops before the spaces a soft wrap leaves behind.
int lineEdge(const FragmentSet &set, int pos, bool end);

// Margin (project px) the style can paint outside the layout rect: strokes, shadows, glows,
// extrusions, box, pills, underline, scaled accents and the bend rise. The animation envelope is
// added by the painter.
double bleedFor(const TextStyle &style);
// How far (project px) pathBend lifts the middle of the line: |bend|/100 × 2 em.
double textBendRise(const TextStyle &style);

// The pill behind a word of `role`: the role's own, else the every-word one.
std::optional<TextHighlight> highlightFor(const TextStyle &style, int role);

// Everything the block paints over: stroked glyphs plus any highlight pills.
QRectF paintedBounds(const QList<StyledWord> &words, const TextStyle &style, double renderScale);

} // namespace drift::text
