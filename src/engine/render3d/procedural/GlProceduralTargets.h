#pragma once

#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QOpenGLExtraFunctions>

namespace drift::gl {

struct ProceduralTargetSpec
{
    int width = 1;
    int height = 1;
    bool color = true;
    bool floatColor = false; // RGBA16F; only where GlRuntime::supportsFloatTargets()
    bool depth = true;
    bool depthCompare = false; // for a sampler2DShadow: depth compares, and filters linear
};

// A target of that shape from the pool on GlRuntime::procedurals, with whatever it last held in it.
// Colour samples linear and clamped, depth nearest and clamped. Null when the driver refuses it.
// Stays taken until releaseProceduralTarget.
ProceduralTargetGpu *acquireProceduralTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                             const ProceduralTargetSpec &spec);
void releaseProceduralTarget(ProceduralTargetGpu *target);

// Lays the shadow tiles out and takes an atlas for them. They shrink until it fits the byte cap of the pool
// beside the `taken` bytes in use. Null when the driver refuses it.
ProceduralTargetGpu *acquireShadowAtlas(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                        QVarLengthArray<QRect, kMaxShadowLights> &tiles, size_t taken);

// One depth-compare texel at the far plane, which shadows nothing. Leaves no texture bound on the
// active unit.
GLuint litShadowMap(GlRuntime &rt, QOpenGLExtraFunctions *gl);

// Frees idle targets: past the byte cap, least recently used first, and any left unused for long.
void trimProceduralTargets(GlRuntime &rt, QOpenGLExtraFunctions *gl);
void destroyProceduralTargets(GlRuntime &rt, QOpenGLExtraFunctions *gl);

} // namespace drift::gl
