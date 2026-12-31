#pragma once

// Glaze meta for the project core types: clips, tracks, transitions, assets, cues and the small
// project-level records. Include it first in a .cpp that reads or writes them.
//
#include "core/effects/EffectJson.h"
#include "core/project/sources/SourcesJson.h"
#include "core/tracking/TrackingJson.h"
#include "core/project/BinFolder.h"
#include "core/project/Project.h"
#include "core/project/RhythmJson.h"
#include "core/project/SubtitleCue.h"
#include "core/project/Track.h"
#include "core/project/Transition.h"
#include "core/project/clip/Clip.h"
#include "core/project/media/MediaAsset.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

// Instantiating Glaze for these types costs seconds per translation unit. They are instantiated
// once, in Clip.cpp and Track.cpp.
namespace drift::json {
extern template Expected<drift::Clip> read<drift::Clip>(QByteArrayView);
extern template QByteArray write<drift::Clip>(const drift::Clip &, bool);
extern template Expected<drift::Track> read<drift::Track>(QByteArrayView);
extern template QByteArray write<drift::Track>(const drift::Track &, bool);
} // namespace drift::json

namespace drift {

// One asset as it is saved: the asset and, when the project keeps one, its transcript nested in it.
struct AssetExtras
{
    std::optional<json::Generic> transcript;
};

struct AssetEntry
{
    MediaAsset asset;
    AssetExtras extras;
};

} // namespace drift

template <>
struct glz::meta<drift::ClipType>
{
    using enum drift::ClipType;
    static constexpr auto value =
        glz::enumerate("video", Video, "audio", Audio, "image", Image, "text", Text, "subtitle", Subtitle, "shape", Shape,
                       "adjustment", Adjustment, "vector", Vector, "model3d", Model3d, "pdf", Pdf, "composite",
                       Composite, "procedural", Procedural, "generator", Generator);
};

template <>
struct glz::meta<drift::AdjustmentKind>
{
    using enum drift::AdjustmentKind;
    static constexpr auto value = glz::enumerate("videoEffects", VideoEffects, "audioEffects", AudioEffects, "mask", Mask,
                                                 "transform", Transform, "camera", Camera, "light", Light, "environment", Environment);
};

template <>
struct glz::meta<drift::SceneLighting>
{
    using enum drift::SceneLighting;
    static constexpr auto value = glz::enumerate("off", Off, "add", Add, "replace", Replace);
};

template <>
struct glz::meta<drift::SceneToneMap>
{
    using enum drift::SceneToneMap;
    static constexpr auto value = glz::enumerate("none", None, "aces", Aces, "agx", Agx);
};

template <>
struct glz::meta<drift::StabilizeMode>
{
    using enum drift::StabilizeMode;
    static constexpr auto value = glz::enumerate("bake", Bake, "keyframes", Keyframes);
};

template <>
struct glz::meta<drift::BlendMode>
{
    using enum drift::BlendMode;
    static constexpr auto value = glz::enumerate(
        "normal", Normal, "multiply", Multiply, "screen", Screen, "overlay", Overlay, "add", Add, "darken", Darken,
        "lighten", Lighten, "colorBurn", ColorBurn, "linearBurn", LinearBurn, "darkerColor", DarkerColor,
        "colorDodge", ColorDodge, "lighterColor", LighterColor, "softLight", SoftLight, "hardLight", HardLight,
        "vividLight", VividLight, "linearLight", LinearLight, "pinLight", PinLight, "hardMix", HardMix,
        "difference", Difference, "exclusion", Exclusion, "subtract", Subtract, "divide", Divide, "hue", Hue,
        "saturation", Saturation, "color", Color, "luminosity", Luminosity);
};

template <>
struct glz::meta<drift::TrackType>
{
    using enum drift::TrackType;
    static constexpr auto value = glz::enumerate("video", Video, "audio", Audio, "text", Text, "subtitle", Subtitle,
                                                 "shape", Shape, "adjustment", Adjustment);
};

template <>
struct glz::meta<drift::AdjustmentScope>
{
    using enum drift::AdjustmentScope;
    static constexpr auto value =
        glz::enumerate("allBelow", AllBelow, "parentTrack", ParentTrack, "range", Range, "camera", Camera,
                       "light", Light);
};

// A number in files before v48; drift::migrateTrackJson rewrites it.
template <>
struct glz::meta<drift::Track::ClipDisplay>
{
    using enum drift::Track::ClipDisplay;
    static constexpr auto value = glz::enumerate("video", Video, "both", Both, "waveform", Waveform);
};

template <>
struct glz::meta<drift::MediaKind>
{
    using enum drift::MediaKind;
    static constexpr auto value = glz::enumerate("video", Video, "audio", Audio, "image", Image, "vector", Vector,
                                                 "model3d", Model3d, "pdf", Pdf, "composite", Composite, "other", Other);
};

template <>
struct glz::meta<drift::BackgroundKind>
{
    using enum drift::BackgroundKind;
    static constexpr auto value = glz::enumerate("color", Color, "blur", Blur, "transparent", Transparent);
};

template <>
struct glz::meta<drift::BinFolder>
{
    using T = drift::BinFolder;
    static constexpr auto value = glz::object("id", &T::id, "name", &T::name, "parentId", &T::parentId);
};

template <>
struct glz::meta<drift::Bookmark>
{
    using T = drift::Bookmark;
    static constexpr auto value = glz::object(
        // Written only when set, so a project with no coloured flags is byte-for-byte what an
        // older build wrote and keeps opening in one.
        "color",
        glz::custom<[](T &self, const std::string &in) {
                        const QString name = QString::fromStdString(in);
                        if (!name.isEmpty() && QColor::isValidColorName(name))
                            self.color = QColor(name);
                    },
                    [](const T &self) -> std::optional<std::string> {
                        if (!self.color.isValid())
                            return std::nullopt;
                        return self.color.name().toStdString();
                    }>,
        "label", &T::label,
        "timeUs", &T::timeUs);
};

template <>
struct glz::meta<drift::Background>
{
    using T = drift::Background;
    static constexpr auto value = glz::object(
        // Version 47 added blur scale; absent means 100%. Kept off the file at 100% so existing
        // bakes keep their serialized background.
        "blurScalePercent", DRIFT_JSON_SKIP_IF(T, blurScalePercent, self.blurScalePercent == drift::Background::minBlurScalePercent),
        "blurStrength", &T::blurStrength,
        "color", &T::color,
        "kind", &T::kind);
};

template <>
struct glz::meta<drift::WordStyleOverride>
{
    using T = drift::WordStyleOverride;
    static constexpr auto value = glz::object(
        "bold", DRIFT_JSON_SKIP_IF(T, bold, !self.bold),
        "color", &T::color,
        "italic", DRIFT_JSON_SKIP_IF(T, italic, !self.italic),
        "scale", &T::scale);
};

template <>
struct glz::meta<drift::CueWord>
{
    using T = drift::CueWord;
    static constexpr auto value = glz::object(
        "confidence",
        glz::custom<[](T &self, const double &in) { self.confidence = static_cast<float>(in); },
                    [](const T &self) -> std::optional<double> {
                        if (self.confidence < 0.f)
                            return std::nullopt;
                        return std::round(self.confidence * 1000.0) / 1000.0;
                    }>,
        "emoji", DRIFT_JSON_SKIP_IF(T, emoji, self.emoji.isEmpty()),
        "endUs", &T::endUs,
        "hidden", DRIFT_JSON_SKIP_IF(T, hidden, !self.hidden),
        "locked", DRIFT_JSON_SKIP_IF(T, locked, !self.locked),
        "role", DRIFT_JSON_SKIP_IF(T, role, self.role < 0),
        "startUs", &T::startUs,
        "style",
        glz::custom<[](T &self, const drift::WordStyleOverride &in) { self.style = in; },
                    [](const T &self) -> std::optional<drift::WordStyleOverride> {
                        if (!self.style || self.style->isDefault())
                            return std::nullopt;
                        return self.style;
                    }>,
        "text", &T::text);
};

template <>
struct glz::meta<drift::SubtitleCue>
{
    using T = drift::SubtitleCue;
    static constexpr auto value = glz::object(
        "endUs", &T::endUs,
        "source", DRIFT_JSON_SKIP_IF(T, source, self.source.isEmpty()),
        "startUs", &T::startUs,
        "styleId", DRIFT_JSON_SKIP_IF(T, styleId, self.styleId.isEmpty()),
        "styleOverride",
        glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readJsonObject(self.styleOverride, in, ctx);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.styleOverride.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.styleOverride);
                    }>,
        "text", &T::text,
        "words", DRIFT_JSON_SKIP_IF(T, words, self.words.isEmpty()));
};

template <>
struct glz::meta<drift::Transition>
{
    using T = drift::Transition;
    static constexpr auto value = glz::object(
        "durationUs", &T::durationUs,
        // Written only when set, so a project with no eased transition round-trips byte-identically
        // to what older builds produced.
        "easingCurve", DRIFT_JSON_SKIP_IF(T, easingCurve, self.easingCurve == drift::FadeCurve::Linear),
        "easingShape",
        DRIFT_JSON_SKIP_IF(T, easingShape,
                           !((self.easingCurve == drift::FadeCurve::Custom && !self.easingShape.isEmpty())
                             || self.easingCurve == drift::FadeCurve::Bezier)),
        "fromClipId", &T::fromClipId,
        "id", &T::id,
        // The transition package id. The pre-shader enum serialized the same strings, and an empty
        // one keeps the default.
        "kind",
        glz::custom<[](T &self, const QString &in) {
                        if (!in.isEmpty())
                            self.kindId = in;
                    },
                    [](const T &self) { return self.kindId; }>,
        "parameters", &T::parameters,
        "toClipId", &T::toClipId);
};

template <>
struct glz::meta<drift::Track>
{
    using T = drift::Track;
    static constexpr auto value = glz::object(
        "adjustmentScope", &T::adjustmentScope,
        "clipDisplay", &T::clipDisplay,
        "clips", &T::clips,
        "excludeFromExport", DRIFT_JSON_SKIP_IF(T, excludeFromExport, !self.excludeFromExport),
        "generatedBy", DRIFT_JSON_SKIP_IF(T, generatedBy, self.generatedBy.isEmpty()),
        "heightScale", &T::heightScale,
        "hidden", &T::hidden,
        "id", &T::id,
        "lanesCollapsed", &T::lanesCollapsed,
        "locked", &T::locked,
        "muted", &T::muted,
        "name", &T::name,
        "number", DRIFT_JSON_SKIP_IF(T, number, self.number <= 0),
        "pan", &T::pan,
        "parentTrackId", &T::parentTrackId,
        "showChannelWaveforms", &T::showChannelWaveforms,
        "solo", &T::solo,
        "spanEndTrackId", DRIFT_JSON_SKIP_IF(T, spanEndTrackId, !self.isTransformLayer()),
        "transitions", &T::transitions,
        "type", &T::type,
        "volume", &T::volume);
};

template <>
struct glz::meta<drift::Sequence>
{
    using T = drift::Sequence;
    static constexpr auto value = glz::object(
        "id", &T::id,
        "tracks",
        glz::custom<[](T &self, std::vector<drift::Track> &&in) { self.tracks = QList<drift::Track>(in.begin(), in.end()); },
                    [](const T &self) { return std::vector<drift::Track>(self.tracks.begin(), self.tracks.end()); }>);
};

// Format 31 replaced the top-left layout rect with a frame placed by its anchor, so the legacy
// layout keys, the shared fade keys and the like are rewritten by drift::migrateClipJson first.
template <>
struct glz::meta<drift::MotionBlurQuality>
{
    using enum drift::MotionBlurQuality;
    static constexpr auto value = glz::enumerate("auto", Auto, "low", Low, "high", High);
};

template <>
struct glz::meta<drift::ClipMotionBlur>
{
    using T = drift::ClipMotionBlur;
    // Key order matches the v48 writer: enabled, shutterAngle, quality. A hand-written angle past
    // 360 is clamped; the enum itself stays strict.
    static constexpr auto value = glz::object(
        "enabled", &T::enabled, "shutterAngle",
        glz::custom<[](T &self, double in) { self.shutterAngle = std::clamp(in, 0.0, 360.0); },
                    [](const T &self) { return self.shutterAngle; }>,
        "quality", &T::quality);
};

template <>
struct glz::meta<drift::SpatialOutput>
{
    using enum drift::SpatialOutput;
    static constexpr auto value = glz::enumerate("headphones", Binaural, "speakers", Speakers);
};

template <>
struct glz::meta<drift::SpatialRoomPreset>
{
    using enum drift::SpatialRoomPreset;
    static constexpr auto value = glz::enumerate("none", None, "smallRoom", SmallRoom, "livingRoom", LivingRoom, "studio",
                                                 Studio, "hall", Hall, "cathedral", Cathedral, "outdoors", Outdoors);
};

template <>
struct glz::meta<drift::SpatialAudioSettings>
{
    using T = drift::SpatialAudioSettings;
    static constexpr auto value = glz::object("ears", &T::ears, "output", &T::output, "room", &T::room);
};

template <>
struct glz::meta<drift::SpatialOrbitMotion>
{
    using T = drift::SpatialOrbitMotion;
    static constexpr auto value = glz::object("clockwise", &T::clockwise, "enabled", &T::enabled, "phaseDegrees",
                                              &T::phaseDegrees, "secondsPerTurn", &T::secondsPerTurn);
};

template <>
struct glz::meta<drift::ClipSpatial>
{
    using T = drift::ClipSpatial;
    static constexpr auto value = glz::object(
        "enabled", &T::enabled,
        "orbit", DRIFT_JSON_SKIP_IF(T, orbit, self.orbit == drift::SpatialOrbitMotion{}),
        "roomSend", DRIFT_JSON_SKIP_IF(T, roomSend, self.roomSend.isEmpty()),
        "width", DRIFT_JSON_SKIP_IF(T, width, self.width.isEmpty()),
        "x", DRIFT_JSON_SKIP_IF(T, x, self.x.isEmpty()),
        "y", DRIFT_JSON_SKIP_IF(T, y, self.y.isEmpty()),
        "z", DRIFT_JSON_SKIP_IF(T, z, self.z.isEmpty()));
};

template <>
struct glz::meta<drift::Clip>
{
    using T = drift::Clip;
    static constexpr auto value = glz::object(
        "adjustmentKind", &T::adjustmentKind,
        "aimAtTarget", DRIFT_JSON_SKIP_IF(T, aimAtTarget, !self.aimAtTarget),
        "anchorX", DRIFT_JSON_SKIP_IF(T, anchorX, self.anchorX.isEmpty()),
        "anchorY", DRIFT_JSON_SKIP_IF(T, anchorY, self.anchorY.isEmpty()),
        "anchorZ", DRIFT_JSON_SKIP_IF(T, anchorZ, self.anchorZ.isEmpty()),
        "animIn", &T::animIn,
        "animOut", &T::animOut,
        "assetId", &T::assetId,
        "audioEffects", &T::audioEffects,
        "audioEffectsBypassed", DRIFT_JSON_SKIP_IF(T, audioEffectsBypassed, !self.audioEffectsBypassed),
        "audioEffectsRing", DRIFT_JSON_SKIP_IF(T, audioEffectsRing, self.audioEffectsRing),
        "audioFadeInUs", DRIFT_JSON_SKIP_IF(T, audioFadeInUs, self.audioFadeInUs <= 0),
        "audioFadeOutUs", DRIFT_JSON_SKIP_IF(T, audioFadeOutUs, self.audioFadeOutUs <= 0),
        "audioStreamIndex", &T::audioStreamIndex,
        "blendMode", &T::blendMode,
        "castShadow", DRIFT_JSON_SKIP_IF(T, castShadow, self.castShadow),
        "depthOcclude", DRIFT_JSON_SKIP_IF(T, depthOcclude, !self.depthOcclude),
        "depthPath", &T::depthPath,
        "effects", &T::effects,
        "emoji", &T::emoji,
        "enabled", DRIFT_JSON_SKIP_IF(T, enabled, self.enabled),
        "faceTrackPath", &T::faceTrackPath,
        "faceTrackSrcOffsetUs", &T::faceTrackSrcOffsetUs,
        "fadeInCurve", &T::fadeInCurve,
        "fadeInShape", &T::fadeInShape,
        "fadeInUs", &T::fadeInUs,
        "fadeOutCurve", &T::fadeOutCurve,
        "fadeOutShape", &T::fadeOutShape,
        "fadeOutUs", &T::fadeOutUs,
        "filmstripPath", &T::filmstripPath,
        "flipH", &T::flipH,
        "flipV", &T::flipV,
        "frameH", DRIFT_JSON_SKIP_IF(T, frameH, self.frameH <= 0.0),
        "frameW", DRIFT_JSON_SKIP_IF(T, frameW, self.frameW <= 0.0),
        "generatedBy", DRIFT_JSON_SKIP_IF(T, generatedBy, self.generatedBy.isEmpty()),
        "hiddenInLane", DRIFT_JSON_SKIP_IF(T, hiddenInLane, !self.hiddenInLane),
        "id", &T::id,
        "ignoreCamera", DRIFT_JSON_SKIP_IF(T, ignoreCamera, !self.ignoreCamera),
        "label", DRIFT_JSON_SKIP_IF(T, label, self.label.isEmpty()),
        "layer3d", DRIFT_JSON_SKIP_IF(T, layer3d, !self.layer3d),
        "lens", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.lens, in, ctx, "unreadable camera lens", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.adjustmentKind != drift::AdjustmentKind::Camera || self.lens == drift::CameraLens{})
                            return std::nullopt;
                        return drift::json::toGeneric(self.lens);
                    }>,
        "light", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.light, in, ctx, "unreadable light", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.adjustmentKind != drift::AdjustmentKind::Light
                            && self.adjustmentKind != drift::AdjustmentKind::Environment)
                            return std::nullopt;
                        return drift::json::toGeneric(self.light);
                    }>,
        "linkId", &T::linkId,
        "linkLoose", &T::linkLoose,
        "linkedClipId", &T::linkedClipId,
        "loop", &T::loop,
        "loopOffsetUs", &T::loopOffsetUs,
        "mask", &T::mask,
        "motionBlur", DRIFT_JSON_SKIP_IF(T, motionBlur, self.motionBlur == drift::ClipMotionBlur{}),
        "model3d", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.model3d, in, ctx, "unreadable 3D model", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.type != drift::ClipType::Model3d)
                            return std::nullopt;
                        return drift::json::toGeneric(self.model3d);
                    }>,
        "motionTrackers", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNestedList(self.motionTrackers, in, ctx, "unreadable motion tracker");
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.motionTrackers.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.motionTrackers);
                    }>,
        "name", &T::name,
        "opacity", &T::opacity,
        "pan", &T::pan,
        "path", &T::path,
        "pdf", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.pdf, in, ctx, "unreadable PDF source", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.type != drift::ClipType::Pdf)
                            return std::nullopt;
                        return drift::json::toGeneric(self.pdf);
                    }>,
        "perspective", DRIFT_JSON_SKIP_IF(T, perspective, self.perspective.isEmpty()),
        "positionX", &T::positionX,
        "positionY", &T::positionY,
        "preservePitch", DRIFT_JSON_SKIP_IF(T, preservePitch, self.preservePitch),
        "procedural", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.procedural, in, ctx, "unreadable procedural source", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.type != drift::ClipType::Procedural && self.type != drift::ClipType::Generator)
                            return std::nullopt;
                        return drift::json::toGeneric(self.procedural);
                    }>,
        "reverse", &T::reverse,
        "rotation", &T::rotation,
        "rotationCorrection", &T::rotationCorrection,
        "rotationX", DRIFT_JSON_SKIP_IF(T, rotationX, self.rotationX.isEmpty()),
        "rotationY", DRIFT_JSON_SKIP_IF(T, rotationY, self.rotationY.isEmpty()),
        "scaleX", &T::scaleX,
        "scaleY", &T::scaleY,
        "sceneExposure",
        glz::custom<[](T &self, double in) { self.sceneExposure = std::clamp(in, 0.0, drift::kMaxSceneExposure); },
                    [](const T &self) -> std::optional<double> {
                        if (self.sceneExposure == 1.0)
                            return std::nullopt;
                        return self.sceneExposure;
                    }>,
        "sceneLighting", DRIFT_JSON_SKIP_IF(T, sceneLighting, self.sceneLighting == drift::SceneLighting::Off),
        "sceneToneMap", DRIFT_JSON_SKIP_IF(T, sceneToneMap, self.sceneToneMap == drift::SceneToneMap::None),
        "sequenceId", DRIFT_JSON_SKIP_IF(T, sequenceId, self.sequenceId.isEmpty()),
        "shapeStyle", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.shapeStyle, in, ctx, "unreadable shape style", false);
                    },
                    [](const T &self) { return drift::json::toGeneric(self.shapeStyle); }>,
        "sourceFrame", glz::custom<[](T &self, const QRectF &in) {
                        self.sourceFrame = drift::normalizedSourceFrame(in.x(), in.y(), in.width(), in.height());
                    },
                    [](const T &self) -> std::optional<QRectF> {
                        if (self.sourceFrame == QRectF(0, 0, 1, 1))
                            return std::nullopt;
                        return self.sourceFrame;
                    }>,
        "sourceFrameAngle", glz::custom<[](T &self, const double &in) { self.sourceFrameAngle = drift::normalizedSourceAngle(in); },
                    [](const T &self) -> std::optional<double> {
                        if (self.sourceFrameAngle == 0.0)
                            return std::nullopt;
                        return self.sourceFrameAngle;
                    }>,
        "sourceVideoClipId", &T::sourceVideoClipId,
        "spatial", DRIFT_JSON_SKIP_IF(T, spatial, self.spatial == drift::ClipSpatial{}),
        "speed", &T::speed,
        "speedCurve", &T::speedCurve,
        "srcInUs", &T::srcIn,
        "srcOutUs", &T::srcOut,
        "stabilizeAppliedMode", &T::stabilizeAppliedMode,
        "stabilizeAppliedSmoothing", &T::stabilizeAppliedSmoothing,
        "stabilizeAppliedTripod", &T::stabilizeAppliedTripod,
        "stabilizeHasRestPose", &T::stabilizeHasRestPose,
        "stabilizeMode", &T::stabilizeMode,
        "stabilizeRestH", &T::stabilizeRestH,
        "stabilizeRestRot", &T::stabilizeRestRot,
        "stabilizeRestW", &T::stabilizeRestW,
        "stabilizeRestX", &T::stabilizeRestX,
        "stabilizeRestY", &T::stabilizeRestY,
        "stabilizeSmoothing", &T::stabilizeSmoothing,
        "stabilizeTripod", &T::stabilizeTripod,
        "subtitleCues", &T::subtitleCues,
        "suppressEmbeddedAudio", &T::suppressEmbeddedAudio,
        "textContent", &T::textContent,
        "textLayoutMode", glz::custom<[](T &self, const QString &mode) {
            self.textLayoutMode = drift::textLayoutModeFromString(mode);
        }, [](const T &self) -> std::optional<QString> {
            if (self.textLayoutMode == drift::TextLayoutMode::FixedBox)
                return std::nullopt;
            return drift::textLayoutModeToString(self.textLayoutMode);
        }>,
        "textPaddingInsideBounds", DRIFT_JSON_SKIP_IF(T, textPaddingInsideBounds, !self.textPaddingInsideBounds),
        "textScript", DRIFT_JSON_SKIP_IF(T, textScript, self.textScript.isEmpty()),
        // Unknown keys stay allowed: presets, the UI and MCP still send fields this build does not
        // know. A wrong type fails the clip.
        "textStyle", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.textStyle, in, ctx, "unreadable text style", true);
                    },
                    [](const T &self) { return drift::json::toGeneric(self.textStyle); }>,
        "textWordRoles", glz::custom<[](T &self, const std::map<std::string, int> &in) {
                        self.textWordRoles.clear();
                        for (const auto &[word, role] : in)
                            self.textWordRoles.insert(QString::fromStdString(word).toInt(), role);
                    },
                    [](const T &self) -> std::optional<std::map<std::string, int>> {
                        if (self.textWordRoles.isEmpty())
                            return std::nullopt;
                        std::map<std::string, int> out;
                        for (auto it = self.textWordRoles.constBegin(); it != self.textWordRoles.constEnd(); ++it)
                            out.emplace(QString::number(it.key()).toStdString(), it.value());
                        return out;
                    }>,
        "thumbnailPath", &T::thumbnailPath,
        "timelineDurationUs", &T::timelineDuration,
        "timelineStartUs", &T::timelineStart,
        "type", &T::type,
        // Placeholder clips only. The save parts write its content instead of it (PartDocument.cpp).
        "unsupported", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readJsonObject(self.unsupported, in, ctx);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.unsupported.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.unsupported);
                    }>,
        "vector", glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNested(self.vector, in, ctx, "unreadable vector source", false);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.type != drift::ClipType::Vector)
                            return std::nullopt;
                        return drift::json::toGeneric(self.vector);
                    }>,
        "volume", &T::volume,
        "z", DRIFT_JSON_SKIP_IF(T, positionZ, self.positionZ.isEmpty()));
};

template <>
struct glz::meta<drift::MediaAsset>
{
    using T = drift::MediaAsset;
    static constexpr auto value = glz::object(
        "channels", &T::channels,
        "codecName", &T::codecName,
        "duration", &T::durationLabel,
        "durationUs", &T::durationUs,
        // Only when set, so a desktop project's JSON is byte-for-byte what it was before the key
        // existed. Older builds ignore the key; a project without it simply reads back empty.
        "editFriendly", DRIFT_JSON_SKIP_IF(T, editFriendly, !self.editFriendly),
        "filmstripPath", &T::filmstripPath,
        "folderId", DRIFT_JSON_SKIP_IF(T, folderId, self.folderId.isEmpty()),
        "fps", &T::fps,
        "generatedBy", DRIFT_JSON_SKIP_IF(T, generatedBy, self.generatedBy.isEmpty()),
        "generator",
        glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readJsonObject(self.generator, in, ctx);
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.generator.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.generator);
                    }>,
        "hasAudio",
        glz::custom<[](T &self, const bool &in) {
                        self.hasAudioKnown = true;
                        self.hasAudio = in;
                    },
                    [](const T &self) -> std::optional<bool> {
                        if (!self.hasAudioKnown)
                            return std::nullopt;
                        return self.hasAudio;
                    }>,
        "height", &T::height,
        "id", &T::id,
        "kind", &T::kind,
        "markers",
        glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNestedList(self.markers, in, ctx, "unreadable source marker");
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.markers.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.markers);
                    }>,
        "maskRole", DRIFT_JSON_SKIP_IF(T, maskRole, self.maskRole.isEmpty()),
        "name", &T::name,
        "path", &T::path,
        "ranges",
        glz::custom<[](T &self, const drift::json::Generic &in, glz::context &ctx) {
                        drift::json::readNestedList(self.ranges, in, ctx, "unreadable source range");
                    },
                    [](const T &self) -> std::optional<drift::json::Generic> {
                        if (self.ranges.isEmpty())
                            return std::nullopt;
                        return drift::json::toGeneric(self.ranges);
                    }>,
        "rating",
        glz::custom<[](T &self, const int &in) { self.rating = qBound(-1, in, 1); },
                    [](const T &self) -> std::optional<int> {
                        if (self.rating == 0)
                            return std::nullopt;
                        return self.rating;
                    }>,
        "rotationDegrees", &T::rotationDegrees,
        "rotationOverride", &T::rotationOverride,
        "sampleRate", &T::sampleRate,
        "sequenceId", DRIFT_JSON_SKIP_IF(T, sequenceId, self.sequenceId.isEmpty()),
        "sourceFrame",
        glz::custom<[](T &self, const QRectF &in) {
                        self.sourceFrame = drift::normalizedSourceFrame(in.x(), in.y(), in.width(), in.height());
                    },
                    [](const T &self) -> std::optional<QRectF> {
                        if (self.sourceFrame == QRectF(0, 0, 1, 1))
                            return std::nullopt;
                        return self.sourceFrame;
                    }>,
        // Only when known, like the keys above: an older project round-trips unchanged.
        "sourceModifiedMs", DRIFT_JSON_SKIP_IF(T, sourceModifiedMs, !drift::sourceFingerprintKnown(self)),
        "sourceSize", DRIFT_JSON_SKIP_IF(T, sourceSize, !drift::sourceFingerprintKnown(self)),
        "sourceUri", DRIFT_JSON_SKIP_IF(T, sourceUri, self.sourceUri.isEmpty()),
        "thumbnailPath", &T::thumbnailPath,
        "trimInUs", &T::trimInUs,
        "trimOutUs", &T::trimOutUs,
        "variableFrameRate",
        glz::custom<[](T &self, const bool &in) {
                        self.frameRateKnown = true;
                        self.variableFrameRate = in;
                    },
                    [](const T &self) -> std::optional<bool> {
                        if (!self.frameRateKnown)
                            return std::nullopt;
                        return self.variableFrameRate;
                    }>,
        "width", &T::width);
};

template <>
struct glz::meta<drift::SavedAsset>
{
    static constexpr auto value = glz::custom<
        [](drift::SavedAsset &self, drift::AssetEntry &&in, glz::context &ctx) {
            self.asset = std::move(in.asset);
            if (!in.extras.transcript)
                return;
            auto transcript = drift::json::readGeneric<drift::Transcript>(*in.extras.transcript);
            if (!transcript) {
                drift::json::rejectRead(ctx, "unreadable transcript", transcript.error());
                return;
            }
            self.transcript = std::make_shared<const drift::Transcript>(std::move(*transcript));
        },
        [](const drift::SavedAsset &self) {
            drift::AssetEntry entry{self.asset, {}};
            if (self.transcript)
                entry.extras.transcript = drift::json::toGeneric(*self.transcript);
            return entry;
        }>;
};

template <>
struct glz::meta<drift::SourceRhythm>
{
    using Wire = drift::json::wire::SourceRhythmJson;
    static constexpr auto value = glz::custom<
        [](drift::SourceRhythm &self, const Wire &in, glz::context &ctx) {
            if (!drift::json::wire::rhythmFromWire(self, in)) {
                ctx.error = glz::error_code::constraint_violated;
                ctx.custom_error_message = "rhythm columns differ in length";
            }
        },
        [](const drift::SourceRhythm &self) { return drift::json::wire::rhythmToWire(self); }>;
};

template <>
struct glz::meta<drift::ProjectDoc>
{
    using T = drift::ProjectDoc;
    static constexpr auto value = glz::object(
        "assets", &T::assets,
        "author", &T::author,
        "background", &T::background,
        "beatSourceClipId", DRIFT_JSON_SKIP_IF(T, beatSourceClipId, self.beatSourceClipId.isEmpty()),
        "binFolders", &T::binFolders,
        "bookmarks", &T::bookmarks,
        "createdAt", &T::createdAt,
        "description", &T::description,
        "fps", &T::fps,
        "height", &T::height,
        "id", &T::id,
        "modifiedAt", &T::modifiedAt,
        "openSequenceTabs", DRIFT_JSON_SKIP_IF(T, openSequenceTabs, self.openSequenceTabs.isEmpty()),
        "projectName", &T::projectName,
        "rhythm", DRIFT_JSON_SKIP_IF(T, rhythm, self.rhythm.isEmpty()),
        "sampleRate", &T::sampleRate,
        "sequences", DRIFT_JSON_SKIP_IF(T, sequences, self.sequences.isEmpty()),
        "spatialAudio", DRIFT_JSON_SKIP_IF(T, spatialAudio, self.spatialAudio == drift::SpatialAudioSettings{}),
        "teleprompterScript", DRIFT_JSON_SKIP_IF(T, teleprompterScript, self.teleprompterScript.isEmpty()),
        "tracks", &T::tracks,
        "width", &T::width,
        "workAreaInUs", &T::workAreaInUs,
        "workAreaOutUs", &T::workAreaOutUs);
};

template <>
struct glz::meta<drift::AssetExtras>
{
    using T = drift::AssetExtras;
    static constexpr auto value = glz::object("transcript", &T::transcript);
};

template <>
struct glz::meta<drift::AssetEntry>
{
    using T = drift::AssetEntry;
    static constexpr auto value =
        glz::merge<decltype(&T::asset), decltype(&T::extras)>{{{{&T::asset}, {&T::extras}}}};
};

namespace drift {

// R8 (v1): a v1 clip becomes a v48 clip. `assetOrder` is the v1 asset ids in file order, which
// `assetIndex` pointed into.
void migrateClipV1Json(json::Generic &clip, const QList<QString> &assetOrder);

// C1-C11 and E1 over every track the clip holds, plus the nested mask, effects and animations.
// `version` is the document's, `canvasW` x `canvasH` the project canvas the pre-v31 fractional
// layout was relative to. Mints a missing `id`. `stabilizePath` is not a v48 key: it is removed
// and, when `legacyStabilizePath` is given, returned there for StabilizeController::migrateLegacyClips.
void migrateClipJson(json::Generic &clip, int version, int canvasW, int canvasH, QString *legacyStabilizePath = nullptr);

// Fixes what the strict read cannot express: a depth occlusion without a 3D pose is dropped.
void normalizeClipAfterRead(Clip &clip);

// R6, R9, R12.
void migrateAssetJson(json::Generic &asset, int version);

// R10, R11.
void migrateTrackJson(json::Generic &track);

// R7.
void migrateBookmarkJson(json::Generic &bookmark, int version);

// A transition without an eased shape read as the default diagonal; the key is made explicit.
void migrateTransitionJson(json::Generic &transition);

} // namespace drift
