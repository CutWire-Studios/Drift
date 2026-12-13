#include "engine/encode/writers/AudioFileWriter.h"

#include "engine/media/FfmpegPtr.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QUuid>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
}

#include <algorithm>
#include <cmath>
#include <vector>

namespace drift {

namespace {

int16_t toS16(float sample)
{
    // Clamp before scaling: denoising is a gain change, and a clip that was already near full
    // scale can come back over it.
    const float clamped = std::clamp(sample, -1.0f, 1.0f);
    return int16_t(std::lround(clamped * 32767.0f));
}

} // namespace

struct AudioFileWriter::Impl
{
    AvFormatOutputPtr fmt;
    AvCodecContextPtr ctx;
    AVStream *stream = nullptr;
    AvFramePtr frame;
    AvPacketPtr pkt;

    QString path;
    QString tmpPath;
    int channels = 2;
    int frameSize = 4608;
    int64_t nextPts = 0;
    bool finished = false;

    // Partial encoder frame: callers write whatever block size suits them, the encoder wants a
    // fixed one.
    std::vector<float> pending;

    Expected<> drainPackets();
    Expected<> encodeOneFrame(const float *interleaved);
    void teardown();
};

Expected<> AudioFileWriter::Impl::drainPackets()
{
    for (;;) {
        const int rc = avcodec_receive_packet(ctx.get(), pkt.get());
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
            return {};
        if (rc < 0)
            return std::unexpected(QStringLiteral("Failed to read an encoded audio packet"));
        av_packet_rescale_ts(pkt.get(), ctx->time_base, stream->time_base);
        pkt->stream_index = stream->index;
        const int wrc = av_interleaved_write_frame(fmt.get(), pkt.get());
        av_packet_unref(pkt.get());
        if (wrc < 0)
            return std::unexpected(QStringLiteral("Failed to write an audio packet"));
    }
}

Expected<> AudioFileWriter::Impl::encodeOneFrame(const float *interleaved)
{
    if (av_frame_make_writable(frame.get()) < 0)
        return std::unexpected(QStringLiteral("Audio frame not writable"));

    auto *out = reinterpret_cast<int16_t *>(frame->data[0]);
    for (int i = 0; i < frameSize * channels; ++i)
        out[i] = toS16(interleaved[i]);

    frame->pts = nextPts;
    nextPts += frameSize;

    if (avcodec_send_frame(ctx.get(), frame.get()) < 0)
        return std::unexpected(QStringLiteral("Audio encoder rejected a frame"));
    return drainPackets();
}

void AudioFileWriter::Impl::teardown()
{
    frame.reset();
    pkt.reset();
    ctx.reset();
    fmt.reset();
    stream = nullptr;
}

AudioFileWriter::AudioFileWriter() : d(std::make_unique<Impl>()) {}

AudioFileWriter::~AudioFileWriter()
{
    abort();
}

Expected<> AudioFileWriter::open(const QString &path, int sampleRate, int channels)
{
    auto fail = [&](const QString &message) {
        d->teardown();
        return std::unexpected(message);
    };

    if (sampleRate <= 0 || channels <= 0)
        return fail(QStringLiteral("Invalid audio format"));

    d->teardown();
    d->path = path;
    // Same temp-then-rename discipline as MatteWriter and Exporter: a cancelled run must not leave
    // a file that looks like a finished render.
    d->tmpPath = path + QStringLiteral(".part");
    d->channels = channels;
    d->nextPts = 0;
    d->finished = false;
    d->pending.clear();
    if (QFile::exists(d->tmpPath))
        QFile::remove(d->tmpPath);

    const QByteArray tmpUtf8 = d->tmpPath.toUtf8();
    AVFormatContext *rawFmt = nullptr;
    avformat_alloc_output_context2(&rawFmt, nullptr, "flac", tmpUtf8.constData());
    d->fmt.reset(rawFmt);
    if (!d->fmt)
        return fail(QStringLiteral("Could not create the audio container"));

    const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_FLAC);
    if (!codec)
        return fail(QStringLiteral("FLAC encoder not available"));

    d->stream = avformat_new_stream(d->fmt.get(), nullptr);
    if (!d->stream)
        return fail(QStringLiteral("Could not create the audio stream"));

    d->ctx.reset(avcodec_alloc_context3(codec));
    if (!d->ctx)
        return fail(QStringLiteral("Could not allocate the audio encoder"));

    d->ctx->sample_fmt = AV_SAMPLE_FMT_S16;
    d->ctx->sample_rate = sampleRate;
    av_channel_layout_default(&d->ctx->ch_layout, channels);
    d->ctx->time_base = AVRational{1, sampleRate};
    if (d->fmt->oformat->flags & AVFMT_GLOBALHEADER)
        d->ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(d->ctx.get(), codec, nullptr) < 0)
        return fail(QStringLiteral("Could not open the FLAC encoder"));

    avcodec_parameters_from_context(d->stream->codecpar, d->ctx.get());
    d->stream->time_base = d->ctx->time_base;
    d->frameSize = d->ctx->frame_size > 0 ? d->ctx->frame_size : 4608;

    if (!(d->fmt->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&d->fmt->pb, tmpUtf8.constData(), AVIO_FLAG_WRITE) < 0)
            return fail(QStringLiteral("Could not open the audio file for writing"));
    }

    if (avformat_write_header(d->fmt.get(), nullptr) < 0)
        return fail(QStringLiteral("Could not write the audio header"));

    d->pkt.reset(av_packet_alloc());
    d->frame.reset(av_frame_alloc());
    if (!d->pkt || !d->frame)
        return fail(QStringLiteral("Could not allocate audio buffers"));

    d->frame->format = AV_SAMPLE_FMT_S16;
    d->frame->sample_rate = sampleRate;
    av_channel_layout_copy(&d->frame->ch_layout, &d->ctx->ch_layout);
    d->frame->nb_samples = d->frameSize;
    if (av_frame_get_buffer(d->frame.get(), 0) < 0)
        return fail(QStringLiteral("Could not allocate the audio frame"));

    d->pending.reserve(size_t(d->frameSize) * size_t(channels));
    return {};
}

Expected<> AudioFileWriter::writeFrames(const float *interleaved, int frames)
{
    if (!d->ctx || !d->frame)
        return std::unexpected(QStringLiteral("Audio writer is not open"));
    if (frames <= 0)
        return {};

    d->pending.insert(d->pending.end(), interleaved, interleaved + size_t(frames) * size_t(d->channels));

    const size_t block = size_t(d->frameSize) * size_t(d->channels);
    size_t offset = 0;
    while (d->pending.size() - offset >= block) {
        if (const auto result = d->encodeOneFrame(d->pending.data() + offset); !result)
            return result;
        offset += block;
    }
    d->pending.erase(d->pending.begin(), d->pending.begin() + static_cast<std::ptrdiff_t>(offset));
    return {};
}

Expected<> AudioFileWriter::finish()
{
    if (d->finished)
        return {};
    if (!d->ctx || !d->fmt)
        return std::unexpected(QStringLiteral("Audio writer is not open"));

    // Zero-pad the last partial frame. FLAC is exact, so this lengthens the file by under a frame;
    // the clip's own duration is what bounds playback.
    if (!d->pending.empty()) {
        d->pending.resize(size_t(d->frameSize) * size_t(d->channels), 0.0f);
        if (const auto result = d->encodeOneFrame(d->pending.data()); !result)
            return result;
        d->pending.clear();
    }

    if (avcodec_send_frame(d->ctx.get(), nullptr) < 0)
        return std::unexpected(QStringLiteral("Could not flush the audio encoder"));
    if (const auto result = d->drainPackets(); !result)
        return result;
    if (av_write_trailer(d->fmt.get()) < 0)
        return std::unexpected(QStringLiteral("Could not write the audio trailer"));

    d->teardown();

    if (QFile::exists(d->path))
        QFile::remove(d->path);
    if (!QFile::rename(d->tmpPath, d->path))
        return std::unexpected(QStringLiteral("Could not move the audio file into place"));

    d->finished = true;
    d->pending.clear();
    d->nextPts = 0;
    return {};
}

void AudioFileWriter::abort()
{
    d->teardown();
    if (!d->tmpPath.isEmpty() && QFile::exists(d->tmpPath))
        QFile::remove(d->tmpPath);
    d->tmpPath.clear();
    d->pending.clear();
    d->nextPts = 0;
    d->finished = false;
}

QString denoiseCacheDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty())
        return {};
    const QString dir = QDir(base).filePath(QStringLiteral("denoised"));
    QDir().mkpath(dir);
    return dir;
}

QString generatedAudioDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty())
        return {};
    const QString dir = QDir(base).filePath(QStringLiteral("generated-audio"));
    QDir().mkpath(dir);
    return dir;
}

void sweepStaleVoiceovers()
{
    const QString path = generatedAudioDir();
    if (path.isEmpty())
        return;
    QDir dir(path);
    const QStringList stale = dir.entryList({QStringLiteral("*.flac.part")}, QDir::Files);
    for (const QString &name : stale)
        QFile::remove(dir.filePath(name));
}

QString newVoiceoverPath()
{
    sweepStaleVoiceovers();
    const QString dir = generatedAudioDir();
    if (dir.isEmpty())
        return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return QDir(dir).filePath(QStringLiteral("voiceover-") + id + QStringLiteral(".flac"));
}

QString newDenoisePath(const QString &suffix)
{
    const QString dir = denoiseCacheDir();
    if (dir.isEmpty())
        return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return QDir(dir).filePath(id + suffix + QStringLiteral(".flac"));
}

void sweepDenoisePreviews()
{
    const QString path = denoiseCacheDir();
    if (path.isEmpty())
        return;
    QDir dir(path);
    const QStringList stale =
        dir.entryList({QStringLiteral("*-preview.flac"), QStringLiteral("*-original.flac"),
                       QStringLiteral("*.flac.part")},
                      QDir::Files);
    for (const QString &name : stale)
        QFile::remove(dir.filePath(name));
}

QString stemsCacheDir()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty())
        return {};
    const QString dir = QDir(base).filePath(QStringLiteral("stems"));
    QDir().mkpath(dir);
    return dir;
}

QString newStemPath(const QString &suffix)
{
    const QString dir = stemsCacheDir();
    if (dir.isEmpty())
        return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return QDir(dir).filePath(id + suffix + QStringLiteral(".flac"));
}

void sweepStemPreviews()
{
    const QString path = stemsCacheDir();
    if (path.isEmpty())
        return;
    QDir dir(path);
    // Every audition snippet carries a "-preview-" suffix; a committed render has none, and is
    // referenced by a clip in a saved project.
    const QStringList stale =
        dir.entryList({QStringLiteral("*-preview-*.flac"), QStringLiteral("*.flac.part")},
                      QDir::Files);
    for (const QString &name : stale)
        QFile::remove(dir.filePath(name));
}

} // namespace drift
