#pragma once

#include "core/base/Time.h"

#include <QString>
#include <QtGlobal>

#include <atomic>
#include <cstdint>
#include <memory>

namespace drift {

// Lets the GUI look at one clip's sound while it plays: the mixer leaves a mono copy of the clip,
// after its effects, in a ring stamped with timeline time, and a reader takes the stretch that is
// being heard now rather than the one just mixed ahead of it.
//
// One writer (the audio thread) and one reader (the GUI thread), neither of which ever waits. With no
// clip chosen the writer's whole cost is one atomic load per clip and block.
class AudioSpectrumTap
{
public:
    // GUI thread. The clip to follow, or kMasterBus; empty stops. The ring is allocated on first use.
    void setTarget(const QString &clipId);
    static const QString kMasterBus;

    // Audio thread.
    bool wants(const QString &clipId) const
    {
        const quint64 target = m_target.load(std::memory_order_acquire);
        return target != 0 && target == idOf(clipId);
    }
    void write(const float *interleavedStereo, int frames, TimeUs timelineStartUs, int sampleRate);

    // GUI thread. The `frames` mono samples that end at `endUs`, and their rate. False when that
    // stretch has not been mixed, or has been overwritten.
    bool read(TimeUs endUs, int frames, float *mono, int *sampleRate) const;

private:
    static quint64 idOf(const QString &clipId);

    static constexpr uint64_t kSize = 1 << 17; // 1.4 s at 96 kHz, more than any device queues
    std::unique_ptr<std::atomic<float>[]> m_ring;
    std::atomic<quint64> m_target{0};
    std::atomic<uint64_t> m_written{0};
    // Where the timeline sits in the ring: sample `sample` plays at `us`. A sequence lock, odd while
    // the writer is changing it.
    std::atomic<uint32_t> m_sequence{0};
    std::atomic<uint64_t> m_anchorSample{0};
    std::atomic<int64_t> m_anchorUs{0};
    std::atomic<int> m_sampleRate{0};
};

} // namespace drift
