#pragma once

#include "engine/packages/procedurals/SceneTemplateCatalog.h"

#include <QList>
#include <QString>
#include <QVariantMap>

#include <optional>

class AppController;

// 3D scene templates for the gallery and the MCP tools alike. Using one always makes a package of its own
// in the project, user.<slug>, so scenes made from the same template do not change together, and the
// project opens where the template is not installed. Undo takes the clip back and leaves the package.
//
// Stateless; GUI thread only, like ProceduralAuthoringService, which writes the package.
namespace drift::scenegraph {

struct SceneTemplateResult
{
    bool ok = false;
    // Empty on success, else "not_found", "bad_args" or one of ProceduralAuthoringService's.
    QString code;
    QString message;
    QString packageId; // the new one
    QString clipId;
    int track = -1;
    int index = -1;
};

struct SceneTemplateOptions
{
    int track = -1;        // -1 picks or creates one
    double at = -1.0;      // seconds; below 0 is the playhead
    double duration = 0.0; // seconds; 0 is the default length
    QString name;          // empty: the template's
    QVariantMap params;
};

// The templates, then the user's library. Names, descriptions and parameter labels of templates are in
// the user's language; the library's are the user's own.
QList<SceneTemplate> sceneTemplates();
// Any of the words of the name, the description, the category and the keywords contain `query`.
bool matchesTemplate(const SceneTemplate &item, const QString &query);

SceneTemplateResult addTemplate(AppController *app, const QString &templateId, const SceneTemplateOptions &options = {});
// Gives the 3D scene clip a new scene. Parameters go to the template's values, keyframes stay for keys it
// has too, and a clip that carries its old scene's name gets the new one's. One undo step.
SceneTemplateResult replaceWithTemplate(AppController *app, int track, int index, const QString &templateId);

} // namespace drift::scenegraph
