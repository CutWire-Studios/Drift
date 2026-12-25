#include "core/project/parts/SaveParts.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/scenegraph/SceneGraphService.h"
#include "core/project/Project.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/packages/procedurals/ProceduralTrust.h"
#include "engine/procedural/ProceduralScene.h"
#include "engine/project/ProjectBundle.h"
#include "engine/project/ProjectDependencies.h"
#include "engine/render3d/procedural/ProceduralRequest.h"
#include "engine/render3d/scene/EditorView3d.h"
#include "engine/render3d/scene/SceneCamera3d.h"
#include "ui/manip/DragSession.h"
#include "engine/render3d/procedural/ProceduralTrace.h"
#include "ui/preview/PreviewController.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace drift::scenegraph;
using State = SceneGraphSession::State;
using Scope = SceneGraphSession::Scope;

namespace {

const QString kBall = QStringLiteral("user.ball");

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// What the user allowing the package in `dir` does, with the catalog reading it.
void trust(const QString &dir)
{
    ProceduralTrust::trust({ProceduralPackageLoader::loadPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash});
    reloadProceduralCatalog();
}

SceneOp setInput(const char *node, const char *input, const QVariant &value)
{
    SceneOp op;
    op.kind = SceneOp::Kind::Set;
    op.node = QLatin1String(node);
    op.inputs.insert(QLatin1String(input), value);
    return op;
}

SceneOp removeNode(const char *node)
{
    SceneOp op;
    op.kind = SceneOp::Kind::Remove;
    op.node = QLatin1String(node);
    return op;
}

SceneOp connectTo(const char *from, const char *to)
{
    SceneOp op;
    op.kind = SceneOp::Kind::Connect;
    op.from = QLatin1String(from);
    op.to = QLatin1String(to);
    return op;
}

SceneOp moveNode(const char *node, double x)
{
    SceneOp op;
    op.kind = SceneOp::Kind::Move;
    op.node = QLatin1String(node);
    op.x = x;
    op.y = 0;
    return op;
}

// A Script node that fails when it runs, on its way to the output.
QList<SceneOp> failingScript()
{
    SceneOp add;
    add.kind = SceneOp::Kind::Add;
    add.type = QStringLiteral("script");
    add.node = QStringLiteral("broken");
    add.options = {{QStringLiteral("code"), QStringLiteral("local a = 1\nerror('on purpose')")},
                   {QStringLiteral("outputs"),
                    QVariantList{QVariantMap{{QStringLiteral("id"), QStringLiteral("shape")},
                                             {QStringLiteral("label"), QStringLiteral("Shape")},
                                             {QStringLiteral("type"), QStringLiteral("geometry")}}}}};
    return {add, connectTo("broken.shape", "out.geometry")};
}

QString shownLua()
{
    return proceduralForId(kBall).luaSource;
}

} // namespace

class TestSceneGraph : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanupTestCase();

    void editIsShownThenWritten();
    void textsGoIntoTheManifest();
    void movingANodeRunsNothing();
    void burstsAreOneStep();
    void aSessionThatIsOpenStays();
    void brokenGraphKeepsTheLastVersion();
    void structuralErrorKeepsTheLastVersion();
    void newestEditWins();
    void saveHasTheLastEdit();
    void bundleIsOfOneMoment();
    void projectSwitchWithAPendingEdit();
    void shutdownWithAPendingEdit();
    void libraryPackageIsCopiedOnTheFirstEdit();
    void changedOutside();
    void changedOutsideWhileEditing();
    void interruptedWriteLosesNothing();
    void unusableFiles();
    void convertsToAScript();
    void clipsHoldTheirParameters();
    void otherToolsKeepTheHistory();
    void codeEditorSeesTheLastEdit();
    void withheldSceneIsOnlyLookedAt();
    void shaderChangedOutsideDoesNotRun();
    void scriptChangedOutsideDoesNotRun();
    void movesATransformNode();
    void tryingOutChangesNothing();
    void nodeGizmoFollowsThePointer_data();
    void nodeGizmoFollowsThePointer();
    void nodeGizmoTurnsAndScales();
    void nodeGizmoWritesExposedInputsToTheClip();
    void nodeGizmoDragIsOneStepOrNone();
    void nodeGizmoIsOnlyThereWhenItCanWork();
    void gizmoAndOutlineWithACloner();
    void clonesOverTheLimitWarn();

private:
    struct App
    {
        AssetLibrary assets;
        AppController state{&assets};

        SceneGraphService *service() { return state.sceneGraph(); }
        QString dir() const { return state.projectFile()->packagesRoot() + QStringLiteral("/ball"); }
        // The default scene, open.
        SceneGraphSession *ball()
        {
            const auto made = service()->createScene(QStringLiteral("ball"), QStringLiteral("Ball"), SceneGraphService::Start::Default);
            if (!made.ok)
                qWarning("%s", qPrintable(made.message));
            return made.ok ? service()->open(kBall) : nullptr;
        }
    };

    // A sphere through the Transform "inner", which "mid" and "outer" place further, in a selected clip
    // that is moved, turned and scaled.
    struct Nested : App
    {
        SceneGraphSession *graph = nullptr;
        int track = -1;
        int clip = -1;

        bool make();
        // What the 3D view draws now, which is also what the gizmo goes by.
        std::shared_ptr<drift::ProceduralRequest> draw();
        // Where the renderer puts a point of the sphere's own space.
        QVector3D world(const QVector3D &local = {});
        QPointF onScreen(const QVector3D &world);
        drift::PreviewBox box() { return state.preview()->sceneNodeBox(1); }
        // One drag of a handle from one place in the world to another, left open.
        drift::PreviewBox drag(const char *tool, const char *handle, const QVector3D &from, const QVector3D &to);
        QVariantList input(const char *id) { return graph->document().node(QStringLiteral("inner"))->inputs.value(QLatin1String(id)).toList(); }
        drift::Clip &placed() { return state.project()->tracks()[track].clips[clip]; }
    };

    static void wipeProfile();
    static QString library(const QString &slug) { return s_appData + QStringLiteral("/procedurals/") + slug; }

    static QString s_appData;
    QTemporaryDir m_tmp;
};

QString TestSceneGraph::s_appData;

void TestSceneGraph::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_scenegraph"));
    s_appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void TestSceneGraph::init()
{
    wipeProfile();
}

void TestSceneGraph::cleanupTestCase()
{
    wipeProfile();
}

void TestSceneGraph::wipeProfile()
{
    QDir(s_appData).removeRecursively();
    QSettings().clear();
    reloadProceduralCatalog();
}

void TestSceneGraph::editIsShownThenWritten()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QCOMPARE(ball->state(), State::Graph);
    QCOMPARE(ball->scope(), Scope::Project);
    QCOMPARE(ball->packageName(), QStringLiteral("Ball"));
    QVERIFY(ball->editable() && !ball->behind() && !ball->busy() && !ball->canUndo());
    QCOMPARE(ball->revision(), 0);
    QVERIFY(ball->errors().isEmpty());
    QCOMPARE(proceduralForId(kBall).parameters.size(), 3);
    const QByteArray before = readAll(app.dir() + QStringLiteral("/main.lua"));

    QSignalSpy shown(ball, &SceneGraphSession::shown);
    const EditResult edit = ball->apply({setInput("ball", "segments", 12)});
    QVERIFY2(edit.ok(), qPrintable(edit.message));
    QCOMPARE(ball->revision(), 1);
    QVERIFY(ball->busy() && ball->behind() && ball->canUndo());
    QVERIFY(app.state.projectFile()->hasUnsavedChanges());

    QTRY_COMPARE(shown.size(), 1);
    QVERIFY(!ball->busy() && !ball->behind());
    QVERIFY(ball->scene() && ball->scene()->ok() && ball->scene()->stats.vertexCount > 0);
    QCOMPARE(shownLua(), QString::fromUtf8(ball->lua()));
    QVERIFY(ball->lua() != before);
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), before);

    QTRY_COMPARE_WITH_TIMEOUT(readAll(app.dir() + QStringLiteral("/main.lua")), ball->lua(), 5000);
    QCOMPARE(ProceduralSceneFile::state(app.dir()), ProceduralSceneFile::State::Graph);
    QCOMPARE(shownLua(), QString::fromUtf8(ball->lua()));

    ball->undo();
    QVERIFY(ball->canRedo());
    QCOMPARE(ball->revision(), 2);
    QVERIFY(ball->flush());
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), before);
    QCOMPARE(shownLua(), QString::fromUtf8(before));
}

void TestSceneGraph::textsGoIntoTheManifest()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const auto texts = [&] {
        return QJsonDocument::fromJson(readAll(app.dir() + QStringLiteral("/procedural.json"))).object()
            .value(QStringLiteral("texts")).toObject();
    };
    const auto write = [](const QString &words) {
        SceneOp set;
        set.kind = SceneOp::Kind::Set;
        set.node = QStringLiteral("title");
        set.options.insert(QStringLiteral("text"), words);
        return set;
    };
    SceneOp add;
    add.kind = SceneOp::Kind::Add;
    add.type = QStringLiteral("text");
    add.node = QStringLiteral("title");
    SceneOp connect;
    connect.kind = SceneOp::Kind::Connect;
    connect.from = QStringLiteral("title.geometry");
    connect.to = QStringLiteral("out.geometry");
    const EditResult added = ball->apply({add, connect, write(QStringLiteral("Hi"))});
    QVERIFY2(added.ok(), qPrintable(added.message));
    QTRY_VERIFY_WITH_TIMEOUT(!ball->busy() && !ball->behind(), 20000);
    QVERIFY(ball->errors().isEmpty());
    QCOMPARE(proceduralForId(kBall).texts.size(), 1);
    QCOMPARE(proceduralForId(kBall).texts.constFirst().text, QStringLiteral("Hi"));
    QVERIFY(ball->flush());
    QCOMPARE(texts().value(QStringLiteral("title")).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("Hi"));

    // Only the manifest changes with the words: the script stays the same.
    const QByteArray lua = ball->lua();
    QVERIFY(ball->apply({write(QStringLiteral("Bye"))}).ok());
    QVERIFY(ball->flush());
    QCOMPARE(ball->lua(), lua);
    QCOMPARE(proceduralForId(kBall).texts.constFirst().text, QStringLiteral("Bye"));
    QCOMPARE(texts().value(QStringLiteral("title")).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("Bye"));

    SceneOp remove;
    remove.kind = SceneOp::Kind::Remove;
    remove.node = QStringLiteral("title");
    QVERIFY(ball->apply({remove}).ok());
    QVERIFY(ball->flush());
    QVERIFY(texts().isEmpty());
}

void TestSceneGraph::movingANodeRunsNothing()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QSignalSpy shown(ball, &SceneGraphSession::shown);
    const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));
    QVERIFY(ball->apply({moveNode("ball", 321)}).ok());
    QVERIFY(ball->flush());
    QCOMPARE(shown.size(), 0);
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
    QCOMPARE(parseScene(readAll(app.dir() + QStringLiteral("/scene.json"))).doc.node(QStringLiteral("ball"))->x, 321.0);

    // Nothing changed: no step.
    const int revision = ball->revision();
    QVERIFY(ball->apply({moveNode("ball", 321)}).ok());
    QCOMPARE(ball->revision(), revision);
}

void TestSceneGraph::burstsAreOneStep()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const SceneDoc original = ball->document();
    const EditOptions slider{QStringLiteral("Radius"), QStringLiteral("ball.rings"), false};
    QVERIFY(ball->apply({setInput("ball", "rings", 10)}, slider).ok());
    QVERIFY(ball->apply({setInput("ball", "rings", 11)}, slider).ok());
    const SceneDoc afterBurst = ball->document();
    QTest::qWait(450);
    QVERIFY(ball->apply({setInput("ball", "rings", 12)}, slider).ok());
    QCOMPARE(ball->undoText(), QStringLiteral("Radius"));
    ball->undo();
    QCOMPARE(ball->document(), afterBurst);
    // After an undo the next edit is a step of its own.
    QVERIFY(ball->apply({setInput("ball", "rings", 13)}, slider).ok());
    ball->undo();
    QCOMPARE(ball->document(), afterBurst);
    ball->undo();
    QCOMPARE(ball->document(), original);
    QVERIFY(!ball->canUndo());

    const EditOptions drag{{}, QStringLiteral("drag 1"), true};
    QVERIFY(ball->apply({moveNode("ball", 1)}, drag).ok());
    QTest::qWait(450);
    QVERIFY(ball->apply({moveNode("ball", 2)}, drag).ok());
    ball->undo();
    QCOMPARE(ball->document(), original);
}

void TestSceneGraph::aSessionThatIsOpenStays()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QVERIFY(ball->apply({moveNode("ball", 5)}).ok());
    const auto clip = app.state.addProceduralClip(kBall, -1, 0.0, {});
    QVERIFY(clip.ok);
    QSignalSpy changed(app.service(), &SceneGraphService::sessionChanged);
    QCOMPARE(app.service()->openClip(clip.id), ball);
    QCOMPARE(ball->clipId(), clip.id);
    QCOMPARE(app.service()->open(QStringLiteral("user.nope")), nullptr);
    QCOMPARE(app.service()->session(), ball);
    QCOMPARE(changed.size(), 0);
    QVERIFY(ball->canUndo());

    ball->setSelection({QStringLiteral("ball"), QStringLiteral("nope")});
    QCOMPARE(ball->selection(), QStringList{QStringLiteral("ball")});
    SceneOp gone = removeNode("ball");
    gone.force = true;
    QVERIFY(ball->apply({gone}).ok());
    QVERIFY(ball->selection().isEmpty());

    app.service()->close();
    QCOMPARE(changed.size(), 1);
    QCOMPARE(app.service()->session(), nullptr);
}

void TestSceneGraph::brokenGraphKeepsTheLastVersion()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));

    const EditResult edit = ball->apply(failingScript());
    QVERIFY2(edit.ok(), qPrintable(edit.message));
    QVERIFY(ball->flush());
    QVERIFY(ball->behind() && !ball->busy());
    QCOMPARE(ball->errors().size(), 1);
    QCOMPARE(ball->errors().first().node, QStringLiteral("broken"));
    QCOMPARE(ball->errors().first().line, 2);
    QCOMPARE(shownLua(), QString::fromUtf8(lua));
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
    const QByteArray scene = readAll(app.dir() + QStringLiteral("/scene.json"));
    QVERIFY(scene.contains("on purpose"));
    QCOMPARE(ProceduralSceneFile::state(app.dir()), ProceduralSceneFile::State::Graph);

    // Opened again, it says so again and changes no file.
    app.service()->close();
    ball = app.service()->open(kBall);
    QVERIFY(ball);
    QTRY_VERIFY(!ball->busy());
    QVERIFY(ball->behind());
    QCOMPARE(ball->errors().size(), 1);
    QCOMPARE(ball->errors().first().node, QStringLiteral("broken"));
    QVERIFY(app.service()->flush());
    QCOMPARE(readAll(app.dir() + QStringLiteral("/scene.json")), scene);
    QCOMPARE(shownLua(), QString::fromUtf8(lua));

    QVERIFY(ball->apply({removeNode("broken")}).ok());
    ball->settle();
    QVERIFY(!ball->behind());
    QVERIFY(ball->errors().isEmpty());
}

void TestSceneGraph::structuralErrorKeepsTheLastVersion()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));
    SceneOp model;
    model.type = QStringLiteral("model");
    model.node = QStringLiteral("ship");
    model.options = {{QStringLiteral("file"), QStringLiteral("nope.glb")}};
    QVERIFY(ball->apply({model, connectTo("ship.geometry", "out.geometry")}).ok());
    QVERIFY(ball->flush());
    QVERIFY(ball->behind());
    QVERIFY(!ball->errors().isEmpty());
    QCOMPARE(ball->errors().first().code, QStringLiteral("missing_asset"));
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
    QVERIFY(readAll(app.dir() + QStringLiteral("/scene.json")).contains("nope.glb"));
    ball->undo();
    ball->settle();
    QVERIFY(!ball->behind() && ball->errors().isEmpty());
}

void TestSceneGraph::newestEditWins()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    // Edits land while the ones before are still running.
    for (int segments = 10; segments < 40; ++segments) {
        QVERIFY(ball->apply({setInput("ball", "segments", segments)}).ok());
        QCoreApplication::processEvents();
    }
    QTRY_VERIFY(!ball->busy());
    QVERIFY(!ball->behind());
    const QByteArray lua = compile(ball->document(), {}).lua;
    QCOMPARE(ball->lua(), lua);
    QCOMPARE(shownLua(), QString::fromUtf8(lua));
}

void TestSceneGraph::saveHasTheLastEdit()
{
    const QString path = m_tmp.filePath(QStringLiteral("last-edit.drift"));
    SceneDoc doc;
    QByteArray lua;
    {
        App app;
        SceneGraphSession *ball = app.ball();
        QVERIFY(ball);
        QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
        app.state.projectFile()->saveProject(QUrl::fromLocalFile(path));
        app.state.projectFile()->waitForSave();
        QVERIFY(!app.state.projectFile()->hasUnsavedChanges());
        lua = ball->lua();

        // Save As goes on in another folder, with the same graph open.
        const QString before = app.dir();
        QVERIFY(ball->apply({setInput("ball", "segments", 8)}).ok());
        app.state.projectFile()->saveProjectAs(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("last-edit-copy.drift"))));
        app.state.projectFile()->waitForSave();
        QVERIFY(app.dir() != before);
        QCOMPARE(app.service()->session(), ball);
        QVERIFY(ball->canUndo());
        QVERIFY(ball->apply({setInput("ball", "segments", 7)}).ok());
        QVERIFY(ball->flush());
        QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), ball->lua());
        QVERIFY(readAll(before + QStringLiteral("/main.lua")) != ball->lua());

        // What goes to the render queue is flushed as well.
        QVERIFY(ball->apply({setInput("ball", "segments", 6)}).ok());
        QVERIFY(!app.state.exportSnapshot().tracks().isEmpty());
        QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), compile(ball->document(), {}).lua);
    }
    wipeProfile();
    App app;
    app.state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!app.state.projectFile()->projectLoadPending(), 20000);
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
    SceneGraphSession *ball = app.service()->open(kBall);
    QVERIFY(ball);
    QCOMPARE(ball->state(), State::Graph);
    QVERIFY(!ball->behind());
}

void TestSceneGraph::bundleIsOfOneMoment()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));
    drift::bundle::WriteRequest request;
    request.projectId = app.state.project()->id();
    request.parts = drift::parts::writeParts(*app.state.project(), {});
    request.media = drift::bundle::collectMedia(*app.state.project(), false, app.state.projectFile()->packagesRoot());
    // The worker writes while the user goes on.
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    QVERIFY(ball->flush());
    const QString path = m_tmp.filePath(QStringLiteral("moment.drift"));
    QVERIFY(drift::bundle::write(path, request, {}).has_value());

    App other;
    other.state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!other.state.projectFile()->projectLoadPending(), 20000);
    const QString dir = proceduralForId(kBall).packageDir;
    QCOMPARE(readAll(dir + QStringLiteral("/main.lua")), lua);
    QCOMPARE(ProceduralSceneFile::state(dir), ProceduralSceneFile::State::Graph);
}

void TestSceneGraph::projectSwitchWithAPendingEdit()
{
    for (const bool running : {false, true}) {
        wipeProfile();
        App app;
        SceneGraphSession *ball = app.ball();
        QVERIFY(ball);
        const QString oldDir = app.dir();
        QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
        const QByteArray lua = compile(ball->document(), {}).lua;
        if (running)
            QTest::qWait(1);
        QSignalSpy changed(app.service(), &SceneGraphService::sessionChanged);
        app.state.projectFile()->newProject(true);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(app.service()->session(), nullptr);
        QCOMPARE(readAll(oldDir + QStringLiteral("/main.lua")), lua);
        QCOMPARE(ProceduralSceneFile::state(oldDir), ProceduralSceneFile::State::Graph);

        // The next project has a package of the same id, and nothing of the old one gets into it.
        QVERIFY(!hasProcedural(kBall));
        QVERIFY(app.ball());
        const QString fresh = shownLua();
        QTest::qWait(900);
        QCOMPARE(shownLua(), fresh);
        QVERIFY(app.dir() != oldDir);
        QCOMPARE(QString::fromUtf8(readAll(app.dir() + QStringLiteral("/main.lua"))), fresh);
    }
}

void TestSceneGraph::shutdownWithAPendingEdit()
{
    QString dir;
    QByteArray lua;
    {
        App app;
        SceneGraphSession *ball = app.ball();
        QVERIFY(ball);
        dir = app.dir();
        QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
        lua = compile(ball->document(), {}).lua;
        QCoreApplication::processEvents();
    }
    QCOMPARE(readAll(dir + QStringLiteral("/main.lua")), lua);
    QCOMPARE(ProceduralSceneFile::state(dir), ProceduralSceneFile::State::Graph);
}

void TestSceneGraph::libraryPackageIsCopiedOnTheFirstEdit()
{
    App app;
    QVERIFY(app.ball());
    app.service()->close();
    QVERIFY(drift::ProceduralAuthoringService::saveToLibrary(kBall, false).ok);
    app.state.projectFile()->newProject(true);
    const QByteArray original = readAll(library(QStringLiteral("ball/main.lua")));

    SceneGraphSession *ball = app.service()->open(kBall);
    QVERIFY(ball);
    QCOMPARE(ball->scope(), Scope::Library);
    QVERIFY(!QFileInfo::exists(app.dir()));

    // An edit that is refused, and one that is only tried, copy nothing.
    QCOMPARE(ball->apply({removeNode("nope")}).code, QStringLiteral("not_found"));
    QVERIFY(ball->tryOut({setInput("ball", "segments", 9)}).runs);
    QVERIFY(!QFileInfo::exists(app.dir()));

    QSignalSpy copied(ball, &SceneGraphSession::copiedToProject);
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    QCOMPARE(copied.size(), 1);
    QCOMPARE(ball->scope(), Scope::Project);
    QVERIFY(ball->flush());
    QCOMPARE(proceduralForId(kBall).packageDir, app.dir());
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), ball->lua());
    QVERIFY(ball->lua() != original);
    QCOMPARE(readAll(library(QStringLiteral("ball/main.lua"))), original);
}

void TestSceneGraph::changedOutside()
{
    App app;
    QVERIFY(app.ball());
    app.service()->close();
    const QString script = app.dir() + QStringLiteral("/main.lua");
    const QByteArray generated = readAll(script);

    // A checkout on Windows is no change.
    QVERIFY(writeFile(script, QByteArray(generated).replace("\n", "\r\n")));
    SceneGraphSession *ball = app.service()->open(kBall);
    QCOMPARE(ball->state(), State::Graph);
    QVERIFY(!ball->behind());
    app.service()->close();

    const QByteArray byHand = generated + "\n-- by hand\n";
    QVERIFY(writeFile(script, byHand));
    ball = app.service()->open(kBall);
    QCOMPARE(ball->state(), State::ChangedOutside);
    QVERIFY(!ball->editable() && !ball->problem().isEmpty());
    QCOMPARE(ball->document().nodes.size(), defaultScene().nodes.size());
    QCOMPARE(ball->apply({setInput("ball", "segments", 9)}).code, QStringLiteral("changed_outside"));
    QVERIFY(ball->flush());
    QCOMPARE(readAll(script), byHand);

    trust(app.dir());
    QSignalSpy restored(ball, &SceneGraphSession::restoreFinished);
    QVERIFY(ball->restoreFromGraph().has_value());
    QTRY_COMPARE(restored.size(), 1);
    QVERIFY(restored.first().first().toBool());
    QCOMPARE(ball->state(), State::Graph);
    QCOMPARE(readAll(script), generated);
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
}

void TestSceneGraph::changedOutsideWhileEditing()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QString script = app.dir() + QStringLiteral("/main.lua");
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    const QByteArray wanted = compile(ball->document(), {}).lua;
    const QByteArray byHand = readAll(script) + "\n-- by hand\n";
    QVERIFY(writeFile(script, byHand));

    // The hand edit wins and is what draws once it may; the graph keeps its own for a restore.
    QVERIFY(!ball->flush());
    QCOMPARE(ball->state(), State::ChangedOutside);
    QCOMPARE(readAll(script), byHand);
    QVERIFY(shownLua().isEmpty() && !ball->codeAllowed());
    QVERIFY(!ball->restoreFromGraph().has_value());
    app.state.projectFile()->acceptSceneCode();
    QCOMPARE(shownLua(), QString::fromUtf8(byHand));
    QVERIFY(!ball->canUndo());
    QVERIFY(ball->restoreFromGraph().has_value());
    ball->settle();
    QCOMPARE(ball->state(), State::Graph);
    QCOMPARE(readAll(script), wanted);
    QVERIFY(ball->canUndo());

    // Another graph, say from a checkout: opened as it is.
    SceneDoc other = emptyScene();
    const QByteArray otherLua = compile(other, {}).lua;
    other.luaSha256 = luaHash(otherLua);
    QVERIFY(ball->apply({setInput("ball", "segments", 10)}).ok());
    QVERIFY(writeFile(app.dir() + QStringLiteral("/scene.json"), writeScene(other)));
    QVERIFY(writeFile(script, otherLua));
    QVERIFY(!ball->flush());
    QCOMPARE(ball->state(), State::Graph);
    QCOMPARE(ball->document().nodes.size(), 1);
    QCOMPARE(readAll(script), otherLua);
    QVERIFY(shownLua().isEmpty());
    app.state.projectFile()->acceptSceneCode();
    QCOMPARE(shownLua(), QString::fromUtf8(otherLua));
}

void TestSceneGraph::interruptedWriteLosesNothing()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QStringList names{QStringLiteral("scene.json"), QStringLiteral("procedural.json"), QStringLiteral("main.lua")};
    QList<QByteArray> before;
    for (const QString &name : names)
        before.append(readAll(app.dir() + QLatin1Char('/') + name));
    SceneOp rename;
    rename.kind = SceneOp::Kind::Expose;
    rename.input = QStringLiteral("ball.segments");
    QVERIFY(ball->apply({rename}).ok());
    QVERIFY(ball->flush());
    QList<QByteArray> after;
    for (const QString &name : names)
        after.append(readAll(app.dir() + QLatin1Char('/') + name));
    app.service()->close();

    // Killed after the first and the second file: the old script is still there, and nothing overwrites
    // it without being asked.
    for (int written = 1; written < names.size(); ++written) {
        for (int i = 0; i < names.size(); ++i)
            QVERIFY(writeFile(app.dir() + QLatin1Char('/') + names.at(i), i < written ? after.at(i) : before.at(i)));
        trust(app.dir());
        ball = app.service()->open(kBall);
        QCOMPARE(ball->state(), State::ChangedOutside);
        QVERIFY(app.service()->flush());
        QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), before.at(2));
        QVERIFY(ball->restoreFromGraph().has_value());
        ball->settle();
        QCOMPARE(ball->state(), State::Graph);
        for (int i = 0; i < names.size(); ++i)
            QCOMPARE(readAll(app.dir() + QLatin1Char('/') + names.at(i)), after.at(i));
        app.service()->close();
    }
}

void TestSceneGraph::unusableFiles()
{
    App app;
    QVERIFY(app.ball());
    app.service()->close();
    const QString file = app.dir() + QStringLiteral("/scene.json");
    const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));
    const QList<std::pair<QByteArray, State>> cases{
        {"{\"format\": 99, \"nodes\": []}", State::NewerFormat},
        {"{ not json", State::Unreadable},
        {QByteArray(int(kMaxSceneBytes) + 1, ' '), State::Unreadable},
    };
    for (const auto &[bytes, state] : cases) {
        QVERIFY(writeFile(file, bytes));
        SceneGraphSession *ball = app.service()->open(kBall);
        QVERIFY(ball);
        QCOMPARE(ball->state(), state);
        QVERIFY(!ball->problem().isEmpty());
        QCOMPARE(ball->apply({moveNode("ball", 1)}).code, QStringLiteral("changed_outside"));
        QVERIFY(!ball->restoreFromGraph().has_value());
        app.service()->close();
        QCOMPARE(readAll(file), bytes);
    }
    SceneGraphSession *ball = app.service()->open(kBall);
    QVERIFY(!ball->convertToScript().has_value());
    QVERIFY(QFileInfo::exists(file));
    app.state.projectFile()->acceptSceneCode();
    QVERIFY(ball->convertToScript().has_value());
    QVERIFY(!QFileInfo::exists(file));
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
}

void TestSceneGraph::convertsToAScript()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    const QByteArray lua = compile(ball->document(), {}).lua;
    QVERIFY(ball->convertToScript().has_value());
    QCOMPARE(ball->state(), State::Script);
    QVERIFY(!ball->canUndo() && !ball->editable());
    QVERIFY(!QFileInfo::exists(app.dir() + QStringLiteral("/scene.json")));
    QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);
    QCOMPARE(shownLua(), QString::fromUtf8(lua));
    QCOMPARE(ball->apply({moveNode("ball", 1)}).code, QStringLiteral("script_scene"));
    QVERIFY(!ball->convertToScript().has_value());
    reloadProceduralCatalog();
    QVERIFY(!proceduralForId(kBall).codeWithheld);
}

void TestSceneGraph::clipsHoldTheirParameters()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QVERIFY(app.state.addProceduralClip(kBall, -1, 0.0, {}).ok);
    const auto second = app.state.addProceduralClip(kBall, -1, 20.0, {});
    QVERIFY(second.ok);
    QCOMPARE(ball->clipCount(), 2);
    // A new clip holds the defaults, which is no use of them.
    QVERIFY(ball->parameterUses().isEmpty());

    QVERIFY(app.state.setProceduralParam(second.track, second.index, QStringLiteral("radius"), 222.0));
    QCOMPARE(ball->parameterUses().value(QStringLiteral("radius")).clips, 1);
    QCOMPARE(ball->parameterUses().value(QStringLiteral("radius")).animated, 0);
    SceneOp unexpose;
    unexpose.kind = SceneOp::Kind::Unexpose;
    unexpose.key = QStringLiteral("radius");
    const EditResult refused = ball->apply({unexpose});
    QCOMPARE(refused.code, QStringLiteral("in_use"));
    QCOMPARE(ball->revision(), 0);
    unexpose.force = true;
    QVERIFY(ball->apply({unexpose}).ok());
    ball->settle();
    QCOMPARE(proceduralForId(kBall).parameters.size(), 2);
    // The clip still has its value, for an undo.
    QCOMPARE(ball->parameterUses().value(QStringLiteral("radius")).clips, 2);
}

void TestSceneGraph::otherToolsKeepTheHistory()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    QVERIFY(app.service()->flush());

    QJsonObject manifest = drift::ProceduralAuthoringService::getSource(kBall).manifest;
    manifest.insert(QStringLiteral("displayName"), QStringLiteral("Renamed"));
    const auto updated = drift::ProceduralAuthoringService::update(kBall, manifest, {});
    QVERIFY2(updated.ok, qPrintable(updated.message));
    app.state.projectFile()->packagesEdited();
    QCOMPARE(app.service()->session(), ball);
    QCOMPARE(ball->packageName(), QStringLiteral("Renamed"));
    QVERIFY(ball->canUndo());

    // An unwritten edit is shown again after something read the files, and keeps their other changes.
    QVERIFY(ball->apply({setInput("ball", "segments", 10)}).ok());
    ball->settle();
    const QString edited = shownLua();
    reloadProceduralCatalog();
    QVERIFY(shownLua() != edited);
    app.state.projectFile()->packagesEdited();
    QCOMPARE(shownLua(), edited);
    QVERIFY(ball->flush());
    QCOMPARE(proceduralForId(kBall).displayName, QStringLiteral("Renamed"));

    QVERIFY(drift::ProceduralAuthoringService::remove(kBall).ok);
    app.state.projectFile()->packagesEdited();
    QCOMPARE(app.service()->session(), nullptr);
}

void TestSceneGraph::codeEditorSeesTheLastEdit()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    ProceduralEditorController editor(&app.state);
    QVERIFY(editor.open(kBall));
    QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
    const QByteArray lua = compile(ball->document(), {}).lua;
    const QString copy = editor.duplicate();
    QVERIFY(!copy.isEmpty());
    const QString dir = proceduralForId(copy).packageDir;
    QCOMPARE(readAll(dir + QStringLiteral("/main.lua")), lua);
    QCOMPARE(ProceduralSceneFile::state(dir), ProceduralSceneFile::State::Graph);
    QCOMPARE(app.service()->session(), ball);

    QVERIFY(ball->apply({setInput("ball", "segments", 8)}).ok());
    QVERIFY(editor.open(kBall));
    QCOMPARE(editor.saveToLibrary(false), QStringLiteral("ok"));
    QCOMPARE(readAll(library(QStringLiteral("ball/main.lua"))), compile(ball->document(), {}).lua);
    QVERIFY(ball->canUndo());
}

void TestSceneGraph::withheldSceneIsOnlyLookedAt()
{
    const QString path = m_tmp.filePath(QStringLiteral("foreign.drift"));
    SceneDoc doc;
    {
        App app;
        SceneGraphSession *ball = app.ball();
        QVERIFY(ball);
        // Ahead of its script, which would be run when it is opened.
        QVERIFY(ball->apply(failingScript()).ok());
        app.state.projectFile()->saveProject(QUrl::fromLocalFile(path));
        app.state.projectFile()->waitForSave();
        doc = ball->document();
    }
    wipeProfile();
    {
        App app;
        ProjectFileController *file = app.state.projectFile();
        file->loadProject(QUrl::fromLocalFile(path));
        QTRY_VERIFY_WITH_TIMEOUT(!file->projectLoadPending(), 20000);
        QCOMPARE(file->untrustedSceneCount(), 1);
        const QByteArray scene = readAll(app.dir() + QStringLiteral("/scene.json"));

        SceneGraphSession *ball = app.service()->open(kBall);
        QVERIFY(ball);
        QCOMPARE(ball->state(), State::Graph);
        QCOMPARE(ball->document().nodes, doc.nodes);
        QVERIFY(!ball->codeAllowed() && !ball->editable() && !ball->busy());
        QVERIFY(ball->errors().isEmpty());

        const QString refused = QStringLiteral("untrusted_scene_code");
        QCOMPARE(ball->apply({moveNode("ball", 5)}).code, refused);
        QCOMPARE(ball->tryOut({moveNode("ball", 5)}).edit.code, refused);
        TransformEdit move;
        move.translate = {1, 2, 3};
        QCOMPARE(ball->setTransform(QStringLiteral("spin"), move).code, refused);
        QVERIFY(!ball->convertToScript().has_value());
        QVERIFY(ball->flush());
        QCOMPARE(ball->document().nodes, doc.nodes);
        QCOMPARE(ball->revision(), 0);
        QVERIFY(!ball->scene() && shownLua().isEmpty());
        QCOMPARE(readAll(app.dir() + QStringLiteral("/scene.json")), scene);
        QVERIFY(proceduralForId(kBall).codeWithheld);
        QVERIFY(!file->hasUnsavedChanges());

        // Allowed, it is run after all, which finds the mistake, and can be edited.
        QSignalSpy state(ball, &SceneGraphSession::stateChanged);
        file->acceptSceneCode();
        QTRY_VERIFY(!state.isEmpty());
        QCOMPARE(app.service()->session(), ball);
        QVERIFY(ball->editable());
        QTRY_COMPARE(ball->errors().size(), 1);
        QCOMPARE(ball->errors().first().node, QStringLiteral("broken"));
        QVERIFY(ball->apply({removeNode("broken"), setInput("ball", "segments", 9)}).ok());
        file->saveProject(QUrl::fromLocalFile(path));
        file->waitForSave();
        QVERIFY(!ball->behind());
        QCOMPARE(file->untrustedSceneCount(), 0);
    }
    // What was edited here was made here.
    App app;
    app.state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!app.state.projectFile()->projectLoadPending(), 20000);
    QCOMPARE(app.state.projectFile()->untrustedSceneCount(), 0);
    SceneGraphSession *ball = app.service()->open(kBall);
    QVERIFY(ball && ball->editable());
}

void TestSceneGraph::shaderChangedOutsideDoesNotRun()
{
    const QString kFrag = QStringLiteral("#version 330 core\nout vec4 fragColor;\nvoid main() { fragColor = vec4(%1); }\n");
    const QByteArray changed = kFrag.arg(QStringLiteral("0.5")).toUtf8();
    // Before the edit has run, and when it is shown but not written.
    for (const bool shownFirst : {false, true}) {
        wipeProfile();
        App app;
        ProjectFileController *file = app.state.projectFile();
        SceneGraphSession *ball = app.ball();
        QVERIFY(ball);
        const auto added = drift::ProceduralAuthoringService::update(
            kBall, std::nullopt,
            {{QStringLiteral("glow.vert"), QStringLiteral("#version 330 core\nlayout(location = 0) in vec3 a_position;\n"
                                                          "void main() { gl_Position = vec4(a_position, 1.0); }\n")},
             {QStringLiteral("glow.frag"), kFrag.arg(QStringLiteral("1.0"))}});
        QVERIFY2(added.ok, qPrintable(added.message + added.errors.join(QLatin1Char('\n'))));
        file->packagesEdited();
        QCOMPARE(app.service()->session(), ball);
        const QByteArray lua = readAll(app.dir() + QStringLiteral("/main.lua"));

        QVERIFY(ball->apply({setInput("ball", "segments", 9)}).ok());
        const QByteArray wanted = compile(ball->document(), {}).lua;
        if (shownFirst) {
            ball->settle();
            QCOMPARE(shownLua(), QString::fromUtf8(wanted));
        }
        QVERIFY(writeFile(app.dir() + QStringLiteral("/glow.frag"), changed));
        QVERIFY(!ball->flush());
        QVERIFY(!ball->codeAllowed());
        QCOMPARE(ball->scene() != nullptr, shownFirst);
        QCOMPARE(file->untrustedSceneCount(), 1);
        QVERIFY(file->sceneCodeNoticeVisible());
        QVERIFY(shownLua().isEmpty());
        QVERIFY(proceduralForId(kBall).shaders.value(QStringLiteral("glow")).frag.isEmpty());
        QCOMPARE(readAll(app.dir() + QStringLiteral("/main.lua")), lua);

        // The edit was only waiting.
        file->acceptSceneCode();
        QTRY_COMPARE_WITH_TIMEOUT(readAll(app.dir() + QStringLiteral("/main.lua")), wanted, 5000);
        QCOMPARE(shownLua(), QString::fromUtf8(wanted));
        QVERIFY(proceduralForId(kBall).shaders.value(QStringLiteral("glow")).frag.contains(QStringLiteral("0.5")));
        QVERIFY(ball->editable() && ball->canUndo() && ball->errors().isEmpty());
        reloadProceduralCatalog();
        QVERIFY(!proceduralForId(kBall).codeWithheld);
    }
}

void TestSceneGraph::scriptChangedOutsideDoesNotRun()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const QString script = app.dir() + QStringLiteral("/main.lua");
    const QString before = shownLua();
    QVERIFY(writeFile(script, readAll(script) + "\n-- by hand\n"));

    // Reading the files again brings no unaccepted code in either.
    ball->reload();
    QCOMPARE(ball->state(), State::ChangedOutside);
    QVERIFY(!ball->codeAllowed() && shownLua().isEmpty());
    QCOMPARE(app.state.projectFile()->untrustedSceneCount(), 1);
    app.state.projectFile()->acceptSceneCode();
    QCOMPARE(shownLua(), before + QStringLiteral("\n-- by hand\n"));
}

void TestSceneGraph::movesATransformNode()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const auto clip = app.state.addProceduralClip(kBall, -1, 0.0, {});
    QVERIFY(clip.ok);
    ball->setClip(clip.id);
    TransformEdit move;
    move.translate = {10, 20, 30};
    QVERIFY(ball->setTransform(QStringLiteral("spin"), move).ok());
    QCOMPARE(ball->document().node(QStringLiteral("spin"))->inputs.value(QStringLiteral("translate")).toList(), (QVariantList{10.0, 20.0, 30.0}));

    TransformEdit turn;
    turn.rotate = {1, 2, 3};
    QCOMPARE(ball->setTransform(QStringLiteral("spin"), turn).code, QStringLiteral("type_mismatch"));
    QCOMPARE(ball->setTransform(QStringLiteral("ball"), move).code, QStringLiteral("not_found"));

    SceneOp expose;
    expose.kind = SceneOp::Kind::Expose;
    expose.input = QStringLiteral("spin.translate.y");
    expose.key = QStringLiteral("height");
    expose.min = -1000;
    expose.max = 1000;
    QVERIFY(ball->apply({expose}).ok());
    ball->settle();
    const int revision = ball->revision();
    move.translate = {10, 77, 30};
    QVERIFY(ball->setTransform(QStringLiteral("spin"), move).ok());
    QCOMPARE(ball->revision(), revision);
    QCOMPARE(app.state.project()->tracks().at(clip.track).clips.at(clip.index).procedural.parameters.value(QStringLiteral("height")).toDouble(), 77.0);
}

void TestSceneGraph::tryingOutChangesNothing()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    const SceneDoc doc = ball->document();
    const QString lua = shownLua();
    const TryResult good = ball->tryOut({setInput("ball", "segments", 9)});
    QVERIFY(good.runs && good.scene && good.errors.isEmpty());
    const TryResult bad = ball->tryOut(failingScript());
    QVERIFY(bad.edit.ok() && !bad.runs);
    QCOMPARE(bad.errors.first().node, QStringLiteral("broken"));
    QCOMPARE(ball->document(), doc);
    QCOMPARE(ball->revision(), 0);
    QVERIFY(!ball->canUndo() && !ball->busy());
    QCOMPARE(shownLua(), lua);
}

bool TestSceneGraph::Nested::make()
{
    graph = ball();
    if (!graph)
        return false;
    const auto transform = [](const char *id, const QVariantList &translate, const QVariantList &rotate, const QVariantList &scale) {
        SceneOp op;
        op.kind = SceneOp::Kind::Add;
        op.type = QStringLiteral("transform");
        op.node = QLatin1String(id);
        op.inputs = {{QStringLiteral("translate"), translate}, {QStringLiteral("rotate"), rotate}, {QStringLiteral("scale"), scale}};
        return op;
    };
    SceneOp cut;
    cut.kind = SceneOp::Kind::Disconnect;
    cut.to = QStringLiteral("out.geometry");
    const EditResult built = graph->apply({cut, transform("inner", {30, 10, 0}, {0, 0, 15}, {1, 1, 1}),
                                           transform("mid", {-40, 20, 50}, {20, 35, 0}, {1.5, 0.7, 1}),
                                           transform("outer", {60, -30, 0}, {0, 0, 50}, {-1.2, 1.2, 1.2}),
                                           connectTo("painted.geometry", "inner.geometry"), connectTo("inner.geometry", "mid.geometry"),
                                           connectTo("mid.geometry", "outer.geometry"), connectTo("outer.geometry", "out.geometry")});
    if (!built.ok()) {
        qWarning("%s", qPrintable(built.message));
        return false;
    }
    graph->settle();
    const auto added = state.addProceduralClip(kBall, -1, 0.0, {});
    if (!added.ok)
        return false;
    track = added.track;
    clip = added.index;
    placed().rotation.setKeyframe(0, 25.0);
    placed().rotationY.setKeyframe(0, 15.0);
    state.selectClip(track, clip);
    graph->setClip(added.id);
    graph->setSelection({QStringLiteral("inner")});
    state.preview()->setViewport3dOpen(true);
    state.preview()->setGizmoOrientation(QStringLiteral("world"));
    return draw() != nullptr;
}

std::shared_ptr<drift::ProceduralRequest> TestSceneGraph::Nested::draw()
{
    graph->settle();
    FrameCompositor compositor;
    compositor.setProject(state.project());
    FrameCompositor::RenderOptions options;
    options.editor.active = true;
    GpuScene scene;
    if (!compositor.buildSceneAt(0, options, &scene))
        return nullptr;
    for (const GpuItem &item : scene.items) {
        if (item.layer.procedural)
            return std::make_shared<drift::ProceduralRequest>(*item.layer.procedural);
    }
    return nullptr;
}

QVector3D TestSceneGraph::Nested::world(const QVector3D &local)
{
    const auto request = draw();
    if (!request || request->scene->meshes.empty())
        return {};
    return (request->model * QMatrix4x4(request->scene->meshes.front().transform.data()).transposed()).map(local);
}

QPointF TestSceneGraph::Nested::onScreen(const QVector3D &world)
{
    const QSizeF canvas(state.project()->width(), state.project()->height());
    const QVector4D h = drift::editorViewProjection(drift::EditorView3d::overview(canvas), canvas, drift::defaultSceneCamera(canvas))
                            .map(QVector4D(world, 1.f));
    return QPointF(h.x() / h.w(), h.y() / h.w());
}

drift::PreviewBox TestSceneGraph::Nested::drag(const char *tool, const char *handle, const QVector3D &from, const QVector3D &to)
{
    state.preview()->setGizmoTool(QLatin1String(tool));
    const drift::PreviewBox start = box();
    const QPointF press = onScreen(from);
    const QPointF now = onScreen(to);
    const QPointF half = (press + now) * 0.5;
    state.drag()->begin(QStringLiteral("gizmo"));
    state.preview()->applyGizmoDrag(start, QLatin1String(handle), press.x(), press.y(), half.x(), half.y(), {}, 1.0, 1);
    return state.preview()->applyGizmoDrag(start, QLatin1String(handle), press.x(), press.y(), now.x(), now.y(), {}, 1.0, 1);
}

void TestSceneGraph::nodeGizmoFollowsThePointer_data()
{
    QTest::addColumn<QString>("handle");
    QTest::addColumn<QVector3D>("by");
    QTest::newRow("x") << "x" << QVector3D(120, 0, 0);
    QTest::newRow("y") << "y" << QVector3D(0, -90, 0);
    QTest::newRow("z") << "z" << QVector3D(0, 0, 150);
}

// Nested under two transforms, one of which stretches and one mirrors, in a turned clip: what the
// renderer draws ends up where the pointer was dragged.
void TestSceneGraph::nodeGizmoFollowsThePointer()
{
    QFETCH(QString, handle);
    QFETCH(QVector3D, by);
    Nested app;
    QVERIFY(app.make());
    QCOMPARE(app.box().kind, QStringLiteral("sceneNode"));
    const QVector3D from = app.world();
    app.state.preview()->setGizmoTool(QStringLiteral("move"));
    const drift::GizmoGeometryView shown = app.state.preview()->gizmoGeometry(app.box(), 1.0, 1.0, 1);
    QVERIFY(shown.valid);
    QCOMPARE(shown.handles.size(), 3);
    const QPointF off = shown.origin - app.onScreen(from);
    QVERIFY2(std::hypot(off.x(), off.y()) < 0.5, qPrintable(QStringLiteral("%1 %2").arg(off.x()).arg(off.y())));

    app.drag("move", qPrintable(handle), from, from + by);
    app.state.drag()->commit();
    const QVector3D to = app.world();
    QVERIFY2((to - from - by).length() < 0.5f,
             qPrintable(QStringLiteral("moved by %1 %2 %3").arg(to.x() - from.x()).arg(to.y() - from.y()).arg(to.z() - from.z())));
    // The graph says the same, so the next drag starts from there.
    const QPointF next = app.state.preview()->gizmoGeometry(app.box(), 1.0, 1.0, 1).origin - app.onScreen(to);
    QVERIFY(std::hypot(next.x(), next.y()) < 0.5);
}

void TestSceneGraph::nodeGizmoTurnsAndScales()
{
    Nested app;
    QVERIFY(app.make());
    app.state.preview()->setGizmoOrientation(QStringLiteral("local"));
    const QVector3D centre = app.world();

    // The sphere's own +x, dragged to where a quarter turn about its z puts it.
    app.drag("rotate", "z", app.world({100, 0, 0}), app.world({0, 100, 0}));
    app.state.drag()->commit();
    QVariantList turned = app.input("rotate");
    QVERIFY(std::abs(turned.at(0).toDouble()) < 0.05 && std::abs(turned.at(1).toDouble()) < 0.05);
    QVERIFY2(std::abs(turned.at(2).toDouble() - 105.0) < 0.05, qPrintable(turned.at(2).toString()));
    QVERIFY((app.world() - centre).length() < 0.01f);

    const auto scaled = [&](const char *handle, const QVector3D &from, const QVector3D &to) {
        app.drag("scale", handle, app.world(from), app.world(to));
        app.state.drag()->commit();
        const QVariantList s = app.input("scale");
        return QVector3D(s.at(0).toFloat(), s.at(1).toFloat(), s.at(2).toFloat());
    };
    const QVector3D x = scaled("x", {50, 0, 0}, {100, 0, 0});
    QVERIFY2((x - QVector3D(2, 1, 1)).length() < 0.01f, qPrintable(QStringLiteral("%1 %2 %3").arg(x.x()).arg(x.y()).arg(x.z())));
    const QVector3D y = scaled("y", {0, 50, 0}, {0, 75, 0});
    QVERIFY2((y - QVector3D(2, 1.5f, 1)).length() < 0.01f, qPrintable(QStringLiteral("%1 %2 %3").arg(y.x()).arg(y.y()).arg(y.z())));
    app.drag("scale", "xy", centre, centre);
    app.state.drag()->cancel();
    drift::GizmoDragOptions twice;
    twice.hasTyped = true;
    twice.typed = 2.0;
    const QVariantList single = app.input("scale");
    app.state.drag()->begin(QStringLiteral("gizmo"));
    app.state.preview()->applyGizmoDrag(app.box(), QStringLiteral("xy"), 0, 0, 0, 0, twice, 1.0, 1);
    app.state.drag()->commit();
    // The uniform handle takes z along.
    for (int i = 0; i < 3; ++i)
        QVERIFY(std::abs(app.input("scale").at(i).toDouble() - single.at(i).toDouble() * 2.0) < 1e-3);
}

void TestSceneGraph::nodeGizmoWritesExposedInputsToTheClip()
{
    Nested app;
    QVERIFY(app.make());
    SceneOp expose;
    expose.kind = SceneOp::Kind::Expose;
    expose.input = QStringLiteral("inner.translate");
    expose.key = QStringLiteral("place");
    expose.min = -5000;
    expose.max = 5000;
    const EditResult exposed = app.graph->apply({expose});
    QVERIFY2(exposed.ok(), qPrintable(exposed.message));
    QVERIFY(app.draw());
    const int revision = app.graph->revision();
    const auto values = [&] { return app.placed().procedural.parameters; };
    const auto before = values();

    const QVector3D from = app.world();
    app.drag("move", "x", from, from + QVector3D(80, 0, 0));
    app.state.drag()->commit();
    QVERIFY((app.world() - from - QVector3D(80, 0, 0)).length() < 0.5f);
    QCOMPARE(app.graph->revision(), revision);
    QVERIFY(values() != before);
    // Three numbers and two moves of the pointer, one step.
    app.state.undo();
    QCOMPARE(values(), before);

    QVERIFY((app.world() - from).length() < 0.01f);
    app.drag("move", "x", from, from + QVector3D(80, 0, 0));
    app.state.drag()->cancel();
    QCOMPARE(values(), before);
    QCOMPARE(app.graph->revision(), revision);
}

void TestSceneGraph::nodeGizmoDragIsOneStepOrNone()
{
    Nested app;
    QVERIFY(app.make());
    const SceneDoc before = app.graph->document();
    const drift::Project project = *app.state.project();
    const QVector3D from = app.world();
    app.drag("move", "x", from, from + QVector3D(80, 0, 0));
    app.state.drag()->cancel();
    QCOMPARE(app.graph->document(), before);
    QVERIFY((app.world() - from).length() < 0.01f);
    // The step before is the one that built the scene.
    QVERIFY(app.graph->undoText() != QObject::tr("Move node"));

    app.drag("move", "x", from, from + QVector3D(80, 0, 0));
    QTest::qWait(450); // the pointer rests
    app.drag("move", "x", from, from + QVector3D(80, 0, 0));
    app.state.drag()->commit();
    QVERIFY(app.graph->document() != before);
    app.graph->undo(); // the second drag, which began where the first one had left it
    app.graph->undo();
    QCOMPARE(app.graph->document(), before);
}

// The Transform "inner" is inside the clones, "mid" moves all of them.
void TestSceneGraph::gizmoAndOutlineWithACloner()
{
    Nested app;
    QVERIFY(app.make());
    const auto add = [](const char *type, const char *id, const QVariantMap &inputs = {}) {
        SceneOp op;
        op.kind = SceneOp::Kind::Add;
        op.type = QLatin1String(type);
        op.node = QLatin1String(id);
        op.inputs = inputs;
        return op;
    };
    const EditResult built = app.graph->apply({add("clone_linear", "row", {{QStringLiteral("count"), 3}, {QStringLiteral("step"), QVariantList{400.0, 0.0, 0.0}}}),
                                               add("cloner", "many"), connectTo("inner.geometry", "many.geometry"), connectTo("row.clones", "many.clones"),
                                               connectTo("many.geometry", "mid.geometry")});
    QVERIFY2(built.ok(), qPrintable(built.message));
    const auto places = [&] {
        QList<QVector3D> out;
        const auto request = app.draw();
        if (!request || request->scene->meshes.empty())
            return out;
        const drift::ProceduralMeshEntry &entry = request->scene->meshes.front();
        for (std::size_t i = 0; i < entry.mesh->instanceCount(); ++i)
            out.append((request->model * QMatrix4x4(entry.transform.data()).transposed() * QMatrix4x4(&entry.mesh->instances[i * 16]).transposed()).map(QVector3D()));
        return out;
    };
    app.state.preview()->setGizmoTool(QStringLiteral("move"));
    for (const char *node : {"inner", "mid"}) {
        app.graph->setSelection({QLatin1String(node)});
        const QList<QVector3D> from = places();
        QCOMPARE(from.size(), 3);

        // One outline around all of the clones.
        const std::vector<std::string> selected{node};
        const QList<drift::ProceduralNodeBox> boxes = drift::proceduralNodeBoxes(*app.draw()->scene, selected);
        QCOMPARE(boxes.size(), 1);
        QVERIFY2((boxes.first().max - boxes.first().min).x() > 800, node);

        QCOMPARE(app.box().kind, QStringLiteral("sceneNode"));
        // On the first clone for the one inside, on the origin of the group for the other.
        const QVector3D handle = qstrcmp(node, "inner") == 0 ? from.first() : app.world();
        const QPointF off = app.state.preview()->gizmoGeometry(app.box(), 1.0, 1.0, 1).origin - app.onScreen(handle);
        QVERIFY2(std::hypot(off.x(), off.y()) < 0.5, qPrintable(QStringLiteral("%1 %2").arg(off.x()).arg(off.y())));
        const QVector3D by(120, 0, 0);
        app.drag("move", "x", handle, handle + by);
        app.state.drag()->commit();
        const QList<QVector3D> to = places();
        QCOMPARE(to.size(), 3);
        for (int i = 0; i < 3; ++i)
            QVERIFY2((to.at(i) - from.at(i) - by).length() < 0.5f, node);
    }
}

void TestSceneGraph::clonesOverTheLimitWarn()
{
    App app;
    SceneGraphSession *ball = app.ball();
    QVERIFY(ball);
    SceneOp number;
    number.kind = SceneOp::Kind::Add;
    number.type = QStringLiteral("number");
    number.node = QStringLiteral("n");
    number.inputs = {{QStringLiteral("value"), 0.0}};
    SceneOp row = number;
    row.type = QStringLiteral("clone_linear");
    row.node = QStringLiteral("row");
    row.inputs.clear();
    SceneOp cloner = row;
    cloner.type = QStringLiteral("cloner");
    cloner.node = QStringLiteral("many");
    QVERIFY(ball->apply({number, row, cloner, connectTo("n.value", "row.count"), connectTo("row.clones", "many.clones"),
                         connectTo("spin.geometry", "many.geometry"), connectTo("many.geometry", "out.geometry")}).ok());
    ball->settle();
    QVERIFY(ball->errors().isEmpty());
    const auto clones = [&] {
        QStringList out;
        const QList<NodeError> warnings = ball->warnings();
        for (const NodeError &w : warnings) {
            if (w.code == QLatin1String("clones"))
                out.append(w.node + QLatin1String(": ") + w.message);
        }
        return out;
    };
    QCOMPARE(clones().size(), 1);
    QVERIFY2(clones().first().startsWith(QLatin1String("row: a count of ")), qPrintable(clones().first()));
    QVERIFY(ball->apply({setInput("n", "value", 4)}).ok());
    ball->settle();
    QVERIFY(clones().isEmpty());
}

void TestSceneGraph::nodeGizmoIsOnlyThereWhenItCanWork()
{
    Nested app;
    QVERIFY(app.make());
    PreviewController *preview = app.state.preview();
    preview->setGizmoTool(QStringLiteral("move"));
    QVERIFY(preview->sceneNodeNote().isEmpty());
    QVERIFY(preview->sceneNodeBox(0).kind.isEmpty());

    // Not a Transform, and several nodes.
    QSignalSpy changed(preview, &PreviewController::sceneNodeChanged);
    app.graph->setSelection({QStringLiteral("ball")});
    QVERIFY(!changed.isEmpty());
    QVERIFY(app.box().kind.isEmpty());
    app.graph->setSelection({QStringLiteral("inner"), QStringLiteral("mid")});
    QVERIFY(app.box().kind.isEmpty());
    app.graph->setSelection({QStringLiteral("inner")});

    // Another clip than the session's.
    app.state.clearSelection();
    QVERIFY(app.box().kind.isEmpty());
    app.state.selectClip(app.track, app.clip);
    QVERIFY(!app.box().kind.isEmpty());

    // A wire sets the rotation: no rings, and the drag is refused; the arrows stay.
    QVERIFY(app.graph->apply({connectTo("turn.vector", "inner.rotate")}).ok());
    QVERIFY(app.draw());
    preview->setGizmoTool(QStringLiteral("rotate"));
    QVERIFY(!preview->gizmoGeometry(app.box(), 1.0, 1.0, 1).valid);
    QVERIFY(!preview->sceneNodeNote().isEmpty());
    const int revision = app.graph->revision();
    app.drag("rotate", "z", app.world({100, 0, 0}), app.world({0, 100, 0}));
    app.state.drag()->commit();
    QCOMPARE(app.graph->revision(), revision);
    preview->setGizmoTool(QStringLiteral("move"));
    QVERIFY(preview->gizmoGeometry(app.box(), 1.0, 1.0, 1).valid);
    QVERIFY(preview->sceneNodeNote().isEmpty());

    // A second way to the output: the first one is moved, and the note says so.
    const QVector3D first = app.world();
    QVERIFY(app.graph->apply({connectTo("inner.geometry", "out.geometry")}).ok());
    QVERIFY(app.draw());
    const QPointF off = preview->gizmoGeometry(app.box(), 1.0, 1.0, 1).origin - app.onScreen(first);
    QVERIFY(std::hypot(off.x(), off.y()) < 0.5);
    QVERIFY(!preview->sceneNodeNote().isEmpty());

    // Its own camera.
    SceneOp camera;
    camera.kind = SceneOp::Kind::Add;
    camera.type = QStringLiteral("camera");
    camera.node = QStringLiteral("eye");
    const EditResult withCamera = app.graph->apply({camera, connectTo("eye.camera", "out.camera")});
    QVERIFY2(withCamera.ok(), qPrintable(withCamera.message));
    QVERIFY(app.draw());
    QVERIFY(app.box().kind.isEmpty());
    QVERIFY(!preview->sceneNodeNote().isEmpty());
}

QTEST_MAIN(TestSceneGraph)

#include "tst_scenegraph.moc"
