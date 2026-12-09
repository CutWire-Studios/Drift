#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QVariantMap>

#include <optional>

// Args of the market toolbox's ops, registered in MarketOps.cpp.

namespace drift::mcp {

struct MarketStatusArgs
{
    std::optional<QString> source;
    std::optional<bool> layout;
    std::optional<bool> refresh;
};

struct MarketSearchArgs
{
    std::optional<QString> source;
    std::optional<QString> section;
    std::optional<QString> q;
    std::optional<QString> category;
    std::optional<QString> sort;
    std::optional<QString> period;
    std::optional<QString> provider;
    std::optional<QVariantMap> filters;
    std::optional<int> limit;
    std::optional<QString> cursor;
    std::optional<bool> more;
    std::optional<QString> type;
};

struct MarketItemArgs
{
    QString source;
    QString id;
};

struct MarketResolveArgs
{
    QString url;
    std::optional<int> wait;
};

enum class MarketPreviewImage { thumb, preview };

struct MarketPreviewArgs
{
    QString source;
    QString id;
    std::optional<MarketPreviewImage> what;
    std::optional<bool> image;
    std::optional<int> max;
};

struct MarketPlaceArgs
{
    std::optional<double> at;
    std::optional<int> track;
    std::optional<bool> new_track;
};

struct MarketInstallArgs
{
    QString source;
    QString id;
    std::optional<QString> variant;
    std::optional<QString> dir;
    std::optional<int> wait;
    std::optional<MarketPlaceArgs> place;
};

struct MarketDownloadsArgs
{
    std::optional<QString> kind;
    std::optional<bool> clear;
};

struct MarketCancelDownloadArgs
{
    QString id;
};

struct MarketRetryDownloadArgs
{
    QString id;
};

struct MarketOpenItemArgs
{
    QString source;
    QString id;
};

struct MarketOpenArgs
{
    std::optional<QString> page;
    std::optional<QString> tab;
    std::optional<MarketOpenItemArgs> item;
};

} // namespace drift::mcp
