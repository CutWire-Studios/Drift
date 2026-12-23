#pragma once

#include <QJsonObject>

#include "app/mcp/args/ProceduralArgs.h"
#include "core/project/clip/Clip.h"

class AppController;

// Agent-authored procedural 3D packages: the MCP face of ProceduralAuthoringService. Each package is
// an ordinary user package under <AppData>/procedurals/<slug>/ and works with add_procedural.
namespace drift::mcp::procedural {

QJsonObject guide();
QJsonObject list();
QJsonObject materialPresets();
QJsonObject create(const CreateProceduralArgs &args);
QJsonObject update(const UpdateProceduralArgs &args);
QJsonObject source(AppController *controller, const GetProceduralSourceArgs &args);
QJsonObject remove(AppController *controller, const DeleteProceduralArgs &args);
QJsonObject add(AppController *controller, const AddProceduralArgs &args);
// `clip` is the clip the caller resolved from clip/track+index, or null to evaluate a package by id.
QJsonObject evaluate(AppController *controller, const EvaluateProceduralArgs &args, const drift::Clip *clip);

} // namespace drift::mcp::procedural
