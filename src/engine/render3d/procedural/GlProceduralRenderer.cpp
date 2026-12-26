#include "engine/render3d/procedural/GlProceduralRenderer.h"

#include "engine/gpu/effects/GpuEffectDefinition.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/procedural/ProceduralCamera.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/procedural/ProceduralMaterials.h"
#include "engine/procedural/ProceduralSceneCache.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/render3d/procedural/GlProceduralTargets.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/scene/SceneShadowAtlas.h"
#include "engine/render3d/scene/ShadowMaps.h"

#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QScopeGuard>
#include <QVarLengthArray>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace drift::gl {
namespace {

// GL_PROGRAM_POINT_SIZE: core desktop GL ignores gl_PointSize without it; ES always honours it.
constexpr GLenum kProgramPointSize = 0x8642;
constexpr int kMaxLights = 8;
constexpr size_t kMaxMeshBytes = GlRuntime::ProceduralCache::kMaxBytes;

// The inverse transpose of an entry's transform. All zero for one that flattens the mesh, which leaves it
// without normals as mesh:transform does.
QMatrix3x3 transformNormalMatrix(const std::array<float, 16> &t)
{
    const double a = t[0], b = t[4], c = t[8], d = t[1], e = t[5], f = t[9], g = t[2], h = t[6], i = t[10];
    const double cofactors[9] = {e * i - f * h, f * g - d * i, d * h - e * g, c * h - b * i, a * i - c * g,
                                 b * g - a * h, b * f - c * e, c * d - a * f, a * e - b * d};
    const double det = a * cofactors[0] + b * cofactors[1] + c * cofactors[2];
    float rows[9];
    for (int k = 0; k < 9; ++k)
        rows[k] = det != 0.0 ? float(cofactors[k] / det) : 0.f;
    return QMatrix3x3(rows);
}

// A mesh attribute only counts when its array is the size the vertex count implies; anything else
// is treated as absent rather than read past its end.
struct MeshShape
{
    size_t vertices = 0;
    bool normal = false;
    bool uv = false;
    bool color = false;
    bool instances = false;
    bool instanceColor = false; // stands in for `color`
    std::vector<bool> custom;

    explicit MeshShape(const ProceduralMesh &mesh)
        : vertices(mesh.vertexCount())
        , normal(mesh.normal.size() == mesh.position.size())
        , uv(mesh.uv.size() == vertices * 2)
        , color(mesh.color.size() == vertices * 4)
        , instances(!mesh.instances.empty() && mesh.instances.size() % 16 == 0)
        , instanceColor(instances && mesh.instanceColor.size() == mesh.instanceCount() * 4)
    {
        for (const ProceduralMesh::Custom &c : mesh.custom) {
            custom.push_back(c.components >= 1 && c.components <= 4
                             && c.data.size() == vertices * size_t(c.components));
        }
    }
};

template <typename T>
GLuint uploadBuffer(QOpenGLExtraFunctions *gl, GLenum target, const std::vector<T> &data, size_t *bytes)
{
    GLuint buffer = 0;
    gl->glGenBuffers(1, &buffer);
    gl->glBindBuffer(target, buffer);
    gl->glBufferData(target, GLsizeiptr(data.size() * sizeof(T)), data.data(), GL_STATIC_DRAW);
    *bytes += data.size() * sizeof(T);
    return buffer;
}

void deleteMesh(QOpenGLExtraFunctions *gl, ProceduralMeshGpu &mesh)
{
    for (const auto &[signature, vao] : mesh.vaos)
        gl->glDeleteVertexArrays(1, &vao);
    std::vector<GLuint> buffers{mesh.position, mesh.normal, mesh.uv, mesh.color, mesh.indices, mesh.instances};
    buffers.insert(buffers.end(), mesh.custom.begin(), mesh.custom.end());
    for (GLuint b : buffers) {
        if (b)
            gl->glDeleteBuffers(1, &b);
    }
}

ProceduralMeshGpu &acquireMesh(GlRuntime &rt, QOpenGLExtraFunctions *gl, std::uint64_t hash,
                               const ProceduralMesh &mesh, const MeshShape &shape)
{
    auto &cache = rt.procedurals;
    if (const auto found = cache.index.find(hash); found != cache.index.end()) {
        cache.lru.splice(cache.lru.begin(), cache.lru, found->second);
        return *found->second;
    }
    ProceduralMeshGpu gpu;
    gpu.hash = hash;
    gpu.position = uploadBuffer(gl, GL_ARRAY_BUFFER, mesh.position, &gpu.bytes);
    if (shape.normal)
        gpu.normal = uploadBuffer(gl, GL_ARRAY_BUFFER, mesh.normal, &gpu.bytes);
    if (shape.uv)
        gpu.uv = uploadBuffer(gl, GL_ARRAY_BUFFER, mesh.uv, &gpu.bytes);
    if (shape.color || shape.instanceColor)
        gpu.color = uploadBuffer(gl, GL_ARRAY_BUFFER, shape.instanceColor ? mesh.instanceColor : mesh.color, &gpu.bytes);
    for (size_t i = 0; i < mesh.custom.size(); ++i)
        gpu.custom.push_back(shape.custom[i] ? uploadBuffer(gl, GL_ARRAY_BUFFER, mesh.custom[i].data, &gpu.bytes) : 0u);
    if (shape.instances)
        gpu.instances = uploadBuffer(gl, GL_ARRAY_BUFFER, mesh.instances, &gpu.bytes);
    if (!mesh.indices.empty())
        gpu.indices = uploadBuffer(gl, GL_ELEMENT_ARRAY_BUFFER, mesh.indices, &gpu.bytes);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    cache.totalBytes += gpu.bytes;
    cache.lru.push_front(std::move(gpu));
    cache.index[hash] = cache.lru.begin();
    return cache.lru.front();
}

// The VAO for this mesh as this program reads it: custom attributes go where the program declared
// them, so the same buffers can serve two shaders that order their inputs differently.
GLuint vaoFor(QOpenGLExtraFunctions *gl, ProceduralMeshGpu &gpu, const ProceduralMesh &mesh,
              const MeshShape &shape, const UserProgram &program)
{
    std::string signature;
    for (size_t i = 0; i < mesh.custom.size(); ++i) {
        const qsizetype slot = program.customNames.indexOf(QString::fromStdString(mesh.custom[i].name));
        if (slot >= 0 && shape.custom[i])
            signature += mesh.custom[i].name + '@' + std::to_string(program.customLocations[slot]) + ';';
    }
    for (const auto &[existing, vao] : gpu.vaos) {
        if (existing == signature)
            return vao;
    }

    GLuint vao = 0;
    gl->glGenVertexArrays(1, &vao);
    gl->glBindVertexArray(vao);
    const auto attribute = [gl](GLuint location, GLuint buffer, int components, GLuint divisor = 0) {
        gl->glBindBuffer(GL_ARRAY_BUFFER, buffer);
        gl->glEnableVertexAttribArray(location);
        gl->glVertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, 0, nullptr);
        gl->glVertexAttribDivisor(location, divisor);
    };
    attribute(0, gpu.position, 3);
    if (gpu.normal)
        attribute(1, gpu.normal, 3);
    if (gpu.uv)
        attribute(2, gpu.uv, 2);
    if (gpu.color)
        attribute(3, gpu.color, 4, shape.instanceColor ? 1 : 0);
    for (size_t i = 0; i < mesh.custom.size(); ++i) {
        const qsizetype slot = program.customNames.indexOf(QString::fromStdString(mesh.custom[i].name));
        if (slot >= 0 && gpu.custom[i])
            attribute(GLuint(program.customLocations[slot]), gpu.custom[i], mesh.custom[i].components);
    }
    if (gpu.instances) {
        gl->glBindBuffer(GL_ARRAY_BUFFER, gpu.instances);
        for (int column = 0; column < 4; ++column) {
            const GLuint location = GLuint(12 + column);
            gl->glEnableVertexAttribArray(location);
            gl->glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, 16 * sizeof(float),
                                      reinterpret_cast<const void *>(size_t(column) * 4 * sizeof(float)));
            gl->glVertexAttribDivisor(location, 1);
        }
    }
    if (gpu.indices)
        gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.indices);
    gl->glBindVertexArray(0);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gpu.vaos.emplace_back(std::move(signature), vao);
    return vao;
}

void evictMeshes(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    auto &cache = rt.procedurals;
    while (cache.totalBytes > kMaxMeshBytes && cache.lru.size() > 1) {
        ProceduralMeshGpu &oldest = cache.lru.back();
        deleteMesh(gl, oldest);
        cache.totalBytes -= oldest.bytes;
        cache.index.erase(oldest.hash);
        cache.lru.pop_back();
    }
}

void setMeshUniforms(QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program, const ProceduralMeshEntry &entry)
{
    for (const auto &[name, values] : entry.uniforms) {
        const QString key = QString::fromStdString(name);
        if (drift::isReservedGpuUniform(key))
            continue;
        const int location = program->uniformLocation(key);
        if (location < 0)
            continue;
        switch (values.size()) {
        case 1: gl->glUniform1fv(location, 1, values.data()); break;
        case 2: gl->glUniform2fv(location, 1, values.data()); break;
        case 3: gl->glUniform3fv(location, 1, values.data()); break;
        case 4: gl->glUniform4fv(location, 1, values.data()); break;
        case 16: gl->glUniformMatrix4fv(location, 1, GL_FALSE, values.data()); break;
        default: break;
        }
    }
}

// driftToLinear in <drift/color.glsl>.
float toLinear(float c)
{
    if (c > 1.f)
        return c;
    return c <= 0.04045f ? std::max(c, 0.f) / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// Whether a scene's buffers hold linear light. Eight bits are too few for it, so without float targets the
// shaders encode what they write as in any other scene.
bool storesLinear(GlRuntime &rt, const ProceduralOutput &output)
{
    return output.linear && rt.supportsFloatTargets();
}

// Lights are written in the script's space, so they travel with the scene when the clip moves it.
void setLights(QOpenGLShaderProgram *program, const ProceduralScene &scene, const QMatrix4x4 &model, bool on)
{
    QVector3D positions[kMaxLights];
    QVector3D directions[kMaxLights];
    QVector3D colors[kMaxLights];
    QVector3D linearColors[kMaxLights];
    QVector3D params[kMaxLights];
    const int count = on ? int(std::min<size_t>(scene.lights.size(), kMaxLights)) : 0;
    for (int i = 0; i < count; ++i) {
        const ProceduralLight &light = scene.lights[size_t(i)];
        positions[i] = model.map(QVector3D(light.pos[0], light.pos[1], light.pos[2]));
        QVector3D dir = model.mapVector(QVector3D(light.dir[0], light.dir[1], light.dir[2]));
        if (dir.lengthSquared() > 1e-12f)
            dir.normalize();
        directions[i] = dir;
        colors[i] = QVector3D(light.color[0], light.color[1], light.color[2]) * light.intensity;
        linearColors[i] =
            QVector3D(toLinear(light.color[0]), toLinear(light.color[1]), toLinear(light.color[2])) * light.intensity;
        params[i] = QVector3D(float(int(light.type)), light.range, light.cone);
    }
    program->setUniformValue("u_lightCount", count);
    program->setUniformValueArray("u_lightPos", positions, kMaxLights);
    program->setUniformValueArray("u_lightDir", directions, kMaxLights);
    program->setUniformValueArray("u_lightColor", colors, kMaxLights);
    program->setUniformValueArray("u_driftLightColor", linearColors, kMaxLights);
    program->setUniformValueArray("u_lightParams", params, kMaxLights);
}

void setEnvironment(QOpenGLShaderProgram *program, const ProceduralEnvironment &environment)
{
    program->setUniformValue("u_driftEnvironment", QVector2D(float(int(environment.rig)), environment.intensity));
}

GLenum primitiveFor(ProceduralMesh::Topology topology)
{
    switch (topology) {
    case ProceduralMesh::Topology::Lines: return GL_LINES;
    case ProceduralMesh::Topology::Points: return GL_POINTS;
    case ProceduralMesh::Topology::Triangles: break;
    }
    return GL_TRIANGLES;
}

// The picture a mesh entry names, uploaded on first use. 0 when the request does not carry it.
GLuint packageTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request, const std::string &name)
{
    auto &cache = rt.procedurals;
    for (auto it = cache.textures.begin(); it != cache.textures.end(); ++it) {
        if (it->name == name && it->assetHash == request.assetHash) {
            cache.textures.splice(cache.textures.begin(), cache.textures, it);
            it->lastUsed = cache.draws;
            return it->texture;
        }
    }
    const auto image = request.textures.constFind(QString::fromStdString(name));
    if (image == request.textures.constEnd() || image->isNull())
        return 0;
    ProceduralTextureGpu gpu;
    gpu.assetHash = request.assetHash;
    gpu.name = name;
    gpu.texture = uploadTexture(gl, *image);
    gpu.lastUsed = cache.draws;
    gpu.bytes = size_t(image->width()) * size_t(image->height()) * 4 * 4 / 3; // the mip chain adds a third
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    gl->glGenerateMipmap(GL_TEXTURE_2D);
    cache.textureBytes += gpu.bytes;
    cache.textures.push_front(std::move(gpu));
    return cache.textures.front().texture;
}

void evictTextures(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    auto &cache = rt.procedurals;
    while (cache.textureBytes > cache.kMaxTextureBytes && cache.textures.back().lastUsed != cache.draws) {
        gl->glDeleteTextures(1, &cache.textures.back().texture);
        cache.textureBytes -= cache.textures.back().bytes;
        cache.textures.pop_back();
    }
}

// The rest of the state a draw changes, beyond what GlStateGuard covers.
struct PassStateGuard
{
    QOpenGLExtraFunctions *gl;
    bool es;
    GLboolean pointSize = GL_TRUE;
    GLint blendFunc[4] = {};
    GLfloat clearColor[4] = {};

    explicit PassStateGuard(QOpenGLExtraFunctions *g)
        : gl(g)
        , es(QOpenGLContext::currentContext() && QOpenGLContext::currentContext()->isOpenGLES())
    {
        if (!es)
            pointSize = gl->glIsEnabled(kProgramPointSize);
        gl->glGetIntegerv(GL_BLEND_SRC_RGB, &blendFunc[0]);
        gl->glGetIntegerv(GL_BLEND_DST_RGB, &blendFunc[1]);
        gl->glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendFunc[2]);
        gl->glGetIntegerv(GL_BLEND_DST_ALPHA, &blendFunc[3]);
        gl->glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
        if (!es)
            gl->glEnable(kProgramPointSize);
    }

    ~PassStateGuard()
    {
        if (!pointSize)
            gl->glDisable(kProgramPointSize);
        gl->glBlendFuncSeparate(GLenum(blendFunc[0]), GLenum(blendFunc[1]), GLenum(blendFunc[2]), GLenum(blendFunc[3]));
        gl->glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    }
};

// What a pass is seen through. `proj` always puts the picture's top row at clip y = -1, so every
// framebuffer is stored top row first and uv = ndc * 0.5 + 0.5 finds the same place in all of them.
struct PassCamera
{
    QMatrix4x4 view;
    QMatrix4x4 proj;
    QMatrix4x4 invViewProj; // clip to world
    QVector3D eye;
    bool mirrored = false; // front faces wind the other way
};

struct PassSurface
{
    GLuint framebuffer = 0;
    QSize size;       // px drawn
    QSize resolution; // u_renderResolution: `size` before supersampling
    std::array<float, 4> clear{0, 0, 0, 0}; // straight alpha
    QPoint origin{};         // of `size` in the framebuffer; the clear covers all of it
    bool shadowPass = false; // entries leave their depth and nothing else
    bool addsToOthers = false; // nothing is cleared
};

struct SceneTarget
{
    const ProceduralTarget *spec = nullptr;
    ProceduralTargetGpu *gpu = nullptr;
    bool written = false; // this frame; until then it holds what some earlier frame left in it
};

// What every pass of one clip shares.
struct ClipDraw
{
    GlRuntime &rt;
    QOpenGLExtraFunctions *gl;
    const ProceduralRequest &request;
    const ProceduralScene &scene;
    QString sourceHash;
    TimeUs frameTimeUs; // the frame u_frameIndex counts: request.sourceTimeUs but in a motion blur sample
    const SceneLightInput &sceneLights;
    SceneLightUniforms sceneUniforms;
    PipelineAux aux{};
    drift::GpuEffectDefinition packageUniforms{};
    QMatrix4x4 model{};
    bool floatBuffers = false;
    bool linear = false; // see storesLinear
    bool bindsTextures = false;
    QVarLengthArray<SceneTarget, 8> targets{};
    GLuint mainColor = 0; // "@main": 0 until the main pass is done
    GLuint mainDepth = 0;
    ShadowMaps shadows{};                    // of the script's own lights
    const ShadowMaps *sceneShadows = nullptr; // of the timeline's; null for none

    SceneTarget *findTarget(std::string_view name)
    {
        for (SceneTarget &target : targets) {
            if (target.spec->name == name)
                return &target;
        }
        return nullptr;
    }
};

// The texture behind a name in ProceduralMeshEntry::textures, 0 for none.
GLuint textureNamed(ClipDraw &draw, const std::string &name)
{
    if (!name.starts_with('@'))
        return packageTexture(draw.rt, draw.gl, draw.request, name);
    std::string_view source = std::string_view(name).substr(1);
    const bool depth = source.ends_with(".depth");
    if (depth)
        source.remove_suffix(6);
    if (source == "main")
        return depth ? (draw.mainColor ? draw.mainDepth : 0) : draw.mainColor;
    const SceneTarget *target = draw.findTarget(source);
    if (!target || !target->written)
        return 0;
    return depth ? target->gpu->depthTexture : target->gpu->colorTexture;
}

// Every sampler of the program gets a texture, named by the entry or not, so none is left reading
// what the previous mesh had bound. The units fit: linking fails for a program with more samplers
// than the context has units (the built-in with the most has four, and the shadow maps and the panorama three above them,
// of the 16 that GL 3.3 and GLES 3.0 guarantee). Returns u_driftMaps: which of drift.pbr's have a picture.
QVector4D bindTextures(ClipDraw &draw, const UserProgram &program, const ProceduralMeshEntry &entry)
{
    static constexpr std::string_view kPbrMaps[4] = {"baseColorTexture", "metallicRoughnessTexture", "normalTexture",
                                                     "emissiveTexture"};
    QVector4D maps;
    for (size_t unit = 0; unit < program.samplers.size(); ++unit) {
        const auto &[sampler, location] = program.samplers[unit];
        // First, so an upload binds here and not over the previous sampler's texture.
        draw.gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
        const auto named = entry.textures.find(sampler);
        GLuint texture = named == entry.textures.end() ? 0 : textureNamed(draw, named->second);
        for (int i = 0; texture && i < 4; ++i) {
            if (sampler == kPbrMaps[i])
                maps[i] = 1.f;
        }
        if (!texture)
            texture = transparentTexture(draw.rt, draw.gl);
        draw.gl->glBindTexture(GL_TEXTURE_2D, texture);
        draw.gl->glUniform1i(location, GLint(unit));
    }
    return maps;
}

void unbindTextures(QOpenGLExtraFunctions *gl, const UserProgram &program)
{
    for (size_t unit = 0; unit < program.samplers.size(); ++unit) {
        gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
        gl->glBindTexture(GL_TEXTURE_2D, 0);
    }
    gl->glActiveTexture(GL_TEXTURE0);
}

// The shadow maps go on the units above the program's own samplers. A shadow pass itself reads empty ones,
// since an atlas is what it draws into.
void setShadows(ClipDraw &draw, const UserProgram &user, bool shadowPass)
{
    static const ShadowMaps kNone;
    QOpenGLShaderProgram *program = user.program.get();
    const int unit = int(user.samplers.size());
    program->setUniformValue("u_shadowPass", shadowPass ? 1.f : 0.f);
    bindShadowMaps(draw.rt, draw.gl, program, kScriptShadowUniforms, shadowPass ? kNone : draw.shadows, unit);
    if (draw.sceneLights.lit()) {
        bindShadowMaps(draw.rt, draw.gl, program, kSceneShadowUniforms,
                       shadowPass || !draw.sceneShadows ? kNone : *draw.sceneShadows, unit + 1);
    }
}

void unbindShadows(const ClipDraw &draw, const UserProgram &user)
{
    const int unit = int(user.samplers.size());
    if (user.program->uniformLocation(kScriptShadowUniforms.map) >= 0)
        unbindShadowMaps(draw.gl, unit);
    if (draw.sceneLights.lit() && user.program->uniformLocation(kSceneShadowUniforms.map) >= 0)
        unbindShadowMaps(draw.gl, unit + 1);
}

void applyDrawState(QOpenGLExtraFunctions *gl, const ProceduralDrawState &state)
{
    // With the test disabled GL does not write depth either, so an untested entry that writes it
    // passes always instead.
    if (state.depthTest || state.depthWrite)
        gl->glEnable(GL_DEPTH_TEST);
    else
        gl->glDisable(GL_DEPTH_TEST);
    gl->glDepthFunc(state.depthTest ? GL_LESS : GL_ALWAYS);
    gl->glDepthMask(state.depthWrite ? GL_TRUE : GL_FALSE);
    if (state.cull == ProceduralDrawState::Cull::None) {
        gl->glDisable(GL_CULL_FACE);
    } else {
        gl->glEnable(GL_CULL_FACE);
        gl->glCullFace(state.cull == ProceduralDrawState::Cull::Back ? GL_BACK : GL_FRONT);
    }
    // Shaders emit straight alpha; the framebuffer collects premultiplied colour, which is what the
    // resolve expects. That holds for None too, so blending stays on for its multiply.
    gl->glEnable(GL_BLEND);
    switch (state.blend) {
    case ProceduralDrawState::Blend::Alpha:
        gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        break;
    case ProceduralDrawState::Blend::Add:
        gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        break;
    case ProceduralDrawState::Blend::None:
        gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ZERO, GL_ONE, GL_ZERO);
        break;
    }
}

// Whatever an entry does to the picture, it casts with both of its sides and hides what is behind it.
void applyCasterState(QOpenGLExtraFunctions *gl)
{
    gl->glEnable(GL_DEPTH_TEST);
    gl->glDepthFunc(GL_LESS);
    gl->glDepthMask(GL_TRUE);
    gl->glDisable(GL_CULL_FACE);
    gl->glDisable(GL_BLEND);
}

std::uint64_t meshHashAt(const ProceduralScene &scene, size_t index)
{
    return index < scene.meshHashes.size() && scene.meshHashes[index] ? scene.meshHashes[index]
                                                                      : proceduralMeshHash(*scene.meshes[index].mesh);
}

// Clears `surface`, unless it adds to what is there, and draws the entries `select` picks into it, seen
// through `camera`. Runs inside a GlStateGuard and a PassStateGuard; leaves the default framebuffer bound.
template <typename Select>
void drawEntries(ClipDraw &draw, const PassCamera &camera, const PassSurface &surface, const Select &select)
{
    GlRuntime &rt = draw.rt;
    QOpenGLExtraFunctions *gl = draw.gl;
    const ProceduralRequest &request = draw.request;
    const ProceduralScene &scene = draw.scene;

    gl->glBindFramebuffer(GL_FRAMEBUFFER, surface.framebuffer);
    gl->glViewport(surface.origin.x(), surface.origin.y(), surface.size.width(), surface.size.height());
    const float alpha = surface.clear[3];
    const auto clear = [&](size_t i) { return (draw.linear ? toLinear(surface.clear[i]) : surface.clear[i]) * alpha; };
    gl->glClearColor(clear(0), clear(1), clear(2), alpha);
    gl->glDepthMask(GL_TRUE);
    if (!surface.addsToOthers)
        gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (size_t i = 0; i < scene.meshes.size(); ++i) {
        const ProceduralMeshEntry &entry = scene.meshes[i];
        if (!entry.mesh || entry.mesh->vertexCount() == 0 || !select(entry))
            continue;
        const ProceduralMesh &mesh = *entry.mesh;

        const QString shaderName = QString::fromStdString(entry.shader);
        const auto pair = request.shaders.constFind(shaderName);
        if (pair == request.shaders.constEnd()) {
            const QString key = draw.sourceHash + QLatin1Char('/') + shaderName;
            if (!rt.userPrograms.count(key)) {
                UserProgram missing;
                missing.log = QStringLiteral("shader '%1' is not part of package '%2'")
                                  .arg(shaderName, request.packageId);
                drift::ProceduralDiagnostics::shared().setShader(
                    request.sourceHash, entry.shader, {false, missing.log.toStdString()});
                rt.userPrograms.emplace(key, std::move(missing));
            }
            continue;
        }
        // The built-in materials are compiled once for all packages.
        const bool builtin = drift::isBuiltinShaderName(entry.shader);
        static const QString kBuiltinHash = QStringLiteral("drift");
        QString log;
        const QString &programHash = builtin ? kBuiltinHash : draw.sourceHash;
        const bool sceneLit = draw.sceneLights.lit();
        const UserProgram *user = rt.compileUserProgram(programHash, shaderName, pair->vert, pair->frag, &log, sceneLit);
        bool ownLights = draw.sceneLights.keepsOwnLights();
        if (!user && sceneLit) {
            const std::string variantLog = log.toStdString();
            user = rt.compileUserProgram(programHash, shaderName, pair->vert, pair->frag, &log);
            // A shader that fails either way has nothing to do with the lights.
            if (user) {
                ownLights = true;
                drift::ProceduralDiagnostics::shared().setSceneLightsWarning(request.sourceHash, entry.shader, variantLog);
            }
        }
        if (!user) {
            if (builtin)
                drift::ProceduralDiagnostics::shared().setShader(request.sourceHash, entry.shader, {false, log.toStdString()});
            continue;
        }
        QOpenGLShaderProgram *program = user->program.get();

        const MeshShape shape(mesh);
        ProceduralMeshGpu &gpu = acquireMesh(rt, gl, meshHashAt(scene, i), mesh, shape);

        if (surface.shadowPass)
            applyCasterState(gl);
        else
            applyDrawState(gl, entry.state);
        const bool placed = entry.hasTransform();
        QMatrix4x4 model = draw.model;
        QMatrix3x3 normalMatrix = draw.model.normalMatrix();
        bool mirrored = camera.mirrored;
        if (placed) {
            const QMatrix4x4 transform = fromColumnMajor(entry.transform);
            model = draw.model * transform;
            normalMatrix = normalMatrix * transformNormalMatrix(entry.transform);
            mirrored = mirrored != (transform.determinant() < 0.0);
        }
        // Front faces come out as gl_FrontFacing == true for the outward (v1-v0)x(v2-v0) winding, which
        // is clockwise once the canvas's top-first row order is accounted for.
        gl->glFrontFace(mirrored ? GL_CCW : GL_CW);
        program->bind();
        // Their parameters come from scene:add alone: a package parameter may share a name and not a type.
        static const QMap<QString, QVariant> kNoParams;
        setPackageUniforms(program, draw.packageUniforms, builtin ? kNoParams : request.uniforms, request.projectSize,
                           request.sourceTimeUs, 0.0, &draw.aux);
        if (draw.frameTimeUs != request.sourceTimeUs) {
            const double rate = request.frameRate > 0 ? request.frameRate : 30;
            program->setUniformValue("u_frameIndex", int(std::floor(double(draw.frameTimeUs) * rate / 1'000'000.0 + 0.5)));
        }
        program->setUniformValue("u_model", model);
        program->setUniformValue("u_view", camera.view);
        program->setUniformValue("u_proj", camera.proj);
        program->setUniformValue("u_invViewProj", camera.invViewProj);
        program->setUniformValue("u_normalMatrix", normalMatrix);
        // mesh:transform leaves unit normals, and between vertices the length of each one counts. With
        // instances it would have multiplied their matrices instead, which does not touch the length.
        program->setUniformValue("u_driftUnitNormals", placed && !shape.instances ? 1.f : 0.f);
        program->setUniformValue("u_cameraPos", camera.eye);
        program->setUniformValue("u_renderResolution",
                                 QVector2D(float(surface.resolution.width()), float(surface.resolution.height())));
        program->setUniformValue("u_floatBuffers", draw.floatBuffers ? 1.f : 0.f);
        program->setUniformValue("u_driftLinear", draw.linear ? 1.f : 0.f);
        setLights(program, scene, draw.model, ownLights);
        if (sceneLit)
            draw.sceneUniforms.set(program);
        setEnvironment(program, scene.environment);
        if (sceneLit)
            draw.sceneUniforms.setEnvironment(draw.rt, gl, program, int(user->samplers.size()) + 2); // above setShadows' two
        setMeshUniforms(gl, program, entry);
        const bool bindsTextures = draw.bindsTextures || builtin;
        if (bindsTextures)
            program->setUniformValue("u_driftMaps", bindTextures(draw, *user, entry));
        setShadows(draw, *user, surface.shadowPass);

        gl->glBindVertexArray(vaoFor(gl, gpu, mesh, shape, *user));
        if (!shape.normal)
            gl->glVertexAttrib3f(1, 0.f, 0.f, 0.f);
        if (!shape.uv)
            gl->glVertexAttrib2f(2, 0.f, 0.f);
        if (!shape.color && !shape.instanceColor)
            gl->glVertexAttrib4f(3, 1.f, 1.f, 1.f, 1.f);
        for (int slot = 0; slot < user->customNames.size(); ++slot) {
            bool provided = false;
            for (size_t c = 0; c < mesh.custom.size(); ++c) {
                provided = provided || (shape.custom[c] && mesh.custom[c].name == user->customNames[slot].toStdString());
            }
            if (!provided)
                gl->glVertexAttrib4f(GLuint(user->customLocations[slot]), 0.f, 0.f, 0.f, 0.f);
        }
        if (!shape.instances) {
            for (int column = 0; column < 4; ++column) {
                gl->glVertexAttrib4f(GLuint(12 + column), column == 0 ? 1.f : 0.f, column == 1 ? 1.f : 0.f,
                                     column == 2 ? 1.f : 0.f, column == 3 ? 1.f : 0.f);
            }
        }

        const GLenum primitive = primitiveFor(mesh.topology);
        const GLsizei instances = shape.instances ? GLsizei(mesh.instanceCount()) : 1;
        if (!mesh.indices.empty()) {
            gl->glDrawElementsInstanced(primitive, GLsizei(mesh.indices.size()), GL_UNSIGNED_INT, nullptr, instances);
        } else {
            gl->glDrawArraysInstanced(primitive, 0, GLsizei(mesh.vertexCount()), instances);
        }
        gl->glBindVertexArray(0);
        if (bindsTextures)
            unbindTextures(gl, *user);
        unbindShadows(draw, *user);
        program->release();
    }
    QOpenGLFramebufferObject::bindDefault();
}

bool drawnIn(const ProceduralMeshEntry &entry, const std::string &pass)
{
    const std::vector<std::string> &passes = entry.state.passes;
    return passes.empty() ? pass == "main" : std::find(passes.begin(), passes.end(), pass) != passes.end();
}

// u_view * u_model takes script space to the pixels the projection starts from, and u_proj takes
// those to clip space. Evaluation happens in project px; the render scale only enters through
// u_view, so a half-size preview is the full-size picture shrunk. `jitter` shifts the picture, in canvas
// px; passes that borrow this camera shift with it, so they still line up with main by screen uv.
PassCamera mainCamera(const ProceduralRequest &request, const QSize &canvasSize, const QMatrix4x4 &viewProjection,
                      const QPointF &jitter)
{
    PassCamera out;
    if (request.ownCamera()) {
        const ProceduralSceneCamera &camera = request.scene->camera;
        out.view = fromColumnMajor(proceduralcam::lookAt(camera.eye, camera.target, camera.up));
        const float aspect = float(request.projectSize.width()) / float(std::max(1, request.projectSize.height()));
        // The layer is stored top row first, so the picture is flipped here, once, rather than
        // asking every shader to.
        out.proj.scale(1.f, -1.f, 1.f);
        out.proj *= fromColumnMajor(proceduralcam::perspective(camera.fov, aspect, camera.nearPlane, camera.farPlane));
        out.eye = QVector3D(camera.eye[0], camera.eye[1], camera.eye[2]);
    } else {
        QMatrix4x4 toRender;
        toRender.scale(float(request.renderScale));
        out.view = viewProjection * toRender;
        out.proj.translate(-1.f, -1.f);
        out.proj.scale(2.f / float(canvasSize.width()), 2.f / float(canvasSize.height()));
        bool invertible = false;
        const QVector4D eye = out.view.inverted(&invertible).map(QVector4D(0.f, 0.f, 1.f, 0.f));
        out.eye = invertible && std::abs(eye.w()) > 1e-9f
                      ? eye.toVector3DAffine()
                      : QVector3D(float(request.projectSize.width()) * 0.5f, float(request.projectSize.height()) * 0.5f,
                                  -float(request.pose3d.perspective / std::max(1e-6, request.renderScale)));
    }
    if (!jitter.isNull()) {
        QMatrix4x4 shift;
        shift.translate(float(2.0 * jitter.x() / canvasSize.width()), float(2.0 * jitter.y() / canvasSize.height()));
        out.proj = shift * out.proj;
    }
    out.invViewProj = (out.proj * out.view).inverted();
    return out;
}

// A pass's own camera is written in script space, as lights are, so it moves with the clip.
PassCamera passCamera(const ProceduralPassCamera &camera, const PassCamera &main, const QMatrix4x4 &model,
                      const QSize &size)
{
    if (camera.kind == ProceduralPassCamera::Kind::Main)
        return main;

    if (camera.kind == ProceduralPassCamera::Kind::Mirror) {
        // Reflecting the world in front of the view works whatever the view is; in world mode it is
        // a whole projection, so there is no eye space to reflect in.
        const QVector3D point = model.map(QVector3D(camera.point[0], camera.point[1], camera.point[2]));
        const QVector3D n =
            model.mapVector(QVector3D(camera.normal[0], camera.normal[1], camera.normal[2])).normalized();
        const float d = 2.f * QVector3D::dotProduct(point, n);
        const QMatrix4x4 reflect(1.f - 2.f * n.x() * n.x(), -2.f * n.x() * n.y(), -2.f * n.x() * n.z(), d * n.x(),
                                 -2.f * n.y() * n.x(), 1.f - 2.f * n.y() * n.y(), -2.f * n.y() * n.z(), d * n.y(),
                                 -2.f * n.z() * n.x(), -2.f * n.z() * n.y(), 1.f - 2.f * n.z() * n.z(), d * n.z(),
                                 0.f, 0.f, 0.f, 1.f);
        PassCamera out = main;
        out.view = main.view * reflect;
        out.invViewProj = reflect * main.invViewProj; // a reflection is its own inverse
        out.eye = reflect.map(main.eye);
        out.mirrored = !main.mirrored;
        return out;
    }

    PassCamera out;
    const ProceduralSceneCamera &look = camera.look;
    const float n = look.nearPlane;
    const float f = look.farPlane;
    out.proj.scale(1.f, -1.f, 1.f);
    QVector3D eye(look.eye[0], look.eye[1], look.eye[2]);
    QMatrix4x4 view = fromColumnMajor(proceduralcam::lookAt(look.eye, look.target, look.up));
    if (camera.kind == ProceduralPassCamera::Kind::LookAt) {
        out.proj *= fromColumnMajor(proceduralcam::perspective(look.fov, float(size.width()) / float(size.height()), n, f));
    } else if (camera.kind == ProceduralPassCamera::Kind::Ortho) {
        out.proj *= QMatrix4x4(2.f / camera.orthoWidth, 0.f, 0.f, 0.f,
                               0.f, 2.f / camera.orthoHeight, 0.f, 0.f,
                               0.f, 0.f, 2.f / (f - n), -(f + n) / (f - n),
                               0.f, 0.f, 0.f, 1.f);
    } else {
        view = fromColumnMajor(camera.view);
        const QMatrix4x4 proj = fromColumnMajor(camera.proj);
        out.proj *= proj;
        // The eye is the point a perspective sends to infinity; a parallel projection has none.
        const QVector4D centre = (proj * view).inverted().map(QVector4D(0.f, 0.f, 1.f, 0.f));
        eye = std::abs(centre.w()) > 1e-9f ? centre.toVector3DAffine() : view.inverted().map(QVector3D());
    }
    out.view = view * model.inverted();
    out.eye = model.map(eye);
    out.invViewProj = (out.proj * out.view).inverted();
    return out;
}

bool castsShadow(const ProceduralMeshEntry &entry)
{
    return entry.state.castShadow && entry.mesh && entry.mesh->vertexCount() > 0
           && entry.mesh->topology == ProceduralMesh::Topology::Triangles && drawnIn(entry, "main");
}

// The mesh's bounds in script space with its instances, kept with its buffers so an unchanged mesh is
// walked once. What a vertex shader does to the vertices is not in them.
const std::array<float, 6> &meshBounds(ProceduralMeshGpu &gpu, const ProceduralMesh &mesh, const MeshShape &shape)
{
    if (gpu.boundsKnown)
        return gpu.bounds;
    gpu.boundsKnown = true;
    std::array<float, 3> mn;
    std::array<float, 3> mx;
    if (!mesh.bounds(mn, mx))
        return gpu.bounds;
    constexpr float kInf = std::numeric_limits<float>::infinity();
    std::array<float, 6> bounds{kInf, kInf, kInf, -kInf, -kInf, -kInf};
    static constexpr float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const size_t count = shape.instances ? mesh.instanceCount() : 1;
    for (size_t i = 0; i < count; ++i) {
        const float *m = shape.instances ? &mesh.instances[i * 16] : kIdentity;
        for (size_t row = 0; row < 3; ++row) {
            float low = m[12 + row];
            float high = low;
            for (size_t axis = 0; axis < 3; ++axis) {
                const float a = m[axis * 4 + row] * mn[axis];
                const float b = m[axis * 4 + row] * mx[axis];
                low += std::min(a, b);
                high += std::max(a, b);
            }
            bounds[row] = std::min(bounds[row], low);
            bounds[3 + row] = std::max(bounds[3 + row], high);
        }
    }
    if (std::all_of(bounds.begin(), bounds.end(), [](float v) { return std::isfinite(v); }))
        gpu.bounds = bounds;
    return gpu.bounds;
}

// The boxes of what `scene` casts with, which `placement` takes from script space to the space of the lights.
void appendCasters(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralScene &scene, const QMatrix4x4 &placement,
                   ShadowCasters *casters)
{
    for (size_t i = 0; i < scene.meshes.size(); ++i) {
        if (!castsShadow(scene.meshes[i]))
            continue;
        const ProceduralMesh &mesh = *scene.meshes[i].mesh;
        const MeshShape shape(mesh);
        const std::array<float, 6> &bounds =
            meshBounds(acquireMesh(rt, gl, meshHashAt(scene, i), mesh, shape), mesh, shape);
        if (bounds[0] > bounds[3])
            continue;
        casters->append({bounds, scene.meshes[i].hasTransform() ? placement * fromColumnMajor(scene.meshes[i].transform)
                                                                : placement});
    }
}

// Fills draw.shadows, before any pass has run. Without a shadow light or anything to cast one it
// allocates nothing; without an atlas the lights shine through everything. Nor does it with the script's
// lights put out by the timeline's; a shader without a working scene-lit variant then shines unshadowed.
void drawShadowMaps(ClipDraw &draw)
{
    const ProceduralScene &scene = draw.scene;
    QOpenGLExtraFunctions *gl = draw.gl;
    QVarLengthArray<int, kMaxShadowLights> lights;
    QVarLengthArray<QRect, kMaxShadowLights> tiles;
    if (!draw.sceneLights.keepsOwnLights())
        return;
    const int lightCount = int(std::min<size_t>(scene.lights.size(), kMaxLights));
    for (int i = 0; i < lightCount && lights.size() < kMaxShadowLights; ++i) {
        const ProceduralLight &light = scene.lights[size_t(i)];
        if (!light.shadow.enabled || light.type == ProceduralLight::Type::Point)
            continue;
        lights.append(i);
        tiles.append(QRect(0, 0, light.shadow.size, light.shadow.size));
    }
    if (lights.isEmpty() || std::none_of(scene.meshes.begin(), scene.meshes.end(), castsShadow))
        return;

    ShadowCasters casters;
    appendCasters(draw.rt, gl, scene, QMatrix4x4(), &casters);

    size_t taken = draw.sceneShadows && draw.sceneShadows->atlas ? draw.sceneShadows->atlas->bytes : 0;
    for (const SceneTarget &target : draw.targets)
        taken += target.gpu->bytes;
    ProceduralTargetGpu *atlas = acquireShadowAtlas(draw.rt, gl, tiles, taken);
    if (!atlas)
        return;
    draw.shadows.atlas = atlas;
    const QSize atlasSize(atlas->width, atlas->height);

    ShadowStateGuard guard(gl);
    // All tiles at once, as SceneShadowAtlas does: with a scissored clear for each, the second tile came out
    // as shadow all over on Apple's GL.
    gl->glBindFramebuffer(GL_FRAMEBUFFER, atlas->fbo);
    gl->glScissor(0, 0, atlasSize.width(), atlasSize.height());
    gl->glDepthMask(GL_TRUE);
    gl->glClear(GL_DEPTH_BUFFER_BIT);
    for (qsizetype slot = 0; slot < lights.size(); ++slot) {
        const QRect &tile = tiles[slot];
        const ShadowView view = shadowView(scene.lights[size_t(lights[slot])], casters, tile.width(), draw.model);
        PassSurface surface{atlas->fbo, tile.size(), tile.size()};
        surface.origin = tile.topLeft();
        surface.shadowPass = true;
        surface.addsToOthers = true;
        const PassCamera camera{view.view, view.proj, (view.proj * view.view).inverted(), view.eye};
        drawEntries(draw, camera, surface, castsShadow);
        draw.shadows.set(lights[slot], int(slot), {view, tile}, atlasSize);
    }
}

// The 2x2 box of the clip resolve, keeping the colour premultiplied and in whatever range it has.
constexpr const char *kDownsampleFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_texel; // 1/srcSize
void main() {
    vec4 c = texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5, -0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5, -0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5,  0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5,  0.5));
    fragColor = c * 0.25;
}
)";

// Troy Sobotka's AgX in the polynomial fit of Benjamin Wrensch, from linear light to linear light: the
// curve ends in display values, which the power takes back.
#define DRIFT_AGX_GLSL R"(vec3 agx(vec3 c) {
    c = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
             0.0784335999999992, 0.878468636469772, 0.0784336,
             0.0792237451477643, 0.0791661274605434, 0.879142973793104) * c;
    c = clamp((log2(max(c, vec3(1e-10))) + 12.47393) / 16.5, 0.0, 1.0);
    vec3 c2 = c * c;
    vec3 c4 = c2 * c2;
    c = 15.5 * c4 * c2 - 40.14 * c4 * c + 31.96 * c4 - 6.868 * c2 * c + 0.4298 * c2 + 0.1191 * c - 0.00232;
    c = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
             -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
             -0.0990297440797205, -0.0989611768448433, 1.15107367264116) * c;
    return pow(max(c, vec3(0.0)), vec3(2.2));
}
)"

// scene:output: exposure and tone map over the resolved colour, in a linear scene the sRGB encode, then a
// dither of under one 8-bit step that depends on the pixel alone, so an export repeats exactly.
constexpr const char *kFinishFrag = R"(#version 330 core
#include <drift/color.glsl>
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_texel;  // 1/srcSize
uniform float u_taps;  // 1 = single sample, 2 = 2x2 box
uniform float u_exposure;
uniform float u_tonemap; // ProceduralOutput::Tonemap
uniform float u_decode;  // the source is encoded and the rest wants linear light
uniform float u_encode;
)" DRIFT_AGX_GLSL R"(void main() {
    vec4 c;
    if (u_taps > 1.5) {
        c  = texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5, -0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5, -0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5,  0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5,  0.5));
        c *= 0.25;
    } else {
        c = texture(u_currentTexture, v_texCoord);
    }
    // The upper bound keeps a half-float overflow from turning into inf / inf below.
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
    if (u_decode > 0.5)
        rgb = driftToLinear(rgb);
    rgb = clamp(rgb * u_exposure, 0.0, 65504.0);
    if (u_tonemap > 1.5)
        rgb = agx(rgb);
    else if (u_tonemap > 0.5)
        rgb = rgb * (2.51 * rgb + 0.03) / (rgb * (2.43 * rgb + 0.59) + 0.14);
    if (u_encode > 0.5)
        rgb = driftToSrgb(rgb);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(clamp(rgb, 0.0, 1.0) + (noise - 0.5) / 255.0, clamp(c.a, 0.0, 1.0));
}
)";

// scene:output bloom, one level of the downsample chain: the 13 taps of Jimenez's "Next generation post
// processing in Call of Duty" (2014), half a texel of this level apart. The first level reads the
// picture, at canvas size or twice that, and keeps what is above the threshold, with a knee from half
// the threshold up.
constexpr const char *kBloomDownFrag = R"(#version 330 core
#include <drift/color.glsl>
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_step; // half a texel of this level
uniform float u_first;
uniform float u_decode;
uniform float u_threshold;
vec3 tap(vec2 offset) {
    vec4 c = min(texture(u_currentTexture, v_texCoord + u_step * offset), vec4(65504.0));
    if (u_decode > 0.5 && c.a > 0.0)
        c.rgb = driftToLinear(c.rgb / c.a) * c.a;
    return c.rgb;
}
void main() {
    vec3 c = tap(vec2(0.0)) * 0.125;
    c += (tap(vec2(-2.0, -2.0)) + tap(vec2(2.0, -2.0)) + tap(vec2(-2.0, 2.0)) + tap(vec2(2.0, 2.0))) * 0.03125;
    c += (tap(vec2(0.0, -2.0)) + tap(vec2(-2.0, 0.0)) + tap(vec2(2.0, 0.0)) + tap(vec2(0.0, 2.0))) * 0.0625;
    c += (tap(vec2(-1.0, -1.0)) + tap(vec2(1.0, -1.0)) + tap(vec2(-1.0, 1.0)) + tap(vec2(1.0, 1.0))) * 0.125;
    if (u_first > 0.5) {
        float bright = max(c.r, max(c.g, c.b));
        float knee = 0.5 * u_threshold;
        float soft = clamp(bright - u_threshold + knee, 0.0, 2.0 * knee);
        soft = soft * soft / (4.0 * knee + 1e-5);
        c *= max(soft, bright - u_threshold) / max(bright, 1e-5);
    }
    fragColor = vec4(c, 0.0);
}
)";

// The 3x3 tent over the coarser level, added onto the finer one, which the blend weighs by the alpha.
// Weighing as they are summed keeps every level in range, which an 8-bit chain needs.
constexpr const char *kBloomUpFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_step;     // the spread, in its uv
uniform float u_coarse;  // the coarser level's weight, 1 once it holds a sum
uniform float u_fine;    // the finer level's
void main() {
    vec2 d = u_step;
    vec4 c = texture(u_currentTexture, v_texCoord) * 4.0;
    c += (texture(u_currentTexture, v_texCoord + vec2(-d.x, 0.0)) + texture(u_currentTexture, v_texCoord + vec2(d.x, 0.0))
          + texture(u_currentTexture, v_texCoord + vec2(0.0, -d.y)) + texture(u_currentTexture, v_texCoord + vec2(0.0, d.y))) * 2.0;
    c += texture(u_currentTexture, v_texCoord - d) + texture(u_currentTexture, v_texCoord + d)
         + texture(u_currentTexture, v_texCoord + vec2(d.x, -d.y)) + texture(u_currentTexture, v_texCoord + vec2(-d.x, d.y));
    fragColor = vec4(c.rgb * (u_coarse / 16.0), u_fine);
}
)";

// scene:output as above, with the glow of the chain added to the light. The picture leaves with straight
// alpha, where light without coverage would be lost, so past the silhouette the glow is a layer of its
// own under the picture, covering as much as it is bright once tone mapped. Over black that looks the
// same as the scene drawn on black; over lighter footage it lightens a little less than pure light would.
constexpr const char *kBloomFinishFrag = R"(#version 330 core
#include <drift/color.glsl>
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform sampler2D u_glow; // light, in what the tone map sees
uniform vec2 u_texel;  // 1/srcSize
uniform float u_taps;  // 1 = single sample, 2 = 2x2 box
uniform float u_exposure;
uniform float u_tonemap; // ProceduralOutput::Tonemap
uniform float u_decode;  // the source is encoded and the rest wants linear light
uniform float u_encode;
uniform float u_amount;
)" DRIFT_AGX_GLSL R"(
vec3 shown(vec3 rgb) {
    rgb = clamp(rgb * u_exposure, 0.0, 65504.0);
    if (u_tonemap > 1.5)
        rgb = agx(rgb);
    else if (u_tonemap > 0.5)
        rgb = rgb * (2.51 * rgb + 0.03) / (rgb * (2.43 * rgb + 0.59) + 0.14);
    if (u_encode > 0.5)
        rgb = driftToSrgb(rgb);
    return clamp(rgb, 0.0, 1.0);
}
void main() {
    vec4 c;
    if (u_taps > 1.5) {
        c  = texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5, -0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5, -0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5,  0.5));
        c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5,  0.5));
        c *= 0.25;
    } else {
        c = texture(u_currentTexture, v_texCoord);
    }
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
    if (u_decode > 0.5)
        rgb = driftToLinear(rgb);
    vec3 glow = min(texture(u_glow, v_texCoord).rgb * u_amount, vec3(65504.0));
    float alpha = clamp(c.a, 0.0, 1.0);
    vec3 halo = shown(glow);
    float a = alpha + max(halo.r, max(halo.g, halo.b)) * (1.0 - alpha);
    vec3 straight = a > 0.0 ? (shown(rgb + glow) * alpha + halo * (1.0 - alpha)) / a : vec3(0.0);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(straight + (noise - 0.5) / 255.0, a);
}
)";

// One motion blur sample at its share of the sum, its picture moved by the inverse of u_toSource. The
// bound keeps an infinite highlight finite in the average.
constexpr const char *kMotionAddFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform mat3 u_toSource; // uv to uv
uniform float u_weight;
void main() {
    vec3 p = u_toSource * vec3(v_texCoord, 1.0);
    vec2 uv = p.xy / p.z;
    vec4 c = min(texture(u_currentTexture, uv), vec4(65504.0)) * u_weight;
    bool inside = p.z > 0.0 && all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
    fragColor = inside ? c : vec4(0.0);
}
)";

constexpr const char *kMotionAverageFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_source0;
uniform sampler2D u_source1;
uniform sampler2D u_source2;
uniform sampler2D u_source3;
uniform float u_count;
void main() {
    vec4 c = texture(u_source0, v_texCoord) + texture(u_source1, v_texCoord);
    if (u_count > 2.5)
        c += texture(u_source2, v_texCoord) + texture(u_source3, v_texCoord);
    fragColor = c / u_count;
}
)";

void drawFullscreen(GlRuntime &rt, QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *program, const GlTarget &source,
                    const GlTarget &dest)
{
    dest.fbo->bind();
    gl->glViewport(0, 0, dest.width, dest.height);
    program->bind();
    program->setUniformValue("u_currentTexture", 0);
    program->setUniformValue("u_texel", QVector2D(1.f / float(source.width), 1.f / float(source.height)));
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, source.texture());
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    program->release();
    dest.fbo->release();
}

GlTarget downsampled(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &source, const QSize &size)
{
    QOpenGLShaderProgram *program =
        rt.builtinProgram(QStringLiteral("procedural_downsample"), kQuadVertexShader, kDownsampleFrag);
    GlTarget out = program ? rt.acquireTarget(size.width(), size.height(), false, source.floatColor) : GlTarget{};
    if (!out.isValid())
        return {};
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_CULL_FACE);
    drawFullscreen(rt, gl, program, source, out);
    return out;
}

void setFilter(QOpenGLExtraFunctions *gl, GLuint texture, GLint filter)
{
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
}

// Shaders sample "@main" between texels; pooled targets come with nearest filtering.
void filterLinear(QOpenGLExtraFunctions *gl, GLuint texture)
{
    setFilter(gl, texture, GL_LINEAR);
}

// For the passes that read texel centres. An interpolated uv is a rounding away from the centre, and with
// linear filtering some GPUs then mix in a trace of the neighbour: next to an edge that is a pixel of
// almost no alpha, which straight alpha gives the neighbour's full colour.
void filterNearest(QOpenGLExtraFunctions *gl, GLuint texture)
{
    setFilter(gl, texture, GL_NEAREST);
}

// `glow` is the bloom chain's widest level, or null.
GlTarget finished(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &source, const QSize &size, bool supersample,
                  const ProceduralOutput &output, const GlTarget *glow = nullptr)
{
    static const QByteArray frag =
        ProceduralIncludes::expand(QString::fromLatin1(kFinishFrag), QStringLiteral("finish.frag"), {})->source.toLatin1();
    static const QByteArray bloomFrag =
        ProceduralIncludes::expand(QString::fromLatin1(kBloomFinishFrag), QStringLiteral("bloom_finish.frag"), {})
            ->source.toLatin1();
    QOpenGLShaderProgram *program =
        glow ? rt.builtinProgram(QStringLiteral("procedural_bloom_finish"), kQuadVertexShader, bloomFrag.constData())
             : rt.builtinProgram(QStringLiteral("procedural_finish"), kQuadVertexShader, frag.constData());
    GlTarget out = program ? rt.acquireTarget(size.width(), size.height()) : GlTarget{};
    if (!out.isValid())
        return {};
    program->bind();
    if (glow) {
        program->setUniformValue("u_glow", 1);
        program->setUniformValue("u_amount", output.bloom.amount);
        filterLinear(gl, glow->texture());
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, glow->texture());
        gl->glActiveTexture(GL_TEXTURE0);
    }
    program->setUniformValue("u_taps", supersample ? 2.f : 1.f);
    program->setUniformValue("u_exposure", output.exposure);
    program->setUniformValue("u_tonemap", float(int(output.tonemap)));
    // AgX is defined on linear light, so it gets that in every scene. ACES in a plain scene is the bare
    // curve over display values, which released packages were made with.
    const bool linearLight = output.linear || output.tonemap == ProceduralOutput::Tonemap::Agx;
    program->setUniformValue("u_decode", linearLight && !storesLinear(rt, output) ? 1.f : 0.f);
    program->setUniformValue("u_encode", linearLight ? 1.f : 0.f);
    drawFullscreen(rt, gl, program, source, out);
    if (glow) {
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
        gl->glActiveTexture(GL_TEXTURE0);
    }
    return out;
}

GlTarget clearedTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QSize &size, bool floatColor)
{
    GlTarget out = rt.acquireTarget(size.width(), size.height(), false, floatColor);
    if (!out.isValid())
        return {};
    out.fbo->bind();
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    out.fbo->release();
    return out;
}

// The equal-weight average of a clip's motion blur samples, canvas-sized and premultiplied.
//
// Half floats add up in one target. Without them a running sum would round every sample's share to
// 8 bits, up to half a level each, all in the same direction where the picture is flat. So the
// samples are averaged four at a time, and then those averages: two roundings at most, with never
// more than four samples and three averages held.
class MotionSum
{
public:
    MotionSum(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QSize &size, int count)
        : m_rt(rt)
        , m_gl(gl)
        , m_size(size)
        , m_weight(1.f / float(count))
        , m_float(rt.supportsFloatTargets())
    {
        if (m_float)
            m_sum = clearedTarget(rt, gl, size, true);
    }

    ~MotionSum()
    {
        m_rt.releaseTarget(std::move(m_sum));
        for (Group *group : {&m_samples, &m_averages}) {
            for (GlTarget &target : group->targets)
                m_rt.releaseTarget(std::move(target));
        }
    }

    // An invalid picture counts as a transparent one.
    bool add(GlTarget &&picture, const QTransform &placement)
    {
        const auto release = qScopeGuard([&] { m_rt.releaseTarget(std::move(picture)); });
        if (m_float) {
            if (!m_sum.isValid())
                return false;
            if (!picture.isValid())
                return true;
            m_gl->glEnable(GL_BLEND);
            m_gl->glBlendFunc(GL_ONE, GL_ONE);
            return draw(picture, placement, m_weight, m_sum);
        }
        m_gl->glDisable(GL_BLEND);
        if (!picture.isValid() || !placement.isIdentity()) {
            GlTarget placed = clearedTarget(m_rt, m_gl, m_size, false);
            if (!placed.isValid() || (picture.isValid() && !draw(picture, placement, 1.f, placed))) {
                m_rt.releaseTarget(std::move(placed));
                return false;
            }
            std::swap(picture, placed);
            m_rt.releaseTarget(std::move(placed));
        }
        m_samples.targets[size_t(m_samples.count++)] = std::move(picture);
        if (m_samples.count < 4)
            return true;
        GlTarget average = averaged(m_samples);
        if (!average.isValid())
            return false;
        m_averages.targets[size_t(m_averages.count++)] = std::move(average);
        return true;
    }

    GlTarget take()
    {
        if (m_float)
            return std::move(m_sum);
        m_gl->glDisable(GL_BLEND);
        return m_averages.count == 1 ? std::move(m_averages.targets[0]) : averaged(m_averages);
    }

private:
    struct Group
    {
        std::array<GlTarget, 4> targets;
        int count = 0;
    };

    bool draw(const GlTarget &picture, const QTransform &placement, float weight, const GlTarget &dest)
    {
        QOpenGLShaderProgram *program =
            m_rt.builtinProgram(QStringLiteral("procedural_motion_add"), kQuadVertexShader, kMotionAddFrag);
        if (!program)
            return false;
        QTransform toSource;
        if (!placement.isIdentity()) {
            bool invertible = false;
            const QTransform inverse = placement.inverted(&invertible);
            if (!invertible) // edge on: nothing of the picture shows
                return true;
            toSource = QTransform::fromScale(m_size.width(), m_size.height()) * inverse
                       * QTransform::fromScale(1.0 / m_size.width(), 1.0 / m_size.height());
            filterLinear(m_gl, picture.texture());
        }
        program->bind();
        program->setUniformValue("u_toSource", toSource);
        program->setUniformValue("u_weight", weight);
        drawFullscreen(m_rt, m_gl, program, picture, dest);
        return true;
    }

    // Of two or four targets, which it releases.
    GlTarget averaged(Group &group)
    {
        QOpenGLShaderProgram *program =
            m_rt.builtinProgram(QStringLiteral("procedural_motion_average"), kQuadVertexShader, kMotionAverageFrag);
        GlTarget out = program && group.count >= 2 ? m_rt.acquireTarget(m_size.width(), m_size.height()) : GlTarget{};
        if (out.isValid()) {
            program->bind();
            program->setUniformValue("u_count", float(group.count));
            static constexpr const char *kSamplers[4] = {"u_source0", "u_source1", "u_source2", "u_source3"};
            // Unit 0 last: drawFullscreen binds its source there.
            for (int unit = 3; unit >= 0; --unit) {
                program->setUniformValue(kSamplers[unit], unit);
                m_gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
                m_gl->glBindTexture(GL_TEXTURE_2D, group.targets[size_t(unit < group.count ? unit : 0)].texture());
            }
            drawFullscreen(m_rt, m_gl, program, group.targets[0], out);
            for (int unit = 1; unit < 4; ++unit) {
                m_gl->glActiveTexture(GLenum(GL_TEXTURE0 + unit));
                m_gl->glBindTexture(GL_TEXTURE_2D, 0);
            }
            m_gl->glActiveTexture(GL_TEXTURE0);
        }
        for (GlTarget &target : group.targets)
            m_rt.releaseTarget(std::move(target));
        group.count = 0;
        return out;
    }

    GlRuntime &m_rt;
    QOpenGLExtraFunctions *m_gl;
    QSize m_size;
    float m_weight;
    bool m_float;
    GlTarget m_sum;
    Group m_samples;
    Group m_averages;
};

// Where in its pixel motion blur sample `index` of `count` (a power of two) looks, from the centre:
// the first two Sobol dimensions. Any run of samples covers the pixel evenly, so an edge that moves
// through the shutter stays antialiased, and all of them together average to the centre.
QPointF sampleJitter(int index, int count)
{
    quint32 x = 0;
    quint32 y = 0;
    quint32 vx = 1u << 31;
    quint32 vy = 1u << 31;
    for (quint32 n = quint32(index); n; n >>= 1, vx >>= 1, vy ^= vy >> 1) {
        if (n & 1) {
            x ^= vx;
            y ^= vy;
        }
    }
    const double centre = 0.5 / count - 0.5;
    return QPointF(x / 4294967296.0 + centre, y / 4294967296.0 + centre);
}

bool supersampled(const QSize &canvasSize)
{
    return qint64(canvasSize.width()) * canvasSize.height() <= 1920LL * 1080LL;
}

// GL sizes these in framebuffer pixels, so at another resolution they change size on the canvas.
bool drawsLinesOrPoints(const ProceduralScene &scene)
{
    return std::any_of(scene.meshes.begin(), scene.meshes.end(), [](const ProceduralMeshEntry &entry) {
        return entry.mesh && entry.mesh->topology != ProceduralMesh::Topology::Triangles;
    });
}

// Once per package revision, beside its shaders' logs. A shader's name has no colon, so the entry
// cannot collide with one.
void warnNoFloatTargets(GlRuntime &rt, const ProceduralRequest &request, const QString &sourceHash)
{
    const QString key = sourceHash + QLatin1String("/scene:output");
    if (rt.userPrograms.count(key))
        return;
    UserProgram note;
    note.log = QStringLiteral("this GPU cannot draw to float targets: HDR colour is stored in 8 bits and clips at 1.0");
    drift::ProceduralDiagnostics::shared().setShader(request.sourceHash, "scene:output", {true, note.log.toStdString()});
    rt.userPrograms.emplace(key, std::move(note));
}

struct SceneDraw
{
    const ProceduralRequest &request;
    QSize canvasSize;
    QMatrix4x4 viewProjection;
    std::array<float, 3> globalAudio;
    TimeUs frameTimeUs;
    bool supersample;
    SceneLightInput sceneLights;
    const ShadowMaps *sceneShadows = nullptr;
    QPointF jitter{};             // canvas px
};

// What the passes of `what` share, before any target or shadow map is made. Keeps references into `what`.
ClipDraw clipDraw(GlRuntime &rt, QOpenGLExtraFunctions *gl, const SceneDraw &what)
{
    const ProceduralRequest &request = what.request;
    const ProceduralScene &scene = *request.scene;
    ClipDraw draw{rt, gl, request, scene, QString::fromStdString(request.sourceHash), what.frameTimeUs,
                  what.sceneLights, SceneLightUniforms(what.sceneLights)};
    draw.sceneShadows = what.sceneShadows;
    draw.aux.frameRate = request.frameRate;
    draw.aux.globalAudio = what.globalAudio;
    draw.packageUniforms.regionParams = request.regionParams;
    if (!request.ownCamera())
        draw.model = request.model;

    bool wantsFloat = scene.output.hdr;
    for (const ProceduralTarget &target : scene.targets)
        wantsFloat = wantsFloat || target.format == ProceduralTarget::Format::Rgba16F;
    draw.floatBuffers = wantsFloat && rt.supportsFloatTargets();
    if (wantsFloat && !draw.floatBuffers)
        warnNoFloatTargets(rt, request, draw.sourceHash);
    draw.linear = storesLinear(rt, scene.output);
    for (const ProceduralMeshEntry &entry : scene.meshes)
        draw.bindsTextures = draw.bindsTextures || !entry.textures.empty();
    return draw;
}

// Every pass of one scene. The picture comes back premultiplied and before scene:output, at twice the
// canvas size when it was supersampled and no after pass brought it down. Invalid on failure.
GlTarget drawScene(GlRuntime &rt, QOpenGLExtraFunctions *gl, const SceneDraw &what, GlTarget *depthOut)
{
    const ProceduralRequest &request = what.request;
    const ProceduralScene &scene = *request.scene;
    const QSize &canvasSize = what.canvasSize;
    if (request.ownCamera())
        depthOut = nullptr;

    const int outW = canvasSize.width();
    const int outH = canvasSize.height();
    const bool supersample = what.supersample;
    const int drawW = supersample ? outW * 2 : outW;
    const int drawH = supersample ? outH * 2 : outH;

    ClipDraw draw = clipDraw(rt, gl, what);
    const bool floatMain = scene.output.hdr && draw.floatBuffers;

    bool readsMainDepth = false;
    for (const ProceduralMeshEntry &entry : scene.meshes) {
        for (const auto &[sampler, source] : entry.textures)
            readsMainDepth = readsMainDepth || source == "@main.depth";
    }
    bool hasAfterPass = false;
    for (const ProceduralPass &pass : scene.passes) {
        const bool after = pass.stage == ProceduralPass::Stage::After;
        hasAfterPass = hasAfterPass || after;
    }

    GlTarget scratch;
    GlTarget picture; // main, at canvas size for any after passes and then as they leave it
    bool depthAttached = false;
    const auto detachDepth = [&] {
        if (!depthAttached)
            return;
        scratch.fbo->bind();
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        scratch.fbo->release();
        depthAttached = false;
    };
    const auto cleanup = qScopeGuard([&] {
        detachDepth();
        rt.releaseTarget(std::move(scratch));
        rt.releaseTarget(std::move(picture));
        for (const SceneTarget &target : draw.targets)
            releaseProceduralTarget(target.gpu);
        if (draw.shadows.atlas)
            releaseProceduralTarget(draw.shadows.atlas);
        evictMeshes(rt, gl);
        evictTextures(rt, gl);
        trimProceduralTargets(rt, gl);
    });

    const bool depthTextureWanted = depthOut || readsMainDepth;
    GLuint depthTexture = 0;
    scratch = rt.acquireTarget(drawW, drawH, /*wantDepth=*/!depthTextureWanted, floatMain);
    if (!scratch.isValid())
        return {};
    if (depthTextureWanted) {
        depthTexture = modelClipDepthTexture(rt, gl, drawW, drawH);
        scratch.fbo->bind();
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTexture, 0);
        const bool complete = gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        scratch.fbo->release();
        depthAttached = true;
        if (!complete) {
            // No depth textures here: draw with a plain depth buffer, and the clip does not occlude.
            detachDepth();
            rt.releaseTarget(std::move(scratch));
            depthTexture = 0;
            depthOut = nullptr;
            scratch = rt.acquireTarget(drawW, drawH, /*wantDepth=*/true, floatMain);
            if (!scratch.isValid())
                return {};
        }
    }

    for (const ProceduralTarget &target : scene.targets) {
        const bool explicitSize = target.width > 0 && target.height > 0;
        ProceduralTargetSpec spec;
        spec.width = explicitSize ? target.width : std::max(1, qRound(outW * target.scale));
        spec.height = explicitSize ? target.height : std::max(1, qRound(outH * target.scale));
        spec.color = target.format != ProceduralTarget::Format::Depth;
        spec.floatColor = target.format == ProceduralTarget::Format::Rgba16F && draw.floatBuffers;
        spec.depth = target.depth || !spec.color;
        ProceduralTargetGpu *gpu = acquireProceduralTarget(rt, gl, spec);
        if (!gpu)
            return {};
        draw.targets.append({&target, gpu});
    }

    const PassCamera camera = mainCamera(request, canvasSize, what.viewProjection, what.jitter);
    const auto runTargetPass = [&](const ProceduralPass &pass) {
        SceneTarget *target = draw.findTarget(pass.target);
        if (!target)
            return;
        const QSize size(target->gpu->width, target->gpu->height);
        target->written = false; // not readable while it is being drawn into
        drawEntries(draw, passCamera(pass.camera, camera, draw.model, size),
                    PassSurface{target->gpu->fbo, size, size, pass.clear},
                    [&pass](const ProceduralMeshEntry &entry) { return drawnIn(entry, pass.name); });
        target->written = true;
    };

    {
        GlStateGuard guard(gl);
        PassStateGuard passGuard(gl);
        drawShadowMaps(draw);
        for (const ProceduralPass &pass : scene.passes) {
            if (pass.stage == ProceduralPass::Stage::Before)
                runTargetPass(pass);
        }

        static const std::string kMain = "main";
        drawEntries(draw, camera, PassSurface{scratch.fbo->handle(), QSize(drawW, drawH), canvasSize},
                    [](const ProceduralMeshEntry &entry) { return drawnIn(entry, kMain); });
        detachDepth();

        if (hasAfterPass) {
            if (supersample) {
                picture = downsampled(rt, gl, scratch, canvasSize);
                rt.releaseTarget(std::move(scratch));
            } else {
                picture = std::move(scratch);
            }
            if (!picture.isValid())
                return {};
            filterLinear(gl, picture.texture());
            draw.mainColor = picture.texture();
            draw.mainDepth = depthTexture;
        } else {
            picture = std::move(scratch);
        }
        for (const ProceduralPass &pass : scene.passes) {
            if (pass.stage != ProceduralPass::Stage::After)
                continue;
            if (!pass.target.empty()) {
                runTargetPass(pass);
                continue;
            }
            GlTarget next = rt.acquireTarget(outW, outH, /*wantDepth=*/true, floatMain);
            if (!next.isValid())
                return {};
            drawEntries(draw, passCamera(pass.camera, camera, draw.model, canvasSize),
                        PassSurface{next.fbo->handle(), canvasSize, canvasSize, pass.clear},
                        [&pass](const ProceduralMeshEntry &entry) { return drawnIn(entry, pass.name); });
            rt.releaseTarget(std::move(picture));
            picture = std::move(next);
            filterLinear(gl, picture.texture());
            draw.mainColor = picture.texture();
        }
    }

    if (depthTexture && depthOut) {
        GlTarget depth = packModelClipDepth(rt, gl, depthTexture, canvasSize, supersample);
        if (depth.isValid())
            *depthOut = std::move(depth);
    }
    if (hasAfterPass)
        filterNearest(gl, picture.texture());
    // Not `return picture`: were that elided, `cleanup` would release what the caller gets.
    GlTarget out = std::move(picture);
    return out;
}

constexpr int kBloomLevels = 8;

// The glow of scene:output bloom in `picture`, which stays the caller's: the widest level of the chain, at half
// the canvas size. Invalid on failure.
GlTarget bloomGlow(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &picture, const QSize &canvasSize,
                   const ProceduralOutput &output)
{
    static const QByteArray downFrag =
        ProceduralIncludes::expand(QString::fromLatin1(kBloomDownFrag), QStringLiteral("bloom_down.frag"), {})->source.toLatin1();
    QOpenGLShaderProgram *down = rt.builtinProgram(QStringLiteral("procedural_bloom_down"), kQuadVertexShader, downFrag.constData());
    QOpenGLShaderProgram *up = rt.builtinProgram(QStringLiteral("procedural_bloom_up"), kQuadVertexShader, kBloomUpFrag);
    if (!down || !up)
        return {};

    // Level i is 2^(i+1) canvas px to the texel. The widest is chosen at about a quarter of the reach
    // and the upsample spreads by the rest, so a canvas at half the size, as the preview draws it,
    // takes the same levels less the finest one, with the same spread: preview and export glow alike.
    const ProceduralOutput::Bloom &bloom = output.bloom;
    const double reach = double(bloom.radius) * canvasSize.height();
    const int wanted = std::clamp(int(std::ceil(std::log2(std::max(reach / 4.0, 1.0)))), 1, kBloomLevels);
    std::array<QSize, kBloomLevels> sizes;
    QSize size = canvasSize;
    int count = 0;
    while (count < wanted) {
        size = QSize((size.width() + 1) / 2, (size.height() + 1) / 2);
        if (count > 0 && std::min(size.width(), size.height()) < 2)
            break;
        sizes[size_t(count++)] = size;
    }
    const float spread = float(reach / (4.0 * std::exp2(count)));
    // Each level is worth sqrt(2) times the finer one, the shares adding up to 1. A level's weight
    // follows its size against the canvas, so the finest level, which the preview has no room for, is
    // the only one it lacks: a few percent of the glow at the default radius.
    float total = 0.f;
    for (int i = 0; i < count; ++i)
        total += std::exp2(0.5f * float(i));
    const auto weight = [total](int level) { return std::exp2(0.5f * float(level)) / total; };
    const bool linearLight = output.linear || output.tonemap == ProceduralOutput::Tonemap::Agx;
    const bool decode = linearLight && !storesLinear(rt, output);

    GlStateGuard guard(gl);
    PassStateGuard passGuard(gl);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_CULL_FACE);
    std::array<GlTarget, kBloomLevels> chain;
    const auto release = qScopeGuard([&] {
        for (GlTarget &target : chain)
            rt.releaseTarget(std::move(target));
    });
    for (int i = 0; i < count; ++i) {
        const QSize &level = sizes[size_t(i)];
        GlTarget &dest = chain[size_t(i)];
        dest = rt.acquireTarget(level.width(), level.height(), false, picture.floatColor);
        if (!dest.isValid())
            return {};
        const GlTarget &source = i ? chain[size_t(i - 1)] : picture;
        filterLinear(gl, source.texture());
        down->bind();
        down->setUniformValue("u_step", QVector2D(0.5f / float(level.width()), 0.5f / float(level.height())));
        down->setUniformValue("u_first", i ? 0.f : 1.f);
        down->setUniformValue("u_decode", !i && decode ? 1.f : 0.f);
        down->setUniformValue("u_threshold", bloom.threshold);
        drawFullscreen(rt, gl, down, source, dest);
    }
    gl->glEnable(GL_BLEND);
    gl->glBlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);
    for (int i = count - 1; i > 0; --i) {
        const GlTarget &coarse = chain[size_t(i)];
        filterLinear(gl, coarse.texture());
        up->bind();
        up->setUniformValue("u_step", QVector2D(spread / float(coarse.width), spread / float(coarse.height)));
        up->setUniformValue("u_coarse", i == count - 1 ? weight(i) : 1.f);
        up->setUniformValue("u_fine", weight(i - 1));
        drawFullscreen(rt, gl, up, coarse, chain[size_t(i - 1)]);
    }

    GlTarget out = std::move(chain[0]);
    return out;
}

// scene:output and straight alpha, at canvas size.
GlTarget finishPicture(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &&picture, const QSize &canvasSize,
                       const ProceduralOutput &output)
{
    const bool downsample = picture.width > canvasSize.width();
    if (output.bloom.amount > 0.f) {
        GlTarget glow = bloomGlow(rt, gl, picture, canvasSize, output);
        filterNearest(gl, picture.texture()); // the chain read it between texels
        GlTarget out = glow.isValid() ? finished(rt, gl, picture, canvasSize, downsample, output, &glow) : GlTarget{};
        rt.releaseTarget(std::move(glow));
        // A GPU that cannot make the glow still shows the scene, which the step below finishes without it.
        if (out.isValid()) {
            rt.releaseTarget(std::move(picture));
            return out;
        }
    }
    if (output.hdr || output.tonemap != ProceduralOutput::Tonemap::None || output.exposure != 1.f) {
        GlTarget out = finished(rt, gl, picture, canvasSize, downsample, output);
        rt.releaseTarget(std::move(picture));
        return out;
    }
    return resolveModelClipScratch(rt, gl, std::move(picture), canvasSize, downsample);
}

} // namespace

void destroyGlProcedurals(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    auto &cache = rt.procedurals;
    for (ProceduralMeshGpu &mesh : cache.lru)
        deleteMesh(gl, mesh);
    cache.lru.clear();
    cache.index.clear();
    cache.totalBytes = 0;
    for (const ProceduralTextureGpu &texture : cache.textures)
        gl->glDeleteTextures(1, &texture.texture);
    cache.textures.clear();
    cache.textureBytes = 0;
    destroyProceduralTargets(rt, gl);
}

void addProceduralCasters(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request,
                          const QMatrix4x4 &toLights, ShadowCasters *casters)
{
    appendCasters(rt, gl, *request.scene, toLights * request.model, casters);
}

void drawProceduralDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request, TimeUs frameTimeUs,
                         const std::array<float, 3> &globalAudio, const SceneLightInput &sceneLights, GLuint framebuffer,
                         std::span<const ShadowTile> tiles)
{
    // Lit like the clip's own passes, so that one program serves both.
    const SceneDraw what{request, {}, {}, globalAudio, frameTimeUs, false, sceneLights};
    ClipDraw draw = clipDraw(rt, gl, what);
    GlStateGuard guard(gl);
    PassStateGuard passGuard(gl);
    for (const ShadowTile &tile : tiles) {
        PassCamera camera;
        camera.view = tile.view.view * sceneLights.toLights;
        camera.proj = tile.view.proj;
        camera.invViewProj = (camera.proj * camera.view).inverted();
        camera.eye = sceneLights.toLights.inverted().map(tile.view.eye);
        camera.mirrored = sceneLights.toLights.determinant() < 0.0;
        PassSurface surface{framebuffer, tile.rect.size(), tile.rect.size()};
        surface.origin = tile.rect.topLeft();
        surface.shadowPass = true;
        surface.addsToOthers = true;
        drawEntries(draw, camera, surface, castsShadow);
    }
}

GlTarget drawProceduralClip(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &request,
                            const QSize &canvasSize, const QMatrix4x4 &viewProjection, GlTarget *depthOut,
                            const std::array<float, 3> &globalAudio, const SceneLightInput &sceneLights)
{
    if (!gl || !request.scene || canvasSize.isEmpty() || request.scene->meshes.empty())
        return {};
    ++rt.procedurals.draws;
    GlTarget picture = drawScene(rt, gl,
                                 {request, canvasSize, viewProjection, globalAudio, request.sourceTimeUs,
                                  supersampled(canvasSize), sceneLights, sceneShadowMaps(rt, gl, sceneLights)},
                                 depthOut);
    if (!picture.isValid())
        return {};
    return finishPicture(rt, gl, std::move(picture), canvasSize, request.scene->output);
}

GlTarget drawProceduralMotion(GlRuntime &rt, QOpenGLExtraFunctions *gl, const ProceduralRequest &centre,
                              const std::vector<ProceduralMotionSample> &samples, const QSize &canvasSize,
                              const QMatrix4x4 &viewProjection, GlTarget *depthOut,
                              const std::array<float, 3> &globalAudio, const SceneLightInput &sceneLights)
{
    if (!gl || !centre.scene || canvasSize.isEmpty() || centre.scene->meshes.empty() || samples.empty())
        return {};
    // One draw for the caches, however many samples: what any of them used is still in use.
    ++rt.procedurals.draws;
    if (depthOut && !centre.ownCamera()) {
        // No sample sits at the middle of the shutter, and theirs are at half the resolution and
        // jittered, so the depth takes a draw of its own.
        const SceneDraw still{centre, canvasSize, viewProjection, globalAudio, centre.sourceTimeUs, supersampled(canvasSize),
                              sceneLights, sceneShadowMaps(rt, gl, sceneLights)};
        rt.releaseTarget(drawScene(rt, gl, still, depthOut));
    }

    GlTarget average;
    {
        GlStateGuard guard(gl);
        PassStateGuard passGuard(gl);
        const int count = int(samples.size());
        MotionSum sum(rt, gl, canvasSize, count);
        for (int i = 0; i < count; ++i) {
            const ProceduralMotionSample &sample = samples[size_t(i)];
            GlTarget picture;
            if (sample.request && sample.request->scene && !sample.request->scene->meshes.empty()) {
                // A moving clip has to meet its own shadow where it is now.
                const ShadowMaps *shadows =
                    sceneLights.shadows
                        ? &sceneLights.shadows->withSample(rt, gl, centre, *sample.request, sample.toLights)
                        : nullptr;
                const bool supersample = supersampled(canvasSize) && drawsLinesOrPoints(*sample.request->scene);
                picture = drawScene(rt, gl,
                                    {*sample.request, canvasSize, sample.viewProjection, globalAudio,
                                     centre.sourceTimeUs, supersample,
                                     {sceneLights.lights, sample.toLights, sceneLights.mode}, shadows,
                                     sampleJitter(i, count)},
                                    nullptr);
                if (picture.width > canvasSize.width()) {
                    GlTarget small = downsampled(rt, gl, picture, canvasSize);
                    std::swap(picture, small);
                    rt.releaseTarget(std::move(small));
                }
                if (!picture.isValid())
                    return {};
            }
            gl->glDisable(GL_DEPTH_TEST);
            gl->glDisable(GL_CULL_FACE);
            if (!sum.add(std::move(picture), sample.placement))
                return {};
        }
        average = sum.take();
    }
    if (!average.isValid())
        return {};
    return finishPicture(rt, gl, std::move(average), canvasSize, centre.scene->output);
}

} // namespace drift::gl
