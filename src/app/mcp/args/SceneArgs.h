#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

// Args of the scene toolbox's ops, registered in SceneOps.cpp.

namespace drift::mcp {

enum class SceneSort { time, score };

struct DetectScenesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> threshold;
    std::optional<double> min_scene;
    std::optional<bool> with_objects;
};

struct ListScenesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> label;
    std::optional<double> min_score;
    std::optional<SceneSort> sort;
    std::optional<int> limit;
};

struct DescribeClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<int> top;
};

struct FindScenesArgs
{
    std::optional<QString> label;
    std::optional<double> min_score;
    std::optional<int> track;
    std::optional<int> limit;
};

struct SplitOnScenesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> min_gap;
    std::optional<double> min_score;
};

struct BookmarkScenesArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> min_score;
    std::optional<QString> label;
    std::optional<QString> prefix;
};

struct SetSceneThresholdArgs
{
    double threshold{};
};

struct ClearScenesArgs {};

struct CancelSceneDetectionArgs {};

} // namespace drift::mcp
