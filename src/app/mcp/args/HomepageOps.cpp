#include "app/mcp/args/HomepageArgs.h"
#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/tools/McpCatalog.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::CaptureView>
{
    using enum drift::mcp::CaptureView;
    static constexpr auto value = glz::enumerate(program, editor3d);
};

template <>
struct glz::meta<drift::mcp::FrameSample>
{
    using enum drift::mcp::FrameSample;
    static constexpr auto value = glz::enumerate(changes, uniform, scenes);
};

template <>
struct glz::meta<drift::mcp::FrameReturn>
{
    using enum drift::mcp::FrameReturn;
    static constexpr auto value = glz::enumerate("inline", inline_, "path", path);
};

template <>
struct glz::meta<drift::mcp::FramesArgs>
{
    using T = drift::mcp::FramesArgs;
    static constexpr auto modify = glz::object("return", &T::return_);
};

template <>
struct glz::json_schema<drift::mcp::CatalogArgs>
{
    schema brief{.description = "Op names only, no when hints"};
    schema guide{.description = "Include the agent guide prose"};
    schema endpoints{.description = "Include the pinned HTTP endpoints"};
};

template <>
struct glz::json_schema<drift::mcp::ToolboxArgs>
{
    schema name{.description = "Toolbox name"};
    schema ops{.description = "Only these ops, from any toolbox; name is then optional"};
};

template <>
struct glz::json_schema<drift::mcp::SearchArgs>
{
    glz::schema q{.description = "Keywords, space separated"};
    glz::schema limit{.description = "Max hits", .defaultValue = int64_t(8), .minimum = 1.0, .maximum = 50.0};
    glz::schema schema{.description = "Inline inputSchema when ≤3 hits"};
};

template <>
struct glz::json_schema<drift::mcp::InspectArgs>
{
    schema clips{.description = "Include per-clip rows under tracks[].items"};
    schema detail{.description = "Expand rows to the full clip map with kind-irrelevant and default-valued "
                                 "fields omitted. Combine with clips=true."};
    schema verbose{.description = "With detail=true, return every field of the clip map, defaults included"};
    schema cues{.description = "Include subtitleCues on clip rows without requiring detail. Use this for an "
                               "hour-long transcript index."};
    schema clip{.description = "Clip uuid: return only that clip's detail row (implies clips and detail)"};
    schema track{.description = "Track index: return only that track"};
    schema since{.description = "Revision from a prior inspect; returns {unchanged:true} when current (not with "
                                "dirty_detail)"};
    schema tracks{.description = "Return only these tracks (other tracks are left out of tracks[]; empty = all)"};
    schema fields{.description = "Clip rows keep only these keys (id always stays; empty = all), e.g. "
                                 "[\"start\",\"duration\",\"name\"]: a smaller reply for a big timeline"};
    schema dirty_detail{.description = "Add dirty_detail: what the unsaved changes are, vs the saved file. "
                                       "timeline:true with the clips/tracks/assets that differ, or only other "
                                       "(track_view, work_area, bookmarks, sequence_tabs, project_info); "
                                       "unknown:true if unsaved with no named difference."};
};

template <>
struct glz::json_schema<drift::mcp::ApplyOpArgs>
{
    schema tool{.description = "Toolbox op name, e.g. place_clip"};
    schema args{.description = "That op's arguments, per its inputSchema from toolbox"};
};

template <>
struct glz::json_schema<drift::mcp::ApplyArgs>
{
    schema ops{.description = "Sequential operations", .minItems = 1};
    schema history{.description = "false: no undo step of its own, for scripted batches. The changes join the "
                                  "newest undo step (undone and redone with it), and undone steps are dropped",
                   .defaultValue = true};
    schema atomic{.description = "true: all or nothing. If an op fails, the project is put back as it was (no "
                                 "undo step, rolled_back:true; selection and playhead too). Only project edits "
                                 "are allowed: ops whose effects reach outside it (imports, saves, exports, "
                                 "files, clipboards, presets, settings, history, playback, background work, "
                                 "another project) are refused up front",
                  .defaultValue = false};
    schema dry_run{.description = "true: run nothing; check each op's args and the clips, assets and tracks it "
                                  "names (not each op's own rules, such as move_clip needing one of "
                                  "at/before/after, or slip_clip one of by/in). {ok:true, dry_run, n}, or "
                                  "{ok:false, error:\"dry_run_failed\", problems:[{i, tool, error, detail}]}. An "
                                  "id an earlier op would create reads as not_found",
                   .defaultValue = false};
};

template <>
struct glz::json_schema<drift::mcp::CaptureArgs>
{
    schema at{.description = "Timeline seconds (default: playhead)"};
    schema full{.description = "Full-res PNG on disk instead of inline JPEG"};
    schema path{.description = "Absolute .png path to write to (its folder must exist; not a symlink); a file "
                               "instead of inline JPEG, full-res only with full:true (else 1280px long edge)"};
    schema overwrite{.description = "Replace an existing file at path (default false: fails with exists)"};
    schema view{.description = "program is the composition; editor3d is the preview's free 3D viewpoint",
                .defaultValue = std::string_view("program")};
};

template <>
struct glz::json_schema<drift::mcp::FramesArgs>
{
    schema start{.description = "Range start seconds (default: work area or 0)"};
    schema end{.description = "Range end seconds (default: work area or timeline end)"};
    schema at{.description = "Exact times to render, max 20; overrides sample"};
    schema n{.description = "Tiles to keep", .defaultValue = int64_t(12), .minimum = 1.0, .maximum = 20.0};
    schema sample{.description = "changes keeps visually distinct frames; uniform spaces them evenly; scenes uses "
                                 "detect_scenes thumbnails",
                  .defaultValue = std::string_view("changes")};
    schema min_change{.description = "changes only: dHash bits (0..64) a frame must differ from the last kept "
                                     "frames by; in-shot motion scores ~5-10, a cut 30+",
                      .defaultValue = int64_t(12),
                      .minimum = 0.0,
                      .maximum = 64.0};
    schema cols{.description = "Grid columns; 0 = auto (3 when n ≤ 6, else 4)", .minimum = 0.0, .maximum = 8.0};
    schema tile{.description = "Tile width in pixels; 0 = auto so the sheet fits one vision image",
                .minimum = 0.0,
                .maximum = 720.0};
    schema label{.description = "Burn the time into each tile", .defaultValue = true};
    schema return_{.description = "inline JPEG in the reply, or path to a JPEG in this session's agent-image "
                                  "cache folder (deleted when Drift quits, or swept after a day if it crashed)",
                   .defaultValue = std::string_view("inline")};
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ActivityArgs>
{
    schema start{.description = "Range start seconds (default: work area or 0)"};
    schema end{.description = "Range end seconds (default: work area or timeline end)"};
    schema samples{.description = "Frames to score across the range",
                   .defaultValue = int64_t(200),
                   .minimum = 8.0,
                   .maximum = 600.0};
    schema peaks{.description = "How many of the strongest content peaks to list",
                 .defaultValue = int64_t(8),
                 .minimum = 0.0,
                 .maximum = 30.0};
    schema audio{.description = "Include the audio lane", .defaultValue = true};
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

namespace drift::mcp {

namespace {

QJsonObject catalogOp(const CatalogArgs &args)
{
    return catalogPayload(args);
}

QJsonObject toolboxOp(const ToolboxArgs &args)
{
    QStringList only;
    for (const QString &op : args.ops.value_or(std::vector<QString>()))
        only.append(op);
    return toolboxPayload(args.name.value_or(QString()), only);
}

QJsonObject searchOp(const SearchArgs &args)
{
    return searchOps(args.q, args.limit.value_or(8), args.schema.value_or(false));
}

} // namespace

const QList<RegisteredOp> &homepageOps()
{
    static const QList<RegisteredOp> k = [] {
        QList<RegisteredOp> ops;
        ops.append(makeOp<&catalogOp>({
            .name = "catalog",
            .description = "When: Start here. Returns every toolbox with its ops as \"name — when\" one-liners plus "
                           "limitations (~3k tokens). brief:true = op names only; guide:true adds the agent guide; "
                           "endpoints:true adds the pinned HTTP endpoints. Next: toolbox({name}) or toolbox({ops}) "
                           "for schemas, or search({q}) to jump straight to an op.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&toolboxOp>({
            .name = "toolbox",
            .description = "When: Load schemas. Returns full JSON schemas for one toolbox's ops (name), or for just "
                           "the named ops from any toolbox (ops). Then call those ops via apply.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&McpDispatcher::opInspect>({
            .name = "inspect",
            .description = "When: Read state. Summary: revision, name, w, h, fps, dur, playhead, playing, overlap, "
                           "clips (count), tracks, assets, path, dirty, background, export {active, progress}, "
                           "selection (absent when none), open_sequence (the composite timeline being edited; absent on the main timeline), "
                           "undo {can, canRedo, depth, index, hash (12-char)}, "
                           "work_in/work_out when set. clips=true adds compact rows under tracks[].items; "
                           "cues=true adds subtitleCues to them. detail=true expands rows to the full clip map "
                           "(effects, mask, fade, speed, keyframes, stabilize*, ...) minus what the kind cannot "
                           "use or still sits at its default: an absent boolean is false; transform "
                           "{positionX,positionY,scaleX,scaleY,frameW,frameH,box:{x,y,w,h derived},rotation,opacity} is always present (values at the playhead) and "
                           "animated lists the keyframed properties. verbose=true returns every field. "
                           "clip=<uuid> returns just that clip (detail on); track=<n> just that track, tracks=[n,...] just those; "
                           "fields=[...] trims clip rows to those keys plus id. "
                           "Async jobs appear under jobs {package|subtitleGen|reverseRender|sceneDetect|downloads} only while "
                           "active, and jobs.list holds get_job's records; beats only once analysed. since=<revision> returns {unchanged:true, revision}.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&McpDispatcher::opApply>({
            .name = "apply",
            .description = "When: Mutate. Runs ops in order and stops at the first failure. Not atomic unless atomic:true — ops before the failure stay applied; the reply is {ok:false, error:\"apply_failed\", stopped:<index>, tool, failed:<that op's error>, done:[results of the ops before it]}. On success: {ok:true, n, done}. Successful mutations collapse into a single undo step labelled from the op names (with history:false, into the newest existing step instead), except the ops listed in catalog.limitations (import, save, playback, export, view-state toggles including set_beat_layers), which undo cannot revert. Only toolbox ops go here — catalog, toolbox, search, inspect, capture, frames, activity, and apply itself return unknown_op, so call those directly. Each op's args are read strictly against its schema: a wrong type, an unknown key, a missing required key or a value out of range is bad_args. An ops array cannot reference an id produced earlier in the same batch — end the batch after set_speed_curve or any op that mints a clip id you need next.",
        }));
        ops.append(makeOp<&McpDispatcher::opCapture>({
            .name = "capture",
            .description = "When: Verify visually. Still of the composition at `at`, defaulting to the playhead. Pauses playback first. By default returns an inline JPEG scaled to a 1280px long edge plus {at, w, h, full}; full=true instead writes a full-resolution PNG to this session's agent-image cache folder (not the project; deleted when Drift quits, or swept after a day if it crashed; import_media copies such a file into the project) and returns its path in the reply; path:\"/abs/file.png\" writes it there instead, refusing an existing file unless overwrite:true. beyond_end:true and dur are added when `at` is past the end of the timeline. view:\"editor3d\" instead renders the preview's free 3D viewpoint (the one set_preview_view moves; the overview if never placed) with the scene camera and stage drawn in it, and adds view to the reply. Cannot be used inside apply.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&McpDispatcher::opFrames>({
            .name = "frames",
            .description = "When: See many moments at once. One contact-sheet image of the timeline (or of one clip) "
                           "instead of repeated capture calls — about the cost of a single capture. sample:changes "
                           "(default) hashes candidate frames and keeps only the ones that look different; uniform "
                           "spaces n evenly; scenes uses detect_scenes thumbnails; at:[…] renders exact times. Every "
                           "tile has its time burned in AND listed in frames[].t, with diff = how different it is from "
                           "the previous kept tile (in-shot motion ~5-10, a cut 30+). Times are timeline seconds, or source "
                           "seconds when clip/track+index is given (tl is then the timeline time). On the timeline "
                           "(at, uniform, changes), each row also names what shows there: clip (the topmost footage: "
                           "video or composite, or an image with no video under it; on a track, the clip that started "
                           "first), its track, src (the source time, for video), over:[ids] (titles, shapes, logos above "
                           "it) and, inside a transition, with:{clip, side, transition, progress} (the other side, incoming "
                           "or outgoing; progress 0 all outgoing, 1 all incoming); with no footage there, clip is the topmost clip. With scenes, clip is the clip the "
                           "shot was scanned from. Tiles past the "
                           "end of the material render black and carry beyond_end:true. Cannot run inside "
                           "apply. Follow up with capture({at}) for a full-size look.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&McpDispatcher::opActivity>({
            .name = "activity",
            .description = "When: Find where something happens before looking at it. A cheap text profile over a "
                           "range: per-sample content change (0..255, the same scale as detect_scenes.threshold 27), "
                           "motion fraction and audio level (0..1), plus the strongest peaks. At coarse steps a fast "
                           "pan scores like a cut, so these are peaks, not cuts — confirm with frames({at:[…]}). "
                           "Timeline space by default, source space with clip/track+index. Cannot run inside apply.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&searchOp>({
            .name = "search",
            .description = "When: You know what you want but not the op name. Find an op by keyword: effects, "
                           "transitions, keyframes, animation, subtitles, captions, transcribe, beats, tempo, scenes, "
                           "shots, silence, loudness, mask, fade, speed, reverse, crop, resize, export, render, "
                           "import, undo, history, bookmark, stabilize, denoise, faces, emoji, fonts, shapes, lottie, glb, model3d, "
                           "stickers, multicam, gradient, glow, neon, style pack, look, rotation, stock, marketplace. Scores op names, toolbox, when hints, descriptions and argument names; "
                           "returns hits:[{name, toolbox, when, args, required}]. schema:true inlines inputSchema when "
                           "there are ≤3 hits, so you can go straight to apply.",
            .readOnly = true,
            .idempotent = true,
        }));
        return ops;
    }();
    return k;
}

} // namespace drift::mcp
