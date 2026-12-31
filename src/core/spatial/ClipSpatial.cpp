#include "core/project/ProjectJson.h"
#include "core/spatial/ClipSpatial.h"

#include "core/project/clip/Clip.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drift {

namespace {

double secondsPerTurn(const SpatialOrbitMotion &orbit)
{
    return std::isfinite(orbit.secondsPerTurn)
               ? std::clamp(orbit.secondsPerTurn, SpatialOrbitMotion::kMinSecondsPerTurn, SpatialOrbitMotion::kMaxSecondsPerTurn)
               : SpatialOrbitMotion{}.secondsPerTurn;
}

} // namespace

QString spatialOutputToString(SpatialOutput output)
{
    return json::enumName(output);
}

SpatialOutput spatialOutputFromString(const QString &output)
{
    return json::enumFromName<SpatialOutput>(output).value_or(SpatialOutput::Binaural);
}

QString spatialRoomPresetToString(SpatialRoomPreset room)
{
    return json::enumName(room);
}

SpatialRoomPreset spatialRoomPresetFromString(const QString &room)
{
    return json::enumFromName<SpatialRoomPreset>(room).value_or(SpatialRoomPreset::None);
}

const SpatialParam *findSpatialParam(const QString &key)
{
    for (const SpatialParam &param : kSpatialParams) {
        if (key == QLatin1String(param.key))
            return &param;
    }
    return nullptr;
}

double spatialValueAt(const ClipSpatial &spatial, const SpatialParam &param, TimeUs clipUs)
{
    const KeyframeTrack<double> &track = spatial.*param.track;
    const double value = track.isEmpty() ? param.defaultValue : track.evaluateAt(clipUs);
    return std::isfinite(value) ? std::clamp(value, param.minimum, param.maximum) : param.defaultValue;
}

SpatialPlacement clipSpatialPlacementAt(const Clip &clip, TimeUs timelineUs)
{
    const ClipSpatial &spatial = clip.spatial;
    const TimeUs clipUs = timelineUs - clip.timelineStart;
    const auto value = [&](size_t param) { return spatialValueAt(spatial, kSpatialParams[param], clipUs); };
    double x = value(0);
    const double y = value(1);
    double z = value(2);
    if (spatial.orbit.enabled) {
        // Whole turns come off first, so the angle stays exact however long the clip is.
        double turns = usToSeconds(clipUs) / secondsPerTurn(spatial.orbit);
        turns -= std::floor(turns);
        const double phase = std::isfinite(spatial.orbit.phaseDegrees) ? std::fmod(spatial.orbit.phaseDegrees, 360.0) : 0.0;
        const double angle = (spatial.orbit.clockwise ? 1.0 : -1.0) * (turns + phase / 360.0) * 2.0 * std::numbers::pi;
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        const double ahead = z;
        z = ahead * c - x * s;
        x = x * c + ahead * s;
    }
    return {{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
            static_cast<float>(value(3)), static_cast<float>(value(4))};
}

void advanceSpatialOrbit(ClipSpatial &spatial, TimeUs delta)
{
    if (!spatial.orbit.enabled || delta == 0)
        return;
    const double phase = spatial.orbit.phaseDegrees + 360.0 * usToSeconds(delta) / secondsPerTurn(spatial.orbit);
    spatial.orbit.phaseDegrees = std::isfinite(phase) ? phase - 360.0 * std::floor(phase / 360.0) : 0.0;
}

} // namespace drift
