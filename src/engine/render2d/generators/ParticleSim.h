#pragma once

#include "core/base/Time.h"
#include "core/project/sources/ProceduralSource.h"
#include "core/text/animation/TextAnimator.h"

#include <QColor>
#include <QString>

#include <vector>

// The particle emitter's simulation, Skia-free. It is a pure function of the parameters, the clip
// time and the seed: the state is stepped from the clip start (or the pre-warm start before it) on a
// fixed 1/60 s clock and every random number is a hash of (seed, particle id, channel), so a scrub,
// a playback and an export of the same instant agree to the bit. Checkpoints of the state are kept
// every few seconds per clip, which is what makes seeking cost a couple of seconds of steps instead
// of a replay from the start.
//
// Space is "units": the layer is 1000 units tall and 1000 * aspect wide, origin top-left, y down.

namespace drift::particles {

constexpr double kStep = 1.0 / 60.0;
constexpr int kCheckpointSteps = 120;
constexpr int kMaxCheckpoints = 400;
constexpr int kMaxAlive = 5000;
constexpr double kUnitsHigh = 1000.0;

// TextMask is not a choice of the particle generator: it is the emitter a text clip's particle
// animation uses (see TextEmitter below), so the generator's shape param stops at Circle.
enum class EmitterShape { Point, Line, Rectangle, Circle, TextMask };

enum class OpacityMode { Linear, Fade };

// Everything the parameters say, read at one instant. The sim reads the motion half at every step;
// the painter reads the look half once per frame.
struct Params
{
    EmitterShape shape = EmitterShape::Point;
    double emitterX = 0.5, emitterY = 0.5, emitterW = 0.3, emitterH = 0.3;
    double rate = 0.0;
    int burst = 0;
    double burstEvery = 0.0;
    bool burstAtPoint = false;
    double prewarm = 0.0;
    double life = 2.0, lifeVar = 0.3;
    double speed = 300.0, speedVar = 0.3, angle = 270.0, spread = 30.0;
    double gravity = 0.0, wind = 0.0, drag = 0.0, turbulence = 0.0, turbulenceScale = 1.0;
    double spin = 0.0, spinVar = 0.0;
    bool randomRotation = true;
    bool alignVelocity = false;
    double stretch = 0.0;
    int sprite = 0;
    QString spriteImage;
    bool additive = false;
    double size = 16.0, sizeVar = 0.3, sizeEnd = 1.0;
    OpacityMode opacityMode = OpacityMode::Linear;
    double opacity = 1.0, opacityEnd = 0.0;
    double fadeInTime = 0.5, fadeOutTime = 0.5;
    QColor colorStart, colorMid, colorEnd;
    bool rainbow = false;
    bool twinkle = false; // text sparkles: opacity and size swell and fade over the life

    // `t` is clip-local; keyframes are evaluated there.
    static Params read(const ProceduralSource &source, TimeUs clipTimeUs);
};

struct Particle
{
    float x = 0, y = 0, vx = 0, vy = 0;
    float age = 0, life = 1;
    float rot = 0, spin = 0;
    float sizeK = 1, hue = 0;
    quint32 id = 0;
    quint32 rgba = 0; // text grains: the colour of the pixel they came from (0 = the look's gradient)
};

// Per-particle opacity before the text twinkle and before the compositor's clip opacity. `lifeFraction`
// is clamp(age / life, 0, 1), already computed by the painter for colour and size.
double opacityAt(const Params &params, const Particle &particle, double lifeFraction);

struct Frame
{
    std::vector<Particle> particles; // positions already carried on to the exact instant
};

// The particles alive at `clipTimeUs`. `cacheId` (the clip id) names the checkpoint set; the key
// covers every parameter and keyframe, so editing the clip drops the old checkpoints.
Frame simulate(const QString &cacheId, const ProceduralSource &source, double aspect, TimeUs clipTimeUs);

// The same, never touching the cache. For tests and one-off renders.
Frame simulateUncached(const ProceduralSource &source, double aspect, TimeUs clipTimeUs);

void clearCache();
int cachedCheckpointCount(const QString &cacheId);

// --- TextMask emitter -------------------------------------------------------------------------
//
// The coverage raster of a text block, sampled at a reduced resolution into `samples` (project px,
// block space). Each sample carries the moment, in seconds from the start of its slot, at which the
// animation hands its pixel over: it hides (Disintegrate) or is fully shown (Dust).
// Disintegrate emits a grain at that moment and lets it fly. Dust is the same simulation run
// backwards: the sim clock is `eventMax - t`, so a grain emitted at sim time (eventMax - event) is
// at its home pixel exactly when the pixel is revealed and arrives along the reversed path. Sparkle
// ignores events and sheds grains from the pixels of the word being spoken.
//
// Everything below is a pure function of the emitter, the look and the time. States are checkpointed
// per emitter and look so scrubbing in either direction costs at most a few checkpoint intervals.

constexpr int kMaxTextParticlesDesktop = 20000;
constexpr int kMaxTextParticlesPhone = 6000;
constexpr int kTextCheckpointSteps = 20;
constexpr int kSparkleCheckpointSteps = 120;

// The live-grain budget of this build.
int textParticleCap();

struct TextSample
{
    float x = 0, y = 0; // project px, relative to the layout rect
    float event = 0;    // seconds from the slot start (unused by Sparkle)
    quint16 word = 0;   // reading-order word index
    quint32 rgba = 0xffffffffu; // not part of the emitter's key: physics never reads it
};

struct TextEmitter
{
    TextParticleMode mode = TextParticleMode::Disintegrate;
    std::vector<TextSample> samples;
    // Sparkle: [start, end) of each word in seconds from the window start. Empty = every pixel.
    std::vector<float> wordStart, wordEnd;

    // Derived by finalize(): call it after the samples, spans and mode are set.
    float eventMin = 0, eventMax = 0;
    std::vector<float> emitAt;  // sim-clock emission time per sample
    std::vector<int> order;     // sample indices by (emitAt, index)
    std::vector<int> wordFirst; // CSR of sample indices per word (Sparkle)
    std::vector<int> wordList;
    quint64 key = 0;

    void finalize();
    // Sim clock for a window time; < 0 when nothing of the emitter can be alive then.
    double simTime(double windowSec) const;
    // How many samples, from the front of `order`, have left their pixel by `windowSec`: the pixels
    // the painter hides. Dust has not yet received them, so they are hidden too.
    int emittedCount(double windowSec) const;
};

// The motion and look of a text clip's grains, in project px.
Params textParams(const TextAnimParticles &look);

// Grains alive at window time `windowSec`. Cached by emitter and look.
Frame simulateText(const TextEmitter &emitter, const TextAnimParticles &look, double windowSec);
Frame simulateTextUncached(const TextEmitter &emitter, const TextAnimParticles &look, double windowSec);
// Entries of the text sim cache; for tests.
int textCacheEntryCount();
int cachedTextCheckpointCount(const TextEmitter &emitter, const TextAnimParticles &look);

} // namespace drift::particles
