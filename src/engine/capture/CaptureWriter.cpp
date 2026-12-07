#include "engine/capture/CaptureWriter.h"

#include "engine/media/FfmpegPtr.h"

#include <QFile>

#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace drift {

namespace {

// Microseconds. A screen grab's frames are irregular, so the stream has to be able to express any
// instant one arrived at rather than a multiple of a frame duration.
constexpr AVRational kVideoTimeBase{1, 1'000'000};

// What AAC takes per call. The FIFO exists purely to turn a capture backend's arbitrary buffer
// sizes into exactly this.
constexpr int kAacFrameSamples = 1024;

} // namespace

struct CaptureWriter::Impl
{
    AvFormatOutputPtr fmt;

    AvCodecContextPtr video;
    AVStream *videoStream = nullptr;
    AvFramePtr videoFrame;
    SwsContextPtr sws;

    AvCodecContextPtr audio;
    AVStream *audioStream = nullptr;
    AvFramePtr audioFrame;
    AvAudioFifoPtr fifo;
    SwrContextPtr swr;
    int64_t audioSamplesWritten = 0;

    AvPacketPtr pkt;

    QString path;
    QString tmpPath;
    QSize size;
    Settings settings;
    int64_t lastVideoPts = -1;
    int dropped = 0;
    bool headerWritten = false;
    bool finished = false;

    [[nodiscard]] Expected<> drain(AVCodecContext *codec, AVStream *stream);
    [[nodiscard]] Expected<> encodeAudioFrame();
    void teardown();
};

Expected<> CaptureWriter::Impl::drain(AVCodecContext *codec, AVStream *stream)
{
    for (;;) {
        const int rc = avcodec_receive_packet(codec, pkt.get());
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
            return {};
        if (rc < 0) {
            return std::unexpected(QStringLiteral("Failed to read an encoded packet"));
        }
        av_packet_rescale_ts(pkt.get(), codec->time_base, stream->time_base);
        pkt->stream_index = stream->index;
        const int wrc = av_interleaved_write_frame(fmt.get(), pkt.get());
        av_packet_unref(pkt.get());
        if (wrc < 0) {
            return std::unexpected(QStringLiteral("Failed to write a packet to the recording"));
        }
    }
}

void CaptureWriter::Impl::teardown()
{
    sws.reset();
    swr.reset();
    fifo.reset();
    videoFrame.reset();
    audioFrame.reset();
    pkt.reset();
    video.reset();
    audio.reset();
    fmt.reset();
    videoStream = nullptr;
    audioStream = nullptr;
}

CaptureWriter::CaptureWriter()
    : d(std::make_unique<Impl>())
{
}

CaptureWriter::~CaptureWriter()
{
    abort();
}

int CaptureWriter::droppedFrames() const
{
    return d->dropped;
}

Expected<> CaptureWriter::open(const QString &path, const Settings &settings)
{
    auto fail = [&](const QString &message) {
        d->teardown();
        return std::unexpected(message);
    };

    if (settings.size.isEmpty())
        return fail(QStringLiteral("The recording has no size"));
    if (settings.size.width() % 2 != 0 || settings.size.height() % 2 != 0)
        return fail(QStringLiteral("A recording's width and height must both be even"));
    if (path.isEmpty())
        return fail(QStringLiteral("The recording has nowhere to go"));

    d->path = path;
    d->settings = settings;
    d->size = settings.size;
    d->tmpPath = path + QStringLiteral(".part");
    if (QFile::exists(d->tmpPath))
        QFile::remove(d->tmpPath);

    const QByteArray tmpUtf8 = d->tmpPath.toUtf8();
    AVFormatContext *rawFmt = nullptr;
    avformat_alloc_output_context2(&rawFmt, nullptr, "mp4", tmpUtf8.constData());
    d->fmt.reset(rawFmt);
    if (!d->fmt)
        return fail(QStringLiteral("Could not create the recording container"));

    const AVCodec *h264 = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!h264)
        return fail(QStringLiteral("H.264 encoder not available"));

    d->videoStream = avformat_new_stream(d->fmt.get(), nullptr);
    d->video.reset(avcodec_alloc_context3(h264));
    if (!d->videoStream || !d->video)
        return fail(QStringLiteral("Could not allocate the recording's video stream"));

    d->video->width = d->size.width();
    d->video->height = d->size.height();
    // yuv420p and 8-bit, deliberately: the widest thing that decodes everywhere, and what keeps a
    // long screen recording from being larger than the session it recorded.
    d->video->pix_fmt = AV_PIX_FMT_YUV420P;
    d->video->time_base = kVideoTimeBase;
    d->video->framerate = AVRational{qMax(1, settings.fps), 1};
    // Two seconds between keyframes. Every frame a keyframe (what a matte needs) would multiply
    // the size of a desktop recording for no benefit, while a long GOP makes scrubbing it on the
    // timeline slow.
    d->video->gop_size = qMax(1, settings.fps) * 2;
    // Screen content is mostly static with sudden whole-screen changes, which is exactly where
    // B-frames cost latency and buy little, and they complicate the irregular timestamps.
    d->video->max_b_frames = 0;
    if (d->fmt->oformat->flags & AVFMT_GLOBALHEADER)
        d->video->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    av_opt_set(d->video->priv_data, "crf", QByteArray::number(settings.crf).constData(), 0);
    // A recorder must not fall behind what it is recording: this has to encode faster than real
    // time on the machine being captured, which is also busy doing whatever is being recorded.
    av_opt_set(d->video->priv_data, "preset", "veryfast", 0);
    av_opt_set(d->video->priv_data, "tune", "zerolatency", 0);

    if (avcodec_open2(d->video.get(), h264, nullptr) < 0)
        return fail(QStringLiteral("Could not open the H.264 encoder"));
    avcodec_parameters_from_context(d->videoStream->codecpar, d->video.get());
    d->videoStream->time_base = kVideoTimeBase;
    d->videoStream->avg_frame_rate = AVRational{qMax(1, settings.fps), 1};

    if (settings.audio) {
        const AVCodec *aac = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (!aac)
            return fail(QStringLiteral("AAC encoder not available"));
        if (settings.audioSampleRate <= 0 || settings.audioChannels <= 0)
            return fail(QStringLiteral("The recording's audio format is invalid"));

        d->audioStream = avformat_new_stream(d->fmt.get(), nullptr);
        d->audio.reset(avcodec_alloc_context3(aac));
        if (!d->audioStream || !d->audio)
            return fail(QStringLiteral("Could not allocate the recording's audio stream"));

        d->audio->sample_rate = settings.audioSampleRate;
        d->audio->sample_fmt = AV_SAMPLE_FMT_FLTP;
        d->audio->bit_rate = 192000;
        d->audio->time_base = AVRational{1, settings.audioSampleRate};
        av_channel_layout_default(&d->audio->ch_layout, settings.audioChannels);
        if (d->fmt->oformat->flags & AVFMT_GLOBALHEADER)
            d->audio->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        if (avcodec_open2(d->audio.get(), aac, nullptr) < 0)
            return fail(QStringLiteral("Could not open the AAC encoder"));
        avcodec_parameters_from_context(d->audioStream->codecpar, d->audio.get());
        d->audioStream->time_base = d->audio->time_base;

        // Capture backends hand over whatever buffer size their device uses; AAC wants exactly
        // 1024 samples a frame. The FIFO is what reconciles the two without dropping samples at
        // every boundary, which would be an audible tick per buffer.
        d->fifo.reset(av_audio_fifo_alloc(AV_SAMPLE_FMT_FLTP, settings.audioChannels, kAacFrameSamples * 8));
        if (!d->fifo)
            return fail(QStringLiteral("Could not allocate the audio buffer"));

        SwrContext *rawSwr = nullptr;
        const int swrRc = swr_alloc_set_opts2(&rawSwr, &d->audio->ch_layout, AV_SAMPLE_FMT_FLTP,
                                              settings.audioSampleRate, &d->audio->ch_layout,
                                              AV_SAMPLE_FMT_FLT, settings.audioSampleRate, 0, nullptr);
        d->swr.reset(rawSwr);
        if (swrRc < 0 || swr_init(d->swr.get()) < 0) {
            return fail(QStringLiteral("Could not create the audio converter"));
        }

        d->audioFrame.reset(av_frame_alloc());
        if (!d->audioFrame)
            return fail(QStringLiteral("Could not allocate the audio frame"));
        d->audioFrame->format = AV_SAMPLE_FMT_FLTP;
        d->audioFrame->sample_rate = settings.audioSampleRate;
        d->audioFrame->nb_samples = kAacFrameSamples;
        av_channel_layout_copy(&d->audioFrame->ch_layout, &d->audio->ch_layout);
        if (av_frame_get_buffer(d->audioFrame.get(), 0) < 0)
            return fail(QStringLiteral("Could not allocate the audio frame buffer"));
    }

    if (!(d->fmt->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&d->fmt->pb, tmpUtf8.constData(), AVIO_FLAG_WRITE) < 0)
            return fail(QStringLiteral("Could not open the recording for writing"));
    }
    if (avformat_write_header(d->fmt.get(), nullptr) < 0)
        return fail(QStringLiteral("Could not write the recording header"));
    d->headerWritten = true;

    d->pkt.reset(av_packet_alloc());
    d->videoFrame.reset(av_frame_alloc());
    if (!d->pkt || !d->videoFrame)
        return fail(QStringLiteral("Could not allocate recording buffers"));

    d->videoFrame->format = AV_PIX_FMT_YUV420P;
    d->videoFrame->width = d->size.width();
    d->videoFrame->height = d->size.height();
    if (av_frame_get_buffer(d->videoFrame.get(), 0) < 0)
        return fail(QStringLiteral("Could not allocate the video frame"));

    // Screen and camera frames arrive as 32-bit BGRA. Converting here rather than asking the
    // backend to is what lets one writer serve the portal, Windows and macOS alike.
    d->sws.reset(sws_getContext(d->size.width(), d->size.height(), AV_PIX_FMT_BGRA, d->size.width(),
                                d->size.height(), AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr,
                                nullptr));
    if (!d->sws)
        return fail(QStringLiteral("Could not create the recording's colour converter"));

    return {};
}

Expected<> CaptureWriter::writeVideoFrame(const QImage &image, TimeUs timestampUs)
{
    if (!d->video || !d->videoFrame || d->finished) {
        return std::unexpected(QStringLiteral("The recording is not open"));
    }

    // A PTS that does not advance makes the file unseekable, and a capture backend repeating a
    // timestamp is normal enough (two frames inside the same clock tick) that it cannot be fatal.
    const int64_t pts = qMax<int64_t>(0, timestampUs);
    if (pts <= d->lastVideoPts) {
        ++d->dropped;
        return {};
    }

    QImage src = image.format() == QImage::Format_ARGB32
                     ? image
                     : image.convertToFormat(QImage::Format_ARGB32);
    if (src.size() != d->size)
        src = src.scaled(d->size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    if (av_frame_make_writable(d->videoFrame.get()) < 0) {
        return std::unexpected(QStringLiteral("Could not make the video frame writable"));
    }

    const uint8_t *planes[1] = {src.constBits()};
    const int strides[1] = {int(src.bytesPerLine())};
    sws_scale(d->sws.get(), planes, strides, 0, d->size.height(), d->videoFrame->data,
              d->videoFrame->linesize);

    d->videoFrame->pts = pts;
    d->lastVideoPts = pts;
    if (avcodec_send_frame(d->video.get(), d->videoFrame.get()) < 0) {
        return std::unexpected(QStringLiteral("Could not encode a recorded frame"));
    }
    return d->drain(d->video.get(), d->videoStream);
}

Expected<> CaptureWriter::Impl::encodeAudioFrame()
{
    if (av_audio_fifo_size(fifo.get()) < kAacFrameSamples)
        return {};
    if (av_frame_make_writable(audioFrame.get()) < 0) {
        return std::unexpected(QStringLiteral("Could not make the audio frame writable"));
    }
    if (av_audio_fifo_read(fifo.get(), reinterpret_cast<void **>(audioFrame->data), kAacFrameSamples)
        < kAacFrameSamples) {
        return std::unexpected(QStringLiteral("Could not read buffered audio"));
    }
    // Timed by samples written, not by a wall clock: a device that delivers slightly early or late
    // must not shift the audio against the video, and counting is exact.
    audioFrame->pts = audioSamplesWritten;
    audioSamplesWritten += kAacFrameSamples;
    if (avcodec_send_frame(audio.get(), audioFrame.get()) < 0) {
        return std::unexpected(QStringLiteral("Could not encode recorded audio"));
    }
    return drain(audio.get(), audioStream);
}

Expected<> CaptureWriter::writeAudio(const float *interleaved, int frames)
{
    if (!d->audio || !d->fifo || d->finished) {
        return std::unexpected(QStringLiteral("This recording has no audio"));
    }
    if (!interleaved || frames <= 0)
        return {};

    const int channels = d->settings.audioChannels;
    // Deinterleave into the planar layout AAC wants. swresample does this and nothing else here,
    // since the rate and channel count already match the device.
    std::vector<float> planar(size_t(frames) * size_t(channels));
    std::vector<uint8_t *> out(static_cast<size_t>(channels), nullptr);
    for (int c = 0; c < channels; ++c)
        out[size_t(c)] = reinterpret_cast<uint8_t *>(planar.data() + size_t(c) * size_t(frames));
    const uint8_t *in[1] = {reinterpret_cast<const uint8_t *>(interleaved)};
    if (swr_convert(d->swr.get(), out.data(), frames, in, frames) < 0) {
        return std::unexpected(QStringLiteral("Could not convert recorded audio"));
    }

    if (av_audio_fifo_realloc(d->fifo.get(), av_audio_fifo_size(d->fifo.get()) + frames) < 0) {
        return std::unexpected(QStringLiteral("Could not grow the audio buffer"));
    }
    if (av_audio_fifo_write(d->fifo.get(), reinterpret_cast<void **>(out.data()), frames) < frames) {
        return std::unexpected(QStringLiteral("Could not buffer recorded audio"));
    }

    while (av_audio_fifo_size(d->fifo.get()) >= kAacFrameSamples) {
        if (auto r = d->encodeAudioFrame(); !r)
            return std::unexpected(r.error());
    }
    return {};
}

Expected<> CaptureWriter::finish()
{
    if (d->finished)
        return {};
    if (!d->fmt || !d->headerWritten) {
        return std::unexpected(QStringLiteral("The recording is not open"));
    }

    // Whatever is left in the FIFO is a partial AAC frame. Padding it with silence is better than
    // dropping it: the alternative truncates up to 21 ms off the end of the sound.
    if (d->audio && d->fifo && av_audio_fifo_size(d->fifo.get()) > 0) {
        const int remaining = av_audio_fifo_size(d->fifo.get());
        std::vector<float> silence(size_t(kAacFrameSamples - remaining), 0.0f);
        std::vector<uint8_t *> pads(size_t(d->settings.audioChannels));
        for (int c = 0; c < d->settings.audioChannels; ++c)
            pads[size_t(c)] = reinterpret_cast<uint8_t *>(silence.data());
        if (av_audio_fifo_realloc(d->fifo.get(), kAacFrameSamples) >= 0)
            av_audio_fifo_write(d->fifo.get(), reinterpret_cast<void **>(pads.data()),
                                kAacFrameSamples - remaining);
        (void)d->encodeAudioFrame();
    }

    if (d->video.get()) {
        avcodec_send_frame(d->video.get(), nullptr);
        (void)d->drain(d->video.get(), d->videoStream);
    }
    if (d->audio.get()) {
        avcodec_send_frame(d->audio.get(), nullptr);
        (void)d->drain(d->audio.get(), d->audioStream);
    }

    const bool trailer = av_write_trailer(d->fmt.get()) >= 0;
    d->teardown();
    d->finished = true;

    if (!trailer) {
        QFile::remove(d->tmpPath);
        return std::unexpected(QStringLiteral("Could not finish writing the recording"));
    }

    if (QFile::exists(d->path))
        QFile::remove(d->path);
    if (!QFile::rename(d->tmpPath, d->path)) {
        QFile::remove(d->tmpPath);
        return std::unexpected(QStringLiteral("Could not move the recording into place"));
    }
    return {};
}

void CaptureWriter::abort()
{
    if (d->finished) {
        d->finished = true;
        return;
    }
    d->teardown();
    d->finished = true;
    if (!d->tmpPath.isEmpty())
        QFile::remove(d->tmpPath);
}

} // namespace drift
