#pragma once

#include "core/base/Expected.h"
#include "core/base/Time.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>

#include <array>

namespace drift {

// One tracked position. `pos` is normalized to the analysed clip's frame (the same space as mask
// coordinates). `userKey` marks a position the user placed by hand: re-tracking starts from it and
// never overwrites it.
struct TrackSample
{
    QPointF pos;
    float confidence = 1.0f;
    bool userKey = false;
};

struct TrackPoint
{
    // Normalized to the clip frame, like `pos`.
    QSizeF patternSize{0.05, 0.05};
    QSizeF searchSize{0.15, 0.15};
    // Keyed by the clip's SOURCE time, so trims and speed changes do not shift the track.
    QMap<TimeUs, TrackSample> samples;
};

struct TrackerTarget
{
    enum class Mode { Mask, FollowClip, Stabilize };
    enum class Via { Clip, Camera };
    QString clipId; // the Mask adjustment clip, the clip made to follow, or for Stabilize the clip whose keys are written
    Mode mode = Mode::Mask;
    // FollowClip only: put the clip's centre on the tracked point instead of keeping the offset it
    // had from it at the reference frame.
    bool centerOnTrack = false;
    // FollowClip only: the clip's own pose at the reference frame when it was added, so applying,
    // switching anchor and removing all start from it rather than from keys a previous apply baked.
    bool hasRest = false;
    QRectF restRect;
    double restRotation = 0;
    // Stabilize only: which clip's keys cancel the track, and the zoom about the locked point.
    Via via = Via::Clip;
    double zoom = 1.0;
    // Stabilize via Camera: the camera clip's eye x, y, z and rotation X, Y, Z at the reference frame.
    QVector<double> restCamera;
};

struct MotionTracker
{
    enum class Kind { Point, Planar };
    enum class Solve { Translate, TranslateRotate, TranslateRotateScale, Perspective };

    QString id;
    QString name;
    Kind kind = Kind::Point;
    Solve solve = Solve::Translate;
    QList<TrackPoint> points;
    // Planar only: the surface outline at referenceUs, normalized.
    QVector<QPointF> planarRegion;
    // Planar only: row-major 3x3 homography mapping the reference frame to each source time.
    QMap<TimeUs, std::array<double, 9>> homographies;
    TimeUs referenceUs = 0;
    double minConfidence = 0.7;
    QList<TrackerTarget> targets;
};

QString motionTrackerKindToString(MotionTracker::Kind kind);
MotionTracker::Kind motionTrackerKindFromString(const QString &kind);
QString motionTrackerSolveToString(MotionTracker::Solve solve);
MotionTracker::Solve motionTrackerSolveFromString(const QString &solve);
QString trackerTargetModeToString(TrackerTarget::Mode mode);
TrackerTarget::Mode trackerTargetModeFromString(const QString &mode);

// Defined in GuideSet.cpp, which holds the Glaze meta for the tracking types until the project
// switch-over gives them their own file.
QJsonObject toJson(const MotionTracker &tracker);
[[nodiscard]] Expected<MotionTracker> motionTrackerFromJson(const QJsonObject &object);

} // namespace drift
