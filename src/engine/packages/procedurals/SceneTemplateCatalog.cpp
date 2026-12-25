#include "engine/packages/procedurals/SceneTemplateCatalog.h"

#include "engine/addons/AddonRegistry.h"
#include "engine/addons/PackageSearchPaths.h"

#include <QDir>

#include <algorithm>

namespace drift {

namespace {

QList<SceneTemplate> g_catalog;
bool g_loaded = false;

} // namespace

QStringList defaultSceneTemplateSearchPaths()
{
    return PackageSearchPaths::defaultSearchPaths(QStringLiteral("DRIFT_SCENE_TEMPLATES_DIR"),
                                                  QStringLiteral("scene-templates"),
                                                  QStringLiteral("scene-templates"));
}

void reloadSceneTemplates(const QStringList &roots)
{
    const QStringList addonRoots = addon::addonRootsForKind(QStringLiteral("scene-templates"));
    g_catalog.clear();
    for (const ProceduralPackage &package :
         ProceduralPackageLoader::scanDirectories(roots.isEmpty() ? defaultSceneTemplateSearchPaths() : roots)) {
        const QString parent = QDir::cleanPath(package.packageDir).section(QLatin1Char('/'), 0, -2);
        const bool fromAddon = std::any_of(addonRoots.cbegin(), addonRoots.cend(), [&](const QString &root) {
            return QDir::cleanPath(QDir(root).absolutePath()) == parent;
        });
        g_catalog.append({package, fromAddon ? SceneTemplate::Source::Addon : SceneTemplate::Source::Bundled,
                          ProceduralSceneFile::state(package.packageDir)});
    }
    g_loaded = true;
}

const QList<SceneTemplate> &sceneTemplateCatalog()
{
    if (!g_loaded)
        reloadSceneTemplates();
    return g_catalog;
}

} // namespace drift
