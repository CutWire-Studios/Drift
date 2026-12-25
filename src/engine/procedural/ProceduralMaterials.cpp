#include "engine/procedural/ProceduralMaterials.h"

#include <algorithm>

namespace drift {

namespace {

// The cofactors of the instance matrix are its inverse transpose times its determinant: right for
// uneven scales, and in a mirrored instance the normal turns inward, as gl_FrontFacing does there.
constexpr const char *kSurfaceVert = R"(#version 330 core
in vec3 a_position;
in vec3 a_normal;
in vec2 a_uv;
in vec4 a_color;
in mat4 a_instanceMatrix;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat3 u_normalMatrix;
uniform float u_driftUnitNormals;
uniform vec2 u_resolution;
uniform vec2 u_renderResolution;
out vec3 v_world;
out vec3 v_normal;
out vec2 v_texCoord;
out vec4 v_color;
out vec4 v_clip;
void main()
{
    vec4 world = u_model * a_instanceMatrix * vec4(a_position, 1.0);
    mat3 m = mat3(a_instanceMatrix);
    v_world = world.xyz;
    v_normal = u_normalMatrix * (mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1])) * a_normal);
    if (u_driftUnitNormals > 0.5 && dot(v_normal, v_normal) > 0.0)
        v_normal = normalize(v_normal);
    v_texCoord = a_uv;
    v_color = a_color;
    v_clip = u_proj * u_view * world;
    gl_Position = v_clip;
    gl_PointSize = 4.0 * u_renderResolution.y / u_resolution.y;
}
)";

// Colours come in as sRGB, are worked with as linear light, and leave through driftStore.
constexpr const char *kSurfaceFrag = R"(#version 330 core
#include <drift/color.glsl>
in vec3 v_world;
in vec3 v_normal;
in vec4 v_color;
in vec4 v_clip;
out vec4 fragColor;
uniform vec3 u_cameraPos;
uniform float u_shadowPass;
uniform vec4 baseColor;
uniform float opacity;

vec4 surfaceColor()
{
    return vec4(driftToLinear(baseColor.rgb) * driftToLinear(v_color.rgb),
                clamp(baseColor.a * v_color.a * opacity, 0.0, 1.0));
}

// Meshes without normals are shaded flat; lines and points, which have no face either, face the viewer.
vec3 surfaceNormal(vec3 v)
{
    vec3 face = cross(dFdx(v_world), dFdy(v_world));
    if (dot(v_normal, v_normal) > 0.0)
        return normalize(gl_FrontFacing ? v_normal : -v_normal);
    if (dot(face, face) <= 0.0)
        return v;
    return normalize(dot(face, v) < 0.0 ? -face : face);
}

bool shadowPass(float alpha)
{
    if (u_shadowPass < 0.5)
        return false;
    if (alpha < 0.5)
        discard;
    fragColor = vec4(1.0);
    return true;
}
)";

// Reflections and emission are not dimmed by `opacity`: they add the coverage they need, which is what
// makes glass show its edges and highlights. Texture channels are glTF's, and only colours are decoded.
constexpr const char *kPbrFrag = R"(#include <drift/lighting.glsl>
#include <drift/normalmap.glsl>
in vec2 v_texCoord;
uniform vec4 u_driftMaps; // 1 for each texture there is, in the order below
uniform sampler2D baseColorTexture;
uniform sampler2D metallicRoughnessTexture;
uniform sampler2D normalTexture;
uniform sampler2D emissiveTexture;
uniform float metallic;
uniform float roughness;
uniform float ior;
uniform vec3 emissive;
void main()
{
    vec4 base = surfaceColor();
    if (u_driftMaps.x > 0.5) {
        vec4 texel = texture(baseColorTexture, v_texCoord);
        base *= vec4(driftToLinear(texel.rgb), texel.a);
    }
    if (shadowPass(base.a))
        return;
    vec3 v = normalize(u_cameraPos - v_world);
    vec3 n = surfaceNormal(v);
    if (u_driftMaps.z > 0.5)
        n = driftNormalMap(n, v_world, v_texCoord, texture(normalTexture, v_texCoord).xyz);
    float metal = clamp(metallic, 0.0, 1.0);
    float rough = clamp(roughness, 0.0, 1.0);
    if (u_driftMaps.y > 0.5) {
        vec4 texel = texture(metallicRoughnessTexture, v_texCoord);
        rough *= texel.g;
        metal *= texel.b;
    }
    vec3 emission = driftToLinear(emissive);
    if (u_driftMaps.w > 0.5)
        emission *= driftToLinear(texture(emissiveTexture, v_texCoord).rgb);
    float bend = (max(ior, 1.0) - 1.0) / (max(ior, 1.0) + 1.0);
    vec3 f0 = mix(vec3(bend * bend), base.rgb, metal);

    vec3 diffuse;
    vec3 specular;
    driftLights(v_world, n, v, f0, rough, diffuse, specular);
    vec3 fresnel = driftFresnel(n, v, f0, rough);
    diffuse += driftEnvironmentDiffuse(n) * (1.0 - fresnel);
#ifdef DRIFT_SCENE_LIGHTS
    if (u_driftSceneEnvironmentKind > 0.5)
        specular += driftSceneReflection(v, n, rough) * fresnel;
    else
#endif
    specular += driftEnvironment(reflect(-v, n), rough) * fresnel;

    vec3 body = base.rgb * (1.0 - metal) * diffuse;
    vec3 glow = min(specular + emission, vec3(1000.0));
    float veil = max(fresnel.r, max(fresnel.g, fresnel.b));
    float alpha = clamp(max(mix(veil, 1.0, base.a), max(glow.r, max(glow.g, glow.b))), 0.0, 1.0);
    fragColor = vec4(driftStore((body * base.a + glow) / max(alpha, 1e-4)), alpha);
}
)";

// The axes of the picture come from the pass's camera, so the look rolls with it and holds in mirrors.
constexpr const char *kMatcapFrag = R"(uniform mat4 u_invViewProj;
uniform sampler2D matcap;
vec3 unproject(vec3 ndc)
{
    vec4 p = u_invViewProj * vec4(ndc, 1.0);
    return p.xyz / p.w;
}
void main()
{
    vec4 base = surfaceColor();
    if (shadowPass(base.a))
        return;
    vec3 v = normalize(u_cameraPos - v_world);
    vec3 n = surfaceNormal(v);
    vec3 ndc = v_clip.xyz / v_clip.w;
    vec3 here = unproject(ndc);
    vec3 right = unproject(ndc + vec3(0.1, 0.0, 0.0)) - here;
    vec3 down = unproject(ndc + vec3(0.0, 0.1, 0.0)) - here;
    right = normalize(right - v * dot(right, v));
    down = normalize(down - v * dot(down, v));
    vec3 ball = vec3(dot(n, right), dot(n, down), max(dot(n, v), 0.0));

    // Without a picture (it reads transparent), a studio ball: lit from the upper left, with a rim.
    float key = max(dot(ball, normalize(vec3(-0.5, -0.6, 0.65))), 0.0);
    vec3 made = vec3(0.32 + 0.68 * key * key + 0.2 * pow(1.0 - ball.z, 3.0));
    float shine = 0.6 * smoothstep(0.93, 0.99, key);
    vec4 image = texture(matcap, ball.xy * 0.49 + 0.5);
    vec3 light = driftToLinear(mix(made, image.rgb, image.a));
    fragColor = vec4(driftStore(base.rgb * light + shine * (1.0 - image.a)), base.a);
}
)";

constexpr const char *kToonFrag = R"(#include <drift/lighting.glsl>
uniform float bands;
uniform float shade;
uniform float highlight;
void main()
{
    vec4 base = surfaceColor();
    if (shadowPass(base.a))
        return;
    vec3 v = normalize(u_cameraPos - v_world);
    vec3 n = surfaceNormal(v);
    vec3 diffuse;
    vec3 specular;
    driftLights(v_world, n, v, vec3(0.04), 0.3, diffuse, specular);

    float light = max(diffuse.r, max(diffuse.g, diffuse.b));
    float count = max(floor(bands + 0.5), 2.0);
    float at = clamp(light, 0.0, 1.0) * count;
    // Each step takes the width of a pixel or so, which keeps its edge smooth.
    float level = floor(at) - 1.0 + smoothstep(0.0, max(fwidth(at), 1e-4), fract(at));
    float tone = clamp(level, 0.0, count - 1.0) / (count - 1.0);
    vec3 tint = light > 1e-4 ? diffuse / light : vec3(1.0);

    float gloss = max(specular.r, max(specular.g, specular.b));
    float edge = clamp(fwidth(gloss), 1e-4, 0.4);
    float shine = highlight * smoothstep(0.5 - edge, 0.5 + edge, gloss);
    vec3 ink = driftToLinear(mix(vec3(shade), driftToSrgb(tint), tone));
    fragColor = vec4(driftStore(base.rgb * ink + tint * shine), base.a);
}
)";

constexpr const char *kUnlitFrag = R"(void main()
{
    vec4 base = surfaceColor();
    if (shadowPass(base.a))
        return;
    fragColor = vec4(driftStore(base.rgb), base.a);
}
)";

constexpr const char *kWireframeVert = R"(#version 330 core
in vec3 a_position;
in vec4 a_color;
in vec3 a_barycentric;
in mat4 a_instanceMatrix;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform vec2 u_resolution;
uniform vec2 u_renderResolution;
out vec4 v_color;
out vec4 v_clip;
out vec3 v_barycentric;
void main()
{
    v_color = a_color;
    v_barycentric = a_barycentric;
    v_clip = u_proj * u_view * u_model * a_instanceMatrix * vec4(a_position, 1.0);
    gl_Position = v_clip;
    gl_PointSize = 4.0 * u_renderResolution.y / u_resolution.y;
}
)";

// Lines and points have no barycentric attribute, so they are all edge. The width is measured on the
// canvas: how much of it a fragment covers depends on the preview scale and on supersampling.
constexpr const char *kWireframeFrag = R"(#version 330 core
#include <drift/color.glsl>
in vec4 v_color;
in vec4 v_clip;
in vec3 v_barycentric;
out vec4 fragColor;
uniform vec2 u_resolution;
uniform vec4 baseColor;
uniform float opacity;
uniform float width;
uniform vec4 fill;
void main()
{
    vec2 canvas = v_clip.xy / v_clip.w * 0.5 * u_resolution;
    float pixel = max(length(dFdx(canvas)), 1e-6);
    vec3 slope = sqrt(dFdx(v_barycentric) * dFdx(v_barycentric) + dFdy(v_barycentric) * dFdy(v_barycentric));
    vec3 away = v_barycentric / max(slope, vec3(1e-6)); // in fragments
    float nearest = min(away.x, min(away.y, away.z));
    float edge = clamp(0.5 * width / pixel - nearest + 0.5, 0.0, 1.0);
    // The line over the fill.
    vec4 line = vec4(driftToLinear(baseColor.rgb) * driftToLinear(v_color.rgb), baseColor.a * v_color.a * edge);
    float under = fill.a * (1.0 - line.a);
    float alpha = line.a + under;
    vec4 color = vec4(driftStore((line.rgb * line.a + driftToLinear(fill.rgb) * under) / max(alpha, 1e-4)),
                      clamp(alpha * opacity, 0.0, 1.0));
    if (color.a < 0.004)
        discard;
    fragColor = color;
}
)";

// An inverted hull: the mesh again, pushed out along its normals by the same distance on the canvas
// whatever its depth, and only the sides that face away. Sorted out here rather than by GL's culling,
// since a mirrored instance turns its triangles round and one draw can hold both kinds.
constexpr const char *kOutlineVert = R"(#version 330 core
in vec3 a_position;
in vec3 a_normal;
in mat4 a_instanceMatrix;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform mat3 u_normalMatrix;
uniform vec2 u_resolution;
uniform float width;
out float v_mirrored;
void main()
{
    mat3 m = mat3(a_instanceMatrix);
    mat3 cofactors = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    float side = dot(m[0], cofactors[0]) < 0.0 ? -1.0 : 1.0;
    v_mirrored = side < 0.0 ? 1.0 : 0.0;
    vec3 normal = u_normalMatrix * (cofactors * a_normal) * side;
    vec4 clip = u_proj * u_view * u_model * a_instanceMatrix * vec4(a_position, 1.0);
    vec4 along = u_proj * u_view * vec4(normal, 0.0);
    // Which way the projected point moves along the normal, in canvas pixels.
    vec2 way = (along.xy * clip.w - clip.xy * along.w) * u_resolution;
    float len = length(way);
    if (len > 0.0)
        clip.xy += way / len * width * 2.0 / u_resolution * clip.w;
    gl_Position = clip;
    gl_PointSize = 1.0;
}
)";

constexpr const char *kOutlineFrag = R"(#version 330 core
#include <drift/color.glsl>
in float v_mirrored;
out vec4 fragColor;
uniform vec4 color;
void main()
{
    if (gl_FrontFacing != (v_mirrored > 0.5))
        discard;
    fragColor = vec4(driftStore(driftToLinear(color.rgb)), color.a);
}
)";

const ProceduralMaterialParam kBaseColor{"baseColor", 4, {1.f, 1.f, 1.f, 1.f},
                                         "sRGB colour, {r, g, b} or {r, g, b, a}; multiplied by the mesh's vertex colours"};
const ProceduralMaterialParam kOpacity{"opacity", 1, {1.f, 0.f, 0.f, 0.f}, "0 to 1, multiplied with the alpha of baseColor"};

} // namespace

const ProceduralMaterialParam *ProceduralMaterial::param(std::string_view key) const
{
    const auto it = std::find_if(params.begin(), params.end(), [&](const auto &p) { return p.name == key; });
    return it == params.end() ? nullptr : &*it;
}

const std::vector<ProceduralMaterial> &proceduralMaterials()
{
    const auto surface = [](const char *body) { return std::string(kSurfaceFrag) + body; };
    static const std::vector<ProceduralMaterial> materials{
        {"drift.pbr", "Physically based surface: scene:light with shadows, and scene:environment",
         kSurfaceVert, surface(kPbrFrag),
         {kBaseColor,
          {"metallic", 1, {0.f, 0.f, 0.f, 0.f}, "0 for plastic, wood or glass, 1 for metal"},
          {"roughness", 1, {0.5f, 0.f, 0.f, 0.f}, "0 mirror-smooth to 1 matte"},
          {"ior", 1, {1.5f, 0.f, 0.f, 0.f}, "Index of refraction: how strongly a non-metal reflects"},
          {"emissive", 3, {0.f, 0.f, 0.f, 0.f}, "Light it gives off, {r, g, b}; above 1 with linear or hdr output"},
          kOpacity,
          {"baseColorTexture", 0, {0.f, 0.f, 0.f, 0.f}, "Package image, sRGB; multiplied with baseColor, its alpha too"},
          {"metallicRoughnessTexture", 0, {0.f, 0.f, 0.f, 0.f},
           "Package image, not a colour: green is multiplied with roughness and blue with metallic"},
          {"normalTexture", 0, {0.f, 0.f, 0.f, 0.f}, "Package image, not a colour: a tangent-space normal map with green up"},
          {"emissiveTexture", 0, {0.f, 0.f, 0.f, 0.f}, "Package image, sRGB; multiplied with emissive, which is black by default"}}},
        {"drift.matcap", "Fixed studio shading by the angle to the viewer; ignores lights",
         kSurfaceVert, surface(kMatcapFrag),
         {kBaseColor,
          {"matcap", 0, {0.f, 0.f, 0.f, 0.f}, "Package image of a lit ball; a neutral one is built in"},
          kOpacity}},
        {"drift.toon", "Cartoon shading in flat bands, from scene:light with shadows",
         kSurfaceVert, surface(kToonFrag),
         {kBaseColor,
          {"bands", 1, {3.f, 0.f, 0.f, 0.f}, "Number of tones, 2 or more"},
          {"shade", 1, {0.5f, 0.f, 0.f, 0.f}, "Brightness of the darkest tone, 0 to 1, as sRGB"},
          {"highlight", 1, {0.5f, 0.f, 0.f, 0.f}, "Strength of the hard highlight, 0 for none"},
          kOpacity}},
        {"drift.unlit", "The colour as it is, without any shading", kSurfaceVert, surface(kUnlitFrag), {kBaseColor, kOpacity}},
        {"drift.wireframe", "The edges of the mesh's triangles; ignores lights", kWireframeVert, kWireframeFrag,
         {{"baseColor", 4, {1.f, 1.f, 1.f, 1.f}, "Line colour; multiplied by the mesh's vertex colours"},
          {"width", 1, {2.f, 0.f, 0.f, 0.f}, "Line width in canvas pixels"},
          {"fill", 4, {0.f, 0.f, 0.f, 0.f}, "Colour between the lines, {r, g, b, a}; empty by default"},
          kOpacity}},
        {"drift.outline", "An ink line around a closed shape: add the same mesh again with it. Ignores lights and casts no shadow",
         kOutlineVert, kOutlineFrag,
         {{"color", 4, {0.f, 0.f, 0.f, 1.f}, "Line colour, sRGB, {r, g, b} or {r, g, b, a}"},
          {"width", 1, {3.f, 0.f, 0.f, 0.f}, "Line width in canvas pixels"}},
         false},
    };
    return materials;
}

const std::vector<ProceduralMaterialPreset> &proceduralMaterialPresets()
{
    static const std::vector<ProceduralMaterialPreset> presets{
        {"drift.plastic", "drift.pbr", "Glossy coloured plastic", {{"baseColor", {0.85f, 0.12f, 0.1f, 1.f}}, {"roughness", {0.3f}}}},
        {"drift.clay", "drift.pbr", "Matte clay", {{"baseColor", {0.71f, 0.44f, 0.33f, 1.f}}, {"roughness", {1.f}}}},
        {"drift.brushedMetal", "drift.pbr", "Soft steel reflections",
         {{"baseColor", {0.72f, 0.73f, 0.75f, 1.f}}, {"metallic", {1.f}}, {"roughness", {0.45f}}}},
        {"drift.chrome", "drift.pbr", "Polished mirror metal; needs an environment to reflect",
         {{"baseColor", {0.95f, 0.95f, 0.96f, 1.f}}, {"metallic", {1.f}}, {"roughness", {0.05f}}}},
        {"drift.gold", "drift.pbr", "Polished gold",
         {{"baseColor", {1.f, 0.74f, 0.4f, 1.f}}, {"metallic", {1.f}}, {"roughness", {0.22f}}}},
        {"drift.glass", "drift.pbr", "Clear glass: reflections and edges over what is behind; add it last",
         {{"baseColor", {0.85f, 0.95f, 1.f, 1.f}}, {"roughness", {0.05f}}, {"opacity", {0.06f}}}, true},
        {"drift.neon", "drift.pbr", "Glowing tube; pair it with linear output and bloom",
         {{"baseColor", {0.05f, 0.02f, 0.05f, 1.f}}, {"emissive", {1.6f, 0.1f, 0.7f}}}},
    };
    return presets;
}

const ProceduralMaterial *proceduralMaterial(std::string_view name)
{
    for (const ProceduralMaterial &material : proceduralMaterials()) {
        if (material.name == name)
            return &material;
    }
    return nullptr;
}

const ProceduralMaterialPreset *proceduralMaterialPreset(std::string_view name)
{
    for (const ProceduralMaterialPreset &preset : proceduralMaterialPresets()) {
        if (preset.name == name)
            return &preset;
    }
    return nullptr;
}

std::shared_ptr<const ProceduralMesh> proceduralWireframeMesh(const ProceduralMesh &mesh)
{
    auto out = std::make_shared<ProceduralMesh>();
    const std::size_t count = mesh.indices.empty() ? mesh.vertexCount() : mesh.indices.size();
    ProceduralMesh::Custom corners{"barycentric", 3, std::vector<float>(count * 3, 0.f)};
    out->position.reserve(count * 3);
    out->color.reserve(mesh.color.empty() ? 0 : count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t v = mesh.indices.empty() ? i : mesh.indices[i];
        out->position.insert(out->position.end(), &mesh.position[v * 3], &mesh.position[v * 3] + 3);
        if (!mesh.color.empty())
            out->color.insert(out->color.end(), &mesh.color[v * 4], &mesh.color[v * 4] + 4);
        corners.data[i * 3 + i % 3] = 1.f;
    }
    out->custom.push_back(std::move(corners));
    out->instances = mesh.instances;
    out->instanceColor = mesh.instanceColor;
    return out;
}

} // namespace drift
