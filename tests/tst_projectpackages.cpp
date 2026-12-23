#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/ProjectFolderController.h"
#include "app/farm/RenderQueue.h"
#include "app/farm/RenderTask.h"
#include "app/procedural/ProceduralAuthoringService.h"
#include "app/procedural/ProceduralEditorController.h"
#include "core/project/Project.h"
#include "engine/compositor/FrameCompositor.h"
#include "engine/compositor/GpuCompositor.h"
#include "engine/encode/export/Exporter.h"
#include "engine/packages/procedurals/ProceduralCatalog.h"
#include "engine/packages/procedurals/ProceduralPackageStore.h"
#include "engine/packages/procedurals/ProceduralSceneFile.h"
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
    void folderProjectCarriesItsPackages();
    void openingAnOlderProjectCopiesLibraryPackages();
    void missingPackageStaysMissing();
    void sameIdInTwoProjects();
    void packagesFollowSaves();
    void crashRecoveryKeepsPackages();
    void editsLeaveTheLibraryAlone();
    void twoInstancesKeepTheirOwnPackages();
    void queuedJobCarriesItsPackages();
    void refusesUnsafePackages();
    void recordsAddonlessLibraryPackageAsMedia();
    void liveEditDrawsWithoutFiles();
    void liveEditLeavesARunningExportAlone();
    void sceneFileTravels();
    void graphOwnsScriptAndParameters();

private:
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
    QCOMPARE(render(*app.project()), before);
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
    QCOMPARE(centre(*app.project()), qRgb(255, 0, 0));
    // What an export or thumbnail still running holds.
    const drift::Project snapshot = app.project()->detachedCopy();
    QVERIFY(load(app, green));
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
    QCOMPARE(Service::getSource(id).state, ProceduralSceneFile::State::ChangedOutside);
    const Service::Result edited = Service::update(id, std::nullopt, {{lua, QString::fromUtf8(script) + QStringLiteral("\n-- mine\n")}});
    QVERIFY2(edited.ok, qPrintable(edited.message));
}

QTEST_MAIN(TestProjectPackages)

#include "tst_projectpackages.moc"
