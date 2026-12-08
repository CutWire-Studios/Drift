#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <optional>

// Args of the project toolbox's ops, registered in ProjectOps.cpp.

namespace drift::mcp {

enum class ChapterFormat { txt, csv, json };

struct ExportChaptersArgs
{
    std::optional<ChapterFormat> format;
    std::optional<QString> path;
};

} // namespace drift::mcp
