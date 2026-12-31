#pragma once

#include "playback/preview/CompositorService.h"
#include "playback/AudioScrubGrain.h"
#include "playback/PlaybackClock.h"
#include "playback/stats/PlaybackStats.h"
#include "core/project/Project.h"
#include "core/base/Time.h"
#include "engine/audio/AudioMixer.h"
#include "engine/audio/dsp/ClipAudioRetimer.h"

#include <memory>
#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QSet>
#include <QObject>
#include <QTimer>

#include <atomic>

namespace drift {
class BakeIndex;
class BakeReaderPool;

// One row of the preview decoder picker. `warn` marks a backend that decodes on a GPU other than
// the one drawing, and `note` is the sentence explaining it (empty when `warn` is false).
struct DecodeModeOption
{
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id FINAL)
    Q_PROPERTY(QString label MEMBER label FINAL)
    Q_PROPERTY(bool warn MEMBER warn FINAL)
    Q_PROPERTY(QString note MEMBER note FINAL)
public:
    QString id;
    QString label;
    bool warn = false;
    QString note;
    bool operator==(const DecodeModeOption &) const = default;
};
}
class AudioOutputChannel;

// Audio-master playback: mixes timeline audio and composites preview frames off the GUI thread.

class PlaybackEngine : public QObject
{
    Q_OBJECT

    // The composited frame lives in GPU memory; the preview item wraps this
    // texture directly rather than uploading a QImage every frame.
    Q_PROPERTY(int previewTextureId READ previewTextureId NOTIFY currentFrameChanged FINAL)
    Q_PROPERTY(QSize previewTextureSize READ previewTextureSize NOTIFY currentFrameChanged FINAL)
    Q_PROPERTY(QImage previewImage READ previewImage NOTIFY currentFrameChanged FINAL)
    Q_PROPERTY(bool hasFrame READ hasFrame NOTIFY currentFrameChanged FINAL)
    // The bake the Camera frame was read from, empty when it was composited live.
    Q_PROPERTY(QString currentFrameBakeId READ currentFrameBakeId NOTIFY currentFrameChanged FINAL)
    // hasFrame alone cannot tell "the playhead is over a gap" from "the GPU
    // compositor never started", and the preview used to report the second as the
    // first. These carry the difference. The status is a stable id, not a
    // sentence, so the message retranslates with the rest of the UI.
    Q_PROPERTY(bool gpuCompositorReady READ gpuCompositorReady NOTIFY gpuCompositorStatusChanged FINAL)
    Q_PROPERTY(QString gpuCompositorStatus READ gpuCompositorStatus NOTIFY gpuCompositorStatusChanged FINAL)
    // Raw driver output, e.g. "OpenGL 3.0 — llvmpipe (LLVM 3.6, 128 bits)". Never translated.
    Q_PROPERTY(QString gpuCompositorDetail READ gpuCompositorDetail NOTIFY gpuCompositorStatusChanged FINAL)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playingChanged FINAL)
    Q_PROPERTY(QString previewQuality READ previewQuality WRITE setPreviewQuality NOTIFY previewQualityChanged FINAL)
    Q_PROPERTY(double playbackRate READ playbackRate WRITE setPlaybackRate NOTIFY playbackRateChanged FINAL)
    Q_PROPERTY(QString decodeMode READ decodeMode WRITE setDecodeMode NOTIFY decodeModeChanged FINAL)
    Q_PROPERTY(QList<drift::DecodeModeOption> decodeModes READ decodeModes NOTIFY decodeModesChanged FINAL)
    Q_PROPERTY(bool useProxies READ useProxies WRITE setUseProxies NOTIFY useProxiesChanged FINAL)
    Q_PROPERTY(int proxySize READ proxySize WRITE setProxySize NOTIFY proxySizeChanged FINAL)
    // Paused scrubs and frame steps sound a short piece of the mix at each new position.
    Q_PROPERTY(bool audioScrubbing READ audioScrubbing WRITE setAudioScrubbing NOTIFY audioScrubbingChanged FINAL)
    // Live playback counters for the diagnostics report and the preview overlay. Constant
    // because the block itself is owned here for the engine's lifetime; its contents change.
    Q_PROPERTY(PlaybackStats *stats READ stats CONSTANT FINAL)

public:
    explicit PlaybackEngine(QObject *parent = nullptr);
    ~PlaybackEngine() override;

    void setProject(drift::Project *project);
    // The project the engine already points at was edited in place. setProject(sameProject) was
    // the only way to say so, and it round-tripped through AudioMixer::setProject (a no-op for an
    // unchanged pointer) and invalidated the compositor snapshot twice. Coalesces every edit
    // delivered in one event-loop turn into a single composite request.
    void notifyProjectEdited();
    // Preview-only bypass of catalog effects on the given clips. See CompositorService.
    void setPreviewPatch(std::function<void(drift::Project &)> patch);
    void setPreviewEffectBypass(const QSet<QString> &clipIds, const QSet<QString> &catalogIds);
    // Publishes the committed bake index of the open project (null index: no bakes). Redraws the
    // current frame. Exporters take the same pool through bakeReaderPool().
    void setBakeIndex(const QString &path, std::shared_ptr<const drift::BakeIndex> index);
    std::shared_ptr<drift::BakeReaderPool> bakeReaderPool() const { return m_bakePool; }
    QString currentFrameBakeId() const;
    // Reference-counted: the preview reads a small copy of each frame back while any scope is open.
    void acquireScopes();
    void releaseScopes();
    void setPlayheadUs(drift::TimeUs us);
    // A scrub gesture is under way: seeks in between show approximate frames (see
    // RenderOptions::approximateSeek), and the exact one is drawn when the finger rests or the
    // gesture ends.
    void beginScrub();
    void endScrub();
    bool isScrubbing() const { return m_scrubbing; }
    // Sounds the mix at the paused playhead once, when audioScrubbing is on. Seeks inside a scrub
    // gesture do this themselves; this is for a frame step, which is not a gesture.
    void scrubAudio();
    // setPlayheadUs without the composite, for a caller whose edit already schedules one.
    void resyncAudioAt(drift::TimeUs us);
    drift::TimeUs playheadUs() const { return m_playheadUs; }
    // Follows one clip's sound while it plays; read it at playheadUs(), the moment being heard.
    drift::AudioSpectrumTap &spectrumTap() const { return m_mixer.spectrumTap(); }

    void setLoopWorkArea(bool enabled) { m_loopWorkArea = enabled; }
    bool loopWorkArea() const { return m_loopWorkArea; }

    // Loops playback inside [startUs, endUs) and beats the work-area loop while set.
    void setPreviewRange(drift::TimeUs startUs, drift::TimeUs endUs)
    {
        m_previewRangeStartUs = startUs;
        m_previewRangeEndUs = endUs;
    }
    void clearPreviewRange() { m_previewRangeStartUs = m_previewRangeEndUs = 0; }
    bool hasPreviewRange() const { return m_previewRangeEndUs > m_previewRangeStartUs; }
    drift::TimeUs previewRangeStartUs() const { return m_previewRangeStartUs; }
    drift::TimeUs previewRangeEndUs() const { return m_previewRangeEndUs; }

    void setVoiceoverRecording(bool rec) { m_voiceoverRecording = rec; }
    bool isVoiceoverRecording() const { return m_voiceoverRecording; }

    int previewTextureId() const;
    QSize previewTextureSize() const;
    // Readback fallback for Android drivers that refuse to share the GL context with the scene
    // graph (see GpuFrameTexture). Null whenever the texture path above is usable.
    QImage previewImage() const;
    bool hasFrame() const;
    // The frame last published for a stream. previewTextureId/Size/Image above are the Camera's.
    GpuFrameTexture previewFrame(PreviewStream stream) const;
    bool gpuCompositorReady() const { return m_gpuStatusId == QStringLiteral("ready"); }
    // "unknown" until the first probe runs, so the UI can hold off rather than
    // flash a failure during startup.
    QString gpuCompositorStatus() const { return m_gpuStatusId; }
    QString gpuCompositorDetail() const { return m_gpuStatusDetail; }
    bool isPlaying() const { return m_playing; }
    QString previewQuality() const;
    void setPreviewQuality(const QString &quality);
    // Timeline seconds covered per real second. Audio keeps its pitch at every rate; see fillAudio.
    // Only the values the preview offers are accepted, so a typo in QML cannot put the transport
    // somewhere the stretcher has never been tested.
    double playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(double rate);
    // Move one entry along the offered rates, clamped at both ends. Keeping the walk in here
    // rather than handing the list out means a held-down key cannot wrap 4x round to 0.25x,
    // and callers never have to know which rates exist.
    Q_INVOKABLE void stepPlaybackRate(int direction);
    // Preview video decode: "auto" (default, per-clip heuristic), "software", or
    // "hw:<backend>" naming one of decodeModes(). Auto keeps cheap clips on the CPU and
    // uses the GPU for 4K / heavy bitrates; the other two force that path for every
    // clip. A backend this machine does not have resolves back to "auto".
    QString decodeMode() const;
    void setDecodeMode(const QString &mode);
    // Picker model, hardware entries only for backends that open here. A property rather than a plain call because the verdict
    // needs the GL context, which may come up after the picker is built.
    QList<drift::DecodeModeOption> decodeModes() const;
    // Preview proxies (ReverseProxyCache preview entries). proxySize is the proxy's short side:
    // 360, 540, 720 or 1080. Proxies built at another size stop matching until rebuilt.
    bool useProxies() const;
    void setUseProxies(bool use);
    int proxySize() const;
    void setProxySize(int shortSide);
    bool audioScrubbing() const { return m_audioScrubbing.load(std::memory_order_relaxed); }
    void setAudioScrubbing(bool enabled);

    PlaybackStats *stats() { return &m_stats; }
    const PlaybackStats *stats() const { return &m_stats; }
    // Refresh rate of the screen the preview is on, 0 when no window has reported one.
    double displayRefreshRate() const { return m_refreshRate; }

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void refreshFrame();
    // `stream` is a PreviewStream. The two-argument form sizes the Camera stream.
    Q_INVOKABLE void setPreviewRenderSize(int width, int height) { setPreviewRenderSize(0, width, height); }
    Q_INVOKABLE void setPreviewRenderSize(int stream, int width, int height);
    // The Camera stream is always on. The Editor stream only renders while a 3D viewport shows
    // it, so it costs nothing otherwise.
    Q_INVOKABLE void setStreamEnabled(int stream, bool enabled);
    bool streamEnabled(PreviewStream stream) const { return m_streams[int(stream)].enabled; }
    // Restart the composite tick from the current project fps and rate. Playback
    // samples `m_project` live, but the QTimer interval is snapped at play().
    void syncDisplayCadence();

    // Called once per rendered frame from the GUI thread (QQuickWindow::afterAnimating),
    // and once per buffer swap from the render thread (frameSwapped, queued). Together
    // these phase-lock the preview to the display instead of to a free-running timer.
    void onDisplayTick();
    void onFrameSwapped();
    // Hz of the screen the preview window is on. 0 when there is no window — a headless
    // test, or before the item enters a scene — which falls the engine back to the timer.
    void setDisplayRefreshRate(double hz);

    // The inline text editor's caret, selection and preedit; an empty clipId clears it. The edited
    // clip's text itself reaches the compositor through the project like any edit; a caller that is
    // about to notifyProjectEdited() anyway passes refresh = false to render once.
    // The preview's current render scale (canvas px per project px), for layouts that must match it.
    double previewRenderScale() const { return playbackRenderOptions().previewScale; }
    void setTextEditDecor(const FrameCompositor::RenderOptions::TextEditDecor &decor, bool refresh = true);
    // The preview's mask view of one clip; an Off mode clears it.
    void setMaskView(const FrameCompositor::RenderOptions::MaskView &view);
    // The free viewpoint a stream renders from; inactive renders the camera's picture.
    void setStreamEditorView(PreviewStream stream, const FrameCompositor::RenderOptions::EditorView &view);
    // The panel's size in device px, as the preview last reported it.
    QSize previewRenderSize(PreviewStream stream = PreviewStream::Camera) const
    {
        const Stream &s = m_streams[int(stream)];
        return QSize(s.renderWidth, s.renderHeight);
    }

    // Empty id follows the system default. Applied to the sink immediately.
    void setAudioDeviceId(const QByteArray &id);

    QPair<float, float> trackAudioLevels(int trackIndex) const;
    QPair<float, float> masterAudioLevels() const;
    QList<float> takeMeterPeaks(const QList<int> &trackIndexes) const;
    void setMasterVolume(double vol);
    double masterVolume() const;
    void setMasterMuted(bool muted);
    bool masterMuted() const;

signals:
    // Playback cannot produce sound; carries a message meant for the user.
    void audioError(const QString &message);
    // A reader hit a driver failure and went sticky-software. `backendName` is the
    // backend the user pinned, empty when Auto chose it.
    void hardwareDecodeFellBack(const QString &backendName);
    // A pinned hardware backend is decoding, but its frames are reaching OpenGL through system
    // memory rather than staying on the GPU. `note` explains why in the user's terms when the
    // two GPUs could be named; `reason` is the importer's own words, for the debug report.
    void zeroCopyUnavailable(const QString &note, const QString &reason);
    // The GPU compositor will not come up on this machine. Fires once per session;
    // `statusId` is drift::gl::statusId(), `detail` the raw GL version and renderer.
    void gpuCompositorUnavailable(const QString &statusId, const QString &detail);

    void gpuCompositorStatusChanged();
    // The Camera stream's frame changed.
    void currentFrameChanged();
    // Any stream's frame changed; `stream` is a PreviewStream.
    void streamFrameChanged(int stream);
    void scopeFrame(const QImage &image);
    void playingChanged();
    void previewQualityChanged();
    void playbackRateChanged();
    void decodeModeChanged();
    void decodeModesChanged();
    void useProxiesChanged();
    void proxySizeChanged();
    void audioScrubbingChanged();
    void playheadUsChanged(quint64 us);

private:
    int fillAudio(float *buffer, int sampleCount);
    void ensureAudioSink();
    bool canScrubAudio() const;
    void startScrubSink();
    void onAudioSinkRebuilt();
    // Reads the clock and publishes the playhead when it has crossed into a new project frame.
    void advancePlayhead();
    void emitPlayhead();
    // Hands the mixer the compositor's current project snapshot, so the audio thread never reads
    // the live project the GUI thread is editing.
    void pushAudioSnapshot();

public:
    // The immutable copy the compositor is reading (made now if an edit invalidated it), for other
    // readers off the GUI thread. Null when `project` is not the one being played.
    std::shared_ptr<const drift::Project> projectSnapshot(const drift::Project *project);

private:
    void onCompositeTick();
    // Pick the frame that should be on screen at the next swap and ask for it, unless it is
    // the one already requested.
    void requestFrameForPresentation();
    // Interval between refreshes, or 0 when the refresh rate is unknown.
    qint64 refreshIntervalNs() const;
    void onFrameReady(int stream, const GpuFrameTexture &frame);
    // Asks for `timeUs` on every enabled stream.
    void requestStreams(drift::TimeUs timeUs);
    void checkEndOfTimeline(drift::TimeUs timeUs);
    void checkHardwareFallback();
    void checkZeroCopyFallback();
    void probeGpuCompositor();
    bool isAutoQuality() const { return m_previewQuality == QStringLiteral("auto"); }
    bool shouldLoopWorkArea(drift::TimeUs *loopInOut, drift::TimeUs *loopOutOut) const;
    drift::TimeUs frameStepUs() const;
    FrameCompositor::RenderOptions playbackRenderOptions(PreviewStream stream = PreviewStream::Camera) const;

    drift::Project *m_project = nullptr;
    PlaybackClock m_clock;
    CompositorService m_compositor;
    PlaybackStats m_stats;
    AudioMixer m_mixer;
    std::unique_ptr<AudioOutputChannel> m_audio;
    QTimer m_compositeTimer;
    QTimer m_editRefreshTimer;
    QTimer m_scrubSettleTimer;
    bool m_scrubbing = false;
    int m_scrubSeeks = 0;
    QTimer m_gpuProbeTimer;
    int m_gpuProbeAttempts = 0;
    bool m_gpuUnavailableNotified = false;
    QString m_gpuStatusId = QStringLiteral("unknown");
    QString m_gpuStatusDetail;
    struct Stream
    {
        bool enabled = false;
        GpuFrameTexture frame;
        FrameCompositor::RenderOptions::EditorView editorView;
        int renderWidth = 0;
        int renderHeight = 0;
    };
    std::shared_ptr<drift::BakeReaderPool> m_bakePool;
    Stream m_streams[kPreviewStreamCount];
    mutable QMutex m_frameMutex;
    int m_scopeConsumers = 0;
    QElapsedTimer m_scopeTimer;
    drift::TimeUs m_playheadUs = 0;
    std::atomic<bool> m_playing = false;
    // Auto, not full. Auto is full quality plus the adaptive ratchet in CompositorService,
    // which walks the preview scale down while composites overrun their frame budget and
    // back up once they stop. Defaulting to full meant that ratchet never ran unless the user
    // found the setting, so a machine that could not keep up simply stuttered instead of
    // degrading. A saved preference still wins; only fresh installs move.
    QString m_previewQuality = QStringLiteral("auto");
    QString m_decodeMode = QStringLiteral("auto");
    // Baseline for ClipReader's process-wide fallback counter, so the notice fires on
    // a new fallback rather than on every frame after the first one.
    quint64 m_hwFallbackCount = 0;
    // One zero-copy notice per decode-mode choice: the upload path is sampled per composited
    // frame, and every frame after the first would say the same thing.
    bool m_zeroCopyWarned = false;
    // Not persisted, unlike quality: a session left at 4x would otherwise come back at 4x
    // with nothing to explain why playback runs away.
    double m_playbackRate = 1.0;
    // Global retiming for non-1x rates. Touched only from the audio thread; the GUI thread asks for
    // a restart by bumping the generation below rather than reaching into its state.
    drift::ClipAudioRetimer m_rateRetimer;
    std::atomic<quint64> m_audioStreamGeneration{1};
    std::atomic<bool> m_audioScrubbing{false};
    AudioScrubGrain m_scrubGrain;
    // The sink was already asked to run for scrubbing. A frame step does not ask again: on a machine
    // with no audio device each ask is a failed open and an error message.
    bool m_scrubSinkStarted = false;
    // A grain moved the mixer's and the decoders' stream positions since the last playback. Audio
    // thread only.
    bool m_grainMixed = false;
    FrameCompositor::RenderOptions::TextEditDecor m_textEditDecor;
    FrameCompositor::RenderOptions::MaskView m_maskView;
    // Display cadence. The refresh rate comes from the window's screen and is 0 until one
    // exists; m_lastDisplayTickNs is what tells the watchdog timer whether the display is
    // still producing frames, and m_lastRequestedFrameUs quantises requests onto the
    // project's frame grid so each source frame is asked for exactly once.
    double m_refreshRate = 0.0;
    qint64 m_lastDisplayTickNs = 0;
    drift::TimeUs m_lastRequestedFrameUs = -1;
    drift::TimeUs m_lastEmittedFrameUs = -1;
    // The snapshot the mixer is reading, and the one before it. Holding the previous one until the
    // next swap means the audio thread's own reference is never the last, so a whole project is
    // never freed inside an audio callback.
    std::shared_ptr<const drift::Project> m_audioSnapshot;
    std::shared_ptr<const drift::Project> m_retiredAudioSnapshot;
    // The rate the sink negotiated, which is what the mixer renders at and what the clock counts
    // samples in — not necessarily the project's rate, since the device has the final say.
    int m_sampleRate = 48000;
    bool m_loopWorkArea = false;
    drift::TimeUs m_previewRangeStartUs = 0;
    drift::TimeUs m_previewRangeEndUs = 0;
    bool m_voiceoverRecording = false;
    // processedUSecs() is cumulative from QAudioSink::start(), not from the last clock reset.
    // This is where the current stream's first sample sits in the sink's output, captured on the
    // first fill of each stream generation. Audio thread only.
    qint64 m_sinkPlayedUsOffset = 0;
    quint64 m_anchoredGeneration = 0;
};
