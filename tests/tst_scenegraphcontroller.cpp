#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/scenegraph/SceneGraphController.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneRegistry.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"

#include <QSettings>
#include <QStandardPaths>
#include <QtTest>

using namespace drift::scenegraph;

class TestSceneGraphController : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void controllerCallsMakeTheSameScriptAsOps();
    void makeCopyKeepsTheClipsValues();
    void codeChangedOutsideIsNotCopied();
    void inspectorShowsEveryNode();

private:
    static void wipeProfile();
};

void TestSceneGraphController::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_scenegraphcontroller"));
    wipeProfile();
}

void TestSceneGraphController::cleanupTestCase()
{
    wipeProfile();
}

void TestSceneGraphController::wipeProfile()
{
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    QSettings().clear();
    reloadProceduralCatalog();
}

void TestSceneGraphController::controllerCallsMakeTheSameScriptAsOps()
{
    AssetLibrary assets;
    AppController state{&assets};
    ProceduralEditorController editor(&state);
    SceneGraphController graph(&state, &editor);

    const auto made = state.sceneGraph()->createScene(QStringLiteral("ball"), QStringLiteral("Ball"),
                                                      SceneGraphService::Start::Empty);
    QVERIFY2(made.ok, qPrintable(made.message));
    SceneGraphSession *session = state.sceneGraph()->open(made.id);
    QVERIFY(session);

    const auto add = [&](const char *type) { return graph.addNode(QLatin1String(type), QPointF(0, 0)); };
    const QString time = add("time");
    const QString vector = add("vector");
    const QString sphere = add("sphere");
    const QString pbr = add("pbr");
    const QString material = add("set_material");
    const QString transform = add("transform");
    const QString sun = add("light_directional");
    const QString sky = add("environment");
    graph.setInputValue(time, QStringLiteral("speed"), 60.0, false);
    graph.setInputValue(pbr, QStringLiteral("baseColor"), QStringLiteral("#4fa3ff"), false);

    const auto wire = [&](const QString &from, const char *out, const QString &to, const char *in) {
        QVERIFY2(graph.connectPorts(from, QLatin1String(out), to, QLatin1String(in)), in);
    };
    wire(time, "time", vector, "y");
    wire(sphere, "geometry", material, "geometry");
    wire(pbr, "material", material, "material");
    wire(material, "geometry", transform, "geometry");
    wire(vector, "vector", transform, "rotate");
    wire(transform, "geometry", QStringLiteral("out"), "geometry#0");
    wire(sun, "light", QStringLiteral("out"), "light#0");
    wire(sky, "environment", QStringLiteral("out"), "environment");
    graph.exposeInput(time, QStringLiteral("speed"));
    graph.setExposedLabel(QStringLiteral("speed"), QStringLiteral("Speed"));
    graph.setExposedRange(QStringLiteral("speed"), 0, 360);

    const auto node = [](const QString &id, const char *type, const QVariantMap &inputs = {}) {
        SceneOp op;
        op.kind = SceneOp::Kind::Add;
        op.type = QLatin1String(type);
        op.node = id;
        op.inputs = inputs;
        return op;
    };
    const auto link = [](const QString &from, const QString &to) {
        SceneOp op;
        op.kind = SceneOp::Kind::Connect;
        op.from = from;
        op.to = to;
        return op;
    };
    SceneOp expose;
    expose.kind = SceneOp::Kind::Expose;
    expose.input = time + QStringLiteral(".speed");
    expose.key = QStringLiteral("speed");
    expose.label = QStringLiteral("Speed");
    expose.min = 0;
    expose.max = 360;
    const EditResult ops = applyOps(emptyScene(), {
        node(time, "time", {{QStringLiteral("speed"), 60.0}}), node(vector, "vector"), node(sphere, "sphere"),
        node(pbr, "pbr", {{QStringLiteral("baseColor"), QStringLiteral("#4fa3ff")}}), node(material, "set_material"),
        node(transform, "transform"), node(sun, "light_directional"), node(sky, "environment"),
        link(time + QStringLiteral(".time"), vector + QStringLiteral(".y")),
        link(sphere + QStringLiteral(".geometry"), material + QStringLiteral(".geometry")),
        link(pbr + QStringLiteral(".material"), material + QStringLiteral(".material")),
        link(material + QStringLiteral(".geometry"), transform + QStringLiteral(".geometry")),
        link(vector + QStringLiteral(".vector"), transform + QStringLiteral(".rotate")),
        link(transform + QStringLiteral(".geometry"), QStringLiteral("out.geometry")),
        link(sun + QStringLiteral(".light"), QStringLiteral("out.light")),
        link(sky + QStringLiteral(".environment"), QStringLiteral("out.environment")),
        expose});
    QVERIFY2(ops.ok(), qPrintable(ops.message));

    QTRY_VERIFY_WITH_TIMEOUT(!session->busy() && !session->behind(), 20000);
    QCOMPARE(session->lua(), compile(ops.doc, {}).lua);
    QVERIFY(session->errors().isEmpty());
    QCOMPARE(graph.lua(), QString::fromUtf8(session->lua()));
}

void TestSceneGraphController::inspectorShowsEveryNode()
{
    wipeProfile();
    AssetLibrary assets;
    AppController state{&assets};
    ProceduralEditorController editor(&state);
    SceneGraphController graph(&state, &editor);
    const auto made = state.sceneGraph()->createScene(QStringLiteral("all"), QStringLiteral("All"), SceneGraphService::Start::Empty);
    QVERIFY2(made.ok, qPrintable(made.message));
    QVERIFY(state.sceneGraph()->open(made.id));
    for (const NodeDef &def : allNodeDefs()) {
        const QString id = def.type == QLatin1String("output") ? QStringLiteral("out") : graph.addNode(def.type, QPointF(0, 0));
        const SceneNodeInfo info = graph.nodeInfo(id);
        QCOMPARE(info.type, def.type);
        QVERIFY2(!info.typeName.isEmpty() && !info.description.isEmpty(), qPrintable(def.type));
        for (const SceneInputView &in : info.inputs)
            QVERIFY2(!in.label.isEmpty() && !in.typeLabel.isEmpty(), qPrintable(def.type + QLatin1Char('.') + in.id));
    }
    const QString path = graph.addNode(QStringLiteral("clone_path"), QPointF(0, 0));
    QStringList inputs;
    const QList<SceneInputView> shown = graph.nodeInfo(path).inputs;
    for (const SceneInputView &in : shown)
        inputs.append(in.id);
    QCOMPARE(inputs, (QStringList{QStringLiteral("points"), QStringLiteral("count"), QStringLiteral("offset")}));
}

void TestSceneGraphController::makeCopyKeepsTheClipsValues()
{
    wipeProfile();
    AssetLibrary assets;
    AppController state{&assets};
    ProceduralEditorController editor(&state);
    SceneGraphController graph(&state, &editor);
    QObject viewer;
    graph.watch(&viewer);

    QVERIFY(graph.newScene());
    const int t = state.selectedTrack();
    const int c = state.selectedClip();
    const auto clip = [&] { return state.project()->tracks().at(t).clips.at(c).procedural; };
    const QString original = clip().packageId;
    QCOMPARE(graph.packageId(), original);
    QVERIFY(state.setProceduralParam(t, c, QStringLiteral("radius"), 200));
    QVERIFY(state.setProceduralColorParam(t, c, QStringLiteral("tint"), QStringLiteral("#ff0000")));
    graph.keyframeInput(QStringLiteral("clock"), QStringLiteral("speed"));
    const auto before = clip();
    QVERIFY(before.paramKeyframes.contains(QStringLiteral("speed")));

    QVERIFY(graph.makeCopy());
    QVERIFY(clip().packageId != original);
    QCOMPARE(graph.packageId(), clip().packageId);
    QCOMPARE(clip().parameters, before.parameters);
    QCOMPARE(clip().paramKeyframes, before.paramKeyframes);

    state.undo();
    QCOMPARE(clip().packageId, original);
    QCOMPARE(clip().parameters, before.parameters);
}

void TestSceneGraphController::codeChangedOutsideIsNotCopied()
{
    wipeProfile();
    AssetLibrary assets;
    AppController state{&assets};
    ProceduralEditorController editor(&state);
    SceneGraphController graph(&state, &editor);
    QObject viewer;
    graph.watch(&viewer);
    QVERIFY(graph.newScene());
    const QString id = graph.packageId();
    QVERIFY(editor.open(id));
    QVERIFY(state.sceneGraph()->flush());
    const qsizetype count = proceduralIds().size();

    // The graph's files stay the same, so nothing but the hash can tell.
    QFile shader(proceduralForId(id).packageDir + QStringLiteral("/extra.glsl"));
    QVERIFY(shader.open(QIODevice::WriteOnly) && shader.write("// from elsewhere\n") > 0);
    shader.close();
    QVERIFY(!proceduralForId(id).codeWithheld);
    QVERIFY(!graph.makeCopy());
    QVERIFY(proceduralForId(id).codeWithheld);
    QVERIFY(state.projectFile()->sceneCodeNoticeVisible());
    QVERIFY(editor.duplicate().isEmpty());
    QCOMPARE(proceduralIds().size(), count);

    state.projectFile()->acceptSceneCode();
    QVERIFY(graph.makeCopy());
    QCOMPARE(proceduralIds().size(), count + 1);
}

QTEST_MAIN(TestSceneGraphController)

#include "tst_scenegraphcontroller.moc"
