#include "app/scenegraph/SceneGraphService.h"

#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"

#include <QJsonObject>

namespace drift::scenegraph {

namespace {

QString firstClip(const Project &project, const QString &packageId)
{
    for (const Track &track : project.tracks()) {
        for (const Clip &clip : track.clips) {
            if (clip.type == ClipType::Procedural && clip.procedural.packageId == packageId)
                return clip.id;
        }
    }
    return {};
}

} // namespace

SceneGraphService::SceneGraphService(AppController *app, QObject *parent)
    : QObject(parent)
    , m_app(app)
{
    m_workers.setMaxThreadCount(1);
    connect(m_app->projectFile(), &ProjectFileController::packagesChanged, this, &SceneGraphService::syncSession);
    // Permission was given, or found missing, and the catalog read the files again, without live edits.
    // Queued: the session may be the one that found out.
    connect(m_app->projectFile(), &ProjectFileController::sceneCodeChanged, this, &SceneGraphService::syncSession,
            Qt::QueuedConnection);
    // Closed before, when the old project's folder could still be written.
    connect(m_app->projectFile(), &ProjectFileController::packagesOpened, this, [this] { replaceSession({}); });
}

SceneGraphService::~SceneGraphService()
{
    flush();
    m_session.reset();
    m_workers.waitForDone();
}

std::unique_ptr<SceneGraphSession> SceneGraphService::make(const QString &packageId)
{
    std::unique_ptr<SceneGraphSession> session(new SceneGraphSession(this, m_app, packageId));
    if (packageId.isEmpty() || !session->load())
        return nullptr;
    return session;
}

void SceneGraphService::replaceSession(std::unique_ptr<SceneGraphSession> session)
{
    if (!m_session && !session)
        return;
    const std::unique_ptr<SceneGraphSession> old = std::exchange(m_session, std::move(session));
    emit sessionChanged();
}

SceneGraphSession *SceneGraphService::open(const QString &packageId, const QString &clipId)
{
    if (m_session && m_session->packageId() == packageId) {
        if (!clipId.isEmpty())
            m_session->setClip(clipId);
        return m_session.get();
    }
    std::unique_ptr<SceneGraphSession> session = make(packageId);
    if (!session)
        return nullptr;
    session->setClip(clipId);
    flush();
    replaceSession(std::move(session));
    return m_session.get();
}

SceneGraphSession *SceneGraphService::openClip(const QString &clipId)
{
    QString packageId;
    m_app->project()->forEachTrackList([&](const QList<Track> &tracks) {
        for (const Track &track : tracks) {
            for (const Clip &clip : track.clips) {
                if (clip.id == clipId && clip.type == ClipType::Procedural)
                    packageId = clip.procedural.packageId;
            }
        }
    });
    return packageId.isEmpty() ? nullptr : open(packageId, clipId);
}

void SceneGraphService::close()
{
    flush();
    replaceSession({});
}

ProceduralAuthoringService::Result SceneGraphService::createScene(const QString &slug, const QString &name, Start start)
{
    ProceduralAuthoringService::Result failed;
    failed.code = QStringLiteral("io_error");
    failed.message = tr("The open 3D scene could not be saved");
    if (!flush())
        return failed;

    SceneDoc doc = start == Start::Default ? defaultScene() : emptyScene();
    const CompileResult compiled = compile(doc, {});
    doc.luaSha256 = luaHash(compiled.lua);
    const QString title = cleanText(name).trimmed();
    const QJsonObject manifest{{QStringLiteral("displayName"), title.isEmpty() ? slug : title},
                               {QStringLiteral("description"), QString()},
                               {QStringLiteral("category"), QStringLiteral("custom")},
                               {QStringLiteral("parameters"), compiled.parameters}};
    const QMap<QString, QString> files{{QStringLiteral("main.lua"), QString::fromUtf8(compiled.lua)},
                                       {ProceduralSceneFile::fileName(), QString::fromUtf8(writeScene(doc))}};
    const Project &project = *m_app->project();
    const ProceduralAuthoringService::Result result =
        ProceduralAuthoringService::create(slug, manifest, files, QSize(project.width(), project.height()));
    if (result.ok)
        m_app->projectFile()->packagesEdited();
    return result;
}

bool SceneGraphService::flush()
{
    return !m_session || m_session->flush();
}

SceneGraphSession *SceneGraphService::acquire(const QString &packageId, std::unique_ptr<SceneGraphSession> *temporary)
{
    if (m_session && m_session->packageId() == packageId)
        return m_session.get();
    *temporary = make(packageId);
    if (*temporary)
        (*temporary)->setClip(firstClip(*m_app->project(), packageId));
    return temporary->get();
}

void SceneGraphService::syncSession()
{
    if (m_session && !m_session->sync())
        replaceSession({});
}

} // namespace drift::scenegraph
