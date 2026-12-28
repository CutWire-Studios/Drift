#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <variant>
#include <vector>

// Args of the project toolbox's ops, registered in ProjectOps.cpp.

namespace drift::mcp {

// Ops that take no arguments.
struct ProjectNoArgs
{
};

enum class ChapterFormat { txt, csv, json };
enum class BackgroundMode { color, blur, transparent };
enum class PreviewQuality { auto_, full, half, quarter, eighth };
enum class BakeMode { fresh, all, none };
enum class RateMode { crf, bitrate };
enum class QueueTarget { local, farm };
enum class TemplateTarget { now, queue, farm };

inline QString bakeModeName(BakeMode mode)
{
    switch (mode) {
    case BakeMode::fresh:
        return QStringLiteral("fresh");
    case BakeMode::all:
        return QStringLiteral("all");
    case BakeMode::none:
        return QStringLiteral("none");
    }
    return {};
}

struct ExportChaptersArgs
{
    std::optional<ChapterFormat> format;
    std::optional<QString> path;
};

struct SetProjectSetupArgs
{
    int width{};
    int height{};
    int fps{};
};

struct SetBackgroundArgs
{
    std::optional<BackgroundMode> kind;
    std::optional<QString> color;
    std::optional<double> blurStrength;
    std::optional<int> blurScalePercent;
};

struct SetMetadataArgs
{
    std::optional<QString> title;
    std::optional<QString> author;
    std::optional<QString> description;
};

struct QuitInstanceArgs
{
    std::optional<bool> discard;
};

struct ClearStorageArgs
{
    std::vector<QString> categories;
};

struct SetPerformanceArgs
{
    std::optional<int> frame_cache_mib;
    std::optional<PreviewQuality> preview_quality;
    std::optional<QString> decode_mode;
    std::optional<int> read_ahead_ms;
    std::optional<bool> continuous_read_ahead;
    std::optional<int> stale_frame_lag_ms;
    std::optional<int> target_pool_max;
    std::optional<int> target_pool_mib;
    std::optional<int> upload_cache_max;
    std::optional<int> upload_cache_mib;
    std::optional<int> reader_history_mib;
    std::optional<bool> prefer_hardware_export;
    std::optional<bool> reset;
};

struct SaveProjectArgs
{
    std::optional<QString> path;
    std::optional<bool> saveAs;
};

struct SaveProjectAsFolderArgs
{
    QString parent;
    QString name;
};

struct RestoreProjectBackupArgs
{
    QString id;
};

struct ExportVideoArgs
{
    QString path;
    std::optional<BakeMode> bakes;
    std::optional<QString> scale;
    std::optional<int> height;
    std::optional<std::variant<double, QString>> fps;
    std::optional<QString> video;
    std::optional<QString> audio;
    std::optional<RateMode> rate;
    std::optional<int> crf;
    std::optional<int> bitrate;
    std::optional<QString> preset;
    std::optional<int> audio_bitrate;
    std::optional<bool> audio_only;
    std::optional<bool> gif;
    std::optional<bool> work_area;
    std::optional<bool> embed_chapters;
    std::optional<double> in;
    std::optional<double> out;
};

struct QueueChapterExportsArgs
{
    QString output_dir;
    std::optional<QueueTarget> target;
    std::optional<bool> hold;
    std::optional<QString> scale;
    std::optional<int> height;
    std::optional<std::variant<double, QString>> fps;
    std::optional<QString> video;
    std::optional<QString> audio;
    std::optional<RateMode> rate;
    std::optional<int> crf;
    std::optional<int> bitrate;
    std::optional<QString> preset;
    std::optional<int> audio_bitrate;
    std::optional<bool> audio_only;
};

struct WaitIdleArgs
{
    std::optional<double> timeout;
    std::optional<std::vector<QString>> kinds;
};

struct ValidateProjectArgs
{
    std::optional<int> limit;
};

struct ProjectLintArgs
{
    std::optional<QString> folder;
    std::optional<bool> info;
};

struct TemplateRenderArgs
{
    QString folder;
    std::optional<QString> data;
    std::optional<int> row;
    std::optional<bool> all;
    std::optional<QString> output;
    std::optional<bool> wait;
    std::optional<TemplateTarget> target;
};

struct LoadProjectArgs
{
    QString path;
};

struct NewProjectArgs
{
    std::optional<int> width;
    std::optional<int> height;
    std::optional<int> fps;
};

struct PackageProjectArgs
{
    QString path;
};

struct ApplyCanvasCropArgs
{
    double x{};
    double y{};
    double width{};
    double height{};
};

struct ExportWithPresetArgs
{
    QString path;
    QString preset;
    std::optional<BakeMode> bakes;
    std::optional<bool> embed_chapters;
};

} // namespace drift::mcp
