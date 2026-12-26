#include "engine/encode/writers/AudioFileWriter.h"
#include "core/storage/StorageManager.h"
#include "app/QmlForeignTypes.h"
#include "app/bin/MediaBinController.h"
#include "app/editor/PreferencesController.h"
#include "app/forge/AudioForgeController.h"
#include "app/scenegraph/SceneGraphController.h"
#include "app/scenegraph/SceneTemplateController.h"
#include "app/forge/ForgeController.h"
#include "ui/nodes/NodeGraphController.h"
#include "ui/nodes/NodeGridItem.h"
#include "app/procedural/ProceduralEditorController.h"
#include "app/procedural/ProceduralHighlighter.h"
#include "app/editor/ProjectFileController.h"
#include "core/project/SaveFileJson.h"
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
#include "app/ProjectDirCli.h"
#endif
#include "app/QmlRunCheck.h"
#include "app/mcp/McpController.h"
#include "engine/packages/assets/EmojiCatalog.h"
#include "engine/packages/assets/FontCatalog.h"
#include "engine/gpu/device/GpuDevice.h"
#include "engine/gpu/device/GpuPreference.h"
#include "engine/decode/hw/HwAccel.h"
#include "engine/encode/proxies/ReverseProxyCache.h"
#include "engine/gpu/GlRuntime.h"
#include "engine/render2d/skia/SkiaRuntime.h"
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
#include "app/HeadlessApp.h"
#include "app/mcp/transport/McpStdio.h"
#endif
#include "app/online/addons/AddonManager.h"
#include "app/bin/AssetLibrary.h"
#include "app/editor/EditorState.h"
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
#include "app/farm/FarmCoordinator.h"
#include "app/farm/RenderQueue.h"
#include "app/editor/StorageController.h"
#include "app/farm/TemplateBatch.h"
#include "app/mcp/tools/McpDispatcher.h"
#include "app/mcp/tools/McpProjectFolder.h"
#include <QJsonArray>
#endif
#include "app/crash/CrashReporter.h"
#include "app/platform/CrashHandler.h"
#include "app/platform/FileDialogs.h"
#include "engine/addons/AddonRegistry.h"
#include "app/platform/Haptics.h"
#include "app/platform/PointerDevices.h"
#include "app/platform/Gamepad.h"
#include "app/platform/PointerLock.h"
#include "app/surfaces/SurfaceHub.h"
#include "app/platform/PlatformDrag.h"
#include "app/platform/PrimaryDisplay.h"
#include "app/GraphicsApiChoice.h"
#include "app/StartupSplash.h"
#include "app/editor/LayoutStore.h"
#include "app/editor/WorkspaceStore.h"
#include "app/editor/SearchIndex.h"
#include "app/online/downloads/DownloadBridges.h"
#include "app/online/downloads/DownloadCenter.h"
#include "app/online/marketplace/CommunityInstaller.h"
#include "app/online/marketplace/MarketInstallRouter.h"
#include "app/online/marketplace/MarketItemLoader.h"
#include "app/online/marketplace/MarketSourceBrowser.h"
#include "app/online/marketplace/MarketServices.h"
#include "app/online/marketplace/MarketplaceManifest.h"
#include "app/online/assets/DriftAssetStore.h"
#include "app/online/assets/SfxLibrary.h"
#include "app/online/updates/UpdateChecker.h"
#include "engine/face/props/FacePropCatalog.h"
#include "engine/packages/effects/EffectTemplateCatalog.h"
#include "engine/decode/hw/VaapiZeroCopy.h"
#include "ui/imageproviders/clippreview/ClipPreviewImageProvider.h"
#include "app/bin/MediaRepairImageProvider.h"
#include "ui/imageproviders/slipframe/SlipFrameImageProvider.h"
#include "ui/imageproviders/color/ColorImageProvider.h"
#include "ui/imageproviders/DriftImageProvider.h"
#include "ui/imageproviders/multicam/MulticamImageProvider.h"
#include "ui/imageproviders/segment/SegmentImageProvider.h"
#include "ui/imageproviders/ShapePreviewImageProvider.h"
#include "ui/imageproviders/TextStylePreviewImageProvider.h"
#include "playback/stats/PerfLog.h"
#include "ui/color/ColorWheelPad.h"
#include "ui/color/CurvePlot.h"
#include "ui/keyframes/KeyframeCurvesItem.h"
#include "ui/keyframes/KeyframeLanesItem.h"
#include "ui/preview/BrushStrokeItem.h"
#include "ui/preview/ToolCursor.h"
#include "ui/manip/CurveGraphModel.h"
#include "ui/manip/DragSession.h"
#include "ui/manip/ManipQml.h"
#include "ui/manip/StrokeSmoother.h"
#include "ui/preview/ConfidenceStripItem.h"
#include "ui/preview/TrackerOverlayItem.h"
#include "ui/preview/PreviewItem.h"
#include "ui/theme/ThemeManager.h"
#include "ui/theme/backdrop/WindowBackdrop.h"
#include "ui/timeline/TimelineTrackItem.h"
#include "ui/timeline/TimelineViewState.h"
#include "app/editor/sessions/KeyframeCurvesModel.h"
#include "app/editor/sessions/KeyframeInteraction.h"
#include "app/editor/sessions/KeyframeRowsModel.h"
#include "app/editor/sessions/KeyframeSelection.h"
#include "app/editor/sessions/PolylineDraft.h"
#include "app/editor/sessions/KeyframeTimeView.h"

// QApplication (not QGuiApplication) is required so QFileDialog can use the
// native platform file picker, which routes through xdg-desktop-portal.
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QFileOpenEvent>
#include <QIcon>
#include <QImageReader>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QProcess>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlNetworkAccessManagerFactory>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QStringList>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QtQml/qqml.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>
#include <condition_variable>
#include <QElapsedTimer>
#include <QTimer>
#include <QDateTime>
#include <QSysInfo>
#include <QTime>
#include <memory>
#include <mutex>
#include <atomic>
#include <chrono>
#include <thread>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <share.h>

#include <cstdio>
#endif

#ifdef Q_OS_ANDROID
#include "core/project/Project.h"
#include "engine/compositor/FrameCompositor.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#endif

extern "C" {
#include <libavutil/log.h>
}

#if defined(DRIFT_HAS_CRASH_HANDLER) && !defined(Q_OS_WIN)
#include <cstdio>
#include <unistd.h>
#endif

#ifdef Q_OS_WIN
// Exports NVIDIA Optimus and AMD PowerXpress look up in the executable: 1 asks for the discrete
// GPU. Variables rather than constants so main() can set them from the stored preference before
// anything loads a graphics driver — Qt loads OpenGL lazily, at the first context. Zero leaves
// the choice to the driver's own profile, which is also what an absent export means.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 0;
}
#endif

namespace {

#ifdef DRIFT_HAS_CRASH_HANDLER
// A GUI process on Windows has no console, so when Drift dies or never shows a window the user
// has nothing to attach to a report (#475). Every launch writes logs/drift.log under the app's
// local data folder and keeps the launch before it as drift.prev.log. Splash steps go in
// unconditionally, so the last line says how far startup got even with no warning printed.
std::FILE *g_startupLog = nullptr;
QtMessageHandler g_previousHandler = nullptr;

void writeStartupLog(const QByteArray &line)
{
    if (!g_startupLog)
        return;
    const QByteArray stamped =
        QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz ")).toLatin1() + line + '\n';
    std::fwrite(stamped.constData(), 1, size_t(stamped.size()), g_startupLog);
    std::fflush(g_startupLog);
}

void startupLogHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static const char *const kLevels[] = {"debug", "warning", "critical", "fatal", "info"};
    writeStartupLog(QByteArray(kLevels[type]) + ": " + message.toUtf8());
    if (g_previousHandler)
        g_previousHandler(type, context, message);
}

#ifdef Q_OS_WIN
// Nothing in Qt sees an access violation, so without this a crash leaves the log ending at the
// last splash step with no word on why.
LONG WINAPI logUnhandledException(EXCEPTION_POINTERS *info)
{
    const EXCEPTION_RECORD *record = info->ExceptionRecord;
    wchar_t module[MAX_PATH] = L"?";
    HMODULE handle = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                               | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(record->ExceptionAddress), &handle)) {
        GetModuleFileNameW(handle, module, MAX_PATH);
    }
    if (!g_startupLog)
        return EXCEPTION_CONTINUE_SEARCH;
    // Straight to the file: the heap may be what broke, so nothing here allocates.
    std::fprintf(g_startupLog, "crash: exception 0x%08lX at %p (+0x%llX in %ls)\n",
                  record->ExceptionCode, record->ExceptionAddress,
                  handle ? static_cast<unsigned long long>(static_cast<const char *>(record->ExceptionAddress)
                                                           - reinterpret_cast<const char *>(handle))
                         : 0ULL,
                  module);
    std::fflush(g_startupLog);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

// Needs the application names, which pick the folder.
void openStartupLog()
{
    const QString dir = drift::storage::ensureDir(drift::storage::Location::Logs);
    if (dir.isEmpty())
        return;
    const QString path = dir + QStringLiteral("/drift.log");
    const QString previous = dir + QStringLiteral("/drift.prev.log");
    // Fails while another instance still has the file open; both then append to it, told apart
    // by the pid in each launch's header.
    QFile::remove(previous);
    QFile::rename(path, previous);
#ifdef Q_OS_WIN
    g_startupLog = _wfsopen(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(path).utf16()),
                            L"ab", _SH_DENYNO);
#else
    g_startupLog = std::fopen(QFile::encodeName(path).constData(), "ab");
#endif
    if (!g_startupLog)
        return;
#ifdef Q_OS_WIN
    const qint64 pid = qint64(GetCurrentProcessId());
#else
    const qint64 pid = qint64(getpid());
    drift::crash::setCrashLogFd(fileno(g_startupLog));
#endif
    writeStartupLog(QByteArray("Drift " DRIFT_VERSION ", pid ")
                    + QByteArray::number(pid) + ", "
                    + QSysInfo::prettyProductName().toUtf8() + ", "
                    + QDateTime::currentDateTime().toString(Qt::ISODate).toUtf8());
    g_previousHandler = qInstallMessageHandler(startupLogHandler);
#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(logUnhandledException);
#endif
}
#endif

bool hasArgument(int argc, char *argv[], const char *name)
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], name) == 0)
            return true;
    }
    return false;
}

bool verboseLoggingRequested(int argc, char *argv[])
{
    if (qEnvironmentVariableIntValue("DRIFT_VERBOSE") != 0)
        return true;
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--verbose") == 0)
            return true;
    }
    return false;
}

// Qt only writes messages to stderr when it thinks a console is attached — a
// controlling TTY on Unix, a console window on Windows. Everywhere else it hands
// them to the platform's own sink instead: journald on Linux, OutputDebugString on
// Windows. So `drift > log.txt 2>&1`, which is exactly what someone does to collect
// a log for a bug report, produced an empty file and every qWarning went to the
// journal unnoticed. Send them to stderr always.
//
// Not on Android: there the platform sink is logcat, which *is* the way to read an
// Android app's log, and a GUI app's stderr goes to /dev/null. Forcing it there
// would throw the logs away rather than redirect them.
//
// QT_LOGGING_TO_CONSOLE would also work but is deprecated in Qt 6 and prints a
// warning about itself on every launch. Anything the user set already wins.
void forceStderrLogging()
{
#ifndef Q_OS_ANDROID
    if (qEnvironmentVariableIsEmpty("QT_FORCE_STDERR_LOGGING")
        && qEnvironmentVariableIsEmpty("QT_ASSUME_STDERR_HAS_CONSOLE")
        && qEnvironmentVariableIsEmpty("QT_LOGGING_TO_CONSOLE")) {
        qputenv("QT_FORCE_STDERR_LOGGING", "1");
    }
#endif
}

// FFmpeg logs at INFO and Qt prints every qDebug/qInfo, which buries the failures worth acting on
// under per-frame filtergraph chatter. qWarning is this codebase's failure channel, so it stays on
// either way. QT_LOGGING_RULES is applied after these (EnvironmentRules outrank ApiRules), so it
// still overrides them.
void applyLogLevel(bool verbose)
{
    QLoggingCategory::setFilterRules(verbose
                                         ? QStringLiteral("*.debug=true\n"
                                                          "*.info=true\n"
                                                          "qt.*.debug=false")
                                         : QStringLiteral("*.debug=false\n"
                                                          "*.info=false"));
    av_log_set_level(verbose ? AV_LOG_VERBOSE : AV_LOG_ERROR);
}

// QML's Image loads through the engine's own QNetworkAccessManager, not through any that a
// model owns, and by default that one has no cache at all — so a server's Cache-Control was
// ignored and every remote image was refetched whenever its decoded pixmap fell out of Qt's
// in-memory cache. Scrolling the marketplace grid re-downloaded thumbnails it had already
// fetched, and a restart refetched all of them.
//
// create() is documented as callable from more than one thread, so it must not hand out
// shared state; each manager gets its own cache object over the same directory, which is how
// QNetworkDiskCache is meant to be used.
class CachedNetworkAccessManagerFactory : public QQmlNetworkAccessManagerFactory
{
public:
    QNetworkAccessManager *create(QObject *parent) override
    {
        auto *manager = new QNetworkAccessManager(parent);
        auto *cache = new QNetworkDiskCache(manager);
        cache->setCacheDirectory(drift::storage::dir(drift::storage::Location::QmlHttp));
        cache->setMaximumCacheSize(256LL * 1024 * 1024);
        manager->setCache(cache);
        return manager;
    }
};

class FileOpenFilter : public QObject
{
public:
    explicit FileOpenFilter(AppController *controller, QObject *parent = nullptr)
        : QObject(parent)
        , m_controller(controller)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::FileOpen) {
            const auto *open = static_cast<QFileOpenEvent *>(event);
            m_controller->projectFile()->queueExternalProject(open->url());
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    AppController *m_controller = nullptr;
};

#ifdef Q_OS_ANDROID
// On-device render check. With <AppDataLocation>/selftest.json in place, composite one frame and
// write selftest.png beside it instead of starting the UI. This is tools/renderframe moved onto
// the device: it exercises FFmpeg decode, the GLES offscreen context, the shader translation and
// package discovery with no QML, no preview item and no clock in the way.
bool runSelfTest()
{
    QString dir;
    QString projectPath;
    const QStringList candidates = drift::storage::appDataDirs();
    for (const QString &candidate : candidates) {
        const QString path = QDir(candidate).filePath(QStringLiteral("selftest.json"));
        if (QFile::exists(path)) {
            dir = candidate;
            projectPath = path;
            break;
        }
    }

    if (projectPath.isEmpty()) {
        qWarning("selftest: no selftest.json in any of: %s",
                 qPrintable(candidates.join(QLatin1String(", "))));
        return false;
    }

    qWarning("selftest: loading %s", qPrintable(projectPath));

    QFile file(projectPath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("selftest: cannot open %s", qPrintable(projectPath));
        return true;
    }

    auto loaded = drift::readProjectFile(file.readAll());
    if (!loaded) {
        qWarning("selftest: project load failed: %s", qPrintable(loaded.error()));
        return true;
    }
    drift::Project project = std::move(loaded->project);

    const drift::TimeUs timeUs = qEnvironmentVariableIntValue("DRIFT_SELFTEST_TIME_US");

    FrameCompositor compositor;
    compositor.setProject(&project);
    const QImage frame = compositor.compositeAt(timeUs);
    if (frame.isNull()) {
        qWarning("selftest: compositor returned an empty frame at %lld us",
                 static_cast<long long>(timeUs));
        return true;
    }

    const QString outPath = QDir(dir).filePath(QStringLiteral("selftest.png"));
    if (!frame.save(outPath))
        qWarning("selftest: failed to write %s", qPrintable(outPath));
    else
        qWarning("selftest: wrote %s (%dx%d)", qPrintable(outPath), frame.width(), frame.height());

    return true;
}
#endif // Q_OS_ANDROID

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
// Creates a throwaway context in `format`. On success reports what the driver
// actually handed back, which is not always what was asked for.
bool probeOpenGl(const QSurfaceFormat &format, QSurfaceFormat *obtained = nullptr,
                 QString *renderer = nullptr, QString *vendor = nullptr)
{
    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    if (!surface.isValid())
        return false;

    QOpenGLContext ctx;
    ctx.setFormat(format);
    if (!ctx.create())
        return false;
    if (obtained)
        *obtained = ctx.format();
    if ((renderer || vendor) && ctx.makeCurrent(&surface)) {
        if (QOpenGLFunctions *fn = ctx.functions()) {
            if (renderer) {
                if (const char *name = reinterpret_cast<const char *>(fn->glGetString(GL_RENDERER)))
                    *renderer = QString::fromUtf8(name);
            }
            if (vendor) {
                if (const char *name = reinterpret_cast<const char *>(fn->glGetString(GL_VENDOR)))
                    *vendor = QString::fromUtf8(name);
            }
        }
        // While a context is current: on EGL this is what names the DRM device Qt draws
        // through, which is finer-grained than the vendor string and the only way to tell two
        // GPUs of the same vendor apart.
        drift::gpu::probeRenderDrmNode();
        ctx.doneCurrent();
    }
    return true;
}

// Qt Quick asks for QSurfaceFormat::defaultFormat() and calls qFatal() when it
// cannot have it, so on a driver below OpenGL 3.3 Drift aborts before there is a
// window to put an error in — the app simply vanishes. Say why first.
void warnIfNoOpenGl()
{
    // Probe exactly what Qt Quick will ask for — and check what came *back*, not
    // just that creation succeeded. Both WGL and GLX quietly clamp the request to
    // whatever the driver can do rather than failing it, so a machine that tops out
    // at 3.0 hands back a valid 3.0 context and only the version reveals it. That
    // clamp is the whole of issue #139: Qt Quick is content, and the compositor's
    // 3.3 floor is what breaks.
    auto atLeast33 = [](const QSurfaceFormat &f) {
        return f.majorVersion() > 3 || (f.majorVersion() == 3 && f.minorVersion() >= 3);
    };

    QSurfaceFormat obtained;
    QString renderer;
    QString vendor;
    bool haveGl = probeOpenGl(QSurfaceFormat::defaultFormat(), &obtained, &renderer, &vendor);
    // Tell the decoder which GPU will be drawing, while this is the only context that has
    // existed. Decoding on a card that is not the one compositing costs a PCIe round trip per
    // previewed frame, and a reader keeps whichever backend it opened with, so this has to be
    // known before the first clip does — not whenever the compositor happens to come up.
    drift::hwaccel::setRenderVendor(vendor);
    if (haveGl && atLeast33(obtained))
        return;

    // The 3.3 request did not give us 3.3. The two platforms disagree about how it
    // fails — WGL clamps and hands back a valid older context, GLX refuses outright
    // — so ask again for the bare minimum. That is what reveals the driver's real
    // ceiling, and it is the difference between "your driver is too old" and "you
    // have no driver", which are very different things to tell someone.
    if (!haveGl)
        haveGl = probeOpenGl(QSurfaceFormat(), &obtained, &renderer, &vendor);
    if (!vendor.isEmpty())
        drift::hwaccel::setRenderVendor(vendor);

    const QString driver =
        renderer.isEmpty() ? QCoreApplication::translate("main", "unknown") : renderer;

    QString title;
    QString body;
    if (!haveGl) {
        title = QCoreApplication::translate("main", "No OpenGL driver");
        body = QCoreApplication::translate(
            "main",
            "Drift could not create an OpenGL context, so it cannot draw its interface "
            "or render the preview.\n\nInstall or update your graphics driver.");
    } else if (atLeast33(obtained)) {
        // New enough, so it is the 3.3 *core profile* that could not be had — a
        // driver or session quirk, not old hardware. Do not tell someone their GPU
        // is too old when it is not.
        title = QCoreApplication::translate("main", "OpenGL context unavailable");
        body = QCoreApplication::translate(
                   "main",
                   "Drift could not create an OpenGL 3.3 core profile context, though "
                   "this driver reports OpenGL %1.%2 (%3).\n\nThe video preview cannot "
                   "render. Updating your graphics driver may help.")
                   .arg(obtained.majorVersion())
                   .arg(obtained.minorVersion())
                   .arg(driver);
    } else {
        title = QCoreApplication::translate("main", "Graphics driver is too old");
        // Deliberately does not promise what happens next: below 3.3 the preview
        // cannot render on any platform, and on some Drift cannot start at all.
        body = QCoreApplication::translate(
                   "main",
                   "Drift needs OpenGL 3.3, but this graphics driver only provides "
                   "OpenGL %1.%2 (%3).\n\nThe video preview cannot render, and Drift may "
                   "not start at all. Update your graphics driver, or run Drift on a "
                   "machine with a newer GPU.")
                   .arg(obtained.majorVersion())
                   .arg(obtained.minorVersion())
                   .arg(driver);
    }

    // Also to the log: the dialog cannot be read from a terminal or a bug report.
    qCritical("%s: %s", qUtf8Printable(title), qUtf8Printable(body));
    QMessageBox::critical(nullptr, title, body);
}

// warnIfNoOpenGl() only sees what the driver claims. A driver can hand out a valid 3.3 core
// context and still never get a frame to the screen: an outdated AMD driver on an RX 580 left the
// window black with no error at all (#220). By then the GUI thread may itself be stuck waiting on
// the render thread, so the clock runs on a thread of its own rather than a QTimer.
class FirstFrameWatchdog : public QObject
{
public:
    explicit FirstFrameWatchdog(QQuickWindow *window)
        : QObject(window)
        , m_state(std::make_shared<State>())
    {
        // Translated here, on the GUI thread, not by the watchdog thread when it fires.
        m_state->title = QCoreApplication::translate("main", "Drift is not drawing its window");
        m_state->body = QCoreApplication::translate(
                            "main",
                            "Drift has been running for %1 seconds but its window has not drawn "
                            "anything yet.\n\nIf the window is blank or black, your graphics "
                            "driver is most likely outdated or faulty. Update it from your GPU "
                            "vendor's website (AMD, NVIDIA or Intel) and start Drift again.")
                            .arg(kTimeout.count());

        window->installEventFilter(this);
        auto state = m_state;
        connect(window, &QQuickWindow::frameSwapped, this, [state] { state->set(&State::framed); },
                static_cast<Qt::ConnectionType>(Qt::DirectConnection | Qt::SingleShotConnection));
        std::thread([state] { watch(state); }).detach();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // Timed from the first expose, not from launch: a window that starts minimized or on
        // another workspace has no reason to draw yet.
        if (event->type() == QEvent::Expose && static_cast<QWindow *>(watched)->isExposed()) {
            watched->removeEventFilter(this);
            m_state->set(&State::exposed);
        }
        return false;
    }

private:
    static constexpr std::chrono::seconds kTimeout{15};

    struct State
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool exposed = false;
        bool framed = false;
        QString title;
        QString body;

        void set(bool State::*flag)
        {
            {
                std::lock_guard lock(mutex);
                this->*flag = true;
            }
            cv.notify_all();
        }
    };

    static void watch(std::shared_ptr<State> state)
    {
        std::unique_lock lock(state->mutex);
        state->cv.wait(lock, [&] { return state->exposed || state->framed; });
        if (state->cv.wait_for(lock, kTimeout, [&] { return state->framed; }))
            return;
        lock.unlock();

        qCritical("%s: %s", qUtf8Printable(state->title), qUtf8Printable(state->body));
#ifdef Q_OS_WIN
        // A native box has its own message loop, so it shows even when the GUI thread is the
        // thing that is stuck.
        MessageBoxW(nullptr, reinterpret_cast<LPCWSTR>(state->body.utf16()),
                    reinterpret_cast<LPCWSTR>(state->title.utf16()),
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
#else
        QMetaObject::invokeMethod(
            qApp, [state] { QMessageBox::warning(nullptr, state->title, state->body); },
            Qt::QueuedConnection);
#endif
    }

    std::shared_ptr<State> m_state;
};
#endif

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
void printUsage()
{
    std::fputs(R"(Drift )" DRIFT_VERSION R"( - video editor

Usage:
  drift [options] [project]            open the editor
  drift --headless [options] [project] run without a window and serve MCP
  drift --mcp-stdio                    connect MCP on stdin/stdout to a running editor
  drift lint <folder> [--json] [--all] check a project folder
  drift --lsp                          language server for project folders, on stdin/stdout

Editor:
  --safe-mode                default graphics API and no add-ons, for this run
  --graphics-api=<name>      opengl, or vulkan, d3d11, d3d12, metal where available
  --shell=desktop|mobile     which interface to use
  --agent-access             turn Agent access on for this run
  --isolated-session         do not use or change the saved session

MCP:
  --mcp-instance <pid>       with --mcp-stdio: the editor to connect to
  --mcp-stdio                with --headless: serve on stdin/stdout (the default)
  --mcp-port <port>          with --headless: serve over HTTP; 0 takes any free port
  --mcp-host <ip>            address for --mcp-port (default 127.0.0.1)
  --mcp-token <token>        token for --mcp-port (default: a generated one)

Rendering, with --headless:
  --render <project> -o <file>
                             render a project and exit
      --preset <name>, --codec <name>, --crf <n>, --height <px>, --fps <n>,
      --start <seconds>, --end <seconds>
  --render <template folder> -o <pattern> [--data <csv>] [--row <n> | --all]
                             render a template once per row
  --gpu <index>              GPU to render on
  --list-gpus                list the GPUs and exit

Render farm, with --headless:
  --farm-coordinator [--port <port>] [--token <token>]
  --farm-worker <host:port> --token <token> [--name <name>] [--cache-gb <n>]

Add-ons, with --headless:
  --install-addons <id,...> [--addons-root <folder>]
                             install add-ons and exit

Other:
  --verbose                  more log output
  -h, --help                 show this help
)", stdout);
}
#endif

} // namespace

static int runDrift(int argc, char *argv[])
{
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    if (hasArgument(argc, argv, "--help") || hasArgument(argc, argv, "-h")) {
        printUsage();
        return 0;
    }
#endif
    forceStderrLogging();
    applyLogLevel(verboseLoggingRequested(argc, argv));
    // Per-frame polish/sync/render/swap from Qt's own render loop, next to DriftPerf's figures.
    if (drift::perf::enabled() && qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        qputenv("QT_LOGGING_RULES", "qt.scenegraph.time.renderloop.debug=true");

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    // `drift lint <folder>` and `drift --lsp` are command-line tools: no window, no editor, nothing else started.
    {
        int projdirExit = 0;
        if (drift::projdir::handleProjectDirCli(argc, argv, &projdirExit))
            return projdirExit;
    }
    // --headless is checked first: it also accepts --mcp-stdio, as the transport to serve
    // rather than as a request to attach to an editor running elsewhere.
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--headless") == 0)
            return drift::runHeadless(argc, argv);
    }
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--mcp-stdio") == 0) {
            QCoreApplication app(argc, argv);
            QCoreApplication::setApplicationName("CutWire Drift");
            QCoreApplication::setOrganizationName("CutWire Drift");
            // --mcp-instance <pid> pins the bridge to one instance from its config, for a
            // client that must always edit the same editor.
            qint64 pinnedPid = 0;
            for (int j = 1; j + 1 < argc; ++j) {
                if (qstrcmp(argv[j], "--mcp-instance") == 0)
                    pinnedPid = QByteArray(argv[j + 1]).toLongLong();
            }
            return drift::mcp::runStdioAttach(pinnedPid);
        }
    }
#endif

    WindowBackdrop::applyStartupSurfaceFormat();

#ifdef Q_OS_WIN
    // Before allowing desktop OpenGL, Qt looks the GPU up in a blacklist keyed on
    // the vendor and device id it gets from Direct3D 9. When that probe fails the
    // ids come back 0x0000, which matches the list's "Standard VGA" entry, and Qt
    // silently loads opengl32sw.dll instead — Mesa llvmpipe, OpenGL 3.0 at best.
    // Qt Quick runs on 3.0, so the window looks fine while the compositor's 3.3
    // floor fails and the preview stays black on cards that would have run it.
    // The list also still bans a set of pre-2015 Intel parts outright. Skip the id
    // lookup and let context creation decide: Qt's own testDesktopGL() still runs,
    // so a machine that genuinely cannot do desktop GL still falls back.
    // Anything the user set — including a custom buglist — still wins.
    if (qEnvironmentVariableIsEmpty("QT_NO_OPENGL_BUGLIST")
        && qEnvironmentVariableIsEmpty("QT_OPENGL")
        && qEnvironmentVariableIsEmpty("QT_OPENGL_BUGLIST")) {
        qputenv("QT_NO_OPENGL_BUGLIST", "1");
    }
#endif

    // Names must be set before reading QSettings for ui/scale, and QT_SCALE_FACTOR
    // must be in the environment before QApplication is constructed.
    QCoreApplication::setApplicationName("CutWire Drift");
    QCoreApplication::setOrganizationName("CutWire Drift");
#ifdef DRIFT_HAS_CRASH_HANDLER
    openStartupLog();
    drift::crash::installCrashHandler(drift::storage::dir(drift::storage::Location::Crashes),
                                      QStringLiteral(DRIFT_VERSION));
#endif
    // Offered after an unclean exit: the default graphics API (see GraphicsApiChoice) and no
    // addons, for this run only.
    if (hasArgument(argc, argv, "--safe-mode"))
        drift::addon::setSafeMode(true);
    // Reads QSettings, so after the names. Qt Quick stays on OpenGL with a global share context
    // unless the user picked another API in Settings; see GraphicsApiChoice.h.
    [[maybe_unused]] const bool graphicsApiGuarded = drift::graphics::applyAtStartup(argc, argv);
#ifdef Q_OS_WIN
    // Windows defaults 1080p screens to 125%, which leaves the editor too little room. Interface
    // size is measured from 96 DPI here instead, picked from the screen on first run.
    double osDisplayScale = 0.0;
    if (const auto display = drift::display::primaryDisplay()) {
        osDisplayScale = display->scale;
        PreferencesController::autoUiScaleOnce(std::min(display->width, display->height), display->scale);
    }
    PreferencesController::applyStoredUiScale(osDisplayScale);
#else
    PreferencesController::applyStoredUiScale();
#endif
    // Qt's xcb plugin defaults to GLX, so eglGetCurrentDisplay() is null and
    // zero-copy sticky-disables. Only force EGL when the user opted in — default
    // X11 behaviour stays byte-identical. An explicit QT_XCB_GL_INTEGRATION still wins.
    drift::applyVaapiZeroCopyXcbEgl();

#ifdef Q_OS_WIN
    // Before QApplication, while no graphics driver is loaded and the GPU is still unchosen. The
    // registry preference and the exports each cover drivers that ignore the other.
    if (drift::gpu::applyStoredPreference() == drift::gpu::Preference::HighPerformance) {
        NvOptimusEnablement = 1;
        AmdPowerXpressRequestHighPerformance = 1;
    }
#endif

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    // The AppImage bundles no gtk3/kde theme plugin (and cannot load the host's), so file dialogs
    // fall back to Qt's own. The portal plugin is bundled but Qt only picks it inside Flatpak/Snap.
    // linuxdeploy's AppRun hook sets "gtk2" on GNOME/XFCE, which is never bundled, so replace that too.
    if (qEnvironmentVariableIsSet("APPIMAGE")) {
        const QByteArray theme = qgetenv("QT_QPA_PLATFORMTHEME");
        if (theme.isEmpty() || theme == "gtk2")
            qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");
    }
#endif

    QApplication app(argc, argv);
    // Declared right after app so it runs once every other local is gone but while QApplication
    // still exists: the GL thread's offscreen surface has to die on the GUI thread, and the
    // post routine that would otherwise do it runs inside ~QCoreApplication.
    const auto glShutdown = qScopeGuard([] { drift::gl::runtime().shutdown(); });
    // Joined before glShutdown: a warm-up past ensureReady() would otherwise post into a GL
    // thread that is already gone. It may be waiting on this thread to create the offscreen
    // surface, so keep delivering events while waiting.
    std::thread glWarmup;
    std::atomic_bool glWarmupDone{false};
    const auto joinGlWarmup = qScopeGuard([&glWarmup, &glWarmupDone] {
        if (!glWarmup.joinable())
            return;
        while (!glWarmupDone.load()) {
            QCoreApplication::processEvents();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        glWarmup.join();
    });
    // A missing image plugin is silent everywhere else: the reader just returns a null QImage,
    // so the bin card is blank and the clip renders as nothing with no hint why. On a released
    // APK this line is the only way to tell that from a corrupt file, over adb logcat.
    {
        const QList<QByteArray> formats = QImageReader::supportedImageFormats();
        if (!formats.contains("svg")) {
            qWarning("SVG icons will not display: Qt's SVG image plugin is missing or built "
                     "for a different Qt version than this binary. Install a matching qt6-svg "
                     "(same version as qt6-base).");
        }
        QStringList missing;
        for (const char *fmt : {"webp", "tiff"}) {
            if (!formats.contains(QByteArray(fmt)))
                missing.append(QString::fromLatin1(fmt));
        }
        if (!missing.isEmpty()) {
            qWarning("Qt ImageFormats plugins missing (%s): those stills will not decode. "
                     "Install qt6-imageformats, or add qtimageformats to the Qt kit this was "
                     "built against.",
                     qPrintable(missing.join(QStringLiteral(", "))));
        }
    }
    // Associates the window with the installed .desktop entry so shells (notably
    // Wayland) can find its icon and app metadata.
    QGuiApplication::setDesktopFileName(QStringLiteral("org.cutwire.Drift"));
    // Title bar / taskbar icon when no desktop entry is available (Windows, and
    // Linux runs from the build tree). The .exe still needs the Windows .rc icon
    // for Explorer and pinned-taskbar identity.
#ifndef Q_OS_MACOS
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/drift.png")));
#endif

    // qsTr/tr resolve when the QML engine loads, so translators must be installed first.
    // Protocol strings under src/app/mcp/ are excluded from the catalog; they stay English.
    PreferencesController::installUiTranslators();

    // --preview=Name[,Name...], repeatable: open those QML components, one per window, instead of
    // the editor. The `=` keeps the names from being taken for a startup project path.
    // --preview-file=<path> opens a fixture file from outside the module (tests/qml-harness).
    // --preview-shot=<dir> saves each as <dir>/<Name>.png and exits; see docs/qml-previews.md.
    // --preview-load-only renders and checks each preview without saving it; with --preview-shot,
    // only a failing preview is saved, as <dir>/<Name>.failure.png.
    // --smoke-load opens the editor, waits for its first frame after it is ready and closes it.
    // Those runs fail on any QML diagnostic (QmlRunCheck), write them to --diagnostics-out=<file>
    // and give up after --watchdog=<seconds>.
    QStringList previewNames;
    QStringList previewFiles;
    QString previewShotDir;
    bool previewLoadOnly = false;
    bool smokeLoad = false;
    QString diagnosticsOut;
    int watchdogSeconds = 60;
    {
        const QStringList args = app.arguments();
        for (const QString &arg : args) {
#ifdef DRIFT_QML_PREVIEWS
            if (arg.startsWith(QLatin1String("--preview=")))
                previewNames += arg.mid(10).split(QLatin1Char(','), Qt::SkipEmptyParts);
            else if (arg.startsWith(QLatin1String("--preview-file=")))
                previewFiles += QDir(arg.mid(15)).absolutePath();
            else if (arg.startsWith(QLatin1String("--preview-shot=")))
                previewShotDir = QDir(arg.mid(15)).absolutePath();
            else if (arg == QLatin1String("--preview-load-only"))
                previewLoadOnly = true;
#endif
            if (arg == QLatin1String("--smoke-load"))
                smokeLoad = true;
            else if (arg.startsWith(QLatin1String("--diagnostics-out=")))
                diagnosticsOut = QDir(arg.mid(18)).absolutePath();
            else if (arg.startsWith(QLatin1String("--watchdog=")))
                watchdogSeconds = arg.mid(11).toInt();
        }
    }
    const bool previewing = !previewNames.isEmpty() || !previewFiles.isEmpty();
    const bool qmlCheck = smokeLoad || (previewing && (previewLoadOnly || !previewShotDir.isEmpty()));
    if (qmlCheck) {
        drift::qmlcheck::install(diagnosticsOut, previewShotDir, watchdogSeconds);
        // QmlRunCheck ends the run once every window is done. Quitting on the last close would race
        // it and end the run before it saw the teardown.
        QGuiApplication::setQuitOnLastWindowClosed(false);
    }

    // Guarded: the crash dialog can be the first window, and the splash deletes itself on its first
    // frame, before the editor's startup steps run.
    QPointer<StartupSplash> splash;
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    if (!previewing) {
        splash = new StartupSplash;
        splash->show();
        splash->step(StartupSplash::tr("Starting…"), 0.02);
        // Once, to map the window. Nothing has queued work for the event loop yet; later steps only
        // repaint.
        QCoreApplication::processEvents();
    }
#endif
    const auto step = [splash](const QString &status, double progress) {
#ifdef DRIFT_HAS_CRASH_HANDLER
        writeStartupLog("step: " + status.toUtf8());
#endif
        if (splash)
            splash->step(status, progress);
    };

#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    // The whole UI is a Qt Quick scene graph on OpenGL, so with no OpenGL at all
    // there is no window to put an error in — the app would just appear not to
    // start. That is reachable on Windows, where the packages no longer carry Qt's
    // software rasterizer as a fallback. Deliberately narrow: this asks for no
    // particular version, so it fires only when a context cannot be created at
    // all. A driver that is merely too old still starts, and the preview explains
    // itself in the panel instead.
    step(StartupSplash::tr("Checking the graphics driver…"), 0.04);
    warnIfNoOpenGl();
#endif

    // Registering the bundled fonts needs a QGuiApplication, and must happen before the compositor
    // thread starts touching QFontDatabase.
    step(StartupSplash::tr("Loading fonts…"), 0.08);
    reloadFontCatalog();
    reloadUserFonts();
    reloadEmojiCatalog();

    // Noise-removal and voice-isolation A/B snippets are scratch. Anything still here is from a
    // previous session that did not get to clean up after itself.
    drift::sweepDenoisePreviews();
    drift::sweepStemPreviews();

#ifdef Q_OS_ANDROID
    // Every content:// write is staged through <cache>/staged and unlinked once the copy into the
    // document finishes, so a file still here is debris from an encode that was killed.
    {
        // QDir("") is the working directory, so an unresolved cache must not reach it.
        const QString stagedPath = drift::storage::dir(drift::storage::Location::Staged);
        const QFileInfoList leftovers =
            stagedPath.isEmpty() ? QFileInfoList() : QDir(stagedPath).entryInfoList(QDir::Files);
        for (const QFileInfo &file : leftovers)
            QFile::remove(file.absoluteFilePath());
    }

    qWarning("app data locations: %s",
             qPrintable(drift::storage::appDataDirs()
                            .join(QLatin1String(", "))));
    if (runSelfTest())
        return 0;
#endif

    // Reversed proxies are a pure cache: dropping one only costs the clip its smooth playback, so
    // they are pruned to a budget rather than kept forever the way mattes are.
    drift::ReverseProxyCache::instance().load();
    drift::ReverseProxyCache::instance().sweep(drift::ReverseProxyCache::kDefaultMaxBytes);

    TimelineTrackItem::installAccessibility();

    step(StartupSplash::tr("Starting the playback and audio engines…"), 0.12);
    AssetLibrary assetLibrary;
    EditorState editorState(&assetLibrary);
    step(StartupSplash::tr("Loading add-ons and themes…"), 0.36);
    FileDialogs fileDialogs;
    AddonManager addonManager;
    UpdateChecker updateChecker;
    LayoutStore layoutStore;
    WorkspaceStore workspaceStore;
    SearchIndex searchIndex;
    ProceduralEditorController proceduralEditor(&editorState);
    ForgeController forge(&editorState, &workspaceStore);
    AudioForgeController audioForge(&editorState, &workspaceStore);
    SceneGraphController sceneGraph(&editorState, &proceduralEditor);
    SceneTemplateController sceneTemplates(&editorState);
    drift::Haptics haptics;
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    drift::farm::RenderQueue renderQueue;
    drift::farm::FarmCoordinator renderFarm(&renderQueue);
    drift::mcp::projectfolder::setTemplateQueueHook(
        [&renderQueue](const QString &folder, const QString &data, const QString &output, int row, bool all,
                       const QString &target) {
            drift::farm::TemplateBatch batch;
            batch.folder = folder;
            batch.dataFile = data;
            batch.output = output;
            batch.row = row;
            batch.all = all;
            batch.target = target == QLatin1String("farm") ? drift::farm::JobTarget::Farm : drift::farm::JobTarget::Local;
            const drift::farm::TemplateBatchResult result = drift::farm::queueTemplateBatch(renderQueue, batch);
            QJsonArray jobs;
            for (const drift::farm::TemplateBatchJob &job : result.jobs)
                jobs.append(QJsonObject{{QStringLiteral("row"), job.row},
                                        {QStringLiteral("id"), job.id},
                                        {QStringLiteral("output"), job.output}});
            return QJsonObject{{QStringLiteral("error"), result.error},
                               {QStringLiteral("jobs"), jobs},
                               {QStringLiteral("failures"), QJsonArray::fromStringList(result.failures)}};
        });
    drift::mcp::setChapterQueueHook(
        [&renderQueue](const QUrl &outputDir, const drift::ExportOptions &settings, const QString &target,
                       bool hold) {
            const drift::farm::ChapterBatchSummary summary =
                renderQueue.addChapterBatch(outputDir, settings, target, hold);
            return drift::mcp::ChapterQueueResult{.jobIds = summary.jobIds, .error = summary.error};
        });
    editorState.storage()->setRenderQueueBusy([&renderQueue] {
        const QList<const drift::farm::RenderJob *> jobs = renderQueue.jobs();
        return std::any_of(jobs.begin(), jobs.end(), [](const drift::farm::RenderJob *job) {
            return job->state == drift::farm::JobState::Running;
        });
    });
    renderQueue.setSnapshotProvider([&editorState] { return editorState.exportSnapshot(); });
    QObject::connect(&renderQueue, &drift::farm::RenderQueue::sceneCodeRefused, editorState.projectFile(),
                     &ProjectFileController::showSceneCodeNotice);
#endif
    drift::PointerDevices pointerDevices;
    drift::PointerLock pointerLock;
    drift::Gamepad gamepad;
    drift::SurfaceHub surfaceHub(editorState.surfaces());
    drift::PlatformDrag platformDrag;
    CrashReporter crashReporter;
    editorState.setAddonManager(&addonManager);
    MarketServices market(assetLibrary, editorState, addonManager);
    editorState.setMarketplace(market.context());
    DownloadCenter *downloads = DownloadCenter::instance();
    bridgeUpdates(downloads, &updateChecker);
    qmlforeign::AssetLibraryQml::instance = &assetLibrary;
    qmlforeign::BinFolderModelQml::instance = editorState.bin()->folderModel();
    qmlforeign::EditorStateQml::instance = &editorState;
    qmlforeign::ProceduralEditorQml::instance = &proceduralEditor;
    qmlforeign::ForgeQml::instance = &forge;
    qmlforeign::AudioForgeQml::instance = &audioForge;
    qmlforeign::SceneGraphQml::instance = &sceneGraph;
    qmlforeign::SceneTemplatesQml::instance = &sceneTemplates;
    qmlforeign::AppControllerQml::instance = &editorState;
    qmlforeign::FileDialogsQml::instance = &fileDialogs;
    qmlforeign::AddonsQml::instance = &addonManager;
    qmlforeign::StockInstallerQml::instance = &market.stock;
    qmlforeign::CommunityInstallerQml::instance = &market.community;
    qmlforeign::MarketInstallQml::instance = &market.router;
    qmlforeign::DriftAssetsQml::instance = &market.driftAssets;
    qmlforeign::SfxQml::instance = &market.sfx;
    qmlforeign::MarketplaceQml::instance = &market.manifest;
    qmlforeign::DownloadsQml::instance = downloads;
    qmlforeign::UpdatesQml::instance = &updateChecker;
    qmlforeign::LayoutMemoryQml::instance = &layoutStore;
    qmlforeign::WorkspacesQml::instance = &workspaceStore;
    searchIndex.setSources(&editorState, &workspaceStore, &addonManager, ThemeManager::shared());
    qmlforeign::SearchIndexQml::instance = &searchIndex;
    qmlforeign::HapticsQml::instance = &haptics;
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
    qmlforeign::RenderQueueQml::instance = &renderQueue;
    qmlforeign::RenderFarmQml::instance = &renderFarm;
    renderFarm.restore();
#endif
    qmlforeign::PointerDevicesQml::instance = &pointerDevices;
    qmlforeign::PointerLockQml::instance = &pointerLock;
    qmlforeign::GamepadQml::instance = &gamepad;
    qmlforeign::SurfaceHubQml::instance = &surfaceHub;
    qmlforeign::PlatformDragQml::instance = &platformDrag;
    qmlforeign::CrashReportsQml::instance = &crashReporter;
    qmlforeign::ThemeManagerQml::instance = ThemeManager::shared();
    // DRIFT_THEME is a session-only override. ThemeManager applies it after the
    // persisted selection and does not write Theme/selection. setVariant, which
    // Theme.qml calls at startup and when the light/dark toggle changes, leaves
    // the override in place. select() is what ends it.
    ThemeManager::shared()->applyEnvironmentOverride();

    app.installEventFilter(new FileOpenFilter(&editorState, &editorState));
    {
        // Hoisted deliberately: QCoreApplication::arguments() rebuilds and returns a QStringList
        // BY VALUE on every call, so `const QString &arg = app.arguments().at(i)` bound a
        // reference into a temporary that died at the end of the statement. Appending it then
        // read freed memory — heap corruption that only surfaced when something else happened to
        // reuse the block, which made it look intermittent and unrelated to this loop.
        const QStringList args = app.arguments();
        QStringList forwarded = {args.constFirst()};
        for (int i = 1; i < args.size(); ++i) {
            const QString &arg = args.at(i);
            forwarded.append(arg);
        }
        editorState.projectFile()->queueExternalProject(ProjectFileController::startupProjectUrlFromArguments(forwarded));
        // launch_instance starts an editor this way: kept off the user's session state, and
        // Agent access on for this run only, leaving "Start agent on startup" as it was.
        // Isolation first: enabling access publishes the session record, which reports
        // whether the startup project is still loading.
        if (args.contains(QStringLiteral("--isolated-session")))
            editorState.projectFile()->setIsolatedSession(true);
        if (args.contains(QStringLiteral("--agent-access")))
            editorState.mcp()->setEnabled(true);
    }

    CachedNetworkAccessManagerFactory networkFactory;
    QQmlApplicationEngine engine;
    engine.setNetworkAccessManagerFactory(&networkFactory);
    QObject::connect(editorState.preferences(), &PreferencesController::uiLanguageChanged,
                     &engine, &QQmlEngine::retranslate);
    engine.addImageProvider(QStringLiteral("drift"), new DriftImageProvider());
    engine.addImageProvider(QStringLiteral("segment"), new SegmentImageProvider());
    engine.addImageProvider(QStringLiteral("clippreview"), new ClipPreviewImageProvider());
    engine.addImageProvider(QStringLiteral("slipframe"), new SlipFrameImageProvider());
    engine.addImageProvider(QStringLiteral("repairframe"), new MediaRepairImageProvider());
    engine.addImageProvider(QStringLiteral("multicam"), new MulticamImageProvider());
    engine.addImageProvider(QStringLiteral("textstyle"), new TextStylePreviewImageProvider());
    engine.addImageProvider(QStringLiteral("titletemplate"), new TitleTemplatePreviewImageProvider());
    engine.addImageProvider(QStringLiteral("shape"), new ShapePreviewImageProvider());
    engine.addImageProvider(QStringLiteral("textanim"), new TextAnimPreviewImageProvider());
    engine.addImageProvider(QStringLiteral("textlook"), new TextLookPreviewImageProvider());
    engine.addImageProvider(QStringLiteral("color"), new ColorImageProvider());
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QGuiApplication::exit(-1); }, Qt::QueuedConnection);
    if (qmlCheck)
        drift::qmlcheck::watchEngine(&engine);
    // Shell.qml builds Main.qml (desktop) or AndroidMain.qml (touch) once, at startup. Resolved
    // here in one place, in a fixed precedence: explicit argument, then environment, then the
    // Settings choice (ui/shell), then platform default.
    const QStringList shellArgs = app.arguments();
    const QString envShell = qEnvironmentVariable("DRIFT_SHELL");
    QString shellPreference = PreferencesController::storedInterfaceShell();
    if (shellArgs.contains(QStringLiteral("--shell=mobile")))
        shellPreference = QStringLiteral("mobile");
    else if (shellArgs.contains(QStringLiteral("--shell=desktop")))
        shellPreference = QStringLiteral("desktop");
    else if (envShell == QLatin1String("mobile") || envShell == QLatin1String("desktop"))
        shellPreference = envShell;
    PreferencesController::setAppliedShell(shellPreference);

    // Resolved, not the raw preference: "auto" has to mean the same thing here as in Settings,
    // which counts tablets and DeX as desktop.
    const QString resolvedShell = PreferencesController::resolveInterfaceShell(shellPreference);
#ifdef DRIFT_QML_PREVIEWS
    if (previewing) {
        // No start screen to hand the queued startup project to, so load it directly.
        const QUrl project = ProjectFileController::startupProjectUrlFromArguments(app.arguments());
        if (project.isValid())
            editorState.projectFile()->loadProject(project);
        if (!previewShotDir.isEmpty() && !QDir().mkpath(previewShotDir)) {
            qCritical("--preview-shot: cannot create %s", qUtf8Printable(previewShotDir));
            return 1;
        }
        // Mock media for fixtures (PreviewMockData.qml); a dev checkout path, debug builds only.
        engine.rootContext()->setContextProperty(QStringLiteral("PreviewMediaDir"),
                                                 QStringLiteral(DRIFT_PREVIEW_MEDIA_DIR));
        const auto openPreview = [&](const QString &name, const QUrl &fixture) {
            const int target = qmlCheck ? drift::qmlcheck::addTarget(name) : -1;
            engine.setInitialProperties({{QStringLiteral("componentName"), name},
                                         {QStringLiteral("fixtureUrl"), fixture},
                                         {QStringLiteral("shotDir"), previewLoadOnly ? QString() : previewShotDir}});
            const qsizetype rootsBefore = engine.rootObjects().size();
            engine.loadFromModule("Drift", "PreviewHost");
            const QList<QObject *> roots = engine.rootObjects();
            if (qmlCheck)
                drift::qmlcheck::watchPreview(target, roots.size() > rootsBefore ? roots.constLast() : nullptr);
        };
        for (const QString &name : std::as_const(previewNames))
            openPreview(name, QUrl());
        for (const QString &file : std::as_const(previewFiles)) {
            QString name = QFileInfo(file).completeBaseName();
            if (name.endsWith(QLatin1String("_Preview")))
                name.chop(8);
            openPreview(name, QUrl::fromLocalFile(file));
        }
        // Under QmlRunCheck each window is presented and closed, then the check ends the loop.
        return app.exec();
    }
#endif
    const bool showSetup = PreferencesController::quickSetupNeeded();
    const int shellTarget = smokeLoad ? drift::qmlcheck::addTarget(QStringLiteral("Shell")) : -1;
    // Shell.qml is not a window itself; the shell window it builds is its host. QuickSetup.qml is
    // a window, so it has no host.
    const auto windowOf = [](QObject *root) -> QQuickWindow * {
        if (!root)
            return nullptr;
        if (auto *host = qobject_cast<QQuickWindow *>(root->property("host").value<QObject *>()))
            return host;
        return qobject_cast<QQuickWindow *>(root);
    };
    // Per-window startup hooks. `first` is the window the splash waits on; `editor` is the shell
    // window, the only one worth warming the compositor for.
    [[maybe_unused]] const auto hookWindow = [&app, &glWarmup, &glWarmupDone, splash, graphicsApiGuarded](QQuickWindow *window, bool first,
                                                                              bool editor) {
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_WASM)
        if (window)
            new FirstFrameWatchdog(window);
        if (first && splash)
            splash->finishOn(window);
#ifdef Q_OS_WIN
        // Tells "no window" apart from "a window nobody can see" when the screen stays empty.
        if (window && first) {
            QObject::connect(window, &QQuickWindow::frameSwapped, &app, [window] {
                const QRect geometry = window->geometry();
                writeStartupLog(QStringLiteral("first frame drawn: '%1' at %2,%3 %4x%5, visibility %6")
                                    .arg(window->title())
                                    .arg(geometry.x())
                                    .arg(geometry.y())
                                    .arg(geometry.width())
                                    .arg(geometry.height())
                                    .arg(int(window->visibility()))
                                    .toUtf8());
            }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
        } else if (first) {
            writeStartupLog("no window was created");
        }
#endif
        if (window && graphicsApiGuarded) {
            if (first) {
                QObject::connect(window, &QQuickWindow::frameSwapped, &app, [] {
                    drift::graphics::markStarted();
                }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
            }
            // Connected, Qt Quick reports a backend that will not come up here instead of aborting.
            // Go back to OpenGL and start again rather than leave a blank window.
            QObject::connect(window, &QQuickWindow::sceneGraphError, &app,
                             [](QQuickWindow::SceneGraphError, const QString &message) {
                qCritical("Qt Quick could not start on the chosen graphics API: %s", qUtf8Printable(message));
                drift::graphics::revertAfterFailure();
                QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                        QCoreApplication::arguments().mid(1));
                QCoreApplication::exit(1);
            }, Qt::QueuedConnection);
        }
        if (window && editor) {
            // The compositor's GL context and Skia otherwise come up on the first preview frame,
            // blocking the GUI thread as a project opens. Bring them up off the GUI thread once the
            // window is on screen, so the start screen is not held back and the first open is quick.
            QObject::connect(window, &QQuickWindow::frameSwapped, &app, [&glWarmup, &glWarmupDone] {
                if (glWarmup.joinable())
                    return;
                glWarmup = std::thread([&glWarmupDone] {
                    drift::gl::GlRuntime &rt = drift::gl::runtime();
#ifdef DRIFT_WITH_SKIA
                    rt.exec([&rt] { drift::skia::SkiaRuntime::acquire(rt); });
#else
                    rt.available();
#endif
                    glWarmupDone.store(true);
                });
            }, static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
        }
#else
        Q_UNUSED(window) Q_UNUSED(first) Q_UNUSED(editor)
#endif
    };
    const auto loadShell = [&engine, resolvedShell, windowOf, hookWindow, shellTarget](bool first) {
        engine.setInitialProperties({{QStringLiteral("shellPreference"), resolvedShell}});
        const qsizetype rootsBefore = engine.rootObjects().size();
        engine.loadFromModule("Drift", "Shell");
        // A Shell.qml that fails to load adds no root; objectCreationFailed then exits.
        const QList<QObject *> roots = engine.rootObjects();
        QObject *root = roots.size() > rootsBefore ? roots.constLast() : nullptr;
        hookWindow(windowOf(root), first, true);
        if (shellTarget >= 0)
            drift::qmlcheck::watchShell(shellTarget, root, windowOf(root), resolvedShell == QLatin1String("mobile"));
    };

    const auto startEditor = [&](bool first) {
        if (showSetup) {
            step(StartupSplash::tr("Building the interface…"), 0.5);
            engine.setInitialProperties({{QStringLiteral("shellPreference"), resolvedShell}});
            engine.loadFromModule("Drift", "QuickSetup");
            QObject *setupRoot = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().constLast();
            step(StartupSplash::tr("Opening setup…"), 1.0);
            hookWindow(windowOf(setupRoot), first, false);
            QObject::connect(editorState.preferences(), &PreferencesController::quickSetupCompleted, &app,
                             [loadShell, setupRoot, &editorState] {
                PreferencesController *prefs = editorState.preferences();
                if (prefs->uiScaleNeedsRestart() && prefs->canRestart()) {
                    prefs->restartApp();
                    QCoreApplication::quit();
                    return;
                }
                loadShell(false);
                if (auto *setupWindow = qobject_cast<QQuickWindow *>(setupRoot)) {
                    setupWindow->close();
                    setupWindow->deleteLater();
                }
            }, Qt::QueuedConnection);
        } else {
            step(StartupSplash::tr("Building the interface…"), 0.5);
            loadShell(first);
            step(StartupSplash::tr("Opening the editor…"), 1.0);
        }
    };

#ifdef DRIFT_HAS_CRASH_HANDLER
    crashReporter.begin();
#endif
    if (smokeLoad && showSetup)
        drift::qmlcheck::fail(shellTarget, QStringLiteral("Quick Setup opened instead of the editor"));
    else if (smokeLoad && crashReporter.startupKind() != QLatin1String("none"))
        drift::qmlcheck::fail(shellTarget, QStringLiteral("the crash report opened instead of the editor"));
    if (crashReporter.startupKind() != QLatin1String("none")) {
        step(StartupSplash::tr("Building the interface…"), 0.5);
        engine.loadFromModule("Drift", "CrashReport");
        QObject *crashRoot = engine.rootObjects().isEmpty() ? nullptr : engine.rootObjects().constLast();
        hookWindow(windowOf(crashRoot), true, false);
        QObject::connect(&crashReporter, &CrashReporter::dismissed, &app, [startEditor, windowOf, crashRoot] {
            startEditor(false);
            if (auto *crashWindow = windowOf(crashRoot)) {
                crashWindow->close();
                crashWindow->deleteLater();
            }
        }, Qt::QueuedConnection);
    } else {
        startEditor(true);
    }
    QMetaObject::invokeMethod(&crashReporter, &CrashReporter::startUploads, Qt::QueuedConnection);
    drift::perf::install();
    if (drift::perf::enabled()) {
        // Frame pacing: the interval between swaps is the frame time the user sees. Windows are
        // created lazily by the shell, so look for new ones periodically. Emitted on the render
        // thread; gaps past half a second are idle time, not frames.
        auto *hookTimer = new QTimer(&app);
        QObject::connect(hookTimer, &QTimer::timeout, &app, [] {
            for (QWindow *window : QGuiApplication::topLevelWindows()) {
                auto *quick = qobject_cast<QQuickWindow *>(window);
                if (!quick || quick->property("_driftPerfHooked").toBool())
                    continue;
                quick->setProperty("_driftPerfHooked", true);
                // Sync blocks the GUI thread; render is the render thread's own work. Together
                // with the swap interval they say which thread a slow frame belongs to.
                auto sync = std::make_shared<QElapsedTimer>();
                auto render = std::make_shared<QElapsedTimer>();
                QObject::connect(quick, &QQuickWindow::beforeSynchronizing, quick,
                                 [sync] { sync->start(); }, Qt::DirectConnection);
                QObject::connect(quick, &QQuickWindow::afterSynchronizing, quick, [sync] {
                    drift::perf::record("frame.sync", double(sync->nsecsElapsed()) / 1'000'000.0);
                }, Qt::DirectConnection);
                QObject::connect(quick, &QQuickWindow::beforeRendering, quick,
                                 [render] { render->start(); }, Qt::DirectConnection);
                QObject::connect(quick, &QQuickWindow::afterRendering, quick, [render] {
                    drift::perf::record("frame.render", double(render->nsecsElapsed()) / 1'000'000.0);
                }, Qt::DirectConnection);
                auto last = std::make_shared<QElapsedTimer>();
                QObject::connect(quick, &QQuickWindow::frameSwapped, quick, [last] {
                    if (last->isValid()) {
                        const double ms = double(last->nsecsElapsed()) / 1'000'000.0;
                        if (ms < 500.0)
                            drift::perf::record("frame", ms);
                    }
                    last->start();
                }, Qt::DirectConnection);
            }
        });
        hookTimer->start(1000);
    }

    return app.exec();
}

// QmlRunCheck reports after runDrift has unwound, so the teardown of every QML object is in.
int main(int argc, char *argv[])
{
    return drift::qmlcheck::finish(runDrift(argc, argv));
}
