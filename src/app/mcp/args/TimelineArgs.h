#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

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

} // namespace drift::mcp
