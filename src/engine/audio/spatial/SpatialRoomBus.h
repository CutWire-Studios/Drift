#pragma once

#include "engine/audio/dsp/SpaceReverb.h"
#include "engine/audio/spatial/HrtfSet.h"
#include "engine/audio/spatial/SpatialRoom.h"
#include "engine/audio/spatial/SphereMesh.h"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace drift {

// Where the sources of a mix leave their share of the room, one channel after the other: what comes
// off the walls from each of a few fixed directions, and what feeds the reverb. Channels are added to.
struct SpatialSends
{
    static constexpr size_t kDirections = 16;

    float *data = nullptr; // the first frame of the first channel
    size_t stride = 0;     // from channel to channel

    float *early(size_t direction) const { return data + direction * stride; }
    float *late() const { return data + kDirections * stride; }
    SpatialSends from(std::ptrdiff_t frame) const { return {data + frame, stride}; }

    // The directions as unit vectors: eight around the listener, five above, three below. A
    // reflection from in between is shared by the three around it.
    static const std::array<Vec3, kDirections> &directions();
    static const SphereMesh &mesh();
};

// The room all sources of a mix share. Reflections and late reverb arrive from the fixed directions of
// SpatialSends, so however many sources and reflections there are, each direction is filtered for
// the ears once. The reverb reaches the ears from eight of them, a different part of it from each.
//
// Per block: begin(), let the sources add to the sends, process().
//
// Independent of block sizes. The reverb's slow modulation runs from the first sound after reset(),
// so two passes that reset at different timeline positions agree in level and decay but not sample
// for sample; the reflections do.
class SpatialRoomBus
{
public:
    void prepare(double sampleRate); // allocates
    // Glides to a change. To start at a room instead, call reset() after this.
    void setRoom(const SpatialRoom &room);
    // Fades over to a change. Without a set, Binaural falls back to Speakers.
    void setOutput(SpatialOutput output, std::shared_ptr<const HrtfSet> hrtf);

    // Silent sends for a block, with the historyFrames() before it in front. Those still sound in the
    // next block, so a source that joins late or after a jump may add what it played there.
    // Allocates only when the block is longer than any before.
    SpatialSends begin(int frames);
    // Adds the room to the mix, interleaved stereo. Once per begin(), with the same length.
    void process(float *output, int frames);
    void reset();

    int historyFrames() const { return static_cast<int>(m_history); }
    // How much history rebuilds the tail after a seek: until what came before is 60 dB down.
    int primeFrames() const;
    // Frames after the last input until the tail is 90 dB down.
    int tailFrames() const;

private:
    static constexpr size_t kChunk = 256;
    static constexpr size_t kFadeFrames = 1024;
    static constexpr size_t kChannels = SpatialSends::kDirections + 1;

    struct Ears
    {
        SpatialOutput output = SpatialOutput::Binaural;
        std::shared_ptr<const HrtfSet> hrtf;

        bool operator==(const Ears &) const = default;
    };
    // Arrival time and head filter in one, by direction, then ear.
    struct Bank
    {
        Ears ears;
        std::vector<float> taps;
        std::array<size_t, SpatialSends::kDirections * 2> delay{}; // frames before each filter starts
    };

    void fill(Bank &bank, const Ears &ears);
    void addEar(const Bank &bank, size_t ear, size_t frame, size_t frames, float *out) const;

    SpaceReverb m_reverb;
    SpatialRoom m_room;
    double m_sampleRate = 48000.0;
    size_t m_taps = 0;
    size_t m_history = 0;
    std::vector<float> m_sends;
    size_t m_capacity = 0; // frames of a block that fit

    Ears m_wanted;
    std::array<Bank, 2> m_banks;
    std::vector<float> m_head; // one ear, one direction, while a bank is filled
    size_t m_bank = 0;
    size_t m_fadeLeft = 0; // frames until the other bank has taken over
    bool m_fresh = true;   // nothing played yet, so nothing to fade from
    bool m_ringing = false;
};

} // namespace drift
