#include "engine/repair/CarvedDecoder.h"

#include "engine/repair/RepairFile.h"

extern "C" {
#include <libavutil/opt.h>
}

#include <algorithm>
#include <cstdint>

namespace drift::repair {

namespace {

constexpr int kDamageFlags = FF_DECODE_ERROR_INVALID_BITSTREAM | FF_DECODE_ERROR_MISSING_REFERENCE
                             | FF_DECODE_ERROR_CONCEALMENT_ACTIVE | FF_DECODE_ERROR_DECODE_SLICES;

} // namespace

bool frameLooksDamaged(const AVFrame *frame)
{
    return (frame->decode_error_flags & kDamageFlags) || (frame->flags & AV_FRAME_FLAG_CORRUPT);
}

CarvedDecoder::CarvedDecoder(RepairFile &file, Codec codec, int lengthSize, QByteArray annexBParams)
    : m_file(file), m_codec(codec), m_lengthSize(lengthSize), m_params(std::move(annexBParams))
{
}

bool CarvedDecoder::open(int threads)
{
    const AVCodec *codec = avcodec_find_decoder(m_codec == Codec::Hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
    if (!codec)
        return false;
    AvCodecContextPtr ctx(avcodec_alloc_context3(codec));
    if (!ctx)
        return false;
    ctx->thread_count = threads;
    // Opaque carries the unit index from packet to frame through reordering.
    ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    // Through the option table rather than the macro: whether the flag still exists differs
    // between the FFmpeg releases Drift builds against, and an unknown name is just ignored here.
    av_opt_set(ctx.get(), "flags", "+output_corrupt", 0);
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return false;
    m_ctx = std::move(ctx);
    m_packet.reset(av_packet_alloc());
    m_frame.reset(av_frame_alloc());
    return m_packet && m_frame;
}

QByteArray CarvedDecoder::annexB(const std::vector<CarvedNal> &nals, const AccessUnit &unit)
{
    QByteArray out;
    if (unit.key)
        out += m_params;
    for (uint32_t i = unit.firstNal; i < unit.firstNal + unit.nalCount && i < nals.size(); ++i) {
        const CarvedNal &nal = nals[i];
        const QByteArray payload = m_file.read(nal.offset + m_lengthSize, nal.available);
        if (payload.isEmpty())
            continue;
        out.append("\0\0\0\1", 4);
        out += payload;
    }
    return out;
}

bool CarvedDecoder::receive(Stats &stats, const FrameFn &onFrame, bool &stop)
{
    while (true) {
        const int rc = avcodec_receive_frame(m_ctx.get(), m_frame.get());
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
            return true;
        if (rc < 0)
            return false;
        const bool damaged = frameLooksDamaged(m_frame.get());
        ++stats.frames;
        if (damaged)
            ++stats.damaged;
        const int unit = int(reinterpret_cast<intptr_t>(m_frame->opaque)) - 1;
        if (onFrame && !onFrame(unit, m_frame.get(), damaged))
            stop = true;
        av_frame_unref(m_frame.get());
        if (stop)
            return true;
    }
}

bool CarvedDecoder::send(const QByteArray &data, int unit, Stats &stats, const FrameFn &onFrame, bool &stop)
{
    if (data.isEmpty())
        return true;
    if (av_new_packet(m_packet.get(), int(data.size())) < 0)
        return false;
    std::copy(data.cbegin(), data.cend(), reinterpret_cast<char *>(m_packet->data));
    m_packet->opaque = reinterpret_cast<void *>(intptr_t(unit) + 1);
    m_packet->pts = unit;
    m_packet->dts = unit;
    int rc = avcodec_send_packet(m_ctx.get(), m_packet.get());
    while (rc == AVERROR(EAGAIN)) {
        if (!receive(stats, onFrame, stop) || stop)
            break;
        rc = avcodec_send_packet(m_ctx.get(), m_packet.get());
    }
    av_packet_unref(m_packet.get());
    if (rc < 0 && rc != AVERROR(EAGAIN))
        ++stats.sendErrors;
    return receive(stats, onFrame, stop);
}

CarvedDecoder::Stats CarvedDecoder::decodeRange(const std::vector<CarvedNal> &nals,
                                                const std::vector<AccessUnit> &units, int first, int last,
                                                const FrameFn &onFrame, const std::atomic<bool> *cancel)
{
    Stats stats;
    if (!m_ctx || units.empty())
        return stats;
    first = std::clamp(first, 0, int(units.size()) - 1);
    last = std::clamp(last, first, int(units.size()) - 1);
    int start = first;
    while (start > 0 && !units[static_cast<size_t>(start)].key)
        --start;
    if (!units[static_cast<size_t>(start)].key)
        return stats; // nothing before the first keyframe can be decoded
    avcodec_flush_buffers(m_ctx.get());
    bool stop = false;
    for (int i = start; i <= last && !stop; ++i) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return stats;
        if (!send(annexB(nals, units[static_cast<size_t>(i)]), i, stats, onFrame, stop))
            break;
    }
    if (!stop) {
        avcodec_send_packet(m_ctx.get(), nullptr);
        receive(stats, onFrame, stop);
    }
    avcodec_flush_buffers(m_ctx.get());
    return stats;
}

CarvedDecoder::Stats CarvedDecoder::decodeKeys(const std::vector<CarvedNal> &nals,
                                               const std::vector<AccessUnit> &units, int first, int last,
                                               const FrameFn &onFrame, const std::atomic<bool> *cancel)
{
    Stats stats;
    if (!m_ctx || units.empty())
        return stats;
    first = std::clamp(first, 0, int(units.size()) - 1);
    last = std::clamp(last, first, int(units.size()) - 1);
    bool stop = false;
    for (int i = first; i <= last && !stop; ++i) {
        if (!units[static_cast<size_t>(i)].key)
            continue;
        if (cancel && cancel->load(std::memory_order_relaxed))
            break;
        send(annexB(nals, units[static_cast<size_t>(i)]), i, stats, onFrame, stop);
        // Drain so the keyframe comes out now, then reset for the next one.
        if (!stop) {
            avcodec_send_packet(m_ctx.get(), nullptr);
            receive(stats, onFrame, stop);
        }
        avcodec_flush_buffers(m_ctx.get());
    }
    return stats;
}

} // namespace drift::repair
