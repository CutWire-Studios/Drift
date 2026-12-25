#include "app/mcp/args/HomepageArgs.h"
#include "app/mcp/args/McpOpThunk.h"
#include "app/mcp/transport/McpBridge.h"

template <>
struct glz::json_schema<drift::mcp::UseInstanceArgs>
{
    schema id{.description = "Instance id from instances()", .minimum = 1.0};
};

template <>
struct glz::json_schema<drift::mcp::LaunchInstanceArgs>
{
    schema project{.description = "Project file to open (absolute path); empty timeline when omitted"};
    schema headless{.description = "No window", .defaultValue = false};
    schema wait{.description = "Seconds to wait for it to come up",
                .defaultValue = int64_t(60),
                .minimum = 1.0,
                .maximum = 300.0};
};

template <>
struct glz::json_schema<drift::mcp::CloseInstanceArgs>
{
    schema id{.description = "Instance id from instances()", .minimum = 1.0};
    schema discard{.description = "Close even with unsaved changes, losing them", .defaultValue = false};
};

namespace drift::mcp {

const QList<RegisteredOp> &bridgeOps()
{
    static const QList<RegisteredOp> k = [] {
        QList<RegisteredOp> ops;
        ops.append(makeOp<&StdioBridge::listInstances>({
            .name = "instances",
            .description = "When: Several Drift windows may be open, or a call said to pick one. Lists the "
                           "running instances with Agent access on: id, name (project), project path, "
                           "headless, started, and which one this session is attached to.",
            .readOnly = true,
            .idempotent = true,
        }));
        ops.append(makeOp<&StdioBridge::useInstance>({
            .name = "use_instance",
            .description = "When: Point this session at one instance. Every later call goes to it until "
                           "the next use_instance. Check the name first: edits land in that project.",
            .idempotent = true,
        }));
        ops.append(makeOp<&StdioBridge::launchInstance>({
            .name = "launch_instance",
            .description = "When: Work without disturbing the user's open editor. Starts a new Drift with "
                           "Agent access on, waits until it is up and project has finished opening, and "
                           "attaches to it. The new instance never restores the user's last session or "
                           "touches their recovery file. headless:true runs it with no window; it then "
                           "keeps running until close_instance({id}).",
        }));
        ops.append(makeOp<&StdioBridge::closeInstance>({
            .name = "close_instance",
            .description = "When: Done with an instance launch_instance started. Quits it cleanly and waits "
                           "for it to exit. Only launched instances (isolated:true in instances()) can be "
                           "closed; never the user's own editor. Refuses unsaved_changes unless discard:true "
                           "— save_project first to keep the work. Returns {closed} once it has gone, or "
                           "{closing, detail} when it accepted the quit but was still shutting down after 20 s: "
                           "poll instances until it is gone.",
            .destructive = true,
        }));
        return ops;
    }();
    return k;
}

const RegisteredOp *bridgeOp(const QString &name)
{
    for (const RegisteredOp &op : bridgeOps())
        if (name == QLatin1String(op.spec.name))
            return &op;
    return nullptr;
}

} // namespace drift::mcp
