#pragma once

#include "engine/procedural/ProceduralMesh.h"

#include <array>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace drift {

// Depth from a light's point of view, read by the package through <drift/shadow.glsl>. Spot and
// directional lights only.
struct ProceduralShadow
{
    bool enabled = false;
    int size = 2048; // texels per side
    float bias = 0.002f;
    // Directional lights: the box the map covers, in script space. Without it the map is fitted to
    // the bounds of everything that casts.
    bool hasBounds = false;
    std::array<float, 3> center{0, 0, 0};
    float extent = 0.f; // half the side of the covered square
};

struct ProceduralLight
{
    enum class Type { Point, Directional, Spot };

    Type type = Type::Point;
    std::array<float, 3> pos{0, 0, 0};
    std::array<float, 3> dir{0, 0, 1};
    std::array<float, 3> color{1, 1, 1};
    float intensity = 1.f;
    float range = 0.f; // 0 = unlimited
    float cone = 0.f;  // spot half-angle, radians
    ProceduralShadow shadow;
};

// A camera the script chose itself with scene:camera{}. Angles are radians; fov is vertical.
struct ProceduralSceneCamera
{
    std::array<float, 3> eye{0, 0, 0};
    std::array<float, 3> target{0, 0, 1};
    std::array<float, 3> up{0, -1, 0};
    float fov = 1.0f;
    float nearPlane = 1.f;
    float farPlane = 100000.f;
};

// An offscreen picture a pass draws into and later passes sample as "@name" / "@name.depth".
struct ProceduralTarget
{
    enum class Format { Rgba8, Rgba16F, Depth }; // Depth has no colour: "@name" is an error

    std::string name;
    double scale = 1.0; // of the canvas being rendered; ignored when width and height are set
    int width = 0;
    int height = 0;
    Format format = Format::Rgba8;
    bool depth = true; // has a depth buffer (always, for Format::Depth)
};

struct ProceduralPassCamera
{
    enum class Kind {
        Main,     // whatever the main pass is seen through
        Mirror,   // the main camera reflected in the plane through `point` with `normal`
        LookAt,   // `look`, perspective
        Ortho,    // `look` with orthoWidth x orthoHeight instead of its fov
        Matrices, // `view` and `proj` as given, column-major
    };

    Kind kind = Kind::Main;
    std::array<float, 3> point{0, 0, 0};
    std::array<float, 3> normal{0, -1, 0};
    ProceduralSceneCamera look;
    float orthoWidth = 0.f;
    float orthoHeight = 0.f;
    std::array<float, 16> view{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::array<float, 16> proj{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

// The main pass is implicit: it runs between the Before and the After ones and is named "main".
struct ProceduralPass
{
    enum class Stage { Before, After };

    std::string name;
    Stage stage = Stage::Before;
    std::string target; // empty (After only): the result replaces the main picture
    ProceduralPassCamera camera;
    std::array<float, 4> clear{0, 0, 0, 0};
};

// What <drift/lighting.glsl> gives for the light from all around. Formulas, no images.
struct ProceduralEnvironment
{
    // The numbers are the shader's. Even is the dim grey a scene has without scene:environment.
    enum class Rig { Even = 0, Studio = 1, ThreePoint = 2, Sunset = 3 };

    Rig rig = Rig::Even;
    float intensity = 1.f;
};

struct ProceduralOutput
{
    enum class Tonemap { None, Aces, Agx };

    // Glow from what is brighter than `threshold`, before exposure and the tone map. Off at amount 0.
    struct Bloom
    {
        float amount = 0.f;    // 0 to 4
        float threshold = 1.f; // 0 to 16, in the values the tone map sees
        float radius = 0.5f;   // 0 to 1, of the canvas height
    };

    bool hdr = false;    // always set with `linear` and `bloom`
    bool linear = false; // the buffers hold linear light and the last step encodes it as sRGB
    Tonemap tonemap = Tonemap::None;
    float exposure = 1.f;
    Bloom bloom;
};

struct ProceduralDrawState
{
    enum class Blend { Alpha, Add, None };
    enum class Cull { None, Back, Front };

    std::vector<std::string> passes; // empty means "main" alone
    Blend blend = Blend::Alpha;
    bool depthWrite = true;
    bool depthTest = true;
    Cull cull = Cull::None;
    bool castShadow = true; // the script default is false for Blend::Add
};

inline constexpr std::array<float, 16> kProceduralIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// One editor node an entry's mesh came through (scene:add's `trace`).
struct ProceduralTraceStep
{
    std::string node;
    bool hasMatrix = false; // the node moved the mesh by `matrix`
    std::array<float, 16> matrix = kProceduralIdentity;
};

struct ProceduralMeshEntry
{
    std::shared_ptr<const ProceduralMesh> mesh;
    std::string shader; // basename of a vert/frag pair in the package, or a built-in material ("drift.pbr")
    // Each uniform is 1, 2, 3, 4 or 16 floats (float/vecN/mat4); the shader declares the type.
    std::map<std::string, std::vector<float>> uniforms;
    // Sampler name to what it reads: a package image ("hull.png"), an image inside a model
    // ("ship.glb#3"), or a target ("@name", "@name.depth", "@main", "@main.depth").
    std::map<std::string, std::string> textures;
    ProceduralDrawState state;
    // Column-major and affine (the last row is 0, 0, 0, 1). Applied after the instance matrices and before
    // the clip's own placement; not part of the mesh, so changing it uploads nothing.
    std::array<float, 16> transform = kProceduralIdentity;
    // Newest first. For the editor alone: it changes nothing that is drawn.
    std::vector<ProceduralTraceStep> trace;

    bool hasTransform() const { return transform != kProceduralIdentity; }
    std::size_t instanceCount() const { return mesh ? mesh->instanceCount() : 0; }
};

struct ProceduralStats
{
    std::size_t meshCount = 0;
    std::size_t vertexCount = 0;    // sum over meshes, before instancing
    std::size_t instanceCount = 0;  // sum over meshes of max(1, instances)
    std::size_t triangleCount = 0;  // before instancing
    std::size_t luaBytesPeak = 0;
    double elapsedMs = 0.0;
};

struct ProceduralScene
{
    std::vector<ProceduralMeshEntry> meshes;
    std::vector<ProceduralLight> lights; // renderers use the first 8
    bool hasCamera = false;
    ProceduralSceneCamera camera;
    std::vector<ProceduralTarget> targets;
    std::vector<ProceduralPass> passes; // in declaration order; the evaluator has checked every name
    ProceduralOutput output;
    ProceduralEnvironment environment;

    // World-space bounds over every mesh including instance transforms; empty scenes have valid == false.
    bool aabbValid = false;
    std::array<float, 3> aabbMin{0, 0, 0};
    std::array<float, 3> aabbMax{0, 0, 0};

    std::vector<std::string> log;    // print() output, oldest first
    std::vector<std::string> errors; // non-empty means an error scene: no meshes, lights or camera
    ProceduralStats stats;

    // True when the script read any field of the `camera` global; the scene cache keys on the camera
    // matrices only then.
    bool cameraRead = false;
    // The same for `time` and `frame`: without it the scene is the one for every time.
    bool timeRead = false;

    // Content hash per mesh (parallel to `meshes`), filled by ProceduralSceneCache so the GL side
    // can key its buffer cache without rehashing every frame. Empty for a scene built elsewhere.
    std::vector<std::uint64_t> meshHashes;

    bool ok() const { return errors.empty(); }
};

} // namespace drift
