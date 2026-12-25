#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QString>

#include <functional>
#include <vector>

namespace drift {

constexpr int kSpeechSampleRate = 16000;

// Decodes [inUs, outUs) of `path` to 16 kHz mono float, the input every speech model here takes.
// `progress` gets 0–1 and returns false to cancel; a cancelled read returns an empty buffer and
// sets *cancelled. outUs < 0 reads to the end of the file.
std::vector<float> readMono16k(const QString &path, TimeUs inUs, TimeUs outUs,
                               const std::function<bool(double)> &progress = {},
                               bool *cancelled = nullptr);

// The same read at an arbitrary rate, for models that want something other than 16 kHz
// (Chatterbox's speech encoder takes 24 kHz).
std::vector<float> readMono(const QString &path, TimeUs inUs, TimeUs outUs, int sampleRate,
                            const std::function<bool(double)> &progress = {},
                            bool *cancelled = nullptr);

// Writes 16 kHz mono PCM to a FLAC file in the temp directory for upload.
[[nodiscard]] Expected<QString> writeTempFlac16k(const std::vector<float> &pcm);

inline TimeUs speechSamplesToUs(size_t samples)
{
    return static_cast<TimeUs>((static_cast<int64_t>(samples) * kUsPerSecond) / kSpeechSampleRate);
}

inline size_t speechUsToSamples(TimeUs us)
{
    return us <= 0 ? 0 : static_cast<size_t>((us * kSpeechSampleRate) / kUsPerSecond);
}

} // namespace drift
