#pragma once

// Glaze meta for effects and masks. Include it first in a .cpp that reads or writes them.

#include "core/animation/AnimationJson.h"
#include "core/effects/Effect.h"
#include "core/effects/Mask.h"
#include "core/shapes/ShapeVertex.h"

#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace drift::json::wire {

// [x, y] for a corner, which is also exactly what files before format 32 wrote for a polygon point;
// otherwise [x, y, inX, inY, outX, outY] with the tangent mode appended unless it is Corner.
using MaskVertexJson = std::vector<std::variant<double, std::string>>;
using MaskPathKeyJson = std::tuple<int64_t, std::vector<MaskVertexJson>>;

struct MaskPatchJson
{
    std::string path;
    int64_t t = 0;
};

inline MaskVertexJson maskVertexToWire(const ShapeVertex &v)
{
    MaskVertexJson a{v.p.x(), v.p.y()};
    if (v.in.isNull() && v.out.isNull() && v.mode == TangentMode::Corner)
        return a;
    a.emplace_back(v.in.x());
    a.emplace_back(v.in.y());
    a.emplace_back(v.out.x());
    a.emplace_back(v.out.y());
    if (v.mode != TangentMode::Corner)
        a.emplace_back(tangentModeToString(v.mode).toStdString());
    return a;
}

// The three shapes ever written are 2, 6 and 7 elements, and only the seventh is a string.
inline bool maskVertexFromWire(const MaskVertexJson &a, ShapeVertex &v)
{
    if (a.size() != 2 && a.size() != 6 && a.size() != 7)
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::holds_alternative<std::string>(a[i]) != (i == 6))
            return false;
    }
    v = ShapeVertex{};
    v.p = QPointF(std::get<double>(a[0]), std::get<double>(a[1]));
    if (a.size() >= 6) {
        v.in = QPointF(std::get<double>(a[2]), std::get<double>(a[3]));
        v.out = QPointF(std::get<double>(a[4]), std::get<double>(a[5]));
    }
    if (a.size() == 7)
        v.mode = tangentModeFromString(QString::fromStdString(std::get<std::string>(a[6])));
    return true;
}

inline std::vector<MaskVertexJson> maskVerticesToWire(const QVector<ShapeVertex> &vertices)
{
    std::vector<MaskVertexJson> out;
    out.reserve(size_t(vertices.size()));
    for (const ShapeVertex &v : vertices)
        out.push_back(maskVertexToWire(v));
    return out;
}

inline bool maskVerticesFromWire(const std::vector<MaskVertexJson> &in, QVector<ShapeVertex> &out)
{
    out.clear();
    out.reserve(qsizetype(in.size()));
    for (const MaskVertexJson &a : in) {
        ShapeVertex v;
        if (!maskVertexFromWire(a, v))
            return false;
        out.append(v);
    }
    return true;
}

} // namespace drift::json::wire

template <>
struct glz::meta<drift::MaskShape>
{
    using enum drift::MaskShape;
    static constexpr auto value = glz::enumerate("none", None, "rectangle", Rectangle, "ellipse", Ellipse, "star", Star,
                                                 "heart", Heart, "bars", Bars, "freeform", Freeform, "media", Media,
                                                 "split", Split, "sequence", Sequence);
};

template <>
struct glz::meta<drift::MaskMediaFit>
{
    using enum drift::MaskMediaFit;
    static constexpr auto value = glz::enumerate("stretch", Stretch, "fit", Fit, "fill", Fill);
};

template <>
struct glz::meta<drift::MaskMediaChannel>
{
    using enum drift::MaskMediaChannel;
    static constexpr auto value = glz::enumerate("luma", Luma, "alpha", Alpha);
};

template <>
struct glz::meta<drift::MaskMediaTimeBase>
{
    using enum drift::MaskMediaTimeBase;
    static constexpr auto value = glz::enumerate("host", HostSource, "adjustment", Adjustment);
};

template <>
struct glz::meta<drift::MaskOp>
{
    using enum drift::MaskOp;
    static constexpr auto value = glz::enumerate("add", Add, "subtract", Subtract, "intersect", Intersect);
};

template <>
struct glz::meta<drift::json::wire::MaskPatchJson>
{
    using T = drift::json::wire::MaskPatchJson;
    static constexpr auto value = glz::object("path", &T::path, "t", &T::t);
};

// A pre-v5 matte, vertices of an odd length and the like are rewritten by drift::migrateMaskJson
// before this is read.
template <>
struct glz::meta<drift::Mask>
{
    using T = drift::Mask;
    static constexpr auto value = glz::object(
        "cropShape", &T::cropShape,
        "enabled", &T::enabled,
        "faceSlot", DRIFT_JSON_SKIP_IF(T, faceSlot, self.faceSlot < 0),
        "feather", &T::feather,
        "h", &T::h,
        "invert", &T::invert,
        "keyframes",
        glz::custom<[](T &self, QMap<QString, drift::KeyframeTrack<double>> &&in) { self.keyframes = std::move(in); },
                    [](const T &self) {
                        QMap<QString, drift::KeyframeTrack<double>> out;
                        for (auto it = self.keyframes.constBegin(); it != self.keyframes.constEnd(); ++it) {
                            if (!it->isEmpty())
                                out.insert(it.key(), it.value());
                        }
                        return out;
                    }>,
        "lockAspect", DRIFT_JSON_SKIP_IF(T, lockAspect, !self.lockAspect),
        "mediaChannel", &T::mediaChannel,
        "mediaFgrPath", &T::mediaFgrPath,
        "mediaFit", &T::mediaFit,
        "mediaLoop", &T::mediaLoop,
        "mediaPath", &T::mediaPath,
        "mediaSrcOffsetUs", &T::mediaSrcOffsetUs,
        "mediaTimeBase", &T::mediaTimeBase,
        "name", &T::name,
        "op", &T::op,
        "patches",
        glz::custom<[](T &self, const std::vector<drift::json::wire::MaskPatchJson> &in) {
                        self.mediaPatches.clear();
                        for (const auto &patch : in) {
                            if (!patch.path.empty())
                                self.mediaPatches.insert(drift::TimeUs(patch.t), QString::fromStdString(patch.path));
                        }
                    },
                    [](const T &self) -> std::optional<std::vector<drift::json::wire::MaskPatchJson>> {
                        if (self.mediaPatches.isEmpty())
                            return std::nullopt;
                        std::vector<drift::json::wire::MaskPatchJson> out;
                        for (auto it = self.mediaPatches.constBegin(); it != self.mediaPatches.constEnd(); ++it)
                            out.push_back({.path = it.value().toStdString(), .t = it.key()});
                        return out;
                    }>,
        // One entry per shape key: [timeUs, [vertex, ...]]. An array rather than an object because
        // the key is a time, and JSON object keys would force it through a string round trip.
        "pathKeys",
        glz::custom<[](T &self, const std::vector<drift::json::wire::MaskPathKeyJson> &in, glz::context &ctx) {
                        self.pathKeys.clear();
                        for (const auto &[time, shape] : in) {
                            QVector<drift::ShapeVertex> vertices;
                            if (!drift::json::wire::maskVerticesFromWire(shape, vertices)) {
                                ctx.error = glz::error_code::constraint_violated;
                                ctx.custom_error_message = "expected a mask vertex as [x, y], 6 numbers, or 6 numbers and a tangent mode";
                                return;
                            }
                            self.pathKeys.insert(drift::TimeUs(time), vertices);
                        }
                    },
                    [](const T &self) {
                        std::vector<drift::json::wire::MaskPathKeyJson> out;
                        for (auto it = self.pathKeys.constBegin(); it != self.pathKeys.constEnd(); ++it)
                            out.emplace_back(it.key(), drift::json::wire::maskVerticesToWire(it.value()));
                        return out;
                    }>,
        "points",
        glz::custom<[](T &self, const std::vector<drift::json::wire::MaskVertexJson> &in, glz::context &ctx) {
                        if (!drift::json::wire::maskVerticesFromWire(in, self.vertices)) {
                            ctx.error = glz::error_code::constraint_violated;
                            ctx.custom_error_message = "expected a mask vertex as [x, y], 6 numbers, or 6 numbers and a tangent mode";
                        }
                    },
                    [](const T &self) { return drift::json::wire::maskVerticesToWire(self.vertices); }>,
        "rotation", &T::rotation,
        "roundness", &T::roundness,
        "sequenceId", DRIFT_JSON_SKIP_IF(T, sequenceId, self.sequenceId.isEmpty()),
        "shape", &T::shape,
        "w", &T::w,
        "x", &T::x,
        "y", &T::y);
};

template <>
struct glz::meta<drift::Effect>
{
    using T = drift::Effect;
    static constexpr auto value = glz::object(
        "catalogId", &T::catalogId,
        "enabled", DRIFT_JSON_SKIP_IF(T, enabled, self.enabled),
        "fromStyle", DRIFT_JSON_SKIP_IF(T, fromStyle, !self.fromStyle),
        "name", &T::name,
        // Tangents live on the keys now, so an empty track no longer carries a user choice worth
        // persisting the way a track-wide interpolation mode used to.
        "paramKeyframes",
        glz::custom<[](T &self, QMap<QString, drift::KeyframeTrack<double>> &&in) { self.paramKeyframes = std::move(in); },
                    [](const T &self) -> std::optional<QMap<QString, drift::KeyframeTrack<double>>> {
                        QMap<QString, drift::KeyframeTrack<double>> out;
                        for (auto it = self.paramKeyframes.constBegin(); it != self.paramKeyframes.constEnd(); ++it) {
                            if (!it->isEmpty())
                                out.insert(it.key(), it.value());
                        }
                        if (out.isEmpty())
                            return std::nullopt;
                        return out;
                    }>,
        "parameters", &T::parameters);
};

namespace drift {

// Slice E1 over an effect: every track in `paramKeyframes`.
void migrateEffectJson(json::Generic &effect);

// Slices M1-M3 over one mask object: the pre-v5 "matte" keys and shape, and mask vertices of a
// length no version ever wrote. Idempotent on the current shape.
void migrateMaskJson(json::Generic &mask);

} // namespace drift
