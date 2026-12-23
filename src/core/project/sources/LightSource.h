#pragma once

#include "core/animation/Keyframe.h"

#include <QColor>
#include <QString>

namespace drift {

// How a scene light shines. Spot: a cone from the light's position along its direction.
// Directional: parallel rays along its direction, from everywhere. Point: every way from its position.
enum class LightType { Spot, Directional, Point };

QString lightTypeToString(LightType type);
LightType lightTypeFromString(const QString &type);

inline constexpr double kDefaultLightIntensity = 1.0;
inline constexpr double kMaxLightIntensity = 100.0;
inline constexpr double kDefaultLightRange = 0.0;
inline constexpr double kDefaultLightCone = 60.0;
inline constexpr double kMinLightCone = 1.0;
inline constexpr double kMaxLightCone = 170.0;

// The payload of a Light adjustment clip. Where the light is and where it looks are the clip's own
// position, target (anchorX/Y/Z with aimAtTarget) and rotation tracks, and the clip's opacity and
// fades scale the intensity; engine/render3d/scene/SceneLights.h turns all of it into one light.
// An empty track means the default above. Values are clamped where they are evaluated.
struct LightSource
{
    LightType type = LightType::Spot;
    QColor color = Qt::white;
    KeyframeTrack<double> intensity;
    KeyframeTrack<double> range; // project px; 0 = no falloff
    KeyframeTrack<double> cone;  // spot: the full angle in degrees
    bool castsShadow = true;     // spot and directional only
    double shadowArea = 0.0;     // directional: the project px its shadow covers; 0 = automatic
};

} // namespace drift
