#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/TimelineArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::SetDurationArgs>
{
    schema clip = drift::mcp::kClipRefClip;
    schema track = drift::mcp::kClipRefTrack;
    schema index = drift::mcp::kClipRefIndex;
    schema duration{.description = "Seconds", .exclusiveMinimum = 0.0};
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
}

} // namespace drift::mcp
