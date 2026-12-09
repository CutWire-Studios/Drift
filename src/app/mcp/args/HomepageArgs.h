#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QVariantMap>

#include <optional>
#include <vector>

// Args of the homepage tools and the stdio bridge's tools, registered in HomepageOps.cpp.

namespace drift::mcp {

struct CatalogArgs
{
    std::optional<bool> brief;
    std::optional<bool> guide;
    std::optional<bool> endpoints;
};

struct ToolboxArgs
{
    std::optional<QString> name;
    std::optional<std::vector<QString>> ops;
};

struct SearchArgs
{
    QString q;
    std::optional<int> limit;
    std::optional<bool> schema;
};

struct InspectArgs
{
    std::optional<bool> clips;
    std::optional<bool> detail;
    std::optional<bool> verbose;
    std::optional<bool> cues;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> since;
    std::optional<std::vector<int>> tracks;
    std::optional<std::vector<QString>> fields;
    std::optional<bool> dirty_detail;
};

struct ApplyOpArgs
{
    QString tool;
    std::optional<QVariantMap> args;
};

struct ApplyArgs
{
    std::vector<ApplyOpArgs> ops;
    std::optional<bool> history;
    std::optional<bool> atomic;
    std::optional<bool> dry_run;
};

enum class CaptureView { program, editor3d };

struct CaptureArgs
{
    std::optional<double> at;
    std::optional<bool> full;
    std::optional<QString> path;
    std::optional<bool> overwrite;
    std::optional<CaptureView> view;
};

enum class FrameSample { changes, uniform, scenes };
enum class FrameReturn { inline_, path };

struct FramesArgs
{
    std::optional<double> start;
    std::optional<double> end;
    std::optional<std::vector<double>> at;
    std::optional<int> n;
    std::optional<FrameSample> sample;
    std::optional<int> min_change;
    std::optional<int> cols;
    std::optional<int> tile;
    std::optional<bool> label;
    std::optional<FrameReturn> return_;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct ActivityArgs
{
    std::optional<double> start;
    std::optional<double> end;
    std::optional<int> samples;
    std::optional<int> peaks;
    std::optional<bool> audio;
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
};

struct InstancesArgs
{
};

struct UseInstanceArgs
{
    int id{};
};

struct LaunchInstanceArgs
{
    std::optional<QString> project;
    std::optional<bool> headless;
    std::optional<double> wait;
};

struct CloseInstanceArgs
{
    int id{};
    std::optional<bool> discard;
};

} // namespace drift::mcp
