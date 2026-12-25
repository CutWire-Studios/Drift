#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QList>
#include <QString>

#include <optional>

// Args of the segmentation toolbox's ops, registered in SegmentationOps.cpp.

namespace drift::mcp {

enum class SegmentationOutput { adjustment, clips, mask };
enum class SegmentationBackend { sam2, rvm };

struct SegmentationStatusArgs
{
};

struct BeginSegmentationSessionArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<double> at;
    std::optional<bool> forTemplate;
};

struct EndSegmentationSessionArgs
{
};

struct SetSegmentationFrameArgs
{
    double at{};
};

struct AddSegmentationPointArgs
{
    double x{};
    double y{};
    std::optional<bool> include;
};

struct RemoveSegmentationPointArgs
{
    int index{};
};

struct ClearSegmentationPointsArgs
{
};

struct RunSegmentationArgs
{
    std::optional<SegmentationOutput> output;
    std::optional<SegmentationBackend> backend;
};

struct SegmentationPointArgs
{
    std::optional<double> x;
    std::optional<double> y;
    std::optional<bool> include;
};

struct SegmentClipArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QList<SegmentationPointArgs>> points;
    std::optional<SegmentationOutput> output;
    std::optional<SegmentationBackend> backend;
};

struct CancelSegmentationArgs
{
};

} // namespace drift::mcp
