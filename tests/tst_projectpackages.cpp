#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/ProjectFolderController.h"
#include "app/farm/RenderQueue.h"
#include "app/farm/RenderTask.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/procedural/ProceduralEditorController.h"
#include "core/project/Project.h"
#include "core/project/SaveFileJson.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/encode/export/Exporter.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
#include "engine/packages/procedurals/ProceduralTrust.h"
#include "engine/procedural/ProceduralDiagnostics.h"
#include "engine/project/ProjectBundle.h"
#include "engine/project/ProjectDependencies.h"

#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

const char kVert[] = R"(#version 330 core
in vec3 a_position;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_proj;
void main() { gl_Position = u_proj * u_view * u_model * vec4(a_position, 1.0); }
)";

const char kFrag[] = R"(#version 330 core
out vec4 fragColor;
uniform sampler2D picture;
uniform vec3 u_tint;
void main() { fragColor = vec4(u_tint * texture(picture, vec2(0.5)).rgb, 1.0); }
)";

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A box in the middle of the canvas, its colour the product of the script's tint and a picture.
bool writePackage(const QString &dir, const QString &id, const QByteArray &tint)
{
    QImage picture(4, 4, QImage::Format_RGB32);
    picture.fill(Qt::white);
    return writeFile(dir + QStringLiteral("/procedural.json"),
                     QJsonDocument(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("displayName"), id}}).toJson())
        && writeFile(dir + QStringLiteral("/main.lua"),
                     "scene:add(geo.box(200, 200, 4):transform(mat.translate(canvas.w / 2, canvas.h / 2, 0)), 'main',"
                     " {picture = 'white.png', u_tint = {" + tint + "}})")
        && writeFile(dir + QStringLiteral("/main.vert"), kVert) && writeFile(dir + QStringLiteral("/main.frag"), kFrag)
        && picture.save(dir + QStringLiteral("/white.png"));
}

// Makes the package in `dir` one the scene graph wrote.
bool addScene(const QString &dir)
{
    return writeFile(dir + QStringLiteral("/scene.json"),
                     "{\"format\": 1, \"lua\": {\"sha256\": \"" + ProceduralSceneFile::luaHash(readAll(dir + QStringLiteral("/main.lua"))).toLatin1()
                         + "\", \"generator\": 1}, \"nodes\": []}\n");
}

// What the user allowing the package in `dir` does.
void trust(const QString &dir)
{
    ProceduralTrust::trust({ProceduralPackageLoader::loadPackage(dir, nullptr, {}, /*hashContent=*/true).contentHash});
}

// The project's package in `dir` with another tint, in memory only.
drift::ProceduralPackage tinted(const QString &dir, const QByteArray &from, const QByteArray &to)
{
    QByteArray lua = readAll(dir + QStringLiteral("/main.lua"));
    lua.replace(from, to);
    return ProceduralPackageStore::loadProjectPackage(dir, nullptr, {{}, lua});
}

const QByteArray kRed("1, 0, 0");
const QByteArray kGreen("0, 1, 0");

} // namespace

class TestProjectPackages : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanupTestCase();

    void bundleDrawsTheSameOnAnEmptyProfile();
    void textFontTravelsInABundle();
    void folderProjectCarriesItsPackages();
    void openingAnOlderProjectCopiesLibraryPackages();
    void missingPackageStaysMissing();
    void sameIdInTwoProjects();
    void packagesFollowSaves();
    void saveAsCopyOpensAsItsOwnProject();
    void undoAfterSaveAsKeepsTheCopy();
    void crashRecoveryKeepsPackages();
    void crashRecoveryReturnsToTheProjectFolder();
    void crashRecoveryWithoutTheProjectFolder();
    void editsLeaveTheLibraryAlone();
    void twoInstancesKeepTheirOwnPackages();
    void queuedJobCarriesItsPackages();
    void refusesUnsafePackages();
    void recordsAddonlessLibraryPackageAsMedia();
    void liveEditDrawsWithoutFiles();
    void liveEditLeavesARunningExportAlone();
    void sceneFileTravels();
    void graphOwnsScriptAndParameters();

    void sceneCodeWaitsForPermission();
    void acceptedSceneCodeStaysAccepted();
    void changedSceneCodeAsksAgain();
    void ownSceneCodeNeverAsks();
    void importChecksTheSceneLitShader();
    void exportsRefuseWaitingScenes();
    void queueRefusesCodeChangedWhileOpen();
    void sceneCodeNoticeFollowsTheOpenProject();

private:
    // A bundle with one 3D scene clip, then a profile that has never seen its package.
    void makeForeignProject(const QString &path);
    // What a crash of a session with `project` open leaves behind.
    bool writeRecovery(const drift::Project &project, const QString &originalPath, const QString &packagesDir) const;
    // As a new user on a new machine: nothing in the library, no unpacked projects.
    void wipeProfile();
    QString library(const QString &slug) const { return m_appData + QStringLiteral("/procedurals/") + slug; }
    static bool load(AppController &app, const QString &path);
    static bool save(AppController &app, const QString &path);
    static QImage render(const drift::Project &project);
    static QRgb centre(const drift::Project &project);

    QString m_appData;
    QTemporaryDir m_tmp;
};

#define REQUIRE_GL() \
    if (!GpuCompositor::isAvailable()) \
    QSKIP("OpenGL offscreen context unavailable")

void TestProjectPackages::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_projectpackages"));
    m_appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void TestProjectPackages::init()
{
    wipeProfile();
    QSettings().clear();
}

void TestProjectPackages::cleanupTestCase()
{
    wipeProfile();
    QSettings().clear();
}

void TestProjectPackages::wipeProfile()
{
    QDir(m_appData).removeRecursively();
    reloadProceduralCatalog();
}

bool TestProjectPackages::load(AppController &app, const QString &path)
{
    app.projectFile()->loadProject(QUrl::fromLocalFile(path));
    return QTest::qWaitFor([&] { return !app.projectFile()->projectLoadPending(); }, 20000)
        && app.projectFile()->currentProjectPath() == path;
}

bool TestProjectPackages::save(AppController &app, const QString &path)
{
    app.projectFile()->saveProject(QUrl::fromLocalFile(path));
    app.projectFile()->waitForSave();
    return app.projectFile()->currentProjectPath() == path && !app.projectFile()->hasUnsavedChanges();
}

QImage TestProjectPackages::render(const drift::Project &project)
{
    FrameCompositor compositor;
    compositor.setProject(&project);
    return compositor.compositeAt(drift::secondsToUs(1.0)).convertToFormat(QImage::Format_RGB32);
}

QRgb TestProjectPackages::centre(const drift::Project &project)
{
    const QImage image = render(project);
    return image.isNull() ? 0 : image.pixel(image.width() / 2, image.height() / 2);
}

void TestProjectPackages::bundleDrawsTheSameOnAnEmptyProfile()
{
    REQUIRE_GL();
    const QString path = m_tmp.filePath(QStringLiteral("travels.drift"));
    QImage before;
    {
        QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
        reloadProceduralCatalog();
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        before = render(*app.project());
        QCOMPARE(before.pixel(before.width() / 2, before.height() / 2), qRgb(255, 0, 0));
        QVERIFY(save(app, path));
    }

    wipeProfile();
    QVERIFY(!hasProcedural(QStringLiteral("user.box")));

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    QVERIFY(hasProcedural(QStringLiteral("user.box")));
    QVERIFY(!QFileInfo::exists(library(QStringLiteral("box"))));
    app.projectFile()->acceptSceneCode();
    QCOMPARE(render(*app.project()), before);
}

void TestProjectPackages::textFontTravelsInABundle()
{
#ifndef DRIFT_WITH_SKIA
    QSKIP("built without Skia");
#else
    REQUIRE_GL();
    // Without the catalog, Anton is a font only this user has.
    QTemporaryDir noCatalog;
    reloadFontCatalog({noCatalog.path()});
    const auto restore = qScopeGuard([] {
        removeUserFont(QStringLiteral("Anton"));
        reloadFontCatalog();
    });
    if (fontOrigin(QStringLiteral("Anton")) != FontOrigin::Missing)
        QSKIP("Anton is installed on this system");

    const QString path = m_tmp.filePath(QStringLiteral("title.drift"));
    const QString box = library(QStringLiteral("box"));
    QVERIFY(writePackage(box, QStringLiteral("user.box"), kRed));
    QVERIFY(writeFile(box + QStringLiteral("/procedural.json"),
                      R"({"id": "user.box", "texts": {"title": {"text": "HHH", "font": "Anton", "weight": 400, "size": 400}}})"));
    QVERIFY(writeFile(box + QStringLiteral("/main.lua"),
                      "for _, p in ipairs(geo.text('title')) do\n"
                      "  scene:add(p.mesh, 'drift.unlit', {baseColor = p.role == 'front' and {1, 0, 0} or {0, 1, 0}},\n"
                      "            {transform = mat.translate(canvas.w / 2, canvas.h / 2, 0)})\n"
                      "end"));
    QImage fallback, before;
    {
        reloadProceduralCatalog();
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        QCOMPARE(drift::bundle::collectMissingFonts(*app.project()).size(), 1);
        fallback = render(*app.project());
        QVERIFY(importUserFontFile(QStringLiteral(DRIFT_TEST_FONTS_DIR "/anton/Anton-400.ttf")));
        before = render(*app.project());
        QVERIFY(before != fallback);
        QCOMPARE(before.pixel(before.width() / 2, before.height() / 2), qRgb(255, 0, 0));
        const auto usage = drift::bundle::collectFontUsage(*app.project());
        QCOMPARE(usage.size(), 1);
        QCOMPARE(usage.first().family, QStringLiteral("Anton"));
        QCOMPARE(usage.first().weight, 400);
        QCOMPARE(usage.first().clips.size(), 1);
        // Fonts travel with a package of the project, not with a plain save.
        QSignalSpy finished(app.projectFile(), &ProjectFileController::packageFinished);
        app.projectFile()->packageProject(QUrl::fromLocalFile(path));
        QVERIFY(finished.wait(30000));
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
    }

    QVERIFY(removeUserFont(QStringLiteral("Anton")));
    wipeProfile();
    QCOMPARE(fontOrigin(QStringLiteral("Anton")), FontOrigin::Missing);

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    QCOMPARE(fontOrigin(QStringLiteral("Anton")), FontOrigin::User);
    QVERIFY(drift::bundle::collectMissingFonts(*app.project()).isEmpty());
    app.projectFile()->acceptSceneCode();
    QCOMPARE(render(*app.project()), before);
#endif
}

void TestProjectPackages::folderProjectCarriesItsPackages()
{
    QString path;
    {
        QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kGreen));
        reloadProceduralCatalog();
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        app.projectFile()->folder()->saveAsFolder(QUrl::fromLocalFile(m_tmp.path()), QStringLiteral("carried"));
        path = app.projectFile()->currentProjectPath();
        QVERIFY(path.endsWith(QStringLiteral("carried.driftproj")));
        QCOMPARE(app.projectFile()->packagesRoot(), path + QStringLiteral("/procedurals"));
        QVERIFY(QFileInfo::exists(path + QStringLiteral("/procedurals/box/main.lua")));
    }

    wipeProfile();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    QCOMPARE(proceduralForId(QStringLiteral("user.box")).packageDir, path + QStringLiteral("/procedurals/box"));
    app.projectFile()->acceptSceneCode();
    if (GpuCompositor::isAvailable())
        QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));

    // As a bundle it moves out of the folder, which keeps its own copy.
    const QString bundle = m_tmp.filePath(QStringLiteral("from-folder.drift"));
    QVERIFY(save(app, bundle));
    QVERIFY(!app.projectFile()->packagesRoot().startsWith(path));
    QVERIFY(QFileInfo::exists(app.projectFile()->packagesRoot() + QStringLiteral("/box/main.lua")));
    QVERIFY(QFileInfo::exists(path + QStringLiteral("/procedurals/box/main.lua")));
}

void TestProjectPackages::openingAnOlderProjectCopiesLibraryPackages()
{
    QVERIFY(writePackage(library(QStringLiteral("old")), QStringLiteral("user.old"), kRed));
    QVERIFY(writePackage(library(QStringLiteral("unused")), QStringLiteral("user.unused"), kRed));
    reloadProceduralCatalog();
    const QByteArray original = readAll(library(QStringLiteral("old/main.lua")));

    // What version 55 saved: the clip, and nothing about where its package is.
    drift::Project project;
    project.tracks().append(drift::Track{});
    drift::Track &track = project.tracks().last();
    track.id = QStringLiteral("shapes");
    track.type = drift::TrackType::Shape;
    drift::Clip clip;
    clip.id = QStringLiteral("proc");
    clip.type = drift::ClipType::Procedural;
    clip.procedural.packageId = QStringLiteral("user.old");
    clip.layer3d = true;
    clip.timelineDuration = clip.srcOut = drift::secondsToUs(4.0);
    track.clips.append(clip);
    QJsonObject json = project.toJson();
    json.insert(QStringLiteral("version"), 55);

    drift::bundle::WriteRequest request;
    request.projectId = project.id();
    request.document = QJsonDocument(json).toJson(QJsonDocument::Compact);
    const QString path = m_tmp.filePath(QStringLiteral("v55.drift"));
    QVERIFY(drift::bundle::write(path, request, {}).has_value());

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    QVERIFY(!app.projectFile()->hasUnsavedChanges());
    const QString root = app.projectFile()->packagesRoot();
    QVERIFY(ProceduralPackageStore::samePackage(root + QStringLiteral("/old"), library(QStringLiteral("old"))));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/unused")));
    QCOMPARE(proceduralForId(QStringLiteral("user.old")).packageDir, root + QStringLiteral("/old"));
    QCOMPARE(readAll(library(QStringLiteral("old/main.lua"))), original);

    // Saved again, it no longer needs the library.
    QVERIFY(save(app, path));
    wipeProfile();
    QVERIFY(load(app, path));
    QVERIFY(hasProcedural(QStringLiteral("user.old")));
}

void TestProjectPackages::missingPackageStaysMissing()
{
    const QString path = m_tmp.filePath(QStringLiteral("missing.drift"));
    QVERIFY(writePackage(library(QStringLiteral("gone")), QStringLiteral("user.gone"), kRed));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(QStringLiteral("user.gone"), -1, 0.0, {}).ok);
    QVERIFY(QDir(app.projectFile()->packagesRoot()).removeRecursively());
    wipeProfile();
    QVERIFY(save(app, path));
    QVERIFY(load(app, path));
    QVERIFY(!hasProcedural(QStringLiteral("user.gone")));
    int clips = 0;
    for (const drift::Track &track : app.project()->tracks()) {
        for (const drift::Clip &clip : track.clips)
            clips += clip.procedural.packageId == QLatin1String("user.gone") ? 1 : 0;
    }
    QCOMPARE(clips, 1);
}

void TestProjectPackages::sameIdInTwoProjects()
{
    REQUIRE_GL();
    const QString red = m_tmp.filePath(QStringLiteral("red.drift"));
    const QString green = m_tmp.filePath(QStringLiteral("green.drift"));
    for (const auto &[path, tint] : {std::pair{red, kRed}, std::pair{green, kGreen}}) {
        wipeProfile();
        QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), tint));
        reloadProceduralCatalog();
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        QVERIFY(save(app, path));
    }
    wipeProfile();

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, red));
    app.projectFile()->acceptSceneCode();
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));
    // What an export or thumbnail still running holds.
    const drift::Project snapshot = app.project()->detachedCopy();
    QVERIFY(load(app, green));
    app.projectFile()->acceptSceneCode();
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));
    QCOMPARE(centre(snapshot), qRgb(255, 0, 0));
    QVERIFY(load(app, red));
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));

    app.projectFile()->newProject();
    QVERIFY(!hasProcedural(QStringLiteral("user.box")));
}

void TestProjectPackages::packagesFollowSaves()
{
    AssetLibrary assets;
    AppController app(&assets);
    const QString unsavedRoot = app.projectFile()->packagesRoot();
    QVERIFY(!unsavedRoot.isEmpty());
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    QVERIFY(QFileInfo::exists(unsavedRoot + QStringLiteral("/box/main.lua")));

    // Undoing the clip leaves the package, so redo finds it.
    app.undo();
    app.redo();
    QVERIFY(QFileInfo::exists(unsavedRoot + QStringLiteral("/box/main.lua")));

    const QString first = m_tmp.filePath(QStringLiteral("first.drift"));
    QVERIFY(save(app, first));
    QCOMPARE(app.projectFile()->packagesRoot(), unsavedRoot);

    const QString second = m_tmp.filePath(QStringLiteral("second.drift"));
    app.projectFile()->saveProjectAs(QUrl::fromLocalFile(second));
    app.projectFile()->waitForSave();
    QCOMPARE(app.projectFile()->currentProjectPath(), second);
    const QString copyRoot = app.projectFile()->packagesRoot();
    QVERIFY(copyRoot != unsavedRoot);
    QVERIFY(ProceduralPackageStore::samePackage(copyRoot + QStringLiteral("/box"), unsavedRoot + QStringLiteral("/box")));

    // A change to the copy stays in the copy.
    const auto edited = drift::ProceduralAuthoringService::update(QStringLiteral("user.box"), std::nullopt,
                                                                  {{QStringLiteral("notes.glsl"), QStringLiteral("// copy\n")}});
    QVERIFY2(edited.ok, qPrintable(edited.message));
    QVERIFY(QFileInfo::exists(copyRoot + QStringLiteral("/box/notes.glsl")));
    QVERIFY(!QFileInfo::exists(unsavedRoot + QStringLiteral("/box/notes.glsl")));
    QVERIFY(load(app, first));
    QCOMPARE(app.projectFile()->packagesRoot(), unsavedRoot);
    QVERIFY(!proceduralForId(QStringLiteral("user.box")).packageDir.isEmpty());
    QVERIFY(!QFileInfo::exists(unsavedRoot + QStringLiteral("/box/notes.glsl")));
}

// The copy's file has to name the copy: opened under the original's id it would take over the
// original's folder, packages included.
void TestProjectPackages::saveAsCopyOpensAsItsOwnProject()
{
    const QString original = m_tmp.filePath(QStringLiteral("wedding.drift"));
    const QString copy = m_tmp.filePath(QStringLiteral("wedding-short.drift"));
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    app.projectFile()->setProjectName(QStringLiteral("Wedding"));
    QVERIFY(save(app, original));
    const QString originalId = app.project()->id();
    const QString originalRoot = app.projectFile()->packagesRoot();

    app.projectFile()->saveProjectAs(QUrl::fromLocalFile(copy));
    app.projectFile()->waitForSave();
    const QString copyId = app.project()->id();
    QVERIFY(copyId != originalId);
    QVERIFY(!app.projectFile()->hasUnsavedChanges());

    // Only in the original's folder, as an unsaved package edit there would be.
    QVERIFY(writeFile(originalRoot + QStringLiteral("/box/notes.txt"), "original"));
    app.projectFile()->newProject();
    QVERIFY(load(app, copy));
    QCOMPARE(app.project()->id(), copyId);
    QCOMPARE(app.projectFile()->projectName(), QStringLiteral("wedding-short"));
    QVERIFY(app.projectFile()->packagesRoot() != originalRoot);
    QCOMPARE(readAll(originalRoot + QStringLiteral("/box/notes.txt")), QByteArray("original"));
}

void TestProjectPackages::undoAfterSaveAsKeepsTheCopy()
{
    const QString original = m_tmp.filePath(QStringLiteral("undo.drift"));
    const QString copy = m_tmp.filePath(QStringLiteral("undo-copy.drift"));
    AssetLibrary assets;
    AppController app(&assets);
    app.addBookmark(1.0, QStringLiteral("One"));
    app.addBookmark(2.0, QStringLiteral("Two"));
    QVERIFY(save(app, original));
    const QString originalId = app.project()->id();
    app.projectFile()->saveProjectAs(QUrl::fromLocalFile(copy));
    app.projectFile()->waitForSave();
    const QString copyId = app.project()->id();
    QVERIFY(copyId != originalId);

    app.undo();
    QCOMPARE(app.bookmarks().size(), 1);
    QCOMPARE(app.project()->id(), copyId);
    QVERIFY(save(app, copy));
    const auto manifest = drift::bundle::readManifest(copy);
    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->projectId, copyId);
    app.redo();
    QCOMPARE(app.bookmarks().size(), 2);
    QCOMPARE(app.project()->id(), copyId);
}

void TestProjectPackages::crashRecoveryKeepsPackages()
{
    QString root;
    {
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(writePackage(app.projectFile()->packagesRoot() + QStringLiteral("/fresh"), QStringLiteral("user.fresh"), kRed));
        reloadProceduralCatalog();
        QVERIFY(app.addProceduralClip(QStringLiteral("user.fresh"), -1, 0.0, {}).ok);
        app.projectFile()->packagesEdited();
        QVERIFY(app.projectFile()->packagesUnsaved());
        root = app.projectFile()->packagesRoot();
        app.projectFile()->flushRecoverySnapshot();
        QTRY_VERIFY(QFileInfo::exists(m_appData + QStringLiteral("/recovery/autosave.json")));
    }
    // An abandoned project's folder, which the startup sweep does take.
    const QString stale = m_appData + QStringLiteral("/projects/0123456789/media/procedurals/box");
    QVERIFY(writePackage(stale, QStringLiteral("user.box"), kRed));

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(!QFileInfo::exists(stale));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/fresh/main.lua")));
    QVERIFY(!hasProcedural(QStringLiteral("user.fresh")));
    app.projectFile()->restoreAutosave();
    QTRY_VERIFY(!app.projectFile()->projectLoadPending());
    QCOMPARE(app.projectFile()->packagesRoot(), root);
    QVERIFY(hasProcedural(QStringLiteral("user.fresh")));
}

bool TestProjectPackages::writeRecovery(const drift::Project &project, const QString &originalPath,
                                        const QString &packagesDir) const
{
    drift::SaveParts parts;
    parts.recovery = drift::json::wire::RecoveryMeta{};
    parts.recovery->originalPath = originalPath;
    parts.recovery->projectName = project.name();
    parts.recovery->savedAt = QStringLiteral("2026-01-01T00:00:00");
    parts.recovery->packagesDir = packagesDir;
    return writeFile(m_appData + QStringLiteral("/recovery/autosave.json"), drift::writeProjectFile(project, parts, false));
}

void TestProjectPackages::crashRecoveryReturnsToTheProjectFolder()
{
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    QString path;
    QByteArray saved;
    {
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        app.projectFile()->folder()->saveAsFolder(QUrl::fromLocalFile(m_tmp.path()), QStringLiteral("crashed"));
        path = app.projectFile()->currentProjectPath();
        saved = readAll(path + QStringLiteral("/markers.json"));
        // Crashes before the edit reaches the folder.
        app.addBookmark(1.0, QStringLiteral("Unsaved"));
        QVERIFY(writeRecovery(*app.project(), path, app.projectFile()->packagesRoot()));
    }

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.projectFile()->recoveryAvailable());
    app.projectFile()->restoreAutosave();
    QTRY_VERIFY(!app.projectFile()->projectLoadPending());
    QCOMPARE(app.bookmarks().size(), 1);
    QCOMPARE(app.projectFile()->currentProjectPath(), path);
    QVERIFY(app.projectFile()->folder()->active());
    QCOMPARE(app.projectFile()->folder()->folderPath(), path);
    QCOMPARE(app.projectFile()->packagesRoot(), path + QStringLiteral("/procedurals"));
    QCOMPARE(proceduralForId(QStringLiteral("user.box")).packageDir, path + QStringLiteral("/procedurals/box"));

    // It syncs again, and what it replaced is kept.
    QTRY_VERIFY(!app.projectFile()->hasUnsavedChanges());
    QVERIFY(readAll(path + QStringLiteral("/markers.json")).contains("Unsaved"));
    const QDir conflicts(path + QStringLiteral("/.drift/conflicts"));
    const QStringList kept = conflicts.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    QCOMPARE(kept.size(), 1);
    if (!saved.isEmpty())
        QCOMPARE(readAll(conflicts.filePath(kept.first() + QStringLiteral("/markers.json"))), saved);
}

void TestProjectPackages::crashRecoveryWithoutTheProjectFolder()
{
    drift::Project project;
    project.setName(QStringLiteral("Orphan"));
    QVERIFY(writeRecovery(project, m_tmp.filePath(QStringLiteral("gone.driftproj")), QString()));
    AssetLibrary assets;
    AppController app(&assets);
    app.projectFile()->restoreAutosave();
    QTRY_VERIFY(!app.projectFile()->projectLoadPending());
    QCOMPARE(app.projectFile()->projectName(), QStringLiteral("Orphan"));
    QVERIFY(app.projectFile()->currentProjectPath().isEmpty());
    QVERIFY(!app.projectFile()->folder()->active());
    QVERIFY(app.projectFile()->hasUnsavedChanges());
}

void TestProjectPackages::editsLeaveTheLibraryAlone()
{
    using Service = drift::ProceduralAuthoringService;
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    const QByteArray original = readAll(library(QStringLiteral("box/main.lua")));
    const QString changed = QString::fromUtf8(original) + QStringLiteral("\n-- changed\n");

    const auto updated = Service::update(QStringLiteral("user.box"), std::nullopt, {{QStringLiteral("main.lua"), changed}});
    QVERIFY2(updated.ok, qPrintable(updated.message));
    QCOMPARE(readAll(library(QStringLiteral("box/main.lua"))), original);
    QCOMPARE(readAll(app.projectFile()->packagesRoot() + QStringLiteral("/box/main.lua")), changed.toUtf8());

    QCOMPARE(Service::saveToLibrary(QStringLiteral("user.box"), false).code, QStringLiteral("exists"));
    QCOMPARE(readAll(library(QStringLiteral("box/main.lua"))), original);
    QVERIFY(Service::saveToLibrary(QStringLiteral("user.box"), true).ok);
    QCOMPARE(readAll(library(QStringLiteral("box/main.lua"))), changed.toUtf8());
    QVERIFY(Service::saveToLibrary(QStringLiteral("user.box"), false).ok); // the same version now

    // Deleting takes the project's copy; the library's is what is left.
    QVERIFY(Service::remove(QStringLiteral("user.box")).ok);
    QCOMPARE(proceduralForId(QStringLiteral("user.box")).packageDir, library(QStringLiteral("box")));
}

void TestProjectPackages::twoInstancesKeepTheirOwnPackages()
{
    const QString path = m_tmp.filePath(QStringLiteral("shared.drift"));
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController first(&assets);
    QVERIFY(first.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    QVERIFY(save(first, path));
    QVERIFY(writeFile(first.projectFile()->packagesRoot() + QStringLiteral("/box/notes.txt"), "unsaved work"));

    // Holding the project's lock is all one instance shows another, in this process or not.
    AssetLibrary otherAssets;
    AppController second(&otherAssets);
    QVERIFY(load(second, path));
    QVERIFY(second.projectFile()->packagesRoot() != first.projectFile()->packagesRoot());
    QVERIFY(QFileInfo::exists(second.projectFile()->packagesRoot() + QStringLiteral("/box/main.lua")));
    QCOMPARE(readAll(first.projectFile()->packagesRoot() + QStringLiteral("/box/notes.txt")), QByteArray("unsaved work"));
}

void TestProjectPackages::queuedJobCarriesItsPackages()
{
    const QString root = m_tmp.filePath(QStringLiteral("job/procedurals"));
    QVERIFY(writePackage(root + QStringLiteral("/box"), QStringLiteral("user.box"), kRed));
    const QString project = m_tmp.filePath(QStringLiteral("job.json"));
    QVERIFY(writeFile(project, QJsonDocument(drift::Project().toJson()).toJson()));

    drift::farm::RenderQueue queue(m_tmp.filePath(QStringLiteral("queue")));
    const QString id = queue.addProjectFile(project, m_tmp.filePath(QStringLiteral("out.mp4")), {},
                                            drift::farm::JobTarget::Local, true, {}, root);
    QVERIFY(!id.isEmpty());
    const QDir jobs(m_tmp.filePath(QStringLiteral("queue/jobs")));
    const QString carried = drift::farm::packagesBeside(jobs.filePath(id + QStringLiteral(".json")));
    QVERIFY(ProceduralPackageStore::samePackage(carried + QStringLiteral("/box"), root + QStringLiteral("/box")));
    queue.remove(id);
    QVERIFY(!QFileInfo::exists(carried));
}

void TestProjectPackages::refusesUnsafePackages()
{
    for (const char *name : {"procedurals/box/../../x.lua", "/procedurals/box/main.lua", "procedurals/box/run.exe",
                             "procedurals/.hidden/main.lua", "procedurals/box/sub/main.lua", "procedurals/con/main.lua",
                             "procedurals/box/c:main.lua", "procedurals\\box\\main.lua", "other/box/main.lua"})
        QVERIFY2(!ProceduralPackageStore::isPackagePath(QString::fromLatin1(name)), name);
    QVERIFY(ProceduralPackageStore::isPackagePath(QStringLiteral("procedurals/box/main.lua")));

    // A bundle that names a program as a package file does not open.
    const QString tool = m_tmp.filePath(QStringLiteral("tool.sh"));
    QVERIFY(writeFile(tool, "#!/bin/sh\n"));
    drift::bundle::WriteRequest request;
    request.document = QJsonDocument(drift::Project().toJson()).toJson(QJsonDocument::Compact);
    drift::bundle::MediaEntry entry;
    entry.originalPath = tool;
    entry.fileName = QStringLiteral("procedurals/box/tool.sh");
    entry.role = drift::bundle::MediaRole::Package;
    entry.embedded = true;
    request.media = {entry};
    const QString bundle = m_tmp.filePath(QStringLiteral("hostile.drift"));
    QVERIFY(drift::bundle::write(bundle, request, {}).has_value());
    const QString out = m_tmp.filePath(QStringLiteral("hostile"));
    QVERIFY(!drift::bundle::extract(bundle, out + QStringLiteral("/media"), {}, nullptr, out + QStringLiteral("/packages")));
    QVERIFY(!QFileInfo::exists(out + QStringLiteral("/packages/box/tool.sh")));

    // Media cannot plant a package beside the project's own.
    request.media[0].role = drift::bundle::MediaRole::Matte;
    request.media[0].fileName.clear();
    const QString named = m_tmp.filePath(QStringLiteral("procedurals"));
    QVERIFY(writeFile(named, "not a folder"));
    request.media[0].originalPath = named;
    QVERIFY(drift::bundle::write(bundle, request, {}).has_value());
    QHash<QString, QString> remap;
    QVERIFY(drift::bundle::extract(bundle, out + QStringLiteral("/media"), {}, &remap).has_value());
    QVERIFY(!QFileInfo::exists(out + QStringLiteral("/media/procedurals")));
    QCOMPARE(readAll(remap.value(named)), QByteArray("not a folder"));

    // A package that reaches outside its folder is not in the catalog.
    const QString root = m_tmp.filePath(QStringLiteral("unsafe/procedurals"));
    QVERIFY(writePackage(root + QStringLiteral("/good"), QStringLiteral("user.good"), kRed));
    QVERIFY(writePackage(root + QStringLiteral("/escapes"), QStringLiteral("user.escapes"), kRed));
    QVERIFY(writeFile(root + QStringLiteral("/escapes/procedural.json"),
                      QJsonDocument(QJsonObject{{QStringLiteral("id"), QStringLiteral("user.escapes")},
                                                {QStringLiteral("thumbnail"), QStringLiteral("../good/white.png")}}).toJson()));
    QStringList expected{QStringLiteral("user.good")};
#ifndef Q_OS_WIN
    QVERIFY(writePackage(root + QStringLiteral("/linked"), QStringLiteral("user.linked"), kRed));
    QVERIFY(QFile::link(tool, root + QStringLiteral("/linked/extra.glsl")));
    QVERIFY(QFile::link(root + QStringLiteral("/good"), root + QStringLiteral("/alias")));
#endif
    QStringList ids;
    for (const drift::ProceduralPackage &package : ProceduralPackageStore::loadProjectPackages(root))
        ids.append(package.id);
    QCOMPARE(ids, expected);
}

void TestProjectPackages::recordsAddonlessLibraryPackageAsMedia()
{
    const QString root = m_tmp.filePath(QStringLiteral("listed/procedurals"));
    QVERIFY(writePackage(root + QStringLiteral("/box"), QStringLiteral("user.box"), kRed));
    const drift::Project project;
    QVERIFY(drift::bundle::collectMedia(project, false).isEmpty());
    const QList<drift::bundle::MediaEntry> media = drift::bundle::collectMedia(project, false, root);
    QCOMPARE(media.size(), 5);
    for (const drift::bundle::MediaEntry &entry : media) {
        QCOMPARE(entry.role, drift::bundle::MediaRole::Package);
        QVERIFY(entry.embedded);
        QVERIFY(ProceduralPackageStore::isPackagePath(entry.fileName));
    }
    // "Collect media" leaves them: the project already carries them.
    QHash<QString, QString> remap;
    int undeleted = 0;
    const QString dest = m_tmp.filePath(QStringLiteral("collected"));
    QVERIFY(QDir().mkpath(dest));
    QVERIFY(drift::bundle::collectToFolder(media, {}, dest, true, {}, &remap, &undeleted).has_value());
    QVERIFY(remap.isEmpty());
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/box/main.lua")));
}

void TestProjectPackages::makeForeignProject(const QString &path)
{
    wipeProfile();
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kGreen));
    reloadProceduralCatalog();
    {
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
        QVERIFY(save(app, path));
    }
    wipeProfile();
}

void TestProjectPackages::sceneCodeWaitsForPermission()
{
    using Service = drift::ProceduralAuthoringService;
    const QString id = QStringLiteral("user.box");
    const QString path = m_tmp.filePath(QStringLiteral("foreign.drift"));
    makeForeignProject(path);

    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    ProjectFileController *file = app.projectFile();
    QCOMPARE(file->untrustedSceneCount(), 1);
    QVERIFY(file->sceneCodeNoticeVisible());
    QVERIFY(!file->hasUnsavedChanges());

    // Listed, but without anything that could run.
    const drift::ProceduralPackage package = proceduralForId(id);
    QVERIFY(package.valid && package.codeWithheld);
    QVERIFY(package.luaSource.isEmpty());
    QCOMPARE(package.shaders.keys(), QStringList{QStringLiteral("main")});
    QVERIFY(package.shaders.first().vert.isEmpty() && package.shaders.first().frag.isEmpty());

    const auto isGreen = [&] { return centre(*app.project()) == qRgb(0, 255, 0); };
    QVERIFY(!isGreen());
    QString clipId;
    for (const drift::Track &track : app.project()->tracks()) {
        for (const drift::Clip &clip : track.clips)
            clipId = clip.id;
    }
    if (GpuCompositor::isAvailable()) {
        drift::ProceduralClipReport report;
        QVERIFY(drift::ProceduralDiagnostics::shared().clip(clipId.toStdString(), &report));
        QVERIFY(!report.scene);
        QVERIFY(report.error.find("permission") != std::string::npos);
    }

    const QString refused = QStringLiteral("untrusted_scene_code");
    Service::EvaluateRequest request;
    request.packageId = id;
    QCOMPARE(Service::evaluate(request).code, refused);
    QCOMPARE(Service::check(id, std::nullopt, {}).code, refused);
    QCOMPARE(Service::update(id, std::nullopt, {{QStringLiteral("x.glsl"), QStringLiteral("//\n")}}).code, refused);
    QCOMPARE(Service::saveToLibrary(id, true).code, refused);
    QVERIFY(!QFileInfo::exists(library(QStringLiteral("box"))));
    QVERIFY(Service::getSource(id).ok); // reading it is how one decides

    file->dismissSceneCodeNotice();
    QVERIFY(!file->sceneCodeNoticeVisible());
    QCOMPARE(file->untrustedSceneCount(), 1);
    QVERIFY(proceduralForId(id).codeWithheld);

    file->acceptSceneCode();
    QCOMPARE(file->untrustedSceneCount(), 0);
    QVERIFY(!file->hasUnsavedChanges());
    QVERIFY(!proceduralForId(id).codeWithheld);
    QVERIFY(Service::evaluate(request).ok);
    if (GpuCompositor::isAvailable())
        QVERIFY(isGreen());
}

void TestProjectPackages::acceptedSceneCodeStaysAccepted()
{
    const QString path = m_tmp.filePath(QStringLiteral("remembered.drift"));
    makeForeignProject(path);
    {
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(load(app, path));
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 1);
        app.projectFile()->acceptSceneCode();
    }
    const QByteArray stored = readAll(ProceduralTrust::storePath());
    QVERIFY(!stored.isEmpty());
    QVERIFY(ProceduralTrust::storePath().startsWith(m_appData));

    // Only the file remembers it: without it the project asks, with it back it does not.
    wipeProfile();
    {
        AssetLibrary assets;
        AppController app(&assets);
        QVERIFY(load(app, path));
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 1);
    }
    wipeProfile();
    QVERIFY(writeFile(ProceduralTrust::storePath(), stored));
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
    QVERIFY(!app.projectFile()->sceneCodeNoticeVisible());

    // The same content in another place, written at another time.
    app.projectFile()->folder()->saveAsFolder(QUrl::fromLocalFile(m_tmp.path()), QStringLiteral("elsewhere"));
    const QString folder = app.projectFile()->currentProjectPath();
    QFile lua(folder + QStringLiteral("/procedurals/box/main.lua"));
    QVERIFY(lua.open(QIODevice::ReadWrite));
    QVERIFY(lua.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime));
    lua.close();
    QVERIFY(QDir().rename(folder + QStringLiteral("/procedurals/box"), folder + QStringLiteral("/procedurals/renamed")));
    app.projectFile()->newProject();
    QVERIFY(load(app, folder));
    QCOMPARE(proceduralForId(QStringLiteral("user.box")).packageDir, folder + QStringLiteral("/procedurals/renamed"));
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
}

void TestProjectPackages::changedSceneCodeAsksAgain()
{
    using Service = drift::ProceduralAuthoringService;
    const QString id = QStringLiteral("user.box");
    QVERIFY(writePackage(library(QStringLiteral("box")), id, kGreen));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(id, -1, 0.0, {}).ok);
    app.projectFile()->folder()->saveAsFolder(QUrl::fromLocalFile(m_tmp.path()), QStringLiteral("pulled"));
    const QString folder = app.projectFile()->currentProjectPath();
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);

    // An asset counts as much as the script does.
    const QString picture = folder + QStringLiteral("/procedurals/box/white.png");
    QImage other(4, 4, QImage::Format_RGB32);
    other.fill(Qt::blue);
    QVERIFY(other.save(picture));
    QCOMPARE(Service::check(id, std::nullopt, {}).code, QStringLiteral("untrusted_scene_code"));
    app.projectFile()->newProject();
    QVERIFY(load(app, folder));
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 1);
    app.projectFile()->acceptSceneCode();
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);

    QFile lua(folder + QStringLiteral("/procedurals/box/main.lua"));
    QVERIFY(lua.open(QIODevice::Append) && lua.write("\n-- from git\n") > 0);
    lua.close();
    app.projectFile()->newProject();
    QVERIFY(load(app, folder));
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 1);
    QVERIFY(proceduralForId(id).codeWithheld);
}

void TestProjectPackages::ownSceneCodeNeverAsks()
{
    using Service = drift::ProceduralAuthoringService;
    const QString id = QStringLiteral("user.mine");
    const QString path = m_tmp.filePath(QStringLiteral("mine.drift"));
    QString root;
    {
        AssetLibrary assets;
        AppController app(&assets);
        const QMap<QString, QString> files{
            {QStringLiteral("main.lua"), QStringLiteral("scene:add(geo.box(200, 200, 4), 'main')\n")},
            {QStringLiteral("main.vert"), QString::fromLatin1(kVert)},
            {QStringLiteral("main.frag"), QStringLiteral("#version 330 core\nout vec4 fragColor;\nvoid main() { fragColor = vec4(1.0); }\n")}};
        const auto created = Service::create(QStringLiteral("mine"), {{QStringLiteral("displayName"), QStringLiteral("Mine")}}, files);
        QVERIFY2(created.ok, qPrintable(created.message));
        QVERIFY(!proceduralForId(id).codeWithheld);
        const auto updated = Service::update(id, std::nullopt, {{QStringLiteral("extra.glsl"), QStringLiteral("// more\n")}});
        QVERIFY2(updated.ok, qPrintable(updated.message));
        app.projectFile()->packagesEdited();
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
        QVERIFY(app.addProceduralClip(id, -1, 0.0, {}).ok);
        QVERIFY(save(app, path));
        root = app.projectFile()->packagesRoot();
        QVERIFY(writeRecovery(*app.project(), QString(), root));
    }
    {
        AssetLibrary assets;
        AppController app(&assets);
        app.projectFile()->restoreAutosave();
        QTRY_VERIFY(!app.projectFile()->projectLoadPending());
        QVERIFY(hasProcedural(id));
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
        QVERIFY(load(app, path));
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
    }

    // The library is the user's: copies of it in a project are too, also after it changes.
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    reloadProceduralCatalog();
    QVERIFY(!proceduralForId(QStringLiteral("user.box")).codeWithheld);
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    QVERIFY(Service::isProjectDir(proceduralForId(QStringLiteral("user.box")).packageDir));
    QVERIFY(!proceduralForId(QStringLiteral("user.box")).codeWithheld);
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kGreen));
    reloadProceduralCatalog();
    QVERIFY(!proceduralForId(QStringLiteral("user.box")).codeWithheld);
}

void TestProjectPackages::importChecksTheSceneLitShader()
{
    if (!GpuCompositor::isAvailable())
        QSKIP("OpenGL offscreen context unavailable");
    using Service = drift::ProceduralAuthoringService;
    const auto created = [](const QString &slug, const QString &insert) {
        const QMap<QString, QString> files{
            {QStringLiteral("main.lua"), QStringLiteral("scene:add(geo.box(200, 200, 4), 'main')\n")},
            {QStringLiteral("main.vert"), QString::fromLatin1(kVert)},
            {QStringLiteral("main.frag"),
             QStringLiteral("#version 330 core\n#include <drift/lighting.glsl>\n%1\nout vec4 fragColor;\n"
                            "void main() { vec3 d, s; driftLights(vec3(0.0), vec3(0.0, 0.0, -1.0), vec3(0.0, 0.0, -1.0), vec3(0.04), 0.5, d, s);\n"
                            "fragColor = vec4(d + s, 1.0); }\n").arg(insert)}};
        return Service::create(slug, {{QStringLiteral("displayName"), slug}}, files);
    };
    const auto good = created(QStringLiteral("lit"), QString());
    QVERIFY2(good.ok, qPrintable(good.message));
    // Only the variant that Light clips use is broken.
    const auto broken = created(QStringLiteral("brokenlit"), QStringLiteral("#ifdef DRIFT_SCENE_LIGHTS\nnonsense\n#endif"));
    QVERIFY(!broken.ok);
    QVERIFY2(broken.errors.join(QLatin1Char('\n')).startsWith(QStringLiteral("main with scene lights: ")),
             qPrintable(broken.errors.join(QLatin1Char('\n'))));
}

void TestProjectPackages::exportsRefuseWaitingScenes()
{
    const QString path = m_tmp.filePath(QStringLiteral("export.drift"));
    makeForeignProject(path);
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    app.projectFile()->dismissSceneCodeNotice();

    drift::ExportOptions options = app.exportDefaultSettings();
    options.targetHeight = 120;
    options.endUs = drift::secondsToUs(0.2);
    QVERIFY(app.exportNeedsSceneCode(options));
    const QString output = m_tmp.filePath(QStringLiteral("refused.mp4"));
    QSignalSpy finished(&app, &AppController::exportFinished);
    app.exportWithSettings(QUrl::fromLocalFile(output), options, false);
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().first().toBool(), false);
    QVERIFY(!app.exportInProgress());
    QVERIFY(!QFileInfo::exists(output));
    QVERIFY(app.projectFile()->sceneCodeNoticeVisible());

    // The engine refuses on its own too.
    const auto run = Exporter::run(*app.project(), Exporter::settingsFromMap({{QStringLiteral("endUs"), 200000.0}}), output);
    QVERIFY(!run.has_value());
    QCOMPARE(run.error(), Exporter::sceneCodeMessage());

    drift::ExportOptions audio = options;
    audio.audioOnly = true;
    QVERIFY(!app.exportNeedsSceneCode(audio));
    drift::ExportOptions elsewhere = options;
    elsewhere.startUs = drift::secondsToUs(3600.0);
    elsewhere.endUs = drift::secondsToUs(3601.0);
    QVERIFY(!app.exportNeedsSceneCode(elsewhere));

    QTemporaryDir queueDir;
    drift::farm::RenderQueue queue(queueDir.path());
    queue.setSnapshotProvider([&app] { return app.exportSnapshotJson(); });
    QVERIFY(queue.addCurrent(QUrl::fromLocalFile(output), options, QStringLiteral("local"), true).isEmpty());

    // Someone who starts a render by hand asked for the code to run; it says so once.
    if (GpuCompositor::isAvailable()) {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("has not been accepted on this device: user\\.box")));
        drift::farm::RenderTask task;
        task.projectPath = path;
        task.outputPath = m_tmp.filePath(QStringLiteral("headless.mp4"));
        task.settings = {{QStringLiteral("targetHeight"), 120}, {QStringLiteral("endUs"), 200000.0}};
        const auto result = drift::farm::runTask(task, {});
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QVERIFY(QFileInfo::exists(result.outputPath));
        QCOMPARE(app.projectFile()->untrustedSceneCount(), 1); // not remembered
    }

    app.projectFile()->acceptSceneCode();
    QVERIFY(!app.exportNeedsSceneCode(options));
    QVERIFY(!queue.addCurrent(QUrl::fromLocalFile(output), options, QStringLiteral("local"), true).isEmpty());
}

void TestProjectPackages::queueRefusesCodeChangedWhileOpen()
{
    const QString id = QStringLiteral("user.box");
    QVERIFY(writePackage(library(QStringLiteral("box")), id, kGreen));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(id, -1, 0.0, {}).ok);
    app.projectFile()->folder()->saveAsFolder(QUrl::fromLocalFile(m_tmp.path()), QStringLiteral("queued"));
    const QString folder = app.projectFile()->currentProjectPath();

    QTemporaryDir queueDir;
    drift::farm::RenderQueue queue(queueDir.path());
    queue.setSnapshotProvider([&app] { return app.exportSnapshotJson(); });
    connect(&queue, &drift::farm::RenderQueue::sceneCodeRefused, app.projectFile(),
            &ProjectFileController::showSceneCodeNotice);
    const QUrl output = QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("queued.mp4")));
    const drift::ExportOptions options = app.exportDefaultSettings();
    QVERIFY(!queue.addCurrent(output, options, QStringLiteral("local"), true).isEmpty());

    QFile lua(folder + QStringLiteral("/procedurals/box/main.lua"));
    QVERIFY(lua.open(QIODevice::Append) && lua.write("\n-- pulled while open\n") > 0);
    lua.close();
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 0);
    QVERIFY(queue.addCurrent(output, options, QStringLiteral("local"), true).isEmpty());
    QCOMPARE(app.projectFile()->untrustedSceneCount(), 1);
    QVERIFY(app.projectFile()->sceneCodeNoticeVisible());
    app.projectFile()->acceptSceneCode();
    QVERIFY(!queue.addCurrent(output, options, QStringLiteral("local"), true).isEmpty());
}

void TestProjectPackages::sceneCodeNoticeFollowsTheOpenProject()
{
    const QString path = m_tmp.filePath(QStringLiteral("notice.drift"));
    makeForeignProject(path);
    AssetLibrary assets;
    AppController app(&assets);
    ProjectFileController *file = app.projectFile();
    QVERIFY(load(app, path));
    file->dismissSceneCodeNotice();
    QSignalSpy changed(file, &ProjectFileController::sceneCodeChanged);
    file->newProject();
    QCOMPARE(file->untrustedSceneCount(), 0);
    QCOMPARE(changed.size(), 1);
    // Opened again, it asks again.
    QVERIFY(load(app, path));
    QCOMPARE(file->untrustedSceneCount(), 1);
    QVERIFY(file->sceneCodeNoticeVisible());
}

void TestProjectPackages::liveEditDrawsWithoutFiles()
{
    REQUIRE_GL();
    QVERIFY(writePackage(library(QStringLiteral("box")), QStringLiteral("user.box"), kRed));
    QVERIFY(writePackage(library(QStringLiteral("second")), QStringLiteral("user.second"), kRed));
    reloadProceduralCatalog();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    const QString dir = app.projectFile()->packagesRoot() + QStringLiteral("/box");
    const QByteArray original = readAll(dir + QStringLiteral("/main.lua"));
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));

    QVERIFY(replaceProceduralPackage(tinted(dir, kRed, kGreen)));
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));
    QCOMPARE(readAll(dir + QStringLiteral("/main.lua")), original);

    // Undo is about the project, and package contents are not in it.
    app.undo();
    app.redo();
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));

    // A library package joining the project has the folder read again.
    QVERIFY(app.addProceduralClip(QStringLiteral("user.second"), -1, 100.0, {}).ok);
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));
    QVERIFY(replaceProceduralPackage(tinted(dir, kRed, kGreen)));

    // A save leaves it. Save As goes on in another folder, with what was written.
    const QString path = m_tmp.filePath(QStringLiteral("live.drift"));
    QVERIFY(save(app, path));
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));
    app.projectFile()->saveProjectAs(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("live-copy.drift"))));
    app.projectFile()->waitForSave();
    QVERIFY(!replaceProceduralPackage(tinted(dir, kRed, kGreen)));
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));

    // What an edit does once it settles.
    const QString copy = app.projectFile()->packagesRoot() + QStringLiteral("/box");
    QByteArray green = original;
    green.replace(kRed, kGreen);
    QVERIFY(replaceProceduralPackage(tinted(copy, kRed, kGreen)));
    const QString live = proceduralForId(QStringLiteral("user.box")).sourceHash;
    QVERIFY(writeFile(copy + QStringLiteral("/main.lua"), green));
    trust(copy);
    reloadProceduralCatalog();
    QCOMPARE(proceduralForId(QStringLiteral("user.box")).sourceHash, live);
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));
}

void TestProjectPackages::liveEditLeavesARunningExportAlone()
{
    REQUIRE_GL();
    AssetLibrary assets;
    AppController app(&assets);
    const QString dir = app.projectFile()->packagesRoot() + QStringLiteral("/box");
    QVERIFY(writePackage(dir, QStringLiteral("user.box"), kRed));
    trust(dir);
    reloadProceduralCatalog();
    QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);
    const drift::Project snapshot = app.project()->detachedCopy();

    ExportSettings settings;
    settings.gifExport = true;
    settings.targetHeight = 90;
    settings.endUs = drift::secondsToUs(0.5);
    const QString path = m_tmp.filePath(QStringLiteral("running.gif"));
    bool replaced = false;
    const auto exported = Exporter::run(snapshot, settings, path, [&](double) {
        replaced = replaced || replaceProceduralPackage(tinted(dir, kRed, kGreen));
        reloadProceduralCatalog();
        replaced = replaceProceduralPackage(tinted(dir, kRed, kGreen)) && replaced;
        return true;
    });
    QVERIFY2(exported.has_value(), exported ? "" : qPrintable(exported.error()));
    QVERIFY(replaced);
    QCOMPARE(centre(*app.project()), qRgb(0, 255, 0));
    QImageReader reader(path);
    int frames = 0;
    for (QImage frame = reader.read(); !frame.isNull(); frame = reader.read(), ++frames) {
        const QColor colour = frame.pixelColor(frame.width() / 2, frame.height() / 2);
        QVERIFY2(colour.red() > 200 && colour.green() < 60, qPrintable(QStringLiteral("frame %1: %2").arg(frames).arg(colour.name())));
    }
    QVERIFY(frames > 2);
}

void TestProjectPackages::sceneFileTravels()
{
    using Service = drift::ProceduralAuthoringService;
    using ProceduralSceneFile::State;
    const QString path = m_tmp.filePath(QStringLiteral("graph.drift"));
    QByteArray scene;
    {
        AssetLibrary assets;
        AppController app(&assets);
        const QString root = app.projectFile()->packagesRoot();
        QVERIFY(writePackage(root + QStringLiteral("/box"), QStringLiteral("user.box"), kRed));
        QVERIFY(addScene(root + QStringLiteral("/box")));
        trust(root + QStringLiteral("/box"));
        scene = readAll(root + QStringLiteral("/box/scene.json"));
        reloadProceduralCatalog();
        QVERIFY(app.addProceduralClip(QStringLiteral("user.box"), -1, 0.0, {}).ok);

        const Service::Source source = Service::getSource(QStringLiteral("user.box"));
        QCOMPARE(source.files.value(QStringLiteral("scene.json")), QString::fromUtf8(scene));
        QCOMPARE(source.state, State::Graph);

        ProceduralEditorController editor(&app);
        QVERIFY(editor.open(QStringLiteral("user.box")));
        QVERIFY(!editor.fileNames().contains(QStringLiteral("scene.json")));
        const QString copy = editor.duplicate();
        QVERIFY(!copy.isEmpty());
        const QString copyDir = proceduralForId(copy).packageDir;
        QCOMPARE(readAll(copyDir + QStringLiteral("/scene.json")), scene);
        QCOMPARE(ProceduralSceneFile::state(copyDir), State::Graph);
        QVERIFY(editor.graphScene());

        QVERIFY(Service::saveToLibrary(QStringLiteral("user.box"), false).ok);
        QCOMPARE(readAll(library(QStringLiteral("box/scene.json"))), scene);
        QVERIFY(ProceduralPackageStore::samePackage(library(QStringLiteral("box")), root + QStringLiteral("/box")));

        QVERIFY(save(app, path));
        app.projectFile()->saveProjectAs(QUrl::fromLocalFile(m_tmp.filePath(QStringLiteral("graph-copy.drift"))));
        app.projectFile()->waitForSave();
        QVERIFY(app.projectFile()->packagesRoot() != root);
        QCOMPARE(readAll(app.projectFile()->packagesRoot() + QStringLiteral("/box/scene.json")), scene);

        drift::farm::RenderQueue queue(m_tmp.filePath(QStringLiteral("graph-queue")));
        const QString project = m_tmp.filePath(QStringLiteral("graph-job.json"));
        QVERIFY(writeFile(project, QJsonDocument(drift::Project().toJson()).toJson()));
        const QString id = queue.addProjectFile(project, m_tmp.filePath(QStringLiteral("graph.mp4")), {},
                                                drift::farm::JobTarget::Local, true, {}, root);
        const QString carried = drift::farm::packagesBeside(m_tmp.filePath(QStringLiteral("graph-queue/jobs/")) + id + QStringLiteral(".json"));
        QCOMPARE(readAll(carried + QStringLiteral("/box/scene.json")), scene);
        queue.remove(id);
    }
    wipeProfile();
    AssetLibrary assets;
    AppController app(&assets);
    QVERIFY(load(app, path));
    const QString dir = proceduralForId(QStringLiteral("user.box")).packageDir;
    QCOMPARE(readAll(dir + QStringLiteral("/scene.json")), scene);
    QCOMPARE(ProceduralSceneFile::state(dir), State::Graph);
}

void TestProjectPackages::graphOwnsScriptAndParameters()
{
    using Service = drift::ProceduralAuthoringService;
    const QString id = QStringLiteral("user.box");
    const QString lua = QStringLiteral("main.lua");
    AssetLibrary assets;
    AppController app(&assets);
    const QString dir = app.projectFile()->packagesRoot() + QStringLiteral("/box");
    QVERIFY(writePackage(dir, id, kRed));
    QVERIFY(writeFile(dir + QStringLiteral("/procedural.json"),
                      R"({"id": "user.box", "parameters": [{"identifier": "size", "type": "float", "min": 0, "max": 10, "default": 2}]})"));
    QVERIFY(addScene(dir));
    trust(dir);
    reloadProceduralCatalog();
    const QByteArray script = readAll(dir + QStringLiteral("/main.lua"));

    const auto refused = [&](const Service::Result &r) {
        return !r.ok && r.code == QLatin1String("graph_scene") && r.message.contains(QStringLiteral("scene_graph_update"))
            && r.message.contains(QStringLiteral("scene_to_script"));
    };
    QVERIFY(refused(Service::update(id, std::nullopt, {{lua, QStringLiteral("-- mine")}})));
    QVERIFY(refused(Service::update(id, std::nullopt, {{QStringLiteral("scene.json"), QStringLiteral("{}")}})));
    QVERIFY(!Service::update(id, std::nullopt, {}, {QStringLiteral("scene.json")}).ok);
    QJsonObject manifest = Service::getSource(id).manifest;
    manifest.insert(QStringLiteral("texts"), QJsonArray{QStringLiteral("a")});
    QVERIFY(refused(Service::update(id, manifest, {})));
    manifest.remove(QStringLiteral("texts"));
    manifest.remove(QStringLiteral("parameters"));
    QVERIFY(refused(Service::update(id, manifest, {})));
    QCOMPARE(readAll(dir + QStringLiteral("/main.lua")), script);

    // Everything else is the user's. Numbers arrive from MCP as doubles.
    manifest.insert(QStringLiteral("displayName"), QStringLiteral("Renamed"));
    manifest.insert(QStringLiteral("parameters"),
                    QJsonArray{QJsonObject{{QStringLiteral("identifier"), QStringLiteral("size")}, {QStringLiteral("type"), QStringLiteral("float")},
                                           {QStringLiteral("min"), 0.0}, {QStringLiteral("max"), 10.0}, {QStringLiteral("default"), 2.0}}});
    const Service::Result renamed = Service::update(id, manifest, {{QStringLiteral("notes.glsl"), QStringLiteral("// mine\n")}});
    QVERIFY2(renamed.ok, qPrintable(renamed.message));
    QCOMPARE(proceduralForId(id).displayName, QStringLiteral("Renamed"));
    QCOMPARE(ProceduralSceneFile::state(dir), ProceduralSceneFile::State::Graph);

    ProceduralEditorController editor(&app);
    QVERIFY(editor.open(id));
    QVERIFY(editor.graphScene());
    QVERIFY(!editor.readOnly());
    editor.setText(lua, QStringLiteral("-- mine"));
    QVERIFY(!editor.dirty());
    editor.setText(QStringLiteral("procedural.json"), QStringLiteral("{\"displayName\": \"Bare\"}"));
    QVERIFY(!editor.apply());
    editor.revert();

    // Edited outside Drift, it is a script.
    QVERIFY(writeFile(dir + QStringLiteral("/main.lua"), script + "\n-- by hand\n"));
    trust(dir);
    QCOMPARE(Service::getSource(id).state, ProceduralSceneFile::State::ChangedOutside);
    const Service::Result edited = Service::update(id, std::nullopt, {{lua, QString::fromUtf8(script) + QStringLiteral("\n-- mine\n")}});
    QVERIFY2(edited.ok, qPrintable(edited.message));
}

QTEST_MAIN(TestProjectPackages)

#include "tst_projectpackages.moc"
