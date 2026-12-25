#include <atomic>
#include "engine/gpu/GlRuntime.h"
#include "engine/EngineTuning.h"
#include "engine/gpu/effects/FrameHistory.h"
#include "engine/gpu/effects/LookupTextures.h"
#include "engine/color/CubeLut.h"

#include "engine/decode/readers/ClipReader.h"
#include "engine/face/tracking/Face111.h"
#include "engine/ml/vision/depth/DepthSidecar.h"
#include "engine/packages/procedurals/ProceduralIncludes.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/render3d/models/GlModelRenderer.h"
#include "engine/render3d/splats/GlSplatRenderer.h"
#include "engine/render3d/procedural/GlProceduralRenderer.h"
#include "engine/gpu/device/GpuDevice.h"
#include "engine/decode/SwsColorRange.h"
#include "engine/decode/hw/VaapiZeroCopy.h"
#if defined(Q_OS_WIN)
#include "engine/decode/hw/D3d11GlInterop.h"
#endif
#ifdef DRIFT_WITH_SKIA
#include "engine/render2d/skia/SkiaRuntime.h"
#endif

#include <QColor>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFloat16>
#include <QMatrix3x3>
#include <QMutex>
#include <QMutexLocker>
#include <QOffscreenSurface>
#include <QFileInfo>
#include <QOpenGLContext>
#include <QRegularExpression>
#include <QSet>
#include <QScopeGuard>
#include <QSettings>
#include <QSurfaceFormat>
#include <QVector2D>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif !defined(Q_OS_MACOS)
#include <dlfcn.h>
#endif

// VAAPI dma-buf import. Android is GLES on a MediaCodec decoder that never produces a VAAPI
// surface, so it is excluded along with the two platforms that have no libva at all.
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS) && !defined(Q_OS_ANDROID)
#define DRIFT_VAAPI_IMPORT 1
#include <unistd.h>
#endif

// MediaCodec zero-copy import: a gralloc buffer bound as a GL external texture. Android only,
// and the mirror image of the VAAPI path above — same EGLImage mechanism, different source.
#if defined(Q_OS_ANDROID)
#define DRIFT_ANDROID_AHB_IMPORT 1
#include <android/hardware_buffer.h>
#include "engine/decode/hw/MediaCodecImagePool.h"
#endif

// GL_TEXTURE_EXTERNAL_OES and the EGL enums the AHardwareBuffer import needs. Qt for Android
// builds against the GLES2 headers, which carry neither.
#ifndef GL_TEXTURE_EXTERNAL_OES
#define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif
#ifndef EGL_NATIVE_BUFFER_ANDROID
#define EGL_NATIVE_BUFFER_ANDROID 0x3140
#endif
#ifndef EGL_IMAGE_PRESERVED_KHR
#define EGL_IMAGE_PRESERVED_KHR 0x30D2
#endif

// Qt for Android is built against the GLES 2.0 headers so it can still run on ES2-only devices, and
// qopengl.h includes <GLES2/gl2.h> accordingly. The ES 3.0 *functions* this file uses still resolve,
// because QOpenGLExtraFunctions looks them up at runtime — but the ES 3.0 *enum constants* are
// simply absent from the ES2 header, so they are supplied here.
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_RED
#define GL_RED 0x1903
#endif
#ifndef GL_RG
#define GL_RG 0x8227
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#endif
#ifndef GL_RG8
#define GL_RG8 0x822B
#endif
#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#endif
#ifndef GL_SYNC_FLUSH_COMMANDS_BIT
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#endif
#ifndef GL_ALREADY_SIGNALED
#define GL_ALREADY_SIGNALED 0x911A
#endif
#ifndef GL_TIMEOUT_EXPIRED
#define GL_TIMEOUT_EXPIRED 0x911B
#endif
#ifndef GL_CONDITION_SATISFIED
#define GL_CONDITION_SATISFIED 0x911C
#endif
#ifndef GL_WAIT_FAILED
#define GL_WAIT_FAILED 0x911D
#endif
#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#endif
#ifndef GL_PIXEL_UNPACK_BUFFER
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_MAP_WRITE_BIT
#define GL_MAP_WRITE_BIT 0x0002
#endif
#ifndef GL_MAP_INVALIDATE_BUFFER_BIT
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#endif
#ifndef GL_PIXEL_PACK_BUFFER
#define GL_PIXEL_PACK_BUFFER 0x88EB
#endif
#ifndef GL_STREAM_READ
#define GL_STREAM_READ 0x88E1
#endif
#ifndef GL_MAP_READ_BIT
#define GL_MAP_READ_BIT 0x0001
#endif
#ifndef GL_PACK_ROW_LENGTH
#define GL_PACK_ROW_LENGTH 0x0D02
#endif
#ifndef GL_PACK_ALIGNMENT
#define GL_PACK_ALIGNMENT 0x0D05
#endif
#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_TIMEOUT_IGNORED
#define GL_TIMEOUT_IGNORED 0xFFFFFFFFFFFFFFFFull
#endif
#ifndef GL_ALREADY_SIGNALED
#define GL_ALREADY_SIGNALED 0x911A
#endif
#ifndef GL_CONDITION_SATISFIED
#define GL_CONDITION_SATISFIED 0x911C
#endif
#ifndef GL_WAIT_FAILED
#define GL_WAIT_FAILED 0x911D
#endif

namespace drift {

VaapiZeroCopyMode vaapiZeroCopyMode()
{
    // Env is read live so tests can qputenv after other imports have already
    // resolved the settings half. QSettings is what must not run per frame.
    if (qEnvironmentVariableIsSet("DRIFT_VAAPI_ZEROCOPY")) {
        return qgetenv("DRIFT_VAAPI_ZEROCOPY") != "0" ? VaapiZeroCopyMode::On
                                                      : VaapiZeroCopyMode::Off;
    }
    static VaapiZeroCopyMode mode = VaapiZeroCopyMode::Auto;
    static std::once_flag once;
    std::call_once(once, [] {
        const QSettings settings;
        const QString key = QStringLiteral("preview/vaapiZeroCopy");
        // Absent is Auto, not false: the setting having never been touched is what tells the
        // import it may decide for itself, and a stored false must still mean off.
        if (settings.contains(key)) {
            mode = settings.value(key).toBool() ? VaapiZeroCopyMode::On : VaapiZeroCopyMode::Off;
        }
    });
    return mode;
}

bool d3d11ZeroCopyEnabled()
{
    if (qEnvironmentVariableIsSet("DRIFT_D3D11_ZEROCOPY"))
        return qgetenv("DRIFT_D3D11_ZEROCOPY") != "0";
    static bool enabled = true;
    static std::once_flag once;
    std::call_once(once, [] {
        enabled = QSettings().value(QStringLiteral("preview/d3d11ZeroCopy"), true).toBool();
    });
    return enabled;
}

void applyVaapiZeroCopyXcbEgl()
{
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS) && !defined(Q_OS_ANDROID)
    // Only on an explicit request. Auto must not rewrite QT_XCB_GL_INTEGRATION for every X11
    // user on first launch — that changes how the whole window is rendered, far past the
    // preview, and there is no way to fall back from it once the app is up.
    if (vaapiZeroCopyMode() != VaapiZeroCopyMode::On)
        return;
    if (!qEnvironmentVariableIsEmpty("QT_XCB_GL_INTEGRATION"))
        return;
    qputenv("QT_XCB_GL_INTEGRATION", "xcb_egl");
#endif
}

} // namespace drift

namespace drift::gl {

namespace {

// Every shader in the project is written as `#version 330 core`. Android has no desktop GL, so the
// version line is swapped for `#version 300 es` and the default precision qualifiers ES requires
// are prepended. Done at the compile sites so package .frag files stay shared with desktop.
// `extensions` is a newline-separated block of #extension directives, or nullptr. GLSL requires
// them to precede every non-preprocessor token, and `precision` is one — so they cannot simply be
// written at the top of the shader body, which is where they would naturally go. They have to be
// injected between the version line and the precision block, which is why this is a parameter
// rather than something the caller can do for itself.
//
// `prelude` is GLSL spliced in after the precision block and before the body: declarations the
// engine provides to a package, such as the depth helpers.
QByteArray translateShaderSource(QByteArray body, bool fragment, const char *extensions = nullptr,
                                 const char *prelude = nullptr)
{
    if (body.startsWith("#version")) {
        const qsizetype newline = body.indexOf('\n');
        body = (newline < 0) ? QByteArray() : body.mid(newline + 1);
    }
    if (prelude)
        body.prepend(prelude);

    const QOpenGLContext *current = QOpenGLContext::currentContext();
    if (!current || !current->isOpenGLES()) {
        QByteArray out("#version 330 core\n");
        if (extensions)
            out += extensions;
        return out + body;
    }

    QByteArray preamble("#version 300 es\n");
    if (extensions)
        preamble += extensions;
    preamble += "precision highp float;\n";
    preamble += "precision highp int;\n";
    if (fragment) {
        preamble += "precision highp sampler2D;\n";
        if (extensions)
            preamble += "precision mediump samplerExternalOES;\n";
    }
    return preamble + body;
}

QByteArray translateShader(const char *source, bool fragment, const char *extensions = nullptr)
{
    return translateShaderSource(QByteArray(source), fragment, extensions);
}

QByteArray translateShader(const QString &source, bool fragment, const char *prelude = nullptr)
{
    return translateShaderSource(source.toUtf8(), fragment, nullptr, prelude);
}

// Compiled into every pass of a "requires": "depth" package. Texture coordinates follow the
// effect chain's own convention: (0, 0) is the top-left of the frame.
constexpr const char *kDepthPrelude = R"(
uniform sampler2D u_depthTexture;
uniform vec2 u_depthResolution;
uniform float u_hasDepth;

// Normalised depth at uv: 0 is the farthest thing in the clip, 1 the nearest. 0 everywhere when
// the clip has no depth map, so effects should test u_hasDepth before trusting it.
float driftDepth(vec2 uv)
{
    return u_hasDepth > 0.5 ? texture(u_depthTexture, uv).r : 0.0;
}

// driftDepth snapped to the edges of `guide` (normally u_currentTexture). The map is estimated at
// a fraction of the frame's resolution and its edges are soft; a 3x3 joint-bilateral filter in
// depth texels weights each tap by how alike its colour is to this pixel's, so depth steps land
// on colour edges instead of haloing past them.
float driftDepthGuided(vec2 uv, sampler2D guide)
{
    if (u_hasDepth < 0.5)
        return 0.0;
    vec2 texel = 1.0 / u_depthResolution;
    vec3 centre = texture(guide, uv).rgb;
    float sum = 0.0;
    float weights = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 at = uv + vec2(float(x), float(y)) * texel;
            vec3 d = texture(guide, at).rgb - centre;
            float w = exp(-dot(d, d) * 40.0);
            sum += texture(u_depthTexture, at).r * w;
            weights += w;
        }
    }
    return sum / max(weights, 1e-4);
}

// Surface normal from the depth map, in the frame's uv space (x right, y down) with z towards
// the viewer. `strength` is how far depth runs per frame width: larger reads as deeper relief.
vec3 driftNormal(vec2 uv, float strength)
{
    if (u_hasDepth < 0.5)
        return vec3(0.0, 0.0, 1.0);
    vec2 t = 1.0 / u_depthResolution;
    float tl = texture(u_depthTexture, uv + vec2(-t.x, -t.y)).r;
    float tc = texture(u_depthTexture, uv + vec2(0.0, -t.y)).r;
    float tr = texture(u_depthTexture, uv + vec2(t.x, -t.y)).r;
    float ml = texture(u_depthTexture, uv + vec2(-t.x, 0.0)).r;
    float mr = texture(u_depthTexture, uv + vec2(t.x, 0.0)).r;
    float bl = texture(u_depthTexture, uv + vec2(-t.x, t.y)).r;
    float bc = texture(u_depthTexture, uv + vec2(0.0, t.y)).r;
    float br = texture(u_depthTexture, uv + vec2(t.x, t.y)).r;
    // Sobel, per texel, then per frame width so the result does not depend on map resolution.
    float gx = ((tr + 2.0 * mr + br) - (tl + 2.0 * ml + bl)) / 8.0 * u_depthResolution.x;
    float gy = ((bl + 2.0 * bc + br) - (tl + 2.0 * tc + tr)) / 8.0 * u_depthResolution.x;
    // Nearer is larger, so a surface rising towards the viewer to the right faces left.
    return normalize(vec3(-gx * strength, -gy * strength, 1.0));
}

// 16-bit depth through the 8-bit channels of an intermediate buffer, for multi-pass packages.
vec2 packDepth(float d)
{
    float v = floor(clamp(d, 0.0, 1.0) * 65535.0 + 0.5);
    float high = floor(v / 256.0);
    return vec2(high, v - high * 256.0) / 255.0;
}

float unpackDepth(vec2 rg)
{
    vec2 bytes = floor(rg * 255.0 + 0.5);
    return (bytes.x * 256.0 + bytes.y) / 65535.0;
}
)";

// Compiled into every pass of a "requires": "mask" package. Same uv convention as the source.
constexpr const char *kMaskPrelude = R"(
uniform sampler2D u_clipMask;
uniform float u_hasClipMask;

// How much of the clip's mask stack covers uv: 1 inside, 0 outside, with feather, invert and the
// add/subtract/intersect ops already applied. 0 everywhere when the clip has no mask, so effects
// should test u_hasClipMask before trusting it.
float driftMask(vec2 uv)
{
    return u_hasClipMask > 0.5 ? texture(u_clipMask, uv).r : 0.0;
}
)";

// Compiled into every pass of a "requires": "glyphIndex" package. On a text clip u_glyphIndex is
// Skia's raster of the same layer where every glyph is filled with its own code, so the helpers
// recover glyph, word and line ordinals; elsewhere u_glyphCounts.w is 0 and they fall back to a
// left-to-right order over uv.x, so an effect still does something sensible on any clip.
constexpr const char *kGlyphPrelude = R"(
uniform sampler2D u_glyphIndex;
uniform vec4 u_glyphCounts; // glyphs, words, lines, 1 when the map is bound

vec4 driftGlyphCode(vec2 uv)
{
    if (u_glyphCounts.w < 0.5)
        return vec4(0.0);
    // The map is 8-bit and premultiplied. A rotated or scaled edge bilinear-filters that down to a
    // couple of levels, and dividing those back out lands in the next glyph's code. The opaque
    // interior, a pixel away, still holds the code exactly, and the gaps between letters are wider
    // than this neighbourhood.
    ivec2 size = textureSize(u_glyphIndex, 0);
    ivec2 p = ivec2(clamp(uv, 0.0, 0.9999) * vec2(size));
    vec4 best = texelFetch(u_glyphIndex, clamp(p, ivec2(0), size - 1), 0);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            vec4 c = texelFetch(u_glyphIndex, clamp(p + ivec2(dx, dy), ivec2(0), size - 1), 0);
            if (c.a > best.a)
                best = c;
        }
    }
    return best.a > 0.02 ? vec4(best.rgb / best.a, best.a) : vec4(0.0);
}

// 0-based glyph ordinal at uv in reading order, -1 where no glyph is drawn.
float driftGlyphId(vec2 uv)
{
    vec4 c = driftGlyphCode(uv);
    return c.a > 0.0 ? floor(c.r * u_glyphCounts.x + 0.5) - 1.0 : -1.0;
}

float driftWordId(vec2 uv)
{
    vec4 c = driftGlyphCode(uv);
    return c.a > 0.0 ? floor(c.g * u_glyphCounts.y + 0.5) - 1.0 : -1.0;
}

float driftLineId(vec2 uv)
{
    vec4 c = driftGlyphCode(uv);
    return c.a > 0.0 ? floor(c.b * u_glyphCounts.z + 0.5) - 1.0 : -1.0;
}

// The glyph's place in reading order, 0 for the first and 1 for the last. Without a map, uv.x.
float driftGlyphOrder(vec2 uv)
{
    if (u_glyphCounts.w < 0.5)
        return clamp(uv.x, 0.0, 1.0);
    float id = driftGlyphId(uv);
    return id < 0.0 ? clamp(uv.x, 0.0, 1.0) : id / max(u_glyphCounts.x - 1.0, 1.0);
}

// A per-glyph number to hash for jitter. Without a map, the 16-column cell the pixel is in.
float driftGlyphSeed(vec2 uv)
{
    if (u_glyphCounts.w < 0.5)
        return floor(uv.x * 16.0);
    float id = driftGlyphId(uv);
    return id < 0.0 ? floor(uv.x * 16.0) + 97.0 : id;
}
)";

// Compiled into every pass of a "history" package. Same uv convention as the source.
constexpr const char *kHistoryPrelude = R"(
uniform sampler2D u_historyTexture;
uniform vec4 u_historyGrid;   // columns, ring slots, frames recorded, slot of the previous frame
uniform vec2 u_historyAtlas;  // atlas size in px
uniform vec2 u_historyTile;   // one frame's tile in px

// How many past frames are recorded for this clip so far; 0 on the first frame and after a seek.
float historyCount()
{
    return u_historyGrid.z;
}

// The clip's source frame `age` project frames ago (1 = the previous frame) at uv. An age beyond
// what is recorded reads the oldest recorded frame, and with nothing recorded the engine binds the
// effect's own input here, so this is the current frame until the history fills.
vec4 historyFrame(float age, vec2 uv)
{
    int n = max(int(u_historyGrid.z + 0.5), 1);
    int slots = int(u_historyGrid.y + 0.5);
    int columns = int(u_historyGrid.x + 0.5);
    int back = clamp(int(floor(age + 0.5)), 1, n);
    int slot = (int(u_historyGrid.w + 0.5) + 1 - back + slots) % slots;
    vec2 cell = vec2(float(slot % columns), float(slot / columns));
    vec2 px = cell * u_historyTile + clamp(uv * u_historyTile, vec2(0.5), u_historyTile - 0.5);
    return texture(u_historyTexture, px / u_historyAtlas);
}
)";

// Compiled into every pass of a "future" package.
constexpr const char *kFuturePrelude = R"(
uniform sampler2D u_futureTexture1;
uniform sampler2D u_futureTexture2;
uniform float u_futureCount;

// How many source frames after the current one are available; 0 at the end of the clip and while scrubbing.
float futureCount()
{
    return u_futureCount;
}

// The clip's source frame `ahead` project frames later (1 = the next frame) at uv, rounded and clamped to
// what is available. With none available the engine binds the effect's own input, so this is the current
// frame.
vec4 futureFrame(float ahead, vec2 uv)
{
    int n = max(int(u_futureCount + 0.5), 1);
    int k = clamp(int(floor(ahead + 0.5)), 1, n);
    return k == 1 ? texture(u_futureTexture1, uv) : texture(u_futureTexture2, uv);
}
)";

// Compiled into every pass of a "historyUnits": "source" package. The past and future frames share the
// history atlas: historyFrame() reads the past slots as for the ring, and futureFrame() the slots after them.
constexpr const char *kSourceUnitsPrelude = R"(
uniform float u_sourceFps;
uniform float u_sourcePhase;
uniform float u_sourceStep;
uniform float u_projectFps;

// The media's frame rate, the project's, how far between the source frame shown and the next one (in
// playback order) this frame falls (0 to 1), and how many source frames one project frame advances
// (the media rate over the project rate, times the clip's speed).
float sourceFrameRate() { return u_sourceFps; }
float projectFrameRate() { return u_projectFps; }
float sourcePhase() { return u_sourcePhase; }
float sourceStep() { return u_sourceStep; }
)";

constexpr const char *kSourceFuturePrelude = R"(
uniform float u_futureCount;
uniform float u_futureSlot;

// How many source frames after the shown one are available; 0 at the clip's end and while scrubbing.
float futureCount()
{
    return u_futureCount;
}

// The media's frame `ahead` source frames after the one shown (1 = the next), rounded and clamped to
// what is available. With none available this is the effect's own input.
vec4 futureFrame(float ahead, vec2 uv)
{
    int n = max(int(u_futureCount + 0.5), 1);
    int slots = int(u_historyGrid.y + 0.5);
    int columns = int(u_historyGrid.x + 0.5);
    int slot = min(int(u_futureSlot + 0.5) + clamp(int(floor(ahead + 0.5)), 1, n) - 1, slots - 1);
    vec2 cell = vec2(float(slot % columns), float(slot / columns));
    vec2 px = cell * u_historyTile + clamp(uv * u_historyTile, vec2(0.5), u_historyTile - 0.5);
    return texture(u_historyTexture, px / u_historyAtlas);
}
)";

constexpr const char *kPrevOutputPrelude = R"(
uniform sampler2D u_prevOutput;
)";

// Compiled into every pass of a package that declares a half-float buffer. u_floatBuffers is 0 when the
// context could not allocate them and the buffers are RGBA8, so a shader writes and reads its signed
// vec2 through packFlow / unpackFlow and works either way. The value must lie within [-0.5, 0.5]; the
// RGBA8 form keeps it to 16 bits per component in the red/green and blue/alpha channel pairs.
constexpr const char *kFloatBufferPrelude = R"(
uniform float u_floatBuffers;

vec2 packFlowComponent(float v)
{
    float e = floor(clamp(v + 0.5, 0.0, 1.0) * 65535.0 + 0.5);
    float hi = floor(e / 256.0);
    return vec2(hi, e - hi * 256.0) / 255.0;
}

float unpackFlowComponent(vec2 b)
{
    return (floor(b.x * 255.0 + 0.5) * 256.0 + floor(b.y * 255.0 + 0.5)) / 65535.0 - 0.5;
}

vec4 packFlow(vec2 v)
{
    return u_floatBuffers > 0.5 ? vec4(v, 0.0, 1.0)
                                : vec4(packFlowComponent(v.x), packFlowComponent(v.y));
}

vec2 unpackFlow(vec4 b)
{
    return u_floatBuffers > 0.5 ? b.rg : vec2(unpackFlowComponent(b.rg), unpackFlowComponent(b.ba));
}
)";

// The engine declarations a package's passes are compiled with.
QByteArray packagePrelude(const drift::GpuEffectDefinition &gpu)
{
    QByteArray out;
    if (gpu.historyFrames > 0)
        out += kHistoryPrelude;
    if (gpu.futureFrames > 0)
        out += gpu.sourceUnits ? kSourceFuturePrelude : kFuturePrelude;
    if (gpu.sourceUnits)
        out += kSourceUnitsPrelude;
    if (gpu.needsPrevOutput)
        out += kPrevOutputPrelude;
    if (gpu.needsDepth)
        out += kDepthPrelude;
    if (gpu.needsMask)
        out += kMaskPrelude;
    if (gpu.needsGlyphIndex)
        out += kGlyphPrelude;
    if (gpu.usesFloatBuffers())
        out += kFloatBufferPrelude;
    return out;
}

constexpr const char *kCopyFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_currentTexture;
void main() {
    fragColor = texture(u_currentTexture, v_texCoord);
}
)";

// YUV → RGBA with caller-supplied matrix, range and a UV affine for display rotation.
constexpr const char *kNv12FragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_y;
uniform sampler2D u_uv;
uniform mat3 u_yuvToRgb;
uniform vec3 u_yuvOffset;
uniform vec3 u_yuvScale;
uniform mat3 u_texMap;
void main() {
    vec2 src = (u_texMap * vec3(v_texCoord, 1.0)).xy;
    float y = texture(u_y, src).r;
    vec2 chroma = texture(u_uv, src).rg;
    vec3 yuv = (vec3(y, chroma) - u_yuvOffset) * u_yuvScale;
    vec3 rgb = u_yuvToRgb * yuv;
    fragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
)";

// Packed RGBA (straight alpha) with the same UV affine the NV12 convert shader uses for
// display-matrix rotation. Alpha sources skip NV12 so this is how they reach the canvas.
constexpr const char *kRgbaRotateFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_image;
uniform mat3 u_texMap;
void main() {
    vec2 src = (u_texMap * vec3(v_texCoord, 1.0)).xy;
    fragColor = texture(u_image, src);
}
)";

// Premultiplied canvas RGBA → BT.709 limited luma. Matches libswscale
// SWS_CS_ITU709 with full-range RGB source and limited-range YUV dest.
// samplerExternalOES returns RGB — the driver performs the YUV conversion from the buffer's own
// dataspace metadata, so u_yuvToRgb/u_yuvOffset/u_yuvScale have no meaning on this path and the
// colour matrix is not ours to choose. That is exactly why zero-copy is preview-only: an export
// has to match the desktop compositor bit for bit.
//
// u_crop maps the [0,1] quad onto the picture's sub-rectangle of the gralloc buffer, which is
// normally larger than the picture (1088 rows for 1080p).
constexpr const char *kMediaCodecFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform samplerExternalOES u_image;
uniform mat3 u_texMap;
uniform vec4 u_crop;
void main() {
    vec2 src = (u_texMap * vec3(v_texCoord, 1.0)).xy;
    fragColor = vec4(texture(u_image, u_crop.xy + src * u_crop.zw).rgb, 1.0);
}
)";

constexpr const char *kMediaCodecFragExtensions =
    "#extension GL_OES_EGL_image_external_essl3 : require\n";

constexpr const char *kRgbaToYFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_src;
void main() {
    vec4 c = texture(u_src, v_texCoord);
    vec3 rgb = (c.a > 0.0001) ? clamp(c.rgb / c.a, 0.0, 1.0) : vec3(0.0);
    float yFull = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float y = yFull * (219.0 / 255.0) + (16.0 / 255.0);
    fragColor = vec4(y, 0.0, 0.0, 1.0);
}
)";

// Half-res chroma: bilinear sample at the UV texel centre (centre of each 2×2).
constexpr const char *kRgbaToUvFragShader = R"(#version 330 core
in vec2 v_texCoord;
out vec4 fragColor;
uniform sampler2D u_src;
void main() {
    vec4 c = texture(u_src, v_texCoord);
    vec3 rgb = (c.a > 0.0001) ? clamp(c.rgb / c.a, 0.0, 1.0) : vec3(0.0);
    float yFull = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
    float cb = (rgb.b - yFull) / (2.0 * (1.0 - 0.0722));
    float cr = (rgb.r - yFull) / (2.0 * (1.0 - 0.2126));
    fragColor = vec4(cb * (224.0 / 255.0) + (128.0 / 255.0),
                     cr * (224.0 / 255.0) + (128.0 / 255.0), 0.0, 1.0);
}
)";

// Fullscreen triangle strip with standard GL UVs (v=0 at bottom / NDC bottom).
// Source QImages are copied into an FBO once so every pass samples FBO-backed
// textures only (same Y layout). Readback uses toImage(false).
constexpr float kQuad[] = {
    // pos      // uv
    -1.f, -1.f, 0.f, 0.f,
     1.f, -1.f, 1.f, 0.f,
    -1.f,  1.f, 0.f, 1.f,
     1.f,  1.f, 1.f, 1.f,
};

QMatrix3x3 yuvToRgbMatrix(int colorspace)
{
    // Row-major, multiplies vec3(Y, Cb, Cr) after range expansion.
    float m[9] = {1.f, 0.f, 1.5748f, 1.f, -0.1873f, -0.4681f, 1.f, 1.8556f, 0.f};
    switch (colorspace) {
    case AVCOL_SPC_BT470BG:
    case AVCOL_SPC_SMPTE170M:
        m[2] = 1.402f;
        m[4] = -0.344f;
        m[5] = -0.714f;
        m[7] = 1.772f;
        break;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        m[2] = 1.4746f;
        m[4] = -0.1646f;
        m[5] = -0.5714f;
        m[7] = 1.8814f;
        break;
    default:
        break;
    }
    return QMatrix3x3(m);
}

QMatrix3x3 texMapForRotation(int rotation)
{
    // codedUV = (mat * vec3(displayUV, 1)).xy. 90/270 are clockwise, matching Qt.
    float m[9] = {1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f};
    if (rotation == 90) {
        const float r[9] = {0.f, 1.f, 0.f, -1.f, 0.f, 1.f, 0.f, 0.f, 1.f};
        memcpy(m, r, sizeof(m));
    } else if (rotation == 180) {
        const float r[9] = {-1.f, 0.f, 1.f, 0.f, -1.f, 1.f, 0.f, 0.f, 1.f};
        memcpy(m, r, sizeof(m));
    } else if (rotation == 270) {
        const float r[9] = {0.f, -1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
        memcpy(m, r, sizeof(m));
    }
    return QMatrix3x3(m);
}

void yuvRangeUniforms(int colorRange, QVector3D *offset, QVector3D *scale)
{
    if (colorRange == AVCOL_RANGE_JPEG) {
        *offset = QVector3D(0.f, 128.f / 255.f, 128.f / 255.f);
        *scale = QVector3D(1.f, 1.f, 1.f);
        return;
    }
    *offset = QVector3D(16.f / 255.f, 128.f / 255.f, 128.f / 255.f);
    *scale = QVector3D(255.f / 219.f, 255.f / 224.f, 255.f / 224.f);
}

bool isHwPixelFormat(AVPixelFormat fmt)
{
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(fmt);
    return desc && (desc->flags & AV_PIX_FMT_FLAG_HWACCEL);
}

#if !defined(Q_OS_MACOS)
using CUresult = int;
using CUdeviceptr = void *;
using CUarray = void *;
using CUcontext = void *;
using CUstream = void *;
using CUgraphicsResource = void *;

enum {
    kCuSuccess = 0,
    kCuMemoryDevice = 2,
    kCuMemoryArray = 3,
    kCuRegisterReadOnly = 0x01,
    kCuRegisterWriteDiscard = 0x02,
};

// CUDA_MEMCPY2D as the *_v2 entry points expect it. The unversioned cuMemcpy2D symbol that
// libcuda still exports is the v1 ABI, whose equivalent fields are unsigned int rather than
// size_t — a completely different layout on 64-bit. cuda.h hides this behind
// `#define cuMemcpy2D cuMemcpy2D_v2`, so source that includes it gets v2 automatically and
// only a dlsym of the bare name lands on v1. Load the _v2 names below to match this struct.
struct CudaMemcpy2D
{
    size_t srcXInBytes = 0;
    size_t srcY = 0;
    int srcMemoryType = 0;
    int srcPad = 0;
    const void *srcHost = nullptr;
    CUdeviceptr srcDevice = nullptr;
    CUarray srcArray = nullptr;
    size_t srcPitch = 0;
    size_t dstXInBytes = 0;
    size_t dstY = 0;
    int dstMemoryType = 0;
    int dstPad = 0;
    void *dstHost = nullptr;
    CUdeviceptr dstDevice = nullptr;
    CUarray dstArray = nullptr;
    size_t dstPitch = 0;
    size_t WidthInBytes = 0;
    size_t Height = 0;
};

struct CudaGlApi
{
    void *lib = nullptr;
    CUresult (*cuInit)(unsigned int) = nullptr;
    CUresult (*cuCtxPushCurrent)(CUcontext) = nullptr;
    CUresult (*cuCtxPopCurrent)(CUcontext *) = nullptr;
    CUresult (*cuGraphicsGLRegisterImage)(CUgraphicsResource *, unsigned int, unsigned int,
                                          unsigned int) = nullptr;
    CUresult (*cuGraphicsUnregisterResource)(CUgraphicsResource) = nullptr;
    CUresult (*cuGraphicsMapResources)(unsigned int, CUgraphicsResource *, CUstream) = nullptr;
    CUresult (*cuGraphicsUnmapResources)(unsigned int, CUgraphicsResource *, CUstream) = nullptr;
    CUresult (*cuGraphicsSubResourceGetMappedArray)(CUarray *, CUgraphicsResource, unsigned int,
                                                    unsigned int) = nullptr;
    CUresult (*cuMemcpy2DAsync)(const CudaMemcpy2D *, CUstream) = nullptr;
    CUresult (*cuStreamSynchronize)(CUstream) = nullptr;
    bool ok = false;
};

CudaGlApi &cudaGlApi()
{
    static CudaGlApi api;
    static std::once_flag once;
    std::call_once(once, [] {
#if defined(Q_OS_WIN)
        api.lib = static_cast<void *>(LoadLibraryW(L"nvcuda.dll"));
        auto sym = [&](const char *name) -> void * {
            return api.lib ? static_cast<void *>(GetProcAddress(static_cast<HMODULE>(api.lib), name))
                           : nullptr;
        };
#else
        api.lib = dlopen("libcuda.so.1", RTLD_LAZY | RTLD_LOCAL);
        auto sym = [&](const char *name) -> void * { return api.lib ? dlsym(api.lib, name) : nullptr; };
#endif
        if (!api.lib)
            return;
#define DRIFT_CUDA_SYM(field, name) \
    api.field = reinterpret_cast<decltype(api.field)>(sym(name)); \
    if (!api.field) \
        return;
        // The _v2 suffixes are not optional: libcuda exports both ABIs, and the bare names
        // are the deprecated v1 ones. Anything that takes or returns a struct or a device
        // pointer must use the versioned symbol or it will read the arguments at the wrong
        // offsets. If a driver is old enough to lack them, ok stays false and the preview
        // falls back to the hardware-transfer path.
        DRIFT_CUDA_SYM(cuInit, "cuInit");
        DRIFT_CUDA_SYM(cuCtxPushCurrent, "cuCtxPushCurrent_v2");
        DRIFT_CUDA_SYM(cuCtxPopCurrent, "cuCtxPopCurrent_v2");
        DRIFT_CUDA_SYM(cuGraphicsGLRegisterImage, "cuGraphicsGLRegisterImage");
        DRIFT_CUDA_SYM(cuGraphicsUnregisterResource, "cuGraphicsUnregisterResource");
        DRIFT_CUDA_SYM(cuGraphicsMapResources, "cuGraphicsMapResources");
        DRIFT_CUDA_SYM(cuGraphicsUnmapResources, "cuGraphicsUnmapResources");
        DRIFT_CUDA_SYM(cuGraphicsSubResourceGetMappedArray, "cuGraphicsSubResourceGetMappedArray");
        DRIFT_CUDA_SYM(cuMemcpy2DAsync, "cuMemcpy2DAsync_v2");
        DRIFT_CUDA_SYM(cuStreamSynchronize, "cuStreamSynchronize");
#undef DRIFT_CUDA_SYM
        if (api.cuInit(0) != kCuSuccess)
            return;
        api.ok = true;
    });
    return api;
}

bool cudaContextOf(const AVFrame *frame, CUcontext *ctx, CUstream *stream)
{
    if (!frame || !frame->hw_frames_ctx)
        return false;
    const auto *fc = reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data);
    if (!fc || !fc->device_ctx || fc->device_ctx->type != AV_HWDEVICE_TYPE_CUDA || !fc->device_ctx->hwctx)
        return false;
    const char *hwctx = static_cast<const char *>(fc->device_ctx->hwctx);
    *ctx = *reinterpret_cast<CUcontext const *>(hwctx);
    *stream = *reinterpret_cast<CUstream const *>(hwctx + sizeof(void *));
    return *ctx != nullptr;
}

bool cudaSwFormatIsNv12(const AVFrame *frame)
{
    if (!frame || !frame->hw_frames_ctx)
        return false;
    const auto *fc = reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data);
    return fc && fc->sw_format == AV_PIX_FMT_NV12;
}

CUresult queueCudaPlaneCopy(CudaGlApi &api, CUstream stream, CUarray dst, CUdeviceptr src,
                            size_t srcPitch, size_t widthBytes, size_t height)
{
    CudaMemcpy2D op{};
    op.srcMemoryType = kCuMemoryDevice;
    op.srcDevice = src;
    op.srcPitch = srcPitch;
    op.dstMemoryType = kCuMemoryArray;
    op.dstArray = dst;
    op.WidthInBytes = widthBytes;
    op.Height = height;
    // On the frame's own stream, not the null stream. FFmpeg creates its decoder stream with
    // CU_STREAM_NON_BLOCKING, which by definition does not synchronise against the legacy
    // null stream — so a copy issued there was unordered with respect to the map and unmap
    // around it, and GL could sample the WRITE_DISCARD textures before the pixels arrived.
    return api.cuMemcpy2DAsync(&op, stream);
}

// The export direction: a mapped GL texture out to the encoder's device memory.
CUresult queueCudaPlaneReadback(CudaGlApi &api, CUstream stream, CUdeviceptr dst, size_t dstPitch,
                                CUarray src, size_t widthBytes, size_t height)
{
    CudaMemcpy2D op{};
    op.srcMemoryType = kCuMemoryArray;
    op.srcArray = src;
    op.dstMemoryType = kCuMemoryDevice;
    op.dstDevice = dst;
    op.dstPitch = dstPitch;
    op.WidthInBytes = widthBytes;
    op.Height = height;
    return api.cuMemcpy2DAsync(&op, stream);
}

// Both NV12 planes in one map/unmap pair and one stream wait, rather than a pair each: the
// two copies are independent, and the only thing that has to be true before GL samples is
// that both have landed.
// On failure `why` names the CUDA call that refused and its error code: "failed" alone told a
// Windows bug report nothing about which of the five steps to look at.
bool copyCudaNv12ToTextures(CudaGlApi &api, CUstream stream, CUgraphicsResource yRes,
                            CUgraphicsResource uvRes, const AVFrame *frame, int width, int height,
                            QString *why)
{
    const auto fail = [why](const char *call, CUresult rc) {
        *why = QStringLiteral("%1 returned CUDA error %2").arg(QLatin1String(call)).arg(rc);
        return false;
    };

    CUgraphicsResource resources[2] = {yRes, uvRes};
    CUresult rc = api.cuGraphicsMapResources(2, resources, stream);
    if (rc != kCuSuccess)
        return fail("cuGraphicsMapResources", rc);

    CUarray yArray = nullptr;
    CUarray uvArray = nullptr;
    bool ok = true;
    rc = api.cuGraphicsSubResourceGetMappedArray(&yArray, yRes, 0, 0);
    if (rc == kCuSuccess)
        rc = api.cuGraphicsSubResourceGetMappedArray(&uvArray, uvRes, 0, 0);
    if (rc != kCuSuccess || !yArray || !uvArray)
        ok = fail("cuGraphicsSubResourceGetMappedArray", rc);

    if (ok) {
        // The interleaved UV plane is full-width in bytes over half the rows: width/2 texels
        // of two bytes each.
        rc = queueCudaPlaneCopy(api, stream, yArray, frame->data[0],
                                size_t(qMax(0, frame->linesize[0])), size_t(width), size_t(height));
        if (rc == kCuSuccess)
            rc = queueCudaPlaneCopy(api, stream, uvArray, frame->data[1],
                                    size_t(qMax(0, frame->linesize[1])), size_t(width),
                                    size_t(height / 2));
        if (rc != kCuSuccess)
            ok = fail("cuMemcpy2DAsync", rc);
    }

    api.cuGraphicsUnmapResources(2, resources, stream);

    // Unmap only orders the copies on the stream; it does not wait for them. This does, and
    // it is the sync point that makes the textures safe for the convert shader. One wait on
    // one stream per frame, against a full hardware-transfer download plus PBO upload if this
    // path is not taken.
    if (ok) {
        rc = api.cuStreamSynchronize(stream);
        if (rc != kCuSuccess)
            ok = fail("cuStreamSynchronize", rc);
    }
    if (!ok) {
        *why += QStringLiteral(" (%1x%2, pitch %3/%4, stream %5)")
                    .arg(width)
                    .arg(height)
                    .arg(frame->linesize[0])
                    .arg(frame->linesize[1])
                    .arg(stream ? QStringLiteral("set") : QStringLiteral("null"));
    }
    return ok;
}
#endif

QMutex g_previewImportMutex;
GlRuntime::PreviewUploadPath g_previewUploadPath = GlRuntime::PreviewUploadPath::None;
QString g_zeroCopyDeclineReason;

// Its own mutex, not m_initMutex: initGlObjects() records the outcome while the
// caller of ensureReady() still holds m_initMutex, and the debug report reads the
// status from the GUI thread while that attempt is in flight.
QMutex g_statusMutex;
drift::gl::GlStatusInfo g_glStatus;

void setGlStatus(const drift::gl::GlStatusInfo &info)
{
    QMutexLocker lock(&g_statusMutex);
    g_glStatus = info;
}

void setGlStatus(drift::gl::GlStatus status)
{
    drift::gl::GlStatusInfo info;
    info.status = status;
    setGlStatus(info);
}

// The vendor/renderer/version the context actually landed on. Needs the context
// current; `gl` may be null when the failure happened before functions resolved.
drift::gl::GlStatusInfo describeContext(const QOpenGLContext *context, QOpenGLExtraFunctions *gl,
                                        drift::gl::GlStatus status)
{
    drift::gl::GlStatusInfo info;
    info.status = status;
    if (context) {
        info.isEs = context->isOpenGLES();
        info.major = context->format().majorVersion();
        info.minor = context->format().minorVersion();
    }
    if (gl) {
        if (const char *vendor = reinterpret_cast<const char *>(gl->glGetString(GL_VENDOR)))
            info.vendor = QString::fromUtf8(vendor);
        if (const char *renderer = reinterpret_cast<const char *>(gl->glGetString(GL_RENDERER)))
            info.renderer = QString::fromUtf8(renderer);
    }
    info.software = drift::gl::isSoftwareRenderer(info.renderer);
    return info;
}

void recordPreviewUploadPath(GlRuntime::PreviewUploadPath path)
{
    QMutexLocker lock(&g_previewImportMutex);
    g_previewUploadPath = path;
}

// The latest reason a zero-copy importer turned a frame away, for the debug report's zero-copy
// row. Each importer decides for itself whether to log; this only remembers the text.
void noteZeroCopyDecline(const QString &reason)
{
    QMutexLocker lock(&g_previewImportMutex);
    g_zeroCopyDeclineReason = reason;
}

void logVaapiImportOnce(const QString &reason)
{
    noteZeroCopyDecline(reason);
    static std::once_flag once;
    std::call_once(once, [reason] {
        qWarning("GlRuntime: VAAPI zero-copy import unavailable (%s)", qUtf8Printable(reason));
    });
}

#if defined(DRIFT_VAAPI_IMPORT)
// libva and the EGL dma-buf import extension, resolved at runtime for the same reason CUDA is:
// the binary has to start on a host with neither. Only the handful of declarations the import
// needs are reproduced here — a compile-time dependency on va/va.h and EGL/eglext.h would buy
// nothing but a build-time failure on machines that never decode with VAAPI.

using VASurfaceID = unsigned int;
using VAStatus = int;

enum {
    kVaStatusSuccess = 0,
    kVaMemTypeDrmPrime2 = 0x40000000,
    kVaExportReadOnly = 0x0001,
    kVaExportSeparateLayers = 0x0004,
};

// Mirrors VADRMPRIMESurfaceDescriptor from va/va_drmcommon.h. The objects[] entry pads to 16
// bytes (int + uint32_t, then an 8-aligned uint64_t); getting that wrong silently shifts every
// field after it, which is what the sanity check in importVaapiNv12 exists to catch.
struct VaDrmPrimeSurfaceDescriptor
{
    uint32_t fourcc;
    uint32_t width;
    uint32_t height;
    uint32_t num_objects;
    struct
    {
        int fd;
        uint32_t size;
        uint64_t drm_format_modifier;
    } objects[4];
    uint32_t num_layers;
    struct
    {
        uint32_t drm_format;
        uint32_t num_planes;
        uint32_t object_index[4];
        uint32_t offset[4];
        uint32_t pitch[4];
    } layers[4];
};

constexpr uint32_t fourcc(char a, char b, char c, char d)
{
    return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16)
        | (uint32_t(uint8_t(d)) << 24);
}

constexpr uint32_t kDrmFormatR8 = fourcc('R', '8', ' ', ' ');
constexpr uint32_t kDrmFormatGr88 = fourcc('G', 'R', '8', '8');
constexpr uint32_t kDrmFormatNv12 = fourcc('N', 'V', '1', '2');
constexpr uint64_t kDrmFormatModInvalid = 0x00ffffffffffffffull;
constexpr uint64_t kDrmFormatModLinear = 0;

using EGLDisplayHandle = void *;
using EGLImageHandle = void *;
using EGLClientBufferHandle = void *;

enum {
    kEglExtensions = 0x3055,
    kEglWidth = 0x3057,
    kEglHeight = 0x3056,
    kEglNone = 0x3038,
    kEglLinuxDmaBufExt = 0x3270,
    kEglLinuxDrmFourccExt = 0x3271,
    kEglDmaBufPlane0FdExt = 0x3272,
    kEglDmaBufPlane0OffsetExt = 0x3273,
    kEglDmaBufPlane0PitchExt = 0x3274,
    kEglDmaBufPlane0ModifierLoExt = 0x3443,
    kEglDmaBufPlane0ModifierHiExt = 0x3444,
};

struct VaEglApi
{
    void *va = nullptr;
    void *egl = nullptr;
    VAStatus (*vaExportSurfaceHandle)(void *, VASurfaceID, uint32_t, uint32_t, void *) = nullptr;
    // Optional: only used to recognise a driver Auto mode trusts, so a libva without it
    // degrades to "not verified" rather than to no zero-copy path at all.
    const char *(*vaQueryVendorString)(void *) = nullptr;
    EGLDisplayHandle (*eglGetCurrentDisplay)() = nullptr;
    const char *(*eglQueryString)(EGLDisplayHandle, int) = nullptr;
    // The KHR entry point takes 32-bit EGLint attributes, not the EGLAttrib (intptr_t) list
    // EGL 1.5's eglCreateImage takes. That is why the modifier arrives as two halves.
    EGLImageHandle (*eglCreateImageKHR)(EGLDisplayHandle, void *, unsigned int, EGLClientBufferHandle,
                                        const int32_t *) = nullptr;
    unsigned int (*eglDestroyImageKHR)(EGLDisplayHandle, EGLImageHandle) = nullptr;
    void (*glEGLImageTargetTexture2DOES)(unsigned int, EGLImageHandle) = nullptr;
    bool ok = false;
};

VaEglApi &vaEglApi()
{
    static VaEglApi api;
    static std::once_flag once;
    std::call_once(once, [] {
        api.va = dlopen("libva.so.2", RTLD_LAZY | RTLD_LOCAL);
        api.egl = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!api.va || !api.egl)
            return;
#define DRIFT_VA_SYM(handle, field, name) \
    api.field = reinterpret_cast<decltype(api.field)>(dlsym(handle, name)); \
    if (!api.field) \
        return;
        api.vaQueryVendorString = reinterpret_cast<decltype(api.vaQueryVendorString)>(
            dlsym(api.va, "vaQueryVendorString"));
        DRIFT_VA_SYM(api.va, vaExportSurfaceHandle, "vaExportSurfaceHandle");
        DRIFT_VA_SYM(api.egl, eglGetCurrentDisplay, "eglGetCurrentDisplay");
        DRIFT_VA_SYM(api.egl, eglQueryString, "eglQueryString");
#undef DRIFT_VA_SYM

        // eglCreateImageKHR is an extension entry point, so it comes from eglGetProcAddress
        // rather than the library's symbol table. glEGLImageTargetTexture2DOES comes from Qt's
        // context, which knows which GL implementation is actually current.
        auto *getProc = reinterpret_cast<void *(*)(const char *)>(dlsym(api.egl, "eglGetProcAddress"));
        QOpenGLContext *ctx = QOpenGLContext::currentContext();
        if (!getProc || !ctx)
            return;
        api.eglCreateImageKHR =
            reinterpret_cast<decltype(api.eglCreateImageKHR)>(getProc("eglCreateImageKHR"));
        api.eglDestroyImageKHR =
            reinterpret_cast<decltype(api.eglDestroyImageKHR)>(getProc("eglDestroyImageKHR"));
        api.glEGLImageTargetTexture2DOES =
            reinterpret_cast<decltype(api.glEGLImageTargetTexture2DOES)>(
                ctx->getProcAddress("glEGLImageTargetTexture2DOES"));
        if (!api.eglCreateImageKHR || !api.eglDestroyImageKHR || !api.glEGLImageTargetTexture2DOES)
            return;

        // Under libglvnd every one of those pointers is a dispatch stub that exists whether or
        // not the driver implements the entry point, so the extension strings are the only real
        // availability test.
        if (!ctx->hasExtension(QByteArrayLiteral("GL_OES_EGL_image")))
            return;
        api.ok = true;
    });
    return api;
}

// Reads AVVAAPIDeviceContext::display, whose VADisplay is the first and only member.
void *vaapiDisplayOf(const AVFrame *frame)
{
    if (!frame || !frame->hw_frames_ctx)
        return nullptr;
    const auto *fc = reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data);
    if (!fc || !fc->device_ctx || fc->device_ctx->type != AV_HWDEVICE_TYPE_VAAPI
        || !fc->device_ctx->hwctx)
        return nullptr;
    return *reinterpret_cast<void *const *>(fc->device_ctx->hwctx);
}

bool vaapiSwFormatIsNv12(const AVFrame *frame)
{
    if (!frame || !frame->hw_frames_ctx)
        return false;
    const auto *fc = reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data);
    return fc && fc->sw_format == AV_PIX_FMT_NV12;
}

// vaExportSurfaceHandle hands over owned fds. They have to be closed on every path out,
// including the ones that reject the descriptor before an EGLImage is ever created — at 60 fps
// a leak there exhausts the process fd table in under a minute, and it surfaces as unrelated
// file-open failures elsewhere in the app.
struct ExportedSurfaceFds
{
    VaDrmPrimeSurfaceDescriptor *desc = nullptr;

    ~ExportedSurfaceFds()
    {
        if (!desc)
            return;
        const uint32_t count = qMin(desc->num_objects, 4u);
        for (uint32_t i = 0; i < count; ++i) {
            if (desc->objects[i].fd >= 0)
                ::close(desc->objects[i].fd);
        }
    }
};

QString fourccString(uint32_t value)
{
    char s[5] = {char(value), char(value >> 8), char(value >> 16), char(value >> 24), 0};
    for (char &c : s) {
        if (c != 0 && (c < 32 || c > 126))
            c = '?';
    }
    return QString::fromLatin1(s);
}

QString describePrime(const VaDrmPrimeSurfaceDescriptor &desc)
{
    QString text = QStringLiteral("fourcc=%1 objects=%2 layers=%3")
                       .arg(fourccString(desc.fourcc))
                       .arg(desc.num_objects)
                       .arg(desc.num_layers);
    const uint32_t n = qMin(desc.num_layers, 4u);
    for (uint32_t i = 0; i < n; ++i) {
        text += QStringLiteral(" layer%1={format=%2 planes=%3}")
                    .arg(i)
                    .arg(fourccString(desc.layers[i].drm_format))
                    .arg(desc.layers[i].num_planes);
    }
    return text;
}
#endif // DRIFT_VAAPI_IMPORT

uint64_t targetPoolKey(int width, int height, bool wantDepth, bool floatColor)
{
    // w/h fit in 31 bits; bit 0 tags depth and bit 32 half-float colour, so those never share.
    return (uint64_t(uint32_t(width) & 0x7fffffffu) << 33)
           | (uint64_t(uint32_t(height) & 0x7fffffffu) << 1)
           | (floatColor ? (uint64_t(1) << 32) : 0u)
           | (wantDepth ? 1u : 0u);
}

size_t targetBytesPerPixel(bool depth, bool floatColor)
{
    return (floatColor ? 8u : 4u) + (depth ? 4u : 0u);
}

GlRuntime *g_runtime = nullptr;

void destroyGpuRuntime()
{
    if (!g_runtime)
        return;
    // Not deleted: a worker that outlives QCoreApplication (an export still running at quit)
    // reaches runtime() afterwards, and must find a shut-down runtime rather than a null one.
    g_runtime->shutdown();
}

} // namespace

const char *const kQuadVertexShader = R"(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
out vec2 v_texCoord;
void main() {
    v_texCoord = a_texCoord;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
)";

// "geometry": "face111" passes. a_position is a u_faceLandmarks111 point (width-normalized),
// a_refUv the same point on GPUPixel's reference face. v_texCoord is the screen uv a quad pass
// would see there; v_templateCoord is where that point falls in the pass's template image.
const char *const kFace111VertexShader = R"(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_refUv;
uniform float u_meshAspect;     // canvas height / width
uniform vec4 u_templateBounds;  // x, y, w, h in the reference face's 1280-pixel frame
out vec2 v_texCoord;
out vec2 v_templateCoord;
void main() {
    vec2 uv = vec2(a_position.x, a_position.y / u_meshAspect);
    v_texCoord = uv;
    v_templateCoord = (a_refUv * 1280.0 - u_templateBounds.xy) / u_templateBounds.zw;
    // uv has v = 0 at the top of the frame, which is NDC bottom in every pooled FBO (see kQuad).
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)";

GlRuntime &runtime()
{
    // Reached from the compositor thread, the export job and the GUI thread, so
    // the lazy construction has to be race-free — two runtimes would mean two GL
    // contexts and two post-routines.
    static std::once_flag once;
    std::call_once(once, [] {
        g_runtime = new GlRuntime;
        qAddPostRoutine(destroyGpuRuntime);
    });
    return *g_runtime;
}

namespace {

QSurfaceFormat runtimeFormat(const QOpenGLContext *shared)
{
    QSurfaceFormat format;
    if (shared) {
        // Copy the realized format wholesale. main() may have added an 8-bit
        // alpha plane (WindowBackdrop) on top of the 3.3 core profile Qt Quick
        // created this share context with; rebuilding the format here would drop
        // that plane or disagree on depth, stencil, version, or profile, and the
        // two contexts have to be able to share textures. The offscreen surface
        // is not a window — it does not request alpha on its own.
        format = shared->format();
    } else if (QOpenGLContext::openGLModuleType() == QOpenGLContext::LibGLES) {
        // Asking for a 3.3 core profile on Android makes QOpenGLContext::create() fail outright.
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(3, 0);
        format.setProfile(QSurfaceFormat::NoProfile);
        format.setDepthBufferSize(0);
        format.setStencilBufferSize(0);
    } else {
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setDepthBufferSize(0);
        format.setStencilBufferSize(0);
    }
    return format;
}

} // namespace

bool GlRuntime::initGlObjects()
{
    QOpenGLContext *shared = QOpenGLContext::globalShareContext();
    const bool sharingRequired = QCoreApplication::testAttribute(Qt::AA_ShareOpenGLContexts);

    // In the application, use the share context's realized format: EGL may
    // adjust the requested format during creation. Command-line tools and
    // tests have no Qt Quick share context, so retain an independent context.
    if (shared && !shared->isValid())
        shared = nullptr;

    if (sharingRequired && !shared) {
        qWarning("GlRuntime: required global OpenGL share context is unavailable");
        setGlStatus(drift::gl::GlStatus::NoShareContext);
        return false;
    }

    if (!surface || !surface->isValid()) {
        qWarning("GlRuntime: failed to create offscreen surface");
        setGlStatus(drift::gl::GlStatus::SurfaceFailed);
        return false;
    }
    const QSurfaceFormat format = surface->requestedFormat();

    context = std::make_unique<QOpenGLContext>();
    if (shared)
        context->setShareContext(shared);
    context->setFormat(format);
    if (!context->create()) {
        qWarning("GlRuntime: failed to create OpenGL context");
        setGlStatus(describeContext(context.get(), nullptr, drift::gl::GlStatus::ContextFailed));
        context.reset();
        return false;
    }

    // create() succeeds even when the driver refuses to share, dropping the request
    // on the floor, so whether sharing actually happened has to be read back.
    m_sharesWithGui = shared && QOpenGLContext::areSharing(context.get(), shared);

    if (!context->makeCurrent(surface.get())) {
        qWarning("GlRuntime: makeCurrent failed on the GL thread");
        setGlStatus(
            describeContext(context.get(), nullptr, drift::gl::GlStatus::MakeCurrentFailed));
        context.reset();
        return false;
    }

    auto *gl = context->extraFunctions();
    if (!gl) {
        qWarning("GlRuntime: OpenGL extra functions unavailable");
        setGlStatus(describeContext(context.get(), nullptr, drift::gl::GlStatus::NoFunctions));
        context->doneCurrent();
        context.reset();
        return false;
    }

    // setVersion() above is a request; the driver decides. Everything after this line
    // assumes ES 3.0 / GL 3.3.
    const bool isEs = context->isOpenGLES();
    const int major = context->format().majorVersion();
    const int minor = context->format().minorVersion();
    if (isEs ? major < 3 : (major < 3 || (major == 3 && minor < 3))) {
        qCritical("GlRuntime: this device reports OpenGL%s %d.%d; Drift needs OpenGL ES 3.0 or "
                  "OpenGL 3.3. GPU rendering is unavailable. (vendor: %s, renderer: %s)",
                  isEs ? " ES" : "", major, minor,
                  reinterpret_cast<const char *>(gl->glGetString(GL_VENDOR)),
                  reinterpret_cast<const char *>(gl->glGetString(GL_RENDERER)));
        setGlStatus(describeContext(context.get(), gl, drift::gl::GlStatus::VersionTooLow));
        context->doneCurrent();
        context.reset();
        return false;
    }

    gl->glGenVertexArrays(1, &vao);
    gl->glBindVertexArray(vao);
    gl->glGenBuffers(1, &vbo);
    gl->glBindBuffer(GL_ARRAY_BUFFER, vbo);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void *>(0));
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                              reinterpret_cast<void *>(2 * sizeof(float)));
    gl->glBindVertexArray(0);

    copyProgram = std::make_unique<QOpenGLShaderProgram>();
    if (!copyProgram->addShaderFromSourceCode(QOpenGLShader::Vertex,
                                              translateShader(kQuadVertexShader, false))
        || !copyProgram->addShaderFromSourceCode(QOpenGLShader::Fragment,
                                                 translateShader(kCopyFragShader, true))
        || !copyProgram->link()) {
        qWarning("GlRuntime: copy shader failed: %s", qPrintable(copyProgram->log()));
        drift::gl::GlStatusInfo info =
            describeContext(context.get(), gl, drift::gl::GlStatus::ShaderLinkFailed);
        info.detail = copyProgram->log();
        setGlStatus(info);
        copyProgram.reset();
        context->doneCurrent();
        context.reset();
        return false;
    }

    gl->glGenSamplers(1, &blurSampler);
    gl->glSamplerParameteri(blurSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glSamplerParameteri(blurSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glSamplerParameteri(blurSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glSamplerParameteri(blurSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    const drift::gl::GlStatusInfo ready = describeContext(context.get(), gl, drift::gl::GlStatus::Ready);
    setGlStatus(ready);
    // Decided once, here, rather than per frame: the renderer string cannot change
    // under a live context, and the upload path that reads it runs on this thread.
    m_limitedPreviewGpu = drift::gl::isLimitedPreviewRenderer(ready.renderer);
    // Only EGL can say which DRM device a context draws through, and only while it is current.
    // Record it here so the decode side can ask from any thread later.
    drift::gpu::probeRenderDrmNode();
    context->doneCurrent();
    return true;
}

bool GlRuntime::ensureReady()
{
    QMutexLocker lock(&m_initMutex);
    if (m_shutDown)
        return false;
    if (m_ok)
        return true;
    if (m_failedPermanently)
        return false;

    if (!QCoreApplication::instance()) {
        qWarning("GlRuntime: no QCoreApplication; OpenGL unavailable");
        setGlStatus(drift::gl::GlStatus::NoApplication);
        return false;
    }

    // Qt Quick builds the global share context when the first QQuickWindow
    // initialises, so a composite requested during startup can arrive before one
    // exists. That is not a verdict on the machine, and it used to end the
    // session's preview: check it here, before spending a thread and a context on
    // an attempt that cannot succeed yet, and leave nothing latched.
    if (QCoreApplication::testAttribute(Qt::AA_ShareOpenGLContexts)) {
        const QOpenGLContext *shared = QOpenGLContext::globalShareContext();
        if (!shared || !shared->isValid()) {
            setGlStatus(drift::gl::GlStatus::NoShareContext);
            return false;
        }
    }

    // Bring-up is expensive and callers ask once per composite request. If it
    // fails for a reason worth retrying, do not retry it at frame rate.
    constexpr int kRetryIntervalMs = 250;
    if (m_lastAttempt.isValid() && m_lastAttempt.elapsed() < kRetryIntervalMs)
        return false;
    m_lastAttempt.start();

    // QOffscreenSurface has to be created and destroyed on the GUI thread: it can be a hidden
    // QWindow (always on WGL), and Qt delivers screen changes to it on its own thread, where
    // they race the GUI thread's screen bookkeeping. The GL thread only makes it current. Off
    // the GUI thread the creation is posted rather than invoked blocking, since the GUI thread
    // may itself be waiting on m_initMutex; wait() releases it.
    if (!surface) {
        QOpenGLContext *shared = QOpenGLContext::globalShareContext();
        const QSurfaceFormat format = runtimeFormat(shared && shared->isValid() ? shared : nullptr);
        QCoreApplication *app = QCoreApplication::instance();
        if (QThread::currentThread() == app->thread()) {
            surface = std::make_unique<QOffscreenSurface>();
            surface->setFormat(format);
            surface->create();
        } else {
            if (!m_surfaceRequested) {
                m_surfaceRequested = true;
                QMetaObject::invokeMethod(app, [this, format] {
                    QMutexLocker guiLock(&m_initMutex);
                    m_surfaceRequested = false; // NOLINT(clang-analyzer-core.NullDereference): this is never null in an invoked member lambda
                    if (!surface && !m_ok && !m_shutDown) {
                        surface = std::make_unique<QOffscreenSurface>();
                        surface->setFormat(format);
                        surface->create();
                    }
                    m_surfaceCreated.wakeAll();
                }, Qt::QueuedConnection);
            }
            m_surfaceCreated.wait(&m_initMutex, QDeadlineTimer(5000));
            if (m_shutDown)
                return false;
            if (m_ok)
                return true;
            if (!surface) {
                qWarning("GlRuntime: the GUI thread did not create the offscreen surface in time");
                return false;
            }
        }
    }

    m_glThread = new QThread;
    m_glThread->setObjectName(QStringLiteral("DriftGL"));
    m_glThread->start();

    m_glOwner = new QObject;
    m_glOwner->moveToThread(m_glThread);

    bool initialized = false;
    QMetaObject::invokeMethod(
        m_glOwner, [this] { return initGlObjects(); }, Qt::BlockingQueuedConnection, &initialized);

    if (!initialized) {
        // Stop the thread before deleting the object that lives on it — deleting a
        // QObject from a thread other than its own is undefined behaviour.
        m_glThread->quit();
        m_glThread->wait();
        delete m_glOwner;
        m_glOwner = nullptr;
        delete m_glThread;
        m_glThread = nullptr;
        if (surface && surface->thread() != QThread::currentThread())
            surface.release()->deleteLater();
        surface.reset();
        m_failedPermanently = !drift::gl::isTransient(GlRuntime::lastStatus().status);
        return false;
    }

    m_ok = true;
    return m_ok;
}

drift::gl::GlStatusInfo GlRuntime::lastStatus()
{
    QMutexLocker lock(&g_statusMutex);
    return g_glStatus;
}

bool GlRuntime::available()
{
    return ensureReady();
}

static std::atomic<bool> g_guiSceneGraphIsOpenGL{true};

void GlRuntime::setGuiSceneGraphIsOpenGL(bool isOpenGL)
{
    g_guiSceneGraphIsOpenGL.store(isOpenGL);
}

bool GlRuntime::sharesWithGuiContext()
{
    return ensureReady() && m_sharesWithGui && g_guiSceneGraphIsOpenGL.load();
}

bool GlRuntime::exec(const std::function<void()> &fn)
{
    if (!ensureReady())
        return false;

    bool ran = false;
    QMetaObject::invokeMethod(
        m_glOwner,
        [this, &fn]() -> bool {
            // The GL thread has one context and nothing else to switch to, so it stays current
            // between calls: a make/done pair per exec() is a driver round trip every composite,
            // and on some drivers an implicit flush as well.
            if (QOpenGLContext::currentContext() != context.get()
                && !context->makeCurrent(surface.get())) {
                qWarning("GlRuntime: makeCurrent failed");
                return false;
            }
            fn();
            // What doneCurrent used to flush implicitly: fences created inside fn() must reach
            // the GPU before another context (Qt Quick's render thread) waits on them.
            context->functions()->glFlush();
            return true;
        },
        Qt::BlockingQueuedConnection, &ran);
    return ran;
}

QOpenGLExtraFunctions *GlRuntime::functions()
{
    return context ? context->extraFunctions() : nullptr;
}

void GlRuntime::releaseCaches()
{
    {
        QMutexLocker lock(&m_initMutex);
        if (!m_ok)
            return;
    }

    exec([this] {
#ifdef DRIFT_WITH_SKIA
        if (skia)
            skia->releaseCaches();
#endif
        destroyImageUploadCache();
        destroyVideoUploadState();
        destroyExportNv12State();
        releaseFrameHistory(*this);
        m_targetPool.clear();
        m_pooledTargets = 0;
        m_pooledTargetBytes = 0;
        if (auto *gl = functions()) {
            destroyGlModels(*this, gl);
            destroyGlSplats(*this, gl);
            destroyGlProcedurals(*this, gl);
            destroyGlEnvironments(*this, gl);
        }
    });
}

void GlRuntime::shutdown()
{
    {
        QMutexLocker lock(&m_initMutex);
        m_shutDown = true;
        if (!m_ok || !m_glOwner)
            return;
    }

    QMetaObject::invokeMethod(
        m_glOwner,
        [this] {
            // On this thread: the context's QOpenGLContextGroup lives here, and a context destroyed
            // on another thread hands its group to deleteLater() on this one, which has stopped by
            // then, so the group and its shared resources were never freed.
            const auto releaseContext = qScopeGuard([this] { context.reset(); });
            if (!context->makeCurrent(surface.get()))
                return;
#ifdef DRIFT_WITH_SKIA
            if (skia) {
                skia->shutdown();
                skia.reset();
            }
#endif
            if (auto *gl = context->extraFunctions()) {
                for (int i = 0; i < kPresentStreams * kPresentRingSize; ++i) {
                    if (m_presentFence[i]) {
                        gl->glDeleteSync(m_presentFence[i]);
                        m_presentFence[i] = nullptr;
                    }
                }
                destroyImageUploadCache();
                destroyVideoUploadState();
                destroyExportNv12State();
            }
            releaseFrameHistory(*this);
            for (GlTarget &target : m_presentRing)
                target.fbo.reset();
            for (int &displayed : m_presentDisplayed)
                displayed = -1;
            m_retiredPresent.clear();
            m_targetPool.clear();
            m_pooledTargets = 0;
            m_pooledTargetBytes = 0;
            programs.clear();
            userPrograms.clear();
            failedSceneVariants.clear();
            copyProgram.reset();
            if (auto *gl = context->extraFunctions()) {
                gl->glDeleteSamplers(1, &blurSampler);
                blurSampler = 0;
                destroyGlModels(*this, gl);
                destroyGlSplats(*this, gl);
                destroyGlProcedurals(*this, gl);
                destroyGlEnvironments(*this, gl);
                for (const auto &entry : staticTextures) {
                    GLuint tex = entry.second;
                    gl->glDeleteTextures(1, &tex);
                }
                staticTextures.clear();
                for (const DepthTexture &entry : depthTextures)
                    gl->glDeleteTextures(1, &entry.texture);
                depthTextures.clear();
                for (const auto &entry : paramImages) {
                    if (entry.second.texture)
                        gl->glDeleteTextures(1, &entry.second.texture);
                }
                paramImages.clear();
                for (const BakedLookup &entry : bakedLookups)
                    gl->glDeleteTextures(1, &entry.texture);
                bakedLookups.clear();
                for (const GlRuntime::LutTexture &entry : lutTextures)
                    gl->glDeleteTextures(1, &entry.texture);
                lutTextures.clear();
                if (sharedTransparentTexture) {
                    gl->glDeleteTextures(1, &sharedTransparentTexture);
                    sharedTransparentTexture = 0;
                }
                for (const auto &entry : audioTextures)
                    gl->glDeleteTextures(1, &entry.second);
                audioTextures.clear();
                if (modelDepthTexture) {
                    gl->glDeleteTextures(1, &modelDepthTexture);
                    modelDepthTexture = 0;
                    modelDepthSize = {};
                }
                for (const auto &entry : faceSwapPhotos) {
                    if (entry.second.texture)
                        gl->glDeleteTextures(1, &entry.second.texture);
                    if (entry.second.lowFreq)
                        gl->glDeleteTextures(1, &entry.second.lowFreq);
                }
                faceSwapPhotos.clear();
                if (vbo) {
                    gl->glDeleteBuffers(1, &vbo);
                    vbo = 0;
                }
                if (vao) {
                    gl->glDeleteVertexArrays(1, &vao);
                    vao = 0;
                }
            }
            context->doneCurrent();
        },
        Qt::BlockingQueuedConnection);

    // Stop the thread before deleting the object that lives on it — deleting a
    // QObject from a thread other than its own is undefined behaviour.
    m_glThread->quit();
    m_glThread->wait();
    delete m_glOwner;
    m_glOwner = nullptr;
    delete m_glThread;
    m_glThread = nullptr;

    surface.reset();
    m_ok = false;
    setGlStatus(drift::gl::GlStatus::NotAttempted);
}


bool GlRuntime::supportsFloatTargets()
{
    if (m_floatTargetsDisabled)
        return false;
    if (m_floatTargetsProbe >= 0)
        return m_floatTargetsProbe == 1;
    bool ok = false;
    if (const QOpenGLContext *ctx = QOpenGLContext::currentContext()) {
        const QSurfaceFormat fmt = ctx->format();
        const auto has = [ctx](const char *name) {
            return ctx->hasExtension(QByteArray("GL_") + name) || ctx->hasExtension(QByteArray(name));
        };
        if (!ctx->isOpenGLES())
            ok = fmt.majorVersion() >= 3;
        else
            ok = (fmt.majorVersion() > 3 || (fmt.majorVersion() == 3 && fmt.minorVersion() >= 2))
                 || has("EXT_color_buffer_float") || has("EXT_color_buffer_half_float");
    }
    m_floatTargetsProbe = ok ? 1 : 0;
    if (!ok)
        qInfo("GlRuntime: half-float render targets unavailable, effect buffers fall back to RGBA8");
    return ok;
}

GlTarget GlRuntime::acquireTarget(int width, int height, bool wantDepth, bool floatColor)
{
    GlTarget target;
    target.width = qMax(1, width);
    target.height = qMax(1, height);
    target.hasDepth = wantDepth;
    target.floatColor = floatColor;

    const uint64_t key = targetPoolKey(target.width, target.height, wantDepth, floatColor);
    const auto it = m_targetPool.find(key);
    if (it != m_targetPool.end()) {
        target.fbo = std::move(it->second);
        m_targetPool.erase(it);
        --m_pooledTargets;
        m_pooledTargetBytes -= size_t(target.width) * size_t(target.height)
                               * targetBytesPerPixel(wantDepth, floatColor);
        // A previous user may have left mipmaps or a linear filter on this texture. Qt creates
        // FBO textures as nearest, and effects that never set a filter sample whatever is left,
        // so a reused target would not match one allocated fresh.
        if (QOpenGLExtraFunctions *gl = functions()) {
            gl->glBindTexture(GL_TEXTURE_2D, target.texture());
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            gl->glBindTexture(GL_TEXTURE_2D, 0);
        }
        return target;
    }

    QOpenGLFramebufferObjectFormat fmt;
    fmt.setAttachment(wantDepth ? QOpenGLFramebufferObject::Depth
                                : QOpenGLFramebufferObject::NoAttachment);
    if (floatColor)
        fmt.setInternalTextureFormat(GL_RGBA16F);
    target.fbo = std::make_unique<QOpenGLFramebufferObject>(target.width, target.height, fmt);
    return target;
}

void GlRuntime::releaseTarget(GlTarget &&target)
{
    if (!target.isValid())
        return;

    // Count both the color texture and (when present) the depth attachment.
    const size_t bytes = size_t(target.width) * size_t(target.height)
                         * targetBytesPerPixel(target.hasDepth, target.floatColor);
    const size_t maxTargets = size_t(qMax(1, drift::tuning::targetPoolMax.load(std::memory_order_relaxed)));
    const size_t maxBytes = size_t(qMax(0, drift::tuning::targetPoolMiB.load(std::memory_order_relaxed)))
                            * size_t(drift::tuning::kMiB);
    if (maxBytes > 0 && bytes > maxBytes)
        return;

    const uint64_t key = targetPoolKey(target.width, target.height, target.hasDepth, target.floatColor);
    const auto entryBytes = [](const QOpenGLFramebufferObject *fbo) {
        const bool depth = fbo->format().attachment() != QOpenGLFramebufferObject::NoAttachment;
        const bool floatColor = fbo->format().internalTextureFormat() == GLenum(GL_RGBA16F);
        return size_t(fbo->width()) * size_t(fbo->height()) * targetBytesPerPixel(depth, floatColor);
    };
    while (!m_targetPool.empty()
           && (m_pooledTargets >= maxTargets
               || (maxBytes > 0 && m_pooledTargetBytes + bytes > maxBytes))) {
        // Idle targets of other sizes are the likeliest to be dead weight (the preview resized or
        // the canvas changed), so drop the largest of those first; otherwise one of our own size.
        auto victim = m_targetPool.end();
        size_t victimBytes = 0;
        for (auto it = m_targetPool.begin(); it != m_targetPool.end(); ++it) {
            if (it->first == key)
                continue;
            const size_t b = entryBytes(it->second.get());
            if (victim == m_targetPool.end() || b > victimBytes) {
                victim = it;
                victimBytes = b;
            }
        }
        if (victim == m_targetPool.end())
            victim = m_targetPool.find(key);
        m_pooledTargetBytes -= entryBytes(victim->second.get());
        m_targetPool.erase(victim);
        --m_pooledTargets;
    }

    m_targetPool.emplace(key, std::move(target.fbo));
    ++m_pooledTargets;
    m_pooledTargetBytes += bytes;
}

QImage GlRuntime::readTarget(const GlTarget &target)
{
    if (!target.isValid())
        return {};
    if (auto *gl = functions())
        gl->glFinish();
    return target.fbo->toImage(false).convertToFormat(QImage::Format_RGBA8888);
}

QImage GlRuntime::readStraightTarget(const GlTarget &target)
{
    if (!target.isValid())
        return {};
    if (auto *gl = functions())
        gl->glFinish();
    QImage image = target.fbo->toImage(false);
    if (image.format() == QImage::Format_RGBA8888_Premultiplied)
        image.reinterpretAsFormat(QImage::Format_RGBA8888);
    else if (image.format() == QImage::Format_ARGB32_Premultiplied)
        image.reinterpretAsFormat(QImage::Format_ARGB32);
    return image.convertToFormat(QImage::Format_RGBA8888);
}

void GlRuntime::destroyExportNv12State()
{
    for (int i = 0; i < kExportNv12Slots; ++i)
        destroyExportNv12Slot(i);
}

void GlRuntime::unregisterExportCudaResources(int slot)
{
#if !defined(Q_OS_MACOS)
    if (slot < 0 || slot >= kExportNv12Slots)
        return;
    ExportNv12Slot &s = m_exportNv12[slot];
    CudaGlApi &api = cudaGlApi();
    if (api.ok && (s.cudaY || s.cudaUv)) {
        // From the context they were registered in, for the same reason the import side does:
        // CUDA refuses an unregister from anywhere else and the registration would leak.
        CUcontext owner = nullptr;
        if (s.cudaDevice) {
            const auto *device = reinterpret_cast<const AVHWDeviceContext *>(s.cudaDevice->data);
            if (device && device->hwctx)
                owner = *reinterpret_cast<CUcontext const *>(device->hwctx);
        }
        const bool pushed = owner && api.cuCtxPushCurrent(owner) == kCuSuccess;
        if (s.cudaY)
            api.cuGraphicsUnregisterResource(static_cast<CUgraphicsResource>(s.cudaY));
        if (s.cudaUv)
            api.cuGraphicsUnregisterResource(static_cast<CUgraphicsResource>(s.cudaUv));
        if (pushed) {
            CUcontext popped = nullptr;
            api.cuCtxPopCurrent(&popped);
        }
    }
    s.cudaY = nullptr;
    s.cudaUv = nullptr;
    av_buffer_unref(&s.cudaDevice);
#else
    Q_UNUSED(slot);
#endif
}

void GlRuntime::destroyExportNv12Slot(int slot)
{
    if (slot < 0 || slot >= kExportNv12Slots)
        return;
    unregisterExportCudaResources(slot);
    auto *gl = functions();
    ExportNv12Slot &s = m_exportNv12[slot];
    if (gl) {
        if (s.fence) {
            gl->glDeleteSync(s.fence);
            s.fence = nullptr;
        }
        if (s.pbo)
            gl->glDeleteBuffers(1, &s.pbo);
        if (s.yFbo)
            gl->glDeleteFramebuffers(1, &s.yFbo);
        if (s.uvFbo)
            gl->glDeleteFramebuffers(1, &s.uvFbo);
        if (s.yTex)
            gl->glDeleteTextures(1, &s.yTex);
        if (s.uvTex)
            gl->glDeleteTextures(1, &s.uvTex);
    }
    s = ExportNv12Slot{};
}

bool GlRuntime::ensureExportNv12Slot(QOpenGLExtraFunctions *gl, int slot, int width, int height)
{
    if (!gl || slot < 0 || slot >= kExportNv12Slots || width < 2 || height < 2 || (width % 2)
        || (height % 2))
        return false;

    ExportNv12Slot &s = m_exportNv12[slot];
    const GLsizeiptr pboBytes = GLsizeiptr(width) * height + GLsizeiptr(width) * (height / 2);
    if (s.yTex && s.uvTex && s.yFbo && s.uvFbo && s.pbo && s.width == width && s.height == height)
        return true;

    auto deleteTex = [gl](GLuint &t) {
        if (t) {
            gl->glDeleteTextures(1, &t);
            t = 0;
        }
    };
    auto deleteFbo = [gl](GLuint &f) {
        if (f) {
            gl->glDeleteFramebuffers(1, &f);
            f = 0;
        }
    };
    // The textures below are about to be deleted and remade, so any CUDA registration naming
    // them has to go first.
    unregisterExportCudaResources(slot);
    if (s.fence) {
        gl->glDeleteSync(s.fence);
        s.fence = nullptr;
    }
    if (s.pbo) {
        gl->glDeleteBuffers(1, &s.pbo);
        s.pbo = 0;
    }
    deleteFbo(s.yFbo);
    deleteFbo(s.uvFbo);
    deleteTex(s.yTex);
    deleteTex(s.uvTex);
    s.width = 0;
    s.height = 0;

    auto makePlane = [gl](GLuint *tex, GLuint *fbo, GLenum internal, GLenum format, int w, int h) {
        gl->glGenTextures(1, tex);
        gl->glBindTexture(GL_TEXTURE_2D, *tex);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal), w, h, 0, format, GL_UNSIGNED_BYTE, nullptr);

        gl->glGenFramebuffers(1, fbo);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
        const GLenum status = gl->glCheckFramebufferStatus(GL_FRAMEBUFFER);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        gl->glBindTexture(GL_TEXTURE_2D, 0);
        return status == GL_FRAMEBUFFER_COMPLETE && *tex && *fbo;
    };

    if (!makePlane(&s.yTex, &s.yFbo, GL_R8, GL_RED, width, height)
        || !makePlane(&s.uvTex, &s.uvFbo, GL_RG8, GL_RG, width / 2, height / 2)) {
        destroyExportNv12Slot(slot);
        return false;
    }

    gl->glGenBuffers(1, &s.pbo);
    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, s.pbo);
    gl->glBufferData(GL_PIXEL_PACK_BUFFER, pboBytes, nullptr, GL_STREAM_READ);
    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    if (!s.pbo)
        return false;

    s.width = width;
    s.height = height;
    return true;
}

bool GlRuntime::packCanvasToNv12Slot(const GlTarget &canvas, int outW, int outH, int slot,
                                     bool readback)
{
    auto *gl = functions();
    if (!gl || !canvas.isValid() || !ensureExportNv12Slot(gl, slot, outW, outH))
        return false;

    ExportNv12Slot &s = m_exportNv12[slot];
    if (s.fence) {
        gl->glClientWaitSync(s.fence, GL_SYNC_FLUSH_COMMANDS_BIT, GLuint64(1'000'000'000));
        gl->glDeleteSync(s.fence);
        s.fence = nullptr;
    }

    auto drawPlane = [&](QOpenGLShaderProgram *program, GLuint fbo, int w, int h) {
        if (!program)
            return false;
        gl->glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl->glViewport(0, 0, w, h);
        gl->glDisable(GL_BLEND);
        program->bind();
        program->setUniformValue("u_src", 0);
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, canvas.texture());
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glBindVertexArray(vao);
        gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl->glBindVertexArray(0);
        program->release();
        gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    };

    QOpenGLShaderProgram *yProg =
        builtinProgram(QStringLiteral("__rgba_to_y__"), kQuadVertexShader, kRgbaToYFragShader);
    QOpenGLShaderProgram *uvProg =
        builtinProgram(QStringLiteral("__rgba_to_uv__"), kQuadVertexShader, kRgbaToUvFragShader);
    if (!drawPlane(yProg, s.yFbo, outW, outH) || !drawPlane(uvProg, s.uvFbo, outW / 2, outH / 2))
        return false;

    if (!readback) {
        // cuGraphicsMapResources orders itself after the GL work already issued on this
        // context, so the flush is all the synchronisation copyNv12SlotToCuda needs. No fence:
        // nothing on the GL side waits for these planes again until the next pack, and that
        // pack is ordered behind the unmap by the same rule.
        gl->glFlush();
        return true;
    }

    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, s.pbo);
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 1);
    gl->glPixelStorei(GL_PACK_ROW_LENGTH, 0);

    gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, s.yFbo);
    gl->glReadPixels(0, 0, outW, outH, GL_RED, GL_UNSIGNED_BYTE, nullptr);

    gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, s.uvFbo);
    gl->glReadPixels(0, 0, outW / 2, outH / 2, GL_RG, GL_UNSIGNED_BYTE,
                     reinterpret_cast<void *>(GLintptr(outW) * outH));

    gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);

    gl->glFlush();
    s.fence = gl->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    return s.fence != nullptr;
}

bool GlRuntime::copyNv12SlotToCuda(int slot, AVFrame *dst)
{
#if defined(Q_OS_MACOS)
    Q_UNUSED(slot);
    Q_UNUSED(dst);
    return false;
#else
    if (slot < 0 || slot >= kExportNv12Slots || !dst || dst->format != AV_PIX_FMT_CUDA
        || !cudaSwFormatIsNv12(dst))
        return false;

    ExportNv12Slot &s = m_exportNv12[slot];
    if (!s.yTex || !s.uvTex || s.width < 2 || s.height < 2 || dst->width != s.width
        || dst->height != s.height)
        return false;

    CudaGlApi &api = cudaGlApi();
    if (!api.ok)
        return false;

    CUcontext ctx = nullptr;
    CUstream stream = nullptr;
    if (!cudaContextOf(dst, &ctx, &stream))
        return false;
    if (api.cuCtxPushCurrent(ctx) != kCuSuccess)
        return false;

    const AVBufferRef *frameDevice =
        reinterpret_cast<const AVHWFramesContext *>(dst->hw_frames_ctx->data)->device_ref;
    if (s.cudaDevice && frameDevice && s.cudaDevice->data != frameDevice->data)
        unregisterExportCudaResources(slot);

    bool ok = false;
    if (!s.cudaY || !s.cudaUv) {
        CUgraphicsResource yRes = nullptr;
        CUgraphicsResource uvRes = nullptr;
        // Read-only: CUDA never writes these, and telling it so lets the driver skip the
        // write-back it would otherwise have to assume on unmap.
        CUresult rc =
            api.cuGraphicsGLRegisterImage(&yRes, s.yTex, GL_TEXTURE_2D, kCuRegisterReadOnly);
        if (rc == kCuSuccess)
            rc = api.cuGraphicsGLRegisterImage(&uvRes, s.uvTex, GL_TEXTURE_2D, kCuRegisterReadOnly);
        if (rc == kCuSuccess) {
            s.cudaY = yRes;
            s.cudaUv = uvRes;
            s.cudaDevice = frameDevice ? av_buffer_ref(frameDevice) : nullptr;
        } else {
            if (yRes)
                api.cuGraphicsUnregisterResource(yRes);
            if (uvRes)
                api.cuGraphicsUnregisterResource(uvRes);
        }
    }

    if (s.cudaY && s.cudaUv) {
        CUgraphicsResource resources[2] = {static_cast<CUgraphicsResource>(s.cudaY),
                                           static_cast<CUgraphicsResource>(s.cudaUv)};
        if (api.cuGraphicsMapResources(2, resources, stream) == kCuSuccess) {
            CUarray yArray = nullptr;
            CUarray uvArray = nullptr;
            CUresult rc = api.cuGraphicsSubResourceGetMappedArray(&yArray, resources[0], 0, 0);
            if (rc == kCuSuccess)
                rc = api.cuGraphicsSubResourceGetMappedArray(&uvArray, resources[1], 0, 0);
            bool copied = false;
            if (rc == kCuSuccess && yArray && uvArray) {
                // The UV texture is RG8 at half size: width/2 texels of two bytes is width
                // bytes a row, over half the rows.
                rc = queueCudaPlaneReadback(api, stream, dst->data[0],
                                            size_t(qMax(0, dst->linesize[0])), yArray,
                                            size_t(s.width), size_t(s.height));
                if (rc == kCuSuccess)
                    rc = queueCudaPlaneReadback(api, stream, dst->data[1],
                                                size_t(qMax(0, dst->linesize[1])), uvArray,
                                                size_t(s.width), size_t(s.height / 2));
                copied = rc == kCuSuccess;
            }
            api.cuGraphicsUnmapResources(2, resources, stream);
            // Both copies are queued on the frame's stream; the encoder reads the surface from
            // elsewhere, so wait for them here rather than hand it over mid-flight.
            ok = copied && api.cuStreamSynchronize(stream) == kCuSuccess;
        }
    }

    CUcontext popped = nullptr;
    api.cuCtxPopCurrent(&popped);
    return ok;
#endif
}

bool GlRuntime::mapNv12Slot(int slot, uint8_t *y, int yStride, uint8_t *uv, int uvStride, int width,
                            int height)
{
    auto *gl = functions();
    if (!gl || !y || !uv || yStride < width || uvStride < width || slot < 0
        || slot >= kExportNv12Slots)
        return false;

    ExportNv12Slot &s = m_exportNv12[slot];
    if (!s.pbo || s.width != width || s.height != height)
        return false;

    if (s.fence) {
        const GLenum wait =
            gl->glClientWaitSync(s.fence, GL_SYNC_FLUSH_COMMANDS_BIT, GLuint64(1'000'000'000));
        gl->glDeleteSync(s.fence);
        s.fence = nullptr;
        if (wait == GL_WAIT_FAILED)
            return false;
    }

    const GLsizeiptr yBytes = GLsizeiptr(width) * height;
    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, s.pbo);
    auto *mapped = static_cast<const uint8_t *>(
        gl->glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, yBytes + GLsizeiptr(width) * (height / 2),
                             GL_MAP_READ_BIT));
    if (!mapped) {
        gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        return false;
    }

    const uint8_t *srcY = mapped;
    const uint8_t *srcUv = mapped + yBytes;
    for (int row = 0; row < height; ++row)
        memcpy(y + row * yStride, srcY + row * width, size_t(width));
    for (int row = 0; row < height / 2; ++row)
        memcpy(uv + row * uvStride, srcUv + row * width, size_t(width));

    gl->glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    gl->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    return true;
}

bool GlRuntime::waitPresentFence(int slotIndex, GLuint64 timeoutNs)
{
    if (slotIndex < 0 || slotIndex >= kPresentStreams * kPresentRingSize)
        return false;
    GLsync &fence = m_presentFence[slotIndex];
    if (!fence)
        return true;
    auto *gl = functions();
    if (!gl) {
        fence = nullptr;
        return true;
    }
    // Only wait for this slot's prior publish — not the whole GPU pipeline.
    const GLenum result = gl->glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, timeoutNs);
    if (result == GL_TIMEOUT_EXPIRED)
        return false;
    // Anything else consumed the fence, including GL_WAIT_FAILED. Report the slot as
    // reusable: the sync object is gone either way, so refusing it would take the slot
    // out of the ring for good and a broken driver would stall the preview permanently.
    gl->glDeleteSync(fence);
    fence = nullptr;
    return true;
}

GlTarget &GlRuntime::preparePresentSlot(int slotIndex, int width, int height)
{
    GlTarget &slot = m_presentRing[slotIndex];
    const int stream = slotIndex / kPresentRingSize;
    m_presentNext[stream] = (slotIndex % kPresentRingSize + 1) % kPresentRingSize;
    if (!slot.isValid() || slot.width != width || slot.height != height) {
        QOpenGLFramebufferObjectFormat fmt;
        fmt.setAttachment(QOpenGLFramebufferObject::NoAttachment);
        // Retire rather than destroy: the scene graph may still be drawing the texture that
        // belongs to this FBO, and freeing the name here is what turns an adaptive-quality
        // rescale into a black frame. markPresentReady collects it once no node can hold it.
        if (slot.fbo)
            m_retiredPresent.push_back({stream, m_presentPublished[stream], std::move(slot.fbo)});
        slot.fbo = std::make_unique<QOpenGLFramebufferObject>(width, height, fmt);
        slot.width = width;
        slot.height = height;
    }
    return slot;
}

void GlRuntime::destroyImageUploadCache()
{
    auto *gl = functions();
    for (CachedUpload &entry : m_imageUploadLru) {
        if (gl && entry.texture)
            gl->glDeleteTextures(1, &entry.texture);
        entry.texture = 0;
    }
    m_imageUploadLru.clear();
    m_imageUploadIndex.clear();
    m_imageUploadBytes = 0;
}

#if defined(DRIFT_ANDROID_AHB_IMPORT)
namespace {

// EGL for the AHardwareBuffer import. Deliberately not shared with the VAAPI block above: that
// one is compiled out on Android, and reproducing three typedefs is cheaper than making a
// Linux-only path build here. Entry points come from QOpenGLContext rather than a link against
// libEGL, so nothing new is added to the .so's dependencies.
using EglDisplay = void *;
using EglImage = void *;
using EglClientBuffer = void *;

constexpr int kEglExtensionsQuery = 0x3055;
constexpr int kEglNoneAttrib = 0x3038;

struct AndroidEglApi
{
    bool ok = false;
    EglDisplay (*eglGetCurrentDisplay)() = nullptr;
    const char *(*eglQueryString)(EglDisplay, int) = nullptr;
    EglClientBuffer (*eglGetNativeClientBufferANDROID)(const AHardwareBuffer *) = nullptr;
    EglImage (*eglCreateImageKHR)(EglDisplay, void *, unsigned int, EglClientBuffer,
                                  const int *) = nullptr;
    unsigned int (*eglDestroyImageKHR)(EglDisplay, EglImage) = nullptr;
    void (*glEGLImageTargetTexture2DOES)(unsigned int, EglImage) = nullptr;
};

const AndroidEglApi &androidEglApi()
{
    static AndroidEglApi api = [] {
        AndroidEglApi out;
        QOpenGLContext *ctx = QOpenGLContext::currentContext();
        if (!ctx)
            return out;
        const auto resolve = [ctx](const char *name) { return ctx->getProcAddress(name); };
        out.eglGetCurrentDisplay =
            reinterpret_cast<decltype(out.eglGetCurrentDisplay)>(resolve("eglGetCurrentDisplay"));
        out.eglQueryString =
            reinterpret_cast<decltype(out.eglQueryString)>(resolve("eglQueryString"));
        out.eglGetNativeClientBufferANDROID =
            reinterpret_cast<decltype(out.eglGetNativeClientBufferANDROID)>(
                resolve("eglGetNativeClientBufferANDROID"));
        out.eglCreateImageKHR =
            reinterpret_cast<decltype(out.eglCreateImageKHR)>(resolve("eglCreateImageKHR"));
        out.eglDestroyImageKHR =
            reinterpret_cast<decltype(out.eglDestroyImageKHR)>(resolve("eglDestroyImageKHR"));
        out.glEGLImageTargetTexture2DOES =
            reinterpret_cast<decltype(out.glEGLImageTargetTexture2DOES)>(
                resolve("glEGLImageTargetTexture2DOES"));
        out.ok = out.eglGetCurrentDisplay && out.eglQueryString
            && out.eglGetNativeClientBufferANDROID && out.eglCreateImageKHR
            && out.eglDestroyImageKHR && out.glEGLImageTargetTexture2DOES;
        return out;
    }();
    return api;
}

void logMediaCodecImportOnce(const char *reason)
{
    static std::once_flag once;
    std::call_once(once, [reason] {
        qWarning("GlRuntime: MediaCodec zero-copy import unavailable (%s)", reason);
    });
}

} // namespace
#endif // DRIFT_ANDROID_AHB_IMPORT

void GlRuntime::destroyVideoUploadState()
{
    m_videoSourceLru.clear();
    auto *gl = functions();
    releaseUploadSlots(gl);
    if (gl) {
#if defined(Q_OS_WIN)
        if (m_d3d11)
            m_d3d11->release(gl);
#endif
        if (m_videoRgba) {
            gl->glDeleteTextures(1, &m_videoRgba);
            m_videoRgba = 0;
        }
        if (m_importY) {
            gl->glDeleteTextures(1, &m_importY);
            m_importY = 0;
        }
        if (m_importUV) {
            gl->glDeleteTextures(1, &m_importUV);
            m_importUV = 0;
        }
#if defined(DRIFT_ANDROID_AHB_IMPORT)
        if (m_mcTexture) {
            gl->glDeleteTextures(1, &m_mcTexture);
            m_mcTexture = 0;
        }
        // The EGLImages outlive the texture they were last bound to, so they are destroyed here
        // rather than per frame. The gralloc buffers themselves belong to the AImages and go when
        // the decoder's frames do.
        if (!m_mcImageCache.empty()) {
            const AndroidEglApi &api = androidEglApi();
            if (api.ok) {
                if (EglDisplay egl = api.eglGetCurrentDisplay()) {
                    for (const auto &entry : m_mcImageCache)
                        api.eglDestroyImageKHR(egl, entry.second);
                }
            }
            m_mcImageCache.clear();
        }
#endif
        for (int i = 0; i < kVideoPboCount; ++i) {
            if (m_videoPboFence[i]) {
                gl->glDeleteSync(m_videoPboFence[i]);
                m_videoPboFence[i] = nullptr;
            }
        }
        if (m_videoPbo[0]) {
            gl->glDeleteBuffers(kVideoPboCount, m_videoPbo);
            for (int i = 0; i < kVideoPboCount; ++i)
                m_videoPbo[i] = 0;
        }
    }
    m_videoTexW = 0;
    m_videoTexH = 0;
    m_videoRgbaW = 0;
    m_videoRgbaH = 0;
    m_videoPboIndex = 0;
    m_hwImportStaging.reset();
    m_importNv12.reset();
    m_importSws.reset();
}

void GlRuntime::stashCurrentUploadSlot()
{
    if (m_currentUploadSlot < 0 || m_currentUploadSlot >= int(m_uploadSlots.size()))
        return;
    VideoUploadSlot &slot = m_uploadSlots[static_cast<std::size_t>(m_currentUploadSlot)];
    slot.cudaY = m_cudaYResource;
    slot.cudaUv = m_cudaUvResource;
    slot.cudaDevice = m_cudaResourceDevice;
    slot.cudaW = m_cudaTexW;
    slot.cudaH = m_cudaTexH;
}

void GlRuntime::selectUploadSlot(int index)
{
    stashCurrentUploadSlot();
    m_currentUploadSlot = index;
    if (index < 0) {
        m_videoY = m_videoUV = 0;
        m_videoTexW = m_videoTexH = 0;
        m_cudaYResource = m_cudaUvResource = nullptr;
        m_cudaResourceDevice = nullptr;
        m_cudaTexW = m_cudaTexH = 0;
        return;
    }
    VideoUploadSlot &slot = m_uploadSlots[static_cast<std::size_t>(index)];
    slot.lastUse = ++m_uploadUseCounter;
    m_videoY = slot.y;
    m_videoUV = slot.uv;
    m_videoTexW = slot.w;
    m_videoTexH = slot.h;
    m_cudaYResource = slot.cudaY;
    m_cudaUvResource = slot.cudaUv;
    m_cudaResourceDevice = slot.cudaDevice;
    m_cudaTexW = slot.cudaW;
    m_cudaTexH = slot.cudaH;
}

void GlRuntime::releaseUploadSlot(QOpenGLExtraFunctions *gl, int index)
{
    // Unregistering works on the current view, so make this slot current for it.
    selectUploadSlot(index);
    unregisterCudaResources();
    VideoUploadSlot &slot = m_uploadSlots[static_cast<std::size_t>(index)];
    if (gl) {
        if (slot.y)
            gl->glDeleteTextures(1, &slot.y);
        if (slot.uv)
            gl->glDeleteTextures(1, &slot.uv);
    }
    m_currentUploadSlot = -1;
    m_uploadSlots.erase(m_uploadSlots.begin() + index);
    selectUploadSlot(-1);
}

void GlRuntime::releaseUploadSlots(QOpenGLExtraFunctions *gl)
{
    while (!m_uploadSlots.empty())
        releaseUploadSlot(gl, int(m_uploadSlots.size()) - 1);
}

bool GlRuntime::ensureVideoUploadTextures(QOpenGLExtraFunctions *gl, int width, int height)
{
    if (!gl || width < 2 || height < 2 || (width % 2) || (height % 2))
        return false;

    // The least recently used slot of this size, or a new one while there are fewer than
    // kUploadSlotsPerSize of them.
    int sameSize = 0;
    int oldest = -1;
    for (int i = 0; i < int(m_uploadSlots.size()); ++i) {
        const VideoUploadSlot &slot = m_uploadSlots[static_cast<std::size_t>(i)];
        if (slot.w != width || slot.h != height)
            continue;
        ++sameSize;
        if (oldest < 0 || slot.lastUse < m_uploadSlots[static_cast<std::size_t>(oldest)].lastUse)
            oldest = i;
    }
    if (sameSize >= kUploadSlotsPerSize) {
        selectUploadSlot(oldest);
        return true;
    }

    if (int(m_uploadSlots.size()) >= kMaxUploadSlots) {
        int evict = 0;
        for (int i = 1; i < int(m_uploadSlots.size()); ++i) {
            if (m_uploadSlots[static_cast<std::size_t>(i)].lastUse
                < m_uploadSlots[static_cast<std::size_t>(evict)].lastUse)
                evict = i;
        }
        releaseUploadSlot(gl, evict);
    }

    selectUploadSlot(-1);
    m_uploadSlots.push_back(VideoUploadSlot{});
    m_currentUploadSlot = int(m_uploadSlots.size()) - 1;

    gl->glGenTextures(1, &m_videoY);
    gl->glBindTexture(GL_TEXTURE_2D, m_videoY);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);

    gl->glGenTextures(1, &m_videoUV);
    gl->glBindTexture(GL_TEXTURE_2D, m_videoUV);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, width / 2, height / 2, 0, GL_RG, GL_UNSIGNED_BYTE,
                     nullptr);

    m_videoTexW = width;
    m_videoTexH = height;
    VideoUploadSlot &slot = m_uploadSlots[static_cast<std::size_t>(m_currentUploadSlot)];
    slot.y = m_videoY;
    slot.uv = m_videoUV;
    slot.w = width;
    slot.h = height;
    slot.lastUse = ++m_uploadUseCounter;
    return m_videoY != 0 && m_videoUV != 0;
}

bool GlRuntime::ensureVideoRgbaTexture(QOpenGLExtraFunctions *gl, int width, int height)
{
    if (!gl || width < 1 || height < 1)
        return false;
    if (m_videoRgba && m_videoRgbaW == width && m_videoRgbaH == height)
        return true;

    if (m_videoRgba)
        gl->glDeleteTextures(1, &m_videoRgba);
    m_videoRgba = 0;

    gl->glGenTextures(1, &m_videoRgba);
    gl->glBindTexture(GL_TEXTURE_2D, m_videoRgba);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);

    m_videoRgbaW = width;
    m_videoRgbaH = height;
    return m_videoRgba != 0;
}

bool GlRuntime::uploadPlanePbo(QOpenGLExtraFunctions *gl, GLuint texture, int texW, int texH,
                               GLenum internalFormat, GLenum format, const uint8_t *src, int srcPitch,
                               int packedWidth)
{
    Q_UNUSED(internalFormat);
    if (!gl || !texture || !src || texW <= 0 || texH <= 0 || packedWidth <= 0 || srcPitch <= 0)
        return false;
    const qsizetype packed = qsizetype(packedWidth) * texH;
    if (!m_videoPbo[0])
        gl->glGenBuffers(kVideoPboCount, m_videoPbo);
    const int index = m_videoPboIndex;
    m_videoPboIndex = (m_videoPboIndex + 1) % kVideoPboCount;
    if (!waitVideoPboFence(gl, index))
        return false;
    const GLuint pbo = m_videoPbo[index];
    gl->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    gl->glBufferData(GL_PIXEL_UNPACK_BUFFER, packed, nullptr, GL_STREAM_DRAW);
    void *dst = gl->glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, packed,
                                     GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    if (!dst) {
        gl->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        return false;
    }
    if (srcPitch == packedWidth) {
        memcpy(dst, src, size_t(packed));
    } else {
        auto *out = static_cast<uint8_t *>(dst);
        const int rowBytes = qMin(packedWidth, srcPitch);
        for (int y = 0; y < texH; ++y)
            memcpy(out + size_t(y) * size_t(packedWidth), src + size_t(y) * size_t(srcPitch), size_t(rowBytes));
    }
    gl->glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, texW, texH, format, GL_UNSIGNED_BYTE, nullptr);
    gl->glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    m_videoPboFence[index] = gl->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    return true;
}

bool GlRuntime::waitVideoPboFence(QOpenGLExtraFunctions *gl, int index)
{
    if (!gl || index < 0 || index >= kVideoPboCount)
        return false;
    GLsync &fence = m_videoPboFence[index];
    if (!fence)
        return true;
    const GLenum result =
        gl->glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, GLuint64(1'000'000'000));
    gl->glDeleteSync(fence);
    fence = nullptr;
    return result != GL_TIMEOUT_EXPIRED && result != GL_WAIT_FAILED;
}

bool GlRuntime::waitLatestVideoUploads(QOpenGLExtraFunctions *gl, int count)
{
    if (!gl || count <= 0)
        return count <= 0;
    for (int n = 1; n <= count; ++n) {
        const int index = (m_videoPboIndex - n + kVideoPboCount) % kVideoPboCount;
        if (!waitVideoPboFence(gl, index))
            return false;
    }
    return true;
}

void GlRuntime::unregisterCudaResources()
{
#if !defined(Q_OS_MACOS)
    CudaGlApi &api = cudaGlApi();
    if (api.ok && (m_cudaYResource || m_cudaUvResource)) {
        // From the context they were registered in. Callers may have another one current —
        // importCudaNv12 has the incoming frame's pushed — and CUDA refuses an unregister from the
        // wrong context, which would leak the registration.
        CUcontext owner = nullptr;
        if (m_cudaResourceDevice) {
            const auto *device = reinterpret_cast<const AVHWDeviceContext *>(m_cudaResourceDevice->data);
            if (device && device->hwctx)
                owner = *reinterpret_cast<CUcontext const *>(device->hwctx);
        }
        const bool pushed = owner && api.cuCtxPushCurrent(owner) == kCuSuccess;
        if (m_cudaYResource)
            api.cuGraphicsUnregisterResource(static_cast<CUgraphicsResource>(m_cudaYResource));
        if (m_cudaUvResource)
            api.cuGraphicsUnregisterResource(static_cast<CUgraphicsResource>(m_cudaUvResource));
        if (pushed) {
            CUcontext popped = nullptr;
            api.cuCtxPopCurrent(&popped);
        }
    }
    m_cudaYResource = nullptr;
    m_cudaUvResource = nullptr;
    av_buffer_unref(&m_cudaResourceDevice);
    m_cudaTexW = 0;
    m_cudaTexH = 0;
#endif
}

// NVDEC surface -> the same R8 + RG8 pair the convert shader samples, GPU to GPU. Replaces a
// full av_hwframe_transfer_data download and PBO re-upload of every displayed frame.
//
// This was disabled for black flicker on NVIDIA. Two things were wrong: the copy ran on the
// null stream while map/unmap ran on FFmpeg's non-blocking decoder stream, and it went through
// the v1 cuMemcpy2D entry point with a v2-layout descriptor. Both are fixed above; the failure
// flag below stays sticky so any driver that still refuses drops back to the transfer path for
// the rest of the session rather than flickering.
bool GlRuntime::importCudaNv12(QOpenGLExtraFunctions *gl, const AVFrame *frame)
{
#if defined(Q_OS_MACOS)
    Q_UNUSED(gl);
    Q_UNUSED(frame);
    return false;
#else
    if (m_cudaImportFailed || !gl || !frame || frame->format != AV_PIX_FMT_CUDA
        || !cudaSwFormatIsNv12(frame))
        return false;

    // CUDA can only register GL textures that live on its own GPU. On a hybrid laptop compositing
    // on the integrated GPU the registration below cannot succeed, and it would run inside FFmpeg's
    // CUDA context — the one NVDEC is decoding on — so it is not attempted at all. Decided once:
    // the GL context does not move between GPUs within a session.
    if (m_cudaGlVendorOk < 0) {
        const char *vendor = reinterpret_cast<const char *>(gl->glGetString(GL_VENDOR));
        m_cudaGlVendorOk = (vendor && strstr(vendor, "NVIDIA")) ? 1 : 0;
        if (!m_cudaGlVendorOk) {
            noteZeroCopyDecline(
                QStringLiteral("OpenGL renders on %1; CUDA interop needs OpenGL on the NVIDIA GPU")
                    .arg(vendor ? QString::fromUtf8(vendor) : QStringLiteral("an unknown GPU")));
        }
    }
    if (!m_cudaGlVendorOk) {
        m_cudaImportFailed = true;
        return false;
    }

    CudaGlApi &api = cudaGlApi();
    if (!api.ok) {
        noteZeroCopyDecline(QStringLiteral("the CUDA driver's GL interop entry points are unavailable"));
        m_cudaImportFailed = true;
        return false;
    }
    CUcontext ctx = nullptr;
    CUstream stream = nullptr;
    if (!cudaContextOf(frame, &ctx, &stream))
        return false;

    const int w = frame->width;
    const int h = frame->height;
    if (!ensureVideoUploadTextures(gl, w, h))
        return false;

    if (api.cuCtxPushCurrent(ctx) != kCuSuccess)
        return false;

    // ClipReader shares one CUDA device between readers, so this normally never changes. When it
    // does — an exporter's device, or a device recreated after a failure — the registrations made
    // under the old context cannot be mapped from this one (CUDA_ERROR_INVALID_HANDLE), which is
    // exactly what used to switch interop off for the whole session.
    const AVBufferRef *frameDevice =
        reinterpret_cast<const AVHWFramesContext *>(frame->hw_frames_ctx->data)->device_ref;
    const bool deviceChanged =
        m_cudaResourceDevice && frameDevice && m_cudaResourceDevice->data != frameDevice->data;

    bool ok = false;
    if (deviceChanged || m_cudaTexW != w || m_cudaTexH != h || !m_cudaYResource
        || !m_cudaUvResource) {
        unregisterCudaResources();
        CUgraphicsResource yRes = nullptr;
        CUgraphicsResource uvRes = nullptr;
        CUresult rc =
            api.cuGraphicsGLRegisterImage(&yRes, m_videoY, GL_TEXTURE_2D, kCuRegisterWriteDiscard);
        if (rc == kCuSuccess)
            rc = api.cuGraphicsGLRegisterImage(&uvRes, m_videoUV, GL_TEXTURE_2D,
                                               kCuRegisterWriteDiscard);
        if (rc == kCuSuccess) {
            m_cudaYResource = yRes;
            m_cudaUvResource = uvRes;
            m_cudaResourceDevice = frameDevice ? av_buffer_ref(frameDevice) : nullptr;
            m_cudaTexW = w;
            m_cudaTexH = h;
        } else {
            if (yRes)
                api.cuGraphicsUnregisterResource(yRes);
            if (uvRes)
                api.cuGraphicsUnregisterResource(uvRes);
            noteZeroCopyDecline(
                QStringLiteral("cuGraphicsGLRegisterImage failed (CUDA error %1)").arg(rc));
            m_cudaImportFailed = true;
        }
    }

    if (m_cudaYResource && m_cudaUvResource) {
        QString why;
        ok = copyCudaNv12ToTextures(api, stream, static_cast<CUgraphicsResource>(m_cudaYResource),
                                    static_cast<CUgraphicsResource>(m_cudaUvResource), frame, w, h,
                                    &why);
        if (ok) {
            m_cudaCopyFailures = 0;
        } else {
            // A copy failure is not the same answer as "this driver cannot do interop": a
            // registration made against another reader's context, or a map that lost a race
            // with the decoder, refuses one frame and succeeds on the next once the resources
            // are registered again. Latching the session off after the first of those is what
            // pushed every later frame onto the CPU path — and, when that failed too, dropped
            // the layer out of the composite, which is the black frame. Retry a few times.
            noteZeroCopyDecline(
                QStringLiteral("copying the NVDEC surface into GL textures failed: %1").arg(why));
            qWarning("GlRuntime: CUDA interop copy failed: %s", qUtf8Printable(why));
            unregisterCudaResources();
            if (++m_cudaCopyFailures >= kCudaCopyFailureLimit)
                m_cudaImportFailed = true;
        }
    }

    CUcontext popped = nullptr;
    api.cuCtxPopCurrent(&popped);
    return ok;
#endif
}

// The Windows counterpart of the VAAPI import below: the D3D11-decoded frame goes GPU to GPU into
// the Y/UV pair the convert shader samples, instead of av_hwframe_transfer_data plus a PBO upload.
// See D3d11GlInterop for why it takes a copy and two tiny draws on the D3D11 side.
bool GlRuntime::importD3d11Nv12(QOpenGLExtraFunctions *gl, const AVFrame *frame, GLuint *texY,
                                GLuint *texUV)
{
#if !defined(Q_OS_WIN)
    Q_UNUSED(gl);
    Q_UNUSED(frame);
    Q_UNUSED(texY);
    Q_UNUSED(texUV);
    return false;
#else
    if (m_d3d11ImportFailed || !gl || !frame || frame->format != AV_PIX_FMT_D3D11)
        return false;
    if (!drift::d3d11ZeroCopyEnabled()) {
        noteZeroCopyDecline(QStringLiteral(
            "D3D11 interop is turned off (preview/d3d11ZeroCopy or DRIFT_D3D11_ZEROCOPY)"));
        return false;
    }
    if (!m_d3d11)
        m_d3d11 = std::make_unique<D3d11GlInterop>();

    QString why;
    switch (m_d3d11->lock(gl, frame, texY, texUV, &why)) {
    case D3d11GlInterop::Result::Locked:
        return true;
    case D3d11GlInterop::Result::Declined:
        // A property of this frame, not of the machine: the next clip may import fine.
        if (!why.isEmpty())
            noteZeroCopyDecline(why);
        return false;
    case D3d11GlInterop::Result::Failed:
        break;
    }
    noteZeroCopyDecline(why);
    qWarning("GlRuntime: D3D11 zero-copy import unavailable (%s)", qUtf8Printable(why));
    m_d3d11ImportFailed = true;
    m_d3d11->release(gl);
    return false;
#endif
}

void GlRuntime::unlockD3d11Import()
{
#if defined(Q_OS_WIN)
    if (m_d3d11)
        m_d3d11->unlock();
#endif
}

bool GlRuntime::ensureImportTextureNames(QOpenGLExtraFunctions *gl)
{
    if (!gl)
        return false;
    if (m_importY && m_importUV)
        return true;

    // Lazily, not once at init: destroyVideoUploadState() deletes these, and releaseCaches()
    // calls it mid-session. Creating them up front would leave the next import binding name 0.
    for (GLuint *tex : {&m_importY, &m_importUV}) {
        if (*tex)
            continue;
        gl->glGenTextures(1, tex);
        gl->glBindTexture(GL_TEXTURE_2D, *tex);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    // No glTexImage2D: glEGLImageTargetTexture2DOES supplies the storage.
    return m_importY != 0 && m_importUV != 0;
}

// VAAPI surface -> dma-buf -> two EGLImages -> the same R8 + RG8 pair the convert shader already
// samples. Replaces an av_hwframe_transfer_data of the displayed frame on every Intel/AMD host.
#if defined(DRIFT_VAAPI_IMPORT)
namespace {

// Auto engages zero-copy only where the whole chain — surface export, dma-buf import and
// sampling — has been checked end to end. Everything else in this function can detect its own
// failure and fall back; sampling an imported surface wrongly cannot, because it produces a
// picture that looks like a decode bug. An unrecognised driver therefore stays on the PBO
// path instead of being guessed at. Users who want it anyway can still set it explicitly.
bool vaapiDriverIsVerified(VaEglApi &api, void *display, QOpenGLExtraFunctions *gl)
{
    if (!api.vaQueryVendorString || !display || !gl)
        return false;
    const char *vaVendor = api.vaQueryVendorString(display);
    if (!vaVendor || !strstr(vaVendor, "iHD"))
        return false;
    const char *renderer = reinterpret_cast<const char *>(gl->glGetString(GL_RENDERER));
    if (!renderer)
        return false;
    // Mesa's iris. i965, removed from Mesa in 22.0, reports "Mesa DRI Intel(R) ..." and has
    // never been through this path.
    return strstr(renderer, "Mesa") && strstr(renderer, "Intel") && !strstr(renderer, "DRI");
}

} // namespace
#endif // DRIFT_VAAPI_IMPORT


// Binds the gralloc buffer behind a latched MediaCodec frame as a GL external texture. No copy:
// the same memory the video block wrote is the memory the shader samples.
//
// Every failure here is sticky and process-wide, which is stronger than the VAAPI path's
// per-frame fallback — and it has to be. VAAPI can always fall back to ensureSoftwareNv12 for the
// frame in flight; there is no equivalent for an opaque gralloc handle, so a frame that cannot be
// imported is simply lost. The recovery is that ClipReader stops opening surface-mode decoders,
// which costs one or two dropped preview frames on a device that cannot do this, once.
bool GlRuntime::importMediaCodecImage(QOpenGLExtraFunctions *gl, const AVFrame *frame,
                                      GLuint *texture, QVector4D *crop)
{
#ifndef DRIFT_ANDROID_AHB_IMPORT
    Q_UNUSED(gl);
    Q_UNUSED(frame);
    Q_UNUSED(texture);
    Q_UNUSED(crop);
    return false;
#else
    const auto fail = [this](const char *why) {
        logMediaCodecImportOnce(why);
        m_mcImportFailed = true;
        ClipReader::noteMediaCodecImportFailure();
        return false;
    };

    if (m_mcImportFailed || !gl || !frame || !texture || !crop)
        return false;
    if (frame->format != AV_PIX_FMT_MEDIACODEC || !frame->buf[0])
        return false;

    auto *latched = reinterpret_cast<drift::LatchedMediaCodecImage *>(frame->buf[0]->data);
    if (!latched || !latched->buffer)
        return false;

    const AndroidEglApi &api = androidEglApi();
    if (!api.ok)
        return fail("EGL/GLES entry points missing");

    EglDisplay egl = api.eglGetCurrentDisplay();
    if (!egl)
        return fail("no current EGL display");

    // ESSL1's GL_OES_EGL_image_external is not enough: the shader is #version 300 es, which needs
    // the _essl3 variant. Some older Mali and Adreno drivers expose only the ESSL1 one, and
    // declining there is correct rather than a bug.
    static int extensionsOk = -1;
    if (extensionsOk < 0) {
        const char *glExts = reinterpret_cast<const char *>(gl->glGetString(GL_EXTENSIONS));
        const char *eglExts = api.eglQueryString(egl, kEglExtensionsQuery);
        extensionsOk = (glExts && strstr(glExts, "GL_OES_EGL_image_external_essl3") && eglExts
                        && strstr(eglExts, "EGL_ANDROID_image_native_buffer")
                        && strstr(eglExts, "EGL_ANDROID_get_native_client_buffer"))
            ? 1
            : 0;
    }
    if (extensionsOk == 0)
        return fail("GL_OES_EGL_image_external_essl3 or EGL_ANDROID_image_native_buffer missing");

    // Gralloc hands the same small set of buffers round, so this is a hit almost every frame and
    // saves a driver image allocation each time.
    EglImage image = nullptr;
    for (const auto &entry : m_mcImageCache) {
        if (entry.first == latched->buffer) {
            image = entry.second;
            break;
        }
    }
    if (!image) {
        EglClientBuffer client = api.eglGetNativeClientBufferANDROID(latched->buffer);
        if (!client)
            return fail("eglGetNativeClientBufferANDROID returned null");
        const int attribs[] = {EGL_IMAGE_PRESERVED_KHR, 1, kEglNoneAttrib};
        image = api.eglCreateImageKHR(egl, nullptr, EGL_NATIVE_BUFFER_ANDROID, client, attribs);
        if (!image)
            return fail("eglCreateImageKHR refused an AHardwareBuffer");
        constexpr size_t kMaxCached = 12;
        if (m_mcImageCache.size() >= kMaxCached) {
            api.eglDestroyImageKHR(egl, m_mcImageCache.front().second);
            m_mcImageCache.erase(m_mcImageCache.begin());
        }
        m_mcImageCache.emplace_back(latched->buffer, image);
    }

    if (!m_mcTexture)
        gl->glGenTextures(1, &m_mcTexture);
    gl->glBindTexture(GL_TEXTURE_EXTERNAL_OES, m_mcTexture);
    // Mipmaps and REPEAT are illegal on an external texture; only these four states are.
    gl->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.glEGLImageTargetTexture2DOES(GL_TEXTURE_EXTERNAL_OES, image);

    // The allocated buffer is normally taller than the picture (1088 rows for 1080p). Sampling
    // the whole thing is the classic garbage-strip-along-the-bottom bug, so map the quad onto the
    // picture's sub-rectangle. See MediaCodecImagePool::latch for the convention: width/height
    // are the picture, crop_left/crop_top its offset within the buffer.
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(latched->buffer, &desc);
    const float bufW = desc.width > 0 ? float(desc.width) : float(frame->width);
    const float bufH = desc.height > 0 ? float(desc.height) : float(frame->height);
    *crop = QVector4D(float(frame->crop_left) / bufW, float(frame->crop_top) / bufH,
                      float(frame->width) / bufW, float(frame->height) / bufH);
    *texture = m_mcTexture;
    return true;
#endif
}

bool GlRuntime::importVaapiNv12(QOpenGLExtraFunctions *gl, const AVFrame *frame)
{
#if !defined(DRIFT_VAAPI_IMPORT)
    Q_UNUSED(gl);
    Q_UNUSED(frame);
    return false;
#else
    if (m_vaapiImportFailed || !gl || !frame || frame->format != AV_PIX_FMT_VAAPI)
        return false;

    // Content and configuration mismatches fall through to the PBO path for this frame only.
    // Marking them sticky would let one 10-bit clip disable zero-copy for every 8-bit clip
    // beside it on the timeline: scale_vaapi's size-only retry keeps the native sw_format.
    if (!vaapiSwFormatIsNv12(frame))
        return false;
    void *display = vaapiDisplayOf(frame);
    if (!display)
        return false;

    // Every *detectable* failure below falls back to the PBO upload, but a driver that exports
    // a surface we import successfully and sample wrongly shows up as corrupt preview with
    // nothing to catch. So an explicit setting is honoured as given, and Auto engages only on
    // the driver this has been verified against — see vaapiDriverIsVerified.
    //
    // Neither refusal is sticky: a later test, or a restart after flipping the setting, must
    // still be able to engage the path. Real import failures below are.
    const drift::VaapiZeroCopyMode zeroCopy = drift::vaapiZeroCopyMode();
    if (zeroCopy == drift::VaapiZeroCopyMode::Off)
        return false;

    VaEglApi &api = vaEglApi();
    if (!api.ok) {
        logVaapiImportOnce("libva/EGL entry points or GL_OES_EGL_image missing");
        m_vaapiImportFailed = true;
        return false;
    }

    if (zeroCopy == drift::VaapiZeroCopyMode::Auto) {
        if (m_vaapiAutoVerified < 0)
            m_vaapiAutoVerified = vaapiDriverIsVerified(api, display, gl) ? 1 : 0;
        if (m_vaapiAutoVerified == 0) {
            logVaapiImportOnce("driver outside the verified zero-copy set; set "
                               "preview/vaapiZeroCopy to use it anyway");
            return false;
        }
    }

    // Only valid while the context is current, which exec() guarantees. Under Qt's xcb plugin
    // the GL context is GLX and there is no EGL display to import into at all.
    EGLDisplayHandle egl = api.eglGetCurrentDisplay();
    if (!egl) {
        logVaapiImportOnce("no current EGL display; Qt is probably on GLX rather than EGL");
        m_vaapiImportFailed = true;
        return false;
    }
    const char *eglExts = api.eglQueryString(egl, kEglExtensions);
    if (!eglExts || !strstr(eglExts, "EGL_EXT_image_dma_buf_import")) {
        logVaapiImportOnce("EGL_EXT_image_dma_buf_import missing");
        m_vaapiImportFailed = true;
        return false;
    }
    // Tiled surfaces need their modifier passed through or the import is refused or garbled,
    // but sending modifier attribs without this extension is EGL_BAD_ATTRIBUTE.
    const bool useModifiers = strstr(eglExts, "EGL_EXT_image_dma_buf_import_modifiers") != nullptr;

    const int codedW = frame->width & ~1;
    const int codedH = frame->height & ~1;
    if (codedW < 2 || codedH < 2)
        return false;

    VaDrmPrimeSurfaceDescriptor desc{};
    for (auto &object : desc.objects)
        object.fd = -1;
    const auto vaSurface = VASurfaceID(uintptr_t(frame->data[3]));
    if (api.vaExportSurfaceHandle(display, vaSurface, kVaMemTypeDrmPrime2,
                                  kVaExportReadOnly | kVaExportSeparateLayers, &desc)
        != kVaStatusSuccess) {
        logVaapiImportOnce("vaExportSurfaceHandle failed");
        m_vaapiImportFailed = true;
        return false;
    }
    const ExportedSurfaceFds fds{&desc};
    // No vaSyncSurface here. ClipReader already synced the surface on the decode thread
    // (hwaccel::syncVaapiFrame), and syncing again on this thread crashes iHD once a seek has
    // destroyed the context that wrote the surface.

    // Guards against a libva ABI change shifting every field past objects[]: without them a
    // mismatched struct imports plausible-looking garbage instead of failing. SEPARATE_LAYERS
    // is still the export request; the composed NV12 shape is accepted because some drivers
    // ignore that flag.
    struct ImportPlane
    {
        int fd = -1;
        uint32_t offset = 0;
        uint32_t pitch = 0;
        uint32_t fourcc = 0;
        uint64_t modifier = kDrmFormatModInvalid;
    };
    ImportPlane planes[2];
    bool shapeOk = false;
    if (desc.num_objects >= 1 && desc.num_objects <= 4) {
        if (desc.num_layers == 2 && desc.layers[0].drm_format == kDrmFormatR8
            && desc.layers[1].drm_format == kDrmFormatGr88) {
            shapeOk = true;
            for (uint32_t i = 0; i < 2; ++i) {
                const auto &layer = desc.layers[i];
                if (layer.num_planes != 1 || layer.object_index[0] >= desc.num_objects
                    || layer.pitch[0] == 0) {
                    shapeOk = false;
                    break;
                }
                const auto &object = desc.objects[layer.object_index[0]];
                planes[i] = {object.fd, layer.offset[0], layer.pitch[0], layer.drm_format,
                             object.drm_format_modifier};
            }
        } else if (desc.num_layers == 1 && desc.layers[0].drm_format == kDrmFormatNv12
                   && desc.layers[0].num_planes == 2) {
            const auto &layer = desc.layers[0];
            if (layer.object_index[0] < desc.num_objects && layer.object_index[1] < desc.num_objects
                && layer.pitch[0] != 0 && layer.pitch[1] != 0) {
                const auto &obj0 = desc.objects[layer.object_index[0]];
                const auto &obj1 = desc.objects[layer.object_index[1]];
                planes[0] = {obj0.fd, layer.offset[0], layer.pitch[0], kDrmFormatR8,
                             obj0.drm_format_modifier};
                planes[1] = {obj1.fd, layer.offset[1], layer.pitch[1], kDrmFormatGr88,
                             obj1.drm_format_modifier};
                shapeOk = true;
            }
        }
    }
    if (!shapeOk) {
        logVaapiImportOnce(
            QStringLiteral("unexpected drm-prime descriptor (%1)").arg(describePrime(desc)));
        m_vaapiImportFailed = true;
        return false;
    }

    // Decide once per frame, before any EGLImage is created. Importing a tiled buffer as
    // implicit-linear (what radeonsi GFX6–8 exports as MOD_INVALID) samples garbage.
    const uint64_t mod0 = planes[0].modifier;
    const uint64_t mod1 = planes[1].modifier;
    const bool modifierUnknown = mod0 == kDrmFormatModInvalid || mod1 == kDrmFormatModInvalid;
    const bool tiled = (mod0 != kDrmFormatModInvalid && mod0 != kDrmFormatModLinear)
                       || (mod1 != kDrmFormatModInvalid && mod1 != kDrmFormatModLinear);
    if (modifierUnknown) {
        logVaapiImportOnce(
            QStringLiteral("driver reports no DRM modifier (tiling unknown); pre-GFX9 radeonsi "
                           "does this"));
        m_vaapiImportFailed = true;
        return false;
    }
    if (tiled && !useModifiers) {
        logVaapiImportOnce(
            QStringLiteral("EGL_EXT_image_dma_buf_import_modifiers missing; cannot describe tiled "
                           "surface"));
        m_vaapiImportFailed = true;
        return false;
    }
    const bool passModifierAttribs = tiled;

    if (!ensureImportTextureNames(gl))
        return false;

    const GLuint textures[2] = {m_importY, m_importUV};
    for (uint32_t i = 0; i < 2; ++i) {
        const ImportPlane &plane = planes[i];

        // The surface allocation is padded (1080 -> 1088); the picture is not. Sizing the image
        // from the descriptor would sample that padding, and because kQuad puts v=0 at the NDC
        // bottom it would land as a garbage strip along the visual bottom edge. The pitch
        // attribute already carries the stride, so the padded height is never needed.
        int32_t attribs[32];
        int n = 0;
        attribs[n++] = kEglWidth;
        attribs[n++] = i == 0 ? codedW : codedW / 2;
        attribs[n++] = kEglHeight;
        attribs[n++] = i == 0 ? codedH : codedH / 2;
        attribs[n++] = kEglLinuxDrmFourccExt;
        attribs[n++] = int32_t(plane.fourcc);
        attribs[n++] = kEglDmaBufPlane0FdExt;
        attribs[n++] = plane.fd;
        attribs[n++] = kEglDmaBufPlane0OffsetExt;
        attribs[n++] = int32_t(plane.offset);
        attribs[n++] = kEglDmaBufPlane0PitchExt;
        attribs[n++] = int32_t(plane.pitch);
        if (passModifierAttribs) {
            attribs[n++] = kEglDmaBufPlane0ModifierLoExt;
            attribs[n++] = int32_t(plane.modifier & 0xffffffffu);
            attribs[n++] = kEglDmaBufPlane0ModifierHiExt;
            attribs[n++] = int32_t(plane.modifier >> 32);
        }
        attribs[n++] = kEglNone;

        // EGL_NO_CONTEXT is required for EGL_LINUX_DMA_BUF_EXT.
        EGLImageHandle image =
            api.eglCreateImageKHR(egl, nullptr, kEglLinuxDmaBufExt, nullptr, attribs);
        if (!image) {
            logVaapiImportOnce("eglCreateImageKHR rejected the exported dma-buf");
            m_vaapiImportFailed = true;
            return false;
        }
        gl->glBindTexture(GL_TEXTURE_2D, textures[i]);
        api.glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        // Destroying the image only orphans the handle; the texture sibling keeps the buffer.
        // Doing it here rather than after the convert draw means the early returns between the
        // two cannot leak one.
        api.eglDestroyImageKHR(egl, image);
    }

    // The same two texture names are re-targeted every frame, and a crossfade imports twice
    // within one exec(). That is safe because commands in one context are ordered and the
    // driver holds a reference to what an already-recorded draw sampled.
    //
    // The VA surface itself has to outlive the draw: GpuLayer holds the AVFrame across the
    // whole exec() lambda, markPresentReady's glFlush submits the batch inside it, and
    // ClipReader's preview cache holds further refs. Past that — a teardown that clears the
    // cache mid-flight — this relies on the kernel's implicit fencing on the shared buffer.
    return true;
#endif
}

AVFrame *GlRuntime::ensureSoftwareNv12(const AVFrame *src)
{
    if (!src)
        return nullptr;
    if (src->format == AV_PIX_FMT_NV12)
        return const_cast<AVFrame *>(src);

    if (isHwPixelFormat(static_cast<AVPixelFormat>(src->format))) {
        if (!m_hwImportStaging)
            m_hwImportStaging.reset(av_frame_alloc());
        if (!m_hwImportStaging)
            return nullptr;
        av_frame_unref(m_hwImportStaging.get());
        if (av_hwframe_transfer_data(m_hwImportStaging.get(), src, 0) < 0) {
            av_frame_unref(m_hwImportStaging.get());
            return nullptr;
        }
        src = m_hwImportStaging.get();
        if (src->format == AV_PIX_FMT_NV12)
            return m_hwImportStaging.get();
    }

    const int tw = src->width & ~1;
    const int th = src->height & ~1;
    if (tw < 2 || th < 2)
        return nullptr;

    m_importSws.reset(sws_getCachedContext(m_importSws.release(), src->width, src->height,
                                       swsSourceFormat(static_cast<AVPixelFormat>(src->format)), tw, th,
                                       AV_PIX_FMT_NV12, SWS_BILINEAR, nullptr, nullptr, nullptr));
    if (!m_importSws)
        return nullptr;
    // m_importNv12->color_range is set to src->color_range below, so the conversion must keep
    // the source's range rather than converting it.
    configureSwsRangePreserving(m_importSws.get(), src);

    if (!m_importNv12)
        m_importNv12.reset(av_frame_alloc());
    if (!m_importNv12)
        return nullptr;
    if (m_importNv12->format != AV_PIX_FMT_NV12 || m_importNv12->width != tw
        || m_importNv12->height != th || !m_importNv12->data[0]) {
        av_frame_unref(m_importNv12.get());
        m_importNv12->format = AV_PIX_FMT_NV12;
        m_importNv12->width = tw;
        m_importNv12->height = th;
        if (av_frame_get_buffer(m_importNv12.get(), 0) < 0) {
            av_frame_unref(m_importNv12.get());
            return nullptr;
        }
    }
    sws_scale(m_importSws.get(), src->data, src->linesize, 0, src->height, m_importNv12->data,
              m_importNv12->linesize);
    m_importNv12->colorspace = src->colorspace;
    m_importNv12->color_range = src->color_range;
    return m_importNv12.get();
}

GlTarget &GlRuntime::acquirePresentTarget(int stream, int width, int height)
{
    stream = qBound(0, stream, kPresentStreams - 1);
    const int base = stream * kPresentRingSize;
    const int w = qMax(1, width);
    const int h = qMax(1, height);

    // Never redraw the slot the scene graph is still sampling. Poll first so a
    // ready slot is not blocked behind a slow one; if every candidate is busy,
    // wait a full second (the export path's budget) rather than the old 100 ms
    // that HD 2500-class GPUs miss. A timeout leaves the last good frame up.
    for (int i = 0; i < kPresentRingSize; ++i) {
        const int slotIndex = base + (m_presentNext[stream] + i) % kPresentRingSize;
        if (slotIndex == base + m_presentDisplayed[stream])
            continue;
        if (waitPresentFence(slotIndex, 0))
            return preparePresentSlot(slotIndex, w, h);
    }
    for (int i = 0; i < kPresentRingSize; ++i) {
        const int slotIndex = base + (m_presentNext[stream] + i) % kPresentRingSize;
        if (slotIndex == base + m_presentDisplayed[stream])
            continue;
        if (waitPresentFence(slotIndex, GLuint64(1'000'000'000)))
            return preparePresentSlot(slotIndex, w, h);
    }
    return m_invalidPresent;
}

void GlRuntime::markPresentReady(GlTarget &presentTarget)
{
    auto *gl = functions();
    if (!gl || !presentTarget.isValid())
        return;

    int slotIndex = -1;
    for (int i = 0; i < kPresentStreams * kPresentRingSize; ++i) {
        if (&m_presentRing[i] == &presentTarget) {
            slotIndex = i;
            break;
        }
    }
    if (slotIndex < 0)
        return;

    // Publish without a client wait: Qt Quick draws on the next vsync. The ring
    // waits this fence in acquirePresentTarget before reuse of the same slot.
    if (m_presentFence[slotIndex]) {
        gl->glDeleteSync(m_presentFence[slotIndex]);
        m_presentFence[slotIndex] = nullptr;
    }
    gl->glFlush();
    m_presentFence[slotIndex] = gl->glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    const int stream = slotIndex / kPresentRingSize;
    m_presentDisplayed[stream] = slotIndex % kPresentRingSize;

    ++m_presentPublished[stream];
    // Every slot has been published at least once since these left the ring, so no scene-graph
    // node can still name their textures.
    std::erase_if(m_retiredPresent, [this](const RetiredPresent &entry) {
        return m_presentPublished[entry.stream] - entry.publishedAt >= quint64(kPresentRingSize);
    });
}

QOpenGLShaderProgram *GlRuntime::builtinProgram(const QString &id, const char *vertexSource,
                                                const char *fragmentSource)
{
    return builtinProgram(id, vertexSource, fragmentSource, nullptr);
}

QOpenGLShaderProgram *GlRuntime::builtinProgram(const QString &id, const char *vertexSource,
                                                const char *fragmentSource, const char *geom)
{
    return builtinProgram(id, vertexSource, fragmentSource, geom, nullptr);
}

QOpenGLShaderProgram *GlRuntime::builtinProgram(const QString &id, const char *vertexSource,
                                                const char *fragmentSource, const char *geom,
                                                const char *fragmentExtensions)
{
    CompiledEffect &cached = programs[id];
    if (cached.ok)
        return cached.passes[0].program.get();

    cached = CompiledEffect{};
    cached.id = id;

    CompiledPass pass;
    pass.program = std::make_unique<QOpenGLShaderProgram>();
    if (!pass.program->addShaderFromSourceCode(QOpenGLShader::Vertex,
                                               translateShader(vertexSource, false))
        || (geom && !pass.program->addShaderFromSourceCode(QOpenGLShader::Geometry, geom))
        || !pass.program->addShaderFromSourceCode(
            QOpenGLShader::Fragment, translateShader(fragmentSource, true, fragmentExtensions))
        || !pass.program->link()) {
        qWarning("GlRuntime: builtin program '%s' failed: %s", qPrintable(id),
                 qPrintable(pass.program->log()));
        programs.erase(id);
        return nullptr;
    }

    cached.passes.push_back(std::move(pass));
    cached.ok = true;
    return cached.passes[0].program.get();
}

bool GlRuntime::validateProgram(const drift::GpuEffectDefinition &gpu, QStringList *errors)
{
    return exec([&]() {
        for (const drift::GpuEffectPass &pass : gpu.passes) {
            QOpenGLShaderProgram program;
            const char *vertexSource = pass.geometry == drift::GpuEffectPass::Geometry::Face111
                ? kFace111VertexShader
                : kQuadVertexShader;
            const QString where = QStringLiteral("pass %1 (%2)").arg(pass.passIndex).arg(pass.fragmentShaderFile);
            if (!program.addShaderFromSourceCode(QOpenGLShader::Vertex, translateShader(vertexSource, false))) {
                errors->append(QStringLiteral("%1 vertex: %2").arg(where, program.log().trimmed()));
                continue;
            }
            const QByteArray prelude = packagePrelude(gpu);
            if (!program.addShaderFromSourceCode(QOpenGLShader::Fragment,
                                                 translateShader(pass.fragmentShaderSource, true,
                                                                 prelude.isEmpty() ? nullptr
                                                                                   : prelude.constData()))) {
                errors->append(QStringLiteral("%1: %2").arg(where, program.log().trimmed()));
                continue;
            }
            if (!program.link())
                errors->append(QStringLiteral("%1 link: %2").arg(where, program.log().trimmed()));
        }
    });
}

namespace {

struct UserAttribute
{
    QString name;
    int location = -1; // -1: assign the next free custom slot
};

// Input declarations of a user vertex shader: `[layout(location = N)] in [precision] type a_name;`
QList<UserAttribute> userVertexInputs(const QString &source)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"((?:layout\s*\(\s*location\s*=\s*(\d+)\s*\)\s*)?\bin\s+(?:(?:highp|mediump|lowp)\s+)?\w+\s+(a_\w+)\s*;)"));
    QString stripped = source;
    stripped.remove(QRegularExpression(QStringLiteral(R"(//[^\n]*|/\*.*?\*/)"),
                                       QRegularExpression::DotMatchesEverythingOption));
    QList<UserAttribute> out;
    auto it = pattern.globalMatch(stripped);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out.append({m.captured(2), m.hasCaptured(1) && !m.captured(1).isEmpty() ? m.captured(1).toInt() : -1});
    }
    return out;
}

bool hasSceneVariant(const QString &vertexSource, const QString &fragmentSource)
{
    const QLatin1String marker(ProceduralIncludes::kSceneLightsMarker);
    return fragmentSource.contains(marker) || vertexSource.contains(marker);
}

} // namespace

const UserProgram *GlRuntime::compileUserProgram(const QString &sourceHash, const QString &shaderName,
                                                 const QString &vertexSource, const QString &fragmentSource,
                                                 QString *log, bool sceneLit)
{
    QString cacheKey = sourceHash + QLatin1Char('/') + shaderName;
    auto cached = userPrograms.end();
    if (sceneLit) {
        const QString variantKey = cacheKey + QLatin1String("+scene");
        cached = userPrograms.find(variantKey);
        if (cached == userPrograms.end()) {
            // Neither the scan nor a second compile for a shader known to have no variant.
            const auto plain = userPrograms.find(cacheKey);
            sceneLit = plain != userPrograms.end() ? plain->second.hasSceneVariant
                                                   : hasSceneVariant(vertexSource, fragmentSource);
        }
        if (sceneLit)
            cacheKey = variantKey;
    }
    if (cached == userPrograms.end())
        cached = userPrograms.find(cacheKey);
    if (cached != userPrograms.end()) {
        if (log)
            *log = cached->second.log;
        return cached->second.ok ? &cached->second : nullptr;
    }
    // Packages come and go as they are edited; a full flush now and then is cheaper than tracking use.
    if (userPrograms.size() >= 96)
        userPrograms.clear();

    UserProgram result;
    result.hasSceneVariant = sceneLit || hasSceneVariant(vertexSource, fragmentSource);
    const QByteArray prelude =
        sceneLit ? QByteArray("#define ") + ProceduralIncludes::kSceneLightsMarker + " 1\n" : QByteArray();
    const char *defines = sceneLit ? prelude.constData() : nullptr;
    auto program = std::make_unique<QOpenGLShaderProgram>();
    const bool built =
        program->addShaderFromSourceCode(QOpenGLShader::Vertex, translateShader(vertexSource, false, defines))
        && program->addShaderFromSourceCode(QOpenGLShader::Fragment, translateShader(fragmentSource, true, defines));
    if (built) {
        static const std::pair<const char *, int> kFixed[] = {{"a_position", 0}, {"a_normal", 1}, {"a_uv", 2},
                                                              {"a_color", 3}, {"a_instanceMatrix", 12}};
        for (const auto &[name, location] : kFixed)
            program->bindAttributeLocation(QLatin1String(name), location);
        int nextCustom = 4;
        QSet<int> taken;
        const QList<UserAttribute> inputs = userVertexInputs(vertexSource);
        for (const UserAttribute &input : inputs) {
            if (input.location >= 4 && input.location <= 11)
                taken.insert(input.location);
        }
        for (const UserAttribute &input : inputs) {
            bool fixed = false;
            for (const auto &entry : kFixed)
                fixed = fixed || input.name == QLatin1String(entry.first);
            if (fixed)
                continue;
            int location = input.location;
            if (location < 0) {
                while (nextCustom <= 11 && taken.contains(nextCustom))
                    ++nextCustom;
                location = nextCustom++;
                if (location > 11) {
                    result.log = QStringLiteral("more than 8 custom vertex attributes (a_%1 has no slot)").arg(input.name.mid(2));
                    result.ok = false;
                    if (!sceneLit) {
                        drift::ProceduralDiagnostics::shared().setShader(
                            sourceHash.toStdString(), shaderName.toStdString(), {false, result.log.toStdString()});
                    }
                    userPrograms.emplace(cacheKey, std::move(result));
                    if (log)
                        *log = userPrograms.at(cacheKey).log;
                    return nullptr;
                }
                program->bindAttributeLocation(input.name, location);
            }
            result.customNames.append(input.name.mid(2));
            result.customLocations.append(location);
        }
    }
    if (!built || !program->link()) {
        result.log = program->log().trimmed();
        if (result.log.isEmpty())
            result.log = QStringLiteral("shader compilation failed");
        result.ok = false;
    } else {
        result.log = program->log().trimmed();
        if (QOpenGLExtraFunctions *gl = functions()) {
            GLint uniforms = 0;
            gl->glGetProgramiv(program->programId(), GL_ACTIVE_UNIFORMS, &uniforms);
            for (GLint i = 0; i < uniforms; ++i) {
                char name[256] = {};
                GLint size = 0;
                GLenum type = 0;
                gl->glGetActiveUniform(program->programId(), GLuint(i), sizeof(name), nullptr, &size, &type, name);
                if (type == GL_SAMPLER_2D && size == 1 && !drift::isReservedGpuUniform(QString::fromLatin1(name))
                    && std::strcmp(name, "u_driftSceneEnvironmentMap") != 0)
                    result.samplers.emplace_back(name, program->uniformLocation(name));
            }
        }
        result.program = std::move(program);
        result.ok = true;
    }
    if (result.ok || !sceneLit) {
        drift::ProceduralDiagnostics::shared().setShader(sourceHash.toStdString(), shaderName.toStdString(),
                                                         {result.ok, result.log.toStdString()});
    }
    const auto it = userPrograms.emplace(cacheKey, std::move(result)).first;
    if (log)
        *log = it->second.log;
    return it->second.ok ? &it->second : nullptr;
}

CompiledEffect *GlRuntime::compile(const QString &cacheKey, const drift::GpuEffectDefinition &gpu)
{
    QString sourceSig;
    for (const drift::GpuEffectPass &pass : gpu.passes) {
        sourceSig += pass.fragmentShaderSource;
        if (pass.geometry == drift::GpuEffectPass::Geometry::Face111)
            sourceSig += QLatin1String("#face111");
    }
    sourceSig += QLatin1Char('#');
    sourceSig += QString::number(gpu.passes.size());
    if (gpu.needsDepth)
        sourceSig += QLatin1String("#depth");
    if (gpu.needsMask)
        sourceSig += QLatin1String("#mask");
    if (gpu.needsGlyphIndex)
        sourceSig += QLatin1String("#glyph");
    if (gpu.historyFrames > 0)
        sourceSig += QLatin1String("#history");
    if (gpu.futureFrames > 0)
        sourceSig += QLatin1String("#future");
    if (gpu.sourceUnits)
        sourceSig += QLatin1String("#srcunits");
    if (gpu.needsPrevOutput)
        sourceSig += QLatin1String("#prev");
    if (gpu.usesFloatBuffers())
        sourceSig += QLatin1String("#float");
    const QByteArray prelude = packagePrelude(gpu);

    CompiledEffect &cached = programs[cacheKey];
    if (cached.ok && cached.id == cacheKey && cached.sourceSig == sourceSig)
        return &cached;

    cached = CompiledEffect{};
    cached.id = cacheKey;
    cached.sourceSig = sourceSig;
    cached.passes.reserve(static_cast<size_t>(gpu.passes.size()));

    for (const drift::GpuEffectPass &pass : gpu.passes) {
        CompiledPass cp;
        cp.program = std::make_unique<QOpenGLShaderProgram>();
        const char *vertexSource = pass.geometry == drift::GpuEffectPass::Geometry::Face111
            ? kFace111VertexShader
            : kQuadVertexShader;
        if (!cp.program->addShaderFromSourceCode(QOpenGLShader::Vertex,
                                                translateShader(vertexSource, false))) {
            qWarning("GlRuntime: vertex shader compile failed for %s: %s", qPrintable(cacheKey),
                     qPrintable(cp.program->log()));
            programs.erase(cacheKey);
            return nullptr;
        }
        if (!cp.program->addShaderFromSourceCode(QOpenGLShader::Fragment,
                                                translateShader(pass.fragmentShaderSource, true,
                                                                prelude.isEmpty() ? nullptr
                                                                                  : prelude.constData()))) {
            qWarning("GlRuntime: fragment compile failed for %s pass %d (%s): %s", qPrintable(cacheKey),
                     pass.passIndex, qPrintable(pass.fragmentShaderFile), qPrintable(cp.program->log()));
            programs.erase(cacheKey);
            return nullptr;
        }
        if (!cp.program->link()) {
            qWarning("GlRuntime: link failed for %s pass %d: %s", qPrintable(cacheKey), pass.passIndex,
                     qPrintable(cp.program->log()));
            programs.erase(cacheKey);
            return nullptr;
        }
        cached.passes.push_back(std::move(cp));
    }
    cached.ok = true;
    return &cached;
}

GLuint uploadTexture(QOpenGLExtraFunctions *gl, const QImage &image, bool flipVertically)
{
    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    if (flipVertically)
        rgba = rgba.flipped(Qt::Vertical);
    GLuint tex = 0;
    gl->glGenTextures(1, &tex);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba.width(), rgba.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     rgba.constBits());
    return tex;
}

bool blitTextureToTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, GLuint srcTex, GlTarget &dest)
{
    if (!rt.copyProgram || !dest.isValid())
        return false;
    dest.fbo->bind();
    gl->glViewport(0, 0, dest.width, dest.height);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    rt.copyProgram->bind();
    rt.copyProgram->setUniformValue("u_currentTexture", 0);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, srcTex);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    rt.copyProgram->release();
    dest.fbo->release();
    return true;
}

// Static package assets live for the process lifetime. Uploaded unflipped, so row 0 of the image
// sits at v = 0 (the top), the same orientation as clip frames.
GLuint staticTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path)
{
    const auto it = rt.staticTextures.find(path);
    if (it != rt.staticTextures.end())
        return it->second;

    QImage image;
    if (!image.load(path) || image.isNull()) {
        qWarning("GlRuntime: failed to load texture '%s'", qPrintable(path));
        rt.staticTextures[path] = 0;
        return 0;
    }
    const GLuint tex = uploadTexture(gl, image);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    rt.staticTextures[path] = tex;
    return tex;
}

GLuint depthTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const drift::DepthFrame &frame)
{
    for (auto it = rt.depthTextures.begin(); it != rt.depthTextures.end(); ++it) {
        if (it->key == frame.key) {
            rt.depthTextures.splice(rt.depthTextures.begin(), rt.depthTextures, it);
            return it->texture;
        }
    }
    if (frame.size.isEmpty()
        || frame.values.size() != size_t(frame.size.width()) * size_t(frame.size.height())) {
        return 0;
    }

    // Not in every GLES header.
    constexpr GLenum kR16 = 0x822A;
    constexpr GLenum kR16F = 0x822D;
    constexpr GLenum kHalfFloat = 0x140B;

    const QOpenGLContext *context = QOpenGLContext::currentContext();
    const bool norm16 = context
                        && (!context->isOpenGLES()
                            || context->hasExtension(QByteArrayLiteral("GL_EXT_texture_norm16")));

    GLuint tex = 0;
    gl->glGenTextures(1, &tex);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    if (norm16) {
        gl->glTexImage2D(GL_TEXTURE_2D, 0, kR16, frame.size.width(), frame.size.height(), 0,
                         GL_RED, GL_UNSIGNED_SHORT, frame.values.data());
    } else {
        std::vector<qfloat16> half(frame.values.size());
        for (size_t i = 0; i < half.size(); ++i)
            half[i] = qfloat16(float(frame.values[i]) / 65535.0f);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, kR16F, frame.size.width(), frame.size.height(), 0,
                         GL_RED, kHalfFloat, half.data());
    }
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glBindTexture(GL_TEXTURE_2D, 0);

    rt.depthTextures.push_front({frame.key, tex});
    while (rt.depthTextures.size() > GlRuntime::kMaxDepthTextures) {
        GLuint old = rt.depthTextures.back().texture;
        gl->glDeleteTextures(1, &old);
        rt.depthTextures.pop_back();
    }
    return tex;
}

GLuint cachedUploadTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QImage &image)
{
    if (image.isNull() || !gl)
        return 0;

    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    const qint64 key = rgba.cacheKey();
    auto indexIt = rt.m_imageUploadIndex.find(key);
    if (indexIt != rt.m_imageUploadIndex.end()) {
        // LRU touch.
        rt.m_imageUploadLru.splice(rt.m_imageUploadLru.begin(), rt.m_imageUploadLru, indexIt->second);
        return indexIt->second->texture;
    }

    const GLuint tex = uploadTexture(gl, rgba);
    if (!tex)
        return 0;

    const size_t bytes = size_t(rgba.width()) * size_t(rgba.height()) * 4u;
    const size_t maxUploads = size_t(qMax(1, drift::tuning::uploadCacheMax.load(std::memory_order_relaxed)));
    const size_t maxBytes = size_t(qMax(0, drift::tuning::uploadCacheMiB.load(std::memory_order_relaxed)))
                            * size_t(drift::tuning::kMiB);
    // Keep even a single oversize texture cached so the caller can use the returned handle.
    while (!rt.m_imageUploadLru.empty()
           && (rt.m_imageUploadLru.size() >= maxUploads
               || (maxBytes > 0 && rt.m_imageUploadBytes + bytes > maxBytes))) {
        GlRuntime::CachedUpload &old = rt.m_imageUploadLru.back();
        rt.m_imageUploadIndex.erase(old.cacheKey);
        if (old.texture)
            gl->glDeleteTextures(1, &old.texture);
        rt.m_imageUploadBytes -= size_t(old.width) * size_t(old.height) * 4u;
        rt.m_imageUploadLru.pop_back();
    }

    rt.m_imageUploadLru.push_front(GlRuntime::CachedUpload{key, tex, rgba.width(), rgba.height()});
    rt.m_imageUploadIndex[key] = rt.m_imageUploadLru.begin();
    rt.m_imageUploadBytes += bytes;
    return tex;
}

GlTarget promoteImageToTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QImage &image,
                              const QSize &fallbackSize)
{
    QImage rgba = image.isNull() ? QImage(fallbackSize, QImage::Format_RGBA8888)
                                 : image.convertToFormat(QImage::Format_RGBA8888);
    if (image.isNull())
        rgba.fill(Qt::transparent);

    GlTarget target = rt.acquireTarget(rgba.width(), rgba.height());
    if (!target.isValid())
        return {};

    const GLuint uploaded = uploadTexture(gl, rgba);
    const bool ok = blitTextureToTarget(rt, gl, uploaded, target);
    gl->glDeleteTextures(1, &uploaded);
    if (!ok) {
        rt.releaseTarget(std::move(target));
        return {};
    }
    return target;
}

GlTarget promoteImageToTargetCached(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QImage &image,
                                    const QSize &fallbackSize)
{
    if (image.isNull())
        return promoteImageToTarget(rt, gl, image, fallbackSize);

    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    GlTarget target = rt.acquireTarget(rgba.width(), rgba.height());
    if (!target.isValid())
        return {};

    const GLuint uploaded = cachedUploadTexture(rt, gl, rgba);
    if (!uploaded) {
        rt.releaseTarget(std::move(target));
        return {};
    }
    const bool ok = blitTextureToTarget(rt, gl, uploaded, target);
    // uploaded stays in the LRU cache — do not delete.
    if (!ok) {
        rt.releaseTarget(std::move(target));
        return {};
    }
    return target;
}

// The external-texture twin of the NV12 draw below. Separate because samplerExternalOES yields
// RGB — the driver did the YUV conversion from the buffer's own dataspace, so there is no colour
// matrix to apply and none to choose. That is the reason this path is preview-only: an export has
// to produce the same pixels as the desktop compositor, and this cannot promise that.
GlTarget drawMediaCodecImage(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                             const PreviewVideoFrame &frame, GLuint texture, const QVector4D &crop)
{
    const int destW = qMax(2, frame.displayWidth() & ~1);
    const int destH = qMax(2, frame.displayHeight() & ~1);
    GlTarget target = rt.acquireTarget(destW, destH);
    if (!target.isValid())
        return {};

    QOpenGLShaderProgram *program =
        rt.builtinProgram(QStringLiteral("__mediacodec__"), kQuadVertexShader,
                          kMediaCodecFragShader, nullptr, kMediaCodecFragExtensions);
    if (!program) {
        rt.releaseTarget(std::move(target));
        return {};
    }

    target.fbo->bind();
    gl->glViewport(0, 0, destW, destH);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    program->bind();
    program->setUniformValue("u_image", 0);
    program->setUniformValue("u_texMap", texMapForRotation(frame.rotation));
    program->setUniformValue("u_crop", crop);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    program->release();
    target.fbo->release();
    return target;
}

GlTarget promoteVideoFrameToTargetCached(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                         const PreviewVideoFrame &frame)
{
    auto &lru = rt.m_videoSourceLru;
    if (!rt.cacheVideoSources) {
        // Playing: every frame is new, so the entries would only hold VRAM.
        for (GlRuntime::CachedVideoSource &entry : lru)
            rt.releaseTarget(std::move(entry.target));
        lru.clear();
        return promoteVideoFrameToTarget(rt, gl, frame);
    }
    if (!gl || !frame.isValid())
        return {};

    const AVFrame *av = frame.frame.get();
    for (auto it = lru.begin(); it != lru.end();) {
        if (it->frame.expired()) {
            rt.releaseTarget(std::move(it->target));
            it = lru.erase(it);
            continue;
        }
        if (it->raw == av && it->rotation == frame.rotation && it->colorspace == frame.colorspace
            && it->colorRange == frame.colorRange) {
            lru.splice(lru.begin(), lru, it);
            GlTarget out = rt.acquireTarget(it->target.width, it->target.height);
            if (!out.isValid())
                return {};
            if (!blitTextureToTarget(rt, gl, it->target.texture(), out)) {
                rt.releaseTarget(std::move(out));
                return {};
            }
            return out;
        }
        ++it;
    }

    GlTarget promoted = promoteVideoFrameToTarget(rt, gl, frame);
    if (!promoted.isValid())
        return promoted;
    // The caller owns and mutates what it is handed, so the cache keeps a copy.
    GlTarget copy = rt.acquireTarget(promoted.width, promoted.height);
    if (!copy.isValid() || !blitTextureToTarget(rt, gl, promoted.texture(), copy)) {
        rt.releaseTarget(std::move(copy));
        return promoted;
    }
    while (lru.size() >= GlRuntime::kMaxCachedVideoSources) {
        rt.releaseTarget(std::move(lru.back().target));
        lru.pop_back();
    }
    GlRuntime::CachedVideoSource entry;
    entry.frame = frame.frame;
    entry.raw = av;
    entry.rotation = frame.rotation;
    entry.colorspace = frame.colorspace;
    entry.colorRange = frame.colorRange;
    entry.target = std::move(copy);
    lru.push_front(std::move(entry));
    return promoted;
}

GlTarget promoteVideoFrameToTarget(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                                   const PreviewVideoFrame &frame)
{
    if (!gl || !frame.isValid())
        return {};

    const AVFrame *av = frame.frame.get();

    // Alpha preview frames stay packed RGBA (ClipReader::softwareFrameToRgba). Uploading as
    // NV12 would drop the plane, and the YUV convert shader hard-codes a = 1.
    if (av->format == AV_PIX_FMT_RGBA) {
        const int srcW = av->width;
        const int srcH = av->height;
        if (srcW < 1 || srcH < 1 || !av->data[0] || av->linesize[0] <= 0)
            return {};
        if (!rt.ensureVideoRgbaTexture(gl, srcW, srcH))
            return {};
        if (!rt.uploadPlanePbo(gl, rt.m_videoRgba, srcW, srcH, GL_RGBA, GL_RGBA, av->data[0],
                               av->linesize[0], srcW * 4))
            return {};
        recordPreviewUploadPath(GlRuntime::PreviewUploadPath::CpuRoundTrip);

        const int destW = qMax(1, frame.displayWidth());
        const int destH = qMax(1, frame.displayHeight());
        GlTarget target = rt.acquireTarget(destW, destH);
        if (!target.isValid())
            return {};
        QOpenGLShaderProgram *program = rt.builtinProgram(QStringLiteral("__rgba_rotate__"),
                                                          kQuadVertexShader, kRgbaRotateFragShader);
        if (!program) {
            rt.releaseTarget(std::move(target));
            return {};
        }
        target.fbo->bind();
        gl->glViewport(0, 0, destW, destH);
        gl->glDisable(GL_BLEND);
        gl->glClearColor(0.f, 0.f, 0.f, 0.f);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        program->bind();
        program->setUniformValue("u_image", 0);
        program->setUniformValue("u_texMap", texMapForRotation(frame.rotation));
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, rt.m_videoRgba);
        gl->glBindVertexArray(rt.vao);
        gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl->glBindVertexArray(0);
        program->release();
        target.fbo->release();
        return target;
    }

    const int codedW = av->width & ~1;
    const int codedH = av->height & ~1;
    if (codedW < 2 || codedH < 2)
        return {};

    // CUDA copies into the pooled textures; VAAPI binds the decoder's own dma-buf into a
    // separate pair, and D3D11 hands back its interop pair, so the draw below has to be told
    // which one holds this frame. Either way the frame never leaves the GPU. Anything none of
    // them takes falls through to a hardware transfer and a PBO upload.
    GLuint texY = 0;
    GLuint texUV = 0;
    bool d3d11Locked = false;
    bool uploaded = rt.importCudaNv12(gl, av);
    if (uploaded) {
        // Read the names back only now. importCudaNv12 allocates the pooled pair through
        // ensureVideoUploadTextures, which deletes and recreates them whenever the frame size
        // changes — and creates them at all on the very first frame. Sampling names captured
        // before the call meant binding texture 0 on that first frame and after every preview
        // resize, which is the black flicker this path was disabled for.
        texY = rt.m_videoY;
        texUV = rt.m_videoUV;
        recordPreviewUploadPath(GlRuntime::PreviewUploadPath::CudaInterop);
    } else if (av->format == AV_PIX_FMT_VAAPI) {
        // Tell ClipReader whether this worked: a VAAPI frame that falls through to the transfer
        // below syncs its surface on this thread, which crashes iHD once a seek has destroyed
        // the context that wrote it. While refused, ClipReader downloads on the decode thread.
        uploaded = rt.importVaapiNv12(gl, av);
        ClipReader::setVaapiImportRefused(!uploaded);
        if (uploaded) {
            texY = rt.m_importY;
            texUV = rt.m_importUV;
            recordPreviewUploadPath(GlRuntime::PreviewUploadPath::VaapiDmaBuf);
        }
    } else if (rt.importD3d11Nv12(gl, av, &texY, &texUV)) {
        uploaded = true;
        d3d11Locked = true;
        recordPreviewUploadPath(GlRuntime::PreviewUploadPath::D3d11Interop);
    }
    // D3D11 cannot render the next frame into the interop textures while GL holds them, and GL may
    // only sample them while it does — so every return below, drawn or not, unlocks.
    const auto unlockD3d11 = qScopeGuard([&rt, d3d11Locked] {
        if (d3d11Locked)
            rt.unlockD3d11Import();
    });

    // MediaCodec's external texture is already RGB, so it needs a different program and cannot
    // share the NV12 draw below — handled and returned separately.
    GLuint mcTexture = 0;
    QVector4D mcCrop;
    if (!uploaded && rt.importMediaCodecImage(gl, av, &mcTexture, &mcCrop)) {
        recordPreviewUploadPath(GlRuntime::PreviewUploadPath::MediaCodecImage);
        return drawMediaCodecImage(rt, gl, frame, mcTexture, mcCrop);
    }
    if (!uploaded) {
        AVFrame *nv12 = rt.ensureSoftwareNv12(av);
        if (!nv12 || nv12->format != AV_PIX_FMT_NV12)
            return {};
        const int w = nv12->width;
        const int h = nv12->height;
        if (!rt.ensureVideoUploadTextures(gl, w, h))
            return {};
        if (!rt.uploadPlanePbo(gl, rt.m_videoY, w, h, GL_R8, GL_RED, nv12->data[0], nv12->linesize[0], w)
            || !rt.uploadPlanePbo(gl, rt.m_videoUV, w / 2, h / 2, GL_RG8, GL_RG, nv12->data[1],
                                  nv12->linesize[1], w))
            return {};
        // Only the chips that sample a still-pending PBO pay for this. Draining both
        // plane uploads costs a frame of pipelining, so every other GPU relies on the
        // per-buffer fences in uploadPlanePbo instead.
        if (rt.m_limitedPreviewGpu && !rt.waitLatestVideoUploads(gl, 2))
            return {};
        texY = rt.m_videoY;
        texUV = rt.m_videoUV;
        recordPreviewUploadPath(GlRuntime::PreviewUploadPath::CpuRoundTrip);
    }

    const int destW = qMax(2, frame.displayWidth() & ~1);
    const int destH = qMax(2, frame.displayHeight() & ~1);
    GlTarget target = rt.acquireTarget(destW, destH);
    if (!target.isValid())
        return {};

    QOpenGLShaderProgram *program =
        rt.builtinProgram(QStringLiteral("__nv12__"), kQuadVertexShader, kNv12FragShader);
    if (!program) {
        rt.releaseTarget(std::move(target));
        return {};
    }

    QVector3D offset;
    QVector3D scale;
    yuvRangeUniforms(frame.colorRange, &offset, &scale);

    target.fbo->bind();
    gl->glViewport(0, 0, destW, destH);
    gl->glDisable(GL_BLEND);
    gl->glClearColor(0.f, 0.f, 0.f, 0.f);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    program->bind();
    program->setUniformValue("u_y", 0);
    program->setUniformValue("u_uv", 1);
    program->setUniformValue("u_yuvToRgb", yuvToRgbMatrix(frame.colorspace));
    program->setUniformValue("u_yuvOffset", offset);
    program->setUniformValue("u_yuvScale", scale);
    program->setUniformValue("u_texMap", texMapForRotation(frame.rotation));
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindTexture(GL_TEXTURE_2D, texY);
    gl->glActiveTexture(GL_TEXTURE1);
    gl->glBindTexture(GL_TEXTURE_2D, texUV);
    gl->glBindVertexArray(rt.vao);
    gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->glBindVertexArray(0);
    program->release();
    target.fbo->release();
    return target;
}

GlRuntime::PreviewUploadPath GlRuntime::lastPreviewUploadPath()
{
    QMutexLocker lock(&g_previewImportMutex);
    return g_previewUploadPath;
}

QString GlRuntime::lastZeroCopyDeclineReason()
{
    QMutexLocker lock(&g_previewImportMutex);
    return g_zeroCopyDeclineReason;
}

void GlRuntime::restorePreviewUploadPath(PreviewUploadPath path, const QString &declineReason)
{
    QMutexLocker lock(&g_previewImportMutex);
    g_previewUploadPath = path;
    g_zeroCopyDeclineReason = declineReason;
}

int paramSamplerUnit(int inputCount, int index)
{
    int unit = inputCount;
    for (int seen = 0;; ++unit) {
        if (unit == kDepthTextureUnit || unit == kClipMaskTextureUnit)
            continue;
        if (seen++ == index)
            return unit;
    }
}

// The scalars an audio param sets beside its sampler, and the Timeline mix's uniforms. Both in the
// order level, bass, beat.
constexpr const char *kAudioScalarSuffixes[] = {"_level", "_bass", "_beat"};
constexpr const char *kGlobalAudioUniforms[] = {"u_audioLevel", "u_audioBass", "u_audioBeat"};

void setPackageUniforms(QOpenGLShaderProgram *program, const drift::GpuEffectDefinition &gpu,
                        const QMap<QString, QVariant> &parameters, const QSize &resolution,
                        drift::TimeUs timeUs, double progress, const PipelineAux *aux)
{
    program->setUniformValue("u_currentTexture", 0);
    program->setUniformValue("u_resolution",
                             QVector2D(float(resolution.width()), float(resolution.height())));
    const float timeSec = float(timeUs) / 1'000'000.f;
    program->setUniformValue("u_time", timeSec);
    const float frameRate = aux && aux->frameRate > 0 ? float(aux->frameRate) : 30.f;
    program->setUniformValue("u_frameRate", frameRate);
    const std::array<float, 4> content = aux ? aux->contentRect : std::array<float, 4>{0.f, 0.f, 1.f, 1.f};
    program->setUniformValue("u_contentRect", QVector4D(content[0], content[1], content[2], content[3]));
    // Rounded, so a time a hair under k / fps still lands on frame k.
    program->setUniformValue("u_frameIndex", int(std::floor(double(timeUs) * frameRate / 1'000'000.0 + 0.5)));
    // Integer microseconds for hash-stable glitch effects that mirror CPU seeding.
    program->setUniformValue("u_timeUs", float(timeUs));
    program->setUniformValue("u_progress", float(qBound(0.0, progress, 1.0)));

    // Sampler params bind as textures in runPipeline, and region params as one vec4 here. Their
    // keys are skipped below, or a track id would bind as 0.0 to a sampler and a region's x/y
    // would bind as a vec2 over its vec4.
    QSet<QString> handled;
    for (const drift::GpuSamplerParam &sampler : gpu.samplerParams)
        handled.insert(sampler.key);
    for (const QString &region : gpu.regionParams) {
        for (const char *axis : {".x", ".y", ".w", ".h"})
            handled.insert(region + QLatin1String(axis));
    }
    for (const QString &region : gpu.regionParams) {
        const int loc = program->uniformLocation(region);
        if (loc < 0)
            continue;
        program->setUniformValue(loc, QVector4D(float(parameters.value(region + QLatin1String(".x")).toDouble()),
                                                float(parameters.value(region + QLatin1String(".y")).toDouble()),
                                                float(parameters.value(region + QLatin1String(".w")).toDouble()),
                                                float(parameters.value(region + QLatin1String(".h")).toDouble())));
    }
    for (const drift::GpuSamplerParam &sampler : gpu.samplerParams) {
        if (sampler.type != drift::EffectParamType::Audio)
            continue;
        const std::array<float, 3> scalars = aux ? aux->audioScalars.value(sampler.key) : std::array<float, 3>{};
        for (int s = 0; s < 3; ++s) {
            const int loc = program->uniformLocation(sampler.key + QLatin1String(kAudioScalarSuffixes[s]));
            if (loc >= 0)
                program->setUniformValue(loc, scalars[static_cast<std::size_t>(s)]);
        }
    }
    const std::array<float, 3> global = aux ? aux->globalAudio : std::array<float, 3>{};
    for (int s = 0; s < 3; ++s) {
        const int loc = program->uniformLocation(kGlobalAudioUniforms[s]);
        if (loc >= 0)
            program->setUniformValue(loc, global[static_cast<std::size_t>(s)]);
    }

    for (auto it = parameters.constBegin(); it != parameters.constEnd(); ++it) {
        if (drift::isEngineBoundGpuUniform(it.key()) || handled.contains(it.key()))
            continue;
        // A vec2 param travels as "<key>.x" and "<key>.y"; the shader sees one vec2 under <key>.
        if (it.key().endsWith(QLatin1String(".y"))
            && parameters.contains(it.key().chopped(2) + QLatin1String(".x"))) {
            continue;
        }
        if (it.key().endsWith(QLatin1String(".x"))) {
            const QString base = it.key().chopped(2);
            const auto yIt = parameters.constFind(base + QLatin1String(".y"));
            if (yIt != parameters.constEnd()) {
                const int vecLoc = program->uniformLocation(base);
                if (vecLoc >= 0) {
                    program->setUniformValue(vecLoc, QVector2D(float(it.value().toDouble()),
                                                               float(yIt->toDouble())));
                }
                continue;
            }
        }
        const int loc = program->uniformLocation(it.key());
        if (loc < 0)
            continue;
        const QVariant &value = it.value();
        if (value.typeId() == QMetaType::Bool) {
            program->setUniformValue(loc, value.toBool() ? 1.f : 0.f);
        } else if (value.userType() == qMetaTypeId<drift::GpuFloatArray>()) {
            const auto array = value.value<drift::GpuFloatArray>();
            if (array.tupleSize > 0 && !array.values.isEmpty()) {
                program->setUniformValueArray(loc, array.values.constData(),
                                              static_cast<int>(array.values.size() / array.tupleSize),
                                              array.tupleSize);
            }
        } else if (value.typeId() == QMetaType::QVector2D) {
            program->setUniformValue(loc, value.value<QVector2D>());
        } else if (value.typeId() == QMetaType::QVector3D) {
            program->setUniformValue(loc, value.value<QVector3D>());
        } else if (value.typeId() == QMetaType::QVector4D) {
            program->setUniformValue(loc, value.value<QVector4D>());
        } else if (value.typeId() == QMetaType::QString) {
            const QString s = value.toString();
            // File-path params must not fall through to s.toFloat(). A path currently binds as
            // 0.0, which is harmless today but bites the moment a gpu package grows a file param.
            if (s.contains(QLatin1Char('/')) || s.endsWith(QLatin1String(".glb"))
                || s.endsWith(QLatin1String(".gltf"))) {
                continue;
            }
            if (s.startsWith(QLatin1Char('#'))) {
                // #rrggbbaa (an alpha colour param) binds as a vec4; Qt would read the same
                // digits as #aarrggbb, so the channels are split by hand.
                if (s.size() == 9) {
                    const QColor c(s.left(7));
                    const float a = float(s.right(2).toInt(nullptr, 16)) / 255.f;
                    program->setUniformValue(loc, QVector4D(float(c.redF()), float(c.greenF()),
                                                            float(c.blueF()), a));
                } else {
                    const QColor c(s);
                    program->setUniformValue(loc, QVector3D(float(c.redF()), float(c.greenF()),
                                                            float(c.blueF())));
                }
            } else if (it.key() == QLatin1String("position") || it.key() == QLatin1String("blendMode")) {
                float mode = 0.f;
                if (s == QLatin1String("right") || s == QLatin1String("add"))
                    mode = 1.f;
                else if (s == QLatin1String("top") || s == QLatin1String("screen"))
                    mode = 2.f;
                else if (s == QLatin1String("bottom"))
                    mode = 3.f;
                else if (s == QLatin1String("random"))
                    mode = 4.f;
                program->setUniformValue(loc, mode);
            } else {
                program->setUniformValue(loc, s.toFloat());
            }
        } else {
            program->setUniformValue(loc, float(value.toDouble()));
        }
    }
}

namespace {

// Uploads this frame's 111 landmarks beside the reference uv. False when the parameter map has
// no landmarks, which is how a lost face reaches here.
bool uploadFace111Mesh(GlRuntime &rt, QOpenGLExtraFunctions *gl,
                       const QMap<QString, QVariant> &parameters)
{
    const QVariant value = parameters.value(QStringLiteral("u_faceLandmarks111"));
    if (value.userType() != qMetaTypeId<drift::GpuFloatArray>())
        return false;
    const QVector<float> points = value.value<drift::GpuFloatArray>().values;
    constexpr int kCount = drift::face111::kPoints;
    if (points.size() != kCount * 2)
        return false;

    std::array<float, kCount * 4> verts{};
    for (int i = 0; i < kCount; ++i) {
        verts[size_t(i * 4)] = points[2 * i];
        verts[size_t(i * 4 + 1)] = points[2 * i + 1];
        verts[size_t(i * 4 + 2)] = drift::face111::kReferenceUv[size_t(2 * i)];
        verts[size_t(i * 4 + 3)] = drift::face111::kReferenceUv[size_t(2 * i + 1)];
    }

    auto &mesh = rt.face111Mesh;
    if (!mesh.vao) {
        gl->glGenVertexArrays(1, &mesh.vao);
        gl->glGenBuffers(1, &mesh.vbo);
        gl->glGenBuffers(1, &mesh.ibo);
        gl->glBindVertexArray(mesh.vao);
        gl->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        gl->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(sizeof(verts)), nullptr, GL_STREAM_DRAW);
        gl->glEnableVertexAttribArray(0);
        gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                                  reinterpret_cast<void *>(0));
        gl->glEnableVertexAttribArray(1);
        gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float),
                                  reinterpret_cast<void *>(2 * sizeof(float)));
        gl->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
        gl->glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(sizeof(drift::face111::kTriangles)),
                         drift::face111::kTriangles.data(), GL_STATIC_DRAW);
        gl->glBindVertexArray(0);
        mesh.vertexCount = kCount;
        mesh.indexCount = int(drift::face111::kTriangles.size());
    }
    gl->glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    gl->glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(sizeof(verts)), verts.data());
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

} // namespace

namespace {

// Tightly packed RGBA8 with the state every sampler param wants: clamped, linear.
GLuint uploadRgba8(QOpenGLExtraFunctions *gl, int width, int height, const void *pixels)
{
    GLuint tex = 0;
    gl->glGenTextures(1, &tex);
    gl->glBindTexture(GL_TEXTURE_2D, tex);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    return tex;
}

} // namespace

GLuint transparentTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl)
{
    if (!rt.sharedTransparentTexture) {
        const uint8_t pixel[4] = {0, 0, 0, 0};
        rt.sharedTransparentTexture = uploadRgba8(gl, 1, 1, pixel);
    }
    return rt.sharedTransparentTexture;
}

namespace {

// An image param's picture, re-uploaded when the file's mtime changes. Unreadable files and
// missing paths show transparent black.
GLuint paramImageTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return transparentTexture(rt, gl);
    const qint64 modifiedMs = info.lastModified().toMSecsSinceEpoch();
    const auto it = rt.paramImages.find(path);
    if (it != rt.paramImages.end() && it->second.modifiedMs == modifiedMs)
        return it->second.texture ? it->second.texture : transparentTexture(rt, gl);
    if (it != rt.paramImages.end() && it->second.texture)
        gl->glDeleteTextures(1, &it->second.texture);

    GLuint tex = 0;
    QImage image;
    if (image.load(path) && !image.isNull()) {
        tex = uploadTexture(gl, image);
    } else {
        qWarning("GlRuntime: failed to load image param '%s'", qPrintable(path));
    }
    rt.paramImages[path] = {modifiedMs, tex};
    return tex ? tex : transparentTexture(rt, gl);
}

// A gradient or curve value baked to 256x1, most recently used first.
GLuint bakedLookupTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, bool curve, const QString &json,
                          bool periodic = false)
{
    const QString key = (curve ? (periodic ? QStringLiteral("hue|") : QStringLiteral("curve|"))
                               : QStringLiteral("gradient|"))
        + json;
    const auto it = std::find_if(rt.bakedLookups.begin(), rt.bakedLookups.end(),
                                 [&key](const GlRuntime::BakedLookup &entry) { return entry.key == key; });
    if (it != rt.bakedLookups.end()) {
        rt.bakedLookups.splice(rt.bakedLookups.begin(), rt.bakedLookups, it);
        return it->texture;
    }
    const QByteArray rgba = curve ? drift::bakeCurve(json, periodic) : drift::bakeGradient(json);
    if (rgba.isEmpty())
        return transparentTexture(rt, gl);
    rt.bakedLookups.push_front({key, uploadRgba8(gl, 256, 1, rgba.constData())});
    while (rt.bakedLookups.size() > GlRuntime::kMaxBakedLookups) {
        gl->glDeleteTextures(1, &rt.bakedLookups.back().texture);
        rt.bakedLookups.pop_back();
    }
    return rt.bakedLookups.front().texture;
}

// A look's .cube file baked to 1089x33, most recently used first. A look that does not resolve or
// does not parse shows the identity.
GLuint lutTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &lookId, bool *isIdentity)
{
    static const std::shared_ptr<const QByteArray> identity =
        std::make_shared<const QByteArray>(drift::bakeTiledRgba8(drift::identityLut(33)));
    QString path;
    std::shared_ptr<const QByteArray> source = drift::bakedLutForId(lookId, &path);
    *isIdentity = !source;
    const QString key = source ? path : QStringLiteral("identity");
    if (!source)
        source = identity;

    const auto it = std::find_if(rt.lutTextures.begin(), rt.lutTextures.end(),
                                 [&key](const GlRuntime::LutTexture &entry) { return entry.key == key; });
    if (it != rt.lutTextures.end() && it->source == source) {
        rt.lutTextures.splice(rt.lutTextures.begin(), rt.lutTextures, it);
        return it->texture;
    }
    if (it != rt.lutTextures.end()) {
        gl->glDeleteTextures(1, &it->texture);
        rt.lutTextures.erase(it);
    }
    rt.lutTextures.push_front({key, source, uploadRgba8(gl, 1089, 33, source->constData())});
    while (rt.lutTextures.size() > GlRuntime::kMaxLutTextures) {
        gl->glDeleteTextures(1, &rt.lutTextures.back().texture);
        rt.lutTextures.pop_back();
    }
    return rt.lutTextures.front().texture;
}

} // namespace

GLuint uploadAudioTexture(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &key, const QByteArray &rgba)
{
    GLuint &texture = rt.audioTextures[key];
    if (!texture) {
        texture = uploadRgba8(gl, 512, 2, rgba.constData());
        return texture;
    }
    gl->glBindTexture(GL_TEXTURE_2D, texture);
    gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 2, GL_RGBA, GL_UNSIGNED_BYTE, rgba.constData());
    return texture;
}

GlTarget runPipeline(GlRuntime &rt, QOpenGLExtraFunctions *gl, const QString &cacheKey,
                     const drift::GpuEffectDefinition &gpu, const std::vector<const GlTarget *> &sources,
                     const QMap<QString, QVariant> &parameters, drift::TimeUs timeUs, double progress,
                     const QSize &canvasSize, const PipelineAux *aux)
{
    CompiledEffect *compiled = rt.compile(cacheKey, gpu);
    if (!compiled || !compiled->ok || compiled->passes.size() != size_t(gpu.passes.size()))
        return {};

    auto sourceTexAt = [&](int index) -> GLuint {
        if (index < 0 || index >= int(sources.size()))
            return sources.empty() ? 0 : sources[0]->texture();
        return sources[size_t(index)]->texture();
    };

    std::map<QString, GlTarget> buffers;
    bool failed = false;
    bool floatBuffers = gpu.usesFloatBuffers() && rt.supportsFloatTargets();
    for (int attempt = 0; attempt < 2; ++attempt) {
        failed = false;
        for (const drift::GpuEffectBufferSpec &spec : gpu.intermediateBuffers) {
            const int w = qMax(1, int(std::lround(canvasSize.width() * spec.scale)));
            const int h = qMax(1, int(std::lround(canvasSize.height() * spec.scale)));
            const bool wantFloat = floatBuffers && spec.format != drift::GpuBufferFormat::Rgba8;
            GlTarget target = rt.acquireTarget(w, h, false, wantFloat);
            if (!target.isValid()) {
                qWarning("GlRuntime: FBO alloc failed for buffer %s", qPrintable(spec.id));
                failed = true;
                break;
            }
            buffers.emplace(spec.id, std::move(target));
        }
        if (!failed || !floatBuffers)
            break;
        for (auto &entry : buffers)
            rt.releaseTarget(std::move(entry.second));
        buffers.clear();
        floatBuffers = false;
    }

    std::map<QString, GLuint> textures;
    for (const drift::GpuEffectTextureSpec &spec : gpu.textures)
        textures[spec.id] = staticTexture(rt, gl, spec.path);

    // One texture per sampler param, bound per pass below. Track and trackMask take the texture
    // the compositor rendered for them; audio has no input until its analysis lands.
    GLint maxUnits = 0;
    std::vector<GLuint> paramTextures;
    // "<key>_identity" is 1 for a curve that maps to itself or a look that does not resolve, so
    // the shader can skip the 8-bit lookup and defaults stay bit-exact.
    std::vector<float> paramIdentity;
    if (!gpu.samplerParams.isEmpty()) {
        gl->glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &maxUnits);
        for (const drift::GpuSamplerParam &sampler : gpu.samplerParams) {
            const QVariant value = parameters.value(sampler.key);
            paramIdentity.push_back(0.f);
            switch (sampler.type) {
            case drift::EffectParamType::Image:
                paramTextures.push_back(paramImageTexture(rt, gl, value.toString()));
                break;
            case drift::EffectParamType::Gradient:
                paramTextures.push_back(bakedLookupTexture(rt, gl, false, value.toString()));
                break;
            case drift::EffectParamType::Curve:
                paramTextures.push_back(bakedLookupTexture(rt, gl, true, value.toString(), sampler.hueCurve));
                paramIdentity.back() = drift::curveIsIdentity(value.toString(), sampler.hueCurve) ? 1.f : 0.f;
                break;
            case drift::EffectParamType::Lut: {
                bool identity = false;
                paramTextures.push_back(lutTexture(rt, gl, value.toString(), &identity));
                paramIdentity.back() = identity ? 1.f : 0.f;
                break;
            }
            case drift::EffectParamType::Track:
            case drift::EffectParamType::TrackMask:
            case drift::EffectParamType::Audio: {
                const GLuint input = aux ? aux->paramTextures.value(sampler.key) : 0u;
                paramTextures.push_back(input ? input : transparentTexture(rt, gl));
                break;
            }
            default:
                paramTextures.push_back(transparentTexture(rt, gl));
                break;
            }
        }
    }

    GLuint depthTex = 0;
    QSize depthSize;
    if (gpu.needsDepth && aux && aux->depth) {
        depthTex = depthTexture(rt, gl, *aux->depth);
        if (depthTex)
            depthSize = aux->depth->size;
    }

    GlTarget canvas = rt.acquireTarget(canvasSize.width(), canvasSize.height());
    if (!canvas.isValid()) {
        qWarning("GlRuntime: canvas FBO alloc failed");
        failed = true;
    }

    for (int i = 0; !failed && i < gpu.passes.size(); ++i) {
        const drift::GpuEffectPass &pass = gpu.passes[i];
        QOpenGLShaderProgram *program = compiled->passes[size_t(i)].program.get();

        QSize inputSize = canvasSize;

        GlTarget *outTarget = nullptr;
        if (pass.output.type == drift::GpuEffectPassOutput::Type::Canvas) {
            outTarget = &canvas;
        } else {
            const auto it = buffers.find(pass.output.bufferId);
            if (it == buffers.end()) {
                failed = true;
                break;
            }
            outTarget = &it->second;
        }

        // A mesh pass starts from a copy of its input 0 and draws only where the face is, so
        // everything outside the mesh — or the whole frame when the face is lost — passes through.
        const bool face111 = pass.geometry == drift::GpuEffectPass::Geometry::Face111;
        bool drawMesh = true;
        if (face111) {
            const drift::GpuEffectPassInput &in = pass.inputs.first();
            GLuint base = 0;
            if (in.type == drift::GpuEffectPassInput::Type::SourceTexture) {
                base = sourceTexAt(in.sourceIndex);
            } else if (in.type == drift::GpuEffectPassInput::Type::Buffer) {
                const auto it = buffers.find(in.bufferId);
                base = it == buffers.end() ? 0 : it->second.texture();
            }
            if (!base || !blitTextureToTarget(rt, gl, base, *outTarget)) {
                failed = true;
                break;
            }
            drawMesh = uploadFace111Mesh(rt, gl, parameters);
        }

        outTarget->fbo->bind();
        gl->glViewport(0, 0, outTarget->width, outTarget->height);
        gl->glDisable(GL_BLEND);
        if (!face111) {
            gl->glClearColor(0.f, 0.f, 0.f, 0.f);
            gl->glClear(GL_COLOR_BUFFER_BIT);
        }

        program->bind();
        setPackageUniforms(program, gpu, parameters, inputSize, timeUs, progress, aux);

        // Bind all declared inputs: unit 0 → u_currentTexture, unit i → u_texture{i}.
        const QList<drift::GpuEffectPassInput> inputs =
            pass.inputs.isEmpty() ? QList<drift::GpuEffectPassInput>{drift::GpuEffectPassInput{}}
                                  : pass.inputs;
        int fromUnit = -1;
        int toUnit = -1;
        for (int texUnit = 0; texUnit < inputs.size(); ++texUnit) {
            const drift::GpuEffectPassInput &in = inputs[texUnit];
            GLuint tex = 0;
            switch (in.type) {
            case drift::GpuEffectPassInput::Type::SourceTexture:
                tex = sourceTexAt(in.sourceIndex);
                if (in.sourceIndex == 0)
                    fromUnit = texUnit;
                else if (in.sourceIndex == 1)
                    toUnit = texUnit;
                break;
            case drift::GpuEffectPassInput::Type::Buffer: {
                const auto it = buffers.find(in.bufferId);
                if (it == buffers.end()) {
                    failed = true;
                    break;
                }
                tex = it->second.texture();
                if (texUnit == 0)
                    inputSize = QSize(it->second.width, it->second.height);
                break;
            }
            case drift::GpuEffectPassInput::Type::Texture: {
                const auto it = textures.find(in.textureId);
                tex = it == textures.end() ? 0 : it->second;
                break;
            }
            }
            if (failed)
                break;

            gl->glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + texUnit));
            gl->glBindTexture(GL_TEXTURE_2D, tex);
            if (texUnit == 0)
                program->setUniformValue("u_currentTexture", 0);
            else
                program->setUniformValue(qPrintable(QStringLiteral("u_texture%1").arg(texUnit)), texUnit);
        }

        if (!failed) {
            // Transition-friendly aliases pointing at whichever units hold source 0 and source 1.
            // uniformLocation() returns -1 for names a shader does not declare, so this is free.
            if (fromUnit >= 0)
                program->setUniformValue("u_fromTexture", fromUnit);
            if (toUnit >= 0)
                program->setUniformValue("u_toTexture", toUnit);

            if (gpu.usesFloatBuffers())
                program->setUniformValue("u_floatBuffers", floatBuffers ? 1.f : 0.f);

            // Re-apply resolution after possible buffer-sized primary input.
            program->setUniformValue("u_resolution",
                                     QVector2D(float(inputSize.width()), float(inputSize.height())));

            // Only a param this pass declares takes a unit, so the index counts those alone, as
            // Forge's paramSamplers does.
            int samplerIndex = 0;
            for (int p = 0; p < gpu.samplerParams.size(); ++p) {
                const int loc = program->uniformLocation(gpu.samplerParams[p].key);
                if (loc < 0)
                    continue;
                const int identityLoc =
                    program->uniformLocation(gpu.samplerParams[p].key + QLatin1String("_identity"));
                if (identityLoc >= 0)
                    program->setUniformValue(identityLoc, paramIdentity[size_t(p)]);
                const int unit = paramSamplerUnit(int(inputs.size()), samplerIndex++);
                if (unit >= maxUnits) {
                    static bool warned = false;
                    if (!warned) {
                        warned = true;
                        qWarning("GlRuntime: no texture unit left for parameter '%s'",
                                 qPrintable(gpu.samplerParams[p].key));
                    }
                    continue;
                }
                gl->glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
                gl->glBindTexture(GL_TEXTURE_2D, paramTextures[size_t(p)]);
                program->setUniformValue(loc, unit);
            }
            gl->glActiveTexture(GL_TEXTURE0);

            if (gpu.needsDepth) {
                gl->glActiveTexture(GL_TEXTURE0 + kDepthTextureUnit);
                gl->glBindTexture(GL_TEXTURE_2D, depthTex);
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_depthTexture", kDepthTextureUnit);
                program->setUniformValue("u_depthResolution",
                                         QVector2D(float(qMax(1, depthSize.width())),
                                                   float(qMax(1, depthSize.height()))));
                program->setUniformValue("u_hasDepth", depthTex ? 1.f : 0.f);
            }

            if (gpu.needsMask) {
                const GLuint maskTex = aux ? aux->clipMask : 0;
                gl->glActiveTexture(GL_TEXTURE0 + kClipMaskTextureUnit);
                gl->glBindTexture(GL_TEXTURE_2D, maskTex);
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_clipMask", kClipMaskTextureUnit);
                program->setUniformValue("u_hasClipMask", maskTex ? 1.f : 0.f);
            }

            if (gpu.needsGlyphIndex) {
                const GLuint glyphTex = aux ? aux->glyphIndex : 0;
                gl->glActiveTexture(GL_TEXTURE0 + kGlyphIndexTextureUnit);
                gl->glBindTexture(GL_TEXTURE_2D, glyphTex);
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_glyphIndex", kGlyphIndexTextureUnit);
                const std::array<float, 3> counts = glyphTex ? aux->glyphCounts : std::array<float, 3>{};
                program->setUniformValue("u_glyphCounts", QVector4D(counts[0], counts[1], counts[2], glyphTex ? 1.f : 0.f));
            }

            if (gpu.historyFrames > 0) {
                HistoryBinding h;
                if (aux && aux->history.atlas && (aux->history.count > 0 || gpu.sourceUnits)) {
                    h = aux->history;
                } else {
                    h.atlas = sourceTexAt(0);
                    h.atlasSize = h.tileSize = canvasSize;
                }
                gl->glActiveTexture(GL_TEXTURE0 + kHistoryTextureUnit);
                gl->glBindTexture(GL_TEXTURE_2D, h.atlas);
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_historyTexture", kHistoryTextureUnit);
                program->setUniformValue("u_historyGrid",
                                         QVector4D(float(h.columns), float(h.ringSize), float(h.count),
                                                   float(h.newest)));
                program->setUniformValue("u_historyAtlas",
                                         QVector2D(float(qMax(1, h.atlasSize.width())),
                                                   float(qMax(1, h.atlasSize.height()))));
                program->setUniformValue("u_historyTile",
                                         QVector2D(float(qMax(1, h.tileSize.width())),
                                                   float(qMax(1, h.tileSize.height()))));
            }

            if (gpu.sourceUnits) {
                program->setUniformValue("u_sourceFps", aux && aux->sourceFps > 0.f ? aux->sourceFps
                                                        : (aux && aux->frameRate > 0 ? float(aux->frameRate) : 30.f));
                program->setUniformValue("u_projectFps", aux && aux->frameRate > 0 ? float(aux->frameRate) : 30.f);
                program->setUniformValue("u_sourcePhase", aux ? aux->sourcePhase : 0.f);
                program->setUniformValue("u_sourceStep", aux ? aux->sourceStep : 1.f);
            }

            if (gpu.futureFrames > 0 && gpu.sourceUnits) {
                program->setUniformValue("u_futureCount", float(aux ? aux->futureCount : 0));
                program->setUniformValue("u_futureSlot", float(aux ? aux->neighbourPast : 0));
            } else if (gpu.futureFrames > 0) {
                const int have = aux ? qBound(0, aux->futureCount, 2) : 0;
                for (int k = 0; k < 2; ++k) {
                    const GLuint tex = have > 0 ? aux->future[size_t(qMin(k, have - 1))] : sourceTexAt(0);
                    gl->glActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + kFutureTextureUnit - k));
                    gl->glBindTexture(GL_TEXTURE_2D, tex);
                    program->setUniformValue(k == 0 ? "u_futureTexture1" : "u_futureTexture2",
                                             kFutureTextureUnit - k);
                }
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_futureCount", float(have));
            }

            if (gpu.needsPrevOutput) {
                const GLuint prev = aux ? aux->prevOutput : 0;
                gl->glActiveTexture(GL_TEXTURE0 + kPrevOutputTextureUnit);
                gl->glBindTexture(GL_TEXTURE_2D, prev ? prev : transparentTexture(rt, gl));
                gl->glActiveTexture(GL_TEXTURE0);
                program->setUniformValue("u_prevOutput", kPrevOutputTextureUnit);
            }

            if (face111) {
                if (drawMesh) {
                    const QRectF &b = pass.templateBounds;
                    program->setUniformValue("u_templateBounds",
                                             QVector4D(float(b.x()), float(b.y()),
                                                       float(b.width()), float(b.height())));
                    program->setUniformValue("u_meshAspect",
                                             float(canvasSize.height())
                                                 / float(qMax(1, canvasSize.width())));
                    gl->glBindVertexArray(rt.face111Mesh.vao);
                    gl->glDrawElements(GL_TRIANGLES, rt.face111Mesh.indexCount, GL_UNSIGNED_INT,
                                       nullptr);
                    gl->glBindVertexArray(0);
                }
            } else {
                gl->glBindVertexArray(rt.vao);
                gl->glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                gl->glBindVertexArray(0);
            }
        }

        program->release();
        outTarget->fbo->release();
    }

    for (auto &entry : buffers)
        rt.releaseTarget(std::move(entry.second));
    buffers.clear();

    if (failed) {
        qWarning("GlRuntime: pass failed for %s — passthrough", qPrintable(cacheKey));
        rt.releaseTarget(std::move(canvas));
        return {};
    }
    return canvas;
}

} // namespace drift::gl
