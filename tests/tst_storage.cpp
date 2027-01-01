#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/StorageController.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "app/online/addons/AddonManager.h"
#include "core/storage/StorageManager.h"
#include "core/project/Project.h"
#include "core/project/parts/SaveParts.h"
#include "engine/addons/AddonRegistry.h"
#include "engine/project/ProjectBundle.h"

#include <QDateTime>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <optional>
#include <utility>

namespace {

bool writeFile(const QString &path, qsizetype size)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
        && file.write(QByteArray(size, 'x')) == size;
}

qint64 bytesUnder(const QString &dir)
{
    qint64 total = 0;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

} // namespace

class TestStorage : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();
    void cleanupTestCase();

    void countsEveryFileOnce();
    void cachesAreSelectedByDefault();
    void clearsOnlyTheChosenCategories();
    void unusedProjectDataKeepsWhatIsNamed();
    void filesOfThisSessionSurvive();
    void unreadableRecentBlocksUnusedData();
    void unreadableHistorySnapshotBlocksUnusedData();
    void renderJobsKeepTheirMedia();
    void customAddonsSurvive();
    void refusesWhileAnotherInstanceRuns();
    void mcpOps();
    void locationPathsAreUnchanged();
    void locationsDoNotShareAFolder();
    void projectDataFoldersAreTheSafeSet();
    void newFileIsFreshInTheFolder();
    void sourcesAskTheManagerForFolders();

private:
    QString data(const QString &relative) const { return QDir(m_appData).filePath(relative); }
    QString cache(const QString &relative) const { return QDir(drift::storage::dir(drift::storage::Location::CacheRoot)).filePath(relative); }
    void removeAll();
    void measure();
    void clear(const QStringList &ids);
    qint64 bytes(const QString &id) const;
    // A saved project whose manifest names `media`.
    bool writeProject(const QString &path, const QString &media) const;

    QString m_appData;
    QTemporaryDir m_tmp;
    std::optional<AssetLibrary> m_library;
    std::optional<AddonManager> m_addons;
    std::optional<AppController> m_app;
    qint64 m_freed = 0;
    QStringList m_problems;
};

void TestStorage::initTestCase()
{
    // The cache root is settled once per process, so the names come before anything asks for it.
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("DriftTest"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_storage"));
    QSettings().clear();
    m_appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QVERIFY(m_appData.contains(QStringLiteral("tst_storage")));
    QVERIFY(drift::storage::dir(drift::storage::Location::CacheRoot).contains(QStringLiteral("tst_storage")));
    QVERIFY(m_tmp.isValid());
}

void TestStorage::removeAll()
{
    // Not the root itself: this process's instance marker is made once per location.
    const QFileInfoList entries = QDir(m_appData).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        if (entry.fileName() == QLatin1String("instances"))
            continue;
        if (entry.isDir())
            QDir(entry.absoluteFilePath()).removeRecursively();
        else
            QFile::remove(entry.absoluteFilePath());
    }
    QDir(drift::storage::dir(drift::storage::Location::CacheRoot)).removeRecursively();
    QSettings().clear();
}

void TestStorage::init()
{
    removeAll();
    drift::addon::reloadAddonRegistry();
    m_library.emplace();
    m_addons.emplace();
    m_app.emplace(&*m_library);
    m_app->setAddonManager(&*m_addons);
    // The files a test writes are older than the session, unless it says otherwise.
    m_app->storage()->setSessionStart(QDateTime::currentDateTime().addSecs(3600));
}

void TestStorage::cleanup()
{
    m_app.reset();
    m_addons.reset();
    m_library.reset();
}

void TestStorage::cleanupTestCase()
{
    removeAll();
}

void TestStorage::measure()
{
    StorageController *storage = m_app->storage();
    storage->refresh();
    QVERIFY(storage->busy());
    QTRY_VERIFY(!storage->busy());
    QVERIFY(storage->measured());
}

void TestStorage::clear(const QStringList &ids)
{
    StorageController *storage = m_app->storage();
    // Only files older than the click are deleted.
    QTest::qWait(30);
    QSignalSpy finished(storage, &StorageController::clearFinished);
    QCOMPARE(storage->clear(ids), QString());
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(!storage->busy());
    m_freed = finished.first().at(0).toLongLong();
    m_problems = finished.first().at(1).toStringList();
}

qint64 TestStorage::bytes(const QString &id) const
{
    for (const drift::StorageCategory &row : m_app->storage()->categories()) {
        if (row.id == id)
            return row.bytes;
    }
    return -1;
}

bool TestStorage::writeProject(const QString &path, const QString &media) const
{
    drift::bundle::WriteRequest request;
    const drift::Project project;
    request.parts = drift::parts::writeParts(project, {});
    request.projectId = project.id();
    drift::bundle::MediaEntry entry;
    entry.originalPath = media;
    entry.role = drift::bundle::MediaRole::Matte;
    entry.embedded = true;
    request.media.append(entry);
    return drift::bundle::write(path, request, {}).has_value();
}

void TestStorage::countsEveryFileOnce()
{
    QVERIFY(writeFile(cache(QStringLiteral("thumbnails/a.jpg")), 1000));
    QVERIFY(writeFile(cache(QStringLiteral("bakes/x.driftbake")), 2000));
    QVERIFY(writeFile(cache(QStringLiteral("scenes/s.json")), 300));
    QVERIFY(writeFile(cache(QStringLiteral("qml-http/entry")), 40));
    QVERIFY(writeFile(cache(QStringLiteral("depth/aa05-unused.driftdepth")), 700));
    QVERIFY(writeFile(data(QStringLiteral("projects/0123456789/media/clip.mov")), 5000));
    QVERIFY(writeFile(data(QStringLiteral("mattes/77aa-unused.mov")), 600));
    QVERIFY(writeFile(data(QStringLiteral("imports/photo.jpg")), 80));
    measure();

    StorageController *storage = m_app->storage();
    QCOMPARE(bytes(QStringLiteral("thumbnails")), qint64(1000));
    QCOMPARE(bytes(QStringLiteral("render_cache")), qint64(2000));
    QVERIFY(bytes(QStringLiteral("other_cache")) >= 300);
    QCOMPARE(bytes(QStringLiteral("unused_projects")), qint64(5000 + 600 + 700));
    QVERIFY(bytes(QStringLiteral("other_data")) >= 40 + 80);

    qint64 sum = 0;
    double share = 0.0;
    const QList<drift::StorageCategory> rows = storage->categories();
    for (const drift::StorageCategory &row : rows) {
        QCOMPARE(row.startShare, share);
        sum += row.bytes;
        share += row.share;
    }
    QCOMPARE(sum, storage->totalBytes());
    QVERIFY(qAbs(share - 1.0) < 1e-9);
    // The cache root can be inside the app data folder.
    const QString appData = QFileInfo(m_appData).canonicalFilePath();
    const QString cacheDir = QFileInfo(drift::storage::dir(drift::storage::Location::CacheRoot)).canonicalFilePath();
    const QString local = QFileInfo(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).canonicalFilePath();
    qint64 onDisk = bytesUnder(appData);
    if (!cacheDir.startsWith(appData + QLatin1Char('/')) && !cacheDir.startsWith(local + QLatin1Char('/')))
        onDisk += bytesUnder(cacheDir);
    if (local != appData)
        onDisk += bytesUnder(local);
    QCOMPARE(storage->totalBytes(), onDisk);
}

void TestStorage::cachesAreSelectedByDefault()
{
    QVERIFY(writeFile(cache(QStringLiteral("thumbnails/a.jpg")), 1000));
    QVERIFY(writeFile(data(QStringLiteral("mattes/77aa-unused.mov")), 600));
    measure();

    StorageController *storage = m_app->storage();
    QCOMPARE(storage->selectedBytes(), bytes(QStringLiteral("thumbnails")) + bytes(QStringLiteral("render_cache"))
                                           + bytes(QStringLiteral("reversed")) + bytes(QStringLiteral("other_cache")));
    for (const drift::StorageCategory &row : storage->categories()) {
        if (row.id == QLatin1String("unused_projects")) {
            QVERIFY(row.clearable);
            QVERIFY(!row.selected);
        }
        if (row.id == QLatin1String("project_data") || row.id == QLatin1String("other_data"))
            QVERIFY(!row.clearable);
    }
    const qint64 before = storage->selectedBytes();
    storage->setSelected(QStringLiteral("unused_projects"), true);
    QCOMPARE(storage->selectedBytes(), before + 600);
    storage->setSelected(QStringLiteral("other_data"), true);
    QCOMPARE(storage->selectedBytes(), before + 600);
}

void TestStorage::clearsOnlyTheChosenCategories()
{
    const QString thumbnail = cache(QStringLiteral("thumbnails/a.jpg"));
    const QString bake = cache(QStringLiteral("bakes/x.driftbake"));
    const QString live = cache(QStringLiteral("updates/download.part"));
    const QString reversed = data(QStringLiteral("reversed/r.mp4"));
    const QString matte = data(QStringLiteral("mattes/77aa-unused.mov"));
    for (const QString &path : {thumbnail, bake, live, reversed, matte})
        QVERIFY(writeFile(path, 1000));

    clear({QStringLiteral("thumbnails")});
    QCOMPARE(m_freed, qint64(1000));
    QVERIFY(m_problems.isEmpty());
    QVERIFY(!QFile::exists(thumbnail));
    QVERIFY(QFileInfo(thumbnail).absoluteDir().exists());
    QVERIFY(QFile::exists(bake));
    QVERIFY(QFile::exists(reversed));

    clear({QStringLiteral("render_cache"), QStringLiteral("reversed"), QStringLiteral("other_cache")});
    QVERIFY(!QFile::exists(bake));
#ifndef Q_OS_ANDROID
    QVERIFY(!QFile::exists(reversed));
#endif
    QVERIFY(QFile::exists(live));
    QVERIFY(QFile::exists(matte));
}

void TestStorage::unusedProjectDataKeepsWhatIsNamed()
{
    const QString named = data(QStringLiteral("mattes/3f0c-live.mov"));
    const QString sidecar = data(QStringLiteral("mattes/3f0c-live.json"));
    const QString unused = data(QStringLiteral("mattes/77aa-unused.mov"));
    const QString denoised = data(QStringLiteral("denoised/88bb-unused.wav"));
    const QString import = data(QStringLiteral("imports/photo.jpg"));
    const QString orphan = data(QStringLiteral("projects/0123456789/media/clip.mov"));
    const QString open = data(QStringLiteral("projects/%1/media/still.png")
                                  .arg(drift::projectPathKey(m_app->project()->id())));
    for (const QString &path : {named, sidecar, unused, denoised, import, orphan, open})
        QVERIFY(writeFile(path, 1000));
    const QString project = m_tmp.filePath(QStringLiteral("recent.drift"));
    QVERIFY(writeProject(project, named));
    QSettings().setValue(QStringLiteral("recentProjects"), QStringList{project});

    measure();
    QCOMPARE(m_app->storage()->unusedBlocked(), QString());
    QCOMPARE(bytes(QStringLiteral("unused_projects")), qint64(3000));
    QCOMPARE(bytes(QStringLiteral("project_data")), qint64(3000));

    clear({QStringLiteral("unused_projects")});
    QCOMPARE(m_problems, QStringList());
    QCOMPARE(m_freed, qint64(3000));
    for (const QString &path : {named, sidecar, import, open})
        QVERIFY2(QFile::exists(path), qPrintable(path));
    for (const QString &path : {unused, denoised, orphan})
        QVERIFY2(!QFile::exists(path), qPrintable(path));
    QVERIFY(QDir(data(QStringLiteral("projects"))).entryList({QStringLiteral("trash-*")}, QDir::Dirs).isEmpty());
}

void TestStorage::filesOfThisSessionSurvive()
{
    const QString older = data(QStringLiteral("stems/aa01-older.wav"));
    const QString newer = data(QStringLiteral("stems/aa02-newer.wav"));
    const QString project = data(QStringLiteral("projects/0123456789/media/clip.mov"));
    for (const QString &path : {older, newer, project})
        QVERIFY(writeFile(path, 1000));
    const QDateTime later = QDateTime::currentDateTime().addSecs(7200);
    for (const QString &path : {newer, project}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(later, QFileDevice::FileModificationTime));
    }

    clear({QStringLiteral("unused_projects")});
    QVERIFY(!QFile::exists(older));
    QVERIFY(QFile::exists(newer));
    QVERIFY(QFile::exists(project));
}

void TestStorage::unreadableRecentBlocksUnusedData()
{
    const QString matte = data(QStringLiteral("mattes/77aa-unused.mov"));
    const QString thumbnail = cache(QStringLiteral("thumbnails/a.jpg"));
    QVERIFY(writeFile(matte, 1000));
    QVERIFY(writeFile(thumbnail, 500));
    QSettings().setValue(QStringLiteral("recentProjects"),
                         QStringList{m_tmp.filePath(QStringLiteral("missing.drift"))});

    measure();
    QVERIFY(m_app->storage()->unusedBlocked().contains(QStringLiteral("missing.drift")));
    QCOMPARE(bytes(QStringLiteral("unused_projects")), qint64(0));
    QCOMPARE(bytes(QStringLiteral("project_data")), qint64(1000));

    clear({QStringLiteral("unused_projects"), QStringLiteral("thumbnails")});
    QCOMPARE(m_problems.size(), qsizetype(1));
    QVERIFY(m_problems.first().contains(QStringLiteral("missing.drift")));
    QVERIFY(QFile::exists(matte));
    QVERIFY(!QFile::exists(thumbnail));
}

void TestStorage::unreadableHistorySnapshotBlocksUnusedData()
{
    const QString matte = data(QStringLiteral("mattes/77aa-unused.mov"));
    QVERIFY(writeFile(matte, 1000));
    QVERIFY(writeFile(data(QStringLiteral("history/broken.drift")), 100));
    clear({QStringLiteral("unused_projects")});
    QCOMPARE(m_problems.size(), qsizetype(1));
    QVERIFY(QFile::exists(matte));
}

void TestStorage::renderJobsKeepTheirMedia()
{
    const QString queued = data(QStringLiteral("stems/aa03-queued.wav"));
    const QString unused = data(QStringLiteral("stems/aa04-unused.wav"));
    QVERIFY(writeFile(queued, 1000));
    QVERIFY(writeFile(unused, 1000));
    QVERIFY(QDir().mkpath(data(QStringLiteral("render-queue/jobs"))));
    QVERIFY(writeProject(data(QStringLiteral("render-queue/jobs/job.drift")), queued));
    clear({QStringLiteral("unused_projects")});
    QVERIFY(QFile::exists(queued));
    QVERIFY(!QFile::exists(unused));
}

void TestStorage::customAddonsSurvive()
{
    const QString store = data(QStringLiteral("addons/store-addon/model.onnx"));
    const QString unofficial = data(QStringLiteral("addons/my-addon/model.onnx"));
    const QString custom = data(QStringLiteral("addons/custom/mine/model.onnx"));
    const QString partial = data(QStringLiteral("addons/cache/download.part"));
    for (const QString &path : {store, unofficial, custom, partial})
        QVERIFY(writeFile(path, 1000));
    QFile registry(data(QStringLiteral("addons/installed.json")));
    QVERIFY(registry.open(QIODevice::WriteOnly));
    registry.write(R"({"schema":1,"addons":[
        {"id":"store-addon","version":"1.0.0","name":"Store","installedAt":"2026-01-01T00:00:00","sizeBytes":1000,"provides":[]},
        {"id":"my-addon","version":"1.0.0","name":"Mine","installedAt":"2026-01-01T00:00:00","sizeBytes":1000,"unofficial":true,"provides":[]}]})");
    registry.close();
    drift::addon::reloadAddonRegistry();
    QCOMPARE(drift::addon::installedAddons().size(), qsizetype(2));

    measure();
    QVERIFY(bytes(QStringLiteral("addons")) >= 2000); // the catalogue is cached there too
    clear({QStringLiteral("addons")});
    QCOMPARE(m_problems, QStringList());
    QVERIFY(!QFile::exists(store));
    QVERIFY(!QFile::exists(partial));
    QVERIFY(QFile::exists(unofficial));
    QVERIFY(QFile::exists(custom));
    QCOMPARE(drift::addon::installedAddons().size(), qsizetype(1));
}

void TestStorage::refusesWhileAnotherInstanceRuns()
{
#ifndef Q_OS_UNIX
    QSKIP("needs a `sleep` process to stand in for another instance");
#endif
    QProcess sleeper;
    sleeper.start(QStringLiteral("sleep"), {QStringLiteral("30")});
    if (!sleeper.waitForStarted())
        QSKIP("needs a `sleep` process to stand in for another instance");
    const QString marker = data(QStringLiteral("instances/") + QString::number(sleeper.processId()));
    const QString thumbnail = cache(QStringLiteral("thumbnails/a.jpg"));
    QVERIFY(writeFile(marker, 1));
    QVERIFY(writeFile(thumbnail, 1000));

    QVERIFY(!m_app->storage()->clear({QStringLiteral("thumbnails")}).isEmpty());
    QVERIFY(!m_app->storage()->busy());
    QVERIFY(QFile::exists(thumbnail));
    sleeper.kill();
    sleeper.waitForFinished();
    QFile::remove(marker);
}

void TestStorage::mcpOps()
{
    const QString thumbnail = cache(QStringLiteral("thumbnails/a.jpg"));
    QVERIFY(writeFile(thumbnail, 1000));
    drift::mcp::McpDispatcher dispatcher(&*m_app);

    const QJsonObject usage = dispatcher.applyOne(QStringLiteral("storage_usage"), {});
    QVERIFY2(usage.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(usage).toJson()));
    QVERIFY(usage.value(QStringLiteral("total_bytes")).toInteger() >= 1000);
    const QJsonObject first = usage.value(QStringLiteral("categories")).toArray().first().toObject();
    QCOMPARE(first.value(QStringLiteral("id")).toString(), QStringLiteral("thumbnails"));
    QCOMPARE(first.value(QStringLiteral("bytes")).toInteger(), qint64(1000));
    QVERIFY(first.value(QStringLiteral("clearable")).toBool());

    const auto clearArgs = [](const QJsonArray &ids) {
        return QJsonObject{{QStringLiteral("categories"), ids}};
    };
    for (const QJsonObject &bad : {QJsonObject{}, clearArgs({}), clearArgs({QStringLiteral("other_data")}),
                                   clearArgs({QStringLiteral("thumbnails"), QStringLiteral("nope")})}) {
        const QJsonObject refused = dispatcher.applyOne(QStringLiteral("clear_storage"), bad);
        QVERIFY(!refused.value(QStringLiteral("ok")).toBool());
        QCOMPARE(refused.value(QStringLiteral("error")).toString(), QStringLiteral("bad_args"));
    }
    QVERIFY(QFile::exists(thumbnail));

    QTest::qWait(30);
    const QJsonObject cleared =
        dispatcher.applyOne(QStringLiteral("clear_storage"), clearArgs({QStringLiteral("thumbnails")}));
    QVERIFY2(cleared.value(QStringLiteral("ok")).toBool(), qPrintable(QJsonDocument(cleared).toJson()));
    QCOMPARE(cleared.value(QStringLiteral("freed_bytes")).toInteger(), qint64(1000));
    QVERIFY(cleared.value(QStringLiteral("problems")).toArray().isEmpty());
    QVERIFY(!QFile::exists(thumbnail));
}

void TestStorage::locationPathsAreUnchanged()
{
    using drift::storage::Location;
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString local = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    // The cache root is the default one: no custom folder is picked in a test.
    const auto a = [&](const char *rel) { return appData + QLatin1Char('/') + QLatin1String(rel); };
    const auto l = [&](const char *rel) { return local + QLatin1Char('/') + QLatin1String(rel); };
    const auto c = [&](const char *rel) { return cacheDir + QLatin1Char('/') + QLatin1String(rel); };
    // Every path is the one an earlier build wrote to, and a saved project may name a file in it.
    const QList<std::pair<Location, QString>> expected{
        {Location::CacheRoot, cacheDir},
        {Location::AppDataRoot, appData},
        {Location::AppLocalDataRoot, local},
        {Location::Thumbnails, c("thumbnails")},
        {Location::TitleTemplateThumbs, c("title-template-thumbs")},
        {Location::Bakes, c("bakes")},
        {Location::Depth, c("depth")},
        {Location::Scenes, c("scenes")},
        {Location::RhythmStems, c("rhythm-stems")},
        {Location::DotLottie, c("dotlottie")},
        {Location::PreviewMedia, c("preview-media")},
        {Location::QmlHttp, c("qml-http")},
        {Location::MarketplaceHttp, c("marketplace")},
        {Location::Updates, c("updates")},
        {Location::AgentImages, c("agent-images")},
        {Location::Staged, c("staged")},
        {Location::Farm, c("farm")},
        {Location::FarmMedia, c("farm-media")},
        {Location::Projects, a("projects")},
        {Location::Mattes, a("mattes")},
        {Location::FaceTracks, a("facetracks")},
        {Location::Denoised, a("denoised")},
        {Location::Stems, a("stems")},
        {Location::Stabilization, a("stabilization")},
        {Location::GeneratedAudio, a("generated-audio")},
#ifdef Q_OS_ANDROID
        {Location::Reversed, c("reversed")},
#else
        {Location::Reversed, a("reversed")},
#endif
        {Location::Imports, a("imports")},
        {Location::Lottie, a("lottie")},
        {Location::Templates, a("templates")},
        {Location::Thumbs, a("thumbs")},
        {Location::History, a("history")},
        {Location::Recovery, a("recovery")},
        {Location::PendingSaves, a("pending-saves")},
        {Location::Backups, a("backups")},
        {Location::RenderQueue, a("render-queue")},
        {Location::Instances, a("instances")},
        {Location::FaceSwapSources, a("faceswapsources")},
        {Location::FaceProps, a("face-props")},
        {Location::Voices, a("voices")},
        {Location::Exports, a("exports")},
        {Location::ForgeDrafts, a("forge-drafts")},
        {Location::ForgeProjects, a("forge-projects")},
        {Location::Themes, a("themes")},
        {Location::Sfx, a("sfx")},
        {Location::DriftAssets, a("drift-assets")},
        {Location::Marketplace, a("marketplace")},
        {Location::Addons, a("addons")},
        {Location::RestoreModels, a("models/restore")},
        {Location::Stickers, a("stickers")},
        {Location::Looks, a("looks")},
        {Location::UserFonts, a("fonts/user")},
        {Location::Emoji, a("emoji")},
        {Location::Shapes, a("shapes")},
        {Location::EffectTemplates, a("effect-templates")},
        {Location::Procedurals, a("procedurals")},
        {Location::TextStyles, a("text-styles")},
        {Location::TitleTemplates, a("title-templates")},
        {Location::TextAnimations, a("text-animations")},
        {Location::Ears, a("ears")},
        {Location::Logs, l("logs")},
        {Location::Crashes, l("crashes")},
    };
    // A Location added without a line here fails, so the paths stay pinned.
    QCOMPARE(expected.size(), qsizetype(drift::storage::locations().size()));
    for (const auto &[location, path] : expected) {
        QCOMPARE(drift::storage::dir(location), path);
    }
}

void TestStorage::locationsDoNotShareAFolder()
{
    QHash<QString, int> seen;
    for (const drift::storage::LocationInfo &row : drift::storage::locations()) {
        // The roots themselves: app data and local app data are one folder except on Windows.
        if (!*row.subfolder)
            continue;
        const QString path = drift::storage::dir(row.location);
        QVERIFY2(!path.isEmpty(), row.subfolder);
        QVERIFY2(!seen.contains(path), qPrintable(path));
        seen.insert(path, int(row.location));
    }
}

void TestStorage::projectDataFoldersAreTheSafeSet()
{
    // Folders of this category are the ones "unused project data" may delete from. Adding to the list
    // is a decision for a person: never imports, recovery, pending-saves, history or voices.
    QStringList names;
    for (const drift::storage::LocationInfo &row : drift::storage::locations()) {
        if (row.category == drift::storage::Category::ProjectData)
            names.append(QString::fromLatin1(row.subfolder));
    }
    names.sort();
    QCOMPARE(names, (QStringList{QStringLiteral("denoised"), QStringLiteral("depth"), QStringLiteral("facetracks"),
                                 QStringLiteral("generated-audio"), QStringLiteral("mattes"),
                                 QStringLiteral("projects"), QStringLiteral("stabilization"),
                                 QStringLiteral("stems")}));
    const QStringList folders = drift::projectDataFolders(m_appData, drift::storage::dir(drift::storage::Location::CacheRoot));
    QCOMPARE(folders.size(), qsizetype(8));
    QCOMPARE(folders.constFirst(), data(QStringLiteral("projects")));
}

void TestStorage::newFileIsFreshInTheFolder()
{
    using drift::storage::Location;
    const QString first = drift::storage::newFile(Location::Stems, QStringLiteral("p-"), QStringLiteral("-s.flac"));
    const QString second = drift::storage::newFile(Location::Stems, QStringLiteral("p-"), QStringLiteral("-s.flac"));
    QVERIFY(!first.isEmpty() && first != second);
    QCOMPARE(QFileInfo(first).path(), drift::storage::dir(Location::Stems));
    QVERIFY(QFileInfo(first).fileName().startsWith(QLatin1String("p-")));
    QVERIFY(QFileInfo(first).fileName().endsWith(QLatin1String("-s.flac")));
    QVERIFY(QFileInfo(drift::storage::dir(Location::Stems)).isDir());
}

void TestStorage::sourcesAskTheManagerForFolders()
{
    // Every Drift-owned folder is a Location in StorageManager.cpp. A file that works one out from
    // QStandardPaths puts a folder where the storage screen cannot see it.
    const QDir sources(QStringLiteral(DRIFT_SOURCE_DIR) + QStringLiteral("/src"));
    QVERIFY(sources.exists());
    const QRegularExpression forbidden(
        QStringLiteral(R"(QStandardPaths::(AppDataLocation|AppLocalDataLocation|CacheLocation))"));
    const QStringList allowed; // file names relative to src/
    QStringList offenders;
    QDirIterator it(sources.path(), {QStringLiteral("*.cpp"), QStringLiteral("*.h"), QStringLiteral("*.mm"),
                                     QStringLiteral("*.qml"), QStringLiteral("*.js")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString relative = sources.relativeFilePath(path);
        if (relative == QLatin1String("core/storage/StorageManager.cpp") || allowed.contains(relative))
            continue;
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        if (forbidden.match(QString::fromUtf8(file.readAll())).hasMatch())
            offenders.append(relative);
    }
    QVERIFY2(offenders.isEmpty(),
             qPrintable(QStringLiteral("These files use QStandardPaths::AppDataLocation, AppLocalDataLocation or "
                                       "CacheLocation directly: add a Location (and a row of the table) in "
                                       "src/core/storage/StorageManager.{h,cpp} and ask drift::storage for the "
                                       "folder instead: ")
                        + offenders.join(QLatin1String(", "))));
}

QTEST_MAIN(TestStorage)
#include "tst_storage.moc"
