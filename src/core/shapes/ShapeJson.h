#pragma once

// Glaze meta for shape styles and their contours. Include it first in a .cpp that reads or writes
// them. The mask vertex array form is in effects/EffectJson.h and shares only ShapeVertex.

#include "core/animation/AnimationJson.h"
#include "core/shapes/ShapeStyle.h"
#include "core/shapes/ShapeVertex.h"

#include <optional>
#include <string>
#include <vector>

namespace drift::json::wire {

using KeyframeMap = QMap<QString, KeyframeTrack<double>>;

// Tracks with no keys are never saved; none left means the key is left out.
inline std::optional<KeyframeMap> savedTracks(const KeyframeMap &tracks)
{
    KeyframeMap out;
    for (auto it = tracks.constBegin(); it != tracks.constEnd(); ++it) {
        if (!it->isEmpty())
            out.insert(it.key(), it.value());
    }
    if (out.isEmpty())
        return std::nullopt;
    return out;
}

// The handles are only written when set, and the mode only when it is not a corner. A vertex of a
// shape contour is an object, unlike a mask's array.
struct ShapeVertexJson
{
    std::optional<double> inX;
    std::optional<double> inY;
    std::optional<TangentMode> mode;
    std::optional<double> outX;
    std::optional<double> outY;
    double x = 0.0;
    double y = 0.0;
};

struct ShapeContourJson
{
    bool closed = true;
    std::vector<ShapeVertexJson> vertices;
};

struct ShapePathKeyJson
{
    QVector<ShapeContour> contours;
    int64_t t = 0;
};

} // namespace drift::json::wire

template <>
struct glz::meta<drift::TangentMode>
{
    using enum drift::TangentMode;
    static constexpr auto value = glz::enumerate("corner", Corner, "mirrored", Mirrored, "aligned", Aligned, "free", Free);
};

// Glaze names an enum value by its position, so the names are in declaration order. The first five
// names are what the earliest saved projects contain.
template <>
struct glz::meta<drift::ShapeKind>
{
    using enum drift::ShapeKind;
    static constexpr auto value = glz::enumerate("rectangle", Rectangle, "rounded-rectangle", RoundedRectangle, "square", Square, "ellipse", Ellipse, "triangle", Triangle, "right-triangle", RightTriangle, "diamond", Diamond, "pentagon", Pentagon, "hexagon", Hexagon, "octagon", Octagon, "parallelogram", Parallelogram, "trapezoid", Trapezoid, "arrow", Arrow, "double-arrow", DoubleArrow, "block-arrow", BlockArrow, "curved-arrow", CurvedArrow, "chevron", Chevron, "speech-bubble", SpeechBubble, "speech-bubble-rect", SpeechBubbleRect, "thought-bubble", ThoughtBubble, "callout", Callout, "star", Star, "lightning-bolt", LightningBolt, "cloud", Cloud, "heart", Heart, "cross", Cross, "burst", Burst, "banner", Banner, "path", Path, "ring", Ring, "pie", Pie, "arc", Arc, "crescent", Crescent, "pill", Pill, "frame", Frame, "polygon", Polygon, "gear", Gear, "seal", Seal, "shield", Shield, "teardrop", Teardrop, "location-pin", LocationPin, "tag", Tag, "bookmark", Bookmark, "checkmark", Checkmark, "x-mark", XMark);
};

template <>
struct glz::meta<drift::json::wire::ShapeVertexJson>
{
    using T = drift::json::wire::ShapeVertexJson;
    static constexpr auto value = glz::object("inX", &T::inX, "inY", &T::inY, "mode", &T::mode, "outX", &T::outX,
                                              "outY", &T::outY, "x", &T::x, "y", &T::y);
};

template <>
struct glz::meta<drift::json::wire::ShapeContourJson>
{
    using T = drift::json::wire::ShapeContourJson;
    static constexpr auto value = glz::object("closed", &T::closed, "vertices", &T::vertices);
};

template <>
struct glz::meta<drift::ShapeContour>
{
    using Wire = drift::json::wire::ShapeContourJson;
    static constexpr auto value = glz::custom<
        [](drift::ShapeContour &contour, const Wire &in) {
            contour = drift::ShapeContour{};
            contour.closed = in.closed;
            contour.vertices.reserve(qsizetype(in.vertices.size()));
            for (const auto &v : in.vertices) {
                drift::ShapeVertex out;
                out.p = QPointF(v.x, v.y);
                out.in = QPointF(v.inX.value_or(0.0), v.inY.value_or(0.0));
                out.out = QPointF(v.outX.value_or(0.0), v.outY.value_or(0.0));
                out.mode = v.mode.value_or(drift::TangentMode::Corner);
                contour.vertices.append(out);
            }
        },
        [](const drift::ShapeContour &contour) {
            Wire out;
            out.closed = contour.closed;
            out.vertices.reserve(size_t(contour.vertices.size()));
            for (const drift::ShapeVertex &v : contour.vertices) {
                drift::json::wire::ShapeVertexJson j;
                j.x = v.p.x();
                j.y = v.p.y();
                if (!v.in.isNull()) {
                    j.inX = v.in.x();
                    j.inY = v.in.y();
                }
                if (!v.out.isNull()) {
                    j.outX = v.out.x();
                    j.outY = v.out.y();
                }
                if (v.mode != drift::TangentMode::Corner)
                    j.mode = v.mode;
                out.vertices.push_back(j);
            }
            return out;
        }>;
};

template <>
struct glz::meta<drift::json::wire::ShapePathKeyJson>
{
    using T = drift::json::wire::ShapePathKeyJson;
    static constexpr auto value = glz::object("contours", &T::contours, "t", &T::t);
};

// The shading layers are still the text types' own JSON (TextShading.cpp); they move here with the
// text meta.
template <>
struct glz::meta<drift::ShapeStyle>
{
    using T = drift::ShapeStyle;
    static constexpr auto value = glz::object(
        "contours", DRIFT_JSON_SKIP_IF(T, contours, self.contours.isEmpty()),
        "cornerRadius", &T::cornerRadius,
        "fillRule",
        glz::custom<[](T &self, const std::string &in) {
                        self.fillRule = in == "evenodd" ? Qt::OddEvenFill : Qt::WindingFill;
                    },
                    [](const T &self) -> std::optional<std::string> {
                        if (self.fillRule == Qt::WindingFill)
                            return std::nullopt;
                        return std::string("evenodd");
                    }>,
        "headSize", &T::headSize,
        "innerRatio", &T::innerRatio,
        "keyframes",
        glz::custom<[](T &self, drift::json::wire::KeyframeMap &&in) { self.keyframes = std::move(in); },
                    [](const T &self) { return drift::json::wire::savedTracks(self.keyframes); }>,
        "kind", &T::kind,
        "layers",
        glz::custom<[](T &self, const std::vector<drift::json::Generic> &in) {
                        self.layers.clear();
                        for (const drift::json::Generic &layer : in)
                            self.layers.append(drift::textShadingLayerFromJson(drift::json::toQJson(layer).toObject()));
                    },
                    [](const T &self) {
                        std::vector<drift::json::Generic> out;
                        out.reserve(size_t(self.layers.size()));
                        for (const drift::TextShadingLayer &layer : self.layers)
                            out.push_back(drift::json::toGeneric(drift::textShadingLayerToJson(layer)));
                        return out;
                    }>,
        "pathKeys",
        glz::custom<[](T &self, const std::vector<drift::json::wire::ShapePathKeyJson> &in) {
                        self.pathKeys.clear();
                        for (const auto &key : in)
                            self.pathKeys.insert(drift::TimeUs(key.t), key.contours);
                    },
                    [](const T &self) -> std::optional<std::vector<drift::json::wire::ShapePathKeyJson>> {
                        if (self.pathKeys.isEmpty())
                            return std::nullopt;
                        std::vector<drift::json::wire::ShapePathKeyJson> out;
                        for (auto it = self.pathKeys.constBegin(); it != self.pathKeys.constEnd(); ++it)
                            out.push_back({.contours = it.value(), .t = it.key()});
                        return out;
                    }>,
        "points", &T::points,
        "sweep", &T::sweep,
        "tailSize", &T::tailSize,
        "tailX", &T::tailX,
        "thickness", &T::thickness);
};

namespace drift {

// Slices S1-S4 (and E1 over its keyframes) on one shape style: the flat fill/stroke form before
// format 8 becomes `layers`, a catalog id as `kind` becomes the kind name, a vertex's `smooth`
// becomes `mode`, and keyframes the style has no scalar for are dropped. Also the path for title
// templates. Idempotent on the current shape.
void migrateShapeStyleJson(json::Generic &style);

} // namespace drift
