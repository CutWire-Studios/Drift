#include "engine/compositor/FrameCompositor.h"

#include "engine/audio/analysis/AudioFrameAnalysis.h"
#include "engine/decode/probe/StillImage.h"

#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/render3d/DepthRelief.h"
#include "engine/packages/effects/EffectCatalog.h"
#include "engine/compositor/effects/EffectProcessor.h"
#include "engine/face/tracking/FaceTrack.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/compositor/ScriptedText.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "core/project/sources/GeneratorKinds.h"
#include "engine/compositor/PreviewStream.h"
#include "engine/encode/bake/BakeReader.h"
#include "engine/gpu/effects/GpuEffectExecutor.h"
#include "engine/compositor/layers/MaskApplier.h"
#include "engine/decode/probe/MediaProbe.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/render2d/text/TextLayout.h"
#include "engine/compositor/layers/TransformLayer.h"
#include "engine/compositor/SourceFrameCrop.h"
#include "core/text/animation/TextAnimationPreset.h"
#include "engine/packages/animations/AnimationCatalog.h"
#include "engine/packages/transitions/TransitionCatalog.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/text/TextSolidDraw.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"
#include "engine/render3d/splats/SplatAsset.h"
#include "engine/render3d/scene/EnvironmentMap.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/procedural/ProceduralTrace.h"
#include "engine/render2d/vector/VectorClipRenderer.h"
#include "engine/render2d/pdf/PdfClipRenderer.h"
#include "core/project/clip/Clip.h"
#include "core/animation/ClipAnimation.h"
#include "core/project/media/MediaAsset.h"
#include "core/shapes/ShapePath.h"
#include "core/project/SubtitleCue.h"
#include "core/text/CaptionPages.h"
#include <QRegularExpression>
#include "core/base/Time.h"
#include "core/edit/TimelineOps.h"
#include "core/project/Transition.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/generators/SkiaGeneratorPainter.h"
#include "engine/render2d/shapes/SkiaShapePainter.h"
#include "engine/render2d/text/SkiaTextPainter.h"
#endif

#include <QBrush>
#include <QColor>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QImageReader>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <cmath>
#include <QtMath>

#include <atomic>
#include <map>
#include <vector>
#include <type_traits>
#include <unordered_map>

// What prepare() last did for each clip's frame history, so the frames a "historyExact" effect
// needs are decoded only when the GPU ring cannot already hold them. It mirrors ClipHistory's
// stepping from FrameHistory.cpp (same frame: repeat, the next one or two: advance, else restart),
// and is only a hint: the ring seeds just the frames it is actually missing.
struct ExactHistoryTracker
{
    struct Entry
    {
        qint64 lastFrame = 0;
        int have = 0;
        quint64 serial = 0;
    };
    QMutex mutex;
    std::map<std::pair<quint64, quint64>, Entry> entries;
    std::map<quint64, quint64> serials;
};

namespace {

// RenderOptions::allowProxies for the prepare() running on this thread. Preview and export can
// composite concurrently on different threads, and the flag is needed several helpers deep, so
// it rides a thread_local rather than every helper's signature.
thread_local bool t_allowProxies = false;

struct AllowProxiesScope
{
    explicit AllowProxiesScope(bool allow) : previous(t_allowProxies) { t_allowProxies = allow; }
    ~AllowProxiesScope() { t_allowProxies = previous; }
    bool previous;
};

// RenderOptions::exporting for the prepare() running on this thread: procedural scripts get the
// export wall-clock limit.
thread_local bool t_exporting = false;

struct ExportingScope
{
    explicit ExportingScope(bool exporting) : previous(t_exporting) { t_exporting = exporting; }
    ~ExportingScope() { t_exporting = previous; }
    bool previous;
};

// Mixed into every decode stream id while a composite's timeline is being read. The pool keeps
// one cursor per stream id, so without it two instances of one composite (or one instance and
// the composite's own tab) would share a cursor for each inner clip and seek it back and forth.
thread_local quint64 t_streamSalt = 0;
// The frame-history scope of the prepare() running on this thread (GpuLayer::historyScope).
thread_local quint64 t_historyScope = 0;

struct HistoryScope
{
    explicit HistoryScope(quint64 scope) : previous(t_historyScope) { t_historyScope = scope; }
    ~HistoryScope() { t_historyScope = previous; }
    quint64 previous;
};

// The tracker, scope and scrub flag of the prepare() running on this thread.
thread_local ExactHistoryTracker *t_exactTracker = nullptr;
thread_local quint64 t_exactSerial = 0;
thread_local bool t_exactApproximate = false;

struct ExactHistoryScope
{
    ExactHistoryScope(ExactHistoryTracker *tracker, quint64 scope, bool approximate)
        : previousTracker(t_exactTracker), previousSerial(t_exactSerial),
          previousApproximate(t_exactApproximate)
    {
        t_exactTracker = tracker;
        t_exactApproximate = approximate;
        if (!tracker)
            return;
        QMutexLocker lock(&tracker->mutex);
        t_exactSerial = ++tracker->serials[scope];
        // A clip that sat out the last composite lost its ring with it (HistoryComposite).
        for (auto it = tracker->entries.begin(); it != tracker->entries.end();) {
            if (it->first.first == scope && it->second.serial + 1 < t_exactSerial)
                it = tracker->entries.erase(it);
            else
                ++it;
        }
    }
    ~ExactHistoryScope()
    {
        t_exactTracker = previousTracker;
        t_exactSerial = previousSerial;
        t_exactApproximate = previousApproximate;
    }
    ExactHistoryTracker *previousTracker;
    quint64 previousSerial;
    bool previousApproximate;
};

// Sequences being rendered on this thread, outermost first.
thread_local QStringList t_sequenceChain;
// Nested timelines already resolved for the frame prepare() is building.
thread_local QHash<QString, std::shared_ptr<const drift::Project>> *t_nestedViews = nullptr;

constexpr int kMaxCompositeDepth = 4;
// How far ahead of the first frame a clip needs its decoder opens: covers a cold 4K software
// seek or a MediaCodec open, a few hundred ms each.
constexpr drift::TimeUs kClipLookaheadUs = 1'000'000;

quint64 streamIdFor(const QString &clipId)
{
    return ClipReaderPool::streamIdForClip(clipId) ^ t_streamSalt;
}

struct NestedScope
{
    explicit NestedScope(const drift::Clip &instance) : NestedScope(instance.id, instance.sequenceId) {}
    NestedScope(const QString &instanceId, const QString &sequenceId) : previousSalt(t_streamSalt)
    {
        t_streamSalt = qHashMulti(t_streamSalt, instanceId);
        t_sequenceChain.append(sequenceId);
    }
    ~NestedScope()
    {
        t_streamSalt = previousSalt;
        t_sequenceChain.removeLast();
    }
    quint64 previousSalt;
};

// A track input decodes its source clip under a stream id of its own. The source track draws that
// same clip at the same instant, and sharing its cursor would seek the decoder back and forth.
struct TrackInputScope
{
    TrackInputScope() : previousSalt(t_streamSalt)
    {
        t_streamSalt = qHashMulti(t_streamSalt, QStringLiteral("track-input"));
    }
    ~TrackInputScope() { t_streamSalt = previousSalt; }
    quint64 previousSalt;
};

// The timeline a composite clip plays, or null when there is none or reading it would recurse.
const drift::Project *nestedProject(const drift::Project &parent, const QString &sequenceId)
{
    if (sequenceId.isEmpty() || !parent.hasSequence(sequenceId)
        || t_sequenceChain.contains(sequenceId) || t_sequenceChain.size() >= kMaxCompositeDepth)
        return nullptr;
    if (!t_nestedViews)
        return nullptr;
    auto it = t_nestedViews->constFind(sequenceId);
    if (it == t_nestedViews->constEnd()) {
        it = t_nestedViews->insert(
            sequenceId, std::make_shared<const drift::Project>(parent.sequenceView(sequenceId)));
    }
    return it->get();
}

const drift::Project *nestedProject(const drift::Project &parent, const drift::Clip &clip)
{
    return nestedProject(parent, clip.sequenceId);
}

struct NestedViewsScope
{
    explicit NestedViewsScope(QHash<QString, std::shared_ptr<const drift::Project>> &views)
        : previous(t_nestedViews)
    {
        t_nestedViews = &views;
    }
    ~NestedViewsScope() { t_nestedViews = previous; }
    QHash<QString, std::shared_ptr<const drift::Project>> *previous;
};

// The source time a mask's media is read at. Deliberately the *host clip's* source time, not the
// mask adjustment's own span: a segmentation matte is traced from one clip's source range, so a
// later head-trim (which moves srcIn but not mediaSrcOffsetUs) or a speed change would otherwise
// slide the coverage off the picture. Every reader of a media mask must agree on this number, or
// the warm request and the composite read land on different frames.
//
// MaskMediaTimeBase::Adjustment is for media that is not traced from the host (a hand-placed
// matte video): it plays from the adjustment's own start, immune to the host's trim and speed.
drift::TimeUs maskMediaSourceUs(const drift::Clip &host, const drift::Mask &mask,
                                drift::TimeUs adjustmentStartUs, drift::TimeUs adjustmentSrcInUs,
                                drift::TimeUs timelineUs)
{
    // srcIn rides along because a split or head-trim moves the adjustment's start without moving
    // its offset; without it the tail would replay the matte from frame 0.
    if (mask.mediaTimeBase == drift::MaskMediaTimeBase::Adjustment)
        return qMax<drift::TimeUs>(0, timelineUs - adjustmentStartUs + adjustmentSrcInUs + mask.mediaSrcOffsetUs);
    return qMax<drift::TimeUs>(0, host.timelineToSourceUs(timelineUs) - mask.mediaSrcOffsetUs);
}

// A mask's media can be a still as easily as a video, and the two decode through different paths.
// Suffix rather than header sniffing: this is consulted per clip per frame, and a stat plus a
// header read on every one of them would cost more than the answer is worth.
bool maskMediaIsStillImage(const QString &path)
{
    // Off the shared suffix list, not QImageReader::supportedImageFormats(). Deriving it from the
    // deployed plugins meant a build without qtimageformats classified a .webp mask as *video* and
    // handed it to FFmpeg — which decoded it, so masks quietly worked on exactly the builds where
    // image clips rendered as nothing. Same answer everywhere now; decodedStillImage has its own
    // FFmpeg fallback for the formats Qt cannot take.
    static const QSet<QString> suffixes = [] {
        QSet<QString> out;
        for (const QString &suffix : drift::imageExtensions())
            out.insert(suffix.toLower());
        return out;
    }();
    const qsizetype dot = path.lastIndexOf(QLatin1Char('.'));
    if (dot < 0)
        return false;
    return suffixes.contains(path.mid(dot + 1).toLower());
}

// Length of a looping mask video. Probing opens the file, which is far too expensive to repeat per
// frame, so the answer is cached per path — keyed on mtime and size like decodedStillImage, since
// the same path can hold different media over time.
drift::TimeUs maskMediaDurationUs(const QString &path)
{
    struct Entry
    {
        qint64 mtimeMs = 0;
        qint64 fileSize = 0;
        drift::TimeUs durationUs = 0;
    };
    static QMutex mutex;
    static std::unordered_map<QString, Entry> cache;

    const QFileInfo info(path);
    if (!info.exists())
        return 0;

    const QMutexLocker lock(&mutex);
    const auto it = cache.find(path);
    if (it != cache.end() && it->second.mtimeMs == info.lastModified().toMSecsSinceEpoch()
        && it->second.fileSize == info.size()) {
        return it->second.durationUs;
    }

    const MediaInfo probed = MediaProbe::probe(path);
    Entry entry;
    entry.mtimeMs = info.lastModified().toMSecsSinceEpoch();
    entry.fileSize = info.size();
    entry.durationUs = drift::TimeUs(probed.durationUs);
    cache[path] = entry;
    return entry.durationUs;
}

// maskMediaSourceUs, folded into the media's length for a looping mask video. The coverage read,
// its sidecar and the warm-up all use this, so the warm lands on the frame the read asks for.
drift::TimeUs maskMediaTimeUs(const drift::Clip &host, const drift::Mask &mask,
                              drift::TimeUs adjustmentStartUs, drift::TimeUs adjustmentSrcInUs,
                              drift::TimeUs timelineUs)
{
    drift::TimeUs mediaUs = maskMediaSourceUs(host, mask, adjustmentStartUs, adjustmentSrcInUs, timelineUs);
    if (mask.mediaLoop && !maskMediaIsStillImage(mask.mediaPath)) {
        // Wrapping needs the media's length, which only a probe knows; asking for it per frame is
        // a cache hit after the first.
        const drift::TimeUs span = maskMediaDurationUs(mask.mediaPath);
        if (span > 0)
            mediaUs = ((mediaUs % span) + span) % span;
    }
    return mediaUs;
}

// The media masks one clip's lanes contribute at `timelineUs`, with the stream id each decodes under.
template <typename Visit>
void forEachLaneMediaMask(const drift::Project &project, int trackIndex, const drift::Clip &clip,
                          drift::TimeUs timelineUs, Visit &&visit)
{
    for (const drift::LaneMask &laneMask : drift::laneMasksAt(project, trackIndex, timelineUs, clip.id)) {
        if (laneMask.mask.isMedia() || laneMask.mask.isSequence())
            visit(clip, laneMask.mask, streamIdFor(laneMask.adjustmentId), laneMask.adjustmentStartUs,
                  laneMask.adjustmentSrcInUs);
    }
}

// An adjacent-clip transition draws both clips across a window centred on the cut, so each is on
// screen for part of it outside its own range, where containsTime says it is not.
QSet<QString> activeTransitionClipIds(const drift::Track &track, drift::TimeUs timelineUs)
{
    drift::TimeUs startUs = 0;
    drift::TimeUs endUs = 0;
    const drift::Transition *transition = drift::activeTransitionAt(track, timelineUs, startUs, endUs);
    if (!transition)
        return {};
    const drift::Clip *from = drift::clipById(track, transition->fromClipId);
    const drift::Clip *to = drift::clipById(track, transition->toClipId);
    if ((from && !from->enabled) || (to && !to->enabled))
        return {};
    return {transition->fromClipId, transition->toClipId};
}

// Visit every (host clip, media mask) pair that contributes at `timelineUs`, with the stream id
// the mask's media decodes under. Shared by the two collectors below and mirrored by
// buildGpuLayer, so retention, warming and the composite cannot disagree about what is read.
//
// The stream id is the *adjustment's*, not the host's: the pool keys workers by path but the
// cursor by stream id, so reusing the host's id would make the coverage fight the host's own
// media read for one cursor.
template <typename Visit>
void forEachMediaMask(const drift::Project &project, drift::TimeUs timelineUs, Visit &&visit)
{
    const QList<drift::Track> &tracks = project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        const drift::Track &track = tracks.at(t);
        if (track.hidden)
            continue;
        // A lane's masks are gathered through the track they are nested in, where the host clips
        // that give them a source time live.
        if (track.isAdjustmentLane())
            continue;

        if (track.isAdjustment()) {
            // Standalone: it masks the canvas snapshot, so it is its own host.
            for (const drift::Clip &clip : track.clips) {
                if (clip.adjustmentKind != drift::AdjustmentKind::Mask)
                    continue;
                if (!clip.activeAt(timelineUs) || !(clip.mask.isMedia() || clip.mask.isSequence()))
                    continue;
                visit(clip, clip.mask, streamIdFor(clip.id), clip.timelineStart, clip.srcIn);
            }
            continue;
        }

        const QSet<QString> transitionClipIds = activeTransitionClipIds(track, timelineUs);
        for (const drift::Clip &clip : track.clips) {
            if (clip.activeAt(timelineUs) || transitionClipIds.contains(clip.id))
                forEachLaneMediaMask(project, t, clip, timelineUs, visit);
        }
    }
}

// Where the timeline first draws `clip`: its start, or earlier when a transition leads into it.
drift::TimeUs firstDrawnUs(const drift::Track &track, const drift::Clip &clip)
{
    drift::TimeUs firstUs = clip.timelineStart;
    for (const drift::Transition &transition : track.transitions) {
        drift::TimeUs startUs = 0;
        drift::TimeUs endUs = 0;
        if (transition.toClipId == clip.id && drift::transitionWindow(track, transition, startUs, endUs))
            firstUs = qMin(firstUs, startUs);
    }
    return firstUs;
}

QList<drift::Effect> resolvedClipEffects(const drift::Clip &clip, drift::TimeUs clipTimeUs);
QList<drift::Effect> laneAdjustmentEffects(const drift::Project &project, int trackIndex,
                                           drift::TimeUs timelineUs, const QString &hostClipId);

// The clip a track or trackMask param reads at `timelineUs`: the one on the named track whose range
// holds that instant, hidden tracks included. Where a transition overlaps, the outgoing clip wins.
struct TrackInput
{
    const drift::Clip *clip = nullptr;
    int trackIndex = -1;
};

// Null for an empty or unknown id, an audio or adjustment track, and a gap.
TrackInput trackInputAt(const drift::Project &project, const QString &trackId, drift::TimeUs timelineUs)
{
    if (trackId.isEmpty())
        return {};
    const QList<drift::Track> &tracks = project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        const drift::Track &track = tracks.at(t);
        if (track.id != trackId)
            continue;
        if (track.type == drift::TrackType::Audio || track.isAdjustment())
            return {};
        TrackInput found;
        for (const drift::Clip &clip : track.clips) {
            if (clip.type == drift::ClipType::Adjustment || !clip.activeAt(timelineUs))
                continue;
            if (!found.clip || clip.timelineStart < found.clip->timelineStart)
                found = {&clip, t};
        }
        return found;
    }
    return {};
}

// One track or trackMask param on a clip's effect chain.
struct TrackParamRead
{
    QString key; // GpuLayer::trackInputs key, "<effect index>/<param key>"
    TrackInput input;
    bool mask = false;
};

QList<TrackParamRead> trackParamReads(const drift::Project &project, const QList<drift::Effect> &chain,
                                      drift::TimeUs timelineUs)
{
    QList<TrackParamRead> reads;
    for (int i = 0; i < chain.size(); ++i) {
        const drift::Effect &effect = chain.at(i);
        const EffectPresetEntry *def = effect.catalogId.isEmpty() ? nullptr : effectDefForId(effect.catalogId);
        if (!def || !def->isGpu || !def->gpu.valid)
            continue;
        for (const drift::GpuSamplerParam &sampler : def->gpu.samplerParams) {
            if (sampler.type != drift::EffectParamType::Track
                && sampler.type != drift::EffectParamType::TrackMask)
                continue;
            const QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
            reads.append(TrackParamRead{
                QStringLiteral("%1/%2").arg(i).arg(sampler.key),
                trackInputAt(project, params.value(sampler.key).toString(), timelineUs),
                sampler.type == drift::EffectParamType::TrackMask});
        }
    }
    return reads;
}

// Every track param a plain clip on a visible track reads at `timelineUs`, with the chain
// buildGpuScene draws for it. Transition sides and adjustments carry no track inputs, so they are
// skipped as hosts too.
template <typename Visit>
void forEachTrackParamRead(const drift::Project &project, drift::TimeUs timelineUs, Visit &&visit)
{
    const QList<drift::Track> &tracks = project.tracks();
    for (int t = 0; t < tracks.size(); ++t) {
        const drift::Track &track = tracks.at(t);
        if (track.hidden || track.isAdjustment() || track.type == drift::TrackType::Audio)
            continue;

        const QSet<QString> transitionClipIds = activeTransitionClipIds(track, timelineUs);
        for (const drift::Clip &clip : track.clips) {
            if (transitionClipIds.contains(clip.id) || !clip.activeAt(timelineUs)
                || clip.type == drift::ClipType::Adjustment) {
                continue;
            }
            const QList<drift::Effect> chain =
                resolvedClipEffects(clip, timelineUs - clip.timelineStart)
                + laneAdjustmentEffects(project, t, timelineUs, clip.id);
            for (const TrackParamRead &read : trackParamReads(project, chain, timelineUs)) {
                if (read.input.clip)
                    visit(read);
            }
        }
    }
}

// Where a text block's video fill is decoded: the stream it owns and the bound it is decoded at.
struct TextFillRead
{
    const drift::Project *project = nullptr;
    QString clipId; // each video layer owns the stream <clipId>/textfill/<layer index>
    int width = 0;
    int height = 0;
    drift::TimeUs startUs = 0; // timeline time the video starts playing at: the clip's, so it runs through cues
};

// The text-fill video's frame at `localUs` into the text's window, for the layer `video` fills from.
drift::TimeUs textFillSourceUs(const QString &path, const drift::TextTexture &texture, drift::TimeUs localUs)
{
    return drift::textVideoSourceUs(texture, localUs, maskMediaDurationUs(path));
}

quint64 textFillStreamId(const QString &clipId, int layerIndex)
{
    return streamIdFor(clipId + QStringLiteral("/textfill/") + QString::number(layerIndex));
}

void collectActivePaths(const drift::Project *project, drift::TimeUs timelineUs, QSet<QString> &videoPaths,
                        QSet<QString> &audioPaths)
{
    if (!project)
        return;

    // Retained separately from clip.path: mask media has its own reader, and dropping it here
    // would tear the worker down and re-open the file every frame.
    const auto retainMask = [&](const drift::Clip &, const drift::Mask &mask, quint64,
                                drift::TimeUs adjustmentStartUs, drift::TimeUs adjustmentSrcInUs) {
        if (mask.isSequence()) {
            if (const drift::Project *nested = nestedProject(*project, mask.sequenceId)) {
                const NestedScope scope(QString(), mask.sequenceId);
                QSet<QString> mutedAudio;
                collectActivePaths(nested,
                                   qMax<drift::TimeUs>(0, timelineUs - adjustmentStartUs + adjustmentSrcInUs
                                                              + mask.mediaSrcOffsetUs),
                                   videoPaths, mutedAudio);
            }
            return;
        }
        videoPaths.insert(mask.mediaPath);
        if (!mask.mediaFgrPath.isEmpty() && !mask.invert)
            videoPaths.insert(mask.mediaFgrPath);
    };
    forEachMediaMask(*project, timelineUs, retainMask);

    forEachTrackParamRead(*project, timelineUs, [&](const TrackParamRead &read) {
        const drift::Clip &source = *read.input.clip;
        if (source.type == drift::ClipType::Video && !source.path.isEmpty())
            videoPaths.insert(drift::videoReadPath(source, t_allowProxies));
        if (read.mask)
            forEachLaneMediaMask(*project, read.input.trackIndex, source, timelineUs, retainMask);
    });

    for (const drift::Track &track : project->tracks()) {
        if (track.hidden)
            continue;

        const QSet<QString> transitionClipIds = activeTransitionClipIds(track, timelineUs);
        for (const drift::Clip &clip : track.clips) {
            if (!clip.enabled || (!clip.containsTime(timelineUs) && !transitionClipIds.contains(clip.id)))
                continue;

            if (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle) {
                for (int l : drift::videoFillLayerIndices(clip.textStyle.layers))
                    videoPaths.insert(project->textureSourcePath(clip.textStyle.layers.at(l).paint.texture));
                continue;
            }

            // A composite and its separated audio both read the nested timeline.
            if (!clip.sequenceId.isEmpty()) {
                if (const drift::Project *nested = nestedProject(*project, clip)) {
                    const NestedScope scope(clip);
                    collectActivePaths(nested, clip.timelineToSourceUs(timelineUs), videoPaths,
                                       audioPaths);
                }
                continue;
            }

            if (clip.path.isEmpty())
                continue;
            // A vector clip's path is a .json/.svg, a model clip's a .glb and a PDF clip's a .pdf
            // the decoders must never open.
            if (clip.type == drift::ClipType::Shape || clip.type == drift::ClipType::Vector
                || clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Pdf
                || clip.type == drift::ClipType::Procedural || clip.type == drift::ClipType::Generator)
                continue;

            if ((track.type == drift::TrackType::Video || track.type == drift::TrackType::Shape)
                && clip.type != drift::ClipType::Text) {
                // The reversed proxy, when there is one, is what the composite actually reads —
                // retaining clip.path instead would tear down the proxy's worker every frame.
                videoPaths.insert(drift::videoReadPath(clip, t_allowProxies));
            }
            if (track.type == drift::TrackType::Audio
                || (track.type == drift::TrackType::Video && clip.type == drift::ClipType::Video)) {
                audioPaths.insert(clip.path);
            }
        }
    }
}

double maxTrackValue(const drift::KeyframeTrack<double> &track, double defaultValue)
{
    if (track.isEmpty())
        return defaultValue;
    double value = 0.0;
    for (const drift::Keyframe<double> &key : track.keyframes())
        value = qMax(value, key.value);
    return value;
}

// The largest rect the clip ever reaches, in canvas pixels: a function of the keys, not the time,
// so everything sized from it keeps one size across a zoom.
QSize largestClipRect(const drift::Clip &clip, int projectWidth, int projectHeight, double renderScale)
{
    return QSize(
        qCeil((clip.frameW > 0.0 ? clip.frameW : projectWidth) * maxTrackValue(clip.scaleX, 1.0) * renderScale),
        qCeil((clip.frameH > 0.0 ? clip.frameH : projectHeight) * maxTrackValue(clip.scaleY, 1.0) * renderScale));
}

// Media bounded by the canvas alone goes soft once a scale key zooms past it (#384). Bound it by
// the largest rect the clip ever reaches instead, so the still cache and the decoder's frame cache
// keep one size across the zoom. The edge cap keeps the upload under the texture limits that are
// common on each platform.
QSize decodeBoundForClip(const drift::Clip &clip, int projectWidth, int projectHeight, double renderScale,
                       int canvasWidth, int canvasHeight)
{
#ifdef Q_OS_ANDROID
    constexpr int kMaxEdge = 4096;
#else
    constexpr int kMaxEdge = 16384;
#endif
    const QSize largest = largestClipRect(clip, projectWidth, projectHeight, renderScale);
    return QSize(qMax(canvasWidth, qMin(largest.width(), kMaxEdge)),
                 qMax(canvasHeight, qMin(largest.height(), kMaxEdge)));
}

// Every video frame this composite will need, so the readers can decode them
// concurrently on their own threads instead of one clip at a time on ours.
//
// With `lookaheadUs` set, a video clip first drawn within that much of `timelineUs` is warmed at
// its first frame too. Otherwise its decoder only opens on the frame that needs it, and a cold open
// and seek of a 4K file stalls playback for a few hundred ms at every cut and transition.
QList<ClipReaderPool::VideoRequest> collectVideoRequests(const drift::Project *project,
                                                         drift::TimeUs timelineUs, int maxWidth,
                                                         int maxHeight, double renderScale,
                                                         drift::TimeUs lookaheadUs)
{
    QList<ClipReaderPool::VideoRequest> requests;
    if (!project)
        return requests;
    // Same bound buildGpuLayer decodes at, or the warmed frame would be the wrong size.
    const auto boundFor = [&](const drift::Clip &clip) {
        return decodeBoundForClip(clip, project->width(), project->height(), renderScale, maxWidth,
                                  maxHeight);
    };

    // Mask media decodes like any other video, so warm it alongside the sources rather than
    // stalling the composite on a serial read later.
    const auto warmMask = [&](const drift::Clip &host, const drift::Mask &mask, quint64 streamId,
                              drift::TimeUs adjustmentStartUs, drift::TimeUs adjustmentSrcInUs) {
        // A sequence matte is composed from clips the scene decodes itself; it has no file to warm.
        if (mask.isSequence())
            return;
        const drift::TimeUs mediaUs =
            maskMediaTimeUs(host, mask, adjustmentStartUs, adjustmentSrcInUs, timelineUs);
        if (!maskMediaIsStillImage(mask.mediaPath)) {
            requests.append(ClipReaderPool::VideoRequest{
                mask.mediaPath, streamId, mediaUs, maxWidth, maxHeight});
        }
        // The pool keys workers by path, so the sidecar reusing the mask's stream
        // id gets its own reader rather than fighting the coverage for one.
        if (!mask.mediaFgrPath.isEmpty() && !mask.invert
            && !maskMediaIsStillImage(mask.mediaFgrPath)) {
            requests.append(ClipReaderPool::VideoRequest{
                mask.mediaFgrPath, streamId, mediaUs, maxWidth, maxHeight});
        }
    };
    forEachMediaMask(*project, timelineUs, warmMask);

    // A track param decodes its source clip at this instant, and a trackMask its lanes' media too.
    // Hidden tracks count: a matte usually sits on one.
    forEachTrackParamRead(*project, timelineUs, [&](const TrackParamRead &read) {
        const TrackInputScope scope;
        const drift::Clip &source = *read.input.clip;
        if (source.type == drift::ClipType::Video && !source.path.isEmpty()) {
            const drift::VideoRead video = drift::resolveVideoRead(source, timelineUs, t_allowProxies);
            const QSize bound = boundFor(source);
            requests.append(ClipReaderPool::VideoRequest{video.path, streamIdFor(source.id), video.sourceUs,
                                                         qCeil(bound.width() / source.sourceFrame.width()),
                                                         qCeil(bound.height() / source.sourceFrame.height()),
                                                         source.rotationCorrection});
        }
        if (read.mask)
            forEachLaneMediaMask(*project, read.input.trackIndex, source, timelineUs, warmMask);
    });

    for (const drift::Track &track : project->tracks()) {
        if (track.hidden || track.type == drift::TrackType::Audio)
            continue;

        const QSet<QString> transitionClipIds = activeTransitionClipIds(track, timelineUs);
        for (const drift::Clip &clip : track.clips) {
            drift::TimeUs readUs = timelineUs;
            bool upcoming = false;
            if (!clip.enabled)
                continue;
            if (!clip.containsTime(timelineUs) && !transitionClipIds.contains(clip.id)) {
                if (lookaheadUs <= 0 || clip.type != drift::ClipType::Video || clip.path.isEmpty())
                    continue;
                readUs = firstDrawnUs(track, clip);
                if (readUs <= timelineUs || readUs - timelineUs > lookaheadUs)
                    continue;
                upcoming = true;
            }

            if (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle) {
                if (!upcoming) {
                    for (int l : drift::videoFillLayerIndices(clip.textStyle.layers)) {
                        const drift::TextTexture &texture = clip.textStyle.layers.at(l).paint.texture;
                        const QString path = project->textureSourcePath(texture);
                        requests.append(ClipReaderPool::VideoRequest{
                            path, textFillStreamId(clip.id, l),
                            textFillSourceUs(path, texture, timelineUs - clip.timelineStart), maxWidth, maxHeight});
                    }
                }
                continue;
            }

            if (clip.type == drift::ClipType::Composite) {
                if (const drift::Project *nested = nestedProject(*project, clip)) {
                    const NestedScope scope(clip);
                    requests.append(collectVideoRequests(nested, clip.timelineToSourceUs(timelineUs),
                                                         maxWidth, maxHeight, renderScale, lookaheadUs));
                }
                continue;
            }

            if (clip.type != drift::ClipType::Video || clip.path.isEmpty())
                continue;

            const drift::VideoRead read = drift::resolveVideoRead(clip, readUs, t_allowProxies);
            const QSize bound = boundFor(clip);
            requests.append(ClipReaderPool::VideoRequest{read.path,
                                                        streamIdFor(clip.id),
                                                        read.sourceUs,
                                                        qCeil(bound.width() / clip.sourceFrame.width()),
                                                        qCeil(bound.height() / clip.sourceFrame.height()),
                                                        clip.rotationCorrection, upcoming});
        }
    }
    return requests;
}

// Only worth touching the face track when something in the chain actually consumes it, so a clip
// that has been detected but is running ordinary effects pays nothing.
bool chainNeedsFace(const QList<drift::Effect> &effects)
{
    for (const drift::Effect &effect : effects) {
        if (!effect.enabled)
            continue;
        const EffectPresetEntry *def =
            effect.catalogId.isEmpty() ? nullptr : effectDefForId(effect.catalogId);
        if (def && def->needsFace)
            return true;
    }
    return false;
}

// This frame's anchors for a clip, or an empty list when nothing in the chain wants them. Shared by
// the CPU and GPU compositing paths so a face warp cannot come out differently between preview and
// export depending on which one ran.
QList<drift::FaceAnchors> faceSlotsForClip(const drift::Clip &clip,
                                           const QList<drift::Effect> &effects,
                                           drift::TimeUs timelineUs)
{
    if (clip.faceTrackPath.isEmpty() || !chainNeedsFace(effects))
        return {};
    const auto track = drift::loadFaceTrackCached(clip.faceTrackPath);
    if (!track)
        return {};
    return track->sampleAll(clip.timelineToSourceUs(timelineUs) - clip.faceTrackSrcOffsetUs);
}

bool chainNeedsDepth(const QList<drift::Effect> &effects)
{
    for (const drift::Effect &effect : effects) {
        if (!effect.enabled)
            continue;
        const EffectPresetEntry *def =
            effect.catalogId.isEmpty() ? nullptr : effectDefForId(effect.catalogId);
        if (def && def->needsDepth)
            return true;
    }
    return false;
}

// This frame's depth map for a clip, or null when nothing in the chain wants it or the clip has
// none. Like faceSlotsForClip, shared by the CPU and GPU paths.
std::shared_ptr<const drift::DepthFrame> depthFrameForClip(const drift::Clip &clip,
                                                           const QList<drift::Effect> &effects,
                                                           drift::TimeUs timelineUs)
{
    if (clip.depthPath.isEmpty() || !chainNeedsDepth(effects))
        return nullptr;
    const auto sidecar = drift::loadDepthSidecarCached(clip.depthPath);
    if (!sidecar)
        return nullptr;
    return sidecar->frameAt(clip.timelineToSourceUs(timelineUs));
}

// A video or image clip drawn so far, as a candidate for layers above it to sit inside. The frame
// is only decoded once a layer actually asks for it; sidecar is null until the clip's depth has
// been estimated.
struct DepthOccluder
{
    int item = -1;
    std::shared_ptr<const drift::DepthSidecar> sidecar;
    drift::TimeUs sourceUs = 0;
};

bool projectHasClip(const drift::Project &project, const QString &id)
{
    bool found = false;
    project.forEachTrackList([&](const QList<drift::Track> &tracks) {
        for (const drift::Track &track : tracks) {
            for (const drift::Clip &clip : track.clips) {
                if (clip.id == id)
                    found = true;
            }
        }
    });
    return found;
}

// "depth.occlude" places a layer at a distance inside a clip below it, so whatever in that clip is
// nearer passes in front. Its "target" param names the clip; empty — or naming a clip that no
// longer exists — means the nearest video or image clip beneath. A chosen clip that is not on
// screen at this instant occludes nothing. The effect has no pixels of its own: it only tells the
// compositor to lay the clip's depth out on the canvas and test this layer against it. Clips are
// looked for in the same scene, so inside a composite clip they stay inside it.
void applyDepthOcclusion(const drift::Project &project, GpuScene &scene, GpuLayer &layer,
                         const DepthOccluder &nearest,
                         const QHash<QString, DepthOccluder> &occluders)
{
    const drift::Effect *occlude = nullptr;
    for (const drift::Effect &effect : std::as_const(layer.effects)) {
        if (effect.enabled && effect.catalogId == QLatin1String("depth.occlude"))
            occlude = &effect;
    }
    if (!occlude)
        return;
    const EffectPresetEntry *def = effectDefForId(occlude->catalogId);
    if (!def)
        return;
    const QMap<QString, QVariant> params = resolvedEffectParameters(*occlude, *def);

    const QString target = params.value(QStringLiteral("target")).toString();
    DepthOccluder occluder = nearest;
    if (!target.isEmpty() && projectHasClip(project, target))
        occluder = occluders.value(target);
    if (occluder.item < 0 || !occluder.sidecar)
        return;

    GpuLayer &host = scene.items[occluder.item].layer;
    if (!host.emitDepthCanvas) {
        if (!host.depth)
            host.depth = occluder.sidecar->frameAt(occluder.sourceUs);
        if (!host.depth)
            return;
        host.emitDepthCanvas = true;
    }
    layer.occluderItem = occluder.item;
    layer.occludeDepth = float(params.value(QStringLiteral("depth")).toDouble());
    layer.occludeSoftness = float(params.value(QStringLiteral("softness")).toDouble());
    layer.occludeCutout = params.value(QStringLiteral("cutoutEdges")).toBool();
}

// The clip's chain as it should render *this* frame: every keyframed parameter baked down to its
// value at clipTimeUs.
// Both the CPU and GPU paths go through here, so an animated parameter cannot come out different
// between preview and export.
QList<drift::Effect> resolvedClipEffects(const drift::Clip &clip, drift::TimeUs clipTimeUs)
{
    QList<drift::Effect> filtered;
    filtered.reserve(clip.effects.size());
    for (const drift::Effect &effect : clip.effects) {
        if (!effect.enabled)
            continue;
        filtered.append(effect.resolvedAt(clipTimeUs));
    }
    return filtered;
}

// The chain the nested adjustment lanes on `trackIndex` contribute at this instant.
//
// A lane is scoped to one track, so its effects fold into each of that track's clips inside the
// clip's own layer pass — the same place Clip::effects used to run, which is what keeps the
// clip's transform, opacity and blend carrying them. A standalone adjustment track is the other
// thing entirely: it emits its own item and snapshots the canvas.
//
// An unpinned adjustment applies by time alone, a pinned one to `hostClipId` only. A transition
// draws both its clips past the cut, where each keeps the lanes it had at its edge.
//
// Keyframes resolve against the adjustment's own start, so an unlinked lane adjustment spanning
// several clips animates over its own span rather than restarting on each one. For a linked
// adjustment the two coincide, which is why migrated effects keyframe exactly as before.
QList<drift::Effect> laneAdjustmentEffects(const drift::Project &project, int trackIndex,
                                           drift::TimeUs timelineUs, const QString &hostClipId)
{
    QList<drift::Effect> result;
    const drift::TimeUs laneUs = drift::laneTimeForHost(project, trackIndex, timelineUs, hostClipId);
    for (const int laneIndex : drift::adjustmentLaneIndexes(project, trackIndex)) {
        const drift::Track &lane = project.tracks().at(laneIndex);
        if (lane.hidden)
            continue;
        for (const drift::Clip &adjustment : lane.clips) {
            if (adjustment.adjustmentKind != drift::AdjustmentKind::VideoEffects)
                continue;
            if (!adjustment.activeAt(laneUs))
                continue;
            if (!adjustment.linkedClipId.isEmpty() && adjustment.linkedClipId != hostClipId)
                continue;
            // Resolved here, against the adjustment's own start.
            for (const drift::Effect &effect : adjustment.effects) {
                if (effect.enabled)
                    result.append(effect.resolvedAt(timelineUs - adjustment.timelineStart));
            }
        }
    }
    return result;
}

// Keyed on mtime and size as well as path: the same path can hold different
// pixels over time, and serving a stale decode would silently render the old
// image.
struct StillKey
{
    QString path;
    qint64 mtimeMs = 0;
    qint64 fileSize = 0;
    int w = 0;
    int h = 0;
    bool operator==(const StillKey &other) const
    {
        return path == other.path && mtimeMs == other.mtimeMs && fileSize == other.fileSize
               && w == other.w && h == other.h;
    }
};
struct StillKeyHash
{
    size_t operator()(const StillKey &k) const
    {
        return qHash(k.path) ^ size_t(k.mtimeMs) ^ (size_t(k.fileSize) << 7)
               ^ (size_t(k.w) << 1) ^ (size_t(k.h) << 17);
    }
};

QMutex g_stillMutex;
std::unordered_map<StillKey, QImage, StillKeyHash> g_stillCache;
// Least-recently-used first. Entries are scaled *up* to the render canvas when the source is
// smaller, so a sticker costs as much as a full frame — 32 of them is ~265 MB of RGBA8888 at
// 1080p export scale. The count cap alone never noticed that.
QList<StillKey> g_stillLru;
// Only read by the Android byte cap below; maintained unconditionally so the accounting stays in one place.
[[maybe_unused]] qint64 g_stillBytes = 0;
constexpr size_t kMaxStillEntries = 32;
#ifdef Q_OS_ANDROID
// Phones only. A desktop canvas at 4K makes one entry ~33 MB, so any fixed byte cap worth having
// there would cut the cache to a handful of entries and put per-frame still decoding back — the
// exact cost this cache exists to avoid. Desktop keeps the count cap it always had; the LRU
// eviction below is still an improvement on the wholesale clear it replaced.
constexpr qint64 kMaxStillBytes = 48LL * 1024 * 1024;
#endif

// Still images never change frame to frame, but decodeClipMediaFrame used to
// re-read and re-decode the file on every composited frame. Cache the scaled
// result per (path, size).
QImage decodedStillImage(const QString &path, int maxWidth, int maxHeight)
{
    const QFileInfo info(path);
    const StillKey key{path, info.lastModified().toMSecsSinceEpoch(), info.size(), maxWidth, maxHeight};
    {
        QMutexLocker lock(&g_stillMutex);
        const auto it = g_stillCache.find(key);
        if (it != g_stillCache.end()) {
            g_stillLru.removeOne(key);
            g_stillLru.append(key);
            return it->second;
        }
    }

    QImage image = drift::decodeStillImage(path);
    if (image.isNull())
        return {};
    image = image.convertToFormat(QImage::Format_RGBA8888);
    // Downscale only: a cropped clip asks for a bound enlarged by 1/crop, which would otherwise
    // upscale a small photo many times over just to cut most of it away again.
    if (image.width() > maxWidth || image.height() > maxHeight)
        image = image.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    const qint64 imageBytes = qint64(image.sizeInBytes());
    QMutexLocker lock(&g_stillMutex);
    // Two compositors (preview and export) can decode the same key at once; drop the older copy
    // rather than letting its bytes stay on the total forever.
    if (g_stillLru.removeOne(key)) {
        g_stillBytes -= qint64(g_stillCache[key].sizeInBytes());
        g_stillCache.erase(key);
    }
    while (!g_stillLru.isEmpty()
           && (g_stillCache.size() >= kMaxStillEntries
#ifdef Q_OS_ANDROID
               || g_stillBytes + imageBytes > kMaxStillBytes
#endif
               )) {
        const StillKey oldest = g_stillLru.takeFirst();
        g_stillBytes -= qint64(g_stillCache[oldest].sizeInBytes());
        g_stillCache.erase(oldest);
    }
    g_stillCache.emplace(key, image);
    g_stillLru.append(key);
    g_stillBytes += imageBytes;
    return image;
}

// maxWidth/maxHeight bound the decode buffer. They are deliberately *not* the
// clip's layout rect: the layout rect moves every frame under a scale keyframe,
// and a changing decode size invalidates the decoder's frame cache and forces a
// keyframe seek per frame. Decoding to a stable, canvas-bounded size and letting
// the draw step scale is both stable and cheaper.
QImage decodeClipMediaFrame(const drift::Clip &clip, drift::TimeUs timelineUs, int maxWidth, int maxHeight)
{
    if (clip.path.isEmpty())
        return {};

    if (clip.type != drift::ClipType::Image && clip.type != drift::ClipType::Video)
        return {};

    const QRectF crop = clip.sourceFrame;
    const bool framed = crop != QRectF(0, 0, 1, 1) || clip.sourceFrameAngle != 0.0;
    const int boundW = framed ? qCeil(maxWidth / crop.width()) : maxWidth;
    const int boundH = framed ? qCeil(maxHeight / crop.height()) : maxHeight;
    QImage image;
    if (clip.type == drift::ClipType::Image) {
        image = decodedStillImage(clip.path, boundW, boundH);
    } else {
        const drift::VideoRead read = drift::resolveVideoRead(clip, timelineUs, t_allowProxies);
        image = ClipReaderPool::instance().readVideoFrame(read.path, streamIdFor(clip.id), read.sourceUs,
                                                          boundW, boundH, clip.rotationCorrection);
    }
    if (framed)
        image = drift::cropSourceFrame(image, crop, clip.sourceFrameAngle);
    return image;
}

double opacityForClip(const drift::Clip &clip, drift::TimeUs timelineUs)
{
    double value = 1.0;
    if (!clip.opacity.isEmpty()) {
        const drift::TimeUs relative = timelineUs - clip.timelineStart;
        value = qBound(0.0, clip.opacity.evaluateAt(relative), 1.0);
    }
    // Edge-relative fades ride on top of any opacity keyframes.
    return value * clip.fadeMultiplier(timelineUs);
}

// Layout is stored in project pixels. Preview/export canvases may be scaled
// via renderScale — always map project → canvas here so WYSIWYG handles match.
// The rect is the scaled box with the rotation pivot folded in (see clipPlacementAt).
drift::ClipPlacement placementForClip(const drift::Clip &clip, drift::TimeUs timelineUs, int projectWidth,
                                      int projectHeight, double renderScale)
{
    return drift::clipPlacementAt(clip, timelineUs - clip.timelineStart, renderScale,
                                  QSizeF(projectWidth, projectHeight));
}

// Text and shapes are laid out in the frame and then scaled with the clip, so they are painted at
// the final on-screen size: the box is the scaled one and the style's lengths are multiplied by
// the scale. A squished box takes the smaller axis, so the text never spills out of it. Along a
// straight line the scale is only its length, so its stroke follows the axis across it.
double contentScaleForClip(const drift::Clip &clip, drift::TimeUs timelineUs)
{
    const drift::TimeUs relative = timelineUs - clip.timelineStart;
    const double sx = clip.scaleX.isEmpty() ? 1.0 : clip.scaleX.evaluateAt(relative);
    const double sy = clip.scaleY.isEmpty() ? 1.0 : clip.scaleY.evaluateAt(relative);
    if (clip.type == drift::ClipType::Shape && clip.shapeStyle.kind == drift::ShapeKind::Path
        && clip.shapeStyle.pathKeys.isEmpty() && clip.shapeStyle.contours.size() == 1
        && !clip.shapeStyle.contours.first().closed && clip.shapeStyle.contours.first().vertices.size() == 2) {
        const drift::ShapeVertex &a = clip.shapeStyle.contours.first().vertices.at(0);
        const drift::ShapeVertex &b = clip.shapeStyle.contours.first().vertices.at(1);
        if (a.out.isNull() && b.in.isNull() && a.p != b.p) {
            if (qFuzzyCompare(a.p.y(), b.p.y()))
                return qMax(1e-6, qAbs(sy));
            if (qFuzzyCompare(a.p.x(), b.p.x()))
                return qMax(1e-6, qAbs(sx));
        }
    }
    return qMax(1e-6, qMin(qAbs(sx), qAbs(sy)));
}

// The box a text clip is laid out in, from its placed frame. An automatic height grows about the
// frame's centre. An automatic width grows from the edge the text is aligned to, so text that changes
// over time (a script, a keyframed size) holds that edge; the frame's centre stays the pivot.
QRectF textBoxRect(const drift::Clip &clip, const drift::TextStyle &style, const QString &text, const QRectF &frame,
                   double rotation, double scale)
{
#ifdef DRIFT_WITH_SKIA
    if (clip.textLayoutMode == drift::TextLayoutMode::FixedBox)
        return frame;
    const auto marks = drift::text::wordMarksFromRoles(clip.textWordRoles);
    if (clip.textLayoutMode == drift::TextLayoutMode::AutoHeight) {
        const double height = drift::text::naturalTextBoxSize(text, style, frame.width(), clip.textPaddingInsideBounds,
                                                              scale, marks).height();
        return QRectF(frame.x(), frame.center().y() - height * 0.5, frame.width(), height);
    }
    QRectF box(QPointF(), drift::text::unwrappedTextBoxSize(text, style, clip.textPaddingInsideBounds, scale, marks));
    double shift = 0.0;
    if (style.align != drift::TextAlign::Center)
        shift = (box.width() - frame.width()) * (style.align == drift::TextAlign::Left ? 0.5 : -0.5);
    const double rad = qDegreesToRadians(rotation);
    box.moveCenter(frame.center() + QPointF(shift * std::cos(rad), shift * std::sin(rad)));
    return box;
#else
    Q_UNUSED(clip); Q_UNUSED(style); Q_UNUSED(text); Q_UNUSED(rotation); Q_UNUSED(scale);
    return frame;
#endif
}

// The placing fields of a layer, as a motion sample holds them.
GpuMotionSample layerPose(const GpuLayer &layer)
{
    GpuMotionSample pose;
    pose.rect = layer.rect;
    pose.rotation = layer.rotation;
    pose.pose3d = layer.pose3d;
    pose.parent = layer.parent;
    pose.hasParent = layer.hasParent;
    pose.viewProj = layer.viewProj;
    pose.viewActive = layer.viewActive;
    pose.opacity = layer.opacity;
    return pose;
}

// The corners of a layer placed at `pose` (top-left, top-right, bottom-right, bottom-left), in
// canvas pixels, as the draw puts them. False when a corner is at or behind the eye.
bool layerCanvasQuad(const GpuMotionSample &pose, const QSizeF &layoutCanvas, const QSize &canvasSize,
                     std::array<QPointF, 4> *quad)
{
    // projectedQuad and projectedClipQuad, without the polygon: the probes run per sample.
    const auto project = [quad](const QMatrix4x4 &m, float nearW = 1e-6f) {
        const std::array<QPointF, 4> unit{QPointF(-1, -1), QPointF(1, -1), QPointF(1, 1), QPointF(-1, 1)};
        for (size_t i = 0; i < unit.size(); ++i) {
            const QVector4D p = m.map(QVector4D(float(unit[i].x()), float(unit[i].y()), 0.f, 1.f));
            if (p.w() <= nearW)
                return false;
            (*quad)[i] = QPointF(p.x() / p.w(), p.y() / p.w());
        }
        return true;
    };
    if (pose.viewActive) {
        return project(drift::viewQuadToCanvas(pose.viewProj, pose.rect, pose.rotation, false, false, pose.pose3d,
                                               pose.parent, pose.hasParent,
                                               layoutCanvas.isEmpty() ? QSizeF(canvasSize) : layoutCanvas));
    }
    if (pose.hasParent) {
        const QMatrix4x4 q = pose.pose3d.isActive()
                                 ? drift::clipQuadToCanvas(pose.rect, pose.rotation, false, false, pose.pose3d,
                                                           QSizeF(canvasSize))
                                 : drift::flatQuadToCanvas(pose.rect, pose.rotation, false, false);
        return project(drift::parentedQuadToCanvas(pose.parent, q));
    }
    if (pose.pose3d.isActive()) {
        return project(drift::clipQuadToCanvas(pose.rect, pose.rotation, false, false, pose.pose3d,
                                               QSizeF(canvasSize)),
                       float(drift::kClipNearFraction));
    }
    QTransform transform;
    transform.translate(pose.rect.center().x(), pose.rect.center().y());
    transform.rotate(pose.rotation);
    transform.translate(-pose.rect.center().x(), -pose.rect.center().y());
    *quad = {transform.map(pose.rect.topLeft()), transform.map(pose.rect.topRight()),
             transform.map(pose.rect.bottomRight()), transform.map(pose.rect.bottomLeft())};
    return true;
}

// Axis-aligned canvas bounds of the transformed layer, used as the
// blur background reference. May include transparent areas.
QRectF layerCanvasBounds(const GpuLayer &layer, const QSize &canvasSize)
{
    const QRectF canvas(QPointF(0, 0), QSizeF(canvasSize));
    if (!layer.valid || layer.rect.isEmpty() || canvasSize.isEmpty())
        return {};

    if (layer.screenSpace)
        return canvas;

    std::array<QPointF, 4> quad;
    if (!layerCanvasQuad(layerPose(layer), layer.layoutCanvas, canvasSize, &quad))
        return {};
    QPolygonF polygon;
    for (const QPointF &corner : quad)
        polygon << corner;
    return polygon.boundingRect().intersected(canvas);
}

// ---------------------------------------------------------------------------
// GPU scene building

// Prefer the preview AVFrame path for plain video; fall back to an RGBA QImage for stills and
// when preview decode fails.
void fillGpuLayerPixels(GpuLayer &layer, const drift::Clip &clip, drift::TimeUs timelineUs, int maxWidth,
                        int maxHeight)
{
    if (clip.path.isEmpty())
        return;

    if (clip.type == drift::ClipType::Video) {
        const drift::VideoRead read = drift::resolveVideoRead(clip, timelineUs, t_allowProxies);
        // Same enlarged bound as collectVideoRequests and decodeClipMediaFrame, so a framed clip
        // hits the frame warmVideoFrames decoded and keeps its resolution once cropped.
        const PreviewVideoFrame video = ClipReaderPool::instance().readPreviewVideoFrame(
            read.path, streamIdFor(clip.id), read.sourceUs,
            qCeil(maxWidth / clip.sourceFrame.width()), qCeil(maxHeight / clip.sourceFrame.height()),
            clip.rotationCorrection);
        if (video.isValid()) {
            layer.video = video;
            layer.videoCrop = clip.sourceFrame;
            layer.videoCropAngle = clip.sourceFrameAngle;
            return;
        }
    }

    layer.source = decodeClipMediaFrame(clip, timelineUs, maxWidth, maxHeight);
}

int exactHistoryFrames(const QList<drift::Effect> &effects)
{
    int frames = 0;
    for (const drift::Effect &effect : effects) {
        const EffectPresetEntry *def =
            effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
        if (def && def->isGpu && def->gpu.valid && !def->gpu.sourceUnits)
            frames = qMax(frames, def->gpu.historyExactFrames);
    }
    return frames;
}

int futureFrameCount(const QList<drift::Effect> &effects)
{
    int frames = 0;
    for (const drift::Effect &effect : effects) {
        const EffectPresetEntry *def =
            effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
        if (def && def->isGpu && def->gpu.valid && !def->gpu.sourceUnits)
            frames = qMax(frames, def->gpu.futureFrames);
    }
    return frames;
}

// The most source frames either side that the "historyUnits": "source" effects in `effects` ask for.
void sourceNeighbourFrames(const QList<drift::Effect> &effects, int *past, int *future)
{
    for (const drift::Effect &effect : effects) {
        const EffectPresetEntry *def =
            effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
        if (def && def->isGpu && def->gpu.valid && def->gpu.sourceUnits) {
            *past = qMax(*past, def->gpu.historyExactFrames);
            *future = qMax(*future, def->gpu.futureFrames);
        }
    }
}

// The clip's own source frames `first`..`last` project frames from timelineUs (negative is earlier),
// ascending. Times go through resolveVideoRead, so speed, ramps and reverse give the temporal
// neighbour. A frame that failed to decode is left invalid.
std::vector<PreviewVideoFrame> readNeighbourFrames(const drift::Clip &clip, drift::TimeUs timelineUs, int rate,
                                                   int first, int last, int maxWidth, int maxHeight)
{
    std::vector<PreviewVideoFrame> frames;
    for (int k = first; k <= last; ++k) {
        const drift::TimeUs at = timelineUs + std::llround(double(k) * 1'000'000.0 / rate);
        const drift::VideoRead read = drift::resolveVideoRead(clip, at, t_allowProxies);
        frames.push_back(ClipReaderPool::instance().readPreviewVideoFrame(
            read.path, streamIdFor(clip.id), read.sourceUs, qCeil(maxWidth / clip.sourceFrame.width()),
            qCeil(maxHeight / clip.sourceFrame.height()), clip.rotationCorrection));
    }
    return frames;
}

// The source frames before this one that a "historyExact" effect asked for (`want` of them),
// decoded from the clip's own reader, oldest first, only when the GPU ring cannot already hold
// them: after a seek, on a paused frame the ring never saw, or at the first frame of an export.
// Skipped while scrubbing, and for frames that fall before the clip starts.
void fillGpuLayerPast(GpuLayer &layer, const drift::Clip &clip, drift::TimeUs timelineUs, int fps,
                      int want, int maxWidth, int maxHeight)
{
    if (want <= 0 || !t_exactTracker || t_historyScope == 0)
        return;
    const drift::TimeUs clipTimeUs = timelineUs - clip.timelineStart;
    const int rate = fps > 0 ? fps : 30;
    const qint64 frame = std::llround(double(clipTimeUs) * rate / 1'000'000.0);

    int reachable = 0;
    for (int k = 1; k <= want; ++k) {
        if (timelineUs - std::llround(double(k) * 1'000'000.0 / rate) >= clip.timelineStart)
            reachable = k;
    }

    bool fetch = false;
    {
        QMutexLocker lock(&t_exactTracker->mutex);
        ExactHistoryTracker::Entry &entry = t_exactTracker->entries[{t_historyScope, streamIdFor(clip.id)}];
        int have = 0;
        if (entry.serial + 1 == t_exactSerial) {
            const qint64 gap = frame - entry.lastFrame;
            if (gap == 0)
                have = entry.have;
            else if (gap >= 1 && gap <= 2)
                have = entry.have + 1;
        }
        have = qMin(have, reachable);
        fetch = have < reachable && !t_exactApproximate;
        entry.lastFrame = frame;
        entry.serial = t_exactSerial;
        entry.have = have;
    }
    if (!fetch)
        return;

    std::vector<PreviewVideoFrame> frames =
        readNeighbourFrames(clip, timelineUs, rate, -reachable, -1, maxWidth, maxHeight);
    // The newest frames matter most: drop from the oldest end at the first one that failed.
    std::size_t usable = 0;
    while (usable < frames.size() && frames[frames.size() - 1 - usable].isValid())
        ++usable;
    frames.erase(frames.begin(), frames.end() - static_cast<std::ptrdiff_t>(usable));
    {
        QMutexLocker lock(&t_exactTracker->mutex);
        t_exactTracker->entries[{t_historyScope, streamIdFor(clip.id)}].have = static_cast<int>(usable);
    }
    layer.pastVideo = std::move(frames);
}

// The source frames after this one that a "future" effect asked for (`want` of them), nearest
// first, always decoded (the current frame was just read, so these are forward decodes, and during
// playback the next composite finds the nearest in the reader's cache). Fewer when the clip ends
// first or a decode fails; none while scrubbing.
void fillGpuLayerFuture(GpuLayer &layer, const drift::Clip &clip, drift::TimeUs timelineUs, int fps, int want,
                        int maxWidth, int maxHeight)
{
    if (want <= 0 || t_exactApproximate)
        return;
    const int rate = fps > 0 ? fps : 30;
    int reachable = 0;
    for (int k = 1; k <= want; ++k) {
        if (timelineUs + std::llround(double(k) * 1'000'000.0 / rate) < clip.timelineEnd())
            reachable = k;
    }
    if (reachable == 0)
        return;
    std::vector<PreviewVideoFrame> frames =
        readNeighbourFrames(clip, timelineUs, rate, 1, reachable, maxWidth, maxHeight);
    std::size_t usable = 0;
    while (usable < frames.size() && frames[usable].isValid())
        ++usable;
    frames.resize(usable);
    layer.futureVideo = std::move(frames);
}

// The media's own frames around the one `layer.video` shows, for "historyUnits": "source" effects.
// They are not taken from the history ring, which records one frame per project frame: that is
// the wrong unit exactly where this matters (120 fps footage on a 30 fps timeline skips three of
// every four frames, 24 fps footage on a 60 fps one repeats them). The frames come from the clip's
// own reader, stepped from the shown frame's pts by the stream's frame duration, and are cache hits
// during playback. Times go through the same direction logic as resolveVideoRead: a reverse proxy
// plays forwards in its own time, a reversed clip without one plays backwards in the source's.
//
// How many are decoded is capped by the footage: taps further than one project frame of source
// time away serve no time-local effect, so 30 fps footage on a 30 fps timeline decodes one each
// side even for a package that asks for four. Also records the media's fps, the phase between the
// shown frame and the next one, and how many source frames a project frame advances.
void fillGpuLayerSourceNeighbours(GpuLayer &layer, const drift::Clip &clip, drift::TimeUs timelineUs, int fps,
                                  int wantPast, int wantFuture, int maxWidth, int maxHeight)
{
    if ((wantPast <= 0 && wantFuture <= 0) || !layer.video.isValid() || layer.video.ptsUs < 0
        || layer.video.frameDurUs <= 0)
        return;
    const drift::TimeUs dur = layer.video.frameDurUs;
    const drift::TimeUs projectDur = std::llround(1'000'000.0 / (fps > 0 ? fps : 30));
    const drift::VideoRead read = drift::resolveVideoRead(clip, timelineUs, t_allowProxies);
    const bool backwards = clip.reverse && read.path == clip.path;

    double sinceFrame = double(read.sourceUs - layer.video.ptsUs) / double(dur);
    // The reader's cache answers with the nearest frame, so once a neighbour is cached the shown frame can be
    // the one after the instant. The phase is measured from the frame at or before it: step back to that one,
    // or the same instant would interpolate from the other side depending on what was decoded before.
    if (!backwards && !t_exactApproximate && sinceFrame < -0.02) {
        PreviewVideoFrame earlier = ClipReaderPool::instance().readPreviewVideoFrame(
            read.path, streamIdFor(clip.id), layer.video.ptsUs - dur + dur / 8,
            qCeil(maxWidth / clip.sourceFrame.width()), qCeil(maxHeight / clip.sourceFrame.height()),
            clip.rotationCorrection);
        if (earlier.isValid() && earlier.ptsUs >= 0 && earlier.ptsUs <= read.sourceUs) {
            layer.video = std::move(earlier);
            sinceFrame = double(read.sourceUs - layer.video.ptsUs) / double(dur);
        }
    }
    layer.sourceFps = float(1'000'000.0 / double(dur));
    layer.sourcePhase = float(qBound(0.0, backwards ? 1.0 - sinceFrame : sinceFrame, 1.0));
    const drift::TimeUs here = clip.timelineToSourceUs(timelineUs);
    drift::TimeUs moved = qAbs(clip.timelineToSourceUs(timelineUs + projectDur) - here);
    if (moved == 0)
        moved = qAbs(here - clip.timelineToSourceUs(timelineUs - projectDur));
    layer.sourceStep = float(qBound(0.0, double(moved) / double(dur), 32.0));

    if (t_exactApproximate)
        return;
    const int perProjectFrame = qMax(1, int(std::ceil(double(layer.sourceStep) - 0.05)));
    wantPast = qMin(wantPast, perProjectFrame);
    wantFuture = qMin(wantFuture, perProjectFrame);

    const drift::TimeUs realHere = clip.timelineToSourceUs(timelineUs);
    const int playback = clip.reverse ? -1 : 1;
    const auto reachable = [&](int k) {
        const drift::TimeUs at = realHere + playback * k * dur;
        return at >= qMax<drift::TimeUs>(clip.srcIn, 0) && (clip.srcOut <= clip.srcIn || at < clip.srcOut);
    };
    const auto tap = [&](int k) {
        const drift::TimeUs at = layer.video.ptsUs + (backwards ? -k : k) * dur + dur / 8;
        return ClipReaderPool::instance().readPreviewVideoFrame(
            read.path, streamIdFor(clip.id), at, qCeil(maxWidth / clip.sourceFrame.width()),
            qCeil(maxHeight / clip.sourceFrame.height()), clip.rotationCorrection);
    };

    std::vector<PreviewVideoFrame> past;
    for (int k = 1; k <= wantPast && reachable(-k); ++k) {
        PreviewVideoFrame frame = tap(-k);
        if (!frame.isValid())
            break;
        past.push_back(std::move(frame));
    }
    std::vector<PreviewVideoFrame> future;
    for (int k = 1; k <= wantFuture && reachable(k); ++k) {
        PreviewVideoFrame frame = tap(k);
        if (!frame.isValid())
            break;
        future.push_back(std::move(frame));
    }
    layer.neighbourPast = int(past.size());
    layer.neighbourFuture = int(future.size());
    layer.neighbourVideo.assign(past.rbegin(), past.rend());
    for (PreviewVideoFrame &frame : future)
        layer.neighbourVideo.push_back(std::move(frame));
}

// The word being spoken and every word's time (timeline time). The painter only follows the speech
// for a Karaoke accent, which keeps every other raster time-independent and cached across the clip;
// the times are there for what runs on a word's own clock (Karaoke selectors, emphasis animations,
// the emoji pop). Words stay empty when nothing in the style reads them.
struct TextWords
{
    int active = -1;
    drift::textanim::WordTiming timing;
};

TextWords textWordsFor(const drift::Clip &clip, const drift::TextStyle &style, drift::TimeUs timelineUs)
{
    TextWords words;
    if (!drift::text::styleFollowsWordTiming(style, drift::resolveTextAnimation(style.animation).resolved))
        return words;
    const QString text = clip.textContent.isEmpty() ? clip.name : clip.textContent;
    const drift::TimeUs end = clip.timelineStart + clip.timelineDuration;
    for (const auto &span : drift::cueWordTimes(text, clip.timelineStart, end)) {
        words.timing.startUs.append(span.first);
        words.timing.endUs.append(span.second);
    }
    words.active = drift::activeWordIndexAt(text, clip.timelineStart, end, timelineUs);
    return words;
}

TextWords textWordsFor(const drift::TextStyle &style, const drift::SubtitleCue &cue, drift::TimeUs clipStartUs,
                       drift::TimeUs localUs)
{
    TextWords words;
    if (cue.words.isEmpty()
        && !drift::text::styleFollowsWordTiming(style, drift::resolveTextAnimation(style.animation).resolved))
        return words;
    for (const auto &span : drift::cueWordTimes(cue)) {
        words.timing.startUs.append(clipStartUs + span.first);
        words.timing.endUs.append(clipStartUs + span.second);
    }
    words.active = drift::activeWordIndexAt(cue, localUs);
    return words;
}

// Body intro/outro: offset/scale/rotation on top of text anims.
void applyClipBodyAnimation(const drift::Clip &clip, drift::TimeUs timelineUs, double layoutW,
                            double layoutH, QRectF *destRect, double *rotation)
{
    if (!destRect || !rotation)
        return;
    if (clip.type == drift::ClipType::Audio || clip.type == drift::ClipType::Subtitle)
        return;
    if (clip.animIn.isNone() && clip.animOut.isNone())
        return;

    const drift::ClipAnimSample body =
        drift::evaluateClipAnimation(clip.timelineStart, clip.timelineDuration, clip.animIn,
                                     clip.animOut, timelineUs, layoutW, layoutH);
    destRect->translate(body.dx, body.dy);
    if (!qFuzzyCompare(body.scale, 1.0)) {
        const QPointF centre = destRect->center();
        destRect->setSize(destRect->size() * body.scale);
        destRect->moveCenter(centre);
    }
    *rotation += body.rotationDeg;
}

// One media file's pixels at `mediaUs`. Video goes through the preview read, the same path
// collectVideoRequests warms: reading it as a QImage instead made the warm-up a second decode that
// moved the stream's cursor past the frame the image read then asked for, and every mask frame
// paid a CPU RGBA conversion plus a full RGBA upload.
MaskMediaFrame decodeMaskMedia(const QString &path, quint64 streamId, drift::TimeUs mediaUs,
                               int canvasWidth, int canvasHeight)
{
    MaskMediaFrame out;
    if (maskMediaIsStillImage(path))
        out.image = decodedStillImage(path, canvasWidth, canvasHeight);
    else
        out.video = ClipReaderPool::instance().readPreviewVideoFrame(path, streamId, mediaUs,
                                                                      canvasWidth, canvasHeight);
    return out;
}

GpuScene buildGpuScene(const drift::Project &project, drift::TimeUs timelineUs, int width, int height,
                       double renderScale, const FrameCompositor::RenderOptions &options,
                       bool nested = false);

// The stack, plus this frame's decoded coverage for each media entry. Media is decoded here
// because this is the only place that knows the frame time; the GPU fold consumes the pair.
void fillGpuLayerMasks(const drift::Project &project, GpuLayer &layer, const drift::Clip &host,
                       const QList<drift::LaneMask> &laneMasks, drift::TimeUs timelineUs,
                       int canvasWidth, int canvasHeight, double renderScale, int fps)
{
    if (laneMasks.isEmpty())
        return;

    layer.masks.reserve(laneMasks.size());
    for (const drift::LaneMask &laneMask : laneMasks)
        layer.masks.append(laneMask.mask);

    layer.maskMedia.resize(layer.masks.size());
    layer.maskPatch.resize(layer.masks.size());
    for (int i = 0; i < laneMasks.size(); ++i) {
        const drift::Mask &mask = laneMasks.at(i).mask;
        if (mask.isSequence()) {
            // Played from the adjustment's own start, as a Composite clip plays its sequence. A
            // sequence that is already being rendered (a mask inside its own sequence) has no
            // nested view, so the entry stays null and contributes nothing.
            if (const drift::Project *nested = nestedProject(project, mask.sequenceId)) {
                const drift::TimeUs sequenceUs = qMax<drift::TimeUs>(
                    0, timelineUs - laneMasks.at(i).adjustmentStartUs + laneMasks.at(i).adjustmentSrcInUs
                           + mask.mediaSrcOffsetUs);
                const NestedScope scope(laneMasks.at(i).adjustmentId, mask.sequenceId);
                auto scene = std::make_shared<GpuScene>(
                    buildGpuScene(*nested, sequenceUs, canvasWidth, canvasHeight, renderScale, {}, true));
                if (!scene->items.isEmpty()) {
                    layer.maskMedia[i].nestedSize = scene->canvasSize;
                    layer.maskMedia[i].nested = std::move(scene);
                }
            }
            continue;
        }
        if (!mask.isMedia())
            continue;

        const quint64 streamId = streamIdFor(laneMasks.at(i).adjustmentId);
        const drift::TimeUs mediaUs =
            maskMediaTimeUs(host, mask, laneMasks.at(i).adjustmentStartUs,
                            laneMasks.at(i).adjustmentSrcInUs, timelineUs);
        // Media that failed to decode must not silently blank the clip — a null entry
        // contributes nothing rather than covering nothing.
        layer.maskMedia[i] =
            decodeMaskMedia(mask.mediaPath, streamId, mediaUs, canvasWidth, canvasHeight);

        // A brush fix of this frame. It is drawn over the decoded coverage by the GPU fold, so the
        // matte video keeps decoding as usual.
        if (!mask.mediaPatches.isEmpty()) {
            const QString patch = mask.patchAt(mediaUs, drift::frameDurationUs(fps) / 2);
            if (!patch.isEmpty())
                layer.maskPatch[i] = decodedStillImage(patch, canvasWidth, canvasHeight);
        }

        // The decontaminated foreground, when the cutout produced one. Bound only for a lone
        // media mask, which is what a segmentation makes: with a stack there is no single entry
        // whose colours the layer should take. Skipped when inverted — inverting a cutout keeps
        // the background, and giving that the subject's colours would be plainly wrong.
        if (laneMasks.size() == 1 && !mask.mediaFgrPath.isEmpty() && !mask.invert) {
            layer.fgr = decodeMaskMedia(mask.mediaFgrPath, streamId, mediaUs, canvasWidth,
                                        canvasHeight);
        }
    }
}

// `laneMasks` is the whole mask stack the clip's track contributes at this instant. Masks live on
// the track's lanes rather than on the clip, so one spanning a cut reaches both clips and each
// rasterizes it in its own frame space.
// The package's own parameters at their defaults, overridden by the values a text slot stores.
// An Enum is kept as its option label there and goes to the shader as the option's index.
QMap<QString, QVariant> shaderSlotParameters(const drift::TextAnimationSlot &slot, const AnimationPresetEntry &def)
{
    QMap<QString, QVariant> params = resolvedAnimationParameters({}, def);
    for (const drift::EffectParamSpec &spec : def.meta.parameters) {
        const auto it = slot.params.constFind(spec.key);
        if (it == slot.params.constEnd())
            continue;
        switch (spec.type) {
        case drift::EffectParamType::Float:
        case drift::EffectParamType::Int:
        case drift::EffectParamType::Seed:
            params.insert(spec.key, it->scalar);
            break;
        case drift::EffectParamType::Bool:
            params.insert(spec.key, it->scalar > 0.5);
            break;
        case drift::EffectParamType::Enum:
            if (const qsizetype index = spec.options.indexOf(it->text); index >= 0)
                params.insert(spec.key, double(index));
            break;
        case drift::EffectParamType::Color:
            params.insert(spec.key, it->color.name(QColor::HexRgb)
                                        + (spec.alpha ? QString::asprintf("%02x", it->color.alpha()) : QString()));
            break;
        case drift::EffectParamType::Vec2:
            params.insert(spec.key + QStringLiteral(".x"), it->vec2.x());
            params.insert(spec.key + QStringLiteral(".y"), it->vec2.y());
            break;
        default:
            break;
        }
    }
    return params;
}

bool textSlotsWantGlyphIndex(const drift::TextAnimationSet &set)
{
    for (const drift::TextAnimationSlot *slot : {&set.in, &set.loop, &set.out}) {
        if (!slot->enabled || !drift::isShaderTextAnimationId(slot->presetId))
            continue;
        const AnimationPresetEntry *def = animationDefForId(drift::shaderTextAnimationPackageId(slot->presetId));
        if (def && def->gpu.valid && def->gpu.needsGlyphIndex)
            return true;
    }
    return false;
}

// The GLSL packages a text clip's In, Loop and Out slots name, in that order, that have work to do
// at this instant. They run after the clip-level animations; u_direction is 0 / 2 / 1.
void appendTextShaderAnims(QList<GpuShaderAnim> &out, const drift::TextAnimationSet &set,
                           drift::TimeUs windowStartUs, drift::TimeUs windowDurationUs, drift::TimeUs timelineUs,
                           drift::TimeUs clipTimeUs)
{
    struct Entry
    {
        const drift::TextAnimationSlot *slot;
        drift::TextAnimSlotKind kind;
        double direction;
    };
    const Entry entries[] = {{&set.in, drift::TextAnimSlotKind::In, 0.0},
                             {&set.loop, drift::TextAnimSlotKind::Loop, 2.0},
                             {&set.out, drift::TextAnimSlotKind::Out, 1.0}};
    for (const Entry &entry : entries) {
        if (!entry.slot->enabled || !drift::isShaderTextAnimationId(entry.slot->presetId))
            continue;
        const AnimationPresetEntry *def = animationDefForId(drift::shaderTextAnimationPackageId(entry.slot->presetId));
        if (!def || !def->gpu.valid || !def->directions.contains(drift::textAnimSlotKindToString(entry.kind)))
            continue;
        const std::optional<double> progress = drift::shaderTextSlotProgress(
            entry.kind, *entry.slot, drift::TimeUs(def->defaultDurationMs) * 1000, windowStartUs,
            windowDurationUs, timelineUs);
        if (!progress)
            continue;
        GpuShaderAnim shader;
        shader.cacheKey = QLatin1String(kAnimationCacheKeyPrefix) + def->meta.id;
        shader.gpu = &def->gpu;
        shader.params = shaderSlotParameters(*entry.slot, *def);
        shader.params.insert(QStringLiteral("u_direction"), entry.direction);
        shader.progress = *progress;
        shader.timeUs = clipTimeUs;
        out.append(shader);
    }
}

#ifdef DRIFT_WITH_SKIA
std::shared_ptr<const drift::text::FragmentSet> textFragments(const drift::TextStyle &style, const QString &text,
                                                              const QRectF &layoutRect, double renderScale,
                                                              const QList<drift::text::WordMark> &marks,
                                                              bool perGlyph = false)
{
    const drift::ResolvedTextAnimation anim = drift::resolveTextAnimation(style.animation);
    return drift::text::fragmentsFor(text, style, layoutRect.width(), layoutRect.height(), renderScale,
                                     perGlyph ? drift::text::WordSplit::Characters
                                              : drift::text::splitFor(anim.resolved, style),
                                     marks);
}
#endif

#ifdef DRIFT_WITH_SKIA
// The painter's request for a text block at this instant: the layout's fragments and the animator
// engine's frame for them. False when there is nothing to lay out. `atRest` is the inline editor's
// view: the default frame is the identity, with nothing hidden, wiped or typed out. Keyframed style
// properties were resolved by the caller.
bool makeTextRequest(drift::skia::TextPaintRequest &request, const drift::TextStyle &style, const QString &text,
                     const QRectF &layoutRect, double renderScale, const TextWords &words,
                     const QList<drift::text::WordMark> &marks, drift::TimeUs windowStartUs,
                     drift::TimeUs windowDurationUs, drift::TimeUs timelineUs, int projectFps, bool atRest,
                     bool glyphIndex, double worldScale, double clipRotation)
{
    const drift::ResolvedTextAnimation anim = drift::resolveTextAnimation(style.animation);
    request.style = style;
    request.set = textFragments(style, text, layoutRect, renderScale, marks, glyphIndex);
    request.wantGlyphIndex = glyphIndex;
    const int paintActive = style.accent.rule == drift::WordAccentRule::Karaoke ? words.active : -1;
    request.activeWordIndex = paintActive;
    if (!request.set || request.set->frags.isEmpty())
        return false;
    if (!atRest) {
        const drift::textanim::EvalContext ctx = drift::text::evalContextFor(
            style, layoutRect, renderScale, windowStartUs, windowDurationUs, timelineUs, words.active, words.timing);
        request.frame = drift::text::evaluateTextFrame(style, anim.set, anim.resolved, *request.set, ctx, paintActive,
                                                       &request.envelope);
        request.timing = words.timing;
        request.timelineUs = timelineUs;
    }
    request.layoutRect = layoutRect;
    request.renderScale = renderScale;
    request.worldScale = worldScale;
    request.clipRotationDeg = clipRotation;
    request.timeSec = drift::usToSeconds(qMax<drift::TimeUs>(0, timelineUs - windowStartUs));
    request.frameRate = projectFps;
    request.anchorGrouping = anim.set.anchorGrouping;
    request.anchorAlignment = anim.set.anchorAlignment;
    return true;
}
#endif

#ifdef DRIFT_WITH_SKIA
// Align the ink inside the content frame, so the painter can expand its fill by
// exactly the authored padding. A short line may leave unused wrapping space.
QRectF alignPaddedInk(QRectF content, const drift::TextStyle &style, const QRectF &ink)
{
    if (ink.isEmpty())
        return content;

    const double left = -ink.left();
    const double right = content.width() - ink.right();
    const double top = -ink.top();
    const double bottom = content.height() - ink.bottom();
    double x = right >= left ? qBound(left, 0.0, right) : 0.0;
    double y = bottom >= top ? qBound(top, 0.0, bottom) : 0.0;
    if (style.align == drift::TextAlign::Left)
        x = left;
    else if (style.align == drift::TextAlign::Right)
        x = right;
    if (style.valign == drift::TextVAlign::Top)
        y = top;
    else if (style.valign == drift::TextVAlign::Bottom)
        y = bottom;
    return content.translated(x, y);
}
#endif

// The pixels of a text block at this instant: the layout's fragments, the animator engine's
// frame for them and the Skia painter. Returns the destination rect (layout rect grown by the
// bleed) and the whole-block motion that rides on the layer; the layer is left without pixels
// when there is nothing to draw. `windowStart/Duration` is the clip, or the cue for subtitles.
QRectF fillTextLayer(GpuLayer &layer, const drift::TextStyle &style, const QString &text,
                     const QRectF &layoutRect, double renderScale, const TextWords &words,
                     const QList<drift::text::WordMark> &marks, drift::TimeUs windowStartUs, drift::TimeUs windowDurationUs, drift::TimeUs timelineUs,
                     int projectFps, drift::textanim::BlockProps *block, bool atRest = false,
                     const TextFillRead *fillRead = nullptr, bool glyphIndex = false, double worldScale = 0.0,
                     double clipRotation = 0.0, std::shared_ptr<const drift::text::FragmentSet> *setOut = nullptr,
                     bool paddingInsideBounds = false)
{
    *block = drift::textanim::BlockProps{};
#ifdef DRIFT_WITH_SKIA
    drift::skia::TextPaintRequest request;
    if (!makeTextRequest(request, style, text, layoutRect, renderScale, words, marks, windowStartUs, windowDurationUs,
                         timelineUs, projectFps, atRest, glyphIndex, worldScale, clipRotation))
        return {};
    if (paddingInsideBounds && style.boxEnabled) {
        request.layoutRect = alignPaddedInk(layoutRect, style, request.set->ink);
        if (style.boxFrame)
            request.frameBackgroundOffset = layoutRect.topLeft() - request.layoutRect.topLeft();
    }
    *block = request.frame.block;
    if (setOut)
        *setOut = request.set;
    // The videos are read first: without all of their frames the fill layers paint their tint instead of nothing.
    GpuTextFill textFill;
    QList<int> videoLayers;
    if (fillRead) {
        videoLayers = drift::videoFillLayerIndices(style.layers);
        for (int l : videoLayers) {
            const drift::TextTexture &texture = style.layers.at(l).paint.texture;
            const QString path = fillRead->project->textureSourcePath(texture);
            PreviewVideoFrame frame = ClipReaderPool::instance().readPreviewVideoFrame(
                path, textFillStreamId(fillRead->clipId, l), textFillSourceUs(path, texture, timelineUs - fillRead->startUs),
                fillRead->width, fillRead->height);
            if (!frame.isValid()) {
                textFill.steps.clear();
                break;
            }
            textFill.steps.append({std::move(frame), nullptr, nullptr, texture});
        }
        if (textFill.steps.size() == videoLayers.size() && !videoLayers.isEmpty())
            request.fillPass = drift::skia::TextFillPass::SkipVideoFill;
    }
    const drift::skia::TextPainterResult painted = drift::skia::makeTextPainter(request);
    layer.vector = painted.painter;
    if (painted.fillSteps.size() == textFill.steps.size() && !textFill.steps.isEmpty() && painted.painter) {
        for (int k = 0; k < textFill.steps.size(); ++k) {
            textFill.steps[k].matte = painted.fillSteps.at(k).matte;
            textFill.steps[k].above = painted.fillSteps.at(k).above;
        }
        textFill.box = painted.fillBox;
        textFill.baseSize = painted.painter->size();
        layer.textFill = std::move(textFill);
    }
    if (painted.glyphIndex && painted.painter)
        layer.glyphs = {painted.glyphIndex, {float(painted.glyphCounts.glyphs), float(painted.glyphCounts.words),
                                             float(painted.glyphCounts.lines)}};
    return painted.rect;
#else
    Q_UNUSED(layer); Q_UNUSED(style); Q_UNUSED(text); Q_UNUSED(layoutRect); Q_UNUSED(renderScale);
    Q_UNUSED(words); Q_UNUSED(marks); Q_UNUSED(windowStartUs); Q_UNUSED(windowDurationUs); Q_UNUSED(timelineUs); Q_UNUSED(fillRead); Q_UNUSED(glyphIndex);
    Q_UNUSED(setOut); Q_UNUSED(paddingInsideBounds);
    static bool warned = false;
    if (!warned) {
        warned = true;
        qWarning("text clips need DRIFT_WITH_SKIA; nothing drawn");
    }
    return {};
#endif
}

// Whole-block motion (opacity, offset, scale, rotation, blur) rides on the GPU layer, never on
// the pixels, so the painter's image stays the same size for every frame.
void applyTextBlockMotion(QList<drift::Effect> &effects, const drift::textanim::BlockProps &block, QRectF *destRect,
                          double *opacity, double *rotation)
{
    destRect->translate(block.dx, block.dy);
    if (!qFuzzyCompare(block.scale, 1.0)) {
        const QPointF centre = destRect->center();
        destRect->setSize(destRect->size() * block.scale);
        destRect->moveCenter(centre);
    }
    *opacity *= block.opacity;
    *rotation += block.rotation;
    if (block.blurPx > 0.5) {
        drift::Effect blur;
        blur.catalogId = QStringLiteral("builtin.effects.gaussian_blur");
        blur.parameters.insert(QStringLiteral("u_blurRadius"), block.blurPx);
        effects.append(blur);
    }
}

// A layer that draws nothing, holding a place for the editor's decorations on empty text.
class BlankPainter final : public drift::skia::VectorPainter
{
public:
    explicit BlankPainter(QSize size) : m_size(size) {}
    QSize size() const override { return m_size; }
    quint64 cacheKey() const override { return 1; }
    void paint(SkCanvas &) const override {}

private:
    QSize m_size;
};

#ifdef DRIFT_WITH_SKIA
// A vector layer is rasterized at its layout size, but the GPU may draw it larger: block and clip
// animation scale, a transform-layer parent, the scene camera or editor view, a 3D tilt. Redo the
// raster at the size the quad lands on so it is not a magnified bitmap, never past the canvas's own
// resolution and never smaller (shrinking is the mip chain's job). The scale is bucketed in quarter
// octaves so an animated zoom reuses cached rasters instead of repainting at every frame's size.
// Effects work in layer pixels, which would then mean something else, so those layers stay at 1.
void rasterAtDrawnSize(GpuLayer &layer, const QSize &canvas)
{
    if (!layer.vector || layer.screenSpace || !layer.effects.isEmpty())
        return;
    const QSize base = layer.vector->size();
    if (base.isEmpty())
        return;
    const QSizeF drawn = GpuCompositor::drawnSize(layer, canvas);
    const double wanted = qMax(drawn.width() / base.width(), drawn.height() / base.height());
    if (!(wanted > 1.0))
        return;
    double k = std::exp2(std::round(4.0 * std::log2(wanted)) / 4.0);
    k = qMin(k, qMin(double(canvas.width()) / base.width(), double(canvas.height()) / base.height()));
    if (k > 1.0) {
        layer.vector = drift::skia::scaledPainter(layer.vector, k);
        for (GpuTextFillStep &step : layer.textFill.steps) {
            step.matte = drift::skia::scaledPainter(step.matte, k);
            if (step.above)
                step.above = drift::skia::scaledPainter(step.above, k);
        }
    }
}
#endif

QMutex g_solidReasonMutex;
QHash<QString, QString> g_solidReasons;
std::function<void(const QString &)> g_solidReasonListener;

// Why a clip's solid text is drawn flat this frame, or nothing when it is not. Written only when it
// changes, so a steady frame takes the lock and compares.
void noteSolidFallback(const QString &clipId, const QString &reason)
{
    std::function<void(const QString &)> listener;
    {
        QMutexLocker lock(&g_solidReasonMutex);
        const auto it = g_solidReasons.find(clipId);
        if (reason.isEmpty()) {
            if (it == g_solidReasons.end())
                return;
            g_solidReasons.erase(it);
        } else if (it == g_solidReasons.end() || *it != reason) {
            g_solidReasons.insert(clipId, reason);
        } else {
            return;
        }
        listener = g_solidReasonListener;
    }
    if (listener)
        listener(clipId);
}

// What places a layer besides its own clip, for re-evaluating it at another instant inside its
// motion blur shutter: the transform layers over its track and the scene camera, as
// buildGpuScene's applyParent and applyCamera stamp them at the frame itself.
struct SceneMotionContext
{
    const drift::Project *project = nullptr;
    int trackIndex = -1;
    double renderScale = 1.0;
    QSize canvas;
    bool hasParents = false;
    bool ignoreCamera = false; // the clip's own switch
    drift::TimeUs frameDurationUs = 0;
    bool proceduralBlur = true; // off in live playback and while scrubbing
    bool deferEnvironmentMaps = false;
};

void applySceneAt(const SceneMotionContext &ctx, drift::TimeUs timelineUs, GpuMotionSample *sample,
                  drift::TransformParent *parentOut = nullptr)
{
    if (ctx.hasParents) {
        const QList<drift::TransformParent> parents =
            drift::transformParentsAt(*ctx.project, timelineUs, ctx.renderScale);
        if (ctx.trackIndex >= 0 && ctx.trackIndex < parents.size()) {
            const drift::TransformParent &parent = parents.at(ctx.trackIndex);
            sample->opacity *= parent.opacity;
            sample->parent = parent.matrix;
            sample->hasParent = parent.hasParent;
            if (parentOut)
                *parentOut = parent;
        }
    }
    const QSizeF canvas(ctx.canvas);
    drift::SceneCamera3d camera = drift::defaultSceneCamera(canvas);
    const drift::Clip *cameraClip = drift::cameraClipAt(ctx.project->tracks(), timelineUs);
    if (cameraClip) {
        camera = drift::sceneCameraFromClip(*cameraClip, timelineUs, ctx.renderScale,
                                            QSizeF(ctx.project->width(), ctx.project->height()));
    }
    sample->viewProj = drift::cameraViewProjection(camera, canvas);
    sample->viewActive = cameraClip != nullptr && !ctx.ignoreCamera;
}

// The sub-frame poses a clip's transform motion blur draws it at, or null when it hardly moves
// across the shutter. `poseAt` places the layer at a timeline instant.
template <typename PoseAt>
std::shared_ptr<const GpuMotionPath> motionPathFor(const drift::Clip &clip, drift::TimeUs timelineUs,
                                                   const SceneMotionContext &ctx, const PoseAt &poseAt)
{
    const double shutterUs = qBound(0.0, clip.motionBlur.shutterAngle, 360.0) / 360.0 * double(ctx.frameDurationUs);
    const drift::TimeUs first = clip.timelineStart;
    const drift::TimeUs last = qMax(first, clip.timelineStart + clip.timelineDuration - 1);
    // Centred on the frame. Clamped to the clip, so its first and last frames blur one-sided rather
    // than reading keyframes from before it starts or after it ends.
    const auto timeAt = [&](double u) {
        return qBound(first, timelineUs + drift::TimeUs(std::llround(shutterUs * (u - 0.5))), last);
    };

    // The longest path any corner travels across the shutter. Measured in project px, so a preview
    // at reduced resolution takes as many samples as the export does.
    constexpr int kProbes = 5;
    std::array<std::array<QPointF, 4>, kProbes> probes;
    std::array<bool, kProbes> placed{};
    for (int i = 0; i < kProbes; ++i)
        placed[size_t(i)] = layerCanvasQuad(poseAt(timeAt(double(i) / (kProbes - 1))), QSizeF(), ctx.canvas,
                                            &probes[size_t(i)]);
    double longest = 0.0;
    for (size_t corner = 0; corner < 4; ++corner) {
        double length = 0.0;
        for (size_t i = 1; i < size_t(kProbes); ++i) {
            if (placed[i - 1] && placed[i])
                length += QLineF(probes[i - 1][corner], probes[i][corner]).length();
        }
        longest = qMax(longest, length);
    }
    longest /= ctx.renderScale;
    // Under half a pixel the blur cannot show. Leaving the path off also keeps a still clip's
    // pixels exactly what they are with the blur switched off.
    if (longest < 0.5)
        return nullptr;

    double spacingPx = 1.0;
    int cap = 24;
    if (clip.motionBlur.quality == drift::MotionBlurQuality::Low) {
        spacingPx = 2.0;
        cap = 8;
    } else if (clip.motionBlur.quality == drift::MotionBlurQuality::High) {
        spacingPx = 0.5;
        cap = GpuMotionPath::kMaxSamples;
    }
    const int count = qBound(2, int(std::ceil(longest / spacingPx)), cap);
    auto path = std::make_shared<GpuMotionPath>();
    for (int i = 0; i < count; ++i)
        path->samples[size_t(i)] = poseAt(timeAt((i + 0.5) / count));
    path->count = count;
    return path;
}

// What a procedural clip's script and scene are built from at a timeline instant, where `placement`
// puts it.
drift::procedural3d::BuildInput proceduralInputAt(const drift::Project &project, const drift::Clip &clip,
                                                  drift::TimeUs timelineUs, const drift::ClipPlacement &placement,
                                                  double renderScale, int projectFps)
{
    // The script runs in project px whatever the render scale; only the draw matrix scales it.
    const QSizeF projectSize(project.width(), project.height());
    const drift::TimeUs clipTimeUs = timelineUs - clip.timelineStart;
    const QRectF &rect = placement.rect;
    drift::procedural3d::BuildInput input;
    input.clipId = clip.id;
    input.source = clip.procedural.isAnimated() ? clip.procedural.resolvedAt(clipTimeUs) : clip.procedural;
    input.sourceTimeUs = clip.timelineToSourceUs(timelineUs);
    input.frameRate = projectFps > 0 ? projectFps : 30;
    input.projectSize = projectSize;
    input.renderScale = renderScale;
    input.camera = drift::defaultSceneCamera(projectSize);
    if (const drift::Clip *cameraClip = drift::cameraClipAt(project.tracks(), timelineUs))
        input.camera = drift::sceneCameraFromClip(*cameraClip, timelineUs, 1.0, projectSize);
    input.projectRect = QRectF(rect.x() / renderScale, rect.y() / renderScale, rect.width() / renderScale,
                               rect.height() / renderScale);
    input.rotation = placement.rotation;
    input.projectPose = drift::clipPoseAt(clip, clipTimeUs, 1.0, project.height());
    input.renderPose = drift::clipPoseAt(clip, clipTimeUs, renderScale, project.height());
    input.exporting = t_exporting;
    input.projectId = project.id();
    return input;
}

// Where the transform layers put the world of a model or procedural clip.
QMatrix4x4 solidParentWorld(bool parent3d, const QMatrix4x4 &parentWorld, bool hasParent, const QTransform &parent)
{
    if (parent3d)
        return parentWorld;
    return hasParent ? drift::worldParentFromAffine(parent, {}) : QMatrix4x4();
}

QMatrix4x4 solidParentWorld(const GpuLayer &layer)
{
    return solidParentWorld(layer.parent3d, layer.parentWorld, layer.hasParent, layer.parent);
}

// Lights `layer`, whose v_world `toLights` maps into the lights' space, and notes the shadow it throws.
void stampSceneLights(GpuLayer &layer, const std::shared_ptr<drift::SceneLights> &lights, const QMatrix4x4 &toLights)
{
    layer.sceneLights = lights;
    layer.toLights = toLights;
    if (layer.castsShadow && layer.opacity >= drift::kMinCasterOpacity) {
        const std::array<float, 3> audio =
            layer.globalAudio
                ? std::array<float, 3>{layer.globalAudio->level, layer.globalAudio->bass, layer.globalAudio->beat}
                : std::array<float, 3>{};
        lights->casters.push_back({layer.model3d, layer.procedural, toLights, audio});
    }
}

// The sub-frame scenes a procedural clip's motion blur averages, or null when none of them differs
// from the frame's own, which `layer` already holds. Evaluated after it, so a script that fails has
// done so once and never gets here.
std::shared_ptr<const std::vector<GpuProceduralSample>> proceduralMotionFor(
    const drift::Project &project, const drift::Clip &clip, drift::TimeUs timelineUs, const GpuLayer &layer,
    const SceneMotionContext &ctx, int projectFps)
{
    const int count = clip.motionBlur.quality == drift::MotionBlurQuality::Low    ? 4
                      : clip.motionBlur.quality == drift::MotionBlurQuality::High ? 16
                                                                                  : 8;
    const double shutterUs = qMin(clip.motionBlur.shutterAngle, 360.0) / 360.0 * double(ctx.frameDurationUs);
    // Clamped to the clip as in motionPathFor, but a transition also shows a clip past its ends.
    const drift::TimeUs first = qMin(clip.timelineStart, timelineUs);
    const drift::TimeUs last = qMax(clip.timelineStart + clip.timelineDuration - 1, timelineUs);

    SceneMotionContext scene = ctx;
    scene.ignoreCamera = clip.ignoreCamera || layer.procedural->ownCamera();
    const auto placedAt = [&](drift::TimeUs t, const drift::ClipPlacement &placement) {
        GpuProceduralSample sample;
        // Its whole picture is what the clip's in and out animation moves.
        sample.pose.rect = QRectF(QPointF(0, 0), QSizeF(ctx.canvas));
        applyClipBodyAnimation(clip, t, placement.rect.width(), placement.rect.height(), &sample.pose.rect,
                               &sample.pose.rotation);
        drift::TransformParent parent;
        applySceneAt(scene, t, &sample.pose, &parent);
        sample.parent3d = parent.in3d;
        sample.parentWorld = parent.world;
        sample.parentEyeView = parent.eyeView;
        sample.toLights = drift::drawToLights(solidParentWorld(sample.parent3d, sample.parentWorld,
                                                               sample.pose.hasParent, sample.pose.parent),
                                              ctx.renderScale, true);
        return sample;
    };
    const auto placementAt = [&](drift::TimeUs t) {
        return placementForClip(clip, t, project.width(), project.height(), ctx.renderScale);
    };
    const auto samePlace = [](const GpuProceduralSample &a, const GpuProceduralSample &b) {
        return a.pose.rect == b.pose.rect && a.pose.rotation == b.pose.rotation
               && a.pose.hasParent == b.pose.hasParent && a.pose.parent == b.pose.parent
               && a.pose.viewActive == b.pose.viewActive
               && (!a.pose.viewActive || a.pose.viewProj == b.pose.viewProj) && a.parent3d == b.parent3d
               && a.parentWorld == b.parentWorld && a.parentEyeView == b.parentEyeView;
    };

    const GpuProceduralSample centre = placedAt(timelineUs, placementAt(timelineUs));
    auto samples = std::make_shared<std::vector<GpuProceduralSample>>();
    samples->reserve(size_t(count));
    bool moves = false;
    for (int i = 0; i < count; ++i) {
        const double u = (i + 0.5) / count - 0.5;
        const drift::TimeUs t = qBound(first, timelineUs + drift::TimeUs(std::llround(shutterUs * u)), last);
        const drift::ClipPlacement placement = placementAt(t);
        GpuProceduralSample sample = placedAt(t, placement);
        if (placement.rect.width() > 0.5 && placement.rect.height() > 0.5) {
            drift::procedural3d::BuildInput input =
                proceduralInputAt(project, clip, t, placement, ctx.renderScale, projectFps);
            input.frameTimeUs = layer.procedural->sourceTimeUs;
            sample.request = drift::procedural3d::makeProceduralRequest(input);
            // A script that fails here would only fail, or time out, again for the rest. The frame
            // itself is good, so it is shown sharp.
            if (!sample.request)
                return nullptr;
        }
        moves = moves || !sample.request || !samePlace(sample, centre)
                || !drift::procedural3d::sameDrawing(*sample.request, *layer.procedural);
        samples->push_back(std::move(sample));
    }
    return moves ? samples : nullptr;
}

// `motion` is null where the layer takes no motion blur: the 3D view, a track input.
GpuLayer buildGpuLayer(const drift::Project &project, const drift::Clip &clip,
                       drift::TimeUs timelineUs, int projectWidth,
                       int projectHeight, double renderScale, int canvasWidth, int canvasHeight,
                       int projectFps, const QList<drift::Effect> &laneEffects = {},
                       const QList<drift::LaneMask> &laneMasks = {},
                       bool editingText = false, const SceneMotionContext *motion = nullptr)
{
    GpuLayer layer;

    const drift::TimeUs clipTimeUs = timelineUs - clip.timelineStart;

    const drift::ClipPlacement placement =
        placementForClip(clip, timelineUs, projectWidth, projectHeight, renderScale);
    const double x = placement.rect.x();
    const double y = placement.rect.y();
    const double w = placement.rect.width();
    const double h = placement.rect.height();
    double rotation = placement.rotation;
    if (w <= 0.5 || h <= 0.5)
        return layer;
    const double contentRenderScale = renderScale * contentScaleForClip(clip, timelineUs);

    const int layoutW = qMax(1, qRound(w));
    QRectF layoutRect(x, y, w, h);
    QRectF destRect = layoutRect;
    double opacity = opacityForClip(clip, timelineUs);
    // For the motion blur's sub-frame poses: the destination before any whole-block or body motion,
    // and what a text block's own motion is evaluated from. The poses reuse this frame's layout.
    QRectF restRect;
    struct TextBlockSource
    {
        drift::TextStyle style;
        std::shared_ptr<const drift::text::FragmentSet> set;
        QRectF layoutRect;
        TextWords words;
        drift::TimeUs windowStartUs = 0;
        drift::TimeUs windowDurationUs = 0;
        bool scrolls = false;
    } blockSource;

    // Keyframed style scalars are baked for this instant; the renderers only see numbers.
    drift::Clip resolvedText;
    const drift::Clip *textClip = &clip;
    if ((clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle)
        && clip.textStyle.isAnimated()) {
        resolvedText = clip;
        resolvedText.textStyle = clip.textStyle.resolvedAt(clipTimeUs);
        textClip = &resolvedText;
    }

    QString renderedText;
    QRectF textBoundsRect = layoutRect;
    if (clip.type == drift::ClipType::Text) {
        const bool scripted = !clip.textScript.isEmpty() && !editingText;
        renderedText = scripted ? drift::scriptedTextAt(project, clip, timelineUs).text
            : (editingText || !clip.textContent.isEmpty() ? clip.textContent : clip.name);
        layoutRect = textBoxRect(clip, textClip->textStyle, renderedText, layoutRect, rotation, contentRenderScale);
        textBoundsRect = layoutRect;
        destRect = layoutRect;
        layoutRect = drift::text::textContentRect(layoutRect, textClip->textStyle,
                                                 clip.textPaddingInsideBounds, contentRenderScale);
    }
    const int layoutH = qMax(1, qRound(destRect.height()));

    const TextFillRead textFill{&project, clip.id, canvasWidth, canvasHeight, clip.timelineStart};
    bool wantsGlyphIndex = false;
    QList<GpuShaderAnim> textShaderAnims;
    if (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle)
        wantsGlyphIndex = textSlotsWantGlyphIndex(textClip->textStyle.animation);
    for (const drift::Effect &effect : clip.effects) {
        const EffectPresetEntry *def = effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
        wantsGlyphIndex = wantsGlyphIndex || (def && def->needsGlyphIndex);
    }
    // Extruded text goes through the model renderer in place of the painter, into a canvas-sized layer
    // like a model clip. False, with the layer untouched, when the style is flat or the block cannot
    // be extruded; the caller then paints it flat.
    bool solidText = false;
#ifdef DRIFT_WITH_SKIA
    const auto trySolidText = [&](const drift::TextStyle &style, const QString &text, const QRectF &rect,
                                  const TextWords &words, const QList<drift::text::WordMark> &marks,
                                  drift::TimeUs windowStartUs, drift::TimeUs windowDurationUs, bool scrolls) {
        if (!style.solid3d.enabled || editingText) {
            noteSolidFallback(clip.id, {});
            return false;
        }
        drift::skia::TextPaintRequest request;
        if (!makeTextRequest(request, style, text, rect, contentRenderScale, words, marks, windowStartUs,
                             windowDurationUs, timelineUs, projectFps, false, false, renderScale, rotation))
            return false;
        drift::textanim::BlockProps block = request.frame.block;
        if (scrolls && style.scroll != drift::TextScroll::None) {
            const double bleed = drift::text::bleedFor(style) * contentRenderScale;
            const QPointF scroll = drift::textScrollOffset(
                style, rect.adjusted(-bleed, -bleed, bleed, bleed),
                QSizeF(projectWidth * renderScale, projectHeight * renderScale), clipTimeUs, clip.timelineDuration);
            block.dx += scroll.x();
            block.dy += scroll.y();
        }
        QList<drift::Effect> blur;
        QRectF moved = rect;
        double turn = rotation;
        double blockOpacity = opacity;
        applyTextBlockMotion(blur, block, &moved, &blockOpacity, &turn);
        applyClipBodyAnimation(clip, timelineUs, w, h, &moved, &turn);
        QRectF placed = rect;
        placed.moveCenter(moved.center());
        QString why;
        const auto solid = drift::text::makeSolidTextRequest(
            request, placed, turn, moved.width() / rect.width(), drift::clipPoseAt(clip, clipTimeUs, renderScale, projectHeight),
            QSizeF(canvasWidth, canvasHeight), &why);
        noteSolidFallback(clip.id, why);
        if (!solid)
            return false;
        layer.model3d = solid;
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
        // The glyph index is a painter raster; an effect that reads it has nothing to read here.
        layer.effects.removeIf([](const drift::Effect &effect) {
            const EffectPresetEntry *def =
                effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
            return def && def->needsGlyphIndex;
        });
        layer.effects.append(blur);
        opacity = blockOpacity;
        destRect = QRectF(0, 0, canvasWidth, canvasHeight);
        rotation = 0.0;
        layer.screenSpace = true;
        solidText = true;
        return true;
    };
#endif

    if (clip.type == drift::ClipType::Text) {
        // The painter's image carries a bleed margin for the strokes, shadows, box and the
        // animation envelope, so its destination rect is wider than the layout rect.
        drift::textanim::BlockProps block;
        // Being edited, the text is what the editor holds, empty or not: the clip name is only
        // the stand-in for a clip that has never had text.
        // A script replaces the text outright; one that fails shows nothing, and the inspector says why.
        const QString &shown = renderedText;
        const TextWords textWords = textWordsFor(clip, textClip->textStyle, timelineUs);
        const QList<drift::text::WordMark> marks = drift::text::wordMarksFromRoles(clip.textWordRoles);
        QRectF rasterRect = layoutRect;
#ifdef DRIFT_WITH_SKIA
        trySolidText(textClip->textStyle, shown, layoutRect, textWords, marks, clip.timelineStart,
                     clip.timelineDuration, true);
#endif
        if (!solidText) {
            rasterRect = fillTextLayer(layer, textClip->textStyle, shown, layoutRect, contentRenderScale, textWords,
                                       marks, clip.timelineStart, clip.timelineDuration, timelineUs, projectFps,
                                       &block, editingText, &textFill, wantsGlyphIndex, renderScale, rotation,
                                       &blockSource.set, clip.textPaddingInsideBounds);
        }
        if (editingText && !layer.hasPixels()) {
            // Empty or blank text paints nothing, but the layer must exist for the caret's.
            layer.vector = std::make_shared<BlankPainter>(QSize(layoutW, layoutH));
            rasterRect = layoutRect;
        }
        if (!solidText) {
            // The GPU layer rotates around destRect.center(); when asymmetric padding or ink
            // alignment shifts the content rect off textBoundsRect.center(), rotate that offset so
            // the layer still pivots about the clip bounds like the overlay and inline editor.
            const QPointF offset = rasterRect.center() - textBoundsRect.center();
            if (!qFuzzyIsNull(rotation) && (!qFuzzyIsNull(offset.x()) || !qFuzzyIsNull(offset.y()))) {
                const double rad = qDegreesToRadians(rotation);
                const double c = std::cos(rad);
                const double s = std::sin(rad);
                rasterRect.translate(offset.x() * c - offset.y() * s - offset.x(),
                                     offset.x() * s + offset.y() * c - offset.y());
            }
            layer.effects = resolvedClipEffects(clip, clipTimeUs);
            destRect = rasterRect;
            appendTextShaderAnims(textShaderAnims, textClip->textStyle.animation, clip.timelineStart,
                                  clip.timelineDuration, timelineUs, clipTimeUs);
        }
        if (!solidText && !editingText && layer.hasPixels()
            && textClip->textStyle.scroll != drift::TextScroll::None) {
            const QPointF scroll = drift::textScrollOffset(
                textClip->textStyle, rasterRect, QSizeF(projectWidth * renderScale, projectHeight * renderScale),
                clipTimeUs, clip.timelineDuration);
            block.dx += scroll.x();
            block.dy += scroll.y();
        }
        if (!solidText) {
            restRect = destRect;
            blockSource.style = textClip->textStyle;
            blockSource.layoutRect = layoutRect;
            blockSource.words = textWords;
            blockSource.windowStartUs = clip.timelineStart;
            blockSource.windowDurationUs = clip.timelineDuration;
            blockSource.scrolls = !editingText && layer.hasPixels()
                                  && textClip->textStyle.scroll != drift::TextScroll::None;
            applyTextBlockMotion(layer.effects, block, &destRect, &opacity, &rotation);
        }
    } else if (clip.type == drift::ClipType::Subtitle) {
        const drift::TimeUs localUs = timelineUs - clip.timelineStart;
        const drift::SubtitleCue *cue = nullptr;
        drift::TextStyle cueStyle = textClip->textStyle;
        QRectF cueRect = layoutRect;
        drift::TimeUs windowStartUs = 0;
        drift::TimeUs windowEndUs = 0;
        std::shared_ptr<const QList<drift::CaptionPage>> pages;
        if (drift::captionIsPlain(textClip->textStyle, clip.subtitleCues)) {
            cue = activeSubtitleCueAt(clip.subtitleCues, localUs);
            if (cue) {
                windowStartUs = cue->startUs;
                windowEndUs = cue->endUs;
            }
        } else {
            pages = drift::captionPagesForClip(textClip->textStyle, clip.subtitleCues);
            if (const drift::CaptionPage *page = drift::captionPageAt(*pages, localUs)) {
                cue = &page->cue;
                windowStartUs = page->windowStartUs;
                windowEndUs = page->windowEndUs;
                cueStyle = drift::captionCueStyle(textClip->textStyle, page->cue);
                if (cueStyle.caption.positionY >= 0.0) {
                    cueStyle.valign = drift::TextVAlign::Middle;
                    cueRect.moveCenter(QPointF(cueRect.center().x(), cueStyle.caption.positionY * projectHeight * renderScale));
                }
            }
        }
        if (!cue || cue->text.trimmed().isEmpty())
            return layer;

        // Each cue animates in and out on its own window, so cues play one after another.
        drift::textanim::BlockProps block;
        const TextWords cueWords = textWordsFor(cueStyle, *cue, clip.timelineStart, localUs);
        const QList<drift::text::WordMark> cueMarks = drift::text::wordMarksFromCue(cue->words);
#ifdef DRIFT_WITH_SKIA
        trySolidText(cueStyle, cue->text, cueRect, cueWords, cueMarks, clip.timelineStart + windowStartUs,
                     windowEndUs - windowStartUs, false);
#endif
        if (!solidText) {
            const QRectF rasterRect =
                fillTextLayer(layer, cueStyle, cue->text, cueRect, contentRenderScale, cueWords, cueMarks,
                              clip.timelineStart + windowStartUs, windowEndUs - windowStartUs, timelineUs, projectFps,
                              &block, false, &textFill, wantsGlyphIndex, renderScale, rotation, &blockSource.set);
            if (!layer.hasPixels())
                return layer;
            layer.effects = resolvedClipEffects(clip, clipTimeUs);
            destRect = rasterRect;
            appendTextShaderAnims(textShaderAnims, cueStyle.animation, clip.timelineStart + windowStartUs,
                                  windowEndUs - windowStartUs, timelineUs, clipTimeUs);
            restRect = destRect;
            blockSource.style = cueStyle;
            blockSource.layoutRect = cueRect;
            blockSource.words = cueWords;
            blockSource.windowStartUs = clip.timelineStart + windowStartUs;
            blockSource.windowDurationUs = windowEndUs - windowStartUs;
            applyTextBlockMotion(layer.effects, block, &destRect, &opacity, &rotation);
        }
    } else if (clip.type == drift::ClipType::Shape) {
#ifdef DRIFT_WITH_SKIA
        // The painter's image carries a bleed margin for strokes, shadows and glows, so its
        // destination rect is wider than the layout rect.
        drift::skia::ShapePaintRequest request;
        request.style = clip.shapeStyle.isAnimated() ? clip.shapeStyle.resolvedAt(clipTimeUs) : clip.shapeStyle;
        request.layoutRect = layoutRect;
        request.renderScale = contentRenderScale;
        request.timeSec = drift::usToSeconds(qMax<drift::TimeUs>(0, clipTimeUs));
        request.frameRate = projectFps;
        const drift::skia::ShapePainterResult painted = drift::skia::makeShapePainter(request);
        layer.vector = painted.painter;
        destRect = painted.rect;
#else
        static bool warned = false;
        if (!warned) {
            warned = true;
            qWarning("shape clips need DRIFT_WITH_SKIA; nothing drawn");
        }
#endif
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
    } else if (clip.type == drift::ClipType::Generator) {
#ifdef DRIFT_WITH_SKIA
        drift::skia::GeneratorPaintRequest request;
        request.source = clip.procedural;
        request.resolved = clip.procedural.isAnimated() ? clip.procedural.resolvedAt(clipTimeUs) : clip.procedural;
        request.clipId = clip.id;
        request.layoutRect = layoutRect;
        request.renderScale = contentRenderScale;
        request.clipTimeUs = clipTimeUs;
        request.frameRate = projectFps;
        request.textStyle = clip.textStyle.isAnimated() ? clip.textStyle.resolvedAt(clipTimeUs) : clip.textStyle;
        QString sprite = request.resolved.parameters.value(QStringLiteral("spriteImage")).toString();
        if (!sprite.isEmpty() && !QFileInfo::exists(sprite))
            sprite = emojiImagePath(sprite);
        request.spriteImagePath = sprite;
        layer.vector = drift::skia::makeGeneratorPainter(request).painter;
#else
        static bool warned = false;
        if (!warned) {
            warned = true;
            qWarning("generator clips need DRIFT_WITH_SKIA; nothing drawn");
        }
#endif
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
    } else if (clip.type == drift::ClipType::Vector) {
        drift::vec::RenderRequest request;
        // Keyframed SVG overrides are baked for this instant; the renderer only sees values.
        request.keyframed = clip.vector.isAnimated();
        request.source = request.keyframed ? clip.vector.resolvedAt(clipTimeUs) : clip.vector;
        request.size = QSize(layoutW, layoutH);
        // Speed, curves and reverse are the ordinary source remap; the renderer adds the
        // start offset and folds by the loop mode.
        request.animUs = clip.timelineToSourceUs(timelineUs) - clip.srcIn;
        layer.vector = drift::vec::makePainter(request);
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
    } else if (clip.type == drift::ClipType::Pdf) {
        layer.source = drift::renderPdfViewport(
            clip.pdf.resolvedAt(clip.timelineToSourceUs(timelineUs) - clip.srcIn),
            QSize(layoutW, layoutH));
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
    } else if (clip.type == drift::ClipType::Model3d) {
        drift::model3d::RenderRequest request;
        request.path = clip.path;
        request.source = clip.model3d.isAnimated() ? clip.model3d.resolvedAt(clipTimeUs) : clip.model3d;
        request.animUs = clip.timelineToSourceUs(timelineUs) - clip.srcIn;
        // The model sits in the world like any 3D layer, its bounding box fitted to the clip rect.
        request.rect = layoutRect;
        request.rotation = rotation;
        request.pose = drift::clipPoseAt(clip, clipTimeUs, renderScale, projectHeight);
        request.canvas = QSizeF(canvasWidth, canvasHeight);
        layer.model3d = drift::model3d::makeDrawRequest(request);
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
        // The model is drawn already in place, through the viewpoint, into a canvas-sized layer:
        // nothing can be clipped at a rect edge, and the layer itself is not moved again.
        destRect = QRectF(0, 0, canvasWidth, canvasHeight);
        rotation = 0.0;
        layer.screenSpace = true;
    } else if (clip.type == drift::ClipType::Procedural) {
        layer.procedural = drift::procedural3d::makeProceduralRequest(
            proceduralInputAt(project, clip, timelineUs, placement, renderScale, projectFps));
        if (layer.procedural && motion && motion->proceduralBlur && clip.motionBlur.enabled
            && clip.motionBlur.shutterAngle > 0.0) {
            layer.proceduralMotion = proceduralMotionFor(project, clip, timelineUs, layer, *motion, projectFps);
        }
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
        // Drawn already in place, like a model: world geometry through the shared viewpoint, or flat
        // through the script's own camera. Either way the layer is the whole canvas.
        destRect = QRectF(0, 0, canvasWidth, canvasHeight);
        rotation = 0.0;
        layer.screenSpace = true;
    } else if (clip.type == drift::ClipType::Composite) {
        if (const drift::Project *nested = nestedProject(project, clip)) {
            const NestedScope scope(clip);
            FrameCompositor::RenderOptions nestedOptions;
            nestedOptions.frameDurationUs = motion ? motion->frameDurationUs : 0;
            nestedOptions.skipProceduralBlur = !motion || !motion->proceduralBlur;
            nestedOptions.deferEnvironmentMaps = motion && motion->deferEnvironmentMaps;
            auto scene = std::make_shared<GpuScene>(
                buildGpuScene(*nested, clip.timelineToSourceUs(timelineUs), canvasWidth,
                              canvasHeight, renderScale, nestedOptions, true));
            if (!scene->items.isEmpty())
                layer.nested = std::move(scene);
        }
        layer.effects = resolvedClipEffects(clip, clipTimeUs);
    } else {
        // Bounded by the canvas, not the layout rect — see decodeClipMediaFrame.
        const QSize bound =
            decodeBoundForClip(clip, projectWidth, projectHeight, renderScale, canvasWidth, canvasHeight);
        // A lone cutout swaps in its own foreground, which the ring records instead of this frame.
        const bool cutout = laneMasks.size() == 1 && !laneMasks.first().mask.mediaFgrPath.isEmpty()
                            && !laneMasks.first().mask.invert;
        const bool neighbours = clip.type == drift::ClipType::Video && !cutout;
        const QList<drift::Effect> clipEffects = resolvedClipEffects(clip, clipTimeUs);
        if (neighbours)
            fillGpuLayerPast(layer, clip, timelineUs, projectFps,
                             qMax(exactHistoryFrames(clipEffects), exactHistoryFrames(laneEffects)),
                             bound.width(), bound.height());
        fillGpuLayerPixels(layer, clip, timelineUs, bound.width(), bound.height());
        if (neighbours && layer.video.isValid()) {
            fillGpuLayerFuture(layer, clip, timelineUs, projectFps,
                               qMax(futureFrameCount(clipEffects), futureFrameCount(laneEffects)),
                               bound.width(), bound.height());
            int sourcePast = 0;
            int sourceFuture = 0;
            sourceNeighbourFrames(clipEffects, &sourcePast, &sourceFuture);
            sourceNeighbourFrames(laneEffects, &sourcePast, &sourceFuture);
            fillGpuLayerSourceNeighbours(layer, clip, timelineUs, projectFps, sourcePast, sourceFuture,
                                         bound.width(), bound.height());
        }
        layer.effects = clipEffects;
        layer.effectSize = largestClipRect(clip, projectWidth, projectHeight, renderScale);
    }

    if (!layer.hasPixels())
        return layer;

    // Masks are normalized to the clip's frame, as their handles are, while these layers are rasters
    // with a bleed around it. Whole-block text motion plays behind the masks; the clip's own animation
    // carries them along. It moves a model or procedural clip's whole canvas, masks included.
    const bool drawnInPlace = clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural;
    const bool masksOnClipFrame = !laneMasks.isEmpty()
                                  && (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle
                                      || clip.type == drift::ClipType::Shape || drawnInPlace);
    if (masksOnClipFrame) {
        layer.maskRect = textBoundsRect;
        layer.maskRotation = placement.rotation;
        layer.maskSize = QSize(qMax(1, qRound(textBoundsRect.width())), qMax(1, qRound(textBoundsRect.height())));
        if (!editingText && !drawnInPlace)
            applyClipBodyAnimation(clip, timelineUs, w, h, &layer.maskRect, &layer.maskRotation);
    }
    if (restRect.isNull())
        restRect = destRect;
    if (!editingText && !solidText)
        applyClipBodyAnimation(clip, timelineUs, w, h, &destRect, &rotation);

    fillGpuLayerMasks(project, layer, clip, laneMasks, timelineUs, canvasWidth, canvasHeight, renderScale,
                      projectFps);
    layer.rect = destRect;
    layer.rotation = rotation;
    // Depth sorting needs a pose to sort by, and the dest-reading blend modes copy the canvas
    // aside before they draw, which a depth test cannot see through. Enforced here as well as in
    // the setter, so an imported or hand-edited project cannot ask for something undrawable.
    layer.depthOcclude = clip.depthOcclude && clip.layer3d
                         && clip.blendMode == drift::BlendMode::Normal;
    // A script with its own camera is a flat picture: it has no depth in the shared world.
    if (layer.procedural && layer.procedural->ownCamera())
        layer.depthOcclude = false;
    // The pose of a model or procedural clip is already inside its request: the layer is drawn in
    // place, and a pose on it would tilt the whole canvas-sized quad a second time.
    if (clip.type != drift::ClipType::Model3d && clip.type != drift::ClipType::Procedural && !solidText) {
        layer.pose3d = drift::clipPoseAt(clip, clipTimeUs, renderScale, projectHeight);
    }
    layer.flipH = placement.flipH;
    layer.flipV = placement.flipV;
    layer.opacity = opacity;
    layer.clipTimeUs = timelineUs - clip.timelineStart;
    layer.frameRate = projectFps;
    layer.historyScope = t_historyScope;
    layer.historyKey = streamIdFor(clip.id);
    // After the clip's own chain: a lane sits above the clip in the timeline, so it reads as the
    // later treatment. Derived face slots come after, so a lane's face effect binds too.
    layer.effects.append(laneEffects);
    layer.faceSlots = faceSlotsForClip(clip, layer.effects, timelineUs);
    layer.depth = depthFrameForClip(clip, layer.effects, timelineUs);
    for (const bool isIn : {true, false}) {
        const drift::ClipAnimation &anim = isIn ? clip.animIn : clip.animOut;
        const AnimationPresetEntry *def = animationDefForId(anim.kindId);
        if (!def || !def->gpu.valid)
            continue;
        const std::optional<double> progress = drift::clipAnimationProgress(
            clip.timelineStart, clip.timelineDuration, anim, isIn, timelineUs);
        if (!progress)
            continue;
        GpuShaderAnim shader;
        shader.cacheKey = QLatin1String(kAnimationCacheKeyPrefix) + def->meta.id;
        shader.gpu = &def->gpu;
        shader.params = resolvedAnimationParameters(anim.parameters, *def);
        shader.params.insert(QStringLiteral("u_direction"), isIn ? 0.0 : 1.0);
        shader.progress = *progress;
        shader.timeUs = clipTimeUs;
        layer.shaderAnims.append(shader);
    }
    if (solidText) {
        // Like the effects, these read the painter's glyph index, which extruded text does not have.
        layer.shaderAnims.removeIf([](const GpuShaderAnim &anim) { return anim.gpu && anim.gpu->needsGlyphIndex; });
    } else {
        layer.shaderAnims.append(textShaderAnims);
    }

    // Transform motion blur re-places the layer through the shutter; its pixels stay this frame's.
    // A screen-space layer is drawn in place, so it has no placement to vary (a procedural clip has
    // proceduralMotion instead), and depth occlusion needs the one quad the depth test sees.
    if (motion && clip.motionBlur.enabled && clip.motionBlur.shutterAngle > 0.0 && !layer.screenSpace
        && !editingText && !layer.depthOcclude) {
        const bool posed = clip.type != drift::ClipType::Model3d && clip.type != drift::ClipType::Procedural;
#ifdef DRIFT_WITH_SKIA
        const bool blockMoves = blockSource.set && !blockSource.set->frags.isEmpty()
                                && drift::resolveTextAnimation(blockSource.style.animation).set.isActive();
#endif
        SceneMotionContext scene = *motion;
        scene.ignoreCamera = clip.ignoreCamera;
        const auto poseAt = [&](drift::TimeUs t) {
            GpuMotionSample sample;
            const drift::ClipPlacement at = placementForClip(clip, t, projectWidth, projectHeight, renderScale);
            // The destination keeps its place relative to the layout box, as the pixels were laid out.
            const double sx = at.rect.width() / w;
            const double sy = at.rect.height() / h;
            sample.rect = QRectF(at.rect.x() + (restRect.x() - x) * sx, at.rect.y() + (restRect.y() - y) * sy,
                                 restRect.width() * sx, restRect.height() * sy);
            sample.rotation = at.rotation;
            sample.opacity = opacityForClip(clip, t);
            drift::textanim::BlockProps block;
#ifdef DRIFT_WITH_SKIA
            // The block's motion from the fragments laid out for this frame: re-laying the text out
            // per sample would cost a shaping pass each, for glyphs that do not change.
            if (blockMoves) {
                const drift::TextStyle &style = blockSource.style;
                const drift::ResolvedTextAnimation anim = drift::resolveTextAnimation(style.animation);
                const drift::textanim::EvalContext ctx = drift::text::evalContextFor(
                    style, blockSource.layoutRect, contentRenderScale, blockSource.windowStartUs,
                    blockSource.windowDurationUs, t, blockSource.words.active, blockSource.words.timing);
                const int paintActive =
                    style.accent.rule == drift::WordAccentRule::Karaoke ? blockSource.words.active : -1;
                drift::textanim::Bounds envelope;
                block = drift::text::evaluateTextFrame(style, anim.set, anim.resolved, *blockSource.set, ctx,
                                                       paintActive, &envelope)
                            .block;
            }
#endif
            if (blockSource.scrolls) {
                const QPointF scroll = drift::textScrollOffset(
                    blockSource.style, restRect, QSizeF(projectWidth * renderScale, projectHeight * renderScale),
                    t - clip.timelineStart, clip.timelineDuration);
                block.dx += scroll.x();
                block.dy += scroll.y();
            }
            sample.rect.translate(block.dx, block.dy);
            if (!qFuzzyCompare(block.scale, 1.0)) {
                const QPointF centre = sample.rect.center();
                sample.rect.setSize(sample.rect.size() * block.scale);
                sample.rect.moveCenter(centre);
            }
            sample.opacity *= block.opacity;
            sample.rotation += block.rotation;
            if (masksOnClipFrame) {
                sample.maskRect = QRectF(at.rect.x() + (textBoundsRect.x() - x) * sx,
                                         at.rect.y() + (textBoundsRect.y() - y) * sy,
                                         textBoundsRect.width() * sx, textBoundsRect.height() * sy);
                sample.maskRotation = at.rotation;
                applyClipBodyAnimation(clip, t, at.rect.width(), at.rect.height(), &sample.maskRect,
                                       &sample.maskRotation);
            }
            applyClipBodyAnimation(clip, t, at.rect.width(), at.rect.height(), &sample.rect, &sample.rotation);
            if (posed)
                sample.pose3d = drift::clipPoseAt(clip, t - clip.timelineStart, renderScale, projectHeight);
            applySceneAt(scene, t, &sample);
            return sample;
        };
        layer.motion = motionPathFor(clip, timelineUs, *motion, poseAt);
    }
    layer.valid = true;
    return layer;
}

// The editor's caret, selection and preedit underline as a layer of their own, placed exactly
// where the text layer is but with none of its effects, masks or fades: a blurred or glowing clip
// still gets a crisp caret. It follows the text layer's transform, parent and camera by copying
// them; only the rect differs, because the decorations have their own bleed.
void appendTextEditDecor(GpuScene &scene, const GpuItem &textItem, const drift::Clip &clip,
                         const FrameCompositor::RenderOptions::TextEditDecor &edit, drift::TimeUs timelineUs,
                         int projectWidth, int projectHeight, double renderScale)
{
#ifdef DRIFT_WITH_SKIA
    const FrameCompositor::TextEditGeometry geometry = FrameCompositor::textEditGeometry(
        clip, clip.textContent, timelineUs, projectWidth, projectHeight, renderScale);
    drift::skia::TextEditPaintRequest request;
    request.set = geometry.set;
    request.layoutRect = geometry.layoutRect;
    request.renderScale = geometry.contentScale;
    request.cursor = edit.cursor;
    request.selStart = edit.selStart;
    request.selEnd = edit.selEnd;
    request.preeditStart = edit.preeditStart;
    request.preeditLength = edit.preeditLength;
    request.caretColor = edit.caretColor;
    request.selectionColor = edit.selectionColor;
    const drift::skia::TextPainterResult painted = drift::skia::makeTextEditPainter(request);
    if (!painted.painter)
        return;

    GpuItem item = textItem;
    GpuLayer &layer = item.layer;
    layer.vector = painted.painter;
    layer.source = QImage();
    layer.effects.clear();
    layer.masks.clear();
    layer.maskMedia.clear();
    layer.maskPatch.clear();
    layer.fgr = {};
    layer.faceSlots.clear();
    layer.depth.reset();
    layer.depthOcclude = false;
    layer.emitDepthCanvas = false;
    layer.occluderItem = -1;
    layer.opacity = 1.0;
    item.blend = drift::BlendMode::Normal;
    QRectF rect = painted.rect;
    rect.moveCenter(textItem.layer.rect.center());
    layer.rect = rect;
    scene.items.append(item);
#else
    Q_UNUSED(scene); Q_UNUSED(textItem); Q_UNUSED(clip); Q_UNUSED(edit); Q_UNUSED(timelineUs);
    Q_UNUSED(projectWidth); Q_UNUSED(projectHeight); Q_UNUSED(renderScale);
#endif
}

// A composite's models leave its flat picture and join this scene right after it, placed through
// the composite's pose. They are then seen by this scene's camera (or the 3D view) in depth and
// occlude against the clips around them, instead of being baked flat into one card. Everything
// else in the composite stays on that card.
//
// A model stays baked when something laid out on the composite's card would have to follow it:
// masks on the composite, a tilted transform layer over the model, a nested adjustment above it, or
// a depth occluder indexed into the nested scene.
//
// A lifted model keeps the lights of its own sequence, whose space it was stamped for. Without any
// there, it is lit by `lights`, the outer scene's, and throws its shadow into that.
void liftNestedModels(GpuScene &scene, int compositeIndex, const QSizeF &canvas,
                      const std::shared_ptr<drift::SceneLights> &lights, double renderScale)
{
    GpuItem &composite = scene.items[compositeIndex];
    const GpuLayer &host = composite.layer;
    if (!host.nested || !host.masks.isEmpty())
        return;

    // Nested world (canvas px from the top-left) -> the composite's unit quad -> outer world. Depth
    // scales with the card, so a shrunken composite keeps its models' proportions.
    const double zScale = std::sqrt(std::abs(host.rect.width() * host.rect.height())
                                    / (canvas.width() * canvas.height()));
    QMatrix4x4 toQuad;
    toQuad.scale(float(2.0 / canvas.width()), float(2.0 / canvas.height()), float(zScale));
    toQuad.translate(float(-canvas.width() * 0.5), float(-canvas.height() * 0.5));
    const QMatrix4x4 hostWorld =
        drift::clipQuadToWorld(host.rect, host.rotation, host.flipH, host.flipV, host.pose3d, canvas) * toQuad;

    const auto rekeyed = [](const auto &inputs, int base) {
        std::remove_cvref_t<decltype(inputs)> out;
        for (auto it = inputs.cbegin(); it != inputs.cend(); ++it) {
            const qsizetype slash = it.key().indexOf(QLatin1Char('/'));
            out.insert(QStringLiteral("%1/%2").arg(it.key().left(slash).toInt() + base).arg(it.key().mid(slash + 1)),
                       it.value());
        }
        return out;
    };

    auto nested = std::make_shared<GpuScene>(*host.nested);
    QList<GpuItem> lifted;
    bool underAdjustment = false;
    // Top-down, so an adjustment is seen before the layers it grades.
    for (qsizetype i = nested->items.size() - 1; i >= 0; --i) {
        const GpuItem &candidate = nested->items.at(i);
        if (candidate.isAdjustment) {
            underAdjustment = true;
            continue;
        }
        const GpuLayer &source = candidate.layer;
        if (candidate.isTransition || underAdjustment || !source.model3d || source.occluderItem >= 0
            || (source.hasParent && !source.parent.isAffine())) {
            continue;
        }
        GpuItem item = nested->items.takeAt(i);
        for (GpuItem &remaining : nested->items) {
            if (remaining.layer.occluderItem > i)
                --remaining.layer.occluderItem;
        }
        GpuLayer &layer = item.layer;
        const QMatrix4x4 nestedParent =
            layer.hasParent ? drift::worldParentFromAffine(layer.parent, canvas) : QMatrix4x4();
        layer.liftWorld = hostWorld * nestedParent * layer.liftWorld;
        layer.parent = host.parent;
        layer.hasParent = host.hasParent;
        layer.parent3d = host.parent3d;
        layer.parentWorld = host.parentWorld;
        layer.parentEyeView = host.parentEyeView;
        layer.viewProj = host.viewProj;
        layer.viewActive = host.viewActive;
        layer.layoutCanvas = host.layoutCanvas;
        layer.opacity *= host.opacity;
        if (lights && !layer.sceneLights && layer.sceneLighting != drift::SceneLighting::Off) {
            stampSceneLights(layer, lights,
                             drift::drawToLights(solidParentWorld(layer) * layer.liftWorld, renderScale, false));
        }
        if (item.blend == drift::BlendMode::Normal)
            item.blend = composite.blend;
        layer.depthOcclude = layer.depthOcclude && item.blend == drift::BlendMode::Normal;
        // The composite's own chain grades its models too, after theirs, the way a lane's does.
        const int base = int(layer.effects.size());
        layer.effects.append(host.effects);
        layer.trackInputs.insert(rekeyed(host.trackInputs, base));
        layer.audioInputs.insert(rekeyed(host.audioInputs, base));
        if (!layer.globalAudio)
            layer.globalAudio = host.globalAudio;
        lifted.prepend(std::move(item));
    }
    if (lifted.isEmpty())
        return;
    composite.layer.nested = std::move(nested);
    scene.items.append(lifted);
}

// `nested` builds a composite's timeline: its layer sits on the parent's canvas, so the project
// background belongs to the outermost scene alone.
GpuScene buildGpuScene(const drift::Project &project, drift::TimeUs timelineUs, int width, int height,
                       double renderScale, const FrameCompositor::RenderOptions &options, bool nested)
{
    GpuScene scene;
    scene.canvasSize = QSize(width, height);
    scene.previewStream = options.stream;
    scene.cacheVideoSources = options.cacheVideoSources;
    scene.scopeReadbackWidth = options.scopeReadbackWidth;

    const int projectWidth = project.width();
    const int projectHeight = project.height();
    const int fps = project.fps();

    const drift::Background &bg = project.background();
    if (nested) {
        scene.backgroundColor = QColor(0, 0, 0, 0);
    } else if (options.editor.active) {
        // The 3D view looks at the world, not the camera's frame: the project background is what
        // the camera sees behind everything, so it has no place here.
        scene.backgroundColor = QColor(0x30, 0x30, 0x33);
    } else if (bg.kind == drift::BackgroundKind::Blur) {
        // The blur is made from the already-composited foreground after this scene is drawn, so
        // the canvas stays transparent while items are blended exactly as a transparent project.
        scene.backgroundColor = QColor(0, 0, 0, 0);
        scene.backgroundBlur = true;
        scene.blurStrengthPx = bg.blurStrength;
        scene.blurScalePercent = bg.blurScalePercent;
        scene.blurReferenceSize = QSize(projectWidth, projectHeight);
    } else if (bg.kind == drift::BackgroundKind::Transparent) {
        scene.backgroundColor = QColor(0, 0, 0, 0);
    } else {
        scene.backgroundColor = bg.color.isValid() ? bg.color : QColor(Qt::black);
    }

    DepthOccluder nearestOccluder;
    QHash<QString, DepthOccluder> occluders;

    // Transform layers parent the clips they cover; standalone adjustments stay canvas-wide.
    const QList<drift::TransformParent> parents =
        drift::transformParentsAt(project, timelineUs, renderScale);
    const auto applyParent = [&parents](GpuLayer &layer, int trackIndex) {
        if (parents.isEmpty())
            return;
        const drift::TransformParent &parent = parents.at(trackIndex);
        layer.opacity *= parent.opacity;
        layer.parent = parent.matrix;
        layer.hasParent = parent.hasParent;
        layer.parent3d = parent.in3d;
        layer.parentWorld = parent.world;
        layer.parentEyeView = parent.eyeView;
    };

    // The scene camera: one viewpoint for every clip on this timeline at this instant. Resolved
    // once per frame, then stamped onto each layer the way a transform parent is. With no camera
    // clip `cameraActive` stays false everywhere and every layer takes the per-clip path it always
    // has, which is what makes a project without a camera render identically.
    drift::SceneCamera3d sceneCamera = drift::defaultSceneCamera(QSizeF(width, height));
    bool sceneCameraActive = false;
    // Its lens, at this render scale like the camera: stamped onto the layers it moves once the scene
    // is built, see fillLens.
    drift::SceneLens sceneLens;
    if (const drift::Clip *cameraClip = drift::cameraClipAt(project.tracks(), timelineUs)) {
        sceneCamera = drift::sceneCameraFromClip(*cameraClip, timelineUs, renderScale,
                                                 QSizeF(projectWidth, projectHeight));
        sceneLens = drift::lensFromClip(*cameraClip, timelineUs, renderScale, QSizeF(projectWidth, projectHeight));
        sceneCameraActive = true;
    }
    // The scene's lights, resolved once per frame like the camera. Null without a light that is on,
    // and then nothing below touches a layer beyond noting its settings.
    const std::shared_ptr<drift::SceneLights> sceneLights = drift::sceneLightsAt(
        project.tracks(), timelineUs, QSizeF(projectWidth, projectHeight), parents, renderScale);
    if (sceneLights && sceneLights->environment.rig == drift::EnvironmentRig::File) {
        drift::EnvironmentMaps &maps = drift::EnvironmentMaps::shared();
        drift::SceneEnvironment &environment = sceneLights->environment;
        environment.map = options.deferEnvironmentMaps ? maps.loadLater(environment.file) : maps.load(environment.file);
    }
    // Runs after applyParent. A script with its own camera is a picture, not part of the world.
    const auto applyLights = [&](GpuLayer &layer, const drift::Clip &clip, bool casts) {
        if (!layer.model3d && (!layer.procedural || layer.procedural->ownCamera()))
            return;
        layer.sceneLighting = clip.sceneLighting;
        // A 3D scene tones its own light in scene:output.
        if (layer.model3d) {
            layer.sceneToneMap = clip.sceneToneMap;
            layer.sceneExposure = float(clip.sceneExposure);
        }
        // Splats write no depth, so they have nothing to cast with.
        layer.castsShadow = casts && clip.castShadow && !(layer.model3d && layer.model3d->splat);
        if (sceneLights && clip.sceneLighting != drift::SceneLighting::Off) {
            stampSceneLights(layer, sceneLights,
                             drift::drawToLights(solidParentWorld(layer), renderScale, bool(layer.procedural)));
        }
    };
    QMatrix4x4 sceneView = drift::cameraViewProjection(sceneCamera, QSizeF(width, height));
    bool sceneViewActive = sceneCameraActive;
    const bool editorView = options.editor.active && !nested;
    if (editorView) {
        // The editor's view is kept in project px; the render may be scaled down, so the world is
        // read at project scale and the result scaled back onto this canvas.
        //
        // It also renders its own frame, the panel's: the project's frame centred in it.
        const QSizeF projectCanvas(projectWidth, projectHeight);
        const QSize target = options.editor.target.isEmpty() ? QSize(width, height) : options.editor.target;
        const drift::EditorFrame frame = drift::editorFrame(projectCanvas, QSizeF(target));
        drift::SceneCamera3d projectCamera = drift::defaultSceneCamera(projectCanvas);
        if (const drift::Clip *cameraClip = drift::cameraClipAt(project.tracks(), timelineUs))
            projectCamera = drift::sceneCameraFromClip(*cameraClip, timelineUs, 1.0, projectCanvas);
        QMatrix4x4 toTarget;
        toTarget.scale(float(target.width() / frame.size.width()), float(target.height() / frame.size.height()),
                       1.f);
        QMatrix4x4 fromRender;
        fromRender.scale(1.f / float(renderScale));
        sceneView = toTarget * drift::editorViewProjection(options.editor.view, frame, projectCanvas, projectCamera)
                    * fromRender;
        scene.canvasSize = target;
        sceneViewActive = true;
        scene.editorView = true;
        scene.editorViewProj = sceneView;
    }
    drift::EditorOverlayInput guides;
    guides.canvas = QSizeF(width, height);
    guides.showGrid = options.editor.showGrid;
    guides.gridSize = options.editor.gridSize;
    guides.cameraActive = sceneCameraActive;
    guides.camera = sceneCamera;
    if (editorView && !options.editor.selectedClipId.isEmpty()) {
        const drift::Clip *cameraClip = drift::cameraClipAt(project.tracks(), timelineUs);
        guides.cameraSelected = cameraClip && cameraClip->id == options.editor.selectedClipId;
    }
    // The selected clip's placement in the world, for its box and the camera's frame on its plane.
    const auto noteSelection = [&](const drift::Clip &clip, const GpuLayer &layer) {
        if (!editorView || clip.id != options.editor.selectedClipId)
            return;
        if (!layer.model3d && layer.hasParent && !layer.parent.isAffine())
            return;
        const QSizeF canvas(width, height);
        const QMatrix4x4 parent = solidParentWorld(layer);
        if (layer.model3d) {
            const drift::model3d::ModelDrawRequest &model = *layer.model3d;
            guides.hasSelectedQuad = true;
            guides.selectedQuad = parent * drift::clipQuadToWorld(model.rect, model.rotation, false, false,
                                                                  model.pose3d, canvas);
            if (model.placement == drift::model3d::ModelPlacement::TextBlock)
                return;
            if (model.asset) {
                guides.hasSelectedModel = true;
                guides.selectedModelMin = model.asset->aabbMin;
                guides.selectedModelMax = model.asset->aabbMax;
                guides.selectedModel = parent * drift::modelClipWorld(model.rect, model.rotation, model.pose3d,
                                                                      model.asset->aabbMin,
                                                                      model.asset->aabbMax, canvas,
                                                                      model.params.scale, model.params.scaleZ);
            } else if (model.splat) {
                guides.hasSelectedModel = true;
                guides.selectedModelMin = model.splat->fitMin;
                guides.selectedModelMax = model.splat->fitMax;
                guides.selectedModel = parent * drift::modelClipWorld(model.rect, model.rotation, model.pose3d,
                                                                      model.splat->fitMin,
                                                                      model.splat->fitMax, canvas,
                                                                      model.params.scale, model.params.scaleZ);
            }
            return;
        }
        guides.hasSelectedQuad = true;
        guides.selectedQuad = parent * drift::clipQuadToWorld(layer.rect, layer.rotation, false, false,
                                                              layer.pose3d, canvas);
    };
    // A procedural clip's own camera stands in the world as a frustum; without one, its scene is
    // world geometry and the selection gets the box around the scene's bounds. The scene is the one
    // already evaluated for this layer, so nothing runs twice.
    const auto placeProcedural = [&](const drift::Clip &clip, const GpuLayer &layer) {
        if (!editorView || !layer.procedural)
            return;
        const drift::ProceduralRequest &request = *layer.procedural;
        const bool selected = clip.id == options.editor.selectedClipId;
        const float scale = float(renderScale);
        if (request.ownCamera()) {
            const drift::ProceduralSceneCamera &camera = request.scene->camera;
            const auto point = [&](const std::array<float, 3> &p) { return QVector3D(p[0], p[1], p[2]) * scale; };
            drift::FrustumGuide frustum;
            frustum.eye = point(camera.eye);
            frustum.target = point(camera.target);
            frustum.up = QVector3D(camera.up[0], camera.up[1], camera.up[2]);
            frustum.fov = camera.fov;
            frustum.aspect = double(request.projectSize.width()) / std::max(1, request.projectSize.height());
            frustum.nearPlane = camera.nearPlane * scale;
            frustum.farPlane = camera.farPlane * scale;
            frustum.selected = selected;
            guides.frustums.append(frustum);
            return;
        }
        if (!selected || !request.scene->aabbValid)
            return;
        const QMatrix4x4 parent = solidParentWorld(layer);
        QMatrix4x4 toRender;
        toRender.scale(scale);
        guides.hasSelectedModel = true;
        guides.selectedModelMin = QVector3D(request.scene->aabbMin[0], request.scene->aabbMin[1],
                                            request.scene->aabbMin[2]);
        guides.selectedModelMax = QVector3D(request.scene->aabbMax[0], request.scene->aabbMax[1],
                                            request.scene->aabbMax[2]);
        guides.selectedModel = parent * toRender * request.model;
        guides.nodeColor = options.editor.nodeColor;
        for (const drift::ProceduralNodeBox &box :
             drift::proceduralNodeBoxes(*request.scene, options.editor.selectedNodes))
            guides.nodeBoxes.append({guides.selectedModel * box.toScript, box.min, box.max});
        // The unit quad of the clip's canvas-sized rect, for the scene camera's frame on it.
        const QSizeF project(request.projectSize);
        QMatrix4x4 unit;
        unit.translate(float(project.width() * 0.5), float(project.height() * 0.5));
        unit.scale(float(project.width() * 0.5), float(project.height() * 0.5));
        guides.hasSelectedQuad = true;
        guides.selectedQuad = guides.selectedModel * unit;
    };
    // A clip with a depth effect stands in the 3D view as a relief, its lights placed over it.
    QList<drift::EditorLine> reliefGuides;
    QVector3D editorEye;
    if (editorView) {
        editorEye = options.editor.view.lookThrough ? drift::sceneCameraEye(sceneCamera)
                                                    : drift::editorViewEye(options.editor.view) * float(renderScale);
    }
    const auto placeRelief = [&](const drift::Clip &clip, GpuLayer &layer) {
        if (!editorView || !layer.depth || layer.model3d || layer.nested
            || (layer.hasParent && !layer.parent.isAffine()) || layer.rect.height() < 1.0) {
            return;
        }
        const QSizeF canvas(width, height);
        const double depthRange = drift::reliefDepthRange(layer.effects);
        drift::ReliefPlacement placement;
        placement.quadToWorld = drift::clipQuadToWorld(layer.rect, layer.rotation, layer.flipH, layer.flipV,
                                                       layer.pose3d, canvas);
        if (layer.hasParent)
            placement.quadToWorld = drift::worldParentFromAffine(layer.parent, canvas) * placement.quadToWorld;
        placement.aspect = layer.rect.width() / layer.rect.height();
        placement.heightPx = layer.rect.height();
        layer.reliefDepth = float(depthRange * placement.heightPx);
        drift::addReliefLightGuides(reliefGuides,
                                    drift::reliefLights(layer.effects, layer.depth.get(), placement.aspect),
                                    placement, layer.depth.get(), depthRange, editorEye,
                                    clip.id == options.editor.selectedClipId);
    };
    // A model clip's own lights, over the model.
    const auto placeModelLights = [&](const drift::Clip &clip, const GpuLayer &layer) {
        if (!editorView || !layer.model3d || layer.model3d->placement == drift::model3d::ModelPlacement::TextBlock)
            return;
        const drift::model3d::ModelDrawRequest &model = *layer.model3d;
        const QSizeF canvas(width, height);
        const drift::ModelLightFrame frame =
            drift::modelLightFrame(model.rect, model.pose3d, model.canvas.isEmpty() ? canvas : model.canvas);
        const QMatrix4x4 parent = solidParentWorld(layer);
        QList<drift::LightGuide> lights;
        for (const drift::ModelLight &light : model.params.lights) {
            if (!light.enabled)
                continue;
            drift::LightGuide guide;
            guide.position = parent.map(frame.toWorld(QVector3D(float(light.x), float(light.y), float(light.z))));
            guide.color = light.color;
            guide.spot = light.cone < 179.5;
            guide.cone = light.cone;
            guide.aim = parent.map(frame.aimWorld(light.aimX, light.aimY));
            // Back to the plane through the model's centre.
            guide.hasDrop = true;
            guide.drop = parent.map(frame.toWorld(QVector3D(float(light.x), float(light.y), 0.f)));
            guide.dropNormal = parent.mapVector(QVector3D(0.f, 0.f, -1.f)).normalized();
            lights.append(guide);
        }
        drift::addLightGuides(reliefGuides, lights, editorEye, clip.id == options.editor.selectedClipId);
    };
    const QSizeF layoutCanvas = editorView ? QSizeF(width, height) : QSizeF();
    // The 3D view is for placing things, so its layers stay sharp.
    SceneMotionContext motion;
    motion.project = &project;
    motion.renderScale = renderScale;
    motion.canvas = QSize(width, height);
    motion.hasParents = !parents.isEmpty();
    motion.frameDurationUs = options.frameDurationUs > 0 ? options.frameDurationUs : drift::frameDurationUs(fps);
    motion.proceduralBlur = !options.skipProceduralBlur && !options.approximateSeek;
    motion.deferEnvironmentMaps = options.deferEnvironmentMaps;
    const SceneMotionContext *motionContext = editorView ? nullptr : &motion;
    const auto applyCamera = [&sceneView, sceneViewActive, editorView, layoutCanvas](GpuLayer &layer,
                                                                                     const drift::Clip &clip) {
        // A script with its own camera is a finished picture: a full-canvas card its transform
        // layers move and the scene camera does not. The 3D view keeps it filling the frame.
        const bool ownCamera = layer.procedural && layer.procedural->ownCamera();
        if (!editorView && ownCamera)
            layer.screenSpace = false;
        // The 3D view is where clips are placed, so it shows every one of them in the world.
        if (!editorView && (ownCamera || clip.ignoreCamera)) {
            // Seen through another eye than the clips it would sort against.
            if (sceneViewActive)
                layer.depthOcclude = false;
            return;
        }
        layer.viewProj = sceneView;
        layer.viewActive = sceneViewActive;
        layer.layoutCanvas = layoutCanvas;
    };
    // The pictures and masks a layer's track params read, built as a transition side is: on its own
    // track's transform and camera, with its lanes. They carry no track inputs of their own.
    const auto attachTrackInputs = [&](GpuLayer &layer) {
        for (const TrackParamRead &read : trackParamReads(project, layer.effects, timelineUs)) {
            if (!read.input.clip)
                continue;
            const TrackInputScope scope;
            const drift::Clip &source = *read.input.clip;
            GpuLayer input = buildGpuLayer(project, source, timelineUs, projectWidth, projectHeight, renderScale,
                                           width, height, fps,
                                           laneAdjustmentEffects(project, read.input.trackIndex, timelineUs, source.id),
                                           drift::laneMasksAt(project, read.input.trackIndex, timelineUs, source.id));
            if (!input.valid)
                continue;
            applyParent(input, read.input.trackIndex);
            applyCamera(input, source);
            // An effect's input is not standing in the scene: lit like its clip, but no shadow.
            applyLights(input, source, false);
            layer.trackInputs.insert(read.key, std::make_shared<const GpuLayer>(std::move(input)));
        }
    };
    // One analysis per source for the whole scene, so two effects reading one source share it.
    // The Timeline mix is only analysed when an effect reads its globals.
    QHash<QString, std::shared_ptr<const AudioFrame>> audioFrames;
    const auto audioFrameFor = [&](const QString &trackId) {
        std::shared_ptr<const AudioFrame> &frame = audioFrames[trackId];
        if (!frame) {
            frame = std::make_shared<const AudioFrame>(
                analyzeAt(project, trackId, timelineUs, !options.deferAudioAnalysis));
        }
        return frame;
    };
    const auto attachAudioInputs = [&](GpuLayer &layer) {
        if (layer.procedural && layer.procedural->usesGlobalAudio && !layer.globalAudio)
            layer.globalAudio = audioFrameFor(QString());
        for (int i = 0; i < layer.effects.size(); ++i) {
            const drift::Effect &effect = layer.effects.at(i);
            const EffectPresetEntry *def = effect.catalogId.isEmpty() ? nullptr : effectDefForId(effect.catalogId);
            if (!def || !def->isGpu || !def->gpu.valid)
                continue;
            if (def->gpu.usesGlobalAudio && !layer.globalAudio)
                layer.globalAudio = audioFrameFor(QString());
            const QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
            for (const drift::GpuSamplerParam &sampler : def->gpu.samplerParams) {
                if (sampler.type != drift::EffectParamType::Audio)
                    continue;
                layer.audioInputs.insert(QStringLiteral("%1/%2").arg(i).arg(sampler.key),
                                         audioFrameFor(params.value(sampler.key).toString()));
            }
        }
    };

    // Track 0 is topmost and composites in front, so emit back-to-front.
    const QRectF blurCanvasRect(QPointF(0, 0), QSizeF(width, height));
    bool blurReferenceChosen = false;
    const QList<drift::Track> &tracks = project.tracks();
    for (int ti = static_cast<int>(tracks.size() - 1); ti >= 0; --ti) {
        const drift::Track &track = tracks.at(ti);
        if (track.hidden || track.type == drift::TrackType::Audio)
            continue;
        // A transform layer draws nothing itself; transformParentsAt carries it to its tracks.
        if (track.isTransformLayer())
            continue;
        // Nor does the camera track: it contributes the viewpoint above and no pixels.
        if (track.isCameraLayer())
            continue;
        // Nor do light tracks: sceneLightsAt has read them.
        if (track.isLightLayer())
            continue;
        // A nested lane has no z-position of its own — it is drawn inside its parent's clips,
        // gathered below as laneEffects. Emitting it here would apply it to the whole canvas.
        if (track.isAdjustmentLane())
            continue;


        motion.trackIndex = ti;
        QSet<QString> transitionClipIds;
        drift::TimeUs transitionStart = 0;
        drift::TimeUs transitionEnd = 0;
        const drift::Transition *activeTransition =
            drift::activeTransitionAt(track, timelineUs, transitionStart, transitionEnd);
        if (activeTransition) {
            const drift::Clip *fromClip = drift::clipById(track, activeTransition->fromClipId);
            const drift::Clip *toClip = drift::clipById(track, activeTransition->toClipId);
            if (fromClip && toClip && fromClip->enabled && toClip->enabled) {
                GpuItem item;
                item.isTransition = true;
                item.from = buildGpuLayer(project, *fromClip, timelineUs, projectWidth, projectHeight, renderScale,
                                          width, height, fps,
                                          laneAdjustmentEffects(project, ti, timelineUs, fromClip->id),
                                          drift::laneMasksAt(project, ti, timelineUs, fromClip->id), false,
                                          motionContext);
                item.to = buildGpuLayer(project, *toClip, timelineUs, projectWidth, projectHeight, renderScale,
                                        width, height, fps,
                                        laneAdjustmentEffects(project, ti, timelineUs, toClip->id),
                                        drift::laneMasksAt(project, ti, timelineUs, toClip->id), false,
                                        motionContext);
                applyParent(item.from, ti);
                applyParent(item.to, ti);
                // Both sides of a transition are placed before the shader mixes them, so each one
                // is framed by the camera just as a plain layer would be.
                applyCamera(item.from, *fromClip);
                applyCamera(item.to, *toClip);
                applyLights(item.from, *fromClip, true);
                applyLights(item.to, *toClip, true);
                item.progress =
                    drift::transitionProgress(*activeTransition, timelineUs, transitionStart, transitionEnd);
                // Time is measured from the start of the transition window so a
                // shader's u_time is a pure function of window position, like
                // u_progress.
                item.transitionTimeUs = timelineUs - transitionStart;
                if (const TransitionPresetEntry *def = transitionDefForId(activeTransition->kindId);
                    def && def->gpu.valid) {
                    item.transitionKey = QLatin1String(kTransitionCacheKeyPrefix) + activeTransition->kindId;
                    item.transitionGpu = &def->gpu;
                    item.transitionParams = resolvedTransitionParameters(*activeTransition, *def);
                }
                if (scene.backgroundBlur && !blurReferenceChosen) {
                    QRectF from;
                    QRectF to;
                    if (fromClip->type == drift::ClipType::Video
                        || fromClip->type == drift::ClipType::Image)
                        from = layerCanvasBounds(item.from, scene.canvasSize);
                    if (toClip->type == drift::ClipType::Video
                        || toClip->type == drift::ClipType::Image)
                        to = layerCanvasBounds(item.to, scene.canvasSize);
                    QRectF reference = from.isEmpty() ? to : from;
                    if (!from.isEmpty() && !to.isEmpty()) {
                        // Match the individual clip bounds at the cuts and ease through the
                        // union at the midpoint so the crop does not change speed abruptly.
                        const QRectF both = from.united(to);
                        const double progress = qBound(0.0, item.progress, 1.0);
                        const bool expanding = progress < 0.5;
                        const QRectF &start = expanding ? from : both;
                        const QRectF &end = expanding ? both : to;
                        const double phase = expanding ? 2.0 * progress : 2.0 * progress - 1.0;
                        const double weight = phase * phase * (3.0 - 2.0 * phase);
                        reference = QRectF(start.topLeft() * (1.0 - weight) + end.topLeft() * weight,
                                           start.bottomRight() * (1.0 - weight) + end.bottomRight() * weight);
                    }
                    if (!reference.isEmpty()) {
                        scene.blurReferenceRect = reference;
                        scene.blurReferenceItem = int(scene.items.size());
                        blurReferenceChosen = true;
                    }
                }
                scene.items.append(item);

                transitionClipIds.insert(fromClip->id);
                transitionClipIds.insert(toClip->id);
            }
        }

        for (const drift::Clip &clip : track.clips) {
            if (transitionClipIds.contains(clip.id) || !clip.activeAt(timelineUs))
                continue;

            if (clip.type == drift::ClipType::Adjustment) {
                // An audio adjustment shares the timeline with the visual ones but belongs to the
                // mixer; rendering it here would blit the canvas for an empty effect chain.
                if (clip.adjustmentKind != drift::AdjustmentKind::VideoEffects
                    && clip.adjustmentKind != drift::AdjustmentKind::Mask) {
                    continue;
                }
                // A canvas-wide adjustment grades the camera's picture, which the 3D view is not.
                if (editorView)
                    continue;

                GpuItem item;
                item.isAdjustment = true;
                item.blend = clip.blendMode;
                item.layer.valid = true;
                item.layer.effects = resolvedClipEffects(clip, timelineUs - clip.timelineStart);
                // Standalone, so it masks the canvas composited so far and is its own host for the
                // media time base — there is no clip underneath it that the coverage belongs to.
                //
                // Not gated on the kind: a video-effects adjustment carries a mask to scope where
                // its chain lands, which is independent of a Mask adjustment carrying one as its
                // whole payload.
                if (clip.mask.contributes()) {
                    const drift::TimeUs maskTimeUs = timelineUs - clip.timelineStart;
                    const drift::Mask resolved = clip.mask.isAnimated()
                                                     ? clip.mask.resolvedAt(maskTimeUs)
                                                     : clip.mask;
                    fillGpuLayerMasks(project, item.layer, clip, {drift::LaneMask{resolved, clip.id, clip.timelineStart, clip.srcIn}},
                                      timelineUs, width, height, renderScale, fps);
                }
                item.layer.rect = QRectF(0, 0, width, height);
                item.layer.opacity = opacityForClip(clip, timelineUs);
                item.layer.clipTimeUs = timelineUs - clip.timelineStart;
                item.layer.frameRate = fps;
                item.layer.historyScope = t_historyScope;
                item.layer.historyKey = streamIdFor(clip.id);
                item.layer.faceSlots = faceSlotsForClip(clip, item.layer.effects, timelineUs);
                scene.items.append(item);
                continue;
            }

            const bool editingText = !nested && clip.type == drift::ClipType::Text && options.textEdit.active()
                                     && options.textEdit.clipId == clip.id;
            GpuItem item;
            item.blend = clip.blendMode;
            item.layer = buildGpuLayer(project, clip, timelineUs, projectWidth, projectHeight, renderScale, width,
                                       height, fps,
                                       laneAdjustmentEffects(project, ti, timelineUs, clip.id),
                                       drift::laneMasksAt(project, ti, timelineUs, clip.id), editingText,
                                       motionContext);
            if (!item.layer.valid)
                continue;
            applyParent(item.layer, ti);
            applyCamera(item.layer, clip);
            if (scene.backgroundBlur && !blurReferenceChosen
                && (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image)) {
                const QRectF reference = layerCanvasBounds(item.layer, scene.canvasSize);
                scene.blurReferenceRect = reference.isEmpty() ? blurCanvasRect : reference;
                scene.blurReferenceItem = int(scene.items.size());
                blurReferenceChosen = true;
            }
#ifdef DRIFT_WITH_SKIA
            rasterAtDrawnSize(item.layer, QSize(width, height));
#endif
            attachTrackInputs(item.layer);
            attachAudioInputs(item.layer);
            applyLights(item.layer, clip, true); // a caster takes the layer's audio along
            noteSelection(clip, item.layer);
            placeProcedural(clip, item.layer);
            placeRelief(clip, item.layer);
            placeModelLights(clip, item.layer);
            applyDepthOcclusion(project, scene, item.layer, nearestOccluder, occluders);
            if (!nested && options.maskView.mode != MaskViewMode::Off && options.maskView.clipId == clip.id) {
                item.layer.maskView = options.maskView.mode;
                item.layer.maskViewTint = options.maskViewTint;
            }
            scene.items.append(item);
            liftNestedModels(scene, int(scene.items.size()) - 1, QSizeF(width, height), sceneLights, renderScale);
            if (editingText)
                appendTextEditDecor(scene, item, clip, options.textEdit, timelineUs, projectWidth, projectHeight,
                                    renderScale);
            if (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image) {
                nearestOccluder = {int(scene.items.size()) - 1,
                                   drift::loadDepthSidecarCached(clip.depthPath),
                                   clip.timelineToSourceUs(timelineUs)};
                occluders.insert(clip.id, nearestOccluder);
            }
        }
    }

    // Last, so the occluders depth occlusion picked above are known, and so the models lifted out of a
    // composite take this camera's lens in place of their own sequence's. The 3D view is not seen
    // through a lens.
    {
        const bool lensOn = (sceneLens.depthOfField || sceneLens.fog) && !editorView;
        const auto fillLens = [&sceneLens, lensOn](GpuLayer &layer) {
            layer.lens = {};
            // Seen through the camera, and not the flat side of depth occlusion: that draws on the
            // canvas's depth test with its own quad, which the isolated route the lens needs has not.
            if (!lensOn || !layer.viewActive
                || (!layer.screenSpace && (layer.depthOcclude || layer.emitDepthCanvas)))
                return;
            layer.lens.active = true;
            layer.lens.lens = sceneLens;
            layer.lens.depth = !layer.screenSpace                         ? GpuLens::Depth::Plane
                               : layer.model3d && layer.model3d->splat ? GpuLens::Depth::Constant
                                                                       : GpuLens::Depth::Texture;
        };
        for (GpuItem &item : scene.items) {
            fillLens(item.layer);
            fillLens(item.from);
            fillLens(item.to);
        }
    }
    if (scene.backgroundBlur && !blurReferenceChosen)
        scene.blurReferenceRect = blurCanvasRect;
    if (editorView)
        scene.editorLines = drift::buildEditorOverlay(guides) + reliefGuides;
    return scene;
}

} // namespace

drift::TimeUs FrameCompositor::maskMediaSourceTimeUs(const drift::Clip &host, const drift::Mask &mask,
                                                     drift::TimeUs adjustmentStartUs,
                                                     drift::TimeUs adjustmentSrcInUs, drift::TimeUs timelineUs)
{
    return maskMediaSourceUs(host, mask, adjustmentStartUs, adjustmentSrcInUs, timelineUs);
}

FrameCompositor::TextEditGeometry FrameCompositor::textEditGeometry(const drift::Clip &clip,
                                                                    const QString &renderedText,
                                                                    drift::TimeUs timelineUs, int projectWidth,
                                                                    int projectHeight, double renderScale)
{
    TextEditGeometry out;
    const drift::ClipPlacement placement = placementForClip(clip, timelineUs, projectWidth, projectHeight, renderScale);
    out.rotation = placement.rotation;
    out.boundsRect = placement.rect;
    out.layoutRect = out.boundsRect;
    out.contentScale = renderScale * contentScaleForClip(clip, timelineUs);
#ifdef DRIFT_WITH_SKIA
    if (out.layoutRect.width() <= 0.5 || out.layoutRect.height() <= 0.5)
        return out;
    const drift::TextStyle style = clip.textStyle.isAnimated()
                                       ? clip.textStyle.resolvedAt(timelineUs - clip.timelineStart)
                                       : clip.textStyle;
    const auto marks = drift::text::wordMarksFromRoles(clip.textWordRoles);
    if (clip.type == drift::ClipType::Text)
        out.boundsRect = textBoxRect(clip, style, renderedText, out.boundsRect, out.rotation, out.contentScale);
    out.layoutRect = drift::text::textContentRect(out.boundsRect, style, clip.textPaddingInsideBounds, out.contentScale);
    out.set = textFragments(style, renderedText, out.layoutRect, out.contentScale, marks);
    if (out.set && clip.textPaddingInsideBounds && style.boxEnabled)
        out.layoutRect = alignPaddedInk(out.layoutRect, style, out.set->ink);
#else
    Q_UNUSED(renderedText);
#endif
    return out;
}

FrameCompositor::SubtitleWordHit FrameCompositor::subtitleWordAt(const drift::Clip &clip, drift::TimeUs timelineUs,
                                                                 int projectWidth, int projectHeight,
                                                                 double renderScale, const QPointF &canvasPoint)
{
    SubtitleWordHit out;
#ifdef DRIFT_WITH_SKIA
    const drift::ClipPlacement placement = placementForClip(clip, timelineUs, projectWidth, projectHeight, renderScale);
    QRectF cueRect = placement.rect;
    if (clip.type != drift::ClipType::Subtitle || cueRect.width() <= 0.5 || cueRect.height() <= 0.5)
        return out;
    const drift::TimeUs localUs = timelineUs - clip.timelineStart;
    const drift::TextStyle clipStyle = clip.textStyle.isAnimated() ? clip.textStyle.resolvedAt(localUs) : clip.textStyle;
    drift::TextStyle cueStyle = clipStyle;
    const drift::SubtitleCue *cue = nullptr;
    const drift::CaptionPage *page = nullptr;
    std::shared_ptr<const QList<drift::CaptionPage>> pages;
    if (drift::captionIsPlain(clipStyle, clip.subtitleCues)) {
        cue = drift::activeSubtitleCueAt(clip.subtitleCues, localUs);
    } else {
        pages = drift::captionPagesForClip(clipStyle, clip.subtitleCues);
        page = drift::captionPageAt(*pages, localUs);
        if (!page)
            return out;
        cue = &page->cue;
        cueStyle = drift::captionCueStyle(clipStyle, page->cue);
        if (cueStyle.caption.positionY >= 0.0) {
            cueStyle.valign = drift::TextVAlign::Middle;
            cueRect.moveCenter(QPointF(cueRect.center().x(), cueStyle.caption.positionY * projectHeight * renderScale));
        }
    }
    if (!cue || cue->text.trimmed().isEmpty())
        return out;

    const std::shared_ptr<const drift::text::FragmentSet> set =
        textFragments(cueStyle, cue->text, cueRect, renderScale * contentScaleForClip(clip, timelineUs),
                      drift::text::wordMarksFromCue(cue->words));
    if (!set)
        return out;
    const QPointF centre = cueRect.center();
    QTransform toCanvas;
    toCanvas.scale(1.0 / renderScale, 1.0 / renderScale);
    toCanvas.translate(centre.x(), centre.y());
    toCanvas.rotate(placement.rotation);
    toCanvas.translate(-centre.x(), -centre.y());
    toCanvas.translate(cueRect.x(), cueRect.y());
    bool invertible = false;
    const QTransform toLocal = toCanvas.inverted(&invertible);
    if (!invertible)
        return out;
    const int pos = drift::text::hitTest(*set, toLocal.map(canvasPoint));

    int shown = -1;
    static const QRegularExpression token(QStringLiteral(R"(\S+)"));
    auto it = token.globalMatch(cue->text);
    for (int n = 0; it.hasNext(); ++n) {
        if (it.next().capturedStart() > pos)
            break;
        shown = n;
    }
    if (shown < 0)
        return out;
    if (!page) {
        out.cue = int(cue - clip.subtitleCues.constData());
        out.word = shown;
        return out;
    }
    if (shown >= page->cue.words.size())
        return out;
    const drift::CueWord &hit = page->cue.words.at(shown);
    const drift::TimeUs hitStart = page->cue.startUs + hit.startUs;
    for (int c = 0; c < clip.subtitleCues.size(); ++c) {
        const QList<drift::CueWord> words = drift::cueWordsOrEstimated(clip.subtitleCues.at(c));
        for (int w = 0; w < words.size(); ++w) {
            if (clip.subtitleCues.at(c).startUs + words.at(w).startUs == hitStart && words.at(w).text == hit.text) {
                out.cue = c;
                out.word = w;
                return out;
            }
        }
    }
#else
    Q_UNUSED(clip); Q_UNUSED(timelineUs); Q_UNUSED(projectWidth); Q_UNUSED(projectHeight);
    Q_UNUSED(renderScale); Q_UNUSED(canvasPoint);
#endif
    return out;
}

std::shared_ptr<ExactHistoryTracker> FrameCompositor::makeExactHistory()
{
    return std::make_shared<ExactHistoryTracker>();
}

quint64 FrameCompositor::nextHistoryId()
{
    static std::atomic<quint64> counter{0};
    return ++counter;
}

QStringList FrameCompositor::lensSkippedClipIds(const drift::Project &project, drift::TimeUs timelineUs)
{
    QStringList out;
    const drift::Clip *cameraClip = drift::cameraClipAt(project.tracks(), timelineUs);
    if (!cameraClip || (!cameraClip->lens.depthOfField && !cameraClip->lens.fog))
        return out;
    // The same walk as buildGpuScene's, back to front, with the clips that become the nearest depth
    // occluder; whether that clip's depth sidecar has a frame at this instant is not checked here.
    const QList<drift::Track> &tracks = project.tracks();
    const drift::Clip *nearest = nullptr;
    QHash<QString, const drift::Clip *> below; // the video and image clips walked so far
    QSet<QString> occluders;
    const auto occludeWith = [&occluders](const drift::Clip *clip) {
        if (clip && !clip->depthPath.isEmpty())
            occluders.insert(clip->id);
    };
    QList<const drift::Clip *> flat;
    for (int ti = int(tracks.size()) - 1; ti >= 0; --ti) {
        const drift::Track &track = tracks.at(ti);
        if (track.hidden || track.type == drift::TrackType::Audio || track.isTransformLayer()
            || track.isCameraLayer() || track.isLightLayer() || track.isAdjustmentLane())
            continue;
        drift::TimeUs start = 0;
        drift::TimeUs end = 0;
        const drift::Transition *transition = drift::activeTransitionAt(track, timelineUs, start, end);
        for (const drift::Clip &clip : track.clips) {
            if (!clip.activeAt(timelineUs) || clip.type == drift::ClipType::Adjustment
                || (transition && (clip.id == transition->fromClipId || clip.id == transition->toClipId)))
                continue;
            QList<drift::Effect> effects = resolvedClipEffects(clip, timelineUs - clip.timelineStart);
            effects.append(laneAdjustmentEffects(project, ti, timelineUs, clip.id));
            for (const drift::Effect &effect : std::as_const(effects)) {
                if (!effect.enabled || effect.catalogId != QLatin1String("depth.occlude"))
                    continue;
                const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                const QString target =
                    def ? resolvedEffectParameters(effect, *def).value(QStringLiteral("target")).toString() : QString();
                occludeWith(!target.isEmpty() && projectHasClip(project, target) ? below.value(target) : nearest);
            }
            if (clip.type == drift::ClipType::Video || clip.type == drift::ClipType::Image) {
                nearest = &clip;
                below.insert(clip.id, &clip);
            }
            const bool solidText = (clip.type == drift::ClipType::Text || clip.type == drift::ClipType::Subtitle)
                                   && clip.textStyle.solid3d.enabled;
            if (clip.ignoreCamera || clip.type == drift::ClipType::Model3d || clip.type == drift::ClipType::Procedural
                || solidText)
                continue;
            flat.append(&clip);
        }
    }
    for (const drift::Clip *clip : std::as_const(flat)) {
        const bool occludes = clip->depthOcclude && clip->layer3d && clip->blendMode == drift::BlendMode::Normal;
        if (occludes || occluders.contains(clip->id))
            out.append(clip->id);
    }
    return out;
}

QString FrameCompositor::solid3dFallbackReason(const QString &clipId)
{
    QMutexLocker lock(&g_solidReasonMutex);
    return g_solidReasons.value(clipId);
}

void FrameCompositor::setSolid3dFallbackListener(std::function<void(const QString &clipId)> listener)
{
    QMutexLocker lock(&g_solidReasonMutex);
    g_solidReasonListener = std::move(listener);
}

void FrameCompositor::clearStillImageCache()
{
    QMutexLocker lock(&g_stillMutex);
    g_stillCache.clear();
    g_stillLru.clear();
    g_stillBytes = 0;
}

QImage FrameCompositor::compositeAt(drift::TimeUs timelineUs) const
{
    return compositeAt(timelineUs, RenderOptions{});
}

bool FrameCompositor::prepareFromBake(drift::TimeUs timelineUs, const RenderOptions &options, GpuScene *sceneOut,
                                      int width, int height, double renderScale) const
{
    // A bake is the finished picture at project size: the 3D view, the inline text editor, the mask
    // view and a bypassed effect all need the layers behind it, and a transparent background cannot
    // be stored in it. Bakes are of the main timeline, so an open composite tab never reads them.
    if (!options.useBakes || !m_project->activeSequenceId().isEmpty() || options.editor.active || options.textEdit.active() || !options.maskView.clipId.isEmpty()
        || renderScale > 1.0 + 1e-6 || m_project->background().kind == drift::BackgroundKind::Transparent)
        return false;

    QString bakeId;
    const PreviewVideoFrame video = m_bakes->read(drift::BakeReaderPool::frameForTime(timelineUs, m_project->fps()),
                                                  m_bakeOwner * kPreviewStreamCount + options.stream,
                                                  options.approximateSeek, m_project->width(), m_project->height(),
                                                  m_project->fps(), &bakeId);
    if (!video.isValid())
        return false;

    GpuScene scene;
    scene.canvasSize = QSize(width, height);
    scene.previewStream = options.stream;
    scene.cacheVideoSources = options.cacheVideoSources;
    scene.scopeReadbackWidth = options.scopeReadbackWidth;
    scene.bakeId = bakeId;
    GpuItem item;
    item.layer.video = video;
    item.layer.rect = QRectF(0, 0, width, height);
    item.layer.frameRate = m_project->fps();
    item.layer.valid = true;
    scene.items.append(item);
    *sceneOut = std::move(scene);
    return true;
}

bool FrameCompositor::prepare(drift::TimeUs timelineUs, const RenderOptions &options, GpuScene *sceneOut,
                              int *widthOut, int *heightOut, double *renderScaleOut) const
{
    if (!m_project)
        return false;

    const int projectWidth = m_project->width();
    const int projectHeight = m_project->height();
    const double renderScale = qBound(kMinPreviewScale, options.previewScale, qMax(1.0, options.maxScale));
    const int width = qMax(1, static_cast<int>(std::lround(projectWidth * renderScale)));
    const int height = qMax(1, static_cast<int>(std::lround(projectHeight * renderScale)));
    if (width <= 0 || height <= 0)
        return false;

    if (sceneOut && m_bakes && prepareFromBake(timelineUs, options, sceneOut, width, height, renderScale)) {
        *widthOut = width;
        *heightOut = height;
        *renderScaleOut = renderScale;
        return true;
    }

    const AllowProxiesScope proxies(options.allowProxies);
    const ExportingScope exporting(options.exporting);
    // One scope per compositor and preview stream: the preview, an export and every thumbnail pass
    // each step their clips' frame histories on their own, so none disturbs another.
    const quint64 historyScope = (m_historyId << 4) | quint64(options.stream & 0xF);
    const HistoryScope historyScopeGuard(historyScope);
    const ExactHistoryScope exactHistoryGuard(m_exactHistory.get(), historyScope, options.approximateSeek);
    // Covers the warm below and every read buildGpuScene makes, nested timelines included.
    const ClipReaderPool::ApproximateSeekScope approximate(options.approximateSeek);
    const NestedViewsScope nestedViews(m_nestedViews);
    QSet<QString> videoPaths;
    QSet<QString> audioPaths;
    collectActivePaths(m_project, timelineUs, videoPaths, audioPaths);
    ClipReaderPool::instance().retainActivePaths(videoPaths, audioPaths);
    ClipReaderPool::instance().setReadAheadUs(options.readAheadUs);

    // Start every clip's decode before compositing anything, so they run in
    // parallel across the per-path worker threads rather than serially below.
    // Only while frames have a deadline: playback and export set read-ahead, a paused seek does not.
    const drift::TimeUs lookaheadUs = options.readAheadUs > 0 ? kClipLookaheadUs : 0;
    const auto videoRequests = collectVideoRequests(m_project, timelineUs, width, height, renderScale, lookaheadUs);
    ClipReader::setActiveVideoStreams(int(videoRequests.size()));
    ClipReaderPool::instance().warmVideoFrames(videoRequests);

    *widthOut = width;
    *heightOut = height;
    *renderScaleOut = renderScale;
    if (sceneOut) {
        *sceneOut = buildGpuScene(*m_project, timelineUs, width, height, renderScale, options);
        sceneOut->historyScope = historyScope;
    }
    return true;
}

QImage FrameCompositor::compositeAt(drift::TimeUs timelineUs, const RenderOptions &options) const
{
    GpuScene scene;
    int width = 0;
    int height = 0;
    double renderScale = 1.0;
    if (!prepare(timelineUs, options, &scene, &width, &height, &renderScale))
        return {};

    return GpuCompositor::render(scene);
}

GpuFrameTexture FrameCompositor::compositeToTextureAt(drift::TimeUs timelineUs,
                                                      const RenderOptions &options) const
{
    if (!GpuCompositor::isAvailable())
        return {};

    GpuScene scene;
    int width = 0;
    int height = 0;
    double renderScale = 1.0;
    if (!prepare(timelineUs, options, &scene, &width, &height, &renderScale))
        return {};

    GpuFrameTexture frame = GpuCompositor::renderToTexture(scene);
    frame.bakeId = scene.bakeId;
    return frame;
}

bool FrameCompositor::buildSceneAt(drift::TimeUs timelineUs, const RenderOptions &options,
                                   GpuScene *sceneOut) const
{
    int width = 0;
    int height = 0;
    double renderScale = 1.0;
    return prepare(timelineUs, options, sceneOut, &width, &height, &renderScale);
}

