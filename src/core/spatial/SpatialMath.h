#pragma once

namespace drift {

// Metres. The listener sits at the origin facing forward: x right, y up, z forward.
struct Vec3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    bool operator==(const Vec3 &) const = default;
};

// Where a source is at one instant.
struct SpatialPlacement
{
    Vec3 position{0.0f, 0.0f, 1.0f};
    // Angle between the left and right channel around the listener. 0 plays both from one point.
    float widthDegrees = 0.0f;
    float roomSend = 1.0f; // 0 .. 2, scales reflections and reverb

    bool operator==(const SpatialPlacement &) const = default;
};

enum class SpatialOutput {
    Binaural, // headphones: measured filters and arrival times
    Speakers  // equal-power panning between two speakers; the rear folds to the front, a bit duller
};

// The rooms themselves are in engine/audio/spatial/SpatialRoom.h.
enum class SpatialRoomPreset { None, SmallRoom, LivingRoom, Studio, Hall, Cathedral, Outdoors };

struct SphericalPosition
{
    float azimuthDegrees = 0.0f;   // -180 .. 180, 0 in front, positive to the right
    float elevationDegrees = 0.0f; // -90 .. 90, positive up
    float distance = 1.0f;         // metres
};

Vec3 toCartesian(const SphericalPosition &position);
SphericalPosition toSpherical(const Vec3 &position);
float length(const Vec3 &v);

// A circle around the listener. Pure in time, so any sample of it can be asked for in any order.
struct SpatialOrbit
{
    float radius = 2.0f; // metres, measured horizontally
    double turnsPerSecond = 0.25;
    double startAngleDegrees = 0.0; // azimuth at time 0
    float height = 0.0f;            // metres above the ears
    bool clockwise = true;          // seen from above: front, right, back, left
};

Vec3 orbitPosition(const SpatialOrbit &orbit, double seconds);

} // namespace drift
