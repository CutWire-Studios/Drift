#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <vector>

// Args of the canvas toolbox's ops, registered in CanvasOps.cpp.

namespace drift::mcp {

// Blend modes; set_blend_mode's `mode` and a shading layer's `blend`.
enum class CanvasBlendMode {
    normal, multiply, screen, overlay, add, darken, lighten, colorBurn, linearBurn, darkerColor, colorDodge,
    lighterColor, softLight, hardLight, vividLight, linearLight, pinLight, hardMix, difference, exclusion,
    subtract, divide, hue, saturation, color, luminosity
};
enum class CanvasFadeCurve { linear, smooth, equalPower, custom };
enum class CanvasFadeEdge { in, out, both };
enum class CanvasAnimWhich { animIn, animOut };
enum class CanvasAnimEase { linear, easeInOut, easeOut, back };
enum class CanvasCropUnits { normalized, pixels };
enum class CanvasStyleLayerKind { fill, stroke, shadow, glow, extrude };
enum class CanvasStabilizeMode { bake, keyframes };
enum class CanvasReframeMode { face, center, motion };
enum class FitFrameMode { fit, fill };
enum class MotionBlurQualityArg { automatic, low, high };
enum class SceneLightingArg { off, add, replace };
enum class SceneToneMapArg { none, aces, agx };

enum class CanvasMaskShape { none, rectangle, ellipse, star, heart, bars, split, freeform, media, matte, sequence };
enum class CanvasMaskCombine { add, subtract, intersect };
enum class CanvasMaskFit { stretch, fit, fill };
enum class CanvasMaskChannel { luma, alpha };
enum class CanvasMaskTimeBase { host, adjustment };

enum class CanvasPaintKind { solid, gradient, texture, effect };
enum class CanvasGradientKind { linear, radial, sweep };
enum class CanvasGradientSpace { block, line, word, glyph, accentRun };
enum class CanvasTextureSource { image, video };
enum class CanvasEffectId { shine, shimmer, neonPulse, glitch, chrome, dissolve };
enum class CanvasStrokeAlign { center, outside, inside };
enum class CanvasStrokeDash { solid, dash, dot, dashdot };
enum class CanvasStrokeJoin { miter, round, bevel };
enum class CanvasStrokeCap { butt, round, square };
enum class CanvasExtrudeMode { extrude, longShadow };
enum class CanvasLayerScope { all, base, accent, role };
enum class CanvasFillKind { none, solid, linear, radial };
enum class CanvasStrokeStyle { none, solid, dash, dot, dashdot };
enum class CanvasFillRule { nonzero, evenodd };

// The name an enum has on the wire.
QString toName(CanvasBlendMode value);
QString toName(CanvasFadeCurve value);
QString toName(CanvasFadeEdge value);
QString toName(CanvasAnimWhich value);
QString toName(CanvasAnimEase value);
QString toName(CanvasStyleLayerKind value);
QString toName(CanvasStabilizeMode value);
QString toName(CanvasReframeMode value);
QString toName(CanvasMaskShape value);
QString toName(CanvasMaskCombine value);
QString toName(CanvasMaskFit value);
QString toName(CanvasMaskChannel value);

struct SetTransformArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<double> positionX;
    std::optional<double> positionY;
    std::optional<double> scaleX;
    std::optional<double> scaleY;
    std::optional<double> scale;
    std::optional<double> rotation;
    std::optional<bool> layer3d;
    std::optional<bool> depth_occlude;
    std::optional<bool> ignore_camera;
    std::optional<SceneLightingArg> scene_lighting;
    std::optional<bool> cast_shadow;
    std::optional<SceneToneMapArg> scene_tone_map;
    std::optional<double> scene_exposure;
    std::optional<bool> motion_blur;
    std::optional<double> shutter_angle;
    std::optional<MotionBlurQualityArg> motion_blur_quality;
    std::optional<double> rotationX;
    std::optional<double> rotationY;
    std::optional<double> z;
    std::optional<double> anchorX;
    std::optional<double> anchorY;
    std::optional<double> anchorZ;
    std::optional<double> perspective;
    std::optional<double> opacity;
};

struct ResetTransformArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct FitClipToFrameArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    FitFrameMode mode = FitFrameMode::fit;
};

struct SetFlipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> flipH;
    std::optional<bool> flipV;
};

struct GetClipCropArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct SetClipCropArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> w;
    std::optional<double> h;
    std::optional<double> angle;
    std::optional<CanvasCropUnits> units;
    std::optional<bool> fit;
    std::optional<bool> reset;
};

struct SetBlendModeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CanvasBlendMode mode{};
};

// The whole mask of set_mask. `points` is a list of vertices, each an object {x, y, ...} or a
// pair [x, y], read as generic JSON because the two shapes are told apart by the vertex parser.
struct CanvasMaskArgs
{
    std::optional<CanvasMaskShape> shape;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> w;
    std::optional<double> h;
    std::optional<double> rotation;
    std::optional<double> feather;
    std::optional<double> roundness;
    std::optional<bool> invert;
    std::optional<bool> lockAspect;
    std::optional<QVariantList> points;
    std::optional<CanvasMaskCombine> op;
    std::optional<bool> enabled;
    std::optional<QString> name;
    std::optional<QString> mediaPath;
    std::optional<QString> sequenceId;
    std::optional<QString> mediaFgrPath;
    std::optional<long long> mediaSrcOffsetUs;
    std::optional<CanvasMaskFit> mediaFit;
    std::optional<CanvasMaskChannel> mediaChannel;
    std::optional<bool> mediaLoop;
    std::optional<CanvasMaskTimeBase> mediaTimeBase;
};

struct SetMaskArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CanvasMaskArgs mask;
};

struct UseAsMaskArgs
{
    QStringList clips;
};

struct ConvertClipToMaskArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct SetFadeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> in;
    std::optional<double> out;
};

struct CanvasFadePointArgs
{
    double t{};
    double g{};
};

struct SetFadeCurveArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<CanvasFadeCurve> curve;
    std::optional<QList<CanvasFadePointArgs>> points;
    std::optional<CanvasFadeEdge> edge;
};

struct SetClipSpeedArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double speed{};
};

struct SetClipPreservePitchArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    bool preservePitch{};
};

struct SetClipReverseArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    bool reverse{};
};

struct SetClipLoopArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    bool loop{};
};

struct SetClipEnabledArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    bool enabled{};
};

struct CancelReverseRenderArgs
{
};

struct SetAnimationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CanvasAnimWhich which{};
    std::optional<QString> kind;
    std::optional<double> duration;
    std::optional<CanvasAnimEase> ease;
    std::optional<CanvasFadeCurve> curve;
};

struct CanvasGradientStopArgs
{
    std::optional<double> pos;
    std::optional<QString> color;
};

struct CanvasGradientArgs
{
    std::optional<CanvasGradientKind> kind;
    std::optional<QList<CanvasGradientStopArgs>> stops;
    std::optional<double> angle;
    std::optional<std::vector<double>> center;
    std::optional<double> offset;
    std::optional<double> offsetSpeed;
    std::optional<double> scale;
    std::optional<bool> repeat;
    std::optional<bool> oklab;
    std::optional<CanvasGradientSpace> space;
};

struct CanvasTextureArgs
{
    std::optional<QString> path;
    std::optional<QString> asset;
    std::optional<CanvasTextureSource> source;
    std::optional<double> videoOffset;
    std::optional<double> videoSpeed;
    std::optional<bool> videoLoop;
    std::optional<double> scale;
    std::optional<double> angle;
    std::optional<std::vector<double>> offset;
    std::optional<bool> tile;
};

struct CanvasEffectArgs
{
    std::optional<CanvasEffectId> id;
    std::optional<QVariantMap> params;
};

struct CanvasPaintArgs
{
    std::optional<CanvasPaintKind> kind;
    std::optional<QString> color;
    std::optional<CanvasGradientArgs> gradient;
    std::optional<CanvasTextureArgs> texture;
    std::optional<CanvasEffectArgs> effect;
};

// One shading layer, whole or as a patch. `index` addresses the layer in a patch.
struct CanvasStyleLayerArgs
{
    std::optional<QString> id;
    std::optional<int> index;
    std::optional<CanvasStyleLayerKind> kind;
    std::optional<bool> enabled;
    std::optional<CanvasPaintArgs> paint;
    std::optional<double> opacity;
    std::optional<CanvasBlendMode> blend;
    std::optional<double> offsetX;
    std::optional<double> offsetY;
    std::optional<double> blur;
    std::optional<double> width;
    std::optional<double> spread;
    std::optional<CanvasStrokeAlign> strokeAlign;
    std::optional<CanvasStrokeDash> dash;
    std::optional<CanvasStrokeJoin> join;
    std::optional<CanvasStrokeCap> cap;
    std::optional<double> miterLimit;
    std::optional<double> dashOffset;
    std::optional<double> sketchLength;
    std::optional<double> sketchDeviation;
    std::optional<int> sketchSeed;
    std::optional<int> sketchBoilFrames;
    std::optional<bool> knockout;
    std::optional<double> trimStart;
    std::optional<double> trimEnd;
    std::optional<int> extrudeSteps;
    std::optional<double> extrudeAngle;
    std::optional<double> extrudeDarken;
    std::optional<CanvasExtrudeMode> extrudeMode;
    std::optional<double> extrudeFade;
    std::optional<QString> extrudeColorEnd;
    std::optional<CanvasLayerScope> scope;
    std::optional<int> scopeRole;
};

struct CanvasShapeStyleArgs
{
    std::optional<QString> kind;
    std::optional<QList<CanvasStyleLayerArgs>> layers;
    std::optional<CanvasStyleLayerArgs> layer;
    std::optional<CanvasFillKind> fillKind;
    std::optional<QString> fill;
    std::optional<QString> fillSecondary;
    std::optional<double> gradientAngle;
    std::optional<QString> stroke;
    std::optional<double> strokeWidth;
    std::optional<CanvasStrokeStyle> strokeStyle;
    std::optional<double> cornerRadius;
    std::optional<int> points;
    std::optional<double> innerRatio;
    std::optional<double> headSize;
    std::optional<double> thickness;
    std::optional<double> tailX;
    std::optional<double> tailSize;
    std::optional<double> sweep;
    std::optional<QString> path;
    std::optional<CanvasFillRule> fillRule;
};

struct SetShapeStyleArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CanvasShapeStyleArgs style;
};

struct AddShapeLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CanvasStyleLayerKind kind{};
    std::optional<int> at;
};

// `index` is both the clip index (with track) and the layer index (when no id), as it was.
struct SetShapeLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> id;
    CanvasStyleLayerArgs layer;
};

struct RemoveShapeLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
};

struct MoveShapeLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
    int to{};
};

struct DuplicateShapeLayerArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString id;
};

struct SetClipOrientationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int degrees{};
};

struct StabilizeClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> smoothing;
    std::optional<bool> tripod;
    std::optional<CanvasStabilizeMode> mode;
};

struct CancelStabilizeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct RemoveStabilizeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct AutoReframeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> aspect;
    std::optional<int> width;
    std::optional<int> height;
    std::optional<CanvasReframeMode> mode;
};

// The style / layer as the JSON object the controllers' patch helpers read: only the keys that
// were sent.
QVariantMap styleLayerPatch(const CanvasStyleLayerArgs &layer);
QVariantMap shapeStylePatch(const CanvasShapeStyleArgs &style);

} // namespace drift::mcp
