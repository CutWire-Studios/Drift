#pragma once

#include "core/effects/EffectPreset.h"

#include <QList>
#include <QMetaType>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace drift {

// The most past source frames a package may ask for with "history".
inline constexpr int kMaxHistoryFrames = 32;
// The most of those a package may have decoded on demand with "historyExact".
inline constexpr int kMaxHistoryExactFrames = 2;
// The most source frames after the current one a package may ask for with "future".
inline constexpr int kMaxFutureFrames = 2;
// With "historyUnits": "source", the most source frames on either side of the current one.
inline constexpr int kMaxSourceNeighbourFrames = 4;

// A vecN[] uniform carried through the parameter map. Only the engine produces these — the face
// contour loops are the one thing too large to spell out as named scalars, and 128 points would
// otherwise mean 256 uniformLocation() lookups per pass.
//
// Never reaches Effect::parameters, so it never has to survive JSON: applyFaceUniforms injects it
// into the transient map that resolvedEffectParameters hands to the executor.
struct GpuFloatArray
{
    QVector<float> values;
    int tupleSize = 2; // 2 -> vec2[], 3 -> vec3[]
};

// Uniforms the executor binds itself, from its own state rather than from the parameter map.
// Binding them again from a parameter of the same name would just overwrite the real value.
inline bool isEngineBoundGpuUniform(const QString &name)
{
    if (name == QLatin1String("u_resolution") || name == QLatin1String("u_time")
        || name == QLatin1String("u_timeUs") || name == QLatin1String("u_frameIndex")
        || name == QLatin1String("u_frameRate")
        || name == QLatin1String("u_currentTexture") || name == QLatin1String("u_progress")
        || name == QLatin1String("u_fromTexture") || name == QLatin1String("u_toTexture")
        || name == QLatin1String("u_hasDepth") || name == QLatin1String("u_floatBuffers") || name == QLatin1String("u_templateBounds")
        || name == QLatin1String("u_clipMask") || name == QLatin1String("u_hasClipMask")
        || name == QLatin1String("u_meshAspect") || name == QLatin1String("u_prevOutput")
        || name == QLatin1String("u_sourceFps") || name == QLatin1String("u_sourcePhase")
        || name == QLatin1String("u_sourceStep") || name == QLatin1String("u_projectFps")
        || name == QLatin1String("u_contentRect") || name == QLatin1String("u_glyphIndex")
        || name == QLatin1String("u_glyphCounts")) {
        return true;
    }
    // The depth map and its size, bound for "requires": "depth" packages.
    if (name.startsWith(QLatin1String("u_depth")) || name.startsWith(QLatin1String("u_history"))
        || name.startsWith(QLatin1String("u_future")))
        return true;
    // Extra samplers bound for multi-input passes: u_texture1, u_texture2, ...
    return name.startsWith(QLatin1String("u_texture"));
}

// The matrices, camera, resolution and light uniforms the procedural renderer binds for every
// user shader (docs/procedural.md, "Shader contract"). A package param or a scene:add uniform of one
// of these names would be overwritten each draw. u_time, u_timeUs, u_frameIndex, u_frameRate and
// u_resolution are already engine-bound above and shared with effects.
inline bool isProceduralContractUniform(const QString &name)
{
    static const QStringList names{
        QStringLiteral("u_model"),       QStringLiteral("u_view"),        QStringLiteral("u_proj"),
        QStringLiteral("u_normalMatrix"), QStringLiteral("u_cameraPos"),  QStringLiteral("u_renderResolution"),
        QStringLiteral("u_lightCount"),  QStringLiteral("u_lightPos"),    QStringLiteral("u_lightDir"),
        QStringLiteral("u_lightColor"),  QStringLiteral("u_lightParams"),
        QStringLiteral("u_invViewProj"), QStringLiteral("u_shadowPass"), QStringLiteral("u_shadowMap"),
        QStringLiteral("u_shadowMatrix"), QStringLiteral("u_lightShadow"), QStringLiteral("u_driftEnvironment"),
        QStringLiteral("u_driftLightColor"), QStringLiteral("u_driftLinear")};
    // The Light clips of the timeline, see ProceduralIncludes::sceneLights().
    return names.contains(name) || name.startsWith(QLatin1String("u_driftScene"));
}

// Names package JSON must not claim. Wider than the above: the per-frame face anchors travel to
// the shader *through* the parameter map, so they must still be bound from it, but a package
// declaring its own u_face* slider would collide with what the engine injects.
inline bool isReservedGpuUniform(const QString &name)
{
    return isEngineBoundGpuUniform(name) || name.startsWith(QLatin1String("u_face"))
           || name == QLatin1String("u_audioLevel") || name == QLatin1String("u_audioBass")
           || name == QLatin1String("u_audioBeat") || name == QLatin1String("u_direction")
           || isProceduralContractUniform(name);
}

// What an intermediate buffer stores per texel. The half-float formats hold values outside [0, 1]
// and keep their sign; Rg16F is stored as RGBA16F, so it is no smaller in memory. Where the GL
// context cannot render to half float the runtime allocates Rgba8 instead.
enum class GpuBufferFormat { Rgba8, Rgba16F, Rg16F };

struct GpuEffectBufferSpec
{
    QString id;
    double scale = 1.0;
    GpuBufferFormat format = GpuBufferFormat::Rgba8;
};

// Static image asset loaded from the package dir and bound as a sampler.
struct GpuEffectTextureSpec
{
    QString id;
    QString file; // relative to packageDir
    QString path; // resolved absolute path
};

struct GpuEffectPassInput
{
    enum class Type { SourceTexture, Buffer, Texture };
    Type type = Type::SourceTexture;
    QString bufferId;    // Buffer
    QString textureId;   // Texture
    int sourceIndex = 0; // SourceTexture: 0 = from/primary, 1 = to, ...
};

struct GpuEffectPassOutput
{
    enum class Type { Buffer, Canvas };
    Type type = Type::Canvas;
    QString bufferId;
};

struct GpuEffectPass
{
    // Quad covers the output. Face111 copies input 0 into the output, then draws GPUPixel's
    // 111-point face mesh over it from u_faceLandmarks111, so a template image painted against
    // the reference face lands on the tracked one. Effects with "requires": "face" only.
    enum class Geometry { Quad, Face111 };

    int passIndex = 0;
    QString fragmentShaderFile;   // relative filename from the package JSON
    QString fragmentShaderSource; // loaded GLSL
    QList<GpuEffectPassInput> inputs;
    GpuEffectPassOutput output;
    Geometry geometry = Geometry::Quad;
    // Face111: where the template image sits on the reference face, in its 1280-pixel frame.
    QRectF templateBounds;
};

// A parameter the runtime binds as a sampler2D: an image, a baked gradient or curve, or a track.
struct GpuSamplerParam
{
    QString key;
    EffectParamType type = EffectParamType::Image;
    bool hueCurve = false; // a curve with "curveMode": "hue"
};

// Parsed, validated GPU package pipeline (effect.json / transition.json + shaders).
struct GpuEffectDefinition
{
    QString packageDir;
    QList<GpuEffectBufferSpec> intermediateBuffers;
    bool usesFloatBuffers() const
    {
        for (const GpuEffectBufferSpec &b : intermediateBuffers)
            if (b.format != GpuBufferFormat::Rgba8)
                return true;
        return false;
    }
    QList<GpuEffectTextureSpec> textures;
    QList<GpuEffectPass> passes;
    // "requires": "depth": the depth prelude is compiled into every pass and the clip's depth map
    // is bound beside the declared inputs. See docs/gpu-effects.md.
    bool needsDepth = false;
    // "requires": "mask": the mask prelude is compiled into every pass and the clip's folded mask
    // stack is bound beside the declared inputs. The package consumes the masks: the clip is no
    // longer cut out by them. See docs/gpu-effects.md.
    bool needsMask = false;
    // "requires": "glyphIndex": the glyph prelude is compiled into every pass and, on a text clip,
    // the per-glyph index raster is bound beside the declared inputs. Elsewhere u_glyphCounts.w is 0.
    bool needsGlyphIndex = false;
    // "history": N source frames before the current one are kept for the clip and sampled with
    // historyFrame(age, uv). 0 for packages that do not look back. See docs/gpu-effects.md.
    int historyFrames = 0;
    // "historyExact": N: the N frames before the current one are decoded when the ring lacks them
    // (after a seek, a pause, an export start), so the effect always sees them. At most `historyFrames`.
    int historyExactFrames = 0;
    // "future": N: the N source frames after the current one are decoded for the effect and sampled with
    // futureFrame(ahead, uv). 0 for packages that do not look ahead.
    int futureFrames = 0;
    // "historyUnits": "source": historyExact and future count the clip's own source frames (the ones
    // the media holds) around the one shown, not project frames, and are read from decoded neighbours
    // instead of the history ring. `historyFrames` is then just the prelude switch.
    bool sourceUnits = false;
    // "padding": f: the clip frame grows by f of its width and height on every side before this effect
    // runs, transparent where the clip is not, so the effect can draw past the frame (a shadow). The
    // layer is drawn at the larger size, so the extra reaches the canvas. u_contentRect says where the
    // clip sits inside it. 0 for packages that stay inside the frame.
    float padding = 0.f;
    // "previousOutput": true: u_prevOutput is this effect's own result from the previous project frame.
    bool needsPrevOutput = false;
    // Parameters bound beyond plain scalars, from the package's parameter list (declaration order).
    QList<GpuSamplerParam> samplerParams;
    QStringList regionParams; // bound as a vec4 under the key
    // A pass reads u_audioLevel, u_audioBass or u_audioBeat, so the Timeline mix is analysed for it.
    bool usesGlobalAudio = false;
    bool valid = false;
    QString errorMessage;
};

} // namespace drift

Q_DECLARE_METATYPE(drift::GpuFloatArray)
