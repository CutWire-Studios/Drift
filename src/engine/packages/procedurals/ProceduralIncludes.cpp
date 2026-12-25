#include "engine/packages/procedurals/ProceduralIncludes.h"

#include <QRegularExpression>

#include <algorithm>

namespace {

struct Builtin
{
    const char *name;
    const char *source;
};

// Cotangent frame from screen-space derivatives (after C. Schueler), so meshes need no tangents.
// The determinant's sign is applied because the frame would otherwise mirror with the render's
// flipped Y and on back faces. Green is "up" in the image, the glTF convention, while v runs down.
constexpr const char *kNormalMap = R"(vec3 driftNormalMap(vec3 n, vec3 worldPos, vec2 uv, vec3 mapSample)
{
    vec3 N = normalize(n);
    vec3 dp1 = dFdx(worldPos);
    vec3 dp2 = dFdy(worldPos);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, N);
    vec3 dp1perp = cross(N, dp1);
    float side = dot(dp1, dp2perp) < 0.0 ? -1.0 : 1.0;
    vec3 T = (dp2perp * duv1.x + dp1perp * duv2.x) * side;
    vec3 B = (dp2perp * duv1.y + dp1perp * duv2.y) * side;
    float longest = max(dot(T, T), dot(B, B));
    if (longest <= 0.0)
        return N;
    float inv = inversesqrt(longest);
    vec3 m = mapSample * 2.0 - 1.0;
    return normalize(mat3(T * inv, -B * inv, N) * m);
}
)";

// The other half of setShadows() in GlProceduralRenderer.cpp. For light i, u_lightShadow[i] is
// (shadow slot or -1, depth bias, normal offset), the last two for a clip w of 1, and
// u_lightShadow[8 + i] the part of the atlas its taps may touch. w is 1 all over a directional map and
// the distance from the light in a spot's. Precision is spelled out: ES has no default for
// sampler2DShadow, and uniforms declared in both stages must agree. textureLod because the calls sit
// behind returns, where implicit derivatives are undefined.
constexpr const char *kShadow = R"(uniform highp sampler2DShadow u_shadowMap;
uniform highp mat4 u_shadowMatrix[4];
uniform highp vec4 u_lightShadow[16];
float driftShadow(int light, vec3 worldPos, vec3 normal)
{
    if (light < 0 || light >= 8)
        return 1.0;
    highp vec4 info = u_lightShadow[light];
    int slot = int(info.x);
    if (slot < 0)
        return 1.0;
    highp vec4 p = u_shadowMatrix[slot] * vec4(worldPos, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    float len = length(normal);
    vec3 n = len > 0.0 ? normal / len : vec3(0.0);
    p = u_shadowMatrix[slot] * vec4(worldPos + n * info.z * p.w, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    highp vec4 tile = u_lightShadow[light + 8];
    highp vec2 at = p.xy / p.w;
    if (any(lessThan(at, tile.xy)) || any(greaterThan(at, tile.zw)))
        return 1.0;
    highp float depth = clamp((p.z - info.y) / p.w, 0.0, 1.0);
    highp vec2 texel = 1.0 / vec2(textureSize(u_shadowMap, 0));
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            highp vec2 tap = clamp(at + vec2(float(x), float(y)) * texel, tile.xy, tile.zw);
            lit += textureLod(u_shadowMap, vec3(tap, depth), 0.0);
        }
    }
    return lit / 9.0;
}
)";

// Up to 1 a channel follows the sRGB curve; above it stored and linear are the same number, so 2 is twice
// the light of white either way and each function undoes the other. u_driftLinear says which of the two
// the scene's buffers hold: it is 0 without scene:output{linear = true}, and also with it where the GPU
// has no float targets.
constexpr const char *kColor = R"(uniform float u_driftLinear;
vec3 driftToLinear(vec3 c)
{
    c = max(c, vec3(0.0));
    vec3 curve = mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, vec3(lessThanEqual(c, vec3(0.04045))));
    return mix(curve, c, vec3(greaterThan(c, vec3(1.0))));
}
vec3 driftToSrgb(vec3 c)
{
    c = max(c, vec3(0.0));
    vec3 curve = mix(1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, c * 12.92, vec3(lessThanEqual(c, vec3(0.0031308))));
    return mix(curve, c, vec3(greaterThan(c, vec3(1.0))));
}
vec3 driftStore(vec3 light)
{
    return u_driftLinear > 0.5 ? light : driftToSrgb(light);
}
vec3 driftLoad(vec3 stored)
{
    return u_driftLinear > 0.5 ? stored : driftToLinear(stored);
}
)";

// Clip::sceneToneMap and sceneExposure, for the engine's scene-lit model and splat programs only: in
// <drift/color.glsl> it would change the text every package compiles. The curves are kFinishFrag's
// (GlProceduralRenderer.cpp), kept apart so neither can change the other's look; a test holds them
// equal. With none and 1 the light passes unchanged, so a clip lit before they existed keeps its bits.
constexpr const char *kSceneToneMap = R"(uniform float u_driftSceneToneMap; // SceneToneMap
uniform float u_driftSceneExposure;
vec3 driftSceneToneMap(vec3 c)
{
    c *= u_driftSceneExposure;
    if (u_driftSceneToneMap < 0.5)
        return c;
    // The upper bound keeps the curves finite, as in the finish pass.
    c = clamp(c, 0.0, 65504.0);
    if (u_driftSceneToneMap < 1.5)
        return c * (2.51 * c + 0.03) / (c * (2.43 * c + 0.59) + 0.14);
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
)";

// The highlight and the share of the light that goes into the surface, for the light from `l` that the loop
// around it found. One text for the script's lights and the scene's, so both shine alike.
#define DRIFT_GGX_SETUP R"(    float a = max(roughness, 0.05);
    a *= a;
    float a2 = a * a;
    float nv = max(dot(n, v), 1e-3);
)"
#define DRIFT_GGX_ADD R"(        float nl = max(dot(n, l), 0.0);
        light *= nl;
        if (max(light.r, max(light.g, light.b)) <= 0.0)
            continue;
        vec3 h = normalize(l + v);
        float nh = max(dot(n, h), 0.0);
        float spread = nh * nh * (a2 - 1.0) + 1.0;
        float visible = 0.5 / (nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2));
        // The dot can round to above 1 with the light straight behind the viewer, and pow() of a negative
        // number leaves a black dot.
        vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - clamp(dot(v, h), 0.0, 1.0), 5.0);
        specular += light * fresnel * (a2 / (spread * spread) * visible);
        diffuse += light * (1.0 - fresnel);
)"

// The Light clips of the timeline; GlSceneLights.h sets the uniforms. The lights stay in their own space and
// the surface is taken there, because a transform layer scales a draw across its plane but not in depth, and
// lights moved the other way would shine from other angles. For light i:
//   Pos    xyz where it stands, w its range: 0 for no falloff, below 0 for a directional light
//   Dir    xyz the way the light travels, w the cosine where a spot's cone ends
//   Color  linear light times intensity, w the cosine where the cone starts to fade
// A point light has cosines below -1, which every direction passes. `at` is a point in the space of the
// lights, and `normal` is zero for a splat, which has none and takes the light from every side.
//
// driftSceneShadow is what reaches `at` of light i past the things that cast a shadow: 1 for all of it. Its
// uniforms are laid out as kShadow's, and SceneShadowAtlas draws the map. A splat takes one tap, since it asks
// in the vertex shader and has no surface to filter along.
#define DRIFT_SCENE_LIGHTS_GLSL R"(uniform int u_driftSceneLightCount;
uniform highp vec4 u_driftSceneLightPos[8];
uniform highp vec4 u_driftSceneLightDir[8];
uniform highp vec4 u_driftSceneLightColor[8];
uniform highp mat4 u_driftSceneToLights;
uniform highp mat3 u_driftSceneNormal;

uniform highp sampler2DShadow u_driftSceneShadowMap;
uniform highp mat4 u_driftSceneShadowMatrix[4];
uniform highp vec4 u_driftSceneShadow[16];

float driftSceneShadow(int i, vec3 at, vec3 normal)
{
    highp vec4 info = u_driftSceneShadow[i];
    int slot = int(info.x);
    if (slot < 0)
        return 1.0;
    highp vec4 p = u_driftSceneShadowMatrix[slot] * vec4(at, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    p = u_driftSceneShadowMatrix[slot] * vec4(at + normal * info.z * p.w, 1.0);
    if (p.w <= 0.0)
        return 1.0;
    highp vec4 tile = u_driftSceneShadow[i + 8];
    highp vec2 uv = p.xy / p.w;
    if (any(lessThan(uv, tile.xy)) || any(greaterThan(uv, tile.zw)))
        return 1.0;
    highp float depth = clamp((p.z - info.y) / p.w, 0.0, 1.0);
    if (dot(normal, normal) == 0.0)
        return textureLod(u_driftSceneShadowMap, vec3(uv, depth), 0.0);
    highp vec2 texel = 1.0 / vec2(textureSize(u_driftSceneShadowMap, 0));
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            highp vec2 tap = clamp(uv + vec2(float(x), float(y)) * texel, tile.xy, tile.zw);
            lit += textureLod(u_driftSceneShadowMap, vec3(tap, depth), 0.0);
        }
    }
    return lit / 9.0;
}

vec3 driftSceneLight(int i, vec3 at, vec3 normal, out vec3 toLight)
{
    vec4 light = u_driftSceneLightPos[i];
    vec4 along = u_driftSceneLightDir[i];
    toLight = -along.xyz;
    float reach = 1.0;
    if (light.w >= 0.0) {
        vec3 way = light.xyz - at;
        float dist = max(length(way), 1e-4);
        toLight = way / dist;
        if (light.w > 0.0)
            reach = clamp(1.0 - dist / light.w, 0.0, 1.0);
        reach *= smoothstep(along.w, u_driftSceneLightColor[i].w, dot(-toLight, along.xyz));
    }
    if (reach <= 0.0 || dot(normal, toLight) < 0.0)
        return vec3(0.0);
    return u_driftSceneLightColor[i].rgb * reach * driftSceneShadow(i, at, normal);
}

void driftSceneLights(vec3 worldPos, vec3 n, vec3 v, vec3 f0, float roughness, inout vec3 diffuse, inout vec3 specular)
{
    vec3 at = (u_driftSceneToLights * vec4(worldPos, 1.0)).xyz;
    n = normalize(u_driftSceneNormal * n);
    v = normalize(mat3(u_driftSceneToLights) * v);
)" DRIFT_GGX_SETUP R"(    for (int i = 0; i < 8; ++i) {
        if (i >= u_driftSceneLightCount)
            break;
        vec3 l;
        vec3 light = driftSceneLight(i, at, n, l);
)" DRIFT_GGX_ADD R"(    }
}

vec3 driftSceneLightSum(vec3 worldPos)
{
    vec3 at = (u_driftSceneToLights * vec4(worldPos, 1.0)).xyz;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < 8; ++i) {
        if (i >= u_driftSceneLightCount)
            break;
        vec3 l;
        sum += driftSceneLight(i, at, vec3(0.0), l);
    }
    return sum;
}
)"

// The built-in surroundings: `u_driftEnvironment` holds the rig and its intensity.
#define DRIFT_RIGS_GLSL R"(vec3 driftLobe(vec3 dir, vec3 towards, vec3 color, float sharpness, float blur)
{
    float s = sharpness * blur / (sharpness + blur);
    return color * (s / sharpness * exp(s * (dot(dir, normalize(towards)) - 1.0)));
}

vec3 driftSky(vec3 dir, vec3 top, vec3 horizon, vec3 ground, float edge, float blur)
{
    float soft = 1.0 / sqrt(blur);
    vec3 sky = mix(horizon, top, smoothstep(0.0, 0.7 + soft, -dir.y));
    return mix(ground, sky, smoothstep(-edge - soft, edge + soft, -dir.y));
}

vec3 driftEnvironmentLobe(vec3 dir, float blur)
{
    int rig = int(u_driftEnvironment.x + 0.5);
    vec3 c = vec3(0.15);
    if (rig == 1) {
        c = driftSky(dir, vec3(0.18, 0.183, 0.19), vec3(0.32), vec3(0.12, 0.117, 0.113), 0.3, blur);
        c += driftLobe(dir, vec3(-0.6, -0.75, -0.5), vec3(3.2, 3.1, 2.95), 14.0, blur);
        c += driftLobe(dir, vec3(0.85, -0.2, -0.45), vec3(0.85, 0.87, 0.92), 8.0, blur);
        c += driftLobe(dir, vec3(0.2, -0.5, 0.85), vec3(1.6), 18.0, blur);
        c += driftLobe(dir, vec3(-0.25, 0.75, -0.6), vec3(0.22, 0.21, 0.2), 5.0, blur);
    } else if (rig == 2) {
        c = driftSky(dir, vec3(0.07, 0.071, 0.076), vec3(0.11), vec3(0.08, 0.077, 0.074), 0.3, blur);
        c += driftLobe(dir, vec3(-0.65, -0.5, -0.6), vec3(4.2, 3.85, 3.4), 16.0, blur);
        c += driftLobe(dir, vec3(0.8, -0.1, -0.6), vec3(0.5, 0.55, 0.68), 5.0, blur);
        c += driftLobe(dir, vec3(0.35, -0.45, 0.85), vec3(3.4, 3.55, 3.8), 20.0, blur);
        c += driftLobe(dir, vec3(-0.25, 0.75, -0.6), vec3(0.17, 0.16, 0.15), 5.0, blur);
    } else if (rig == 3) {
        c = driftSky(dir, vec3(0.1, 0.13, 0.27), vec3(0.68, 0.32, 0.16), vec3(0.1, 0.065, 0.05), 0.22, blur);
        c += driftLobe(dir, vec3(0.8, -0.15, -0.5), vec3(8.0, 3.7, 1.4), 40.0, blur);
        c += driftLobe(dir, vec3(0.3, 0.7, -0.6), vec3(0.22, 0.13, 0.085), 5.0, blur);
    }
    return c * u_driftEnvironment.y;
}

)"

#define DRIFT_FRESNEL_GLSL R"(vec3 driftFresnel(vec3 n, vec3 v, vec3 f0, float roughness)
{
    vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float k = min(r.x * r.x, exp2(-9.28 * max(dot(n, v), 0.0))) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * k + r.zw;
    return clamp(f0 * ab.x + ab.y, 0.0, 1.0);
}
)"

// The Environment clip of the timeline, which takes the place of what surrounds a draw of its own. Kind is 0
// without one, 1 for a rig, which u_driftEnvironment then holds, and 2 for a picture (EnvironmentMap.h), whose
// level 5 is blurred for roughness 1. Turn takes a direction from the space of
// the lights to the surroundings'. Directions and normals come in as v_world has them.
#define DRIFT_SCENE_ENVIRONMENT_GLSL R"(uniform float u_driftSceneEnvironmentKind;
uniform highp mat3 u_driftSceneEnvironmentTurn;
uniform highp vec3 u_driftSceneEnvironmentSh[9];
uniform highp sampler2D u_driftSceneEnvironmentMap;

vec3 driftSceneEnvironmentFrom(vec3 dir, float roughness)
{
    highp vec3 d = u_driftSceneEnvironmentTurn * normalize(dir);
    if (u_driftSceneEnvironmentKind > 1.5) {
        highp float around = abs(d.x) + abs(d.z) > 1e-6 ? atan(d.x, d.z) : 0.0;
        highp vec2 at = vec2(0.5 + around * 0.15915494, 0.5 + asin(clamp(d.y, -1.0, 1.0)) * 0.31830989);
        return textureLod(u_driftSceneEnvironmentMap, at, clamp(roughness, 0.0, 1.0) * 5.0).rgb * u_driftEnvironment.y;
    }
    float a = max(roughness * roughness, 0.01);
    return driftEnvironmentLobe(d, 2.0 + 0.5 / (a * a));
}

vec3 driftSceneEnvironment(vec3 dir, float roughness)
{
    return driftSceneEnvironmentFrom(mat3(u_driftSceneToLights) * dir, roughness);
}

vec3 driftSceneReflection(vec3 v, vec3 n, float roughness)
{
    vec3 seen = normalize(mat3(u_driftSceneToLights) * v);
    return driftSceneEnvironmentFrom(reflect(-seen, normalize(u_driftSceneNormal * n)), roughness);
}

vec3 driftSceneEnvironmentDiffuse(vec3 n)
{
    highp vec3 d = u_driftSceneEnvironmentTurn * normalize(u_driftSceneNormal * n);
    if (u_driftSceneEnvironmentKind > 1.5) {
        highp vec3 c = u_driftSceneEnvironmentSh[0] + u_driftSceneEnvironmentSh[1] * d.x
            + u_driftSceneEnvironmentSh[2] * d.y + u_driftSceneEnvironmentSh[3] * d.z
            + u_driftSceneEnvironmentSh[4] * (d.x * d.y) + u_driftSceneEnvironmentSh[5] * (d.y * d.z)
            + u_driftSceneEnvironmentSh[6] * (d.x * d.z) + u_driftSceneEnvironmentSh[7] * (3.0 * d.z * d.z - 1.0)
            + u_driftSceneEnvironmentSh[8] * (d.x * d.x - d.y * d.y);
        return max(c, vec3(0.0)) * u_driftEnvironment.y;
    }
    return driftEnvironmentLobe(d, 2.1);
}
)"

// Everything is linear light. A light of intensity 1 straight onto a white surface makes it white, the
// convention of the recipes in docs/procedural.md, so the highlight carries the same factor of pi. The
// environments are sums of round lobes, which can be blurred exactly enough by widening them: that stands in
// for prefiltered maps. `blur` is the sharpness of the lobe that looks.
//
// Without DRIFT_SCENE_LIGHTS the compiler must see what it saw before scene lights existed, so whatever they
// need stands inside the #ifdef blocks.
constexpr const char *kLighting = R"(#include <drift/color.glsl>
#include <drift/shadow.glsl>
uniform int u_lightCount;
uniform vec3 u_lightPos[8];
uniform vec3 u_lightDir[8];
uniform vec3 u_driftLightColor[8];
uniform vec3 u_lightParams[8];
uniform vec2 u_driftEnvironment;
#ifdef DRIFT_SCENE_LIGHTS
)" DRIFT_SCENE_LIGHTS_GLSL R"(#endif

vec3 driftLight(int i, vec3 worldPos, vec3 normal, out vec3 toLight)
{
    vec3 params = u_lightParams[i];
    toLight = -u_lightDir[i];
    float reach = 1.0;
    if (params.x < 0.5 || params.x > 1.5) {
        vec3 way = u_lightPos[i] - worldPos;
        float dist = max(length(way), 1e-4);
        toLight = way / dist;
        if (params.y > 0.0)
            reach = clamp(1.0 - dist / params.y, 0.0, 1.0);
        if (params.x > 1.5) {
            float outer = cos(params.z);
            float inner = max(cos(params.z * 0.8), outer + 1e-4);
            reach *= smoothstep(outer, inner, dot(-toLight, u_lightDir[i]));
        }
    }
    if (reach <= 0.0 || dot(normal, toLight) <= 0.0)
        return vec3(0.0);
    return u_driftLightColor[i] * reach * driftShadow(i, worldPos, normal);
}

void driftLights(vec3 worldPos, vec3 n, vec3 v, vec3 f0, float roughness, out vec3 diffuse, out vec3 specular)
{
    diffuse = vec3(0.0);
    specular = vec3(0.0);
)" DRIFT_GGX_SETUP R"(    for (int i = 0; i < 8; ++i) {
        if (i >= u_lightCount)
            break;
        vec3 l;
        vec3 light = driftLight(i, worldPos, n, l);
)" DRIFT_GGX_ADD R"(    }
#ifdef DRIFT_SCENE_LIGHTS
    driftSceneLights(worldPos, n, v, f0, roughness, diffuse, specular);
#endif
}

)" DRIFT_RIGS_GLSL R"(#ifdef DRIFT_SCENE_LIGHTS
)" DRIFT_SCENE_ENVIRONMENT_GLSL R"(#endif
vec3 driftEnvironment(vec3 dir, float roughness)
{
#ifdef DRIFT_SCENE_LIGHTS
    if (u_driftSceneEnvironmentKind > 0.5)
        return driftSceneEnvironment(dir, roughness);
#endif
    float a = max(roughness * roughness, 0.01);
    return driftEnvironmentLobe(dir, 2.0 + 0.5 / (a * a));
}

vec3 driftEnvironmentDiffuse(vec3 n)
{
#ifdef DRIFT_SCENE_LIGHTS
    if (u_driftSceneEnvironmentKind > 0.5)
        return driftSceneEnvironmentDiffuse(n);
#endif
    return driftEnvironmentLobe(n, 2.1);
}

)" DRIFT_FRESNEL_GLSL;

constexpr Builtin kBuiltins[] = {
    {"drift/normalmap.glsl", kNormalMap},
    {"drift/color.glsl", kColor},
    {"drift/shadow.glsl", kShadow},
    {"drift/lighting.glsl", kLighting},
};

// Comments become blanks; line breaks stay, so line numbers do not move.
QString stripComments(const QString &source)
{
    enum class State { Code, Line, Block };
    State state = State::Code;
    QString out;
    out.reserve(source.size());
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i);
        const QChar next = i + 1 < source.size() ? source.at(i + 1) : QChar();
        if (state == State::Code) {
            if (c == u'/' && (next == u'/' || next == u'*')) {
                state = next == u'/' ? State::Line : State::Block;
                out += u' ';
                ++i;
            } else {
                out += c;
            }
        } else if (c == u'\n') {
            // A backslash carries a // comment onto the next line.
            const bool continued = (i > 0 && source.at(i - 1) == u'\\')
                || (i > 1 && source.at(i - 1) == u'\r' && source.at(i - 2) == u'\\');
            if (state == State::Line && !continued)
                state = State::Code;
            out += c;
        } else if (state == State::Block && c == u'*' && next == u'/') {
            state = State::Code;
            ++i;
        }
    }
    return out;
}

bool isDirective(const QString &line, QLatin1StringView name)
{
    const QString trimmed = line.trimmed();
    if (!trimmed.startsWith(u'#'))
        return false;
    const QString rest = trimmed.mid(1).trimmed();
    return rest.startsWith(name) && (rest.size() == name.size() || !rest.at(name.size()).isLetterOrNumber());
}

class Expander
{
public:
    explicit Expander(const QMap<QString, QString> &packageFiles)
        : m_packageFiles(packageFiles)
    {
    }

    QStringList files;

    // `lines` is comment-free. `number` is this file's GLSL source-string number.
    Expected<QString> run(const QStringList &lines, int number)
    {
        static const QRegularExpression pattern(
            QStringLiteral(R"re(^\s*#\s*include\s*(?:"([^"]*)"|<([^>]*)>)\s*$)re"));
        const QString fileName = files.at(number);
        m_stack.append(fileName);
        QString out;
        for (qsizetype i = 0; i < lines.size(); ++i) {
            const QString &line = lines.at(i);
            const QString where = QStringLiteral("%1:%2: ").arg(fileName).arg(i + 1);
            if (number > 0 && isDirective(line, QLatin1StringView("version")))
                return std::unexpected(where + QStringLiteral("#version is not allowed in an included file"));
            if (!isDirective(line, QLatin1StringView("include"))) {
                out += line;
                if (i + 1 < lines.size())
                    out += u'\n';
                continue;
            }
            const auto match = pattern.match(line);
            if (!match.hasMatch())
                return std::unexpected(where + QStringLiteral("malformed #include"));
            const bool builtin = match.capturedStart(2) >= 0;
            const QString name = match.captured(builtin ? 2 : 1);
            if (m_stack.contains(name))
                return std::unexpected(where + QStringLiteral("include cycle through \"%1\"").arg(name));

            QString source;
            bool found = false;
            if (builtin) {
                for (const Builtin &entry : kBuiltins) {
                    if (name == QLatin1StringView(entry.name)) {
                        source = QString::fromLatin1(entry.source);
                        found = true;
                    }
                }
            } else if (const auto it = m_packageFiles.constFind(name); it != m_packageFiles.constEnd()) {
                source = *it;
                found = true;
            }
            if (!found)
                return std::unexpected(where + QStringLiteral("unknown include \"%1\"").arg(name));

            if (files.contains(name)) {
                out += u'\n'; // already there; the blank keeps the numbering
                continue;
            }
            const int child = int(files.size());
            files.append(name);
            QString body = stripComments(source);
            if (body.endsWith(u'\n'))
                body.chop(1);
            const auto expanded = run(body.split(u'\n'), child);
            if (!expanded)
                return expanded;
            // In GLSL 3.30 and ES 3.00 "#line N" numbers the line after the directive.
            out += QStringLiteral("#line 1 %1\n").arg(child) + *expanded;
            if (!out.endsWith(u'\n'))
                out += u'\n';
            out += QStringLiteral("#line %1 %2\n").arg(i + 2).arg(number);
        }
        m_stack.removeLast();
        return out;
    }

private:
    const QMap<QString, QString> &m_packageFiles;
    QStringList m_stack;
};

} // namespace

QByteArray ProceduralIncludes::sceneLights()
{
    return QByteArray(kColor) + DRIFT_SCENE_LIGHTS_GLSL + kSceneToneMap;
}

QByteArray ProceduralIncludes::sceneEnvironment()
{
    return QByteArray("uniform vec2 u_driftEnvironment;\n") + DRIFT_RIGS_GLSL DRIFT_FRESNEL_GLSL DRIFT_SCENE_ENVIRONMENT_GLSL;
}

Expected<ProceduralIncludes::Expanded> ProceduralIncludes::expand(const QString &source, const QString &fileName,
                                                                  const QMap<QString, QString> &packageFiles)
{
    QStringList lines = stripComments(source).split(u'\n');
    const bool includes = std::any_of(lines.cbegin(), lines.cend(), [](const QString &line) {
        return isDirective(line, QLatin1StringView("include"));
    });
    if (!includes)
        return Expanded{source, {}};

    // The engine swaps the #version line for its own preamble, so number the file from just after
    // it (or from the top) or the preamble would shift every line.
    qsizetype first = 0;
    while (first < lines.size() && lines.at(first).trimmed().isEmpty())
        ++first;
    const bool hasVersion = first < lines.size() && isDirective(lines.at(first), QLatin1StringView("version"));

    Expander expander(packageFiles);
    expander.files.append(fileName);
    auto expanded = expander.run(lines, 0);
    if (!expanded)
        return std::unexpected(expanded.error());

    QString out = *expanded;
    if (hasVersion) {
        qsizetype at = 0;
        for (qsizetype i = 0; i <= first; ++i)
            at = out.indexOf(u'\n', at) + 1;
        out.insert(at, QStringLiteral("#line %1 0\n").arg(first + 2));
    } else {
        out.prepend(QStringLiteral("#line 1 0\n"));
    }
    return Expanded{out, expander.files};
}
