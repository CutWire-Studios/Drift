#include "engine/repair/RepairExport.h"

#include "engine/decode/probe/MediaProbe.h"
#include "engine/encode/MediaEditor.h"
#include "engine/media/FfmpegPtr.h"
#include "engine/media/thumbnails/MediaThumbnail.h"
#include "engine/repair/CarvedDecoder.h"
#include "engine/repair/RepairFile.h"

extern "C" {
#include <libavutil/display.h>
#include <libavutil/opt.h>
}

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace drift::repair {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("MediaRepair", text);
}

bool isVideo(SpanKind k)
{
    return k == SpanKind::VideoKey || k == SpanKind::VideoP || k == SpanKind::VideoB;
}

using FrameFn = std::function<bool(int frame, const AVFrame *picture, bool damaged)>;

// Decodes frames [first, last] of a file that opens, through its own demuxer, starting from the
// keyframe before `first`. Frames are matched to index spans by packet position.
Expected<> decodeIndexed(const FileReport &report, int first, int last, bool keysOnly, const FrameFn &onFrame,
                         const std::atomic<bool> *cancel)
{
    std::unordered_map<int64_t, std::pair<int, bool>> frameAt; // packet pos -> frame, key
    int64_t seekUs = INT64_MIN;
    int64_t lastPos = -1;
    {
        std::vector<const Span *> frames;
        for (const Span &s : report.indexSpans) {
            if (isVideo(s.kind) && s.frame >= 0) {
                if (size_t(s.frame) >= frames.size())
                    frames.resize(size_t(s.frame) + 1, nullptr);
                frames[size_t(s.frame)] = &s;
            }
        }
        if (frames.empty())
            return std::unexpected(tr("This file has no video frames to export."));
        last = last < 0 ? int(frames.size()) - 1 : std::min(last, int(frames.size()) - 1);
        for (int f = first; f >= 0; --f) {
            if (frames[size_t(f)] && frames[size_t(f)]->kind == SpanKind::VideoKey) {
                seekUs = frames[size_t(f)]->ptsUs;
                break;
            }
        }
        for (int f = std::max(0, first); f <= last; ++f) {
            if (const Span *s = frames[size_t(f)]) {
                frameAt[s->offset] = {f, s->kind == SpanKind::VideoKey};
                lastPos = std::max(lastPos, s->offset);
            }
        }
    }

    AVFormatContext *raw = nullptr;
    if (openMediaInput(&raw, report.path) < 0)
        return std::unexpected(tr("The file could not be opened."));
    AvFormatInputPtr fmt(raw);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0)
        return std::unexpected(tr("The file could not be read."));
    const int index = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (index < 0)
        return std::unexpected(tr("This file has no video frames to export."));
    AVStream *stream = fmt->streams[index];
    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    AvCodecContextPtr ctx(codec ? avcodec_alloc_context3(codec) : nullptr);
    if (!ctx || avcodec_parameters_to_context(ctx.get(), stream->codecpar) < 0)
        return std::unexpected(tr("Drift has no decoder for this video."));
    ctx->pkt_timebase = stream->time_base;
    ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE;
    av_opt_set(ctx.get(), "flags", "+output_corrupt", 0);
    if (keysOnly)
        ctx->skip_frame = AVDISCARD_NONKEY;
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return std::unexpected(tr("Drift has no decoder for this video."));

    if (seekUs != INT64_MIN && seekUs > 0)
        av_seek_frame(fmt.get(), index, av_rescale_q(seekUs, AVRational{1, 1'000'000}, stream->time_base),
                      AVSEEK_FLAG_BACKWARD);

    AvPacketPtr packet(av_packet_alloc());
    AvFramePtr frame(av_frame_alloc());
    bool stop = false;
    auto receive = [&] {
        while (!stop && avcodec_receive_frame(ctx.get(), frame.get()) >= 0) {
            const int64_t pos = reinterpret_cast<intptr_t>(frame->opaque) - 1;
            const auto it = frameAt.find(pos);
            if (it != frameAt.end() && (!keysOnly || it->second.second))
                stop = !onFrame(it->second.first, frame.get(), frameLooksDamaged(frame.get()));
            av_frame_unref(frame.get());
        }
    };
    while (!stop && av_read_frame(fmt.get(), packet.get()) >= 0) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return std::unexpected(tr("Cancelled"));
        if (packet->stream_index == index) {
            packet->opaque = reinterpret_cast<void *>(intptr_t(packet->pos + 1));
            const bool done = packet->pos >= lastPos;
            while (avcodec_send_packet(ctx.get(), packet.get()) == AVERROR(EAGAIN) && !stop)
                receive();
            receive();
            if (done) {
                av_packet_unref(packet.get());
                break;
            }
        }
        av_packet_unref(packet.get());
    }
    if (!stop) {
        avcodec_send_packet(ctx.get(), nullptr);
        receive();
    }
    return {};
}

Expected<> decodeCarved(const FileReport &report, int first, int last, bool keysOnly, const FrameFn &onFrame,
                        const std::atomic<bool> *cancel)
{
    if (report.annexBParams.isEmpty())
        return std::unexpected(tr("The recovered frames can't be decoded until a reference clip is chosen."));
    if (report.units.empty())
        return std::unexpected(tr("No frames were recovered from this file."));
    RepairFile file(report.path);
    CarvedDecoder decoder(file, report.codec, report.nalLengthSize, report.annexBParams);
    if (!decoder.open())
        return std::unexpected(tr("Drift has no decoder for this video."));
    last = last < 0 ? int(report.units.size()) - 1 : last;
    bool stopped = false;
    auto filter = [&](int unit, const AVFrame *picture, bool damaged) {
        if (unit < first || unit > last)
            return true;
        if (!onFrame(unit, picture, damaged)) {
            stopped = true;
            return false;
        }
        return true;
    };
    if (keysOnly)
        decoder.decodeKeys(report.nals, report.units, first, last, filter, cancel);
    else
        decoder.decodeRange(report.nals, report.units, first, last, filter, cancel);
    if (cancel && cancel->load(std::memory_order_relaxed))
        return std::unexpected(tr("Cancelled"));
    return {};
}

Expected<> forEachFrame(const FileReport &report, int first, int last, bool keysOnly, const FrameFn &onFrame,
                        const std::atomic<bool> *cancel)
{
    first = std::max(0, first);
    if (report.carved)
        return decodeCarved(report, first, last, keysOnly, onFrame, cancel);
    return decodeIndexed(report, first, last, keysOnly, onFrame, cancel);
}

QImage toImage(const AVFrame *frame, int rotation, int maxEdge, SwsContextPtr &sws)
{
    int w = frame->width;
    int h = frame->height;
    if (frame->sample_aspect_ratio.num > 0 && frame->sample_aspect_ratio.den > 0)
        w = int(std::lround(w * av_q2d(frame->sample_aspect_ratio)));
    if (rotation == 90 || rotation == 270)
        std::swap(w, h);
    if (maxEdge > 0 && std::max(w, h) > maxEdge) {
        const double scale = double(maxEdge) / std::max(w, h);
        w = std::max(2, int(std::lround(w * scale)));
        h = std::max(2, int(std::lround(h * scale)));
    }
    return frameToImage(frame, w, h, sws, rotation);
}

int countFrames(const FileReport &report, int first, int last, bool keysOnly)
{
    int n = 0;
    if (report.carved) {
        last = last < 0 ? int(report.units.size()) - 1 : last;
        for (int i = first; i <= last && i < int(report.units.size()); ++i)
            n += !keysOnly || report.units[size_t(i)].key;
        return n;
    }
    for (const Span &s : report.indexSpans) {
        if (isVideo(s.kind) && s.frame >= first && (last < 0 || s.frame <= last))
            n += !keysOnly || s.kind == SpanKind::VideoKey;
    }
    return n;
}

} // namespace

Expected<QStringList> exportFrames(const FileReport &report, const FrameExportRequest &request,
                                   const std::atomic<bool> *cancel, const std::function<void(double)> &progress)
{
    const QString ext = request.format == QLatin1String("jpg") ? QStringLiteral("jpg") : QStringLiteral("png");
    if (!QDir().mkpath(request.directory))
        return std::unexpected(tr("The output folder could not be created."));
    const int total = std::max(1, countFrames(report, request.firstFrame, request.lastFrame, request.keysOnly));
    QStringList written;
    QString writeError;
    SwsContextPtr sws;
    const auto rc = forEachFrame(report, request.firstFrame, request.lastFrame, request.keysOnly,
                                 [&](int frame, const AVFrame *picture, bool damaged) {
                                     const QImage image = toImage(picture, report.rotation, 0, sws);
                                     QString name = QStringLiteral("%1_%2").arg(request.baseName).arg(frame, 6, 10, QLatin1Char('0'));
                                     if (damaged)
                                         name += QStringLiteral("_damaged");
                                     const QString path = QDir(request.directory).filePath(name + QLatin1Char('.') + ext);
                                     if (image.isNull() || !image.save(path, ext == QLatin1String("jpg") ? "JPG" : "PNG", 95)) {
                                         writeError = tr("Could not write %1.").arg(QDir::toNativeSeparators(path));
                                         return false;
                                     }
                                     written << path;
                                     if (progress)
                                         progress(double(written.size()) / total);
                                     return true;
                                 },
                                 cancel);
    if (!rc)
        return std::unexpected(rc.error());
    if (!writeError.isEmpty())
        return std::unexpected(writeError);
    if (written.isEmpty())
        return std::unexpected(tr("None of the chosen frames could be decoded."));
    return written;
}

Expected<QImage> decodeFrame(const FileReport &report, int frame, int maxEdge, const std::atomic<bool> *cancel)
{
    QImage image;
    SwsContextPtr sws;
    const auto rc = forEachFrame(report, frame, frame, false,
                                 [&](int f, const AVFrame *picture, bool) {
                                     if (f != frame)
                                         return true;
                                     image = toImage(picture, report.rotation, maxEdge, sws);
                                     return false;
                                 },
                                 cancel);
    if (!rc)
        return std::unexpected(rc.error());
    if (image.isNull())
        return std::unexpected(tr("This frame could not be decoded."));
    return image;
}

Expected<> rebuildClip(const FileReport &report, const QString &output, double fps, const std::atomic<bool> *cancel,
                       const std::function<void(double)> &progress)
{
    if (!report.carved || report.units.empty())
        return std::unexpected(tr("There are no recovered frames to rebuild a clip from."));
    if (report.annexBParams.isEmpty())
        return std::unexpected(tr("The recovered frames can't be decoded until a reference clip is chosen."));
    if (fps <= 0)
        fps = report.fps > 0 ? report.fps : 30.0;
    const int total = int(report.units.size());
    int firstKey = 0;
    while (firstKey < total && !report.units[size_t(firstKey)].key)
        ++firstKey;
    if (firstKey == total)
        return std::unexpected(tr("No keyframe was recovered, so no clip can be rebuilt."));

    RepairFile file(report.path);
    CarvedDecoder decoder(file, report.codec, report.nalLengthSize, report.annexBParams);
    if (!decoder.open())
        return std::unexpected(tr("Drift has no decoder for this video."));

    // 1. The carved stream has no timestamps. Decoding it once gives the display order, from
    //    which presentation times follow even with reordered (B) pictures.
    std::vector<int> displayIndex(size_t(total), -1);
    int shown = 0;
    decoder.decodeRange(report.nals, report.units, firstKey, total - 1,
                        [&](int unit, const AVFrame *, bool) {
                            if (unit >= 0 && unit < total && displayIndex[size_t(unit)] < 0
                                && report.units[size_t(unit)].complete) {
                                displayIndex[size_t(unit)] = shown++;
                                if (progress && (shown & 31) == 0)
                                    progress(0.5 * double(unit) / total);
                            }
                            return true;
                        },
                        cancel);
    if (cancel && cancel->load(std::memory_order_relaxed))
        return std::unexpected(tr("Cancelled"));
    if (shown == 0)
        return std::unexpected(tr("None of the recovered frames could be decoded."));
    std::vector<int> keep; // units to write, decode order
    int delay = 0;
    for (int i = firstKey; i < total; ++i) {
        if (displayIndex[size_t(i)] < 0)
            continue;
        delay = std::max(delay, int(keep.size()) - displayIndex[size_t(i)]);
        keep.push_back(i);
    }

    // 2. Mux the units as they are. The MP4 muxer turns Annex B packets and parameter sets into
    //    its own length-prefixed form.
    const QString tmp = output + QStringLiteral(".part");
    AVFormatContext *rawOut = nullptr;
    avformat_alloc_output_context2(&rawOut, nullptr, "mp4", tmp.toUtf8().constData());
    AvFormatOutputPtr out(rawOut);
    if (!out)
        return std::unexpected(tr("Could not create the output file."));
    AVStream *ost = avformat_new_stream(out.get(), nullptr);
    if (!ost)
        return std::unexpected(tr("Could not create the output file."));
    const AVRational rate = av_d2q(fps, 1'000'000);
    AVCodecParameters *par = ost->codecpar;
    par->codec_type = AVMEDIA_TYPE_VIDEO;
    par->codec_id = report.codec == Codec::Hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
    par->width = report.width;
    par->height = report.height;
    par->extradata = static_cast<uint8_t *>(av_mallocz(size_t(report.annexBParams.size()) + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!par->extradata)
        return std::unexpected(tr("Could not create the output file."));
    std::copy(report.annexBParams.cbegin(), report.annexBParams.cend(), reinterpret_cast<char *>(par->extradata));
    par->extradata_size = int(report.annexBParams.size());
    ost->time_base = av_inv_q(rate);
    ost->avg_frame_rate = rate;
    if (report.rotation != 0) {
        // Phones store portrait video sideways plus a rotation tag; the carved stream lost the tag,
        // the reference clip had it. _set takes the clockwise angle displayRotationOf returns, so
        // it is passed unnegated (as in ProxyEncoder).
        auto *matrix = static_cast<int32_t *>(av_malloc(9 * sizeof(int32_t)));
        if (matrix) {
            av_display_rotation_set(matrix, double(report.rotation));
            if (!av_packet_side_data_add(&par->coded_side_data, &par->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX,
                                         matrix, 9 * sizeof(int32_t), 0))
                av_free(matrix);
        }
    }
    if (avio_open(&out->pb, tmp.toUtf8().constData(), AVIO_FLAG_WRITE) < 0)
        return std::unexpected(tr("Could not write the output file."));
    const AVRational unitBase = av_inv_q(rate);
    auto fail = [&](const QString &message) {
        out.reset();
        QFile::remove(tmp);
        return std::unexpected(message);
    };
    if (avformat_write_header(out.get(), nullptr) < 0)
        return fail(tr("Could not write the output file."));

    AvPacketPtr packet(av_packet_alloc());
    for (size_t k = 0; k < keep.size(); ++k) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            return fail(tr("Cancelled"));
        const AccessUnit &a = report.units[size_t(keep[k])];
        const QByteArray data = decoder.annexB(report.nals, a);
        if (av_new_packet(packet.get(), int(data.size())) < 0)
            return fail(tr("Could not write the output file."));
        std::copy(data.cbegin(), data.cend(), reinterpret_cast<char *>(packet->data));
        packet->stream_index = ost->index;
        packet->pts = av_rescale_q(displayIndex[size_t(keep[k])], unitBase, ost->time_base);
        packet->dts = av_rescale_q(int64_t(k) - delay, unitBase, ost->time_base);
        packet->duration = av_rescale_q(1, unitBase, ost->time_base);
        if (a.key)
            packet->flags |= AV_PKT_FLAG_KEY;
        if (av_interleaved_write_frame(out.get(), packet.get()) < 0)
            return fail(tr("Could not write the output file."));
        if (progress && (k & 31) == 0)
            progress(0.5 + 0.5 * double(k) / double(keep.size()));
    }
    if (av_write_trailer(out.get()) < 0)
        return fail(tr("Could not write the output file."));
    out.reset();
    QFile::remove(output);
    if (!QFile::rename(tmp, output)) {
        QFile::remove(tmp);
        return std::unexpected(tr("Could not write the output file."));
    }
    if (progress)
        progress(1.0);
    return {};
}

CleanRange longestCleanRange(const FileReport &report)
{
    struct Frame { int frame; int64_t pts; bool key; bool bad; };
    std::vector<Frame> frames;
    int64_t minPts = INT64_MAX;
    for (const Span &s : report.indexSpans) {
        if (!isVideo(s.kind) || s.frame < 0 || s.ptsUs == INT64_MIN)
            continue;
        const bool bad = s.health == SpanHealth::Error || s.health == SpanHealth::Concealed
                         || (s.flags & SpanFlag::PastEof);
        frames.push_back({s.frame, s.ptsUs, s.kind == SpanKind::VideoKey, bad});
        minPts = std::min(minPts, s.ptsUs);
    }
    std::sort(frames.begin(), frames.end(), [](const Frame &a, const Frame &b) { return a.frame < b.frame; });
    if (frames.empty())
        return {};
    const int64_t frameUs = report.fps > 0 ? int64_t(1e6 / report.fps) : 33'333;

    CleanRange best;
    size_t i = 0;
    while (i < frames.size()) {
        if (!frames[i].key || frames[i].bad) {
            ++i;
            continue;
        }
        // A clean run: from this keyframe to the first damaged frame in decode order. Anything
        // shown at or after the earliest damaged picture is cut.
        size_t j = i;
        int64_t maxPts = frames[i].pts;
        while (j < frames.size() && !frames[j].bad) {
            maxPts = std::max(maxPts, frames[j].pts);
            ++j;
        }
        int64_t out = maxPts + frameUs;
        if (j < frames.size()) {
            int64_t firstBadShown = INT64_MAX;
            for (size_t k = j; k < frames.size(); ++k)
                firstBadShown = std::min(firstBadShown, frames[k].pts);
            out = std::min(out, firstBadShown);
        }
        const CleanRange run{frames[i].pts - minPts, out - minPts};
        if (run.outUs - run.inUs > best.outUs - best.inUs)
            best = run;
        i = j;
    }
    return best;
}

Expected<> trimToCleanRange(const FileReport &report, const QString &output, CleanRange range,
                            const std::function<bool(double)> &progress)
{
    if (range.isEmpty())
        return std::unexpected(tr("No clean stretch of video was found to keep."));
    TimeUs actualIn = 0;
    return remuxRange(report.path, output, range.inUs, range.outUs, &actualIn, progress);
}

} // namespace drift::repair
