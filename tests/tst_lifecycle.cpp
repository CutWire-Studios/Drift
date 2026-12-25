// Repeated open → panels → seek → cancelled job → close cycles against one editor session, the
// way the app keeps one AppController for its whole life. After every cycle the session must be
// back at its ownership baseline: nothing created during the cycle still alive, no background
// work outstanding, no extra threads, and the decoded-frame cache inside its budget. RSS is
// logged for diagnosis only; allocator behaviour makes it unfit for a zero-growth assertion.
//
// `pr` runs 5 cycles. DRIFT_LIFECYCLE_FULL=1 adds the 50-cycle `full` row (nightly); without it
// the row is not generated at all, so a PR run carries no skip.

#include <QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QPointer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>

#include <memory>

#include "app/bin/AssetLibrary.h"
#include "app/editor/AppController.h"
#include "app/editor/ProjectFileController.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/jobs/JobRegistry.h"
#include "app/platform/ProcessMemory.h"
#include "engine/decode/readers/ClipReader.h"
#include "engine/decode/readers/ClipReaderPool.h"
#include "playback/PlaybackEngine.h"

namespace {

// Generous: the first frame under Xvfb's software GL and a debug build can take seconds.
constexpr int kWaitMs = 60000;

QString describe(const QObject *object)
{
    const QString name = object->objectName();
    return QString::fromLatin1(object->metaObject()->className())
           + (name.isEmpty() ? QString() : QStringLiteral(" \"%1\"").arg(name));
}

// Tracked objects still alive, described for a failure message. Empty means none survived.
QStringList survivingObjects(const QList<QPointer<QObject>> &tracked)
{
    QStringList out;
    for (const QPointer<QObject> &object : tracked) {
        if (object)
            out << describe(object.data());
    }
    return out;
}

// Background work still queued or running on the registry's lanes or on the given pools.
// Empty means everything has wound down.
QStringList outstandingWork(const JobRegistry *registry, const QList<const QThreadPool *> &pools)
{
    QStringList out;
    if (registry) {
        const QHash<QString, int> active = registry->activeCounts();
        for (auto it = active.cbegin(); it != active.cend(); ++it) {
            if (it.value() > 0)
                out << QStringLiteral("job kind %1: %2 active").arg(it.key()).arg(it.value());
        }
    }
    for (const QThreadPool *pool : pools) {
        if (pool->activeThreadCount() > 0)
            out << QStringLiteral("thread pool %1: %2 active threads")
                       .arg(pool == QThreadPool::globalInstance() ? QStringLiteral("global") : pool->objectName())
                       .arg(pool->activeThreadCount());
    }
    return out;
}

// Names of the threads in this process, sorted; empty where the platform has no cheap way to
// list them. The names say which pool or worker grew when a count check fails.
QStringList threadNames()
{
    QStringList out;
#ifdef Q_OS_LINUX
    const QDir tasks(QStringLiteral("/proc/self/task"));
    for (const QString &tid : tasks.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile comm(tasks.filePath(tid + QStringLiteral("/comm")));
        if (comm.open(QIODevice::ReadOnly))
            out << QString::fromUtf8(comm.readAll()).trimmed();
    }
    out.sort();
#endif
    return out;
}

// Named threads beyond the baseline's count for that name. Idle QThreadPool threads ("Thread
// (pooled)") are left out: each pool caps them and retires them after its expiry timeout, so
// their number at any instant depends on timing, not on ownership. Running pool work is what
// outstandingWork reports.
QStringList extraThreads(const QStringList &baseline, const QStringList &now)
{
    QHash<QString, int> budget;
    for (const QString &name : baseline)
        ++budget[name];
    QStringList out;
    for (const QString &name : now) {
        if (name != QLatin1String("Thread (pooled)") && --budget[name] < 0)
            out << name;
    }
    return out;
}

QStringList filesUnder(const QString &root)
{
    QStringList out;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << QDir(root).relativeFilePath(it.next());
    out.sort();
    return out;
}

QList<QPointer<QObject>> objectTree(QObject *root)
{
    QList<QPointer<QObject>> out{root};
    for (QObject *child : root->findChildren<QObject *>())
        out << child;
    return out;
}

void drainDeferredDeletes()
{
    // A deleteLater issued while handling a deferred delete is posted again; two passes settle it.
    for (int i = 0; i < 2; ++i)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

} // namespace

class LifecycleTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void survivorCheckReportsRetainedObject();
    void workCheckReportsUnfinishedWorker();
    void cycles_data();
    void cycles();
    void sessionTeardownReleasesEverything();

private:
    // One cycle; any failure is reported through QtTest and leaves the test function.
    void runCycle(int cycle);
    bool settle();

    QTemporaryDir m_dir;
    QString m_projectPath;
    QString m_assetId;
    std::unique_ptr<AssetLibrary> m_library;
    QPointer<AppController> m_state;
    QSet<QObject *> m_baselineObjects;
    QStringList m_baselineFiles;
    QStringList m_baselineThreads;
    int m_baselineReaders = 0;
    int m_baselineVideoWorkers = 0;
};

void LifecycleTest::initTestCase()
{
    QVERIFY(m_dir.isValid());
    // A copy, because a proxy can be written beside its source and the cycles must be able to
    // see a cancelled one leave a file behind.
    const QString fixture = QStringLiteral(DRIFT_TEST_DATA_DIR "/preview-media/sunset-waves.mp4");
    const QString source = m_dir.filePath(QStringLiteral("sunset-waves.mp4"));
    QVERIFY2(QFile::copy(fixture, source), qPrintable(fixture));

    m_library = std::make_unique<AssetLibrary>();
    m_state = new AppController(m_library.get());

    // The tiny project: one real video clip, so seeks decode, and one text clip.
    QSignalSpy probed(m_library.get(), &AssetLibrary::assetMetadataChanged);
    m_library->importUrls({QUrl::fromLocalFile(source)});
    QCOMPARE(m_library->count(), 1);
    QVERIFY(probed.wait(kWaitMs));
    QTRY_COMPARE_WITH_TIMEOUT(m_library->pendingProbeCount(), 0, kWaitMs);
    m_assetId = m_library->assetIdAt(0);
    m_state->addClipFromAsset(0);
    m_state->addTextClip(QStringLiteral("Lifecycle"), 0.0);
    QCOMPARE(m_state->clipCount(), 2);
    m_projectPath = m_dir.filePath(QStringLiteral("lifecycle.drift"));
    m_state->projectFile()->saveProject(QUrl::fromLocalFile(m_projectPath));
    m_state->projectFile()->waitForSave();
    QVERIFY(QFile::exists(m_projectPath));
    m_state->projectFile()->newProject(/*silent=*/true);
    QVERIFY(settle());

    // Warm-up: lazily created pools, decoders, caches and Qt's own helper threads come up here,
    // so the baseline taken after it is what every later cycle must return to.
    runCycle(0);
    if (QTest::currentTestFailed())
        return;
    for (QObject *object : objectTree(m_state))
        m_baselineObjects.insert(object);
    for (QObject *object : objectTree(m_library.get()))
        m_baselineObjects.insert(object);
    m_baselineFiles = filesUnder(m_dir.path());
    m_baselineThreads = threadNames();
    qInfo().noquote() << "baseline threads:" << m_baselineThreads.join(u',');
    m_baselineReaders = ClipReader::openReaderCount();
    m_baselineVideoWorkers = ClipReaderPool::instance().stats().videoWorkers;
    qInfo() << "baseline: objects" << m_baselineObjects.size() << "threads" << m_baselineThreads.size()
            << "readers" << m_baselineReaders << "video workers" << m_baselineVideoWorkers
            << "rss" << drift::platform::processMemory().residentBytes;
}

void LifecycleTest::survivorCheckReportsRetainedObject()
{
    QObject owner;
    auto *released = new QObject(&owner);
    auto *retained = new QObject;
    retained->setObjectName(QStringLiteral("retained"));
    const auto cleanup = qScopeGuard([retained] { delete retained; });
    const QList<QPointer<QObject>> tracked{released, retained};
    delete released;

    const QStringList report = survivingObjects(tracked);
    QCOMPARE(report, QStringList{QStringLiteral("QObject \"retained\"")});
}

void LifecycleTest::workCheckReportsUnfinishedWorker()
{
    JobRegistry registry;
    QThreadPool pool;
    pool.setObjectName(QStringLiteral("selftest"));
    QSemaphore release;
    QSemaphore jobRunning;
    QSemaphore poolRunning;

    QSignalSpy finished(&registry, &JobRegistry::jobFinished);
    registry.start(QStringLiteral("selftest"), {}, JobRegistry::Lane::Analysis, [&](JobContext &) {
        jobRunning.release();
        release.acquire();
    });
    pool.start([&] {
        poolRunning.release();
        release.acquire();
    });
    jobRunning.acquire();
    poolRunning.acquire();

    const QStringList report = outstandingWork(&registry, {&pool});
    release.release(2);
    QVERIFY(pool.waitForDone(kWaitMs));
    QVERIFY(finished.wait(kWaitMs));

    QCOMPARE(report.size(), 2);
    QVERIFY2(report.at(0).startsWith(QStringLiteral("job kind selftest")), qPrintable(report.join(u'\n')));
    QVERIFY2(report.at(1).startsWith(QStringLiteral("thread pool selftest")), qPrintable(report.join(u'\n')));
    QVERIFY2(outstandingWork(&registry, {&pool}).isEmpty(), "finished work is still reported");
}

void LifecycleTest::cycles_data()
{
    QTest::addColumn<int>("count");
    QTest::newRow("pr") << 5;
    if (qEnvironmentVariableIntValue("DRIFT_LIFECYCLE_FULL") == 1)
        QTest::newRow("full") << 50;
}

void LifecycleTest::cycles()
{
    QFETCH(int, count);
    for (int i = 1; i <= count; ++i) {
        runCycle(i);
        if (QTest::currentTestFailed())
            return;
    }
}

bool LifecycleTest::settle()
{
    // Probes, bin thumbnails and proxies are what AssetLibrary reports as outstanding (the same
    // counts wait_idle uses); the global pool carries QtConcurrent work such as the save.
    const bool idle = QTest::qWaitFor([this] {
        return m_library->pendingProbeCount() == 0 && m_library->pendingThumbnailCount() == 0
               && m_library->pendingProxyCount() == 0 && !m_state->projectFile()->projectLoadPending()
               && outstandingWork(m_state->jobRegistry(), {}).isEmpty();
    }, kWaitMs);
    // waitForDone also retires the pool's idle threads, so they do not count against the baseline.
    return idle && QThreadPool::globalInstance()->waitForDone(kWaitMs);
}

void LifecycleTest::runCycle(int cycle)
{
    AppController &state = *m_state;

    // Open.
    state.projectFile()->loadProject(QUrl::fromLocalFile(m_projectPath));
    QTRY_VERIFY_WITH_TIMEOUT(!state.projectFile()->projectLoadPending(), kWaitMs);
    QCOMPARE(state.clipCount(), 2);

    // Panels: the per-track clip models the timeline asks the controller for, and a keyframe
    // panel's models, owned by the panel the way QML owns them.
    for (int t = 0; t < state.trackCount(); ++t)
        QVERIFY(state.clipsModel(t));
    auto *panel = new QObject;
    auto *rows = new KeyframeRowsModel(panel);
    rows->setController(state.keyframes());
    auto *curves = new KeyframeCurvesModel(panel);
    curves->setRowsModel(rows);
    const QList<QPointer<QObject>> panelObjects = objectTree(panel);

    // Seek, and wait for the preview to publish a frame for the new position.
    state.playback()->setPreviewRenderSize(320, 180);
    for (const double seconds : {0.5, 1.5, 0.25}) {
        QSignalSpy frame(state.playback(), &PlaybackEngine::currentFrameChanged);
        state.setPlayheadSeconds(seconds);
        QVERIFY2(frame.wait(kWaitMs), qPrintable(QStringLiteral("cycle %1: no frame after seeking to %2 s").arg(cycle).arg(seconds)));
    }
    QVERIFY(state.playback()->hasFrame());

    // A cancellable background job: a proxy build, cancelled while it is queued or encoding.
    m_library->createProxies({m_assetId});
    QVERIFY(m_library->pendingProxyCount() > 0);
    m_library->cancelProxies();

    // Everything this cycle created inside the session, captured before close.
    QList<QPointer<QObject>> cycleObjects;
    for (QObject *object : objectTree(m_state))
        if (!m_baselineObjects.contains(object))
            cycleObjects << object;
    for (QObject *object : objectTree(m_library.get()))
        if (!m_baselineObjects.contains(object))
            cycleObjects << object;

    // Close: the panel goes with the project, as the window's QML does.
    panel->deleteLater();
    state.projectFile()->newProject(/*silent=*/true);
    QVERIFY2(settle(), qPrintable(QStringLiteral("cycle %1: background work did not finish: %2")
                                       .arg(cycle)
                                       .arg(outstandingWork(state.jobRegistry(), {QThreadPool::globalInstance()}).join(QStringLiteral("; ")))));
    drainDeferredDeletes();

    const QStringList panelLeft = survivingObjects(panelObjects);
    QVERIFY2(panelLeft.isEmpty(), qPrintable(QStringLiteral("cycle %1: panel objects survive close: %2").arg(cycle).arg(panelLeft.join(QStringLiteral(", ")))));
    const QStringList work = outstandingWork(state.jobRegistry(), {QThreadPool::globalInstance()});
    QVERIFY2(work.isEmpty(), qPrintable(QStringLiteral("cycle %1: %2").arg(cycle).arg(work.join(QStringLiteral("; ")))));
    QCOMPARE(state.clipCount(), 0);

    const ClipReader::CacheStats cache = ClipReader::cacheStats();
    QVERIFY2(cache.bytes <= cache.budgetBytes,
             qPrintable(QStringLiteral("cycle %1: frame cache %2 bytes over its %3 byte budget").arg(cycle).arg(cache.bytes).arg(cache.budgetBytes)));

    // The warm-up cycle defines the baseline the remaining checks compare against.
    if (cycle > 0) {
        const QStringList left = survivingObjects(cycleObjects);
        QVERIFY2(left.isEmpty(), qPrintable(QStringLiteral("cycle %1: %2 objects created during the cycle survive close: %3")
                                                .arg(cycle).arg(left.size()).arg(left.join(QStringLiteral(", ")))));
        const QStringList extra = extraThreads(m_baselineThreads, threadNames());
        QVERIFY2(extra.isEmpty(), qPrintable(QStringLiteral("cycle %1: threads beyond the baseline: %2").arg(cycle).arg(extra.join(u','))));
        const QStringList files = filesUnder(m_dir.path());
        QVERIFY2(files == m_baselineFiles,
                 qPrintable(QStringLiteral("cycle %1: files beside the project changed: %2 (baseline %3)")
                                .arg(cycle).arg(files.join(u' ')).arg(m_baselineFiles.join(u' '))));
        QVERIFY2(ClipReader::openReaderCount() <= m_baselineReaders,
                 qPrintable(QStringLiteral("cycle %1: %2 open readers, baseline %3").arg(cycle).arg(ClipReader::openReaderCount()).arg(m_baselineReaders)));
        QVERIFY2(ClipReaderPool::instance().stats().videoWorkers <= m_baselineVideoWorkers,
                 qPrintable(QStringLiteral("cycle %1: %2 video decode workers, baseline %3").arg(cycle).arg(ClipReaderPool::instance().stats().videoWorkers).arg(m_baselineVideoWorkers)));
    }
    qInfo().noquote() << QStringLiteral("cycle %1: %6 objects created in the cycle, rss %2 KiB, threads %3, frame cache %4/%5 bytes")
                             .arg(cycle)
                             .arg(drift::platform::processMemory().residentBytes / 1024)
                             .arg(threadNames().size())
                             .arg(cache.bytes)
                             .arg(cache.budgetBytes)
                             .arg(cycleObjects.size() + panelObjects.size());
}

void LifecycleTest::sessionTeardownReleasesEverything()
{
    QVERIFY(m_state);
    QVERIFY(settle());
    QList<QPointer<QObject>> owned = objectTree(m_state);
    m_state->deleteLater();
    drainDeferredDeletes();
    const QStringList left = survivingObjects(owned);
    QVERIFY2(left.isEmpty(), qPrintable(QStringLiteral("%1 session objects survive teardown: %2").arg(left.size()).arg(left.join(QStringLiteral(", ")))));

    owned = objectTree(m_library.get());
    m_library.reset();
    drainDeferredDeletes();
    QVERIFY2(survivingObjects(owned).isEmpty(), qPrintable(survivingObjects(owned).join(QStringLiteral(", "))));
    QVERIFY(QThreadPool::globalInstance()->waitForDone(kWaitMs));
}

int main(int argc, char **argv)
{
    // Every store the editor reads and writes (settings, caches, proxies) lives in a throwaway
    // profile, also for a direct run outside CTest's per-suite HOME.
    QTemporaryDir home;
    for (const char *var : {"XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME"})
        qputenv(var, QDir(home.path()).filePath(QString::fromLatin1(var)).toUtf8());
    qputenv("HOME", home.path().toUtf8());
    QStandardPaths::setTestModeEnabled(true);
    QGuiApplication app(argc, argv);
    LifecycleTest test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_lifecycle.moc"
