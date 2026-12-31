#pragma once

#include "engine/decode/hw/HwAccel.h"
#include "engine/decode/hw/MediaCodecImagePool.h"
#include "engine/decode/readers/PreviewVideoFrame.h"
#include "engine/media/FfmpegPtr.h"
#include "core/base/Time.h"

#include <QImage>
#include <QList>
#include <QSize>
#include <QString>
#include <QVector>

#include <limits>
#include <optional>

extern "C" {
#include <libavutil/pixfmt.h>
struct AVFrame;
}

// Threaded-capable demux/decode for a single media file.
// Opens its own AVFormatContext; seeks via keyframe + forward decode.
class ClipReader
{
public:
    ClipReader();
    ~ClipReader();

    ClipReader(const ClipReader &) = delete;
    ClipReader &operator=(const ClipReader &) = delete;

    bool open(const QString &path, int audioStreamOrdinal = 0);
    void close();
    bool isOpen() const { return m_fmt != nullptr; }
    const QString &path() const { return m_path; }

    void setAudioStreamOrdinal(int ordinal);
    int audioStreamOrdinal() const { return m_audioStreamOrdinal; }

    bool hasVideo() const { return m_videoStream >= 0; }
    bool hasAudio() const { return m_audioStream >= 0; }

    // maxWidth/maxHeight bound the decode buffer; they are a hint, not an exact
    // size. The reader fits the source into that box (never upscaling) and keeps
    // the resulting decode size stable, so an animated clip transform does not
    // change the decode size — and therefore does not invalidate the frame cache
    // — on every frame. Callers scale the returned image to their layout rect.
    bool readVideoFrameAt(drift::TimeUs sourceUs, QImage &out, int maxWidth, int maxHeight);
    // Same seek/decode path as readVideoFrameAt, but returns an AVFrame handle for
    // the preview compositor (hardware surfaces stay on the GPU).
    // With `approximate` (a scrub in progress) the reader may return the nearest frame that is
    // cheap to reach — a cached one, a few frames of forward decode, or the keyframe at or before
    // the time — instead of decoding forward through the GOP to the exact frame.
    bool readPreviewVideoFrame(drift::TimeUs sourceUs, PreviewVideoFrame &out, int maxWidth, int maxHeight,
                               bool approximate = false);
    // Decode one frame past the current position into the cache, to overlap
    // decode with the caller's compositing work. Match the format of the last
    // read so prefetch does not consume a frame the other format still needs.
    void prefetchNextVideoFrame(int maxWidth, int maxHeight);
    // Preview read-ahead: decodes one frame and reports whether the cache is
    // still short of readAheadUs of decoded source past the last frame the
    // caller asked for. Callers step it one frame at a time so a real read never
    // waits behind more than a single decode. 0 keeps the old one-frame prefetch.
    bool prefetchNextPreviewVideoFrame(int maxWidth, int maxHeight, drift::TimeUs readAheadUs = 0);
    int readAudioInterleaved(drift::TimeUs sourceStartUs, int sampleCount, int outputSampleRate,
                             float *interleavedStereoOut);
    // Drop the sequential audio cursor so the next read seeks to the position it is given. The
    // fast path below only honours sourceStartUs on a discontinuity it can see; a seek of the
    // timeline playhead is one it cannot.
    void invalidateAudioPosition() { m_audioPositioned = false; }
    // How many readers on this media path divide the preview read-ahead budget between them. Several
    // exist when clips cut from one file overlap; each still keeps a cache, so without this the
    // memory ceiling would multiply by the number of them.
    void setPreviewCacheShare(int shares) { m_previewCacheShares = qMax(1, shares); }
    // Extra quarter-turns applied on top of the source's own probed display-matrix rotation for
    // every subsequent decode (see Clip::rotationCorrection). Applied per-call, not gated behind
    // open()'s reopen guard, so a change takes effect on the very next frame.
    void setRotationCorrection(int degrees)
    {
        if (m_rotationCorrection == degrees)
            return;
        m_rotationCorrection = degrees;
        // Cached frames are keyed by source PTS only, never by orientation. applyDecodeSize's
        // size-based invalidation happens to catch a 90<->270 swap (the decode target transposes)
        // but not a 0<->180 change (same size, still wrong-side-up) — clear both explicitly so
        // every rotation change is covered, not just the ones that also happen to resize.
        m_videoCache.clear();
        m_previewCache.clear();
        syncCacheAccounting();
    }

    // Diagnostics, summed over every reader in this process. A reader asked for a position its
    // cursor is not near has to decode its way there from the preceding keyframe, so this is what
    // a badly shared decoder costs. Tests read the delta.
    static quint64 videoFramesDecoded();

    // Decoded frames held in readers' caches across the process, for memory_stats. Bytes count
    // CPU-side frames only; hardware frames are GPU surfaces and are counted as frames. A cached
    // frame may also be held elsewhere at the moment (the compositor), so this is what the caches
    // keep alive, not what they own alone.
    struct CacheStats
    {
        qint64 bytes = 0;
        int frames = 0;
        int gpuFrames = 0;
        qint64 budgetBytes = 0; // the preview frame budget shared by every reader
    };
    static CacheStats cacheStats();
    // Readers with a media file open across the process (each holds its own demuxer and
    // decoders), for memory_stats.
    static int openReaderCount();
    // Codec actually opened for video, empty until the first decode. Distinguishes libdav1d
    // (software AV1) from the native `av1` decoder that can drive hardware.
    QString videoDecoderName() const;
    bool hardwareAccelActive() const { return m_hwAccelActive; }

    // Preview toolbar: Auto (default) runs the per-clip heuristic, Software never
    // touches the GPU, Hardware always tries it. Drop the current video codec after
    // changing this so the next read opens on the new path.
    //
    // `backend` pins which one Hardware uses. None means "first that opens", which is
    // what Auto always does — a machine with both NVDEC and VAAPI is the only place
    // the distinction is visible, and it is the one place the auto-probe can pick the
    // worse of the two.
    enum class HardwareDecodeMode { Auto, Software, Hardware };

    // What the hardware get_format callback is asked for, handed over through
    // AVCodecContext::opaque. Public only so that callback, a free function, can name it.
    struct HwFormatRequest
    {
        AVPixelFormat pixFmt = AV_PIX_FMT_NONE;
        // A driver's hard limit on the whole surface pool; 0 when there is none.
        int maxSurfaces = 0;
        // Extra surfaces the capped pool actually got, -1 when no cap was applied. get_format
        // runs on the thread that feeds the decoder, which is the thread that reads this.
        int spareSurfaces = -1;
    };
    static void setHardwareDecodeMode(HardwareDecodeMode mode,
                                      drift::hwaccel::Backend backend = drift::hwaccel::Backend::None);
    static HardwareDecodeMode hardwareDecodeMode();
    static drift::hwaccel::Backend pinnedDecodeBackend();
    void resetVideoDecoder();

    // What the last video decoder opened in this process actually landed on, summed
    // over every reader: Backend::None for software, empty until the first one opens.
    // Approximate by construction — clips of different codecs resolve differently —
    // but it is what the debug report needs to stop guessing.
    static std::optional<drift::hwaccel::Backend> activeDecodeBackend();
    // Times a reader gave up on hardware mid-decode and went sticky-software. Silent
    // otherwise: the preview just gets slower and nothing says why.
    static quint64 hardwareFallbackCount();
    // How many video streams the current composite reads at once. Software decoders opened
    // after this split the machine's cores between them instead of each taking all of them.
    static void setActiveVideoStreams(int count);
    static bool zeroCopyProven();
    // Why the most recent of those happened: backend, codec, the failing call's error and the
    // last error FFmpeg logged. Empty while nothing has fallen back.
    static QString lastHardwareFailure();

    // For drift::diag::ProbeScope alone: the raw stored backend (-1 for "nothing yet") and the
    // means to put both counters back after a diagnostics sweep has written its own answers
    // over them. Nothing else should be setting what the last decoder landed on.
    static int activeDecodeBackendRaw();
    static void setActiveDecodeBackendRaw(int backend);
    static void setHardwareFallbackCount(quint64 count);

    // Called by the GL importer after each VAAPI frame: true when it could not import the frame
    // zero-copy. While set, preview VAAPI frames are downloaded on the decode thread instead.
    static void setVaapiImportRefused(bool refused);

#ifdef Q_OS_ANDROID
    // Called by the GL importer when a latched gralloc buffer cannot be bound. Process-wide and
    // sticky: there is no CPU copy to fall back on for the frame in flight, so the only recovery
    // is that every decoder opened afterwards skips the surface path.
    static void noteMediaCodecImportFailure();
    static bool mediaCodecImportFailed();

    // Whether new decoders may render into an image surface. Export sets this false for its
    // duration: a surface frame is sampled through samplerExternalOES, where the *driver*
    // performs YUV->RGB from the buffer's dataspace, so the colour matrix is neither ours nor
    // necessarily the one the desktop compositor uses. Fine for a preview, not for an encode
    // that has to match every other platform. See drift::MediaCodecSurfaceDecodeBlock.
    static void setSurfaceDecodeAllowed(bool allowed);
    static bool surfaceDecodeAllowed();
#endif

private:
    bool ensureVideoDecoder();
    bool ensureAudioDecoder();
    bool openSoftwareVideoDecoder();
    bool openHardwareDecoderWith(drift::hwaccel::Backend backend);
    bool tryOpenHardwareDecoder();
#ifdef Q_OS_ANDROID
    bool tryOpenMediaCodecDecoder(HardwareDecodeMode mode);
    // Renders one AV_PIX_FMT_MEDIACODEC frame to the image surface and leaves the result in
    // m_mcLatched. False means the surface path has failed and the caller must fall back.
    bool latchMediaCodecFrame(AVFrame *src);
#endif
    bool hardwareDecodeIsWorthIt() const;
    void teardownVideoDecoder();
    bool fallbackFromHardwareDecoder();

    // GPU-side downscale. Returns a hardware frame (the VPP output, or `hwFrame`
    // when the scaler is skipped/unavailable). Owned by the reader until the next
    // call. The QImage path then transfers; the preview path clones the surface.
    bool ensureHwScaler(const AVFrame *hwFrame, int targetWidth, int targetHeight);
    void teardownHwScaler();
    const AVFrame *scaleHwFrame(const AVFrame *hwFrame, int targetWidth, int targetHeight);
    AVFrame *hwFrameToSoftware(const AVFrame *hwFrame, int targetWidth, int targetHeight);

    bool transferHwFrameToImage(const AVFrame *hwFrame, QImage &out, int targetWidth, int targetHeight);
    bool convertFrame(const AVFrame *frame, QImage &out, int targetWidth, int targetHeight);
    bool convertFramePreview(const AVFrame *frame, PreviewVideoFrame &out, int targetWidth, int targetHeight);
    bool decodeVideoFrameAtOnce(drift::TimeUs sourceUs, QImage &out, int maxWidth, int maxHeight,
                                bool *hwFailure);
    bool decodePreviewVideoFrameAtOnce(drift::TimeUs sourceUs, PreviewVideoFrame &out, int maxWidth,
                                       int maxHeight, bool *hwFailure);
    bool decodePreviewVideoFrameApprox(drift::TimeUs sourceUs, PreviewVideoFrame &out, int maxWidth,
                                       int maxHeight, bool *hwFailure);
    // Keyframe at or before the time, from the demuxer's index; -1 when the container has none.
    drift::TimeUs keyframeAtOrBeforeUs(drift::TimeUs sourceUs) const;
    bool seekVideoStream(drift::TimeUs sourceUs);
    bool seekAudioStream(drift::TimeUs sourceUs);

    // PTS in clip-local microseconds (best_effort, minus stream start_time).
    drift::TimeUs videoPtsToUs(const AVFrame *frame) const;
    drift::TimeUs audioPtsToUs(const AVFrame *frame) const;
    // Cover/peek cursor: the last frame with pts <= the request, plus the next
    // decoded frame. Variable-frame-rate sources (game captures especially) have
    // gaps longer than a project tick; without the peek, that overshoot looks
    // like a backward jump and the next read re-seeks a whole GOP.
    void clearVideoCursor();
    void freeVideoCursor();
    bool coverHolds(drift::TimeUs sourceUs) const;
    void promotePeekToCover();
    bool refVideoFrame(drift::AvFramePtr &dst, const AVFrame *src);
    struct AdvanceLimits
    {
        // Stop after this many decoded frames, wherever they land. The last one becomes the
        // cover, so the caller gets the closest frame it could afford.
        int maxFrames = std::numeric_limits<int>::max();
        // Seek even if decoding forward from the current position would get there.
        bool forceSeek = false;
    };
    bool advanceVideoTo(drift::TimeUs sourceUs, bool *hwFailure)
    {
        return advanceVideoTo(sourceUs, hwFailure, AdvanceLimits());
    }
    bool advanceVideoTo(drift::TimeUs sourceUs, bool *hwFailure, const AdvanceLimits &limits);

    // Decode size fitted into the caller's box, quantized so small preview
    // resizes don't churn the sws context and the frame cache.
    QSize decodeSizeFor(int maxWidth, int maxHeight) const;
    void applyDecodeSize(const QSize &size);
    drift::TimeUs frameToleranceUs() const;
    bool lookupCachedFrame(drift::TimeUs sourceUs, QImage &out) const;
    void storeCachedFrame(drift::TimeUs ptsUs, const QImage &image);
    bool lookupCachedPreview(drift::TimeUs sourceUs, PreviewVideoFrame &out) const;
    // The cached frame latest in [loUs, hiUs] (plus the usual tolerance past hiUs).
    bool lookupNearestCachedPreviewInRange(drift::TimeUs loUs, drift::TimeUs hiUs,
                                           PreviewVideoFrame &out) const;
    void storeCachedPreview(drift::TimeUs ptsUs, const PreviewVideoFrame &frame);
    int previewCacheCapacity() const;
    drift::TimeUs nextPrefetchTargetUs() const;
    void trimPreviewCache();
    bool wantsMorePreviewReadAhead() const;

    // Stores and logs why hardware decode is being abandoned; see lastHardwareFailure().
    void recordHardwareFailure(const QString &what);

    QString m_path;
    drift::AvFormatInputPtr m_fmt;
    drift::AvCodecContextPtr m_videoCtx;
    drift::AvCodecContextPtr m_audioCtx;
    drift::AvBufferRefPtr m_hwDeviceCtx;
    drift::SwsContextPtr m_sws;
    drift::SwsContextPtr m_swsNv12;
    drift::SwsContextPtr m_swsRgba;
    drift::SwrContextPtr m_swr;
    int m_videoStream = -1;
    int m_audioStream = -1;
    int m_audioStreamOrdinal = 0;
    // Source display-matrix rotation (0/90/180/270), applied to every decoded frame
    // so everything downstream sees upright pixels.
    int m_sourceRotation = 0;
    int m_rotationCorrection = 0;
    int effectiveRotation() const { return ((m_sourceRotation + m_rotationCorrection) % 360 + 360) % 360; }
    int m_outputSampleRate = 48000;
    bool m_hwAccelActive = false;
    bool m_hwAccelDisabled = false; // sticky after a failed hardware decode
    // Android MediaCodec decoding into ordinary system-memory frames. Never a hwaccel in the
    // AV_PIX_FMT_FLAG_HWACCEL sense — m_hwAccelActive and the surface scaler below stay
    // hwaccel-only — but it changes two things the decode loop cannot infer: send_packet may
    // legitimately return EAGAIN, and a decode error is recoverable by reopening in software.
    // Always false off Android.
    bool m_mediaCodecActive = false;
#ifdef Q_OS_ANDROID
    // Zero-copy MediaCodec: the decoder renders into m_mcImages' surface and every frame is
    // latched out of it as a gralloc buffer, so nothing is ever copied to system memory.
    // Opt-in (preview/mediaCodecZeroCopy) and preview-only — see tryOpenMediaCodecDecoder.
    std::shared_ptr<drift::MediaCodecImagePool> m_mcImages;
    // Scratch holding the most recently latched frame, so the decode loop can unref it exactly
    // the way it unrefs a normally decoded one.
    AVFrame *m_mcLatched = nullptr;
    bool m_mcSurfaceMode = false;
    // Sticky once this reader has had to serve a QImage, which a surface-mode decoder cannot do.
    bool m_mcSurfaceDisabled = false;
#endif
    drift::hwaccel::Backend m_hwBackend = drift::hwaccel::Backend::None;
    AVPixelFormat m_hwPixFmt = AV_PIX_FMT_NONE;
    HwFormatRequest m_hwFormatRequest;

    // Surface-scaler graph, rebuilt when the decode size or the decoder's frame
    // pool changes. m_hwScalerFailed is sticky: a backend with no scaler, or a
    // driver whose scaler misbehaves, falls back to full-size transfers rather
    // than retrying per frame.
    drift::AvFilterGraphPtr m_vppGraph;
    struct AVFilterContext *m_vppSrc = nullptr;
    struct AVFilterContext *m_vppSink = nullptr;
    drift::AvBufferRefPtr m_vppFramesCtx;
    drift::AvFramePtr m_vppScaled;
    drift::AvFramePtr m_swFrame;
    int m_vppW = 0;
    int m_vppH = 0;
    bool m_hwScalerFailed = false;


    // Sequential-decode state: lets playback decode forward without re-seeking
    // to a keyframe on every frame. Only seek on a backward jump or a large gap.
    bool m_videoPositioned = false;
    // Image sequences need different seek and EOF handling to keep the last frame visible.
    bool m_imageSequence = false;
    // The final frame is still held after EOF.
    bool m_videoAtEof = false;
    drift::TimeUs m_videoEndUs = 0; // image-sequence stream duration, 0 when unknown
    drift::TimeUs m_lastVideoPtsUs = 0;
    // A packet MediaCodec refused (EAGAIN) after the call already had its frame. Sent first on the
    // next advance instead of dropped: dropping it broke the sequence, so every such call forced a
    // seek and a decode from the keyframe, which on long-GOP 4K was a stall every few frames.
    drift::AvPacketPtr m_pendingVideoPacket;
    int m_decodeW = 0;
    int m_decodeH = 0;
    drift::TimeUs m_sourceFrameDurationUs = 0; // 0 until the stream is opened
    static constexpr drift::TimeUs kForwardSeekThresholdUs = 2 * drift::kUsPerSecond;
    // How far a scrub step may decode forward to stay exact, and how far it steps through a GOP
    // when it cannot. Phones decode a frame in several milliseconds; desktops in one or two.
#ifdef Q_OS_ANDROID
    static constexpr int kScrubForwardFrames = 4;
#else
    static constexpr int kScrubForwardFrames = 6;
#endif

    // Cover = last source frame at or before the request; peek = the next one.
    // Playback holds cover until peek's PTS, so VFR gaps do not re-seek.
    drift::AvFramePtr m_coverFrame;
    drift::AvFramePtr m_peekFrame;
    drift::TimeUs m_coverPtsUs = 0;
    drift::TimeUs m_peekPtsUs = 0;
    bool m_hasCover = false;
    bool m_hasPeek = false;

    // Recently returned frames, most-recent first, keyed by source PTS. Backward
    // scrubbing hits this instead of re-seeking.
    struct CachedFrame
    {
        drift::TimeUs ptsUs = 0;
        QImage image;
    };
    QList<CachedFrame> m_videoCache;
    struct CachedPreview
    {
        drift::TimeUs ptsUs = 0;
        PreviewVideoFrame frame;
    };
    QList<CachedPreview> m_previewCache;
    // This reader's share of the process-wide cache figures, re-counted after each change.
    void syncCacheAccounting();
    // Keeps this reader's share of openReaderCount() in step with isOpen().
    void syncOpenCount();
    bool m_countedOpen = false;
    qint64 m_accountedBytes = 0;
    int m_accountedFrames = 0;
    int m_accountedGpuFrames = 0;
    static constexpr int kMaxCachedFrames = 16;
    // Hardware surfaces live in FFmpeg's decoder pool. Holding 2 s of them would
    // exhaust extra_hw_frames and stall decode, so the GPU ring is short. Cover
    // and peek each hold one extra ref on top of the cache.
    //
    // Sized by time rather than by a flat frame count: a fixed 8 frames is a quarter second
    // of 30 fps material but only an eighth of 60 fps, so the buffer shrank exactly where
    // the frame budget was already halved. The cap is what the surface pool can spare, so
    // high frame rates get as much wall time as the pool allows rather than half of it.
    static constexpr drift::TimeUs kHwPreviewReadAheadUs = 300'000;
    static constexpr int kMinHwCachedFrames = 4;
    static constexpr int kMaxHwCachedFrames = 12;
    // Must stay ahead of kMaxHwCachedFrames plus the cover and peek refs and the decoder's
    // own reorder buffer, or the pool runs dry and decode stalls waiting for a free surface.
    // The eight on top are the neighbour frames a scene holds until it has rendered: up to
    // kMaxSourceNeighbourFrames either side for a "historyUnits": "source" effect (GpuLayer::neighbourVideo, drift::kMaxSourceNeighbourFrames).
    // The project-unit past and future frames (two each) are read into the same budget, since a
    // clip rarely has both kinds and the frames overlap in the cache anyway.
    static constexpr int kHwNeighbourFrames = 8;
    static constexpr int kHwExtraFrames = 28;
    // Cover and peek hold one ref each on top of the cache; the rest is the decoder's own
    // reorder headroom. Raising the cache without raising the pool is what stalls decode.
    static_assert(kHwExtraFrames >= kMaxHwCachedFrames + 2 + kHwNeighbourFrames + 4,
                  "hardware surface pool must cover the preview cache, cover/peek, the neighbour "
                  "frames a scene holds, and the decoder's reorder buffer");

    // Preview read-ahead. m_lastRequestedPreviewUs is the last position a caller
    // actually asked for — prefetch must not advance it, or the buffer would
    // always measure itself as one frame deep. m_prefetching marks those reads.
    drift::TimeUs m_readAheadUs = 0;
    drift::TimeUs m_lastRequestedPreviewUs = 0;
    bool m_prefetching = false;
    // Software read-ahead is held in RAM on top of the history above, so the depth
    // is capped by bytes as well as by time: the same 2 s is 60 frames of a 25 fps
    // 720p clip (~83 MB) but only a handful of 4K ones.
    // The byte budget is process-wide and sized from physical memory (see
    // previewCacheBudgetBytes()), divided between the readers that currently read ahead.
    bool m_countsForReadAhead = false;
    void updateReadAheadCount();
    // Floor on the history slots even when the byte budget is tighter than they are. It shrinks
    // with the share so several readers on one path cannot each hold a full history.
    static constexpr int kMinCachedFrames = 4;
    int m_previewCacheShares = 1;

    // Sequential audio decode state (mirrors the video fast-path): keep the
    // resampler and demux position across buffers so contiguous playback decodes
    // straight through instead of re-seeking on every ~10 ms buffer.
    bool m_audioPositioned = false;
    drift::TimeUs m_audioNextPtsUs = 0; // source position of the first unreturned frame
    QVector<float> m_audioLeftover;     // interleaved stereo: m_audioBehind returned frames, then unreturned ones
    int m_audioBehind = 0;
    // What rounding a position to microseconds can add up to, not a jump.
    static constexpr drift::TimeUs kAudioPositionJitterUs = 1'000;
    // Returned audio kept so that a short step back is served without a seek.
    static constexpr drift::TimeUs kAudioRewindUs = 50'000;
    static constexpr drift::TimeUs kAudioForwardSeekThresholdUs = 2 * drift::kUsPerSecond;
};
