#include "playback/AudioScrubGrain.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

void AudioScrubGrain::cancel()
{
    m_target.store(kNone, std::memory_order_release);
    m_epoch.fetch_add(1, std::memory_order_release);
}

void AudioScrubGrain::render(float *stereo, int frames, int sampleRate, const Mix &mix)
{
    if (m_grainEpoch != m_epoch.load(std::memory_order_acquire))
        m_length = m_played = 0;

    int done = 0;
    while (done < frames && sampleRate > 0) {
        const bool first = m_played >= m_length;
        if (first) {
            const drift::TimeUs target = m_target.exchange(kNone, std::memory_order_acq_rel);
            if (target < 0)
                break;
            // Read after the target: a cancel() that came before the request must not drop it.
            m_grainEpoch = m_epoch.load(std::memory_order_acquire);
            m_startUs = target;
            m_length = sampleRate * kGrainMs / 1000;
            m_played = 0;
        }

        const int count = std::min(frames - done, m_length - m_played);
        float *out = stereo + static_cast<std::ptrdiff_t>(done) * 2;
        mix(m_startUs + static_cast<int64_t>(m_played) * drift::kUsPerSecond / sampleRate, count, first, out);

        const int fadeFrames = std::max(1, sampleRate * kFadeMs / 1000);
        for (int i = 0; i < count; ++i) {
            const int fromEdge = std::min(m_played + i, m_length - 1 - (m_played + i));
            if (fromEdge >= fadeFrames)
                continue;
            const float gain = static_cast<float>(fromEdge) / static_cast<float>(fadeFrames);
            out[i * 2] *= gain;
            out[i * 2 + 1] *= gain;
        }
        m_played += count;
        done += count;
    }
    std::fill(stereo + static_cast<std::ptrdiff_t>(done) * 2, stereo + static_cast<std::ptrdiff_t>(frames) * 2, 0.0f);
}
