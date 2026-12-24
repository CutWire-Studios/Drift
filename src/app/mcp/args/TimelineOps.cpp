#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/TimelineArgs.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "core/project/sources/CameraLens.h"

template <>
struct glz::json_schema<drift::mcp::SetDurationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema duration{.description = "Seconds", .exclusiveMinimum = 0.0};
};

template <>
struct glz::meta<drift::mcp::AddTrackType>
{
    using enum drift::mcp::AddTrackType;
    static constexpr auto value = glz::enumerate(video, audio, text, subtitle, shape, transform);
};

namespace {

const glz::schema kTimelineAssetRef{
    .description = "Asset id, bin index (a number), or exact asset name (case-insensitive). A numeric value is "
                   "tried as a bin index first, so prefer the id from list_assets."};

} // namespace

template <>
struct glz::json_schema<drift::mcp::AddTrackArgs>
{
    schema type{.description = "Track type"};
    schema span_end{.description = "transform only: index (as numbered before the add) of the last track the layer covers"};
};

template <>
struct glz::json_schema<drift::mcp::MakeTransformLayerArgs>
{
    schema clips{.description = "Clip ids to group"};
    schema at{.description = "Start in seconds (default: the clips' earliest start)"};
    schema dur{.description = "Duration in seconds (default: to the clips' latest end)"};
    schema name{.description = "Name for the transform clip"};
};

template <>
struct glz::json_schema<drift::mcp::AddCameraArgs>
{
    schema at{.description = "Start in seconds (default: the whole sequence)"};
    schema dur{.description = "Duration in seconds; only with `at`"};
    schema name{.description = "Name for the camera clip"};
};

template <>
struct glz::json_schema<drift::mcp::SetTransformSpanArgs>
{
    schema track{.description = "Transform layer track index"};
    schema end{.description = "Index of the last covered track"};
    schema end_clip{.description = "A clip id on the last covered track"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveTrackArgs>
{
    schema track{.description = "Track index"};
};

template <>
struct glz::json_schema<drift::mcp::SetTrackArgs>
{
    schema track{.description = "Track index"};
    schema muted{.description = "Mute"};
    schema hidden{.description = "Hide from composite"};
    schema locked{.description = "Lock against edits"};
    schema solo{.description = "Hear only soloed tracks (audio; the picture is unaffected)"};
    schema exclude_from_export{.description = "Keep this track out of export (a review track)"};
};

template <>
struct glz::json_schema<drift::mcp::PlaceClipArgs>
{
    schema asset = kTimelineAssetRef;
    schema at{.description = "Timeline start seconds (default: playhead)"};
    schema track{.description = "Destination track, or insert position when new_track is true"};
    schema new_track{.description = "Insert a new matching track above"};
};

template <>
struct glz::json_schema<drift::mcp::InsertClipArgs>
{
    schema asset = kTimelineAssetRef;
    schema at{.description = "Timeline seconds to insert at"};
    schema before{.description = "Clip id to insert before (its start)"};
    schema after{.description = "Clip id to insert after (its end)"};
    schema track{.description = "Destination track"};
    schema in{.description = "Source in, seconds (default: the bin trim's in, else 0)", .minimum = 0.0};
    schema out{.description = "Source out, seconds (default: the bin trim's out, else the media's end)",
               .minimum = 0.0};
    schema ripple{.description = "Push later clips right to make room", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::MoveClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "New start seconds"};
    schema before{.description = "Clip id to move in front of"};
    schema after{.description = "Clip id to move behind"};
};

template <>
struct glz::json_schema<drift::mcp::SetSequenceEntry>
{
    schema clip{.description = "Clip id on this track"};
    schema asset = kTimelineAssetRef;
    schema in{.description = "Source in, seconds", .minimum = 0.0};
    schema out{.description = "Source out, seconds", .minimum = 0.0};
    schema name{.description = "Clip name"};
};

template <>
struct glz::json_schema<drift::mcp::SetSequenceArgs>
{
    schema track{.description = "Track index"};
    schema clips{.description = "The track's clips, in order"};
    schema start{.description = "Where the first clip starts, seconds"};
};

template <>
struct glz::json_schema<drift::mcp::ReplaceClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema asset = kTimelineAssetRef;
    schema in{.description = "Source in, seconds (alone: to the media's end)", .minimum = 0.0};
    schema out{.description = "Source out, seconds (alone: from 0)", .minimum = 0.0};
    schema ripple{.description = "Move later clips by the change in length", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::SwapClipsArgs>
{
    schema a{.description = "Clip id"};
    schema b{.description = "Clip id"};
};

template <>
struct glz::json_schema<drift::mcp::SetTrimArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema in{.description = "Source in seconds"};
    schema out{.description = "Source out seconds"};
    schema ripple{.description = "Later clips follow the new length", .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::SlipClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema by{.description = "Source seconds to move the window; + is later in the media"};
    schema in{.description = "New source in point, seconds"};
};

template <>
struct glz::json_schema<drift::mcp::MoveToTrackArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema to_track{.description = "Destination track, or insert position when new_track is true"};
    schema new_track{.description = "Insert a new matching track above and move the clip onto it"};
    schema at{.description = "Start seconds (default: current)"};
};

template <>
struct glz::json_schema<drift::mcp::SplitClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline time seconds"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema with_effects{.description = "Also delete the adjustments pinned to the clip (its effects and masks). "
                                       "Default false"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteClipsArgs>
{
    schema clips{.description = "Clips to delete"};
    schema ripple{.description = "Close the space they leave", .defaultValue = true};
    schema with_effects{.description = "Also delete the adjustments pinned to them", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::DuplicateClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::SetOverlapArgs>
{
    schema enabled{.description = "Allow overlapping clips"};
};

// --- timeline: McpDispatcherExtended ops ---

template <>
struct glz::meta<drift::mcp::CameraMoveKind>
{
    using enum drift::mcp::CameraMoveKind;
    static constexpr auto value = glz::enumerate(dolly_in, dolly_out, push_in, pull_out, pan_left, pan_right, tilt_up,
                                                 tilt_down, truck_left, truck_right, crane_up, crane_down, orbit_left,
                                                 orbit_right);
};

template <>
struct glz::meta<drift::mcp::CameraEasing>
{
    using enum drift::mcp::CameraEasing;
    static constexpr auto value = glz::enumerate(ease, linear);
};

template <>
struct glz::json_schema<drift::mcp::ListHistoryArgs>
{
    schema limit{.description = "Newest entries to return", .defaultValue = 20, .minimum = 1.0, .maximum = 10000.0};
};

template <>
struct glz::json_schema<drift::mcp::UndoToArgs>
{
    schema index{.description = "Target index from list_history (0 = Origin)"};
    schema hash{.description = "Content hash from list_history, or a unique prefix"};
};

template <>
struct glz::json_schema<drift::mcp::TakeSnapshotArgs>
{
    schema label{.description = "Optional note stored only in the reply"};
};

template <>
struct glz::json_schema<drift::mcp::ClearHistoryArgs>
{
    schema keep_last{.description = "Newest undoable steps to keep", .defaultValue = 0, .minimum = 0.0, .maximum = 100000.0};
};

template <>
struct glz::json_schema<drift::mcp::SetHistoryLimitArgs>
{
    schema steps{.description = "Most undoable steps; 0 = no history, -1 = no limit", .minimum = -1.0, .maximum = 100000.0};
    schema persist{.description = "Save history into the project (true) or keep it for this session only (false)"};
    schema reset{.description = "Drop this project's setting and use the app's"};
};

template <>
struct glz::json_schema<drift::mcp::HistoryStatsArgs>
{
    schema size{.description = "Also measure json_bytes (serialises every state)"};
};

template <>
struct glz::json_schema<drift::mcp::RestoreSnapshotArgs>
{
    schema hash{.description = "Snapshot hash or unique prefix"};
};

template <>
struct glz::json_schema<drift::mcp::ChangesArgs>
{
    schema since{.description = "Revision you last saw", .minimum = 0.0};
    schema limit{.description = "Most edits to return", .defaultValue = 50, .minimum = 1.0, .maximum = 500.0};
};

template <>
struct glz::json_schema<drift::mcp::DiffArgs>
{
    schema from{.description = "Older state: hash or head"};
    schema to{.description = "Newer state: hash or head (default)"};
};

template <>
struct glz::json_schema<drift::mcp::MoveTrackArgs>
{
    schema from{.description = "Source track index", .minimum = 0.0};
    schema to{.description = "Destination track index", .minimum = 0.0};
};

template <>
struct glz::json_schema<drift::mcp::SetTrackWaveformArgs>
{
    schema track{.description = "Track index"};
    schema show{.description = "Show waveform"};
};

template <>
struct glz::json_schema<drift::mcp::SetTrackHeightArgs>
{
    schema track{.description = "Track index"};
    schema scale{.description = "Height multiplier", .minimum = 0.6, .maximum = 4.0};
};

template <>
struct glz::json_schema<drift::mcp::SelectClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::OpenCompositeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema sequence{.description = "Sequence id from list_composites"};
    schema main{.description = "Switch back to the main timeline"};
};

template <>
struct glz::json_schema<drift::mcp::MakeCompositeArgs>
{
    schema name{.description = "Composite name (default: the first free \"Composite N\")"};
};

template <>
struct glz::json_schema<drift::mcp::NewTimelineArgs>
{
    schema name{.description = "Timeline name (default: the first free \"Timeline N\")"};
    schema open{.description = "Open its tab and edit it (default true)", .defaultValue = true};
    schema folder{.description = "Bin folder id (or unique name) for its bin item; \"\" for the bin root. Default: the "
                                 "folder the user is viewing"};
};

template <>
struct glz::json_schema<drift::mcp::CloseTimelineArgs>
{
    schema sequence{.description = "Sequence id from list_composites"};
};

template <>
struct glz::json_schema<drift::mcp::FlattenCompositeArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::MergeClipsArgs>
{
    schema track{.description = "Merge every subtitle clip on this track"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipNameArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema name{.description = "New name, must be non-empty"};
};

template <>
struct glz::json_schema<drift::mcp::SetClipLabelArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema label{.description = "Label; empty clears it"};
};

template <>
struct glz::json_schema<drift::mcp::FindClipsArgs>
{
    schema label{.description = "Label, e.g. intro"};
    schema name{.description = "Part of the name"};
    schema asset{.description = "Asset id, bin index (number), or exact asset name (case-insensitive). A numeric value "
                                "is tried as a bin index first, so prefer the id from list_assets."};
    schema track{.description = "Track index"};
    schema kind{.description = "Clip kind, e.g. video, audio, text"};
};

template <>
struct glz::json_schema<drift::mcp::AddBookmarkArgs>
{
    schema at{.description = "Seconds"};
    schema label{.description = "Label"};
};

template <>
struct glz::json_schema<drift::mcp::RemoveBookmarkArgs>
{
    schema index{.description = "0-based position in inspect({detail:true}).bookmarks — bookmarks have no stable id, so "
                                "re-read that list before using this and after any bookmark is removed.",
                 .minimum = 0.0};
};

template <>
struct glz::json_schema<drift::mcp::UpdateBookmarkArgs>
{
    schema index{.description = "0-based position in inspect({detail:true}).bookmarks — bookmarks have no stable id, so "
                                "re-read that list before using this and after any bookmark is removed.",
                 .minimum = 0.0};
    schema at{.description = "Seconds; omitted keeps the current time"};
    schema label{.description = "Label; omitted keeps the current label"};
};

template <>
struct glz::json_schema<drift::mcp::GoToBookmarkArgs>
{
    schema index{.description = "0-based position in inspect({detail:true}).bookmarks — bookmarks have no stable id, so "
                                "re-read that list before using this and after any bookmark is removed.",
                 .minimum = 0.0};
};

template <>
struct glz::json_schema<drift::mcp::BookmarkChaptersArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::GetCameraStateArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline seconds (default: the playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::ResetCameraArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::CameraPointArgs>
{
    schema x{.description = "Canvas px from the left"};
    schema y{.description = "Canvas px from the top (y down)"};
    schema z{.description = "Canvas px away from the viewer (default 0)"};
};

template <>
struct glz::json_schema<drift::mcp::SetCameraLensArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline seconds (default: the playhead)"};
    schema keyframe{.description = "Write keyframes at `at` instead of plain values"};
    schema depth_of_field{.description = "Blur what is nearer or farther than the focus distance"};
    schema focus_distance{.description = "px from the eye along its view that is sharp (default: the zoom, the canvas "
                                         "plane of a camera at rest)",
                          .minimum = drift::kMinLensFocusDistance};
    schema focus_on{.description = "Instead of focus_distance: a clip id; focuses on its centre as seen at `at`, "
                                   "transform layers included. A distance, not a link: key it again if the clip moves"};
    schema f_stop{.description = "Aperture as an f-number; smaller blurs more (default 2.8)",
                  .minimum = drift::kMinLensFStop, .maximum = drift::kMaxLensFStop};
    schema fog{.description = "Fade what is far from the eye into fog_color"};
    schema fog_color{.description = "#rrggbb"};
    schema fog_start{.description = "px from the eye along its view where the fog begins (default: the zoom)",
                     .minimum = 0.0};
    schema fog_density{.description = "How fast the fog thickens, per frame height past fog_start (default 1)",
                       .minimum = 0.0, .maximum = drift::kMaxFogDensity};
};

template <>
struct glz::json_schema<drift::mcp::CameraLookAtArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema target{.description = "Clip id to look at, or a world point {x,y,z} in canvas px from the canvas top-left "
                                 "(+z away)"};
    schema at{.description = "Timeline seconds (default: the playhead)"};
    schema keyframe{.description = "Write keyframes at `at` instead of plain values"};
    schema aimAtTarget{.description = "true = lock on the target via the point of interest; false = free rotation "
                                      "(default: unchanged)"};
};

template <>
struct glz::meta<drift::mcp::EnvironmentRigArg>
{
    using enum drift::mcp::EnvironmentRigArg;
    static constexpr auto value = glz::enumerate(even, studio, threePoint, sunset);
};

template <>
struct glz::meta<drift::LightType>
{
    using enum drift::LightType;
    static constexpr auto value = glz::enumerate("spot", Spot, "directional", Directional, "point", Point);
};

template <>
struct glz::json_schema<drift::mcp::LightPositionArgs>
{
    schema x{.description = "Canvas px from the left"};
    schema y{.description = "Canvas px from the top (y down)"};
    schema z{.description = "Canvas px away from the viewer; negative is in front of the canvas"};
};

namespace {

const glz::schema kLightType{.description = "spot: a cone from its position; directional: parallel rays along its "
                                            "direction, like the sun; point: every way from its position"};
const glz::schema kLightColor{.description = "#rrggbb"};
const glz::schema kLightIntensity{.description = "Brightness; 1 lights a white surface facing it fully",
                                  .minimum = 0.0, .maximum = drift::kMaxLightIntensity};
const glz::schema kLightRange{.description = "px at which the light has faded to nothing; 0 = no falloff. Not used by "
                                             "directional",
                              .minimum = 0.0};
const glz::schema kLightCone{.description = "spot: the full angle in degrees",
                             .minimum = drift::kMinLightCone, .maximum = drift::kMaxLightCone};
const glz::schema kLightPosition{.description = "Where the light stands, in canvas px from the canvas top-left (+z away "
                                                "from the viewer); an omitted axis keeps its value"};
const glz::schema kLightTarget{.description = "What it aims at: a clip id (its centre) or a point {x,y,z} in canvas px. "
                                              "Turns aim_at_target on unless you pass false"};
const glz::schema kLightAim{.description = "true = it faces its target; false = its rotation sets the direction"};
const glz::schema kLightCastsShadow{.description = "Whether it casts shadows (spot and directional; a point light casts "
                                                   "none). A device shadows only its top lights: 4 on a desktop, 2 on a "
                                                   "phone or the web"};
const glz::schema kLightShadowArea{.description = "directional: px its shadow covers around its axis, 0 = fit to the "
                                                  "casters",
                                   .minimum = 0.0};

const glz::schema kEnvironmentRig{.description = "What surrounds the scene. studio: a large soft key, a fill and a back "
                                                 "light over grey; threePoint: the same roles, dark and contrasty; "
                                                 "sunset: a low warm sun, orange horizon, blue sky; even: plain grey"};
const glz::schema kEnvironmentFile{.description = "Instead of rig: path of an equirectangular panorama, a Radiance .hdr. "
                                                  "Its middle is straight ahead of the viewer"};
const glz::schema kEnvironmentIntensity{.description = "Brightness; 1 is the rig as it is", .minimum = 0.0,
                                        .maximum = drift::kMaxLightIntensity};
const glz::schema kEnvironmentRotation{.description = "Degrees about the vertical axis, the way a clip's rotationY turns"};

} // namespace

template <>
struct glz::json_schema<drift::mcp::AddEnvironmentArgs>
{
    schema at{.description = "Start in seconds (default: the start of the timeline)"};
    schema dur{.description = "Duration in seconds (default: to the end of the timeline)", .exclusiveMinimum = 0.0};
    schema name{.description = "Name for the environment clip"};
    schema rig = kEnvironmentRig;
    schema file = kEnvironmentFile;
    schema intensity = kEnvironmentIntensity;
    schema rotation = kEnvironmentRotation;
};

template <>
struct glz::json_schema<drift::mcp::SetEnvironmentArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline seconds for the keyframe when the write keys (default: the playhead)"};
    schema rig = kEnvironmentRig;
    schema file = kEnvironmentFile;
    schema intensity = kEnvironmentIntensity;
    schema rotation = kEnvironmentRotation;
};

template <>
struct glz::json_schema<drift::mcp::AddLightArgs>
{
    schema at{.description = "Start in seconds (default: the start of the timeline)"};
    schema dur{.description = "Duration in seconds (default: to the end of the timeline)", .exclusiveMinimum = 0.0};
    schema name{.description = "Name for the light clip"};
    schema type = kLightType;
    schema color = kLightColor;
    schema intensity = kLightIntensity;
    schema range = kLightRange;
    schema cone = kLightCone;
    schema position = kLightPosition;
    schema target = kLightTarget;
    schema aim_at_target = kLightAim;
    schema casts_shadow = kLightCastsShadow;
    schema shadow_area = kLightShadowArea;
};

template <>
struct glz::json_schema<drift::mcp::SetLightArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Timeline seconds for the keyframe when the write keys (default: the playhead)"};
    schema type = kLightType;
    schema color = kLightColor;
    schema intensity = kLightIntensity;
    schema range = kLightRange;
    schema cone = kLightCone;
    schema position = kLightPosition;
    schema target = kLightTarget;
    schema aim_at_target = kLightAim;
    schema casts_shadow = kLightCastsShadow;
    schema shadow_area = kLightShadowArea;
};

template <>
struct glz::json_schema<drift::mcp::LightLookAtArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema target{.description = "Clip id to aim at, or a point {x,y,z} in canvas px from the canvas top-left (+z away)"};
    schema at{.description = "Timeline seconds (default: the playhead)"};
    schema keyframe{.description = "Write keyframes at `at` instead of plain values"};
};

template <>
struct glz::json_schema<drift::mcp::GetSceneLightsArgs>
{
    schema at{.description = "Timeline seconds (default: the playhead)"};
};

template <>
struct glz::json_schema<drift::mcp::CameraMoveArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema move{.description = "The move"};
    schema start{.description = "Timeline seconds the move begins"};
    schema end{.description = "Timeline seconds the move ends"};
    schema amount{.description = "Size: px, degrees or lens fraction depending on the move", .exclusiveMinimum = 0.0};
    schema easing{.description = "Interpolation between the two keys", .defaultValue = std::string_view("ease")};
    schema target{.description = "Orbit centre: clip id or {x,y,z} world point (default the canvas centre)"};
};

template <>
struct glz::json_schema<drift::mcp::SetRippleArgs>
{
    schema enabled{.description = "Ripple later clips into holes"};
};

template <>
struct glz::json_schema<drift::mcp::SetSnapArgs>
{
    schema enabled{.description = "Snap on"};
};

template <>
struct glz::json_schema<drift::mcp::CloseGapArgs>
{
    schema track{.description = "Track index"};
    schema at{.description = "Left edge of the hole, timeline seconds"};
    schema all_tracks{.description = "Also close the gap on every other track that is empty over it"};
};

template <>
struct glz::json_schema<drift::mcp::CloseGapsArgs>
{
    schema track{.description = "Track index"};
    schema from{.description = "Only gaps starting at or after this time (seconds)", .minimum = 0.0};
    schema to{.description = "Only gaps ending at or before this time (seconds)"};
    schema all_tracks{.description = "Also close each gap on every other track that is empty over it"};
};

template <>
struct glz::json_schema<drift::mcp::SelectClipsArgs>
{
    schema clips{.description = "Clip UUIDs to select"};
};

namespace drift::mcp {

void addTimelineOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSetDuration>({
        .name = "set_duration",
        .toolbox = "timeline",
        .when = "Change timeline length",
        .description = "Set the clip's timeline duration in seconds. Trims source out (or in if reversed). Clamped "
                       "to the source material left after the current trim, so the applied dur in the reply may be "
                       "shorter than requested; clips with no intrinsic length (text, shape, still image) accept "
                       "any duration.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddTrack>({
        .name = "add_track",
        .toolbox = "timeline",
        .when = "Need a new lane",
        .description = "Prepend a track. New track becomes index 0, so every existing track index shifts down by "
                       "one — re-read inspect before reusing track/index clip references. type transform adds a "
                       "transform layer: a parent transform over every visual track from just below it down to "
                       "span_end (default: the lowest visual track), holding one identity clip over the whole "
                       "timeline. Returns {track, clip, span:{end, covers}} for it; move the group with "
                       "set_transform on that clip.",
    }));
    ops.append(makeOp<&McpDispatcher::opMakeTransformLayer>({
        .name = "make_transform_layer",
        .toolbox = "timeline",
        .when = "Move several tracks as one",
        .description = "Add a transform layer directly above the topmost track holding one of `clips`, covering "
                       "down to the lowest, with one clip over their time range (or [at, at+dur)). The clips keep "
                       "their own transforms; set_transform on the returned clip moves, scales, rotates, turns in 3D "
                       "(layer3d) and fades the whole group. One undo step. Returns {clip, track, index, "
                       "span:{end, covers}}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddCamera>({
        .name = "add_camera",
        .toolbox = "timeline",
        .when = "Add the scene camera, or cut to a new framing",
        .description = "One viewpoint the whole timeline is seen through: position, rotation, an optional point "
                       "of interest and zoom, all animatable. Adds the camera lane if it is missing. Without `at` "
                       "the clip covers the whole sequence (what a first camera wants); with `at` it is one clip "
                       "starting there, so two in a row read as a camera cut. A camera at rest looks exactly like "
                       "no camera, so adding one changes nothing until you move it. Frame it with set_keyframe on "
                       "the returned clip (for a path of several keys, write them with set_keyframes and "
                       "interpolation \"smooth\" in one call) using positionX/positionY/z (the eye, world px: canvas top-left origin, y down, +z away "
                       "from the viewer; at rest [w/2, h/2, -zoom]), rotationX/rotationY/rotation (pitch, yaw, "
                       "roll, degrees; yaw is applied first, so the horizon stays level with zero roll), "
                       "anchorX/anchorY/anchorZ (the point of interest, used when camera_look_at is given "
                       "aimAtTarget:true) and perspective (zoom, px; real zoom, the eye does not move). With no "
                       "keys, set_transform moves it too. While a camera runs it replaces each clip's own "
                       "perspective, because a scene has one viewer. "
                       "Returns {clip, track, index}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddLight>({
        .name = "add_light",
        .toolbox = "timeline",
        .when = "Light the 3D clips of the scene",
        .description = "One light for every 3D clip under it in time: models, 3D text and 3D scenes. Each light is a clip "
                       "on a track of its own. Without `at` it lasts the whole timeline. A new light is a white spot "
                       "left of, above and in front of the canvas, aimed at the canvas centre. Animate it with "
                       "set_keyframe on the returned clip: positionX/positionY/z (where it stands), "
                       "anchorX/anchorY/anchorZ (its target), rotationX/rotationY (its direction when aim_at_target is "
                       "off), lightIntensity, lightRange, lightCone; opacity and fades scale the intensity. At most 8 "
                       "lights shine at once, the topmost tracks first. A clip only takes the light when its "
                       "scene_lighting is add or replace (set_transform); new 3D clips do. One undo step. Returns "
                       "{clip, track, index, ignoring:[ids of 3D clips in its time that ignore scene lights]}.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddEnvironment>({
        .name = "add_environment",
        .toolbox = "timeline",
        .when = "Surround the 3D clips with light and reflections",
        .description = "Light from all around for every 3D clip under it in time, and what metals mirror. It is a clip on "
                       "a track of its own and is never seen as a background. Without `at` it lasts the whole timeline. "
                       "The default is the studio rig; `file` takes a panorama instead. One counts at a time, the topmost. Animate it with set_keyframe "
                       "on the returned clip: lightIntensity and environmentRotation; opacity and fades scale the "
                       "intensity. It takes the place of a 3D scene's own environment; the ambient light of a model or "
                       "3D text goes out with scene_lighting replace and stays with add. A clip only takes it when its "
                       "scene_lighting is one of those (set_transform); new 3D clips do. One undo step. Returns {clip, "
                       "track, index, environment:{rig, intensity, rotation, file?, loading?}, ignoring:[ids of 3D clips "
                       "in its time that ignore scene lights]}. With a file, rig reads \"file\"; loading: the preview "
                       "shows plain grey light until it is read, an export waits. not_found: no such file; bad_args: "
                       "not a panorama.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTransformSpan>({
        .name = "set_transform_span",
        .toolbox = "timeline",
        .when = "Change which tracks a transform layer covers",
        .description = "Set the last track the transform layer at `track` covers, by track index (`end`) or by a "
                       "clip on it (`end_clip`). The end must be a visual track below the layer and may not cut "
                       "through a nested layer's span or reach past an enclosing one; bad_args lists the valid "
                       "ends. Returns {track, span:{end, covers}}.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveTrack>({
        .name = "remove_track",
        .toolbox = "timeline",
        .when = "Delete a lane and its clips",
        .description = "Delete a track and everything on it.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetTrack>({
        .name = "set_track",
        .toolbox = "timeline",
        .when = "Mute, solo, hide, lock or keep a lane out of export",
        .description = "Set track muted/hidden/locked/solo. solo:true makes only soloed tracks heard (mute and hide "
                       "still apply to a soloed track), in every timeline mix: playback, get_waveform, loudness and "
                       "range measurements, export_video; solo:false clears it. The picture is unaffected, it is "
                       "saved with the project, and inspect marks the track solo:true. Only an audio or video track "
                       "can be soloed; solo:false works on any track. "
                       "exclude_from_export:true makes it a review track: still "
                       "shown and heard while editing, but left out of export_video and flatten_composite (e.g. a "
                       "subtitle lane with the VO script to read along); export_video doesn't reuse a bake where its clips show (the preview still plays it). Refused "
                       "on a transform or camera layer. Undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opPlaceClip>({
        .name = "place_clip",
        .toolbox = "timeline",
        .when = "Put media on the timeline",
        .description = "Place an asset as a clip and return the new clip's id. `at` is used exactly as given — "
                       "the editor's snapping does not apply to it, unless set_beat_layers({grid:true}) armed the beat "
                       "grid to quantise placements. When overlap is off (default) a clip already "
                       "there still pushes the start to the next free gap; the reply carries requested, placed, and "
                       "reason:\"occupied\" when they differ. Note `track` means two different things: with "
                       "new_track:true it is the insert position of the new track, otherwise it is the destination "
                       "track and a type mismatch fails type_mismatch. With `track` omitted, the first track "
                       "accepting this asset is used, and a new track is created if none does. A composite asset "
                       "(a timeline) goes on the main timeline only, and only once it has content.",
    }));
    ops.append(makeOp<&McpDispatcher::opInsertClip>({
        .name = "insert_clip",
        .toolbox = "timeline",
        .when = "Insert media and push the rest along",
        .description = "Insert an asset as a clip at an exact point, in one undo step. The point is `at` (seconds), "
                       "or `before`/`after` a clip id. With ripple (default true) every later clip on the track "
                       "moves right by the new clip's length, and so does every later clip on the tracks holding "
                       "their linked audio, so A/V stays in sync; effect adjustments follow their clips. A locked "
                       "track it would change refuses the insert. With ripple the "
                       "point must be at a clip boundary or in a gap, not inside a clip (split it first); "
                       "without it the space must already be free. `in`/`out` are source seconds within the "
                       "media (default: the asset's bin trim, else its whole length); a range past the media "
                       "fails bad_args. `track` defaults to the track of `before`/`after`, else the first that "
                       "accepts the asset. Returns the new clip {id, track, index, start, dur, in, out}, "
                       "moved:[{id, start}] with the final start of every clip the ripple moved, and "
                       "removed_transitions:[ids] when a transition at the cut had to go (its clips no longer touch).",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveClip>({
        .name = "move_clip",
        .toolbox = "timeline",
        .when = "Change a clip's start time",
        .description = "Move a clip on its track. `at` is used exactly as given — the editor's snapping does not "
                       "apply to it, unless set_beat_layers({grid:true}) armed the beat grid. When overlap is off "
                       "(default) a clip already there may still push the start "
                       "forward to the next gap; the reply carries requested, placed, and reason:\"occupied\" when "
                       "they differ. "
                       "Or reorder: before/after (a clip id on the same track) puts it at that clip's start or "
                       "end and moves the clips in between by its length, linked tracks too, in one undo step; "
                       "the reply adds moved:[{id, start}] and any removed_transitions. Refused when the two are "
                       "linked, a track is locked, or a clip would land on another or before 0.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSequence>({
        .name = "set_sequence",
        .toolbox = "timeline",
        .when = "Lay a track out from a list",
        .description = "Make `track` exactly `clips`, end to end from `start` (default 0), in one undo step. An "
                       "entry is {clip} (a clip on this track, keeping its settings) or {asset}, each with "
                       "optional in/out (source seconds) and name. Unlisted clips on the track are deleted with "
                       "their linked audio and effects; listed clips' linked audio moves with them. Refused, "
                       "nothing changed, for a clip from another track or listed twice, a range past the media, "
                       "clips linked to each other, a locked or adjustment track, or linked audio landing on "
                       "another clip or before 0. Clear a track with delete_clips. Returns "
                       "clips:[{id, start, dur}] in order, created, removed and any removed_transitions.",
    }));
    ops.append(makeOp<&McpDispatcher::opReplaceClip>({
        .name = "replace_clip",
        .toolbox = "timeline",
        .when = "Put new media under a clip",
        .description = "Swap the clip's media for another asset in place, in one undo step. The clip keeps its "
                       "name, transform, effects and keyframes; linked audio follows when the new file has sound. "
                       "A silent file leaves linked audio in place, loosely linked. in/out set the new source "
                       "range (neither: the clip's length, shorter if the file runs out; a still takes none). "
                       "With ripple (default) later clips, linked tracks too, move by the change in length; "
                       "without, a longer clip must not land on the next. Returns moved:[{id, start}] and any "
                       "removed_transitions.",
    }));
    ops.append(makeOp<&McpDispatcher::opSwapClips>({
        .name = "swap_clips",
        .toolbox = "timeline",
        .when = "Exchange two clips' places",
        .description = "Swap two clips on one track in one undo step: each takes the other's place, the clips "
                       "between them move by the difference in length, and linked A/V moves along. Refused for "
                       "different tracks, linked clips, a locked track, or a clip landing on another or before 0. "
                       "Returns moved:[{id, start}] and any removed_transitions.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTrim>({
        .name = "set_trim",
        .toolbox = "timeline",
        .when = "Set source in/out",
        .description = "Set source in/out points in seconds. Recomputes timeline duration from the span and speed. "
                       "Values are not validated here — out <= in or a span past the end of the source is clamped "
                       "downstream; read back in/out/dur from the reply. ripple:true (default false) also trims the "
                       "clip's linked audio the same way and moves every later clip on its track (and on the tracks "
                       "of their linked audio) by the change in length, whatever set_ripple says, in the same undo "
                       "step; the reply then adds moved:[{id, start}]. A locked track it would change refuses it, "
                       "and so does a clip sitting in the space a shorter trim would close.",
    }));
    ops.append(makeOp<&McpDispatcher::opSlipClip>({
        .name = "slip_clip",
        .toolbox = "timeline",
        .when = "Show another part of the media in the same slot",
        .description = "Slip: move the clip's source window and keep its start and length. by: source seconds "
                       "(+ = later in the media, at any speed or direction), or in: the new source in point. Linked "
                       "audio slips with it; a loosely linked clip doesn't. Stops at the media's ends: the reply has "
                       "requested (echoes by, or the in point), slipped (the applied move, a delta in source seconds), and reason:\"media_start\"|\"media_end\" when it stopped short. A looped "
                       "clip shifts its repeat instead, with no limit (by only; the reply adds loop_offset). "
                       "Keyframes, fades, effects and transitions stay on the timeline. Face, depth, tracker and matte "
                       "data follow the source but only cover the range they were analysed on (source_data lists "
                       "them), and keys baked from them stay (baked_keys). Generated captions follow their words; "
                       "cues whose words slip out are removed, and a caption clip left empty goes too (retimed_subtitles). One undo step. Refused for clips "
                       "with no media (titles, shapes, stills, adjustments) and on a locked track, including a locked caption track or a locked lane holding a pinned effect of a removed caption clip (the whole slip is refused).",
    }));
    ops.append(makeOp<&McpDispatcher::opMoveToTrack>({
        .name = "move_to_track",
        .toolbox = "timeline",
        .when = "Move a clip to another lane",
        .description = "Move a clip to another track. Type must match the destination, else type_mismatch. As in "
                       "place_clip, `to_track` means two different things: with new_track:true it is the insert "
                       "position of a new matching track (one past the last track appends), and the clip and the "
                       "new track land in one undo step; otherwise it is the destination track. An adjustment "
                       "clip or a locked source refuses new_track with type_mismatch.",
    }));
    ops.append(makeOp<&McpDispatcher::opSplitClip>({
        .name = "split_clip",
        .toolbox = "timeline",
        .when = "Cut a clip in two",
        .description = "Split a clip at `at` seconds (default: playhead). `at` must fall strictly inside the clip, "
                       "else bad_args. Returns {clips:[original id, new id], at}; the original id keeps the left "
                       "part. The cut itself is invisible: fades and animations do not replay at it, so the left "
                       "piece keeps the in-animation and the right the out-animation (a title's loop stays on "
                       "both). Splitting again divides them the same way, leaving middle pieces with neither.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteClip>({
        .name = "delete_clip",
        .toolbox = "timeline",
        .when = "Remove a clip",
        .description = "Delete a clip and its linked A/V partner. Reversible with undo. The clip's effects and "
                       "masks live on adjustments pinned to it; by default they stay on the timeline, unlinked, "
                       "and keep applying to whatever sits under them. with_effects:true deletes them too, in "
                       "the same undo step.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteClips>({
        .name = "delete_clips",
        .toolbox = "timeline",
        .when = "Remove several clips and close up",
        .description = "Delete several clips in one undo step, with their linked A/V partners. With ripple "
                       "(default true) the space they leave is closed, whatever set_ripple says: later clips "
                       "move left, together with every track joined to theirs by linked clips, so A/V stays in "
                       "sync. Overlapping or adjacent spaces close as one. A clip in the way on one of those "
                       "tracks, or a locked one, refuses the delete (nothing changes). with_effects (default "
                       "true, unlike delete_clip) also deletes the adjustments pinned to them. All ids must "
                       "exist, or nothing is deleted (not_found lists the unknown ones). Returns removed:[ids] "
                       "(partners and effects included) and moved:[{id, start}] with the final start of every "
                       "clip that moved.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDuplicateClip>({
        .name = "duplicate_clip",
        .toolbox = "timeline",
        .when = "Copy a clip after itself",
        .description = "Duplicate a clip immediately after it on the same track. Returns the new clip's id.",
    }));
    ops.append(makeOp<&McpDispatcher::opUndo>({
        .name = "undo",
        .toolbox = "timeline",
        .when = "Revert the last edit",
        .description = "Undo the last project edit; one apply batch is one step. Fails bad_args when the stack is "
                       "empty. Does not cover the ops in catalog.limitations (import, save, playback, export, "
                       "view-state toggles). set_beat_layers is the dangerous one: it changes the user's own "
                       "snapping and cannot be undone. Use list_history and undo_to to jump further back.",
    }));
    ops.append(makeOp<&McpDispatcher::opRedo>({
        .name = "redo",
        .toolbox = "timeline",
        .when = "Re-apply an undone edit",
        .description = "Redo the last undone edit. Fails bad_args when there is nothing to redo.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetOverlap>({
        .name = "set_overlap",
        .toolbox = "timeline",
        .when = "Allow clips to overlap",
        .description = "Project setting. Off (default): place/move push to the next gap. On: requested start is kept.",
    }));
    // --- timeline: McpDispatcherExtended ops ---
    ops.append(makeOp<&McpDispatcher::opListHistory>({
        .name = "list_history",
        .toolbox = "timeline",
        .when = "Read the undo stack",
        .description = "Linear history (no branches). Returns {entries:[{index, label, short, snapshot?}] newest "
                       "first, current, hash, short, total, linear:true}. index 0 is Origin (empty/loaded project); "
                       "each later entry is one undo step. short is the first 12 chars of that version's SHA-256 "
                       "(undo_to takes any ≥8-char prefix); hash is the full HEAD hash — the same bytes "
                       "take_snapshot writes to <hash>.json. With an undo step limit set, each new step can drop the "
                       "oldest and renumber the rest: keep the hash, not the index, across edits. Read-only.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opUndoTo>({
        .name = "undo_to",
        .toolbox = "timeline",
        .when = "Jump to a history version",
        .description = "Restore the project to a linear history version. Pass index (from list_history) or hash "
                       "(full SHA-256 or unique 8+ char prefix). Redo of later steps remains until the next edit, "
                       "which discards them — there is no branching. Not itself undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opTakeSnapshot>({
        .name = "take_snapshot",
        .toolbox = "timeline",
        .when = "Keep a JSON copy of HEAD",
        .description = "Write the current history version as compact project JSON named <hash>.json under the app "
                       "history folder. The file's SHA-256 is the same hash list_history reports. Does not change "
                       "the project. Caps at 32 files (oldest dropped). Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearHistory>({
        .name = "clear_history",
        .toolbox = "timeline",
        .when = "Free undo history",
        .description = "Drop undo history to free memory and shrink the next save: keeps the newest keep_last "
                       "steps that can be undone (default 0: none) and drops every undone (redo) step. The "
                       "project is unchanged; media only the dropped steps used is no longer kept for them. "
                       "Returns {removed, steps, index}. Not undoable.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetHistoryLimit>({
        .name = "set_history_limit",
        .toolbox = "timeline",
        .when = "Cap or stop undo history",
        .description = "This project's own undo history setting, saved with it; each part set overrides the app "
                       "setting the user picks in Settings › General. steps: most steps that can be undone, "
                       "oldest dropped first; 0 = no history, -1 = no limit; a non-zero value turns history on "
                       "even when the app has it off. persist: true saves history into the project, false keeps "
                       "it for this session only (with history on again, unset persist follows the app setting, "
                       "or the session when the app has history off). reset:true drops both parts first. "
                       "Returns {mode, steps, source, steps_kept}. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opHistoryStats>({
        .name = "history_stats",
        .toolbox = "timeline",
        .when = "How much undo history holds",
        .description = "Returns {steps, undoable, redoable, snapshots (project copies held in memory), "
                       "saved_with_project, history_only_media (count of files only history still uses), "
                       "history_only_media_paths (first 20), settings:{mode, steps, source}}. size:true adds "
                       "json_bytes, the history as uncompressed JSON (what a save adds before compression; memory "
                       "use is higher and not measured); it serialises every state, so it is slow on a long history.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListSnapshots>({
        .name = "list_snapshots",
        .toolbox = "timeline",
        .when = "On-disk history JSON files",
        .description = "Snapshots written by take_snapshot. Returns {snapshots:[{hash, short, path, bytes, savedAt}]}.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opRestoreSnapshot>({
        .name = "restore_snapshot",
        .toolbox = "timeline",
        .when = "Reset to a saved JSON",
        .description = "If hash is still on the undo stack, same as undo_to. Otherwise load the on-disk JSON and "
                       "clear the stack (new Origin). Linear — redo history is discarded. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opChanges>({
        .name = "changes",
        .toolbox = "timeline",
        .when = "What changed since a revision",
        .description = "The edits after revision `since` (from inspect or a previous call), oldest first, made in "
                       "the editor or by you, undo/redo included. Each: {revision, source:mcp|ui, kind:edit|undo|redo, "
                       "label, clips:[{id, change:added|removed|changed, track, sequence, fields, from_track, "
                       "split_from}], tracks, assets, settings}; a batch is one entry. Without since, just the "
                       "current revision. more:true: call again from the last revision. The log starts at your "
                       "first call this session and keeps 500 edits; truncated:true (or detail:false on an old "
                       "entry) means some detail is gone: re-read inspect.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDiff>({
        .name = "diff",
        .toolbox = "timeline",
        .when = "Compare two project versions",
        .description = "What differs between two states: clips added, removed or changed (with the fields), "
                       "tracks and assets. from/to: a hash from list_history or take_snapshot (8+ chars) or "
                       "\"head\" (default for to). E.g. check a scripted round, or what undo_to would revert.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opMoveTrack>({
        .name = "move_track",
        .toolbox = "timeline",
        .when = "Change which lane sits above which",
        .description = "Move a track from one index to another; the tracks between them shift. Every track index "
                       "and every track+index clip reference you hold is invalidated — re-read inspect after this.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTrackWaveform>({
        .name = "set_track_waveform",
        .toolbox = "timeline",
        .when = "Toggle the waveform drawing on a lane (cosmetic)",
        .description = "Toggle waveform display on an audio/video track row. Cosmetic — does not affect rendering "
                       "or export.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetTrackHeight>({
        .name = "set_track_height",
        .toolbox = "timeline",
        .when = "Resize a lane",
        .description = "Set the track's row height multiplier, 0.6..4.0. Cosmetic — does not affect "
                       "rendering or export.",
    }));
    ops.append(makeOp<&McpDispatcher::opSelectClip>({
        .name = "select_clip",
        .toolbox = "timeline",
        .when = "Focus one clip",
        .description = "Select exactly one clip, replacing any previous selection. REQUIRED before the "
                       "selection-based ops, which take no clip argument: separate_audio, unlink_audio, link_clips, "
                       "merge_clips, align_clip_left, align_clip_right, copy_selection, cut_selection. "
                       "freeze_frame and paste_at_playhead are playhead-based — seek first, do not select.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearSelection>({
        .name = "clear_selection",
        .toolbox = "timeline",
        .when = "Deselect every clip so selection-based ops stop applying",
        .description = "Clear the clip selection. Selection-based ops fail afterwards until you select again.",
    }));
    ops.append(makeOp<&McpDispatcher::opSelectAllClips>({
        .name = "select_all_clips",
        .toolbox = "timeline",
        .when = "Select every clip before copy_selection or cut_selection",
        .description = "Select every clip on the timeline. Useful before copy_selection or cut_selection.",
    }));
    ops.append(makeOp<&McpDispatcher::opCopySelection>({
        .name = "copy_selection",
        .toolbox = "timeline",
        .when = "Copy to clipboard",
        .description = "Copy the selected clips to the internal clipboard. Acts on the current selection — call "
                       "select_clip or select_all_clips first. Paste with paste_at_playhead.",
    }));
    ops.append(makeOp<&McpDispatcher::opCutSelection>({
        .name = "cut_selection",
        .toolbox = "timeline",
        .when = "Cut to clipboard",
        .description = "Cut the selected clips to the internal clipboard, removing them from the timeline. Acts on "
                       "the current selection — call select_clip or select_all_clips first.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opPasteAtPlayhead>({
        .name = "paste_at_playhead",
        .toolbox = "timeline",
        .when = "Drop the copied/cut clips at the playhead",
        .description = "Paste the internal clipboard at the playhead. Requires an earlier copy_selection or "
                       "cut_selection; returns ok with no effect when the clipboard is empty. Playhead-based — "
                       "seek first; selecting a clip does not change where this lands. Returns {ids:[…], n} of "
                       "the new clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opSeparateAudio>({
        .name = "separate_audio",
        .toolbox = "timeline",
        .when = "Pull a video clip's audio onto its own lane",
        .description = "Detach the audio of the selected video clip onto its own audio track. Acts on the current "
                       "selection — call select_clip first; fails bad_args when nothing separable is selected.",
    }));
    ops.append(makeOp<&McpDispatcher::opUnlinkAudio>({
        .name = "unlink_audio",
        .toolbox = "timeline",
        .when = "Break A/V link",
        .description = "Break the link between paired audio/video clips in the selection so they can be moved and "
                       "trimmed independently. Acts on the current selection — call select_clip first; fails "
                       "bad_args when no linked clips are selected.",
    }));
    ops.append(makeOp<&McpDispatcher::opLinkClips>({
        .name = "link_clips",
        .toolbox = "timeline",
        .when = "Pair clips so they move and trim together",
        .description = "Link two or more selected, currently unlinked clips (typically a video and an audio from "
                       "different media) so they select, move, split and delete together, and trimming one moves the "
                       "others' matching edge by the same amount, while each keeps its own duration and speed. Acts on the current selection — call select_clips first; fails "
                       "bad_args when fewer than two unlinked clips are selected.",
    }));
    ops.append(makeOp<&McpDispatcher::opMakeComposite>({
        .name = "make_composite",
        .toolbox = "timeline",
        .when = "Collapse clips into one composite clip",
        .description = "Move the selected clips (with their linked audio and pinned adjustments) into a new nested "
                       "timeline and put one composite clip in their place, plus a composite item in the bin. "
                       "Acts on the current selection — call select_clips first. Only on the main timeline (one "
                       "level of nesting: not inside a composite or a new_timeline timeline), and "
                       "the selection must not already contain a composite. Optional name (default \"Composite N\"). Returns {clip, sequence, asset}.",
    }));
    ops.append(makeOp<&McpDispatcher::opDissolveComposite>({
        .name = "dissolve_composite",
        .toolbox = "timeline",
        .when = "Turn a composite back into its clips",
        .description = "Release the selected composite clip's inner clips onto the main timeline at their original "
                       "times, cut to the composite's trim, and remove the composite. The composite's own effects, "
                       "transform, fades and keyframes are discarded. Fails when the composite is ramped, reversed "
                       "or not at 1x, and with locked when a locked track would be changed or deleted (a main-timeline "
                       "track the clips land on, or the composite's own timeline when this is its last instance). Acts on the current selection — call select_clip first.",
    }));
    ops.append(makeOp<&McpDispatcher::opOpenComposite>({
        .name = "open_composite",
        .toolbox = "timeline",
        .when = "Edit inside a composite",
        .description = "Open a composite's timeline in its own tab and make it the timeline every other op edits "
                       "(tracks, clips, inspect). Composites are the project's other timelines: the ones "
                       "make_composite collapses clips into and the ones new_timeline starts. Name it by a "
                       "composite clip (clip or track+index), by sequence id, or pass main:true to return to the "
                       "main timeline; close_timeline closes a tab. Export always renders the main timeline. "
                       "Not an undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opListComposites>({
        .name = "list_composites",
        .toolbox = "timeline",
        .when = "Composites, their tabs and which is open",
        .description = "List every composite, which means every timeline besides the main one (from make_composite "
                       "or new_timeline, empty ones included): {sequence, asset, name, duration, open, active}. "
                       "open: its tab is open; active marks the timeline being edited; activeSequence is empty on "
                       "the main timeline. rename_asset({asset, name}) renames one; remove_asset deletes one no "
                       "clip uses.",
        .readOnly = true,
    }));
    ops.append(makeOp<&McpDispatcher::opNewTimeline>({
        .name = "new_timeline",
        .toolbox = "timeline",
        .when = "Start an empty timeline (a Short, alt cut)",
        .description = "Create an empty timeline, as Assets panel \u2192 New timeline does: a composite with one video "
                       "track at the project's canvas size and fps, plus its composite item in the bin. name "
                       "defaults to the first free \"Timeline N\"; names need not be unique, and rename_asset "
                       "renames it later. open (default true) opens its tab and makes it the timeline every other "
                       "op edits (tracks, clips, inspect), as open_composite does; open:false leaves the edited "
                       "timeline as it was. One undo step; redo recreates it without reopening it. It uses the project's canvas, fps and export settings, "
                       "and export_video still renders only the main timeline. Returns {sequence, asset, name, "
                       "activeSequence}.",
    }));
    ops.append(makeOp<&McpDispatcher::opCloseTimeline>({
        .name = "close_timeline",
        .toolbox = "timeline",
        .when = "Close a timeline's tab",
        .description = "Close a composite timeline's tab (sequence from list_composites or new_timeline). When it "
                       "is the timeline being edited, every op goes back to the main timeline. The timeline, its "
                       "clips and its bin item stay; open_composite({sequence}) reopens it. The main timeline has "
                       "no tab. A sequence whose tab isn't open is a no-op (closed:false). Not an undo step, and "
                       "never makes the project unsaved on its own. Returns {closed, activeSequence}.",
    }));
    ops.append(makeOp<&McpDispatcher::opFlattenComposite>({
        .name = "flatten_composite",
        .toolbox = "timeline",
        .when = "Render a composite clip to a video file",
        .description = "Render the composite clip's range to a new video file, add it to the bin and swap the "
                       "clip (and audio separated from it) over to it. Async: returns {started:true}; poll "
                       "export_status. Transparency around the composite's content becomes the project "
                       "background.",
    }));
    ops.append(makeOp<&McpDispatcher::opMergeClips>({
        .name = "merge_clips",
        .toolbox = "timeline",
        .when = "Join adjacent clips, or several subtitle clips into one",
        .description = "Merge the selected adjacent clips on one track back into a single clip. Acts on the current "
                       "selection — select the clips first; fails bad_args when the selection cannot be merged. "
                       "Two or more subtitle clips on one track (select_clips) always merge, gaps allowed: the "
                       "result spans first start to last end, holds every cue, and keeps the earliest clip's "
                       "style and transform. Pass track instead to merge every subtitle clip on that track, "
                       "ignoring the selection.",
    }));
    ops.append(makeOp<&McpDispatcher::opAlignClipLeft>({
        .name = "align_clip_left",
        .toolbox = "timeline",
        .when = "Snap start to zero",
        .description = "Move the selected clip so it starts at 0. Acts on the current selection — call select_clip "
                       "first.",
    }));
    ops.append(makeOp<&McpDispatcher::opAlignClipRight>({
        .name = "align_clip_right",
        .toolbox = "timeline",
        .when = "Snap end to duration",
        .description = "Move the selected clip so it ends at the project duration. Acts on the current selection — "
                       "call select_clip first.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipName>({
        .name = "set_clip_name",
        .toolbox = "timeline",
        .when = "Rename a clip",
        .description = "Set the clip's display name on the timeline. Cosmetic; does not touch the bin asset.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetClipLabel>({
        .name = "set_clip_label",
        .toolbox = "timeline",
        .when = "Tag a clip with a stable label",
        .description = "Set the clip's label (empty clears it): a tag that survives renames, shown in the "
                       "inspector. A split or duplicate gives the copy the next number (intro, intro.2, "
                       "intro.3); the original keeps its label. Find clips by it with find_clips.",
    }));
    ops.append(makeOp<&McpDispatcher::opFindClips>({
        .name = "find_clips",
        .toolbox = "timeline",
        .when = "Search clips by label or name",
        .description = "Clips matching every filter given: label (exact; an unnumbered label also finds its "
                       "numbered copies; \"\" finds unlabelled clips), name (case-insensitive substring), asset, track, kind. Returns "
                       "clips:[{id, track, label, name, kind, start, duration, ...}] in timeline order.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opAddBookmark>({
        .name = "add_bookmark",
        .toolbox = "timeline",
        .when = "Mark a time",
        .description = "Add a bookmark at `at` seconds. Does not return its index — bookmarks are addressed by "
                       "position in inspect({detail:true}).bookmarks, so re-read that before removing or updating.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveBookmark>({
        .name = "remove_bookmark",
        .toolbox = "timeline",
        .when = "Remove a marker by its position in the bookmark list",
        .description = "Remove a bookmark by its position in inspect({detail:true}).bookmarks. Later bookmarks shift "
                       "down one index.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opUpdateBookmark>({
        .name = "update_bookmark",
        .toolbox = "timeline",
        .when = "Move or relabel an existing marker",
        .description = "Update a bookmark's time and/or label. Pass BOTH at and label: an omitted field is read back "
                       "from the existing bookmark, and an out-of-range index is not checked on that path. Verify "
                       "the index against inspect({detail:true}).bookmarks first.",
    }));
    ops.append(makeOp<&McpDispatcher::opGoToBookmark>({
        .name = "go_to_bookmark",
        .toolbox = "timeline",
        .when = "Seek to bookmark",
        .description = "Move the playhead to a bookmark, addressed by its position in "
                       "inspect({detail:true}).bookmarks.",
    }));
    ops.append(makeOp<&McpDispatcher::opBookmarkChapters>({
        .name = "bookmark_chapters",
        .toolbox = "timeline",
        .when = "Import clip chapters as bookmarks",
        .description = "Import embedded container chapters from a timeline video or audio clip into timeline "
                       "bookmarks in one undo step. Returns {added, bookmarks}.",
    }));
    ops.append(makeOp<&McpDispatcher::opFreezeFrame>({
        .name = "freeze_frame",
        .toolbox = "timeline",
        .when = "Hold current frame",
        .description = "Insert a still of the frame under the playhead as a new clip. Uses the playhead, not a clip "
                       "argument and not the selection — seek first. Returns {id, track, index} of the new still.",
    }));
    ops.append(makeOp<&McpDispatcher::opGetCameraState>({
        .name = "get_camera_state",
        .toolbox = "timeline",
        .when = "Read the scene camera's pose at a time",
        .description = "The camera clip covering `at` (default the playhead), or `clip`, as it is posed then, "
                       "keyframes included. Returns {active, at, clip, track, x, y, z, rotationX, rotationY, "
                       "rotation, aimAtTarget, poi:[x,y,z], zoom, focalLength, fov, eye:[x,y,z]}; active:false when "
                       "no camera covers that time. Units: x/y/z (and eye) are the camera's position in the 3D "
                       "world: canvas px from the top-left, y down, +z away from the viewer, so a camera at rest "
                       "has eye [w/2, h/2, -zoom]. rotationX/Y/rotation are pitch/yaw/roll in degrees, right-handed "
                       "in that world and applied yaw first (+rotationX looks up, +rotationY looks toward +x, "
                       "+rotation rolls clockwise on screen); the horizon stays level when roll is 0. With "
                       "aimAtTarget the camera faces poi (a world point, level horizon) and the rotation is an "
                       "extra offset in the camera's own frame. zoom is the distance in px at which the canvas "
                       "fills the frame; focalLength is the same value in mm on a 36 x 24 mm film back and fov the "
                       "vertical field of view in degrees (set zoom, i.e. perspective, to change any of them). "
                       "lens is {depth_of_field, focus_distance, f_stop, near_sharp, far_sharp, fog, fog_color, "
                       "fog_start, fog_density} (set_camera_lens); near_sharp and far_sharp are the depths between "
                       "which the blur stays under half a pixel of a 1080 px frame, far_sharp null for infinity. "
                       "lens_skipped lists the clip ids depth of field and fog leave as they are although the "
                       "camera moves them: flat clips with depth occlusion on, and flat clips whose depth map occludes another. "
                       "Read-only.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetCameraLens>({
        .name = "set_camera_lens",
        .toolbox = "timeline",
        .when = "Set the camera's depth of field or fog",
        .description = "The lens of the camera clip covering `at` (default the playhead), or `clip`. Distances are px "
                       "from the eye along its view. focus_distance, f_stop, fog_start and fog_density are keyframe "
                       "props (focusDistance, fStop, fogStart, fogDensity): a prop that already animates takes a key "
                       "at `at`, otherwise the plain value is written, unless keyframe:true. focus_on is the "
                       "inspector's Focus on: bad_args when that clip's centre is not in front of the camera. One "
                       "undo step. not_found without a camera. Returns {clip, track, index, lens} as get_camera_state "
                       "reports it, plus skipped (get_camera_state's lens_skipped) when depth of field or fog is "
                       "on and leaves clips out.",
    }));
    ops.append(makeOp<&McpDispatcher::opResetCamera>({
        .name = "reset_camera",
        .toolbox = "timeline",
        .when = "Return the scene camera to rest",
        .description = "Clears the camera clip's position, rotation and point of interest, keyframes included, and "
                       "switches aimAtTarget off, and clears the zoom (perspective) back to its default, so it "
                       "looks exactly like no camera. One undo step. `clip` defaults to "
                       "the camera covering the playhead; not_found when there is no camera (add_camera).",
    }));
    ops.append(makeOp<&McpDispatcher::opCameraLookAt>({
        .name = "camera_look_at",
        .toolbox = "timeline",
        .when = "Aim the scene camera at a clip or point",
        .description = "Turns the camera in place (its eye stays put) so `target` lands at the canvas centre with a "
                       "level horizon: rotationX/rotationY are set and the roll is reset to 0; zoom is kept. With "
                       "aimAtTarget:true the camera instead stays locked on the target (a two-node camera): the "
                       "point of interest is written (anchorX/Y/Z) and the rotation offset cleared; aimAtTarget:false "
                       "switches that off again. "
                       "target is a clip id (its centre in the 3D world, including z; transform-layer parents "
                       "are ignored) or a world point {x,y,z} in canvas px from the top-left (y down, +z away "
                       "from the viewer; z defaults to 0). `at` (default the playhead) is where the aim is "
                       "computed and, with keyframe:true, where keys are written; a property that is already "
                       "animated always takes a key, otherwise the plain value is written (like set_transform). "
                       "One undo step. Returns the new pose and eye. Needs a camera: add_camera first. For a path "
                       "over several keys, write the eye with set_keyframes and interpolation \"smooth\".",
    }));
    ops.append(makeOp<&McpDispatcher::opCameraMove>({
        .name = "camera_move",
        .toolbox = "timeline",
        .when = "Animate a classic camera move",
        .description = "Writes a start and an end keyframe on the camera props the move changes, from the pose "
                       "at `start`; one undo step. Moves and `amount` (default): dolly_in/dolly_out along the view "
                       "direction (px, 300); truck_left/truck_right sideways (px, 200); crane_up/crane_down "
                       "(px, 200); pan_left/pan_right and tilt_up/tilt_down turn the camera in place (degrees, 20 and "
                       "15); orbit_left/orbit_right circle `target` about the vertical axis while keeping it "
                       "centred (degrees, 45; target is a clip id or {x,y,z} world point, default the canvas "
                       "centre); push_in/pull_out zoom the lens in or out (zoom x(1+amount) or x(1-amount), a "
                       "fraction 0..0.9, default 0.35) without moving the eye; use dolly to "
                       "move closer. Orbit keys interpolate pose linearly, so an orbit past ~90 degrees is a "
                       "chord rather than an arc; split it. easing is ease (default) or linear. start..end must "
                       "lie inside the camera clip (default: the one covering `start`). Needs add_camera first.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetLight>({
        .name = "set_light",
        .toolbox = "timeline",
        .when = "Change a light: type, colour, brightness, place",
        .description = "Changes the given fields of a light clip and leaves the rest. position and target are in the "
                       "light's own space, which is the canvas unless a transform layer covers its track. intensity, "
                       "range, cone, position and target follow set_transform's rule: a property that is already "
                       "animated (or autoKey on) takes a key at `at`, otherwise the plain value. One undo step. Returns "
                       "{clip, track, index, light}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetEnvironment>({
        .name = "set_environment",
        .toolbox = "timeline",
        .when = "Change what surrounds the 3D clips",
        .description = "Changes the given fields of an environment clip and leaves the rest. intensity and rotation follow "
                       "set_transform's rule: a property that is already animated (or autoKey on) takes a key at `at`, "
                       "otherwise the plain value. rig and file replace each other. One undo step. Returns {clip, track, "
                       "index, environment:{rig, intensity, rotation, file?, loading?}}.",
    }));
    ops.append(makeOp<&McpDispatcher::opLightLookAt>({
        .name = "light_look_at",
        .toolbox = "timeline",
        .when = "Aim a light at a clip or point",
        .description = "Turns the light in place towards `target`: a clip id (its centre, transform layers included) or "
                       "a point {x,y,z} in the light's own space (canvas px, y down, +z away from the viewer; z defaults "
                       "to 0). With aim_at_target on (the default) its target anchorX/anchorY/anchorZ is written and the "
                       "rotation offset cleared, otherwise rotationX/rotationY. The aim does not follow a clip that "
                       "moves later. `at` and keyframe work as in camera_look_at. bad_args on a point light, which "
                       "shines every way. One undo step. Returns {clip, track, index, light}.",
    }));
    ops.append(makeOp<&McpDispatcher::opGetSceneLights>({
        .name = "get_scene_lights",
        .toolbox = "timeline",
        .when = "Read the lights that shine at a time",
        .description = "The light clips on at `at` (default the playhead), topmost first, which is also the order of "
                       "preference when there are too many. Returns {at, lights:[{clip, track, index, light:{type, "
                       "color, intensity, range, cone, position:[x,y,z], aim_at_target, target:[x,y,z], "
                       "direction:[x,y,z], casts_shadow, shadow_area}, over_limit?, has_shadow, shadow_over_limit?, "
                       "warnings?, parented?}], limits:{lights, shadows}, environment?:{clip, "
                       "track, index, rig, intensity, rotation, file?, loading?, warnings?, parented?}}. Values are as animated at that time, "
                       "fades included in intensity, in the light's own space before the transform layers in parented. "
                       "over_limit: gives no light. has_shadow: holds one of the shadow places. shadow_over_limit: wants "
                       "one but the lights above it have them all. limits are this device's: an export made on a phone "
                       "can differ from a desktop's. warnings say why a light or its shadow is missing. Read-only.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetRipple>({
        .name = "set_ripple",
        .toolbox = "timeline",
        .when = "Ripple delete and trim",
        .description = "Project setting. When on, deleting or shortening a clip pulls later clips on that track "
                       "left to close the hole. Off (default): every delete leaves a gap. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opCloseGap>({
        .name = "close_gap",
        .toolbox = "timeline",
        .when = "Close one hole on a track",
        .description = "Shift every clip on `track` that starts at or after `at` left by the width of the gap "
                       "whose left edge is `at` (typically the end of the preceding clip, or 0 for the hole before "
                       "the first clip, which moves the track to the start of the timeline). Linked A/V partners "
                       "follow. With overlap off this is how you delete without leaving a hole, or how you put an "
                       "intro at the front: place then close_gap behind. When moving several clips toward zero with "
                       "overlap off, sequence back-to-front or each move is pushed into the clip ahead. "
                       "With all_tracks:true, every track that is empty over the gap closes it too, so unlinked "
                       "audio, titles and layers keep their timing. A track with a clip in the gap stays (with the "
                       "tracks linked to it), as does a locked track. The reply lists moved_tracks, "
                       "skipped_tracks:[{track, reason: clip_in_gap|locked|linked, blocker}] and moved:[{id, start}]. "
                       "Refused (nothing changes) when this track's own group cannot close, or when it is an "
                       "adjustment track. `at` within a millisecond of a clip's end counts as that end.",
    }));
    ops.append(makeOp<&McpDispatcher::opCloseGaps>({
        .name = "close_gaps",
        .toolbox = "timeline",
        .when = "Close every hole on a track",
        .description = "Close every gap on `track` within [from, to] (seconds; default the whole track) in one undo "
                       "step: the hole before the first clip and each hole between clips, latest first. Later "
                       "clips move left, together with every track joined to this one by linked clips, so A/V "
                       "stays in sync. A gap that a clip on such a track sits in (or whose close would drag "
                       "an earlier linked clip along, or past 0) is left open and listed in skipped with that clip; "
                       "a locked track or an adjustment track refuses the op. Returns closed:[{at, width}] and "
                       "skipped:[{at, width, blocker}] at their positions before the op, and moved:[{id, start}]. "
                       "all_tracks:true closes each gap on every track that is empty over it as well; moved_tracks "
                       "and skipped_tracks:[{track, at, reason, blocker}] are added to the reply.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSnap>({
        .name = "set_snap",
        .toolbox = "timeline",
        .when = "Turn magnetic snapping on or off",
        .description = "Editor snap-to-clips/beats/bookmarks. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opSelectClips>({
        .name = "select_clips",
        .toolbox = "timeline",
        .when = "Select several clips",
        .description = "Replace the selection with the given clips (UUIDs). Linked A/V partners are included.",
    }));
}

} // namespace drift::mcp
