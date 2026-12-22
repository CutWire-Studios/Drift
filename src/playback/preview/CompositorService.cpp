#include "playback/preview/CompositorService.h"

#include "playback/stats/PerfLog.h"
#include "engine/EngineTuning.h"
#include "playback/PlaybackClock.h"
#include "playback/stats/PlaybackStats.h"
#include "engine/decode/readers/ClipReaderPool.h"

#include <QElapsedTimer>
#include <QMetaType>
#include <cmath>

namespace {
constexpr double kAdaptiveScaleMin = 0.25;
constexpr double kAdaptiveScaleStepDown = 0.75;
constexpr double kAdaptiveScaleStepUp = 1.25;
constexpr int kLateBeforeScaleDown = 2;
constexpr int kOnTimeBeforeScaleUp = 6;
// Composites at the start of a run open and seek the decoders and are reliably
// slower than the ones after them. Charging those to the adaptive scale used to
// downscale the first seconds of every playback.
constexpr int kWarmupFrames = 3;
// Floor for the caller's budget: at 60 fps two ticks is 33 ms, close enough to
// normal jitter that the scale would rattle up and down against it.
constexpr int kMinLateFrameBudgetMs = 40;
}

CompositorWorker::CompositorWorker(QObject *parent)
    : QObject(parent)
{
}

void CompositorWorker::composite(drift::TimeUs timeUs, FrameCompositor::RenderOptions options,
                                 std::shared_ptr<const drift::Project> snapshot, quint64 sequence)
{
    const int stream = options.stream;
    // Keep the shared tree alive for the whole frame; setProject only borrows. Compared while the
    // old one is still held, so the two cannot share an address.
    if (snapshot != m_snapshot)
        m_compositor.clearNestedViewCache();
    m_snapshot = std::move(snapshot);
    if (!m_snapshot) {
        // Still report completion: the service treats a request as in flight
        // until the worker answers, and the quality-mode play loop waits for it.
        emit frameReady(GpuFrameTexture{}, timeUs, CompositeTiming{}, sequence, stream);
        return;
    }
    m_compositor.setProject(m_snapshot.get());

    // Zero the per-thread decode accumulator so what we read back below belongs to this
    // frame only. Safe against a second worker: the accumulator is thread_local.
    ClipReaderPool::resetDecodeWaitNs();
    QElapsedTimer elapsed;
    elapsed.start();

    GpuFrameTexture frame = m_compositor.compositeToTextureAt(timeUs, options);

    CompositeTiming timing;
    timing.compositeMs = double(elapsed.nsecsElapsed()) / 1'000'000.0;
    timing.decodeWaitMs = double(ClipReaderPool::decodeWaitNs()) / 1'000'000.0;
    emit frameReady(frame, timeUs, timing, sequence, stream);
}

void CompositorWorker::setBakeSource(std::shared_ptr<drift::BakeReaderPool> bakes)
{
    m_compositor.setBakeSource(std::move(bakes));
}

void CompositorService::setBakeSource(std::shared_ptr<drift::BakeReaderPool> bakes)
{
    QMetaObject::invokeMethod(m_worker, "setBakeSource", Qt::QueuedConnection,
                              Q_ARG(std::shared_ptr<drift::BakeReaderPool>, std::move(bakes)));
    invalidateSnapshot();
}

CompositorService::CompositorService(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<drift::TimeUs>("drift::TimeUs");
    qRegisterMetaType<std::shared_ptr<const drift::Project>>("std::shared_ptr<const drift::Project>");
    qRegisterMetaType<FrameCompositor::RenderOptions>("FrameCompositor::RenderOptions");
    qRegisterMetaType<std::shared_ptr<drift::BakeReaderPool>>("std::shared_ptr<drift::BakeReaderPool>");
    qRegisterMetaType<GpuFrameTexture>("GpuFrameTexture");
    qRegisterMetaType<CompositeTiming>("CompositeTiming");
    m_worker = new CompositorWorker;
    m_worker->moveToThread(&m_thread);
    connect(m_worker, &CompositorWorker::frameReady, this,
            &CompositorService::onWorkerFrameReady, Qt::QueuedConnection);
    m_thread.start();
}

CompositorService::~CompositorService()
{
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
    m_worker = nullptr;
}

void CompositorService::setProject(const drift::Project *project)
{
    m_project = project;
    invalidateSnapshot();
}

void CompositorService::invalidateSnapshot()
{
    ++m_liveGeneration;
    m_sharedSnapshot.reset();
    // Forget what was last drawn. An edit changes the picture without moving the playhead, so
    // dispatchPending would otherwise recognise the incoming request as one it has already
    // served and decline to redraw — leaving the edit invisible until the playhead moved.
    for (StreamSlot &slot : m_slots)
        slot.lastDispatchedTimeUs = -1;
}

void CompositorService::setDropLateFrames(bool drop)
{
    if (m_dropLateFrames == drop)
        return;
    m_dropLateFrames = drop;
    // Quality mode renders every frame at the requested scale; leaving a
    // downscale from a previous fast-mode run would defeat the point.
    resetAdaptiveState();
}

void CompositorService::setAdaptiveQuality(bool enabled)
{
    if (m_adaptiveQuality == enabled)
        return;
    m_adaptiveQuality = enabled;
    // Switching away hands the caller its requested scale back immediately;
    // switching on starts from full rather than from a stale measurement.
    resetAdaptiveState();
}

void CompositorService::setPlaybackActive(bool active)
{
    if (m_playbackActive == active)
        return;
    m_playbackActive = active;
    // The scale itself survives across runs — a machine that could not keep up a
    // moment ago still cannot, and relearning that on every play would drop the
    // preview a second or two into each one. Only the streaks restart.
    m_lateStreak = 0;
    m_onTimeStreak = 0;
    m_warmupFramesLeft = active ? kWarmupFrames : 0;
}

void CompositorService::setLateFrameBudgetMs(int ms)
{
    m_lateFrameBudgetMs = qMax(kMinLateFrameBudgetMs, ms);
}

double CompositorService::adaptiveScaleFactor() const
{
    return m_adaptiveScale;
}

void CompositorService::resetAdaptiveState()
{
    m_adaptiveScale = 1.0;
    m_lateStreak = 0;
    m_onTimeStreak = 0;
    m_warmupFramesLeft = 0;
}

FrameCompositor::RenderOptions CompositorService::effectiveOptions(
    FrameCompositor::RenderOptions options) const
{
    // A bypassed effect is edited out of the snapshot; a bake still has it in.
    if ((!m_bypassClipIds.isEmpty() && !m_bypassCatalogIds.isEmpty()) || m_previewPatch)
        options.useBakes = false;
    if (!m_adaptiveQuality)
        return options;
    options.previewScale = qBound(kMinPreviewScale, options.previewScale * m_adaptiveScale, 1.0);
    return options;
}

void CompositorService::noteFrameLate(bool late)
{
    if (m_warmupFramesLeft > 0) {
        --m_warmupFramesLeft;
        return;
    }

    if (late) {
        m_onTimeStreak = 0;
        ++m_lateStreak;
        if (m_lateStreak >= kLateBeforeScaleDown && m_adaptiveScale > kAdaptiveScaleMin + 1e-6) {
            m_adaptiveScale = qMax(kAdaptiveScaleMin, m_adaptiveScale * kAdaptiveScaleStepDown);
            m_lateStreak = 0;
        }
        return;
    }

    m_lateStreak = 0;
    ++m_onTimeStreak;
    if (m_onTimeStreak >= kOnTimeBeforeScaleUp && m_adaptiveScale < 1.0 - 1e-6) {
        m_adaptiveScale = qMin(1.0, m_adaptiveScale * kAdaptiveScaleStepUp);
        m_onTimeStreak = 0;
    }
}

int CompositorService::maxInFlight() const
{
    // A single persistent worker owns the preview's decoder cursors. Two concurrent
    // timeline composites contend over the same sources near cuts and cause repeated
    // seeks; letting the newer timestamp replace the pending one keeps playback live.
    return 1;
}

void CompositorService::setPreviewBypass(const QSet<QString> &clipIds, const QSet<QString> &catalogIds)
{
    if (clipIds == m_bypassClipIds && catalogIds == m_bypassCatalogIds)
        return;
    m_bypassClipIds = clipIds;
    m_bypassCatalogIds = catalogIds;
    invalidateSnapshot();
}

void CompositorService::setPreviewPatch(std::function<void(drift::Project &)> patch)
{
    if (!patch && !m_previewPatch)
        return;
    m_previewPatch = std::move(patch);
    invalidateSnapshot();
}

std::shared_ptr<const drift::Project> CompositorService::snapshot()
{
    if (!m_project)
        return {};
    if (!m_sharedSnapshot || m_snapshotGeneration != m_liveGeneration) {
        // One uniquely-owned snapshot per generation; subsequent ticks only bump
        // the shared_ptr. Plain Project copy would keep sharing QMap/QList with
        // the live tree — unsafe once the GUI mutates while the worker reads.
        const drift::perf::Scope perfScope("snapshot.copy");
        auto snapshot = std::make_shared<drift::Project>(m_project->detachedCopy());
        if (!m_bypassClipIds.isEmpty() && !m_bypassCatalogIds.isEmpty()) {
            for (drift::Track &track : snapshot->tracks()) {
                for (drift::Clip &clip : track.clips) {
                    if (!m_bypassClipIds.contains(clip.id))
                        continue;
                    for (drift::Effect &effect : clip.effects) {
                        if (m_bypassCatalogIds.contains(effect.catalogId))
                            effect.enabled = false;
                    }
                }
            }
        }
        if (m_previewPatch)
            m_previewPatch(*snapshot);
        m_sharedSnapshot = std::move(snapshot);
        m_snapshotGeneration = m_liveGeneration;
        ++m_snapshotSerial;
    }
    return m_sharedSnapshot;
}

void CompositorService::dispatch(drift::TimeUs timeUs, const FrameCompositor::RenderOptions &options)
{
    if (!m_project)
        return;

    snapshot();

    ++m_inFlight;
    if (m_stats)
        m_stats->noteInFlight(m_inFlight);

    // Keep every playback frame on the same compositor thread. ClipReaderPool keys
    // stream sessions by that thread, so round-robin dispatches would create two
    // independent decoder cursors for alternating frames even with one in flight.
    if (drift::perf::enabled())
        m_perfDispatchNs.insert(m_nextSequence, PlaybackClock::nowNs());

    QMetaObject::invokeMethod(m_worker, "composite", Qt::QueuedConnection,
                              Q_ARG(drift::TimeUs, timeUs),
                              Q_ARG(FrameCompositor::RenderOptions, options),
                              Q_ARG(std::shared_ptr<const drift::Project>, m_sharedSnapshot),
                              Q_ARG(quint64, m_nextSequence++));
}

bool CompositorService::isRedundantRequest(drift::TimeUs time,
                                           const FrameCompositor::RenderOptions &options,
                                           drift::TimeUs lastTime,
                                           const FrameCompositor::RenderOptions &last)
{
    return time == lastTime
           && options.previewScale == last.previewScale
           && options.readAheadUs == last.readAheadUs
           && options.textEdit == last.textEdit
           && options.maskView == last.maskView
           && options.maskViewTint == last.maskViewTint
           && options.allowProxies == last.allowProxies
           && options.skipProceduralBlur == last.skipProceduralBlur
           && options.scopeReadbackWidth <= last.scopeReadbackWidth
           && options.editor.active == last.editor.active
           && options.editor.serial == last.editor.serial
           && options.editor.target == last.editor.target
           && (options.approximateSeek == last.approximateSeek || options.approximateSeek);
}

bool CompositorService::wantsDraw(int stream) const
{
    const StreamSlot &slot = m_slots[stream];
    // Nothing new to draw means re-rendering the frame already requested would burn a worker on
    // a picture identical to the one on screen.
    return slot.requested
           && !isRedundantRequest(slot.pendingTimeUs, slot.pendingOptions, slot.lastDispatchedTimeUs,
                                  slot.lastDispatchedOptions);
}

int CompositorService::nextStreamToServe(int after, const bool (&wantsDraw)[kPreviewStreamCount])
{
    for (int i = 1; i <= kPreviewStreamCount; ++i) {
        const int stream = (after + i) % kPreviewStreamCount;
        if (wantsDraw[stream])
            return stream;
    }
    return -1;
}

void CompositorService::cancelStream(PreviewStream stream)
{
    m_slots[int(stream)].requested = false;
}

bool CompositorService::dispatchPending()
{
    if (m_inFlight >= maxInFlight())
        return false;

    bool wants[kPreviewStreamCount];
    for (int i = 0; i < kPreviewStreamCount; ++i)
        wants[i] = wantsDraw(i);
    const int stream = nextStreamToServe(m_lastServedStream, wants);
    if (stream < 0)
        return false;
    m_lastServedStream = stream;

    StreamSlot &slot = m_slots[stream];
    const drift::TimeUs latest = slot.pendingTimeUs;
    const FrameCompositor::RenderOptions latestOptions = slot.pendingOptions;
    slot.lastDispatchedTimeUs = latest;
    slot.lastDispatchedOptions = latestOptions;
    FrameCompositor::RenderOptions options = effectiveOptions(latestOptions);
    options.cacheVideoSources = !m_playbackActive;
    dispatch(latest, options);
    return true;
}

void CompositorService::requestComposite(PreviewStream stream, drift::TimeUs timeUs,
                                         FrameCompositor::RenderOptions options)
{
    options.stream = int(stream);
    options.previewScale = qBound(kMinPreviewScale, options.previewScale, 1.0);

    // The pending scale is published as whole percent, and the catch-up dispatch in
    // onWorkerFrameReady reads it back as percent/100. Dispatching the unrounded value here
    // would leave the two permanently unequal (0.16667 vs 0.17), so every finished frame would
    // re-dispatch at a slightly different canvas size — the preview would flip between, say,
    // 120x213 and 122x218 on every frame, rebuilding the presentation ring's FBOs each time and
    // handing the scene graph freshly allocated (black) textures. Round-trip through the same
    // integer here so both paths ask for one size. What is stored and compared is the requested
    // scale; the adaptive multiplier is a discrete ratchet applied at dispatch, so both paths
    // still derive the same size from it until the ratchet deliberately moves.
    const int previewScalePercent =
        qBound(kMinPreviewScalePercent, static_cast<int>(std::lround(options.previewScale * 100.0)), 100);
    options.previewScale = previewScalePercent / 100.0;

    StreamSlot &slot = m_slots[int(stream)];
    slot.requested = true;
    slot.pendingTimeUs = timeUs;
    slot.pendingOptions = options;

    // Folded into work already running. Counted because a high rate here is the signal that
    // the pipeline cannot keep up with the cadence being asked of it.
    if (!dispatchPending() && m_stats)
        m_stats->noteCoalesced();
}

void CompositorService::onWorkerFrameReady(const GpuFrameTexture &frame, drift::TimeUs timeUs,
                                           CompositeTiming timing, quint64 sequence, int stream)
{
    const StreamSlot &slot = m_slots[stream];
    m_inFlight = qMax(0, m_inFlight - 1);
    if (m_stats)
        m_stats->noteComposite(timing.compositeMs, timing.decodeWaitMs);

    // Whether the frame is worth showing and whether it was rendered fast enough are
    // different questions. Adaptation asks the second one, and asks it of the compositing
    // work itself rather than of dispatch-to-delivery: with more than one composite in
    // flight, time spent queued behind another frame is normal and says nothing about
    // whether this machine can keep up.
    if (stream == int(PreviewStream::Camera) && m_adaptiveQuality && m_dropLateFrames && m_playbackActive)
        noteFrameLate(timing.compositeMs > double(m_lateFrameBudgetMs));

    // Present unless something newer already got there. Optionally also drop a frame that finished
    // far behind the playhead (a slow decoder open at a cut can otherwise show the outgoing clip
    // in slow motion). Off by default: a late frame is usually better than none.
    const bool overtaken = sequence <= m_lastPresentedSequence[stream];
    const drift::TimeUs allowedLagUs =
        drift::TimeUs(drift::tuning::staleFrameLagMs.load(std::memory_order_relaxed)) * 1000;
    const bool stale = allowedLagUs > 0 && m_playbackActive && m_dropLateFrames
        && slot.pendingTimeUs > timeUs && slot.pendingTimeUs - timeUs > allowedLagUs;
    if (drift::perf::enabled()) {
        const qint64 dispatchedNs = m_perfDispatchNs.take(sequence);
        drift::perf::record(slot.pendingOptions.approximateSeek ? "composite.work.approx" : "composite.work",
                            timing.compositeMs);
        drift::perf::record("decode.wait", timing.decodeWaitMs);
        if (!overtaken && !stale && dispatchedNs > 0)
            drift::perf::record(m_playbackActive ? "frame.latency.play" : "frame.latency.seek",
                                double(PlaybackClock::nowNs() - dispatchedNs) / 1'000'000.0);
    }
    if (!overtaken && !stale && frame.isValid()) {
        m_lastPresentedSequence[stream] = sequence;
        if (m_stats)
            m_stats->noteDelivered();
        emit frameReady(stream, frame);
    } else if ((overtaken || stale) && frame.isValid() && m_stats) {
        m_stats->noteDropped();
    }

    if (m_stats)
        m_stats->setAdaptiveScale(m_adaptiveScale);

    // Keep the pipe full: a slot just freed up, so start whatever is newest and pending.
    dispatchPending();
}

#include "moc_CompositorService.cpp"
