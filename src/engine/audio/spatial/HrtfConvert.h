#pragma once

#include "engine/audio/spatial/HrtfSet.h"

#include <array>
#include <expected>
#include <vector>

namespace drift {

// Impulse responses measured at the ears of one head, as they come.
struct HrirMeasurement
{
    double sampleRate = 0.0;
    size_t taps = 0;
    std::vector<Vec3> positions;               // of the loudspeaker, axes as in SpatialMath.h
    std::vector<float> responses;              // [position][left, right][taps]
    std::vector<std::array<double, 2>> delays; // by position, then ear: seconds before the response starts
};

enum class HrirProblem {
    TooFewDirections,
    Gaps,    // a part of the sphere other than the one below the listener has no measurements
    Silent,  // an ear, or the front, has no usable signal
    Timing   // the arrival times are not those of two ears
};

// Turns a measurement into the filters Drift plays: at most 512 directions spread evenly, minimum
// phase with the arrival times apart, no colour that all directions share, and pink noise from
// straight ahead as loud as it went in. Every set gets the same treatment, so changing ears changes
// where sounds seem to be and hardly their level or tone. Takes seconds.
//
// The method is that of scripts/audio/bake_hrtf.py, minus its left/right averaging: real ears differ.
std::expected<HrtfData, HrirProblem> convertHrirs(const HrirMeasurement &measurement);

} // namespace drift
