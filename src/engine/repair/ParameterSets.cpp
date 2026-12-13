#include "engine/repair/ParameterSets.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/media/FfmpegPtr.h"
#include "engine/repair/CarvedDecoder.h"
#include "engine/repair/IsoBmffWalker.h"
#include "engine/repair/RepairFile.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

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

bool parameterSetsDecode(RepairFile &file, const CarveResult &carve, const QByteArray &params, QSize *decodedSize,
                         double *fps)
{
    std::vector<int> keys;
    for (int i = 0; i < int(carve.units.size()) && keys.size() < 2; ++i) {
        if (carve.units[static_cast<size_t>(i)].key && carve.units[static_cast<size_t>(i)].complete)
            keys.push_back(i);
    }
    if (keys.empty())
        return false;
    CarvedDecoder decoder(file, carve.codec, carve.lengthSize, params);
    if (!decoder.open(1))
        return false;

    QSize size;
    bool clean = true;
    auto onFrame = [&](int, const AVFrame *frame, bool damaged) {
        clean = clean && !damaged;
        if (size.isEmpty())
            size = QSize(frame->width, frame->height);
        return true;
    };
    // The keyframe and the two pictures after it: a wrong frame_num or POC field width only
    // shows once a predicted picture references the keyframe.
    int last = keys[0];
    while (last + 1 < int(carve.units.size()) && last < keys[0] + 2 && carve.units[static_cast<size_t>(last + 1)].complete
           && !carve.units[static_cast<size_t>(last + 1)].key)
        ++last;
    const auto first = decoder.decodeRange(carve.nals, carve.units, keys[0], last, onFrame);
    if (first.frames == 0 || first.sendErrors > 0 || !clean)
        return false;
    if (keys.size() > 1) {
        const auto second = decoder.decodeKeys(carve.nals, carve.units, keys[1], keys[1], onFrame);
        if (second.frames == 0 || second.sendErrors > 0 || !clean)
            return false;
    }
    if (decodedSize)
        *decodedSize = size;
    if (fps) {
        const AVRational rate = decoder.frameRate();
        *fps = rate.num > 0 && rate.den > 0 ? av_q2d(rate) : 0;
    }
    return true;
}

GuessResult guessH264ParameterSets(RepairFile &file, const CarveResult &carve, QSize size,
                                   const std::atomic<bool> *cancel, const std::function<void(double)> &progress)
{
    GuessResult result;
    if (carve.codec != Codec::H264)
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

    const int total = int(sizes.size() * profiles.size() * std::size(kFrameNumBits) * std::size(kPocs));
    for (const QSize &s : sizes) {
        for (const Profile &p : profiles) {
            for (int fnBits : kFrameNumBits) {
                for (const Poc &poc : kPocs) {
                    if (cancel && cancel->load(std::memory_order_relaxed))
                        return result;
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
                    const QByteArray params = writeH264ParameterSets(g);
                    ++result.tried;
                    if (progress)
                        progress(double(result.tried) / total);
                    QSize decoded;
                    if (parameterSetsDecode(file, carve, params, &decoded) && decoded == s) {
                        result.annexBParams = params;
                        result.size = decoded;
                        return result;
                    }
                }
            }
        }
    }
    return result;
}

} // namespace drift::repair
