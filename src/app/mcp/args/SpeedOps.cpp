#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/SpeedArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::meta<drift::mcp::FadeEdge>
{
    using enum drift::mcp::FadeEdge;
    static constexpr auto value = glz::enumerate(in, out);
};

template <>
struct glz::json_schema<drift::mcp::ListSpeedCurveArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::SpeedPointArgs>
{
    schema pos{.description = "Normalised position 0..1 over trimmed source"};
    schema speed{.description = "Playback rate at this point"};
    schema inDx{.description = "Incoming tangent dx (curve space)"};
    schema inDy{.description = "Incoming tangent dy"};
    schema outDx{.description = "Outgoing tangent dx"};
    schema outDy{.description = "Outgoing tangent dy"};
    schema corner{.description = "Break tangent collinearity"};
};

template <>
struct glz::json_schema<drift::mcp::SetSpeedCurveArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema points{.description = "Speed curve control points, at least two, ordered by pos"};
};

template <>
struct glz::json_schema<drift::mcp::ClearSpeedCurveArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

template <>
struct glz::json_schema<drift::mcp::ListFadeCurveArgs>
{
    schema edge{.description = "Which fade to read (default in)", .defaultValue = std::string_view("in")};
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
};

namespace drift::mcp {

void addSpeedOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opListSpeedCurve>({
        .name = "list_speed_curve",
        .toolbox = "speed",
        .when = "Read a clip's speed ramp",
        .description = "Returns {hasCurve, points:[{pos,speed,…}], retimedDuration}. Despite being a read, this "
                       "opens and closes a transient curve session and will CLOSE any speed-curve session "
                       "already open. Video, audio and composite clips carry curves. Fails bad_args on clips "
                       "that cannot (no continuous source: text, shape, still image).",
        .idempotent = true,
    }));
    ops.append(makeOp<&McpDispatcher::opSetSpeedCurve>({
        .name = "set_speed_curve",
        .toolbox = "speed",
        .when = "Apply a custom speed ramp",
        .description = "Replace the clip with a retimed copy carrying the curve. Needs at least two points. "
                       "Returns {id, track, index, retimedDuration} with a NEW id — the old clip UUID is dead. "
                       "An ops array cannot reference an id produced earlier in the same batch, so END THE "
                       "BATCH after this op and use the returned id in the next apply. Works on video, audio and "
                       "composite clips (composite ramps are MCP-only; the Custom speed window does not open on "
                       "them). Fails bad_args on clips that cannot carry a curve.",
    }));
    ops.append(makeOp<&McpDispatcher::opClearSpeedCurve>({
        .name = "clear_speed_curve",
        .toolbox = "speed",
        .when = "Remove a speed ramp",
        .description = "Clear the curve and restore the scalar-speed timeline duration.",
        .destructive = true,
    }));
    ops.append(makeOp<&McpDispatcher::opListFadeCurve>({
        .name = "list_fade_curve",
        .toolbox = "speed",
        .when = "Read custom fade shape",
        .description = "Returns {points:[{t,g}]} for the clip's custom fade curve; `edge` (in|out, default in) "
                       "picks the fade. Despite being a read, this opens and closes a transient session and "
                       "will CLOSE any fade-curve session already open. Fails bad_args on clips that cannot "
                       "carry a custom fade. Write with set_fade_curve (canvas).",
        .idempotent = true,
    }));
}

} // namespace drift::mcp
