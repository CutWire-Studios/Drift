#include "engine/compositor/GpuCompositor.h"
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/skia/SkiaRuntime.h"
#endif

#include "engine/packages/effects/EffectCatalog.h"
#include "engine/face/props/FaceModelTransform.h"
#include "engine/face/tracking/FaceTrack.h"
#include "engine/face/swap/GlFaceSwapRenderer.h"
#include "engine/render3d/editor/GlEditorOverlay.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/render3d/splats/GlSplatRenderer.h"
#include "engine/gpu/device/GpuDevice.h"
#include "engine/gpu/effects/FrameHistory.h"
#include "engine/gpu/effects/GpuEffectDefinition.h"
#include "engine/compositor/LensPass.h"
#include "engine/compositor/layers/MaskApplier.h"
#include "engine/render3d/models/ModelClipRenderer.h"
#include "engine/render3d/procedural/GlProceduralRenderer.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/scene/SceneShadowAtlas.h"
#include "engine/compositor/layers/TransformLayer.h"

#include <QLineF>
#include <QMatrix4x4>
#include <QMutex>
#include <QMutexLocker>
#include <QOpenGLShaderProgram>
#include <QScopeGuard>
#include <QVector2D>
#include <QVector4D>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

using namespace drift::gl;

namespace {

// Places a unit quad on the canvas via u_model. The package passes keep using the
// fullscreen kQuadVertexShader; only compositing needs a transform.
constexpr const char *kLayerVertexShader = R"(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
uniform mat4 u_model;
out vec2 v_texCoord;
void main() {
    v_texCoord = a_texCoord;
    gl_Position = u_model * vec4(a_position, 0.0, 1.0);
}
)";

// kLayerVertexShader for a relief (the 3D view's depth-effect clips): the quad is a grid, each
// vertex pushed back along the quad's z by how far its depth says it is.
constexpr const char *kReliefVertexShader = R"(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
uniform mat4 u_model;
uniform sampler2D u_relief;
uniform float u_reliefDepth;
out vec2 v_texCoord;
void main() {
    v_texCoord = a_texCoord;
    float d = textureLod(u_relief, a_texCoord, 0.0).r;
    gl_Position = u_model * vec4(a_position, (1.0 - d) * u_reliefDepth, 1.0);
}
)";

// Draws a layer with opacity and an optional mask, emitting premultiplied alpha
// so the canvas can blend with GL_ONE / GL_ONE_MINUS_SRC_ALPHA.
constexpr const char *kLayerFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_layer;
uniform sampler2D u_mask;
uniform float u_opacity;
uniform float u_hasMask;
uniform float u_maskInvert;
uniform float u_layerPremul;
// Preview mask view. u_tint (rgb, strength) mixes a colour into the layer; u_matteView swaps the
// layer for its mask coverage as grayscale. Both are set on every draw: the program is shared.
uniform vec4 u_tint;
uniform float u_matteView;
// Depth occlusion: 1 where this layer shows, falling to 0 where the occluder's depth, laid out on
// the canvas by kDepthPlaceFragShader, is nearer than the distance the layer was placed at.
uniform sampler2D u_occ;
uniform float u_hasOcc;
uniform float u_occDepth;
uniform float u_occSoft;
uniform float u_occCutout;
uniform vec2 u_occCanvas;
float occlusion() {
    if (u_hasOcc < 0.5) return 1.0;
    vec4 o = texture(u_occ, gl_FragCoord.xy / u_occCanvas);
    vec2 bytes = floor(o.rg * 255.0 + 0.5);
    float d = (bytes.x * 256.0 + bytes.y) / 65535.0;
    float nearer = smoothstep(u_occDepth - u_occSoft, u_occDepth + u_occSoft, d);
    // With cutout edges the occluder's matte draws the silhouette and depth only decides in front
    // or behind, so hair keeps the matte's edge instead of the depth map's soft one.
    float cover = o.a * mix(1.0, o.b, u_occCutout);
    return 1.0 - cover * nearer;
}
// Depth occlusion by geometry rather than by a depth map: while this is 1 the layer writes the
// depth buffer, and a fragment the layer does not really cover must not write it or it would hide
// whatever is behind it. Transparent corners of a tilted card are exactly that case.
uniform float u_depthWrite;
void main() {
    vec4 c = texture(u_layer, v_texCoord);
    float s = u_opacity;
    float k = 1.0;
    if (u_hasMask > 0.5) {
        float m = texture(u_mask, v_texCoord).r;
        k = mix(m, 1.0 - m, u_maskInvert);
        s *= k;
    }
    if (u_matteView > 0.5) {
        c = vec4(k, k, k, 1.0);
        s = 1.0;
    } else {
        c.rgb = mix(c.rgb, u_tint.rgb * (u_layerPremul > 0.5 ? c.a : 1.0), u_tint.a);
    }
    s *= occlusion();
    float a = c.a * s;
    if (u_depthWrite > 0.5 && a < 0.5)
        discard;
    fragColor = vec4(u_layerPremul > 0.5 ? c.rgb * s : c.rgb * a, a);
}
)";

// kLayerFragShader writing the layer's own depth (a model clip's, packed by drawModelClip) rather
// than the flat quad's, so a model occludes and is occluded by its real surface.
const char *layerDepthFragShader()
{
    static const QByteArray source = [] {
        QByteArray s(kLayerFragShader);
        s.replace("uniform float u_depthWrite;",
                  "uniform float u_depthWrite;\n"
                  "uniform sampler2D u_layerDepth;\n"
                  "float layerDepth() {\n"
                  "    vec3 b = floor(texture(u_layerDepth, v_texCoord).rgb * 255.0 + 0.5);\n"
                  "    return (b.r * 65536.0 + b.g * 256.0 + b.b) / 16777215.0;\n"
                  "}");
        s.replace("    fragColor = vec4(u_layerPremul",
                  "    gl_FragDepth = layerDepth();\n    fragColor = vec4(u_layerPremul");
        return s;
    }();
    return source.constData();
}

// Separable blend modes need the destination, which GL fixed-function blending
// cannot express. The canvas is copied into the target first, then the layer's
// quad is drawn through this shader sampling the canvas at the same pixel.
constexpr const char *kBlendFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_layer;
uniform sampler2D u_mask;
uniform sampler2D u_dst;      // canvas, premultiplied
uniform vec2 u_canvasSize;
uniform float u_opacity;
uniform float u_hasMask;
uniform float u_maskInvert;
uniform float u_layerPremul;
uniform int u_blendMode;      // 0 normal, 1-6 multiply..lighten (4 add is fixed-function), 7-25 in BlendMode order from colorBurn
// Depth occlusion: 1 where this layer shows, falling to 0 where the occluder's depth, laid out on
// the canvas by kDepthPlaceFragShader, is nearer than the distance the layer was placed at.
uniform sampler2D u_occ;
uniform float u_hasOcc;
uniform float u_occDepth;
uniform float u_occSoft;
uniform float u_occCutout;
uniform vec2 u_occCanvas;
float occlusion() {
    if (u_hasOcc < 0.5) return 1.0;
    vec4 o = texture(u_occ, gl_FragCoord.xy / u_occCanvas);
    vec2 bytes = floor(o.rg * 255.0 + 0.5);
    float d = (bytes.x * 256.0 + bytes.y) / 65535.0;
    float nearer = smoothstep(u_occDepth - u_occSoft, u_occDepth + u_occSoft, d);
    // With cutout edges the occluder's matte draws the silhouette and depth only decides in front
    // or behind, so hair keeps the matte's edge instead of the depth map's soft one.
    float cover = o.a * mix(1.0, o.b, u_occCutout);
    return 1.0 - cover * nearer;
}

float blendLum(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }
float blendSat(vec3 c) { return max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b)); }
vec3 blendClipColor(vec3 c) {
    float l = blendLum(c);
    float n = min(c.r, min(c.g, c.b));
    float x = max(c.r, max(c.g, c.b));
    if (n < 0.0) c = l + (c - l) * l / max(l - n, 0.0001);
    if (x > 1.0) c = l + (c - l) * (1.0 - l) / max(x - l, 0.0001);
    return c;
}
vec3 blendSetLum(vec3 c, float l) { return blendClipColor(c + (l - blendLum(c))); }
vec3 blendSetSat(vec3 c, float s) {
    float mn = min(c.r, min(c.g, c.b));
    float mx = max(c.r, max(c.g, c.b));
    if (mx <= mn) return vec3(0.0);
    return (c - mn) * s / (mx - mn);
}
vec3 blendColorBurn(vec3 b, vec3 s) {
    vec3 r = 1.0 - min(vec3(1.0), (1.0 - b) / max(s, vec3(0.0001)));
    r = mix(r, vec3(0.0), step(s, vec3(0.0)));
    return mix(r, vec3(1.0), step(vec3(1.0), b));
}
vec3 blendColorDodge(vec3 b, vec3 s) {
    vec3 r = min(vec3(1.0), b / max(1.0 - s, vec3(0.0001)));
    r = mix(r, vec3(1.0), step(vec3(1.0), s));
    return mix(r, vec3(0.0), step(b, vec3(0.0)));
}

vec3 blendRgb(vec3 base, vec3 src) {
    if (u_blendMode == 1) return base * src;
    if (u_blendMode == 2) return 1.0 - (1.0 - base) * (1.0 - src);
    if (u_blendMode == 3) {
        return mix(2.0 * base * src,
                   1.0 - 2.0 * (1.0 - base) * (1.0 - src),
                   step(0.5, base));
    }
    if (u_blendMode == 5) return min(base, src);
    if (u_blendMode == 6) return max(base, src);
    if (u_blendMode == 7) return blendColorBurn(base, src);
    if (u_blendMode == 8) return base + src - 1.0;
    if (u_blendMode == 9) return blendLum(src) < blendLum(base) ? src : base;
    if (u_blendMode == 10) return blendColorDodge(base, src);
    if (u_blendMode == 11) return blendLum(src) > blendLum(base) ? src : base;
    if (u_blendMode == 12) {
        vec3 d = mix(sqrt(base), ((16.0 * base - 12.0) * base + 4.0) * base, step(base, vec3(0.25)));
        vec3 dark = base - (1.0 - 2.0 * src) * base * (1.0 - base);
        vec3 light = base + (2.0 * src - 1.0) * (d - base);
        return mix(light, dark, step(src, vec3(0.5)));
    }
    if (u_blendMode == 13) {
        return mix(1.0 - 2.0 * (1.0 - base) * (1.0 - src),
                   2.0 * base * src,
                   step(src, vec3(0.5)));
    }
    if (u_blendMode == 14) {
        return mix(blendColorDodge(base, 2.0 * (src - 0.5)),
                   blendColorBurn(base, 2.0 * src),
                   step(src, vec3(0.5)));
    }
    if (u_blendMode == 15) return base + 2.0 * src - 1.0;
    if (u_blendMode == 16) {
        return mix(max(base, 2.0 * src - 1.0),
                   min(base, 2.0 * src),
                   step(src, vec3(0.5)));
    }
    if (u_blendMode == 17) return step(vec3(1.0), base + src);
    if (u_blendMode == 18) return abs(base - src);
    if (u_blendMode == 19) return base + src - 2.0 * base * src;
    if (u_blendMode == 20) return base - src;
    if (u_blendMode == 21) {
        vec3 q = base / max(src, vec3(0.0001));
        return mix(q, step(vec3(0.0001), base), step(src, vec3(0.0)));
    }
    if (u_blendMode == 22) return blendSetLum(blendSetSat(src, blendSat(base)), blendLum(base));
    if (u_blendMode == 23) return blendSetLum(blendSetSat(base, blendSat(src)), blendLum(base));
    if (u_blendMode == 24) return blendSetLum(src, blendLum(base));
    if (u_blendMode == 25) return blendSetLum(base, blendLum(src));
    return src;
}

void main() {
    vec4 src = texture(u_layer, v_texCoord);
    vec3 srcRgb = (u_layerPremul > 0.5 && src.a > 0.0001) ? src.rgb / src.a : src.rgb;
    float sa = src.a * u_opacity;
    if (u_hasMask > 0.5) {
        float m = texture(u_mask, v_texCoord).r;
        sa *= mix(m, 1.0 - m, u_maskInvert);
    }
    sa *= occlusion();

    vec4 dst = texture(u_dst, gl_FragCoord.xy / u_canvasSize); // premultiplied
    vec3 dstRgb = dst.a > 0.0001 ? dst.rgb / dst.a : vec3(0.0);

    // Qt's blend modes operate on the straight-alpha colours, then composite the
    // result over the destination with source-over.
    vec3 blended = clamp(blendRgb(dstRgb, srcRgb), 0.0, 1.0);
    float outA = sa + dst.a * (1.0 - sa);
    vec3 outRgb = blended * sa + dstRgb * dst.a * (1.0 - sa);
    fragColor = vec4(outRgb, outA);
}
)";

// Folds one mask entry's coverage into the running accumulator. Coverage rides in .r; the target
// is RGBA so the blur shader (which is written for colour) can be reused for feather.
// `u_seed` marks the first contributing entry, which has nothing to combine with and so replaces
// the accumulator whatever its op says — starting from black would let a lone Subtract or
// Intersect blank the clip.
constexpr const char *kMaskFoldFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_accum;
uniform sampler2D u_cover;
uniform float u_seed;
uniform float u_invert;
uniform float u_alphaChannel; // 1 => coverage is the media's alpha, not its luma
uniform int u_op;             // 0 add, 1 subtract, 2 intersect
uniform mat3 u_coverMatrix;   // layer uv -> the masks' frame uv
uniform float u_coverClip;    // 1 => nothing is covered outside the masks' frame
void main() {
    // Not positive where the frame's plane is behind the eye, which only a posed frame reaches.
    vec3 coverPos = u_coverMatrix * vec3(v_texCoord, 1.0);
    vec2 coverUv = coverPos.xy / max(coverPos.z, 1e-6);
    vec4 cover = texture(u_cover, coverUv) * step(1e-6, coverPos.z);
    if (u_coverClip > 0.5) {
        vec2 inside = step(vec2(0.0), coverUv) * step(coverUv, vec2(1.0));
        cover *= inside.x * inside.y;
    }
    // Parametric coverage is written to all three channels, so .r is the value either way.
    // Media placed over black arrives premultiplied, which leaves .a usable for a cutout PNG.
    float c = mix(cover.r, cover.a, u_alphaChannel);
    c = mix(c, 1.0 - c, u_invert);
    float o = c;
    if (u_seed < 0.5) {
        float a = texture(u_accum, v_texCoord).r;
        if (u_op == 1) o = a * (1.0 - c);
        else if (u_op == 2) o = a * c;
        else o = max(a, c);
    }
    fragColor = vec4(o, o, o, 1.0);
}
)";

// An occluder's depth, drawn with the occluder's own transform so it lands on exactly the pixels the
// layer covered: 16-bit depth packed into r and g, the cutout matte (1 without one) in b, and the
// layer's coverage in a.
constexpr const char *kDepthPlaceFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_depth;
uniform sampler2D u_mask;
uniform float u_hasMask;
uniform float u_maskInvert;
uniform float u_opacity;
void main() {
    float v = floor(clamp(texture(u_depth, v_texCoord).r, 0.0, 1.0) * 65535.0 + 0.5);
    float high = floor(v / 256.0);
    float matte = 1.0;
    if (u_hasMask > 0.5) {
        float m = texture(u_mask, v_texCoord).r;
        matte = mix(m, 1.0 - m, u_maskInvert);
    }
    fragColor = vec4(high / 255.0, (v - high * 256.0) / 255.0, matte, u_opacity);
}
)";

// Cover-fit and blur a texture region. u_srcRect defines the
// sampling region in normalized texture coordinates.
constexpr const char *kBlurFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_texel;    // blur sample step in texture coordinates
uniform float u_radius;  // in taps
uniform vec4 u_srcRect;  // x, y, width, height in normalized texture coordinates
uniform float u_useSrcRect;
void main() {
    vec2 base = u_useSrcRect > 0.5
        ? u_srcRect.xy + v_texCoord * u_srcRect.zw
        : v_texCoord;
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (float i = -8.0; i <= 8.0; i += 1.0) {
        float w = exp(-(i * i) / (2.0 * max(u_radius, 0.5) * max(u_radius, 0.5) / 9.0));
        vec2 uv = base + u_texel * i * (u_radius / 8.0);
        if (u_useSrcRect > 0.5)
            uv = clamp(uv, u_srcRect.xy, u_srcRect.xy + u_srcRect.zw);
        sum += texture(u_currentTexture, uv) * w;
        total += w;
    }
    // The background is opaque: transparent parts fall back to black, like the
    // cleared canvas the old cover path drew over.
    fragColor = vec4(sum.rgb / max(total, 0.0001), 1.0);
}
)";

constexpr const char *kFeatherFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
uniform vec2 u_step;     // direction * tap spacing / size; zero turns this into a plain resample
void main() {
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (float i = -8.0; i <= 8.0; i += 1.0) {
        float t = i / 2.667;
        float w = exp(-0.5 * t * t);
        sum += texture(u_currentTexture, v_texCoord + u_step * i) * w;
        total += w;
    }
    fragColor = sum / total;
}
)";

int blendModeCode(drift::BlendMode mode)
{
    switch (mode) {
    case drift::BlendMode::Multiply:
        return 1;
    case drift::BlendMode::Screen:
        return 2;
    case drift::BlendMode::Overlay:
        return 3;
    case drift::BlendMode::Add:
        return 4;
    case drift::BlendMode::Darken:
        return 5;
    case drift::BlendMode::Lighten:
        return 6;
    case drift::BlendMode::ColorBurn:
        return 7;
    case drift::BlendMode::LinearBurn:
        return 8;
    case drift::BlendMode::DarkerColor:
        return 9;
    case drift::BlendMode::ColorDodge:
        return 10;
    case drift::BlendMode::LighterColor:
        return 11;
    case drift::BlendMode::SoftLight:
        return 12;
    case drift::BlendMode::HardLight:
        return 13;
    case drift::BlendMode::VividLight:
        return 14;
    case drift::BlendMode::LinearLight:
        return 15;
    case drift::BlendMode::PinLight:
        return 16;
    case drift::BlendMode::HardMix:
        return 17;
    case drift::BlendMode::Difference:
        return 18;
    case drift::BlendMode::Exclusion:
        return 19;
    case drift::BlendMode::Subtract:
        return 20;
    case drift::BlendMode::Divide:
        return 21;
    case drift::BlendMode::Hue:
        return 22;
    case drift::BlendMode::Saturation:
        return 23;
    case drift::BlendMode::Color:
        return 24;
    case drift::BlendMode::Luminosity:
        return 25;
    case drift::BlendMode::Normal:
        break;
    }
    return 0;
}

// Modes GL fixed-function blending can do directly.
bool isFixedFunctionBlend(drift::BlendMode mode)
{
    return mode == drift::BlendMode::Normal || mode == drift::BlendMode::Add;
}

// Canvas pixels (top-left origin) → clip space. The FBO's v=0 row corresponds to
// the top of the readback image (see promoteImageToTarget), so y is not flipped.
QMatrix4x4 modelMatrixFor(const GpuLayer &layer, const QSize &canvas)
{
    // In the 3D view the frame is not the layout canvas, and a layer drawn already in place (a
    // model) covers the whole frame: the unit quad is exactly clip space.
    if (layer.screenSpace && !layer.layoutCanvas.isEmpty())
        return QMatrix4x4();
    if (layer.viewActive && !layer.screenSpace) {
        // One shared rule, so the preview's grips are drawn from the same placement as the pixels.
        const QSizeF canvasF(canvas);
        QMatrix4x4 ndc;
        ndc.translate(-1.f, -1.f);
        ndc.scale(2.f / static_cast<float>(canvas.width()), 2.f / static_cast<float>(canvas.height()));
        return ndc
               * drift::viewQuadToCanvas(layer.viewProj, layer.rect, layer.rotation, layer.flipH,
                                         layer.flipV, layer.pose3d, layer.parent, layer.hasParent,
                                         layer.layoutCanvas.isEmpty() ? canvasF : layer.layoutCanvas);
    }
    if (layer.hasParent && !layer.screenSpace) {
        QMatrix4x4 m;
        m.translate(-1.f, -1.f);
        m.scale(2.f / static_cast<float>(canvas.width()), 2.f / static_cast<float>(canvas.height()));
        const QMatrix4x4 quad =
            layer.pose3d.isActive()
                ? drift::clipQuadToCanvas(layer.rect, layer.rotation, layer.flipH, layer.flipV,
                                          layer.pose3d, QSizeF(canvas))
                : drift::flatQuadToCanvas(layer.rect, layer.rotation, layer.flipH, layer.flipV);
        return m * drift::parentedQuadToCanvas(layer.parent, quad);
    }
    if (layer.pose3d.isActive()) {
        QMatrix4x4 m;
        m.translate(-1.f, -1.f);
        m.scale(2.f / static_cast<float>(canvas.width()), 2.f / static_cast<float>(canvas.height()));
        return m
               * drift::clipQuadToCanvas(layer.rect, layer.rotation, layer.flipH, layer.flipV,
                                         layer.pose3d, QSizeF(canvas));
    }
    const double w = layer.rect.width();
    const double h = layer.rect.height();
    const double cx = layer.rect.x() + w * 0.5;
    const double cy = layer.rect.y() + h * 0.5;

    QMatrix4x4 m;
    // px → NDC
    m.translate(float(2.0 * cx / canvas.width() - 1.0), float(2.0 * cy / canvas.height() - 1.0));
    m.scale(2.f / static_cast<float>(canvas.width()), 2.f / static_cast<float>(canvas.height()));
    // The rotation runs in pixel space, between the px → NDC step and the quad's
    // own sizing: rotating the unrotated unit quad first and applying the layer
    // size after would shear it whenever the layer or the canvas is not square.
    m.rotate(float(layer.rotation), 0.f, 0.f, 1.f);
    // Quad spans [-1, 1], so half the layer size takes it to the full rect.
    m.scale(float(w * 0.5), float(h * 0.5));
    m.scale(layer.flipH ? -1.f : 1.f, layer.flipV ? -1.f : 1.f);
    return m;
}

QString maskCacheKey(const drift::Mask &mask)
{
    // The vertex coordinates and handles have to be in the key, not just the count: dragging a freeform vertex
    // leaves the count alone and would otherwise keep hitting the stale texture.
    size_t pointsHash = 0;
    for (const drift::ShapeVertex &v : mask.vertices) {
        const double fields[6] = {v.p.x(), v.p.y(), v.in.x(), v.in.y(), v.out.x(), v.out.y()};
        pointsHash = qHashBits(fields, sizeof(fields), pointsHash);
    }

    return QStringLiteral("%1:%2:%3:%4:%5:%6:%7:%8:%9:%10:%11:%12")
        .arg(int(mask.shape))
        .arg(int(mask.op))
        .arg(mask.x)
        .arg(mask.y)
        .arg(mask.w)
        .arg(mask.h)
        .arg(mask.rotation)
        .arg(mask.feather)
        .arg(mask.roundness)
        .arg(mask.invert ? 1 : 0)
        .arg(mask.vertices.size())
        .arg(quint64(pointsHash));
}

// Parametric coverage only changes when the stack or the size does, so it is rasterized once and
// kept as a GL texture. Media entries are excluded by drift::maskAlphaMap — their pixels change
// every frame, and caching them here would never evict.
GLuint maskTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QList<drift::Mask> &masks,
                   const QSize &size)
{
    QString key = QStringLiteral("__mask__:%1:%2").arg(size.width()).arg(size.height());
    for (const drift::Mask &mask : masks)
        key += QLatin1Char('|') + maskCacheKey(mask);

    const auto it = rt.staticTextures.find(key);
    if (it != rt.staticTextures.end())
        return it->second;

    const QImage alpha = drift::maskAlphaMap(masks, size.width(), size.height());
    if (alpha.isNull()) {
        rt.staticTextures[key] = 0;
        return 0;
    }

    // Layer textures are FBO-backed (v=0 == image top); a plain upload puts row 0
    // at v=0 too, so no flip is needed to line the mask up with the layer.
    const GLuint tex = uploadTexture(gl, alpha.convertToFormat(QImage::Format_RGBA8888));
    rt.staticTextures[key] = tex;
    return tex;
}

// Source pixels → effects → a canvas-space layer target, still on the GPU.
void composeOnGlThread(GlRuntime &rt, const GpuScene &scene, GlTarget &canvas,
                       bool *lostVideo = nullptr);
void bindQuad(GlRuntime &rt, QOpenGLExtraFunctions *gl);

constexpr const char *kUnpremultiplyFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
void main() {
    vec4 c = texture(u_currentTexture, v_texCoord);
    fragColor = c.a > 0.0001 ? vec4(c.rgb / c.a, c.a) : vec4(0.0);
}
)";

// A cutout's decontaminated foreground in place of the layer's colour, keeping the layer's alpha.
// Both are straight alpha and share the layer's uv.
constexpr const char *kForegroundSwapFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_layer;
uniform sampler2D u_fgr;
void main() {
    fragColor = vec4(texture(u_fgr, v_texCoord).rgb, texture(u_layer, v_texCoord).a);
}
)";

#ifdef DRIFT_WITH_SKIA
// The text so far with a video shown through the coverage matte of one video-filled layer, and the
// layers above it drawn over that. `base`, `matte` and `above` are Skia's premultiplied rasters of the
// same size (or the previous step's result); the video is opaque.
constexpr const char *kTextVideoFillFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_base;
uniform sampler2D u_matte;
uniform sampler2D u_video;
uniform sampler2D u_above;
uniform int u_hasAbove;
uniform vec2 u_baseSize;
uniform mat3 u_map;
uniform int u_tile;
void main() {
    vec4 base = texture(u_base, v_texCoord);
    float m = texture(u_matte, v_texCoord).a;
    vec2 uv = (u_map * vec3(v_texCoord * u_baseSize, 1.0)).xy;
    uv = u_tile != 0 ? fract(uv) : clamp(uv, 0.0, 1.0);
    vec3 v = texture(u_video, uv).rgb;
    vec4 shown = vec4(v * m, m) + base * (1.0 - m);
    if (u_hasAbove != 0) {
        vec4 above = texture(u_above, v_texCoord);
        shown = above + shown * (1.0 - above.a);
    }
    fragColor = shown;
}
)";

// Returns `base` unchanged when the matte or video cannot be drawn: the text then shows without that
// video-filled layer, and the host only asks for a matte once it holds the frame.
GlTarget applyTextVideoFillStep(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget base, const GpuTextFill &fill,
                                const GpuTextFillStep &step)
{
    QOpenGLShaderProgram *program = rt.builtinProgram(
        QStringLiteral("__text_video_fill__"), kQuadVertexShader, kTextVideoFillFragShader);
    auto *sk = drift::skia::SkiaRuntime::acquire(rt);
    if (!program || !sk)
        return base;
    GlTarget matte = sk->paintToTarget(rt, gl, *step.matte);
    GlTarget video = promoteVideoFrameToTargetCached(rt, gl, step.video);
    GlTarget above = step.above && matte.isValid() ? sk->paintToTarget(rt, gl, *step.above) : GlTarget{};
    GlTarget out = matte.isValid() && video.isValid() ? rt.acquireTarget(base.width, base.height) : GlTarget{};
    if (!out.isValid() || (step.above && !above.isValid())) {
        rt.releaseTarget(std::move(out));
        rt.releaseTarget(std::move(above));
        rt.releaseTarget(std::move(matte));
        rt.releaseTarget(std::move(video));
        return base;
    }
    const QSizeF baseSize = fill.baseSize.isEmpty() ? QSizeF(base.width, base.height) : QSizeF(fill.baseSize);
    const QTransform map = textVideoFillTransform(step.texture, fill.box,
                                                  QSizeF(step.video.displayWidth(), step.video.displayHeight()));
    const float rows[9] = {float(map.m11()), float(map.m21()), float(map.dx()),
                           float(map.m12()), float(map.m22()), float(map.dy()), 0.f, 0.f, 1.f};
    out.fbo->bind();
    gl->glViewport(0, 0, out.width, out.height);
    gl->glDisable(GL_BLEND);
    program->bind();
    program->setUniformValue("u_base", 0);
    program->setUniformValue("u_matte", 1);
    program->setUniformValue("u_video", 2);
    program->setUniformValue("u_above", 3);
    program->setUniformValue("u_hasAbove", above.isValid() ? 1 : 0);
    program->setUniformValue("u_baseSize",
                             QVector2D(static_cast<float>(baseSize.width()), static_cast<float>(baseSize.height())));
    program->setUniformValue("u_map", QMatrix3x3(rows));
    program->setUniformValue("u_tile", step.texture.tile ? 1 : 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, base.texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, matte.texture());
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, video.texture());
    gl->glActiveTexture(GL_TEXTURE3);
    gl->glBindTexture(GL_TEXTURE_2D, above.isValid() ? above.texture() : matte.texture());
    gl->glActiveTexture(GL_TEXTURE0);
    bindQuad(rt, gl);
    program->release();
    out.fbo->release();
    out.premultiplied = true;
    rt.releaseTarget(std::move(matte));
    rt.releaseTarget(std::move(video));
    rt.releaseTarget(std::move(above));
    rt.releaseTarget(std::move(base));
    return out;
}

GlTarget applyTextVideoFill(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget base, const GpuTextFill &fill)
{
    for (const GpuTextFillStep &step : fill.steps)
        base = applyTextVideoFillStep(rt, gl, std::move(base), fill, step);
    return base;
}
#endif

// A composed canvas is premultiplied, while every layer target is straight alpha.
GlTarget unpremultipliedCopy(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &canvas)
{
    QOpenGLShaderProgram *program = rt.builtinProgram(
        QStringLiteral("__unpremul__"), kQuadVertexShader, kUnpremultiplyFragShader);
    if (!program)
        return {};

    GlTarget out = rt.acquireTarget(canvas.width, canvas.height);
    if (out.isValid()) {
        out.fbo->bind();
        gl->glViewport(0, 0, out.width, out.height);
        gl->glDisable(GL_BLEND);
        program->bind();
        program->setUniformValue("u_currentTexture", 0);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, canvas.texture());
        bindQuad(rt, gl);
        program->release();
        out.fbo->release();
    }
    return out;
}

GlTarget nestedLayerTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuScene &nested)
{
    GlTarget canvas = rt.acquireTarget(nested.canvasSize.width(), nested.canvasSize.height());
    if (!canvas.isValid())
        return {};
    composeOnGlThread(rt, nested, canvas);

    GlTarget out = unpremultipliedCopy(rt, gl, canvas);
    rt.releaseTarget(std::move(canvas));
    return out;
}

// Targets keep the image's top row at y = 0, so the normalized crop maps straight to GL pixels.
GlTarget cropTarget(GlRuntime &rt, GlTarget source, const QRectF &crop)
{
    const QRect pixels = QRectF(crop.x() * source.width, crop.y() * source.height,
                                crop.width() * source.width, crop.height() * source.height)
                             .toAlignedRect()
                         & QRect(0, 0, source.width, source.height);
    GlTarget out = rt.acquireTarget(qMax(1, pixels.width()), qMax(1, pixels.height()));
    if (out.isValid())
        QOpenGLFramebufferObject::blitFramebuffer(out.fbo.get(), QRect(0, 0, out.width, out.height),
                                                  source.fbo.get(), pixels, GL_COLOR_BUFFER_BIT,
                                                  GL_LINEAR);
    rt.releaseTarget(std::move(source));
    return out;
}

// A straightened source frame: each output pixel is a point of the crop window in the turned
// picture, turned back into the source. Same mapping as drift::cropSourceFrame on the CPU; outside
// the source it is transparent. Targets are straight alpha with v = 0 the top row, like an image.
constexpr const char *kStraightenCropFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_layer;
uniform vec4 u_frame; // normalised x, y, w, h of the window in the turned picture
uniform vec2 u_size;  // source size in pixels
uniform vec2 u_turn;  // cos, sin of the clockwise straighten angle
void main() {
    vec2 centre = 0.5 * u_size;
    vec2 p = (u_frame.xy + v_texCoord * u_frame.zw) * u_size - centre;
    vec2 uv = (vec2(u_turn.x * p.x + u_turn.y * p.y, -u_turn.y * p.x + u_turn.x * p.y) + centre) / u_size;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
        fragColor = vec4(0.0);
    else
        fragColor = texture(u_layer, uv);
}
)";

GlTarget straightenCropTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget source,
                              const QRectF &crop, double angle)
{
    QOpenGLShaderProgram *program = rt.builtinProgram(
        QStringLiteral("__straighten_crop__"), kQuadVertexShader, kStraightenCropFragShader);
    if (!program)
        return cropTarget(rt, std::move(source), crop);
    GlTarget out = rt.acquireTarget(qMax(1, qRound(crop.width() * source.width)),
                                    qMax(1, qRound(crop.height() * source.height)));
    if (!out.isValid())
        return source;
    const double radians = qDegreesToRadians(angle);
    out.fbo->bind();
    gl->glViewport(0, 0, out.width, out.height);
    gl->glDisable(GL_BLEND);
    program->bind();
    program->setUniformValue("u_layer", 0);
    program->setUniformValue("u_frame",
                             QVector4D(static_cast<float>(crop.x()), static_cast<float>(crop.y()),
                                       static_cast<float>(crop.width()), static_cast<float>(crop.height())));
    program->setUniformValue("u_size",
                             QVector2D(static_cast<float>(source.width), static_cast<float>(source.height)));
    program->setUniformValue("u_turn", QVector2D(static_cast<float>(std::cos(radians)),
                                                 static_cast<float>(std::sin(radians))));
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, source.texture());
    bindQuad(rt, gl);
    program->release();
    out.fbo->release();
    rt.releaseTarget(std::move(source));
    return out;
}

GlTarget composeMaskTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                           const QSize &size);
GlTarget promoteMaskMedia(GlRuntime &rt, QOpenGLExtraFunctions *gl, const MaskMediaFrame &media);
int soleMediaIndex(const GpuLayer &layer);

// The layer's source with its colour taken from the cutout's decontaminated foreground, which is
// what removes background spill from hair edges. Done before the effect chain so effects work on
// the clean colours rather than being painted over by them (issue #237). Returns `source`
// unchanged when the foreground cannot be drawn.
GlTarget swapInForeground(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget source,
                          const MaskMediaFrame &fgr)
{
    QOpenGLShaderProgram *program = rt.builtinProgram(
        QStringLiteral("__fgr_swap__"), kQuadVertexShader, kForegroundSwapFragShader);
    if (!program)
        return source;
    GlTarget fg = promoteMaskMedia(rt, gl, fgr);
    if (!fg.isValid())
        return source;
    GlTarget out = rt.acquireTarget(source.width, source.height);
    if (!out.isValid()) {
        rt.releaseTarget(std::move(fg));
        return source;
    }
    out.fbo->bind();
    gl->glViewport(0, 0, out.width, out.height);
    gl->glDisable(GL_BLEND);
    program->bind();
    program->setUniformValue("u_layer", 0);
    program->setUniformValue("u_fgr", 1);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, source.texture());
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, fg.texture());
    gl->glActiveTexture(GL_TEXTURE0);
    bindQuad(rt, gl);
    program->release();
    out.fbo->release();
    rt.releaseTarget(std::move(fg));
    rt.releaseTarget(std::move(source));
    return out;
}

// True when an enabled "requires": "mask" effect in the layer's chain reads its masks. Such a
// layer is not cut out by them: the effect decides what the mask means.
bool chainConsumesMasks(const GpuLayer &layer)
{
    for (const drift::Effect &effect : layer.effects) {
        if (!effect.enabled || effect.catalogId.isEmpty())
            continue;
        const EffectPresetEntry *def = effectDefForId(effect.catalogId);
        if (def && def->needsMask)
            return true;
    }
    return false;
}

// World -> homogeneous canvas px for a layer that draws itself in place: the scene camera when one
// is active, otherwise the layer's own eye, or that of the 3D transform layer it sits in.
QMatrix4x4 layerViewProjection(const GpuLayer &layer, const QSize &canvas)
{
    const QSizeF canvasF(canvas);
    if (layer.parent3d)
        return (layer.viewActive ? layer.viewProj * layer.parentWorld : layer.parentEyeView) * layer.liftWorld;
    QMatrix4x4 view = layer.viewProj;
    if (!layer.viewActive) {
        const double perspective = layer.model3d        ? layer.model3d->pose3d.perspective
                                   : layer.procedural ? layer.procedural->pose3d.perspective
                                                      : layer.pose3d.perspective;
        view = drift::clipEyeView(perspective, canvasF);
    }
    if (layer.hasParent)
        view = view * drift::worldParentFromAffine(layer.parent,
                                                   layer.layoutCanvas.isEmpty() ? canvasF : layer.layoutCanvas);
    return view * layer.liftWorld;
}

// The camera's view depth of the clip's pivot, render px: what a splat, or a 3D layer whose depth
// could not be drawn, is measured at. Not positive when it is not in front of the eye.
double lensPivotDepth(const GpuLayer &layer, const QSize &canvas)
{
    QVector4D pivot(0.f, 0.f, 0.f, 1.f);
    if (layer.model3d) {
        const drift::model3d::ModelDrawRequest &model = *layer.model3d;
        pivot = drift::clipQuadToWorld(model.rect, model.rotation, false, false, model.pose3d, QSizeF(canvas))
                    .map(pivot);
    } else if (layer.procedural) {
        const drift::ProceduralRequest &request = *layer.procedural;
        QMatrix4x4 toRender;
        toRender.scale(float(request.renderScale));
        pivot = (toRender * request.model)
                    .map(QVector4D(float(request.projectSize.width()) * 0.5f,
                                   float(request.projectSize.height()) * 0.5f, 0.f, 1.f));
    }
    return drift::gl::lensViewDepth(layerViewProjection(layer, canvas).map(pivot), layer.viewProj);
}

// A flat layer's quad, unit square to homogeneous canvas px, exactly as modelMatrixFor places it
// under the camera.
QMatrix4x4 lensQuadToCanvas(const GpuLayer &layer, const QSize &canvas)
{
    return drift::viewQuadToCanvas(layer.viewProj, layer.rect, layer.rotation, layer.flipH, layer.flipV,
                                   layer.pose3d, layer.parent, layer.hasParent,
                                   layer.layoutCanvas.isEmpty() ? QSizeF(canvas) : layer.layoutCanvas);
}

// 1/z over the layer's pixels for its lens, from the matrices it is drawn with. False when there is
// nothing in front of the camera to measure.
bool lensDepthFor(const GpuLayer &layer, const QSize &canvas, GLuint depthTexture, drift::gl::LensDepth *out)
{
    *out = {};
    if (layer.lens.depth == GpuLens::Depth::Plane) {
        // Under a tilted transform layer the card is placed through its own eye and the camera then
        // sees the result as a picture on the canvas plane (viewQuadToCanvas), so that plane is its depth.
        const bool onCanvasPlane = layer.hasParent && !layer.parent.isAffine();
        const QVector3D plane = drift::gl::lensInverseDepthOfPlane(
            onCanvasPlane ? layer.viewProj : lensQuadToCanvas(layer, canvas), layer.viewProj);
        out->inverseDepth = QVector4D(plane, 0.f);
        return !plane.isNull();
    }
    if (layer.lens.depth == GpuLens::Depth::Texture && depthTexture) {
        out->inverseDepth = drift::gl::lensInverseDepthFromWindow(layerViewProjection(layer, canvas), layer.viewProj);
        out->depthTexture = depthTexture;
        const double pivot = lensPivotDepth(layer, canvas);
        out->emptyInverse = pivot > 0.0 ? float(1.0 / pivot) : out->inverseDepth.z() + out->inverseDepth.w();
        return !out->inverseDepth.isNull();
    }
    const double depth = lensPivotDepth(layer, canvas);
    if (!(depth > 0.0))
        return false;
    out->inverseDepth = QVector4D(0.f, 0.f, float(1.0 / depth), 0.f);
    return true;
}

struct LensWork
{
    bool blur = false;
    bool fog = false;
};

// What the lens has to do to the layer; neither, and it draws exactly as without one. A Plane or
// Constant layer is left out when all of it is inside lensSharpRange, or nearer than fog that would
// change a value. A plane's depth lies between those of its corners, each of which has to be in front of
// the eye. A rendered depth is known only after the draw, so those always get what is on.
LensWork lensWork(const GpuLayer &layer, const QSize &canvas)
{
    const drift::SceneLens &lens = layer.lens.lens;
    if (!layer.lens.active)
        return {};
    const LensWork all{lens.depthOfField, lens.fog && lens.fogDensity > 0.0};
    if (layer.lens.depth == GpuLens::Depth::Texture)
        return all;
    const drift::LensSharpRange range = drift::lensSharpRange(lens);
    LensWork work;
    // False when z is not in front of the eye.
    const auto add = [&](double z) {
        if (!(z > 0.0))
            return false;
        work.blur = work.blur || (all.blur && !(z >= range.nearest && z <= range.farthest));
        work.fog = work.fog || (all.fog && drift::lensFogAmount(lens, z) >= 0.5 / 255.0);
        return true;
    };
    if (layer.lens.depth == GpuLens::Depth::Constant)
        return add(lensPivotDepth(layer, canvas)) ? work : LensWork{};
    drift::gl::LensDepth depth;
    if (!lensDepthFor(layer, canvas, 0, &depth))
        return {};
    const QMatrix4x4 quad = lensQuadToCanvas(layer, canvas);
    for (const QVector4D corner : {QVector4D(-1.f, -1.f, 0.f, 1.f), QVector4D(1.f, -1.f, 0.f, 1.f),
                                   QVector4D(-1.f, 1.f, 0.f, 1.f), QVector4D(1.f, 1.f, 0.f, 1.f)}) {
        const QVector4D at = quad.map(corner);
        if (!(at.w() > 0.f))
            return all;
        const double inverse = QVector3D::dotProduct(depth.inverseDepth.toVector3D(),
                                                     QVector3D(at.x() / at.w(), at.y() / at.w(), 1.f));
        if (!(inverse > 0.0) || !add(1.0 / inverse))
            return all;
    }
    return work;
}

// A flat layer the lens changes: it is drawn isolated, canvas-sized, for the lens to work on.
bool lensChangesFlatLayer(const GpuLayer &layer, const QSize &canvas)
{
    if (layer.screenSpace)
        return false;
    const LensWork work = lensWork(layer, canvas);
    return work.blur || work.fog;
}

// The lens on a layer's picture, in place; the picture stays as it is where a pass cannot run.
void applyLayerLens(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &picture, bool premultiplied, QPoint pad,
                    const GpuLayer &layer, const QSize &canvas, GLuint depthTexture)
{
    const LensWork work = lensWork(layer, canvas);
    drift::gl::LensDepth depth;
    if ((!work.blur && !work.fog) || !lensDepthFor(layer, canvas, depthTexture, &depth))
        return;
    const auto take = [&](GlTarget changed) {
        if (!changed.isValid())
            return;
        rt.releaseTarget(std::move(picture));
        picture = std::move(changed);
        premultiplied = true;
    };
    if (work.fog)
        take(drift::gl::applyFog(rt, gl, picture, premultiplied, pad, canvas, layer.lens.lens, depth));
    if (work.blur)
        take(drift::gl::applyLens(rt, gl, picture, premultiplied, pad, canvas, layer.lens.lens, depth));
}

// Where the compositor puts the canvas-sized picture of a procedural layer posed at `pose`, in canvas
// px. A world scene has its transform layers and camera in the drawing already.
QTransform proceduralPlacement(const GpuLayer &layer, const GpuMotionSample &pose, const QSizeF &canvas)
{
    QTransform t;
    t.translate(pose.rect.center().x(), pose.rect.center().y());
    t.rotate(pose.rotation);
    t.scale((layer.flipH ? -1.0 : 1.0) * pose.rect.width() / canvas.width(),
            (layer.flipV ? -1.0 : 1.0) * pose.rect.height() / canvas.height());
    t.translate(-0.5 * canvas.width(), -0.5 * canvas.height());
    return pose.hasParent && !layer.screenSpace ? t * pose.parent : t;
}

std::vector<drift::gl::ProceduralMotionSample> proceduralSamples(const GpuLayer &layer, const QSize &canvasSize)
{
    std::vector<drift::gl::ProceduralMotionSample> out;
    out.reserve(layer.proceduralMotion->size());
    GpuMotionSample framePose;
    framePose.rect = layer.rect;
    framePose.rotation = layer.rotation;
    framePose.parent = layer.parent;
    framePose.hasParent = layer.hasParent;
    const QTransform frame = proceduralPlacement(layer, framePose, canvasSize);
    bool invertible = false;
    const QTransform fromFrame = frame.inverted(&invertible);
    GpuLayer posed = layer;
    for (const GpuProceduralSample &sample : *layer.proceduralMotion) {
        drift::gl::ProceduralMotionSample &to = out.emplace_back();
        if (!sample.request)
            continue;
        posed.procedural = sample.request;
        posed.parent = sample.pose.parent;
        posed.hasParent = sample.pose.hasParent;
        posed.parent3d = sample.parent3d;
        posed.parentWorld = sample.parentWorld;
        posed.parentEyeView = sample.parentEyeView;
        posed.viewProj = sample.pose.viewProj;
        posed.viewActive = sample.pose.viewActive;
        to.request = sample.request.get();
        to.toLights = sample.toLights;
        to.viewProjection = layerViewProjection(posed, canvasSize);
        // Exactly the identity while the picture stays put, so it is not resampled.
        const QTransform placement = proceduralPlacement(layer, sample.pose, canvasSize);
        if (invertible && placement != frame)
            to.placement = placement * fromFrame;
    }
    return out;
}

void bindTrackInputs(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer, int effectIndex,
                     const drift::GpuEffectDefinition &gpu, const QSize &canvasSize,
                     QHash<QString, GLuint> &textures, std::vector<GlTarget> &held);
void bindAudioInputs(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer, int effectIndex,
                     const drift::GpuEffectDefinition &gpu, PipelineAux &aux);

// What a layer's chain asks of its clip's frame history: the past source frames the deepest
// "history" package samples (or the layer's own request), and the effects that read their own
// previous output, by index in the chain.
struct HistoryNeeds
{
    int sourceFrames = 0;
    QMap<int, QString> outputEffects;
};

HistoryNeeds historyNeeds(const GpuLayer &layer)
{
    HistoryNeeds needs;
    needs.sourceFrames = layer.sourceHistoryFrames;
    for (int i = 0; i < layer.effects.size(); ++i) {
        const drift::Effect &effect = layer.effects.at(i);
        const EffectPresetEntry *def =
            effect.enabled && !effect.catalogId.isEmpty() ? effectDefForId(effect.catalogId) : nullptr;
        if (!def || !def->isGpu || !def->gpu.valid)
            continue;
        if (!def->gpu.sourceUnits)
            needs.sourceFrames = qMax(needs.sourceFrames, def->gpu.historyFrames);
        if (def->gpu.needsPrevOutput)
            needs.outputEffects.insert(i, def->meta.id);
    }
    needs.sourceFrames = qMin(needs.sourceFrames, drift::kMaxHistoryFrames);
    return needs;
}

// A decoded video frame as the layer's source: converted to RGBA, then straightened or cropped to the
// clip's source frame.
GlTarget videoSourceTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const PreviewVideoFrame &video,
                           const QRectF &crop, double cropAngle)
{
    GlTarget target = promoteVideoFrameToTargetCached(rt, gl, video);
    if (target.isValid() && cropAngle != 0.0)
        target = straightenCropTarget(rt, gl, std::move(target), crop, cropAngle);
    else if (target.isValid() && crop != QRectF(0, 0, 1, 1))
        target = cropTarget(rt, std::move(target), crop);
    return target;
}

// The layer's decoded neighbour frames (GpuLayer::neighbourVideo) uploaded into one atlas, one tile
// per frame, for "historyUnits": "source" effects. Invalid when the layer has none or the upload fails.
drift::gl::NeighbourAtlas buildNeighbourAtlas(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer)
{
    drift::gl::NeighbourAtlas atlas;
    const int count = layer.neighbourPast + layer.neighbourFuture;
    if (count <= 0 || int(layer.neighbourVideo.size()) != count)
        return atlas;
    for (int slot = 0; slot < count; ++slot) {
        GlTarget frame = videoSourceTarget(rt, gl, layer.neighbourVideo[size_t(slot)], layer.videoCrop,
                                           layer.videoCropAngle);
        if (!frame.isValid()) {
            // A frame that cannot be uploaded ends the run on its side: keep the nearer ones.
            if (slot < layer.neighbourPast) {
                rt.releaseTarget(std::move(atlas.atlas));
                return {};
            }
            atlas.future = slot - layer.neighbourPast;
            break;
        }
        if (!atlas.atlas.isValid()
            && !drift::gl::beginNeighbourAtlas(rt, gl, frame.size(), layer.neighbourPast,
                                               layer.neighbourFuture, atlas)) {
            rt.releaseTarget(std::move(frame));
            return {};
        }
        drift::gl::writeNeighbour(rt, gl, atlas, slot, frame);
        rt.releaseTarget(std::move(frame));
    }
    return atlas;
}

// The target grown by `pad` of its size on every side, the original in the middle and transparent
// around it. Releases `source`; on failure returns it unchanged.
GlTarget padTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget source, QPoint pad)
{
    GlTarget out = rt.acquireTarget(source.width + 2 * pad.x(), source.height + 2 * pad.y());
    if (!out.isValid())
        return source;
    out.fbo->bind();
    gl->glViewport(0, 0, out.width, out.height);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    out.fbo->release();
    QOpenGLFramebufferObject::blitFramebuffer(out.fbo.get(),
                                              QRect(pad.x(), pad.y(), source.width, source.height),
                                              source.fbo.get(), QRect(0, 0, source.width, source.height),
                                              GL_COLOR_BUFFER_BIT, GL_NEAREST);
    out.premultiplied = source.premultiplied;
    rt.releaseTarget(std::move(source));
    return out;
}

// `rect` grown as buildLayerTarget grew its target by `pad` pixels per side, around the same
// centre, so the clip itself stays where it was.
QRectF paddedRect(const QRectF &rect, const GlTarget &target, QPoint pad)
{
    const double innerW = qMax(1, target.width - 2 * pad.x());
    const double innerH = qMax(1, target.height - 2 * pad.y());
    const double dx = rect.width() * pad.x() / innerW;
    const double dy = rect.height() * pad.y() / innerH;
    return rect.adjusted(-dx, -dy, dx, dy);
}

// The layer as drawn once buildLayerTarget has grown its target by `pad` pixels per side.
GpuLayer withContentPad(const GpuLayer &layer, const GlTarget &target, QPoint pad)
{
    GpuLayer grown = layer;
    grown.rect = paddedRect(layer.rect, target, pad);
    grown.contentPad = pad;
    return grown;
}

GlTarget premultipliedLayerCopy(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &src);

// `source` enlarged at its own aspect until it covers `size`, premultiplied. Releases `source`;
// returns it unchanged when it already covers `size` or the copy cannot be made.
GlTarget enlargedForEffects(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget source, const QSize &size)
{
    GLint maxTexture = 0;
    gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture);
    // The same ceiling the padding below holds a target to.
    const int maxEdge = maxTexture > 0 ? qMin(int(maxTexture), 8192) : 4096;
    const double factor =
        qMin(double(maxEdge) / qMax(source.width, source.height),
             qMax(double(size.width()) / source.width, double(size.height()) / source.height));
    // The draw's own bilinear tap is as good as a copy for an enlargement this small.
    if (factor <= 1.05)
        return source;

    // Bilinear taps over straight alpha pull the black of transparent texels into the edges.
    GlTarget premultiplied;
    if (!source.premultiplied) {
        premultiplied = premultipliedLayerCopy(rt, gl, source);
        if (!premultiplied.isValid())
            return source;
    }
    GlTarget out = rt.acquireTarget(qRound(source.width * factor), qRound(source.height * factor));
    const GLuint texture = premultiplied.isValid() ? premultiplied.texture() : source.texture();
    if (!out.isValid() || !blitTextureToTarget(rt, gl, texture, out)) {
        rt.releaseTarget(std::move(out));
        rt.releaseTarget(std::move(premultiplied));
        return source;
    }
    out.premultiplied = true;
    rt.releaseTarget(std::move(premultiplied));
    rt.releaseTarget(std::move(source));
    return out;
}

// `modelDepth`: for a model layer that takes part in depth occlusion, its packed depth.
// `padOut`: set to the pixels a "padding" effect added per side, (0, 0) when none did.
GlTarget buildLayerTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                          const QSize &canvasSize, GlTarget *modelDepth = nullptr,
                          QPoint *padOut = nullptr)
{
    if (padOut)
        *padOut = {};
    if (!layer.valid || !layer.hasPixels())
        return {};

    GlTarget target;
    // The lens measures a 3D layer at the depth its renderer drew: asked for here even without depth
    // occlusion, which keeps using the sharp depth in the caller's modelDepth.
    GlTarget lensDepth;
    const bool lensOnPicture = layer.lens.active && layer.screenSpace;
    GlTarget *depthOut = layer.depthOcclude && modelDepth ? modelDepth
                         : lensOnPicture && layer.lens.depth == GpuLens::Depth::Texture ? &lensDepth
                                                                                        : nullptr;
    const auto releaseLensDepth = qScopeGuard([&] {
        if (lensDepth.isValid())
            rt.releaseTarget(std::move(lensDepth));
    });
    const drift::gl::SceneLightInput sceneLights{layer.sceneLights.get(), layer.toLights, layer.sceneLighting,
                                                  SceneShadowComposite::atlasFor(rt, layer.sceneLights.get()),
                                                  layer.sceneToneMap, layer.sceneExposure};
    if (layer.model3d && layer.model3d->splat) {
        target = drift::gl::drawSplatClip(rt, gl, *layer.model3d, canvasSize,
                                          layerViewProjection(layer, canvasSize), sceneLights);
    } else if (layer.model3d) {
        target = drift::gl::drawModelClip(rt, gl, *layer.model3d, canvasSize,
                                          layerViewProjection(layer, canvasSize), depthOut, sceneLights);
    } else if (layer.procedural) {
        const std::array<float, 3> audio =
            layer.globalAudio
                ? std::array<float, 3>{layer.globalAudio->level, layer.globalAudio->bass, layer.globalAudio->beat}
                : std::array<float, 3>{};
        const QMatrix4x4 view = layerViewProjection(layer, canvasSize);
        GlTarget *depth = depthOut;
        target = layer.proceduralMotion
                     ? drift::gl::drawProceduralMotion(rt, gl, *layer.procedural, proceduralSamples(layer, canvasSize),
                                                       canvasSize, view, depth, audio, sceneLights)
                     : drift::gl::drawProceduralClip(rt, gl, *layer.procedural, canvasSize, view, depth, audio,
                                                     sceneLights);
    } else if (layer.nested) {
        target = nestedLayerTarget(rt, gl, *layer.nested);
    } else if (layer.video.isValid()) {
        target = videoSourceTarget(rt, gl, layer.video, layer.videoCrop, layer.videoCropAngle);
    } else {
#ifdef DRIFT_WITH_SKIA
        if (layer.vector) {
            if (auto *sk = drift::skia::SkiaRuntime::acquire(rt))
                target = sk->paintToTarget(rt, gl, *layer.vector);
            if (target.isValid() && layer.textFill.active())
                target = applyTextVideoFill(rt, gl, std::move(target), layer.textFill);
            // No Ganesh on this context: Skia's CPU raster keeps the layer visible.
            if (!target.isValid() && layer.source.isNull()) {
                const QImage raster = drift::skia::SkiaRuntime::rasterize(*layer.vector);
                if (!raster.isNull())
                    target = promoteImageToTarget(rt, gl, raster, raster.size());
            }
        }
#endif
        if (!target.isValid() && !layer.source.isNull())
            target = promoteImageToTargetCached(rt, gl, layer.source, layer.source.size());
    }
    if (!target.isValid())
        return {};

    // Effects run on the target's texels, and the layer is only scaled to its rect afterwards. On
    // media smaller than its rect every hard edge an effect makes (contrast, threshold, outlines)
    // would be magnified with the frame into visible blocks (#661), so the chain runs at the drawn
    // size instead. Pixel-sized params are texels of this target, so on an enlarged clip they read
    // in canvas pixels rather than source pixels.
    if (!layer.effects.isEmpty() && !layer.effectSize.isEmpty())
        target = enlargedForEffects(rt, gl, std::move(target), layer.effectSize);

    // Effects and the cutout swap work on straight alpha; a layer with neither keeps Skia's
    // premultiplied pixels all the way to the draw.
    if (target.premultiplied && (!layer.effects.isEmpty() || !layer.fgr.isNull())) {
        GlTarget straight = unpremultipliedCopy(rt, gl, target);
        rt.releaseTarget(std::move(target));
        if (!straight.isValid())
            return {};
        target = std::move(straight);
    }

    // A lone cutout's foreground only means anything while the cutout still cuts the layer.
    if (!layer.fgr.isNull() && !chainConsumesMasks(layer) && soleMediaIndex(layer) >= 0)
        target = swapInForeground(rt, gl, std::move(target), layer.fgr);

    // Records this frame's source for the clip and steps the effects' previous outputs.
    const HistoryNeeds historyAsk = historyNeeds(layer);
    drift::gl::ClipHistory history(rt, gl, layer.historyScope, layer.historyKey, layer.clipTimeUs,
                                   layer.frameRate, target, historyAsk.sourceFrames,
                                   historyAsk.outputEffects);
    if (!layer.pastVideo.empty()) {
        const int have = int(layer.pastVideo.size());
        const int last = history.pastRecorded() + history.pastMissing(have);
        for (int age = history.pastRecorded() + 1; age <= last; ++age) {
            GlTarget past = videoSourceTarget(rt, gl, layer.pastVideo[static_cast<std::size_t>(have - age)], layer.videoCrop,
                                              layer.videoCropAngle);
            if (!past.isValid())
                break;
            history.seedPast(rt, gl, age, past);
            rt.releaseTarget(std::move(past));
        }
    }

    // Set once an effect with "padding" has grown the target.
    QPoint pad;
    std::array<float, 4> contentRect{0.f, 0.f, 1.f, 1.f};
    // The folded mask stack, built the first time an effect asks for it and shared down the chain.
    GlTarget clipMask;
    bool clipMaskTried = false;
    // The text glyph index raster, painted for the first effect that reads it and regrown to match
    // the target when a padding effect has since enlarged it.
    GlTarget glyphIndex;
    // The frames after this one, uploaded the first time a "future" effect asks for them.
    std::vector<GlTarget> futureTargets;
    bool futureTried = false;
    // The media's frames around the current one, built the first time a source-unit effect asks.
    drift::gl::NeighbourAtlas neighbours;
    bool neighboursTried = false;

    for (int effectIndex = 0; effectIndex < layer.effects.size(); ++effectIndex) {
        const drift::Effect &effect = layer.effects.at(effectIndex);
        const EffectPresetEntry *def =
            effect.catalogId.isEmpty() ? nullptr : effectDefForId(effect.catalogId);
        if (!def)
            continue;

        if (def->isModel3d) {
            QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
            const drift::FaceModelParams modelParams = drift::faceModelParamsFromMap(params);
            GlTarget next =
                drawFaceModelEffect(rt, gl, modelParams, layer.faceSlots, target);
            if (!next.isValid())
                continue; // grace mode
            rt.releaseTarget(std::move(target));
            target = std::move(next);
            continue;
        }

        if (def->isFaceSwap) {
            QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
            const drift::FaceSwapParams swapParams =
                drift::faceSwapParamsFromMap(params, def->gpu.packageDir);
            GlTarget next = drawFaceSwapEffect(rt, gl, swapParams, layer.faceSlots, target);
            if (!next.isValid())
                continue; // grace mode
            rt.releaseTarget(std::move(target));
            target = std::move(next);
            continue;
        }

        if (!def->isGpu || !def->gpu.valid)
            continue;

        // The first effect that draws past the frame grows the target, to the most any later one
        // wants, so they all share one size.
        if (def->gpu.padding > 0.f && pad.isNull()) {
            float most = 0.f;
            for (int later = effectIndex; later < layer.effects.size(); ++later) {
                const drift::Effect &other = layer.effects.at(later);
                const EffectPresetEntry *otherDef =
                    other.enabled && !other.catalogId.isEmpty() ? effectDefForId(other.catalogId) : nullptr;
                if (otherDef && otherDef->isGpu && otherDef->gpu.valid)
                    most = qMax(most, otherDef->gpu.padding);
            }
            const QPoint wanted(qRound(static_cast<float>(target.width) * most),
                                qRound(static_cast<float>(target.height) * most));
            // Clamped to what a target can hold, which a long shadow on an 8K frame could overshoot.
            const int limit = 8192;
            if (target.width + 2 * wanted.x() <= limit && target.height + 2 * wanted.y() <= limit) {
                const QSize before = target.size();
                target = padTarget(rt, gl, std::move(target), wanted);
                if (target.size() != before) {
                    pad = wanted;
                    contentRect = {float(pad.x()) / target.width, float(pad.y()) / target.height,
                                   1.f - float(pad.x()) / target.width, 1.f - float(pad.y()) / target.height};
                }
            }
        }

        QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
        if (def->needsFace)
            drift::applyFaceUniforms(&params, layer.faceSlots);

        if (def->gpu.needsMask && !clipMaskTried) {
            clipMaskTried = true;
            if (!drift::masksAreInert(layer.masks))
                clipMask = composeMaskTarget(rt, gl, layer, target.size());
        }

        if (def->gpu.needsGlyphIndex && layer.glyphs.painter && glyphIndex.size() != target.size()) {
            rt.releaseTarget(std::exchange(glyphIndex, {}));
#ifdef DRIFT_WITH_SKIA
            if (auto *sk = drift::skia::SkiaRuntime::acquire(rt)) {
                glyphIndex = sk->paintToTarget(rt, gl, *layer.glyphs.painter);
                if (glyphIndex.isValid() && !pad.isNull())
                    glyphIndex = padTarget(rt, gl, std::move(glyphIndex), pad);
            }
#endif
        }

        // Audio goes after the track inputs: rendering one can run a layer that uploads its own
        // analysis under the same key.
        PipelineAux aux;
        aux.depth = layer.depth;
        aux.clipMask = clipMask.isValid() ? clipMask.texture() : 0u;
        aux.frameRate = layer.frameRate;
        aux.contentRect = contentRect;
        if (def->gpu.needsGlyphIndex && glyphIndex.isValid() && glyphIndex.size() == target.size()) {
            aux.glyphIndex = glyphIndex.texture();
            aux.glyphCounts = layer.glyphs.counts;
        }
        std::vector<GlTarget> inputTargets;
        bindTrackInputs(rt, gl, layer, effectIndex, def->gpu, canvasSize, aux.paramTextures, inputTargets);
        bindAudioInputs(rt, gl, layer, effectIndex, def->gpu, aux);
        if (def->gpu.sourceUnits) {
            if (!neighboursTried) {
                neighboursTried = true;
                neighbours = buildNeighbourAtlas(rt, gl, layer);
            }
            if (neighbours.atlas.isValid()) {
                aux.history = neighbours.binding;
                aux.futureCount = neighbours.future;
                aux.neighbourPast = neighbours.past;
            }
            aux.sourceFps = layer.sourceFps;
            aux.sourcePhase = layer.sourcePhase;
            aux.sourceStep = layer.sourceStep;
        } else {
            if (def->gpu.historyFrames > 0)
                aux.history = history.sourceBinding();
            if (def->gpu.futureFrames > 0) {
                if (!futureTried) {
                    futureTried = true;
                    for (const PreviewVideoFrame &video : layer.futureVideo) {
                        GlTarget ahead = videoSourceTarget(rt, gl, video, layer.videoCrop, layer.videoCropAngle);
                        if (!ahead.isValid())
                            break;
                        futureTargets.push_back(std::move(ahead));
                    }
                }
                aux.futureCount = int(qMin<size_t>(futureTargets.size(), aux.future.size()));
                for (int k = 0; k < aux.futureCount; ++k)
                    aux.future[size_t(k)] = futureTargets[size_t(k)].texture();
            }
        }
        if (def->gpu.needsPrevOutput)
            aux.prevOutput = history.previousOutput(effectIndex);

        const std::vector<const GlTarget *> sources{&target};
        GlTarget next = runPipeline(rt, gl, def->meta.id, def->gpu, sources, params,
                                    layer.clipTimeUs, 0.0, target.size(), &aux);
        for (GlTarget &input : inputTargets)
            rt.releaseTarget(std::move(input));
        if (!next.isValid())
            continue; // grace mode
        if (def->gpu.needsPrevOutput)
            history.recordOutput(rt, gl, effectIndex, next);

        rt.releaseTarget(std::move(target));
        target = std::move(next);
    }

    if (clipMask.isValid())
        rt.releaseTarget(std::move(clipMask));
    if (glyphIndex.isValid())
        rt.releaseTarget(std::move(glyphIndex));
    for (GlTarget &ahead : futureTargets)
        rt.releaseTarget(std::move(ahead));
    if (neighbours.atlas.isValid())
        rt.releaseTarget(std::move(neighbours.atlas));
    if (lensOnPicture) {
        applyLayerLens(rt, gl, target, target.premultiplied, pad, layer, canvasSize,
                       depthOut && depthOut->isValid() ? depthOut->texture() : 0u);
    }
    if (padOut)
        *padOut = pad;
    return target;
}

void bindQuad(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
}

// The unit quad as a grid fine enough to follow a depth map of `depthSize`, laid out like the
// quad (position, then uv) and drawn at once.
void drawReliefGrid(QOpenGLExtraFunctions *gl, const QSize &depthSize)
{
    const int cols = std::clamp(depthSize.width(), 2, 384);
    const int rows = std::clamp(depthSize.height() * cols / std::max(1, depthSize.width()), 2, 384);
    std::vector<float> vertices;
    vertices.reserve(size_t(cols + 1) * size_t(rows + 1) * 4);
    for (int j = 0; j <= rows; ++j) {
        const float v = float(j) / float(rows);
        for (int i = 0; i <= cols; ++i) {
            const float u = float(i) / float(cols);
            vertices.insert(vertices.end(), {u * 2.f - 1.f, v * 2.f - 1.f, u, v});
        }
    }
    std::vector<GLuint> indices;
    indices.reserve(size_t(cols) * size_t(rows) * 6);
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            const GLuint a = GLuint(j * (cols + 1) + i);
            const GLuint b = a + 1;
            const GLuint c = a + GLuint(cols + 1);
            const GLuint d = c + 1;
            indices.insert(indices.end(), {a, b, c, b, d, c});
        }
    }

    GLuint vao = 0;
    GLuint buffers[2] = {0, 0};
    gl->glGenVertexArrays(1, &vao);
    gl->glGenBuffers(2, buffers);
    gl->glBindVertexArray(vao);
    gl->glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    gl->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(vertices.size() * sizeof(float)), vertices.data(),
                     GL_STREAM_DRAW);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
    gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(indices.size() * sizeof(GLuint)), indices.data(),
                     GL_STREAM_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                              reinterpret_cast<void *>(2 * sizeof(float)));
    gl->glDrawElements(GL_TRIANGLES, GLsizei(indices.size()), GL_UNSIGNED_INT, nullptr);
    gl->glBindVertexArray(0);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    gl->glDeleteBuffers(2, buffers);
    gl->glDeleteVertexArrays(1, &vao);
}

// Straight alpha → premultiplied, so a mip chain can be averaged without the
// transparent texels dragging the colour toward black. Fractional bilinear samples need
// the same premultiplication to preserve coverage at soft edges.
constexpr const char *kPremultiplyFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
void main() {
    vec4 c = texture(u_currentTexture, v_texCoord);
    fragColor = vec4(c.rgb * c.a, c.a);
}
)";

struct LayerSampling
{
    GlTarget target;
    bool hasMipmaps = false;
};

GlTarget premultipliedLayerCopy(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GlTarget &src)
{
    GlTarget copy = rt.acquireTarget(src.width, src.height);
    if (!copy.isValid())
        return {};

    if (src.premultiplied) {
        if (!blitTextureToTarget(rt, gl, src.texture(), copy)) {
            rt.releaseTarget(std::move(copy));
            return {};
        }
    } else {
        QOpenGLShaderProgram *program = rt.builtinProgram(QStringLiteral("__premul__"),
                                                          kQuadVertexShader, kPremultiplyFragShader);
        if (!program) {
            rt.releaseTarget(std::move(copy));
            return {};
        }
        copy.fbo->bind();
        gl->glViewport(0, 0, copy.width, copy.height);
        gl->glDisable(GL_BLEND);
        gl->glClearColor(0.f, 0.f, 0.f, 0.f);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        program->bind();
        program->setUniformValue("u_currentTexture", 0);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, src.texture());
        bindQuad(rt, gl);
        program->release();
        copy.fbo->release();
    }

    return copy;
}

// A mask entry's pixels in a pooled target the caller releases. Video takes the same upload as a
// clip's frame (YUV planes, or a GPU import), not an RGBA image.
GlTarget promoteMaskMedia(GlRuntime &rt, QOpenGLExtraFunctions *gl, const MaskMediaFrame &media)
{
    if (media.nested)
        return nestedLayerTarget(rt, gl, *media.nested);
    if (media.video.isValid())
        return promoteVideoFrameToTargetCached(rt, gl, media.video);
    return promoteImageToTargetCached(rt, gl, media.image, media.image.size());
}

// Index of the only contributing entry when it is a plain full-frame media mask, else -1. That is
// exactly what a segmentation produces, and it can go straight to the layer shader with no
// compose pass at all — worth the special case because every cutout hits it every frame. It is
// also the condition for binding the decontaminated foreground, which only means anything when
// one media mask owns the layer's coverage outright.
//
// Every condition here is load-bearing: anything that needs placing, feathering or a channel
// other than luma has to go through composeMaskTarget, which is the only path that honours the
// media's rect.
int soleMediaIndex(const GpuLayer &layer)
{
    if (!layer.maskRect.isNull())
        return -1;
    int found = -1;
    for (int i = 0; i < layer.masks.size(); ++i) {
        const drift::Mask &mask = layer.masks.at(i);
        if (!mask.contributes())
            continue;
        const bool fullFrame = qFuzzyCompare(mask.x, 0.5) && qFuzzyCompare(mask.y, 0.5)
                               && qFuzzyCompare(mask.w, 1.0) && qFuzzyCompare(mask.h, 1.0)
                               && qFuzzyIsNull(mask.rotation);
        const bool plainMedia = mask.shape == drift::MaskShape::Media && mask.feather <= 0.0
                                && fullFrame && mask.mediaFit == drift::MaskMediaFit::Stretch
                                && mask.mediaChannel == drift::MaskMediaChannel::Luma
                                && i < layer.maskMedia.size() && !layer.maskMedia.at(i).isNull()
                                && (i >= layer.maskPatch.size() || layer.maskPatch.at(i).isNull());
        if (!plainMedia || found >= 0)
            return -1;
        found = i;
    }
    return found;
}

// Whether the preview's mask view has a mask to show on this layer. A chain that consumes the
// masks does not cut the layer with them, so there is nothing cut away to display.
bool showsMaskView(const GpuLayer &layer)
{
    return layer.maskView != MaskViewMode::Off && !chainConsumesMasks(layer)
           && !drift::masksAreInert(layer.masks);
}

// Defined below; the mask compose pass reuses it to place media, and it in turn calls the compose
// pass for the layer's own mask, so one of the two has to be declared ahead.
struct OcclusionDraw
{
    GLuint texture = 0; // the occluder's depth canvas, from depthCanvasTarget()
    float depth = 0.f;
    float softness = 0.f;
    bool cutout = false;
};

// The extra draws the preview's mask view makes of one layer. Removed redraws it through the
// inverted mask, tinted: exactly the part the mask cuts away. Matte draws the coverage itself.
enum class ViewPass { None, Removed, Matte };

// How a Normal or Add layer meets the canvas. Erase scales the canvas by one minus the layer's
// coverage and Add sums onto it; the two together replace the canvas by the layer's coverage.
enum class CanvasWrite { Over, Erase, Add };

// `layerDepth`, when set, is the layer's own packed depth (a model clip's), written in place of
// the quad's when the layer takes part in depth occlusion.
//
// `sharedMask`, when given, holds the composed coverage across calls: an empty one is filled by the
// first draw and reused by the next, so the caller owns it and must release it. The mask view's
// second pass uses this to avoid folding and blurring the same mask twice.
//
// `sharedSampling` reuses the premultiplied texture and mip levels across motion blur samples.
// The caller releases it with the texture's filter put back to GL_LINEAR, as the pool expects.
void drawLayerOnCanvas(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &canvas,
                       const GlTarget &layerTarget, const GpuLayer &layer, drift::BlendMode blend,
                       const QSize &canvasSize, const OcclusionDraw *occlusion = nullptr,
                       CanvasWrite write = CanvasWrite::Over, GLuint layerDepth = 0,
                       ViewPass viewPass = ViewPass::None, GlTarget *sharedMask = nullptr,
                       LayerSampling *sharedSampling = nullptr);

// Where a media mask's pixels land inside the coverage target. The mask's rect is normalized to
// the clip frame; the fit mode then decides what happens when the media's aspect differs from it.
QRectF maskMediaRect(const drift::Mask &mask, const QSize &mediaSize, const QSize &target)
{
    const double w = mask.w * target.width();
    const double h = mask.h * target.height();
    const double cx = mask.x * target.width();
    const double cy = mask.y * target.height();
    const QRectF box(cx - w * 0.5, cy - h * 0.5, w, h);

    if (mask.mediaFit == drift::MaskMediaFit::Stretch || mediaSize.isEmpty() || box.isEmpty())
        return box;

    const double sx = box.width() / mediaSize.width();
    const double sy = box.height() / mediaSize.height();
    const double scale = mask.mediaFit == drift::MaskMediaFit::Fill ? qMax(sx, sy) : qMin(sx, sy);
    const double fw = mediaSize.width() * scale;
    const double fh = mediaSize.height() * scale;
    return QRectF(cx - fw * 0.5, cy - fh * 0.5, fw, fh);
}

// Gaussian feather (sigma = half the px radius) over a coverage target. The work is bounded
// whatever the radius: the map is halved until sigma is a handful of pixels, blurred there with
// a fixed 17-tap kernel, and resampled back up, so a feather spanning half the frame costs about
// what a small one does.
void featherCoverage(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &coverage, double feather,
                     const QSize &size)
{
    QOpenGLShaderProgram *blur =
        rt.builtinProgram(QStringLiteral("__mask_feather__"), kQuadVertexShader, kFeatherFragShader);
    if (!blur)
        return;

    const double sigma = qMax(0.5, feather * 0.5);
    int levels = 0;
    while (levels < 8 && sigma / double(1 << levels) > 6.0)
        ++levels;

    const auto pass = [&](GlTarget &in, GlTarget &out, float dx, float dy) {
        out.fbo->bind();
        gl->glViewport(0, 0, out.width, out.height);
        gl->glDisable(GL_BLEND);
        blur->bind();
        blur->setUniformValue("u_currentTexture", 0);
        blur->setUniformValue("u_step", QVector2D(dx / static_cast<float>(in.width),
                                                  dy / static_cast<float>(in.height)));
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, in.texture());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        bindQuad(rt, gl);
        blur->release();
        out.fbo->release();
    };

    std::vector<GlTarget> chain;
    chain.reserve(size_t(levels));
    const auto cleanup = [&]() {
        for (GlTarget &t : chain)
            rt.releaseTarget(std::move(t));
    };

    GlTarget *low = &coverage;
    for (int i = 1; i <= levels; ++i) {
        chain.push_back(rt.acquireTarget(qMax(1, size.width() >> i), qMax(1, size.height() >> i)));
        if (!chain.back().isValid()) {
            chain.pop_back();
            cleanup();
            return;
        }
        pass(*low, chain.back(), 0.f, 0.f);
        low = &chain.back();
    }

    GlTarget scratch = rt.acquireTarget(low->width, low->height);
    if (!scratch.isValid()) {
        cleanup();
        return;
    }
    const float tap = float(sigma / double(1 << levels) / 2.667);
    pass(*low, scratch, tap, 0.f);
    pass(scratch, *low, 0.f, tap);
    rt.releaseTarget(std::move(scratch));

    if (levels > 0)
        pass(*low, coverage, 0.f, 0.f);
    cleanup();
}

// The uv of a layer drawn at `rect` -> the uv of the masks' frame (GpuLayer::maskRect).
QTransform maskFrameMatrix(const GpuLayer &layer, const QRectF &rect, double rotation, const QRectF &maskRect,
                           double maskRotation)
{
    const auto uvToCanvas = [&layer](const QRectF &r, double degrees) {
        QTransform t;
        t.translate(r.center().x(), r.center().y());
        t.rotate(degrees);
        t.scale(layer.flipH ? -r.width() : r.width(), layer.flipV ? -r.height() : r.height());
        t.translate(-0.5, -0.5);
        return t;
    };
    return uvToCanvas(rect, rotation) * uvToCanvas(maskRect, maskRotation).inverted();
}

// maskFrameMatrix for a layer drawn in place, whose target is the canvas: the clip's frame seen through
// the view its geometry was drawn with. A script with its own camera is a flat picture.
QTransform inPlaceMaskMatrix(const GpuLayer &layer, const QSize &size)
{
    const QSizeF canvas = layer.layoutCanvas.isEmpty() ? QSizeF(size) : layer.layoutCanvas;
    const bool flat = layer.procedural && layer.procedural->ownCamera();
    QMatrix4x4 quad;
    if (flat) {
        quad = drift::flatQuadToCanvas(layer.maskRect, layer.maskRotation, false, false);
    } else {
        const drift::ClipPose3d &pose = layer.model3d ? layer.model3d->pose3d : layer.procedural->pose3d;
        quad = layerViewProjection(layer, size)
               * drift::clipQuadToWorld(layer.maskRect, layer.maskRotation, false, false, pose, canvas);
    }
    const QTransform uvToPx = QTransform(2, 0, 0, 2, -1, -1)
                              * QTransform(quad(0, 0), quad(1, 0), quad(3, 0), quad(0, 1), quad(1, 1), quad(3, 1),
                                           quad(0, 3), quad(1, 3), quad(3, 3));
    bool visible = false;
    const QTransform pxToUv = uvToPx.inverted(&visible);
    if (!visible) // edge on: nothing is inside the frame
        return QTransform(0, 0, 0, 0, 0, 0, 0, 0, 0);
    const QSizeF px = flat ? canvas : QSizeF(size);
    return QTransform::fromScale(px.width(), px.height()) * pxToUv;
}

// Whether the masks' frame sits on the layer the same way in every sample of its motion blur, so one
// composed mask serves them all.
bool maskHoldsThroughMotion(const GpuLayer &layer, const GpuMotionPath &path)
{
    if (layer.maskRect.isEmpty())
        return true;
    const auto matrixAt = [&](int i) {
        const GpuMotionSample &s = path.samples[size_t(i)];
        return maskFrameMatrix(layer, s.rect, s.rotation, s.maskRect, s.maskRotation);
    };
    const QTransform first = matrixAt(0);
    for (int i = 1; i < path.count; ++i) {
        const QTransform m = matrixAt(i);
        if (qAbs(m.m11() - first.m11()) + qAbs(m.m12() - first.m12()) + qAbs(m.m21() - first.m21())
                + qAbs(m.m22() - first.m22()) + qAbs(m.dx() - first.dx()) + qAbs(m.dy() - first.dy()) > 1e-4)
            return false;
    }
    return true;
}

// Folds the whole stack into one coverage target on the GPU. Returns an invalid target when
// nothing contributes, in which case the layer draws unmasked.
//
// Every early return has to recycle what it acquired: the target pool is bounded, and leaking
// here stalls the compositor.
GlTarget composeMaskTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                           const QSize &size)
{
    if (size.isEmpty())
        return {};

    QOpenGLShaderProgram *fold =
        rt.builtinProgram(QStringLiteral("__mask_fold__"), kQuadVertexShader, kMaskFoldFragShader);
    if (!fold)
        return {};

    const auto release = [&rt](GlTarget &t) {
        if (t.isValid())
            rt.releaseTarget(std::move(t));
    };

    const bool ownFrame = !layer.maskRect.isEmpty();
    const QSize coverSize = ownFrame && !layer.maskSize.isEmpty() ? layer.maskSize : size;
    QTransform coverMatrix;
    if (ownFrame && (layer.model3d || layer.procedural)) {
        coverMatrix = inPlaceMaskMatrix(layer, size);
    } else if (ownFrame) {
        // `rect` includes the target's padding, `size` does not.
        QRectF content = layer.rect;
        content.setWidth(layer.rect.width() * size.width() / (size.width() + 2 * layer.contentPad.x()));
        content.setHeight(layer.rect.height() * size.height() / (size.height() + 2 * layer.contentPad.y()));
        content.moveCenter(layer.rect.center());
        coverMatrix = maskFrameMatrix(layer, content, layer.rotation, layer.maskRect, layer.maskRotation);
    }

    GlTarget accum;
    bool seeded = false;

    for (int i = 0; i < layer.masks.size(); ++i) {
        const drift::Mask &mask = layer.masks.at(i);
        if (!mask.contributes())
            continue;

        // This entry's raw coverage, before feather and invert.
        GlTarget coverage;
        if (mask.isRaster()) {
            // Media whose frame failed to decode contributes nothing this frame; treating it as
            // present would blank the clip.
            if (i >= layer.maskMedia.size() || layer.maskMedia.at(i).isNull())
                continue;
            const MaskMediaFrame &media = layer.maskMedia.at(i);
            GlTarget src = promoteMaskMedia(rt, gl, media);
            if (!src.isValid())
                continue;

            // Place it: the media has its own rect, rotation and fit inside the clip frame, so it
            // goes through the ordinary layer draw into a cleared full-size target rather than
            // being stretched edge to edge by the fold's fullscreen quad.
            coverage = rt.acquireTarget(coverSize.width(), coverSize.height());
            if (!coverage.isValid()) {
                release(src);
                continue;
            }
            coverage.fbo->bind();
            gl->glViewport(0, 0, coverage.width, coverage.height);
            gl->glDisable(GL_BLEND);
            gl->glClearColor(0.f, 0.f, 0.f, 0.f);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            coverage.fbo->release();

            GpuLayer placed;
            placed.valid = true;
            placed.opacity = 1.0;
            placed.rotation = mask.rotation;
            placed.rect = maskMediaRect(mask, media.size(), coverSize);
            drawLayerOnCanvas(rt, gl, coverage, src, placed, drift::BlendMode::Normal, coverSize);
            release(src);

            // A brush fix of this frame goes over the placed coverage: gray where it was painted,
            // weighted by its alpha, which is mix(coverage, gray, alpha) under a normal blend.
            if (i < layer.maskPatch.size() && !layer.maskPatch.at(i).isNull()) {
                const QImage &patch = layer.maskPatch.at(i);
                GlTarget patchSrc = promoteImageToTargetCached(rt, gl, patch, patch.size());
                if (patchSrc.isValid()) {
                    drawLayerOnCanvas(rt, gl, coverage, patchSrc, placed, drift::BlendMode::Normal, coverSize);
                    release(patchSrc);
                }
            }
        } else {
            // Feather and invert are applied below, so they are deliberately excluded from the
            // rasterized (and therefore cached) shape.
            drift::Mask flat = mask;
            flat.feather = 0.0;
            flat.invert = false;
            const GLuint tex = maskTexture(rt, gl, {flat}, coverSize);
            if (!tex)
                continue;
            coverage = rt.acquireTarget(coverSize.width(), coverSize.height());
            if (!coverage.isValid())
                continue;
            if (!blitTextureToTarget(rt, gl, tex, coverage)) {
                release(coverage);
                continue;
            }
        }
        if (!coverage.isValid())
            continue;

        if (mask.feather > 0.0)
            featherCoverage(rt, gl, coverage, mask.feather, coverSize);

        GlTarget next = rt.acquireTarget(size.width(), size.height());
        if (!next.isValid()) {
            release(coverage);
            continue;
        }

        next.fbo->bind();
        gl->glViewport(0, 0, next.width, next.height);
        gl->glDisable(GL_BLEND);
        fold->bind();
        fold->setUniformValue("u_accum", 0);
        fold->setUniformValue("u_cover", 1);
        fold->setUniformValue("u_seed", seeded ? 0.f : 1.f);
        fold->setUniformValue("u_invert", mask.invert ? 1.f : 0.f);
        fold->setUniformValue("u_alphaChannel",
                              mask.isRaster()
                                      && mask.mediaChannel == drift::MaskMediaChannel::Alpha
                                  ? 1.f
                                  : 0.f);
        fold->setUniformValue("u_op", int(mask.op));
        fold->setUniformValue("u_coverMatrix", coverMatrix);
        // Bars and Split run on past the frame's edges.
        const bool endless = mask.shape == drift::MaskShape::Bars || mask.shape == drift::MaskShape::Split;
        fold->setUniformValue("u_coverClip", ownFrame && !endless ? 1.f : 0.f);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, accum.isValid() ? accum.texture() : 0);
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, coverage.texture());
        bindQuad(rt, gl);
        fold->release();
        next.fbo->release();

        release(coverage);
        release(accum);
        accum = std::move(next);
        seeded = true;
    }

    if (!seeded) {
        release(accum);
        return {};
    }
    return accum;
}

// Both layer shaders read the occluder on unit 4, clear of the layer, mask, canvas-copy and
// foreground units. Leaves unit 0 active.
void setOcclusionUniforms(QOpenGLShaderProgram *program, QOpenGLExtraFunctions *gl,
                          const OcclusionDraw *occlusion, const GlTarget &canvas)
{
    const bool on = occlusion && occlusion->texture;
    program->setUniformValue("u_hasOcc", on ? 1.f : 0.f);
    program->setUniformValue("u_occ", 4);
    program->setUniformValue("u_occDepth", on ? occlusion->depth : 0.f);
    program->setUniformValue("u_occSoft", on ? occlusion->softness : 0.f);
    program->setUniformValue("u_occCutout", on && occlusion->cutout ? 1.f : 0.f);
    program->setUniformValue("u_occCanvas", QVector2D(float(canvas.width), float(canvas.height)));
    gl->glActiveTexture(GL_TEXTURE4);
    gl->glBindTexture(GL_TEXTURE_2D, on ? occlusion->texture : 0);
    gl->glActiveTexture(GL_TEXTURE0);
}

// An occluder's depth laid out on a canvas-sized target, placed as the layer itself was drawn.
// Null when the layer has no depth frame or the texture cannot be made.
GlTarget depthCanvasTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                           const QSize &canvasSize)
{
    if (!layer.depth)
        return {};
    const GLuint depthTex = depthTexture(rt, gl, *layer.depth);
    QOpenGLShaderProgram *program = rt.builtinProgram(QStringLiteral("__depth_place__"),
                                                      kLayerVertexShader, kDepthPlaceFragShader);
    if (!depthTex || !program)
        return {};
    GlTarget out = rt.acquireTarget(canvasSize.width(), canvasSize.height());
    if (!out.isValid())
        return {};

    // The cutout, when one media mask owns the layer's coverage: the matte from Subject or People
    // Cutout, whose edge is much finer than the depth map's.
    GlTarget maskTarget;
    float maskInvert = 0.f;
    if (const int sole = soleMediaIndex(layer); sole >= 0) {
        maskTarget = promoteMaskMedia(rt, gl, layer.maskMedia.at(sole));
        maskInvert = layer.masks.at(sole).invert ? 1.f : 0.f;
    }

    out.fbo->bind();
    gl->glViewport(0, 0, out.width, out.height);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    program->bind();
    program->setUniformValue("u_model", modelMatrixFor(layer, canvasSize));
    program->setUniformValue("u_opacity", float(qBound(0.0, layer.opacity, 1.0)));
    program->setUniformValue("u_hasMask", maskTarget.isValid() ? 1.f : 0.f);
    program->setUniformValue("u_maskInvert", maskInvert);
    program->setUniformValue("u_depth", 0);
    program->setUniformValue("u_mask", 1);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, depthTex);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, maskTarget.isValid() ? maskTarget.texture() : 0);
    gl->glActiveTexture(GL_TEXTURE0);
    bindQuad(rt, gl);
    program->release();
    out.fbo->release();

    if (maskTarget.isValid())
        rt.releaseTarget(std::move(maskTarget));
    return out;
}

// The size, in canvas pixels, the layer's quad lands on: its rect through whatever parent, view
// or tilt moves it. Edge lengths rather than a bounding box, which a rotation inflates. A tilt
// alone is judged by its bounding box and never reads larger than the rect unless `exact`: the mip
// check only wants to know if the quad shrinks, a raster scale also needs to know if it grows.
QSizeF drawnLayerSize(const GpuLayer &layer, const QSize &canvasSize, bool exact = false)
{
    QSizeF drawnSize = layer.screenSpace && !layer.layoutCanvas.isEmpty() ? QSizeF(canvasSize)
                                                                           : layer.rect.size();
    if (layer.viewActive && !layer.screenSpace) {
        const QPolygonF projected = drift::projectedQuad(drift::viewQuadToCanvas(
            layer.viewProj, layer.rect, layer.rotation, false, false, layer.pose3d, layer.parent,
            layer.hasParent,
            layer.layoutCanvas.isEmpty() ? QSizeF(canvasSize) : layer.layoutCanvas));
        if (!projected.isEmpty()) {
            drawnSize = QSizeF(QLineF(projected.at(0), projected.at(1)).length(),
                               QLineF(projected.at(1), projected.at(2)).length());
        }
    } else if (layer.hasParent && !layer.screenSpace) {
        const QMatrix4x4 quad =
            layer.pose3d.isActive()
                ? drift::clipQuadToCanvas(layer.rect, layer.rotation, false, false, layer.pose3d,
                                          QSizeF(canvasSize))
                : drift::flatQuadToCanvas(layer.rect, layer.rotation, false, false);
        const QPolygonF projected =
            drift::projectedQuad(drift::parentedQuadToCanvas(layer.parent, quad));
        if (!projected.isEmpty()) {
            // The quad's own edge lengths, not its bounding box, which a rotation inflates.
            drawnSize = QSizeF(QLineF(projected.at(0), projected.at(1)).length(),
                               QLineF(projected.at(1), projected.at(2)).length());
        }
    } else if (layer.pose3d.isActive()) {
        const QPolygonF quad =
            drift::projectedClipQuad(layer.rect, layer.rotation, layer.pose3d, QSizeF(canvasSize));
        if (!quad.isEmpty()) {
            drawnSize = exact ? QSizeF(QLineF(quad.at(0), quad.at(1)).length(),
                                       QLineF(quad.at(1), quad.at(2)).length())
                              : drawnSize.boundedTo(quad.boundingRect().size());
        }
    }
    return drawnSize;
}

// Draw a prepared layer target onto the canvas with transform, opacity, mask and
// blend mode. For non-fixed-function modes the canvas is ping-ponged.
void drawLayerOnCanvas(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &canvas,
                       const GlTarget &layerTarget, const GpuLayer &layer, drift::BlendMode blend,
                       const QSize &canvasSize, const OcclusionDraw *occlusion, CanvasWrite write,
                       GLuint layerDepth, ViewPass viewPass, GlTarget *sharedMask, LayerSampling *sharedSampling)
{
    if (!layerTarget.isValid() || layer.rect.width() < 0.5 || layer.rect.height() < 0.5)
        return;
    if (layer.opacity <= 0.0)
        return;

    // Media coverage changes every frame, so it goes through the recycled target pool rather than
    // maskTexture()'s static cache, which is keyed by mask parameters and would never evict.
    GlTarget maskTarget;
    GLuint maskTex = 0;
    float maskInvert = 0.f;
    // A chain that reads the masks has consumed them; the layer is drawn whole.
    const bool consumed = chainConsumesMasks(layer);
    // A padded target is bigger than the frame the matte is laid out on, so the matte has to go
    // through the fold, which places it, rather than straight onto the layer shader.
    if (const int sole = consumed || !layer.contentPad.isNull() ? -1 : soleMediaIndex(layer); sole >= 0) {
        // One plain full-frame media mask owns the coverage: bind it straight to the layer shader
        // and skip the compose pass entirely. Invert stays a uniform rather than being baked in,
        // because the same matte file backs both halves of a cutout and differs only by this flag.
        maskTarget = promoteMaskMedia(rt, gl, layer.maskMedia.at(sole));
        maskTex = maskTarget.isValid() ? maskTarget.texture() : 0;
        maskInvert = layer.masks.at(sole).invert ? 1.f : 0.f;
    } else if (!consumed && !drift::masksAreInert(layer.masks)) {
        // Feather, placement and the combine ops all live in the fold, which bakes invert in too.
        GlTarget &composed = sharedMask ? *sharedMask : maskTarget;
        if (!composed.isValid()) {
            const QPoint pad = layer.contentPad;
            composed = composeMaskTarget(rt, gl, layer,
                                         QSize(layerTarget.width - 2 * pad.x(), layerTarget.height - 2 * pad.y()));
            if (composed.isValid() && !pad.isNull())
                composed = padTarget(rt, gl, std::move(composed), pad);
        }
        maskTex = composed.isValid() ? composed.texture() : 0;
    }
    const QMatrix4x4 model = modelMatrixFor(layer, canvasSize);

    // Every return path below must recycle the mask target.
    struct MaskGuard
    {
        GlRuntime &rt;
        GlTarget &mask;
        ~MaskGuard()
        {
            if (mask.isValid())
                rt.releaseTarget(std::move(mask));
        }
    } maskGuard{rt, maskTarget};

    // Nothing is cut away without a coverage map, so there is nothing to show.
    if (viewPass == ViewPass::Removed && !maskTex)
        return;
    if (viewPass == ViewPass::Removed)
        maskInvert = 1.f - maskInvert;

    const QSizeF drawnSize = drawnLayerSize(layer, canvasSize);
    const bool minifies = layerTarget.width > drawnSize.width() * 1.05
                          || layerTarget.height > drawnSize.height() * 1.05;
    const auto fractional = [](double value) { return qAbs(value - std::round(value)) > 1e-6; };
    const bool resamples = layer.hasParent || layer.pose3d.isActive() || layer.viewActive
                           || !qFuzzyIsNull(layer.rotation)
                           || qAbs(layerTarget.width - drawnSize.width()) > 1e-6
                           || qAbs(layerTarget.height - drawnSize.height()) > 1e-6
                           || fractional(layer.rect.x()) || fractional(layer.rect.y());
    LayerSampling localSampling;
    LayerSampling &sampling = sharedSampling ? *sharedSampling : localSampling;
    // Filtering straight RGBA before multiplying by alpha darkens edges. Native-size,
    // pixel-aligned layers and already premultiplied layers need no copy for bilinear sampling.
    if ((minifies || (resamples && !layerTarget.premultiplied)) && !sampling.target.isValid())
        sampling.target = premultipliedLayerCopy(rt, gl, layerTarget);
    const GLuint layerTex = sampling.target.isValid() ? sampling.target.texture() : layerTarget.texture();
    const float layerPremul = sampling.target.isValid() || layerTarget.premultiplied ? 1.f : 0.f;

    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, layerTex);
    // One bilinear tap aliases when a layer shrinks. Motion blur may cross the mip threshold
    // between poses, so generate levels on the first minified draw and reuse them afterward.
    if (minifies && sampling.target.isValid() && !sampling.hasMipmaps) {
        gl->glGenerateMipmap(GL_TEXTURE_2D);
        sampling.hasMipmaps = true;
    }
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                        minifies && sampling.hasMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    // Targets are pooled by size: hand this one back with the default filter or the next
    // user would sample the mip levels this frame left behind.
    struct MipGuard
    {
        GlRuntime &rt;
        QOpenGLExtraFunctions *gl;
        GlTarget &target;
        ~MipGuard()
        {
            if (!target.isValid())
                return;
            gl->glBindTexture(GL_TEXTURE_2D, target.texture());
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            rt.releaseTarget(std::move(target));
        }
    } mipGuard{rt, gl, localSampling.target};

    if (isFixedFunctionBlend(blend)) {
        const bool ownDepth = layerDepth && layer.depthOcclude && canvas.hasDepth
                              && write == CanvasWrite::Over && blend == drift::BlendMode::Normal;
        const GLuint reliefTex = layer.reliefDepth > 0.f && layer.depth && write == CanvasWrite::Over
                                     ? depthTexture(rt, gl, *layer.depth)
                                     : 0u;
        QOpenGLShaderProgram *program =
            ownDepth    ? rt.builtinProgram(QStringLiteral("__layer_depth__"), kLayerVertexShader,
                                            layerDepthFragShader())
            : reliefTex ? rt.builtinProgram(QStringLiteral("__layer_relief__"), kReliefVertexShader,
                                            kLayerFragShader)
                        : rt.builtinProgram(QStringLiteral("__layer__"), kLayerVertexShader,
                                            kLayerFragShader);
        if (!program)
            return;

        canvas.fbo->bind();
        gl->glViewport(0, 0, canvas.width, canvas.height);
        gl->glEnable(GL_BLEND);
        if (write == CanvasWrite::Erase)
            gl->glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
        else if (blend == drift::BlendMode::Add || write == CanvasWrite::Add)
            gl->glBlendFunc(GL_ONE, GL_ONE);
        else
            gl->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // premultiplied source-over

        // Per-clip depth occlusion. Only for a layer that asked for it, only on a canvas that has
        // a depth buffer (composeOnGlThread arranges one when any layer does), and only for a
        // plain source-over draw — the erase/add passes of a see-through adjustment are not a
        // picture's depth. Layers that did not opt in never enable the test and never write depth,
        // so they keep drawing in track order exactly as before.
        //
        // A relief always does, so its near parts cover its far ones whatever order they draw in.
        const bool depthWrite = (layer.depthOcclude || reliefTex) && canvas.hasDepth
                                && write == CanvasWrite::Over
                                && blend == drift::BlendMode::Normal;
        if (depthWrite) {
            gl->glEnable(GL_DEPTH_TEST);
            gl->glDepthFunc(GL_LESS);
            gl->glDepthMask(GL_TRUE);
        }

        program->bind();
        program->setUniformValue("u_model", model);
        program->setUniformValue("u_opacity", float(layer.opacity));
        program->setUniformValue("u_hasMask", maskTex ? 1.f : 0.f);
        program->setUniformValue("u_maskInvert", maskInvert);
        program->setUniformValue("u_layer", 0);
        program->setUniformValue("u_mask", 1);
        program->setUniformValue("u_layerPremul", layerPremul);
        program->setUniformValue("u_tint", viewPass == ViewPass::Removed ? QVector4D(layer.maskViewTint.redF(), layer.maskViewTint.greenF(),
                                                                                  layer.maskViewTint.blueF(), layer.maskViewTint.alphaF())
                                                                         : QVector4D());
        program->setUniformValue("u_matteView", viewPass == ViewPass::Matte ? 1.f : 0.f);
        // Set either way: the program is cached and reused, so a 1 left over from the last
        // depth-writing layer would make the next one discard its soft edges.
        program->setUniformValue("u_depthWrite", depthWrite ? 1.f : 0.f);
        setOcclusionUniforms(program, gl, occlusion, canvas);
        if (ownDepth) {
            program->setUniformValue("u_layerDepth", 5);
            gl->glActiveTexture(GL_TEXTURE5);
            gl->glBindTexture(GL_TEXTURE_2D, layerDepth);
        }
        if (reliefTex) {
            program->setUniformValue("u_relief", 6);
            program->setUniformValue("u_reliefDepth", layer.reliefDepth);
            gl->glActiveTexture(GL_TEXTURE6);
            gl->glBindTexture(GL_TEXTURE_2D, reliefTex);
        }
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, layerTex);
        gl->glActiveTexture(GL_TEXTURE1);
        gl->glBindTexture(GL_TEXTURE_2D, maskTex);
        if (reliefTex)
            drawReliefGrid(gl, layer.depth->size);
        else
            bindQuad(rt, gl);
        program->release();
        gl->glDisable(GL_BLEND);
        if (depthWrite) {
            gl->glDisable(GL_DEPTH_TEST);
            // Back to GL's default rather than closed: a closed mask would make the next
            // glClear(GL_DEPTH_BUFFER_BIT) anywhere in the process do nothing at all.
            gl->glDepthMask(GL_TRUE);
        }
        canvas.fbo->release();
        return;
    }

    // Blend modes that read the destination: copy the canvas aside, then draw the
    // quad into a fresh canvas while sampling the copy.
    GlTarget previous = rt.acquireTarget(canvasSize.width(), canvasSize.height());
    if (!previous.isValid())
        return;
    if (!blitTextureToTarget(rt, gl, canvas.texture(), previous)) {
        rt.releaseTarget(std::move(previous));
        return;
    }

    QOpenGLShaderProgram *program =
        rt.builtinProgram(QStringLiteral("__layer_blend__"), kLayerVertexShader, kBlendFragShader);
    if (!program) {
        rt.releaseTarget(std::move(previous));
        return;
    }

    canvas.fbo->bind();
    gl->glViewport(0, 0, canvas.width, canvas.height);
    gl->glDisable(GL_BLEND); // the shader does the compositing itself

    program->bind();
    program->setUniformValue("u_model", model);
    program->setUniformValue("u_opacity", float(layer.opacity));
    program->setUniformValue("u_hasMask", maskTex ? 1.f : 0.f);
    program->setUniformValue("u_maskInvert", maskInvert);
    program->setUniformValue("u_blendMode", blendModeCode(blend));
    program->setUniformValue("u_canvasSize",
                             QVector2D(float(canvasSize.width()), float(canvasSize.height())));
    program->setUniformValue("u_layer", 0);
    program->setUniformValue("u_mask", 1);
    program->setUniformValue("u_dst", 2);
    program->setUniformValue("u_layerPremul", layerPremul);
    setOcclusionUniforms(program, gl, occlusion, canvas);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, layerTex);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, maskTex);
    gl->glActiveTexture(GL_TEXTURE2);
    gl->glBindTexture(GL_TEXTURE_2D, previous.texture());
    bindQuad(rt, gl);
    program->release();
    canvas.fbo->release();

    rt.releaseTarget(std::move(previous));
}

// Render a clip into its own transparent canvas-sized layer, with its transform
// baked in. Transitions need both sides in the same UV space for the shader to
// mix them.
// The layer's folded mask stack laid out on the canvas exactly where the layer itself lands, for
// transitions that read the outgoing clip's masks. `sourceSize` is the layer target's size, the
// space the masks are rasterized in. r holds the coverage; invalid when there is no mask.
GlTarget maskCanvasTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                          const QSize &sourceSize, const QSize &canvasSize)
{
    if (drift::masksAreInert(layer.masks))
        return {};
    GlTarget mask = composeMaskTarget(rt, gl, layer, sourceSize);
    if (!mask.isValid())
        return {};
    GlTarget out = rt.acquireTarget(canvasSize.width(), canvasSize.height());
    if (out.isValid()) {
        out.fbo->bind();
        gl->glViewport(0, 0, out.width, out.height);
        gl->glClearColor(0.f, 0.f, 0.f, 0.f);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        out.fbo->release();
        GpuLayer placed = layer;
        placed.effects.clear();
        placed.masks.clear();
        placed.maskMedia.clear();
        placed.opacity = 1.0;
        drawLayerOnCanvas(rt, gl, out, mask, placed, drift::BlendMode::Normal, canvasSize);
    }
    rt.releaseTarget(std::move(mask));
    return out;
}

// With `canvasMask`, the transition reading this side consumes its masks: the layer is drawn
// whole and its mask stack comes back laid out on the canvas instead. `premultiplied` returns the
// canvas as drawn, before the layer's shader animations, for the glyph index raster.
//
// A motion-blurred layer is drawn once per sample of its path and the draws summed, each at its
// share of the opacity, into a half-float target where the context has one.
GlTarget renderIsolatedLayer(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer,
                             const QSize &canvasSize, GlTarget *canvasMask = nullptr,
                             bool premultiplied = false)
{
    const bool blurred = layer.motion && layer.motion->count > 1;
    const bool floatSum = blurred && rt.supportsFloatTargets();
    GlTarget isolated = rt.acquireTarget(canvasSize.width(), canvasSize.height(), false, floatSum);
    if (!isolated.isValid())
        return {};

    isolated.fbo->bind();
    gl->glViewport(0, 0, isolated.width, isolated.height);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    isolated.fbo->release();

    // A transition that reads this side's masks has consumed them, cutout foreground included.
    GpuLayer whole = layer;
    if (canvasMask)
        whole.fgr = {};
    QPoint pad;
    GlTarget source = buildLayerTarget(rt, gl, whole, canvasSize, nullptr, &pad);
    if (!source.isValid())
        return isolated; // transparent, which is what a shader sampling this side expects
    const GpuLayer drawn = pad.isNull() ? layer : withContentPad(layer, source, pad);
    if (!pad.isNull())
        whole = withContentPad(whole, source, pad);

    // Isolated layers always composite source-over: the clip's own blend mode has
    // nothing to blend against here, and the transition shader does the mixing.
    if (canvasMask) {
        *canvasMask = maskCanvasTarget(rt, gl, layer,
                                       QSize(source.width - 2 * pad.x(), source.height - 2 * pad.y()),
                                       canvasSize);
        whole.masks.clear();
        whole.maskMedia.clear();
    }
    const GpuLayer &base = canvasMask ? whole : drawn;
    if (blurred) {
        const GpuMotionPath &path = *layer.motion;
        // Each draw adds its share rounded to 1/255 in an 8-bit target, so without half floats
        // fewer, evenly spread samples keep the rounding from banding the sum.
        const int count = floatSum ? path.count : qMin(path.count, 8);
        GpuLayer posed = base;
        // A mask that stays put while the layer moves falls differently on it in every sample.
        const bool sharesMask = maskHoldsThroughMotion(layer, path);
        GlTarget mask;
        LayerSampling sampling;
        for (int k = 0; k < count; ++k) {
            const GpuMotionSample &sample =
                path.samples[size_t(count == path.count ? k : int((k + 0.5) * path.count / count))];
            posed.rect = pad.isNull() ? sample.rect : paddedRect(sample.rect, source, pad);
            posed.rotation = sample.rotation;
            posed.pose3d = sample.pose3d;
            posed.parent = sample.parent;
            posed.hasParent = sample.hasParent;
            posed.viewProj = sample.viewProj;
            posed.viewActive = sample.viewActive;
            posed.opacity = sample.opacity / count;
            posed.maskRect = sample.maskRect;
            posed.maskRotation = sample.maskRotation;
            drawLayerOnCanvas(rt, gl, isolated, source, posed, drift::BlendMode::Normal, canvasSize, nullptr,
                              CanvasWrite::Add, 0u, ViewPass::None, sharesMask ? &mask : nullptr, &sampling);
        }
        if (mask.isValid())
            rt.releaseTarget(std::move(mask));
        if (sampling.target.isValid()) {
            gl->glBindTexture(GL_TEXTURE_2D, sampling.target.texture());
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            rt.releaseTarget(std::move(sampling.target));
        }
    } else {
        drawLayerOnCanvas(rt, gl, isolated, source, base, drift::BlendMode::Normal, canvasSize);
    }
    rt.releaseTarget(std::move(source));
    // After the motion blur sum, on the frame's own pose: the lens works on what the shutter saw.
    if (!layer.screenSpace)
        applyLayerLens(rt, gl, isolated, true, {}, layer, canvasSize, 0u);
    if (premultiplied)
        return isolated;

    // Drawing source-over leaves the canvas premultiplied; transition and effect shaders, and
    // the draw that composites a transition's result, take straight alpha like any layer target.
    GlTarget straight = unpremultipliedCopy(rt, gl, isolated);
    if (!straight.isValid())
        return isolated;
    rt.releaseTarget(std::move(isolated));

    // The glyph index raster is laid out on the canvas exactly as the text is, so the animations
    // that read it see the glyph under each canvas pixel, whatever the clip's transform.
    GlTarget glyphCanvas;
    const bool wantsGlyphs = std::any_of(layer.shaderAnims.cbegin(), layer.shaderAnims.cend(),
                                         [](const GpuShaderAnim &a) { return a.gpu && a.gpu->needsGlyphIndex; });
    if (wantsGlyphs && layer.glyphs.painter) {
        GpuLayer glyphLayer = layer;
        glyphLayer.source = {};
        glyphLayer.video = {};
        glyphLayer.vector = layer.glyphs.painter;
        glyphLayer.textFill = {};
        glyphLayer.fgr = {};
        glyphLayer.effects.clear();
        glyphLayer.shaderAnims.clear();
        glyphLayer.masks.clear();
        glyphLayer.maskMedia.clear();
        glyphLayer.maskPatch.clear();
        glyphLayer.glyphs = {};
        glyphLayer.opacity = 1.0;
        // Summed glyph codes would name no glyph: the index stays at the frame's own pose, sharp.
        glyphLayer.motion = nullptr;
        glyphLayer.lens = {};
        glyphCanvas = renderIsolatedLayer(rt, gl, glyphLayer, canvasSize, nullptr, true);
    }

    for (const GpuShaderAnim &anim : layer.shaderAnims) {
        if (!anim.gpu || !anim.gpu->valid)
            continue;
        const std::vector<const GlTarget *> sources{&straight};
        PipelineAux aux;
        aux.frameRate = layer.frameRate;
        if (anim.gpu->needsGlyphIndex && glyphCanvas.isValid()) {
            aux.glyphIndex = glyphCanvas.texture();
            aux.glyphCounts = layer.glyphs.counts;
        }
        GlTarget next = runPipeline(rt, gl, anim.cacheKey, *anim.gpu, sources, anim.params,
                                    anim.timeUs, anim.progress, canvasSize, &aux);
        if (!next.isValid())
            continue;
        rt.releaseTarget(std::move(straight));
        straight = std::move(next);
    }
    if (glyphCanvas.isValid())
        rt.releaseTarget(std::move(glyphCanvas));
    return straight;
}

// Renders the track inputs one effect reads: a track's picture, or its folded masks laid out on the
// canvas. Targets go to `held` and stay alive until the pass that samples them has run. A param
// with no input, or one that comes out empty, is left out of `textures` and binds transparent.
void bindTrackInputs(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer, int effectIndex,
                     const drift::GpuEffectDefinition &gpu, const QSize &canvasSize,
                     QHash<QString, GLuint> &textures, std::vector<GlTarget> &held)
{
    for (const drift::GpuSamplerParam &sampler : gpu.samplerParams) {
        if (sampler.type != drift::EffectParamType::Track
            && sampler.type != drift::EffectParamType::TrackMask)
            continue;
        const auto input =
            layer.trackInputs.constFind(QStringLiteral("%1/%2").arg(effectIndex).arg(sampler.key));
        if (input == layer.trackInputs.constEnd() || !*input)
            continue;

        if (sampler.type == drift::EffectParamType::Track) {
            GlTarget picture = renderIsolatedLayer(rt, gl, **input, canvasSize);
            if (!picture.isValid())
                continue;
            textures.insert(sampler.key, picture.texture());
            held.push_back(std::move(picture));
            continue;
        }

        GlTarget coverage;
        GlTarget colour = renderIsolatedLayer(rt, gl, **input, canvasSize, &coverage);
        if (colour.isValid())
            rt.releaseTarget(std::move(colour));
        if (coverage.isValid()) {
            textures.insert(sampler.key, coverage.texture());
            held.push_back(std::move(coverage));
        }
    }
}

// Uploads the analysis each audio param of one effect reads and sets its scalars. A param without
// an input is left out, so it binds transparent and reads 0.
void bindAudioInputs(GlRuntime &rt, QOpenGLExtraFunctions *gl, const GpuLayer &layer, int effectIndex,
                     const drift::GpuEffectDefinition &gpu, PipelineAux &aux)
{
    for (const drift::GpuSamplerParam &sampler : gpu.samplerParams) {
        if (sampler.type != drift::EffectParamType::Audio)
            continue;
        const QString id = QStringLiteral("%1/%2").arg(effectIndex).arg(sampler.key);
        const auto input = layer.audioInputs.constFind(id);
        if (input == layer.audioInputs.constEnd() || !*input)
            continue;
        const AudioFrame &frame = **input;
        aux.paramTextures.insert(sampler.key, uploadAudioTexture(rt, gl, id, frame.rgba()));
        aux.audioScalars.insert(sampler.key, {frame.level, frame.bass, frame.beat});
    }
    if (gpu.usesGlobalAudio && layer.globalAudio)
        aux.globalAudio = {layer.globalAudio->level, layer.globalAudio->bass, layer.globalAudio->beat};
}

bool replacesSeeThroughCanvas(const GpuScene &scene, drift::BlendMode blend)
{
    if (blend != drift::BlendMode::Normal)
        return false;
    // Blur keeps the canvas transparent while the foreground is composed; the background is
    // filled in afterwards so adjustments see the same see-through canvas as a transparent one.
    const QColor &c = scene.backgroundColor.isValid() ? scene.backgroundColor : QColor(Qt::black);
    return c.alpha() < 255;
}

void clearCanvas(QOpenGLExtraFunctions *gl, GlTarget &canvas, const QColor &color)
{
    canvas.fbo->bind();
    gl->glViewport(0, 0, canvas.width, canvas.height);
    gl->glDisable(GL_BLEND);
    const QColor &c = color.isValid() ? color : QColor(Qt::black);
    gl->glClearColor(float(c.redF()), float(c.greenF()), float(c.blueF()), float(c.alphaF()));
    gl->glClear(GL_COLOR_BUFFER_BIT);
    canvas.fbo->release();
}

bool drawBlurBackground(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &out,
                        const GpuScene &scene, const GlTarget &foreground)
{
    const QSize canvasSize = out.size();
    if (!foreground.isValid() || canvasSize.isEmpty())
        return false;

    // Crop the reference to the destination aspect before scaling it up, like
    // filter_pillar_echo's bilinear_scale_rgba.
    QRectF rect = scene.blurReferenceRect.intersected(QRectF(QPointF(), QSizeF(canvasSize)));
    const double destAr = double(canvasSize.width()) / double(canvasSize.height());
    const QSizeF cropSize(qMin(rect.width(), rect.height() * destAr),
                          qMin(rect.height(), rect.width() / destAr));
    if (cropSize.width() < 1.0 || cropSize.height() < 1.0) {
        clearCanvas(gl, out, Qt::black);
        return true;
    }
    const QPointF center = rect.center();
    rect.setSize(cropSize * (100.0 / scene.blurScalePercent));
    rect.moveCenter(center);

    const QRectF srcRect(rect.x() / canvasSize.width(), rect.y() / canvasSize.height(),
                         rect.width() / canvasSize.width(), rect.height() / canvasSize.height());
    QOpenGLShaderProgram *blur =
        rt.builtinProgram(QStringLiteral("__bg_blur__"), kQuadVertexShader, kBlurFragShader);
    if (!blur)
        return false;

    GlTarget pass = rt.acquireTarget(canvasSize.width(), canvasSize.height());
    if (!pass.isValid())
        return false;

    const float radius = float(qBound(1.0, scene.blurStrengthPx, 64.0));
    const QSize referenceSize = scene.blurReferenceSize.isEmpty() ? canvasSize : scene.blurReferenceSize;
    const auto blurPass = [&](const GlTarget &in, GlTarget &dst, const QVector2D &texel,
                              bool mapRect) {
        dst.fbo->bind();
        gl->glViewport(0, 0, dst.width, dst.height);
        gl->glDisable(GL_BLEND);
        blur->bind();
        blur->setUniformValue("u_currentTexture", 0);
        blur->setUniformValue("u_radius", radius);
        blur->setUniformValue("u_texel", texel);
        blur->setUniformValue("u_srcRect", QVector4D(static_cast<float>(srcRect.x()),
                                                     static_cast<float>(srcRect.y()),
                                                     static_cast<float>(srcRect.width()),
                                                     static_cast<float>(srcRect.height())));
        blur->setUniformValue("u_useSrcRect", mapRect ? 1.f : 0.f);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, in.texture());
        // A pooled target can carry a different filter from its previous use.
        gl->glBindSampler(0, rt.blurSampler);
        bindQuad(rt, gl);
        gl->glBindSampler(0, 0);
        blur->release();
        dst.fbo->release();
    };

    clearCanvas(gl, out, Qt::black);
    blurPass(foreground, pass,
             QVector2D(float(srcRect.width() / referenceSize.width()), 0.f), true);
    blurPass(pass, out, QVector2D(0.f, float(1.0 / referenceSize.height())), false);
    rt.releaseTarget(std::move(pass));
    return true;
}

// Draws a premultiplied canvas texture over an existing target.
// Returns false if the required resources are unavailable.
bool drawPremultipliedTextureOver(GlRuntime &rt, QOpenGLExtraFunctions *gl, GlTarget &dest,
                                  GLuint texture)
{
    if (!rt.copyProgram || !dest.isValid() || texture == 0)
        return false;
    dest.fbo->bind();
    gl->glViewport(0, 0, dest.width, dest.height);
    gl->glEnable(GL_BLEND);
    gl->glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    rt.copyProgram->bind();
    rt.copyProgram->setUniformValue("u_currentTexture", 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    rt.copyProgram->release();
    gl->glDisable(GL_BLEND);
    dest.fbo->release();
    return true;
}


// Draws the whole scene into `canvas`. The caller owns the canvas, which is what
// lets the preview compose straight into a presentation target it then hands to
// the scene graph, while export composes into a pooled target it reads back.
// `lostVideo`, when given, is set if a video layer that had a decoded frame produced no
// target — an importer and the CPU fallback both refusing the same frame. The caller uses it
// to publish nothing rather than a canvas with that layer missing from it, which is a black
// flash on screen. Only video reports: a still or a vector that cannot be built fails the
// same way on every frame, and holding the preview for that would freeze it for good.
void composeOnGlThread(GlRuntime &rt, const GpuScene &scene, GlTarget &outCanvas, bool *lostVideo)
{
    auto *gl = rt.functions();
    if (!gl)
        return;

    const drift::gl::HistoryComposite historyPass(rt, scene.historyScope);
    const SceneShadowComposite shadowPass(rt, gl);
    const QSize canvasSize = scene.canvasSize;

    // Per-clip depth occlusion needs a depth buffer, and the canvas the caller owns has none — a
    // presentation-ring target is colour only. When some layer has opted in, the scene is composed
    // into a depth-attached target of the same size and copied onto the caller's canvas at the
    // end. That costs one extra full-canvas blit, and only for a scene that uses the feature;
    // everything else composes straight into the caller's canvas as it always has.
    bool wantsDepth = false;
    for (const GpuItem &item : scene.items) {
        wantsDepth = wantsDepth || item.layer.depthOcclude || item.from.depthOcclude
                     || item.to.depthOcclude || item.layer.reliefDepth > 0.f;
    }
    GlTarget depthScratch;
    if (wantsDepth) {
        depthScratch = rt.acquireTarget(canvasSize.width(), canvasSize.height(), /*wantDepth=*/true);
        if (depthScratch.isValid()) {
            depthScratch.fbo->bind();
            // Farthest, so the first depth-writing layer always passes GL_LESS. The mask has to be
            // open for this: glClear honours it, so clearing under a closed depth mask silently
            // does nothing and the target — which comes from a pool and may have been used for
            // this before — would keep the previous frame's depth and reject everything.
            gl->glDepthMask(GL_TRUE);
            gl->glClearDepthf(1.f);
            gl->glClear(GL_DEPTH_BUFFER_BIT);
            depthScratch.fbo->release();
        }
    }
    const auto releaseScratch = qScopeGuard([&] {
        if (depthScratch.isValid())
            rt.releaseTarget(std::move(depthScratch));
    });
    GlTarget &canvas = depthScratch.isValid() ? depthScratch : outCanvas;

    // Blur needs a transparent canvas while items blend, then the foreground as a texture for the
    // background. Every other background is cleared here as before.
    clearCanvas(gl, canvas, scene.backgroundBlur ? QColor(0, 0, 0, 0) : scene.backgroundColor);
    // The 3D view's floor goes down first, so the clips stand on it.
    if (scene.editorView)
        drift::gl::drawEditorLines(rt, gl, canvas, scene.editorViewProj, scene.editorLines, true);

    // Depth canvases of the occluders in this scene, by item index, for the layers above them
    // that sit inside their depth. Released once the scene is composed.
    std::map<int, GlTarget> depthCanvases;
    const auto releaseDepthCanvases = qScopeGuard([&] {
        for (auto &entry : depthCanvases)
            rt.releaseTarget(std::move(entry.second));
    });

    // The matte view replaces the whole frame with one layer's coverage, so everything else is skipped.
    int matteItem = -1;
    for (int i = 0; i < scene.items.size(); ++i) {
        const GpuItem &candidate = scene.items.at(i);
        if (!candidate.isTransition && !candidate.isAdjustment && candidate.layer.maskView == MaskViewMode::Matte
            && showsMaskView(candidate.layer)) {
            matteItem = i;
            break;
        }
    }

    // The canvas right after the blur's reference item, before anything above it is drawn. Taken at
    // the top of the next item's turn because an item's own drawing has many early exits.
    GlTarget blurForeground;
    const auto releaseBlurForeground = qScopeGuard([&] {
        if (blurForeground.isValid())
            rt.releaseTarget(std::move(blurForeground));
    });
    const auto takeBlurForeground = [&] {
        blurForeground = rt.acquireTarget(canvasSize.width(), canvasSize.height());
        if (blurForeground.isValid())
            blitTextureToTarget(rt, gl, canvas.texture(), blurForeground);
    };

    for (int itemIndex = 0; itemIndex < scene.items.size(); ++itemIndex) {
        const GpuItem &item = scene.items.at(itemIndex);
        if (scene.backgroundBlur && itemIndex == scene.blurReferenceItem + 1 && scene.blurReferenceItem >= 0)
            takeBlurForeground();
        if (matteItem >= 0 && itemIndex != matteItem)
            continue;
        if (item.isAdjustment) {
            if (item.layer.effects.isEmpty() || item.layer.opacity <= 0.001)
                continue;

            // Over a see-through background the canvas holds premultiplied colour the effects would
            // read as straight, and drawing the result over its own source would count the
            // content twice. Such canvases are unpremultiplied first and replaced afterwards;
            // opaque ones keep the plain copy and source-over, which is the same there.
            const bool seeThrough = replacesSeeThroughCanvas(scene, item.blend);
            GlTarget copy;
            if (seeThrough) {
                copy = unpremultipliedCopy(rt, gl, canvas);
                if (!copy.isValid())
                    continue;
            } else {
                copy = rt.acquireTarget(canvasSize.width(), canvasSize.height());
                if (!copy.isValid())
                    continue;
                if (!blitTextureToTarget(rt, gl, canvas.texture(), copy)) {
                    rt.releaseTarget(std::move(copy));
                    continue;
                }
            }

            GlTarget target = std::move(copy);
            const HistoryNeeds historyAsk = historyNeeds(item.layer);
            drift::gl::ClipHistory history(rt, gl, item.layer.historyScope, item.layer.historyKey,
                                           item.layer.clipTimeUs, item.layer.frameRate, target,
                                           historyAsk.sourceFrames, historyAsk.outputEffects);
            for (int effectIndex = 0; effectIndex < item.layer.effects.size(); ++effectIndex) {
                const drift::Effect &effect = item.layer.effects.at(effectIndex);
                if (!effect.enabled)
                    continue;
                const EffectPresetEntry *def = effectDefForId(effect.catalogId);
                if (!def)
                    continue;

                if (def->isFaceSwap) {
                    QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
                    const drift::FaceSwapParams swapParams =
                        drift::faceSwapParamsFromMap(params, def->gpu.packageDir);
                    GlTarget next = drawFaceSwapEffect(rt, gl, swapParams, item.layer.faceSlots, target);
                    if (!next.isValid())
                        continue;
                    rt.releaseTarget(std::move(target));
                    target = std::move(next);
                    continue;
                }

                if (!def->isGpu || !def->gpu.valid)
                    continue;

                QMap<QString, QVariant> params = resolvedEffectParameters(effect, *def);
                if (def->needsFace)
                    drift::applyFaceUniforms(&params, item.layer.faceSlots);

                // A standalone adjustment works on the whole canvas, which no single clip's depth
                // describes, so depth packages pass through here.
                PipelineAux aux;
                if (def->gpu.historyFrames > 0)
                    aux.history = history.sourceBinding();
                if (def->gpu.needsPrevOutput)
                    aux.prevOutput = history.previousOutput(effectIndex);
                const std::vector<const GlTarget *> sources{&target};
                GlTarget next = runPipeline(rt, gl, def->meta.id, def->gpu, sources, params,
                                            item.layer.clipTimeUs, 0.0, target.size(), &aux);
                if (!next.isValid())
                    continue;
                if (def->gpu.needsPrevOutput)
                    history.recordOutput(rt, gl, effectIndex, next);

                rt.releaseTarget(std::move(target));
                target = std::move(next);
            }

            if (seeThrough) {
                GlTarget coverage = rt.acquireTarget(canvasSize.width(), canvasSize.height());
                if (coverage.isValid()) {
                    coverage.fbo->bind();
                    gl->glViewport(0, 0, coverage.width, coverage.height);
                    gl->glClearColor(1.f, 1.f, 1.f, 1.f);
                    gl->glClear(GL_COLOR_BUFFER_BIT);
                    coverage.fbo->release();
                    drawLayerOnCanvas(rt, gl, canvas, coverage, item.layer, item.blend, canvasSize,
                                      nullptr, CanvasWrite::Erase);
                    rt.releaseTarget(std::move(coverage));
                    drawLayerOnCanvas(rt, gl, canvas, target, item.layer, item.blend, canvasSize,
                                      nullptr, CanvasWrite::Add);
                }
            } else {
                drawLayerOnCanvas(rt, gl, canvas, target, item.layer, item.blend, canvasSize);
            }
            rt.releaseTarget(std::move(target));
            continue;
        }

        if (!item.isTransition
            && (!item.layer.shaderAnims.isEmpty() || item.layer.motion || lensChangesFlatLayer(item.layer, canvasSize))
            && !scene.editorView
            && !item.layer.depthOcclude && !item.layer.emitDepthCanvas
            && !showsMaskView(item.layer) && itemIndex != matteItem) {
            GlTarget animated = renderIsolatedLayer(rt, gl, item.layer, canvasSize);
            if (!animated.isValid()) {
                if (lostVideo && item.layer.valid && item.layer.video.isValid())
                    *lostVideo = true;
                continue;
            }
            // The isolated render already applied this layer's opacity and camera. The occluder's
            // depth is laid out on the canvas, so it still cuts a blurred layer's full-canvas result.
            GpuLayer full;
            full.valid = true;
            full.rect = QRectF(0, 0, canvasSize.width(), canvasSize.height());
            OcclusionDraw occlusion;
            if (const auto it = depthCanvases.find(item.layer.occluderItem);
                item.layer.motion && it != depthCanvases.end() && it->second.isValid()) {
                occlusion = {it->second.texture(), item.layer.occludeDepth, item.layer.occludeSoftness,
                             item.layer.occludeCutout};
            }
            drawLayerOnCanvas(rt, gl, canvas, animated, full, item.blend, canvasSize,
                              occlusion.texture ? &occlusion : nullptr);
            rt.releaseTarget(std::move(animated));
            continue;
        }

        if (!item.isTransition) {
            GlTarget modelDepth;
            QPoint pad;
            GlTarget layerTarget = buildLayerTarget(rt, gl, item.layer, canvasSize, &modelDepth, &pad);
            const auto releaseModelDepth = qScopeGuard([&] {
                if (modelDepth.isValid())
                    rt.releaseTarget(std::move(modelDepth));
            });
            if (!layerTarget.isValid()) {
                if (lostVideo && item.layer.valid && item.layer.video.isValid())
                    *lostVideo = true;
                continue;
            }
            const GpuLayer drawn = pad.isNull() ? item.layer : withContentPad(item.layer, layerTarget, pad);
            OcclusionDraw occlusion;
            if (const auto it = depthCanvases.find(item.layer.occluderItem);
                it != depthCanvases.end() && it->second.isValid()) {
                occlusion = {it->second.texture(), item.layer.occludeDepth,
                             item.layer.occludeSoftness, item.layer.occludeCutout};
            }
            if (itemIndex == matteItem) {
                canvas.fbo->bind();
                gl->glClearColor(0.f, 0.f, 0.f, 1.f);
                gl->glClear(GL_COLOR_BUFFER_BIT);
                canvas.fbo->release();
                drawLayerOnCanvas(rt, gl, canvas, layerTarget, drawn, drift::BlendMode::Normal, canvasSize,
                                  nullptr, CanvasWrite::Over, 0u, ViewPass::Matte);
                rt.releaseTarget(std::move(layerTarget));
                continue;
            }
            const bool overlay = showsMaskView(item.layer) && item.layer.maskView == MaskViewMode::Overlay;
            GlTarget overlayMask;
            drawLayerOnCanvas(rt, gl, canvas, layerTarget, drawn, item.blend, canvasSize,
                              occlusion.texture ? &occlusion : nullptr, CanvasWrite::Over,
                              modelDepth.isValid() ? modelDepth.texture() : 0u, ViewPass::None,
                              overlay ? &overlayMask : nullptr);
            if (overlay) {
                drawLayerOnCanvas(rt, gl, canvas, layerTarget, drawn, drift::BlendMode::Normal, canvasSize,
                                  nullptr, CanvasWrite::Over, 0u, ViewPass::Removed, &overlayMask);
                if (overlayMask.isValid())
                    rt.releaseTarget(std::move(overlayMask));
            }
            rt.releaseTarget(std::move(layerTarget));
            if (item.layer.emitDepthCanvas)
                depthCanvases[itemIndex] = depthCanvasTarget(rt, gl, item.layer, canvasSize);
            continue;
        }

        const bool readsMask =
            item.transitionGpu && item.transitionGpu->valid && item.transitionGpu->needsMask;
        GlTarget fromMask;
        GlTarget fromTarget =
            renderIsolatedLayer(rt, gl, item.from, canvasSize, readsMask ? &fromMask : nullptr);
        GlTarget toTarget = renderIsolatedLayer(rt, gl, item.to, canvasSize);
        if (!fromTarget.isValid() || !toTarget.isValid()) {
            rt.releaseTarget(std::move(fromTarget));
            rt.releaseTarget(std::move(toTarget));
            if (fromMask.isValid())
                rt.releaseTarget(std::move(fromMask));
            continue;
        }

        GlTarget mixed;
        if (item.transitionGpu && item.transitionGpu->valid) {
            const std::vector<const GlTarget *> sources{&fromTarget, &toTarget};
            PipelineAux aux;
            aux.clipMask = fromMask.isValid() ? fromMask.texture() : 0u;
            aux.frameRate = item.from.frameRate;
            mixed = runPipeline(rt, gl, item.transitionKey, *item.transitionGpu, sources,
                                item.transitionParams, item.transitionTimeUs, item.progress, canvasSize,
                                &aux);
        }
        if (fromMask.isValid())
            rt.releaseTarget(std::move(fromMask));

        if (mixed.isValid()) {
            // The mixed result already carries both sides' transforms and alpha.
            GpuLayer full;
            full.valid = true;
            full.rect = QRectF(0, 0, canvasSize.width(), canvasSize.height());
            drawLayerOnCanvas(rt, gl, canvas, mixed, full, drift::BlendMode::Normal, canvasSize);
            rt.releaseTarget(std::move(mixed));
        } else {
            // Grace mode: a plain crossfade, still on the GPU.
            const double p = qBound(0.0, item.progress, 1.0);
            GpuLayer a;
            a.valid = true;
            a.rect = QRectF(0, 0, canvasSize.width(), canvasSize.height());
            a.opacity = 1.0 - p;
            drawLayerOnCanvas(rt, gl, canvas, fromTarget, a, drift::BlendMode::Normal, canvasSize);
            GpuLayer b = a;
            b.opacity = p;
            drawLayerOnCanvas(rt, gl, canvas, toTarget, b, drift::BlendMode::Normal, canvasSize);
        }

        rt.releaseTarget(std::move(fromTarget));
        rt.releaseTarget(std::move(toTarget));
    }

    // The rest of the 3D view's guides sit on top: the stage, the camera and the selection.
    if (scene.editorView)
        drift::gl::drawEditorLines(rt, gl, canvas, scene.editorViewProj, scene.editorLines, false);

    // Hand the depth-sorted composite back on the canvas the caller is waiting for. Doing this
    // before the background keeps the foreground intact if generating or blending it fails.
    if (depthScratch.isValid() && !blitTextureToTarget(rt, gl, depthScratch.texture(), outCanvas))
        return;

    if (scene.backgroundBlur) {
        // The reference item was the last one drawn: the whole composite is what it left.
        const GlTarget &reference = blurForeground.isValid() ? blurForeground : outCanvas;
        GlTarget background = rt.acquireTarget(canvasSize.width(), canvasSize.height());
        bool filled = background.isValid();
        if (filled && scene.blurReferenceItem >= 0) {
            filled = drawBlurBackground(rt, gl, background, scene, reference);
        } else if (filled) {
            // No video or image to blur: the black fill the old path drew without a source.
            clearCanvas(gl, background, Qt::black);
        }
        if (filled && drawPremultipliedTextureOver(rt, gl, background, outCanvas.texture()))
            blitTextureToTarget(rt, gl, background.texture(), outCanvas);
        rt.releaseTarget(std::move(background));
    }
}

} // namespace

namespace GpuCompositor {

static_assert(GlRuntime::kPresentRingSize >= kMaxPreviewComposites + 1 && GlRuntime::kPresentStreams == 2,
              "the presentation ring must hold every in-flight composite plus the one the "
              "scene graph is still sampling");

bool isAvailable()
{
    return runtime().available();
}

int maxCanvasDimension()
{
    static int cached = -1;
    if (cached < 0) {
        GLint v = 0;
        GlRuntime &rt = runtime();
        if (rt.exec([&] { rt.functions()->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v); }))
            cached = int(v);
        else
            return 0;
    }
    return cached;
}

QSizeF drawnSize(const GpuLayer &layer, const QSize &canvas)
{
    return drawnLayerSize(layer, canvas, true);
}

drift::gl::GlStatusInfo status()
{
    return GlRuntime::lastStatus();
}

QString previewUploadPathId()
{
    switch (GlRuntime::lastPreviewUploadPath()) {
    case GlRuntime::PreviewUploadPath::CudaInterop:
        return QStringLiteral("cuda-interop");
    case GlRuntime::PreviewUploadPath::VaapiDmaBuf:
        return QStringLiteral("vaapi-dmabuf");
    case GlRuntime::PreviewUploadPath::MediaCodecImage:
        return QStringLiteral("mediacodec-image");
    case GlRuntime::PreviewUploadPath::D3d11Interop:
        return QStringLiteral("d3d11-interop");
    case GlRuntime::PreviewUploadPath::CpuRoundTrip:
        return QStringLiteral("cpu-roundtrip");
    case GlRuntime::PreviewUploadPath::None:
        break;
    }
    return QStringLiteral("none");
}

QString zeroCopyDeclineReason()
{
    return GlRuntime::lastZeroCopyDeclineReason();
}

namespace {

bool computePreviewGpuIsLimited(const drift::gl::GlStatusInfo &info)
{
    if (drift::gl::isLimitedPreviewRenderer(info.renderer))
        return true;
    if (drift::gpu::isLimitedPreviewGpu(drift::gpu::renderPciId(info.vendor)))
        return true;
    const QList<drift::gpu::Adapter> gpus = drift::gpu::enumerateAdapters();
    return gpus.size() == 1 && drift::gpu::isLimitedPreviewGpu(gpus.first().pci());
}

} // namespace

bool previewGpuIsLimited()
{
    // CompositorService::maxInFlight() asks on every dispatch, and the uncached
    // answer takes two mutexes and copies the adapter list. Latch it as soon as GL
    // has a renderer string — that answer cannot change under a live context. Until
    // then the PCI fallback answers and stays uncached, so the renderer string can
    // still correct a guess made before the context came up.
    static QMutex mutex;
    static bool latched = false;
    static bool latchedValue = false;
    {
        QMutexLocker lock(&mutex);
        if (latched)
            return latchedValue;
    }

    const drift::gl::GlStatusInfo info = status();
    const bool limited = computePreviewGpuIsLimited(info);
    if (!info.renderer.isEmpty()) {
        QMutexLocker lock(&mutex);
        latched = true;
        latchedValue = limited;
    }
    return limited;
}

QImage render(const GpuScene &scene)
{
    if (scene.canvasSize.isEmpty())
        return {};

    GlRuntime &rt = runtime();
    QImage result;

    // All GL work happens on the runtime's own thread, with the context current.
    rt.exec([&] {
        GlTarget canvas = rt.acquireTarget(scene.canvasSize.width(), scene.canvasSize.height());
        if (!canvas.isValid())
            return;

        composeOnGlThread(rt, scene, canvas);

        // The canvas holds premultiplied alpha; toImage() labels it as such and
        // the conversion un-premultiplies back to straight RGBA.
        result = rt.readTarget(canvas);
        rt.releaseTarget(std::move(canvas));
    });
    return result;
}

GpuFrameTexture renderToTexture(const GpuScene &scene)
{
    GpuFrameTexture out;
    if (scene.canvasSize.isEmpty())
        return out;

    GlRuntime &rt = runtime();

    // Handing over a texture *name* only works while both contexts are in one share
    // group. Without one — Qt Quick on another graphics API, or an Android driver that
    // refused sharing — the preview would be black rather than merely slow, so read back.
    if (!rt.sharesWithGuiContext()) {
        rt.exec([&] {
            GlTarget canvas = rt.acquireTarget(scene.canvasSize.width(), scene.canvasSize.height());
            if (!canvas.isValid())
                return;

            composeOnGlThread(rt, scene, canvas);

            // Straight out of the FBO, premultiplied, which is exactly what the scene
            // graph uploads: render()'s un-premultiply to RGBA8888 and PreviewItem's
            // convert back would both be pure waste on this path.
            out.image = canvas.fbo->toImage(false);
            out.size = out.image.size();
            if (scene.scopeReadbackWidth > 0)
                out.scopeImage = out.image.scaledToWidth(scene.scopeReadbackWidth, Qt::FastTransformation);
            rt.releaseTarget(std::move(canvas));
        });
        return out;
    }

    rt.exec([&] {
        GlTarget &canvas = rt.acquirePresentTarget(scene.previewStream, scene.canvasSize.width(), scene.canvasSize.height());
        if (!canvas.isValid())
            return;

        bool lostVideo = false;
        rt.cacheVideoSources = scene.cacheVideoSources;
        composeOnGlThread(rt, scene, canvas, &lostVideo);
        rt.cacheVideoSources = false;
        // Publishing a canvas a video layer dropped out of shows the viewer a black frame for
        // one tick. Publishing nothing leaves the last good frame up instead, and the next
        // composite is already on its way — a repeat reads as a dropped frame, not a flash.
        if (lostVideo)
            return;

        if (scene.scopeReadbackWidth > 0) {
            const int w = scene.scopeReadbackWidth;
            const int h = qMax(1, qRound(double(w) * canvas.height / canvas.width));
            GlTarget scope = rt.acquireTarget(w, h);
            if (blitTextureToTarget(rt, rt.functions(), canvas.texture(), scope))
                out.scopeImage = rt.readTarget(scope);
            rt.releaseTarget(std::move(scope));
        }

        // Insert a present fence without waiting: Qt Quick samples on the next
        // vsync. acquirePresentTarget waits this fence before reusing the slot.
        rt.markPresentReady(canvas);

        out.textureId = canvas.texture();
        out.size = canvas.size();
    });
    return out;
}

static_assert(kExportNv12Slots == GlRuntime::kExportNv12Slots);

bool beginExportNv12(const GpuScene &scene, int outW, int outH, int slot, bool forCuda)
{
    if (scene.canvasSize.isEmpty() || outW < 2 || outH < 2 || (outW % 2) || (outH % 2)
        || slot < 0 || slot >= kExportNv12Slots)
        return false;

    GlRuntime &rt = runtime();
    bool ok = false;
    rt.exec([&] {
        GlTarget canvas = rt.acquireTarget(scene.canvasSize.width(), scene.canvasSize.height());
        if (!canvas.isValid())
            return;

        composeOnGlThread(rt, scene, canvas);
        ok = rt.packCanvasToNv12Slot(canvas, outW, outH, slot, !forCuda);
        rt.releaseTarget(std::move(canvas));
    });
    return ok;
}

bool finishExportNv12(int slot, uint8_t *y, int yStride, uint8_t *uv, int uvStride, int width,
                      int height)
{
    if (!y || !uv || slot < 0 || slot >= kExportNv12Slots)
        return false;

    GlRuntime &rt = runtime();
    bool ok = false;
    rt.exec([&] { ok = rt.mapNv12Slot(slot, y, yStride, uv, uvStride, width, height); });
    return ok;
}

bool finishExportNv12ToCuda(int slot, AVFrame *dst)
{
    if (!dst || slot < 0 || slot >= kExportNv12Slots)
        return false;

    GlRuntime &rt = runtime();
    bool ok = false;
    rt.exec([&] { ok = rt.copyNv12SlotToCuda(slot, dst); });
    return ok;
}

} // namespace GpuCompositor
