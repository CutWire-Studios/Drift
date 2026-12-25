#pragma once

#include "app/mcp/args/McpArgs.h"
#include "app/mcp/args/MediaArgs.h"
#include "core/project/sources/LightSource.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

// Args of the timeline toolbox's ops, registered in TimelineOps.cpp.

namespace drift::mcp {

struct SetDurationArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double duration{};
};

enum class AddTrackType { video, audio, text, subtitle, shape, transform };

struct AddTrackArgs
{
    AddTrackType type{};
    std::optional<int> span_end;
};

struct MakeTransformLayerArgs
{
    QStringList clips;
    std::optional<double> at;
    std::optional<double> dur;
    std::optional<QString> name;
};

struct AddCameraArgs
{
    std::optional<double> at;
    std::optional<double> dur;
    std::optional<QString> name;
};

struct SetTransformSpanArgs
{
    int track{};
    std::optional<int> end;
    std::optional<QString> end_clip;
};

struct RemoveTrackArgs
{
    int track{};
};

struct SetTrackArgs
{
    int track{};
    std::optional<bool> muted;
    std::optional<bool> hidden;
    std::optional<bool> locked;
    std::optional<bool> solo;
    std::optional<bool> exclude_from_export;
};

struct PlaceClipArgs
{
    MediaAssetRef asset;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<bool> new_track;
};

struct InsertClipArgs
{
    MediaAssetRef asset;
    std::optional<double> at;
    std::optional<QString> before;
    std::optional<QString> after;
    std::optional<int> track;
    std::optional<double> in;
    std::optional<double> out;
    std::optional<bool> ripple;
};

struct MoveClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<QString> before;
    std::optional<QString> after;
};

struct SetSequenceEntry
{
    std::optional<QString> clip;
    std::optional<MediaAssetRef> asset;
    std::optional<double> in;
    std::optional<double> out;
    std::optional<QString> name;
};

struct SetSequenceArgs
{
    int track{};
    QList<SetSequenceEntry> clips;
    std::optional<double> start;
};

struct ReplaceClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    MediaAssetRef asset;
    std::optional<double> in;
    std::optional<double> out;
    std::optional<bool> ripple;
};

struct SwapClipsArgs
{
    QString a;
    QString b;
};

struct SetTrimArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    double in{};
    double out{};
    std::optional<bool> ripple;
};

struct SlipClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> by;
    std::optional<double> in;
};

struct MoveToTrackArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    int to_track{};
    std::optional<bool> new_track;
    std::optional<double> at;
};

struct SplitClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
};

struct DeleteClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<bool> with_effects;
};

struct DeleteClipsArgs
{
    QStringList clips;
    std::optional<bool> ripple;
    std::optional<bool> with_effects;
};

struct DuplicateClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

// undo and redo take no keys.
struct TimelineNoArgs
{
};

struct SetOverlapArgs
{
    bool enabled{};
};

// --- timeline: McpDispatcherExtended ops ---
// Ops that take no keys use TimelineNoArgs.

struct ListHistoryArgs
{
    std::optional<int> limit;
};

struct UndoToArgs
{
    std::optional<int> index;
    std::optional<QString> hash;
};

struct TakeSnapshotArgs
{
    std::optional<QString> label;
};

struct ClearHistoryArgs
{
    std::optional<int> keep_last;
};

struct SetHistoryLimitArgs
{
    std::optional<int> steps;
    std::optional<bool> persist;
    std::optional<bool> reset;
};

struct HistoryStatsArgs
{
    std::optional<bool> size;
};

struct RestoreSnapshotArgs
{
    QString hash;
};

struct ChangesArgs
{
    std::optional<int> since;
    std::optional<int> limit;
};

struct DiffArgs
{
    QString from;
    std::optional<QString> to;
};

struct MoveTrackArgs
{
    int from{};
    int to{};
};

struct SetTrackWaveformArgs
{
    int track{};
    bool show{};
};

struct SetTrackHeightArgs
{
    int track{};
    double scale{};
};

struct SelectClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct OpenCompositeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> sequence;
    std::optional<bool> main;
};

struct MakeCompositeArgs
{
    std::optional<QString> name;
};

struct NewTimelineArgs
{
    std::optional<QString> name;
    std::optional<bool> open;
    std::optional<QString> folder;
};

struct CloseTimelineArgs
{
    QString sequence;
};

struct FlattenCompositeArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct MergeClipsArgs
{
    std::optional<int> track;
};

struct SetClipNameArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString name;
};

struct SetClipLabelArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString label;
};

struct FindClipsArgs
{
    std::optional<QString> label;
    std::optional<QString> name;
    std::optional<MediaAssetRef> asset;
    std::optional<int> track;
    std::optional<QString> kind;
};

struct AddBookmarkArgs
{
    double at{};
    std::optional<QString> label;
};

struct RemoveBookmarkArgs
{
    int index{};
};

struct UpdateBookmarkArgs
{
    int index{};
    std::optional<double> at;
    std::optional<QString> label;
};

struct GoToBookmarkArgs
{
    int index{};
};

struct BookmarkChaptersArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct GetCameraStateArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
};

struct ResetCameraArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

// A world point in canvas px; the camera tools' target is a clip id or one of these.
struct CameraPointArgs
{
    double x{};
    double y{};
    std::optional<double> z;
};

using CameraTarget = std::variant<QString, CameraPointArgs>;

struct CameraLookAtArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CameraTarget target;
    std::optional<double> at;
    std::optional<bool> keyframe;
    std::optional<bool> aimAtTarget;
};

struct SetCameraLensArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<bool> keyframe;
    std::optional<bool> depth_of_field;
    std::optional<double> focus_distance;
    std::optional<QString> focus_on;
    std::optional<double> f_stop;
    std::optional<bool> fog;
    std::optional<QString> fog_color;
    std::optional<double> fog_start;
    std::optional<double> fog_density;
};

// Where a light stands, in canvas px; an axis left out keeps its value.
struct LightPositionArgs
{
    std::optional<double> x;
    std::optional<double> y;
    std::optional<double> z;
};

struct AddLightArgs
{
    std::optional<double> at;
    std::optional<double> dur;
    std::optional<QString> name;
    std::optional<drift::LightType> type;
    std::optional<QString> color;
    std::optional<double> intensity;
    std::optional<double> range;
    std::optional<double> cone;
    std::optional<LightPositionArgs> position;
    std::optional<CameraTarget> target;
    std::optional<bool> aim_at_target;
    std::optional<bool> casts_shadow;
    std::optional<double> shadow_area;
};

struct SetLightArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<drift::LightType> type;
    std::optional<QString> color;
    std::optional<double> intensity;
    std::optional<double> range;
    std::optional<double> cone;
    std::optional<LightPositionArgs> position;
    std::optional<CameraTarget> target;
    std::optional<bool> aim_at_target;
    std::optional<bool> casts_shadow;
    std::optional<double> shadow_area;
};

struct LightLookAtArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CameraTarget target;
    std::optional<double> at;
    std::optional<bool> keyframe;
};

// drift::EnvironmentRig as an argument: a file is given by `file`.
enum class EnvironmentRigArg { even, studio, threePoint, sunset };

struct AddEnvironmentArgs
{
    std::optional<double> at;
    std::optional<double> dur;
    std::optional<QString> name;
    std::optional<EnvironmentRigArg> rig;
    std::optional<QString> file;
    std::optional<double> intensity;
    std::optional<double> rotation;
};

struct SetEnvironmentArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<EnvironmentRigArg> rig;
    std::optional<QString> file;
    std::optional<double> intensity;
    std::optional<double> rotation;
};

struct GetSceneLightsArgs
{
    std::optional<double> at;
};

enum class CameraMoveKind {
    dolly_in, dolly_out, push_in, pull_out, pan_left, pan_right, tilt_up, tilt_down, truck_left, truck_right,
    crane_up, crane_down, orbit_left, orbit_right
};
enum class CameraEasing { ease, linear };

inline const char *cameraMoveName(CameraMoveKind move)
{
    static constexpr const char *kNames[] = {"dolly_in",   "dolly_out",   "push_in",    "pull_out",   "pan_left",
                                             "pan_right",  "tilt_up",     "tilt_down",  "truck_left", "truck_right",
                                             "crane_up",   "crane_down",  "orbit_left", "orbit_right"};
    return kNames[int(move)];
}

struct CameraMoveArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    CameraMoveKind move{};
    double start{};
    double end{};
    std::optional<double> amount;
    std::optional<CameraEasing> easing;
    std::optional<CameraTarget> target;
};

struct SetRippleArgs
{
    bool enabled{};
};

struct SetSnapArgs
{
    bool enabled{};
};

struct CloseGapArgs
{
    int track{};
    double at{};
    std::optional<bool> all_tracks;
};

struct CloseGapsArgs
{
    int track{};
    std::optional<double> from;
    std::optional<double> to;
    std::optional<bool> all_tracks;
};

struct SelectClipsArgs
{
    QStringList clips;
};

} // namespace drift::mcp
