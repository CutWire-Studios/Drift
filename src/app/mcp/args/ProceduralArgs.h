#pragma once

#include "app/mcp/args/McpArgs.h"

#include <QMap>
#include <QString>
#include <QVariantMap>

#include <optional>
#include <vector>

// Args of the procedural toolbox's ops, registered in ProceduralOps.cpp.

namespace drift::mcp {

struct ProceduralAuthoringGuideArgs {};

struct ListProceduralsArgs {};

struct ListMaterialPresetsArgs {};

struct CreateProceduralArgs
{
    QString slug;
    QVariantMap manifest;
    QMap<QString, QString> files;
    std::optional<QMap<QString, QString>> assets;
};

// One exact-string replacement of update_procedural's `edits`.
struct ProceduralEditArgs
{
    QString file;
    QString old;
    QString new_;
};

struct UpdateProceduralArgs
{
    QString id;
    std::optional<QVariantMap> manifest;
    std::optional<QMap<QString, QString>> files;
    std::optional<std::vector<ProceduralEditArgs>> edits;
    std::optional<std::vector<QString>> remove_files;
    std::optional<QMap<QString, QString>> assets;
};

struct GetProceduralSourceArgs
{
    QString id;
};

struct DeleteProceduralArgs
{
    QString id;
    std::optional<bool> force;
};

struct SaveProceduralToLibraryArgs
{
    QString id;
    std::optional<bool> overwrite;
};

struct AcceptSceneCodeArgs
{
    bool user_agreed = false;
};

struct AddProceduralArgs
{
    QString id;
    std::optional<double> at;
    std::optional<int> track;
    std::optional<double> duration;
    std::optional<int> seed;
    std::optional<QVariantMap> params;
    std::optional<QString> name;
};

struct EvaluateProceduralArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    std::optional<QString> id;
    std::optional<double> t;
    std::optional<QVariantMap> params;
    std::optional<int> seed;
    std::optional<int> width;
    std::optional<int> height;
};

} // namespace drift::mcp
