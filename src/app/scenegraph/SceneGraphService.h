#pragma once

#include "app/procedural/ProceduralAuthoringService.h"
#include "app/scenegraph/SceneGraphSession.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <memory>

class AppController;

// The editing side of 3D scenes made with the scene graph, for the graph panels, the viewport gizmo and
// the MCP tools alike. AppController owns one: AppController::sceneGraph().
//
// Threads. Everything here is called on the GUI thread and signals arrive there. An evaluation runs on a
// worker that is given copies of all it needs and knows nothing of the session; its result reaches the
// session through a watcher the session owns, so it goes nowhere once that is closed. A second check
// stands in the catalog: replaceProceduralPackage() refuses a package that is not the open project's.
//
// Files. The session's files are behind its document by up to 700 ms. Whoever reads or replaces package
// files calls flush() first, and ProjectFileController::packagesEdited() after changing any.
namespace drift::scenegraph {

class SceneGraphService : public QObject
{
    Q_OBJECT

public:
    enum class Start {
        Empty,   // only Output
        Default, // defaultScene(): what New scene makes
    };
    Q_ENUM(Start)

    explicit SceneGraphService(AppController *app, QObject *parent = nullptr);
    // Flushes. The app and the project have to be alive still.
    ~SceneGraphService() override;

    // The scene the user has open, or null. The pointer is valid until the next sessionChanged().
    SceneGraphSession *session() const { return m_session.get(); }

    // Opens a package's graph, or the one of a 3D scene clip, after flushing and closing another one.
    // A script, or a graph that cannot be used, opens too: see SceneGraphSession::state(). When the
    // package is open already the session stays, history included, and only its clip changes. Null, with
    // the open session left alone, when there is no such package or clip.
    SceneGraphSession *open(const QString &packageId, const QString &clipId = {});
    SceneGraphSession *openClip(const QString &clipId);
    // Flushes first. The project closing, or another one opening, does this too.
    void close();

    // Makes a new package in the project, user.<slug>, and leaves it closed. `code` is "bad_args",
    // "exists" or another of ProceduralAuthoringService's on failure.
    ProceduralAuthoringService::Result createScene(const QString &slug, const QString &name, Start start);

    // Writes what is pending, waiting for a running evaluation; costs nothing when there is nothing.
    // False when it could not be written, which the user has been told.
    bool flush();

    // The open session when it is the package's, else one that lives in `temporary`. An edit through it
    // needs a flush() of the session, not of the service. That one is for the package's first clip. Null when there is no such package. For the MCP
    // tools, which work whether or not the user has the scene open.
    SceneGraphSession *acquire(const QString &packageId, std::unique_ptr<SceneGraphSession> *temporary);

    int revision(const QString &packageId) const { return m_revisions.value(packageId).number; }

signals:
    // Another session, or none. The one before is deleted once the signal has been handled.
    void sessionChanged();

private:
    friend class SceneGraphSession;

    struct Revision
    {
        int number = 0;
        QByteArray scene; // scene.json as last read or written
    };

    std::unique_ptr<SceneGraphSession> make(const QString &packageId);
    void replaceSession(std::unique_ptr<SceneGraphSession> session);
    // Package files changed, or the folder they are in.
    void syncSession();

    AppController *m_app = nullptr;
    QThreadPool m_workers;
    QHash<QString, Revision> m_revisions;
    std::unique_ptr<SceneGraphSession> m_session;
};

} // namespace drift::scenegraph
