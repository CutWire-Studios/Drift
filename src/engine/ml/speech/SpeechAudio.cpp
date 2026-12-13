#include "engine/ml/speech/SpeechAudio.h"

#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/decode/probe/MediaProbe.h"

#include <QDir>
#include <QUuid>
#include <QVector>

namespace drift {

namespace {
// Its own decode cursor, so a transcription scan never fights playback over the same file.
constexpr quint64 kSpeechScanStreamId = 0xA5'11'5C'A4'00'00'00'08ull;
} // namespace

std::vector<float> readMono16k(const QString &path, TimeUs inUs, TimeUs outUs,
                               const std::function<bool(double)> &progress, bool *cancelled)
{
    return readMono(path, inUs, outUs, kSpeechSampleRate, progress, cancelled);
}

std::vector<float> readMono(const QString &path, TimeUs inUs, TimeUs outUs, int sampleRate,
                            const std::function<bool(double)> &progress, bool *cancelled)
{
    if (cancelled)
        *cancelled = false;
    if (outUs < 0) {
        outUs = MediaProbe::probe(path).durationUs;
    }
    std::vector<float> mono;
    if (outUs <= inUs)
        return mono;

    const int chunkFrames = 30 * sampleRate;
    const TimeUs spanUs = outUs - inUs;
    mono.reserve(static_cast<size_t>((spanUs * sampleRate) / kUsPerSecond) + 16);
    QVector<float> stereo;
    TimeUs pos = inUs;
    while (pos < outUs) {
        const int frames = static_cast<int>(
            qMin<int64_t>(chunkFrames, ((outUs - pos) * sampleRate) / kUsPerSecond + 1));
        if (frames <= 0)
            break;
        stereo.resize(static_cast<qsizetype>(frames) * 2);
        const int got = ClipReaderPool::instance().readAudioInterleaved(
            path, kSpeechScanStreamId, pos, frames, sampleRate, stereo.data());
        if (got <= 0)
            break;
        const size_t base = mono.size();
        const size_t gotCount = static_cast<size_t>(got);
        mono.resize(base + gotCount);
        for (size_t i = 0; i < gotCount; ++i)
            mono[base + i] = 0.5f * (stereo[static_cast<qsizetype>(i * 2)] + stereo[static_cast<qsizetype>(i * 2 + 1)]);
        pos += (static_cast<int64_t>(got) * kUsPerSecond) / sampleRate;
        if (progress && !progress(std::min(1.0, static_cast<double>(pos - inUs) / static_cast<double>(spanUs)))) {
            if (cancelled)
                *cancelled = true;
            return {};
        }
    }
    return mono;
}

Expected<QString> writeTempFlac16k(const std::vector<float> &pcm)
{
    const QString path = QDir::temp().filePath(
        QStringLiteral("drift-speech-%1.flac").arg(QUuid::createUuid().toString(QUuid::Id128).left(12)));
    AudioFileWriter writer;
    if (const auto opened = writer.open(path, kSpeechSampleRate, 1); !opened)
        return std::unexpected(opened.error());
    constexpr int kBlock = 1 << 16;
    for (size_t off = 0; off < pcm.size(); off += kBlock) {
        const int n = static_cast<int>(std::min<size_t>(kBlock, pcm.size() - off));
        if (const auto written = writer.writeFrames(pcm.data() + off, n); !written) {
            writer.abort();
            return std::unexpected(written.error());
        }
    }
    if (const auto finished = writer.finish(); !finished)
        return std::unexpected(finished.error());
    return path;
}

} // namespace drift
