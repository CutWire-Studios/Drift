#pragma once

// Glaze meta for the source blocks of a clip (3D model, vector, PDF, procedural) and for the other
// per-asset data: guides, Source Lab marks and transcripts. Include it first in a .cpp that reads
// or writes them.

#include "core/project/GuideSet.h"
#include "core/project/Transcript.h"
#include "core/project/media/SourceLab.h"
#include "core/project/sources/CameraLens.h"
#include "core/project/sources/LightSource.h"
#include "core/project/sources/Model3dSource.h"
#include "core/project/sources/PdfSource.h"
#include "core/project/sources/ProceduralSource.h"
#include "core/project/sources/VectorSource.h"
#include "core/shapes/ShapeJson.h"

#include <array>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

// Instantiating Glaze for these types costs seconds per translation unit, and the Clip meta in
// ProjectJson.h pulls them into every file that includes it. They are instantiated once, in
// each type's .cpp.
namespace drift::json {
extern template Expected<drift::Model3dSource> read<drift::Model3dSource>(QByteArrayView);
extern template Expected<drift::Model3dSource> readTolerant<drift::Model3dSource>(QByteArrayView);
extern template QByteArray write<drift::Model3dSource>(const drift::Model3dSource &, bool);
extern template Expected<drift::PdfSource> read<drift::PdfSource>(QByteArrayView);
extern template Expected<drift::PdfSource> readTolerant<drift::PdfSource>(QByteArrayView);
extern template QByteArray write<drift::PdfSource>(const drift::PdfSource &, bool);
extern template Expected<drift::ProceduralSource> read<drift::ProceduralSource>(QByteArrayView);
extern template Expected<drift::ProceduralSource> readTolerant<drift::ProceduralSource>(QByteArrayView);
extern template QByteArray write<drift::ProceduralSource>(const drift::ProceduralSource &, bool);
extern template Expected<drift::VectorSource> read<drift::VectorSource>(QByteArrayView);
extern template Expected<drift::VectorSource> readTolerant<drift::VectorSource>(QByteArrayView);
extern template QByteArray write<drift::VectorSource>(const drift::VectorSource &, bool);
extern template Expected<drift::Transcript> read<drift::Transcript>(QByteArrayView);
extern template QByteArray write<drift::Transcript>(const drift::Transcript &, bool);
} // namespace drift::json

namespace drift::json::wire {

// A slot override: `value` is a number, a "#aarrggbb" string, [x, y] or text, by `type`.
struct VectorSlotJson
{
    VectorSlotValue::Type type = VectorSlotValue::Type::Scalar;
    Generic value;
};

// One of a model's four lights: its scalars and switch are flat keys beside the model's own.
#define DRIFT_MODEL_LIGHT_FIELDS(n)                                                                    \
    std::optional<double> light##n##_aimX;                                                             \
    std::optional<double> light##n##_aimY;                                                             \
    std::optional<QString> light##n##_color;                                                           \
    std::optional<double> light##n##_cone;                                                             \
    std::optional<bool> light##n##_enabled;                                                            \
    std::optional<double> light##n##_intensity;                                                        \
    std::optional<double> light##n##_radius;                                                           \
    std::optional<double> light##n##_x;                                                                \
    std::optional<double> light##n##_y;                                                                \
    std::optional<double> light##n##_z;

// Every key is optional: a missing one keeps the model's own default, and the scalars are clamped
// as they are set. The bounds are written as doubles of the floats they hold, as they always were.
struct Model3dJson
{
    std::array<double, 3> aabbMax{};
    std::array<double, 3> aabbMin{};
    std::optional<double> ambient;
    int animation = 0;
    std::vector<Model3dAnimationRef> animations;
    std::optional<KeyframeMap> keyframes;
    DRIFT_MODEL_LIGHT_FIELDS(1)
    DRIFT_MODEL_LIGHT_FIELDS(2)
    DRIFT_MODEL_LIGHT_FIELDS(3)
    DRIFT_MODEL_LIGHT_FIELDS(4)
    std::optional<VectorLoop> loop;
    std::optional<double> modelScale;
    std::optional<double> modelScaleZ;
    QString path;
    TimeUs startOffsetUs = 0;
};

#undef DRIFT_MODEL_LIGHT_FIELDS

struct PdfJson
{
    int firstPage = 1;
    double gap = 12.0;
    int gridColumns = 2;
    std::optional<KeyframeMap> keyframes;
    int lastPage = 0;
    PdfLayout layout = PdfLayout::Column;
    int pageCount = 0;
    std::vector<QSizeF> pageSizes;
    QString path;
    double scrollX = 0.0;
    double scrollY = 0.0;
    double zoom = 1.0;
};

// Which of pos, the four insets and the aspect are written depends on the kind.
struct GuideItemJson
{
    std::optional<double> aspectH;
    std::optional<double> aspectW;
    std::optional<double> bottom;
    QString color;
    QString id;
    GuideKind kind = GuideKind::Vertical;
    std::optional<double> left;
    std::optional<bool> locked;
    double opacity = 0.5;
    std::optional<double> pos;
    std::optional<double> right;
    std::optional<double> top;
};

// Columns, not an object per token: an hour of speech is ~10k tokens. Times are in milliseconds.
// `createdAt` is still local time without milliseconds; the v48 switch-over moves it to the
// QDateTime adapter.
struct TranscriptJson
{
    bool aligned = false;
    std::optional<std::vector<double>> c;
    QDateTime createdAt;
    std::vector<int64_t> d;
    bool diarized = false;
    QString engine;
    std::optional<std::vector<int>> i;
    QString k;
    QString language;
    std::optional<std::vector<int>> s;
    int64_t sourceMtime = 0;
    QString sourcePath;
    int64_t sourceSize = 0;
    std::optional<std::vector<TranscriptSpeaker>> speakers;
    std::vector<int64_t> t;
    std::vector<QString> x;
};

void model3dFromWire(Model3dSource &m, const Model3dJson &in);
Model3dJson model3dToWire(const Model3dSource &m);
void pdfFromWire(PdfSource &p, const PdfJson &in);
PdfJson pdfToWire(const PdfSource &p);
bool vectorSlotFromWire(VectorSlotValue &v, const VectorSlotJson &in);
VectorSlotJson vectorSlotToWire(const VectorSlotValue &v);
void guideItemFromWire(GuideItem &item, const GuideItemJson &in);
GuideItemJson guideItemToWire(const GuideItem &item);
bool transcriptFromWire(Transcript &t, const TranscriptJson &in);
TranscriptJson transcriptToWire(const Transcript &t);

} // namespace drift::json::wire

template <>
struct glz::meta<drift::LightType>
{
    using enum drift::LightType;
    static constexpr auto value = glz::enumerate("spot", Spot, "directional", Directional, "point", Point);
};

template <>
struct glz::meta<drift::EnvironmentRig>
{
    using enum drift::EnvironmentRig;
    static constexpr auto value = glz::enumerate("even", Even, "studio", Studio, "threePoint", ThreePoint, "sunset", Sunset,
                                                 "file", File);
};

template <>
struct glz::meta<drift::LightSource>
{
    using T = drift::LightSource;
    static constexpr auto value = glz::object(
        "castsShadow", &T::castsShadow,
        "color", &T::color,
        "cone", DRIFT_JSON_SKIP_IF(T, cone, self.cone.isEmpty()),
        "intensity", DRIFT_JSON_SKIP_IF(T, intensity, self.intensity.isEmpty()),
        "range", DRIFT_JSON_SKIP_IF(T, range, self.range.isEmpty()),
        "rig", DRIFT_JSON_SKIP_IF(T, rig, self.rig == drift::EnvironmentRig::Studio),
        "rotation", DRIFT_JSON_SKIP_IF(T, rotation, self.rotation.isEmpty()),
        "shadowArea", &T::shadowArea,
        "type", &T::type);
};

template <>
struct glz::meta<drift::CameraLens>
{
    using T = drift::CameraLens;
    static constexpr auto value = glz::object(
        "depthOfField", &T::depthOfField,
        "fStop", DRIFT_JSON_SKIP_IF(T, fStop, self.fStop.isEmpty()),
        "focusDistance", DRIFT_JSON_SKIP_IF(T, focusDistance, self.focusDistance.isEmpty()),
        "fog", &T::fog,
        "fogColor", &T::fogColor,
        "fogDensity", DRIFT_JSON_SKIP_IF(T, fogDensity, self.fogDensity.isEmpty()),
        "fogStart", DRIFT_JSON_SKIP_IF(T, fogStart, self.fogStart.isEmpty()));
};

template <>
struct glz::meta<drift::VectorKind>
{
    using enum drift::VectorKind;
    static constexpr auto value = glz::enumerate("lottie", Lottie, "svg", Svg);
};

template <>
struct glz::meta<drift::VectorFit>
{
    using enum drift::VectorFit;
    static constexpr auto value = glz::enumerate("contain", Contain, "cover", Cover, "stretch", Stretch);
};

template <>
struct glz::meta<drift::VectorLoop>
{
    using enum drift::VectorLoop;
    static constexpr auto value = glz::enumerate("hold", Hold, "loop", Loop, "pingpong", PingPong, "hide", Hide);
};

template <>
struct glz::meta<drift::VectorSlotValue::Type>
{
    using enum drift::VectorSlotValue::Type;
    static constexpr auto value =
        glz::enumerate("color", Color, "scalar", Scalar, "vec2", Vec2, "text", Text, "image", Image);
};

template <>
struct glz::meta<drift::PdfLayout>
{
    using enum drift::PdfLayout;
    static constexpr auto value = glz::enumerate("column", Column, "row", Row, "grid", Grid);
};

template <>
struct glz::meta<drift::GuideKind>
{
    using enum drift::GuideKind;
    static constexpr auto value = glz::enumerate("h", Horizontal, "v", Vertical, "rect", Rect, "aspect", Aspect);
};

template <>
struct glz::meta<drift::json::wire::VectorSlotJson>
{
    using T = drift::json::wire::VectorSlotJson;
    static constexpr auto value = glz::object("type", &T::type, "value", &T::value);
};

template <>
struct glz::meta<drift::VectorSlotValue>
{
    using Wire = drift::json::wire::VectorSlotJson;
    static constexpr auto value = glz::custom<
        [](drift::VectorSlotValue &v, const Wire &in, glz::context &ctx) {
            if (!drift::json::wire::vectorSlotFromWire(v, in)) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "slot value does not match its type";
            }
        },
        [](const drift::VectorSlotValue &v) { return drift::json::wire::vectorSlotToWire(v); }>;
};

template <>
struct glz::meta<drift::Model3dAnimationRef>
{
    using T = drift::Model3dAnimationRef;
    static constexpr auto value = glz::object("durationUs", &T::durationUs, "name", &T::name);
};

template <>
struct glz::meta<drift::Model3dSource>
{
    using Wire = drift::json::wire::Model3dJson;
    static constexpr auto value = glz::custom<
        [](drift::Model3dSource &m, const Wire &in) { drift::json::wire::model3dFromWire(m, in); },
        [](const drift::Model3dSource &m) { return drift::json::wire::model3dToWire(m); }>;
};

template <>
struct glz::meta<drift::VectorSource>
{
    using T = drift::VectorSource;
    static constexpr auto value = glz::object(
        "durationUs", &T::durationUs,
        "fit", &T::fit,
        "fps", &T::fps,
        "hash", &T::hash,
        "height", &T::height,
        "keyframes",
        glz::custom<[](T &self, drift::json::wire::KeyframeMap &&in) { self.keyframes = std::move(in); },
                    [](const T &self) { return drift::json::wire::savedTracks(self.keyframes); }>,
        "kind", &T::kind,
        "loop", &T::loop,
        "path", &T::path,
        "slots", &T::slotValues,
        "source", &T::source,
        "startOffsetUs", &T::startOffsetUs,
        "title", &T::title,
        "width", &T::width);
};

template <>
struct glz::meta<drift::PdfSource>
{
    using Wire = drift::json::wire::PdfJson;
    static constexpr auto value =
        glz::custom<[](drift::PdfSource &p, const Wire &in) { drift::json::wire::pdfFromWire(p, in); },
                    [](const drift::PdfSource &p) { return drift::json::wire::pdfToWire(p); }>;
};

template <>
struct glz::meta<drift::ProceduralSource>
{
    using T = drift::ProceduralSource;
    static constexpr auto value = glz::object(
        "packageId", &T::packageId,
        "paramKeyframes",
        glz::custom<[](T &self, drift::json::wire::KeyframeMap &&in) { self.paramKeyframes = std::move(in); },
                    [](const T &self) { return drift::json::wire::savedTracks(self.paramKeyframes); }>,
        "parameters", &T::parameters,
        "seed", &T::seed);
};

template <>
struct glz::meta<drift::GuideItem>
{
    using Wire = drift::json::wire::GuideItemJson;
    static constexpr auto value =
        glz::custom<[](drift::GuideItem &item, const Wire &in) { drift::json::wire::guideItemFromWire(item, in); },
                    [](const drift::GuideItem &item) { return drift::json::wire::guideItemToWire(item); }>;
};

template <>
struct glz::meta<drift::GuideSet>
{
    using T = drift::GuideSet;
    static constexpr auto value = glz::object("id", &T::id, "items", &T::items, "name", &T::name);
};

template <>
struct glz::meta<drift::TranscriptSpeaker>
{
    using T = drift::TranscriptSpeaker;
    static constexpr auto value = glz::object("id", &T::id, "label", &T::label);
};

template <>
struct glz::meta<drift::Transcript>
{
    using Wire = drift::json::wire::TranscriptJson;
    static constexpr auto value = glz::custom<
        [](drift::Transcript &t, const Wire &in, glz::context &ctx) {
            if (!drift::json::wire::transcriptFromWire(t, in)) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "transcript columns t, d and x differ in length";
            }
        },
        [](const drift::Transcript &t) { return drift::json::wire::transcriptToWire(t); }>;
};

template <>
struct glz::meta<drift::SourceRange>
{
    using T = drift::SourceRange;
    static constexpr auto value = glz::object(
        "id", &T::id,
        "inUs", &T::inUs,
        "name", DRIFT_JSON_SKIP_IF(T, name, self.name.isEmpty()),
        "note", DRIFT_JSON_SKIP_IF(T, note, self.note.isEmpty()),
        "outUs", &T::outUs,
        "rating",
        glz::custom<[](T &self, int in) { self.rating = qBound(-1, in, 1); },
                    [](const T &self) -> std::optional<int> {
                        if (self.rating == 0)
                            return std::nullopt;
                        return self.rating;
                    }>);
};

template <>
struct glz::meta<drift::SourceMarker>
{
    using T = drift::SourceMarker;
    static constexpr auto value =
        glz::object("id", &T::id, "name", DRIFT_JSON_SKIP_IF(T, name, self.name.isEmpty()), "note",
                    DRIFT_JSON_SKIP_IF(T, note, self.note.isEmpty()), "timeUs", &T::timeUs);
};

namespace drift {

// Slice S5: the flat `scale`/`depth`/`rotX`/`rotY`/`rotZ` pose, and the keyframes on those names,
// that a model from before format 13 carried. They are removed from the object and returned,
// because the v13 migration moves them onto the clip's transform.
Model3dSource::LegacyPose takeModel3dLegacyPoseJson(json::Generic &model);

// Slices S6 and S7 over a model object, and E1 over its keyframes: the pre-v15 key light becomes
// light 1, and a missing `loop` (which read as hold, unlike the struct default) is written out.
// Idempotent on the current shape.
void migrateModel3dJson(json::Generic &model);

// E1 over the keyframes of a vector, PDF or procedural source.
void migrateVectorJson(json::Generic &source);
void migratePdfJson(json::Generic &source);
void migrateProceduralJson(json::Generic &source);

} // namespace drift
