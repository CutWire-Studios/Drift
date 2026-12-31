#pragma once

#include "engine/audio/spatial/HrtfSet.h"
#include "engine/audio/spatial/SpatialRoom.h"
#include "engine/audio/spatial/SpatialRoomBus.h"

#include <array>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace drift {

// Placement by absolute timeline sample: a reference to a callable
// `SpatialPlacement(int64_t sample)`, which must outlive the process() call it is passed to. It is
// asked for multiples of SpatialSource::kGrid up to one grid step outside the block, so it must be
// a pure function of the sample.
class SpatialMotion
{
public:
    template <typename F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, SpatialMotion>)
    SpatialMotion(const F &function) // NOLINT(google-explicit-constructor): meant to take a lambda
        : m_context(&function)
        , m_call([](const void *context, int64_t sample) -> SpatialPlacement {
            return (*static_cast<const F *>(context))(sample);
        })
    {
    }
    SpatialPlacement at(int64_t sample) const { return m_call(m_context, sample); }

private:
    const void *m_context;
    SpatialPlacement (*m_call)(const void *, int64_t);
};

// Places one stereo clip around the listener.
//
// Level convention: each channel is a point at half gain. A mono clip (left equal to right) 1 m
// straight ahead therefore keeps its unspatialised level in each ear, and so does a stereo clip
// with the same content; width 0 is the usual (L + R) / 2 downmix, 3 dB down for unrelated
// channels.
//
// Everything that moves is evaluated on a 64-frame grid of the absolute timeline and ramped in
// between, and all filters are finite. So once primeFrames() of history went through, the output
// is bit-identical for any block size and any starting sample.
//
// prepare() allocates. process(), setSettings() and reset() neither allocate nor lock, and all
// belong to the thread that processes.
class SpatialSource
{
public:
    static constexpr int kGrid = 64;

    struct Settings
    {
        SpatialOutput output = SpatialOutput::Binaural;
        float rolloff = 1.0f;       // 0 .. 2, exponent of the distance law; 1 loses 6 dB per doubling
        float maxDistance = 100.0f; // metres; beyond it nothing gets quieter or duller
        float airAbsorption = 1.0f; // 0 .. 10, 1 is ordinary air
        float roomSend = 1.0f;      // 0 .. 2, scales reflections and reverb, on top of the placement's
        SpatialRoom room;           // the same one the SpatialRoomBus has

        bool operator==(const Settings &) const = default;
    };

    // Without a set, or with one loaded for another rate, Binaural falls back to Speakers.
    void prepare(double sampleRate, std::shared_ptr<const HrtfSet> hrtf);

    // Picked up at the next grid point and ramped in over one grid step.
    void setSettings(const Settings &settings);

    // Changes the ears, like setSettings(). Every set has the same latency, so nothing is lost.
    void setHrtf(std::shared_ptr<const HrtfSet> hrtf);

    // Adds the direct sound to `output` and what the room does with it to `sends` (null: no room, or
    // nobody listening yet). Input and output are interleaved stereo. `startSample` is the absolute timeline sample of the first
    // frame; a jump resets the source.
    void process(const float *input, int frames, int64_t startSample, const SpatialMotion &motion,
                 float *output, const SpatialSends *sends);

    void reset();

    // Input frames to run through before output and sends are right after a reset, and frames until
    // both are silent after the last input. The same number: the filters are finite.
    int primeFrames() const { return m_primeFrames; }
    int tailFrames() const { return m_primeFrames; }
    // Constant delay of a source straight ahead.
    int latencyFrames() const { return m_baseDelay + static_cast<int>(m_lead); }

private:
    static constexpr size_t kPhases = 128;
    static constexpr size_t kReflections = 24; // one bounce off each wall, and two in every combination

    // The newest `history` samples stay contiguous in front of the write position.
    struct Line
    {
        std::vector<float> samples;
        size_t history = 0;
        size_t end = 0;

        void allocate(size_t historyFrames);
        void clear();
        float *append(size_t frames);
    };

    struct EarFilter
    {
        std::vector<float> taps;
        float delay = 0.0f; // frames
    };
    struct Reflection
    {
        float delay = 0.0f; // frames after the direct sound
        float bright = 0.0f;
        float dull = 0.0f;
        SphereMesh::Corners direction{}; // of SpatialSends
        std::array<float, 3> share{};    // of each, constant in power
    };
    // Everything process() ramps, at one grid point.
    struct Controls
    {
        SpatialPlacement placement;
        std::array<std::array<EarFilter, 2>, 2> ears; // by channel, then ear
        size_t taps = 0;                              // the rest of every filter is zero
        std::array<Reflection, kReflections> reflections;
        float send = 0.0f;
    };

    void computeControls(Controls &controls, const SpatialPlacement &placement) const;
    void computeChannel(Controls &controls, size_t channel, const Vec3 &position) const;
    void computeRoom(Controls &controls, const Vec3 &position, float roomSend) const;
    void advanceGrid(int64_t gridStart, const SpatialMotion &motion);
    using Chunk = std::array<std::array<float, kGrid>, 2>; // by ear

    void processChunk(const float *input, size_t frames, size_t offset, float *output);
    void delaySlowly(const float *x, size_t frames, size_t offset, float delay, float step, float *y) const;
    void addDirect(size_t frames, size_t offset, Chunk &out);
    void addRoom(size_t frames, size_t offset, const SpatialSends &sends) const;

    Settings m_settings;
    bool m_settingsChanged = false;
    double m_sampleRate = 48000.0;
    std::shared_ptr<const HrtfSet> m_hrtf;
    size_t m_lead = 0;
    size_t m_headTaps = 0;
    size_t m_maxTaps = 0;
    size_t m_pannerTaps = 0;
    int m_baseDelay = 0;
    int m_primeFrames = 0;

    std::vector<float> m_interpolator; // kPhases + 1 rows of kInterpolationTaps
    std::vector<float> m_lowTaps;
    std::vector<float> m_dullTaps;

    std::array<Controls, 2> m_controls;
    size_t m_from = 0; // equal to m_to while nothing moves
    size_t m_to = 0;
    bool m_primed = false;
    int64_t m_nextSample = 0;

    std::array<Line, 2> m_input;                 // by channel
    std::array<std::array<Line, 2>, 2> m_arrived; // by channel, then ear: delayed, not yet filtered
    // Both channels together, what of them the walls get, and that with the treble gone.
    Line m_mono;
    Line m_steps; // sums of a few frames of it, for the low cut
    Line m_bright;
    Line m_dull;
    std::vector<float> m_mixed;
};

} // namespace drift
