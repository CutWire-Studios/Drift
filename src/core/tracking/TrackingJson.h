#pragma once

// Glaze meta for motion trackers. Include it first in a .cpp that reads or writes them.

#include "core/animation/AnimationJson.h"
#include "core/tracking/MotionTracker.h"

#include <optional>
#include <string>
#include <tuple>
#include <vector>

// Instantiating Glaze for these types costs seconds per translation unit, and the Clip meta in
// ProjectJson.h pulls them into every file that includes it. They are instantiated once, in
// TrackingJson.cpp.
namespace drift::json {
extern template Expected<drift::MotionTracker> read<drift::MotionTracker>(QByteArrayView);
extern template Expected<drift::MotionTracker> readTolerant<drift::MotionTracker>(QByteArrayView);
extern template QByteArray write<drift::MotionTracker>(const drift::MotionTracker &, bool);
extern template QByteArray write<QList<drift::MotionTracker>>(const QList<drift::MotionTracker> &, bool);
} // namespace drift::json

namespace drift::json::wire {

enum class TargetAnchor { Offset, Center };

// The clip's rect and rotation at the reference frame: x, y, w, h, rotation.
using TrackerRestJson = std::tuple<double, double, double, double, double>;

struct TrackerTargetJson
{
    TargetAnchor anchor = TargetAnchor::Offset;
    QString clipId;
    TrackerTarget::Mode mode = TrackerTarget::Mode::Mask;
    std::optional<TrackerRestJson> rest;
    std::optional<std::vector<double>> restCamera;
    std::optional<TrackerTarget::Via> via;
    std::optional<double> zoom;
};

// Written only for a stabilize target, and only what differs from the default.
inline TrackerTargetJson trackerTargetToWire(const TrackerTarget &target)
{
    TrackerTargetJson out;
    out.anchor = target.centerOnTrack ? TargetAnchor::Center : TargetAnchor::Offset;
    out.clipId = target.clipId;
    out.mode = target.mode;
    if (target.hasRest) {
        out.rest = TrackerRestJson{target.restRect.x(), target.restRect.y(), target.restRect.width(),
                                   target.restRect.height(), target.restRotation};
    }
    if (target.mode == TrackerTarget::Mode::Stabilize) {
        if (target.via == TrackerTarget::Via::Camera)
            out.via = target.via;
        if (target.zoom != 1.0)
            out.zoom = target.zoom;
        if (!target.restCamera.isEmpty())
            out.restCamera = std::vector<double>(target.restCamera.begin(), target.restCamera.end());
    }
    return out;
}

inline TrackerTarget trackerTargetFromWire(const TrackerTargetJson &in)
{
    TrackerTarget target;
    target.clipId = in.clipId;
    target.mode = in.mode;
    target.centerOnTrack = in.anchor == TargetAnchor::Center;
    if (in.rest) {
        const auto &[x, y, w, h, rotation] = *in.rest;
        target.hasRest = true;
        target.restRect = QRectF(x, y, w, h);
        target.restRotation = rotation;
    }
    target.via = in.via.value_or(TrackerTarget::Via::Clip);
    target.zoom = in.zoom.value_or(1.0);
    if (in.restCamera)
        target.restCamera = QVector<double>(in.restCamera->begin(), in.restCamera->end());
    return target;
}

// [timeUs, x, y, confidence, userKey 0 or 1]. The confidence is written as the double of the float.
inline std::vector<std::vector<double>> trackSamplesToWire(const QMap<TimeUs, TrackSample> &samples)
{
    std::vector<std::vector<double>> out;
    out.reserve(size_t(samples.size()));
    for (auto it = samples.constBegin(); it != samples.constEnd(); ++it) {
        const TrackSample &sample = it.value();
        out.push_back({double(it.key()), sample.pos.x(), sample.pos.y(), double(sample.confidence),
                       sample.userKey ? 1.0 : 0.0});
    }
    return out;
}

inline bool trackSamplesFromWire(const std::vector<std::vector<double>> &in, QMap<TimeUs, TrackSample> &out)
{
    out.clear();
    for (const std::vector<double> &fields : in) {
        if (fields.size() != 5)
            return false;
        TrackSample sample;
        sample.pos = QPointF(fields[1], fields[2]);
        sample.confidence = static_cast<float>(fields[3]);
        sample.userKey = int(fields[4]) != 0;
        out.insert(static_cast<TimeUs>(fields[0]), sample);
    }
    return true;
}

// [timeUs, then the nine entries of the row-major 3x3 matrix].
inline std::vector<std::vector<double>> homographiesToWire(const QMap<TimeUs, std::array<double, 9>> &homographies)
{
    std::vector<std::vector<double>> out;
    out.reserve(size_t(homographies.size()));
    for (auto it = homographies.constBegin(); it != homographies.constEnd(); ++it) {
        std::vector<double> entry{double(it.key())};
        entry.insert(entry.end(), it.value().begin(), it.value().end());
        out.push_back(std::move(entry));
    }
    return out;
}

inline bool homographiesFromWire(const std::vector<std::vector<double>> &in, QMap<TimeUs, std::array<double, 9>> &out)
{
    out.clear();
    for (const std::vector<double> &entry : in) {
        if (entry.size() != 10)
            return false;
        std::array<double, 9> matrix{};
        std::copy(entry.begin() + 1, entry.end(), matrix.begin());
        out.insert(static_cast<TimeUs>(entry[0]), matrix);
    }
    return true;
}

} // namespace drift::json::wire

template <>
struct glz::meta<drift::MotionTracker::Kind>
{
    using enum drift::MotionTracker::Kind;
    static constexpr auto value = glz::enumerate("point", Point, "planar", Planar);
};

template <>
struct glz::meta<drift::MotionTracker::Solve>
{
    using enum drift::MotionTracker::Solve;
    static constexpr auto value = glz::enumerate("translate", Translate, "translateRotate", TranslateRotate,
                                                 "translateRotateScale", TranslateRotateScale, "perspective", Perspective);
};

template <>
struct glz::meta<drift::TrackerTarget::Mode>
{
    using enum drift::TrackerTarget::Mode;
    static constexpr auto value = glz::enumerate("mask", Mask, "followClip", FollowClip, "stabilize", Stabilize);
};

template <>
struct glz::meta<drift::TrackerTarget::Via>
{
    using enum drift::TrackerTarget::Via;
    static constexpr auto value = glz::enumerate("clip", Clip, "camera", Camera);
};

template <>
struct glz::meta<drift::json::wire::TargetAnchor>
{
    using enum drift::json::wire::TargetAnchor;
    static constexpr auto value = glz::enumerate("offset", Offset, "center", Center);
};

template <>
struct glz::meta<drift::json::wire::TrackerTargetJson>
{
    using T = drift::json::wire::TrackerTargetJson;
    static constexpr auto value = glz::object("anchor", &T::anchor, "clipId", &T::clipId, "mode", &T::mode, "rest",
                                              &T::rest, "restCamera", &T::restCamera, "via", &T::via, "zoom", &T::zoom);
};

template <>
struct glz::meta<drift::TrackerTarget>
{
    using Wire = drift::json::wire::TrackerTargetJson;
    static constexpr auto value =
        glz::custom<[](drift::TrackerTarget &target, const Wire &in) { target = drift::json::wire::trackerTargetFromWire(in); },
                    [](const drift::TrackerTarget &target) { return drift::json::wire::trackerTargetToWire(target); }>;
};

template <>
struct glz::meta<drift::TrackPoint>
{
    using T = drift::TrackPoint;
    static constexpr auto value = glz::object(
        "pattern", &T::patternSize,
        "samples",
        glz::custom<[](T &self, const std::vector<std::vector<double>> &in, glz::context &ctx) {
                        if (!drift::json::wire::trackSamplesFromWire(in, self.samples)) {
                            ctx.error = glz::error_code::constraint_violated;
                            ctx.custom_error_message = "expected a sample as [timeUs, x, y, confidence, userKey]";
                        }
                    },
                    [](const T &self) { return drift::json::wire::trackSamplesToWire(self.samples); }>,
        "search", &T::searchSize);
};

template <>
struct glz::meta<drift::MotionTracker>
{
    using T = drift::MotionTracker;
    static constexpr auto value = glz::object(
        "homographies",
        glz::custom<[](T &self, const std::vector<std::vector<double>> &in, glz::context &ctx) {
                        if (!drift::json::wire::homographiesFromWire(in, self.homographies)) {
                            ctx.error = glz::error_code::constraint_violated;
                            ctx.custom_error_message = "expected a homography as [timeUs, then 9 numbers]";
                        }
                    },
                    [](const T &self) { return drift::json::wire::homographiesToWire(self.homographies); }>,
        "id", &T::id,
        "kind", &T::kind,
        "minConfidence", &T::minConfidence,
        "name", &T::name,
        "points", &T::points,
        "referenceUs", &T::referenceUs,
        "region", &T::planarRegion,
        "solve", &T::solve,
        "targets", &T::targets);
};
