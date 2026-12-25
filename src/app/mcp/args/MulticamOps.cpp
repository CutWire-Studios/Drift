#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/args/MulticamArgs.h"
#include "app/mcp/tools/McpDispatcher.h"

template <>
struct glz::json_schema<drift::mcp::SwitchAngleArgs>
{
    schema angle{.description = "0-based angle index"};
};

namespace drift::mcp {

void addMulticamOps(QList<RegisteredOp> &ops)
{
    ops.append(makeOp<&McpDispatcher::opSetupMulticam>({
        .name = "setup_multicam",
        .toolbox = "multicam",
        .when = "Open a multi-camera session",
        .description = "With two or more video clips selected, start punching those as angles. Otherwise place "
                       "every video asset onto its own track and start a session. Returns {active, angles}.",
    }));
    ops.append(makeOp<&McpDispatcher::opSwitchAngle>({
        .name = "switch_angle",
        .toolbox = "multicam",
        .when = "Cut to another camera",
        .description = "Punch `angle` (0-based) at the playhead. Session-only until save_multicam_*; not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opEndMulticam>({
        .name = "end_multicam",
        .toolbox = "multicam",
        .when = "Abandon the session",
        .description = "Close the multicam session without writing cuts into the project. Not undoable.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveMulticamSeparate>({
        .name = "save_multicam_separate",
        .toolbox = "multicam",
        .when = "Keep each camera on its track",
        .description = "Write the session as separate tracks and end it.",
    }));
    ops.append(makeOp<&McpDispatcher::opSaveMulticamCombined>({
        .name = "save_multicam_combined",
        .toolbox = "multicam",
        .when = "Bake a single program track",
        .description = "Write the session as one combined program track and end it.",
    }));
}

} // namespace drift::mcp
