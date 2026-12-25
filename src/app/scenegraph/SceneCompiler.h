#pragma once

#include "app/scenegraph/SceneDoc.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Turns a scene graph into main.lua and the manifest's parameters. The same graph gives the same
// bytes, whatever the order of its nodes in memory and the locale.
namespace drift::scenegraph {

inline constexpr qsizetype kMaxGeneratedLua = 1024 * 1024; // ProceduralPackageLoader's limit

struct AssetNames
{
    QStringList models; // "ship.glb"
    QStringList images; // "studio.png"
};

struct NodeError
{
    QString node;  // empty: the graph as a whole
    QString input; // an input or option of the node, when one is to blame
    // compile(): "unknown_type", "unknown_socket", "type_mismatch", "cycle", "bad_value",
    // "missing_asset", "syntax", "limit"; warnings "unconnected", "lights", "own_camera".
    // locateError(): "script", "budget", "deadline". A run: the warning "clones".
    QString code;
    QString message;
    int line = 0; // in a Script node's code, from 1
};

struct CompileResult
{
    QByteArray lua; // empty when there are errors
    QJsonArray parameters;
    QJsonObject texts; // the manifest's "texts", by node id
    QList<NodeError> errors;
    QList<NodeError> warnings;

    struct Range
    {
        QString node;
        int first = 0; // lines of `lua`, from 1; the comment line included
        int last = 0;
        int codeFirst = 0; // for a Script node, the first line of its code and
        int codeLast = 0;  // the last
    };
    QList<Range> lines;

    bool ok() const { return errors.isEmpty(); }
};

CompileResult compile(const SceneDoc &doc, const AssetNames &assets);

// What a failed evaluation of result.lua means for the graph: the node whose lines the innermost
// traceback entry lies in, and a message without the traceback.
NodeError locateError(const CompileResult &result, const QString &luaError);
QString nodeForError(const CompileResult &result, const QString &luaError);

} // namespace drift::scenegraph
