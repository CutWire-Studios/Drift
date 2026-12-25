#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <optional>

// Args of the playback toolbox's ops, registered in PlaybackOps.cpp.

namespace drift::mcp {

// For the ops that take no arguments.
struct PlaybackNoArgs
{
};

struct SeekArgs
{
    double at{};
};

struct SetWorkAreaArgs
{
    double in{};
    double out{};
};

struct BakeRangeArgs
{
    double from{};
    double to{};
};

struct RebakeArgs
{
    std::optional<QString> id;
    std::optional<bool> stale;
};

struct DeleteBakeArgs
{
    std::optional<QString> id;
    std::optional<bool> all;
};

struct SetLoopWorkAreaArgs
{
    bool enabled{};
};

} // namespace drift::mcp
