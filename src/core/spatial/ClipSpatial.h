#pragma once

#include "core/animation/Keyframe.h"
#include "core/base/Time.h"
#include "core/spatial/SpatialMath.h"

#include <QString>

#include <array>

namespace drift {

struct Clip;

QString spatialOutputToString(SpatialOutput output);
SpatialOutput spatialOutputFromString(const QString &output);
QString spatialRoomPresetToString(SpatialRoomPreset room);
SpatialRoomPreset spatialRoomPresetFromString(const QString &room);

// Turns the keyframed position around the vertical axis, on the clip's own clock.
struct SpatialOrbitMotion
{
    static constexpr double kMinSecondsPerTurn = 0.1;
    static constexpr double kMaxSecondsPerTurn = 3600.0;

    bool enabled = false;
    double secondsPerTurn = 8.0;
    bool clockwise = true;     // seen from above: front, right, back, left
    double phaseDegrees = 0.0; // how far it has turned where the clip starts; a split tail carries on from here

    bool operator==(const SpatialOrbitMotion &) const = default;
};

// Where a clip sounds from. The listener is at the origin facing +z; metres, x right, y up.
// An empty track means the default in kSpatialParams.
struct ClipSpatial
{
    bool enabled = false; // while on, it replaces the clip's and the track's pan
    KeyframeTrack<double> x;
    KeyframeTrack<double> y;
    KeyframeTrack<double> z;
    KeyframeTrack<double> width;    // degrees between the left and the right channel
    KeyframeTrack<double> roomSend; // how much of the clip reaches the project's room
    SpatialOrbitMotion orbit;

    bool operator==(const ClipSpatial &) const = default;
};

struct SpatialParam
{
    const char *key; // as in the saved clip
    KeyframeTrack<double> ClipSpatial::*track;
    double defaultValue;
    double minimum;
    double maximum;
};

// One metre straight ahead: there a clip keeps the level it has without 3D sound.
inline constexpr std::array<SpatialParam, 5> kSpatialParams{{
    {"x", &ClipSpatial::x, 0.0, -100.0, 100.0},
    {"y", &ClipSpatial::y, 0.0, -100.0, 100.0},
    {"z", &ClipSpatial::z, 1.0, -100.0, 100.0},
    {"width", &ClipSpatial::width, 30.0, 0.0, 180.0},
    {"roomSend", &ClipSpatial::roomSend, 1.0, 0.0, 2.0},
}};

// Null when `key` is not one of kSpatialParams.
const SpatialParam *findSpatialParam(const QString &key);

// The parameter's value at a clip-relative time, in range whatever the project file holds.
double spatialValueAt(const ClipSpatial &spatial, const SpatialParam &param, TimeUs clipUs);

// Where the clip is at a timeline time, orbit included. The one place this is worked out: the mixer,
// the UI and MCP all ask here. Goes on past both ends of the clip, for transition handles and tails.
SpatialPlacement clipSpatialPlacementAt(const Clip &clip, TimeUs timelineUs);

// The orbit's part of moving a clip's start by `delta` along its own clock; shiftClipKeyframes() and
// splits do it with the keys.
void advanceSpatialOrbit(ClipSpatial &spatial, TimeUs delta);

// How a project's 3D sound is played, the same for all its timelines.
struct SpatialAudioSettings
{
    SpatialOutput output = SpatialOutput::Binaural;
    // Without a room, headphones put every sound inside the head.
    SpatialRoomPreset room = SpatialRoomPreset::LivingRoom;
    // An id of drift::EarLibrary. Kept as it is when those ears are not on this computer; the standard
    // ones play instead.
    QString ears = QStringLiteral("standard");

    bool operator==(const SpatialAudioSettings &) const = default;
};

} // namespace drift
