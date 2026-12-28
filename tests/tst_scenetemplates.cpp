#include "core/project/parts/SaveParts.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/scenegraph/SceneCompiler.h"
#include "app/scenegraph/SceneDoc.h"
#include "app/scenegraph/SceneGraphService.h"
#include "app/scenegraph/SceneTemplateController.h"
#include "app/scenegraph/SceneTemplateService.h"
#include "core/project/Project.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/packages/procedurals/SceneTemplateCatalog.h"
#include "engine/project/ProjectBundle.h"
#include "engine/project/ProjectDependencies.h"
#include "engine/render3d/procedural/ProceduralClipRenderer.h"
#include "engine/render3d/scene/SceneCamera3d.h"

#include <QImage>
#include <QJsonDocument>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

using namespace drift::scenegraph;
using drift::SceneTemplate;

namespace {

const QString kGraph = QStringLiteral("template.test_graph");
const QString kScript = QStringLiteral("template.test_script");

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

SceneDoc documentOf(const QString &packageId)
{
    return parseScene(readAll(proceduralForId(packageId).packageDir + QStringLiteral("/scene.json"))).doc;
}

// "<text>" for text of the templates.
class Marked : public QTranslator
{
public:
    QString translate(const char *context, const char *text, const char *, int) const override
    {
        return qstrcmp(context, "SceneTemplates") == 0 ? QLatin1Char('<') + QString::fromUtf8(text) + QLatin1Char('>') : QString();
    }
    bool isEmpty() const override { return false; }
};

} // namespace

class TestSceneTemplates : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanupTestCase();

    void scanLeavesBrokenOnesOut();
    void search();
    void graphIsCopied_data();
    void graphIsCopied();
    void scriptIsCopied();
    void everyUseIsItsOwn();
    void addIsOneStep();
    void refusalsMakeNothing();
    void replace();
    void replaceKeepsANameOfTheUsers();
    void textIsTranslated();
    void libraryItems();
    void projectOpensWithoutTheTemplate();
    void gallery();
    void bundled_data();
    void bundled();
    void bundledTextIsInTheCatalogue();

private:
    struct App
    {
        AssetLibrary assets;
        AppController state{&assets};

        drift::Clip clip(const SceneTemplateResult &at) const { return state.project()->tracks().at(at.track).clips.at(at.index); }
        QStringList packages() const
        {
            return QDir(state.projectFile()->packagesRoot()).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        }
        int clipCount() const
        {
            int n = 0;
            for (const drift::Track &track : state.project()->tracks())
                n += int(track.clips.size());
            return n;
        }
    };

    static void wipeProfile();

    static QString s_appData;
    QTemporaryDir m_tmp;
};

QString TestSceneTemplates::s_appData;

void TestSceneTemplates::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_scenetemplates"));
    s_appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void TestSceneTemplates::init()
{
    wipeProfile();
    drift::reloadSceneTemplates({QStringLiteral(DRIFT_TEST_DATA_DIR "/scene-templates")});
}

void TestSceneTemplates::cleanupTestCase()
{
    wipeProfile();
}

void TestSceneTemplates::wipeProfile()
{
    QDir(s_appData).removeRecursively();
    QSettings().clear();
    reloadProceduralCatalog();
}

void TestSceneTemplates::scanLeavesBrokenOnesOut()
{
    const QList<SceneTemplate> all = sceneTemplates();
    QCOMPARE(all.size(), 2);
    QCOMPARE(all.at(0).package.id, kGraph);
    QCOMPARE(all.at(0).state, ProceduralSceneFile::State::Graph);
    QCOMPARE(all.at(0).source, SceneTemplate::Source::Bundled);
    QCOMPARE(all.at(0).package.keywords, (QStringList{QStringLiteral("metal"), QStringLiteral("sphere")}));
    QCOMPARE(QFileInfo(all.at(0).package.thumbnailPath).fileName(), QStringLiteral("card.png"));
    QCOMPARE(all.at(1).package.id, kScript);
    QCOMPARE(all.at(1).state, ProceduralSceneFile::State::Script);
    // They are no packages a clip can use.
    QVERIFY(!hasProcedural(kGraph));
}

void TestSceneTemplates::search()
{
    const SceneTemplate ball = sceneTemplates().first();
    for (const char *query : {"", " BALL ", "metal", "background", "middle"})
        QVERIFY2(matchesTemplate(ball, QLatin1String(query)), query);
    QVERIFY(!matchesTemplate(ball, QStringLiteral("neon")));
}

void TestSceneTemplates::graphIsCopied_data()
{
    QTest::addColumn<QString>("root");
    QTest::newRow("files") << QStringLiteral(DRIFT_TEST_DATA_DIR "/scene-templates");
    QTest::newRow("resources") << QStringLiteral(":/packages/scene-templates");
}

void TestSceneTemplates::graphIsCopied()
{
    QFETCH(QString, root);
    drift::reloadSceneTemplates({root});
    App app;
    const auto added = addTemplate(&app.state, kGraph, {.at = 2.0, .duration = 3.0, .params = {{QStringLiteral("radius"), 80.0}}});
    QVERIFY2(added.ok, qPrintable(added.message));
    QCOMPARE(added.packageId, QStringLiteral("user.test_graph"));
    QVERIFY(app.state.projectFile()->hasUnsavedChanges());

    const drift::ProceduralPackage package = proceduralForId(added.packageId);
    QVERIFY(package.valid && !package.codeWithheld);
    QCOMPARE(package.packageDir, app.state.projectFile()->packagesRoot() + QStringLiteral("/test_graph"));
    QCOMPARE(package.displayName, QStringLiteral("Golden ball"));
    QCOMPARE(package.category, QStringLiteral("backgrounds"));
    QCOMPARE(QFileInfo(package.thumbnailPath).fileName(), QStringLiteral("card.png"));
    QVERIFY(QFileInfo::exists(package.thumbnailPath));
    // The script is made here and now, not taken from the template.
    QVERIFY(package.luaSource.contains(QStringLiteral("scene:add")));
    QCOMPARE(ProceduralSceneFile::state(package.packageDir), ProceduralSceneFile::State::Graph);
    QCOMPARE(package.parameters.size(), 1);

    const drift::Clip clip = app.clip(added);
    QCOMPARE(clip.id, added.clipId);
    QCOMPARE(clip.name, QStringLiteral("Golden ball"));
    QCOMPARE(clip.procedural.packageId, added.packageId);
    QCOMPARE(clip.procedural.parameters.value(QStringLiteral("radius")).toDouble(), 80.0);
    QCOMPARE(clip.timelineStart, drift::secondsToUs(2.0));
    QCOMPARE(clip.timelineDuration, drift::secondsToUs(3.0));

    const auto ran = drift::ProceduralAuthoringService::evaluate({.packageId = added.packageId});
    QVERIFY2(ran.ok, qPrintable(ran.errors.join(QLatin1Char('\n'))));
    QCOMPARE(ran.meshes.size(), 1);
    QVERIFY(app.state.sceneGraph()->open(added.packageId)->editable());
}

void TestSceneTemplates::scriptIsCopied()
{
    App app;
    const auto added = addTemplate(&app.state, kScript, {.name = QStringLiteral("My box")});
    QVERIFY2(added.ok, qPrintable(added.message));
    const drift::ProceduralPackage package = proceduralForId(added.packageId);
    QCOMPARE(package.luaSource.toUtf8(), readAll(QStringLiteral(DRIFT_TEST_DATA_DIR "/scene-templates/script/main.lua")));
    QCOMPARE(ProceduralSceneFile::state(package.packageDir), ProceduralSceneFile::State::Script);
    QCOMPARE(app.clip(added).name, QStringLiteral("My box"));
    QCOMPARE(app.clip(added).procedural.parameters.value(QStringLiteral("size")).toDouble(), 200.0);
}

void TestSceneTemplates::everyUseIsItsOwn()
{
    App app;
    const auto first = addTemplate(&app.state, kGraph);
    const auto second = addTemplate(&app.state, kGraph);
    QVERIFY(first.ok && second.ok);
    QCOMPARE(second.packageId, QStringLiteral("user.test_graph2"));

    SceneGraphSession *graph = app.state.sceneGraph()->open(first.packageId);
    QVERIFY(graph);
    SceneOp op;
    op.kind = SceneOp::Kind::Set;
    op.node = QStringLiteral("ball");
    op.inputs.insert(QStringLiteral("segments"), 9);
    QVERIFY(graph->apply({op}).ok());
    // Using a template writes what is still pending in the open scene first.
    QVERIFY(addTemplate(&app.state, kGraph).ok);
    QCOMPARE(documentOf(first.packageId).node(QStringLiteral("ball"))->inputs.value(QStringLiteral("segments")).toInt(), 9);
    QVERIFY(!documentOf(second.packageId).node(QStringLiteral("ball"))->inputs.contains(QStringLiteral("segments")));
}

void TestSceneTemplates::addIsOneStep()
{
    App app;
    const auto added = addTemplate(&app.state, kGraph);
    QVERIFY(added.ok);
    QCOMPARE(app.clipCount(), 1);
    app.state.undo();
    QCOMPARE(app.clipCount(), 0);
    // Redo needs it.
    QVERIFY(hasProcedural(added.packageId));
    app.state.redo();
    QCOMPARE(app.clip(added).procedural.packageId, added.packageId);
}

void TestSceneTemplates::refusalsMakeNothing()
{
    App app;
    QCOMPARE(addTemplate(&app.state, QStringLiteral("template.test_broken")).code, QStringLiteral("not_found"));
    QCOMPARE(addTemplate(&app.state, kGraph, {.params = {{QStringLiteral("nope"), 1}}}).code, QStringLiteral("bad_args"));
    QCOMPARE(replaceWithTemplate(&app.state, 0, 0, kGraph).code, QStringLiteral("bad_args"));
    QVERIFY(app.packages().isEmpty());
    QCOMPARE(app.clipCount(), 0);
}

void TestSceneTemplates::replace()
{
    App app;
    const auto added = addTemplate(&app.state, kGraph, {.at = 1.0, .params = {{QStringLiteral("radius"), 80.0}}});
    QVERIFY(added.ok);
    const auto replaced = replaceWithTemplate(&app.state, added.track, added.index, kScript);
    QVERIFY2(replaced.ok, qPrintable(replaced.message));
    QCOMPARE(replaced.clipId, added.clipId);
    const drift::Clip clip = app.clip(added);
    QCOMPARE(clip.procedural.packageId, replaced.packageId);
    QCOMPARE(clip.procedural.parameters.keys(), QStringList{QStringLiteral("size")});
    QCOMPARE(clip.name, QStringLiteral("Scripted box"));
    QCOMPARE(clip.timelineStart, drift::secondsToUs(1.0));
    QVERIFY(hasProcedural(added.packageId));

    app.state.undo();
    QCOMPARE(app.clip(added).procedural.packageId, added.packageId);
    QCOMPARE(app.clip(added).procedural.parameters.value(QStringLiteral("radius")).toDouble(), 80.0);
    QCOMPARE(app.clip(added).name, QStringLiteral("Golden ball"));
}

void TestSceneTemplates::replaceKeepsANameOfTheUsers()
{
    App app;
    const auto added = addTemplate(&app.state, kGraph, {.name = QStringLiteral("Intro")});
    QVERIFY(added.ok);
    QVERIFY(replaceWithTemplate(&app.state, added.track, added.index, kScript).ok);
    QCOMPARE(app.clip(added).name, QStringLiteral("Intro"));
}

void TestSceneTemplates::textIsTranslated()
{
    Marked marked;
    QVERIFY(QCoreApplication::installTranslator(&marked));
    const auto cleanup = qScopeGuard([&] { QCoreApplication::removeTranslator(&marked); });
    const drift::ProceduralPackage shown = sceneTemplates().first().package;
    QCOMPARE(shown.displayName, QStringLiteral("<Golden ball>"));
    QCOMPARE(shown.parameters.first().label, QStringLiteral("<Radius>"));

    App app;
    const auto added = addTemplate(&app.state, kGraph);
    QVERIFY2(added.ok, qPrintable(added.message));
    const drift::ProceduralPackage package = proceduralForId(added.packageId);
    QCOMPARE(package.displayName, QStringLiteral("<Golden ball>"));
    QCOMPARE(package.parameters.first().label, QStringLiteral("<Radius>"));
    QCOMPARE(package.parameters.first().key, QStringLiteral("radius"));
    QCOMPARE(documentOf(added.packageId).exposed.first().label, QStringLiteral("<Radius>"));
}

void TestSceneTemplates::libraryItems()
{
    App app;
    const auto added = addTemplate(&app.state, kGraph);
    QVERIFY(added.ok);
    QCOMPARE(sceneTemplates().size(), 2);
    QVERIFY(drift::ProceduralAuthoringService::saveToLibrary(added.packageId, false).ok);
    const QList<SceneTemplate> all = sceneTemplates();
    QCOMPARE(all.size(), 3);
    QCOMPARE(all.last().source, SceneTemplate::Source::Library);
    QCOMPARE(all.last().package.id, added.packageId);

    // Used from another project it is a copy with an id of its own, not the shared package.
    app.state.projectFile()->newProject(true);
    const auto used = addTemplate(&app.state, added.packageId);
    QVERIFY2(used.ok, qPrintable(used.message));
    QCOMPARE(used.packageId, QStringLiteral("user.test_graph2"));
    QCOMPARE(app.packages(), QStringList{QStringLiteral("test_graph2")});
}

void TestSceneTemplates::projectOpensWithoutTheTemplate()
{
    const QString path = m_tmp.filePath(QStringLiteral("used.drift"));
    {
        App app;
        QVERIFY(addTemplate(&app.state, kGraph).ok);
        drift::bundle::WriteRequest request;
        request.projectId = app.state.project()->id();
        request.parts = drift::parts::writeParts(*app.state.project(), {});
        request.media = drift::bundle::collectMedia(*app.state.project(), false, app.state.projectFile()->packagesRoot());
        QVERIFY(drift::bundle::write(path, request, {}).has_value());
    }
    wipeProfile();
    drift::reloadSceneTemplates({m_tmp.path()});
    QVERIFY(sceneTemplates().isEmpty());

    App other;
    other.state.projectFile()->loadProject(QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!other.state.projectFile()->projectLoadPending(), 20000);
    QCOMPARE(other.clipCount(), 1);
    const drift::ProceduralPackage package = proceduralForId(QStringLiteral("user.test_graph"));
    QVERIFY(package.valid);
    QCOMPARE(ProceduralSceneFile::state(package.packageDir), ProceduralSceneFile::State::Graph);
}

void TestSceneTemplates::gallery()
{
    App app;
    SceneTemplateController gallery(&app.state);
    QSignalSpy replacing(&gallery, &SceneTemplateController::replaceChanged);
    gallery.refresh();
    QCOMPARE(gallery.templates().size(), 2);
    QCOMPARE(gallery.templates().first().label, QStringLiteral("Golden ball"));
    QCOMPARE(gallery.templates().first().parameters, QStringLiteral("Radius"));
    QVERIFY(gallery.libraryEmpty());
    app.state.setSelection({});
    QVERIFY(!gallery.beginReplace());

    QVERIFY(gallery.use(kGraph));
    QCOMPARE(app.clipCount(), 1);
    const drift::Clip *clip = nullptr;
    const auto find = [&] {
        for (int t = 0; t < app.state.project()->tracks().size(); ++t) {
            for (int i = 0; i < app.state.project()->tracks().at(t).clips.size(); ++i) {
                app.state.selectClip(t, i);
                clip = &std::as_const(*app.state.project()).tracks().at(t).clips.at(i);
            }
        }
    };
    find();
    QVERIFY(gallery.beginReplace());
    QCOMPARE(gallery.replaceClipId(), clip->id);
    QCOMPARE(gallery.replaceClipName(), QStringLiteral("Golden ball"));
    // Another scene for the same clip, whatever is selected by then.
    app.state.setSelection({});
    QVERIFY(gallery.use(kScript));
    QCOMPARE(app.clipCount(), 1);
    QVERIFY(gallery.replaceClipId().isEmpty());

    // The clip goes away while the gallery waits.
    find();
    QCOMPARE(clip->name, QStringLiteral("Scripted box"));
    QVERIFY(gallery.beginReplace());
    replacing.clear();
    app.state.undo();
    app.state.undo();
    QCOMPARE(app.clipCount(), 0);
    QVERIFY(gallery.replaceClipId().isEmpty());
    QVERIFY(!replacing.isEmpty());
}

void TestSceneTemplates::bundled_data()
{
    drift::reloadSceneTemplates({QStringLiteral(DRIFT_SCENE_TEMPLATES)});
    QCOMPARE(drift::sceneTemplateCatalog().size(), QDir(QStringLiteral(DRIFT_SCENE_TEMPLATES)).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size());
    QTest::addColumn<QString>("id");
    for (const SceneTemplate &item : drift::sceneTemplateCatalog())
        QTest::newRow(qPrintable(item.package.id)) << item.package.id;
}

void TestSceneTemplates::bundled()
{
    QFETCH(QString, id);
    drift::reloadSceneTemplates({QStringLiteral(DRIFT_SCENE_TEMPLATES)});
    const QList<SceneTemplate> all = drift::sceneTemplateCatalog();
    const auto item = std::find_if(all.cbegin(), all.cend(), [&](const SceneTemplate &t) { return t.package.id == id; });
    QVERIFY(item != all.cend());
    const drift::ProceduralPackage &package = item->package;
    QVERIFY2(package.valid, qPrintable(package.errorMessage));
    QCOMPARE(item->state, ProceduralSceneFile::State::Graph);
    QCOMPARE(QImage(package.thumbnailPath).size(), QSize(320, 320));

    // tools/scenethumbs has run since the graph or the compiler changed.
    const CompileResult compiled = compile(parseScene(readAll(package.packageDir + QStringLiteral("/scene.json"))).doc, {});
    QVERIFY2(compiled.errors.isEmpty(), qPrintable(compiled.errors.isEmpty() ? QString() : compiled.errors.first().message));
    QVERIFY2(compiled.warnings.isEmpty(), qPrintable(compiled.warnings.isEmpty() ? QString() : compiled.warnings.first().message));
    QCOMPARE(luaHash(compiled.lua), luaHash(package.luaSource.toUtf8()));

    for (const QSize canvas : {QSize(1920, 1080), QSize(1080, 1920), QSize(3840, 2160)}) {
        for (const double at : {0.0, 1.0, 5.0}) {
            auto request = drift::procedural3d::makeEvalRequest(package, {}, drift::secondsToUs(at), 30, canvas,
                                                                drift::defaultSceneCamera(canvas), 0, false);
            // What a phone allows, and far less of it than that. Not its time: this may be a debug build.
            request.budgets.maxVertices = 30000;
            request.budgets.maxInstances = 1000;
            request.budgets.maxShadowLights = 2;
            request.budgets.luaMemoryBytes = 24u * 1024u * 1024u;
            request.budgets.nativeMemoryBytes = 192u * 1024u * 1024u;
            request.budgets.deadlineMs = 5000;
            const drift::ProceduralScene scene = drift::ProceduralEvaluator::evaluate(
                request.source, request.params, request.time, request.camera, request.canvas, request.budgets, request.frame,
                request.seed, request.assets, request.shaders);
            QVERIFY2(scene.ok(), scene.errors.empty() ? "" : scene.errors.front().c_str());
            QVERIFY2(scene.log.empty(), scene.log.empty() ? "" : scene.log.front().c_str());
            QVERIFY(!scene.meshes.empty());
            QVERIFY(!scene.hasCamera);
        }
    }
}

void TestSceneTemplates::bundledTextIsInTheCatalogue()
{
    drift::reloadSceneTemplates({QStringLiteral(DRIFT_SCENE_TEMPLATES)});
    const QString table = QString::fromUtf8(readAll(QStringLiteral(DRIFT_SCENE_TEMPLATE_STRINGS)));
    QVERIFY(!table.isEmpty());
    for (const SceneTemplate &item : drift::sceneTemplateCatalog()) {
        QStringList texts{item.package.displayName, item.package.description};
        for (const ExposedInput &exposed : parseScene(readAll(item.package.packageDir + QStringLiteral("/scene.json"))).doc.exposed)
            texts << exposed.label << exposed.group;
        texts.removeAll(QString());
        for (const QString &text : std::as_const(texts))
            QVERIFY2(table.contains(QStringLiteral("QT_TRANSLATE_NOOP(\"SceneTemplates\", \"%1\")").arg(text)), qPrintable(text));
    }
}

QTEST_MAIN(TestSceneTemplates)

#include "tst_scenetemplates.moc"
