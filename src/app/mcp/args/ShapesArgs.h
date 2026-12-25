#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>

#include <optional>

// Args of the shapes toolbox's ops, registered in ShapesOps.cpp.

namespace drift::mcp {

struct ListShapesArgs
{
    std::optional<QString> q;
};

struct ListStickersArgs
{
    std::optional<QString> q;
};

struct ListEmojiArgs
{
    std::optional<QString> q;
    std::optional<QString> group;
    std::optional<int> limit;
};

struct AddShapeArgs
{
    QString shape;
    std::optional<double> at;
    std::optional<int> track;
};

struct AddStickerArgs
{
    QString sticker;
    std::optional<double> at;
};

struct AddEmojiArgs
{
    QString emoji;
    std::optional<QString> name;
    std::optional<int> track;
    std::optional<double> at;
};

} // namespace drift::mcp
