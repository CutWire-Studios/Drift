#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/PlaybackArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::SeekArgs>
{
    schema at{.description = "Seconds; clamped to the project duration"};
};

template <>
struct glz::json_schema<drift::mcp::SetWorkAreaArgs>
{
    schema in{.description = "In point seconds"};
    schema out{.description = "Out point seconds; must be greater than in"};
};

template <>
struct glz::json_schema<drift::mcp::BakeRangeArgs>
{
    schema from{.description = "Start, main-timeline seconds (>= 0)", .minimum = 0.0};
    schema to{.description = "End seconds; must be greater than from"};
};

template <>
struct glz::json_schema<drift::mcp::RebakeArgs>
{
    schema id{.description = "Bake id from list_bakes"};
    schema stale{.description = "Every stale bake instead of one id"};
};

template <>
struct glz::json_schema<drift::mcp::DeleteBakeArgs>
{
    schema id{.description = "Bake id from list_bakes"};
    schema all{.description = "Every bake"};
};

template <>
struct glz::json_schema<drift::mcp::SetLoopWorkAreaArgs>
{
    schema enabled{.description = "Loop the work area"};
};

namespace drift::mcp {

void addPlaybackOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSeek>({
        .name = "seek",
        .toolbox = "playback",
        .when = "Jump the playhead",
        .description = "Move the playhead to `at` seconds and return the clamped position. Worth doing before ops "
                       "that read the playhead: set_transform, capture, split_clip, freeze_frame, "
                       "upsert_subtitle_cue, paste_at_playhead, and any add_* with `at` omitted.",
    }));
    ops.append(makeOp<&McpDispatcher::opPlay>({
        .name = "play",
        .toolbox = "playback",
        .when = "Let the timeline run (loops the work area if set)",
        .description = "Start playback from the current playhead, looping over the work area when one is set. "
                       "Playback moves the playhead, which changes where playhead-based ops land — pause before "
                       "editing. Returns {playing}.",
    }));
    ops.append(makeOp<&McpDispatcher::opPause>({
        .name = "pause",
        .toolbox = "playback",
        .when = "Freeze the playhead before playhead-based edits",
        .description = "Pause playback, leaving the playhead where it stopped. Returns {playing}. capture pauses "
                       "on its own.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetWorkArea>({
        .name = "set_work_area",
        .toolbox = "playback",
        .when = "Set the In/Out range",
        .description = "Set the In/Out work area, used for loop playback and for export_video's work_area option. "
                       "out must be greater than in, else bad_args. Read it back from inspect as work_in/work_out, "
                       "which are absent when no work area is set.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearWorkArea>({
        .name = "clear_work_area",
        .toolbox = "playback",
        .when = "Clear the In/Out range",
        .description = "Remove the In/Out work area. Afterwards export_video with work_area:true fails bad_args, "
                       "and inspect stops reporting work_in/work_out.",
    }));
    ops.append(makeOp<&McpDispatcher::opListBakes>({
        .name = "list_bakes",
        .toolbox = "playback",
        .when = "See pre-rendered ranges and which went stale",
        .description = "List the range bakes: stretches of the main timeline rendered once into the app's cache so "
                       "the preview plays them smoothly (Video menu > Bakes in the app). Returns {bakes:[{id, start, "
                       "end, state, bytes, quality, width, height, progress?}], n, stale, busy, progress?, queued, "
                       "file_bytes, quality} by start. A bake is the whole picture, every track. state is fresh, "
                       "stale (something drawn under it changed since: a clip, transition or track, the canvas, or "
                       "a source file; undoing the edit makes it fresh again) or baking; the running bake is the "
                       "row id \"pending\" until its first frames land. bytes counts the GOPs a bake is first to "
                       "hold, so a split piece can read 0. Staleness is re-checked on every call. A "
                       "stale bake still plays in the preview (unless the canvas size or fps changed); export_video renders its range live unless bakes:\"all\"; "
                       "capture and frames always render live. quality is the preset new bakes get (compact, "
                       "balanced, high; the user picks it in the Bakes dialog). Bakes aren't part of the project: "
                       "not saved with it, not undoable, never dirty it.",
        .readOnly = true,
    }));
    ops.append(makeOp<&McpDispatcher::opBakeRange>({
        .name = "bake_range",
        .toolbox = "playback",
        .when = "Pre-render a heavy stretch so playback stays smooth",
        .description = "Queue a bake of main-timeline seconds [from, to), widened to whole frames and cut at the "
                       "timeline's end, at the user's bake quality. The work area is left alone. Async: returns "
                       "{start, end, busy, queued} at once; wait_idle({kinds:[\"bake\"]}) or poll list_bakes. Bakes "
                       "run one at a time, and starting one pauses playback; the same range twice is queued once. "
                       "A new bake replaces what older bakes hold under it (they are trimmed, or split into a piece "
                       "with a new id). bad_args when the range holds no frame, and while a composite is open "
                       "(bakes are of the main timeline: open_composite({main:true}) first); io_error when the "
                       "cache file can't be opened. Not undoable; the project is not changed.",
    }));
    ops.append(makeOp<&McpDispatcher::opRebake>({
        .name = "rebake",
        .toolbox = "playback",
        .when = "Re-render a stale bake, or every stale one",
        .description = "Bake bake id's range again (any state), or every stale bake with stale:true, at the user's "
                       "bake quality. Pass one of id or stale. The new bake gets a new id: read list_bakes once it's "
                       "done. Async like bake_range: returns {start, end} for id or {n} (stale bakes queued, or already queued) for "
                       "stale, plus {busy, queued}. conflict while a bake runs or waits (wait_idle or cancel_bake "
                       "first). not_found for an unknown id, \"pending\" included; bad_args when the bake now lies "
                       "past the timeline's end; io_error when the cache can't be opened. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opDeleteBake>({
        .name = "delete_bake",
        .toolbox = "playback",
        .when = "Drop a bake, or all of them, to free cache space",
        .description = "Delete bake id, or every bake with all:true; playback and export render that range live "
                       "again. The project is not changed and only the bake cache is touched (its space is reused by "
                       "later bakes). With id: conflict while a bake runs (cancel_bake or "
                       "wait_idle({kinds:[\"bake\"]}) first). all:true also stops the running bake and empties the "
                       "queue; then pending:true, and the bakes go once it has stopped. Returns {deleted:[ids as of the call], "
                       "pending?, busy, queued}. Not undoable.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opCancelBake>({
        .name = "cancel_bake",
        .toolbox = "playback",
        .when = "Stop the running bake and empty the queue",
        .description = "Stop the running bake and empty the queue. The frames it baked so far stay, as a shorter "
                       "bake. Returns {cancelled, busy, queued}: cancelled is false when nothing ran or waited. The "
                       "bake stops shortly after; wait_idle({kinds:[\"bake\"]}) to be sure.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetLoopWorkArea>({
        .name = "set_loop_work_area",
        .toolbox = "playback",
        .when = "Loop the In/Out range",
        .description = "When on, playback loops over the work area. Not undoable.",
    }));
}

} // namespace drift::mcp
