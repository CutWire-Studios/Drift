#pragma once

// Glaze meta for the text types: styles, shading layers, solids, animators and their parts. Include
// it first in a .cpp that reads or writes them; see docs/dev-notes-project-v48.md section 2 for why
// this is not in the type headers.

#include "core/animation/AnimationJson.h"
#include "core/text/TextShading.h"
#include "core/text/TextSolid.h"
#include "core/text/TextStyle.h"
#include "core/text/animation/TextAnimator.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// Instantiating Glaze for these types costs seconds per translation unit, and the Clip meta in
// ProjectJson.h pulls them into every file that includes it. They are instantiated once, in
// TextStyle.cpp.
namespace drift::json {
extern template Expected<drift::TextStyle> read<drift::TextStyle>(QByteArrayView);
extern template Expected<drift::TextStyle> readTolerant<drift::TextStyle>(QByteArrayView);
extern template QByteArray write<drift::TextStyle>(const drift::TextStyle &, bool);
} // namespace drift::json

// A member that is written only when `skipWhen` is false and is clamped when read.
#define DRIFT_JSON_CLAMPED(Type, member, lo, hi)                                                       \
    glz::custom<[](Type &self, const decltype(Type::member) &in) {                                     \
                    using V = decltype(Type::member);                                                  \
                    self.member = std::clamp(in, static_cast<V>(lo), static_cast<V>(hi));              \
                },                                                                                     \
                [](const Type &self) { return self.member; }>

// A text animation parameter, written only when it is a curve or differs from `def`.
#define DRIFT_JSON_PARAM(Type, member, def)                                                            \
    glz::custom<[](Type &self, const drift::TextAnimParam &in) { self.member = in; },                  \
                [](const Type &self) -> std::optional<drift::TextAnimParam> {                          \
                    if (self.member.isConstant() && qFuzzyCompare(self.member.value + 1.0, (def) + 1.0)) \
                        return std::nullopt;                                                           \
                    return self.member;                                                                \
                }>

// An optional colour: an empty string reads as unset, which the editor and MCP send to clear one.
#define DRIFT_JSON_OPTIONAL_COLOR(Type, member, skipWhen)                                              \
    glz::custom<[](Type &self, const std::string &in) {                                                \
                    self.member = in.empty() ? QColor() : QColor(QString::fromStdString(in));          \
                },                                                                                     \
                [](const Type &self) -> std::optional<std::string> {                                   \
                    if (skipWhen)                                                                      \
                        return std::nullopt;                                                           \
                    return self.member.name(QColor::HexArgb).toStdString();                            \
                }>

// A parameter whose presence is the `flag` member: read sets it, write skips it when it is off.
#define DRIFT_JSON_FLAGGED(Type, member, flag)                                                         \
    glz::custom<[](Type &self, const decltype(Type::member) &in) {                                     \
                    self.member = in;                                                                  \
                    self.flag = true;                                                                  \
                },                                                                                     \
                [](const Type &self) -> std::optional<decltype(Type::member)> {                        \
                    if (!self.flag)                                                                    \
                        return std::nullopt;                                                           \
                    return self.member;                                                                \
                }>

// The typed values a preset, a look or a shader effect carries by name. Their own meta belongs to
// the sources part of the format, so they are carried as generic JSON through VectorSlotValue's
// toJson / fromJson until that lands.
#define DRIFT_JSON_SLOT_PARAMS(Type, member, skipWhen)                                                 \
    glz::custom<[](Type &self, const drift::json::wire::SlotParams &in, glz::context &ctx) {           \
                    auto parsed = drift::json::wire::slotParamsFromWire(in);                           \
                    if (!parsed) {                                                                     \
                        drift::json::rejectRead(ctx, "unreadable slot value", parsed.error());         \
                        return;                                                                        \
                    }                                                                                  \
                    self.member = std::move(*parsed);                                                  \
                },                                                                                     \
                [](const Type &self) -> std::optional<drift::json::wire::SlotParams> {                 \
                    if (skipWhen)                                                                      \
                        return std::nullopt;                                                           \
                    return drift::json::wire::slotParamsToWire(self.member);                           \
                }>

namespace drift::json::wire {

using SlotParams = std::map<std::string, Generic>;

// Defined in VectorSource.cpp, next to the VectorSlotValue meta. Inline here, they would write a
// VectorSlotValue without that meta in a file that does not include SourcesJson.h.
SlotParams slotParamsToWire(const QMap<QString, VectorSlotValue> &params);
Expected<QMap<QString, VectorSlotValue>> slotParamsFromWire(const SlotParams &in);

// A constant parameter is a bare number; one with a curve is this object.
struct AnimatedParam
{
    KeyframeTrack<double> curve;
    double value = 0.0;
};

// The CSS string form of a bezier ease is rewritten by drift::migrateTextEaseJson before this is read.
struct BezierEase
{
    std::optional<QPointF> c1;
    std::optional<QPointF> c2;
    std::string kind;
};

// Every key a selector can carry. Which of them are written depends on the driver, and `end`
// defaults to a different value for index units, so the selector reads and writes through this.
struct SelectorJson
{
    std::optional<bool> accumulate;
    std::optional<TextAnimParam> amount;
    std::optional<int64_t> attackUs;
    TextSelectorDomain domain = TextSelectorDomain::Words;
    TextSelectorDriver driver = TextSelectorDriver::Stagger;
    std::optional<int64_t> durationUs;
    std::optional<TextEaseSpec> ease;
    std::optional<TextAnimParam> easeHi;
    std::optional<TextAnimParam> easeLo;
    std::optional<TextAnimParam> end;
    std::optional<double> frequencyHz;
    std::optional<double> maxAmount;
    std::optional<double> minAmount;
    std::optional<TextSelectorMode> mode;
    std::optional<TextAnimParam> offset;
    std::optional<TextAnimOrder> order;
    std::optional<bool> pulse;
    std::optional<int64_t> releaseUs;
    std::optional<int64_t> seed;
    std::optional<TextSelectorShape> shape;
    std::optional<TextAnimParam> smoothness;
    std::optional<double> spatialPhaseDeg;
    std::optional<int64_t> staggerUs;
    std::optional<TextAnimParam> start;
    std::optional<double> temporalPhaseDeg;
    std::optional<TextSelectorUnits> units;
    std::optional<TextWiggleWave> wave;
};

inline void putParam(std::optional<TextAnimParam> &out, const TextAnimParam &p, double def)
{
    if (!p.isConstant() || !qFuzzyCompare(p.value + 1.0, def + 1.0))
        out = p;
}

inline void putDouble(std::optional<double> &out, double v, double def)
{
    if (!qFuzzyCompare(v + 1.0, def + 1.0))
        out = v;
}

} // namespace drift::json::wire

// ---------------------------------------------------------------------------------------------
// Enums. The name tables here are the only ones: the lenient UI and MCP parsers go through them.

template <>
struct glz::meta<drift::TextAlign>
{
    using enum drift::TextAlign;
    static constexpr auto value = glz::enumerate("left", Left, "center", Center, "right", Right);
};

template <>
struct glz::meta<drift::TextVAlign>
{
    using enum drift::TextVAlign;
    static constexpr auto value = glz::enumerate("top", Top, "center", Middle, "bottom", Bottom);
};

template <>
struct glz::meta<drift::TextCase>
{
    using enum drift::TextCase;
    static constexpr auto value =
        glz::enumerate("none", None, "upper", Upper, "lower", Lower, "title", Title, "sentence", Sentence);
};

template <>
struct glz::meta<drift::TextScroll>
{
    using enum drift::TextScroll;
    static constexpr auto value =
        glz::enumerate("none", None, "rollUp", RollUp, "crawlLeft", CrawlLeft, "crawlRight", CrawlRight);
};

template <>
struct glz::meta<drift::WordAccentRule>
{
    using enum drift::WordAccentRule;
    static constexpr auto value = glz::enumerate("none", None, "firstWord", FirstWord, "lastWord", LastWord,
                                                 "everyOther", EveryOther, "everyNth", EveryNth, "longestWord",
                                                 LongestWord, "randomStable", RandomStable, "karaoke", Karaoke);
};

template <>
struct glz::meta<drift::CaptionChunking>
{
    using enum drift::CaptionChunking;
    static constexpr auto value = glz::enumerate("cues", Cues, "page", Page, "accumulate", Accumulate, "singleWord",
                                                 SingleWord, "karaokeLine", KaraokeLine);
};

template <>
struct glz::meta<drift::CaptionEmoji>
{
    using enum drift::CaptionEmoji;
    static constexpr auto value = glz::enumerate("off", Off, "above", Above, "inline", Inline);
};

template <>
struct glz::meta<drift::TextLayerKind>
{
    using enum drift::TextLayerKind;
    static constexpr auto value =
        glz::enumerate("fill", Fill, "stroke", Stroke, "shadow", Shadow, "glow", Glow, "extrude", Extrude);
};

template <>
struct glz::meta<drift::TextPaintKind>
{
    using enum drift::TextPaintKind;
    static constexpr auto value =
        glz::enumerate("solid", Solid, "gradient", Gradient, "texture", Texture, "effect", Effect);
};

template <>
struct glz::meta<drift::TextGradientKind>
{
    using enum drift::TextGradientKind;
    static constexpr auto value = glz::enumerate("linear", Linear, "radial", Radial, "sweep", Sweep);
};

// Files before v48 may spell Glyph "character"; drift::migrateTextShadingLayerJson rewrites it.
template <>
struct glz::meta<drift::TextGradientSpace>
{
    using enum drift::TextGradientSpace;
    static constexpr auto value =
        glz::enumerate("block", Block, "line", Line, "word", Word, "glyph", Glyph, "accentRun", AccentRun);
};

template <>
struct glz::meta<drift::TextLayerScope>
{
    using enum drift::TextLayerScope;
    static constexpr auto value = glz::enumerate("all", All, "base", Base, "accent", Accent, "role", Role);
};

template <>
struct glz::meta<drift::StrokeAlign>
{
    using enum drift::StrokeAlign;
    static constexpr auto value = glz::enumerate("center", Center, "outside", Outside, "inside", Inside);
};

template <>
struct glz::meta<drift::StrokeDash>
{
    using enum drift::StrokeDash;
    static constexpr auto value = glz::enumerate("solid", Solid, "dash", Dash, "dot", Dot, "dashdot", DashDot);
};

template <>
struct glz::meta<drift::StrokeJoin>
{
    using enum drift::StrokeJoin;
    static constexpr auto value = glz::enumerate("miter", Miter, "round", Round, "bevel", Bevel);
};

template <>
struct glz::meta<drift::StrokeCap>
{
    using enum drift::StrokeCap;
    static constexpr auto value = glz::enumerate("butt", Butt, "round", Round, "square", Square);
};

template <>
struct glz::meta<drift::TextTextureSource>
{
    using enum drift::TextTextureSource;
    static constexpr auto value = glz::enumerate("image", Image, "video", Video);
};

template <>
struct glz::meta<drift::TextBevelProfile>
{
    using enum drift::TextBevelProfile;
    static constexpr auto value = glz::enumerate("chamfer", Chamfer, "round", Round);
};

template <>
struct glz::meta<drift::TextAnimOrder>
{
    using enum drift::TextAnimOrder;
    static constexpr auto value =
        glz::enumerate("forward", Forward, "backward", Backward, "centerOut", CenterOut, "random", Random);
};

template <>
struct glz::meta<drift::TextEaseKind>
{
    using enum drift::TextEaseKind;
    static constexpr auto value = glz::enumerate("linear", Linear, "easeIn", EaseIn, "easeOut", EaseOut, "easeInOut",
                                                 EaseInOut, "back", Back, "bounce", Bounce, "smooth", Smooth, "bezier",
                                                 Bezier);
};

template <>
struct glz::meta<drift::TextSelectorDriver>
{
    using enum drift::TextSelectorDriver;
    static constexpr auto value =
        glz::enumerate("curves", Curves, "stagger", Stagger, "wiggle", Wiggle, "karaoke", Karaoke);
};

// "character" is the drawn characters (the layout never emitted spaces); the with-spaces domain
// exists for AE parity. Files before v48 may spell them all, chars, words and lines;
// drift::migrateTextAnimatorJson rewrites those.
template <>
struct glz::meta<drift::TextSelectorDomain>
{
    using enum drift::TextSelectorDomain;
    static constexpr auto value = glz::enumerate("block", All, "characterWithSpaces", Chars, "character",
                                                 CharsExcludingSpaces, "word", Words, "line", Lines);
};

template <>
struct glz::meta<drift::TextSelectorUnits>
{
    using enum drift::TextSelectorUnits;
    static constexpr auto value = glz::enumerate("percent", Percent, "index", Index);
};

template <>
struct glz::meta<drift::TextSelectorShape>
{
    using enum drift::TextSelectorShape;
    static constexpr auto value = glz::enumerate("square", Square, "rampUp", RampUp, "rampDown", RampDown, "triangle",
                                                 Triangle, "round", Round, "smooth", Smooth);
};

template <>
struct glz::meta<drift::TextSelectorMode>
{
    using enum drift::TextSelectorMode;
    static constexpr auto value = glz::enumerate("add", Add, "subtract", Subtract, "intersect", Intersect, "min", Min,
                                                 "max", Max, "difference", Difference);
};

template <>
struct glz::meta<drift::TextWiggleWave>
{
    using enum drift::TextWiggleWave;
    static constexpr auto value = glz::enumerate("sine", Sine, "triangle", Triangle, "noise", Noise);
};

template <>
struct glz::meta<drift::TextLengthUnit>
{
    using enum drift::TextLengthUnit;
    static constexpr auto value = glz::enumerate("px", Px, "em", Em, "box", Box);
};

template <>
struct glz::meta<drift::TextAnchorGrouping>
{
    using enum drift::TextAnchorGrouping;
    static constexpr auto value = glz::enumerate("character", Character, "word", Word, "line", Line, "all", All);
};

template <>
struct glz::meta<drift::TextAnimSlotKind>
{
    using enum drift::TextAnimSlotKind;
    static constexpr auto value = glz::enumerate("in", In, "out", Out, "loop", Loop);
};

template <>
struct glz::meta<drift::TextCaret::Shape>
{
    using enum drift::TextCaret::Shape;
    static constexpr auto value = glz::enumerate("bar", Bar, "underscore", Underscore, "block", Block);
};

template <>
struct glz::meta<drift::TextParticleMode>
{
    using enum drift::TextParticleMode;
    static constexpr auto value =
        glz::enumerate("disintegrate", Disintegrate, "dust", Dust, "sparkle", Sparkle);
};

// ---------------------------------------------------------------------------------------------
// Shading layers

template <>
struct glz::meta<drift::json::wire::AnimatedParam>
{
    using T = drift::json::wire::AnimatedParam;
    static constexpr auto value = glz::object("curve", &T::curve, "value", &T::value);
};

template <>
struct glz::meta<drift::json::wire::BezierEase>
{
    using T = drift::json::wire::BezierEase;
    static constexpr auto value = glz::object("c1", &T::c1, "c2", &T::c2, "kind", &T::kind);
};

template <>
struct glz::meta<drift::TextGradientStop>
{
    using T = drift::TextGradientStop;
    static constexpr auto value = glz::object("color", &T::color, "pos", &T::pos);
};

template <>
struct glz::meta<drift::TextGradient>
{
    using T = drift::TextGradient;
    static constexpr auto value = glz::object(
        "angle", &T::angle,
        "center", &T::center,
        "kind", &T::kind,
        "offset", &T::offset,
        "offsetSpeed", &T::offsetSpeed,
        "oklab", &T::oklab,
        "repeat", &T::repeat,
        "scale", &T::scale,
        "space", &T::space,
        // An empty list never replaced the two default stops.
        "stops",
        glz::custom<[](T &self, QList<drift::TextGradientStop> &&in) {
                        if (!in.isEmpty())
                            self.stops = std::move(in);
                    },
                    [](const T &self) { return self.stops; }>);
};

// The video keys are written only for a video texture; an image texture stays the five keys it
// always had.
template <>
struct glz::meta<drift::TextTexture>
{
    using T = drift::TextTexture;
    static constexpr auto value = glz::object(
        "angle", &T::angle,
        "asset", DRIFT_JSON_SKIP_IF(T, assetId, self.source != drift::TextTextureSource::Video || self.assetId.isEmpty()),
        "offset", &T::offset,
        "path", &T::path,
        "scale", &T::scale,
        "source", DRIFT_JSON_SKIP_IF(T, source, self.source != drift::TextTextureSource::Video),
        "tile", &T::tile,
        "videoLoop", DRIFT_JSON_SKIP_IF(T, videoLoop, self.source != drift::TextTextureSource::Video),
        "videoOffset", DRIFT_JSON_SKIP_IF(T, videoOffsetSec, self.source != drift::TextTextureSource::Video),
        "videoSpeed", DRIFT_JSON_SKIP_IF(T, videoSpeed, self.source != drift::TextTextureSource::Video));
};

template <>
struct glz::meta<drift::TextShaderEffect>
{
    using T = drift::TextShaderEffect;
    static constexpr auto value = glz::object(
        "id", &T::id,
        "params", DRIFT_JSON_SLOT_PARAMS(T, params, false));
};

template <>
struct glz::meta<drift::TextPaint>
{
    using T = drift::TextPaint;
    static constexpr auto value = glz::object(
        "color", &T::color,
        "effect", DRIFT_JSON_SKIP_IF(T, effect, self.kind != drift::TextPaintKind::Effect),
        "gradient", DRIFT_JSON_SKIP_IF(T, gradient, self.kind != drift::TextPaintKind::Gradient),
        "kind", &T::kind,
        "texture", DRIFT_JSON_SKIP_IF(T, texture, self.kind != drift::TextPaintKind::Texture));
};

// The keys a layer carries depend on its kind. Older files spell strokeOutside, "centre", "dashDot",
// "mitre" and a gradient space of "character"; drift::migrateTextShadingLayerJson rewrites those.
template <>
struct glz::meta<drift::TextShadingLayer>
{
    using T = drift::TextShadingLayer;
    static constexpr auto value = glz::object(
        "blend",
        glz::custom<[](T &self, const std::string &in) { self.blend = drift::blendModeFromString(QString::fromStdString(in)); },
                    [](const T &self) { return drift::blendModeToString(self.blend).toStdString(); }>,
        "blur", &T::blur,
        "cap", DRIFT_JSON_SKIP_IF(T, cap, self.kind != drift::TextLayerKind::Stroke || self.cap == drift::StrokeCap::Round),
        "dash", DRIFT_JSON_SKIP_IF(T, dash, self.kind != drift::TextLayerKind::Stroke),
        "dashOffset", DRIFT_JSON_SKIP_IF(T, dashOffset, self.kind != drift::TextLayerKind::Stroke),
        "enabled", &T::enabled,
        "extrudeAngle", DRIFT_JSON_SKIP_IF(T, extrudeAngle, self.kind != drift::TextLayerKind::Extrude),
        "extrudeColorEnd",
        DRIFT_JSON_OPTIONAL_COLOR(T, extrudeColorEnd,
                           self.kind != drift::TextLayerKind::Extrude || !self.extrudeLong || !self.extrudeColorEnd.isValid()),
        "extrudeDarken", DRIFT_JSON_SKIP_IF(T, extrudeDarken, self.kind != drift::TextLayerKind::Extrude),
        "extrudeFade",
        glz::custom<[](T &self, const double &in) { self.extrudeFade = std::clamp(in, 0.0, 1.0); },
                    [](const T &self) -> std::optional<double> {
                        if (self.kind != drift::TextLayerKind::Extrude || !self.extrudeLong || self.extrudeFade == 0.0)
                            return std::nullopt;
                        return self.extrudeFade;
                    }>,
        "extrudeMode",
        glz::custom<[](T &self, const std::string &in) { self.extrudeLong = in == "long"; },
                    [](const T &self) -> std::optional<std::string> {
                        if (self.kind != drift::TextLayerKind::Extrude || !self.extrudeLong)
                            return std::nullopt;
                        return std::string("long");
                    }>,
        "extrudeSteps", DRIFT_JSON_SKIP_IF(T, extrudeSteps, self.kind != drift::TextLayerKind::Extrude),
        "id",
        glz::custom<[](T &self, const std::string &in) { self.id = QString::fromStdString(in).toLower(); },
                    [](const T &self) { return self.id.toStdString(); }>,
        "join", DRIFT_JSON_SKIP_IF(T, join, self.kind != drift::TextLayerKind::Stroke),
        "kind", &T::kind,
        "knockout", DRIFT_JSON_SKIP_IF(T, knockout, !self.knockout),
        "miterLimit",
        glz::custom<[](T &self, const double &in) { self.miterLimit = std::clamp(in, 1.0, 100.0); },
                    [](const T &self) -> std::optional<double> {
                        if (self.kind != drift::TextLayerKind::Stroke || self.miterLimit == 4.0)
                            return std::nullopt;
                        return self.miterLimit;
                    }>,
        "offsetX", &T::offsetX,
        "offsetY", &T::offsetY,
        "opacity", &T::opacity,
        "paint", &T::paint,
        "scope", &T::scope,
        "scopeRole",
        glz::custom<[](T &self, const int &in) { self.scopeRole = std::clamp(in, 0, 4); },
                    [](const T &self) -> std::optional<int> {
                        if (self.scope != drift::TextLayerScope::Role)
                            return std::nullopt;
                        return self.scopeRole;
                    }>,
        "sketchBoilFrames",
        glz::custom<[](T &self, const int &in) { self.sketchBoilFrames = std::clamp(in, 0, 24); },
                    [](const T &self) -> std::optional<int> {
                        if ((self.sketchLength <= 0.0 && self.sketchDeviation <= 0.0) || self.sketchBoilFrames <= 0)
                            return std::nullopt;
                        return self.sketchBoilFrames;
                    }>,
        "sketchDeviation", DRIFT_JSON_SKIP_IF(T, sketchDeviation, self.sketchLength <= 0.0 && self.sketchDeviation <= 0.0),
        "sketchLength", DRIFT_JSON_SKIP_IF(T, sketchLength, self.sketchLength <= 0.0 && self.sketchDeviation <= 0.0),
        "sketchSeed", DRIFT_JSON_SKIP_IF(T, sketchSeed, self.sketchLength <= 0.0 && self.sketchDeviation <= 0.0),
        "spread", &T::spread,
        "strokeAlign", DRIFT_JSON_SKIP_IF(T, strokeAlign, self.kind != drift::TextLayerKind::Stroke),
        "trimEnd", DRIFT_JSON_SKIP_IF(T, trimEnd, qFuzzyIsNull(self.trimStart) && qFuzzyCompare(self.trimEnd, 1.0)),
        "trimStart", DRIFT_JSON_SKIP_IF(T, trimStart, qFuzzyIsNull(self.trimStart) && qFuzzyCompare(self.trimEnd, 1.0)),
        "width", &T::width);
};

// Every key, written only when the solid differs from the default.
template <>
struct glz::meta<drift::TextSolid>
{
    using T = drift::TextSolid;
    static constexpr auto value = glz::object(
        "ambient", DRIFT_JSON_CLAMPED(T, ambient, 0.0, 1.0),
        "bevelColor", DRIFT_JSON_OPTIONAL_COLOR(T, bevelColor, !self.bevelColor.isValid()),
        "bevelProfile", &T::bevelProfile,
        "bevelSegments", DRIFT_JSON_CLAMPED(T, bevelSegments, 0, 8),
        "bevelSize", DRIFT_JSON_CLAMPED(T, bevelSize, 0.0, 2.0),
        "depth", DRIFT_JSON_CLAMPED(T, depth, 0.0, 4.0),
        "enabled", &T::enabled,
        "lightIntensity", DRIFT_JSON_CLAMPED(T, lightIntensity, 0.0, 4.0),
        "lightPitch", DRIFT_JSON_CLAMPED(T, lightPitch, -90.0, 90.0),
        "lightYaw", DRIFT_JSON_CLAMPED(T, lightYaw, -180.0, 180.0),
        "metallic", DRIFT_JSON_CLAMPED(T, metallic, 0.0, 1.0),
        "roughness", DRIFT_JSON_CLAMPED(T, roughness, 0.0, 1.0),
        "sideColor", DRIFT_JSON_OPTIONAL_COLOR(T, sideColor, !self.sideColor.isValid()));
};

// ---------------------------------------------------------------------------------------------
// Animators

template <>
struct glz::meta<drift::TextAnimParam>
{
    using Wire = std::variant<double, drift::json::wire::AnimatedParam>;
    static constexpr auto value = glz::custom<
        [](drift::TextAnimParam &p, const Wire &in) {
            p = drift::TextAnimParam{};
            if (const double *constant = std::get_if<double>(&in)) {
                p.value = *constant;
            } else {
                const auto &animated = std::get<drift::json::wire::AnimatedParam>(in);
                p.value = animated.value;
                p.curve = animated.curve;
            }
        },
        [](const drift::TextAnimParam &p) -> Wire {
            // + 0.0 turns a negated zero into zero, which is how QJsonObject always wrote it.
            if (p.isConstant())
                return p.value + 0.0;
            return drift::json::wire::AnimatedParam{p.curve, p.value + 0.0};
        }>;
};

// A kind name, or a bezier as an object. Files before v48 may spell a bezier as a CSS
// "cubic-bezier(...)" string; drift::migrateTextEaseJson rewrites that.
template <>
struct glz::meta<drift::TextEaseSpec>
{
    using Wire = std::variant<std::string, drift::json::wire::BezierEase>;
    static constexpr auto value = glz::custom<
        [](drift::TextEaseSpec &e, const Wire &in, glz::context &ctx) {
            e = drift::TextEaseSpec{};
            const std::string &name = std::holds_alternative<std::string>(in)
                                          ? std::get<std::string>(in)
                                          : std::get<drift::json::wire::BezierEase>(in).kind;
            if (const auto kind = drift::json::enumFromName<drift::TextEaseKind>(QString::fromStdString(name))) {
                e.kind = *kind;
            } else if (!name.empty() || std::holds_alternative<std::string>(in)) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "expected an ease name or a bezier object";
                return;
            }
            if (const auto *bezier = std::get_if<drift::json::wire::BezierEase>(&in)) {
                e.c1 = bezier->c1.value_or(e.c1);
                e.c2 = bezier->c2.value_or(e.c2);
            }
        },
        [](const drift::TextEaseSpec &e) -> Wire {
            if (e.kind != drift::TextEaseKind::Bezier)
                return drift::json::enumName(e.kind).toStdString();
            return drift::json::wire::BezierEase{e.c1, e.c2, "bezier"};
        }>;
};

template <>
struct glz::meta<drift::json::wire::SelectorJson>
{
    using T = drift::json::wire::SelectorJson;
    static constexpr auto value = glz::object(
        "accumulate", &T::accumulate, "amount", &T::amount, "attackUs", &T::attackUs, "domain", &T::domain, "driver",
        &T::driver, "durationUs", &T::durationUs, "ease", &T::ease, "easeHi", &T::easeHi, "easeLo", &T::easeLo, "end",
        &T::end, "frequencyHz", &T::frequencyHz, "maxAmount", &T::maxAmount, "minAmount", &T::minAmount, "mode",
        &T::mode, "offset", &T::offset, "order", &T::order, "pulse", &T::pulse, "releaseUs", &T::releaseUs, "seed",
        &T::seed, "shape", &T::shape, "smoothness", &T::smoothness, "spatialPhaseDeg", &T::spatialPhaseDeg,
        "staggerUs", &T::staggerUs, "start", &T::start, "temporalPhaseDeg", &T::temporalPhaseDeg, "units", &T::units,
        "wave", &T::wave);
};

// A selector writes only the keys its driver reads, and an index-unit selector's missing `end`
// means "everything", unlike the percent default the struct starts with.
template <>
struct glz::meta<drift::TextRangeSelector>
{
    using Wire = drift::json::wire::SelectorJson;
    static constexpr auto value = glz::custom<
        [](drift::TextRangeSelector &s, const Wire &in) {
            s = drift::TextRangeSelector{};
            s.driver = in.driver;
            s.domain = in.domain;
            s.mode = in.mode.value_or(s.mode);
            s.units = in.units.value_or(s.units);
            s.shape = in.shape.value_or(s.shape);
            s.start = in.start.value_or(s.start);
            s.end = in.end.value_or(drift::TextAnimParam(s.units == drift::TextSelectorUnits::Percent
                                                             ? 100.0
                                                             : drift::kTextSelectorIndexEnd));
            s.offset = in.offset.value_or(s.offset);
            s.amount = in.amount.value_or(s.amount);
            s.easeLo = in.easeLo.value_or(s.easeLo);
            s.easeHi = in.easeHi.value_or(s.easeHi);
            s.smoothness = in.smoothness.value_or(s.smoothness);
            s.staggerUs = in.staggerUs.value_or(s.staggerUs);
            s.durationUs = in.durationUs.value_or(s.durationUs);
            s.ease = in.ease.value_or(s.ease);
            s.order = in.order.value_or(s.order);
            s.wave = in.wave.value_or(s.wave);
            s.frequencyHz = in.frequencyHz.value_or(s.frequencyHz);
            s.spatialPhaseDeg = in.spatialPhaseDeg.value_or(s.spatialPhaseDeg);
            s.temporalPhaseDeg = in.temporalPhaseDeg.value_or(s.temporalPhaseDeg);
            s.minAmount = in.minAmount.value_or(s.minAmount);
            s.maxAmount = in.maxAmount.value_or(s.maxAmount);
            s.attackUs = in.attackUs.value_or(0);
            s.releaseUs = in.releaseUs.value_or(0);
            s.pulse = in.pulse.value_or(false);
            s.accumulate = in.accumulate.value_or(false);
            s.seed = static_cast<quint32>(in.seed.value_or(0));
        },
        [](const drift::TextRangeSelector &s) {
            using namespace drift::json::wire;
            const drift::TextRangeSelector def;
            Wire out;
            out.driver = s.driver;
            out.domain = s.domain;
            if (s.mode != def.mode)
                out.mode = s.mode;
            switch (s.driver) {
            case drift::TextSelectorDriver::Curves:
                out.units = s.units;
                out.shape = s.shape;
                putParam(out.start, s.start, 0.0);
                putParam(out.end, s.end,
                         s.units == drift::TextSelectorUnits::Percent ? 100.0 : drift::kTextSelectorIndexEnd);
                putParam(out.offset, s.offset, 0.0);
                putParam(out.amount, s.amount, 100.0);
                putParam(out.easeLo, s.easeLo, 0.0);
                putParam(out.easeHi, s.easeHi, 0.0);
                putParam(out.smoothness, s.smoothness, 100.0);
                break;
            case drift::TextSelectorDriver::Stagger:
                out.staggerUs = s.staggerUs;
                out.durationUs = s.durationUs;
                out.ease = s.ease;
                out.order = s.order;
                break;
            case drift::TextSelectorDriver::Wiggle:
                out.wave = s.wave;
                putDouble(out.frequencyHz, s.frequencyHz, def.frequencyHz);
                putDouble(out.spatialPhaseDeg, s.spatialPhaseDeg, def.spatialPhaseDeg);
                putDouble(out.temporalPhaseDeg, s.temporalPhaseDeg, def.temporalPhaseDeg);
                putDouble(out.minAmount, s.minAmount, def.minAmount);
                putDouble(out.maxAmount, s.maxAmount, def.maxAmount);
                break;
            case drift::TextSelectorDriver::Karaoke:
                // Parentheses: this lambda is a glz::custom template argument, and GCC treats a
                // bare > as the end of that list.
                if ((s.attackUs > 0))
                    out.attackUs = s.attackUs;
                if ((s.releaseUs > 0))
                    out.releaseUs = s.releaseUs;
                if (s.pulse)
                    out.pulse = true;
                if (s.accumulate)
                    out.accumulate = true;
                if ((s.attackUs > 0 || s.releaseUs > 0) && s.ease.kind != def.ease.kind)
                    out.ease = s.ease;
                break;
            }
            if (s.seed != 0)
                out.seed = int64_t(s.seed);
            return out;
        }>;
};

template <>
struct glz::meta<drift::TextAnimVec2>
{
    using T = drift::TextAnimVec2;
    static constexpr auto value = glz::object(
        "maxPx", DRIFT_JSON_SKIP_IF(T, maxPx, self.maxPx <= 0.0),
        "unit", &T::unit,
        "x", &T::x,
        "y", &T::y);
};

// The effect blocks below are written only while enabled, always with `enabled` true; a block
// without the key was read as enabled, which drift::migrateTextAnimatorJson spells out.
template <>
struct glz::meta<drift::TextAnimWipe>
{
    using T = drift::TextAnimWipe;
    static constexpr auto value = glz::object("angleDeg", &T::angleDeg, "enabled", &T::enabled, "softness", &T::softness);
};

template <>
struct glz::meta<drift::TextAnimSlice>
{
    using T = drift::TextAnimSlice;
    static constexpr auto value =
        glz::object("angleDeg", &T::angleDeg, "count", &T::count, "enabled", &T::enabled, "offsetPx", &T::offsetPx);
};

template <>
struct glz::meta<drift::TextAnimScramble>
{
    using T = drift::TextAnimScramble;
    static constexpr auto value = glz::object("charset", &T::charset, "enabled", &T::enabled, "rateHz", &T::rateHz);
};

template <>
struct glz::meta<drift::TextAnimEcho>
{
    using T = drift::TextAnimEcho;
    static constexpr auto value = glz::object("color", &T::color, "count", &T::count, "enabled", &T::enabled, "offsetX",
                                              &T::offsetX, "offsetY", &T::offsetY, "rainbow", &T::rainbow,
                                              "scaleStep", &T::scaleStep, "speedHz", &T::speedHz, "width", &T::width);
};

template <>
struct glz::meta<drift::TextAnimParticles>
{
    using T = drift::TextAnimParticles;
    static constexpr auto value = glz::object(
        "additive", &T::additive,
        "color", &T::color,
        "count", DRIFT_JSON_CLAMPED(T, count, 1, 20000),
        "direction", &T::direction,
        "drag", &T::drag,
        "enabled", &T::enabled,
        "gravity", &T::gravity,
        "life",
        glz::custom<[](T &self, const double &in) { self.life = std::max(0.05, in); },
                    [](const T &self) { return self.life; }>,
        "lifeVar", &T::lifeVar,
        "mode", &T::mode,
        "rate", &T::rate,
        "revealAngle", &T::revealAngle,
        "scatter", DRIFT_JSON_CLAMPED(T, scatter, 0.0, 1.0),
        "seed", &T::seed,
        "size", &T::size,
        "sizeVar", &T::sizeVar,
        "speed", &T::speed,
        "speedVar", &T::speedVar,
        "spread", &T::spread,
        "sprite", DRIFT_JSON_CLAMPED(T, sprite, 0, 6),
        "textColor", &T::textColor,
        "turbulence", &T::turbulence,
        "wind", &T::wind);
};

// The props an animator names. Which of them it uses is part of the data: opacity, glow and the
// colours are written only when the has* flag is on, and reading one sets its flag. Older files
// may carry a `scale` shorthand (drift::migrateTextAnimatorJson).
template <>
struct glz::meta<drift::TextAnimatorProps>
{
    using T = drift::TextAnimatorProps;
    static constexpr auto value = glz::object(
        "blur", DRIFT_JSON_PARAM(T, blur, 0.0),
        "echo", DRIFT_JSON_SKIP_IF(T, echo, !self.echo.enabled),
        "fillColor", DRIFT_JSON_FLAGGED(T, fillColor, hasFillColor),
        "fillOpacity", DRIFT_JSON_FLAGGED(T, fillOpacity, hasFillOpacity),
        "glow", DRIFT_JSON_FLAGGED(T, glow, hasGlow),
        "lineSpacing", DRIFT_JSON_PARAM(T, lineSpacing, 0.0),
        "opacity", DRIFT_JSON_FLAGGED(T, opacity, hasOpacity),
        "particles", DRIFT_JSON_SKIP_IF(T, particles, !self.particles.enabled),
        "position",
        DRIFT_JSON_SKIP_IF(T, position,
                           self.position.x.isConstant() && self.position.y.isConstant()
                               && qFuzzyIsNull(self.position.x.value) && qFuzzyIsNull(self.position.y.value)),
        "rotation", DRIFT_JSON_PARAM(T, rotation, 0.0),
        "scaleX", DRIFT_JSON_PARAM(T, scaleX, 100.0),
        "scaleY", DRIFT_JSON_PARAM(T, scaleY, 100.0),
        "scramble", DRIFT_JSON_SKIP_IF(T, scramble, !self.scramble.enabled),
        "skew", DRIFT_JSON_PARAM(T, skew, 0.0),
        "slice", DRIFT_JSON_SKIP_IF(T, slice, !self.slice.enabled),
        "strokeColor", DRIFT_JSON_FLAGGED(T, strokeColor, hasStrokeColor),
        "strokeOpacity", DRIFT_JSON_FLAGGED(T, strokeOpacity, hasStrokeOpacity),
        "strokeWidth", DRIFT_JSON_PARAM(T, strokeWidth, 0.0),
        "tracking", DRIFT_JSON_PARAM(T, tracking, 0.0),
        "trackingUnit", DRIFT_JSON_SKIP_IF(T, trackingUnit, self.trackingUnit == drift::TextLengthUnit::Px),
        "wipe", DRIFT_JSON_SKIP_IF(T, wipe, !self.wipe.enabled));
};

template <>
struct glz::meta<drift::TextAnimator>
{
    using T = drift::TextAnimator;
    static constexpr auto value = glz::object(
        "collapseHidden", DRIFT_JSON_SKIP_IF(T, collapseHidden, !self.collapseHidden),
        "enabled", DRIFT_JSON_SKIP_IF(T, enabled, self.enabled),
        "name", DRIFT_JSON_SKIP_IF(T, name, self.name.isEmpty()),
        "props", &T::props,
        "selectors", &T::selectors);
};

// An empty colour is "the fill colour".
template <>
struct glz::meta<drift::TextCaret>
{
    using T = drift::TextCaret;
    static constexpr auto value = glz::object(
        "blinkOffUs", &T::blinkOffUs,
        "blinkOnUs", &T::blinkOnUs,
        "color",
        glz::custom<[](T &self, const std::string &in) {
                        self.color = in.empty() ? QColor() : QColor(QString::fromStdString(in));
                    },
                    [](const T &self) {
                        return self.color.isValid() ? self.color.name(QColor::HexArgb).toStdString() : std::string();
                    }>,
        "enabled", &T::enabled,
        "heightEm", &T::heightEm,
        "holdAfterUs", &T::holdAfterUs,
        "leadUs", &T::leadUs,
        "shape", &T::shape,
        "widthEm", &T::widthEm);
};

template <>
struct glz::meta<drift::TextAnimationSlot>
{
    using T = drift::TextAnimationSlot;
    static constexpr auto value = glz::object(
        "animators", DRIFT_JSON_SKIP_IF(T, animators, !self.presetId.isEmpty() || self.animators.isEmpty()),
        "delayUs", DRIFT_JSON_SKIP_IF(T, delayUs, self.delayUs == 0),
        "durationUs", DRIFT_JSON_SKIP_IF(T, durationUs, self.durationUs == 0),
        "enabled", DRIFT_JSON_SKIP_IF(T, enabled, self.enabled),
        "params", DRIFT_JSON_SLOT_PARAMS(T, params, self.params.isEmpty()),
        "periodUs", DRIFT_JSON_SKIP_IF(T, periodUs, self.periodUs == 0),
        "preset", DRIFT_JSON_SKIP_IF(T, presetId, self.presetId.isEmpty()));
};

template <>
struct glz::meta<drift::TextAnimationSet>
{
    using T = drift::TextAnimationSet;
    static constexpr auto value = glz::object(
        "anchorAlignment", DRIFT_JSON_SKIP_IF(T, anchorAlignment, self.anchorAlignment.isNull()),
        "anchorGrouping", DRIFT_JSON_SKIP_IF(T, anchorGrouping, self.anchorGrouping == drift::TextAnchorGrouping::Character),
        "caret", DRIFT_JSON_SKIP_IF(T, caret, !self.caret.enabled),
        "in", DRIFT_JSON_SKIP_IF(T, in, !(self.in.isActive() || !self.in.enabled)),
        "loop", DRIFT_JSON_SKIP_IF(T, loop, !(self.loop.isActive() || !self.loop.enabled)),
        "out", DRIFT_JSON_SKIP_IF(T, out, !(self.out.isActive() || !self.out.enabled)));
};

// ---------------------------------------------------------------------------------------------
// Styles

template <>
struct glz::meta<drift::TextHighlight>
{
    using T = drift::TextHighlight;
    static constexpr auto value = glz::object(
        "color", &T::color,
        "ease", DRIFT_JSON_SKIP_IF(T, ease, self.tweenMs <= 0),
        "enabled", &T::enabled,
        "padding", &T::padding,
        "radius", &T::radius,
        "tweenMs",
        glz::custom<[](T &self, const int &in) { self.tweenMs = std::max(0, in); },
                    [](const T &self) -> std::optional<int> {
                        if (self.tweenMs <= 0)
                            return std::nullopt;
                        return self.tweenMs;
                    }>);
};

template <>
struct glz::meta<drift::TextWordUnderline>
{
    using T = drift::TextWordUnderline;
    static constexpr auto value =
        glz::object("color", &T::color, "enabled", &T::enabled, "offset", &T::offset, "sweep", &T::sweep, "width", &T::width);
};

template <>
struct glz::meta<drift::WordAccent>
{
    using T = drift::WordAccent;
    static constexpr auto value = glz::object("color", &T::color, "colorEnabled", &T::colorEnabled, "highlight",
                                              &T::highlight, "n", &T::n, "outlineColor", &T::outlineColor,
                                              "outlineEnabled", &T::outlineEnabled, "outlineWidth", &T::outlineWidth,
                                              "phase", &T::phase, "rule", &T::rule, "sizeScale", &T::sizeScale);
};

template <>
struct glz::meta<drift::WordRoleStyle>
{
    using T = drift::WordRoleStyle;
    static constexpr auto value = glz::object(
        "color", &T::color,
        "colorEnabled", &T::colorEnabled,
        "emphasisAnimation", DRIFT_JSON_SKIP_IF(T, emphasisAnimation, self.emphasisAnimation.isEmpty()),
        "fontFamily", DRIFT_JSON_SKIP_IF(T, fontFamily, self.fontFamily.isEmpty()),
        "highlight", &T::highlight,
        "italic",
        glz::custom<[](T &self, const bool &in) { self.italic = in ? 1 : 0; },
                    [](const T &self) -> std::optional<bool> {
                        if (self.italic < 0)
                            return std::nullopt;
                        return self.italic == 1;
                    }>,
        "scale", &T::scale,
        "strokeColor", &T::strokeColor,
        "strokeEnabled", &T::strokeEnabled,
        "strokeWidth", &T::strokeWidth,
        "underline", DRIFT_JSON_SKIP_IF(T, underline, !self.underline.enabled),
        "weight", DRIFT_JSON_SKIP_IF(T, weight, self.weight <= 0));
};

template <>
struct glz::meta<drift::CaptionLayout>
{
    using T = drift::CaptionLayout;
    static constexpr auto value = glz::object(
        "autoEmphasis", &T::autoEmphasis,
        "caseOverride", &T::caseOverride,
        "chunking", &T::chunking,
        "emoji", &T::emoji,
        "hidePunctuation", &T::hidePunctuation,
        "linesPerPage", DRIFT_JSON_CLAMPED(T, linesPerPage, 1, 8),
        "maxChars", DRIFT_JSON_CLAMPED(T, maxChars, 1, 200),
        "pauseBreakMs", DRIFT_JSON_CLAMPED(T, pauseBreakMs, 0, 60000),
        "positionY", &T::positionY,
        "wordsPerLine", DRIFT_JSON_CLAMPED(T, wordsPerLine, 0, 32));
};

template <>
struct glz::meta<drift::TextPresetEffect>
{
    using T = drift::TextPresetEffect;
    static constexpr auto value = glz::object("id", &T::id, "params", &T::params);
};

// Keyframes carry the layer path of the field they animate; older files use the flat v6 names,
// which drift::migrateTextStyleJson maps onto the layer stack. A style with an explicitly empty
// layer list keeps it: only the migration for files before v48 turns that into one white fill.
template <>
struct glz::meta<drift::TextStyle>
{
    using T = drift::TextStyle;
    static constexpr auto value = glz::object(
        "accent", &T::accent,
        "align", &T::align,
        "animation", &T::animation,
        "boxBorder", DRIFT_JSON_SKIP_IF(T, boxBorder, self.isDefaultBoxBorder()),
        "boxColor", &T::boxColor,
        "boxEnabled", &T::boxEnabled,
        "boxFrame", &T::boxFrame,
        "boxPadding", &T::boxPadding,
        "boxPaddingBottom", DRIFT_JSON_SKIP_IF(T, boxPaddingBottom, self.boxPaddingBottom < 0.0),
        "boxPaddingLeft", DRIFT_JSON_SKIP_IF(T, boxPaddingLeft, self.boxPaddingLeft < 0.0),
        "boxPaddingRight", DRIFT_JSON_SKIP_IF(T, boxPaddingRight, self.boxPaddingRight < 0.0),
        "boxPaddingTop", DRIFT_JSON_SKIP_IF(T, boxPaddingTop, self.boxPaddingTop < 0.0),
        "boxRadius", &T::boxRadius,
        "caption", DRIFT_JSON_SKIP_IF(T, caption, self.caption.isDefault()),
        "fontFamily", &T::fontFamily,
        "fontWeight", DRIFT_JSON_CLAMPED(T, fontWeight, 1, 1000),
        "italic", &T::italic,
        "keyframes",
        glz::custom<[](T &self, QMap<QString, drift::KeyframeTrack<double>> &&in) { self.keyframes = std::move(in); },
                    [](const T &self) -> std::optional<QMap<QString, drift::KeyframeTrack<double>>> {
                        QMap<QString, drift::KeyframeTrack<double>> out;
                        for (auto it = self.keyframes.constBegin(); it != self.keyframes.constEnd(); ++it) {
                            if (!it->isEmpty())
                                out.insert(it.key(), it.value());
                        }
                        if (out.isEmpty())
                            return std::nullopt;
                        return out;
                    }>,
        "layers",
        glz::custom<[](T &self, QList<drift::TextShadingLayer> &&in) { self.layers = std::move(in); },
                    [](const T &self) { return self.layers; }>,
        "letterSpacing", &T::letterSpacing,
        "lineHeight", &T::lineHeight,
        "lookId", DRIFT_JSON_SKIP_IF(T, lookId, self.lookId.isEmpty()),
        "lookParams", DRIFT_JSON_SLOT_PARAMS(T, lookParams, self.lookId.isEmpty()),
        "packId", &T::packId,
        "pathBend", &T::pathBend,
        "pixelSize", &T::pixelSize,
        "presetStyleFingerprint", DRIFT_JSON_SKIP_IF(T, presetStyleFingerprint, self.presetStyleFingerprint.isEmpty()),
        "roles", DRIFT_JSON_SKIP_IF(T, roles, self.roles.isEmpty()),
        "scroll", DRIFT_JSON_SKIP_IF(T, scroll, self.scroll == drift::TextScroll::None),
        "scrollEnterOffscreen", DRIFT_JSON_SKIP_IF(T, scrollEnterOffscreen, self.scroll == drift::TextScroll::None),
        "scrollExitOffscreen", DRIFT_JSON_SKIP_IF(T, scrollExitOffscreen, self.scroll == drift::TextScroll::None),
        "solid3d", DRIFT_JSON_SKIP_IF(T, solid3d, self.solid3d == drift::TextSolid{}),
        "strikethroughEnabled", &T::strikethroughEnabled,
        "textCase", &T::textCase,
        "underlineColor", &T::underlineColor,
        "underlineEnabled", &T::underlineEnabled,
        "underlineOffset", &T::underlineOffset,
        "underlineWidth", &T::underlineWidth,
        "valign", &T::valign,
        "wordHighlight", &T::wordHighlight,
        "wordWrap", &T::wordWrap);
};


namespace drift::json::text {

using Object = Generic::object_t;

inline Generic string(std::string_view value)
{
    Generic out;
    out.data = std::string(value);
    return out;
}

inline Generic boolean(bool value)
{
    Generic out;
    out.data = value;
    return out;
}

inline Generic integer(int64_t value)
{
    Generic out;
    out.data = value;
    return out;
}

inline Generic number(double value)
{
    Generic out;
    out.data = value;
    return out;
}

inline Generic *member(Object &object, std::string_view key)
{
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &it->second;
}

inline Object *objectAt(Object &object, std::string_view key)
{
    Generic *value = member(object, key);
    return value ? value->get_if<Object>() : nullptr;
}

inline std::string stringOf(const Generic *value)
{
    return value && value->is_string() ? value->get_string() : std::string();
}

// Replaces a string value spelled `from` with `to`, wherever it sits under `key`.
inline void renameValue(Object &object, std::string_view key, std::string_view from, std::string_view to)
{
    Generic *value = member(object, key);
    if (value && value->is_string() && value->get_string() == from)
        value->data = std::string(to);
}

// Preset parameters were substituted as 0 / 1, so a flag may arrive as a number; it is a bool in v48.
inline void numberToBool(Object &object, std::string_view key)
{
    Generic *value = member(object, key);
    if (value && value->is_number())
        value->data = value->as_number() > 0.5;
}

// A block that was read as enabled unless it said otherwise, but is only written while enabled.
inline void enableByDefault(Object &object, std::string_view key)
{
    Object *block = objectAt(object, key);
    if (!block || block->empty())
        return;
    if (member(*block, "enabled"))
        numberToBool(*block, "enabled");
    else
        (*block)["enabled"] = boolean(true);
}

} // namespace drift::json::text

namespace drift {

// Slices T5-T9 over one shading layer: strokeOutside becomes strokeAlign, and the spellings
// "centre", "dashDot", "mitre" and a gradient space of "character" become the current ones.
// Idempotent on the current shape. ShapeStyle's layers are the same type and go through this too.
void migrateTextShadingLayerJson(json::Generic &layer);

// Slices T10-T14 and the bool and `enabled` fixes over one animator, one animation slot, one caret
// or one ease, and over the whole set. Each is idempotent on the current shape.
void migrateTextEaseJson(json::Generic &ease);
void migrateTextAnimatorJson(json::Generic &animator);
void migrateTextCaretJson(json::Generic &caret);
void migrateTextAnimationSlotJson(json::Generic &slot);
void migrateTextAnimationSetJson(json::Generic &set);

// Slices T1-T4 over one text style, which also runs the layer and animation slices over what it
// holds. Exported for the preset stores, which read the same style objects. Only for documents
// before v48: it turns an explicitly empty `layers` into one white fill, as every reader did, and
// the v48 reader keeps the empty list.
void migrateTextStyleJson(json::Generic &style);

} // namespace drift

namespace drift::json {

template <class T>
[[nodiscard]] QJsonObject writeTextObject(const T &value)
{
    return QJsonDocument::fromJson(write(value)).object();
}

// Text objects come from presets, the UI and MCP, so a key this build does not know is skipped
// rather than rejected; everything else is as strict as read().
template <class T>
[[nodiscard]] Expected<T> readTextGeneric(const Generic &doc, const char *what)
{
    Expected<T> value = readTolerant<T>(writeGeneric(doc));
    if (!value)
        qWarning().noquote() << "Unreadable" << what << ":" << value.error();
    return value;
}

// Reads over an existing value: keys the document lacks keep what `value` holds.
template <class T>
[[nodiscard]] bool readTextOver(T &value, const Generic &doc, const char *what)
{
    const QByteArray bytes = writeGeneric(doc);
    const std::string_view text(bytes.constData(), size_t(bytes.size()));
    if (const auto ec = glz::read<detail::kTolerantReadOpts>(value, text)) {
        qWarning().noquote() << "Ignoring an unreadable" << what << ":" << QString::fromStdString(glz::format_error(ec, text));
        return false;
    }
    return true;
}

// A bare JSON scalar, array or object as a Generic: QJsonDocument cannot hold a scalar, so it
// goes through a one-element array.
inline Generic toGenericValue(const QJsonValue &value)
{
    Generic wrapped = toGeneric(QJsonArray{value});
    if (auto *array = wrapped.get_if<Generic::array_t>(); array && !array->empty())
        return std::move(array->front());
    return {};
}

inline QJsonValue toQJsonValue(const QByteArray &bytes)
{
    const QJsonDocument doc = QJsonDocument::fromJson("[" + bytes + "]");
    return doc.array().isEmpty() ? QJsonValue() : doc.array().first();
}

} // namespace drift::json
