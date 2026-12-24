#pragma once

#include "engine/face/tracking/FaceLandmarker.h"
#include "engine/face/props/FaceModelTransform.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/scene/GlSceneLights.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QMatrix4x4>
#include <QOpenGLExtraFunctions>
#include <QRect>
#include <QSize>
#include <QString>

#include <memory>
#include <span>

namespace drift::model3d {
struct ModelDrawRequest;
}

namespace drift::gl {

// Restores depth/cull/blend/colour-mask/depth-mask on every exit path. Nothing else in GlRuntime
// enables GL_DEPTH_TEST or GL_CULL_FACE, so a leak here makes later fullscreen quads vanish
// intermittently on some drivers.
struct GlStateGuard
{
    QOpenGLExtraFunctions *gl;
    GLboolean depthTest = GL_FALSE;
    GLboolean cullFace = GL_FALSE;
    GLboolean blend = GL_FALSE;
    GLboolean depthMask = GL_TRUE;
    GLboolean colorMask[4] = {GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLint depthFunc = GL_LESS;
    GLint cullFaceMode = GL_BACK;
    GLint frontFace = GL_CCW;

    explicit GlStateGuard(QOpenGLExtraFunctions *g)
        : gl(g)
    {
        depthTest = gl->glIsEnabled(GL_DEPTH_TEST);
        cullFace = gl->glIsEnabled(GL_CULL_FACE);
        blend = gl->glIsEnabled(GL_BLEND);
        gl->glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        gl->glGetBooleanv(GL_COLOR_WRITEMASK, colorMask);
        gl->glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
        gl->glGetIntegerv(GL_CULL_FACE_MODE, &cullFaceMode);
        gl->glGetIntegerv(GL_FRONT_FACE, &frontFace);
    }

    ~GlStateGuard()
    {
        if (depthTest)
            gl->glEnable(GL_DEPTH_TEST);
        else
            gl->glDisable(GL_DEPTH_TEST);
        if (cullFace)
            gl->glEnable(GL_CULL_FACE);
        else
            gl->glDisable(GL_CULL_FACE);
        if (blend)
            gl->glEnable(GL_BLEND);
        else
            gl->glDisable(GL_BLEND);
        gl->glDepthMask(depthMask);
        gl->glColorMask(colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
        gl->glDepthFunc(GLenum(depthFunc));
        gl->glCullFace(GLenum(cullFaceMode));
        gl->glFrontFace(GLenum(frontFace));
    }
};

// Draw a model3d face-prop effect into a new pooled target composited over `source`.
// Returns an invalid target on any failure — callers treat that as grace mode (leave source).
//
// One implementation, two call sites (GpuCompositor::buildLayerTarget and GpuEffectExecutor::
// applyChain), reached from three routing points — EffectProcessor batches this backend into the
// GPU chain. All must land together or preview and facedetect diverge.
GlTarget drawFaceModelEffect(GlRuntime &rt, QOpenGLExtraFunctions *gl, const FaceModelParams &params,
                             const QList<FaceAnchors> &faceSlots, const GlTarget &source);

// Resolve a face overlay onto `source`: box-downsample it to the source size when it was drawn
// supersampled, then composite it over premultiplied. Consumes `overlay` either way, and returns
// an invalid target on failure (having released everything it took).
//
// Shared with the face-swap renderer so the two effects cannot drift apart on supersample
// resolution or blend maths. It reuses the same "face_model_downsample" / "face_model_composite"
// program ids, so both paths hit the same cached programs.
GlTarget resolveFaceOverlay(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &&overlay,
                            const GlTarget &source);

// Look up or upload a model. Null when the CPU load fails. Called only on the GL thread.
GlModelGpu *acquireGlModel(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path);
// Same, from an asset the caller already resolved so the upload matches its parse exactly.
GlModelGpu *acquireGlModel(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path,
                           std::shared_ptr<const ModelAsset> cpu);
// Same, for an asset that is not a file (extruded text): `key` names it in the cache, and must change
// whenever the asset does.
GlModelGpu *acquireGlModelKeyed(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &key,
                                std::shared_ptr<const ModelAsset> cpu);

// Draw a Model3d clip into a new pooled, straight-alpha layer target the size of the canvas,
// placed in the world by the request and seen through `viewProjection` (world -> homogeneous
// canvas px, as cameraViewProjection). With `depthOut`, also its depth in that projection's
// z, packed for the compositor's depth test (left invalid if the GPU cannot provide it).
// `sceneLights` adds the Light clips of the timeline, in linear light over what the clip's own ambient,
// glow and lights give. Invalid on any failure (the compositor then draws nothing for the clip).
GlTarget drawModelClip(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                       const model3d::ModelDrawRequest &request, const QSize &canvasSize,
                       const QMatrix4x4 &viewProjection, GlTarget *depthOut = nullptr,
                       const SceneLightInput &sceneLights = {});

// The sources drawModelClip compiles without scene lights, and the variants it takes with them.
struct ModelClipShaders
{
    const char *vert;
    const char *skinVert;
    const char *frag;
    QByteArray sceneFrag; // with either vertex stage
};
ModelClipShaders modelClipShaders();

// Draw the depth of a model or 3D text request, and nothing else, into `tiles` of `framebuffer`, which
// needs a depth attachment and is not cleared, so casters add up. `toLights` takes the world the request is
// placed in (modelDrawWorld) to the space the views of the tiles start from. Both
// sides of every face count. What a material makes see-through is left out: below its cutoff for a
// cut-out one, below half for a blended one. Leaves the default framebuffer bound. False when nothing
// could be drawn, as for a splat scene.
bool drawModelDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, const model3d::ModelDrawRequest &request,
                    const QSize &canvasSize, const QMatrix4x4 &toLights, GLuint framebuffer,
                    std::span<const ShadowTile> tiles);

// The sources drawModelDepth compiles, which a test compiles for GLES.
struct ModelDepthShaders
{
    const char *vert;
    const char *skinVert;
    const char *frag;
};
ModelDepthShaders modelDepthShaders();

// Finish a model-style clip drawn premultiplied into `scratch` (drawW x drawH, 2x the output when
// `supersample`): box-filter down to the canvas size and unpremultiply into a new straight-alpha
// layer target. Consumes `scratch`; invalid on failure.
GlTarget resolveModelClipScratch(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &&scratch,
                                 const QSize &canvasSize, bool supersample);

// The sampleable depth texture a clip draw attaches to its scratch when the compositor wants the
// clip's depth (one slot on the runtime, resized as needed), and the packing of that texture into
// the layer-sized colour target the depth-aware layer shader unpacks. `supersample` is whether the
// scratch was drawn at twice the output size. Pixels without any depth come out just in
// front of the far plane, since a clip may paint there without writing depth: the compositor's
// GL_LESS against a cleared buffer would drop them at the far plane itself.
GLuint modelClipDepthTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, int width, int height);
GlTarget packModelClipDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, GLuint depthTexture,
                            const QSize &outSize, bool supersample);

void destroyGlModels(GlRuntime &rt, QOpenGLExtraFunctions *gl);

} // namespace drift::gl
