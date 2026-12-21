#include "playback/preview/PreviewMediaEngine.h"

#include "engine/decode/SwsColorRange.h"
#include "engine/media/FfmpegPtr.h"

#include <QDebug>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/mathematics.h>
}

namespace {

// Previews are drawn small; decoding to this box keeps the frame pool a few MB however large the
// source is.
constexpr int kMaxWidth = 960;
constexpr int kMaxHeight = 540;
constexpr int kMaxPendingFrames = 5;
constexpr int kMaxPooledFrames = 12;
// How much sound is queued ahead of the clock. Capacity leaves room for what one packet decodes
// to past the hold level, and priming may fill further because the clock is not draining yet.
constexpr double kRingCapacitySeconds = 1.5;
constexpr double kRingHoldPlayingSeconds = 0.5;
constexpr double kRingHoldPrimingSeconds = 1.2;
constexpr double kPrimeSeconds = 0.15;
constexpr drift::TimeUs kLateDropUs = 150'000;
constexpr drift::TimeUs kDefaultFrameUs = 33'333;
constexpr int kMaxReadsPerStep = 64;
constexpr int kIdleWaitMs = 8;

QString avError(int rc)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(rc, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

drift::TimeUs rescaleUs(int64_t value, AVRational timeBase)
{
    return av_rescale_q(value, timeBase, AVRational{1, 1'000'000});
}

} // namespace

struct PreviewMediaEngine::Media
{
    QString path;
    quint64 token = 0;
    drift::AvFormatInputPtr fmt;
    drift::AvCodecContextPtr vctx;
    drift::AvCodecContextPtr actx;
    int vIdx = -1;
    int aIdx = -1;
    AVRational vTb{1, 1};
    AVRational aTb{1, 1};
    drift::TimeUs startUs = 0;
    drift::TimeUs durationUs = 0;
    drift::SwsContextPtr sws;
    drift::SwrContextPtr swr;
    drift::AvPacketPtr pkt;
    drift::AvFramePtr frame;
    drift::AvFramePtr lastBefore;
    std::deque<PreviewMediaFramePtr> pending;
    std::vector<std::shared_ptr<PreviewMediaFrame>> pool;
    std::vector<float> scratch;

    bool held = false;
    bool eof = false;
    // After a seek: pictures before `target` are decoded but not converted (only the last one is
    // kept, as the frame shown at the target), and the first audio frame is trimmed to it.
    drift::TimeUs target = 0;
    bool videoDiscarding = false;
    bool audioAligned = true;
    qint64 audioSkip = 0;
    int swrRate = 0;
    drift::TimeUs lastVideoPtsUs = 0;
    drift::TimeUs audioNextUs = 0;
    drift::TimeUs mediaEndUs = 0;
};

void PreviewMediaEngine::AudioRing::reset(int capacityFrames)
{
    QMutexLocker lock(&m_mutex);
    m_capacity = capacityFrames;
    m_data.assign(static_cast<size_t>(capacityFrames) * 2, 0.0f);
    m_read = 0;
    m_count = 0;
}

void PreviewMediaEngine::AudioRing::clear()
{
    QMutexLocker lock(&m_mutex);
    m_read = 0;
    m_count = 0;
}

int PreviewMediaEngine::AudioRing::size() const
{
    QMutexLocker lock(&m_mutex);
    return m_count;
}

int PreviewMediaEngine::AudioRing::push(const float *src, int frames)
{
    QMutexLocker lock(&m_mutex);
    const int n = std::min(frames, m_capacity - m_count);
    int write = (m_read + m_count) % std::max(1, m_capacity);
    for (int done = 0; done < n;) {
        const int run = std::min(n - done, m_capacity - write);
        if (src)
            std::memcpy(&m_data[static_cast<size_t>(write) * 2], src + static_cast<size_t>(done) * 2,
                        static_cast<size_t>(run) * 2 * sizeof(float));
        else
            std::memset(&m_data[static_cast<size_t>(write) * 2], 0, static_cast<size_t>(run) * 2 * sizeof(float));
        done += run;
        write = (write + run) % m_capacity;
    }
    m_count += n;
    return n;
}

int PreviewMediaEngine::AudioRing::pop(float *dst, int frames)
{
    QMutexLocker lock(&m_mutex);
    const int n = std::min(frames, m_count);
    for (int done = 0; done < n;) {
        const int run = std::min(n - done, m_capacity - m_read);
        std::memcpy(dst + static_cast<size_t>(done) * 2, &m_data[static_cast<size_t>(m_read) * 2],
                    static_cast<size_t>(run) * 2 * sizeof(float));
        done += run;
        m_read = (m_read + run) % m_capacity;
    }
    m_count -= n;
    return n;
}

PreviewMediaEngine::PreviewMediaEngine(QObject *parent)
    : QThread(parent)
{
    setObjectName(QStringLiteral("PreviewMedia"));
    m_ring.reset(static_cast<int>(48000 * kRingCapacitySeconds));
    start();
}

PreviewMediaEngine::~PreviewMediaEngine()
{
    {
        QMutexLocker lock(&m_mutex);
        m_quit = true;
    }
    m_cond.wakeAll();
    wait();
}

void PreviewMediaEngine::open(const QString &path, quint64 token)
{
    {
        QMutexLocker lock(&m_mutex);
        m_openPending = true;
        m_openPath = path;
        m_openToken = token;
        // A seek aimed at the previous file means nothing to this one.
        m_seekPending = false;
    }
    m_cond.wakeAll();
}

void PreviewMediaEngine::setPlaying(bool playing)
{
    {
        QMutexLocker lock(&m_mutex);
        m_wantPlay = playing;
    }
    m_cond.wakeAll();
}

void PreviewMediaEngine::seek(drift::TimeUs us)
{
    {
        QMutexLocker lock(&m_mutex);
        m_seekPending = true;
        m_seekUs = us;
    }
    m_cond.wakeAll();
}

void PreviewMediaEngine::setUseAudio(bool use)
{
    m_useAudio.store(use, std::memory_order_release);
}

void PreviewMediaEngine::setLoops(int loops)
{
    m_loops.store(loops, std::memory_order_release);
}

void PreviewMediaEngine::setOutputRate(int rate)
{
    m_outRate.store(std::max(8000, rate), std::memory_order_release);
}

void PreviewMediaEngine::setAudioFailed()
{
    m_audioFailed.store(true, std::memory_order_release);
    {
        QMutexLocker lock(&m_mutex);
        m_poked = true;
    }
    m_cond.wakeAll();
}

drift::TimeUs PreviewMediaEngine::positionUs() const
{
    return m_clockRunning.load(std::memory_order_acquire) ? clockUs() : m_posUs.load(std::memory_order_acquire);
}

PreviewMediaFramePtr PreviewMediaEngine::takeFrame()
{
    m_frameNotified.store(false, std::memory_order_release);
    QMutexLocker lock(&m_frameMutex);
    return m_latest;
}

void PreviewMediaEngine::pullAudio(float *dst, int frames, qint64 processedUs, qint64 deliveredUs)
{
    int got = 0;
    if (m_live.load(std::memory_order_acquire)) {
        // What the sink had already taken before this buffer is the silence that ran while the
        // ring filled; only time past it counts as the clip playing.
        if (m_rebase.exchange(false, std::memory_order_acq_rel))
            m_playedBaseUs = deliveredUs;
        got = m_ring.pop(dst, frames);
        m_clock.onAudioSamplesRendered(frames);
        m_clock.syncPlaybackUs(std::max<qint64>(0, processedUs - m_playedBaseUs));
    }
    if (got < frames)
        std::memset(dst + static_cast<size_t>(got) * 2, 0, static_cast<size_t>(frames - got) * 2 * sizeof(float));
}

drift::TimeUs PreviewMediaEngine::clockUs() const
{
    if (m_audioClock.load(std::memory_order_acquire))
        return m_clock.currentTimeUs();
    const qint64 elapsedNs = PlaybackClock::nowNs() - m_wallStartNs.load(std::memory_order_acquire);
    return m_wallStartUs.load(std::memory_order_acquire) + elapsedNs / 1000;
}

bool PreviewMediaEngine::wantsAudio() const
{
    return m_media && m_media->aIdx >= 0 && m_useAudio.load(std::memory_order_acquire)
           && !m_audioFailed.load(std::memory_order_acquire);
}

void PreviewMediaEngine::publish(const PreviewMediaFramePtr &frame)
{
    {
        QMutexLocker lock(&m_frameMutex);
        m_latest = frame;
    }
    if (!m_frameNotified.exchange(true, std::memory_order_acq_rel))
        emit frameReady(m_token);
}

void PreviewMediaEngine::run()
{
    for (;;) {
        const int waitMs = m_media ? step() : -1;

        bool open = false;
        bool seek = false;
        bool want = false;
        QString path;
        quint64 token = 0;
        drift::TimeUs seekUs = 0;
        {
            QMutexLocker lock(&m_mutex);
            if (!m_quit && !m_openPending && !m_seekPending && !m_poked && m_wantPlay == m_playing
                && waitMs != 0) {
                m_cond.wait(&m_mutex, waitMs < 0 ? std::numeric_limits<unsigned long>::max()
                                                  : static_cast<unsigned long>(waitMs));
            }
            if (m_quit)
                break;
            open = m_openPending;
            seek = m_seekPending;
            want = m_wantPlay;
            path = m_openPath;
            token = m_openToken;
            seekUs = m_seekUs;
            m_openPending = false;
            m_seekPending = false;
            m_poked = false;
        }

        bool justOpened = false;
        if (open) {
            closeMedia();
            if (!path.isEmpty()) {
                openMedia(path, token);
                justOpened = m_media != nullptr;
            }
        }

        const bool wasPlaying = m_playing;
        m_playing = want;
        if (m_playing && !wasPlaying)
            m_loopsLeft = m_loops.load(std::memory_order_acquire);
        if (wasPlaying && !m_playing && m_media)
            stopPlaying();
        if (seek && m_media)
            doSeek(seekUs);
        else if (justOpened && !m_playing)
            doSeek(0);
        if (m_playing && m_media && m_phase == Phase::Idle)
            beginPriming();
    }
    closeMedia();
}

void PreviewMediaEngine::openMedia(const QString &path, quint64 token)
{
    m_token = token;
    auto media = std::make_unique<Media>();
    media->path = path;
    media->token = token;

    AVFormatContext *raw = nullptr;
    int rc = avformat_open_input(&raw, path.toUtf8().constData(), nullptr, nullptr);
    if (rc < 0) {
        emit failed(token, tr("Could not open the preview: %1").arg(avError(rc)));
        return;
    }
    media->fmt.reset(raw);
    rc = avformat_find_stream_info(raw, nullptr);
    if (rc < 0) {
        emit failed(token, tr("Could not read the preview: %1").arg(avError(rc)));
        return;
    }

    media->vIdx = av_find_best_stream(raw, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    // Cover art in an audio file is a video stream of one frame; the file is audio.
    if (media->vIdx >= 0 && (raw->streams[media->vIdx]->disposition & AV_DISPOSITION_ATTACHED_PIC))
        media->vIdx = -1;
    media->aIdx = av_find_best_stream(raw, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (media->vIdx < 0 && media->aIdx < 0) {
        emit failed(token, tr("The preview has no audio or video to play."));
        return;
    }

    auto openDecoder = [&](int idx, drift::AvCodecContextPtr &out, int threads) -> QString {
        AVStream *stream = raw->streams[idx];
        const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
        if (!codec)
            return tr("No decoder for %1.").arg(QString::fromUtf8(avcodec_get_name(stream->codecpar->codec_id)));
        out.reset(avcodec_alloc_context3(codec));
        if (!out)
            return tr("Out of memory.");
        int err = avcodec_parameters_to_context(out.get(), stream->codecpar);
        if (err < 0)
            return avError(err);
        out->pkt_timebase = stream->time_base;
        out->thread_count = threads;
        err = avcodec_open2(out.get(), codec, nullptr);
        return err < 0 ? tr("Could not start the decoder: %1").arg(avError(err)) : QString();
    };
    if (media->vIdx >= 0) {
        const QString err = openDecoder(media->vIdx, media->vctx, 2);
        if (!err.isEmpty()) {
            emit failed(token, err);
            return;
        }
        media->vTb = raw->streams[media->vIdx]->time_base;
    }
    if (media->aIdx >= 0) {
        const QString err = openDecoder(media->aIdx, media->actx, 1);
        if (!err.isEmpty()) {
            emit failed(token, err);
            return;
        }
        media->aTb = raw->streams[media->aIdx]->time_base;
    }

    for (unsigned i = 0; i < raw->nb_streams; ++i) {
        if (static_cast<int>(i) != media->vIdx && static_cast<int>(i) != media->aIdx)
            raw->streams[i]->discard = AVDISCARD_ALL;
    }

    media->startUs = raw->start_time != AV_NOPTS_VALUE ? raw->start_time : 0;
    media->durationUs = raw->duration > 0 ? raw->duration : 0;
    media->mediaEndUs = media->durationUs;
    media->pkt.reset(av_packet_alloc());
    media->frame.reset(av_frame_alloc());
    media->lastBefore.reset(av_frame_alloc());
    if (!media->pkt || !media->frame || !media->lastBefore) {
        emit failed(token, tr("Out of memory."));
        return;
    }

    m_media = std::move(media);
    m_posUs.store(0, std::memory_order_release);
    emit opened(token, m_media->durationUs, m_media->vIdx >= 0, m_media->aIdx >= 0);
}

void PreviewMediaEngine::closeMedia()
{
    m_live.store(false, std::memory_order_release);
    m_clockRunning.store(false, std::memory_order_release);
    m_audioClock.store(false, std::memory_order_release);
    m_phase = Phase::Idle;
    m_playing = false;
    m_ring.clear();
    m_media.reset();
    {
        QMutexLocker lock(&m_frameMutex);
        m_latest.reset();
    }
    m_posUs.store(0, std::memory_order_release);
}

void PreviewMediaEngine::flushPipeline()
{
    Media &m = *m_media;
    m_live.store(false, std::memory_order_release);
    m_clockRunning.store(false, std::memory_order_release);
    m_ring.clear();
    m.pending.clear();
    av_frame_unref(m.lastBefore.get());
    av_packet_unref(m.pkt.get());
    m.held = false;
    m.eof = false;
}

void PreviewMediaEngine::doSeek(drift::TimeUs us)
{
    Media &m = *m_media;
    us = std::max<drift::TimeUs>(0, us);
    if (m.durationUs > 0)
        us = std::min(us, m.durationUs);

    flushPipeline();
    const int rc = av_seek_frame(m.fmt.get(), -1, us + m.startUs, AVSEEK_FLAG_BACKWARD);
    if (rc < 0 && us > 0)
        qWarning("PreviewMedia: seek in %s failed: %s", qUtf8Printable(m.path), qUtf8Printable(avError(rc)));
    if (m.vctx)
        avcodec_flush_buffers(m.vctx.get());
    if (m.actx)
        avcodec_flush_buffers(m.actx.get());

    m.swr.reset();
    m.swrRate = m_outRate.load(std::memory_order_acquire);
    const int capacity = static_cast<int>(m.swrRate * kRingCapacitySeconds);
    if (m_ring.capacity() != capacity)
        m_ring.reset(capacity);

    m.target = us;
    m.videoDiscarding = m.vIdx >= 0;
    m.audioAligned = m.aIdx < 0;
    m.audioSkip = 0;
    m.audioNextUs = us;
    m_posUs.store(us, std::memory_order_release);

    if (m_playing) {
        m_phase = Phase::Priming;
        return;
    }
    m_phase = Phase::Idle;
    showFirstFrame();
}

void PreviewMediaEngine::beginPriming()
{
    doSeek(m_posUs.load(std::memory_order_acquire));
}

void PreviewMediaEngine::showFirstFrame()
{
    Media &m = *m_media;
    if (m.vIdx < 0)
        return;
    while (m.pending.empty() && !m.eof) {
        if (!readMore())
            break;
    }
    if (m.videoDiscarding && m.eof && m.lastBefore->data[0]) {
        if (auto frame = convert(m.lastBefore.get(), m.target))
            m.pending.push_back(frame);
        av_frame_unref(m.lastBefore.get());
        m.videoDiscarding = false;
    }
    if (!m.pending.empty())
        publish(m.pending.front());
    m.pending.clear();
    // What the search for that picture read ahead is no use to the next seek or play.
    flushPipeline();
}

void PreviewMediaEngine::startClock()
{
    Media &m = *m_media;
    const bool useAudio = wantsAudio();
    const drift::TimeUs start = m.target;
    if (useAudio) {
        m_clock.reset(start, m.swrRate);
        m_clock.start();
        m_audioClock.store(true, std::memory_order_release);
        m_rebase.store(true, std::memory_order_release);
        m_live.store(true, std::memory_order_release);
    } else {
        m_audioClock.store(false, std::memory_order_release);
        m_wallStartUs.store(start, std::memory_order_release);
        m_wallStartNs.store(PlaybackClock::nowNs(), std::memory_order_release);
    }
    m_clockRunning.store(true, std::memory_order_release);
    m_phase = Phase::Playing;
    emit primed(m.token, useAudio);
}

void PreviewMediaEngine::stopPlaying()
{
    Media &m = *m_media;
    drift::TimeUs pos = m_clockRunning.load(std::memory_order_acquire) ? clockUs()
                                                                        : m_posUs.load(std::memory_order_acquire);
    pos = std::max<drift::TimeUs>(0, pos);
    if (m.mediaEndUs > 0)
        pos = std::min(pos, m.mediaEndUs);
    m_posUs.store(pos, std::memory_order_release);
    m_live.store(false, std::memory_order_release);
    m_clockRunning.store(false, std::memory_order_release);
    m_audioClock.store(false, std::memory_order_release);
    m_ring.clear();
    m.pending.clear();
    m_phase = Phase::Idle;
}

void PreviewMediaEngine::handleEnd()
{
    Media &m = *m_media;
    if (m_loopsLeft != 1 && m.mediaEndUs > 0) {
        if (m_loopsLeft > 1)
            --m_loopsLeft;
        doSeek(0);
        return;
    }

    m_live.store(false, std::memory_order_release);
    m_clockRunning.store(false, std::memory_order_release);
    m_audioClock.store(false, std::memory_order_release);
    m_ring.clear();
    m.pending.clear();
    m_posUs.store(m.durationUs > 0 ? m.durationUs : m.mediaEndUs, std::memory_order_release);
    m_phase = Phase::Idle;
    m_playing = false;
    {
        QMutexLocker lock(&m_mutex);
        m_wantPlay = false;
    }
    emit ended(m.token);
}

int PreviewMediaEngine::step()
{
    switch (m_phase) {
    case Phase::Priming:
        return stepPriming();
    case Phase::Playing:
        return stepPlaying();
    case Phase::Idle:
        break;
    }
    return -1;
}

int PreviewMediaEngine::stepPriming()
{
    Media &m = *m_media;
    const int rate = m.swrRate;
    const auto ready = [&] {
        return (!wantsAudio() || m_ring.size() >= static_cast<int>(rate * kPrimeSeconds))
               && (m.vIdx < 0 || !m.pending.empty());
    };

    bool blocked = false;
    for (int i = 0; i < kMaxReadsPerStep && !ready(); ++i) {
        if (!readMore()) {
            blocked = !m.eof;
            break;
        }
    }
    // Blocked means a full ring is holding the packet the picture is waiting behind; playing
    // without the first picture beats waiting for it.
    if (ready() || m.eof || blocked)
        startClock();
    return 0;
}

int PreviewMediaEngine::stepPlaying()
{
    Media &m = *m_media;
    drift::TimeUs now = clockUs();

    if (m_audioClock.load(std::memory_order_acquire) && m_audioFailed.load(std::memory_order_acquire)) {
        m_wallStartUs.store(now, std::memory_order_release);
        m_wallStartNs.store(PlaybackClock::nowNs(), std::memory_order_release);
        m_audioClock.store(false, std::memory_order_release);
        m_live.store(false, std::memory_order_release);
        m_ring.clear();
    }

    presentDue(now);

    bool blocked = false;
    for (int i = 0; i < kMaxReadsPerStep; ++i) {
        if (!readMore()) {
            blocked = !m.eof;
            break;
        }
    }
    now = clockUs();
    presentDue(now);

    if (m.eof && m.pending.empty() && now >= m.mediaEndUs) {
        handleEnd();
        return 0;
    }

    const bool more = !m.eof && !blocked;
    if (more)
        return 0;
    int waitMs = kIdleWaitMs;
    if (!m.pending.empty())
        waitMs = static_cast<int>(std::clamp<drift::TimeUs>((m.pending.front()->ptsUs - now) / 1000, 1, kIdleWaitMs));
    return waitMs;
}

void PreviewMediaEngine::presentDue(drift::TimeUs now)
{
    Media &m = *m_media;
    while (!m.pending.empty()) {
        if (m.pending.front()->ptsUs > now + 5'000)
            break;
        // A later picture is also due: this one is late and is never shown.
        if (m.pending.size() > 1 && m.pending[1]->ptsUs <= now) {
            m.pending.pop_front();
            continue;
        }
        publish(m.pending.front());
        m.pending.pop_front();
    }
}

bool PreviewMediaEngine::readMore()
{
    Media &m = *m_media;
    if (m.eof)
        return false;

    if (!m.held) {
        const int rc = av_read_frame(m.fmt.get(), m.pkt.get());
        if (rc < 0) {
            if (rc != AVERROR_EOF)
                qWarning("PreviewMedia: read from %s failed: %s", qUtf8Printable(m.path), qUtf8Printable(avError(rc)));
            m.eof = true;
            flushDecoders();
            return false;
        }
        m.held = true;
    }

    AVPacket *pkt = m.pkt.get();
    if (pkt->stream_index == m.aIdx) {
        // Sound is only wanted once playback is under way (a paused seek only needs the picture),
        // and only if something will play it; otherwise the full ring would stall the demuxer.
        if (m_phase != Phase::Idle && wantsAudio()) {
            const double hold = m_phase == Phase::Playing ? kRingHoldPlayingSeconds : kRingHoldPrimingSeconds;
            if (m_ring.size() >= static_cast<int>(m.swrRate * hold))
                return false;
            decodeAudio(false);
        }
    } else if (pkt->stream_index == m.vIdx) {
        if (!m.videoDiscarding && static_cast<int>(m.pending.size()) >= kMaxPendingFrames)
            return false;
        decodeVideo(false);
    }
    av_packet_unref(pkt);
    m.held = false;
    return true;
}

void PreviewMediaEngine::flushDecoders()
{
    Media &m = *m_media;
    if (m.vctx)
        decodeVideo(true);
    if (m.actx && m_phase != Phase::Idle) {
        decodeAudio(true);
        drainResampler();
    }
    if (m.videoDiscarding && m.lastBefore->data[0]) {
        if (auto frame = convert(m.lastBefore.get(), m.target))
            m.pending.push_back(frame);
        av_frame_unref(m.lastBefore.get());
        m.videoDiscarding = false;
    }
}

void PreviewMediaEngine::decodeVideo(bool flush)
{
    Media &m = *m_media;
    int rc = avcodec_send_packet(m.vctx.get(), flush ? nullptr : m.pkt.get());
    if (rc < 0 && rc != AVERROR_EOF) {
        qWarning("PreviewMedia: video decode failed: %s", qUtf8Printable(avError(rc)));
        return;
    }
    while (avcodec_receive_frame(m.vctx.get(), m.frame.get()) >= 0)
        onVideoFrame(m.frame.get());
}

void PreviewMediaEngine::onVideoFrame(AVFrame *frame)
{
    Media &m = *m_media;
    const int64_t pts = frame->best_effort_timestamp;
    const drift::TimeUs ptsUs =
        pts == AV_NOPTS_VALUE ? m.lastVideoPtsUs + kDefaultFrameUs : rescaleUs(pts, m.vTb) - m.startUs;
    drift::TimeUs durUs = kDefaultFrameUs;
    if (frame->duration > 0)
        durUs = rescaleUs(frame->duration, m.vTb);
    else if (m.vctx->framerate.num > 0 && m.vctx->framerate.den > 0)
        durUs = av_rescale_q(1, AVRational{m.vctx->framerate.den, m.vctx->framerate.num}, AVRational{1, 1'000'000});
    m.lastVideoPtsUs = ptsUs;
    m.mediaEndUs = std::max(m.mediaEndUs, ptsUs + durUs);

    if (m.videoDiscarding) {
        // The picture on screen at the target is the last one at or before it.
        if (ptsUs <= m.target) {
            av_frame_unref(m.lastBefore.get());
            av_frame_move_ref(m.lastBefore.get(), frame);
            return;
        }
        if (m.lastBefore->data[0]) {
            if (auto shown = convert(m.lastBefore.get(), m.target))
                m.pending.push_back(shown);
            av_frame_unref(m.lastBefore.get());
        }
        m.videoDiscarding = false;
    }

    if (m_phase == Phase::Playing && ptsUs + kLateDropUs < clockUs())
        return;
    if (auto converted = convert(frame, ptsUs))
        m.pending.push_back(converted);
}

std::shared_ptr<PreviewMediaFrame> PreviewMediaEngine::acquireFrame(int width, int height)
{
    Media &m = *m_media;
    for (auto &f : m.pool) {
        if (f.use_count() == 1 && f->image.width() == width && f->image.height() == height)
            return f;
    }
    // A picture size that no longer applies would otherwise sit in the pool for good.
    std::erase_if(m.pool, [](const auto &f) { return f.use_count() == 1; });

    auto frame = std::make_shared<PreviewMediaFrame>();
    frame->image = QImage(width, height, QImage::Format_RGBX8888);
    if (frame->image.isNull())
        return nullptr;
    if (static_cast<int>(m.pool.size()) < kMaxPooledFrames)
        m.pool.push_back(frame);
    return frame;
}

std::shared_ptr<PreviewMediaFrame> PreviewMediaEngine::convert(AVFrame *frame, drift::TimeUs ptsUs)
{
    Media &m = *m_media;
    if (frame->width <= 0 || frame->height <= 0)
        return nullptr;

    const double scale = std::min({1.0, double(kMaxWidth) / frame->width, double(kMaxHeight) / frame->height});
    const int width = std::max(1, static_cast<int>(std::lround(frame->width * scale)));
    const int height = std::max(1, static_cast<int>(std::lround(frame->height * scale)));

    m.sws.reset(sws_getCachedContext(m.sws.release(), frame->width, frame->height,
                                     drift::swsSourceFormat(static_cast<AVPixelFormat>(frame->format)), width,
                                     height, AV_PIX_FMT_RGB0, SWS_BILINEAR, nullptr, nullptr, nullptr));
    if (!m.sws) {
        qWarning("PreviewMedia: cannot convert pixel format %d", frame->format);
        return nullptr;
    }
    drift::configureSwsRange(m.sws.get(), frame, 1);

    auto out = acquireFrame(width, height);
    if (!out)
        return nullptr;
    uint8_t *dst[4] = {out->image.bits(), nullptr, nullptr, nullptr};
    const int dstStride[4] = {static_cast<int>(out->image.bytesPerLine()), 0, 0, 0};
    sws_scale(m.sws.get(), frame->data, frame->linesize, 0, frame->height, dst, dstStride);
    out->ptsUs = ptsUs;
    return out;
}

void PreviewMediaEngine::decodeAudio(bool flush)
{
    Media &m = *m_media;
    const int rc = avcodec_send_packet(m.actx.get(), flush ? nullptr : m.pkt.get());
    if (rc < 0 && rc != AVERROR_EOF) {
        qWarning("PreviewMedia: audio decode failed: %s", qUtf8Printable(avError(rc)));
        return;
    }
    while (avcodec_receive_frame(m.actx.get(), m.frame.get()) >= 0)
        onAudioFrame(m.frame.get());
}

void PreviewMediaEngine::onAudioFrame(AVFrame *frame)
{
    Media &m = *m_media;
    if (!m.swr) {
        if (frame->ch_layout.nb_channels <= 0)
            return;
        AVChannelLayout in{};
        av_channel_layout_copy(&in, &frame->ch_layout);
        if (in.order == AV_CHANNEL_ORDER_UNSPEC)
            av_channel_layout_default(&in, in.nb_channels);
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        SwrContext *raw = nullptr;
        const int rc = swr_alloc_set_opts2(&raw, &stereo, AV_SAMPLE_FMT_FLT, m.swrRate, &in,
                                           static_cast<AVSampleFormat>(frame->format), frame->sample_rate, 0, nullptr);
        av_channel_layout_uninit(&in);
        m.swr.reset(raw);
        if (rc < 0 || swr_init(raw) < 0) {
            m.swr.reset();
            return;
        }
    }

    const int64_t pts = frame->best_effort_timestamp != AV_NOPTS_VALUE ? frame->best_effort_timestamp : frame->pts;
    const drift::TimeUs ptsUs = pts == AV_NOPTS_VALUE ? m.audioNextUs : rescaleUs(pts, m.aTb) - m.startUs;
    const drift::TimeUs durUs = static_cast<drift::TimeUs>(frame->nb_samples) * drift::kUsPerSecond / frame->sample_rate;
    m.audioNextUs = ptsUs + durUs;
    m.mediaEndUs = std::max(m.mediaEndUs, ptsUs + durUs);

    const int maxOut = swr_get_out_samples(m.swr.get(), frame->nb_samples);
    if (maxOut <= 0)
        return;
    if (m.scratch.size() < static_cast<size_t>(maxOut) * 2)
        m.scratch.resize(static_cast<size_t>(maxOut) * 2);
    uint8_t *out[1] = {reinterpret_cast<uint8_t *>(m.scratch.data())};
    const int n = swr_convert(m.swr.get(), out, maxOut, const_cast<const uint8_t **>(frame->extended_data),
                              frame->nb_samples);
    if (n <= 0)
        return;

    if (!m.audioAligned) {
        m.audioAligned = true;
        const drift::TimeUs lead = ptsUs - m.target;
        if (lead > 0) {
            // The sound starts after the point playback does: keep the two in step with silence.
            m_ring.push(nullptr, static_cast<int>(std::min<drift::TimeUs>(lead, drift::kUsPerSecond) * m.swrRate
                                                  / drift::kUsPerSecond));
        } else {
            m.audioSkip = -lead * m.swrRate / drift::kUsPerSecond;
        }
    }
    const int skip = static_cast<int>(std::min<qint64>(m.audioSkip, n));
    m.audioSkip -= skip;
    if (n > skip)
        m_ring.push(m.scratch.data() + static_cast<size_t>(skip) * 2, n - skip);
}

void PreviewMediaEngine::drainResampler()
{
    Media &m = *m_media;
    if (!m.swr || !m.audioAligned)
        return;
    const int maxOut = swr_get_out_samples(m.swr.get(), 0);
    if (maxOut <= 0)
        return;
    if (m.scratch.size() < static_cast<size_t>(maxOut) * 2)
        m.scratch.resize(static_cast<size_t>(maxOut) * 2);
    uint8_t *out[1] = {reinterpret_cast<uint8_t *>(m.scratch.data())};
    const int n = swr_convert(m.swr.get(), out, maxOut, nullptr, 0);
    if (n > 0)
        m_ring.push(m.scratch.data(), n);
}

#include "moc_PreviewMediaEngine.cpp"
