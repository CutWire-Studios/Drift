#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>

#include <optional>

// Args of the speed toolbox's ops, registered in SpeedOps.cpp.

namespace drift::mcp {

enum class FadeEdge { in, out };

struct ListSpeedCurveArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct SpeedPointArgs
{
    std::optional<double> pos;
    std::optional<double> speed;
    std::optional<double> inDx;
    std::optional<double> inDy;
    std::optional<double> outDx;
    std::optional<double> outDy;
    std::optional<bool> corner;
};

struct SetSpeedCurveArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QList<SpeedPointArgs> points;
};

struct ClearSpeedCurveArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ListFadeCurveArgs
{
    std::optional<FadeEdge> edge;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

} // namespace drift::mcp
