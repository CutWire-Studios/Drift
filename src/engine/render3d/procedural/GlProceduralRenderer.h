#pragma once

#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/scene/GlSceneLights.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QMatrix4x4>
#include <QOpenGLExtraFunctions>
#include <QSize>
#include <QTransform>

#include <array>
#include <span>
#include <vector>

namespace drift {
struct ProceduralRequest;
}

namespace drift::gl {

// Draw a procedural clip into a new pooled, straight-alpha layer target the size of the canvas,
// sibling of drawModelClip.
//
// With a scene camera of the clip's own (request.ownCamera()) the scene is drawn through it, flat,
// and `viewProjection` and `depthOut` are ignored. Otherwise the geometry is project-world and is
// seen through `viewProjection` (world -> homogeneous canvas px at render scale, as
// cameraViewProjection and the 3D view give it); with `depthOut`, the depth the shaders produced
// (including any gl_FragDepth) is packed for the compositor's depth test like a model's.
//
// The scene's passes run around the main one (ProceduralScene::passes). Every framebuffer holds
// premultiplied colour with the picture's top row first, and that is what "@name" and "@main" sample.
//
// `sceneLights` lights the shaders that use <drift/lighting.glsl> with the Light clips of the timeline.
// With Replace every shader finds u_lightCount at 0.
//
// Invalid on failure, which the compositor reads as "draw nothing". Shader compile failures are
// recorded in ProceduralDiagnostics. GL thread only.
GlTarget drawProceduralClip(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request,
                            const QSize &canvasSize, const QMatrix4x4 &viewProjection,
                            GlTarget *depthOut = nullptr,
                            const std::array<float, 3> &globalAudio = {},
                            const SceneLightInput &sceneLights = {});

// One instant of a motion blurred clip's shutter.
struct ProceduralMotionSample
{
    const ProceduralRequest *request = nullptr; // null or without a mesh: the instant is transparent
    QMatrix4x4 viewProjection;
    // Moves the finished picture on the canvas (canvas px), relative to where the compositor puts
    // the clip: what carries a picture as a whole, such as the clip's in and out animation.
    QTransform placement;
    QMatrix4x4 toLights; // SceneLightInput's, at this instant
};

// drawProceduralClip averaged over `samples` (4, 8 or 16, spread evenly over the shutter), in
// premultiplied colour before exposure and tone map. `centre` is the frame itself: its output
// settings apply, u_frameIndex is its frame in every sample, and depthOut is its unblurred depth,
// with the pixels around it just in front of the far plane so the blur there survives the depth test.
//
// Each sample is drawn at canvas resolution, shifted by a fraction of a pixel of its own, so the
// average is antialiased as the supersampled single draw is. The lights of `sceneLights` stay where the
// frame has them; how each sample lies to them is its own `toLights`. A clip that throws a shadow has the
// atlas drawn again for every sample.
GlTarget drawProceduralMotion(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &centre,
                              const std::vector<ProceduralMotionSample> &samples, const QSize &canvasSize,
                              const QMatrix4x4 &viewProjection, GlTarget *depthOut = nullptr,
                              const std::array<float, 3> &globalAudio = {},
                              const SceneLightInput &sceneLights = {});

// The boxes of the meshes that cast in the shadow map of a light of the timeline: triangles drawn in the
// main pass with castShadow on.
void addProceduralCasters(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request,
                          const QMatrix4x4 &toLights, ShadowCasters *casters);

// Draws the depth of those meshes, each with its own shader and u_shadowPass = 1, into `tiles` of
// `framebuffer`, which is not cleared, so casters add up. Runs inside a ShadowStateGuard. `frameTimeUs` is
// the frame u_frameIndex counts, as in a motion blur sample. Leaves the default framebuffer bound.
void drawProceduralDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request, TimeUs frameTimeUs,
                         const std::array<float, 3> &globalAudio, const SceneLightInput &sceneLights, GLuint framebuffer,
                         std::span<const ShadowTile> tiles);

void destroyGlProcedurals(GlRuntime &rt, QOpenGLExtraFunctions *gl);

} // namespace drift::gl
