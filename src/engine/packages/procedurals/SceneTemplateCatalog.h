#pragma once

#include "engine/packages/procedurals/ProceduralPackageLoader.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"

#include <QList>
#include <QString>
#include <QStringList>

// Starting points for 3D scenes: procedural packages in a folder of their own, so no clip ever points at
// one. Using a template copies it into the project (SceneTemplateService). GUI thread only.
namespace drift {

struct SceneTemplate
{
    enum class Source {
        Bundled,
        Addon,
        Library, // the user's own <AppData>/procedurals
    };

    ProceduralPackage package;
    Source source = Source::Bundled;
    ProceduralSceneFile::State state = ProceduralSceneFile::State::Script;
};

// Bundled ones and those of addons. Folders that do not load are logged and left out.
const QList<SceneTemplate> &sceneTemplateCatalog();

// DRIFT_SCENE_TEMPLATES_DIR, installed "scene-templates" addons, the bundled folder and
// <AppData>/scene-templates.
QStringList defaultSceneTemplateSearchPaths();
// Rescans the given roots, or the default ones when empty.
void reloadSceneTemplates(const QStringList &roots = {});

} // namespace drift
