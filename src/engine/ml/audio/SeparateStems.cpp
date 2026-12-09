#include "engine/ml/audio/SeparateStems.h"

#include "engine/decode/readers/ClipReaderPool.h"
#include "engine/encode/writers/AudioFileWriter.h"
#include "engine/ml/audio/StemSeparator.h"

#include <QCoreApplication>

#include <algorithm>
#include <vector>

namespace drift {

namespace {

constexpr quint64 kStemSeparationScanStreamId = 0xA5'11'5C'A4'00'00'00'03ull;

// Same context as the strings had in VoiceIsolationController, so their translations carry over.
QString trStemSeparation(const char *text)
{
    return QCoreApplication::translate("VoiceIsolationController", text);
}

} // namespace

Expected<> separateStemRange(const QString &input, TimeUs inUs, TimeUs outUs,
                             const QString &vocalsFlac, const QString &accompanimentFlac,
                             const std::function<bool(double)> &onProgress,
                             const QString &originalFlac)
{
    const auto fail = [&](const QString &message) { return std::unexpected(message); };
    bool cancelled = false;
    const auto report = [&](double fraction) {
        if (onProgress && !onProgress(std::clamp(fraction, 0.0, 1.0)))
            cancelled = true;
        return !cancelled;
    };
    const QString cancelMessage = trStemSeparation("Voice isolation cancelled");

    StemSeparator &ss = StemSeparator::instance();
    if (!report(0.0))
        return fail(cancelMessage);
    if (!ss.available())
        return fail(ss.lastError());

    const int rate = ss.sampleRate();
    const int64_t totalFrames = ((outUs - inUs) * rate) / kUsPerSecond;
    if (totalFrames <= 0)
        return fail(trStemSeparation("Clip is too short to process"));

    if (!report(0.05))
        return fail(cancelMessage);
    std::vector<float> interleaved(size_t(totalFrames) * 2, 0.0f);
    int64_t have = 0;
    const int chunkFrames = rate * 10;
    while (have < totalFrames) {
        const TimeUs at = inUs + TimeUs((have * kUsPerSecond) / rate);
        const int want = int(std::min<int64_t>(chunkFrames, totalFrames - have));
        const int got = ClipReaderPool::instance().readAudioInterleaved(
            input, kStemSeparationScanStreamId, at, want, rate, interleaved.data() + size_t(have) * 2);
        if (got <= 0)
            break;
        have += got;
        if (!report(0.05 + 0.20 * double(have) / double(totalFrames)))
            return fail(cancelMessage);
    }
    if (have <= 0)
        return fail(trStemSeparation("No audio decoded"));
    interleaved.resize(size_t(have) * 2);

    // Written before the model runs so a cancel still leaves nothing half-made.
    if (!originalFlac.isEmpty()) {
        AudioFileWriter orig;
        if (const auto opened = orig.open(originalFlac, rate, 2); !opened)
            return fail(opened.error());
        auto written = orig.writeFrames(interleaved.data(), int(have));
        if (written)
            written = orig.finish();
        if (!written) {
            orig.abort();
            return fail(written.error());
        }
    }

    // The separator works channel by channel, so the interleaved decode is split apart here
    // rather than inside it.
    std::vector<std::vector<float>> channels(2);
    channels[0].reserve(size_t(have));
    channels[1].reserve(size_t(have));
    for (int64_t i = 0; i < have; ++i) {
        channels[0].push_back(interleaved[size_t(i) * 2]);
        channels[1].push_back(interleaved[size_t(i) * 2 + 1]);
    }

    const std::vector<std::vector<std::vector<float>>> stems =
        ss.separate(channels, [&](double f) { return report(0.25 + 0.70 * f); });
    if (stems.empty())
        return fail(cancelled ? cancelMessage : ss.lastError());

    if (!report(0.95))
        return fail(cancelMessage);

    const auto writeStem = [&](const QString &path, size_t stemIndex) -> Expected<> {
        if (path.isEmpty())
            return {};
        AudioFileWriter writer;
        if (const auto opened = writer.open(path, rate, 2); !opened)
            return opened;
        std::vector<float> reinterleaved;
        reinterleaved.reserve(size_t(have) * 2);
        for (int64_t i = 0; i < have; ++i) {
            reinterleaved.push_back(stems[stemIndex][0][size_t(i)]);
            reinterleaved.push_back(stems[stemIndex][1][size_t(i)]);
        }
        auto written = writer.writeFrames(reinterleaved.data(), int(have));
        if (written)
            written = writer.finish();
        if (!written) {
            writer.abort();
            return written;
        }
        return {};
    };

    if (const auto result = writeStem(vocalsFlac, 0); !result)
        return result;
    if (const auto result = writeStem(accompanimentFlac, 1); !result)
        return result;

    report(1.0);
    return {};
}

} // namespace drift
