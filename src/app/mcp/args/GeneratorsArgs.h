#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <optional>

// Args of the generators toolbox's ops, registered in GeneratorsOps.cpp.

namespace drift::mcp {

struct ListGeneratorsArgs {};

struct AddGeneratorArgs
{
    QString id;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<double> duration;
    std::optional<int> seed;
    std::optional<QString> name;
    std::optional<QVariantMap> params;
};

struct SetGeneratorArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QVariantMap> params;
    std::optional<int> seed;
};

} // namespace drift::mcp
