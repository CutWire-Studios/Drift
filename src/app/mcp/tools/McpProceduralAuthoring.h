#pragma once

#include <QJsonObject>

#include "app/mcp/args/ProceduralArgs.h"
#include "core/project/clip/Clip.h"

class AppController;

// Agent-authored procedural 3D packages: the MCP face of ProceduralAuthoringService. Each package is
// an ordinary user package in the project's procedurals/<slug>/ and works with add_procedural.
namespace drift::mcp::procedural {

QJsonObject guide();
QJsonObject list();
QJsonObject materialPresets();
QJsonObject create(AppController *controller, const CreateProceduralArgs &args);
QJsonObject update(AppController *controller, const UpdateProceduralArgs &args);
QJsonObject source(AppController *controller, const GetProceduralSourceArgs &args);
QJsonObject remove(AppController *controller, const DeleteProceduralArgs &args);
QJsonObject saveToLibrary(AppController *controller, const SaveProceduralToLibraryArgs &args);
QJsonObject acceptSceneCode(AppController *controller, const AcceptSceneCodeArgs &args);
// Ids of the open project's packages whose code the user has not allowed to run.
QStringList waitingForPermission();
QJsonObject add(AppController *controller, const AddProceduralArgs &args);
QJsonObject templates(const ListSceneTemplatesArgs &args);
QJsonObject addTemplate(AppController *controller, const AddSceneTemplateArgs &args);
QJsonObject replaceTemplate(AppController *controller, const ReplaceSceneTemplateArgs &args, int track, int index);
// `clip` is the clip the caller resolved from clip/track+index, or null to evaluate a package by id.
QJsonObject evaluate(AppController *controller, const EvaluateProceduralArgs &args, const drift::Clip *clip);

} // namespace drift::mcp::procedural
