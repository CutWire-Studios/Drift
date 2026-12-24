#pragma once

#include "core/base/Time.h"
#include "core/project/sources/LightSource.h"

#include <QColor>
#include <QList>
#include <QMatrix4x4>
#include <QSizeF>
#include <QString>
#include <QVarLengthArray>
#include <QVector3D>

#include <array>
#include <memory>
#include <vector>

namespace drift::model3d {
struct ModelDrawRequest;
}

namespace drift {

struct Clip;
struct EnvironmentMap;
struct ProceduralRequest;
struct SceneCamera3d;
struct Track;
struct TransformParent;

// The scene's Light and Environment clips, from the timeline to what a renderer uploads.
//
//   tracks -> activeSceneLights   which lights shine, and which the limits cut (the warnings)
//          -> sceneLightsAt       one SceneLights per sequence and frame, null without either
//          -> GpuLayer            sceneLights + toLights, stamped by FrameCompositor
//          -> SceneShadowAtlas    draws the casters' depth when the first lit layer needs it
//          -> SceneLightUniforms  uploads the lights; the shader takes the surface to them (GlSceneLights.h)
//
// SceneLights lives in the project px of its own sequence (origin top-left, +y down, +z away from
// the viewer, no renderScale), so a preview and an export hold the same numbers.

// Lights one sequence shines with at once, and how many of those cast a shadow.
inline constexpr int kMaxSceneLights = 8;
#if defined(Q_OS_ANDROID) || defined(Q_OS_WASM)
inline constexpr int kMaxSceneShadows = 2;
inline constexpr int kSceneShadowTile = 1024; // texels a side of one light's shadow map
#else
inline constexpr int kMaxSceneShadows = 4;
inline constexpr int kSceneShadowTile = 2048;
#endif
// A layer fainter than this throws no shadow; a shadow map holds no half shadow.
inline constexpr double kMinCasterOpacity = 0.5;

// Where a light stands and looks while its tracks are empty, in project px. Each empty axis
// defaults on its own.
struct LightRestPose
{
    QVector3D position; // left of, above and in front of the canvas
    QVector3D target;   // the canvas centre
};
LightRestPose lightRestPose(const QSizeF &projectSize);

// A Light clip at one instant, in project px and before any transform layer over its track: what
// the inspector and the gizmos work with.
struct ClipLight
{
    LightType type = LightType::Spot;
    QVector3D position;
    QVector3D target;    // where it aims while Clip::aimAtTarget is on
    QVector3D direction; // unit, the way the light travels
    QColor color;
    double intensity = 0.0; // opacity and fades included
    double range = 0.0;     // px; 0 = no falloff
    double cone = 0.0;      // the full angle in degrees
    bool castsShadow = false;
    double shadowArea = 0.0;
};
ClipLight lightFromClip(const Clip &clip, TimeUs timelineUs, const QSizeF &projectSize);
// The light's place and aim as a camera standing there, so the camera's aim helpers solve lights too.
SceneCamera3d lightPose(const Clip &clip, TimeUs timelineUs, const QSizeF &projectSize);

// Whether scene lights can reach a clip at all: a model, a splat, 3D text or a 3D scene.
bool takesSceneLights(const Clip &clip);
// Whether its Clip::sceneToneMap and sceneExposure act: as above but for 3D scenes, which tone their own light.
bool takesSceneToneMap(const Clip &clip);

// What the transform layers over a track do to the lights on it, in project px (`parent` at renderScale 1).
QMatrix4x4 lightParentWorld(const TransformParent &parent);

// One light that is on at an instant: its clip is enabled, on a visible light track and under the
// playhead. The limits count these whatever their intensity, so a fade never moves a shadow from
// one light to another.
struct ActiveSceneLight
{
    int track = -1;
    int clip = -1;
    int shadowSlot = -1;          // 0..kMaxSceneShadows-1, or -1 without a shadow
    bool overLimit = false;       // more than kMaxSceneLights are on: this one gives no light
    bool shadowOverLimit = false; // wants a shadow, but kMaxSceneShadows lights above it have one
};

// The lights of a sequence at `timelineUs`, topmost track first, which is also the order of
// preference. Pure, so the inspector, the outliner and MCP read their warnings here instead of
// asking the last rendered frame.
QList<ActiveSceneLight> activeSceneLights(const QList<Track> &tracks, TimeUs timelineUs);

// An Environment clip at one instant, before any transform layer over its track.
struct ClipEnvironment
{
    EnvironmentRig rig = EnvironmentRig::Studio;
    QString file; // the panorama of EnvironmentRig::File
    double intensity = 0.0; // opacity and fades included
    double rotation = 0.0;  // degrees about the vertical axis
};
ClipEnvironment environmentFromClip(const Clip &clip, TimeUs timelineUs);

// The Environment clip of a sequence at `timelineUs`: the topmost one that is on. -1 without one.
struct ActiveEnvironment
{
    int track = -1;
    int clip = -1;
    bool operator==(const ActiveEnvironment &) const = default;
};
ActiveEnvironment activeEnvironment(const QList<Track> &tracks, TimeUs timelineUs);

// What surrounds the scene as the shaders take it.
struct SceneEnvironment
{
    bool active = false;
    EnvironmentRig rig = EnvironmentRig::Even;
    float intensity = 0.f; // opacity and fades included
    QMatrix3x3 turn;       // a direction in the space of the lights to one in the surroundings' own
    QString file = {};     // of EnvironmentRig::File, and its picture, which FrameCompositor adds
    std::shared_ptr<const EnvironmentMap> map = {}; // without it a file gives the light of Even

    // The linear light of all of it that reaches a point from every side on average, for a splat.
    QVector3D average() const;
};

// A light as the shaders take it, in the conventions of ProceduralIncludes: `dir` is the way the
// light travels, the cone is given by the cosines of its half angle, and falloff is
// max(0, 1 - distance / range) when range > 0.
struct SceneLight
{
    LightType type = LightType::Spot;
    QVector3D pos;
    QVector3D dir{0.f, 0.f, 1.f}; // unit
    QVector3D color;              // linear RGB times the intensity
    float range = 0.f;            // px; 0 = no falloff
    float cosOuter = -1.f;        // full light above cosInner, none below cosOuter; spot only
    float cosInner = -1.f;
    float shadowArea = 0.f; // directional: px the shadow covers around the light's axis; 0 = fit to the casters
    int shadowSlot = -1;    // the light's tile in the shadow atlas, or -1
};
using SceneLightList = QVarLengthArray<SceneLight, kMaxSceneLights>;

// Something that throws shadows onto the clips lit by these lights: exactly one of the two is set.
// `toLights` maps the draw's v_world into the space of the lights, like GpuLayer::toLights.
struct ShadowCaster
{
    std::shared_ptr<const model3d::ModelDrawRequest> model; // a mesh or 3D text, never a splat
    std::shared_ptr<const ProceduralRequest> scene;         // also the layer's own `procedural`
    QMatrix4x4 toLights;
    std::array<float, 3> globalAudio{}; // for a scene: level, bass and beat, which may move its vertices
};

// Never written after buildGpuScene returns, and shared by every layer of the sequence it lights,
// so the pointer can key what is made once per frame from it.
struct SceneLights
{
    SceneLightList lights; // topmost first; empty when only an Environment clip is on
    SceneEnvironment environment;
    std::vector<ShadowCaster> casters;
};

// The lights at `timelineUs`, without casters; null when no light and no environment is on. `parents` is what
// transformParentsAt gave for the same tracks, instant and renderScale, and moves the lights whose
// track a transform layer covers.
std::shared_ptr<SceneLights> sceneLightsAt(const QList<Track> &tracks, TimeUs timelineUs,
                                           const QSizeF &projectSize, const QList<TransformParent> &parents,
                                           double renderScale);

// The matrix from a draw's v_world to the space of the lights. `parentWorld` is what its transform
// layers do to it, in render px. A model, text or splat has v_world in render px; a 3D scene has it
// in project px (`projectPx`).
QMatrix4x4 drawToLights(const QMatrix4x4 &parentWorld, double renderScale, bool projectPx);

} // namespace drift
