#include "engine/render3d/procedural/GlProceduralTargets.h"

#include <algorithm>

// Qt's GLES2 headers stop short of these ES 3.0 constants.
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_TEXTURE_COMPARE_MODE
#define GL_TEXTURE_COMPARE_MODE 0x884C
#endif
#ifndef GL_TEXTURE_COMPARE_FUNC
#define GL_TEXTURE_COMPARE_FUNC 0x884D
#endif
#ifndef GL_COMPARE_REF_TO_TEXTURE
#define GL_COMPARE_REF_TO_TEXTURE 0x884E
#endif

namespace drift::gl {
namespace {

GLuint attachmentTexture(QOpenGLExtraFunctions *gl, const ProceduralTargetSpec &spec, GLint internalFormat,
                         GLenum format, GLenum type, GLint filter, const void *pixels = nullptr)
{
    GLuint texture = 0;
    gl->glGenTextures(1, &texture);
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, spec.width, spec.height, 0, format, type, pixels);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

void compareDepth(QOpenGLExtraFunctions *gl, GLuint texture)
{
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
}

void deleteTarget(QOpenGLExtraFunctions *gl, const ProceduralTargetGpu &target)
{
    gl->glDeleteFramebuffers(1, &target.fbo);
    if (target.colorTexture)
        gl->glDeleteTextures(1, &target.colorTexture);
    if (target.depthTexture)
        gl->glDeleteTextures(1, &target.depthTexture);
}

} // namespace

ProceduralTargetGpu *acquireProceduralTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                             const ProceduralTargetSpec &spec)
{
    auto &cache = rt.procedurals;
    for (auto it = cache.targets.begin(); it != cache.targets.end(); ++it) {
        if (it->inUse || it->width != spec.width || it->height != spec.height || it->hasColor != spec.color
            || it->floatColor != spec.floatColor || it->hasDepth != spec.depth
            || it->depthCompare != spec.depthCompare) {
            continue;
        }
        cache.targets.splice(cache.targets.begin(), cache.targets, it);
        it->inUse = true;
        it->lastUsed = cache.draws;
        return &*it;
    }

    ProceduralTargetGpu target;
    target.width = spec.width;
    target.height = spec.height;
    target.hasColor = spec.color;
    target.floatColor = spec.floatColor;
    target.hasDepth = spec.depth;
    target.depthCompare = spec.depthCompare;
    if (spec.color) {
        target.colorTexture = spec.floatColor
                                  ? attachmentTexture(gl, spec, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_LINEAR)
                                  : attachmentTexture(gl, spec, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    }
    if (spec.depth) {
        // GLES 3.0 samples depth formats with nearest filtering only, unless they compare.
        target.depthTexture = attachmentTexture(gl, spec, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT,
                                                GL_UNSIGNED_INT, spec.depthCompare ? GL_LINEAR : GL_NEAREST);
        if (spec.depthCompare)
            compareDepth(gl, target.depthTexture);
    }
    gl->glGenFramebuffers(1, &target.fbo);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.colorTexture, 0);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, target.depthTexture, 0);
    if (!spec.color) {
        // GL 3.3 calls a framebuffer whose draw buffer names an empty attachment incomplete.
        const GLenum none = GL_NONE;
        gl->glDrawBuffers(1, &none);
        gl->glReadBuffer(GL_NONE);
    }
    const bool complete = gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    QOpenGLFramebufferObject::bindDefault();
    if (!complete) {
        qWarning("GlProceduralTargets: no %dx%d framebuffer", spec.width, spec.height);
        deleteTarget(gl, target);
        return nullptr;
    }

    const size_t pixels = size_t(spec.width) * size_t(spec.height);
    target.bytes = pixels * ((spec.color ? (spec.floatColor ? 8u : 4u) : 0u) + (spec.depth ? 4u : 0u));
    target.inUse = true;
    target.lastUsed = cache.draws;
    cache.targetBytes += target.bytes;
    cache.targets.push_front(target);
    return &cache.targets.front();
}

void releaseProceduralTarget(ProceduralTargetGpu *target)
{
    target->inUse = false;
}

ProceduralTargetGpu *acquireShadowAtlas(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                        QVarLengthArray<QRect, kMaxShadowLights> &tiles, size_t taken)
{
    GLint maxSide = 0;
    gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSide);
    // Targets that fill the cap leave coarse shadows rather than none.
    constexpr size_t kCap = GlRuntime::ProceduralCache::kMaxTargetBytes;
    const size_t budget = std::max(kCap / 8, kCap - std::min(kCap, taken));
    const QSize size = layOutShadowTiles(tiles, maxSide, budget);
    ProceduralTargetSpec spec;
    spec.width = size.width();
    spec.height = size.height();
    spec.color = false;
    spec.depthCompare = true;
    return acquireProceduralTarget(rt, gl, spec);
}

GLuint litShadowMap(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    GLuint &texture = rt.procedurals.litShadowMap;
    if (!texture) {
        const GLuint farthest = 0xffffffffu;
        texture = attachmentTexture(gl, {}, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_LINEAR,
                                    &farthest);
        compareDepth(gl, texture);
    }
    return texture;
}

void trimProceduralTargets(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    auto &cache = rt.procedurals;
    for (auto it = cache.targets.end(); it != cache.targets.begin();) {
        --it;
        const quint64 idle = cache.draws - it->lastUsed;
        const bool drop = !it->inUse && idle > 0
                          && (cache.targetBytes > cache.kMaxTargetBytes || idle > cache.kMaxIdleDraws);
        if (!drop)
            continue;
        deleteTarget(gl, *it);
        cache.targetBytes -= it->bytes;
        it = cache.targets.erase(it);
    }
}

void destroyProceduralTargets(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    for (const ProceduralTargetGpu &target : rt.procedurals.targets)
        deleteTarget(gl, target);
    rt.procedurals.targets.clear();
    rt.procedurals.targetBytes = 0;
    if (rt.procedurals.litShadowMap)
        gl->glDeleteTextures(1, &rt.procedurals.litShadowMap);
    rt.procedurals.litShadowMap = 0;
}

} // namespace drift::gl
