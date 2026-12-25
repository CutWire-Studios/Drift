#pragma once

#include "core/base/Time.h"
#include "playback/PlaybackClock.h"
#include "playback/preview/PreviewMediaFrame.h"

#include <QMutex>
#include <QString>
#include <QThread>
#include <QWaitCondition>

#include <atomic>
#include <memory>
#include <vector>

struct AVFrame;

// Demuxes and decodes one local media file on its own thread: picture into reusable RGBX frames,
// sound into the interleaved stereo float ring an AudioOutputChannel pulls from. It exists for
// the short previews that run while the user edits (marketplace, stock thumbnails, A/B takes), so
// it owns its demuxer and decoders instead of borrowing ClipReaderPool's, which the timeline uses.
//
// The picture is shown against a clock: the audio sink's played position when the file has sound
// and sound is wanted, otherwise the wall clock. Everything is driven by commands from the GUI
// thread and answered by queued signals, each tagged with the token of the open() it belongs to.
class PreviewMediaEngine : public QThread
{
    Q_OBJECT

public:
    explicit PreviewMediaEngine(QObject *parent = nullptr);
    ~PreviewMediaEngine() override;

    // Opens `path` and parks on its first picture. An empty path closes the current file.
    void open(const QString &path, quint64 token);
    // Playing starts from the current position; pausing keeps it. Safe before open() completes.
    void setPlaying(bool playing);
    // Valid in any state; while not playing it also shows the picture at `us`.
    void seek(drift::TimeUs us);
    // Whether sound drives the clock. Read when playback starts.
    void setUseAudio(bool use);
    // Plays through this many times; -1 for ever.
    void setLoops(int loops);
    // What the sink negotiated: the rate the ring has to be filled at.
    void setOutputRate(int rate);
    int outputRate() const { return m_outRate.load(std::memory_order_acquire); }
    // The sink failed, so the clock must not wait for it.
    void setAudioFailed();

    drift::TimeUs positionUs() const;
    // The newest picture, or null.
    PreviewMediaFramePtr takeFrame();
    // Audio thread. Fills `frames` of interleaved stereo float, with silence when nothing is due.
    // `processedUs` and `deliveredUs` are the sink's played and handed-over time, which anchor the
    // clock to what is actually audible.
    void pullAudio(float *dst, int frames, qint64 processedUs, qint64 deliveredUs);

signals:
    void opened(quint64 token, qint64 durationUs, bool hasVideo, bool hasAudio);
    void frameReady(quint64 token);
    // The ring and the first picture are ready and the clock is running. `usesAudio` says the
    // caller has to start the sink.
    void primed(quint64 token, bool usesAudio);
    void ended(quint64 token);
    void failed(quint64 token, const QString &message);

protected:
    void run() override;

private:
    struct Media;
    enum class Phase { Idle, Priming, Playing };

    // Interleaved stereo float between the decode thread and the audio callback.
    class AudioRing
    {
    public:
        void reset(int capacityFrames);
        void clear();
        int size() const;
        int capacity() const { return m_capacity; }
        int push(const float *src, int frames);
        int pop(float *dst, int frames);

    private:
        mutable QMutex m_mutex;
        std::vector<float> m_data;
        int m_capacity = 0;
        int m_read = 0;
        int m_count = 0;
    };

    // Worker thread from here down, except where noted.
    void openMedia(const QString &path, quint64 token);
    void closeMedia();
    void doSeek(drift::TimeUs us);
    void flushPipeline();
    void beginPriming();
    void startClock();
    void stopPlaying();
    void handleEnd();
    // Returns how long to sleep before the next step, in ms; -1 to sleep until a command arrives.
    int step();
    int stepPriming();
    int stepPlaying();
    bool readMore();
    void decodeVideo(bool flush);
    void decodeAudio(bool flush);
    void onVideoFrame(AVFrame *frame);
    void onAudioFrame(AVFrame *frame);
    void drainResampler();
    void flushDecoders();
    std::shared_ptr<PreviewMediaFrame> convert(AVFrame *frame, drift::TimeUs ptsUs);
    std::shared_ptr<PreviewMediaFrame> acquireFrame(int width, int height);
    void presentDue(drift::TimeUs now);
    void showFirstFrame();
    void publish(const PreviewMediaFramePtr &frame);
    drift::TimeUs clockUs() const;
    bool wantsAudio() const;

    // Command state, guarded by m_mutex.
    QMutex m_mutex;
    QWaitCondition m_cond;
    bool m_quit = false;
    bool m_openPending = false;
    QString m_openPath;
    quint64 m_openToken = 0;
    bool m_seekPending = false;
    drift::TimeUs m_seekUs = 0;
    bool m_wantPlay = false;
    bool m_poked = false;

    std::atomic<bool> m_useAudio{true};
    std::atomic<bool> m_audioFailed{false};
    std::atomic<int> m_loops{1};
    std::atomic<int> m_outRate{48000};

    // Shared with the GUI and audio threads.
    std::atomic<drift::TimeUs> m_posUs{0};
    std::atomic<bool> m_clockRunning{false};
    std::atomic<bool> m_audioClock{false};
    std::atomic<qint64> m_wallStartNs{0};
    std::atomic<drift::TimeUs> m_wallStartUs{0};
    std::atomic<bool> m_live{false};
    std::atomic<bool> m_rebase{false};
    qint64 m_playedBaseUs = 0; // audio thread only
    PlaybackClock m_clock;
    AudioRing m_ring;
    mutable QMutex m_frameMutex;
    PreviewMediaFramePtr m_latest;
    std::atomic<bool> m_frameNotified{false};

    // Worker only.
    std::unique_ptr<Media> m_media;
    Phase m_phase = Phase::Idle;
    bool m_playing = false;
    int m_loopsLeft = 1;
    quint64 m_token = 0;
};
