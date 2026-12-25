#pragma once

#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/scene/GlSceneLights.h"

#include <QMatrix4x4>
#include <QOpenGLExtraFunctions>
#include <QSize>

namespace drift::model3d {
struct ModelDrawRequest;
}

namespace drift::gl {

// Draw a Gaussian splat clip into a new pooled, straight-alpha layer target the size of the
// canvas, placed and seen like drawModelClip. Splats are sorted back to front on the CPU and
// blended over; no depth is produced. Invalid on any failure. GL thread only.
//
// `sceneLights` lights each splat by where it is, from every side, since it has no surface to face the
// light with. Its stored colour then stands for a surface, seen in full only where light falls: with
// Replace the source's ambient is what remains in the dark, with Add it keeps all of its own.
GlTarget drawSplatClip(GlRuntime &rt, QOpenGLExtraFunctions *gl, const model3d::ModelDrawRequest &request,
                       const QSize &canvasSize, const QMatrix4x4 &viewProjection,
                       const SceneLightInput &sceneLights = {});

// The sources drawSplatClip compiles without scene lights, and the vertex stage it takes with them.
struct SplatClipShaders
{
    const char *vert;
    const char *frag;
    QByteArray sceneVert;
};
SplatClipShaders splatClipShaders();

void destroyGlSplats(GlRuntime &rt, QOpenGLExtraFunctions *gl);

} // namespace drift::gl
