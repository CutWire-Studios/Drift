#include "playback/PlaybackEngine.h"
#include "playback/AudioOutputChannel.h"

#include "playback/stats/PerfLog.h"
#include "engine/encode/bake/BakeFile.h"
#include "engine/encode/bake/BakeReader.h"
#include "engine/EngineTuning.h"

#include <cstdio>

#include "engine/platform/AndroidUri.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/encode/proxies/ReverseProxyCache.h"

#include <QSettings>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace {

#ifdef Q_OS_ANDROID

constexpr const char *kAudioFocusClass = "org/cutwire/drift/AudioFocus";

// The engine that owns preview audio. Focus loss and the headphone-unplug broadcast are dispatched
// on the Android UI thread, so the pause cannot be run there: it is posted to the engine's own
// thread instead. Playback is single-instance, so the last engine constructed is the right one.
std::atomic<PlaybackEngine *> g_audioFocusEngine{nullptr};

void nativePausePlayback(JNIEnv *, jclass)
{
    if (PlaybackEngine *engine = g_audioFocusEngine.load(std::memory_order_acquire))
        QMetaObject::invokeMethod(engine, &PlaybackEngine::pause, Qt::QueuedConnection);
}

// Both calls hop to the Android UI thread: AudioFocus keeps its request and its receiver in static
// fields that only that thread touches, which is also the thread the callbacks arrive on.
void callAudioFocus(const char *method)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([method] {
        QJniObject context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid())
            return;
        QJniObject::callStaticMethod<void>(kAudioFocusClass, method,
                                           "(Landroid/content/Context;)V", context.object());
        // Focus is advisory: the preview still plays if the request could not be made, it just
        // plays over whatever else is running.
        QJniEnvironment().checkAndClearExceptions();
    });
}

void requestAudioFocus()
{
    callAudioFocus("request");
}

void abandonAudioFocus()
{
    callAudioFocus("abandon");
}

#else
inline void requestAudioFocus() {}
inline void abandonAudioFocus() {}
#endif

// Below this a reported refresh rate is a driver placeholder, not a panel. No display
// Drift can run on refreshes this slowly, and every real one clears it by a wide margin.
constexpr double kMinPlausibleRefreshHz = 20.0;

// GPU compositor readiness polling. The first ask is deferred past the window's
// own bring-up so it neither delays launch nor reports a failure that has not
// happened yet; the cap keeps a machine that will never have a share context
// from probing for the rest of the session.
constexpr int kGpuProbeDelayMs = 300;
constexpr int kGpuProbeIntervalMs = 250;
constexpr int kGpuProbeMaxAttempts = 20;

constexpr qint64 kScopeIntervalMs = 100;
constexpr int kScopeReadbackWidth = 256;

// The rates the preview transport offers. All sit inside the stretcher's own clamp
// (kMinCurveSpeed..kMaxCurveSpeed), and nothing outside this list is accepted.
constexpr std::array<double, 6> kPlaybackRates{0.25, 0.5, 1.0, 1.5, 2.0, 4.0};

// "full", "half", "quarter" and "eighth" are fractions of the preview panel (device pixels),
// never of the project: Full matches the panel, Half/Quarter/Eighth are 1/2, 1/4 and 1/8 of
// that, all capped at project resolution. "auto" is Full plus a compositor ratchet
// that trades remaining resolution for cadence when playback cannot keep up.
bool isKnownPreviewQuality(const QString &quality)
{
    return quality == QStringLiteral("full") || quality == QStringLiteral("half")
        || quality == QStringLiteral("quarter") || quality == QStringLiteral("eighth")
        || quality == QStringLiteral("auto");
}

constexpr QLatin1String kHwPrefix("hw:");

// Which backend a "hw:<id>" mode names, or None for every other mode.
drift::hwaccel::Backend decodeBackendFromString(const QString &mode)
{
    if (!mode.startsWith(kHwPrefix))
        return drift::hwaccel::Backend::None;
    return drift::hwaccel::backendFromId(mode.mid(kHwPrefix.size()));
}

// Canonical form of a decode mode, or empty when it names nothing this build knows.
// A backend that is not on this machine resolves to Auto rather than to a mode that
// would silently never engage — settings outlive the GPU they were written on.
QString normalizeDecodeMode(const QString &mode)
{
    const QString lowered = mode.toLower();
    if (lowered == QStringLiteral("auto") || lowered == QStringLiteral("software"))
        return lowered;

    const QList<drift::hwaccel::Backend> available = drift::hwaccel::availableDecodeBackends();
    // Legacy "hardware" (and anything that means "any GPU") pins the backend the probe
    // would have chosen, so the picker can show what is actually in use.
    if (lowered == QStringLiteral("hardware")) {
        return available.isEmpty()
            ? QStringLiteral("auto")
            : kHwPrefix + drift::hwaccel::id(available.first());
    }
    if (lowered.startsWith(kHwPrefix)) {
        const drift::hwaccel::Backend backend = decodeBackendFromString(lowered);
        if (backend != drift::hwaccel::Backend::None && available.contains(backend))
            return lowered;
        return QStringLiteral("auto");
    }
    return {};
}

// The one sentence the picker row, the confirm dialog and the playback toast all say, so the
// user meets the same explanation wherever they run into this.
QString offGpuDecodeNote(drift::hwaccel::Backend backend,
                         const drift::hwaccel::RenderMatchInfo &match)
{
    const QString name = QString::fromLatin1(drift::hwaccel::name(backend));
    if (!match.decodeGpu.isEmpty() && !match.renderGpu.isEmpty()) {
        return PlaybackEngine::tr("%1 decodes on %2, but Drift draws on %3. Every frame is copied "
                                  "through system memory, which is slower than decoding on the "
                                  "graphics card that draws.")
            .arg(name, match.decodeGpu, match.renderGpu);
    }
    return PlaybackEngine::tr("%1 decodes on a different graphics card than the one Drift draws "
                              "on. Every frame is copied through system memory, which is slower "
                              "than decoding on the graphics card that draws.")
        .arg(name);
}

ClipReader::HardwareDecodeMode decodeModeFromString(const QString &mode)
{
    if (mode == QStringLiteral("software"))
        return ClipReader::HardwareDecodeMode::Software;
    if (mode == QStringLiteral("hardware") || mode.startsWith(kHwPrefix))
        return ClipReader::HardwareDecodeMode::Hardware;
    return ClipReader::HardwareDecodeMode::Auto;
}

bool isKnownProxySize(int shortSide)
{
    return shortSide == 360 || shortSide == 540 || shortSide == 720 || shortSide == 1080;
}

QString loadSavedDecodeMode()
{
    const QString saved = QSettings().value(QStringLiteral("preview/decodeMode")).toString();
    if (const QString normalized = normalizeDecodeMode(saved); !normalized.isEmpty())
        return normalized;
    // Previous two-state toggle wrote a bool. Keep an explicit Hardware or
    // Software choice; missing key (never touched) becomes Auto.
    if (QSettings().contains(QStringLiteral("preview/hardwareDecode"))) {
        return QSettings().value(QStringLiteral("preview/hardwareDecode")).toBool()
            ? normalizeDecodeMode(QStringLiteral("hardware"))
            : QStringLiteral("software");
    }
    return QStringLiteral("auto");
}

} // namespace

PlaybackEngine::PlaybackEngine(QObject *parent)
    : QObject(parent)
    , m_audio(std::make_unique<AudioOutputChannel>(QStringLiteral("PlaybackAudio"), this))
{
    m_streams[int(PreviewStream::Camera)].enabled = true;
    const QString saved = QSettings().value(QStringLiteral("preview/quality")).toString().toLower();
    if (isKnownPreviewQuality(saved))
        m_previewQuality = saved;

    m_decodeMode = loadSavedDecodeMode();
    ClipReaderPool::instance().setHardwareDecodeMode(decodeModeFromString(m_decodeMode),
                                                     decodeBackendFromString(m_decodeMode));
    m_hwFallbackCount = ClipReader::hardwareFallbackCount();

    QSettings settings;
    drift::ReverseProxyCache::previewProxiesEnabled =
        settings.value(QStringLiteral("preview/useProxies"), true).toBool();
    if (const int size = settings.value(QStringLiteral("preview/proxySize")).toInt();
        isKnownProxySize(size))
        drift::ReverseProxyCache::previewProxyShortSide = size;
    m_audioScrubbing = settings.value(QStringLiteral("preview/audioScrubbing"), false).toBool();

    m_compositor.setDropLateFrames(true);
    m_compositor.setAdaptiveQuality(isAutoQuality());
    m_compositor.setStats(&m_stats);

    m_audio->setFillCallback([this](float *stereo, int frames) { return fillAudio(stereo, frames); });
    connect(m_audio.get(), &AudioOutputChannel::sinkRebuilt, this, &PlaybackEngine::onAudioSinkRebuilt);
    connect(m_audio.get(), &AudioOutputChannel::errorOccurred, this, &PlaybackEngine::audioError);
    m_sampleRate = m_audio->sampleRate();

    m_compositeTimer.setTimerType(Qt::PreciseTimer);
    // Zero interval, single shot: fires at the end of the current event-loop turn, so a drag
    // that lands a dozen edits before the loop spins again costs one composite, not a dozen.
    // Goes straight to requestComposite — refreshFrame() would invalidate the snapshot a second
    // time, and notifyProjectEdited() has already done that.
    m_editRefreshTimer.setSingleShot(true);
    m_editRefreshTimer.setInterval(0);
    connect(&m_editRefreshTimer, &QTimer::timeout, this, [this] {
        // Before the composite, which then reuses this same snapshot: one copy per edit batch.
        if (m_playing)
            pushAudioSnapshot();
        requestStreams(m_playheadUs);
    });
    // A finger resting mid-scrub should see the exact frame, not wait for the lift.
    m_scrubSettleTimer.setSingleShot(true);
    m_scrubSettleTimer.setInterval(180);
    connect(&m_scrubSettleTimer, &QTimer::timeout, this, [this] {
        if (m_playing)
            return;
        m_scrubSeeks = 0;
        requestStreams(m_playheadUs);
    });
    connect(&m_compositeTimer, &QTimer::timeout, this, &PlaybackEngine::onCompositeTick);
    connect(&m_compositor, &CompositorService::frameReady, this, &PlaybackEngine::onFrameReady);
    m_bakePool = std::make_shared<drift::BakeReaderPool>();
    m_compositor.setBakeSource(m_bakePool);

    // The GPU compositor needs Qt Quick's global share context, which does not
    // exist until the first QQuickWindow initialises — after this constructor. So
    // do not ask now: ask shortly after, and keep asking while the answer is still
    // "not yet", otherwise a project opened from the command line composites once,
    // fails, and leaves the preview black for the session.
    m_gpuProbeTimer.setInterval(kGpuProbeIntervalMs);
    connect(&m_gpuProbeTimer, &QTimer::timeout, this, &PlaybackEngine::probeGpuCompositor);
    QTimer::singleShot(kGpuProbeDelayMs, this, [this] {
        probeGpuCompositor();
        if (m_gpuStatusId == QStringLiteral("unknown") || !gpuCompositorReady())
            m_gpuProbeTimer.start();
    });

#ifdef Q_OS_ANDROID
    g_audioFocusEngine.store(this, std::memory_order_release);
    QJniEnvironment().registerNativeMethods(
        kAudioFocusClass,
        {{"nativePausePlayback", "()V", reinterpret_cast<void *>(nativePausePlayback)}});
#endif
}

void PlaybackEngine::setAudioDeviceId(const QByteArray &id)
{
    m_audio->setDeviceId(id);
}

PlaybackEngine::~PlaybackEngine()
{
#ifdef Q_OS_ANDROID
    // A focus change already in flight on the Android UI thread must not find this engine.
    g_audioFocusEngine.store(nullptr, std::memory_order_release);
    // The editor is a static in main(), so this usually runs from exit() after the application and
    // Qt's own globals are gone; runOnAndroidMainThread() then crashes. Android releases a dead
    // process's focus itself.
    if (QCoreApplication::instance())
        abandonAudioFocus();
#endif
    m_playing = false;
    m_compositeTimer.stop();
    m_clock.stop();

    // Blocking, so the audio thread cannot be inside fillAudio() while the members it reads are
    // torn down under it. The channel closes the sink and joins its thread from its own destructor.
    m_audio->stop();
}

void PlaybackEngine::ensureAudioSink()
{
    if (m_project)
        m_audio->setPreferredSampleRate(m_project->sampleRate());
    m_sampleRate = m_audio->sampleRate();
}

// The sink was reopened, possibly at a rate other than the project's. Its played position restarts
// and its queue was dropped unheard, so carry on from what was actually heard, and re-anchor
// everything downstream of the sink, which counts in output samples.
void PlaybackEngine::onAudioSinkRebuilt()
{
    if (m_playing)
        m_playheadUs = m_clock.currentTimeUs();
    // The rest of a running grain is counted in the old sink's samples.
    m_scrubGrain.cancel();
    m_sampleRate = m_audio->sampleRate();
    m_mixer.resetClipAudioState();
    m_audioStreamGeneration.fetch_add(1, std::memory_order_release);
    m_clock.reset(m_playheadUs, m_sampleRate);
    if (m_playing) {
        m_clock.start();
    }
}

void PlaybackEngine::setProject(drift::Project *project)
{
    m_scrubGrain.cancel();
    m_scrubSinkStarted = false; // the next project may want another sample rate
    m_project = project;
    m_mixer.setProject(project);
    m_compositor.setProject(project);
    m_audioSnapshot.reset();
    m_retiredAudioSnapshot.reset();
    if (m_playing)
        pushAudioSnapshot();
    refreshFrame();
}

std::shared_ptr<const drift::Project> PlaybackEngine::projectSnapshot(const drift::Project *project)
{
    if (!project || project != m_project || m_compositor.hasPreviewPatch())
        return {};
    return m_compositor.snapshot();
}

void PlaybackEngine::pushAudioSnapshot()
{
    std::shared_ptr<const drift::Project> snapshot = m_compositor.snapshot();
    if (snapshot == m_audioSnapshot)
        return;
    m_retiredAudioSnapshot = std::move(m_audioSnapshot);
    m_audioSnapshot = std::move(snapshot);
    m_mixer.setSnapshot(m_audioSnapshot, m_compositor.snapshotSerial());
}

void PlaybackEngine::notifyProjectEdited()
{
    m_compositor.invalidateSnapshot();
    if (!m_editRefreshTimer.isActive())
        m_editRefreshTimer.start();
}

void PlaybackEngine::setPreviewEffectBypass(const QSet<QString> &clipIds, const QSet<QString> &catalogIds)
{
    m_compositor.setPreviewBypass(clipIds, catalogIds);
    refreshFrame();
}

void PlaybackEngine::setPreviewPatch(std::function<void(drift::Project &)> patch)
{
    m_compositor.setPreviewPatch(std::move(patch));
    if (m_playing)
        pushAudioSnapshot();
    refreshFrame();
}

void PlaybackEngine::setBakeIndex(const QString &path, std::shared_ptr<const drift::BakeIndex> index)
{
    m_bakePool->setSource(path, std::move(index));
    m_compositor.invalidateSnapshot();
    refreshFrame();
}

QString PlaybackEngine::currentFrameBakeId() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_streams[int(PreviewStream::Camera)].frame.bakeId;
}

void PlaybackEngine::acquireScopes()
{
    if (m_scopeConsumers++ == 0 && !m_playing)
        refreshFrame();
}

void PlaybackEngine::releaseScopes()
{
    if (m_scopeConsumers > 0)
        --m_scopeConsumers;
}

void PlaybackEngine::setPlayheadUs(drift::TimeUs us)
{
    if (m_playing) {
        resyncAudioAt(us);
        return;
    }
    // Paused: play() re-anchors the mixer and the clock from m_playheadUs anyway, so a seek only
    // has to move the position and draw it. A scrubbing timeline lands here once per scroll
    // event, so everything here is paid dozens of times a second.
    m_playheadUs = qMax<drift::TimeUs>(0, us);
    m_lastRequestedFrameUs = -1;
    m_lastEmittedFrameUs = -1;
    // No invalidateSnapshot: every edit already does that through notifyProjectEdited(), so the
    // shared snapshot is current and only the time changed.
    if (m_scrubbing) {
        ++m_scrubSeeks;
        m_scrubSettleTimer.start();
    }
    requestStreams(m_playheadUs);
    if (m_scrubbing)
        scrubAudio();
}

void PlaybackEngine::beginScrub()
{
    m_scrubbing = true;
    m_scrubSeeks = 0;
    if (canScrubAudio())
        startScrubSink();
}

void PlaybackEngine::endScrub()
{
    if (!m_scrubbing)
        return;
    m_scrubbing = false;
    m_scrubSeeks = 0;
    m_scrubSettleTimer.stop();
    if (!m_playing)
        requestStreams(m_playheadUs);
}

bool PlaybackEngine::canScrubAudio() const
{
    return audioScrubbing() && m_project && !m_playing && !m_voiceoverRecording;
}

// No audio focus on Android: a grain lasts well under a second, and asking for focus would pause the
// user's music on every touch of the timeline.
void PlaybackEngine::startScrubSink()
{
    m_scrubSinkStarted = true;
    // m_sampleRate follows through onAudioSinkRebuilt() if this reopens the sink.
    m_audio->setPreferredSampleRate(m_project->sampleRate());
    m_audio->start();
}

void PlaybackEngine::scrubAudio()
{
    if (!canScrubAudio() || m_playheadUs >= m_project->durationUs())
        return;
    if (!m_scrubSinkStarted)
        startScrubSink();
    // Edits made while paused have not reached the mixer. Unchanged, this is a pointer comparison.
    pushAudioSnapshot();
    // Last: opening the sink cancels whatever was requested before it.
    m_scrubGrain.request(m_playheadUs);
}

void PlaybackEngine::resyncAudioAt(drift::TimeUs us)
{
    m_playheadUs = qMax<drift::TimeUs>(0, us);
    // Only real seeks reach here — the playhead tick emits its position directly rather than
    // routing back through this setter. That matters: the mixer's per-clip DSP is streaming, and a
    // reset on every tick would leave a retimed clip permanently re-priming instead of playing.
    m_mixer.resetClipAudioState();
    m_audioStreamGeneration.fetch_add(1, std::memory_order_release);
    m_clock.reset(m_playheadUs, m_sampleRate);
    // The grid position is stale after a jump: without this the next display tick can
    // quantise to the frame that is already on screen and decline to redraw it.
    m_lastRequestedFrameUs = -1;
    m_lastEmittedFrameUs = -1;
    // reset() clears the running flag; resume the clock if we are still in play
    // so edits/seeks during playback don't freeze audio at one timeline spot.
    if (m_playing) {
        m_clock.start();
    }
}

GpuFrameTexture PlaybackEngine::previewFrame(PreviewStream stream) const
{
    QMutexLocker lock(&m_frameMutex);
    return m_streams[int(stream)].frame;
}

int PlaybackEngine::previewTextureId() const
{
    QMutexLocker lock(&m_frameMutex);
    return static_cast<int>(m_streams[int(PreviewStream::Camera)].frame.textureId);
}

QSize PlaybackEngine::previewTextureSize() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_streams[int(PreviewStream::Camera)].frame.size;
}

QImage PlaybackEngine::previewImage() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_streams[int(PreviewStream::Camera)].frame.image;
}

QString PlaybackEngine::previewQuality() const
{
    return m_previewQuality;
}

void PlaybackEngine::setPreviewQuality(const QString &quality)
{
    const QString normalized = quality.toLower();
    // An unrecognized value used to silently become "half", which quietly changed
    // what the user was looking at. Ignore it instead.
    if (!isKnownPreviewQuality(normalized)) {
        qWarning("PlaybackEngine: ignoring unknown preview quality '%s'", qPrintable(quality));
        return;
    }
    if (m_previewQuality == normalized)
        return;

    m_previewQuality = normalized;
    QSettings().setValue(QStringLiteral("preview/quality"), m_previewQuality);
    m_compositor.setAdaptiveQuality(isAutoQuality());
    emit previewQualityChanged();
    refreshFrame();
}

void PlaybackEngine::setPlaybackRate(double rate)
{
    const auto match = std::find_if(kPlaybackRates.begin(), kPlaybackRates.end(),
                                    [rate](double candidate) { return qFuzzyCompare(candidate, rate); });
    if (match == kPlaybackRates.end()) {
        qWarning("PlaybackEngine: ignoring unsupported playback rate %f", rate);
        return;
    }
    if (qFuzzyCompare(m_playbackRate, *match))
        return;

    // Every position the clock reports is derived from its total rendered sample count, so a rate
    // applied mid-flight would rescale audio that has already been played. Restart the transport
    // from where it sits instead, exactly as a mode change does. Pausing first is also what makes
    // the assignment safe: fillAudio reads the rate on the audio thread, and pause() does not
    // return until the sink has stopped.
    const bool wasPlaying = m_playing;
    if (wasPlaying)
        pause();

    m_playbackRate = *match;
    emit playbackRateChanged();

    if (wasPlaying)
        play();
}

void PlaybackEngine::stepPlaybackRate(int direction)
{
    if (direction == 0)
        return;

    // m_playbackRate is only ever assigned from kPlaybackRates, so this always finds a match.
    const auto current = std::find_if(kPlaybackRates.begin(), kPlaybackRates.end(),
                                      [this](double candidate) { return qFuzzyCompare(candidate, m_playbackRate); });
    const int index = static_cast<int>(std::distance(kPlaybackRates.begin(), current));
    const int next = qBound(0, index + direction, static_cast<int>(kPlaybackRates.size()) - 1);
    setPlaybackRate(kPlaybackRates[next]);
}

QString PlaybackEngine::decodeMode() const
{
    return m_decodeMode;
}

QList<drift::DecodeModeOption> PlaybackEngine::decodeModes() const
{
    QList<drift::DecodeModeOption> modes;
    modes.append({.id = QStringLiteral("auto"), .label = tr("Auto"), .note = {}});
    modes.append({.id = QStringLiteral("software"), .label = tr("Software"), .note = {}});
    // Only backends whose device opens here, so every listed choice is one that runs.
    for (const drift::hwaccel::Backend backend : drift::hwaccel::availableDecodeBackends()) {
        const drift::hwaccel::RenderMatchInfo match = drift::hwaccel::describeRenderMatch(backend);
        const bool warn = match.match == drift::hwaccel::RenderMatch::Mismatch;
        modes.append({.id = kHwPrefix + drift::hwaccel::id(backend),
                      .label = tr("Hardware (%1)").arg(QString::fromLatin1(drift::hwaccel::name(backend))),
                      .warn = warn,
                      .note = warn ? offGpuDecodeNote(backend, match) : QString()});
    }
    return modes;
}

bool PlaybackEngine::useProxies() const
{
    return drift::ReverseProxyCache::previewProxiesEnabled;
}

void PlaybackEngine::setUseProxies(bool use)
{
    if (drift::ReverseProxyCache::previewProxiesEnabled == use)
        return;
    drift::ReverseProxyCache::previewProxiesEnabled = use;
    QSettings().setValue(QStringLiteral("preview/useProxies"), use);
    emit useProxiesChanged();
    refreshFrame();
}

int PlaybackEngine::proxySize() const
{
    return drift::ReverseProxyCache::previewProxyShortSide;
}

void PlaybackEngine::setProxySize(int shortSide)
{
    if (!isKnownProxySize(shortSide) || drift::ReverseProxyCache::previewProxyShortSide == shortSide)
        return;
    drift::ReverseProxyCache::previewProxyShortSide = shortSide;
    QSettings().setValue(QStringLiteral("preview/proxySize"), shortSide);
    emit proxySizeChanged();
    refreshFrame();
}

void PlaybackEngine::setAudioScrubbing(bool enabled)
{
    if (audioScrubbing() == enabled)
        return;
    m_audioScrubbing = enabled;
    m_scrubGrain.cancel();
    QSettings().setValue(QStringLiteral("preview/audioScrubbing"), enabled);
    emit audioScrubbingChanged();
}

void PlaybackEngine::setDecodeMode(const QString &mode)
{
    const QString normalized = normalizeDecodeMode(mode);
    if (normalized.isEmpty()) {
        qWarning("PlaybackEngine: ignoring unknown decode mode '%s'", qPrintable(mode));
        return;
    }
    if (m_decodeMode == normalized)
        return;

    m_decodeMode = normalized;
    QSettings().setValue(QStringLiteral("preview/decodeMode"), m_decodeMode);
    ClipReaderPool::instance().setHardwareDecodeMode(decodeModeFromString(m_decodeMode),
                                                     decodeBackendFromString(m_decodeMode));
    // A new path gets a fresh benefit of the doubt: a fallback under the old one says
    // nothing about this one, and leaving the count behind would suppress the notice.
    m_hwFallbackCount = ClipReader::hardwareFallbackCount();
    m_zeroCopyWarned = false;
    emit decodeModeChanged();
    refreshFrame();
}

// Readers drop to software on their own when a driver fails mid-decode, which is
// otherwise invisible — the preview just gets slower. Called per composited frame;
// the check is one relaxed atomic load.
void PlaybackEngine::checkHardwareFallback()
{
    const quint64 count = ClipReader::hardwareFallbackCount();
    if (count == m_hwFallbackCount)
        return;
    m_hwFallbackCount = count;
    if (m_decodeMode == QStringLiteral("software"))
        return;

    const drift::hwaccel::Backend backend = decodeBackendFromString(m_decodeMode);
    emit hardwareDecodeFellBack(backend == drift::hwaccel::Backend::None
                                    ? QString()
                                    : QString::fromLatin1(drift::hwaccel::name(backend)));
}

// A pin that decodes on the wrong GPU still decodes — the frames just take the long way to
// OpenGL, which looks like nothing at all until playback is measured. Called per composited
// frame beside checkHardwareFallback(), and latched so it speaks once per choice.
void PlaybackEngine::checkZeroCopyFallback()
{
    if (m_zeroCopyWarned || !m_decodeMode.startsWith(kHwPrefix))
        return;
    if (GpuCompositor::previewUploadPathId() != QStringLiteral("cpu-roundtrip"))
        return;
    // cpu-roundtrip is also the ordinary path for a frame no importer was ever offered — a
    // software decode, or a surface format none of them take. Only a decline reason means an
    // importer looked at this frame and turned it down.
    const QString reason = GpuCompositor::zeroCopyDeclineReason();
    if (reason.isEmpty())
        return;

    m_zeroCopyWarned = true;
    const drift::hwaccel::Backend backend = decodeBackendFromString(m_decodeMode);
    emit zeroCopyUnavailable(offGpuDecodeNote(backend, drift::hwaccel::describeRenderMatch(backend)),
                             reason);
}

// Ask the GPU compositor whether it is up, and republish the answer when it
// changes. Also the recovery path: the share context can appear after the
// preview's one and only composite request has already failed, so a compositor
// that comes good is re-asked for the frame nobody else will ask for again.
void PlaybackEngine::probeGpuCompositor()
{
    // Forces an attempt rather than reading the last one; status() alone would
    // stay "unknown" forever if nothing else ever composited.
    const bool ready = GpuCompositor::isAvailable();
    const drift::gl::GlStatusInfo info = GpuCompositor::status();

    // The compositor's context is the one that actually draws, so its vendor is the
    // authoritative answer to "which GPU should be decoding". Startup seeds this from a
    // throwaway probe; this corrects it if the two ever disagree.
    if (!info.vendor.isEmpty() && info.vendor != drift::hwaccel::renderVendor()) {
        drift::hwaccel::setRenderVendor(info.vendor);
        // Which backends decode off the render GPU just changed with it, and the picker is
        // usually already built by the time this runs.
        emit decodeModesChanged();
    }

    const QString id = QString::fromLatin1(drift::gl::statusId(info.status));
    const QString detail = drift::gl::describeGl(info);
    if (id != m_gpuStatusId || detail != m_gpuStatusDetail) {
        m_gpuStatusId = id;
        m_gpuStatusDetail = detail;
        emit gpuCompositorStatusChanged();
    }

    if (ready) {
        m_gpuProbeTimer.stop();
        refreshFrame();
        return;
    }

    // Keep retrying only while the answer could still change, and not forever:
    // a share context that has not appeared in a few seconds is not coming.
    ++m_gpuProbeAttempts;
    if (drift::gl::isTransient(info.status) && m_gpuProbeAttempts < kGpuProbeMaxAttempts)
        return;

    m_gpuProbeTimer.stop();
    if (!m_gpuUnavailableNotified) {
        m_gpuUnavailableNotified = true;
        emit gpuCompositorUnavailable(m_gpuStatusId, m_gpuStatusDetail);
    }
}

drift::TimeUs PlaybackEngine::frameStepUs() const
{
    return drift::frameDurationUs(m_project ? qMax(1, m_project->fps()) : 30);
}

void PlaybackEngine::setPreviewRenderSize(int stream, int width, int height)
{
    if (stream < 0 || stream >= kPreviewStreamCount)
        return;
    width = qMax(0, width);
    height = qMax(0, height);
    Stream &s = m_streams[stream];
    if (s.renderWidth == width && s.renderHeight == height)
        return;

    s.renderWidth = width;
    s.renderHeight = height;
    if (!s.enabled)
        return;
    // Every quality mode sizes the canvas from the panel, so a resize has to
    // rebuild the frame. Decode size is quantized, which keeps the reader cache
    // from dropping on every pixel of a drag.
    if (m_playing)
        onCompositeTick();
    else
        refreshFrame();
}

bool PlaybackEngine::hasFrame() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_streams[int(PreviewStream::Camera)].frame.isValid();
}

void PlaybackEngine::play()
{
    if (m_playing)
        return;
    m_scrubbing = false;
    m_scrubSeeks = 0;
    m_scrubSettleTimer.stop();
    m_scrubGrain.cancel();

    m_mixer.resetClipAudioState();
    m_audioStreamGeneration.fetch_add(1, std::memory_order_release);
    m_clock.setRate(m_playbackRate);
    m_clock.reset(m_playheadUs, m_sampleRate);
    requestAudioFocus();
    ensureAudioSink();
    m_clock.start();
    m_playing = true;
    m_compositor.setPlaybackActive(true);
    // Android dims and locks on its own idle timer, which would be wrong mid-playback even
    // without touch input; no-op on desktop.
    drift::android::acquireKeepScreenOn();

    pushAudioSnapshot();

    // Opening the device may settle on a rate the project did not ask for, which comes back as
    // sinkRebuilt and re-anchors the clock — so this has to follow m_playing being set.
    m_audio->start();

    emit playingChanged();

    m_stats.reset();
    m_lastRequestedFrameUs = -1;
    m_lastEmittedFrameUs = -1;
    syncDisplayCadence();

    advancePlayhead();
    requestFrameForPresentation();
}

void PlaybackEngine::syncDisplayCadence()
{
    if (!m_playing)
        return;

    const int fps = m_project ? qMax(1, m_project->fps()) : 30;
    // This is a display cadence, not a timeline one: a wall second should show about fps frames
    // whatever the rate, and above 1x that simply means covering more timeline per frame. Below 1x
    // the same interval would re-request the frame already on screen several times over, so the
    // tick stretches with the rate instead.
    const double frameMs = drift::usToSeconds(drift::frameDurationUs(fps)) * 1000.0;
    // Rounded, not truncated. The cast this replaces turned 16.67 ms into 16, which asks a
    // 60 Hz display for 62.5 frames a second: the two drift through a full frame of phase
    // about every half second, and the picture hitches each time they cross. Whole
    // milliseconds still cannot express 16.67, which is why the display, not this timer,
    // drives playback whenever a window is telling us its refresh rate.
    const int tickMs =
        qMax(1, static_cast<int>(std::lround(frameMs * qMax(1.0, 1.0 / m_playbackRate))));
    // Watchdog interval when the display is driving: long enough that it only fires once the
    // swap stream has genuinely stopped (hidden window, no compositor throttling, headless).
    m_compositeTimer.start(m_refreshRate > 0.0 ? tickMs * 2 : tickMs);
    // Auto quality reacts to composites that overrun two display ticks. Deriving
    // the budget from the tick keeps it tied to the real cadence at this fps and
    // rate, instead of a fixed figure that only ever suited 30 fps at 1x.
    m_compositor.setLateFrameBudgetMs(tickMs * 2);
}

qint64 PlaybackEngine::refreshIntervalNs() const
{
    if (m_refreshRate <= 0.0)
        return 0;
    return static_cast<qint64>(std::llround(1'000'000'000.0 / m_refreshRate));
}

void PlaybackEngine::setDisplayRefreshRate(double hz)
{
    // Not just "> 0": Windows fills QScreen::refreshRate() from GetDeviceCaps(VREFRESH),
    // which answers 0 or 1 for "the adapter's default mode". Taking 1 Hz literally would
    // give requestFrameForPresentation a one-second lead and drive the backstop timer at
    // two seconds — worse than admitting the rate is unknown and running on the timer.
    const double rate = hz >= kMinPlausibleRefreshHz ? hz : 0.0;
    if (qFuzzyCompare(m_refreshRate, rate))
        return;
    m_refreshRate = rate;
    m_stats.setRefreshRate(m_refreshRate);
    // Re-arm: the watchdog interval depends on whether a display is driving us, and dragging
    // the window to a panel with a different refresh rate changes the lead time too.
    syncDisplayCadence();
}

void PlaybackEngine::onFrameSwapped()
{
    // Queued from the render thread, so this only counts. Comparing this rate against the
    // delivered rate is what separates "we cannot composite fast enough" from "we composite
    // fine but the display never gets to show the frames evenly".
    m_stats.noteDisplayed();
}

void PlaybackEngine::onDisplayTick()
{
    m_lastDisplayTickNs = PlaybackClock::nowNs();
    if (!m_playing || !m_project)
        return;
    advancePlayhead();
    requestFrameForPresentation();
}

void PlaybackEngine::requestFrameForPresentation()
{
    const drift::TimeUs step = frameStepUs();
    if (step <= 0)
        return;

    // The composite started now reaches the screen at the *next* swap, not this one. Choosing
    // the frame for that instant is what decouples motion from composite latency: aiming at
    // "now" instead means every millisecond of variation in how long a frame takes to build
    // moves the picture, which is what the eye reads as stutter even when the frame rate is
    // nominally fine.
    const drift::TimeUs targetUs = m_clock.currentTimeUs() + refreshIntervalNs() / 1000;

    // Quantise onto the project's frame grid so each source frame is requested exactly once
    // and then held for however many refreshes fall before the next one is due — a steady 2:2
    // for 30 fps on a 60 Hz panel, 2:3 for 24. Requesting on a cadence of our own instead is
    // what let 60 fps content beat against a 60 Hz display.
    const drift::TimeUs frameUs = (targetUs / step) * step;
    if (frameUs == m_lastRequestedFrameUs)
        return;
    m_lastRequestedFrameUs = frameUs;

    requestStreams(frameUs);
}

void PlaybackEngine::pause()
{
    if (!m_playing)
        return;

    m_playing = false;
    m_compositor.setPlaybackActive(false);
    drift::android::releaseKeepScreenOn();
    abandonAudioFocus();
    m_compositeTimer.stop();
    m_clock.pause();
    m_playheadUs = m_clock.pausedAt();
    // The sink holds a few hundred ms of mix past the playhead. Left running it played that out
    // after the pause, and resuming then played the same stretch again.
    m_audio->stop();
    m_scrubSinkStarted = false;
    m_mixer.resetClipAudioState();
    m_audioStreamGeneration.fetch_add(1, std::memory_order_release);
    emitPlayhead();
    emit playingChanged();
    refreshFrame();
    if (qEnvironmentVariableIsSet("DRIFT_PLAYBACK_STATS"))
        std::fprintf(stderr, "%s\n", qPrintable(m_stats.summaryLine()));
}

void PlaybackEngine::refreshFrame()
{
    // Edits / seeks take a fresh project snapshot; the play loop reuses one.
    m_compositor.invalidateSnapshot();
    // Use the same RenderOptions as the play loop so paused/scrubbed frames
    // match what playback shows (preview scale).
    requestStreams(m_playheadUs);
}

void PlaybackEngine::checkEndOfTimeline(drift::TimeUs timeUs)
{
    if (!m_project)
        return;

    drift::TimeUs loopIn = 0;
    drift::TimeUs loopOut = 0;
    if (hasPreviewRange()) {
        if (timeUs >= m_previewRangeEndUs)
            setPlayheadUs(m_previewRangeStartUs);
        return;
    }
    if (shouldLoopWorkArea(&loopIn, &loopOut)) {
        if (timeUs >= loopOut) {
            setPlayheadUs(loopIn);
            return;
        }
        return;
    }

    if (m_voiceoverRecording)
        return;

    const drift::TimeUs durationUs = m_project->durationUs();
    if (durationUs > 0 && timeUs >= durationUs) {
        m_playheadUs = durationUs;
        emit playheadUsChanged(static_cast<quint64>(m_playheadUs));
        QMetaObject::invokeMethod(this, &PlaybackEngine::pause, Qt::QueuedConnection);
    }
}

bool PlaybackEngine::shouldLoopWorkArea(drift::TimeUs *loopInOut, drift::TimeUs *loopOutOut) const
{
    if (!m_loopWorkArea || !m_project || !m_project->hasWorkArea())
        return false;

    const drift::TimeUs loopIn = m_project->workAreaInUs();
    const drift::TimeUs loopOut = m_project->workAreaOutUs();
    if (loopOut <= loopIn)
        return false;

    if (loopInOut)
        *loopInOut = loopIn;
    if (loopOutOut)
        *loopOutOut = loopOut;
    return true;
}

void PlaybackEngine::advancePlayhead()
{
    if (!m_playing || !m_project)
        return;

    const drift::TimeUs timeUs = m_clock.currentTimeUs();
    // Listeners hear about the playhead once per project frame, not once per refresh: nothing
    // they show can change between two frames, and on a 144 Hz panel the difference is most of
    // the GUI thread. The timeline needle interpolates between these on its own.
    const drift::TimeUs step = frameStepUs();
    const drift::TimeUs frameUs = step > 0 ? (timeUs / step) * step : timeUs;
    if (frameUs != m_lastEmittedFrameUs) {
        m_lastEmittedFrameUs = frameUs;
        m_playheadUs = timeUs;
        emitPlayhead();
    }
    // Every tick, not only on emits, so a loop boundary is honoured at display precision.
    checkEndOfTimeline(timeUs);
}

void PlaybackEngine::emitPlayhead()
{
    const qint64 startNs = PlaybackClock::nowNs();
    emit playheadUsChanged(static_cast<quint64>(m_playheadUs));
    if (m_playing)
        m_stats.noteGuiTick(double(PlaybackClock::nowNs() - startNs) / 1'000'000.0);
}

void PlaybackEngine::onCompositeTick()
{
    if (!m_playing || !m_project)
        return;

    // Backstop only. While the display is producing frames it schedules the preview, and this
    // timer has to stay out of the way — two clocks asking for frames is the arrangement that
    // produced the beat in the first place.
    if (const qint64 interval = refreshIntervalNs();
        interval > 0 && m_lastDisplayTickNs != 0
        && PlaybackClock::nowNs() - m_lastDisplayTickNs < 2 * interval) {
        return;
    }

    advancePlayhead();
    requestFrameForPresentation();
}

void PlaybackEngine::setStreamEnabled(int stream, bool enabled)
{
    if (stream < 0 || stream >= kPreviewStreamCount)
        return;
    Stream &s = m_streams[stream];
    if (s.enabled == enabled)
        return;
    s.enabled = enabled;
    if (!enabled) {
        m_compositor.cancelStream(PreviewStream(stream));
        return;
    }
    if (m_playing)
        requestStreams(m_playheadUs);
    else
        refreshFrame();
}

void PlaybackEngine::requestStreams(drift::TimeUs timeUs)
{
    for (int i = 0; i < kPreviewStreamCount; ++i) {
        if (m_streams[i].enabled)
            m_compositor.requestComposite(PreviewStream(i), timeUs, playbackRenderOptions(PreviewStream(i)));
    }
}

void PlaybackEngine::onFrameReady(int stream, const GpuFrameTexture &frame)
{
    checkHardwareFallback();
    checkZeroCopyFallback();

    if (!frame.isValid())
        return;

    {
        QMutexLocker lock(&m_frameMutex);
        m_streams[stream].frame = frame;
    }
    if (stream == int(PreviewStream::Camera) && !frame.scopeImage.isNull()) {
        m_scopeTimer.restart();
        emit scopeFrame(frame.scopeImage);
    }
    m_stats.setUploadPath(GpuCompositor::previewUploadPathId());
    if (drift::perf::enabled() && !frame.image.isNull())
        drift::perf::record("frame.readback", 0.0);
    const drift::perf::Scope perfScope("frame.arrive");
    if (stream == int(PreviewStream::Camera))
        emit currentFrameChanged();
    emit streamFrameChanged(stream);
}

FrameCompositor::RenderOptions PlaybackEngine::playbackRenderOptions(PreviewStream stream) const
{
    const Stream &streamState = m_streams[int(stream)];
    FrameCompositor::RenderOptions options;
    options.stream = int(stream);
    double qualityFraction = 1.0;
    // Eighth is for machines that cannot keep up even at Quarter — dual-core laptops on
    // integrated graphics — where a soft preview beats a stuttering one.
    if (m_previewQuality == QStringLiteral("eighth"))
        qualityFraction = 0.125;
    else if (m_previewQuality == QStringLiteral("quarter"))
        qualityFraction = 0.25;
    else if (m_previewQuality == QStringLiteral("half"))
        qualityFraction = 0.5;

    // Fit the project into the panel (device pixels), never larger than 1:1 with
    // the export frame. Until the panel has reported a size, stay at project
    // resolution so the first composite is not a stub.
    double fit = 1.0;
    if (m_project && streamState.renderWidth > 0 && streamState.renderHeight > 0) {
        const double widthScale =
            static_cast<double>(streamState.renderWidth) / qMax(1, m_project->width());
        const double heightScale =
            static_cast<double>(streamState.renderHeight) / qMax(1, m_project->height());
        fit = qMin(1.0, qMin(widthScale, heightScale));
    }
    options.previewScale = qBound(kMinPreviewScale, fit * qualityFraction, 1.0);

    // Buffer decoded frames ahead of the playhead only while playback is actually
    // running: paused frames have no deadline to miss, and read-ahead during
    // editing is thrown away by the next edit.
    options.readAheadUs =
        m_playing ? drift::TimeUs(drift::tuning::readAheadMs.load(std::memory_order_relaxed)) * 1000 : 0;

    // Several scenes per frame do not keep up with playback. The frame a pause asks for has them.
    options.skipProceduralBlur = m_playing;

    // Never while playing: the editor is a paused-preview tool, and the rest pose would be wrong.
    if (!m_playing)
        options.textEdit = m_textEditDecor;

    options.allowProxies = true;
    options.deferAudioAnalysis = true;
    options.deferEnvironmentMaps = true;
    options.editor = streamState.editorView;
    options.maskView = m_maskView;
    if (m_scopeConsumers > 0
        && (!m_playing || !m_scopeTimer.isValid() || m_scopeTimer.hasExpired(kScopeIntervalMs)))
        options.scopeReadbackWidth = kScopeReadbackWidth;
    // The 3D view fills the panel, and is antialiased by rendering it at twice the panel's
    // resolution, which the scene graph's linear filter averages back down. Orbiting re-renders
    // the whole scene per step, so it drops to one sample per pixel until the release.
    if (streamState.editorView.active && streamState.renderWidth > 0 && streamState.renderHeight > 0) {
        const double area = double(streamState.renderWidth) * double(streamState.renderHeight);
        const double factor =
            streamState.editorView.navigating ? 1.0 : qBound(1.0, std::sqrt(3840.0 * 2160.0 / area), 2.0);
        options.editor.target = QSize(qMax(1, int(std::lround(streamState.renderWidth * factor))),
                                      qMax(1, int(std::lround(streamState.renderHeight * factor))));
    }

    // The first seek of a scrub is often all there is (a tap on the ruler), so it stays exact;
    // the ones after it are passing through.
    if (m_scrubbing && !m_playing && m_scrubSeeks >= 2) {
        options.approximateSeek = true;
    }
    return options;
}

void PlaybackEngine::setStreamEditorView(PreviewStream stream,
                                         const FrameCompositor::RenderOptions::EditorView &view)
{
    Stream &s = m_streams[int(stream)];
    if (s.editorView.active == view.active && s.editorView.serial == view.serial
        && s.editorView.navigating == view.navigating)
        return;
    s.editorView = view;
    if (!m_playing)
        refreshFrame();
}

void PlaybackEngine::setMaskView(const FrameCompositor::RenderOptions::MaskView &view)
{
    if (m_maskView == view)
        return;
    m_maskView = view;
    if (!m_playing)
        refreshFrame();
}

void PlaybackEngine::setTextEditDecor(const FrameCompositor::RenderOptions::TextEditDecor &decor, bool refresh)
{
    if (m_textEditDecor == decor)
        return;
    m_textEditDecor = decor;
    if (refresh && !m_playing)
        refreshFrame();
}

int PlaybackEngine::fillAudio(float *buffer, int sampleCount)
{
    if (!buffer || sampleCount <= 0)
        return 0;

    if (!m_playing && m_project && m_audioScrubbing.load(std::memory_order_relaxed)) {
        // The clock and the sink anchor stay out of this: to them it is the same as paused silence.
        // The channel's rate rather than m_sampleRate, which play() writes while this may run.
        const int sampleRate = m_audio->sampleRate();
        m_scrubGrain.render(buffer, sampleCount, sampleRate,
                            [this, sampleRate](drift::TimeUs startUs, int frames, bool first, float *stereo) {
                                if (first) {
                                    // Clip state notices the jump itself and re-primes; a decoder
                                    // would read a short one as ordinary playback.
                                    ClipReaderPool::instance().resetAudioStreams();
                                    m_grainMixed = true;
                                }
                                m_mixer.mix(startUs, frames, sampleRate, stereo);
                            });
        return sampleCount;
    }

    if (!m_playing || !m_project) {
        std::memset(buffer, 0, static_cast<size_t>(sampleCount) * 2 * sizeof(float));
        return sampleCount;
    }

    // The first fill after a play, seek or rate change is the first sample of the new stream, but
    // the sink still has whatever it pulled before — silence while paused, the old position after a
    // seek — queued ahead of it. Anchoring to processedUSecs() at play time instead put the picture
    // that whole queue ahead of the sound.
    const quint64 generation = m_audioStreamGeneration.load(std::memory_order_acquire);
    if (generation != m_anchoredGeneration) {
        m_anchoredGeneration = generation;
        m_sinkPlayedUsOffset = m_audio->deliveredUSecs();
        // A grain still mixing while play() reset the mixer leaves its own position behind, and a
        // decoder that close to the playhead would carry on from there, out of sync.
        if (m_grainMixed) {
            m_grainMixed = false;
            m_mixer.resetClipAudioState();
        }
    }

    // Mix at the produce position (audio we are generating into the buffer),
    // then anchor the visible playhead to what the sink has actually played so
    // video follows audio rather than leading it by the buffer depth.
    const qint64 mixStartNs = PlaybackClock::nowNs();
    if (qFuzzyCompare(m_playbackRate, 1.0)) {
        m_mixer.mix(m_clock.produceTimeUs(), sampleCount, m_sampleRate, buffer);
    } else {
        // Off 1x, the whole mix is treated as one source and stretched, which keeps the pitch and
        // leaves AudioMixer alone — it maps sample counts to timeline microseconds 1:1 throughout,
        // and threading a global rate through it would touch every clip overlap test in there.
        // The retimer's "timeline" here is the sink's own output, and its "source" is the project
        // timeline; it owns the read cursor, so the mixer is pulled at whatever position it wants.
        drift::ClipAudioBlock block;
        block.identity = m_audioStreamGeneration.load(std::memory_order_acquire);
        block.sampleRate = m_sampleRate;
        block.timelineStartUs = m_clock.renderedFramesUs();
        block.sourceStartUs = m_clock.produceTimeUs();
        block.tempo = m_playbackRate;

        m_rateRetimer.process(
            block,
            [this](drift::TimeUs sourceStartUs, int frames, float *dst) {
                m_mixer.mix(sourceStartUs, frames, m_sampleRate, dst);
                // The mixer is silent rather than exhausted past the end of the timeline; playback
                // stops on the playhead reaching the duration, not on the source running out.
                return frames;
            },
            sampleCount, buffer);
    }
    if (m_sampleRate > 0) {
        const double blockNs = 1e9 * sampleCount / m_sampleRate;
        m_stats.noteAudioMixLoad(double(PlaybackClock::nowNs() - mixStartNs) / blockNs);
    }
    m_clock.onAudioSamplesRendered(sampleCount);
    // Negative until the queue ahead of this stream has drained. Clamped to 0, every fill anchored
    // the start position afresh, so the playhead ran on for one fill and then stalled (#543).
    const qint64 playedUs = m_audio->processedUSecs() - m_sinkPlayedUsOffset;
    m_clock.syncPlaybackUs(static_cast<drift::TimeUs>(playedUs));
    return sampleCount;
}

QPair<float, float> PlaybackEngine::trackAudioLevels(int trackIndex) const
{
    if (!m_playing)
        return {0.0f, 0.0f};
    return m_mixer.trackLevels(trackIndex);
}

QPair<float, float> PlaybackEngine::masterAudioLevels() const
{
    if (!m_playing)
        return {0.0f, 0.0f};
    return m_mixer.masterLevels();
}

QList<float> PlaybackEngine::takeMeterPeaks(const QList<int> &trackIndexes) const
{
    if (!m_playing)
        return QList<float>(2 + trackIndexes.size() * 2, 0.0f);
    return m_mixer.takeMeterPeaks(trackIndexes);
}

void PlaybackEngine::setMasterVolume(double vol)
{
    m_mixer.setMasterVolume(vol);
}

double PlaybackEngine::masterVolume() const
{
    return m_mixer.masterVolume();
}

void PlaybackEngine::setMasterMuted(bool muted)
{
    m_mixer.setMasterMuted(muted);
}

bool PlaybackEngine::masterMuted() const
{
    return m_mixer.masterMuted();
}

#include "moc_PlaybackEngine.cpp"
