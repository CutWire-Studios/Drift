#include "engine/encode/proxies/PreviewProxyRenderer.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/encode/proxies/ProxyEncoder.h"
#include "engine/media/FfmpegPtr.h"

#include <QCoreApplication>
#include <QSize>

#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace drift {

namespace {

QSize proxySizeFor(int width, int height, int shortSide)
{
    const int sourceShort = std::min(width, height);
    if (sourceShort <= shortSide)
        return {width & ~1, height & ~1};
    const double scale = double(shortSide) / sourceShort;
    return {std::max(2, int(std::lround(width * scale / 2.0)) * 2),
            std::max(2, int(std::lround(height * scale / 2.0)) * 2)};
}

} // namespace

Expected<> renderPreviewProxy(const QString &sourcePath, int shortSide, const QString &outPath,
                              const std::function<bool(double)> &onProgress)
{
    ProxySource source;
    if (const auto opened = source.open(sourcePath); !opened)
        return opened;
    AVStream *stream = source.fmt->streams[source.stream];
    // The proxy is plain yuv420p; previewing a transparent clip opaque would be wrong, not slow.
    if (videoStreamHasAlpha(stream))
        return std::unexpected(QCoreApplication::translate("ProxyEncoder", "Clips with transparency can't use a proxy"));

    ProxyEncoder::Options options;
    options.size = proxySizeFor(source.dec->width, source.dec->height, shortSide);
    options.crf = "23";
    options.preset = "superfast";

    ProxyEncoder encoder;
    if (const auto opened = encoder.open(outPath, source.dec.get(), stream->time_base,
                                         source.frameRate(), displayRotationOf(stream), options);
        !opened)
        return opened;

    const int64_t startTs = stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0;
    int64_t durationTs = stream->duration;
    if (durationTs <= 0 && source.fmt->duration > 0)
        durationTs = av_rescale_q(source.fmt->duration, {1, AV_TIME_BASE}, stream->time_base);

    const AvFramePtr frame(av_frame_alloc());
    const AvPacketPtr packet(av_packet_alloc());
    if (!frame || !packet) {
        encoder.abort();
        return std::unexpected(QCoreApplication::translate("ProxyEncoder", "Could not allocate decode buffers"));
    }

    QString writeError;
    bool ok = true;
    bool cancelled = false;
    bool wroteAny = false;
    auto receiveFrames = [&] {
        while (ok) {
            const int rc = avcodec_receive_frame(source.dec.get(), frame.get());
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
                return;
            if (rc < 0)
                return;
            int64_t pts = frame->best_effort_timestamp != AV_NOPTS_VALUE
                              ? frame->best_effort_timestamp
                              : frame->pts;
            if (pts == AV_NOPTS_VALUE) {
                av_frame_unref(frame.get());
                continue;
            }
            pts -= startTs;
            const auto written = encoder.writeFrame(frame.get(), pts);
            ok = written.has_value();
            if (!written)
                writeError = written.error();
            av_frame_unref(frame.get());
            wroteAny = true;
            if (ok && onProgress && durationTs > 0
                && !onProgress(std::clamp(double(pts) / double(durationTs), 0.0, 1.0))) {
                cancelled = true;
                ok = false;
            }
        }
    };

    while (ok) {
        if (av_read_frame(source.fmt.get(), packet.get()) < 0)
            break;
        if (packet->stream_index != source.stream) {
            av_packet_unref(packet.get());
            continue;
        }
        const int rc = avcodec_send_packet(source.dec.get(), packet.get());
        av_packet_unref(packet.get());
        if (rc < 0 && rc != AVERROR(EAGAIN))
            continue;
        receiveFrames();
    }
    // A frame-threaded decoder still holds several frames after the last packet.
    if (ok) {
        avcodec_send_packet(source.dec.get(), nullptr);
        receiveFrames();
    }


    if (!ok || !wroteAny) {
        encoder.abort();
        if (cancelled)
            return std::unexpected(QCoreApplication::translate("ProxyEncoder", "Proxy cancelled"));
        if (!wroteAny)
            return std::unexpected(QCoreApplication::translate("ProxyEncoder", "No frames could be decoded from this clip"));
        return std::unexpected(writeError);
    }
    if (const auto finished = encoder.finish(); !finished)
        return finished;
    if (onProgress)
        onProgress(1.0);
    return {};
}

} // namespace drift
