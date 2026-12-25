#pragma once

#include "core/animation/Keyframe.h"
#include "core/base/Expected.h"
#include "core/base/Time.h"
#include "core/project/sources/VectorSource.h"

#include <QColor>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>

#include <optional>

// Per-fragment text animation, modelled on After Effects text animators as Skottie implements
// them (modules/skottie/src/text): an animator is a set of property deltas plus range selectors
// that yield a coverage weight per fragment (character / word / line); the deltas are applied
// scaled by that weight. Every preset in the In / Out / Loop galleries is data on top of this.
//
// This header is Skia-free and layout-free: the renderer hands over fragment metadata and gets
// back per-fragment props. Nothing here knows about glyphs or pixels beyond an advance width.

namespace drift {

// Order the staggered fragments fire in. Kept here (not TextStyle.h) because selectors own it.
enum class TextAnimOrder { Forward, Backward, CenterOut, Random };
QString textAnimOrderToString(TextAnimOrder order);
TextAnimOrder textAnimOrderFromString(const QString &order);

// Easing over a 0..1 progress. Back and Bounce overshoot on purpose (that is the pop / bounce
// look); Bezier is a unit cubic through c1/c2 whose y may leave [0,1].
enum class TextEaseKind { Linear, EaseIn, EaseOut, EaseInOut, Back, Bounce, Smooth, Bezier };
struct TextEaseSpec
{
    TextEaseKind kind = TextEaseKind::EaseOut;
    QPointF c1{0.42, 0.0};
    QPointF c2{0.58, 1.0};
    double value(double t) const;
};
QString textEaseKindToString(TextEaseKind kind);
TextEaseKind textEaseKindFromString(const QString &kind);

// A scalar that is either a constant or a curve over the slot's normalised progress. Curves reuse
// KeyframeTrack (bezier tangents, hold) with the key "time" being progress × kProgressScale.
constexpr TimeUs kProgressScale = 1'000'000;
struct TextAnimParam
{
    double value = 0.0;
    KeyframeTrack<double> curve;

    TextAnimParam() = default;
    TextAnimParam(double v) : value(v) {}

    bool isConstant() const { return curve.isEmpty(); }
    double at(double progress) const;
    // Largest magnitude the param can take over the whole progress range (bounds/bleed).
    double maxAbs() const;
};

enum class TextSelectorDriver { Curves, Stagger, Wiggle, Karaoke };
// All = one group covering the whole block (whole-layer motion); the rest are AE's domains.
enum class TextSelectorDomain { All, Chars, CharsExcludingSpaces, Words, Lines };
enum class TextSelectorUnits { Percent, Index };
enum class TextSelectorShape { Square, RampUp, RampDown, Triangle, Round, Smooth };
enum class TextSelectorMode { Add, Subtract, Intersect, Min, Max, Difference };
enum class TextWiggleWave { Sine, Triangle, Noise };

// Index-unit selectors default their end to "everything"; the value is clamped on resolve.
constexpr double kTextSelectorIndexEnd = 1e9;

struct TextRangeSelector
{
    TextSelectorDriver driver = TextSelectorDriver::Stagger;
    TextSelectorDomain domain = TextSelectorDomain::Words;
    TextSelectorMode mode = TextSelectorMode::Add;

    // Curves (AE range selector): the window [start, end] + offset in `units`, a shape across it,
    // ease on both ends, and an amount multiplier. All animatable over progress.
    TextSelectorUnits units = TextSelectorUnits::Percent;
    TextSelectorShape shape = TextSelectorShape::Square;
    TextAnimParam start{0.0};
    TextAnimParam end{100.0};
    TextAnimParam offset{0.0};
    TextAnimParam amount{100.0};
    TextAnimParam easeLo{0.0};
    TextAnimParam easeHi{0.0};
    TextAnimParam smoothness{100.0};

    // Stagger (the reveal): each fragment starts `staggerUs` after the previous slot and ramps
    // over `durationUs` with `ease`; 0 duration is a hard step (typewriter). Coverage 1 = fully
    // away from its resting state, so In and Out share one formula with mirrored slots.
    TimeUs staggerUs = 60000;
    TimeUs durationUs = 400000;
    TextEaseSpec ease;
    TextAnimOrder order = TextAnimOrder::Forward;

    // Wiggle: a continuous wave over absolute time, phase-shifted per fragment.
    TextWiggleWave wave = TextWiggleWave::Sine;
    double frequencyHz = 1.1;
    double spatialPhaseDeg = 34.4; // per fragment slot; 0.6 rad reproduces the legacy Wave
    double temporalPhaseDeg = 0.0;
    double minAmount = -100.0;
    double maxAmount = 100.0;

    // Karaoke: coverage 1 on the word being spoken (EvalContext::activeWordIndex). With no envelope
    // fields that is binary. `attackUs` ramps coverage 0 -> 1 with `ease` over the time since the word
    // became active; `releaseUs` ramps it back 1 -> 0 (the ease run backwards), starting when the
    // word stops being active, or right after the attack when `pulse` is set (a 1 -> peak -> 1 pop).
    // `accumulate` keeps every word that has started at coverage 1, each ramping from its own start.
    // Without word times in the context all of it degrades to the binary form.
    TimeUs attackUs = 0;
    TimeUs releaseUs = 0;
    bool pulse = false;
    bool accumulate = false;

    quint32 seed = 0; // Random order / Noise; 0 = the stable legacy hash
};

enum class TextLengthUnit { Px, Em, Box }; // Box = fraction of the layout rect
struct TextAnimVec2
{
    TextAnimParam x{0.0};
    TextAnimParam y{0.0};
    TextLengthUnit unit = TextLengthUnit::Px;
    double maxPx = 0.0; // 0 = uncapped (project px)
};

struct TextAnimWipe
{
    bool enabled = false;
    double angleDeg = -90.0; // direction the reveal travels; -90 = bottom → top
    double softness = 0.3;   // edge width as a fraction of the masked box
};

// Whole-block reveal as `count` bands (rotated by angleDeg) sliding in from alternating sides.
struct TextAnimSlice
{
    bool enabled = false;
    int count = 5;
    double angleDeg = 0.0;
    double offsetPx = 120.0; // project px each band travels
};

// Characters with coverage > 0 show random glyphs from `charset` that change at `rateHz`.
struct TextAnimScramble
{
    bool enabled = false;
    QString charset; // empty = the built-in set
    double rateHz = 20.0;
};

// Stroked copies of the whole block behind it, drifting outward; coverage scales their opacity.
struct TextAnimEcho
{
    bool enabled = false;
    int count = 4;
    double scaleStep = 6.0; // percent per copy
    double offsetX = 0.0;   // project px per copy
    double offsetY = 0.0;
    double width = 3.0;     // stroke, project px
    bool rainbow = false;
    double speedHz = 0.5;   // cycles per second of the outward drift; 0 = still
    QColor color{255, 255, 255};
};

// Particles shed by the text's own pixels (core/.../ParticleSim.h, TextMask emitter). Disintegrate
// emits as the block wipe of the same animator hides the text, Dust is that run backwards so the
// text is rebuilt from arriving grains, Sparkle sheds from the active word at `rate` per second.
// Lengths are project px.
enum class TextParticleMode { Disintegrate, Dust, Sparkle };

struct TextAnimParticles
{
    bool enabled = false;
    TextParticleMode mode = TextParticleMode::Disintegrate;
    int count = 6000;    // pixels sampled from the text (capped by the platform budget)
    double revealAngle = 0.0; // direction the grains leave (or arrive) across the text: 0 = left to right, 90 = down
    double scatter = 0.3;     // 0..1 noise on that order, so the front is ragged
    double rate = 90.0;  // Sparkle: particles per second
    double size = 5.0;
    double sizeVar = 0.4;
    double life = 1.2;
    double lifeVar = 0.4;
    double speed = 200.0;
    double speedVar = 0.5;
    double direction = 300.0; // degrees, 0 = right, 90 = down
    double spread = 140.0;
    double gravity = 0.0;
    double wind = 0.0;
    double drag = 1.0;
    double turbulence = 0.0;
    int sprite = 0;       // GeneratorKinds sprite index
    bool additive = false;
    bool textColor = true; // grains take the colour of the pixel they came from
    QColor color{255, 255, 255};
    int seed = 1;

    // How far from the text a grain can get, for the raster's bleed.
    double reachPx() const;
};

// The deltas an animator applies at coverage 1. Mirrors skottie's AnimatedProps plus skew and a
// soft-mask wipe. Position/tracking are additive, scale multiplicative, opacity and colours lerp.
struct TextAnimatorProps
{
    TextAnimVec2 position;
    TextAnimParam scaleX{100.0}; // percent
    TextAnimParam scaleY{100.0};
    TextAnimParam rotation{0.0}; // degrees about the fragment anchor
    TextAnimParam skew{0.0};     // degrees, x shear

    TextAnimParam opacity{100.0};
    bool hasOpacity = false;
    TextAnimParam fillOpacity{100.0};
    bool hasFillOpacity = false;
    TextAnimParam strokeOpacity{100.0};
    bool hasStrokeOpacity = false;
    TextAnimParam glow{100.0}; // percent: scales the opacity of Glow layers
    bool hasGlow = false;
    QColor fillColor;
    bool hasFillColor = false;
    QColor strokeColor;
    bool hasStrokeColor = false;

    TextAnimParam blur{0.0};        // project px
    TextAnimParam tracking{0.0};    // per fragment, additive
    TextLengthUnit trackingUnit = TextLengthUnit::Px;
    TextAnimParam lineSpacing{0.0}; // project px
    TextAnimParam strokeWidth{0.0}; // project px, additive
    TextAnimWipe wipe;
    TextAnimSlice slice;       // block animators only
    TextAnimScramble scramble; // per-fragment animators only
    TextAnimEcho echo;         // block animators only
    TextAnimParticles particles; // block animators only
};

struct TextAnimator
{
    QString name;
    bool enabled = true;
    QList<TextRangeSelector> selectors; // empty → coverage 1 everywhere
    TextAnimatorProps props;
    // Fragments this animator hides lose their advance, so the visible part re-centres as
    // characters appear (typewriter). Only sensible with a step reveal.
    bool collapseHidden = false;
};

// Typewriter cursor drawn after the last visible fragment.
struct TextCaret
{
    enum class Shape { Bar, Underscore, Block };

    bool enabled = false;
    TimeUs leadUs = 200000;      // blinks alone before the first fragment appears
    TimeUs blinkOnUs = 200000;
    TimeUs blinkOffUs = 300000;
    TimeUs holdAfterUs = 0;      // keep blinking this long after the reveal; -1 = whole window
    double widthEm = 0.08;
    double heightEm = 1.0;
    Shape shape = Shape::Bar;
    QColor color;                // invalid → the fill colour
};

enum class TextAnimSlotKind { In, Out, Loop };

// One of the three gallery slots. A preset id plus typed param overrides, or an inline animator
// list when the slot was authored directly (MCP, Lottie import).
struct TextAnimationSlot
{
    QString presetId;
    QMap<QString, VectorSlotValue> params;
    QList<TextAnimator> animators;
    TimeUs delayUs = 0;    // In: after the window start; Out: before the window end
    TimeUs durationUs = 0; // Curves progress length; 0 = derive from the stagger selectors
    TimeUs periodUs = 0;   // Loop: 0 = progress spans the whole window, else periodic
    bool enabled = true;

    bool isActive() const { return enabled && (!presetId.isEmpty() || !animators.isEmpty()); }
};

// A slot can name a GLSL animation package (animations/<id>) instead of a preset: presetId is
// "anim:<packageId>" and `params` holds the package's own parameter values plus the shared
// "duration" (In/Out), "period" (Loop) and "ease" (In/Out) controls. The shader runs over the
// text clip's isolated layer, so the text animator ignores such a slot.
inline constexpr QLatin1String kShaderTextAnimationPrefix{"anim:"};
bool isShaderTextAnimationId(const QString &presetId);
QString shaderTextAnimationPackageId(const QString &presetId);

// The shader progress of a package slot at `timelineUs`, or nullopt when its pass has nothing to
// do (an In that has settled, an Out that has not started). Timing follows the built-in slots:
// In and Out run for `defaultDurationUs` (or the slot's "duration" / durationUs) after `delayUs`
// from the window start / before its end, eased by the "ease" param; Loop is the phase of the
// "period" param (or `defaultDurationUs`), or one pass over the whole window when that is 0.
std::optional<double> shaderTextSlotProgress(TextAnimSlotKind kind, const TextAnimationSlot &slot,
                                             TimeUs defaultDurationUs, TimeUs windowStartUs,
                                             TimeUs windowDurationUs, TimeUs timelineUs);

enum class TextAnchorGrouping { Character, Word, Line, All };

struct TextAnimationSet
{
    TextAnimationSlot in;
    TextAnimationSlot out;
    TextAnimationSlot loop;
    TextCaret caret;
    TextAnchorGrouping anchorGrouping = TextAnchorGrouping::Character;
    QPointF anchorAlignment; // -1..1 inside the anchor box

    bool isActive() const { return in.isActive() || out.isActive() || loop.isActive(); }
};

// Enum spellings shared by the project file, the presets and MCP.
QString textSelectorDriverToString(TextSelectorDriver driver);
TextSelectorDriver textSelectorDriverFromString(const QString &driver);
QString textSelectorDomainToString(TextSelectorDomain domain);
// Accepts the gallery unit names too: block, character, word, line.
TextSelectorDomain textSelectorDomainFromString(const QString &domain);
QString textSelectorUnitsToString(TextSelectorUnits units);
TextSelectorUnits textSelectorUnitsFromString(const QString &units);
QString textSelectorShapeToString(TextSelectorShape shape);
TextSelectorShape textSelectorShapeFromString(const QString &shape);
QString textSelectorModeToString(TextSelectorMode mode);
TextSelectorMode textSelectorModeFromString(const QString &mode);
QString textWiggleWaveToString(TextWiggleWave wave);
TextWiggleWave textWiggleWaveFromString(const QString &wave);
QString textLengthUnitToString(TextLengthUnit unit);
TextLengthUnit textLengthUnitFromString(const QString &unit);
QString textAnchorGroupingToString(TextAnchorGrouping grouping);
TextAnchorGrouping textAnchorGroupingFromString(const QString &grouping);
QString textAnimSlotKindToString(TextAnimSlotKind kind);
TextAnimSlotKind textAnimSlotKindFromString(const QString &kind);
QString textCaretShapeToString(TextCaret::Shape shape);
TextCaret::Shape textCaretShapeFromString(const QString &shape);

// JSON. A constant param is written as a plain number, a curve as {value, curve}. Defaults are
// omitted on write and restored on read, so preset files stay short.
QJsonValue textAnimParamToJson(const TextAnimParam &param);
[[nodiscard]] Expected<TextAnimParam> textAnimParamFromJson(const QJsonValue &value, double fallback);
QJsonValue textEaseSpecToJson(const TextEaseSpec &ease);
[[nodiscard]] Expected<TextEaseSpec> textEaseSpecFromJson(const QJsonValue &value);
QJsonObject textRangeSelectorToJson(const TextRangeSelector &selector);
[[nodiscard]] Expected<TextRangeSelector> textRangeSelectorFromJson(const QJsonObject &o);
QJsonObject textAnimatorToJson(const TextAnimator &animator);
[[nodiscard]] Expected<TextAnimator> textAnimatorFromJson(const QJsonObject &o);
QJsonObject textCaretToJson(const TextCaret &caret);
[[nodiscard]] Expected<TextCaret> textCaretFromJson(const QJsonObject &o);
QJsonObject textAnimationSlotToJson(const TextAnimationSlot &slot);
[[nodiscard]] Expected<TextAnimationSlot> textAnimationSlotFromJson(const QJsonObject &o);
QJsonObject textAnimationSetToJson(const TextAnimationSet &set);
[[nodiscard]] Expected<TextAnimationSet> textAnimationSetFromJson(const QJsonObject &o);
// Everything that changes the evaluated motion (cache keys).
quint64 textAnimationSetHash(const TextAnimationSet &set);

namespace textanim {

// What the layout knows about one drawn fragment (grapheme cluster, or a whole word when the
// layout was not split). Fragments arrive in reading order, grouped by line.
struct FragmentInfo
{
    int charIndex = 0;     // grapheme ordinal in the source text, spaces included
    int nonSpaceIndex = 0; // ordinal among drawn fragments
    int wordIndex = 0;
    int lineIndex = 0;
    double advance = 0.0;  // render px
    double ascent = 0.0;   // render px
    int textStart = 0;
    int textLength = 0;
};

struct Domains
{
    int chars = 0;
    int nonSpaceChars = 0;
    int words = 0;
    int lines = 0;
};

// Per-fragment result. dx/dy already include the tracking / line-spacing / collapse shifts.
struct FragmentProps
{
    double dx = 0.0;
    double dy = 0.0;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double rotation = 0.0;
    double skew = 0.0;
    double opacity = 1.0;
    double fillOpacity = 1.0;
    double strokeOpacity = 1.0;
    double glow = 1.0;
    double blurPx = 0.0;
    double tracking = 0.0; // the raw per-fragment tracking that produced part of dx
    double lineSpacing = 0.0;
    double strokeWidthDelta = 0.0;
    std::optional<QColor> fillColor;
    std::optional<QColor> strokeColor;
    double wipeProgress = -1.0; // revealed fraction 0..1; -1 = no wipe
    double wipeAngle = -90.0;
    double wipeSoftness = 0.3;
    char32_t scrambleCp = 0;    // a glyph to draw in place of the real one; 0 = the real one
    bool hidden = false;
    bool wordAnchor = false;    // scale / rotate about the whole word, whatever the anchor grouping
};

// Whole-layer motion (animators whose selectors are all domain All). Rides on the GPU layer.
struct BlockProps
{
    double dx = 0.0;
    double dy = 0.0;
    double scale = 1.0;
    double rotation = 0.0;
    double opacity = 1.0;
    double blurPx = 0.0;
    double wipeProgress = -1.0;
    double wipeAngle = -90.0;
    double wipeSoftness = 0.3;
    double sliceProgress = -1.0; // 0..1 while the bands are still sliding; -1 = none
    TextAnimParticles particles; // enabled while its slot is shedding grains
    double particleClockSec = 0.0; // the grains' clock: seconds into a disintegrate / dust slot, into the window for a sparkle
    double particleSlotSec = 0.0;  // length of that slot (sparkle: 0)
    int sliceCount = 5;
    double sliceAngle = 0.0;
    double sliceOffsetPx = 0.0;  // render px
    double echoAmount = -1.0;    // 0..1 opacity scale; <= 0 = no echo
    TextAnimEcho echo;
};

struct CaretState
{
    bool visible = false;
    int afterFragment = -1; // -1 = before the first fragment
    int line = 0;
    double widthPx = 0.0;
    double heightPx = 0.0;
    QColor color;
};

struct Frame
{
    QList<FragmentProps> props; // index-parallel with the fragments handed in
    BlockProps block;
    CaretState caret;
    bool collapseHidden = false;
    bool isStatic = true;  // nothing moves at this instant and nothing is time-driven
    quint64 poseHash = 0;  // quantised props, for cache keys of held poses
};

// Per-word [start, end) in timeline time, indexed by reading-order word index. Empty when the
// words have no known timing.
struct WordTiming
{
    QList<TimeUs> startUs;
    QList<TimeUs> endUs;
    bool isEmpty() const { return startUs.isEmpty(); }
};

struct EvalContext
{
    TimeUs windowStartUs = 0;    // clip start, or the cue start for subtitles
    TimeUs windowDurationUs = 0;
    TimeUs timelineUs = 0;
    double emPx = 64.0;          // pixelSize × renderScale
    double boxWidthPx = 0.0;     // layout rect, render px
    double boxHeightPx = 0.0;
    double renderScale = 1.0;
    double alignFactor = 0.5;    // 0 left, 0.5 centre, 1 right
    int activeWordIndex = -1;    // karaoke
    WordTiming words;
    // The active word's span, and the word that was active before it with the moment it stopped
    // being (all timeline time; -1 = unknown). resolveActiveWord fills them from `words`.
    TimeUs activeWordStartUs = -1;
    TimeUs activeWordEndUs = -1;
    int previousWordIndex = -1;
    TimeUs wordSwitchUs = -1;
    QColor baseFillColor = Qt::white;
    QColor baseStrokeColor = Qt::black;
};

// The three resolved after preset resolution (TextAnimationPreset turns a preset id + params into
// animators; inline resolved pass through).
struct ResolvedSlots
{
    QList<TextAnimator> in;
    QList<TextAnimator> out;
    QList<TextAnimator> loop;
};

// Derives the active word's span and the previous word from ctx.words and ctx.activeWordIndex.
void resolveActiveWord(EvalContext &ctx);

Frame evaluateTextAnimation(const TextAnimationSet &set, const ResolvedSlots &resolved,
                            const QList<FragmentInfo> &fragments, const Domains &domains,
                            const EvalContext &ctx);

// Fires an animation on one word: the slots' animators are evaluated over just that word's
// fragments, with progress counted from the word's start (a Loop slot runs only while the word lasts),
// and composed onto `frame`. Block-domain animators act on the word. Nothing happens before the
// word starts; once the animation has settled the frame is as it was, so a held pose stays cacheable.
void applyWordAnimation(Frame &frame, const TextAnimationSet &set, const ResolvedSlots &resolved,
                        const QList<FragmentInfo> &fragments, int wordIndex, TimeUs wordStartUs,
                        TimeUs wordEndUs, const EvalContext &ctx);

// The glyph a scrambled fragment shows: deterministic in (seed, time quantised to rateHz).
char32_t scrambleGlyph(const TextAnimScramble &scramble, int seed, TimeUs timelineUs);

// The coverage a Karaoke selector gives word `wordIndex` at ctx.timelineUs.
double karaokeCoverage(const TextRangeSelector &selector, int wordIndex, const EvalContext &ctx);

// Building blocks, exposed for tests.
// Coverage of one domain index for a Curves selector at `progress` (0..1). Skottie's shape maths.
double rangeSelectorCoverage(const TextRangeSelector &selector, int domainIndex, int domainSize,
                             double progress);
// Coverage for a Stagger selector: `elapsedUs` is the time since the slot's origin for an In
// (or the time *until* the slot's end for an Out, with `slot` already mirrored).
double staggerCoverage(const TextRangeSelector &selector, double slot, TimeUs elapsedUs);
// The stagger slot a fragment fires in, as a fractional index, and the largest slot for a count.
double reindexForOrder(int index, int count, TextAnimOrder order, quint32 seed);
double maxReindex(int count, TextAnimOrder order);
// Unit cubic through (0,0), c1, c2, (1,1) evaluated at x (clamped to 0..1).
double unitCubic(const QPointF &c1, const QPointF &c2, double x);

// How far any fragment can stray from its resting pose over the whole animation: the bleed the
// renderer reserves. A pure function of the animators, never of time.
struct Bounds
{
    double maxDx = 0.0;
    double maxDy = 0.0;
    double maxBlurPx = 0.0;
    double maxScale = 1.0;
    double maxRotationDeg = 0.0;
    double maxTrackingPx = 0.0;
    double maxGrow = 0.0;    // fraction of the block's larger side the echo copies reach
    double maxExtraPx = 0.0; // render px: slice travel, echo offset and stroke
};
Bounds animationBounds(const ResolvedSlots &resolved, const EvalContext &ctx);

} // namespace textanim
} // namespace drift
