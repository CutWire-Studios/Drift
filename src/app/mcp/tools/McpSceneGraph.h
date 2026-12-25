#pragma once

#include <QJsonObject>

#include "app/mcp/args/ProceduralArgs.h"

class AppController;

// Agent-made scene graphs: the MCP face of SceneGraphService. An edit goes through the session the user
// has open, or through one that lives for the call.
namespace drift::mcp::scenegraph {

QJsonObject nodes(const ListSceneNodesArgs &args);
QJsonObject get(AppController *controller, const SceneGraphGetArgs &args);
QJsonObject update(AppController *controller, const SceneGraphUpdateArgs &args);
QJsonObject toScript(AppController *controller, const SceneToScriptArgs &args);

} // namespace drift::mcp::scenegraph
