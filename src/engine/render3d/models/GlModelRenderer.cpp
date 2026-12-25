#include "engine/render3d/models/GlModelRenderer.h"

#include "engine/render3d/models/ModelAnimation.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/models/ModelClipTransform.h"

#include "engine/face/tracking/FaceMesh.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/render3d/models/ModelAsset.h"
#include "engine/render3d/scene/SceneShadowAtlas.h"

#include <QFileInfo>
#include <QMatrix4x4>
#include <QOpenGLContext>
#include <QOpenGLShaderProgram>
#include <QtMath>
#include <QVector>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>

#include <cmath>
#include <cstring>
#include <list>
#include <unordered_map>

// Qt's GLES2 headers stop short of these ES 3.0 constants; the functions exist on every context
// Drift creates.
#ifndef GL_RGBA32F
#define GL_RGBA32F 0x8814
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#include <vector>

namespace drift::gl {
namespace {

constexpr const char *kModelVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec2 a_uv;
uniform mat4 u_mvp;
uniform mat3 u_normalMatrix;
// +1 keep clip z; -1 negate. MediaPipe z is smaller when nearer, but wnToNdc uses
// z_ndc = −z_wn/4, so on a real (forward.z < 0) pose the near side would lose GL_LESS.
// Face props and the warped mesh both draw with −1. XY is unchanged.
uniform float u_flipDepth;
out vec3 v_nrm;
out vec2 v_uv;
void main() {
    v_nrm = normalize(u_normalMatrix * a_nrm);
    v_uv = a_uv;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
    gl_Position.z *= u_flipDepth;
}
)";

// Approximate Blinn-Phong in sRGB (the rest of the compositor is untagged 8-bit). Not
// glTF-conformant PBR — documented as such. Premultiplied output for the compositor.
constexpr const char *kModelFrag = R"(#version 330 core
in vec3 v_nrm;
in vec2 v_uv;
out vec4 fragColor;
uniform vec4 u_baseColorFactor;
uniform sampler2D u_baseColorTexture;
uniform float u_hasBaseColorTexture;
uniform float u_metallic;
uniform float u_roughness;
uniform vec3 u_emissive;
uniform float u_alphaCutoff;
uniform float u_alphaMode; // 0 opaque, 1 mask, 2 blend
uniform vec3 u_lightDir;   // screen-space, toward the surface
uniform float u_lightIntensity;
uniform float u_ambient;
void main() {
    vec4 base = u_baseColorFactor;
    if (u_hasBaseColorTexture > 0.5)
        base *= texture(u_baseColorTexture, v_uv);
    if (u_alphaMode > 0.5 && u_alphaMode < 1.5 && base.a < u_alphaCutoff)
        discard;

    vec3 n = normalize(v_nrm);
    // Two-sided: light the back face when the material asks for it (handled by disabling cull).
    if (!gl_FrontFacing) n = -n;
    vec3 l = normalize(u_lightDir);
    vec3 v = vec3(0.0, 0.0, 1.0);
    vec3 h = normalize(l + v);
    float ndotl = max(dot(n, l), 0.0);
    float ndoth = max(dot(n, h), 0.0);
    float specPower = mix(64.0, 4.0, clamp(u_roughness, 0.0, 1.0));
    vec3 diffuse = base.rgb * (u_ambient + u_lightIntensity * ndotl);
    vec3 specCol = mix(vec3(0.04), base.rgb, clamp(u_metallic, 0.0, 1.0));
    vec3 specular = specCol * (u_lightIntensity * pow(ndoth, specPower));
    vec3 rgb = diffuse + specular + u_emissive;
    float a = (u_alphaMode > 1.5) ? base.a : 1.0;
    fragColor = vec4(rgb * a, a);
}
)";

// Model clips light in world space from the clip's own lights (ModelLight), so their vertex
// stages also hand on the world position. The face-prop effect keeps the screen-space key light
// above and must not change.
constexpr const char *kModelClipVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec2 a_uv;
uniform mat4 u_mvp;
uniform mat4 u_world;
uniform mat3 u_normalMatrix;
out vec3 v_nrm;
out vec3 v_world;
out vec2 v_uv;
void main() {
    v_nrm = normalize(u_normalMatrix * a_nrm);
    v_world = (u_world * vec4(a_pos, 1.0)).xyz;
    v_uv = a_uv;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

// Skinned: every vertex blends up to four palette rows (a rigid vertex has one row at weight one),
// read from a 4×N RGBA32F texture so the joint count is bounded by texture height rather than the
// vertex uniform budget. `highp` on the sampler is explicit: ESSL defaults vertex-stage samplers to
// lowp, and the ES preamble only patches fragment shaders.
constexpr const char *kModelClipSkinVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_joints;
layout(location = 4) in vec4 a_weights;
uniform mat4 u_post;
uniform mat4 u_world;
uniform mat3 u_normalMatrix;
uniform highp sampler2D u_palette;
out vec3 v_nrm;
out vec3 v_world;
out vec2 v_uv;
mat4 paletteRow(int i) {
    return mat4(texelFetch(u_palette, ivec2(0, i), 0),
                texelFetch(u_palette, ivec2(1, i), 0),
                texelFetch(u_palette, ivec2(2, i), 0),
                texelFetch(u_palette, ivec2(3, i), 0));
}
void main() {
    mat4 skin = a_weights.x * paletteRow(int(a_joints.x + 0.5))
              + a_weights.y * paletteRow(int(a_joints.y + 0.5))
              + a_weights.z * paletteRow(int(a_joints.z + 0.5))
              + a_weights.w * paletteRow(int(a_joints.w + 0.5));
    vec4 posed = skin * vec4(a_pos, 1.0);
    v_nrm = normalize(u_normalMatrix * (mat3(skin) * a_nrm));
    v_world = (u_world * posed).xyz;
    v_uv = a_uv;
    gl_Position = u_post * posed;
}
)";

// kModelFrag's material with 3D Relight's lights: inverse-square-ish falloff over each light's
// reach, a soft-edged spot cone, Lambert diffuse and a Blinn highlight per light.
constexpr const char *kModelClipFrag = R"(#version 330 core
in vec3 v_nrm;
in vec3 v_world;
in vec2 v_uv;
out vec4 fragColor;
uniform vec4 u_baseColorFactor;
uniform sampler2D u_baseColorTexture;
uniform float u_hasBaseColorTexture;
uniform float u_metallic;
uniform float u_roughness;
uniform vec3 u_emissive;
uniform float u_alphaCutoff;
uniform float u_alphaMode; // 0 opaque, 1 mask, 2 blend
uniform float u_ambient;
// The viewer: a point (w = 1), or for a parallel view the direction toward it (w = 0).
uniform vec4 u_eye;
uniform vec4 u_lightPos[4];    // world xyz, w = 1 when the light is on
uniform vec3 u_lightColor[4];  // colour times brightness
uniform float u_lightReach[4]; // world px
uniform vec3 u_lightAxis[4];   // a spot's direction
uniform vec2 u_lightCone[4];   // a spot's cos(outer), cos(inner); x < -1 for a point light
void main() {
    vec4 base = u_baseColorFactor;
    if (u_hasBaseColorTexture > 0.5)
        base *= texture(u_baseColorTexture, v_uv);
    if (u_alphaMode > 0.5 && u_alphaMode < 1.5 && base.a < u_alphaCutoff)
        discard;

    vec3 n = normalize(v_nrm);
    if (!gl_FrontFacing) n = -n;
    vec3 v = u_eye.w > 0.5 ? normalize(u_eye.xyz - v_world) : normalize(u_eye.xyz);
    float specPower = mix(64.0, 4.0, clamp(u_roughness, 0.0, 1.0));
    vec3 diffuse = vec3(0.0);
    vec3 shine = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        if (u_lightPos[i].w < 0.5)
            continue;
        vec3 toLight = u_lightPos[i].xyz - v_world;
        float dist = length(toLight);
        vec3 l = toLight / max(dist, 1e-4);
        float ndotl = dot(n, l);
        if (ndotl <= 0.0)
            continue;
        float reach = max(u_lightReach[i], 1e-4);
        float amount = 1.0 / (1.0 + (dist * dist) / (reach * reach));
        if (u_lightCone[i].x >= -1.0)
            amount *= smoothstep(u_lightCone[i].x, u_lightCone[i].y, dot(-l, u_lightAxis[i]));
        diffuse += u_lightColor[i] * ndotl * amount;
        shine += u_lightColor[i] * pow(max(dot(n, normalize(l + v)), 0.0), specPower) * amount;
    }
    vec3 specCol = mix(vec3(0.04), base.rgb, clamp(u_metallic, 0.0, 1.0));
    vec3 rgb = base.rgb * (u_ambient + diffuse) + specCol * shine + u_emissive;
    float a = (u_alphaMode > 1.5) ? base.a : 1.0;
    fragColor = vec4(rgb * a, a);
}
)";

// kModelClipFrag with the scene's lights over its own result, which Light and Environment clips leave as it is
// at intensity 0. Spliced rather than written out, so the clip's own part cannot come to differ.
const QByteArray &modelClipSceneFrag()
{
    static const QByteArray source = [] {
        QByteArray out(kModelClipFrag);
        out.replace("void main() {\n", ProceduralIncludes::sceneLights() + ProceduralIncludes::sceneEnvironment()
                                             + "void main() {\n");
        out.replace("    fragColor = vec4(rgb * a, a);\n", R"(    vec3 surface = driftToLinear(base.rgb);
    float metal = clamp(u_metallic, 0.0, 1.0);
    float rough = clamp(u_roughness, 0.0, 1.0);
    vec3 f0 = mix(vec3(0.04), surface, metal);
    vec3 sceneDiffuse = vec3(0.0);
    vec3 sceneShine = vec3(0.0);
    driftSceneLights(v_world, n, v, f0, rough, sceneDiffuse, sceneShine);
    if (u_driftSceneEnvironmentKind > 0.5) {
        vec3 fresnel = driftFresnel(n, v, f0, rough);
        sceneDiffuse += driftSceneEnvironmentDiffuse(n) * (1.0 - fresnel);
        sceneShine += driftSceneReflection(v, n, rough) * fresnel;
    }
    rgb = driftToSrgb(driftSceneToneMap(driftToLinear(rgb) + surface * (1.0 - metal) * sceneDiffuse + sceneShine));
    fragColor = vec4(rgb * a, a);
)");
        return out;
    }();
    return source;
}

// Depth only, for shadow maps. The skinned pose is kModelClipSkinVert's.
constexpr const char *kModelDepthVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 2) in vec2 a_uv;
uniform mat4 u_mvp;
out vec2 v_uv;
void main() {
    v_uv = a_uv;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

constexpr const char *kModelDepthSkinVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_joints;
layout(location = 4) in vec4 a_weights;
uniform mat4 u_mvp;
uniform highp sampler2D u_palette;
out vec2 v_uv;
mat4 paletteRow(int i) {
    return mat4(texelFetch(u_palette, ivec2(0, i), 0),
                texelFetch(u_palette, ivec2(1, i), 0),
                texelFetch(u_palette, ivec2(2, i), 0),
                texelFetch(u_palette, ivec2(3, i), 0));
}
void main() {
    mat4 skin = a_weights.x * paletteRow(int(a_joints.x + 0.5))
              + a_weights.y * paletteRow(int(a_joints.y + 0.5))
              + a_weights.z * paletteRow(int(a_joints.z + 0.5))
              + a_weights.w * paletteRow(int(a_joints.w + 0.5));
    v_uv = a_uv;
    gl_Position = u_mvp * (skin * vec4(a_pos, 1.0));
}
)";

constexpr const char *kModelDepthFrag = R"(#version 330 core
in vec2 v_uv;
out vec4 fragColor;
uniform sampler2D u_baseColorTexture;
uniform float u_hasBaseColorTexture;
uniform float u_alpha;
uniform float u_cutoff; // 0 for an opaque material
void main() {
    float alpha = u_alpha;
    if (u_hasBaseColorTexture > 0.5)
        alpha *= texture(u_baseColorTexture, v_uv).a;
    if (alpha < u_cutoff)
        discard;
    fragColor = vec4(1.0);
}
)";

// Barycentric wireframe: GS stamps (1,0,0)/(0,1,0)/(0,0,1) so the FS can find triangle edges
// from fwidth(min bary) — thickness stays ~1px regardless of triangle size in clip space.
constexpr const char *kModelGeom = R"(#version 330 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
in vec3 v_nrm[];
in vec2 v_uv[];
out vec3 g_nrm;
out vec2 g_uv;
noperspective out vec3 v_bary;
void main() {
    const vec3 bary[3] = vec3[](vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0));
    for (int i = 0; i < 3; ++i) {
        gl_Position = gl_in[i].gl_Position;
        g_nrm = v_nrm[i];
        g_uv = v_uv[i];
        v_bary = bary[i];
        EmitVertex();
    }
    EndPrimitive();
}
)";

constexpr const char *kModelFillWireFrag = R"(#version 330 core
in vec3 g_nrm;
in vec2 g_uv;
noperspective in vec3 v_bary;
out vec4 fragColor;
uniform vec4 u_baseColorFactor;
uniform sampler2D u_baseColorTexture;
uniform float u_hasBaseColorTexture;
uniform float u_metallic;
uniform float u_roughness;
uniform vec3 u_emissive;
uniform float u_alphaCutoff;
uniform float u_alphaMode;
uniform vec3 u_lightDir;
uniform float u_lightIntensity;
uniform float u_ambient;
uniform float u_fillOpacity;
uniform float u_wireframe;
uniform vec3 u_wireColor;
uniform float u_wireWidth;
void main() {
    vec4 base = u_baseColorFactor;
    if (u_hasBaseColorTexture > 0.5)
        base *= texture(u_baseColorTexture, g_uv);
    if (u_alphaMode > 0.5 && u_alphaMode < 1.5 && base.a < u_alphaCutoff)
        discard;

    vec3 n = normalize(g_nrm);
    if (!gl_FrontFacing) n = -n;
    vec3 l = normalize(u_lightDir);
    vec3 v = vec3(0.0, 0.0, 1.0);
    vec3 h = normalize(l + v);
    float ndotl = max(dot(n, l), 0.0);
    float ndoth = max(dot(n, h), 0.0);
    float specPower = mix(64.0, 4.0, clamp(u_roughness, 0.0, 1.0));
    vec3 diffuse = base.rgb * (u_ambient + u_lightIntensity * ndotl);
    vec3 specCol = mix(vec3(0.04), base.rgb, clamp(u_metallic, 0.0, 1.0));
    vec3 specular = specCol * (u_lightIntensity * pow(ndoth, specPower));
    vec3 rgb = diffuse + specular + u_emissive;
    float a = (u_alphaMode > 1.5) ? base.a : 1.0;
    a *= u_fillOpacity;

    float minBary = min(min(v_bary.x, v_bary.y), v_bary.z);
    float edgeWidth = fwidth(minBary) * max(u_wireWidth, 1e-4);
    float edge = 1.0 - smoothstep(0.0, edgeWidth, minBary);
    if (u_wireframe < 0.5)
        edge = 0.0;
    rgb = mix(rgb, u_wireColor, edge);
    a = max(a, edge);
    fragColor = vec4(rgb * a, a);
}
)";

constexpr const char *kProxyVert = R"(#version 330 core
layout(location = 0) in vec3 a_pos;
uniform mat4 u_mvp;
void main() {
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";

constexpr const char *kProxyFrag = R"(#version 330 core
out vec4 fragColor;
void main() {
    fragColor = vec4(0.0);
}
)";

constexpr const char *kCompositeFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture; // source video
uniform sampler2D u_texture1;       // model overlay (premultiplied)
void main() {
    vec4 base = texture(u_currentTexture, v_texCoord);
    vec4 over = texture(u_texture1, v_texCoord);
    // Premultiplied over: rgb = over.rgb + base.rgb * (1 - over.a)
    fragColor = vec4(over.rgb + base.rgb * (1.0 - over.a),
                     over.a + base.a * (1.0 - over.a));
}
)";

constexpr const char *kDownsampleFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_texel; // 1/srcSize
void main() {
    // 2×2 box for supersample resolve.
    vec4 c = texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5, -0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5, -0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2(-0.5,  0.5));
    c += texture(u_currentTexture, v_texCoord + u_texel * vec2( 0.5,  0.5));
    fragColor = c * 0.25;
}
)";

void buildUvSphere(int segments, int rings, QVector<float> *verts, QVector<uint32_t> *indices)
{
    // pos3 only — the proxy never shades.
    for (int y = 0; y <= rings; ++y) {
        const float v = float(y) / float(rings);
        const float phi = v * float(M_PI);
        const float sp = std::sin(phi);
        const float cp = std::cos(phi);
        for (int x = 0; x <= segments; ++x) {
            const float u = float(x) / float(segments);
            const float theta = u * float(2.0 * M_PI);
            verts->append(sp * std::cos(theta));
            verts->append(cp);
            verts->append(sp * std::sin(theta));
        }
    }
    for (int y = 0; y < rings; ++y) {
        for (int x = 0; x < segments; ++x) {
            const uint32_t i0 = uint32_t(y * (segments + 1) + x);
            const uint32_t i1 = i0 + 1;
            const uint32_t i2 = i0 + uint32_t(segments + 1);
            const uint32_t i3 = i2 + 1;
            indices->append(i0);
            indices->append(i2);
            indices->append(i1);
            indices->append(i1);
            indices->append(i2);
            indices->append(i3);
        }
    }
}

QVector3D screenLightDir(double yawDeg, double pitchDeg)
{
    const double yaw = qDegreesToRadians(yawDeg);
    const double pitch = qDegreesToRadians(pitchDeg);
    // Screen space: +x right, +y up (NDC), +z toward camera. Light direction toward the surface.
    const float x = float(std::sin(yaw) * std::cos(pitch));
    const float y = float(std::sin(pitch));
    const float z = float(std::cos(yaw) * std::cos(pitch));
    QVector3D d(x, y, z);
    if (d.lengthSquared() < 1e-8f)
        return QVector3D(0.f, 0.f, 1.f);
    return d.normalized();
}

// Shared by the face-prop effect and the model clip. The GL call order here is what the face
// effect has always emitted; keep it, the effect's output must stay bit-identical.
void bindModelMaterial(QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *prog,
                       const ModelMaterial &mat, const QVector<GLuint> *textures, bool depthWrite,
                       bool forceBlend)
{
    prog->setUniformValue("u_baseColorFactor", mat.baseColorFactor);
    prog->setUniformValue("u_metallic", mat.metallicFactor);
    prog->setUniformValue("u_roughness", mat.roughnessFactor);
    prog->setUniformValue("u_emissive", mat.emissiveFactor);
    prog->setUniformValue("u_alphaCutoff", mat.alphaCutoff);
    float mode = 0.f;
    if (mat.alphaMode == ModelMaterial::AlphaMode::Mask)
        mode = 1.f;
    else if (mat.alphaMode == ModelMaterial::AlphaMode::Blend)
        mode = 2.f;
    prog->setUniformValue("u_alphaMode", mode);

    const bool hasTex =
        textures && mat.baseColorTexture >= 0 && mat.baseColorTexture < textures->size();
    prog->setUniformValue("u_hasBaseColorTexture", hasTex ? 1.f : 0.f);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, hasTex ? textures->at(mat.baseColorTexture) : 0);

    if (mat.doubleSided)
        gl->glDisable(GL_CULL_FACE);
    else
        gl->glEnable(GL_CULL_FACE);

    gl->glDepthMask(depthWrite ? GL_TRUE : GL_FALSE);
    if (forceBlend || mat.alphaMode == ModelMaterial::AlphaMode::Blend) {
        gl->glEnable(GL_BLEND);
        gl->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        gl->glDisable(GL_BLEND);
    }
}

// Caller binds the VAO. Opaque / MASK first (depth write), then BLEND (depth test, no write).
void drawModelPrimitives(QOpenGLExtraFunctions *gl, QOpenGLShaderProgram *prog,
                         const QList<ModelPrimitive> &primitives,
                         const QList<ModelMaterial> &materials, const QVector<GLuint> *textures,
                         bool forceBlend)
{
    auto drawPrim = [&](const ModelPrimitive &prim, bool depthWrite) {
        const ModelMaterial &mat = materials.at(qBound(0, prim.material, materials.size() - 1));
        bindModelMaterial(gl, prog, mat, textures, depthWrite, forceBlend);
        gl->glDrawElements(GL_TRIANGLES, prim.indexCount, GL_UNSIGNED_INT,
                           reinterpret_cast<void *>(static_cast<uintptr_t>(static_cast<std::size_t>(prim.firstIndex)
                                                                          * sizeof(uint32_t))));
    };

    if (forceBlend) {
        for (const ModelPrimitive &prim : primitives)
            drawPrim(prim, false);
        return;
    }
    for (const ModelPrimitive &prim : primitives) {
        const ModelMaterial &mat = materials.at(qBound(0, prim.material, materials.size() - 1));
        if (mat.alphaMode != ModelMaterial::AlphaMode::Blend)
            drawPrim(prim, true);
    }
    for (const ModelPrimitive &prim : primitives) {
        const ModelMaterial &mat = materials.at(qBound(0, prim.material, materials.size() - 1));
        if (mat.alphaMode == ModelMaterial::AlphaMode::Blend)
            drawPrim(prim, false);
    }
}

// Resolve for the model clip: box-filter when supersampled, and unpremultiply because layer
// targets carry straight alpha. The draw already has the compositor's v=0-is-top rows.
constexpr const char *kModelClipResolveFrag = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_texel;  // 1/srcSize
uniform float u_taps;  // 1 = single sample, 2 = 2x2 box
void main() {
    vec2 uv = v_texCoord;
    vec4 c;
    if (u_taps > 1.5) {
        c  = texture(u_currentTexture, uv + u_texel * vec2(-0.5, -0.5));
        c += texture(u_currentTexture, uv + u_texel * vec2( 0.5, -0.5));
        c += texture(u_currentTexture, uv + u_texel * vec2(-0.5,  0.5));
        c += texture(u_currentTexture, uv + u_texel * vec2( 0.5,  0.5));
        c *= 0.25;
    } else {
        c = texture(u_currentTexture, uv);
    }
    fragColor = vec4(c.a > 0.0 ? c.rgb / c.a : vec3(0.0), c.a);
}
)";

// The model's depth for the compositor's depth test, nearest of the supersampled taps, packed
// into 24 bits of RGB (a colour target is what the layer pipeline carries). The layer shader's
// depth variant unpacks it into gl_FragDepth.
constexpr const char *kModelClipDepthFrag = R"(#version 330 core
out vec4 fragColor;
uniform highp sampler2D u_depth;
uniform float u_taps;
void main() {
    ivec2 base = ivec2(gl_FragCoord.xy) * int(u_taps + 0.5);
    float d = texelFetch(u_depth, base, 0).r;
    if (u_taps > 1.5) {
        d = min(d, texelFetch(u_depth, base + ivec2(1, 0), 0).r);
        d = min(d, texelFetch(u_depth, base + ivec2(0, 1), 0).r);
        d = min(d, texelFetch(u_depth, base + ivec2(1, 1), 0).r);
    }
    // One step short of the far plane. Glass and additive draws write no depth, so their pixels are
    // still at the cleared 1.0, where the compositor's GL_LESS would drop them. The
    // rounding alone would give 2^24 there, which does not fit the three bytes.
    float v = min(floor(clamp(d, 0.0, 1.0) * 16777215.0 + 0.5), 16777214.0);
    float r = floor(v / 65536.0);
    float g = floor((v - r * 65536.0) / 256.0);
    float b = v - r * 65536.0 - g * 256.0;
    fragColor = vec4(r, g, b, 255.0) / 255.0;
}
)";

// A depth texture of the scratch's size on the runtime's single slot, created or resized as needed.
GLuint modelDepthTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, int width, int height)
{
    if (rt.modelDepthTexture && rt.modelDepthSize == QSize(width, height))
        return rt.modelDepthTexture;
    if (!rt.modelDepthTexture)
        gl->glGenTextures(1, &rt.modelDepthTexture);
    gl->glBindTexture(GL_TEXTURE_2D, rt.modelDepthTexture);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT,
                     GL_UNSIGNED_INT, nullptr);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    rt.modelDepthSize = QSize(width, height);
    return rt.modelDepthTexture;
}

} // namespace

namespace {

void deleteRigGpu(QOpenGLExtraFunctions *gl, GlModelGpu &m)
{
    if (m.rigVao)
        gl->glDeleteVertexArrays(1, &m.rigVao);
    if (m.rigVbo)
        gl->glDeleteBuffers(1, &m.rigVbo);
    if (m.rigIbo)
        gl->glDeleteBuffers(1, &m.rigIbo);
    if (m.paletteTex)
        gl->glDeleteTextures(1, &m.paletteTex);
    m.rigVao = m.rigVbo = m.rigIbo = m.paletteTex = 0;
    m.paletteRows = 0;
}

// Uploads the rig's vertex streams and allocates the palette texture the first time an animated
// file is drawn as a clip. The face effect never reaches this, so it never pays for it.
bool ensureRigGpu(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlModelGpu &m)
{
    if (m.rigVao)
        return true;
    if (!m.cpu || !m.cpu->rig)
        return false;
    const ModelRig &rig = *m.cpu->rig;

    gl->glGenVertexArrays(1, &m.rigVao);
    gl->glGenBuffers(1, &m.rigVbo);
    gl->glGenBuffers(1, &m.rigIbo);
    gl->glBindVertexArray(m.rigVao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, m.rigVbo);
    gl->glBufferData(GL_ARRAY_BUFFER, rig.vertices.size() * int(sizeof(float)),
                     rig.vertices.constData(), GL_STATIC_DRAW);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.rigIbo);
    gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER, rig.indices.size() * int(sizeof(uint32_t)),
                     rig.indices.constData(), GL_STATIC_DRAW);
    const int stride = kRigVertStride * int(sizeof(float));
    const int sizes[5] = {3, 3, 2, 4, 4};
    int offset = 0;
    for (int i = 0; i < 5; ++i) {
        gl->glEnableVertexAttribArray(GLuint(i));
        gl->glVertexAttribPointer(GLuint(i), sizes[i], GL_FLOAT, GL_FALSE, stride,
                                  reinterpret_cast<void *>(qintptr(offset) * qintptr(sizeof(float))));
        offset += sizes[i];
    }
    gl->glBindVertexArray(0);

    m.paletteRows = rig.paletteSize;
    gl->glGenTextures(1, &m.paletteTex);
    gl->glBindTexture(GL_TEXTURE_2D, m.paletteTex);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4, m.paletteRows, 0, GL_RGBA, GL_FLOAT, nullptr);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glBindTexture(GL_TEXTURE_2D, 0);

    const size_t bytes = size_t(rig.vertices.size()) * sizeof(float)
                         + size_t(rig.indices.size()) * sizeof(uint32_t)
                         + size_t(m.paletteRows) * 4 * 16;
    m.vramBytes += bytes;
    rt.models.totalBytes += bytes;
    return true;
}

// Each palette row is one mat4, column by column — QMatrix4x4::constData() is column-major, so
// the sixteen floats map straight onto the four texels.
void uploadPalette(QOpenGLExtraFunctions *gl, const GlModelGpu &m, const QVector<QMatrix4x4> &palette)
{
    const int rows = std::min(m.paletteRows, int(palette.size()));
    if (rows <= 0)
        return;
    // Extruded text refills up to a few thousand rows every frame.
    thread_local std::vector<float> texels;
    texels.resize(size_t(rows) * 16);
    for (int r = 0; r < rows; ++r)
        std::memcpy(texels.data() + size_t(r) * 16, palette[r].constData(), 16 * sizeof(float));
    gl->glBindTexture(GL_TEXTURE_2D, m.paletteTex);
    gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, rows, GL_RGBA, GL_FLOAT, texels.data());
}

} // namespace

GlModelGpu *acquireGlModel(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path)
{
    if (path.isEmpty())
        return nullptr;
    return acquireGlModel(rt, gl, path, loadModelAssetCached(path));
}

GlModelGpu *acquireGlModel(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path,
                           std::shared_ptr<const ModelAsset> cpu)
{
    if (path.isEmpty() || !cpu)
        return nullptr;

    const QFileInfo info(path);
    return acquireGlModelKeyed(rt, gl,
                               info.absoluteFilePath() + QLatin1Char(':')
                                   + QString::number(info.lastModified().toMSecsSinceEpoch()),
                               std::move(cpu));
}

GlModelGpu *acquireGlModelKeyed(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &key,
                                std::shared_ptr<const ModelAsset> cpu)
{
    if (key.isEmpty() || !cpu)
        return nullptr;

    auto &cache = rt.models;
    const auto existing = cache.index.find(key);
    if (existing != cache.index.end()) {
        cache.lru.splice(cache.lru.begin(), cache.lru, existing->second);
        return &(*existing->second);
    }

    GlModelGpu gpu;
    gpu.key = key;
    gpu.cpu = cpu;

    gl->glGenVertexArrays(1, &gpu.vao);
    gl->glGenBuffers(1, &gpu.vbo);
    gl->glGenBuffers(1, &gpu.ibo);
    gl->glBindVertexArray(gpu.vao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
    gl->glBufferData(GL_ARRAY_BUFFER, cpu->vertices.size() * int(sizeof(float)),
                     cpu->vertices.constData(), GL_STATIC_DRAW);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
    gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER, cpu->indices.size() * int(sizeof(uint32_t)),
                     cpu->indices.constData(), GL_STATIC_DRAW);
    const int stride = 8 * int(sizeof(float));
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(0));
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<void *>(3 * sizeof(float)));
    gl->glEnableVertexAttribArray(2);
    gl->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<void *>(6 * sizeof(float)));
    gl->glBindVertexArray(0);

    gpu.textures.resize(cpu->images.size());
    for (int i = 0; i < cpu->images.size(); ++i) {
        GLuint tex = 0;
        gl->glGenTextures(1, &tex);
        gl->glBindTexture(GL_TEXTURE_2D, tex);
        const QImage &img = cpu->images.at(i);
        // GLES 3.0 headers (what QOpenGLExtraFunctions sees on Android) do not define
        // GL_RGBA8. Unsized GL_RGBA is the same upload GlRuntime already uses for 2D textures.
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, img.constBits());
        gl->glGenerateMipmap(GL_TEXTURE_2D);
        // Wrap modes come from the first material that references this image; default REPEAT.
        int wrapS = 10497, wrapT = 10497;
        for (const ModelMaterial &m : cpu->materials) {
            if (m.baseColorTexture == i) {
                wrapS = m.wrapS;
                wrapT = m.wrapT;
                break;
            }
        }
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrapS);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrapT);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gpu.textures[i] = tex;
        gpu.vramBytes += size_t(img.width()) * size_t(img.height()) * 4;
    }
    gpu.vramBytes += size_t(cpu->vertices.size()) * sizeof(float)
                     + size_t(cpu->indices.size()) * sizeof(uint32_t);

    cache.lru.push_front(std::move(gpu));
    cache.index[key] = cache.lru.begin();
    cache.totalBytes += cache.lru.front().vramBytes;

    while ((cache.lru.size() > cache.kMaxModels || cache.totalBytes > cache.kMaxBytes)
           && cache.lru.size() > 1) {
        auto last = std::prev(cache.lru.end());
        if (last->vao) {
            gl->glDeleteVertexArrays(1, &last->vao);
            gl->glDeleteBuffers(1, &last->vbo);
            gl->glDeleteBuffers(1, &last->ibo);
            for (GLuint t : last->textures)
                gl->glDeleteTextures(1, &t);
        }
        deleteRigGpu(gl, *last);
        cache.totalBytes -= last->vramBytes;
        cache.index.erase(last->key);
        cache.lru.erase(last);
    }

    return &cache.lru.front();
}

void destroyGlModels(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    if (gl) {
        for (GlModelGpu &m : rt.models.lru) {
            if (m.vao)
                gl->glDeleteVertexArrays(1, &m.vao);
            if (m.vbo)
                gl->glDeleteBuffers(1, &m.vbo);
            if (m.ibo)
                gl->glDeleteBuffers(1, &m.ibo);
            for (GLuint t : m.textures)
                gl->glDeleteTextures(1, &t);
            deleteRigGpu(gl, m);
        }
        if (rt.headProxy.vao) {
            gl->glDeleteVertexArrays(1, &rt.headProxy.vao);
            gl->glDeleteBuffers(1, &rt.headProxy.vbo);
            gl->glDeleteBuffers(1, &rt.headProxy.ibo);
            rt.headProxy = {};
        }
        if (rt.faceMesh.vao) {
            gl->glDeleteVertexArrays(1, &rt.faceMesh.vao);
            gl->glDeleteBuffers(1, &rt.faceMesh.vbo);
            gl->glDeleteBuffers(1, &rt.faceMesh.ibo);
            rt.faceMesh = {};
        }
        if (rt.faceSwapMesh.vao) {
            gl->glDeleteVertexArrays(1, &rt.faceSwapMesh.vao);
            gl->glDeleteBuffers(1, &rt.faceSwapMesh.vbo);
            gl->glDeleteBuffers(1, &rt.faceSwapMesh.ibo);
            rt.faceSwapMesh = {};
        }
        if (rt.face111Mesh.vao) {
            gl->glDeleteVertexArrays(1, &rt.face111Mesh.vao);
            gl->glDeleteBuffers(1, &rt.face111Mesh.vbo);
            gl->glDeleteBuffers(1, &rt.face111Mesh.ibo);
            rt.face111Mesh = {};
        }
    }
    rt.models.lru.clear();
    rt.models.index.clear();
    rt.models.totalBytes = 0;
}

void ensureHeadProxy(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    if (rt.headProxy.vao)
        return;
    QVector<float> verts;
    QVector<uint32_t> indices;
    buildUvSphere(24, 16, &verts, &indices);
    rt.headProxy.indexCount = static_cast<int>(indices.size());
    gl->glGenVertexArrays(1, &rt.headProxy.vao);
    gl->glGenBuffers(1, &rt.headProxy.vbo);
    gl->glGenBuffers(1, &rt.headProxy.ibo);
    gl->glBindVertexArray(rt.headProxy.vao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, rt.headProxy.vbo);
    gl->glBufferData(GL_ARRAY_BUFFER, verts.size() * int(sizeof(float)), verts.constData(),
                     GL_STATIC_DRAW);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, rt.headProxy.ibo);
    gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * int(sizeof(uint32_t)),
                     indices.constData(), GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * int(sizeof(float)), nullptr);
    gl->glBindVertexArray(0);
}

namespace {

bool uploadFaceMeshGpu(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path,
                       const FaceMeshRest &rest, const QVector<QVector3D> &pos,
                       const QVector<QVector3D> &nrm)
{
    if (pos.isEmpty() || rest.indices.isEmpty())
        return false;

    const int vertexCount = static_cast<int>(pos.size());
    QVector<float> verts(vertexCount * 8);
    for (int i = 0; i < vertexCount; ++i) {
        const QVector3D &p = pos.at(i);
        const QVector3D n = (i < nrm.size()) ? nrm.at(i) : QVector3D(0.f, 0.f, 1.f);
        verts[i * 8 + 0] = p.x();
        verts[i * 8 + 1] = p.y();
        verts[i * 8 + 2] = p.z();
        verts[i * 8 + 3] = n.x();
        verts[i * 8 + 4] = n.y();
        verts[i * 8 + 5] = n.z();
        verts[i * 8 + 6] = 0.f;
        verts[i * 8 + 7] = 0.f;
    }

    auto &gpu = rt.faceMesh;
    const int stride = 8 * int(sizeof(float));
    if (!gpu.vao) {
        gl->glGenVertexArrays(1, &gpu.vao);
        gl->glGenBuffers(1, &gpu.vbo);
        gl->glGenBuffers(1, &gpu.ibo);
        gl->glBindVertexArray(gpu.vao);
        gl->glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
        gl->glEnableVertexAttribArray(0);
        gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(0));
        gl->glEnableVertexAttribArray(1);
        gl->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                                  reinterpret_cast<void *>(3 * sizeof(float)));
        gl->glEnableVertexAttribArray(2);
        gl->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride,
                                  reinterpret_cast<void *>(6 * sizeof(float)));
        gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
        gl->glBindVertexArray(0);
    }

    gl->glBindVertexArray(gpu.vao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, gpu.vbo);
    const GLsizeiptr vboBytes = GLsizeiptr(verts.size()) * GLsizeiptr(sizeof(float));
    if (gpu.vertexCount != vertexCount) {
        gl->glBufferData(GL_ARRAY_BUFFER, vboBytes, verts.constData(), GL_STREAM_DRAW);
        gpu.vertexCount = vertexCount;
    } else {
        gl->glBufferSubData(GL_ARRAY_BUFFER, 0, vboBytes, verts.constData());
    }

    const int indexCount = static_cast<int>(rest.indices.size());
    if (gpu.path != path || gpu.indexCount != indexCount) {
        gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.ibo);
        gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                         GLsizeiptr(indexCount) * GLsizeiptr(sizeof(uint32_t)),
                         rest.indices.constData(), GL_STATIC_DRAW);
        gpu.path = path;
        gpu.indexCount = indexCount;
    }
    gl->glBindVertexArray(0);
    return true;
}

} // namespace

GlTarget drawFaceModelEffect(GlRuntime &rt, QOpenGLExtraFunctions *gl, const FaceModelParams &params,
                             const QList<FaceAnchors> &faceSlots, const GlTarget &source)
{
    if (!source.isValid() || !gl)
        return {};

    if (params.faceIndex < 0 || params.faceIndex >= faceSlots.size())
        return {};
    const FaceAnchors &face = faceSlots.at(params.faceIndex);
    if (!face.valid || !face.hasPose)
        return {};

    GlModelGpu *model = nullptr;
    if (params.warpMesh) {
        if (!face.hasMesh || face.mesh.size() != kFaceMeshPoints)
            return {};
        auto rest = loadFaceMeshRest(params.modelPath);
        if (!rest)
            return {};
        QVector<QVector3D> pos;
        QVector<QVector3D> nrm;
        warpFaceMesh(*rest, face, &pos, &nrm);
        if (!uploadFaceMeshGpu(rt, gl, params.modelPath, *rest, pos, nrm))
            return {};
    } else {
        if (params.modelPath.isEmpty())
            return {}; // freshly added effect — silent
        model = acquireGlModel(rt, gl, params.modelPath);
        if (!model || !model->cpu)
            return {};
    }

    const int srcW = source.width;
    const int srcH = source.height;
    const bool supersample = (qint64(srcW) * srcH) <= (1920LL * 1080LL);
    const int drawW = supersample ? srcW * 2 : srcW;
    const int drawH = supersample ? srcH * 2 : srcH;
    const double aspect = double(srcH) / double(srcW); // height/width — WYSIWYG uses this alone

    GlTarget overlay = rt.acquireTarget(drawW, drawH, /*wantDepth=*/true);
    if (!overlay.isValid())
        return {};

    GlStateGuard guard(gl);

    overlay.fbo->bind();
    gl->glViewport(0, 0, drawW, drawH);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    gl->glEnable(GL_DEPTH_TEST);
    gl->glDepthFunc(GL_LESS);
    // Real MediaPipe frontal is a half-turn about X (forward.z < 0), which reverses screen
    // winding versus the identity-quat tests: a glTF prop's CCW front faces land CW, so props
    // cull with CW as front. The warp path disables culling just before draw.
    if (params.warpMesh) {
        gl->glDisable(GL_CULL_FACE);
    } else {
        gl->glEnable(GL_CULL_FACE);
        gl->glCullFace(GL_BACK);
        gl->glFrontFace(GL_CW);
    }

    const QMatrix4x4 modelMvp = faceModelMvp(face, params, aspect);
    // Normal matrix: upper-left 3×3 of the head*user transform (without the NDC map). Approximate
    // with the MVP's 3×3 — lighting is screen-space anyway, so absolute orientation matters less
    // than relative facing.
    QMatrix3x3 normalMatrix;
    {
        const QMatrix4x4 nm = modelMvp;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                normalMatrix(r, c) = nm(r, c);
        // NDC y follows image y (down), but the light is specified with +y up.
        if (!params.warpMesh) {
            for (int c = 0; c < 3; ++c)
                normalMatrix(1, c) = -normalMatrix(1, c);
        }
    }

    // Head proxy occlusion: depth-only. Cull is off — the Z-negation that makes glTF winding
    // face the camera also flips the sphere, and a culled proxy writes no depth at all. Its depth
    // is flipped like the prop's (u_flipDepth) so the two compare in the same space.
    //
    // Skip it for the warped face mesh: that mesh *is* the face surface, so the ellipsoid
    // clips cheeks and the nose instead of hiding a prop behind the head.
    if (params.occlusion && !params.warpMesh) {
        ensureHeadProxy(rt, gl);
        QOpenGLShaderProgram *proxyProg =
            rt.builtinProgram(QStringLiteral("face_head_proxy"), kProxyVert, kProxyFrag);
        if (proxyProg) {
            proxyProg->bind();
            QMatrix4x4 proxyMvp = faceHeadProxyMvp(face, params, aspect);
            proxyMvp.setRow(2, -proxyMvp.row(2));
            proxyProg->setUniformValue("u_mvp", proxyMvp);
            gl->glDisable(GL_CULL_FACE);
            gl->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            gl->glDepthMask(GL_TRUE);
            gl->glBindVertexArray(rt.headProxy.vao);
            gl->glDrawElements(GL_TRIANGLES, rt.headProxy.indexCount, GL_UNSIGNED_INT, nullptr);
            gl->glBindVertexArray(0);
            gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl->glEnable(GL_CULL_FACE);
            proxyProg->release();
        }
    }

    // Opaque props stay on face_model (no GS) so they remain bit-identical. Fill+wire uses a
    // separate program id so we never relink the cached opaque shader with a geometry stage.
    //
    // GLES has neither a geometry stage nor `noperspective`, so face_model_fillwire cannot be
    // compiled there at all. The effect's defaults ask for it (wireframe on, fillOpacity 0.25),
    // so an ES context is forced onto the opaque program rather than failing to link; the
    // inspector hides the four fill/wire controls to match.
    const QOpenGLContext *context = QOpenGLContext::currentContext();
    const bool esContext = context && context->isOpenGLES();
    constexpr double kOpaqueFillEps = 1e-6;
    const bool useFillWire =
        !esContext && (params.wireframe || (params.fillOpacity < 1.0 - kOpaqueFillEps));
    const bool forceBlend = !esContext && (params.fillOpacity < 1.0 - kOpaqueFillEps);

    QOpenGLShaderProgram *prog =
        useFillWire ? rt.builtinProgram(QStringLiteral("face_model_fillwire"), kModelVert,
                                        kModelFillWireFrag, kModelGeom)
                    : rt.builtinProgram(QStringLiteral("face_model"), kModelVert, kModelFrag);
    if (!prog) {
        overlay.fbo->release();
        rt.releaseTarget(std::move(overlay));
        return {};
    }

    prog->bind();
    prog->setUniformValue("u_mvp", modelMvp);
    prog->setUniformValue("u_normalMatrix", normalMatrix);
    prog->setUniformValue("u_flipDepth", -1.f);
    prog->setUniformValue("u_lightDir", screenLightDir(params.lightYaw, params.lightPitch));
    prog->setUniformValue("u_lightIntensity", float(params.lightIntensity));
    prog->setUniformValue("u_ambient", float(params.ambient));
    prog->setUniformValue("u_baseColorTexture", 0);
    if (useFillWire) {
        prog->setUniformValue("u_fillOpacity", float(qBound(0.0, params.fillOpacity, 1.0)));
        prog->setUniformValue("u_wireframe", params.wireframe ? 1.f : 0.f);
        prog->setUniformValue("u_wireColor", params.wireColor);
        prog->setUniformValue("u_wireWidth", float(params.wireWidth));
    }

    auto bindMaterial = [&](const ModelMaterial &mat, const QVector<GLuint> *textures,
                            bool depthWrite) {
        bindModelMaterial(gl, prog, mat, textures, depthWrite, forceBlend);
    };

    if (model) {
        gl->glBindVertexArray(model->vao);
        drawModelPrimitives(gl, prog, model->cpu->primitives, model->cpu->materials,
                            &model->textures, forceBlend);
    } else {
        ModelMaterial meshMat;
        meshMat.metallicFactor = 0.f;
        meshMat.roughnessFactor = 0.6f;
        // MediaPipe frontal: right=+X, up=−Y, forward=−Z. That winding is opposite the
        // identity quaternion, so keep both sides. Clip-z flip + depth write still pick
        // the nearer surface (the far side of the nose must not win GL_LESS).
        meshMat.doubleSided = true;
        // Overlay FBO starts cleared. Blending overlapping triangles (and skipping depth write)
        // lets the far cheek composite through the nose — "occlusion is bugged" while the fit
        // still looks locked. Write nearest-surface colour with depth; translucency is the
        // later composite over the video. Shader already bakes fillOpacity into alpha.
        bindMaterial(meshMat, nullptr, /*depthWrite=*/true);
        gl->glDisable(GL_BLEND);
        gl->glDisable(GL_CULL_FACE);
        gl->glDepthMask(GL_TRUE);
        gl->glBindVertexArray(rt.faceMesh.vao);
        gl->glDrawElements(GL_TRIANGLES, rt.faceMesh.indexCount, GL_UNSIGNED_INT, nullptr);
    }

    gl->glBindVertexArray(0);
    prog->release();
    gl->glDepthMask(GL_TRUE);
    gl->glDisable(GL_DEPTH_TEST);
    gl->glDisable(GL_CULL_FACE);
    gl->glDisable(GL_BLEND);
    overlay.fbo->release();

    return resolveFaceOverlay(rt, gl, std::move(overlay), source);
}

GlTarget resolveFaceOverlay(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &&overlay,
                            const GlTarget &source)
{
    const int srcW = source.width;
    const int srcH = source.height;
    const int drawW = overlay.width;
    const int drawH = overlay.height;

    GlTarget overlayFull;
    if (drawW != srcW || drawH != srcH) {
        overlayFull = rt.acquireTarget(srcW, srcH);
        if (!overlayFull.isValid()) {
            rt.releaseTarget(std::move(overlay));
            return {};
        }
        QOpenGLShaderProgram *down =
            rt.builtinProgram(QStringLiteral("face_model_downsample"), kQuadVertexShader,
                              kDownsampleFrag);
        if (!down) {
            rt.releaseTarget(std::move(overlay));
            rt.releaseTarget(std::move(overlayFull));
            return {};
        }
        overlayFull.fbo->bind();
        gl->glViewport(0, 0, srcW, srcH);
        down->bind();
        down->setUniformValue("u_currentTexture", 0);
        down->setUniformValue("u_texel", QVector2D(1.f / float(drawW), 1.f / float(drawH)));
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, overlay.texture());
        gl->glBindVertexArray(rt.vao);
        gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl->glBindVertexArray(0);
        down->release();
        overlayFull.fbo->release();
        rt.releaseTarget(std::move(overlay));
    } else {
        overlayFull = std::move(overlay);
    }

    GlTarget result = rt.acquireTarget(srcW, srcH);
    if (!result.isValid()) {
        rt.releaseTarget(std::move(overlayFull));
        return {};
    }

    QOpenGLShaderProgram *comp =
        rt.builtinProgram(QStringLiteral("face_model_composite"), kQuadVertexShader, kCompositeFrag);
    if (!comp) {
        rt.releaseTarget(std::move(overlayFull));
        rt.releaseTarget(std::move(result));
        return {};
    }

    result.fbo->bind();
    gl->glViewport(0, 0, srcW, srcH);
    comp->bind();
    comp->setUniformValue("u_currentTexture", 0);
    comp->setUniformValue("u_texture1", 1);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, source.texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, overlayFull.texture());
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    comp->release();
    result.fbo->release();

    rt.releaseTarget(std::move(overlayFull));
    return result;
}

namespace {

// kModelClipFrag's lights and viewer, in the world the model is placed in. `viewProjection` is the
// one the model is drawn through, so its viewer is the one the highlights face. `on` false puts all of
// them out.
void setModelClipLights(QOpenGLShaderProgram *prog, const model3d::ModelDrawRequest &request,
                        const QMatrix4x4 &viewProjection, const QSizeF &canvas, bool on)
{
    // The viewer is where the projection sends nothing to the image plane: clip (0, 0, z, 0).
    bool invertible = false;
    const QVector4D eye = viewProjection.inverted(&invertible).map(QVector4D(0.f, 0.f, 1.f, 0.f));
    if (!invertible || std::abs(eye.w()) < 1e-9f)
        prog->setUniformValue("u_eye", QVector4D(0.f, 0.f, 1.f, 0.f));
    else
        prog->setUniformValue("u_eye", QVector4D(eye.toVector3DAffine(), 1.f));

    const ModelLightFrame frame = modelLightFrame(request.rect, request.pose3d, canvas);
    QVector4D positions[kModelLightCount];
    QVector3D colors[kModelLightCount];
    GLfloat reaches[kModelLightCount];
    QVector3D axes[kModelLightCount];
    QVector2D cones[kModelLightCount];
    for (int i = 0; i < kModelLightCount; ++i) {
        const ModelLight &light = request.params.lights[size_t(i)];
        const QVector3D at = frame.toWorld(QVector3D(float(light.x), float(light.y), float(light.z)));
        positions[i] = QVector4D(at, on && light.enabled && light.intensity > 0.0 ? 1.f : 0.f);
        colors[i] = QVector3D(float(light.color.redF()), float(light.color.greenF()), float(light.color.blueF()))
                    * float(light.intensity);
        reaches[i] = float(light.radius * frame.height);
        cones[i] = QVector2D(-2.f, -2.f);
        axes[i] = QVector3D(0.f, 0.f, -1.f);
        const QVector3D axis = frame.aimWorld(light.aimX, light.aimY) - at;
        if (light.cone < 179.5 && axis.lengthSquared() > 1e-6f) {
            axes[i] = axis.normalized();
            // The same edge 3D Relight draws: soft over the outer quarter of the half-angle.
            const double half = light.cone * 0.5 * M_PI / 180.0;
            cones[i] = QVector2D(float(std::cos(half)), float(std::cos(half * 0.75)));
        }
    }
    prog->setUniformValueArray("u_lightPos", positions, kModelLightCount);
    prog->setUniformValueArray("u_lightColor", colors, kModelLightCount);
    prog->setUniformValueArray("u_lightReach", reaches, kModelLightCount, 1);
    prog->setUniformValueArray("u_lightAxis", axes, kModelLightCount);
    prog->setUniformValueArray("u_lightCone", cones, kModelLightCount);
}

} // namespace

GlTarget drawModelClip(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                       const model3d::ModelDrawRequest &request, const QSize &canvasSize,
                       const QMatrix4x4 &viewProjection, GlTarget *depthOut, const SceneLightInput &sceneLights)
{
    if (!gl || !request.asset || canvasSize.isEmpty())
        return {};
    const ShadowMaps *sceneShadows = sceneShadowMaps(rt, gl, sceneLights);

    GlModelGpu *model = request.assetKey.isEmpty() ? acquireGlModel(rt, gl, request.path, request.asset)
                                                   : acquireGlModelKeyed(rt, gl, request.assetKey, request.asset);
    if (!model || !model->cpu)
        return {};

    const int outW = canvasSize.width();
    const int outH = canvasSize.height();
    const bool supersample = (qint64(outW) * outH) <= (1920LL * 1080LL);
    const int drawW = supersample ? outW * 2 : outW;
    const int drawH = supersample ? outH * 2 : outH;

    // With a depth output the scratch takes a sampleable depth texture in place of a renderbuffer.
    GLuint depthTexture = 0;
    GlTarget scratch = rt.acquireTarget(drawW, drawH, /*wantDepth=*/!depthOut);
    if (!scratch.isValid())
        return {};
    if (depthOut) {
        depthTexture = modelDepthTexture(rt, gl, drawW, drawH);
        scratch.fbo->bind();
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTexture, 0);
        if (gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            // No depth textures here: draw without, and the model simply does not occlude.
            gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
            scratch.fbo->release();
            rt.releaseTarget(std::move(scratch));
            return drawModelClip(rt, gl, request, canvasSize, viewProjection, nullptr, sceneLights);
        }
        scratch.fbo->release();
    }
    const auto detachDepth = [&] {
        if (!depthTexture)
            return;
        scratch.fbo->bind();
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        scratch.fbo->release();
    };

    // Animated files draw through the rig with a palette; a static file (or a rig the GPU cannot
    // take) draws the baked buffer with the face effect's program.
    const bool useRig = model->cpu->rig && ensureRigGpu(rt, gl, *model);
    const QString id = useRig ? QStringLiteral("model_clip_lit_skin") : QStringLiteral("model_clip_lit");
    const char *vert = useRig ? kModelClipSkinVert : kModelClipVert;
    QOpenGLShaderProgram *prog =
        sceneLights.lit() ? sceneLitProgram(rt, id, vert, modelClipSceneFrag().constData()) : nullptr;
    const bool sceneLit = prog != nullptr;
    if (!prog)
        prog = rt.builtinProgram(id, vert, kModelClipFrag);
    if (!prog && useRig)
        prog = rt.builtinProgram(QStringLiteral("model_clip_lit"), kModelClipVert, kModelClipFrag);
    QOpenGLShaderProgram *resolve = rt.builtinProgram(QStringLiteral("model_clip_resolve"),
                                                      kQuadVertexShader, kModelClipResolveFrag);
    if (!prog || !resolve) {
        detachDepth();
        rt.releaseTarget(std::move(scratch));
        return {};
    }
    const bool skinning = useRig && prog->programId() != 0
                          && prog->uniformLocation("u_palette") >= 0;

    {
        GlStateGuard guard(gl);
        scratch.fbo->bind();
        gl->glViewport(0, 0, drawW, drawH);
        gl->glClearColor(0.f, 0.f, 0.f, 0.f);
        gl->glDepthMask(GL_TRUE);
        gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl->glEnable(GL_DEPTH_TEST);
        gl->glDepthFunc(GL_LESS);
        gl->glEnable(GL_CULL_FACE);
        gl->glCullFace(GL_BACK);
        // Canvas row 0 lands on framebuffer row 0, so the picture is stored upside down from GL's
        // point of view and a counter-clockwise front face arrives clockwise.
        gl->glFrontFace(GL_CW);

        const ModelAsset &cpu = *model->cpu;
        const QMatrix4x4 world = model3d::modelDrawWorld(request, QSizeF(canvasSize), skinning);
        // Canvas px -> NDC with no row flip: the layer's v=0 is the canvas top, as everywhere in
        // the compositor (see modelMatrixFor).
        QMatrix4x4 ndc;
        ndc.translate(-1.f, -1.f);
        ndc.scale(2.f / float(outW), 2.f / float(outH));
        const QMatrix4x4 mvp = ndc * viewProjection * world;

        prog->bind();
        if (skinning) {
            const QVector<QMatrix4x4> &palette =
                request.pose ? request.pose->palette : evaluateModelPose(*cpu.rig, -1, 0.0).palette;
            gl->glActiveTexture(GL_TEXTURE1);
            uploadPalette(gl, *model, palette);
            prog->setUniformValue("u_palette", 1);
            prog->setUniformValue("u_post", mvp);
        } else {
            prog->setUniformValue("u_mvp", mvp);
        }
        prog->setUniformValue("u_world", world);
        prog->setUniformValue("u_normalMatrix", world.normalMatrix());
        prog->setUniformValue("u_ambient", !sceneLit || sceneLights.keepsOwnAmbient() ? float(request.params.ambient) : 0.f);
        prog->setUniformValue("u_baseColorTexture", 0);
        setModelClipLights(prog, request, viewProjection,
                           request.canvas.isEmpty() ? QSizeF(canvasSize) : request.canvas,
                           !sceneLit || sceneLights.keepsOwnLights());
        constexpr int kSceneShadowUnit = 2;
        if (sceneLit) {
            const SceneLightUniforms uniforms(sceneLights);
            uniforms.set(prog);
            prog->setUniformValue("u_driftSceneToneMap", float(int(sceneLights.toneMap)));
            prog->setUniformValue("u_driftSceneExposure", sceneLights.exposure);
            uniforms.setEnvironment(rt, gl, prog, kSceneShadowUnit + 1);
            bindShadowMaps(rt, gl, prog, kSceneShadowUniforms, sceneShadows ? *sceneShadows : ShadowMaps(), kSceneShadowUnit);
        }

        gl->glBindVertexArray(skinning ? model->rigVao : model->vao);
        drawModelPrimitives(gl, prog, skinning ? cpu.rig->primitives : cpu.primitives,
                            cpu.materials, &model->textures, /*forceBlend=*/false);
        gl->glBindVertexArray(0);
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
        gl->glActiveTexture(GL_TEXTURE0);
        if (sceneLit)
            unbindShadowMaps(gl, kSceneShadowUnit);
        prog->release();
        gl->glDepthMask(GL_TRUE);
        gl->glDisable(GL_DEPTH_TEST);
        gl->glDisable(GL_CULL_FACE);
        gl->glFrontFace(GL_CCW);
        gl->glDisable(GL_BLEND);
        scratch.fbo->release();
    }

    GlTarget result = rt.acquireTarget(outW, outH);
    if (!result.isValid()) {
        detachDepth();
        rt.releaseTarget(std::move(scratch));
        return {};
    }
    result.fbo->bind();
    gl->glViewport(0, 0, outW, outH);
    resolve->bind();
    resolve->setUniformValue("u_currentTexture", 0);
    resolve->setUniformValue("u_texel", QVector2D(1.f / float(drawW), 1.f / float(drawH)));
    resolve->setUniformValue("u_taps", supersample ? 2.f : 1.f);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, scratch.texture());
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    resolve->release();
    result.fbo->release();

    detachDepth();
    if (depthTexture) {
        GlTarget depth = packModelClipDepth(rt, gl, depthTexture, canvasSize, supersample);
        if (depth.isValid())
            *depthOut = std::move(depth);
    }
    rt.releaseTarget(std::move(scratch));
    return result;
}

bool drawModelDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, const model3d::ModelDrawRequest &request,
                    const QSize &canvasSize, const QMatrix4x4 &toLights, GLuint framebuffer,
                    std::span<const ShadowTile> tiles)
{
    GlModelGpu *model = request.assetKey.isEmpty() ? acquireGlModel(rt, gl, request.path, request.asset)
                                                   : acquireGlModelKeyed(rt, gl, request.assetKey, request.asset);
    if (!model)
        return false;
    const ModelAsset &cpu = *model->cpu;
    const bool skinning = ensureRigGpu(rt, gl, *model);
    const QString id = skinning ? QStringLiteral("model_depth_skin") : QStringLiteral("model_depth");
    if (rt.failedSceneVariants.contains(id))
        return false;
    QOpenGLShaderProgram *prog = rt.builtinProgram(id, skinning ? kModelDepthSkinVert : kModelDepthVert, kModelDepthFrag);
    if (!prog) {
        rt.failedSceneVariants.insert(id);
        return false;
    }

    GlStateGuard guard(gl);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    gl->glEnable(GL_DEPTH_TEST);
    gl->glDepthFunc(GL_LESS);
    gl->glDepthMask(GL_TRUE);
    gl->glDisable(GL_CULL_FACE);
    gl->glDisable(GL_BLEND);
    gl->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

    prog->bind();
    const QMatrix4x4 world = toLights * model3d::modelDrawWorld(request, QSizeF(canvasSize), skinning);
    if (skinning) {
        gl->glActiveTexture(GL_TEXTURE1);
        uploadPalette(gl, *model, request.pose ? request.pose->palette : evaluateModelPose(*cpu.rig, -1, 0.0).palette);
        prog->setUniformValue("u_palette", 1);
    }
    prog->setUniformValue("u_baseColorTexture", 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindVertexArray(skinning ? model->rigVao : model->vao);
    for (const ModelPrimitive &prim : skinning ? cpu.rig->primitives : cpu.primitives) {
        const ModelMaterial &mat = cpu.materials.at(qBound(0, prim.material, cpu.materials.size() - 1));
        const bool opaque = mat.alphaMode == ModelMaterial::AlphaMode::Opaque;
        const bool hasTex = !opaque && mat.baseColorTexture >= 0 && mat.baseColorTexture < model->textures.size();
        prog->setUniformValue("u_alpha", mat.baseColorFactor.w());
        prog->setUniformValue("u_cutoff", opaque                                              ? 0.f
                                          : mat.alphaMode == ModelMaterial::AlphaMode::Mask ? mat.alphaCutoff
                                                                                              : 0.5f);
        prog->setUniformValue("u_hasBaseColorTexture", hasTex ? 1.f : 0.f);
        gl->glBindTexture(GL_TEXTURE_2D, hasTex ? model->textures.at(mat.baseColorTexture) : 0);
        for (const ShadowTile &tile : tiles) {
            gl->glViewport(tile.rect.x(), tile.rect.y(), tile.rect.width(), tile.rect.height());
            prog->setUniformValue("u_mvp", tile.view.proj * tile.view.view * world);
            gl->glDrawElements(GL_TRIANGLES, prim.indexCount, GL_UNSIGNED_INT,
                               reinterpret_cast<void *>(uintptr_t(prim.firstIndex) * sizeof(uint32_t)));
        }
    }
    gl->glBindVertexArray(0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    if (skinning) {
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
        gl->glActiveTexture(GL_TEXTURE0);
    }
    prog->release();
    QOpenGLFramebufferObject::bindDefault();
    return true;
}

ModelClipShaders modelClipShaders()
{
    return {kModelClipVert, kModelClipSkinVert, kModelClipFrag, modelClipSceneFrag()};
}

ModelDepthShaders modelDepthShaders()
{
    return {kModelDepthVert, kModelDepthSkinVert, kModelDepthFrag};
}

GLuint modelClipDepthTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, int width, int height)
{
    return modelDepthTexture(rt, gl, width, height);
}

GlTarget packModelClipDepth(GlRuntime &rt, QOpenGLExtraFunctions *gl, GLuint depthTexture,
                            const QSize &outSize, bool supersample)
{
    QOpenGLShaderProgram *depthResolve = rt.builtinProgram(QStringLiteral("model_clip_depth"),
                                                           kQuadVertexShader, kModelClipDepthFrag);
    GlTarget depth = depthResolve ? rt.acquireTarget(outSize.width(), outSize.height()) : GlTarget{};
    if (!depth.isValid())
        return {};
    depth.fbo->bind();
    gl->glViewport(0, 0, outSize.width(), outSize.height());
    depthResolve->bind();
    depthResolve->setUniformValue("u_depth", 0);
    depthResolve->setUniformValue("u_taps", supersample ? 2.f : 1.f);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, depthTexture);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    depthResolve->release();
    depth.fbo->release();
    return depth;
}

GlTarget resolveModelClipScratch(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &&scratch,
                                 const QSize &canvasSize, bool supersample)
{
    QOpenGLShaderProgram *resolve = rt.builtinProgram(QStringLiteral("model_clip_resolve"),
                                                      kQuadVertexShader, kModelClipResolveFrag);
    GlTarget result = resolve ? rt.acquireTarget(canvasSize.width(), canvasSize.height()) : GlTarget{};
    if (!result.isValid()) {
        rt.releaseTarget(std::move(scratch));
        return {};
    }
    result.fbo->bind();
    gl->glViewport(0, 0, canvasSize.width(), canvasSize.height());
    resolve->bind();
    resolve->setUniformValue("u_currentTexture", 0);
    resolve->setUniformValue("u_texel", QVector2D(1.f / float(scratch.width), 1.f / float(scratch.height)));
    resolve->setUniformValue("u_taps", supersample ? 2.f : 1.f);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, scratch.texture());
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    resolve->release();
    result.fbo->release();
    rt.releaseTarget(std::move(scratch));
    return result;
}

} // namespace drift::gl
