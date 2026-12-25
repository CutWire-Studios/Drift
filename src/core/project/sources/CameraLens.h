#pragma once

#include "core/animation/Keyframe.h"

#include <QColor>

namespace drift {

inline constexpr double kDefaultLensFStop = 2.8;
inline constexpr double kMinLensFStop = 0.5;
inline constexpr double kMaxLensFStop = 64.0;
inline constexpr double kMinLensFocusDistance = 1.0; // project px
inline constexpr double kDefaultFogDensity = 1.0;
inline constexpr double kMaxFogDensity = 10.0;
inline const QColor kDefaultFogColor{0xc8, 0xd2, 0xde}; // the depth_fog effect's default

// The lens settings of a Camera adjustment clip: depth of field and distance fog, both measured
// from the eye along its view (see lensFromClip in engine/render3d/scene/SceneCamera3d.h). An empty
// track means its default; focusDistance and fogStart default to the camera's zoom, the distance
// of the canvas plane from a camera at rest. Values are clamped where they are evaluated.
struct CameraLens
{
    bool depthOfField = false;
    KeyframeTrack<double> focusDistance; // project px
    KeyframeTrack<double> fStop;
    bool fog = false;
    QColor fogColor = kDefaultFogColor;
    KeyframeTrack<double> fogStart;   // project px
    KeyframeTrack<double> fogDensity; // per frame height of distance past the start, 0 to 10

    bool operator==(const CameraLens &) const = default;
};

} // namespace drift
