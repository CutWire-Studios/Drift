#include "engine/audio/AudioMixer.h"

#include "engine/audio/spatial/EarLibrary.h"
#include "engine/audio/spatial/SpatialRoomBus.h"
#include "engine/audio/spatial/SpatialSource.h"
#include "engine/packages/audio/AudioEffectCatalog.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "core/project/clip/Clip.h"
#include "core/edit/TimelineOps.h"
#include "core/project/Transition.h"

#include <QFile>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <utility>

struct SpatialClipState
{
    static constexpr int64_t kNowhere = std::numeric_limits<int64_t>::min();

    drift::SpatialSource source;
    int sampleRate = 0;
    int64_t nextSample = kNowhere;
    // Silent frames the source still needs after the clip's last sound, to ring out.
    int tailLeft = 0;
    QVector<float> input;
    QVector<float> output;
};

struct SpatialRoomState
{
    drift::SpatialRoomBus bus;
    int sampleRate = 0;
    int64_t nextSample = 0;
    int64_t silentFrames = std::numeric_limits<int64_t>::max(); // since a source last played into it
};

// The ears a mixer plays through, looked up again only when something about them changed.
struct SpatialEars
{
    QString id;
    int sampleRate = 0;
    quint64 revision = 0;
    std::shared_ptr<const drift::HrtfSet> set;

    const std::shared_ptr<const drift::HrtfSet> &get(const QString &wanted, int rate)
    {
        drift::EarLibrary &library = drift::EarLibrary::instance();
        const quint64 current = library.revision();
        if (revision != current || sampleRate != rate || id != wanted) {
            set = library.load(wanted, rate);
            id = wanted;
            sampleRate = rate;
            revision = current;
        }
        return set;
    }
};

namespace {

// Summing several clips, each with up to 2.0 of gain, regularly overshoots. Clamping squared off
// the peaks; this rounds them instead, asymptotically approaching full scale so the result can
// never exceed 1.0 however hard the mix is driven. Stateless — no attack, no release, no pumping
// across the timeline, nothing to reset on seek.
//
// The knee sits just under full scale on purpose. Anything lower colours audio that was never
// going to clip: normal material crosses -3 dBFS on every peak, so a knee down there is an
// always-on waveshaper rather than a safety net.
constexpr float kSoftClipKnee = 0.95f; // -0.45 dBFS

float softClip(float sample)
{
    const float magnitude = std::fabs(sample);
    if (magnitude <= kSoftClipKnee)
        return sample;

    const float over = (magnitude - kSoftClipKnee) / (1.0f - kSoftClipKnee);
    const float shaped = kSoftClipKnee + (1.0f - kSoftClipKnee) * std::tanh(over);
    return std::copysign(shaped, sample);
}

double volumeForClip(const drift::Clip &clip, drift::TimeUs timelineUs)
{
    if (clip.volume.isEmpty())
        return 1.0;
    const drift::TimeUs relative = qMax<drift::TimeUs>(0, timelineUs - clip.timelineStart);
    return qBound(0.0, clip.volume.evaluateAt(relative), 2.0);
}

// Balance law: attenuate one side, leave the other alone. Unity at centre, unlike a
// constant-power sin/cos pan, which would drop every existing clip's level by 3 dB the moment
// this shipped.
void panGainsForClip(const drift::Clip &clip, float *leftOut, float *rightOut)
{
    const double pan = qBound(-1.0, clip.pan, 1.0);
    *leftOut = static_cast<float>(qMin(1.0, 1.0 - pan));
    *rightOut = static_cast<float>(qMin(1.0, 1.0 + pan));
}

void panGainsForTrack(const drift::Track &track, float *leftOut, float *rightOut)
{
    const double pan = qBound(-1.0, track.pan, 1.0);
    *leftOut = static_cast<float>(qMin(1.0, 1.0 - pan));
    *rightOut = static_cast<float>(qMin(1.0, 1.0 + pan));
}

// `lookupUs`, when set, is where to look for the transition instead of `timelineUs`.
double transitionGainForClip(const drift::Track &track, const drift::Clip &clip, drift::TimeUs timelineUs,
                             const drift::AudioTransitionEdge &edge, drift::TimeUs lookupUs = -1)
{
    drift::TimeUs windowStart = 0;
    drift::TimeUs windowEnd = 0;
    const drift::Transition *transition =
        drift::activeTransitionAt(track, lookupUs >= 0 ? lookupUs : timelineUs, windowStart, windowEnd);
    if (!transition)
        return 1.0;

    const double p = drift::transitionProgress(*transition, timelineUs, windowStart, windowEnd);
    const TransitionPresetEntry *def = transitionDefForId(transition->kindId);
    const QString curve = def ? def->audioCurve : QStringLiteral("crossfade");
    // Clips that only touch: each side crossfades when it has media past the cut, and dips when
    // it doesn't. Overlapping clips have real audio across the window already.
    if (clip.id == transition->fromClipId) {
        const QString side = edge.ownsOut ? drift::effectiveAudioCurve(curve, edge.outHasHandle) : curve;
        return drift::transitionAudioGains(side, p).outgoing;
    }
    if (clip.id == transition->toClipId) {
        const QString side = edge.ownsIn ? drift::effectiveAudioCurve(curve, edge.inHasHandle) : curve;
        return drift::transitionAudioGains(side, p).incoming;
    }
    return 1.0;
}

constexpr drift::TimeUs kTimelineGapToleranceUs = 2'000; // ~2 ms: allow frame rounding between blocks

drift::TimeUs framesToUs(int frames, int sampleRate)
{
    return static_cast<drift::TimeUs>(static_cast<int64_t>(frames) * drift::kUsPerSecond / sampleRate);
}

// Everything about a clip that decides where a timeline position lands in its source. When one of
// them moves, a running retimer's cursor is describing a mapping that no longer exists, so the
// stream has to restart — that is what makes dragging the speed slider during playback safe.
// The curve is sampled through speedAt(), which is const and allocation-free by design, rather
// than by walking its point list while the GUI thread may be rewriting it.
quint64 clipAudioIdentity(const drift::Clip &clip)
{
    return qHashMulti(0, clip.path, clip.srcIn, clip.srcOut, clip.timelineStart, clip.timelineDuration,
                      clip.reverse, clip.preservePitch, clip.speed, clip.speedCurve.isEmpty(),
                      clip.speedCurve.speedAt(0.0), clip.speedCurve.speedAt(0.25), clip.speedCurve.speedAt(0.5),
                      clip.speedCurve.speedAt(0.75), clip.speedCurve.speedAt(1.0));
}

} // namespace

// Silence outside the clip means this is safe to call for a preroll window that runs off the
// clip's front edge.
namespace {

// A block that runs past the clip's end still reads a full block of source (the decoder and the
// retimer both need the continuity), so whatever lies beyond srcOut would otherwise be heard: up
// to a block of the audio a cut was meant to remove, and a click where it stops.
void silencePastEnd(QVector<float> &out, drift::TimeUs winStartUs, drift::TimeUs audibleEndUs, int sampleRate)
{
    const qsizetype frames = out.size() / 2;
    const int64_t tail = ((audibleEndUs - winStartUs) * sampleRate + drift::kUsPerSecond - 1) / drift::kUsPerSecond;
    for (qsizetype i = std::clamp<qsizetype>(static_cast<qsizetype>(tail), 0, frames); i < frames; ++i) {
        out[i * 2] = 0.0f;
        out[i * 2 + 1] = 0.0f;
    }
}

// The pass of a looped clip that `timelineUs` falls in, as a plain clip covering just that stretch
// of the timeline and the matching part of the range.
drift::Clip loopPassAt(const drift::Clip &clip, drift::TimeUs timelineUs)
{
    const drift::TimeUs range = clip.srcOut - clip.srcIn;
    const double speed = clip.effectiveSpeed();
    const drift::TimeUs rel = qBound(drift::TimeUs{0}, timelineUs - clip.timelineStart, clip.timelineDuration - 1);
    const drift::TimeUs pass = (clip.loopOffsetUs + clip.sourceDeltaForTimelineDelta(rel)) / range;
    const auto boundary = [&](drift::TimeUs k) {
        return qBound(drift::TimeUs{0},
                      static_cast<drift::TimeUs>(llround(static_cast<double>(k * range - clip.loopOffsetUs) / speed)),
                      clip.timelineDuration);
    };
    drift::TimeUs startRel = boundary(pass);
    drift::TimeUs endRel = boundary(pass + 1);
    // Rounding can put rel a microsecond outside the pass it was computed from.
    if (rel < startRel)
        startRel = rel;
    if (rel >= endRel)
        endRel = qMin(clip.timelineDuration, rel + 1);

    const drift::TimeUs startOffset = pass == 0 ? clip.loopOffsetUs : 0;
    const drift::TimeUs endOffset =
        qMin(range, startOffset + clip.sourceDeltaForTimelineDelta(endRel - startRel));

    drift::Clip out = clip;
    out.loop = false;
    out.loopOffsetUs = 0;
    out.timelineStart = clip.timelineStart + startRel;
    out.timelineDuration = endRel - startRel;
    if (clip.reverse) {
        out.srcOut = clip.srcOut - startOffset;
        out.srcIn = clip.srcOut - endOffset;
    } else {
        out.srcIn = clip.srcIn + startOffset;
        out.srcOut = clip.srcIn + endOffset;
    }
    return out;
}

} // namespace

QVector<float> AudioMixer::readClipAudio(const drift::Clip &clip, quint64 streamId,
                                         drift::TimeUs winStartUs, int outFrames, int sampleRate,
                                         drift::ClipAudioRetimer *retimer, const SourceReader &source,
                                         drift::TimeUs audibleStartUs, drift::TimeUs audibleEndUs)
{
    QVector<float> out;
    readClipAudio(out, clip, streamId, winStartUs, outFrames, sampleRate, retimer, source,
                  audibleStartUs, audibleEndUs);
    return out;
}

void AudioMixer::readClipAudio(QVector<float> &out, const drift::Clip &clip, quint64 streamId,
                               drift::TimeUs winStartUs, int outFrames, int sampleRate,
                               drift::ClipAudioRetimer *retimer, const SourceReader &source,
                               drift::TimeUs audibleStartUs, drift::TimeUs audibleEndUs)
{
    out.resize(qMax(0, outFrames) * 2);
    std::fill(out.begin(), out.end(), 0.0f);
    if (outFrames <= 0)
        return;

    // A looped clip is read one pass at a time, each as a plain clip; the source jumps back to the
    // head of the range at every boundary. Transition handles are not extended past its edges.
    if (clip.loops()) {
        QVector<float> part;
        int done = 0;
        while (done < outFrames) {
            const drift::TimeUs t = winStartUs + framesToUs(done, sampleRate);
            if (t >= clip.timelineEnd())
                break;
            const drift::Clip pass = loopPassAt(clip, qMax(t, clip.timelineStart));
            const int64_t untilEnd =
                ((pass.timelineEnd() - t) * sampleRate + drift::kUsPerSecond - 1) / drift::kUsPerSecond;
            const int frames = static_cast<int>(std::clamp<int64_t>(untilEnd, 1, outFrames - done));
            readClipAudio(part, pass, streamId, t, frames, sampleRate, retimer, source, -1, -1);
            std::copy(part.cbegin(), part.cend(), out.begin() + done * 2);
            done += frames;
        }
        return;
    }

    const drift::TimeUs startUs = audibleStartUs >= 0 ? qMin(audibleStartUs, clip.timelineStart) : clip.timelineStart;
    const drift::TimeUs endUs = audibleEndUs >= 0 ? qMax(audibleEndUs, clip.timelineEnd()) : clip.timelineEnd();
    // Inside the clip this is exactly timelineToSourceUs; only a handle needs the unclamped form.
    const bool extended = startUs < clip.timelineStart || endUs > clip.timelineEnd();
    const auto toSource = [&clip, extended](drift::TimeUs t) {
        return extended ? clip.timelineToSourceUsUnclamped(t) : clip.timelineToSourceUs(t);
    };

    const drift::TimeUs winDurUs = framesToUs(outFrames, sampleRate);
    const drift::TimeUs winEndUs = winStartUs + winDurUs;
    if (winEndUs <= startUs || winStartUs >= endUs)
        return; // window is entirely outside the clip — pure silence

    // Clamp the window to the clip; frames before the clip's start stay as the leading zeros above.
    const drift::TimeUs playStartUs = qMax(winStartUs, startUs);
    const int leadFrames = static_cast<int>(((playStartUs - winStartUs) * sampleRate) / drift::kUsPerSecond);
    const int wantFrames = outFrames - leadFrames;
    if (wantFrames <= 0)
        return;

    // Whether a clip is retimed is a property of the clip, not of the moment. A ramp that happens
    // to pass through 1.0 in this block still goes through the stretcher: bypassing it for one
    // block would skip the source read, leave the retimer's cursor where it was, and re-enter the
    // stream with a hole in it.
    if (!clip.hasSpeedCurve() && qFuzzyCompare(clip.effectiveSpeed(), 1.0)) {
        // Frame counts are derived in the sample domain, never by going through microseconds. A
        // block whose duration is not a whole number of microseconds — 1024 frames at 48 kHz is
        // 21333.33 — used to truncate twice, once into µs and once back out, and ask the decoder
        // for 1023 frames to fill 1024. The frame left behind stayed at the buffer's initial zero,
        // putting a single-sample dropout on every block boundary: a periodic impulse, which is a
        // harmonic comb all the way to Nyquist.
        const drift::TimeUs sourceSpanUs = qMax<drift::TimeUs>(1, framesToUs(wantFrames, sampleRate));
        // Reverse reads the block ahead of the mapped position and flips it below.
        const drift::TimeUs sourceStartUs =
            clip.reverse ? qMax<drift::TimeUs>(0, toSource(playStartUs) - sourceSpanUs)
                         : toSource(playStartUs);

        const int got =
            source ? source(sourceStartUs, wantFrames, out.data() + leadFrames * 2)
                   : ClipReaderPool::instance().readAudioInterleaved(
                         clip.path, streamId, sourceStartUs, wantFrames, sampleRate,
                         out.data() + leadFrames * 2, clip.audioStreamIndex);
        if (got > 1 && clip.reverse) {
            for (int i = leadFrames, j = leadFrames + got - 1; i < j; ++i, --j) {
                std::swap(out[i * 2], out[j * 2]);
                std::swap(out[i * 2 + 1], out[j * 2 + 1]);
            }
        }
        silencePastEnd(out, winStartUs, endUs, sampleRate);
        return;
    }

    if (!retimer)
        return;

    // Take the ramp's average over the block rather than its value at the left edge: differencing
    // the mapping is the curve's integral, so the audio cannot slowly slide against the picture
    // over a long ramp. The exception is the final, partly-overhanging block — timelineToSourceUs
    // clamps at the clip's end, so differencing there would under-report the rate.
    const drift::TimeUs blockEndUs = playStartUs + framesToUs(wantFrames, sampleRate);
    double tempo = clip.effectiveSpeed();
    if (clip.hasSpeedCurve()) {
        tempo = blockEndUs <= clip.timelineEnd()
                    ? static_cast<double>(clip.timelineToSourceUs(blockEndUs)
                                          - clip.timelineToSourceUs(playStartUs))
                          / static_cast<double>(blockEndUs - playStartUs)
                    : clip.speedCurve.speedAtTimelineOffset(playStartUs - clip.timelineStart,
                                                            clip.srcOut - clip.srcIn);
    }

    drift::ClipAudioBlock block;
    block.identity = clipAudioIdentity(clip);
    block.sampleRate = sampleRate;
    block.timelineStartUs = playStartUs;
    // For a reversed clip this is already the source position of the first sample in playback
    // order, which is exactly what the retimer's cursor means; it walks backwards from there.
    block.sourceStartUs = toSource(playStartUs);
    // Varispeed needs the magnitude of a reversed curve; the pull handles direction.
    block.tempo = !clip.preservePitch && clip.reverse && clip.hasSpeedCurve() ? std::abs(tempo) : tempo;
    block.preservePitch = clip.preservePitch;
    block.reverse = clip.reverse;

    const QString path = clip.path;
    const int audioStreamIndex = clip.audioStreamIndex;
    retimer->process(
        block,
        [&path, &source, streamId, sampleRate, audioStreamIndex](drift::TimeUs sourceStartUs, int frames,
                                                                 float *dst) {
            if (source)
                return source(sourceStartUs, frames, dst);
            return ClipReaderPool::instance().readAudioInterleaved(path, streamId, sourceStartUs, frames,
                                                                   sampleRate, dst, audioStreamIndex);
        },
        wantFrames, out.data() + leadFrames * 2);
    silencePastEnd(out, winStartUs, endUs, sampleRate);
}

namespace {

constexpr int kMaxCompositeDepth = 4;

// The adjustments among `candidates` live at `timelineUs`, into `live`. Returns a key for that
// set, which is all that can change an effect chain within one snapshot.
size_t liveAdjustments(const QList<const drift::Clip *> &candidates, drift::TimeUs timelineUs,
                       QList<const drift::Clip *> &live)
{
    live.clear();
    size_t key = 0;
    for (const drift::Clip *adjustment : candidates) {
        if (!adjustment->activeAt(timelineUs))
            continue;
        live.append(adjustment);
        key = qHashMulti(key, adjustment->id);
    }
    return key;
}

// The subset of a track's live lane adjustments that applies to `hostClipId`: an adjustment pinned
// to a clip (linkedClipId) is that clip's alone, so across a crossfade the outgoing clip's audio
// chain stays off the incoming one. The clip's own chain is one of these linked adjustments, so
// bypassing the clip drops them and keeps the lane's shared ones.
size_t adjustmentsForClip(const QList<const drift::Clip *> &trackLive, const drift::Clip &host,
                          QList<const drift::Clip *> &live)
{
    live.clear();
    size_t key = 0;
    for (const drift::Clip *adjustment : trackLive) {
        if (!adjustment->linkedClipId.isEmpty()
            && (adjustment->linkedClipId != host.id || host.audioEffectsBypassed))
            continue;
        live.append(adjustment);
        key = qHashMulti(key, adjustment->id);
    }
    return key;
}

// How long a clip's effects may ring on after its audible end, as a multiple of the memory they
// declare. Declared memory is what a seek has to replay, not how long a sound takes to die: a long
// reverb is still well above silence there.
constexpr int kRingMemoryFactor = 2;
constexpr drift::TimeUs kMaxRingUs = 10 * drift::kUsPerSecond;
constexpr float kRingSilence = 1e-4f; // -80 dBFS

int64_t usToFrames(drift::TimeUs us, int sampleRate)
{
    return us * sampleRate / drift::kUsPerSecond;
}

// The clip's gain where its audio stops, which its tail then keeps. A transition is over at the
// end of its window, so it is looked up just before that.
double gainAtAudibleEnd(const drift::Track &track, const drift::Clip &clip, drift::TimeUs audibleEndUs,
                        const drift::AudioTransitionEdge &edge)
{
    return volumeForClip(clip, audibleEndUs)
           * transitionGainForClip(track, clip, audibleEndUs, edge, audibleEndUs - 1)
           * clip.fadeMultiplier(audibleEndUs, edge.ownsIn, edge.ownsOut);
}

// The de-click ramp at the clip's out edge, on the audio before its effects.
void applyOutRamp(QVector<float> &audio, const drift::Clip &clip, drift::TimeUs startUs, int frames, int sampleRate)
{
    const drift::TimeUs rampStartUs = clip.timelineEnd() - clip.audioFadeOutUs;
    if (startUs + framesToUs(frames, sampleRate) <= rampStartUs)
        return;
    for (int i = static_cast<int>(std::clamp<int64_t>(usToFrames(rampStartUs - startUs, sampleRate), 0, frames)); i < frames; ++i) {
        const float gain = static_cast<float>(clip.audioEdgeMultiplier(startUs + framesToUs(i, sampleRate), true, false));
        audio[i * 2] *= gain;
        audio[i * 2 + 1] *= gain;
    }
}

// Shapes a stretch of tail the rack has just rendered: ends it once it has been silent for longer
// than any gap between two echoes, or fades it out into the end of the ring window. Counts frames
// from the audible end, so where the blocks fall makes no difference.
void shapeTail(ClipAudioState &state, float *audio, int frames, int64_t ringFrames, int64_t quietLimit, int sampleRate)
{
    const int64_t fadeFrames = qMax<int64_t>(1, qMin<int64_t>(ringFrames / 4, sampleRate));
    for (int i = 0; i < frames; ++i, ++state.tailFrames) {
        float &left = audio[i * 2];
        float &right = audio[i * 2 + 1];
        const int64_t remaining = ringFrames - state.tailFrames;
        if (remaining <= 0)
            state.tailDone = true;
        if (state.tailDone) {
            left = 0.0f;
            right = 0.0f;
            continue;
        }
        const bool quiet = qMax(std::fabs(left), std::fabs(right)) < kRingSilence;
        state.tailQuietFrames = quiet ? state.tailQuietFrames + 1 : 0;
        if (state.tailQuietFrames >= quietLimit)
            state.tailDone = true;
        if (remaining < fadeFrames) {
            const float x = float(remaining) / float(fadeFrames);
            const float gain = x * x * (3.0f - 2.0f * x);
            left *= gain;
            right *= gain;
        }
    }
}

// One clip of a block, and what mixing any stretch of it needs.
struct ClipMix
{
    const drift::Project &project;
    const drift::Track &track;
    const drift::Clip &clip;
    int sampleRate;
    QMutex &stateMutex;
    QHash<QString, std::shared_ptr<ClipAudioState>> &clipAudio;
    const QList<const drift::Clip *> &trackLanes;
    quint64 streamSalt;
    int depth;
    quint64 snapshotSerial;
    bool spatialEnabled; // the mixer's switch
    drift::AudioSpectrumTap &spectrumTap;

    // A transition across a butt cut can play this clip into the media past its edges.
    drift::AudioTransitionEdge edge;
    drift::TimeUs audibleStartUs = 0;
    drift::TimeUs audibleEndUs = 0;
    std::shared_ptr<ClipAudioState> state;

    // The clip is placed around the listener here, so neither pan applies.
    bool placed() const { return spatialEnabled && clip.spatial.enabled; }

    // False for a clip without anything to play.
    bool begin()
    {
        if (clip.path.isEmpty() && clip.sequenceId.isEmpty())
            return false;
        if (!clip.sequenceId.isEmpty()
            && (depth >= kMaxCompositeDepth || !project.hasSequence(clip.sequenceId)))
            return false;
        if (!track.transitions.isEmpty())
            edge = drift::audioTransitionEdgeFor(track, clip, drift::sourceDurationForClip(project, clip));
        audibleStartUs = clip.timelineStart - edge.extendBeforeUs;
        audibleEndUs = clip.timelineEnd() + edge.extendAfterUs;
        return true;
    }

    // Hold a strong reference rather than pointing into the hash. mix() runs on the audio thread
    // while resetClipAudioState() clears this hash from the GUI thread on every seek, play and
    // pause: an unguarded operator[] can rehash underneath that clear(), and a reference into the
    // hash dangles the moment clear() drops the last owner — the state's buffers are then freed
    // while this thread is still processing into them.
    //
    // Safe even if the hash is cleared right after: this copy keeps the state alive until the block
    // finishes, and the next block simply builds a fresh one.
    ClipAudioState &ensureState()
    {
        if (!state) {
            QMutexLocker locker(&stateMutex);
            state = clipAudio.value(clip.id);
            if (!state) {
                state = std::make_shared<ClipAudioState>();
                clipAudio.insert(clip.id, state);
            }
        }
        return *state;
    }
};

// Adds the clip to `mixBuffer`. False when it is silent for all of the block, its tail included.
bool accumulateClipAudio(ClipMix &mix, drift::TimeUs timelineStartUs, int sampleCount, float *mixBuffer,
                         const QList<const drift::Clip *> &blockLaneClips, size_t blockLaneKey,
                         float *outPeakL = nullptr, float *outPeakR = nullptr)
{
    const drift::Project &project = mix.project;
    const drift::Track &track = mix.track;
    const drift::Clip &clip = mix.clip;
    const int sampleRate = mix.sampleRate;
    const QList<const drift::Clip *> &trackLanes = mix.trackLanes;
    const quint64 streamSalt = mix.streamSalt;
    const int depth = mix.depth;
    const quint64 snapshotSerial = mix.snapshotSerial;
    const drift::AudioTransitionEdge &edge = mix.edge;
    const drift::TimeUs audibleStartUs = mix.audibleStartUs;
    const drift::TimeUs audibleEndUs = mix.audibleEndUs;

    const drift::TimeUs bufferEndUs = timelineStartUs + static_cast<drift::TimeUs>(
                                                            (static_cast<int64_t>(sampleCount) * drift::kUsPerSecond)
                                                            / sampleRate);

    if (bufferEndUs <= audibleStartUs)
        return false;

    // Past its end a clip has no audio of its own left, only what its effects still ring with.
    const bool pastEnd = timelineStartUs >= audibleEndUs;
    const bool ownEffects = !clip.audioEffects.isEmpty() && !clip.audioEffectsBypassed;
    const bool mayRing = clip.audioEffectsRing && (ownEffects || !trackLanes.isEmpty());
    if (pastEnd && (!mayRing || timelineStartUs - audibleEndUs >= kMaxRingUs))
        return false;
    // Zero after a fade-out or a crossfade, whose silence the tail must not undo.
    const float tailGain = mayRing && bufferEndUs > audibleEndUs
                               ? static_cast<float>(gainAtAudibleEnd(track, clip, audibleEndUs, edge))
                               : 0.0f;
    if (pastEnd && tailGain <= 0.0f)
        return false;

    // The tail keeps the chain the clip ended on: a lane adjustment usually ends with its clip, and
    // dropping its effects there would cut their tail.
    QList<const drift::Clip *> endLaneClips;
    size_t laneKey = blockLaneKey;
    if (pastEnd && !trackLanes.isEmpty()) {
        QList<const drift::Clip *> liveAtEnd;
        liveAdjustments(trackLanes, audibleEndUs - 1, liveAtEnd);
        laneKey = adjustmentsForClip(liveAtEnd, clip, endLaneClips);
    }
    const QList<const drift::Clip *> &laneClips = pastEnd ? endLaneClips : blockLaneClips;
    const bool hasEffects = ownEffects || !laneClips.isEmpty();
    if (pastEnd && !hasEffects)
        return false;

    const drift::TimeUs blockDurUs = static_cast<drift::TimeUs>(
        (static_cast<int64_t>(sampleCount) * drift::kUsPerSecond) / sampleRate);

    // Fetched above the effects branch: a retimed clip needs its stretcher whether or not it also has
    // an effect chain.
    ClipAudioState &state = mix.ensureState();

    const quint64 streamId = ClipReaderPool::streamIdForClip(clip.id) ^ streamSalt;

    // A composite's source is its nested timeline's mix, read at the clip's source time.
    AudioMixer::SourceReader source;
    const auto prepareSource = [&] {
        if (clip.sequenceId.isEmpty())
            return;
        if (!state.nestedMixer) {
            state.nestedView = std::make_shared<drift::Project>();
            state.nestedMixer = std::make_shared<AudioMixer>();
            state.nestedMixer->setMasterClipEnabled(false);
            state.nestedMixer->setNesting(qHashMulti(streamSalt, clip.id), depth + 1);
            state.nestedMixer->setProject(state.nestedView.get());
        }
        // A composite that is placed itself is one source: what is inside plays into it dry.
        state.nestedMixer->setSpatialEnabled(mix.spatialEnabled && !clip.spatial.enabled);
        // Refreshed whenever the project changed so edits inside the composite are heard; the
        // address stays put, so the nested mixer keeps its per-clip state. Keyed on the snapshot
        // serial, not its address: a new snapshot can be allocated where a freed one was.
        if (snapshotSerial == 0 || state.nestedSerial != snapshotSerial) {
            *state.nestedView = project.sequenceView(clip.sequenceId);
            state.nestedSerial = snapshotSerial;
        }
        AudioMixer *nested = state.nestedMixer.get();
        source = [nested, sampleRate](drift::TimeUs sourceStartUs, int frames, float *dst) {
            nested->mix(sourceStartUs, frames, sampleRate, dst);
            return frames;
        };
    };
    if (!pastEnd)
        prepareSource();

    QVector<float> &chunk = state.chunk;
    bool rings = false;
    // The clip's own stack plus whatever the nested audio lanes on its track contribute right
    // now. A lane can begin and end part-way through a clip, so this list changes shape mid-clip
    // — which is exactly the case the rebuild check below exists to cover.
    if (hasEffects) {
        drift::AudioEffectRack &rack = state.rack;
        if (snapshotSerial == 0 || state.effectSpecsSerial != snapshotSerial
            || state.effectSpecsKey != laneKey) {
            // Specs are built per owner: keyframe times count from the start of the clip that
            // carries the effect, which for a lane's effects is the adjustment, not this clip.
            state.effectSpecs = ownEffects ? audioEffectSpecsFor(clip.audioEffects, clip.timelineStart)
                                           : QVector<drift::AudioEffectSpec>();
            for (const drift::Clip *adjustment : laneClips)
                state.effectSpecs += audioEffectSpecsFor(adjustment->audioEffects, adjustment->timelineStart);
            state.effectSpecsSerial = snapshotSerial;
            state.effectSpecsKey = laneKey;
        }

        int memoryMs = 0;
        if (mayRing) {
            for (const drift::AudioEffectSpec &spec : std::as_const(state.effectSpecs)) {
                if (spec.graph)
                    memoryMs = qMax(memoryMs, spec.prerollMs);
            }
        }
        rings = memoryMs > 0;
        const int64_t ringFrames =
            usToFrames(qMin(kMaxRingUs, drift::TimeUs{memoryMs} * 1000 * kRingMemoryFactor), sampleRate);
        const int64_t tailOffset = pastEnd ? usToFrames(timelineStartUs - audibleEndUs, sampleRate) : 0;
        if (pastEnd && tailOffset >= ringFrames)
            return false;
        // With a tail to follow, the de-click ramp goes before the effects: after them it would
        // silence the tail at the edge and let it jump back up.
        const bool rampBefore = rings && clip.audioFadeOutUs > 0 && !edge.ownsOut;

        const drift::TimeUs lastEndUs = rack.lastTimelineEndUs();
        const bool continuous = lastEndUs >= 0
                                && qAbs(timelineStartUs - lastEndUs) <= kTimelineGapToleranceUs;
        if (pastEnd && continuous && state.tailDone && state.tailEndUs == audibleEndUs) {
            rack.setLastTimelineEndUs(timelineStartUs + blockDurUs);
            return false;
        }

        // A rebuild means the stages themselves are new and hold no history, so it is as much a
        // discontinuity as a seek. Without this, a lane starting mid-clip opens its tail cold.
        bool rebuilt = false;
        const bool active =
            rack.configure(state.effectSpecs, sampleRate, &rebuilt);
        if (pastEnd && !active)
            return false;
        const bool prime = active && (!continuous || rebuilt);
        if (!pastEnd || prime || state.tailEndUs != audibleEndUs) {
            state.tailEndUs = bufferEndUs > audibleEndUs ? audibleEndUs : -1;
            state.tailFrames = tailOffset;
            state.tailQuietFrames = 0;
            state.tailDone = false;
        }
        if (prime) {
            // Warm the stages on the audio immediately before this block. That is what makes an
            // echo tail already present after a seek instead of fading in from silence, and what
            // lines up a latent stage instead of leaving it permanently late.
            const int primeFrames = rack.primeFrames();
            // Inside a tail the last audio the clip had, and then the silence since.
            const drift::TimeUs primeStartUs =
                timelineStartUs
                - static_cast<drift::TimeUs>(((primeFrames + tailOffset) * drift::kUsPerSecond)
                                             / sampleRate);
            rack.reset(primeStartUs);
            if (primeFrames > 0) {
                if (pastEnd)
                    prepareSource();
                // The preroll window ends exactly where this block starts, so the retimer sees one
                // continuous stream across the two reads and does not restart between them.
                AudioMixer::readClipAudio(state.preroll, clip, streamId, primeStartUs, primeFrames,
                                          sampleRate, &state.retimer, source, audibleStartUs,
                                          audibleEndUs);
                if (rampBefore)
                    applyOutRamp(state.preroll, clip, primeStartUs, primeFrames, sampleRate);
                rack.warmUp(state.preroll.constData(), primeFrames, primeStartUs);
            }
            static constexpr float kSilence[1024 * 2] = {};
            for (int64_t done = 0; done < tailOffset;) {
                const int count = static_cast<int>(qMin<int64_t>(1024, tailOffset - done));
                rack.warmUp(kSilence, count, primeStartUs + framesToUs(primeFrames + static_cast<int>(done), sampleRate));
                done += count;
            }
        }

        if (pastEnd) {
            chunk.resize(sampleCount * 2);
            std::fill(chunk.begin(), chunk.end(), 0.0f);
        } else {
            AudioMixer::readClipAudio(chunk, clip, streamId, timelineStartUs, sampleCount, sampleRate,
                                      &state.retimer, source, audibleStartUs, audibleEndUs);
            if (rampBefore)
                applyOutRamp(chunk, clip, timelineStartUs, sampleCount, sampleRate);
        }
        if (active)
            rack.process(chunk.data(), sampleCount, timelineStartUs);
        if (rings && bufferEndUs > audibleEndUs) {
            // Rounded as silencePastEnd() rounds it.
            const int64_t firstFrame =
                pastEnd ? 0 : ((audibleEndUs - timelineStartUs) * sampleRate + drift::kUsPerSecond - 1) / drift::kUsPerSecond;
            const int first = static_cast<int>(qMin<int64_t>(firstFrame, sampleCount));
            // Never under a second: an effect may declare a little less memory than its longest echo.
            const int64_t quietLimit = usToFrames(qMax(1000, memoryMs) * drift::TimeUs{1000}, sampleRate);
            shapeTail(state, chunk.data() + first * 2, sampleCount - first, ringFrames, quietLimit, sampleRate);
        }
        rack.setLastTimelineEndUs(timelineStartUs + blockDurUs);
    } else {
        AudioMixer::readClipAudio(chunk, clip, streamId, timelineStartUs, sampleCount, sampleRate,
                                  &state.retimer, source, audibleStartUs, audibleEndUs);
    }

    const int frames = static_cast<int>(qMin(static_cast<qsizetype>(sampleCount), chunk.size() / 2));
    if (mix.spectrumTap.wants(clip.id))
        mix.spectrumTap.write(chunk.constData(), frames, timelineStartUs, sampleRate);
    // Pan is a plain scalar, so it is constant across the block — hoisted out of the loop.
    float panL = 1.0f;
    float panR = 1.0f;
    panGainsForClip(clip, &panL, &panR);
    float trackPanL = 1.0f;
    float trackPanR = 1.0f;
    panGainsForTrack(track, &trackPanL, &trackPanR);
    const float trackVol = static_cast<float>(qMax(0.0, track.volume));

    // The clip gain (volume keys, transition, fades, edge ramps) is evaluated at control points
    // every kGainStep frames and interpolated between them. Each evaluation walks keyframes and
    // the track's transitions; doing that per sample was most of the mixer's time, and at 32
    // frames (under a millisecond) the steps are far finer than any of those curves change.
    constexpr int kGainStep = 32;
    const auto gainAt = [&](int frame) {
        const drift::TimeUs t =
            timelineStartUs + static_cast<drift::TimeUs>((static_cast<int64_t>(frame) * drift::kUsPerSecond) / sampleRate);
        if (rings && t >= audibleEndUs)
            return tailGain;
        // An edge a butt-cut transition covers is shaped by the transition alone.
        return static_cast<float>(volumeForClip(clip, t) * transitionGainForClip(track, clip, t, edge)
                                  * clip.fadeMultiplier(t, edge.ownsIn, edge.ownsOut)
                                  * clip.audioEdgeMultiplier(t, edge.ownsIn, edge.ownsOut || rings));
    };
    const bool panned = !mix.placed();
    const float scaleL = panned ? panL * trackVol * trackPanL : trackVol;
    const float scaleR = panned ? panR * trackVol * trackPanR : trackVol;

    float peakL = 0.0f;
    float peakR = 0.0f;
    float gainA = frames > 0 ? gainAt(0) : 0.0f;
    for (int start = 0; start < frames; start += kGainStep) {
        const int end = qMin(frames, start + kGainStep);
        // The span's far end: the next control point, or the block's last frame.
        const float gainB = end < frames ? gainAt(end) : gainAt(frames - 1);
        const int span = end < frames ? kGainStep : qMax(1, frames - 1 - start);
        const float slope = (gainB - gainA) / float(span);
        for (int i = start; i < end; ++i) {
            const float gain = gainA + slope * float(i - start);
            const float sampleL = chunk[i * 2] * gain * scaleL;
            const float sampleR = chunk[i * 2 + 1] * gain * scaleR;
            mixBuffer[i * 2] += sampleL;
            mixBuffer[i * 2 + 1] += sampleR;
            peakL = qMax(peakL, qAbs(sampleL));
            peakR = qMax(peakR, qAbs(sampleR));
        }
        gainA = gainB;
    }
    if (outPeakL)
        *outPeakL = qMax(*outPeakL, peakL);
    if (outPeakR)
        *outPeakR = qMax(*outPeakR, peakR);
    return true;
}

// Longer than SpatialSource::tailFrames() at any rate.
constexpr drift::TimeUs kSpatialTailUs = 150'000;

// One mix's ears and room, looked up when the first placed clip of a block needs them.
struct RoomMix
{
    QMutex &mutex;
    std::shared_ptr<SpatialRoomState> &shared;
    SpatialEars &ears;
    const QString &earsId;
    drift::SpatialSource::Settings settings;
    int64_t sample = 0; // absolute, where the block starts
    int sampleCount = 0;
    int sampleRate = 0;
    std::shared_ptr<SpatialRoomState> state;
    drift::SpatialSends sends;
    bool fed = false;

    const std::shared_ptr<const drift::HrtfSet> &hrtf() { return ears.get(earsId, sampleRate); }

    bool sounds() const { return settings.room.lateLevel > 0.0f || settings.room.earlyLevel > 0.0f; }

    // The room, if there is one, has nothing left to play.
    bool idle() const { return state->silentFrames >= state->bus.tailFrames(); }

    // Null when there is no room for the clips to ring in.
    const drift::SpatialSends *feed()
    {
        if (!state && sounds()) {
            state = std::make_shared<SpatialRoomState>();
            const QMutexLocker lock(&mutex);
            shared = state;
        }
        if (!state || (!sounds() && idle()))
            return nullptr;
        if (!fed) {
            open();
            fed = true;
        }
        return &sends;
    }

    void open()
    {
        SpatialRoomState &room = *state;
        if (room.sampleRate != sampleRate) {
            room.bus.prepare(sampleRate);
            room.sampleRate = sampleRate;
            room.silentFrames = std::numeric_limits<int64_t>::max();
        }
        if (room.nextSample != sample || idle())
            room.bus.reset();
        room.bus.setRoom(settings.room);
        room.bus.setOutput(settings.output, hrtf());
        room.nextSample = sample + sampleCount;
        sends = room.bus.begin(sampleCount);
    }

    // Adds the room to the mix once every clip has played into it.
    void finish(float *mixBuffer)
    {
        if (!state)
            return;
        SpatialRoomState &room = *state;
        if (!fed) {
            if (room.nextSample != sample || room.sampleRate != sampleRate || idle()) {
                room.silentFrames = std::numeric_limits<int64_t>::max();
                return;
            }
            open();
        }
        // Not when the room was just switched off: then this is the last of what it plays.
        if (fed && sounds())
            room.silentFrames = 0;
        else if (!idle())
            room.silentFrames += sampleCount;
        room.bus.process(mixBuffer, sampleCount);
    }
};

drift::TimeUs samplesToUs(int64_t samples, int sampleRate)
{
    return samples * drift::kUsPerSecond / sampleRate;
}

// `frames`, or a few more, so that they last a whole number of microseconds. Going back by that far
// loses nothing to rounding, so the readers land on the sample they would have played.
int wholeMicroseconds(int frames, int sampleRate)
{
    const int step = sampleRate / std::gcd(sampleRate, static_cast<int>(drift::kUsPerSecond));
    return (frames + step - 1) / step * step;
}

// accumulateClipAudio() for a clip with 3D sound: the same sound up to the track volume, placed around
// the listener instead of panned.
void accumulatePlacedClip(ClipMix &mix, RoomMix &room, drift::TimeUs timelineStartUs, int sampleCount,
                          float *mixBuffer, const QList<const drift::Clip *> &blockLaneClips, size_t blockLaneKey,
                          float *outPeakL, float *outPeakR)
{
    const int sampleRate = mix.sampleRate;
    if (timelineStartUs + framesToUs(sampleCount, sampleRate) <= mix.audibleStartUs)
        return;
    const bool mayRing = mix.clip.audioEffectsRing && (!mix.clip.audioEffects.isEmpty() || !mix.trackLanes.isEmpty());
    if (timelineStartUs - mix.audibleEndUs >= kSpatialTailUs + (mayRing ? kMaxRingUs : 0))
        return;

    ClipAudioState &state = mix.ensureState();
    if (!state.spatial)
        state.spatial = std::make_shared<SpatialClipState>();
    SpatialClipState &spatial = *state.spatial;
    drift::SpatialSource &source = spatial.source;
    if (spatial.sampleRate != sampleRate) {
        source.prepare(sampleRate, room.hrtf());
        spatial.sampleRate = sampleRate;
        spatial.nextSample = SpatialClipState::kNowhere;
    }
    source.setHrtf(room.hrtf());
    source.setSettings(room.settings);
    const auto motion = [&mix, sampleRate](int64_t sample) {
        return drift::clipSpatialPlacementAt(mix.clip, samplesToUs(sample, sampleRate));
    };
    const auto silence = [](QVector<float> &buffer, int frames) {
        buffer.resize(frames * 2);
        std::fill(buffer.begin(), buffer.end(), 0.0f);
    };

    if (spatial.nextSample != room.sample) {
        source.reset();
        spatial.tailLeft = 0;
        // What the clip played just before this block is still on its way to the ears. Rendering it
        // leaves the effects and the readers where the block carries on, so nothing is primed twice.
        if (timelineStartUs > mix.audibleStartUs) {
            // And what it sent into the room is still on its way through the ears' filters there.
            const drift::SpatialSends *sends = room.feed();
            const int echoes = sends ? room.state->bus.historyFrames() : 0;
            const int frames = wholeMicroseconds(source.primeFrames() + echoes, sampleRate);
            const drift::TimeUs startUs = timelineStartUs - samplesToUs(frames, sampleRate);
            QList<const drift::Clip *> trackLive;
            QList<const drift::Clip *> live;
            liveAdjustments(mix.trackLanes, startUs, trackLive);
            const size_t laneKey = adjustmentsForClip(trackLive, mix.clip, live);
            silence(spatial.input, frames);
            if (accumulateClipAudio(mix, startUs, frames, spatial.input.data(), live, laneKey)) {
                silence(spatial.output, frames);
                const int before = frames - echoes;
                source.process(spatial.input.constData(), before, room.sample - frames, motion, spatial.output.data(), nullptr);
                if (sends) {
                    const drift::SpatialSends history = sends->from(-echoes);
                    // The reverb starts with the block; what fed it before is primeSpatialRoom()'s business.
                    source.process(spatial.input.constData() + before * 2, echoes, room.sample - echoes, motion,
                                   spatial.output.data() + before * 2, &history);
                }
                spatial.tailLeft = source.tailFrames();
            }
        }
    }
    spatial.nextSample = room.sample + sampleCount;

    silence(spatial.input, sampleCount);
    if (accumulateClipAudio(mix, timelineStartUs, sampleCount, spatial.input.data(), blockLaneClips, blockLaneKey))
        spatial.tailLeft = source.tailFrames();
    else if (spatial.tailLeft > 0)
        spatial.tailLeft -= sampleCount;
    else
        return;

    silence(spatial.output, sampleCount);
    source.process(spatial.input.constData(), sampleCount, room.sample, motion, spatial.output.data(), room.feed());
    for (int i = 0; i < sampleCount; ++i) {
        const float left = spatial.output[i * 2];
        const float right = spatial.output[i * 2 + 1];
        mixBuffer[i * 2] += left;
        mixBuffer[i * 2 + 1] += right;
        *outPeakL = qMax(*outPeakL, qAbs(left));
        *outPeakR = qMax(*outPeakR, qAbs(right));
    }
}

bool hasPlacedClips(const drift::Project &project)
{
    bool found = false;
    project.forEachTrackList([&found](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips)
                found = found || (clip.enabled && clip.spatial.enabled);
        }
    });
    return found;
}

} // namespace

QVector<float> AudioMixer::readClipGainedAudio(const drift::Project &project, const drift::Track &track,
                                               const drift::Clip &clip, quint64 streamId,
                                               drift::TimeUs winStartUs, int outFrames, int sampleRate)
{
    drift::AudioTransitionEdge edge;
    if (!track.transitions.isEmpty())
        edge = drift::audioTransitionEdgeFor(track, clip, drift::sourceDurationForClip(project, clip));

    drift::ClipAudioRetimer retimer;
    QVector<float> out;
    readClipAudio(out, clip, streamId, winStartUs, outFrames, sampleRate, &retimer, {},
                  clip.timelineStart - edge.extendBeforeUs, clip.timelineEnd() + edge.extendAfterUs);
    if (outFrames <= 0)
        return out;

    const auto gainAt = [&](int frame) {
        const drift::TimeUs t =
            winStartUs + static_cast<drift::TimeUs>((static_cast<int64_t>(frame) * drift::kUsPerSecond) / sampleRate);
        return static_cast<float>(volumeForClip(clip, t) * transitionGainForClip(track, clip, t, edge)
                                  * clip.fadeMultiplier(t, edge.ownsIn, edge.ownsOut)
                                  * clip.audioEdgeMultiplier(t, edge.ownsIn, edge.ownsOut));
    };
    // Same control-point stepping as accumulateClipAudio.
    constexpr int kGainStep = 32;
    float gainA = gainAt(0);
    for (int start = 0; start < outFrames; start += kGainStep) {
        const int end = qMin(outFrames, start + kGainStep);
        const float gainB = end < outFrames ? gainAt(end) : gainAt(outFrames - 1);
        const int span = end < outFrames ? kGainStep : qMax(1, outFrames - 1 - start);
        const float slope = (gainB - gainA) / float(span);
        for (int i = start; i < end; ++i) {
            const float gain = gainA + slope * float(i - start);
            out[i * 2] *= gain;
            out[i * 2 + 1] *= gain;
        }
        gainA = gainB;
    }
    return out;
}

void AudioMixer::setProject(const drift::Project *project)
{
    if (m_project != project) {
        QMutexLocker locker(&m_clipAudioMutex);
        m_clipAudio.clear();
        m_spatialRoom.reset();
        m_blockEndUs = -1;
        // A snapshot of the previous project must not outlive the switch.
        QMutexLocker snapshotLocker(&m_snapshotMutex);
        m_snapshot.reset();
        m_snapshotSerial = 0;
    }
    m_project = project;
}

void AudioMixer::setSnapshot(std::shared_ptr<const drift::Project> snapshot, quint64 serial)
{
    if (snapshot && m_spatialEnabled && hasPlacedClips(*snapshot)) {
        // Read here what the audio thread would otherwise stop for.
        int rate = 0;
        {
            QMutexLocker locker(&m_clipAudioMutex);
            rate = m_blockRate;
        }
        drift::EarLibrary::instance().load(snapshot->spatialAudio().ears, rate > 0 ? rate : snapshot->sampleRate());
    }
    QMutexLocker locker(&m_snapshotMutex);
    m_snapshot = std::move(snapshot);
    m_snapshotSerial = m_snapshot ? serial : 0;
}

void AudioMixer::resetClipAudioState()
{
    {
        QMutexLocker locker(&m_clipAudioMutex);
        m_clipAudio.clear();
        m_spatialRoom.reset();
        m_blockEndUs = -1;
    }
    {
        QMutexLocker lock(&m_levelsMutex);
        m_trackLevels.clear();
        m_masterLevels = {0.0f, 0.0f};
        m_trackMeterPeaks.clear();
        m_masterMeterPeak = {0.0f, 0.0f};
    }
    // The decoders behind those clips are just as discontinuous. Their sequential fast path cannot
    // see a playhead move on its own — a forward seek shorter than its threshold reads as ordinary
    // playback — so it has to be told.
    ClipReaderPool::instance().resetAudioStreams();
}

namespace {

// Distinct from any clip id, which is always a UUID, so the bus can share the per-clip state hash
// and be torn down by resetClipAudioState() on seek along with everything else.
const QString &kMasterBusStateKey = drift::AudioSpectrumTap::kMasterBus;

// The audio-kind adjustments on each track's nested lanes append their effects to each of that
// track's clips, which is the audio mirror of how a video lane folds into the clip's own layer
// pass. Standalone ones are the master bus: an audio track has no z-order, so "everything below"
// simply means the whole mix, and every live one contributes to a single chain.
AudioMixer::AudioAdjustments collectAudioAdjustments(const drift::Project &project)
{
    AudioMixer::AudioAdjustments result;
    const QList<drift::Track> &tracks = project.tracks();
    for (int i = 0; i < tracks.size(); ++i) {
        const drift::Track &track = tracks.at(i);
        if (!track.isAdjustment() || track.muted || track.hidden)
            continue;
        QList<const drift::Clip *> *target = &result.masterBus;
        if (track.isAdjustmentLane()) {
            const int parent = drift::adjustmentLaneParentIndex(project, i);
            if (parent < 0)
                continue;
            target = &result.lanes[parent];
        }
        for (const drift::Clip &adjustment : track.clips) {
            if (adjustment.adjustmentKind == drift::AdjustmentKind::AudioEffects
                && !adjustment.audioEffects.isEmpty())
                target->append(&adjustment);
        }
    }
    return result;
}

} // namespace

void AudioMixer::mix(drift::TimeUs timelineStartUs, int sampleCount, int sampleRate,
                     float *interleavedStereoOut) const
{
    // Held for the whole block. The GUI thread keeps a reference to the previous snapshot until
    // the next swap, so letting go of this one here never frees a project on the audio thread.
    std::shared_ptr<const drift::Project> hold;
    quint64 serial = 0;
    {
        QMutexLocker locker(&m_snapshotMutex);
        hold = m_snapshot;
        serial = m_snapshotSerial;
    }
    const drift::Project *project = hold ? hold.get() : m_project;
    if (!interleavedStereoOut || sampleCount <= 0 || !project)
        return;

    std::memset(interleavedStereoOut, 0, static_cast<size_t>(sampleCount) * 2 * sizeof(float));

    const QList<drift::Track> &tracks = project->tracks();
    const bool anySolo = drift::anyTrackSoloed(tracks);

    // A snapshot's adjustments are fixed, so they are gathered once per serial; without one the
    // project can change between blocks and they are gathered every time.
    AudioAdjustments unsnapshotted;
    if (serial != 0 && m_adjustments.serial != serial) {
        m_adjustments = collectAudioAdjustments(*project);
        m_adjustments.serial = serial;
    } else if (serial == 0) {
        unsnapshotted = collectAudioAdjustments(*project);
    }
    const AudioAdjustments &adjustments = serial != 0 ? m_adjustments : unsnapshotted;
    QList<const drift::Clip *> live;
    QList<const drift::Clip *> trackLive;

    if (!m_spatialEars)
        m_spatialEars = std::make_shared<SpatialEars>();
    RoomMix room{.mutex = m_clipAudioMutex, .shared = m_spatialRoom, .ears = *m_spatialEars,
                 .earsId = project->spatialAudio().ears, .settings = {}, .state = {}, .sends = {}};
    {
        QMutexLocker locker(&m_clipAudioMutex);
        if (m_blockEndUs < 0 || m_blockRate != sampleRate
            || qAbs(timelineStartUs - m_blockEndUs) > kTimelineGapToleranceUs)
            m_nextSample = (timelineStartUs * sampleRate + drift::kUsPerSecond / 2) / drift::kUsPerSecond;
        room.sample = m_nextSample;
        room.state = m_spatialRoom;
        m_nextSample += sampleCount;
        m_blockEndUs = timelineStartUs + framesToUs(sampleCount, sampleRate);
        m_blockRate = sampleRate;
    }
    room.sampleCount = sampleCount;
    room.sampleRate = sampleRate;
    room.settings.output = project->spatialAudio().output;
    room.settings.room = drift::spatialRoom(project->spatialAudio().room);
    const auto accumulate = [&](const drift::Track &track, const drift::Clip &clip,
                                const QList<const drift::Clip *> &lanes, float *peakL, float *peakR) {
        const size_t laneKey = adjustmentsForClip(trackLive, clip, live);
        ClipMix clipMix{.project = *project, .track = track, .clip = clip, .sampleRate = sampleRate,
                        .stateMutex = m_clipAudioMutex, .clipAudio = m_clipAudio, .trackLanes = lanes,
                        .streamSalt = m_streamSalt, .depth = m_depth, .snapshotSerial = serial,
                        .spatialEnabled = m_spatialEnabled, .spectrumTap = m_spectrumTap, .edge = {}, .state = {}};
        if (!clipMix.begin())
            return;
        if (clipMix.placed())
            accumulatePlacedClip(clipMix, room, timelineStartUs, sampleCount, interleavedStereoOut, live, laneKey,
                                 peakL, peakR);
        else
            accumulateClipAudio(clipMix, timelineStartUs, sampleCount, interleavedStereoOut, live, laneKey, peakL, peakR);
    };

    QHash<int, QPair<float, float>> newTrackLevels;
    for (int ti = 0; ti < tracks.size(); ++ti) {
        const drift::Track &track = tracks.at(ti);
        if (!drift::trackAudible(track, anySolo))
            continue;

        // Adjustment tracks carry no audio of their own: a lane's effects reach the mix through
        // the clips it modifies, a standalone one through the master bus below.
        if (track.isAdjustment())
            continue;

        const QList<const drift::Clip *> lanes = adjustments.lanes.value(ti);
        liveAdjustments(lanes, timelineStartUs, trackLive);

        float peakL = 0.0f;
        float peakR = 0.0f;
        if (track.type == drift::TrackType::Audio) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.enabled)
                    accumulate(track, clip, lanes, &peakL, &peakR);
            }
        } else if (track.type == drift::TrackType::Video) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.enabled && (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Composite)
                    && !clip.suppressEmbeddedAudio)
                    accumulate(track, clip, lanes, &peakL, &peakR);
            }
        }
        newTrackLevels.insert(ti, {peakL, peakR});
    }

    room.finish(interleavedStereoOut);

    // The master bus runs on the summed mix, before the limiter — an adjustment that raises level
    // must still be caught by the soft clip rather than sitting outside it.
    const size_t busKey = liveAdjustments(adjustments.masterBus, timelineStartUs, live);
    if (!live.isEmpty()) {
        std::shared_ptr<ClipAudioState> statePtr;
        {
            // Keyed like a clip so resetClipAudioState() tears the bus down on seek along with
            // everything else; the id cannot collide with a clip's UUID.
            QMutexLocker locker(&m_clipAudioMutex);
            statePtr = m_clipAudio.value(kMasterBusStateKey);
            if (!statePtr) {
                statePtr = std::make_shared<ClipAudioState>();
                m_clipAudio.insert(kMasterBusStateKey, statePtr);
            }
        }
        drift::AudioEffectRack &rack = statePtr->rack;

        const drift::TimeUs lastEndUs = rack.lastTimelineEndUs();
        const bool continuous = lastEndUs >= 0
                                && qAbs(timelineStartUs - lastEndUs) <= kTimelineGapToleranceUs;

        ClipAudioState &state = *statePtr;
        if (serial == 0 || state.effectSpecsSerial != serial || state.effectSpecsKey != busKey) {
            state.effectSpecs.clear();
            for (const drift::Clip *adjustment : std::as_const(live))
                state.effectSpecs += audioEffectSpecsFor(adjustment->audioEffects, adjustment->timelineStart);
            state.effectSpecsSerial = serial;
            state.effectSpecsKey = busKey;
        }
        bool rebuilt = false;
        const bool active = rack.configure(state.effectSpecs, sampleRate, &rebuilt);
        // No preroll here, unlike a clip: the bus's input is the mix itself, which cannot be
        // re-read for the window before this block without re-running every clip. A tail on the
        // master therefore opens cold after a seek.
        if (active && (!continuous || rebuilt))
            rack.reset(timelineStartUs);
        if (active)
            rack.process(interleavedStereoOut, sampleCount, timelineStartUs);
        if (m_spectrumTap.wants(kMasterBusStateKey))
            m_spectrumTap.write(interleavedStereoOut, sampleCount, timelineStartUs, sampleRate);
    }

    if (m_masterMuted) {
        std::memset(interleavedStereoOut, 0, static_cast<size_t>(sampleCount) * 2 * sizeof(float));
    } else {
        const float mGain = static_cast<float>(qMax(0.0, m_masterVolume));
        if (!qFuzzyCompare(mGain, 1.0f)) {
            for (int i = 0; i < sampleCount * 2; ++i)
                interleavedStereoOut[i] *= mGain;
        }
        if (m_masterClipEnabled) {
            for (int i = 0; i < sampleCount * 2; ++i)
                interleavedStereoOut[i] = softClip(interleavedStereoOut[i]);
        }
    }

    float mPeakL = 0.0f;
    float mPeakR = 0.0f;
    for (int i = 0; i < sampleCount; ++i) {
        mPeakL = qMax(mPeakL, qAbs(interleavedStereoOut[i * 2]));
        mPeakR = qMax(mPeakR, qAbs(interleavedStereoOut[i * 2 + 1]));
    }

    {
        QMutexLocker lock(&m_levelsMutex);
        for (auto it = newTrackLevels.cbegin(); it != newTrackLevels.cend(); ++it) {
            QPair<float, float> &peak = m_trackMeterPeaks[it.key()];
            peak.first = qMax(peak.first, it.value().first);
            peak.second = qMax(peak.second, it.value().second);
        }
        m_trackLevels = std::move(newTrackLevels);
        m_masterLevels = {mPeakL, mPeakR};
        m_masterMeterPeak.first = qMax(m_masterMeterPeak.first, mPeakL);
        m_masterMeterPeak.second = qMax(m_masterMeterPeak.second, mPeakR);
    }
}

void AudioMixer::primeSpatialRoom(drift::TimeUs startUs, int sampleRate) const
{
    std::shared_ptr<const drift::Project> hold;
    {
        QMutexLocker locker(&m_snapshotMutex);
        hold = m_snapshot;
    }
    const drift::Project *project = hold ? hold.get() : m_project;
    if (!project || !m_spatialEnabled || project->spatialAudio().room == drift::SpatialRoomPreset::None
        || !hasPlacedClips(*project))
        return;
    drift::SpatialRoomBus bus;
    bus.prepare(sampleRate);
    bus.setRoom(drift::spatialRoom(project->spatialAudio().room));
    const int64_t start = (startUs * sampleRate + drift::kUsPerSecond / 2) / drift::kUsPerSecond;
    constexpr int kFrames = 4096;
    QVector<float> unheard(kFrames * 2);
    for (int64_t left = qMin<int64_t>(start, wholeMicroseconds(bus.primeFrames(), sampleRate)); left > 0;) {
        const int count = static_cast<int>(qMin<int64_t>(left, kFrames));
        mix(startUs - (samplesToUs(start, sampleRate) - samplesToUs(start - left, sampleRate)), count, sampleRate,
            unheard.data());
        left -= count;
    }
}

drift::TimeUs AudioMixer::tailEndUs(const drift::Project &project, drift::TimeUs endUs, int sampleRate)
{
    AudioMixer mixer;
    mixer.setMasterClipEnabled(false);
    mixer.setProject(&project);
    drift::TimeUs longestUs = kMaxRingUs;
    if (hasPlacedClips(project)) {
        drift::SpatialRoomBus bus;
        bus.prepare(sampleRate);
        bus.setRoom(drift::spatialRoom(project.spatialAudio().room));
        longestUs += kSpatialTailUs + framesToUs(bus.tailFrames(), sampleRate);
        mixer.primeSpatialRoom(endUs, sampleRate);
    }
    constexpr int kFrames = 4096;
    QVector<float> block(kFrames * 2);
    int64_t last = 0;
    for (int64_t done = 0; framesToUs(static_cast<int>(done), sampleRate) < longestUs; done += kFrames) {
        mixer.mix(endUs + framesToUs(static_cast<int>(done), sampleRate), kFrames, sampleRate, block.data());
        for (int i = 0; i < kFrames; ++i) {
            if (qMax(std::fabs(block[i * 2]), std::fabs(block[i * 2 + 1])) >= kRingSilence)
                last = done + i + 1;
        }
    }
    return endUs + framesToUs(static_cast<int>(last), sampleRate);
}

QList<float> AudioMixer::takeMeterPeaks(const QList<int> &trackIndexes) const
{
    QList<float> out;
    out.reserve(2 + trackIndexes.size() * 2);
    QMutexLocker lock(&m_levelsMutex);
    out.append(m_masterMeterPeak.first);
    out.append(m_masterMeterPeak.second);
    for (int trackIndex : trackIndexes) {
        const QPair<float, float> peak = m_trackMeterPeaks.value(trackIndex, {0.0f, 0.0f});
        out.append(peak.first);
        out.append(peak.second);
    }
    m_trackMeterPeaks.clear();
    m_masterMeterPeak = {0.0f, 0.0f};
    return out;
}

QPair<float, float> AudioMixer::trackLevels(int trackIndex) const
{
    QMutexLocker lock(&m_levelsMutex);
    return m_trackLevels.value(trackIndex, {0.0f, 0.0f});
}

QPair<float, float> AudioMixer::masterLevels() const
{
    QMutexLocker lock(&m_levelsMutex);
    return m_masterLevels;
}
