#pragma once

// Glaze meta for the animation types. Include it first in a .cpp that reads or writes them; see
// docs/dev-notes-project-v48.md section 2 for why this is not in the type headers.

#include "core/animation/ClipAnimation.h"
#include "core/animation/Easing.h"
#include "core/animation/FadeShape.h"
#include "core/animation/Keyframe.h"
#include "core/animation/SpeedCurve.h"
#include "core/base/Json.h"

#include <QDebug>
#include <QList>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <optional>
#include <string>
#include <variant>
#include <vector>

// A member written only when it differs from its default; a read always sets it. The getter
// returns an empty optional to leave the key out, which Glaze skips. `skipWhen` sees the parent
// as `self`.
#define DRIFT_JSON_SKIP_IF(Type, member, skipWhen)                                                     \
    glz::custom<[](Type &self, const decltype(Type::member) &in) { self.member = in; },                \
                [](const Type &self) -> std::optional<decltype(Type::member)> {                        \
                    if (skipWhen)                                                                      \
                        return std::nullopt;                                                           \
                    return self.member;                                                                \
                }>

namespace drift::json {

// A document being rewritten by a migration slice. Unlike QJsonObject it keeps 64-bit integers
// exact, and it is what the strict struct readers are fed afterwards.
using Generic = glz::generic_i64;

inline std::optional<Generic> parseGeneric(QByteArrayView bytes)
{
    Generic value;
    const std::string_view text(bytes.data(), size_t(bytes.size()));
    if (glz::read<detail::kReadOpts>(value, text))
        return std::nullopt;
    return value;
}

inline QByteArray writeGeneric(const Generic &value)
{
    std::string out;
    (void)glz::write<glz::opts{}>(value, out);
    return QByteArray::fromStdString(out);
}

inline Generic toGeneric(const QJsonObject &object)
{
    return parseGeneric(QJsonDocument(object).toJson(QJsonDocument::Compact)).value_or(Generic{});
}

inline Generic toGeneric(const QJsonArray &array)
{
    return parseGeneric(QJsonDocument(array).toJson(QJsonDocument::Compact)).value_or(Generic{});
}

// Objects and arrays only: QJsonDocument cannot hold a bare scalar.
inline QJsonValue toQJson(const Generic &value)
{
    const QJsonDocument doc = QJsonDocument::fromJson(writeGeneric(value));
    return doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
}

template <class T>
[[nodiscard]] Generic toGeneric(const T &value)
{
    return parseGeneric(write(value)).value_or(Generic{});
}

template <class T>
[[nodiscard]] Expected<T> readGeneric(const Generic &value)
{
    return read<T>(writeGeneric(value));
}

// A nested value inside a document Glaze is already reading. A wrong JSON kind or a value that
// will not parse sets ctx.error, so the parent read fails instead of keeping a default.
inline void rejectRead(glz::context &ctx, const char *message, const QString &detail)
{
    qWarning().noquote() << message << detail;
    ctx.error = glz::error_code::syntax_error;
    ctx.custom_error_message = message;
}

// While one is alive, nested values on this thread are read tolerantly too. readTolerant only reaches
// what Glaze parses itself, not the values that readNested parses again. For save parts of a newer Drift.
inline thread_local bool tolerantNested = false;

struct TolerantScope
{
    TolerantScope() { tolerantNested = true; }
    ~TolerantScope() { tolerantNested = false; }
    Q_DISABLE_COPY_MOVE(TolerantScope)
};

template <class T>
bool readNested(T &dest, const Generic &in, glz::context &ctx, const char *message, bool tolerant)
{
    if (!in.is_object()) {
        rejectRead(ctx, "expected an object", {});
        return false;
    }
    const QByteArray bytes = writeGeneric(in);
    Expected<T> value = tolerant || tolerantNested ? readTolerant<T>(bytes) : read<T>(bytes);
    if (!value) {
        rejectRead(ctx, message, value.error());
        return false;
    }
    dest = std::move(*value);
    return true;
}

template <class T>
bool readNestedList(QList<T> &dest, const Generic &in, glz::context &ctx, const char *message)
{
    const auto *list = in.get_if<Generic::array_t>();
    if (!list) {
        rejectRead(ctx, "expected an array", {});
        return false;
    }
    QList<T> out;
    out.reserve(qsizetype(list->size()));
    for (const Generic &item : *list) {
        T one{};
        if (!readNested(one, item, ctx, message, false))
            return false;
        out.append(std::move(one));
    }
    dest = std::move(out);
    return true;
}

// styleOverride and generator stay free-form objects. Anything else is a type error.
inline bool readJsonObject(QJsonObject &dest, const Generic &in, glz::context &ctx)
{
    if (!in.is_object()) {
        rejectRead(ctx, "expected an object", {});
        return false;
    }
    const QJsonValue value = toQJson(in);
    if (!value.isObject()) {
        rejectRead(ctx, "expected an object", {});
        return false;
    }
    dest = value.toObject();
    return true;
}

// The name table of a Glaze enum meta is the only one: the lenient UI and MCP parsers go through
// it, so a spelling cannot be added to one side only.
template <class E>
[[nodiscard]] std::optional<E> enumFromName(const QString &name)
{
    E value{};
    const std::string quoted = glz::write_json(name.toStdString()).value_or(std::string());
    if (glz::read_json(value, quoted))
        return std::nullopt;
    return value;
}

template <class E>
[[nodiscard]] QString enumName(E value)
{
    return QString::fromUtf8(glz::get_enum_name(value).data(), qsizetype(glz::get_enum_name(value).size()));
}

} // namespace drift::json

namespace drift::json::wire {

struct EasingSpecJson
{
    std::optional<double> amplitude;
    // A string, not EasingFn: EasingFn::None is the empty name, which Glaze 9.1 cannot spell as an
    // enum key (it writes "fn": with no value).
    std::optional<QString> fn;
    EasingSpec::Kind kind = EasingSpec::Kind::Linear;
    std::optional<double> period;
    std::optional<double> x1;
    std::optional<double> x2;
    std::optional<double> y1;
    std::optional<double> y2;
};

struct FadePointJson
{
    double g = 0.0;
    double t = 0.0;
};

// Only a shape that has been given handles is written as an object, and then only for that one
// field; one without handles stays the bare point array every older build expects.
struct FadeShapeHandlesJson
{
    std::optional<QPointF> c1;
    std::optional<QPointF> c2;
    std::vector<FadePointJson> points;
};

using FadeShapeJson = std::variant<std::vector<FadePointJson>, FadeShapeHandlesJson>;

// Tangents are written as the four together, and only when one is off the straight-line default.
// EasingFn::None is never written, so it is the only value an optional can stand for here.
template <class T>
struct KeyframeJson
{
    std::optional<bool> corner;
    std::optional<EasingFn> fn;
    std::optional<double> fnAmp;
    std::optional<double> fnPeriod;
    std::optional<bool> hold;
    std::optional<double> inDx;
    std::optional<double> inDy;
    std::optional<double> outDx;
    std::optional<double> outDy;
    int64_t timeUs = 0;
    T value = T(1);
};

template <class T>
struct KeyframeTrackJson
{
    std::optional<bool> enabled;
    std::vector<KeyframeJson<T>> keyframes;
    // The static value (Project format 55); written only when set.
    std::optional<T> value;
};

} // namespace drift::json::wire

template <>
struct glz::meta<drift::EasingFn>
{
    using enum drift::EasingFn;
    static constexpr auto value = glz::enumerate("elasticIn", ElasticIn, "elasticOut", ElasticOut, "elasticInOut",
                                                 ElasticInOut, "bounceIn", BounceIn, "bounceOut", BounceOut,
                                                 "bounceInOut", BounceInOut);
};

template <>
struct glz::meta<drift::Interpolation>
{
    using enum drift::Interpolation;
    static constexpr auto value = glz::enumerate("linear", Linear, "hold", Hold, "ease", Ease);
};

template <>
struct glz::meta<drift::FadeCurve>
{
    using enum drift::FadeCurve;
    static constexpr auto value =
        glz::enumerate("linear", Linear, "smooth", Smooth, "equalPower", EqualPower, "custom", Custom, "bezier", Bezier);
};

template <>
struct glz::meta<drift::EasingSpec::Kind>
{
    using enum drift::EasingSpec::Kind;
    static constexpr auto value = glz::enumerate("linear", Linear, "hold", Hold, "bezier", Bezier, "function", Function);
};

template <>
struct glz::meta<drift::EasingSpec>
{
    using Wire = drift::json::wire::EasingSpecJson;
    static constexpr auto value = glz::custom<
        [](drift::EasingSpec &spec, const Wire &in) {
            spec = drift::EasingSpec{};
            spec.kind = in.kind;
            if (in.kind == drift::EasingSpec::Kind::Bezier) {
                spec.x1 = in.x1.value_or(spec.x1);
                spec.y1 = in.y1.value_or(spec.y1);
                spec.x2 = in.x2.value_or(spec.x2);
                spec.y2 = in.y2.value_or(spec.y2);
            } else if (in.kind == drift::EasingSpec::Kind::Function) {
                spec.fn = drift::easingFnFromString(in.fn.value_or(QString()));
                spec.amplitude = in.amplitude.value_or(spec.amplitude);
                spec.period = in.period.value_or(spec.period);
            }
        },
        [](const drift::EasingSpec &spec) {
            Wire out;
            out.kind = spec.kind;
            if (spec.kind == drift::EasingSpec::Kind::Bezier) {
                out.x1 = spec.x1;
                out.y1 = spec.y1;
                out.x2 = spec.x2;
                out.y2 = spec.y2;
            } else if (spec.kind == drift::EasingSpec::Kind::Function) {
                out.fn = drift::easingFnToString(spec.fn);
                out.amplitude = spec.amplitude;
                out.period = spec.period;
            }
            return out;
        }>;
};

template <>
struct glz::meta<drift::FadeShape>
{
    using Wire = drift::json::wire::FadeShapeJson;
    static constexpr auto value = glz::custom<
        [](drift::FadeShape &shape, const Wire &in) {
            const auto *handles = std::get_if<drift::json::wire::FadeShapeHandlesJson>(&in);
            const auto &array = handles ? handles->points : std::get<0>(in);
            QList<QPointF> points;
            points.reserve(qsizetype(array.size()));
            for (const drift::json::wire::FadePointJson &p : array)
                points.append(QPointF(p.t, p.g));
            shape = drift::FadeShape{};
            // An empty array stays the unset shape: it evaluates like the diagonal, and what was written
            // is what is written again.
            if (!points.isEmpty())
                shape.setPoints(points);
            if (handles && handles->c1 && handles->c2)
                shape.setHandles(*handles->c1, *handles->c2);
        },
        [](const drift::FadeShape &shape) -> Wire {
            std::vector<drift::json::wire::FadePointJson> points;
            points.reserve(size_t(shape.points().size()));
            for (const QPointF &p : shape.points())
                points.push_back({.g = p.y(), .t = p.x()});
            if (!shape.hasHandles())
                return points;
            return drift::json::wire::FadeShapeHandlesJson{shape.handle1(), shape.handle2(), std::move(points)};
        }>;
};

// The track-wide "interpolation" key older files carry is rewritten into per-key tangents by
// drift::migrateKeyframesJson before this is read.
template <class T>
struct glz::meta<drift::KeyframeTrack<T>>
{
    using Wire = drift::json::wire::KeyframeTrackJson<T>;
    static constexpr auto value = glz::custom<
        [](drift::KeyframeTrack<T> &track, const Wire &in) {
            track = drift::KeyframeTrack<T>{};
            track.setEnabled(in.enabled.value_or(true));
            if (in.value)
                track.setStaticValue(*in.value);
            for (const auto &k : in.keyframes) {
                drift::Keyframe<T> key;
                key.value = k.value;
                key.inDx = k.inDx.value_or(0.0);
                key.inDy = k.inDy.value_or(0.0);
                key.outDx = k.outDx.value_or(0.0);
                key.outDy = k.outDy.value_or(0.0);
                key.corner = k.corner.value_or(false);
                key.hold = k.hold.value_or(false);
                key.fn = k.fn.value_or(drift::EasingFn::None);
                key.fnAmplitude = k.fnAmp.value_or(1.0);
                key.fnPeriod = k.fnPeriod.value_or(0.3);
                track.setKeyframe(drift::TimeUs(k.timeUs), key);
            }
        },
        [](const drift::KeyframeTrack<T> &track) {
            Wire out;
            out.keyframes.reserve(size_t(track.keyframes().size()));
            for (auto it = track.keyframes().constBegin(); it != track.keyframes().constEnd(); ++it) {
                const drift::Keyframe<T> &key = it.value();
                drift::json::wire::KeyframeJson<T> k;
                k.timeUs = it.key();
                k.value = key.value;
                // Tangents are omitted when they are the straight-line default, which keeps files
                // written by the common case no larger than they were before handles existed.
                if (!qFuzzyIsNull(key.inDx) || !qFuzzyIsNull(key.inDy) || !qFuzzyIsNull(key.outDx)
                    || !qFuzzyIsNull(key.outDy)) {
                    k.inDx = key.inDx;
                    k.inDy = key.inDy;
                    k.outDx = key.outDx;
                    k.outDy = key.outDy;
                }
                if (key.corner)
                    k.corner = true;
                if (key.hold)
                    k.hold = true;
                if (key.fn != drift::EasingFn::None) {
                    k.fn = key.fn;
                    k.fnAmp = key.fnAmplitude;
                    k.fnPeriod = key.fnPeriod;
                }
                out.keyframes.push_back(k);
            }
            // Written only when switched off, so files from the common case are byte-identical to before.
            if (!track.enabled())
                out.enabled = false;
            if (track.hasStaticValue())
                out.value = track.staticValue();
            return out;
        }>;
};

template <>
struct glz::meta<drift::SpeedPoint>
{
    using T = drift::SpeedPoint;
    static constexpr auto value = glz::object("corner", &T::corner, "inDx", &T::inDx, "inDy", &T::inDy, "outDx", &T::outDx,
                                              "outDy", &T::outDy, "pos", &T::pos, "speed", &T::speed);
};

template <>
struct glz::meta<drift::SpeedCurve>
{
    static constexpr auto value = glz::custom<
        [](drift::SpeedCurve &curve, const std::vector<drift::SpeedPoint> &in) {
            curve = drift::SpeedCurve{};
            curve.setPoints(QList<drift::SpeedPoint>(in.begin(), in.end()));
        },
        [](const drift::SpeedCurve &curve) {
            return std::vector<drift::SpeedPoint>(curve.points().begin(), curve.points().end());
        }>;
};

// A body animation. The kind is left out when there is none, as the v48 layout has it; files
// before that wrote "none", which drift::migrateClipAnimationJson removes.
template <>
struct glz::meta<drift::ClipAnimation>
{
    using T = drift::ClipAnimation;
    static constexpr auto value = glz::object(
        "curve", &T::curve,
        "durationUs", &T::durationUs,
        "kind", DRIFT_JSON_SKIP_IF(T, kindId, self.kindId.isEmpty()),
        "parameters", DRIFT_JSON_SKIP_IF(T, parameters, self.parameters.isEmpty()),
        "shape",
        DRIFT_JSON_SKIP_IF(T, shape,
                           !((self.curve == drift::FadeCurve::Custom && !self.shape.isEmpty())
                             || (self.curve == drift::FadeCurve::Bezier && self.shape.hasHandles()))));
};

namespace drift {

// Slice E1: a keyframe track's old track-wide `interpolation` ("hold" or "ease") becomes the
// per-key tangents the reader used to apply after loading. Idempotent: a track without the key is
// left alone. `track` is one keyframes object ({enabled?, keyframes}).
void migrateKeyframesJson(json::Generic &track);

// Slices C9-C11 over one animIn/animOut object: kind "none" becomes no kind, a `duration` in
// seconds becomes `durationUs`, and the old `ease` becomes a `curve` (a missing one meant ease-out).
void migrateClipAnimationJson(json::Generic &animation);

} // namespace drift
