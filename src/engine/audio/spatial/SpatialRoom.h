#pragma once

#include "core/spatial/SpatialMath.h"

#include <array>

namespace drift {

// A shoebox room around the listener, as plain data. The walls drive each source's early
// reflections; the reverb fields drive the shared SpatialRoomBus.
struct SpatialRoom
{
    enum Wall { Left, Right, Floor, Ceiling, Back, Front, WallCount };

    Vec3 size{5.0f, 2.6f, 4.0f};                // width, height, depth in metres
    std::array<float, WallCount> reflectivity{}; // 0 open .. 1 hard
    float damping = 0.5f;                       // 0 .. 1, treble the walls swallow
    float earlyLevel = 0.0f;                    // 1 is physically plausible
    float lateLevel = 0.0f;                     // reverb level of a source 1 m away, relative to it

    float decaySeconds = 0.4f; // the rest as in SpaceReverb::Parameters
    float tone = 0.0f;
    float reverbSize = 0.3f;
    float preDelayMs = 0.0f;
    float lowCutHz = 150.0f;

    bool operator==(const SpatialRoom &) const = default;
};

constexpr SpatialRoom spatialRoom(SpatialRoomPreset preset)
{
    switch (preset) {
    case SpatialRoomPreset::None:
        break;
    case SpatialRoomPreset::SmallRoom:
        return {{3.0f, 2.4f, 3.5f}, {0.8f, 0.8f, 0.6f, 0.8f, 0.8f, 0.8f}, 0.35f, 0.61f, 0.375f,
                0.35f, 0.1f, 0.1f, 2.0f, 180.0f};
    case SpatialRoomPreset::LivingRoom:
        return {{5.5f, 2.6f, 4.5f}, {0.7f, 0.7f, 0.4f, 0.75f, 0.6f, 0.6f}, 0.5f, 0.72f, 0.345f,
                0.5f, -0.2f, 0.25f, 5.0f, 150.0f};
    case SpatialRoomPreset::Studio:
        return {{6.0f, 3.0f, 7.0f}, {0.45f, 0.45f, 0.5f, 0.4f, 0.4f, 0.45f}, 0.65f, 1.0f, 0.18f,
                0.25f, -0.3f, 0.2f, 4.0f, 150.0f};
    case SpatialRoomPreset::Hall:
        return {{18.0f, 9.0f, 26.0f}, {0.75f, 0.75f, 0.5f, 0.7f, 0.7f, 0.75f}, 0.4f, 1.0f, 0.7f,
                1.9f, -0.1f, 0.7f, 20.0f, 120.0f};
    case SpatialRoomPreset::Cathedral:
        return {{24.0f, 22.0f, 60.0f}, {0.85f, 0.85f, 0.8f, 0.8f, 0.85f, 0.85f}, 0.45f, 1.0f, 0.75f,
                5.0f, -0.25f, 1.0f, 35.0f, 110.0f};
    case SpatialRoomPreset::Outdoors:
        // Only the ground reflects; the faint reverb stands in for distant scatter.
        return {{60.0f, 40.0f, 60.0f}, {0.0f, 0.0f, 0.7f, 0.0f, 0.0f, 0.0f}, 0.7f, 1.0f, 0.2f,
                0.8f, -0.6f, 0.9f, 60.0f, 250.0f};
    }
    return {};
}

} // namespace drift
