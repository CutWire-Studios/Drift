#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <optional>

// Args of the multicam toolbox's ops, registered in MulticamOps.cpp.

namespace drift::mcp {

struct SetupMulticamArgs {};

struct SwitchAngleArgs
{
    int angle{};
};

struct EndMulticamArgs {};

struct SaveMulticamSeparateArgs {};

struct SaveMulticamCombinedArgs {};

} // namespace drift::mcp
