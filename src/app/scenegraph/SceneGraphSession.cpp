#include "app/scenegraph/SceneGraphSession.h"

#include "app/editor/AppController.h"
#include "app/scenegraph/SceneGraphService.h"

namespace drift::scenegraph {

struct EvaluationOutcome
{
};

SceneGraphSession::SceneGraphSession(SceneGraphService *service, AppController *app, const QString &id)
    : m_service(service)
    , m_app(app)
    , m_id(id)
{
}

SceneGraphSession::~SceneGraphSession() = default;

QString SceneGraphSession::packageName() const { return m_id; }
bool SceneGraphSession::codeAllowed() const { return true; }
void SceneGraphSession::setClip(const QString &) {}
int SceneGraphSession::revision() const { return m_service->revision(m_id); }
EditResult SceneGraphSession::apply(const QList<SceneOp> &, const EditOptions &) { return {}; }
TryResult SceneGraphSession::tryOut(const QList<SceneOp> &) const { return {}; }
EditResult SceneGraphSession::setTransform(const QString &, const TransformEdit &, const EditOptions &) { return {}; }
void SceneGraphSession::undo() {}
void SceneGraphSession::redo() {}
void SceneGraphSession::setSelection(const QStringList &) {}
QHash<QString, ParameterUse> SceneGraphSession::parameterUses() const { return {}; }
int SceneGraphSession::clipCount() const { return 0; }
QList<NodeError> SceneGraphSession::errors() const { return m_runErrors; }
QList<NodeError> SceneGraphSession::warnings() const { return m_runWarnings; }
QList<NodeError> SceneGraphSession::liveErrors() const { return {}; }
bool SceneGraphSession::behind() const { return false; }
bool SceneGraphSession::busy() const { return m_evaluating; }
bool SceneGraphSession::flush() { return true; }
void SceneGraphSession::settle() {}
Expected<> SceneGraphSession::restoreFromGraph() { return {}; }
Expected<> SceneGraphSession::convertToScript() { return {}; }
void SceneGraphSession::reload() {}

} // namespace drift::scenegraph
