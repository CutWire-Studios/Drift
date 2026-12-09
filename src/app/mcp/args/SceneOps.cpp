#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/SceneArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::SceneSort>
{
    using enum drift::mcp::SceneSort;
    static constexpr auto value = glz::enumerate(time, score);
};

template <>
struct glz::json_schema<drift::mcp::DetectScenesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema threshold{.description = "Sensitivity on a mean-HSV-delta scale. Lower finds more cuts. The engine still "
                                    "falls back to an adaptive threshold when this one finds implausibly little on "
                                    "flat or graded footage",
                     .defaultValue = 27.0,
                     .minimum = 4.0,
                     .maximum = 100.0};
    schema min_scene{.description = "Shortest shot to emit, in seconds", .defaultValue = 0.5};
    schema with_objects{.description = "Also label each shot with the objects in it. Slower; needs the object-model "
                                       "addon",
                        .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::ListScenesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema label{.description = "Keep only shots containing this object class (needs with_objects)"};
    schema min_score{.description = "Drop shots scoring below this", .defaultValue = 0.0, .minimum = 0.0, .maximum = 1.0};
    schema sort{.description = "time = in order; score = most active first", .defaultValue = std::string_view("time")};
    schema limit{.description = "Return at most this many shots", .defaultValue = int64_t(200)};
};

template <>
struct glz::json_schema<drift::mcp::DescribeClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema top{.description = "How many of the highest-scoring shots to include", .defaultValue = int64_t(5)};
};

template <>
struct glz::json_schema<drift::mcp::FindScenesArgs>
{
    schema label{.description = "Keep only shots containing this object class"};
    schema min_score{.description = "Drop shots scoring below this", .defaultValue = 0.0, .minimum = 0.0, .maximum = 1.0};
    schema track{.description = "Restrict to clips on this track index"};
    schema limit{.description = "Return at most this many shots", .defaultValue = int64_t(50)};
};

template <>
struct glz::json_schema<drift::mcp::SplitOnScenesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema min_gap{.description = "Skip a cut that would leave a piece shorter than this many seconds",
                   .defaultValue = 0.1};
    schema min_score{.description = "Only cut at boundaries opening a shot that scores at least this",
                     .defaultValue = 0.0,
                     .minimum = 0.0,
                     .maximum = 1.0};
};

template <>
struct glz::json_schema<drift::mcp::BookmarkScenesArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema min_score{.description = "Only mark boundaries opening a shot that scores at least this",
                     .defaultValue = 0.0,
                     .minimum = 0.0,
                     .maximum = 1.0};
    schema label{.description = "Only mark shots containing this object class"};
    schema prefix{.description = "Bookmark label prefix; the shot number is appended",
                  .defaultValue = std::string_view("Scene")};
};

template <>
struct glz::json_schema<drift::mcp::SetSceneThresholdArgs>
{
    schema threshold{.description = "Sensitivity; lower finds more cuts", .minimum = 4.0, .maximum = 100.0};
};

namespace drift::mcp {

void addSceneOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opDetectScenes>({
        .name = "detect_scenes",
        .toolbox = "scene",
        .when = "Find the shots in a clip",
        .description = "Scan a video clip for shot boundaries and rank each shot by how much is happening. "
                       "ASYNC: returns {started:true} immediately — poll inspect({detail:true}).jobs.sceneDetect "
                       "{active, progress, status} until active is false, then read the result with "
                       "list_scenes or describe_clip. Returns {cached:true} instead when this clip and these "
                       "settings were already scanned, in which case the result is ready at once.\n"
                       "Unlike detect_beats, the analysis does NOT go stale on edits: it describes the source "
                       "file, is cached against that file's timestamp, and survives edits, undo and reload. "
                       "Re-trimming the clip does change the scanned range, so that scans afresh.\n"
                       "with_objects needs the object-model addon; without it the op fails with a message "
                       "naming what to install.",
    }));
    ops.append(makeOp<&McpDispatcher::opListScenes>({
        .name = "list_scenes",
        .toolbox = "scene",
        .when = "Read shots; sort:score for a highlight reel",
        .description = "The shots found by detect_scenes, as {scenes:[{index, start, end, duration, "
                       "timeline_start, timeline_end, motion, loudness, objects, score, labels}]}. start/end "
                       "are seconds into the SOURCE file; timeline_start/timeline_end are the same moments on "
                       "the timeline, already mapped through the clip's trim, speed and reverse — use those to "
                       "seek or cut. score is 0..1 and combines motion, loudness and objects. thumb/timeline_thumb "
                       "is each shot's representative frame.\n"
                       "Pass clip (or track+index) for any clip that has been scanned; without one it reads the "
                       "last scanned clip. Fails not_found for a clip that was never scanned.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opDescribeClip>({
        .name = "describe_clip",
        .toolbox = "scene",
        .when = "What is this footage",
        .description = "One-call summary of the analysed clip, for forming an impression without walking every "
                       "shot. Returns {clip, duration, scenes (count), cuts, shortest, longest, mean_score, objects_scanned, "
                       "labels:[{name, scenes, seconds}] and top:[the highest-scoring shots]}. labels is empty "
                       "unless detect_scenes ran with_objects.\n"
                       "Pass clip (or track+index) for any clip that has been scanned; without one it reads the "
                       "last scanned clip. Fails not_found for a clip that was never scanned.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opFindScenes>({
        .name = "find_scenes",
        .toolbox = "scene",
        .when = "Search shots across the timeline",
        .description = "Search every clip that has a cached analysis, not just the one last scanned — the op "
                       "for gathering material: \"every shot with a person in it, best first\". Returns "
                       "{scenes:[{clip, index, start, end, timeline_start, timeline_end, score, labels}]} "
                       "sorted by score descending.\n"
                       "Only clips already scanned by detect_scenes are searched; unscanned clips are listed "
                       "in unscanned:[clip ids] so you know what you are missing.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSplitOnScenes>({
        .name = "split_on_scenes",
        .toolbox = "scene",
        .when = "Cut at every shot boundary",
        .description = "Split one clip at every detected shot boundary strictly inside it. Requires "
                       "detect_scenes on that clip first. Cuts run back to front so the clip id you passed "
                       "stays valid throughout; it ends up naming the FIRST piece. Returns clips (all "
                       "resulting ids in timeline order, including the original) and at (the timeline times "
                       "actually cut). One undo step however many cuts it makes. min_gap drops cuts that would "
                       "leave a sliver.",
    }));
    ops.append(makeOp<&McpDispatcher::opBookmarkScenes>({
        .name = "bookmark_scenes",
        .toolbox = "scene",
        .when = "Mark the shots",
        .description = "Write the detected shot boundaries into the project as bookmarks, which survive "
                       "re-analysis and show on the timeline ruler. Requires detect_scenes first. Returns "
                       "{added, at:[timeline seconds]}. One undo step.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSceneThreshold>({
        .name = "set_scene_threshold",
        .toolbox = "scene",
        .when = "Tune shot detection",
        .description = "Persist the default scene-detect sensitivity (4–100, lower finds more cuts).",
    }));
    ops.append(makeOp<&McpDispatcher::opClearScenes>({
        .name = "clear_scenes",
        .toolbox = "scene",
        .when = "Drop the shot index",
        .description = "Clear the in-memory scene analysis.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCancelSceneDetection>({
        .name = "cancel_scene_detection",
        .toolbox = "scene",
        .when = "Stop a scene scan",
        .description = "Cancel an in-flight detect_scenes. Returns ok even when nothing was running.",
    }));
}

} // namespace drift::mcp
