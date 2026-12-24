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

struct ListSceneTemplatesArgs
{
    std::optional<QString> query;
    std::optional<QString> category;
};

struct AddSceneTemplateArgs
{
    // `template` is a C++ keyword.
    QString template_;
    std::optional<int> track;
    std::optional<double> at;
    std::optional<double> duration;
    std::optional<QVariantMap> params;
    std::optional<QString> name;
};

struct ReplaceSceneTemplateArgs
{
    std::optional<QString> clip;
    std::optional<int> track;
    std::optional<int> index;
    QString template_;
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

struct ListSceneNodesArgs
{
    std::optional<QString> type;
    std::optional<QString> category;
};

struct SceneGraphGetArgs
{
    std::optional<QString> id;
    std::optional<QString> clip;
    std::optional<std::vector<QString>> nodes;
    std::optional<bool> lua;
};

enum class SceneGraphOpKind { add, set, remove, connect, disconnect, expose, unexpose, move };

// One flat struct for every op of scene_graph_update; which fields an op takes is checked by its handler.
struct SceneGraphOpArgs
{
    SceneGraphOpKind op = SceneGraphOpKind::add;
    std::optional<QString> type;
    std::optional<QString> node;
    std::optional<QString> title;
    std::optional<QVariantMap> inputs;
    std::optional<QVariantMap> options;
    std::optional<double> x;
    std::optional<double> y;
    std::optional<QString> from;
    std::optional<QString> to;
    std::optional<int> index;
    std::optional<QString> input;
    std::optional<QString> key;
    std::optional<QString> label;
    std::optional<QString> group;
    std::optional<double> min;
    std::optional<double> max;
    std::optional<double> step;
    std::optional<bool> force;
};

enum class SceneGraphStart { empty, default_ };

struct SceneGraphCreateArgs
{
    QString slug;
    std::optional<QString> name;
    std::optional<SceneGraphStart> start;
};

struct SceneGraphUpdateArgs
{
    std::optional<QString> id;
    std::optional<SceneGraphCreateArgs> create;
    std::optional<std::vector<SceneGraphOpArgs>> ops;
    std::optional<int> revision;
    std::optional<bool> dry_run;
};

struct SceneToScriptArgs
{
    QString id;
};

} // namespace drift::mcp
