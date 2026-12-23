#include "app/scenegraph/SceneGraphService.h"

#include "app/editor/AppController.h"

namespace drift::scenegraph {

SceneGraphService::SceneGraphService(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
}

SceneGraphService::~SceneGraphService() = default;

SceneGraphSession *SceneGraphService::open(const QString &, const QString &) { return nullptr; }
SceneGraphSession *SceneGraphService::openClip(const QString &) { return nullptr; }
void SceneGraphService::close() {}

ProceduralAuthoringService::Result SceneGraphService::createScene(const QString &, const QString &, Start)
{
    return {};
}

bool SceneGraphService::flush() { return true; }

SceneGraphSession *SceneGraphService::acquire(const QString &, std::unique_ptr<SceneGraphSession> *)
{
    return nullptr;
}

} // namespace drift::scenegraph
