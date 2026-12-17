#include "engine/repair/ParameterSets.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/media/FfmpegPtr.h"
#include "engine/repair/CarvedDecoder.h"
#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/RepairFile.h"

extern "C" {
#include <libavutil/opt.h>
}

#include <QCoreApplication>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace drift::repair {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("MediaRepair", text);
}

class BitWriter
{
public:
    void bits(uint32_t value, int count)
    {
        for (int i = count - 1; i >= 0; --i)
            bit((value >> i) & 1);
    }
    void bit(uint32_t b)
    {
        m_cur = uint8_t((uint32_t(m_cur) << 1) | (b & 1u));
        if (++m_n == 8) {
            m_bytes.append(char(m_cur));
            m_cur = 0;
            m_n = 0;
        }
    }
    void ue(uint32_t v)
    {
        const uint32_t x = v + 1;
        int len = 0;
        while ((x >> len) > 1)
            ++len;
        bits(0, len);
        bits(x, len + 1);
    }
    void se(int v) { ue(v <= 0 ? uint32_t(-2 * v) : uint32_t(2 * v - 1)); }
    // rbsp_trailing_bits, then emulation prevention for the NAL payload.
    QByteArray finish()
    {
        bit(1);
        while (m_n != 0)
            bit(0);
        QByteArray out;
        int zeros = 0;
        for (char c : std::as_const(m_bytes)) {
            const auto b = uint8_t(c);
            if (zeros >= 2 && b <= 3) {
                out.append(char(3));
                zeros = 0;
            }
            out.append(c);
            zeros = b == 0 ? zeros + 1 : 0;
        }
        return out;
    }

private:
    QByteArray m_bytes;
    uint8_t m_cur = 0;
    int m_n = 0;
};

int optionInt(const QList<QByteArray> &pairs, const char *key, int fallback)
{
    for (const QByteArray &p : pairs) {
        const qsizetype eq = p.indexOf('=');
        if (eq > 0 && p.left(eq) == key) {
            bool ok = false;
            const double v = p.mid(eq + 1).split(':').first().toDouble(&ok);
            return ok ? int(std::lround(v)) : fallback;
        }
    }
    return fallback;
}

} // namespace

ReferenceClip readReferenceClip(const QString &path)
{
    ReferenceClip ref;
    AVFormatContext *raw = nullptr;
    if (openMediaInput(&raw, path) < 0) {
        ref.error = tr("The reference clip could not be opened.");
        return ref;
    }
    AvFormatInputPtr fmt(raw);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0) {
        ref.error = tr("The reference clip could not be read.");
        return ref;
    }
    const int index = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (index < 0) {
        ref.error = tr("The reference clip has no video.");
        return ref;
    }
    const AVStream *stream = fmt->streams[index];
    const AVCodecParameters *par = stream->codecpar;
    if (par->codec_id == AV_CODEC_ID_H264)
        ref.codec = Codec::H264;
    else if (par->codec_id == AV_CODEC_ID_HEVC)
        ref.codec = Codec::Hevc;
    else {
        ref.error = tr("The reference clip is not H.264 or H.265 video.");
        return ref;
    }
    const QByteArray extradata(reinterpret_cast<const char *>(par->extradata), par->extradata_size);
    if (!extradata.isEmpty() && extradata[0] == 1)
        ref.annexBParams = annexBFromCodecConfig(ref.codec, extradata, &ref.lengthSize);
    else if (extradata.startsWith(QByteArray("\0\0", 2)))
        ref.annexBParams = extradata; // already Annex B (transport streams)
    if (ref.annexBParams.isEmpty()) {
        ref.error = tr("The reference clip does not carry its codec settings in a usable form.");
        return ref;
    }
    ref.width = par->width;
    ref.height = par->height;
    ref.rotation = displayRotationOf(stream);
    const AVRational rate = stream->avg_frame_rate.num > 0 ? stream->avg_frame_rate : stream->r_frame_rate;
    ref.fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0;
    return ref;
}

X264Options parseX264Options(const QByteArray &text)
{
    X264Options o;
    if (text.isEmpty())
        return o;
    const QList<QByteArray> pairs = text.simplified().split(' ');
    o.present = true;
    o.cabac = optionInt(pairs, "cabac", 1) != 0;
    o.dct8x8 = optionInt(pairs, "8x8dct", 1) != 0;
    o.refs = std::clamp(optionInt(pairs, "ref", 3), 1, 16);
    o.bframes = std::max(0, optionInt(pairs, "bframes", 3));
    o.bPyramid = optionInt(pairs, "b_pyramid", 2) != 0;
    o.weightP = optionInt(pairs, "weightp", 2) != 0;
    o.weightB = optionInt(pairs, "weightb", 1) != 0;
    o.chromaQpOffset = optionInt(pairs, "chroma_qp_offset", 0);
    const int qp = optionInt(pairs, "qp", -1);
    const int crf = optionInt(pairs, "crf", -1);
    o.qp = qp >= 0 ? qp : crf;
    return o;
}

QByteArray writeH264ParameterSets(const SpsGuess &g)
{
    const int mbW = (g.width + 15) / 16;
    const int mbH = (g.height + 15) / 16;
    const bool high = g.profile >= 100;

    BitWriter sps;
    sps.bits(uint32_t(g.profile), 8);
    // constraint_set1 for baseline marks it constrained-baseline-compatible, as encoders do.
    sps.bits(g.profile == 66 ? 0x40 : 0, 8);
    sps.bits(51, 8); // level 5.1: large enough for any frame size we try
    sps.ue(0);       // seq_parameter_set_id
    if (high) {
        sps.ue(1); // chroma_format_idc 4:2:0
        sps.ue(0); // bit_depth_luma_minus8
        sps.ue(0); // bit_depth_chroma_minus8
        sps.bit(0); // qpprime_y_zero_transform_bypass_flag
        sps.bit(0); // seq_scaling_matrix_present_flag
    }
    sps.ue(uint32_t(g.log2MaxFrameNum - 4));
    sps.ue(uint32_t(g.pocType));
    if (g.pocType == 0)
        sps.ue(uint32_t(g.log2MaxPocLsb - 4));
    sps.ue(uint32_t(g.maxRefFrames));
    sps.bit(0); // gaps_in_frame_num_value_allowed_flag
    sps.ue(uint32_t(mbW - 1));
    sps.ue(uint32_t(mbH - 1));
    sps.bit(1); // frame_mbs_only_flag
    sps.bit(1); // direct_8x8_inference_flag
    const int cropRight = (mbW * 16 - g.width) / 2;
    const int cropBottom = (mbH * 16 - g.height) / 2;
    sps.bit(cropRight || cropBottom);
    if (cropRight || cropBottom) {
        sps.ue(0);
        sps.ue(uint32_t(cropRight));
        sps.ue(0);
        sps.ue(uint32_t(cropBottom));
    }
    // A VUI that only declares the reorder depth. Without it the decoder guesses the depth from
    // the stream and, when a deeper reorder turns up, drops the picture it already passed.
    sps.bit(1); // vui_parameters_present_flag
    sps.bit(0); // aspect_ratio_info_present_flag
    sps.bit(0); // overscan_info_present_flag
    sps.bit(0); // video_signal_type_present_flag
    sps.bit(0); // chroma_loc_info_present_flag
    sps.bit(0); // timing_info_present_flag
    sps.bit(0); // nal_hrd_parameters_present_flag
    sps.bit(0); // vcl_hrd_parameters_present_flag
    sps.bit(0); // pic_struct_present_flag
    sps.bit(1); // bitstream_restriction_flag
    sps.bit(1); // motion_vectors_over_pic_boundaries_flag
    sps.ue(0);  // max_bytes_per_pic_denom: unconstrained
    sps.ue(0);  // max_bits_per_mb_denom: unconstrained
    sps.ue(16); // log2_max_mv_length_horizontal
    sps.ue(16); // log2_max_mv_length_vertical
    sps.ue(uint32_t(g.reorderFrames));
    sps.ue(uint32_t(g.maxRefFrames)); // max_dec_frame_buffering

    BitWriter pps;
    pps.ue(0); // pic_parameter_set_id
    pps.ue(0); // seq_parameter_set_id
    pps.bit(g.cabac);
    pps.bit(0); // bottom_field_pic_order_in_frame_present_flag
    pps.ue(0);  // num_slice_groups_minus1
    pps.ue(uint32_t(std::max(1, g.refs) - 1));
    pps.ue(0); // num_ref_idx_l1_default_active_minus1
    pps.bit(g.weightP);
    pps.bits(uint32_t(g.weightBipred), 2);
    pps.se(g.initQp - 26);
    pps.se(0); // pic_init_qs_minus26
    pps.se(g.chromaQpOffset);
    pps.bit(1); // deblocking_filter_control_present_flag
    pps.bit(0); // constrained_intra_pred_flag
    pps.bit(0); // redundant_pic_cnt_present_flag
    if (high) {
        pps.bit(g.dct8x8);
        pps.bit(0); // pic_scaling_matrix_present_flag
        pps.se(g.chromaQpOffset);
    }

    QByteArray out("\0\0\0\1\x67", 5);
    out += sps.finish();
    out.append("\0\0\0\1\x68", 5);
    out += pps.finish();
    return out;
}

namespace {

// Raw Annex B payload (without SPS/PPS prefix) for the sample units parameter-set probing needs.
struct SampleUnits
{
    std::vector<QByteArray> range; // keys[0]..last
    QByteArray secondKey;          // keys[1], optional
};

QByteArray readUnitAnnexB(RepairFile &file, const CarveResult &carve, const AccessUnit &unit)
{
    QByteArray out;
    for (uint32_t i = unit.firstNal; i < unit.firstNal + unit.nalCount && i < carve.nals.size(); ++i) {
        const CarvedNal &nal = carve.nals[i];
        const QByteArray payload = file.read(nal.offset + carve.lengthSize, nal.available);
        if (payload.isEmpty())
            continue;
        out.append("\0\0\0\1", 4);
        out += payload;
    }
    return out;
}

SampleUnits extractSampleUnits(RepairFile &file, const CarveResult &carve)
{
    SampleUnits sample;
    std::vector<int> keys;
    for (int i = 0; i < int(carve.units.size()) && keys.size() < 2; ++i) {
        if (carve.units[static_cast<size_t>(i)].key && carve.units[static_cast<size_t>(i)].complete)
            keys.push_back(i);
    }
    if (keys.empty())
        return sample;
    // The keyframe and the two pictures after it: a wrong frame_num or POC field width only
    // shows once a predicted picture references the keyframe.
    int last = keys[0];
    while (last + 1 < int(carve.units.size()) && last < keys[0] + 2 && carve.units[static_cast<size_t>(last + 1)].complete
           && !carve.units[static_cast<size_t>(last + 1)].key)
        ++last;
    sample.range.reserve(size_t(last - keys[0] + 1));
    for (int i = keys[0]; i <= last; ++i)
        sample.range.push_back(readUnitAnnexB(file, carve, carve.units[static_cast<size_t>(i)]));
    if (keys.size() > 1)
        sample.secondKey = readUnitAnnexB(file, carve, carve.units[static_cast<size_t>(keys[1])]);
    return sample;
}

bool decodeSampleWithParams(Codec codecType, const SampleUnits &sample, const QByteArray &params,
                            QSize *decodedSize, double *fps)
{
    if (sample.range.empty())
        return false;
    const AVCodec *codec = avcodec_find_decoder(codecType == Codec::Hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
    if (!codec)
        return false;
    AvCodecContextPtr ctx(avcodec_alloc_context3(codec));
    if (!ctx)
        return false;
    ctx->thread_count = 1;
    av_opt_set(ctx.get(), "flags", "+output_corrupt", 0);
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return false;
    AvPacketPtr pkt(av_packet_alloc());
    AvFramePtr frame(av_frame_alloc());
    if (!pkt || !frame)
        return false;

    QSize size;
    int frames = 0;
    auto drain = [&]() -> bool {
        while (true) {
            const int rc = avcodec_receive_frame(ctx.get(), frame.get());
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
                return true;
            if (rc < 0)
                return false;
            const bool damaged = frameLooksDamaged(frame.get());
            ++frames;
            if (size.isEmpty())
                size = QSize(frame->width, frame->height);
            av_frame_unref(frame.get());
            if (damaged)
                return false;
        }
    };
    auto feed = [&](const QByteArray &data) -> bool {
        if (data.isEmpty())
            return true;
        if (av_new_packet(pkt.get(), int(data.size())) < 0)
            return false;
        std::copy(data.cbegin(), data.cend(), reinterpret_cast<char *>(pkt->data));
        int rc = avcodec_send_packet(ctx.get(), pkt.get());
        while (rc == AVERROR(EAGAIN)) {
            if (!drain()) {
                av_packet_unref(pkt.get());
                return false;
            }
            rc = avcodec_send_packet(ctx.get(), pkt.get());
        }
        av_packet_unref(pkt.get());
        if (rc < 0 && rc != AVERROR(EAGAIN))
            return false;
        return drain();
    };

    for (size_t i = 0; i < sample.range.size(); ++i) {
        const QByteArray payload = (i == 0) ? (params + sample.range[0]) : sample.range[i];
        if (!feed(payload))
            return false;
    }
    avcodec_send_packet(ctx.get(), nullptr);
    if (!drain() || frames == 0)
        return false;

    if (!sample.secondKey.isEmpty()) {
        avcodec_flush_buffers(ctx.get());
        frames = 0;
        if (!feed(params + sample.secondKey))
            return false;
        avcodec_send_packet(ctx.get(), nullptr);
        if (!drain() || frames == 0)
            return false;
    }
    if (decodedSize)
        *decodedSize = size;
    if (fps) {
        const AVRational rate = ctx->framerate;
        *fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0;
    }
    return true;
}

} // namespace

bool parameterSetsDecode(RepairFile &file, const CarveResult &carve, const QByteArray &params, QSize *decodedSize,
                         double *fps)
{
    const SampleUnits sample = extractSampleUnits(file, carve);
    return decodeSampleWithParams(carve.codec, sample, params, decodedSize, fps);
}

GuessResult guessH264ParameterSets(RepairFile &file, const CarveResult &carve, QSize size,
                                   const std::atomic<bool> *cancel, const std::function<void(double)> &progress)
{
    GuessResult result;
    if (carve.codec != Codec::H264)
        return result;
    const SampleUnits sample = extractSampleUnits(file, carve);
    if (sample.range.empty())
        return result;
    const X264Options x264 = parseX264Options(carve.x264Options);

    std::vector<QSize> sizes;
    if (!size.isEmpty())
        sizes.push_back(size);
    else
        sizes = {{1920, 1080}, {1280, 720}, {3840, 2160}, {1080, 1920}, {720, 1280}, {2160, 3840},
                 {2560, 1440}, {1440, 1080}, {640, 360},  {640, 480},  {854, 480},  {720, 480},
                 {720, 576}};

    struct Profile { int profile; bool cabac; bool dct8x8; };
    std::vector<Profile> profiles;
    if (x264.present)
        profiles.push_back({x264.dct8x8 ? 100 : (x264.cabac || x264.bframes > 0 ? 77 : 66), x264.cabac, x264.dct8x8});
    else
        profiles = {{100, true, true}, {77, true, false}, {66, false, false}};

    // Common frame_num field widths: x264 (4-9 depending on keyint), Apple (4), Qualcomm and
    // other phone hardware (up to 16).
    static const int kFrameNumBits[] = {4, 5, 6, 7, 8, 9, 16, 10, 11, 12, 13, 14, 15};
    struct Poc { int type; int lsbDelta; };
    static const Poc kPocs[] = {{2, 0}, {0, 1}, {0, 0}, {0, 2}};

    struct Candidate
    {
        QSize expectedSize;
        QByteArray params;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(sizes.size() * profiles.size() * std::size(kFrameNumBits) * std::size(kPocs));
    for (const QSize &s : sizes) {
        for (const Profile &p : profiles) {
            for (int fnBits : kFrameNumBits) {
                for (const Poc &poc : kPocs) {
                    if (poc.type == 0 && fnBits + poc.lsbDelta > 16)
                        continue;
                    // POC type 2 cannot express reordered (B) pictures.
                    if (poc.type == 2 && x264.present && x264.bframes > 0)
                        continue;
                    SpsGuess g;
                    g.width = s.width();
                    g.height = s.height();
                    g.profile = p.profile;
                    g.cabac = p.cabac;
                    g.dct8x8 = p.dct8x8;
                    g.log2MaxFrameNum = fnBits;
                    g.pocType = poc.type;
                    g.log2MaxPocLsb = fnBits + poc.lsbDelta;
                    g.refs = x264.present ? x264.refs : 4;
                    // x264 sizes the DPB beyond "ref=": B-pyramid keeps the reference B-frame
                    // and its anchors, so the SPS says max(ref, 1 + reorder, 4) (encoder/set.c).
                    // Too small a DPB evicts pictures the stream still references.
                    if (x264.present) {
                        const bool pyramid = x264.bPyramid && x264.bframes > 1;
                        const int reorder = pyramid ? 2 : x264.bframes > 0 ? 1 : 0;
                        g.maxRefFrames = std::min(16, std::max({g.refs, 1 + reorder, pyramid ? 4 : 1}));
                        g.reorderFrames = reorder;
                    } else {
                        // Unknown encoder: allow the deepest reorder the DPB permits. Too deep
                        // only delays output; too shallow drops pictures.
                        g.maxRefFrames = g.refs;
                        g.reorderFrames = poc.type == 2 ? 0 : g.refs;
                    }
                    g.weightP = x264.present ? x264.weightP : false;
                    g.weightBipred = x264.present && x264.weightB ? 2 : 0;
                    g.initQp = x264.qp >= 0 ? std::clamp(x264.qp, 0, 51) : 26;
                    g.chromaQpOffset = x264.chromaQpOffset;
                    candidates.push_back({s, writeH264ParameterSets(g)});
                }
            }
        }
    }
    if (candidates.empty())
        return result;

    // Evaluate candidates across worker threads while preserving deterministic priority order:
    // keep the lowest-index match and stop claiming new work past it.
    const size_t total = candidates.size();
    const size_t threads = std::min<size_t>(std::max(1u, std::thread::hardware_concurrency()),
                                            std::min<size_t>(8, total));
    std::atomic<size_t> nextIdx{0};
    std::atomic<size_t> triedCount{0};
    std::atomic<size_t> bestIdx{total};
    std::mutex bestMutex;
    std::mutex progressMutex;
    QByteArray bestParams;
    QSize bestSize;

    auto worker = [&]() {
        while (true) {
            if (cancel && cancel->load(std::memory_order_relaxed))
                return;
            const size_t idx = nextIdx.fetch_add(1, std::memory_order_relaxed);
            if (idx >= bestIdx.load(std::memory_order_acquire))
                return;
            QSize decoded;
            const bool matched = decodeSampleWithParams(Codec::H264, sample, candidates[idx].params, &decoded, nullptr)
                                 && decoded == candidates[idx].expectedSize;
            const size_t done = triedCount.fetch_add(1, std::memory_order_relaxed) + 1;
            if (progress && (matched || (done & 15) == 0 || done == total)) {
                std::lock_guard<std::mutex> lock(progressMutex);
                progress(double(done) / double(total));
            }
            if (matched) {
                std::lock_guard<std::mutex> lock(bestMutex);
                if (idx < bestIdx.load(std::memory_order_relaxed)) {
                    bestParams = candidates[idx].params;
                    bestSize = decoded;
                    bestIdx.store(idx, std::memory_order_release);
                }
                return;
            }
        }
    };

    if (threads <= 1) {
        worker();
    } else {
        std::vector<std::thread> pool;
        pool.reserve(threads);
        for (size_t i = 0; i < threads; ++i)
            pool.emplace_back(worker);
        for (std::thread &t : pool)
            t.join();
    }

    result.tried = int(triedCount.load(std::memory_order_relaxed));
    if (bestIdx.load(std::memory_order_acquire) < total) {
        result.annexBParams = std::move(bestParams);
        result.size = bestSize;
    }
    return result;
}

} // namespace drift::repair
