#pragma once

#include "core/spatial/SpatialMath.h"
#include "engine/audio/spatial/SphereMesh.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace drift {

// The filters of one pair of ears before they are written as an asset.
struct HrtfData
{
    std::vector<Vec3> directions;                 // unit vectors
    std::array<std::vector<float>, 2> offsets;    // by ear, then direction: seconds, as interpolate() returns
    std::array<std::vector<float>, 2> filters;    // by ear, then direction by direction, HrtfSet::kSourceTaps each
};

// One pair of ears: head-related filters for every direction, each ear with its own. Immutable once
// loaded, so all sources of a mix (and any thread) share one.
//
// Every set has the same rate, length and range of arrival times on file, so all of them have the same
// latency and one can take the place of another while a source plays.
//
// Asset layout, little-endian (scripts/audio/bake_hrtf.py writes it too):
//   char[4] "DHRT", u32 version, u32 sampleRate, u32 taps, u32 directions, u32 triangles
//   f32[directions][3]        unit vectors, x right, y up, z forward
//   f32[directions]           left-ear arrival offset in seconds, then the same for the right ear
//   f32[directions]           left-ear filter scale, then the same for the right ear
//   u16[triangles][3]         direction indices, counter-clockwise seen from outside
//   i16[directions][taps]     left-ear filters, then the same for the right ear
class HrtfSet
{
public:
    enum class Ear { Left, Right };

    static constexpr uint32_t kSourceRate = 48000;
    static constexpr size_t kSourceTaps = 128;
    static constexpr float kMaxArrivalOffset = 0.0006f; // seconds; a head is about 0.4 ms to each side

    // Allocates, and resamples the filters to `sampleRate`. Null with a reason in `error` when the
    // bytes are not a valid asset.
    static std::shared_ptr<const HrtfSet> load(std::span<const std::byte> bytes, double sampleRate,
                                               std::string *error = nullptr);
    // Empty when the directions do not surround the listener.
    static std::vector<std::byte> write(const HrtfData &data);

    double sampleRate() const { return m_sampleRate; }

    // The same for every set at a rate.
    static int taps(double sampleRate);
    // Where the filters' main peak starts: resampled ones need a few frames before it.
    static int leadFrames(double sampleRate);
    // The delay that arrival offsets are added to: enough for the earliest, interpolated.
    static int centreDelay(double sampleRate);

    // Writes taps() coefficients for a unit direction and returns when the sound reaches this ear,
    // in seconds from the midpoint between both ears (negative: this ear leads). Continuous over
    // the whole sphere, allocation-free and a pure function of its arguments.
    float interpolate(const Vec3 &direction, Ear ear, float *filter) const;

    // The filter of a head that is not there, aligned with the others.
    const float *flatFilter() const { return m_flat.data(); }

private:
    struct OneEar
    {
        std::vector<float> filters; // direction by direction
        std::vector<float> offsets;
    };

    HrtfSet() = default;

    double m_sampleRate = 0.0;
    size_t m_taps = 0;
    std::array<OneEar, 2> m_ears;
    std::vector<float> m_flat;
    SphereMesh m_mesh;
};

} // namespace drift
