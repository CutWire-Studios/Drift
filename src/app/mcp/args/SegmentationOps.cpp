#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/SegmentationArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::SegmentationOutput>
{
    using enum drift::mcp::SegmentationOutput;
    static constexpr auto value = glz::enumerate(adjustment, clips, mask);
};

template <>
struct glz::meta<drift::mcp::SegmentationBackend>
{
    using enum drift::mcp::SegmentationBackend;
    static constexpr auto value = glz::enumerate(sam2, rvm);
};

namespace {
constexpr const char *kOutputDescription =
    "adjustment adds the cutout as a mask layer on the clip's own lane, leaving the clip itself untouched. "
    "clips and mask are older spellings of the same thing, kept working.";
constexpr const char *kBackendDescription =
    "sam2 needs hint points and cuts out anything; rvm ignores points and cuts out people automatically";
} // namespace

template <>
struct glz::json_schema<drift::mcp::BeginSegmentationSessionArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema at{.description = "Frame seconds (default: playhead)"};
    schema forTemplate{.description = "Template mode: produce a reusable mask instead of editing this clip"};
};

template <>
struct glz::json_schema<drift::mcp::SetSegmentationFrameArgs>
{
    schema at{.description = "Seconds"};
};

template <>
struct glz::json_schema<drift::mcp::AddSegmentationPointArgs>
{
    schema x{.description = "X, 0..1 across the frame"};
    schema y{.description = "Y, 0..1 down the frame"};
    schema include{.description = "true keeps this region, false excludes it", .defaultValue = true};
};

template <>
struct glz::json_schema<drift::mcp::RemoveSegmentationPointArgs>
{
    schema index{.description = "0-based position in the order points were added"};
};

template <>
struct glz::json_schema<drift::mcp::RunSegmentationArgs>
{
    schema output{.description = kOutputDescription, .defaultValue = std::string_view("adjustment")};
    schema backend{.description = kBackendDescription, .defaultValue = std::string_view("sam2")};
};

template <>
struct glz::json_schema<drift::mcp::SegmentationPointArgs>
{
    schema x{.description = "X, 0..1 across the frame"};
    schema y{.description = "Y, 0..1 down the frame"};
    schema include{.description = "true keeps this region, false excludes it (default true)"};
};

template <>
struct glz::json_schema<drift::mcp::SegmentClipArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema points{.description = "Hint points, at least one"};
    schema output{.description = kOutputDescription, .defaultValue = std::string_view("adjustment")};
    schema backend{.description = kBackendDescription, .defaultValue = std::string_view("sam2")};
};

namespace drift::mcp {

void addSegmentationOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSegmentationStatus>({
        .name = "segmentation_status",
        .toolbox = "segmentation",
        .when = "Check the cutout models are installed before segmenting",
        .description = "Returns {available, model, backends}. Check available is true before any other "
                       "segmentation op — the models ship separately and the session ops do not report their "
                       "absence. backends lists what is installed: sam2 takes hint points and can cut out "
                       "anything; rvm takes no points at all and cuts out people only, with a soft edge.",
        .readOnly = true,
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opBeginSegmentationSession>({
        .name = "begin_segmentation_session",
        .toolbox = "segmentation",
        .when = "Open segment UI state",
        .description = "Open an interactive segmentation session on one frame of a clip. REQUIRED before "
                       "set_segmentation_frame, add/remove/clear_segmentation_point, and run_segmentation — "
                       "those ops do not check, and return ok while doing nothing when no session is open. "
                       "Close with end_segmentation_session. Prefer segment_clip for a single one-shot cutout.",
    }));
    ops.append(makeOp<&McpDispatcher::opEndSegmentationSession>({
        .name = "end_segmentation_session",
        .toolbox = "segmentation",
        .when = "Abandon a segmentation session without applying it",
        .description = "End the segmentation session, discarding its points without applying them. Always "
                       "call this when abandoning a session — a stale session interferes with later "
                       "segmentation ops.",
    }));
    ops.append(makeOp<&McpDispatcher::opSetSegmentationFrame>({
        .name = "set_segmentation_frame",
        .toolbox = "segmentation",
        .when = "Move an open segmentation session to another frame",
        .description = "Move the segmentation preview to another frame. Requires an open session from "
                       "begin_segmentation_session; returns ok with no effect otherwise.",
    }));
    ops.append(makeOp<&McpDispatcher::opAddSegmentationPoint>({
        .name = "add_segmentation_point",
        .toolbox = "segmentation",
        .when = "Add SAM point",
        .description = "Add an include or exclude hint point. Requires an open session; returns ok with no "
                       "effect otherwise. Coordinates are normalised 0..1 across the frame, not pixels.",
    }));
    ops.append(makeOp<&McpDispatcher::opRemoveSegmentationPoint>({
        .name = "remove_segmentation_point",
        .toolbox = "segmentation",
        .when = "Remove SAM point",
        .description = "Remove a hint point by the order it was added. Requires an open session; returns ok "
                       "with no effect otherwise.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearSegmentationPoints>({
        .name = "clear_segmentation_points",
        .toolbox = "segmentation",
        .when = "Drop every hint point but keep the session open",
        .description = "Remove all hint points but keep the session open. Requires an open session.",
    }));
    ops.append(makeOp<&McpDispatcher::opRunSegmentation>({
        .name = "run_segmentation",
        .toolbox = "segmentation",
        .when = "Run from session",
        .description = "Run segmentation using the session's current points. Requires an open session. Async "
                       "and with no progress field — re-read inspect({clips:true,detail:true}) and compare to "
                       "detect completion. Cancel with cancel_segmentation.",
    }));
    ops.append(makeOp<&McpDispatcher::opSegmentClip>({
        .name = "segment_clip",
        .toolbox = "segmentation",
        .when = "Cut a subject out of a clip in one call",
        .description = "Segment a clip with explicit points in a single call — no session needed. Prefer this "
                       "over the session ops for scripted use. Async and with no progress field: re-read "
                       "inspect({clips:true,detail:true}) and compare to detect completion. points are "
                       "required for the sam2 backend and ignored by rvm, which finds people on its own. Works "
                       "on video and image clips; an image gets a single matte that covers its whole duration.",
    }));
    ops.append(makeOp<&McpDispatcher::opCancelSegmentation>({
        .name = "cancel_segmentation",
        .toolbox = "segmentation",
        .when = "Stop segment job",
        .description = "Cancel an in-flight segmentation. Returns ok even when nothing was running.",
    }));
}

} // namespace drift::mcp
