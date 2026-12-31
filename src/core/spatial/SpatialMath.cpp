#include "core/spatial/SpatialMath.h"

#include <cmath>
#include <numbers>

namespace drift {

namespace {
constexpr double kDegree = std::numbers::pi / 180.0;
}

Vec3 toCartesian(const SphericalPosition &position)
{
    const double azimuth = position.azimuthDegrees * kDegree;
    const double elevation = position.elevationDegrees * kDegree;
    const double flat = position.distance * std::cos(elevation);
    return {static_cast<float>(flat * std::sin(azimuth)),
            static_cast<float>(position.distance * std::sin(elevation)),
            static_cast<float>(flat * std::cos(azimuth))};
}

SphericalPosition toSpherical(const Vec3 &position)
{
    const double flat = std::hypot(position.x, position.z);
    return {static_cast<float>(std::atan2(position.x, position.z) / kDegree),
            static_cast<float>(std::atan2(position.y, flat) / kDegree), length(position)};
}

float length(const Vec3 &v)
{
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Vec3 orbitPosition(const SpatialOrbit &orbit, double seconds)
{
    // Whole turns come off before the sine, so hours into a project the angle is still exact.
    double turns = orbit.turnsPerSecond * seconds;
    turns -= std::floor(turns);
    const double angle =
        orbit.startAngleDegrees * kDegree + (orbit.clockwise ? turns : -turns) * 2.0 * std::numbers::pi;
    return {static_cast<float>(orbit.radius * std::sin(angle)), orbit.height,
            static_cast<float>(orbit.radius * std::cos(angle))};
}

} // namespace drift
