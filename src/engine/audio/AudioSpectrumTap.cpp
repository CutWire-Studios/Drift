#include "engine/audio/AudioSpectrumTap.h"

#include <QHash>

#include <cmath>

namespace drift {

// Not a clip id, which is always a UUID.
const QString AudioSpectrumTap::kMasterBus = QStringLiteral("__master_bus__");

quint64 AudioSpectrumTap::idOf(const QString &clipId)
{
    return static_cast<quint64>(qHash(clipId)) | 1; // zero means off
}

void AudioSpectrumTap::setTarget(const QString &clipId)
{
    if (clipId.isEmpty()) {
        m_target.store(0, std::memory_order_release);
        return;
    }
    // Kept until the mixer goes away: freeing it would need the audio thread's agreement.
    if (!m_ring)
        m_ring = std::make_unique<std::atomic<float>[]>(kSize);
    m_target.store(idOf(clipId), std::memory_order_release);
}

void AudioSpectrumTap::write(const float *interleavedStereo, int frames, TimeUs timelineStartUs, int sampleRate)
{
    const uint64_t start = m_written.load(std::memory_order_relaxed);
    const uint64_t anchor = m_anchorSample.load(std::memory_order_relaxed);
    const int rate = m_sampleRate.load(std::memory_order_relaxed);
    const TimeUs expected = rate > 0 ? m_anchorUs.load(std::memory_order_relaxed)
                                           + static_cast<TimeUs>(start - anchor) * kUsPerSecond / rate
                                     : 0;
    // A seek, a loop, another clip or another rate starts a new stretch.
    if (rate != sampleRate || std::abs(expected - timelineStartUs) > 2000) {
        const uint32_t sequence = m_sequence.load(std::memory_order_relaxed);
        m_sequence.store(sequence + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        m_anchorSample.store(start, std::memory_order_relaxed);
        m_anchorUs.store(timelineStartUs, std::memory_order_relaxed);
        m_sampleRate.store(sampleRate, std::memory_order_relaxed);
        m_sequence.store(sequence + 2, std::memory_order_release);
    }
    for (int i = 0; i < frames; ++i) {
        m_ring[(start + static_cast<uint64_t>(i)) % kSize].store(
            0.5f * (interleavedStereo[i * 2] + interleavedStereo[i * 2 + 1]), std::memory_order_relaxed);
    }
    m_written.store(start + static_cast<uint64_t>(frames), std::memory_order_release);
}

bool AudioSpectrumTap::read(TimeUs endUs, int frames, float *mono, int *sampleRate) const
{
    if (!m_ring)
        return false;
    const uint32_t sequence = m_sequence.load(std::memory_order_acquire);
    const uint64_t anchor = m_anchorSample.load(std::memory_order_relaxed);
    const TimeUs anchorUs = m_anchorUs.load(std::memory_order_relaxed);
    const int rate = m_sampleRate.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if ((sequence & 1) != 0 || m_sequence.load(std::memory_order_relaxed) != sequence || rate <= 0)
        return false;

    const int64_t offset = (endUs - anchorUs) * rate / kUsPerSecond;
    if (offset < frames)
        return false;
    const uint64_t end = anchor + static_cast<uint64_t>(offset);
    const uint64_t start = end - static_cast<uint64_t>(frames);
    const uint64_t written = m_written.load(std::memory_order_acquire);
    if (end > written || written - start > kSize)
        return false;
    for (int i = 0; i < frames; ++i)
        mono[i] = m_ring[(start + static_cast<uint64_t>(i)) % kSize].load(std::memory_order_relaxed);
    // The writer may have lapped the copy; a block's worth of room covers the one in progress.
    constexpr uint64_t kInFlight = 16384;
    std::atomic_thread_fence(std::memory_order_acquire);
    if (m_written.load(std::memory_order_relaxed) + kInFlight - start > kSize)
        return false;
    *sampleRate = rate;
    return true;
}

} // namespace drift
