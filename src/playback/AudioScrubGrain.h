#pragma once

#include "core/base/Time.h"

#include <atomic>
#include <functional>

// The sound of a paused seek: a short faded piece of the mix at the newest position asked for, then
// silence. Seeks arrive faster than a grain lasts and restarting on each would buzz, so a running
// grain always finishes and the next one starts at whatever the newest position is by then.
//
// request() and cancel() are called from the GUI thread, render() from the audio thread.
class AudioScrubGrain
{
public:
    // Fills `frames` of interleaved stereo with the timeline's audio from `startUs`. `first` marks
    // the opening block of a grain, which does not continue from the block before it.
    using Mix = std::function<void(drift::TimeUs startUs, int frames, bool first, float *stereo)>;

    void request(drift::TimeUs positionUs) { m_target.store(positionUs, std::memory_order_release); }
    // Drops the pending position and whatever is left of the running grain.
    void cancel();

    // Fills the whole buffer, with silence where no grain sounds.
    void render(float *stereo, int frames, int sampleRate, const Mix &mix);

    static constexpr int kGrainMs = 80;
    static constexpr int kFadeMs = 5;

private:
    static constexpr drift::TimeUs kNone = -1;

    // The newest position not yet picked up. Taking it empties it, so a position sounds once.
    std::atomic<drift::TimeUs> m_target{kNone};
    // Bumped by cancel(); a grain that started under another value is dropped.
    std::atomic<unsigned> m_epoch{0};

    // Audio thread only.
    unsigned m_grainEpoch = 0;
    drift::TimeUs m_startUs = 0;
    int m_length = 0;
    int m_played = 0;
};
