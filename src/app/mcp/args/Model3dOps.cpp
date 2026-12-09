#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/Model3dArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::Model3dLoop>
{
    using enum drift::mcp::Model3dLoop;
    static constexpr auto value = glz::enumerate(hold, loop, pingpong, hide);
};

template <>
struct glz::json_schema<drift::mcp::Model3dLightArgs>
{
    schema enabled{.description = "Light on"};
    schema x{.description = "Across the clip's rect, 0 left .. 1 right", .minimum = -1.0, .maximum = 2.0};
    schema y{.description = "Down the clip's rect, 0 top .. 1 bottom", .minimum = -1.0, .maximum = 2.0};
    schema z{.description = "Clip heights from the model's centre; negative is nearer the viewer",
             .minimum = -3.0, .maximum = 3.0};
    schema color{.description = "#rrggbb"};
    schema intensity{.description = "Brightness", .minimum = 0.0, .maximum = 4.0};
    schema radius{.description = "Reach in clip heights", .minimum = 0.05, .maximum = 5.0};
    schema cone{.description = "Spot angle in degrees; 180 is a point light", .minimum = 10.0, .maximum = 180.0};
    schema aimX{.description = "Where a spot points, across the rect 0..1 on the plane through the model's centre",
                .minimum = 0.0, .maximum = 1.0};
    schema aimY{.description = "Where a spot points, down the rect 0..1", .minimum = 0.0, .maximum = 1.0};
};

template <>
struct glz::json_schema<drift::mcp::AddModel3dArgs>
{
    schema path{.description = "Absolute path to a .glb, .sog, .ply, .zip or meta.json file"};
    schema at{.description = "Start seconds (default: playhead)"};
    schema track{.description = "Optional destination graphic track; omitted picks or creates one"};
    schema duration{.description = "Clip length in seconds (default: the first animation's length, 5 s for a static model)"};
    schema animation{.description = "Index into the file's animations (default 0)"};
    schema loop{.description = "Past the animation's end: hold the last frame, loop, ping-pong, or hide (default loop)",
                .defaultValue = std::string_view("loop")};
    schema offset{.description = "Seconds into the animation at the clip's start (default 0)", .defaultValue = 0.0};
    schema scale{.description = "Shorthand: largest extent as a fraction of canvas height (default 0.5); writes scaleX/scaleY",
                 .minimum = 0.01, .maximum = 10.0};
    schema depth{.description = "Shorthand: perspective strength 0 (flat) .. 1 (strong); writes perspective",
                 .minimum = 0.0, .maximum = 1.0};
    schema rotX{.description = "Shorthand: degrees about the model's X axis; writes rotationX = rotX"};
    schema rotY{.description = "Shorthand: degrees about the model's up axis; writes rotationY = -rotY"};
    schema rotZ{.description = "Shorthand: degrees about the model's Z axis; writes rotation = -rotZ"};
    schema lights{.description = "Up to four lights, by index; give only the fields to change, or null to leave a light alone"};
    schema ambient{.description = "Ambient light 0..1 (default 0.35)", .minimum = 0.0, .maximum = 1.0};
    schema modelScale{.description = "Uniform size multiplier about the anchor (default 1)", .minimum = 0.01, .maximum = 100.0};
    schema modelScaleZ{.description = "Extra multiplier on the model's depth only (default 1)", .minimum = 0.01, .maximum = 100.0};
    schema name{.description = "Clip name (default: the file name)"};
};

template <>
struct glz::json_schema<drift::mcp::InspectModel3dArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema path{.description = "Absolute .glb, .sog, .ply, .zip or meta.json path"};
};

template <>
struct glz::json_schema<drift::mcp::SetModel3dSourceArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema path{.description = "Absolute .glb, .sog, .ply, .zip or meta.json path"};
};

template <>
struct glz::json_schema<drift::mcp::SetModel3dOptionsArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema animation{.description = "Index into the file's animations"};
    schema loop{.description = "hold | loop | pingpong | hide"};
    schema offset{.description = "Seconds into the animation at the clip's start"};
    schema scale{.description = "Shorthand: largest extent as a fraction of canvas height; writes scaleX/scaleY",
                 .minimum = 0.01, .maximum = 10.0};
    schema depth{.description = "Shorthand: perspective strength 0..1; writes perspective",
                 .minimum = 0.0, .maximum = 1.0};
    schema rotX{.description = "Shorthand: writes rotationX = rotX"};
    schema rotY{.description = "Shorthand: writes rotationY = -rotY"};
    schema rotZ{.description = "Shorthand: writes rotation = -rotZ"};
    schema lights{.description = "Up to four lights, by index; give only the fields to change, or null to leave a light alone"};
    schema ambient{.description = "Ambient light 0..1", .minimum = 0.0, .maximum = 1.0};
    schema modelScale{.description = "Uniform size multiplier about the anchor", .minimum = 0.01, .maximum = 100.0};
    schema modelScaleZ{.description = "Extra multiplier on the model's depth only", .minimum = 0.01, .maximum = 100.0};
    schema name{.description = "Clip name"};
};

namespace drift::mcp {

namespace {

template <class T>
QString wireName(T value)
{
    const QByteArray json = drift::json::write(value);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

} // namespace

QString toName(Model3dLoop value) { return wireName(value); }

void addModel3dOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opAddModel3d>({
        .name = "add_model3d",
        .toolbox = "model3d",
        .when = "Place a 3D model (.glb) or Gaussian splat",
        .description =
            "Add a glTF binary, or a Gaussian splat scene (.sog, a 3DGS .ply, a .zip or folder bundle holding meta.json/lod-meta.json, or that meta.json), as a model clip on a graphic track, creating one when needed. A model "
            "clip is a 3D layer like any other: its box (positionX/positionY and scaleX/scaleY on its frame) is the front face of the "
            "model's bounding box, z pushes it in depth (+ away from the viewer), rotationX/rotationY/rotation "
            "turn it about the clip's anchor (intrinsic, X then Y then the in-plane spin, the same as a "
            "tilted clip; the world is right-handed, y down, z away), and "
            "perspective is the eye it is seen through when there is no scene camera — set them with "
            "set_transform or set_keyframe like any clip. It occludes and is occluded by other 3D "
            "layers when \"Occlude by depth\" is on in the editor. It starts centred with its largest extent half "
            "the canvas height. scale/depth/rotX/rotY/rotZ are older shorthands still accepted: scale "
            "resizes the box about its centre to that fraction of canvas height, depth sets the "
            "perspective, rotX/rotY/rotZ set the rotations about the model's glTF axes (+y up, +z toward "
            "the viewer; written as rotationX = rotX, rotationY = -rotY, rotation = -rotZ). "
            "modelScale (default 1) resizes the model about the anchor and modelScaleZ (default 1) "
            "multiplies its depth, which is otherwise the geometric mean of the box's width and height "
            "scales. "
            "It is lit by ambient plus up to four point or spot lights (lights), placed like 3D "
            "Relight's across the clip's rect and near or far of the model's centre; they follow the "
            "clip's position and size but not its rotation. Their numbers are keyframable as "
            "model3d.ambient, model3d.modelScale, model3d.modelScaleZ and model3d.light<n>_<x|y|z|intensity|radius|cone|aimX|aimY>. A light's z is in clip heights, + away from the viewer, like the world's. An animated file plays its first animation at its own length unless "
            "duration is given; loop decides what happens past the end. Returns {id, track, index, "
            "animations:[{name, durationSec}], vertexCount, warning?, model3d:{…}}. A splat has no animations or lights "
            "(those options have no effect) and reports splatCount instead of vertexCount.",
    }));
    ops.append(makeOp<&McpDispatcher::opInspectModel3d>({
        .name = "inspect_model3d",
        .toolbox = "model3d",
        .when = "Check a .glb or splat before or after placing it",
        .description = "Parse a model and report what it carries without touching the timeline: animations:[{name, "
                       "durationSec}], vertexCount, primitiveCount, materialCount, textureCount, warning (what "
                       "the loader had to skip — Draco compression, extra material textures, …). Give path for a "
                       "file, or clip for one already on the timeline (adds its model3d options).",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetModel3dSource>({
        .name = "set_model3d_source",
        .toolbox = "model3d",
        .when = "Swap the file under a model clip",
        .description = "Replace the clip's .glb or splat, keeping its transform, length, lighting and keyframes; the "
                       "animation index is clamped to the new file. Returns the inspect summary of the new file.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetModel3dOptions>({
        .name = "set_model3d_options",
        .toolbox = "model3d",
        .when = "Animation, loop or lighting of a model clip",
        .description = "Change how a model clip plays and looks; only supplied keys change. Light values set here "
                       "are plain (non-keyed) values — use set_keyframe with model3d.<key> to animate them. The "
                       "model's placement is its clip transform (set_transform, rotationX/rotationY/z/"
                       "perspective keyframes); scale/depth/rotX/rotY/rotZ are accepted as the shorthands "
                       "add_model3d describes.",
    }));
}

} // namespace drift::mcp
