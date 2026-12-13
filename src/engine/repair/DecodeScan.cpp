#include "engine/repair/DecodeScan.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/media/FfmpegPtr.h"
#include "engine/repair/CarvedDecoder.h"

extern "C" {
#include <libavutil/opt.h>
}

#include <QFileInfo>

namespace drift::repair {

namespace {

// After this many read errors in a row the demuxer is stuck on garbage, not skipping a bad spot.
constexpr int kMaxConsecutiveReadErrors = 64;

SpanHealth healthOf(const AVFrame *frame)
{
    if ((frame->flags & AV_FRAME_FLAG_CORRUPT)
        || (frame->decode_error_flags & (FF_DECODE_ERROR_INVALID_BITSTREAM | FF_DECODE_ERROR_MISSING_REFERENCE)))
        return SpanHealth::Error;
    if (frame->decode_error_flags & (FF_DECODE_ERROR_CONCEALMENT_ACTIVE | FF_DECODE_ERROR_DECODE_SLICES))
        return SpanHealth::Concealed;
    return SpanHealth::Ok;
}

} // namespace

DecodeScanResult decodeScan(const QString &path, const std::atomic<bool> *cancel,
                            const std::function<void(double)> &progress)
{
    DecodeScanResult result;
    AVFormatContext *raw = nullptr;
    if (openMediaInput(&raw, path) < 0)
        return result;
    AvFormatInputPtr fmt(raw);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0)
        return result;
    result.opened = true;
    result.durationUs = fmt->duration > 0 ? fmt->duration : 0;
    const int64_t fileSize = std::max<int64_t>(1, QFileInfo(path).size());

    const int videoIndex = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    AvCodecContextPtr ctx;
    double frameUs = 0;
    if (videoIndex >= 0) {
        const AVStream *stream = fmt->streams[videoIndex];
        const AVCodecParameters *par = stream->codecpar;
        result.codec = par->codec_id == AV_CODEC_ID_H264   ? Codec::H264
                       : par->codec_id == AV_CODEC_ID_HEVC ? Codec::Hevc
                                                           : Codec::Unknown;
        result.codecName = QString::fromLatin1(avcodec_get_name(par->codec_id));
        result.width = par->width;
        result.height = par->height;
        result.rotation = displayRotationOf(stream);
        const AVRational rate = stream->avg_frame_rate.num > 0 ? stream->avg_frame_rate : stream->r_frame_rate;
        result.fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0;
        frameUs = result.fps > 0 ? 1e6 / result.fps : 0;

        if (const AVCodec *codec = avcodec_find_decoder(par->codec_id)) {
            ctx.reset(avcodec_alloc_context3(codec));
            if (ctx && avcodec_parameters_to_context(ctx.get(), par) >= 0) {
                ctx->pkt_timebase = stream->time_base;
                ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
                // By name, see CarvedDecoder::open. Never "explode": stopping at the first error
                // would hide everything after it.
                av_opt_set(ctx.get(), "flags", "+output_corrupt", 0);
                av_opt_set(ctx.get(), "err_detect", "crccheck+bitstream+buffer", 0);
                if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
                    ctx.reset();
            } else {
                ctx.reset();
            }
        }
    }

    AvPacketPtr packet(av_packet_alloc());
    AvFramePtr frame(av_frame_alloc());
    auto drainFrames = [&] {
        while (ctx) {
            const int rc = avcodec_receive_frame(ctx.get(), frame.get());
            if (rc < 0)
                return;
            const intptr_t tag = reinterpret_cast<intptr_t>(frame->opaque);
            if (tag > 0 && size_t(tag) <= result.packets.size()) {
                PacketHealth &p = result.packets[size_t(tag - 1)];
                const SpanHealth h = healthOf(frame.get());
                if (p.health != SpanHealth::Error)
                    p.health = h;
            }
            av_frame_unref(frame.get());
        }
    };

    int consecutiveErrors = 0;
    int64_t lastDts = INT64_MIN;
    int64_t lastProgressPos = 0;
    while (true) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return result;
        const int rc = av_read_frame(fmt.get(), packet.get());
        if (rc == AVERROR_EOF)
            break;
        if (rc < 0) {
            ++result.demuxErrors;
            if (++consecutiveErrors > kMaxConsecutiveReadErrors || (fmt->pb && avio_feof(fmt->pb)))
                break;
            continue;
        }
        consecutiveErrors = 0;
        const bool video = packet->stream_index == videoIndex;
        const AVStream *stream = fmt->streams[packet->stream_index];
        if (packet->pos >= 0) {
            PacketHealth p;
            p.pos = packet->pos;
            p.size = packet->size;
            p.video = video;
            p.audio = stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO;
            p.key = packet->flags & AV_PKT_FLAG_KEY;
            if (packet->pts != AV_NOPTS_VALUE)
                p.ptsUs = av_rescale_q(packet->pts, stream->time_base, AVRational{1, 1'000'000});
            if (packet->flags & AV_PKT_FLAG_CORRUPT)
                p.health = SpanHealth::Error;
            else if (!video || !ctx)
                p.health = SpanHealth::Ok;
            result.packets.push_back(p);
            if (progress && packet->pos - lastProgressPos > (4 << 20)) {
                lastProgressPos = packet->pos;
                progress(double(packet->pos) / double(fileSize));
            }
        }
        if (video && packet->dts != AV_NOPTS_VALUE) {
            const int64_t dtsUs = av_rescale_q(packet->dts, stream->time_base, AVRational{1, 1'000'000});
            if (lastDts != INT64_MIN && frameUs > 0 && static_cast<double>(dtsUs - lastDts) > 2.5 * frameUs)
                ++result.timestampGaps;
            lastDts = dtsUs;
        }
        if (video && ctx) {
            packet->opaque = packet->pos >= 0 ? reinterpret_cast<void *>(intptr_t(result.packets.size())) : nullptr;
            int sent = avcodec_send_packet(ctx.get(), packet.get());
            while (sent == AVERROR(EAGAIN)) {
                drainFrames();
                sent = avcodec_send_packet(ctx.get(), packet.get());
            }
            if (sent < 0 && packet->pos >= 0)
                result.packets.back().health = SpanHealth::Error;
            drainFrames();
        }
        av_packet_unref(packet.get());
    }
    if (ctx) {
        avcodec_send_packet(ctx.get(), nullptr);
        drainFrames();
    }
    // A video packet that never came out as a picture was dropped by the decoder.
    for (PacketHealth &p : result.packets) {
        if (p.video && p.health == SpanHealth::Unknown)
            p.health = SpanHealth::Error;
    }
    if (progress)
        progress(1.0);
    return result;
}

} // namespace drift::repair
